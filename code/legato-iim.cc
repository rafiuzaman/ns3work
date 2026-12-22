/*
 * legato-iim.cc -- Paper 18: LEGATO, learned gateway selection for load balancing in an Integrated
 * Internet-MANET with heterogeneous gateways (ns-3.48, unmodified AODV; optional ns3-ai Gym).
 *
 * Network: N mobile nodes (RWP, RD or GM) and G static gateways on the ground. Each gateway reaches
 * the Internet host over its own backhaul (point-to-point link with its own rate, delay, drop-tail
 * queue and packet loss), so the gateways differ in what they can carry. Hybrid gateway discovery:
 * advertisements within advTtl hops every advInterval s, solicitations when no entry is valid. A
 * source tunnels its CBR packets to the chosen gateway over AODV (application-level relay).
 *
 * Gateway advertisements carry the load fields of WLB-AODV / Mod-WLB-AODV (Zaman et al.): the
 * gateway's interface (backhaul) queue length, which every forwarder increases by its own interface
 * queue length (AIQL); the number of nodes registered with the gateway (NN); the origination time
 * (latency). They also carry the backhaul rate and its utilisation over the last second.
 *
 * Gateway selection policies (every source decides at start-up, every decInterval s, and whenever its
 * gateway entry lapses):
 *   minhop    : fewest hops; the current gateway is kept unless another is strictly closer (AODV+,
 *               as in Hamidian's ns-2 code)
 *   wlb       : WLB-AODV metric a*HC + b*AIQL + c*NN, raw terms, a/b/c = 0.5/0.25/0.25 (original ns-2 code)
 *   modwlb    : Mod-WLB-AODV a*HC + b*AIQL + c*NN + d*Latency(s), 0.2/0.1/0.1/0.6 (original ns-2 code)
 *   tuned     : wlb/modwlb metric with weights given on the command line (grid-searched offline)
 *   leastload : smallest gateway queue, then fewest registered nodes, then fewest hops
 *   residual  : largest residual backhaul capacity per registered node, rate*(1-util)/(NN+1)
 *   random    : a random valid gateway, kept while valid
 *   gym       : decisions from a Python agent through the ns3-ai Gym interface (training)
 *   legato    : a trained candidate-scoring Q-network, evaluated inline (no Python); DRL-GS in the paper
 *   fbwlb     : tuned metric + (wE*10*(1-reported delivery ratio) + wF*reported delay/100 ms), the feedback
 *               term fading out linearly over 30 s of report age (feedback heuristic)
 *   ucb       : discounted UCB1 bandit over the valid gateways, reward from the delivery reports (a gateway
 *               keeps the traffic until its first sample; no report for ucbWait s = sample 0)
 * gym, legato, fbwlb and ucb also receive end-to-end delivery reports: once per second the Internet host reports,
 * per (source, gateway), the cumulative packets received and their delay sum; the gateway relays the
 * report to the source. This is the only way to see backhaul loss, which no gateway can observe.
 *
 * --bhEvent=t:g:rate:loss changes gateway g's backhaul at time t (e.g. 150:0:128kbps:0.1).
 */

#include "ns3/aodv-module.h"
#include "ns3/applications-module.h"
#include "ns3/core-module.h"
#include "ns3/internet-module.h"
#include "ns3/ipv4-list-routing.h"
#include "ns3/mobility-module.h"
#include "ns3/network-module.h"
#include "ns3/point-to-point-module.h"
#include "ns3/traffic-control-module.h"
#include "ns3/wifi-module.h"

#if __has_include("ns3/ai-module.h")
#include "ns3/ai-module.h"
#define LEGATO_HAVE_GYM 1
#else
#define LEGATO_HAVE_GYM 0
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#ifdef NS_LOG_UNCOND
#undef NS_LOG_UNCOND
#endif
#define NS_LOG_UNCOND(msg)                                                                         \
    do                                                                                             \
    {                                                                                              \
        std::cout << msg << std::endl;                                                             \
    } while (false)

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("LegatoIim");

static const uint16_t GW_CTRL_PORT = 6543;
static const uint16_t GW_RELAY_PORT = 6544;
static const uint16_t GW_FB_PORT = 6545;   // Internet host -> gateway: delivery reports
static const uint16_t NODE_FB_PORT = 6546; // gateway -> source: delivery reports
static const uint16_t SINK_PORT = 9;

static const uint32_t MAX_GW = 4; // candidate slots in the learned policy's observation
static const uint32_t N_FEAT = 14;
[[maybe_unused]] static const char* FEAT_NAMES = "hops,aiql,gwQ,gwUtil,nReg,bhMbps,latMs,age,isCur,fbRatio,fbDelayMs,"
                                "fbAge,ownQ,nValid";

enum GwMsgType : uint8_t
{
    GW_ADV = 1,
    GW_SOL = 2
};

enum Policy
{
    P_MINHOP,
    P_WLB,
    P_MODWLB,
    P_TUNED,
    P_LEASTLOAD,
    P_RESIDUAL,
    P_RANDOM,
    P_GYM,
    P_LEGATO,
    P_FBWLB, // tuned metric + end-to-end delivery feedback (same information as the learned policy)
    P_UCB    // discounted UCB bandit over the valid gateways, driven by the delivery feedback
};

struct LegatoConfig
{
    Policy policy = P_MINHOP;
    double wA = 1.0 / 3, wB = 1.0 / 3, wC = 1.0 / 3, wD = 0.0; // metric weights (HC, AIQL, NN, latency)
    // the metric terms are used raw, as in the original ns-2 WLB-AODV code: hops, packets, nodes, seconds
    double hcNorm = 1.0, aiqlNorm = 1.0, latNorm = 1000.0;
    uint32_t numSources = 10;
    bool feedback = false;
    // reward (training only): per decision interval of a source,
    //   delivered fraction - rwDelay * min(1, mean delay / 1 s) - rwSwitch * [switched] + rwNet * network PDR
    double rwDelay = 0.2, rwSwitch = 0.05, rwNet = 0.5;
    // fbwlb: metric + wE * 10 * (1 - reported delivery ratio) + wF * reported delay / 100 ms
    double wE = 1.0, wF = 0.0;
    // ucb: discounted UCB1 (discount per decision epoch, exploration constant)
    double ucbGamma = 0.95, ucbC = 0.1, ucbWait = 6.0;
    uint32_t clipValid = 0; // 0 = off
    uint32_t fixValid = 0; // 0 = off
    std::string decLog; // empty = off
    std::vector<bool> featMask = std::vector<bool>(14, false); // ablation: features forced to 0
};
static LegatoConfig g_cfg;

struct Stats
{
    uint64_t offered = 0, sent = 0, relayed = 0, received = 0, noGw = 0;
    uint64_t advSent = 0, advFwd = 0, solSent = 0, solFwd = 0, advReplies = 0;
    uint64_t fbSent = 0, fbRelayed = 0, fbRecv = 0;
    uint64_t bhDrops = 0, bhLoss = 0;
    uint64_t gwSwitches = 0, decisions = 0;
    uint64_t infNs = 0, infCount = 0; // wall-clock cost of the learned policy's decisions
    Time delaySum = Seconds(0);
    std::vector<uint64_t> relayedBy = std::vector<uint64_t>(MAX_GW, 0);
};
static Stats g_stats;
static uint32_t g_run = 0;

/** Ground truth per source (training reward and statistics; never observed by the policy). */
struct SrcTruth
{
    uint64_t sent = 0, recv = 0;
    double delaySum = 0;
};
static std::vector<SrcTruth> g_truth;

static std::map<uint32_t, uint32_t> g_gwIndex; // gateway Wi-Fi address -> gateway index

// ---------------------------------------------------------------------------
// Small MLP read from a text file (as in Paper 2): sizes; W, b per layer; input means; input sds.
// Hidden layers tanh, output linear (a Q-value per candidate).
// ---------------------------------------------------------------------------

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

// ---------------------------------------------------------------------------
// Gym environment: one step per gateway decision of any source (one shared policy).
// Observation: [source id, then for each of MAX_GW slots: valid flag + N_FEAT features].
// Action: the slot (gateway index). The reward sent with a step belongs to the previous decision of
// the same source (the agent pairs them by the source id).
// ---------------------------------------------------------------------------

static const uint32_t OBS_LEN = 1 + MAX_GW * (1 + N_FEAT);

#if LEGATO_HAVE_GYM
class LegatoGymEnv : public OpenGymEnv
{
  public:
    LegatoGymEnv()
    {
        SetOpenGymInterface(OpenGymInterface::Get());
    }

    static TypeId GetTypeId()
    {
        static TypeId tid =
            TypeId("ns3::LegatoGymEnv").SetParent<OpenGymEnv>().AddConstructor<LegatoGymEnv>();
        return tid;
    }

    Ptr<OpenGymSpace> GetActionSpace() override
    {
        return CreateObject<OpenGymDiscreteSpace>(MAX_GW);
    }

