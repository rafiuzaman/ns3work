
// joinstorm2.cc (main study; joinstorm.cc plus makers' retry schedules, burst share, join curve, mk=1 mode)
// joinstorm.cc -- event simulator of LoRaWAN recovery after a power cut (OTAA joins of N devices at once).
// Uplink: capture + inter-SF (Goursaud matrix, as in the ns-3 lorawan module), 8 demodulators per gateway,
// half-duplex gateways. Downlink: RX1 (+5 s, uplink SF) / RX2 (+6 s), airtime limits over a sliding hour.
#include <bits/stdc++.h>
using namespace std;
typedef unsigned long long u64;
static inline u64 mix(u64 x){x+=0x9e3779b97f4a7c15ULL;x=(x^(x>>30))*0xbf58476d1ce4e5b9ULL;x=(x^(x>>27))*0x94d049bb133111ebULL;return x^(x>>31);}
struct Rng{u64 s;Rng(u64 a=0,u64 b=0,u64 c=0){s=mix(mix(mix(a)+b)+c);}double u(){s+=0x9e3779b97f4a7c15ULL;u64 z=s;z=(z^(z>>30))*0xbf58476d1ce4e5b9ULL;z=(z^(z>>27))*0x94d049bb133111ebULL;z^=z>>31;return (z>>11)*(1.0/9007199254740992.0);}
 double n(){double a=1-u(),b=u();return sqrt(-2*log(a))*cos(2*M_PI*b);}double e(double m){return -m*log(1-u());}};
