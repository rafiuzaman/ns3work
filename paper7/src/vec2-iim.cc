/*
 * vec-iim.cc -- Paper 7 (VM-24): edge-server selection for multi-hop vehicular edge computing with stale and
 * costly load advertisements (ns-3.48, unmodified OLSR; AODV as an option). Built from the authors' P26 simulator (fadegw-iim.cc):
 * advertisement flooding, 802.11p and channel models, ns-2 (SUMO) traces and ground-truth hop distances are reused.
 *
 * Network: N vehicles (ns-2 mobility trace from SUMO, or RWP for tests) and S static roadside units (RSUs), each
 * hosting an edge server with its own capacity (megacycles per second, --capMix scales --capTotal). A vehicle
 * generates computing tasks (Poisson, rate --taskRate per vehicle, work exponential with mean --workMean megacycles,
 * input of --nParts UDP packets of --partSize bytes, deadline --deadline s). It sends the input over multi-hop V2V
 * (OLSR by default, --routing=aodv) to the chosen server. The server queues complete tasks FIFO (one processor), drops a task that has already
 * missed its deadline when its service would start, and  returns a result packet to the vehicle the same way.
 * Routing (7 Dec 2026): OLSR by default. With AODV the on-demand route floods of 100 vehicles lost 30-70% of task
 * packets beyond one hop even with static nodes on the ideal channel, which hid every effect of server selection.
 * Capacities: --capMix is assigned to the RSUs in a run-dependent order (--capPerm, default on), the same for all
 * policies of a run.
 *
 * Load advertisements (SRV_ADV): flooded within a TTL with duplicate suppression; they carry the server's backlog
 * (seconds of queued work), its capacity, its offered utilisation over the last 5 s and its interval.
 *   fixed    : every --advInterval s (jitter 0-50 ms), TTL --advTtl
 *   adaptive : (ALAS) checked every 0.2 s; sent when the backlog has drifted by more than --theta s from the value the
 *              last advertisement implies, or after --tMax s, never sooner than --tMin s; TTL = largest hop count of the
 *              server's users in the last 10 s + 1, within [2, advTtl + 2]
 *
 * Server selection (--policy), decided per task among the valid entries (entry valid for 3 advertised intervals):
 *   nearest  : fewest hops (ties at random)
 *   random   : uniform among valid servers
 *   ll       : least load, min(advertised backlog + own work / capacity)   (FDTO-like, fixed interval)
 *   wm       : weighted metric wA * hops + wB * 10 * advertised backlog (grid-tuned)
 *   p2c      : power of two choices: two valid servers drawn at random, the one with the lower backlog + service
 *   alas     : proposed. Chooses the server with the highest probability of an on-time result,
 *                P = Pdeliver(hops) * 1 / (1 + exp((T - D) / (0.1 D))),
 *              T = 2 * hops * hopMs + predicted backlog at arrival + own work / capacity, predicted backlog =
 *              max(0, Badv + (rho_adv - 1) * (age + upload)) + own work sent there since that advertisement / capacity,
 *              Pdeliver(h) = the vehicle's own share of results returned over h hops, with the prior q0^h (weight
 *              --prior). Keeps the last server unless another is better by more than --margin (probability);
 *              otherwise picks at random (weighted by capacity) among the servers within --margin of the best.
 *              Ablations --alasOff=age,adapt,tie,rel (no age correction / fixed advertisements / plain argmax /
 *              no delivery term).
 *   oracle   : ALAS's rule with perfect, free load information: true backlogs and ideal hop counts (servers within
 *              advTtl ideal hops), no advertisements at all.
 *   oracleload : fastest completion with true backlogs and ideal hops, no delivery term, no advertisements.
 *   dqn      : learned variant of ALAS (added 15 Dec 2026, vec2-iim.cc). The same event-triggered advertisements and
 *              the same information as ALAS; ALAS's analytic score is replaced by a Q-network that scores every valid
 *              server from N_FEAT raw features (hops, advertised backlog, advertisement age, advertised utilisation,
 *              capacity, own work sent since the advertisement / capacity, this task's service time, last-server
 *              flag, own delivery share at that hop count, number of valid servers) and the vehicle takes the best.
 *              The network (one shared by all vehicles) estimates the probability of an on-time result; it is
 *              trained through the ns3-ai Gym interface (policy gym, reward 1 for an on-time result, else 0, given
 *              at creation + deadline) and evaluated inline from a weight file (--model), with no Python.
 *   gym      : training only; decisions come from the Python agent (ns3-ai), with the dqn observation.
 * vec2-iim.cc is vec-iim.cc plus dqn/gym; for the other policies it gives the same RESULT lines (checked by rerunning
 * main-study runs). Extra output lines: DECISION (mean wall time of a selection, us) and LEARN (gym/dqn).
 *
 * Ground truth (oracle only, and reachability statistics): every second the unit-disk graph of radius --range gives
 * the ideal hop distance of every vehicle to every RSU.
 */

#include "ns3/aodv-module.h"
#include "ns3/applications-module.h"
#include "ns3/core-module.h"
#include "ns3/internet-module.h"
#include "ns3/ipv4-list-routing.h"
#include "ns3/mobility-module.h"
#include "ns3/network-module.h"
#include "ns3/olsr-module.h"
#include "ns3/wifi-module.h"

#if __has_include("ns3/ai-module.h")
#include "ns3/ai-module.h"
#define VEC_HAVE_GYM 1
#else
#define VEC_HAVE_GYM 0
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("VecIim");

static const uint16_t CTRL_PORT = 6543;
static const uint16_t TASK_PORT = 7000;
static const uint16_t RESULT_PORT = 7001;
static const uint32_t MAX_S = 8;
static const uint32_t MAX_H = 8;
static const uint8_t FAR = 255;

enum Policy
{
    P_NEAREST,
    P_RANDOM,
    P_LL,
    P_WM,
    P_P2C,
    P_ALAS,
    P_ORACLE,      // ALAS's rule with true backlogs and ideal hop counts, no advertisements
    P_ORACLE_LOAD, // fastest completion with true backlogs and ideal hops, no delivery term, no advertisements
    P_DQN,         // learned score (Q-network from --model), ALAS's advertisements and information
    P_GYM          // training: decisions from the ns3-ai Gym agent
};

struct Cfg
{
    Policy policy = P_NEAREST;
    bool adaptive = false;          // event-triggered advertisements (alas unless ablated)
    bool age = true, tie = true, rel = true; // alas parts
    double q0 = 0.9;                // alas: prior per-hop round-trip delivery probability
    double prior = 5.0;             // alas: weight of the prior (pseudo-tasks per hop bin)
    double wA = 1.0, wB = 1.0;      // wm weights
    double hopMs = 20.0;            // upload time per hop used in the estimates (ms)
    double margin = 0.03;           // alas margin (probability of an on-time result)
    double theta = 0.30;            // adaptive: drift threshold (s of backlog)
    double tMin = 1.0, tMax = 5.0;  // adaptive: interval bounds (s)
    double deadline = 1.0;          // task deadline (s)
    double workMean = 400.0;        // megacycles
    uint32_t nParts = 2, partSize = 1000, resultSize = 200;
};
static Cfg g_cfg;

struct Stats
{
    uint64_t generated = 0, noServer = 0, sent = 0, arrived = 0, expired = 0, served = 0, resultRx = 0, onTime = 0;
    uint64_t advSent = 0, advFwd = 0, partsSent = 0, partsRx = 0;
    double ctSum = 0.0;
    std::vector<double> ct;
    double predErrSum = 0.0, predBias = 0.0;
    uint64_t predN = 0;
    std::vector<uint64_t> chosen = std::vector<uint64_t>(MAX_S, 0);
    std::map<uint32_t, std::vector<uint32_t>> bins; // second -> decisions per server
    double maxBacklogSum = 0.0;
    uint64_t backlogSamples = 0, overSamples = 0;
    uint64_t switches = 0, decisions = 0;
};
static Stats g_stats;
static uint32_t g_run = 0;

static std::map<uint32_t, uint32_t> g_srvIndex; // RSU Wi-Fi address -> server index
static std::vector<std::vector<uint8_t>> g_hop; // [server][vehicle] ideal hop distance
static double g_measureFrom = 30.0, g_measureTo = 290.0;
static uint32_t g_horizon = 4; // oracle: servers within this many ideal hops (= advertisement TTL)

// ---------------------------------------------------------------------------
// Learned selection (dqn / gym)
// ---------------------------------------------------------------------------

static const uint32_t N_FEAT = 10;  // features of one candidate server (see VehicleAgent::Features)
static const uint32_t G_SLOTS = 4;  // server slots in the Gym observation (server index 0..3)
static const uint32_t MAX_RES = 16; // resolved (task, reward) pairs carried by one observation
// observation: [vehicle, task id, number of resolved pairs, MAX_RES x (task id, reward), G_SLOTS x (valid, N_FEAT)]
static const uint32_t OBS_LEN = 3 + 2 * MAX_RES + G_SLOTS * (1 + N_FEAT);