    Ptr<OpenGymSpace> GetObservationSpace() override
    {
        std::vector<uint32_t> shape = {OBS_LEN};
        return CreateObject<OpenGymBoxSpace>(-1e6, 1e6, shape, TypeNameGet<float>());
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

static Ptr<LegatoGymEnv> g_gym;
#endif
static uint64_t g_steps = 0;
static double g_rewardSum = 0;

// ---------------------------------------------------------------------------
// Headers
// ---------------------------------------------------------------------------

class GwMsgHeader : public Header
{
  public:
    static TypeId GetTypeId()
    {
        static TypeId tid =
            TypeId("LegatoGwMsgHeader").SetParent<Header>().AddConstructor<GwMsgHeader>();
        return tid;
    }

    TypeId GetInstanceTypeId() const override
    {
        return GetTypeId();
    }

    uint32_t GetSerializedSize() const override
    {
        return 1 + 4 + 4 + 4 + 1 + 1 + 2 + 2 + 2 + 2 + 4 + 8;
    }

    void Serialize(Buffer::Iterator s) const override
    {
        s.WriteU8(m_type);
        s.WriteHtonU32(m_gw);
        s.WriteHtonU32(m_origin);
        s.WriteHtonU32(m_seq);
        s.WriteU8(m_hops);
        s.WriteU8(m_ttl);
        s.WriteHtonU16(m_aiql);
        s.WriteHtonU16(m_gwQ);
        s.WriteHtonU16(m_util);
        s.WriteHtonU16(m_nReg);
        s.WriteHtonU32(m_bhKbps);
        s.WriteHtonU64(m_timeNs);
    }

    uint32_t Deserialize(Buffer::Iterator s) override
    {
        m_type = s.ReadU8();
        m_gw = s.ReadNtohU32();
        m_origin = s.ReadNtohU32();
        m_seq = s.ReadNtohU32();
        m_hops = s.ReadU8();
        m_ttl = s.ReadU8();
        m_aiql = s.ReadNtohU16();
        m_gwQ = s.ReadNtohU16();
        m_util = s.ReadNtohU16();
        m_nReg = s.ReadNtohU16();
        m_bhKbps = s.ReadNtohU32();
        m_timeNs = s.ReadNtohU64();
        return GetSerializedSize();
    }

    void Print(std::ostream& os) const override
    {
        os << (m_type == GW_ADV ? "ADV" : "SOL") << " gw=" << Ipv4Address(m_gw) << " seq=" << m_seq;
    }

    uint8_t m_type{GW_ADV};
    uint32_t m_gw{0};
    uint32_t m_origin{0};
    uint32_t m_seq{0};
    uint8_t m_hops{0};
    uint8_t m_ttl{0};
    uint16_t m_aiql{0};   // gateway queue + interface queues of the forwarders (packets)
    uint16_t m_gwQ{0};    // gateway backhaul queue (packets)
    uint16_t m_util{0};   // backhaul utilisation over the last second (per mille)
    uint16_t m_nReg{0};   // sources that used the gateway in the last 5 s
    uint32_t m_bhKbps{0}; // backhaul rate
    uint64_t m_timeNs{0}; // origination time (latency)
};

class DataTagHeader : public Header
{
  public:
    static TypeId GetTypeId()
    {
        static TypeId tid =
            TypeId("LegatoDataTagHeader").SetParent<Header>().AddConstructor<DataTagHeader>();
        return tid;
    }

    TypeId GetInstanceTypeId() const override
    {
        return GetTypeId();
    }

    uint32_t GetSerializedSize() const override
    {
        return 4 + 4 + 8 + 4;
    }

    void Serialize(Buffer::Iterator s) const override
    {
        s.WriteHtonU32(m_src);
        s.WriteHtonU32(m_seq);
        s.WriteHtonU64(m_sendNs);
        s.WriteHtonU32(m_via);
    }

    uint32_t Deserialize(Buffer::Iterator s) override
    {
        m_src = s.ReadNtohU32();
        m_seq = s.ReadNtohU32();
        m_sendNs = s.ReadNtohU64();
        m_via = s.ReadNtohU32();
        return GetSerializedSize();
    }

    void Print(std::ostream& os) const override
    {
        os << "src=" << m_src << " seq=" << m_seq;
    }

    uint32_t m_src{0};
    uint32_t m_seq{0};
    uint64_t m_sendNs{0};
    uint32_t m_via{0};
};

/** Delivery report: cumulative packets of source `src` received at the Internet host via `via`. */
class FbHeader : public Header
{
  public:
    static TypeId GetTypeId()
    {
        static TypeId tid = TypeId("LegatoFbHeader").SetParent<Header>().AddConstructor<FbHeader>();
        return tid;
    }

    TypeId GetInstanceTypeId() const override
    {
        return GetTypeId();
    }

    uint32_t GetSerializedSize() const override
    {
        return 4 + 4 + 4 + 8;
    }

    void Serialize(Buffer::Iterator s) const override
    {
        s.WriteHtonU32(m_srcAddr);
        s.WriteHtonU32(m_via);
        s.WriteHtonU32(m_rx);
        s.WriteHtonU64(m_delayUs);
    }

    uint32_t Deserialize(Buffer::Iterator s) override
    {
        m_srcAddr = s.ReadNtohU32();
        m_via = s.ReadNtohU32();
        m_rx = s.ReadNtohU32();
        m_delayUs = s.ReadNtohU64();
        return GetSerializedSize();
    }

    void Print(std::ostream& os) const override
    {
        os << "fb src=" << Ipv4Address(m_srcAddr) << " rx=" << m_rx;
    }

    uint32_t m_srcAddr{0};
    uint32_t m_via{0};
    uint32_t m_rx{0};
    uint64_t m_delayUs{0};
};

static uint32_t
WifiQueueLen(Ptr<Node> node)
{
    for (uint32_t i = 0; i < node->GetNDevices(); ++i)
    {
        Ptr<WifiNetDevice> d = DynamicCast<WifiNetDevice>(node->GetDevice(i));
        if (d)
        {
            Ptr<Txop> txop = d->GetMac()->GetTxop();
            return txop ? txop->GetWifiMacQueue()->GetNPackets() : 0;
        }
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Gateway: advertises its load, answers solicitations, relays data and delivery reports
// ---------------------------------------------------------------------------

class GatewayAgent : public Application
{
  public:
    static TypeId GetTypeId()
    {
        static TypeId tid =
            TypeId("LegatoGatewayAgent").SetParent<Application>().AddConstructor<GatewayAgent>();
        return tid;
    }

    void Setup(uint32_t gIdx, Ipv4Address wifiAddr, Ipv4Address bcast, Ipv4Address internet,
               Ptr<PointToPointNetDevice> bh, Time advInterval, uint8_t advTtl)
    {
        m_g = gIdx;
        m_addr = wifiAddr;
        m_bcast = bcast;
        m_internet = internet;
        m_bh = bh;
        m_advInterval = advInterval;
        m_advTtl = advTtl;
    }

  private:
    void StartApplication() override
    {
        m_ctrl = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
        m_ctrl->SetAllowBroadcast(true);
        m_ctrl->Bind(InetSocketAddress(Ipv4Address::GetAny(), GW_CTRL_PORT));
        m_ctrl->SetRecvCallback(MakeCallback(&GatewayAgent::HandleCtrl, this));
        m_relay = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
        m_relay->Bind(InetSocketAddress(Ipv4Address::GetAny(), GW_RELAY_PORT));
        m_relay->SetRecvCallback(MakeCallback(&GatewayAgent::HandleRelay, this));
        m_fb = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
        m_fb->Bind(InetSocketAddress(Ipv4Address::GetAny(), GW_FB_PORT));
        m_fb->SetRecvCallback(MakeCallback(&GatewayAgent::HandleFb, this));
        m_out = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
        m_out->Connect(InetSocketAddress(m_internet, SINK_PORT));
        m_back = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
        m_rand = CreateObject<UniformRandomVariable>();
        m_advEvent = Simulator::Schedule(MilliSeconds(m_rand->GetInteger(0, 500)),
                                         &GatewayAgent::Advertise,
                                         this);
        m_utilEvent = Simulator::Schedule(Seconds(1), &GatewayAgent::UpdateUtil, this);
    }

    void StopApplication() override
    {
        Simulator::Cancel(m_advEvent);
        Simulator::Cancel(m_utilEvent);
        for (auto s : {m_ctrl, m_relay, m_fb, m_out, m_back})
        {
            if (s)
            {
                s->Close();
            }
        }
    }

    uint32_t RateKbps() const
    {
        DataRateValue v;
        m_bh->GetAttribute("DataRate", v);
        return static_cast<uint32_t>(v.Get().GetBitRate() / 1000);
    }

    void UpdateUtil()
    {
        double cap = std::max(1.0, RateKbps() * 1000.0);
        double inst = std::min(1.0, m_bytes * 8.0 / cap);
        m_util = 0.5 * m_util + 0.5 * inst;
        m_bytes = 0;
        m_utilEvent = Simulator::Schedule(Seconds(1), &GatewayAgent::UpdateUtil, this);
    }

    uint16_t NReg()
    {
        Time cut = Simulator::Now() - Seconds(5);
        uint16_t n = 0;
        for (auto it = m_users.begin(); it != m_users.end();)
        {
            if (it->second < cut)
            {
                it = m_users.erase(it);
            }
            else
            {
                ++n;
                ++it;
            }
        }
        return n;
    }

    GwMsgHeader MakeAdv(uint8_t hops, uint8_t ttl)
    {
        GwMsgHeader h;
        h.m_type = GW_ADV;
        h.m_gw = m_addr.Get();
        h.m_origin = m_addr.Get();
        h.m_seq = ++m_seq;
        h.m_hops = hops;
        h.m_ttl = ttl;
        uint32_t q = m_bh->GetQueue()->GetNPackets();
        h.m_gwQ = static_cast<uint16_t>(std::min<uint32_t>(q, 65535));
        h.m_aiql = h.m_gwQ;
        h.m_util = static_cast<uint16_t>(std::lround(1000 * m_util));
        h.m_nReg = NReg();
        h.m_bhKbps = RateKbps();
        h.m_timeNs = Simulator::Now().GetNanoSeconds();
        return h;
    }

    void Advertise()
    {
        Ptr<Packet> p = Create<Packet>();
        p->AddHeader(MakeAdv(0, m_advTtl));
        m_ctrl->SendTo(p, 0, InetSocketAddress(m_bcast, GW_CTRL_PORT));
        ++g_stats.advSent;
        Time next = m_advInterval + MilliSeconds(m_rand->GetInteger(0, 50));
        m_advEvent = Simulator::Schedule(next, &GatewayAgent::Advertise, this);
    }

    void HandleCtrl(Ptr<Socket> socket)
    {
        Ptr<Packet> packet;
        Address from;
        while ((packet = socket->RecvFrom(from)))
        {
            GwMsgHeader h;
            packet->RemoveHeader(h);
            if (h.m_type != GW_SOL)
            {
                continue;
            }
            if (!m_seenSol.insert(std::make_pair(h.m_origin, h.m_seq)).second)
            {
                continue;
            }
            Ptr<Packet> p = Create<Packet>();
            GwMsgHeader a = MakeAdv(h.m_hops, 0);
            a.m_aiql = static_cast<uint16_t>(std::min<uint32_t>(65535, a.m_aiql + h.m_aiql));
            p->AddHeader(a);
            m_back->SendTo(p, 0, InetSocketAddress(Ipv4Address(h.m_origin), GW_CTRL_PORT));
            ++g_stats.advReplies;
        }
    }

    void HandleRelay(Ptr<Socket> socket)
    {
        Ptr<Packet> packet;
        Address from;
        while ((packet = socket->RecvFrom(from)))
        {
            DataTagHeader tag;
            packet->RemoveHeader(tag);
            tag.m_via = m_addr.Get();
            m_users[tag.m_src] = Simulator::Now();
            packet->AddHeader(tag);
            m_bytes += packet->GetSize() + 28;
            m_out->Send(packet);
            ++g_stats.relayed;
            ++g_stats.relayedBy[m_g];
        }
    }

    void HandleFb(Ptr<Socket> socket)
    {
        Ptr<Packet> packet;
        Address from;
        while ((packet = socket->RecvFrom(from)))
        {
            FbHeader fb;
            packet->PeekHeader(fb);
            m_back->SendTo(packet, 0, InetSocketAddress(Ipv4Address(fb.m_srcAddr), NODE_FB_PORT));
            ++g_stats.fbRelayed;
        }
    }

    uint32_t m_g{0};
    Ipv4Address m_addr, m_bcast, m_internet;
    Ptr<PointToPointNetDevice> m_bh;
    Time m_advInterval{Seconds(5)};
    uint8_t m_advTtl{3};
    uint32_t m_seq{0};
    double m_util{0};
    uint64_t m_bytes{0};
    std::map<uint32_t, Time> m_users;
    Ptr<Socket> m_ctrl, m_relay, m_fb, m_out, m_back;
    Ptr<UniformRandomVariable> m_rand;
    EventId m_advEvent, m_utilEvent;
    std::set<std::pair<uint32_t, uint32_t>> m_seenSol;
};

// ---------------------------------------------------------------------------
// Mobile node: gateway table with load fields, gateway selection, CBR source
// ---------------------------------------------------------------------------

class NodeAgent : public Application
{
  public:
    static TypeId GetTypeId()
    {
        static TypeId tid =
            TypeId("LegatoNodeAgent").SetParent<Application>().AddConstructor<NodeAgent>();
        return tid;
    }

    void Setup(Ipv4Address addr, Ipv4Address bcast, uint32_t idx, bool isSource, Time cbr,
               uint32_t pktSize, Time entryLifetime, uint8_t solTtl, Time sendStart, Time decInterval)
    {
        m_addr = addr;
        m_bcast = bcast;
        m_idx = idx;
        m_isSource = isSource;
        m_cbr = cbr;
        m_pktSize = pktSize;
        m_lifetime = entryLifetime;
        m_solTtl = solTtl;
        m_sendStart = sendStart;
        m_decInterval = decInterval;
    }

  private:
    struct Entry
    {
        uint8_t hops{255};
        Time lastHeard;
        uint32_t lastSeq{0};
        uint16_t aiql{0}, gwQ{0}, util{0}, nReg{0};
        uint32_t bhKbps{0};
        double latMs{0};
    };

    struct Fb // delivery feedback per gateway (from the reports)
    {
        uint64_t sent{0};                  // packets this source sent via the gateway (cumulative)
        uint64_t sentAtReport{0};          // value of `sent` when the last report arrived
        uint32_t rxAtReport{0};            // cumulative received in the last report
        uint64_t delayUsAtReport{0};
        double ratio{1.0}, delayMs{0.0};   // EWMA
        Time last{Seconds(-1e9)};
        bool any{false};
    };

    void StartApplication() override
    {
        m_ctrl = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
        m_ctrl->SetAllowBroadcast(true);
        m_ctrl->Bind(InetSocketAddress(Ipv4Address::GetAny(), GW_CTRL_PORT));
        m_ctrl->SetRecvCallback(MakeCallback(&NodeAgent::HandleCtrl, this));
        m_data = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
        m_rand = CreateObject<UniformRandomVariable>();
        if (m_isSource)
        {
            m_fbSock = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
            m_fbSock->Bind(InetSocketAddress(Ipv4Address::GetAny(), NODE_FB_PORT));
            m_fbSock->SetRecvCallback(MakeCallback(&NodeAgent::HandleFb, this));
            Time wait = m_sendStart > Simulator::Now() ? m_sendStart - Simulator::Now() : Seconds(0);
            Time j = MilliSeconds(m_rand->GetInteger(0, 1000));
            m_sendEvent = Simulator::Schedule(wait + j, &NodeAgent::Send, this);
            m_decEvent = Simulator::Schedule(wait + j + m_decInterval, &NodeAgent::Epoch, this);
        }
    }

    void StopApplication() override
    {
        Simulator::Cancel(m_sendEvent);
        Simulator::Cancel(m_decEvent);
        for (auto s : {m_ctrl, m_data, m_fbSock})
        {
            if (s)
            {
                s->Close();
            }
        }
    }

    void HandleCtrl(Ptr<Socket> socket)
    {
        Ptr<Packet> packet;
        Address from;
        while ((packet = socket->RecvFrom(from)))
        {
            GwMsgHeader h;
            packet->RemoveHeader(h);
            if (h.m_type == GW_ADV)
            {
                OnAdvert(h);
            }
            else
            {
                Forward(h, h.m_hops + 1);
            }
        }
    }

    void OnAdvert(const GwMsgHeader& h)
    {
        uint8_t hops = h.m_hops + 1;
        Time now = Simulator::Now();
        Entry& e = m_table[h.m_gw];
        bool lapsed = e.hops == 255 || now - e.lastHeard > m_lifetime;
        bool fresher = h.m_seq > e.lastSeq || lapsed;
        if (fresher || (h.m_seq == e.lastSeq && hops < e.hops))
        {
            e.hops = hops;
            e.lastSeq = h.m_seq;
            e.lastHeard = now;
            e.aiql = h.m_aiql;
            e.gwQ = h.m_gwQ;
            e.util = h.m_util;
            e.nReg = h.m_nReg;
            e.bhKbps = h.m_bhKbps;
            e.latMs = (now.GetNanoSeconds() - static_cast<int64_t>(h.m_timeNs)) / 1e6;
        }
        if (h.m_ttl > 1)
        {
            Forward(h, hops);
        }
    }

    void Forward(const GwMsgHeader& h, uint8_t hops)
    {
        if (h.m_ttl <= 1 || !m_seen.insert(std::make_pair(h.m_origin, h.m_seq)).second)
        {
            return;
        }
        GwMsgHeader f = h;
        f.m_hops = hops;
        f.m_ttl = h.m_ttl - 1;
        f.m_aiql = static_cast<uint16_t>(std::min<uint32_t>(65535, h.m_aiql + WifiQueueLen(GetNode())));
        Ptr<Packet> p = Create<Packet>();
        p->AddHeader(f);
        Simulator::Schedule(MicroSeconds(m_rand->GetInteger(1000, 20000)),
                            &NodeAgent::Rebroadcast,
                            this,
                            p);
        ++(h.m_type == GW_ADV ? g_stats.advFwd : g_stats.solFwd);
    }

    void Rebroadcast(Ptr<Packet> p)
    {
        m_ctrl->SendTo(p, 0, InetSocketAddress(m_bcast, GW_CTRL_PORT));
    }

    void Solicit()
    {
        GwMsgHeader h;
        h.m_type = GW_SOL;
        h.m_origin = m_addr.Get();
        h.m_seq = ++m_solSeq + 0x80000000u;
        h.m_hops = 0;
        h.m_ttl = m_solTtl;
        m_seen.insert(std::make_pair(h.m_origin, h.m_seq));
        Ptr<Packet> p = Create<Packet>();
        p->AddHeader(h);
        m_ctrl->SendTo(p, 0, InetSocketAddress(m_bcast, GW_CTRL_PORT));
        ++g_stats.solSent;
    }

    void HandleFb(Ptr<Socket> socket)
    {
        Ptr<Packet> packet;
        Address from;
        while ((packet = socket->RecvFrom(from)))
        {
            FbHeader fb;
            packet->RemoveHeader(fb);
            ++g_stats.fbRecv;
            Fb& f = m_fb[fb.m_via];
            if (fb.m_rx < f.rxAtReport)
            {
                continue; // stale (reordered) report
            }
            uint64_t dSent = f.sent - f.sentAtReport;
            uint32_t dRx = fb.m_rx - f.rxAtReport;
            uint64_t dDel = fb.m_delayUs - f.delayUsAtReport;
            if (dSent > 0)
            {
                double r = std::min(1.0, dRx / double(dSent));
                f.ratio = f.any ? 0.5 * f.ratio + 0.5 * r : r;
            }
            if (dRx > 0)
            {
                double d = dDel / 1000.0 / dRx;
                f.delayMs = f.any ? 0.5 * f.delayMs + 0.5 * d : d;
            }
            f.any = true;
            f.sentAtReport = f.sent;
            f.rxAtReport = fb.m_rx;
            f.delayUsAtReport = fb.m_delayUs;
            f.last = Simulator::Now();
        }
    }

    bool Valid(uint32_t gw) const
    {
        auto it = m_table.find(gw);
        return gw != 0 && it != m_table.end() &&
               Simulator::Now() - it->second.lastHeard <= m_lifetime;
    }

    std::vector<uint32_t> Candidates() const
    {
        std::vector<uint32_t> c;
        for (const auto& kv : m_table)
        {
            if (Valid(kv.first) && g_gwIndex.count(kv.first))
            {
                c.push_back(kv.first);
            }
        }
        return c;
    }

    uint32_t MinHop(const std::vector<uint32_t>& c) const
    {
        uint32_t best = 0;
        uint8_t bh = 255;
        Time bt = Seconds(-1);
        for (uint32_t gw : c)
        {
            const Entry& e = m_table.at(gw);
            if (e.hops < bh || (e.hops == bh && e.lastHeard > bt))
            {
                best = gw;
                bh = e.hops;
                bt = e.lastHeard;
            }
        }
        return best;
    }

    double Metric(const Entry& e) const
    {
        return g_cfg.wA * e.hops / g_cfg.hcNorm + g_cfg.wB * e.aiql / g_cfg.aiqlNorm + g_cfg.wC * e.nReg +
               g_cfg.wD * std::max(0.0, e.latMs) / g_cfg.latNorm;
    }

    template <typename Key>
    uint32_t ArgMin(const std::vector<uint32_t>& c, Key key) const
    {
        uint32_t best = 0;
        double bv = 1e300;
        for (uint32_t gw : c)
        {
            double v = key(m_table.at(gw));
            if (v < bv - 1e-12)
            {
                best = gw;
                bv = v;
            }
        }
        return best;
    }

    std::vector<double> Features(uint32_t gw, uint32_t nValid) const
    {
        const Entry& e = m_table.at(gw);
        Time now = Simulator::Now();
        double fbRatio = 1.0, fbDelay = 0.0, fbAge = 30.0;
        auto it = m_fb.find(gw);
        if (it != m_fb.end() && it->second.any)
        {
            fbRatio = it->second.ratio;
            fbDelay = it->second.delayMs;
            fbAge = std::min(30.0, (now - it->second.last).GetSeconds());
        }
        std::vector<double> v{double(e.hops),
                double(e.aiql),
                double(e.gwQ),
                e.util / 1000.0,
                double(e.nReg),
                e.bhKbps / 1000.0,
                std::max(0.0, e.latMs),
                (now - e.lastHeard).GetSeconds(),
                gw == m_cur ? 1.0 : 0.0,
                fbRatio,
                fbDelay,
                fbAge,
                double(WifiQueueLen(GetNode())),
                double(nValid)};
        for (uint32_t k = 0; k < v.size() && k < g_cfg.featMask.size(); ++k)
        {
            if (g_cfg.featMask[k])
            {
                v[k] = 0.0;
            }
        }
        return v;
    }

    /** Delivery feedback of a gateway as the source knows it (optimistic default before any report). */
    void FbOf(uint32_t gw, double& ratio, double& delayMs) const
    {
        ratio = 1.0;
        delayMs = 0.0;
        auto it = m_fb.find(gw);
        if (it != m_fb.end() && it->second.any)
        {
            ratio = it->second.ratio;
            delayMs = it->second.delayMs;
        }
    }

    double FbMetric(uint32_t gw) const
    {
        double ratio, delayMs;
        FbOf(gw, ratio, delayMs);
        // a report loses weight linearly over 30 s (the learned policy sees the report age as well)
        double w = 0.0;
        auto it = m_fb.find(gw);
        if (it != m_fb.end() && it->second.any)
        {
            w = std::max(0.0, 1.0 - (Simulator::Now() - it->second.last).GetSeconds() / 30.0);
        }
        return Metric(m_table.at(gw)) + w * (g_cfg.wE * 10.0 * (1.0 - ratio) + g_cfg.wF * delayMs / 100.0);
    }

    uint32_t FbArgMin(const std::vector<uint32_t>& c) const
    {
        uint32_t best = 0;
        double bv = 1e300;
        for (uint32_t gw : c)
        {
            double v = FbMetric(gw);
            if (v < bv - 1e-12)
            {
                best = gw;
                bv = v;
            }
        }
        return best;
    }

    /** Discounted UCB: one sample per epoch for the gateway in use. The sample is the reported delivery
     *  ratio minus the delay penalty when a fresh report arrived; when the gateway has carried this
     *  source's packets for ucbWait s without any report, nothing was delivered and the sample is 0. */
    void UcbUpdate()
    {
        for (auto& kv : m_ucb)
        {
            kv.second.first *= g_cfg.ucbGamma;
            kv.second.second *= g_cfg.ucbGamma;
        }
        if (m_cur != 0)
        {
            Time now = Simulator::Now();
            auto it = m_fb.find(m_cur);
            bool fresh = it != m_fb.end() && it->second.any && it->second.last > m_lastEpoch &&
                         it->second.last > m_armSince;
            Time since = std::max(m_armSince, m_lastSample);
            if (fresh || now - since >= Seconds(g_cfg.ucbWait))
            {
                double x = fresh ? it->second.ratio -
                                       g_cfg.rwDelay * std::min(1.0, it->second.delayMs / 1000.0)
                                 : 0.0;
                auto& a = m_ucb[m_cur];
                a.first += 1.0;
                a.second += x;
                m_lastSample = now;
            }
        }
        m_lastEpoch = Simulator::Now();
    }

    uint32_t Ucb(const std::vector<uint32_t>& c) const
    {
        double total = 0;
        for (uint32_t gw : c)
        {
            auto it = m_ucb.find(gw);
            total += it == m_ucb.end() ? 0.0 : it->second.first;
        }
        // the gateway in use keeps the traffic until its first sample (a report, or ucbWait s without one)
        if (m_cur != 0 && std::find(c.begin(), c.end(), m_cur) != c.end())
        {
            auto it = m_ucb.find(m_cur);
            if (it == m_ucb.end() || it->second.first < 1e-9)
            {
                return m_cur;
            }
        }
        // gateways never sampled come next, nearest first (the initial round of UCB1)
        uint32_t best = 0;
        uint8_t bh = 255;
        for (uint32_t gw : c)
        {
            auto it = m_ucb.find(gw);
            if ((it == m_ucb.end() || it->second.first < 1e-9) && m_table.at(gw).hops < bh)
            {
                best = gw;
                bh = m_table.at(gw).hops;
            }
        }
        if (best != 0)
        {
            return best;
        }
        double bv = -1e300;
        for (uint32_t gw : c)
        {
            const auto& a = m_ucb.at(gw);
            double v = a.second / a.first + g_cfg.ucbC * std::sqrt(std::log(std::max(1.0, total)) / a.first);
            if (v > bv + 1e-12 || (std::fabs(v - bv) <= 1e-12 && gw == m_cur))
            {
                bv = v;
                best = gw;
            }
        }
        return best;
    }

    /** Reward of this source's previous decision (training only; uses the ground truth). */
    float PrevReward()
    {
        const SrcTruth& t = g_truth[m_idx];
        uint64_t dS = t.sent - m_prevSent, dR = t.recv - m_prevRecv;
        double dD = t.delaySum - m_prevDelay;
        uint64_t nS = 0, nR = 0;
        for (const auto& x : g_truth)
        {
            nS += x.sent;
            nR += x.recv;
        }
        uint64_t dnS = nS - m_prevNetSent, dnR = nR - m_prevNetRecv;
        double r = 0;
        if (dS > 0)
        {
            r += std::min(1.0, dR / double(dS));
        }
        if (dR > 0)
        {
            r -= g_cfg.rwDelay * std::min(1.0, dD / dR);
        }
        if (m_prevSwitched)
        {
            r -= g_cfg.rwSwitch;
        }
        if (dnS > 0)
        {
            r += g_cfg.rwNet * std::min(1.0, dnR / double(dnS));
        }
        m_prevSent = t.sent;
        m_prevRecv = t.recv;
        m_prevDelay = t.delaySum;
        m_prevNetSent = nS;
        m_prevNetRecv = nR;
        return static_cast<float>(r);
    }

    uint32_t Learned(const std::vector<uint32_t>& c)
    {
        uint32_t nValid = c.size();
        if (!g_cfg.decLog.empty())
        { // 22 Dec 2026: features of every valid gateway at every decision (true count in the last field)
            static std::ofstream dl(g_cfg.decLog);
            static uint64_t did = 0;
            ++did;
            for (uint32_t gw : c)
            {
                dl << did << ',' << m_idx << ',' << Simulator::Now().GetSeconds() << ',' << g_gwIndex.at(gw);
                for (double v : Features(gw, nValid)) dl << ',' << v;
                dl << '\n';
            }
        }
        if (g_cfg.fixValid > 0)
        {
            nValid = g_cfg.fixValid; // 22 Dec 2026 diagnostic: hold the valid-gateway input at a fixed value
        }
        if (g_cfg.clipValid > 0)
        {
            nValid = std::min(nValid, g_cfg.clipValid); // 22 Dec 2026 diagnostic: cap the valid-gateway input
        }
        if (g_cfg.policy == P_LEGATO)
        {
            auto t0 = std::chrono::steady_clock::now();
            uint32_t best = 0;
            double bq = -1e300;
            for (uint32_t gw : c)
            {
                double q = g_mlp.Q(Features(gw, nValid));
                if (q > bq)
                {
                    bq = q;
                    best = gw;
                }
            }
            g_stats.infNs += std::chrono::duration_cast<std::chrono::nanoseconds>(
                                 std::chrono::steady_clock::now() - t0)
                                 .count();
            ++g_stats.infCount;
            return best;
        }
#if LEGATO_HAVE_GYM
        std::vector<double> obs(OBS_LEN, 0.0);
        obs[0] = m_idx;
        std::vector<uint32_t> slot(MAX_GW, 0);
        for (uint32_t gw : c)
        {
            uint32_t g = g_gwIndex.at(gw);
            if (g >= MAX_GW)
            {
                continue;
            }
            slot[g] = gw;
            uint32_t base = 1 + g * (1 + N_FEAT);
            obs[base] = 1.0;
            std::vector<double> f = Features(gw, nValid);
            std::copy(f.begin(), f.end(), obs.begin() + base + 1);
        }
        float r = PrevReward(); // also sets the baseline of the next interval
        if (!m_decided)
        {
            r = 0.0f; // first decision of this source: nothing to reward yet
        }
        g_rewardSum += r;
        uint32_t a = g_gym->Decide(obs, r);
        ++g_steps;
        if (a < MAX_GW && slot[a] != 0)
        {
            return slot[a];
        }
#endif
        return MinHop(c);
    }

    /** Choose a gateway among the valid ones (0 if none). */
    uint32_t Choose(bool epoch)
    {
        std::vector<uint32_t> c = Candidates();
        if (c.empty())
        {
            return 0;
        }
        bool curValid = Valid(m_cur);
        switch (g_cfg.policy)
        {
        case P_MINHOP: {
            // AODV+ (Hamidian): keep the current gateway unless another valid one is strictly closer
            uint32_t best = MinHop(c);
            if (curValid && m_table.at(best).hops >= m_table.at(m_cur).hops)
            {
                return m_cur;
            }
            return best;
        }
        case P_RANDOM:
            return curValid ? m_cur : c[m_rand->GetInteger(0, c.size() - 1)];
        case P_WLB:
        case P_MODWLB:
        case P_TUNED:
            return ArgMin(c, [this](const Entry& e) { return Metric(e); });
        case P_LEASTLOAD:
            return ArgMin(c, [](const Entry& e) { return e.gwQ * 1e6 + e.nReg * 1e3 + e.hops; });
        case P_RESIDUAL:
            return ArgMin(c, [](const Entry& e) {
                return -(e.bhKbps * (1.0 - e.util / 1000.0) / (e.nReg + 1.0)) + 1e-3 * e.hops;
            });
        case P_FBWLB:
            return FbArgMin(c);
        case P_UCB:
            if (!epoch && curValid)
            {
                return m_cur;
            }
            return Ucb(c);
        case P_GYM:
        case P_LEGATO:
            if (!epoch && curValid)
            {
                return m_cur;
            }
            return Learned(c);
        }
        return MinHop(c);
    }

    void Apply(uint32_t gw)
    {
        bool sw = gw != 0 && m_cur != 0 && gw != m_cur;
        if (sw)
        {
            ++g_stats.gwSwitches;
        }
        if (gw != 0 && gw != m_cur)
        {
            m_armSince = Simulator::Now();
        }
        if (gw != 0)
        {
            m_prevSwitched = sw;
            m_decided = true;
            ++g_stats.decisions;
            m_cur = gw;
        }
    }

    void Epoch()
    {
        if (g_cfg.policy == P_UCB)
        {
            UcbUpdate();
        }
        Apply(Choose(true));
        m_decEvent = Simulator::Schedule(m_decInterval, &NodeAgent::Epoch, this);
    }

    void Send()
    {
        Time now = Simulator::Now();
        ++g_stats.offered;
        if (!Valid(m_cur))
        {
            Apply(Choose(true));
        }
        uint32_t gw = Valid(m_cur) ? m_cur : 0;
        if (gw == 0)
        {
            ++g_stats.noGw;
            if (now - m_lastSol >= Seconds(1.0))
            {
                Solicit();
                m_lastSol = now;
            }
        }
        else
        {
            DataTagHeader tag;
            tag.m_src = m_idx;
            tag.m_seq = m_dataSeq++;
            tag.m_sendNs = now.GetNanoSeconds();
            tag.m_via = gw;
            Ptr<Packet> p = Create<Packet>(m_pktSize);
            p->AddHeader(tag);
            m_data->SendTo(p, 0, InetSocketAddress(Ipv4Address(gw), GW_RELAY_PORT));
            ++g_stats.sent;
            ++g_truth[m_idx].sent;
            ++m_fb[gw].sent;
        }
        m_sendEvent = Simulator::Schedule(m_cbr, &NodeAgent::Send, this);
    }

    Ipv4Address m_addr, m_bcast;
    uint32_t m_idx{0};
    bool m_isSource{false};
    Time m_cbr{MilliSeconds(250)};
    uint32_t m_pktSize{512};
    Time m_lifetime{Seconds(12.5)};
    Time m_sendStart{Seconds(10)};
    Time m_decInterval{Seconds(2)};
    uint8_t m_solTtl{30};
    uint32_t m_dataSeq{0}, m_solSeq{0};
    uint32_t m_cur{0};
    Time m_lastSol{Seconds(-1e9)};
    std::map<uint32_t, Entry> m_table;
    std::map<uint32_t, Fb> m_fb;
    std::map<uint32_t, std::pair<double, double>> m_ucb; // gateway -> (discounted count, discounted sum)
    Time m_lastEpoch{Seconds(-1e9)}, m_armSince{Seconds(0)}, m_lastSample{Seconds(-1e9)};
    std::set<std::pair<uint32_t, uint32_t>> m_seen;
    Ptr<Socket> m_ctrl, m_data, m_fbSock;
    Ptr<UniformRandomVariable> m_rand;
    EventId m_sendEvent, m_decEvent;
    // previous decision (reward bookkeeping)
    bool m_decided{false}, m_prevSwitched{false};
    uint64_t m_prevSent{0}, m_prevRecv{0}, m_prevNetSent{0}, m_prevNetRecv{0};
    double m_prevDelay{0};
};

// ---------------------------------------------------------------------------
// Internet host: sink and delivery reports
// ---------------------------------------------------------------------------

class InternetSink : public Application
{
  public:
    static TypeId GetTypeId()
    {
        static TypeId tid =
            TypeId("LegatoInternetSink").SetParent<Application>().AddConstructor<InternetSink>();
        return tid;
    }

    void Setup(std::map<uint32_t, Ipv4Address> gwBackhaul, std::vector<Ipv4Address> srcAddr,
               bool feedback)
    {
        m_gwBh = gwBackhaul;
        m_srcAddr = srcAddr;
        m_feedback = feedback;
    }

  private:
    struct Cum
    {
        uint32_t rx{0};
        uint64_t delayUs{0};
        Time last;
    };

    void StartApplication() override
    {
        m_socket = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
        m_socket->Bind(InetSocketAddress(Ipv4Address::GetAny(), SINK_PORT));
        m_socket->SetRecvCallback(MakeCallback(&InternetSink::HandleRead, this));
        m_fb = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
        if (m_feedback)
        {
            m_fbEvent = Simulator::Schedule(Seconds(1), &InternetSink::Report, this);
        }
    }

    void StopApplication() override
    {
        Simulator::Cancel(m_fbEvent);
        for (auto s : {m_socket, m_fb})
        {
            if (s)
            {
                s->Close();
            }
        }
    }

    void HandleRead(Ptr<Socket> socket)
    {
        Ptr<Packet> packet;
        Address from;
        while ((packet = socket->RecvFrom(from)))
        {
            DataTagHeader tag;
            packet->RemoveHeader(tag);
            Time d = Simulator::Now() - NanoSeconds(tag.m_sendNs);
            ++g_stats.received;
            g_stats.delaySum += d;
            if (tag.m_src < g_truth.size())
            {
                ++g_truth[tag.m_src].recv;
                g_truth[tag.m_src].delaySum += d.GetSeconds();
            }
            Cum& c = m_cum[std::make_pair(tag.m_src, tag.m_via)];
            ++c.rx;
            c.delayUs += d.GetMicroSeconds();
            c.last = Simulator::Now();
        }
    }

    /** One report per (source, gateway) that delivered something in the last 10 s. */
    void Report()
    {
        Time cut = Simulator::Now() - Seconds(10);
        for (const auto& kv : m_cum)
        {
            uint32_t src = kv.first.first, via = kv.first.second;
            if (kv.second.last < cut || src >= m_srcAddr.size() || !m_gwBh.count(via))
            {
                continue;
            }
            FbHeader fb;
            fb.m_srcAddr = m_srcAddr[src].Get();
            fb.m_via = via;
            fb.m_rx = kv.second.rx;
            fb.m_delayUs = kv.second.delayUs;
            Ptr<Packet> p = Create<Packet>();
            p->AddHeader(fb);
            m_fb->SendTo(p, 0, InetSocketAddress(m_gwBh[via], GW_FB_PORT));
            ++g_stats.fbSent;
        }
        m_fbEvent = Simulator::Schedule(Seconds(1), &InternetSink::Report, this);
    }

    std::map<uint32_t, Ipv4Address> m_gwBh;
    std::vector<Ipv4Address> m_srcAddr;
    bool m_feedback{false};
    std::map<std::pair<uint32_t, uint32_t>, Cum> m_cum;
    Ptr<Socket> m_socket, m_fb;
    EventId m_fbEvent;
};

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------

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

template <typename T>
static T
Pick(const std::vector<T>& v, uint32_t i)
{
    return v.empty() ? T() : v[std::min<size_t>(i, v.size() - 1)];
}

static void
OnBhDrop(Ptr<const Packet>)
{
    ++g_stats.bhDrops;
}

static void
OnBhLoss(Ptr<const Packet>)
{
    ++g_stats.bhLoss;
}

static void
SetBackhaul(Ptr<PointToPointNetDevice> dev, Ptr<RateErrorModel> em, std::string rate, double loss)
{
    if (!rate.empty())
    {
        dev->SetAttribute("DataRate", DataRateValue(DataRate(rate)));
    }
    if (loss >= 0)
    {
        em->SetRate(loss);
    }
}

// ---------------------------------------------------------------------------
// main
// ---------------------------------------------------------------------------

int
main(int argc, char* argv[])
{
    std::string policy = "minhop";
    std::string mobility = "rwp";
    uint32_t numNodes = 50;
    uint32_t numGw = 3;
    uint32_t numSources = 10;
    double simTime = 300.0;
    double areaX = 1000.0, areaY = 600.0;
    double range = 250.0;
    double speedMin = 1.0, speedMax = 5.0, pause = 10.0;
    double advInterval = 5.0;
    uint32_t advTtl = 4;
    double entryLifetime = 12.5;
    uint32_t solTtl = 30;
    uint32_t pktSize = 512;
    double cbrRate = 4.0;
    double decInterval = 2.0;
    std::string dataMode = "DsssRate2Mbps";
    std::string bhRate = "1Mbps,256kbps,128kbps";
    std::string bhDelay = "10ms,40ms,100ms";
    std::string bhLoss = "0,0,0";
    uint32_t bhQueue = 50;
    std::string bhEvent = "";
    std::string model = "";
    std::string feedback = "auto";
    std::string featMask = "";
    double fading = 0.0;

    CommandLine cmd(__FILE__);
    cmd.AddValue("policy", "minhop|wlb|modwlb|tuned|leastload|residual|random|gym|legato", policy);
    cmd.AddValue("mobility", "rwp | rd | gm", mobility);
    cmd.AddValue("numNodes", "Mobile (non-gateway) nodes", numNodes);
    cmd.AddValue("numGw", "Gateways (static, on the ground, at most 4)", numGw);
    cmd.AddValue("numSources", "Mobile nodes sending CBR traffic to the Internet", numSources);
    cmd.AddValue("simTime", "Simulated time (s)", simTime);
    cmd.AddValue("areaX", "Area width (m)", areaX);
    cmd.AddValue("areaY", "Area height (m)", areaY);
    cmd.AddValue("range", "Radio range (m)", range);
    cmd.AddValue("speedMin", "Minimum node speed (m/s)", speedMin);
    cmd.AddValue("speedMax", "Maximum node speed (m/s)", speedMax);
    cmd.AddValue("pause", "RWP/RD pause (s)", pause);
    cmd.AddValue("advInterval", "Gateway advertisement interval (s)", advInterval);
    cmd.AddValue("advTtl", "Advertisement zone (hops)", advTtl);
    cmd.AddValue("entryLifetime", "Gateway entry lifetime (s)", entryLifetime);
    cmd.AddValue("pktSize", "CBR payload (bytes)", pktSize);
    cmd.AddValue("cbrRate", "CBR packets per second per source", cbrRate);
    cmd.AddValue("decInterval", "Gateway decision interval of a source (s)", decInterval);
    cmd.AddValue("dataMode", "802.11b data rate", dataMode);
    cmd.AddValue("bhRate", "Backhaul rate per gateway (comma separated)", bhRate);
    cmd.AddValue("bhDelay", "Backhaul delay per gateway (comma separated)", bhDelay);
    cmd.AddValue("bhLoss", "Backhaul packet loss per gateway (comma separated)", bhLoss);
    cmd.AddValue("bhQueue", "Backhaul drop-tail queue (packets)", bhQueue);
    cmd.AddValue("bhEvent", "Backhaul changes t:g:rate:loss[;...] (empty rate/loss = unchanged)", bhEvent);
    cmd.AddValue("wA", "metric weight: hop count", g_cfg.wA);
    cmd.AddValue("wB", "metric weight: AIQL", g_cfg.wB);
    cmd.AddValue("wC", "metric weight: registered nodes", g_cfg.wC);
    cmd.AddValue("wD", "metric weight: latency", g_cfg.wD);
    cmd.AddValue("model", "legato: Q-network weight file", model);
    cmd.AddValue("feedback", "delivery reports: auto (gym/legato only) | on | off", feedback);
    cmd.AddValue("rwDelay", "reward: weight of the delay penalty", g_cfg.rwDelay);
    cmd.AddValue("rwSwitch", "reward: cost of a gateway switch", g_cfg.rwSwitch);
    cmd.AddValue("rwNet", "reward: weight of the network delivery ratio", g_cfg.rwNet);
    cmd.AddValue("wE", "fbwlb: weight of the reported loss (x10)", g_cfg.wE);
    cmd.AddValue("wF", "fbwlb: weight of the reported delay (per 100 ms)", g_cfg.wF);
    cmd.AddValue("ucbGamma", "ucb: discount per decision epoch", g_cfg.ucbGamma);
    cmd.AddValue("ucbC", "ucb: exploration constant", g_cfg.ucbC);
    cmd.AddValue("ucbWait", "ucb: seconds without a report after which a gateway counts as delivering nothing", g_cfg.ucbWait);
    cmd.AddValue("decLog", "file for the features at every decision (empty = off)", g_cfg.decLog);
    cmd.AddValue("fixValid", "hold the valid-gateway-count input of the learned policy at this value (0 = off)", g_cfg.fixValid);
    cmd.AddValue("clipValid", "cap the valid-gateway-count input of the learned policy (0 = off)", g_cfg.clipValid);
    cmd.AddValue("featMask", "ablation: comma-separated feature indices forced to 0 (none = no mask)", featMask);
    cmd.AddValue("fading", "1 = Nakagami fading channel (m 3/1.5/1, 9 dBm), 0 = ideal channel", fading);
    cmd.Parse(argc, argv);

    g_run = RngSeedManager::GetRun();
    numGw = std::max<uint32_t>(1, std::min(numGw, MAX_GW));
    std::map<std::string, Policy> pmap = {{"minhop", P_MINHOP},     {"wlb", P_WLB},
                                          {"modwlb", P_MODWLB},     {"tuned", P_TUNED},
                                          {"leastload", P_LEASTLOAD}, {"residual", P_RESIDUAL},
                                          {"random", P_RANDOM},     {"gym", P_GYM},
                                          {"legato", P_LEGATO},     {"fbwlb", P_FBWLB},
                                          {"ucb", P_UCB}};
    if (!pmap.count(policy))
    {
        std::cerr << "unknown policy " << policy << std::endl;
        return 1;
    }
    g_cfg.policy = pmap[policy];
    // weights of the original ns-2 code (Zaman et al.): WLB-AODV gateway selection 0.5/0.25/0.25,
    // Mod-WLB-AODV 0.2/0.1/0.1/0.6 (hop count, AIQL, registered nodes, latency)
    if (g_cfg.policy == P_WLB)
    {
        g_cfg.wA = 0.5;
        g_cfg.wB = g_cfg.wC = 0.25;
        g_cfg.wD = 0;
    }
    else if (g_cfg.policy == P_MODWLB)
    {
        g_cfg.wA = 0.2;
        g_cfg.wB = g_cfg.wC = 0.1;
        g_cfg.wD = 0.6;
    }
    bool learned = g_cfg.policy == P_GYM || g_cfg.policy == P_LEGATO;
    bool usesFb = learned || g_cfg.policy == P_FBWLB || g_cfg.policy == P_UCB;
    g_cfg.feedback = feedback == "on" || (feedback == "auto" && usesFb);
    if (featMask == "none")
    {
        featMask.clear();
    }
    for (const std::string& k : Split(featMask, ','))
    {
        if (!k.empty() && std::stoul(k) < g_cfg.featMask.size())
        {
            g_cfg.featMask[std::stoul(k)] = true;
        }
    }
    if (g_cfg.policy == P_LEGATO &&
        (!g_mlp.Load(model) || g_mlp.Inputs() != N_FEAT || g_mlp.Outputs() != 1))
    {
        std::cerr << "cannot load a " << N_FEAT << "-input Q-network from '" << model << "'" << std::endl;
        return 1;
    }
#if LEGATO_HAVE_GYM
    if (g_cfg.policy == P_GYM)
    {
        g_gym = CreateObject<LegatoGymEnv>(); // must exist before the simulation starts
    }
#else
    if (g_cfg.policy == P_GYM)
    {
        std::cerr << "policy gym needs the ns3-ai module" << std::endl;
        return 1;
    }
#endif
    numSources = std::min(numSources, numNodes);
    g_cfg.numSources = numSources;
    g_truth.assign(numNodes, SrcTruth());

    NodeContainer nodes, gws, inet;
    nodes.Create(numNodes);
    gws.Create(numGw);
    inet.Create(1);
    NodeContainer wifiNodes(nodes, gws);

    WifiHelper wifi;
    wifi.SetStandard(WIFI_STANDARD_80211b);
    wifi.SetRemoteStationManager("ns3::ConstantRateWifiManager", "DataMode", StringValue(dataMode),
                                 "ControlMode", StringValue("DsssRate1Mbps"), "NonUnicastMode",
                                 StringValue("DsssRate1Mbps"));
    YansWifiChannelHelper chan;
    chan.SetPropagationDelay("ns3::ConstantSpeedPropagationDelayModel");
    chan.AddPropagationLoss("ns3::FriisPropagationLossModel", "Frequency", DoubleValue(2.412e9));
    if (fading > 0)
    {
        // fading channel (as in the authors' link-failure study): Nakagami m = 3 below 80 m, 1.5 to 200 m,
        // 1 beyond; transmit power 9 dBm, i.e. about 3 dB margin for a 2 Mb/s frame at the 250 m range
        chan.AddPropagationLoss("ns3::NakagamiPropagationLossModel", "Distance1", DoubleValue(80.0),
                                "Distance2", DoubleValue(200.0), "m0", DoubleValue(3.0), "m1",
                                DoubleValue(1.5), "m2", DoubleValue(1.0));
    }
    chan.AddPropagationLoss("ns3::RangePropagationLossModel", "MaxRange", DoubleValue(range));
    YansWifiPhyHelper phy;
    phy.SetChannel(chan.Create());
    if (fading > 0)
    {
        phy.Set("TxPowerStart", DoubleValue(9.0));
        phy.Set("TxPowerEnd", DoubleValue(9.0));
    }
    WifiMacHelper mac;
    mac.SetType("ns3::AdhocWifiMac");
    NetDeviceContainer wifiDev = wifi.Install(phy, mac, wifiNodes);

    auto uni = [](double a, double b) {
        std::ostringstream s;
        s << "ns3::UniformRandomVariable[Min=" << a << "|Max=" << b << "]";
        return s.str();
    };
    auto cst = [](double a) {
        std::ostringstream s;
        s << "ns3::ConstantRandomVariable[Constant=" << a << "]";
        return s.str();
    };
    Ptr<RandomRectanglePositionAllocator> alloc = CreateObject<RandomRectanglePositionAllocator>();
    alloc->SetAttribute("X", StringValue(uni(0, areaX)));
    alloc->SetAttribute("Y", StringValue(uni(0, areaY)));
    {
        MobilityHelper mh;
        mh.SetPositionAllocator(alloc);
        if (mobility == "rd")
        {
            mh.SetMobilityModel("ns3::RandomDirection2dMobilityModel",
                                "Bounds", RectangleValue(Rectangle(0, areaX, 0, areaY)),
                                "Speed", StringValue(uni(speedMin, speedMax)),
                                "Pause", StringValue(cst(pause)));
        }
        else if (mobility == "gm")
        {
            mh.SetMobilityModel("ns3::GaussMarkovMobilityModel",
                                "Bounds", BoxValue(Box(0, areaX, 0, areaY, 0, 0)),
                                "TimeStep", TimeValue(Seconds(1.0)),
                                "Alpha", DoubleValue(0.75),
                                "MeanVelocity", StringValue(uni(speedMin, speedMax)),
                                "MeanDirection", StringValue("ns3::UniformRandomVariable[Min=0|Max=6.283185307]"),
                                "MeanPitch", StringValue(cst(0)),
                                "NormalVelocity", StringValue("ns3::NormalRandomVariable[Mean=0.0|Variance=1.0|Bound=2.0]"),
                                "NormalDirection", StringValue("ns3::NormalRandomVariable[Mean=0.0|Variance=0.2|Bound=0.4]"),
                                "NormalPitch", StringValue("ns3::NormalRandomVariable[Mean=0.0|Variance=0.0|Bound=0.0]"));
        }
        else
        {
            mobility = "rwp";
            mh.SetMobilityModel("ns3::RandomWaypointMobilityModel",
                                "Speed", StringValue(uni(speedMin, speedMax)),
                                "Pause", StringValue(cst(pause)),
                                "PositionAllocator", PointerValue(alloc));
        }
        mh.Install(nodes);
    }
    {
        // gateways spread along the long axis (one: left edge)
        MobilityHelper mh;
        Ptr<ListPositionAllocator> pa = CreateObject<ListPositionAllocator>();
        for (uint32_t g = 0; g < numGw; ++g)
        {
            double x = numGw == 1 ? 0.1 * areaX : 0.1 * areaX + 0.8 * areaX * g / double(numGw - 1);
            pa->Add(Vector(x, areaY / 2, 0.0));
        }
        mh.SetPositionAllocator(pa);
        mh.SetMobilityModel("ns3::ConstantPositionMobilityModel");
        mh.Install(gws);
        MobilityHelper mi;
        Ptr<ListPositionAllocator> pi = CreateObject<ListPositionAllocator>();
        pi->Add(Vector(areaX / 2, -5000.0, 0.0));
        mi.SetPositionAllocator(pi);
        mi.SetMobilityModel("ns3::ConstantPositionMobilityModel");
        mi.Install(inet);
    }

    AodvHelper aodvh;
    Ipv4StaticRoutingHelper stat;
    Ipv4ListRoutingHelper nodeRt;
    nodeRt.Add(stat, 0);
    nodeRt.Add(aodvh, 10);
    InternetStackHelper nodeStack;
    nodeStack.SetRoutingHelper(nodeRt);
    nodeStack.Install(nodes);
    Ipv4ListRoutingHelper gwRt;
    gwRt.Add(aodvh, 0);
    gwRt.Add(stat, 10);
    InternetStackHelper gwStack;
    gwStack.SetRoutingHelper(gwRt);
    gwStack.Install(gws);
    InternetStackHelper inetStack;
    inetStack.Install(inet);

    Ipv4AddressHelper ip;
    ip.SetBase("10.1.0.0", "255.255.0.0");
    Ipv4InterfaceContainer wifiIf = ip.Assign(wifiDev);
    Ipv4Address bcast("10.1.255.255");

    // Backhauls: one point-to-point link per gateway, each with its own rate, delay, queue and loss.
    std::vector<std::string> rates = Split(bhRate, ','), delays = Split(bhDelay, ','),
                             losses = Split(bhLoss, ',');
    std::vector<Ptr<PointToPointNetDevice>> bhDev(numGw);
    std::vector<Ptr<RateErrorModel>> bhErr(numGw);
    std::vector<Ipv4InterfaceContainer> bh;
    std::map<uint32_t, Ipv4Address> gwBh;
    std::ostringstream bhDesc;
    for (uint32_t g = 0; g < numGw; ++g)
    {
        PointToPointHelper p2p;
        p2p.SetDeviceAttribute("DataRate", StringValue(Pick(rates, g)));
        p2p.SetChannelAttribute("Delay", StringValue(Pick(delays, g)));
        std::ostringstream qs;
        qs << bhQueue << "p";
        p2p.SetQueue("ns3::DropTailQueue<Packet>", "MaxSize", StringValue(qs.str()));
        NetDeviceContainer d = p2p.Install(gws.Get(g), inet.Get(0));
        std::ostringstream net;
        net << "10.2." << (g + 1) << ".0";
        Ipv4AddressHelper a;
        a.SetBase(net.str().c_str(), "255.255.255.0");
        bh.push_back(a.Assign(d));
        TrafficControlHelper::Default().Uninstall(d); // the device queue is the gateway's queue
        bhDev[g] = DynamicCast<PointToPointNetDevice>(d.Get(0));
        gws.Get(g)->GetObject<TrafficControlLayer>()->TraceConnectWithoutContext("TcDrop",
                                                                                MakeCallback(&OnBhDrop));
        Ptr<RateErrorModel> em = CreateObject<RateErrorModel>();
        em->SetUnit(RateErrorModel::ERROR_UNIT_PACKET);
        em->SetRate(std::stod(Pick(losses, g).empty() ? std::string("0") : Pick(losses, g)));
        Ptr<PointToPointNetDevice> far = DynamicCast<PointToPointNetDevice>(d.Get(1));
        far->SetReceiveErrorModel(em);
        far->TraceConnectWithoutContext("PhyRxDrop", MakeCallback(&OnBhLoss));
        bhErr[g] = em;
        uint32_t wa = wifiIf.GetAddress(numNodes + g).Get();
        g_gwIndex[wa] = g;
        gwBh[wa] = bh[g].GetAddress(0);
        bhDesc << (g ? "|" : "") << Pick(rates, g) << "/" << Pick(delays, g) << "/" << em->GetRate();
    }
    if (bhEvent == "none")
    {
        bhEvent.clear();
    }
    if (!bhEvent.empty())
    {
        for (const std::string& ev : Split(bhEvent, ';'))
        {
            std::vector<std::string> f = Split(ev, ':');
            if (f.size() < 3)
            {
                continue;
            }
            uint32_t g = std::stoul(f[1]);
            if (g >= numGw)
            {
                continue;
            }
            double loss = (f.size() > 3 && !f[3].empty()) ? std::stod(f[3]) : -1.0;
            Simulator::Schedule(Seconds(std::stod(f[0])), &SetBackhaul, bhDev[g], bhErr[g], f[2], loss);
        }
    }

    for (uint32_t g = 0; g < numGw; ++g)
    {
        Ptr<GatewayAgent> ga = CreateObject<GatewayAgent>();
        ga->Setup(g, wifiIf.GetAddress(numNodes + g), bcast, bh[g].GetAddress(1), bhDev[g],
                  Seconds(advInterval), static_cast<uint8_t>(advTtl));
        gws.Get(g)->AddApplication(ga);
        ga->SetStartTime(Seconds(1.0));
        ga->SetStopTime(Seconds(simTime));
    }
    double appStart = 10.0;
    Time cbr = Seconds(1.0 / cbrRate);
    std::vector<Ipv4Address> srcAddr;
    for (uint32_t i = 0; i < numNodes; ++i)
    {
        srcAddr.push_back(wifiIf.GetAddress(i));
        Ptr<NodeAgent> na = CreateObject<NodeAgent>();
        na->Setup(wifiIf.GetAddress(i), bcast, i, i < numSources, cbr, pktSize, Seconds(entryLifetime),
                  static_cast<uint8_t>(solTtl), Seconds(appStart), Seconds(decInterval));
        nodes.Get(i)->AddApplication(na);
        na->SetStartTime(Seconds(1.0));
        na->SetStopTime(Seconds(simTime - 5.0));
    }
    Ptr<InternetSink> sink = CreateObject<InternetSink>();
    sink->Setup(gwBh, srcAddr, g_cfg.feedback);
    inet.Get(0)->AddApplication(sink);
    sink->SetStartTime(Seconds(0.0));
    sink->SetStopTime(Seconds(simTime));

    Simulator::Stop(Seconds(simTime));
    Simulator::Run();

    double pdr = g_stats.offered ? 100.0 * g_stats.received / g_stats.offered : 0.0;
    double delay = g_stats.received ? 1000.0 * g_stats.delaySum.GetSeconds() / g_stats.received : 0.0;
    uint64_t gwCtrl = g_stats.advSent + g_stats.advFwd + g_stats.solSent + g_stats.solFwd + g_stats.advReplies;
    // Jain's fairness of the per-source delivery ratios, and of the gateway load relative to capacity
    double s1 = 0, s2 = 0;
    uint32_t ns = 0;
    for (uint32_t i = 0; i < numSources; ++i)
    {
        double x = g_truth[i].sent ? g_truth[i].recv / double(g_truth[i].sent) : 0.0;
        s1 += x;
        s2 += x * x;
        ++ns;
    }
    double jainSrc = (ns && s2 > 0) ? s1 * s1 / (ns * s2) : 0.0;
    double l1 = 0, l2 = 0;
    std::ostringstream share;
    for (uint32_t g = 0; g < MAX_GW; ++g)
    {
        share << ',' << (g < numGw && g_stats.relayed ? g_stats.relayedBy[g] / double(g_stats.relayed) : 0.0);
        if (g < numGw)
        {
            DataRateValue v;
            bhDev[g]->GetAttribute("DataRate", v);
            double x = g_stats.relayedBy[g] / (v.Get().GetBitRate() / 1e6);
            l1 += x;
            l2 += x * x;
        }
    }
    double jainGw = l2 > 0 ? l1 * l1 / (numGw * l2) : 0.0;
    for (uint32_t g = 0; g < numGw; ++g)
    {
        g_stats.bhDrops += bhDev[g]->GetQueue()->GetTotalDroppedPackets();
    }
    NS_LOG_UNCOND("RESULTHDR,policy,mobility,numNodes,numGw,numSources,cbrRate,pktSize,speedMin,speedMax,"
                  "pause,advInterval,advTtl,decInterval,bh,bhEvent,wA,wB,wC,wD,simTime,run,offered,sent,"
                  "relayed,received,noGw,pdr,delayMs,gwSwitches,decisions,advSent,advFwd,solSent,solFwd,"
                  "advReplies,gwCtrl,fbSent,fbRelayed,fbRecv,bhDrops,bhLoss,jainSrc,jainGw,share0,share1,"
                  "share2,share3,steps,rewardSum,feedback,infUs,featMask,fading,wE,wF,ucbGamma,ucbC,areaX,areaY");
    std::ostringstream r;
    r << "RESULT," << policy << ',' << mobility << ',' << numNodes << ',' << numGw << ',' << numSources
      << ',' << cbrRate << ',' << pktSize << ',' << speedMin << ',' << speedMax << ',' << pause << ','
      << advInterval << ',' << advTtl << ',' << decInterval << ',' << bhDesc.str() << ','
      << (bhEvent.empty() ? "none" : bhEvent) << ',' << g_cfg.wA << ',' << g_cfg.wB << ',' << g_cfg.wC
      << ',' << g_cfg.wD << ',' << simTime << ',' << g_run << ',' << g_stats.offered << ','
      << g_stats.sent << ',' << g_stats.relayed << ',' << g_stats.received << ',' << g_stats.noGw << ','
      << pdr << ',' << delay << ',' << g_stats.gwSwitches << ',' << g_stats.decisions << ','
      << g_stats.advSent << ',' << g_stats.advFwd << ',' << g_stats.solSent << ',' << g_stats.solFwd
      << ',' << g_stats.advReplies << ',' << gwCtrl << ',' << g_stats.fbSent << ','
      << g_stats.fbRelayed << ',' << g_stats.fbRecv << ',' << g_stats.bhDrops << ','
      << g_stats.bhLoss << ',' << jainSrc << ',' << jainGw << share.str() << ',' << g_steps << ','
      << g_rewardSum << ',' << (g_cfg.feedback ? 1 : 0) << ','
      << (g_stats.infCount ? g_stats.infNs / 1000.0 / g_stats.infCount : 0.0) << ','
      << (featMask.empty() ? std::string("none") : [&] { std::string m = featMask; std::replace(m.begin(), m.end(), ',', '+'); return m; }()) << ',' << fading << ',' << g_cfg.wE << ',' << g_cfg.wF << ','
      << g_cfg.ucbGamma << ',' << g_cfg.ucbC << '/' << g_cfg.ucbWait << ',' << areaX << ',' << areaY;
    NS_LOG_UNCOND(r.str());
#if LEGATO_HAVE_GYM
    if (g_gym)
    {
        g_gym->NotifySimulationEnd();
    }
#endif
    Simulator::Destroy();
    return 0;
}