map<string,string> A; double D(string k,double d){return A.count(k)?atof(A[k].c_str()):d;} string S(string k,string d){return A.count(k)?A[k]:d;}
double toa(int pl,int sf,int crc){double ts=pow(2,sf)/125e3;int de=sf>=11;double n=8+max(ceil((8.0*pl-4*sf+28+16*crc)/(4.0*(sf-2*de)))*5,0.0);return (12.25+n)*ts;}
const double GS[6][6]={{6,-16,-18,-19,-19,-20},{-24,6,-20,-22,-22,-22},{-27,-27,6,-23,-25,-25},{-30,-30,-30,6,-26,-28},{-33,-33,-33,-33,6,-29},{-36,-36,-36,-36,-36,6}};
double GL[6][6];
const double SG[6]={-130,-132.5,-135,-137.5,-140,-142.5}, SE[6]={-124,-127,-130,-133,-135,-137};
struct Tx{double s,e;int dev,ch,sf;bool join;vector<char> lock;};
struct Dl{double s,e;int gw,dev,ch,sf;double pw;int band;bool dead;};
struct Dev{vector<double> pl;bool surv,joined;double t0,tj;int att;double used;int per;int sfmin,sfl;Rng r;int typ;double ls=-1e9;double pu=0;int pp=0;bool brst=0;};
struct Ev{double t;int ty,id;bool operator<(const Ev&o)const{return t>o.t||(t==o.t&&id>o.id);}};
int main(int c,char**v){for(int i=1;i<c;i++){string a=v[i];auto p=a.find('=');A[a.substr(0,p)]=a.substr(p+1);}
 int N=D("n",1000),G=D("g",4),M=D("m",300);u64 seed=D("seed",1);double R=D("R",3000),boot=D("boot",5),spread=D("spread",0),H=D("H",24)*3600;
 string region=S("region","EU"),pol=S("pol","tts"),dr=S("dr","up"),bo=S("bo","paced");double jit=D("jit",0.2),period=D("period",900);
 double pdev=D("pdev",14);int demod=D("demod",8);double sh=D("sh",6);int ideal=D("idealup",0);double dlfree=D("dlfree",0);double cap=D("cap",1);
 double marg=D("marg",3);int nch=D("nch",8);int goff=D("goff",0),stepm=D("step",0);int once=D("once",0);
 int rejoinData=D("rdata",1);double wcost=D("wcost",0),gapc=D("gapc",1),gapr=D("gapr",4);long nobud=0,confl=0;double maxu=0;
 bool EU=region=="EU";double lim1=EU?0.01:0.10,lim2=EU?0.10:0.10;double p1=EU?14:27,p2=27;int rx2=EU?12:10;
 for(int i=0;i<6;i++)for(int j=0;j<6;j++)GL[i][j]=cap?pow(10,GS[i][j]/10):(i==j?1e18:0);
 double TJ[13],TA[13],TD[13];for(int s=7;s<=12;s++){TJ[s]=toa(23,s,1);TA[s]=toa((int)D("apl",33),s,0);TD[s]=toa((int)D("dpl",33),s,1);}
 Rng g(seed,777,0);vector<array<double,2>> gp(G);
 if(G==1)gp[0]={0,0};else for(int i=0;i<G;i++){double a=2*M_PI*i/G;gp[i]={0.55*R*cos(a),0.55*R*sin(a)};}
 vector<Dev> d(N+M);for(int i=0;i<N+M;i++){Dev&x=d[i];x.r=Rng(seed,i,5);Rng q(seed,i,9);int ok=0;while(!ok){double a=q.u()*2*M_PI,r=R*sqrt(q.u());x.pl.assign(G,0);double best=1e9;for(int k=0;k<G;k++){double dd=max(10.0,hypot(r*cos(a)-gp[k][0],r*sin(a)-gp[k][1]));x.pl[k]=D("pl0",7.7)+D("ple",37.6)*log10(dd)+sh*q.n();best=min(best,x.pl[k]);}
   for(int s=7;s<=12;s++)if(pdev-best>=SG[s-7]+marg&&min(p1,p2)-best>=SE[s-7]+D("dmarg",1)){x.sfl=s;ok=1;break;}
   if(ok){ok=0;double b2=1e9;for(int k=goff;k<G;k++)b2=min(b2,x.pl[k]);for(int s=7;s<=12;s++)if(pdev-b2>=SG[s-7]+marg&&min(p1,p2)-b2>=SE[s-7]+D("dmarg",1)){x.sfmin=s;ok=1;break;}if(ok)for(int k=0;k<goff;k++)x.pl[k]=400;}}
  x.surv=i>=N;x.joined=x.surv;x.att=0;x.used=0;x.per=0;x.tj=-1;x.t0=x.surv?0:q.u()*boot+q.u()*spread;double w=q.u();x.typ=w<1/3.?0:w<2/3.?1:2;x.brst=w<D("bshare",0);}
 priority_queue<Ev> Q;vector<Tx> T;T.reserve(1<<20);vector<Dl> L;vector<vector<int>> chl(8);vector<vector<pair<double,int>>> lockEnd(G);
 vector<vector<int>> gdl(G);vector<deque<array<double,3>>> used(G);
 for(int i=0;i<N+M;i++)Q.push({d[i].surv?d[i].r.u()*period:d[i].t0,0,i});
 long sent=0,heard=0,ans=0,noair=0,dlost=0,okj=0;long f_col=0,f_dem=0,f_deaf=0,f_sens=0;double air=0;
 long psf[6][2]={};vector<vector<double>> au(2,vector<double>(N+M,0));const int NB=24;vector<long> ds(NB*4,0),dg(NB*4,0);long b0s=0,b0g=0;int left=N;double lastJ=0;vector<double> gwair(G,0);
 double adopt=D("adopt",0);auto isA=[&](int id){return Rng(seed,id,77).u()<adopt;};string bo0=bo;
 const bool mk=D("mk",0);const double mkp=D("mkp",164);vector<array<double,2>> rel(G,{-1.0,-1.0});
 auto perOf=[](double age){return age<3600?0:age<39600?1:2+(int)((age-39600)/86400);};
 auto joinSF=[&](Dev&x)->int{string p=dr;if(bo0=="mix"){int id=&x-&d[0];p=isA(id)?"best":x.typ==1?"sf12":"up";}if(p=="mix")p=x.typ==0?"up":x.typ==1?"sf12":"cycle";
   if(bo0=="share")p=x.brst?"sf12":"up";if(p=="nw")return x.att<2?10:x.att<4?11:12;if(p=="sf12")return 12;if(p=="sf7")return 7;if(p=="best")return stepm?min(12,x.sfl+x.att/stepm):x.sfl;if(p=="up")return min(12,7+x.att/3);if(p=="cycle")return 7+x.att%6;return 12;};
 auto busy=[&](int k,double s,double e){for(int j=(int)gdl[k].size()-1;j>=0;j--){Dl&q=L[gdl[k][j]];if(q.e<s-30)break;if(q.s<e&&q.e>s)return true;}return false;};
 auto bud=[&](int k,int band,double t){double u=0;while(!used[k].empty()&&used[k].front()[0]<t-3600)used[k].pop_front();for(auto&a:used[k])if(!EU||(int)a[2]==band)u+=a[1];return u;};
 double endT=H;
 while(!Q.empty()){Ev ev=Q.top();Q.pop();double t=ev.t;if(t>endT)break;
  if(ev.ty==0){Dev&x=d[ev.id];if(!left&&t>lastJ+60&&!D("full",0))break;Tx y;y.dev=ev.id;y.s=t;y.join=!x.joined;
    if(y.join){y.sf=joinSF(x);y.ch=(int)(x.r.u()*3);y.e=t+TJ[y.sf];sent++;x.att++;x.ls=t;{int pn=perOf(t-x.t0);if(pn!=x.pp){x.pp=pn;x.pu=0;}x.pu+=TJ[y.sf];}x.used+=TJ[y.sf];{double ag=t-x.t0;int w=ag<3600?0:ag<39600?1:2;if(w<2)au[w][ev.id]+=TJ[y.sf];}air+=TJ[y.sf];}
    else{y.sf=D("dsf",0)?(int)D("dsf",0):x.sfmin;y.ch=(int)(x.r.u()*nch);y.e=t+TD[y.sf];if(mk)Q.push({t+mkp,0,ev.id});else if(!once)Q.push({t+(D("pois",0)?x.r.e(period):period*(0.9+0.2*x.r.u())),0,ev.id});}
    y.lock.assign(G,0);int id=T.size();
    for(int k=0;k<G;k++){double p=pdev-x.pl[k];if(p<SG[y.sf-7]){y.lock[k]=0;continue;}auto&le=lockEnd[k];le.erase(remove_if(le.begin(),le.end(),[&](pair<double,int>&a){return a.first<=t;}),le.end());
      if(!mk&&busy(k,t,t+1e-6)){y.lock[k]=3;continue;}if((int)le.size()>=demod){y.lock[k]=2;continue;}le.push_back({y.e,id});y.lock[k]=1;}
    T.push_back(y);auto&cl=chl[y.ch];if(cl.size()>400||(id&255)==0){cl.erase(remove_if(cl.begin(),cl.end(),[&](int a){return T[a].e<t-3;}),cl.end());}cl.push_back(id);Q.push({y.e,1,id});}
  else if(ev.ty==1){Tx&y=T[ev.id];Dev&x=d[y.dev];vector<pair<double,int>> h;bool any1=0,anyC=0,anyD=0,anyB=0;
    for(int k=0;k<G;k++){if(y.lock[k]==2)anyD=1;if(y.lock[k]==3)anyB=1;if(y.lock[k]!=1){if(!(ideal&&y.join&&y.lock[k]))continue;}any1=1;
      if(mk){bool hit=0;for(int j=(int)gdl[k].size()-1;j>=0&&j>(int)gdl[k].size()-30;j--){Dl&q=L[gdl[k][j]];if(q.ch==y.ch&&q.sf==y.sf&&q.s<y.e&&q.e>y.s)hit=1;}if(hit){anyC=1;continue;}}
      if(!mk&&!ideal&&busy(k,y.s,y.e)){anyB=1;continue;}double p=pdev-x.pl[k];double own=pow(10,p/10)*(y.e-y.s);double I[6]={0};
      if(!ideal||!y.join)for(int a:chl[y.ch]){if(a==ev.id)continue;Tx&z=T[a];double o=min(z.e,y.e)-max(z.s,y.s);if(o>0)I[z.sf-7]+=pow(10,(pdev-d[z.dev].pl[k])/10)*o;}
      bool ok=1;for(int s=0;s<6;s++)if(I[s]>0&&own/I[s]<GL[y.sf-7][s]){ok=0;break;}
      if(ok)h.push_back({p,k});else anyC=1;}
    int b=min(NB*4-1,(int)(y.s/900));if(!y.join){if(x.surv){ds[b]++;psf[y.sf-7][0]++;if(!h.empty()){dg[b]++;psf[y.sf-7][1]++;}}continue;}
    double nextMin=y.e+6+TA[rx2]+0.5;bool pend=0;
    if(h.empty()){if(anyC)f_col++;else if(anyB)f_deaf++;else if(anyD)f_dem++;else f_sens++;}
    else{heard++;sort(h.rbegin(),h.rend());
      // candidate order
      struct C{int k,w;double cost;};vector<C> cs;
      auto cost=[&](int k,int w){int s=w==1?y.sf:rx2;double B=w==1?lim1:lim2;return TA[s]/(B*3600);};
      auto feas=[&](int k,int w){int s=w==1?y.sf:rx2;double pw=w==1?p1:p2;return pw-x.pl[k]>=SE[s-7];};
      if(pol=="tts"){for(auto&q:h){cs.push_back({q.second,1,0});cs.push_back({q.second,2,0});}}
      else if(pol=="chirp"){static const double ns=-117.03;double rq=-7.5-2.5*(y.sf-7);vector<int> f;for(auto&q:h)if(min(q.first-ns,10.0+0)-rq>=10)f.push_back(q.second);int k=f.empty()?h[0].second:f[(int)(Rng(seed,ev.id,31).u()*f.size())];cs.push_back({k,1,0});cs.push_back({k,2,0});}
      else if(pol=="bal"){vector<pair<double,int>> o;for(auto&q:h)o.push_back({bud(q.second,1,y.e)/lim1+(EU?bud(q.second,2,y.e)/lim2:0),q.second});sort(o.begin(),o.end());for(auto&q:o){cs.push_back({q.second,1,0});cs.push_back({q.second,2,0});}}
      else if(pol=="cheap"){double rho=D("rho",1.0);for(auto&q:h){int k=q.second;bool f1=feas(k,1),f2=feas(k,2);double c1=cost(k,1),c2=cost(k,2);double mn=min(f1?c1:1e9,f2?c2:1e9);
         for(int w=1;w<=2;w++){if(!(w==1?f1:f2))continue;double cc=w==1?c1:c2;if(cc>rho*mn+1e-12)continue;double B=(w==1?lim1:lim2)*3600,l=B-bud(k,w,y.e);cs.push_back({k,w,l<=0?1e9:cc*B/l});}}
         sort(cs.begin(),cs.end(),[](const C&a,const C&b){return a.cost<b.cost;});}
      else if(pol=="aware"){for(auto&q:h)for(int w=1;w<=2;w++)if(feas(q.second,w)){int k=q.second;double B=(w==1?lim1:lim2)*3600;double left_=B-bud(k,w,y.e);double cc=left_<=0?1e9:cost(k,w)*pow(B/left_,1);cs.push_back({k,w,cc});}
         sort(cs.begin(),cs.end(),[](const C&a,const C&b){return a.cost<b.cost;});
         if(wcost>0){double can=1e9;for(auto&q:h)can=min(can,TA[max(x.sfmin,7)]/(lim1*3600));vector<C> c2;for(auto&q:cs)if(cost(q.k,q.w)<=wcost*max(can,TA[7]/(lim1*3600))||q.w==2)c2.push_back(q);cs=c2;}}
      bool done=0;int why=0;for(auto&q:cs){int s=q.w==1?y.sf:rx2;double st=y.e+(q.w==1?5:6),en=st+TA[s];int band=q.w;double B=(q.w==1?lim1:lim2)*3600;
         if(mk){if(rel[q.k][q.w-1]>st)continue;rel[q.k][q.w-1]=st+TA[s]/(q.w==1?lim1:lim2);}
         else if(!dlfree){if(bud(q.k,band,y.e)+TA[s]>B){why|=1;continue;}if(busy(q.k,st-0.0325,en+0.0325)){why|=2;continue;}}
         Dl z{st,en,q.k,y.dev,q.w==1?y.ch:9,s,q.w==1?p1:p2,band,false};int li=L.size();L.push_back(z);if(!dlfree)gdl[q.k].push_back(li);used[q.k].push_back({st,TA[s],(double)band});maxu=max(maxu,bud(q.k,band,y.e)/B);gwair[q.k]+=TA[s];ans++;Q.push({en,2,li});done=1;pend=1;break;}
      if(!done){noair++;if(why&2)confl++;else nobud++;}}
    if(!pend)Q.push({nextMin,3,y.dev});}
  else if(ev.ty==2){Dl&z=L[ev.id];Dev&x=d[z.dev];bool ok=z.pw-x.pl[z.gw]>=SE[z.sf-7];
    if(ok&&!dlfree)for(int j=ev.id-1;j>=0&&j>ev.id-60;j--){Dl&q=L[j];if(q.ch==z.ch&&q.sf==z.sf&&q.s<z.e&&q.e>z.s&&(z.pw-x.pl[z.gw])-(q.pw-x.pl[q.gw])<6)ok=0;}
    if(ok&&!dlfree)for(int j=ev.id+1;j<(int)L.size()&&j<ev.id+60;j++){Dl&q=L[j];if(q.ch==z.ch&&q.sf==z.sf&&q.s<z.e&&q.e>z.s&&(z.pw-x.pl[z.gw])-(q.pw-x.pl[q.gw])<6)ok=0;}
    if(mk){ok=1;for(int a:chl[z.ch<8?z.ch:0]){Tx&u=T[a];if(z.ch<8&&u.ch==z.ch&&u.sf==z.sf&&u.s<z.e&&u.e>z.s)ok=0;}}
    if(ok&&!x.joined){x.joined=1;x.tj=t;left--;okj++;lastJ=t;if(mk){double n1=t,rl=x.ls+TJ[joinSF(x)]/0.01;while(n1<rl)n1+=mkp;Q.push({n1,0,z.dev});}else if(rejoinData)Q.push({t+x.r.u()*period,0,z.dev});}else if(!ok){dlost++;Q.push({t+1.0,3,z.dev});}}
  else if(ev.ty==3){Dev&x=d[ev.id];if(x.joined)continue;double age=t-x.t0;double dc=age<3600?0.01:age<39600?0.001:0.0001;int nsf=joinSF(x);int lsf=x.att?0:0;(void)lsf;(void)nsf;
    // last airtime
    int save=x.att;x.att--;double la=TJ[joinSF(x)];x.att=save;double nx;if(bo0=="mix")bo=isA(ev.id)?S("abo","paced"):x.typ==0?"paced":x.typ==1?"credit":"lmic";
    if(bo0=="share")bo=x.brst?"credit":"paced";
    if(bo=="paced"){double gap=la/dc;double left_h=1e18;nx=t+max(0.0,gap*(1+jit*x.r.u())-(6+TA[rx2]+0.5))+0.5*x.r.u();if(age>=3600&&0)nx=min(nx,left_h);}
    else if(bo=="credit"){double cand=t+gapc+gapr*x.r.u(),ca=cand-x.t0;int per=ca<3600?0:ca<39600?1:2+(int)((ca-39600)/86400);if(per!=x.per){x.per=per;x.used=0;}double B=per<2?36:8.7;double need=TJ[joinSF(x)];
       if(x.used+need<=B)nx=cand;else{double end=per==0?3600:per==1?39600:39600+86400.0*(per-1);nx=x.t0+end+1+x.r.u()*30;x.per=per+1;x.used=0;}}
    else if(bo=="exp"){double k=min((double)x.att-1,D("kmax",12)),b0=D("b0",0.01),bf=D("bf",2),cp=D("gcap",1800);double gap=min(la/b0*pow(bf,k),max(cp,la/b0));double st=t-(6+TA[rx2]+0.5)-la;nx=max(t+0.1,st+gap*(0.5+x.r.u()));nx=max(nx,st+la/dc*(1+jit*x.r.u()));}
    else if(bo=="genie"){double load=D("load",0.5);double dc2=min(0.01,load*3*(dr=="best"||dr=="sf12"?1:1)/N);double st=t-(6+TA[rx2]+0.5)-la;nx=max(t+0.1,st+la/dc2*(0.5+x.r.u()));}
    else if(bo=="lmic"){int sfn=joinSF(x);double rate=age<900?0:age<3600?512:age<39600?2048:16384;double start=t-(6+TA[rx2]+0.5)-la;nx=max(t+x.r.u()*(255>>(12-sfn)),start+la*rate);}
    else if(bo=="mkfix"){nx=x.ls+mkp;}
    else if(bo=="fix"||bo=="nwave"){ // makers' published schedules; a try that would break the join airtime limit is skipped
      double j2=D("jit2",1),gap;if(bo=="fix"){gap=D("fgap",50);if(D("fdbl",1)&&x.att>=10)gap*=2;nx=max(t,x.ls+gap+j2*x.r.u());}
      else{if(x.att<5){gap=1;nx=t+gapc+gapr*x.r.u();}else{gap=60.0*pow(2,min(7,x.att-5));nx=t+gap+j2*x.r.u();}}
      double need=TJ[joinSF(x)];for(int g2=0;g2<200000;g2++){int pn=perOf(nx-x.t0);double B=pn<2?36:8.7;if(pn!=x.pp||x.pu+need<=B)break;nx+=max(gap,60.0)+j2*x.r.u();}}
    else{nx=t+gapc+gapr*x.r.u();}
    Q.push({nx,0,ev.id});}
 }
 vector<double> tj;for(int i=0;i<N;i++)if(d[i].joined)tj.push_back(d[i].tj);sort(tj.begin(),tj.end());auto q=[&](double p){int k=(int)ceil(p*N)-1;return k>=0&&k<(int)tj.size()?tj[k]/60:-1.0;};
 auto at=[&](double h){return (double)(upper_bound(tj.begin(),tj.end(),h*3600)-tj.begin())/N;};int h1=upper_bound(tj.begin(),tj.end(),3600.0)-tj.begin();long s1=0,g1=0;for(int b=0;b<4;b++){s1+=ds[b];g1+=dg[b];}
 printf("RES seed=%llu n=%d g=%d region=%s pol=%s dr=%s bo=%s spread=%.0f t50=%.1f t90=%.1f t95=%.1f t99=%.1f t100=%.1f h1=%.4f h3=%.4f h12=%.4f joined=%.4f sent=%ld heard=%ld ans=%ld noair=%ld dlost=%ld fcol=%ld fdem=%ld fdeaf=%ld fsens=%ld airdev=%.2f spdr1=%.4f gwair=%.0f nobud=%ld confl=%ld maxu=%.4f\n",seed,N,G,region.c_str(),pol.c_str(),dr.c_str(),bo.c_str(),spread,q(.5),q(.9),q(.95),q(.99),q(1),(double)h1/N,at(3),at(12),(double)tj.size()/N,sent,heard,ans,noair,dlost,f_col,f_dem,f_deaf,f_sens,air/N,s1?(double)g1/s1:0,accumulate(gwair.begin(),gwair.end(),0.0),nobud,confl,maxu);
 long tds=0,tdg=0;for(int b=0;b<NB*4;b++){tds+=ds[b];tdg+=dg[b];}if(D("full",0))printf("DATA sent=%ld got=%ld pdr=%.5f\n",tds,tdg,tds?(double)tdg/tds:0),[&]{for(int i=0;i<6;i++)printf("SF%d %ld %ld\n",i+7,psf[i][0],psf[i][1]);}();
 if(D("audit",0))printf("AUDIT max airtime hour 1: %.1f s, hours 1-11: %.1f s (limit 36)\n",*max_element(au[0].begin(),au[0].end()),*max_element(au[1].begin(),au[1].end()));
 {auto grp=[&](bool b,const char*nm){vector<double> v;int n0=0;for(int i=0;i<N;i++)if(d[i].brst==b){n0++;if(d[i].joined)v.push_back(d[i].tj);}sort(v.begin(),v.end());int k=(int)ceil(.95*n0)-1;double q95=(n0&&k<(int)v.size())?v[k]/60:-1;int c=upper_bound(v.begin(),v.end(),43200.0)-v.begin();printf("GRP %s n=%d t95=%.1f h12=%.4f\n",nm,n0,q95,n0?(double)c/n0:-1);};if(D("bshare",0)>0){grp(1,"burst");grp(0,"even");}}
 if(D("curve",0)){printf("CV");for(int i=1;i<=(int)(H/900);i++)printf(" %d",(int)(upper_bound(tj.begin(),tj.end(),i*900.0)-tj.begin()));printf("\n");}
 if(D("dump",0)){for(double z:tj)printf("J %.2f\n",z);}
}