/** Small MLP read from a text file (as in the authors' earlier ns3-ai work): layer sizes; W, b per layer; input means;
 *  input standard deviations. Hidden layers tanh, output linear (one score per candidate). */
class Mlp
{
  public:
    bool Load(const std::string& path)
    {
        std::ifstream f(path);
        if (!f)
        {
            return false;
        }
        std::string line;
        std::getline(f, line);
        std::istringstream ls(line);
        int n;
        while (ls >> n)
        {
            m_sizes.push_back(n);
        }
        if (m_sizes.size() < 2)
        {
            return false;
        }
        for (size_t l = 0; l + 1 < m_sizes.size(); ++l)
        {
            std::vector<double> w(m_sizes[l] * m_sizes[l + 1]), b(m_sizes[l + 1]);
            for (auto& x : w)
            {
                f >> x;
            }
            for (auto& x : b)
            {
                f >> x;
            }
            m_w.push_back(w);
            m_b.push_back(b);
        }
        m_mu.resize(m_sizes[0]);
        m_sd.resize(m_sizes[0]);
        for (auto& x : m_mu)
        {
            f >> x;
        }
        for (auto& x : m_sd)
        {
            f >> x;
        }
        return static_cast<bool>(f);
    }

    size_t Inputs() const
    {
        return m_sizes.empty() ? 0 : m_sizes[0];
    }

    size_t Outputs() const
    {
        return m_sizes.empty() ? 0 : m_sizes.back();
    }

    double Q(const std::vector<double>& in) const
    {
        std::vector<double> a(in.size());
        for (size_t i = 0; i < in.size(); ++i)
        {
            a[i] = (in[i] - m_mu[i]) / (m_sd[i] > 1e-9 ? m_sd[i] : 1.0);
        }
        for (size_t l = 0; l < m_w.size(); ++l)
        {
            size_t ni = m_sizes[l], no = m_sizes[l + 1];
            bool last = (l + 2 == m_sizes.size());
            std::vector<double> z(no);
            for (size_t o = 0; o < no; ++o)
            {
                double s = m_b[l][o];
                for (size_t i = 0; i < ni; ++i)
                {
                    s += m_w[l][o * ni + i] * a[i];
                }
                z[o] = last ? s : std::tanh(s);
            }
            a = z;
        }
        return a[0];
    }

  private:
    std::vector<int> m_sizes;
    std::vector<std::vector<double>> m_w, m_b;
    std::vector<double> m_mu, m_sd;
};

static Mlp g_mlp;
static std::deque<std::pair<uint32_t, float>> g_resolved; // gym: (task id, reward) not yet sent to the agent
static uint64_t g_steps = 0, g_resolvedN = 0, g_resolvedOn = 0;
static double g_decNs = 0;   // wall time of all selections (Candidates + Choose), every policy
static uint64_t g_decN = 0;

#if VEC_HAVE_GYM
/** Gym environment: one step per task decision of any vehicle (one shared policy). The action is a server slot. The
 *  reward of a decision is known only at creation + deadline, so the observation carries the (task id, reward) pairs
 *  resolved since the previous step and the agent pairs them with its stored decisions by task id. */
class VecGymEnv : public OpenGymEnv
{
  public:
    VecGymEnv()
    {
        SetOpenGymInterface(OpenGymInterface::Get());
    }

    static TypeId GetTypeId()
    {
        static TypeId tid = TypeId("ns3::VecGymEnv").SetParent<OpenGymEnv>().AddConstructor<VecGymEnv>();
        return tid;
    }

    Ptr<OpenGymSpace> GetActionSpace() override
    {
        return CreateObject<OpenGymDiscreteSpace>(G_SLOTS);
    }

    Ptr<OpenGymSpace> GetObservationSpace() override
    {
        std::vector<uint32_t> shape = {OBS_LEN};
        return CreateObject<OpenGymBoxSpace>(-1e9, 1e9, shape, TypeNameGet<float>());
    }

    bool GetGameOver() override
    {
        return false;
    }

    Ptr<OpenGymDataContainer> GetObservation() override
    {
        std::vector<uint32_t> shape = {OBS_LEN};
        Ptr<OpenGymBoxContainer<float>> box = CreateObject<OpenGymBoxContainer<float>>(shape);
        for (double v : m_obs)
        {
            box->AddValue(static_cast<float>(v));
        }
        return box;
    }

    float GetReward() override
    {
        return m_reward;
    }

    std::map<std::string, std::string> GetExtraInfo() override
    {
        return {};
    }

    bool ExecuteActions(Ptr<OpenGymDataContainer> action) override
    {
        Ptr<OpenGymDiscreteContainer> d = DynamicCast<OpenGymDiscreteContainer>(action);
        m_action = d ? d->GetValue() : 0;
        return true;
    }

    uint32_t Decide(const std::vector<double>& obs, float reward)
    {
        m_obs = obs;
        m_reward = reward;
        Notify();
        return m_action;
    }

  private:
    std::vector<double> m_obs = std::vector<double>(OBS_LEN, 0.0);
    float m_reward = 0;
    uint32_t m_action = 0;
};

static Ptr<VecGymEnv> g_gym;
#endif

static inline bool
Learned()
{
    return g_cfg.policy == P_DQN || g_cfg.policy == P_GYM;
}

// ---------------------------------------------------------------------------
// Headers
// ---------------------------------------------------------------------------

class AdvHeader : public Header
{
  public:
    static TypeId GetTypeId()
    {
        static TypeId tid = TypeId("VecAdvHeader").SetParent<Header>().AddConstructor<AdvHeader>();
        return tid;
    }

    TypeId GetInstanceTypeId() const override
    {
        return GetTypeId();
    }

    uint32_t GetSerializedSize() const override
    {
        return 4 + 4 + 1 + 1 + 4 + 4 + 2 + 2 + 8;
    }

    void Serialize(Buffer::Iterator s) const override
    {
        s.WriteHtonU32(m_srv);
        s.WriteHtonU32(m_seq);
        s.WriteU8(m_hops);
        s.WriteU8(m_ttl);
        s.WriteHtonU32(m_backlogUs);
        s.WriteHtonU32(m_capMcps);
        s.WriteHtonU16(m_rhoMilli);
        s.WriteHtonU16(m_intMs);
        s.WriteHtonU64(m_timeNs);
    }

    uint32_t Deserialize(Buffer::Iterator s) override
    {
        m_srv = s.ReadNtohU32();
        m_seq = s.ReadNtohU32();
        m_hops = s.ReadU8();
        m_ttl = s.ReadU8();
        m_backlogUs = s.ReadNtohU32();
        m_capMcps = s.ReadNtohU32();
        m_rhoMilli = s.ReadNtohU16();
        m_intMs = s.ReadNtohU16();
        m_timeNs = s.ReadNtohU64();
        return GetSerializedSize();
    }

    void Print(std::ostream& os) const override
    {
        os << "ADV srv=" << Ipv4Address(m_srv) << " seq=" << m_seq;
    }

    uint32_t m_srv{0}, m_seq{0};
    uint8_t m_hops{0}, m_ttl{0};
    uint32_t m_backlogUs{0}, m_capMcps{0};
    uint16_t m_rhoMilli{0}, m_intMs{0};
    uint64_t m_timeNs{0};
};

class TaskHeader : public Header
{
  public:
    static TypeId GetTypeId()
    {
        static TypeId tid = TypeId("VecTaskHeader").SetParent<Header>().AddConstructor<TaskHeader>();
        return tid;
    }

    TypeId GetInstanceTypeId() const override
    {
        return GetTypeId();
    }

    uint32_t GetSerializedSize() const override
    {
        return 4 + 1 + 1 + 1 + 4 + 4;
    }

    void Serialize(Buffer::Iterator s) const override
    {
        s.WriteHtonU32(m_task);
        s.WriteU8(m_part);
        s.WriteU8(m_nParts);
        s.WriteU8(m_hops);
        s.WriteHtonU32(m_workMc);
        s.WriteHtonU32(m_predUs);
    }

    uint32_t Deserialize(Buffer::Iterator s) override
    {
        m_task = s.ReadNtohU32();
        m_part = s.ReadU8();
        m_nParts = s.ReadU8();
        m_hops = s.ReadU8();
        m_workMc = s.ReadNtohU32();
        m_predUs = s.ReadNtohU32();
        return GetSerializedSize();
    }

    void Print(std::ostream& os) const override
    {
        os << "task=" << m_task << " part=" << unsigned(m_part);
    }

    uint32_t m_task{0};
    uint8_t m_part{0}, m_nParts{1}, m_hops{0};
    uint32_t m_workMc{0};
    uint32_t m_predUs{0xffffffffu}; // predicted backlog at arrival (us), alas/ll only
};

// Task bookkeeping (global, for statistics only)
struct TaskRec
{
    uint32_t veh{0}, srv{0};
    double create{0}, workMc{0};
    uint32_t partsGot{0};
    uint8_t ihops{FAR};  // ideal hop distance to the chosen server at creation (diagnostics)
    bool arrived{false};
    bool resultBack{false};
    bool counted{false}; // created inside the measurement window
    double resultAt{-1}; // time the result reached the vehicle (any task; used for the dqn/gym reward)
};
static std::vector<TaskRec> g_tasks;

static inline bool
InWindow(double t)
{
    return t >= g_measureFrom && t < g_measureTo;
}

/** dqn/gym: at creation + deadline the outcome of a decision is known (1 = result back in time). */
static void
Resolve(uint32_t task)
{
    const TaskRec& t = g_tasks[task];
    bool on = t.resultAt >= 0 && t.resultAt - t.create <= g_cfg.deadline;
    ++g_resolvedN;
    g_resolvedOn += on;
    if (g_cfg.policy == P_GYM)
    {
        g_resolved.emplace_back(task, on ? 1.0f : 0.0f);
    }
}

// ---------------------------------------------------------------------------
// Edge server at an RSU
// ---------------------------------------------------------------------------

class ServerAgent;
static std::vector<Ptr<ServerAgent>> g_servers;

class ServerAgent : public Application
{
  public:
    static TypeId GetTypeId()
    {
        static TypeId tid = TypeId("VecServerAgent").SetParent<Application>().AddConstructor<ServerAgent>();
        return tid;
    }

    void Setup(uint32_t idx, Ipv4Address addr, Ipv4Address bcast, double capMcps, double advInterval, uint8_t advTtl,
               bool advertise)
    {
        m_idx = idx;
        m_addr = addr;
        m_bcast = bcast;
        m_cap = capMcps;
        m_int = advInterval;
        m_baseTtl = m_ttl = advTtl;
        m_advertise = advertise;
    }

    double Backlog() const
    {
        return std::max(0.0, m_busyUntil - Simulator::Now().GetSeconds());
    }

    double Cap() const
    {
        return m_cap;
    }

    double BusySeconds() const
    {
        return m_busy;
    }

  private:
    void StartApplication() override
    {
        m_ctrl = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
        m_ctrl->SetAllowBroadcast(true);
        m_ctrl->Bind(InetSocketAddress(Ipv4Address::GetAny(), CTRL_PORT));
        m_ctrl->SetRecvCallback(MakeNullCallback<void, Ptr<Socket>>());
        m_task = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
        m_task->Bind(InetSocketAddress(Ipv4Address::GetAny(), TASK_PORT));
        m_task->SetRecvCallback(MakeCallback(&ServerAgent::HandleTask, this));
        m_res = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
        m_rand = CreateObject<UniformRandomVariable>();
        if (m_advertise)
        {
            if (g_cfg.adaptive)
            {
                m_event = Simulator::Schedule(MilliSeconds(m_rand->GetInteger(0, 200)), &ServerAgent::Check, this);
            }
            else
            {
                m_event = Simulator::Schedule(MilliSeconds(m_rand->GetInteger(0, 500)), &ServerAgent::Periodic, this);
            }
        }
    }

    void StopApplication() override
    {
        Simulator::Cancel(m_event);
        for (auto s : {m_ctrl, m_task, m_res})
        {
            if (s)
            {
                s->Close();
            }
        }
    }

    double Rho()
    {
        double now = Simulator::Now().GetSeconds();
        while (!m_arrivals.empty() && m_arrivals.front().first < now - 5.0)
        {
            m_arrivals.pop_front();
        }
        double w = 0;
        for (const auto& a : m_arrivals)
        {
            w += a.second;
        }
        double span = std::min(5.0, std::max(1.0, now - 1.0));
        return w / (span * m_cap);
    }

    void Send(uint16_t intMs)
    {
        AdvHeader h;
        h.m_srv = m_addr.Get();
        h.m_seq = ++m_seq;
        h.m_hops = 0;
        h.m_ttl = m_ttl;
        double b = Backlog();
        h.m_backlogUs = static_cast<uint32_t>(std::min(4.0e9, b * 1e6));
        h.m_capMcps = static_cast<uint32_t>(m_cap);
        double rho = Rho();
        h.m_rhoMilli = static_cast<uint16_t>(std::min(65535.0, rho * 1000.0));
        h.m_intMs = intMs;
        h.m_timeNs = Simulator::Now().GetNanoSeconds();
        Ptr<Packet> p = Create<Packet>();
        p->AddHeader(h);
        m_ctrl->SendTo(p, 0, InetSocketAddress(m_bcast, CTRL_PORT));
        if (InWindow(Simulator::Now().GetSeconds()))
        {
            ++g_stats.advSent;
        }
        m_lastAdv = Simulator::Now().GetSeconds();
        m_lastB = b;
        m_lastRho = rho;
    }

    void Periodic()
    {
        Send(static_cast<uint16_t>(std::min(65535.0, m_int * 1000.0)));
        m_event = Simulator::Schedule(Seconds(m_int) + MilliSeconds(m_rand->GetInteger(0, 50)), &ServerAgent::Periodic,
                                      this);
    }

    /** ALAS event-triggered advertisement, checked every 0.2 s. */
    void Check()
    {
        double now = Simulator::Now().GetSeconds();
        double since = now - m_lastAdv;
        double pred = std::max(0.0, m_lastB + (m_lastRho - 1.0) * since);
        bool drift = std::fabs(Backlog() - pred) > g_cfg.theta;
        if (since >= g_cfg.tMax || (since >= g_cfg.tMin && drift))
        {
            // TTL from the hop counts of recent users
            uint8_t far = 0;
            for (auto it = m_users.begin(); it != m_users.end();)
            {
                if (it->second.second < now - 10.0)
                {
                    it = m_users.erase(it);
                }
                else
                {
                    far = std::max(far, it->second.first);
                    ++it;
                }
            }
            uint32_t ttl = far == 0 ? m_baseTtl : far + 1u;
            m_ttl = static_cast<uint8_t>(std::max<uint32_t>(2, std::min<uint32_t>(ttl, m_baseTtl + 2u)));
            Send(static_cast<uint16_t>(g_cfg.tMax * 1000.0));
        }
        m_event = Simulator::Schedule(MilliSeconds(200), &ServerAgent::Check, this);
    }

    void HandleTask(Ptr<Socket> socket)
    {
        Ptr<Packet> packet;
        Address from;
        while ((packet = socket->RecvFrom(from)))
        {
            TaskHeader h;
            packet->RemoveHeader(h);
            if (h.m_task >= g_tasks.size())
            {
                continue;
            }
            TaskRec& t = g_tasks[h.m_task];
            ++g_stats.partsRx;
            m_users[t.veh] = std::make_pair(h.m_hops, Simulator::Now().GetSeconds());
            if (++t.partsGot == h.m_nParts)
            {
                Enqueue(h);
            }
        }
    }

    void Enqueue(const TaskHeader& h)
    {
        TaskRec& t = g_tasks[h.m_task];
        double now = Simulator::Now().GetSeconds();
        t.arrived = true;
        if (t.counted)
        {
            ++g_stats.arrived;
        }
        m_arrivals.emplace_back(now, t.workMc);
        double backlog = Backlog();
        if (t.counted && h.m_predUs != 0xffffffffu)
        {
            double e = h.m_predUs / 1e6 - backlog;
            g_stats.predErrSum += std::fabs(e);
            g_stats.predBias += e;
            ++g_stats.predN;
        }
        double start = std::max(now, m_busyUntil);
        if (start >= t.create + g_cfg.deadline)
        {
            if (t.counted)
            {
                ++g_stats.expired;
            }
            return;
        }
        double service = t.workMc / m_cap;
        m_busyUntil = start + service;
        if (InWindow(start))
        {
            m_busy += std::min(service, g_measureTo - start);
        }
        Simulator::Schedule(Seconds(m_busyUntil - now), &ServerAgent::Reply, this, h.m_task);
    }

    void Reply(uint32_t task)
    {
        TaskRec& t = g_tasks[task];
        if (t.counted)
        {
            ++g_stats.served;
        }
        TaskHeader r;
        r.m_task = task;
        Ptr<Packet> p = Create<Packet>(g_cfg.resultSize);
        p->AddHeader(r);
        m_res->SendTo(p, 0, InetSocketAddress(Ipv4Address(m_vehAddr(t.veh)), RESULT_PORT));
    }

  public:
    static uint32_t (*m_vehAddr)(uint32_t);

  private:
    uint32_t m_idx{0};
    Ipv4Address m_addr, m_bcast;
    double m_cap{3000.0}, m_int{2.0};
    uint8_t m_baseTtl{4}, m_ttl{4};
    bool m_advertise{true};
    uint32_t m_seq{0};
    double m_busyUntil{0.0}, m_busy{0.0};
    double m_lastAdv{-1e9}, m_lastB{0.0}, m_lastRho{0.0};
    std::deque<std::pair<double, double>> m_arrivals;          // (time, work Mc) of complete task arrivals
    std::map<uint32_t, std::pair<uint8_t, double>> m_users;    // vehicle -> (hops, last time)
    Ptr<Socket> m_ctrl, m_task, m_res;
    Ptr<UniformRandomVariable> m_rand;
    EventId m_event;
};

uint32_t (*ServerAgent::m_vehAddr)(uint32_t) = nullptr;
static std::vector<uint32_t> g_vehAddr;

static uint32_t
VehAddr(uint32_t v)
{
    return g_vehAddr[v];
}

// ---------------------------------------------------------------------------
// Vehicle: server table, task generation, selection, result reception
// ---------------------------------------------------------------------------

class VehicleAgent : public Application
{
  public:
    static TypeId GetTypeId()
    {
        static TypeId tid = TypeId("VecVehicleAgent").SetParent<Application>().AddConstructor<VehicleAgent>();
        return tid;
    }

    void Setup(uint32_t idx, Ipv4Address addr, Ipv4Address bcast, double taskRate, double appStart, double areaX,
               double areaY)
    {
        m_idx = idx;
        m_addr = addr;
        m_bcast = bcast;
        m_rate = taskRate;
        m_appStart = appStart;
        m_areaX = areaX;
        m_areaY = areaY;
    }

  private:
    struct Entry
    {
        uint8_t hops{FAR};
        uint32_t lastSeq{0};
        double lastHeard{-1e9};
        double life{15.0};
        double backlog{0}, cap{1}, rho{0}, advTime{0};
        double ownWork{0}; // own work sent there since advTime (Mc)
    };

    void StartApplication() override
    {
        m_ctrl = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
        m_ctrl->SetAllowBroadcast(true);
        m_ctrl->Bind(InetSocketAddress(Ipv4Address::GetAny(), CTRL_PORT));
        m_ctrl->SetRecvCallback(MakeCallback(&VehicleAgent::HandleCtrl, this));
        m_data = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
        m_res = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
        m_res->Bind(InetSocketAddress(Ipv4Address::GetAny(), RESULT_PORT));
        m_res->SetRecvCallback(MakeCallback(&VehicleAgent::HandleResult, this));
        m_rand = CreateObject<UniformRandomVariable>();
        m_exp = CreateObject<ExponentialRandomVariable>();
        m_work = CreateObject<ExponentialRandomVariable>();
        m_work->SetAttribute("Mean", DoubleValue(g_cfg.workMean));
        m_work->SetAttribute("Bound", DoubleValue(5.0 * g_cfg.workMean));
        if (m_rate > 0)
        {
            m_exp->SetAttribute("Mean", DoubleValue(1.0 / m_rate));
            double wait = std::max(0.0, m_appStart - Simulator::Now().GetSeconds());
            m_genEvent = Simulator::Schedule(Seconds(wait + m_exp->GetValue()), &VehicleAgent::Generate, this);
        }
    }

    void StopApplication() override
    {
        Simulator::Cancel(m_genEvent);
        for (auto s : {m_ctrl, m_data, m_res})
        {
            if (s)
            {
                s->Close();
            }
        }
    }

    bool OnMap() const
    {
        Vector p = GetNode()->GetObject<MobilityModel>()->GetPosition();
        return p.x >= -1.0 && p.y >= -1.0 && p.x <= m_areaX + 1.0 && p.y <= m_areaY + 1.0 && !(p.x == 0 && p.y == 0);
    }

    void HandleCtrl(Ptr<Socket> socket)
    {
        Ptr<Packet> packet;
        Address from;
        while ((packet = socket->RecvFrom(from)))
        {
            AdvHeader h;
            packet->RemoveHeader(h);
            OnAdvert(h);
        }
    }

    void OnAdvert(const AdvHeader& h)
    {
        uint8_t hops = h.m_hops + 1;
        double now = Simulator::Now().GetSeconds();
        Entry& e = m_table[h.m_srv];
        bool newSeq = h.m_seq > e.lastSeq;
        if (newSeq || (h.m_seq == e.lastSeq && hops < e.hops))
        {
            e.hops = hops;
            if (newSeq)
            {
                e.ownWork = 0;
            }
            e.lastSeq = h.m_seq;
            e.lastHeard = now;
            e.life = 3.0 * std::max(0.5, h.m_intMs / 1000.0);
            e.backlog = h.m_backlogUs / 1e6;
            e.cap = std::max(1u, h.m_capMcps);
            e.rho = h.m_rhoMilli / 1000.0;
            e.advTime = h.m_timeNs / 1e9;
        }
        if (h.m_ttl > 1 && m_seen.insert(std::make_pair(h.m_srv, h.m_seq)).second)
        {
            AdvHeader f = h;
            f.m_hops = hops;
            f.m_ttl = h.m_ttl - 1;
            Ptr<Packet> p = Create<Packet>();
            p->AddHeader(f);
            Simulator::Schedule(MicroSeconds(m_rand->GetInteger(1000, 20000)), &VehicleAgent::Rebroadcast, this, p);
            if (InWindow(now))
            {
                ++g_stats.advFwd;
            }
        }
    }

    void Rebroadcast(Ptr<Packet> p)
    {
        m_ctrl->SendTo(p, 0, InetSocketAddress(m_bcast, CTRL_PORT));
    }

    struct Cand
    {
        uint32_t srv;  // address
        uint32_t idx;  // server index
        uint8_t hops;
        double backlog, cap, cost, pred;
        std::vector<double> f; // dqn/gym: features
    };

    /** dqn/gym: the features of a candidate server, all known to the vehicle (no ground truth). */
    std::vector<double> Features(const Entry& e, uint32_t srv, double work, uint32_t nValid) const
    {
        double now = Simulator::Now().GetSeconds();
        return {double(e.hops),
                e.backlog,
                std::max(0.0, now - e.advTime),
                e.rho,
                e.cap / 1000.0,
                e.ownWork / e.cap,
                work / e.cap,
                srv == m_last ? 1.0 : 0.0,
                PDeliver(e.hops),
                double(nValid)};
    }

    std::vector<Cand> Candidates(double work)
    {
        std::vector<Cand> c;
        double now = Simulator::Now().GetSeconds();
        if (g_cfg.policy == P_ORACLE || g_cfg.policy == P_ORACLE_LOAD)
        {
            for (const auto& kv : g_srvIndex)
            {
                uint32_t g = kv.second;
                uint8_t d = (g < g_hop.size() && m_idx < g_hop[g].size()) ? g_hop[g][m_idx] : FAR;
                if (d > g_horizon)
                {
                    continue;
                }
                Cand x{kv.first, g, d, g_servers[g]->Backlog(), g_servers[g]->Cap(), 0, 0};
                if (g_cfg.policy == P_ORACLE_LOAD)
                {
                    x.cost = d * g_cfg.hopMs / 1000.0 + x.backlog + work / x.cap;
                }
                else
                {
                    double est = 2.0 * d * g_cfg.hopMs / 1000.0 + x.backlog + work / x.cap;
                    double pTime = 1.0 / (1.0 + std::exp((est - g_cfg.deadline) / (0.1 * g_cfg.deadline)));
                    x.cost = -(PDeliver(d) * pTime);
                }
                c.push_back(x);
            }
            return c;
        }
        for (auto& kv : m_table)
        {
            Entry& e = kv.second;
            if (e.hops == FAR || now > e.lastHeard + e.life)
            {
                continue;
            }
            auto gi = g_srvIndex.find(kv.first);
            Cand x{kv.first, gi == g_srvIndex.end() ? 0u : gi->second, e.hops, e.backlog, e.cap, 0, e.backlog};
            double up = e.hops * g_cfg.hopMs / 1000.0;
            switch (g_cfg.policy)
            {
            case P_NEAREST:
                x.cost = e.hops;
                break;
            case P_WM:
                x.cost = g_cfg.wA * e.hops + g_cfg.wB * 10.0 * e.backlog;
                break;
            case P_ALAS: {
                double pred = e.backlog;
                if (g_cfg.age)
                {
                    double a = (now - e.advTime) + up;
                    pred = std::max(0.0, e.backlog + (e.rho - 1.0) * a);
                }
                pred += e.ownWork / e.cap;
                x.pred = pred;
                double est = 2.0 * up + pred + work / e.cap; // upload + wait + service + return
                double pTime = 1.0 / (1.0 + std::exp((est - g_cfg.deadline) / (0.1 * g_cfg.deadline)));
                x.cost = -(PDeliver(e.hops) * pTime); // maximise the probability of an on-time result
                break;
            }
            case P_DQN:
            case P_GYM:
                break; // scored below, once the number of valid servers is known
            default: // ll, p2c, random
                x.cost = e.backlog + work / e.cap;
            }
            c.push_back(x);
        }
        if (Learned())
        {
            for (auto& x : c)
            {
                x.f = Features(m_table.at(x.srv), x.srv, work, c.size());
                if (g_cfg.policy == P_DQN)
                {
                    x.cost = -g_mlp.Q(x.f);
                }
            }
        }
        return c;
    }

    const Cand* Choose(std::vector<Cand>& c)
    {
        if (c.empty())
        {
            return nullptr;
        }
        auto pickRandom = [&](std::vector<const Cand*>& v) { return v[m_rand->GetInteger(0, v.size() - 1)]; };
        std::vector<const Cand*> all;
        for (const auto& x : c)
        {
            all.push_back(&x);
        }
        if (g_cfg.policy == P_RANDOM)
        {
            return pickRandom(all);
        }
#if VEC_HAVE_GYM
        if (g_cfg.policy == P_GYM)
        {
            std::vector<double> obs(OBS_LEN, 0.0);
            obs[0] = m_idx;
            obs[1] = g_tasks.size(); // id the task will get
            uint32_t k = 0;
            double rsum = 0;
            while (!g_resolved.empty() && k < MAX_RES)
            {
                obs[3 + 2 * k] = g_resolved.front().first;
                obs[4 + 2 * k] = g_resolved.front().second;
                rsum += g_resolved.front().second;
                g_resolved.pop_front();
                ++k;
            }
            obs[2] = k;
            std::vector<const Cand*> slot(G_SLOTS, nullptr);
            for (auto* x : all)
            {
                if (x->idx >= G_SLOTS)
                {
                    continue;
                }
                slot[x->idx] = x;
                uint32_t base = 3 + 2 * MAX_RES + x->idx * (1 + N_FEAT);
                obs[base] = 1.0;
                std::copy(x->f.begin(), x->f.end(), obs.begin() + base + 1);
            }
            uint32_t a = g_gym->Decide(obs, k ? static_cast<float>(rsum / k) : 0.0f);
            ++g_steps;
            if (a < G_SLOTS && slot[a])
            {
                return slot[a];
            }
            return all[0];
        }
#endif
        if (g_cfg.policy == P_P2C)
        {
            if (all.size() == 1)
            {
                return all[0];
            }
            uint32_t i = m_rand->GetInteger(0, all.size() - 1);
            uint32_t j = m_rand->GetInteger(0, all.size() - 2);
            if (j >= i)
            {
                ++j;
            }
            return all[i]->cost <= all[j]->cost ? all[i] : all[j];
        }
        double best = 1e18;
        for (auto* x : all)
        {
            best = std::min(best, x->cost);
        }
        if ((g_cfg.policy == P_ALAS || g_cfg.policy == P_ORACLE) && g_cfg.tie)
        {
            std::vector<const Cand*> near;
            double wsum = 0;
            for (auto* x : all)
            {
                if (x->cost <= best + g_cfg.margin)
                {
                    if (x->srv == m_last)
                    {
                        return x; // keep the last server unless another is cheaper by more than the margin
                    }
                    near.push_back(x);
                    wsum += x->cap;
                }
            }
            double u = m_rand->GetValue(0, wsum), acc = 0;
            for (auto* x : near)
            {
                acc += x->cap;
                if (u <= acc)
                {
                    return x;
                }
            }
            return near.back();
        }
        std::vector<const Cand*> ties;
        for (auto* x : all)
        {
            if (x->cost <= best + 1e-12)
            {
                ties.push_back(x);
            }
        }
        return pickRandom(ties);
    }

    void Generate()
    {
        double now = Simulator::Now().GetSeconds();
        m_genEvent = Simulator::Schedule(Seconds(m_exp->GetValue()), &VehicleAgent::Generate, this);
        if (!OnMap())
        {
            return;
        }
        bool counted = InWindow(now);
        double work = std::max(10.0, m_work->GetValue());
        if (counted)
        {
            ++g_stats.generated;
        }
        auto t0 = std::chrono::steady_clock::now();
        std::vector<Cand> c = Candidates(work);
        const Cand* x = Choose(c);
        if (g_cfg.policy != P_GYM)
        {
            g_decNs += std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count();
            ++g_decN;
        }
        if (!x)
        {
            if (counted)
            {
                ++g_stats.noServer;
            }
            return;
        }
        uint32_t id = g_tasks.size();
        TaskRec t;
        t.veh = m_idx;
        t.srv = x->idx;
        t.create = now;
        t.workMc = work;
        t.counted = counted;
        t.ihops = (x->idx < g_hop.size() && m_idx < g_hop[x->idx].size()) ? g_hop[x->idx][m_idx] : FAR;
        g_tasks.push_back(t);
        if (counted)
        {
            ++g_stats.sent;
            ++g_stats.decisions;
            if (m_last != 0 && x->srv != m_last)
            {
                ++g_stats.switches;
            }
            if (x->idx < MAX_S)
            {
                ++g_stats.chosen[x->idx];
                auto& b = g_stats.bins[static_cast<uint32_t>(now)];
                b.resize(MAX_S, 0);
                ++b[x->idx];
            }
        }
        m_last = x->srv;
        if ((g_cfg.policy == P_ALAS || g_cfg.policy == P_ORACLE || Learned()) && g_cfg.rel)
        {
            Simulator::Schedule(Seconds(g_cfg.deadline + 2.0), &VehicleAgent::Outcome, this, id, x->hops);
        }
        if (Learned())
        {
            Simulator::Schedule(Seconds(g_cfg.deadline + 0.001), &Resolve, id);
        }
        auto it = m_table.find(x->srv);
        if (it != m_table.end())
        {
            it->second.ownWork += work;
        }
        TaskHeader h;
        h.m_task = id;
        h.m_nParts = static_cast<uint8_t>(g_cfg.nParts);
        h.m_hops = x->hops;
        h.m_workMc = static_cast<uint32_t>(work);
        if (g_cfg.policy == P_ALAS || g_cfg.policy == P_LL)
        {
            h.m_predUs = static_cast<uint32_t>(std::min(4.0e9, x->pred * 1e6));
        }
        for (uint32_t k = 0; k < g_cfg.nParts; ++k)
        {
            h.m_part = static_cast<uint8_t>(k);
            Ptr<Packet> p = Create<Packet>(g_cfg.partSize);
            p->AddHeader(h);
            Simulator::Schedule(MilliSeconds(2 * k), &VehicleAgent::SendPart, this, p, x->srv);
        }
    }

    void SendPart(Ptr<Packet> p, uint32_t srv)
    {
        m_data->SendTo(p, 0, InetSocketAddress(Ipv4Address(srv), TASK_PORT));
        ++g_stats.partsSent;
    }

    void HandleResult(Ptr<Socket> socket)
    {
        Ptr<Packet> packet;
        Address from;
        while ((packet = socket->RecvFrom(from)))
        {
            TaskHeader h;
            packet->RemoveHeader(h);
            if (h.m_task < g_tasks.size() && g_tasks[h.m_task].resultAt < 0)
            {
                g_tasks[h.m_task].resultAt = Simulator::Now().GetSeconds();
            }
            if (h.m_task >= g_tasks.size() || !g_tasks[h.m_task].counted)
            {
                continue;
            }
            double ct = Simulator::Now().GetSeconds() - g_tasks[h.m_task].create;
            g_tasks[h.m_task].resultBack = true;
            ++g_stats.resultRx;
            g_stats.ctSum += ct;
            g_stats.ct.push_back(ct);
            if (ct <= g_cfg.deadline)
            {
                ++g_stats.onTime;
            }
        }
    }

    uint32_t m_idx{0};
    Ipv4Address m_addr, m_bcast;
    double m_rate{0.2}, m_appStart{30.0}, m_areaX{1500}, m_areaY{1500};
    uint32_t m_last{0};
    std::vector<double> m_hs = std::vector<double>(MAX_H + 1, 0.0), m_hn = std::vector<double>(MAX_H + 1, 0.0);

    /** alas: probability that a task sent over h hops gets its result back (network only, any lateness), from the
     *  vehicle's own outcomes per hop count with a prior q0^h of weight `prior`. */
    double PDeliver(uint8_t h) const
    {
        if (!g_cfg.rel)
        {
            return 1.0;
        }
        uint32_t b = std::min<uint32_t>(std::max<uint32_t>(h, 1), MAX_H);
        double p0 = std::pow(g_cfg.q0, b);
        return (m_hs[b] + g_cfg.prior * p0) / (m_hn[b] + g_cfg.prior);
    }

    void Outcome(uint32_t task, uint8_t h)
    {
        uint32_t b = std::min<uint32_t>(std::max<uint32_t>(h, 1), MAX_H);
        m_hn[b] += 1.0;
        m_hs[b] += g_tasks[task].resultBack ? 1.0 : 0.0;
    }
    std::map<uint32_t, Entry> m_table;
    std::set<std::pair<uint32_t, uint32_t>> m_seen;
    Ptr<Socket> m_ctrl, m_data, m_res;
    Ptr<UniformRandomVariable> m_rand;
    Ptr<ExponentialRandomVariable> m_exp, m_work;
    EventId m_genEvent;
};

// ---------------------------------------------------------------------------
// Ground truth and sampling
// ---------------------------------------------------------------------------

static NodeContainer g_all; // vehicles first, then RSUs
static uint32_t g_numVeh = 0, g_numSrv = 0;
static double g_range = 300.0;

static void
UpdateTruth()
{
    uint32_t n = g_all.GetN();
    std::vector<Vector> pos(n);
    for (uint32_t i = 0; i < n; ++i)
    {
        pos[i] = g_all.Get(i)->GetObject<MobilityModel>()->GetPosition();
    }
    double r2 = g_range * g_range;
    std::vector<std::vector<uint32_t>> adj(n);
    for (uint32_t i = 0; i < n; ++i)
    {
        for (uint32_t j = i + 1; j < n; ++j)
        {
            double dx = pos[i].x - pos[j].x, dy = pos[i].y - pos[j].y;
            if (dx * dx + dy * dy <= r2)
            {
                adj[i].push_back(j);
                adj[j].push_back(i);
            }
        }
    }
    g_hop.assign(g_numSrv, std::vector<uint8_t>(g_numVeh, FAR));
    for (uint32_t g = 0; g < g_numSrv; ++g)
    {
        std::vector<uint8_t> d(n, FAR);
        std::deque<uint32_t> q;
        uint32_t s = g_numVeh + g;
        d[s] = 0;
        q.push_back(s);
        while (!q.empty())
        {
            uint32_t u = q.front();
            q.pop_front();
            if (d[u] >= MAX_H + 1)
            {
                continue;
            }
            for (uint32_t v : adj[u])
            {
                if (d[v] == FAR && v < g_numVeh)
                {
                    d[v] = d[u] + 1;
                    q.push_back(v);
                }
            }
        }
        for (uint32_t i = 0; i < g_numVeh; ++i)
        {
            g_hop[g][i] = d[i];
        }
    }
    Simulator::Schedule(Seconds(1), &UpdateTruth);
}

static void
SampleBacklog()
{
    double now = Simulator::Now().GetSeconds();
    if (InWindow(now))
    {
        double mx = 0;
        for (auto& s : g_servers)
        {
            mx = std::max(mx, s->Backlog());
        }
        g_stats.maxBacklogSum += mx;
        ++g_stats.backlogSamples;
        if (mx > g_cfg.deadline)
        {
            ++g_stats.overSamples;
        }
    }
    Simulator::Schedule(MilliSeconds(500), &SampleBacklog);
}

static std::map<std::string, uint64_t> g_drops;

static void
OnIpDrop(const Ipv4Header&, Ptr<const Packet>, Ipv4L3Protocol::DropReason r, Ptr<Ipv4>, uint32_t)
{
    ++g_drops["ip" + std::to_string(int(r))];
}

static void
OnMacTxDrop(Ptr<const Packet>)
{
    ++g_drops["macTxDrop"];
}

static void
OnPhyRxDrop(Ptr<const Packet>, WifiPhyRxfailureReason r)
{
    ++g_drops["phyRx" + std::to_string(int(r))];
}

static std::vector<std::string>
Split(const std::string& s, char sep)
{
    std::vector<std::string> out;
    std::string cur;
    for (char ch : s)
    {
        if (ch == sep)
        {
            out.push_back(cur);
            cur.clear();
        }
        else
        {
            cur += ch;
        }
    }
    out.push_back(cur);
    return out;
}

// ---------------------------------------------------------------------------
// main
// ---------------------------------------------------------------------------

int
main(int argc, char* argv[])
{
    std::string policy = "nearest", mobility = "ns2", trace = "", srvPos = "", channel = "nakagami";
    std::string capMix = "1,1,1,1", alasOff = "none", label = "-";
    uint32_t numVeh = 100, numSrv = 4, advTtl = 4;
    double simTime = 300.0, areaX = 1500.0, areaY = 1500.0, range = 300.0, txPower = -1.0, shadowSigma = 8.0;
    double speedMin = 5.0, speedMax = 15.0, advInterval = 2.0, capTotal = 12000.0, rhoTotal = 0.7, taskRate = -1.0;
    double appStart = 20.0;
    std::string routing = "olsr";
    bool capPerm = true;
    double aodvArt = 3.0;
    std::string model = "";

    CommandLine cmd(__FILE__);
    cmd.AddValue("routing", "olsr | aodv", routing);
    cmd.AddValue("capPerm", "assign the capacity mix to the RSUs in a run-dependent order", capPerm);
    cmd.AddValue("aodvArt", "AODV active route timeout (s)", aodvArt);
    cmd.AddValue("policy", "nearest|random|ll|wm|p2c|alas|oracle|oracleload|dqn|gym", policy);
    cmd.AddValue("model", "dqn: Q-network weight file", model);
    cmd.AddValue("mobility", "ns2 (with --trace) | rwp", mobility);
    cmd.AddValue("trace", "ns-2 mobility trace (SUMO traceExporter)", trace);
    cmd.AddValue("label", "free text copied to the result line (map name)", label);
    cmd.AddValue("srvPos", "RSU positions x:y;x:y;...", srvPos);
    cmd.AddValue("channel", "ideal | nakagami | shadow", channel);
    cmd.AddValue("shadowSigma", "log-normal shadowing standard deviation (dB)", shadowSigma);
    cmd.AddValue("txPower", "transmit power (dBm); -1 = default of the channel", txPower);
    cmd.AddValue("numVeh", "vehicles (the number of vehicles in the trace)", numVeh);
    cmd.AddValue("numSrv", "RSUs with edge servers (at most 8)", numSrv);
    cmd.AddValue("simTime", "simulated time (s)", simTime);
    cmd.AddValue("areaX", "area width (m)", areaX);
    cmd.AddValue("areaY", "area height (m)", areaY);
    cmd.AddValue("range", "radio range cut-off (m)", range);
    cmd.AddValue("speedMin", "rwp: minimum speed (m/s)", speedMin);
    cmd.AddValue("speedMax", "rwp: maximum speed (m/s)", speedMax);
    cmd.AddValue("advInterval", "fixed advertisement interval (s)", advInterval);
    cmd.AddValue("advTtl", "advertisement TTL (hops)", advTtl);
    cmd.AddValue("capTotal", "total server capacity (megacycles/s)", capTotal);
    cmd.AddValue("capMix", "relative server capacities, comma separated", capMix);
    cmd.AddValue("rho", "offered utilisation of the total capacity (sets taskRate)", rhoTotal);
    cmd.AddValue("taskRate", "tasks per second per vehicle (overrides --rho when > 0)", taskRate);
    cmd.AddValue("workMean", "mean task work (megacycles)", g_cfg.workMean);
    cmd.AddValue("nParts", "input packets per task", g_cfg.nParts);
    cmd.AddValue("partSize", "input packet payload (bytes)", g_cfg.partSize);
    cmd.AddValue("resultSize", "result payload (bytes)", g_cfg.resultSize);
    cmd.AddValue("deadline", "task deadline (s)", g_cfg.deadline);
    cmd.AddValue("hopMs", "upload time per hop in the estimates (ms)", g_cfg.hopMs);
    cmd.AddValue("wA", "wm: hop weight", g_cfg.wA);
    cmd.AddValue("wB", "wm: backlog weight (x10 per s)", g_cfg.wB);
    cmd.AddValue("margin", "alas: margin (s)", g_cfg.margin);
    cmd.AddValue("theta", "alas: drift threshold (s)", g_cfg.theta);
    cmd.AddValue("tMin", "alas: shortest interval (s)", g_cfg.tMin);
    cmd.AddValue("tMax", "alas: longest interval (s)", g_cfg.tMax);
    cmd.AddValue("alasOff", "alas ablation: age,adapt,tie,rel | none", alasOff);
    cmd.AddValue("q0", "alas: prior per-hop delivery probability", g_cfg.q0);
    cmd.AddValue("prior", "alas: prior weight (pseudo-tasks)", g_cfg.prior);
    cmd.AddValue("appStart", "first task time (s); statistics from appStart + 10 s", appStart);
    cmd.Parse(argc, argv);

    g_run = RngSeedManager::GetRun();
    numSrv = std::max<uint32_t>(1, std::min(numSrv, MAX_S));
    std::map<std::string, Policy> pmap = {{"nearest", P_NEAREST}, {"random", P_RANDOM}, {"ll", P_LL}, {"wm", P_WM},
                                          {"p2c", P_P2C},         {"alas", P_ALAS},     {"oracle", P_ORACLE},
                                          {"oracleload", P_ORACLE_LOAD}, {"dqn", P_DQN}, {"gym", P_GYM}};
    if (!pmap.count(policy))
    {
        std::cerr << "unknown policy " << policy << std::endl;
        return 1;
    }
    g_cfg.policy = pmap[policy];
    g_cfg.adaptive = g_cfg.policy == P_ALAS || g_cfg.policy == P_DQN || g_cfg.policy == P_GYM;
    if (alasOff == "none")
    {
        alasOff.clear();
    }
    for (const std::string& k : Split(alasOff, ','))
    {
        if (k == "age")
            g_cfg.age = false;
        else if (k == "adapt")
            g_cfg.adaptive = false;
        else if (k == "tie")
            g_cfg.tie = false;
        else if (k == "rel")
            g_cfg.rel = false;
        else if (!k.empty())
        {
            std::cerr << "unknown alas part " << k << std::endl;
            return 1;
        }
    }
    if (g_cfg.policy == P_DQN && (!g_mlp.Load(model) || g_mlp.Inputs() != N_FEAT || g_mlp.Outputs() != 1))
    {
        std::cerr << "cannot load a " << N_FEAT << "-input Q-network from '" << model << "'" << std::endl;
        return 1;
    }
#if VEC_HAVE_GYM
    if (g_cfg.policy == P_GYM)
    {
        g_gym = CreateObject<VecGymEnv>(); // must exist before the simulation starts
    }
#else
    if (g_cfg.policy == P_GYM)
    {
        std::cerr << "policy gym needs the ns3-ai module" << std::endl;
        return 1;
    }
#endif
    if (channel != "ideal" && channel != "nakagami" && channel != "shadow")
    {
        std::cerr << "unknown channel " << channel << std::endl;
        return 1;
    }
    if (mobility == "ns2" && trace.empty())
    {
        std::cerr << "--mobility=ns2 needs --trace" << std::endl;
        return 1;
    }
    g_range = range;
    g_horizon = advTtl;
    g_numVeh = numVeh;
    g_numSrv = numSrv;
    g_measureFrom = appStart + 10.0;
    g_measureTo = simTime - 10.0;

    std::vector<double> mix;
    for (const std::string& m : Split(capMix, ','))
    {
        mix.push_back(std::stod(m));
    }
    double mixSum = 0;
    for (uint32_t g = 0; g < numSrv; ++g)
    {
        mixSum += mix[std::min<size_t>(g, mix.size() - 1)];
    }
    if (capPerm && mix.size() >= numSrv)
    {
        // assign the capacity mix to the RSUs in a run-dependent order, so that the busy district does not always
        // get the same server (the imbalance is not built into the scenario)
        Ptr<UniformRandomVariable> u = CreateObject<UniformRandomVariable>();
        u->SetStream(9001);
        for (uint32_t i = numSrv - 1; i > 0; --i)
        {
            std::swap(mix[i], mix[u->GetInteger(0, i)]);
        }
    }
    if (taskRate <= 0)
    {
        taskRate = rhoTotal * capTotal / (numVeh * g_cfg.workMean);
    }

    NodeContainer veh, rsu;
    veh.Create(numVeh);
    rsu.Create(numSrv);
    NodeContainer wifiNodes(veh, rsu);
    g_all = wifiNodes;

    WifiHelper wifi;
    wifi.SetStandard(WIFI_STANDARD_80211p);
    wifi.SetRemoteStationManager("ns3::ConstantRateWifiManager", "DataMode", StringValue("OfdmRate6MbpsBW10MHz"),
                                 "ControlMode", StringValue("OfdmRate3MbpsBW10MHz"), "NonUnicastMode",
                                 StringValue("OfdmRate3MbpsBW10MHz"));
    double freq = 5.9e9;
    YansWifiChannelHelper chan;
    chan.SetPropagationDelay("ns3::ConstantSpeedPropagationDelayModel");
    chan.AddPropagationLoss("ns3::FriisPropagationLossModel", "Frequency", DoubleValue(freq));
    if (channel == "nakagami")
    {
        chan.AddPropagationLoss("ns3::NakagamiPropagationLossModel", "Distance1", DoubleValue(80.0), "Distance2",
                                DoubleValue(200.0), "m0", DoubleValue(3.0), "m1", DoubleValue(1.5), "m2",
                                DoubleValue(1.0));
    }
    else if (channel == "shadow")
    {
        std::ostringstream v;
        v << "ns3::NormalRandomVariable[Mean=0.0|Variance=" << shadowSigma * shadowSigma
          << "|Bound=" << 3 * shadowSigma << "]";
        chan.AddPropagationLoss("ns3::RandomPropagationLossModel", "Variable", StringValue(v.str()));
    }
    chan.AddPropagationLoss("ns3::RangePropagationLossModel", "MaxRange", DoubleValue(range));
    YansWifiPhyHelper phy;
    phy.SetChannel(chan.Create());
    phy.Set("ChannelSettings", StringValue("{172, 10, BAND_5GHZ, 0}"));
    if (txPower < 0)
    {
        // Friis loss at 300 m and 5.9 GHz is 97.4 dB; preamble detection needs -82 dBm, so 18.4 dBm leaves 3 dB of
        // margin at the range edge on the fading channels; 25 dBm on the ideal channel (the cut-off decides).
        txPower = channel == "ideal" ? 25.0 : 18.4;
    }
    phy.Set("TxPowerStart", DoubleValue(txPower));
    phy.Set("TxPowerEnd", DoubleValue(txPower));
    WifiMacHelper mac;
    mac.SetType("ns3::AdhocWifiMac");
    NetDeviceContainer dev = wifi.Install(phy, mac, wifiNodes);

    if (mobility == "ns2")
    {
        Ns2MobilityHelper ns2(trace);
        ns2.Install(veh.Begin(), veh.End());
        speedMin = speedMax = -1;
    }
    else
    {
        mobility = "rwp";
        std::ostringstream xs, ys, ss;
        xs << "ns3::UniformRandomVariable[Min=0|Max=" << areaX << "]";
        ys << "ns3::UniformRandomVariable[Min=0|Max=" << areaY << "]";
        ss << "ns3::UniformRandomVariable[Min=" << speedMin << "|Max=" << speedMax << "]";
        Ptr<RandomRectanglePositionAllocator> alloc = CreateObject<RandomRectanglePositionAllocator>();
        alloc->SetAttribute("X", StringValue(xs.str()));
        alloc->SetAttribute("Y", StringValue(ys.str()));
        MobilityHelper mh;
        mh.SetPositionAllocator(alloc);
        mh.SetMobilityModel("ns3::RandomWaypointMobilityModel", "Speed", StringValue(ss.str()), "Pause",
                            StringValue("ns3::ConstantRandomVariable[Constant=0]"), "PositionAllocator",
                            PointerValue(alloc));
        mh.Install(veh);
    }
    {
        MobilityHelper mh;
        Ptr<ListPositionAllocator> pa = CreateObject<ListPositionAllocator>();
        std::vector<std::string> sp = srvPos.empty() ? std::vector<std::string>() : Split(srvPos, ';');
        for (uint32_t g = 0; g < numSrv; ++g)
        {
            if (g < sp.size())
            {
                std::vector<std::string> xy = Split(sp[g], ':');
                pa->Add(Vector(std::stod(xy.at(0)), std::stod(xy.at(1)), 0.0));
            }
            else
            {
                pa->Add(Vector(areaX * (g % 2 ? 0.75 : 0.25), areaY * ((g / 2) % 2 ? 0.75 : 0.25), 0.0));
            }
        }
        mh.SetPositionAllocator(pa);
        mh.SetMobilityModel("ns3::ConstantPositionMobilityModel");
        mh.Install(rsu);
    }

    AodvHelper aodv;
    aodv.Set("ActiveRouteTimeout", TimeValue(Seconds(aodvArt)));
    OlsrHelper olsr;
    InternetStackHelper stack;
    if (routing == "aodv")
    {
        stack.SetRoutingHelper(aodv);
    }
    else
    {
        routing = "olsr";
        stack.SetRoutingHelper(olsr);
    }
    stack.Install(wifiNodes);
    Ipv4AddressHelper ip;
    ip.SetBase("10.1.0.0", "255.255.0.0");
    Ipv4InterfaceContainer ifc = ip.Assign(dev);
    Ipv4Address bcast("255.255.255.255"); // limited broadcast: sent on the Wi-Fi interface without a route (works with OLSR)
    g_vehAddr.resize(numVeh);
    for (uint32_t i = 0; i < numVeh; ++i)
    {
        g_vehAddr[i] = ifc.GetAddress(i).Get();
    }
    ServerAgent::m_vehAddr = &VehAddr;

    std::vector<double> caps;
    for (uint32_t g = 0; g < numSrv; ++g)
    {
        double cap = capTotal * mix[std::min<size_t>(g, mix.size() - 1)] / mixSum;
        caps.push_back(cap);
        Ptr<ServerAgent> s = CreateObject<ServerAgent>();
        s->Setup(g, ifc.GetAddress(numVeh + g), bcast, cap, advInterval, static_cast<uint8_t>(advTtl),
                 g_cfg.policy != P_ORACLE && g_cfg.policy != P_ORACLE_LOAD);
        rsu.Get(g)->AddApplication(s);
        s->SetStartTime(Seconds(1.0));
        s->SetStopTime(Seconds(simTime));
        g_servers.push_back(s);
        g_srvIndex[ifc.GetAddress(numVeh + g).Get()] = g;
    }
    for (uint32_t i = 0; i < numVeh; ++i)
    {
        Ptr<VehicleAgent> v = CreateObject<VehicleAgent>();
        v->Setup(i, ifc.GetAddress(i), bcast, taskRate, appStart, areaX, areaY);
        veh.Get(i)->AddApplication(v);
        v->SetStartTime(Seconds(1.0));
        v->SetStopTime(Seconds(simTime - 1.0));
    }
    if (std::getenv("VEC_DEBUG"))
    {
        Config::ConnectWithoutContext("/NodeList/*/$ns3::Ipv4L3Protocol/Drop", MakeCallback(&OnIpDrop));
        Config::ConnectWithoutContext("/NodeList/*/DeviceList/*/$ns3::WifiNetDevice/Mac/MacTxDrop",
                                      MakeCallback(&OnMacTxDrop));
    }
    Simulator::Schedule(Seconds(0.5), &UpdateTruth);
    Simulator::Schedule(Seconds(g_measureFrom), &SampleBacklog);

    Simulator::Stop(Seconds(simTime));
    Simulator::Run();

    // ---- results ----
    double span = g_measureTo - g_measureFrom;
    uint64_t gen = g_stats.generated;
    auto pct = [&](uint64_t a) { return gen ? 100.0 * a / gen : 0.0; };
    std::vector<double> ct = g_stats.ct;
    std::sort(ct.begin(), ct.end());
    double p95 = ct.empty() ? 0.0 : ct[std::min<size_t>(ct.size() - 1, static_cast<size_t>(0.95 * ct.size()))];
    double mean = g_stats.resultRx ? g_stats.ctSum / g_stats.resultRx : 0.0;
    // capacity-weighted fairness of utilisation (Jain)
    double s1 = 0, s2 = 0;
    std::vector<double> util;
    for (uint32_t g = 0; g < numSrv; ++g)
    {
        double u = g_servers[g]->BusySeconds() / span;
        util.push_back(u);
        s1 += u;
        s2 += u * u;
    }
    double jain = s2 > 0 ? s1 * s1 / (numSrv * s2) : 0.0;
    // herding: mean over 1-s bins (>= 5 decisions) of the largest share of decisions to one server
    double herd = 0;
    uint32_t nb = 0;
    for (const auto& kv : g_stats.bins)
    {
        uint32_t tot = 0, mx = 0;
        for (uint32_t c : kv.second)
        {
            tot += c;
            mx = std::max(mx, c);
        }
        if (tot >= 5)
        {
            herd += double(mx) / tot;
            ++nb;
        }
    }
    herd = nb ? herd / nb : 0.0;
    uint32_t hdrB = 20 + 8 + AdvHeader().GetSerializedSize(); // IP + UDP + header
    uint64_t advPkts = g_stats.advSent + g_stats.advFwd;
    std::ostringstream hdr, r;
    hdr << "RESULTHDR,policy,routing,label,mobility,channel,shadowSigma,txPower,numVeh,numSrv,capTotal,capMix,rho,taskRate,"
           "workMean,nParts,deadline,advInterval,advTtl,wA,wB,hopMs,margin,theta,tMin,tMax,alasOff,simTime,run,"
           "generated,noServer,sent,arrived,expired,served,resultRx,onTime,onTimePct,lostUpload,lostResult,"
           "ctMeanMs,ctP95Ms,advSent,advFwd,advPkts,advKBps,advPerTask,partsSent,partsRx,switches,decisions,"
           "herd,jain,maxBacklogMs,overPct,predMaeMs,predBiasMs,predN";
    r << "RESULT," << policy << ',' << routing << ',' << label << ',' << mobility << ',' << channel << ',' << shadowSigma << ','
      << txPower << ',' << numVeh << ',' << numSrv << ',' << capTotal << ',' << [&] {
             std::string m = capMix;
             std::replace(m.begin(), m.end(), ',', ':');
             return m;
         }() << ',' << rhoTotal
      << ',' << taskRate << ',' << g_cfg.workMean << ',' << g_cfg.nParts << ',' << g_cfg.deadline << ','
      << advInterval << ',' << advTtl << ',' << g_cfg.wA << ',' << g_cfg.wB << ',' << g_cfg.hopMs << ','
      << g_cfg.margin << ',' << g_cfg.theta << ',' << g_cfg.tMin << ',' << g_cfg.tMax << ','
      << (alasOff.empty() ? std::string("none") : [&] {
             std::string m = alasOff;
             std::replace(m.begin(), m.end(), ',', '+');
             return m;
         }())
      << ',' << simTime << ',' << g_run << ',' << gen << ',' << g_stats.noServer << ',' << g_stats.sent << ','
      << g_stats.arrived << ',' << g_stats.expired << ',' << g_stats.served << ',' << g_stats.resultRx << ','
      << g_stats.onTime << ',' << pct(g_stats.onTime) << ',' << (g_stats.sent - g_stats.arrived) << ','
      << (g_stats.served - std::min(g_stats.served, g_stats.resultRx)) << ',' << 1000.0 * mean << ','
      << 1000.0 * p95 << ',' << g_stats.advSent << ',' << g_stats.advFwd << ',' << advPkts << ','
      << advPkts * hdrB / 1000.0 / span << ',' << (g_stats.resultRx ? double(advPkts) / g_stats.resultRx : 0.0)
      << ',' << g_stats.partsSent << ',' << g_stats.partsRx << ',' << g_stats.switches << ',' << g_stats.decisions
      << ',' << herd << ',' << jain << ','
      << (g_stats.backlogSamples ? 1000.0 * g_stats.maxBacklogSum / g_stats.backlogSamples : 0.0) << ','
      << (g_stats.backlogSamples ? 100.0 * g_stats.overSamples / g_stats.backlogSamples : 0.0) << ','
      << (g_stats.predN ? 1000.0 * g_stats.predErrSum / g_stats.predN : 0.0) << ','
      << (g_stats.predN ? 1000.0 * g_stats.predBias / g_stats.predN : 0.0) << ',' << g_stats.predN;
    for (uint32_t g = 0; g < 4; ++g)
    {
        hdr << ",cap" << g;
        r << ',' << (g < numSrv ? caps[g] : 0.0);
    }
    for (uint32_t g = 0; g < 4; ++g)
    {
        hdr << ",share" << g << ",util" << g;
        r << ',' << (g < numSrv && g_stats.decisions ? g_stats.chosen[g] / double(g_stats.decisions) : 0.0) << ','
          << (g < numSrv ? util[g] : 0.0);
    }
    std::cout << hdr.str() << std::endl << r.str() << std::endl;
    {
        // diagnostics: upload arrival by ideal hop distance at creation (0 = RSU itself, 255 = unreachable)
        std::map<uint32_t, std::pair<uint32_t, uint32_t>> byHop;
        for (const auto& t : g_tasks)
        {
            if (t.counted)
            {
                auto& b = byHop[t.ihops];
                ++b.first;
                b.second += t.arrived;
            }
        }
        std::cout << "DROPS";
        for (const auto& kv : g_drops)
        {
            std::cout << ',' << kv.first << ':' << kv.second;
        }
        std::cout << std::endl << "UPLOADBYHOP";
        for (const auto& kv : byHop)
        {
            std::cout << ',' << kv.first << ':' << kv.second.second << '/' << kv.second.first;
        }
        std::cout << std::endl;
    }
    std::cout << "DECISION,us," << (g_decN ? g_decNs / 1000.0 / g_decN : 0.0) << ",n," << g_decN << std::endl;
    if (Learned())
    {
        std::cout << "LEARN,model," << (model.empty() ? std::string("-") : model) << ",steps," << g_steps
                  << ",resolved," << g_resolvedN << ",onTimeAll," << (g_resolvedN ? double(g_resolvedOn) / g_resolvedN : 0.0)
                  << std::endl;
    }
#if VEC_HAVE_GYM
    if (g_gym)
    {
        g_gym->NotifySimulationEnd();
    }
#endif
    Simulator::Destroy();
    return 0;
}
