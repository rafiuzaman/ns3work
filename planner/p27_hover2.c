/* p27_hover2.c -- hover points planned in advance from past traffic.
 * hover NVEH "x:y;x:y" AREAX AREAY KMAX trace1.tcl trace2.tcl ...   (positions every 10 s from 30 to 190 s, first NVEH vehicles)
 *  cover  : greedy maximum of the expected delivery (weights 0.96,0.6,0.35,0.2 for 1..4 hops; ground 250 m, air 450 m, altitude 100 m)
 *  kmeans : centres of the vehicle positions (Lloyd, 20 seeded starts), no knowledge of radio paths
 *  spread : K cells of an even grid over the area, no knowledge of the traffic
 * Prints: HOVER,<method>,<K>,x:y;x:y,<expected delivery on the same samples> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define MV 220
#define MS 900
typedef struct{double x,y;}P;
static P v[MS][MV],R[8]; static char ok[MS][MV]; static int nv,nr,ns; static const double W[5]={0,.96,.6,.35,.2};
static double sq(P a,P b){return (a.x-b.x)*(a.x-b.x)+(a.y-b.y)*(a.y-b.y);}
static double val(int s,P*u,int k){int N=nv+k,h=0,t=0;static int d[MV+16],q[MV+16];double g2=250.*250,a2=450.*450-100.*100,uu=450.*450;
 for(int i=0;i<N;i++){d[i]=99;if(i<nv&&!ok[s][i]){d[i]=-1;continue;}P p=i<nv?v[s][i]:u[i-nv];for(int r=0;r<nr;r++)if(sq(p,R[r])<=(i<nv?g2:a2)){d[i]=1;q[t++]=i;break;}}
 while(h<t){int x=q[h++];if(d[x]>=4)continue;P p=x<nv?v[s][x]:u[x-nv];for(int i=0;i<N;i++)if(d[i]==99){P z=i<nv?v[s][i]:u[i-nv];if(sq(p,z)<=((x<nv&&i<nv)?g2:(x>=nv&&i>=nv)?uu:a2)){d[i]=d[x]+1;q[t++]=i;}}}
 double r=0;for(int i=0;i<nv;i++)if(d[i]>0&&d[i]<=4)r+=W[d[i]];return r;}
static double all(P*u,int k){double e=0,n=0;for(int s=0;s<ns;s++){e+=val(s,u,k);for(int i=0;i<nv;i++)n+=ok[s][i];}return e/n;}
static void out(const char*m,P*u,int k){printf("HOVER,%s,%d,",m,k);for(int i=0;i<k;i++)printf("%s%.0f:%.0f",i?";":"",u[i].x,u[i].y);printf(",%.4f\n",all(u,k));}
/* TSEL="lo-hi,lo-hi": only samples in these windows */
static int insel(double t){char*e=getenv("TSEL");if(!e)return 1;while(*e){double lo,hi;int n=0;if(sscanf(e,"%lf-%lf%n",&lo,&hi,&n)!=2)return 0;if(t>=lo&&t<hi)return 1;e+=n;if(*e==',')e++;}return 0;}
int main(int c,char**a){double TE=getenv("TEND")?atof(getenv("TEND")):190;nv=atoi(a[1]);char b[400];strcpy(b,a[2]);for(char*s=strtok(b,";");s;s=strtok(0,";")){sscanf(s,"%lf:%lf",&R[nr].x,&R[nr].y);nr++;}
 double X=atof(a[3]),Y=atof(a[4]);int KM=atoi(a[5]);
 for(int f=6;f<c;f++){FILE*F=fopen(a[f],"r");if(!F){perror(a[f]);return 2;}char l[300];int id;double t,x,y,sp;int base=ns;
  while(fgets(l,300,F))if(sscanf(l,"$ns_ at %lf \"$node_(%d) setdest %lf %lf %lf",&t,&id,&x,&y,&sp)==5&&id<nv&&t>=30&&t<TE&&fmod(t,10)<1e-6&&insel(t)){int s=base+(int)((t-30)/10);if(s>=MS)continue;v[s][id]=(P){x,y};ok[s][id]=1;if(s+1>ns)ns=s+1;}
  fclose(F);}
 out("none",0,0);
 P u[8];for(int K=1;K<=KM;K++){double be=-1;P bp={0,0};for(double x=0;x<=X;x+=100)for(double y=0;y<=Y;y+=100){u[K-1]=(P){x,y};double e=0;for(int s=0;s<ns;s++)e+=val(s,u,K);if(e>be+1e-9){be=e;bp=u[K-1];}}u[K-1]=bp;out("cover",u,K);}
 for(int K=1;K<=KM;K++){srand(1);double be=1e30;P bu[8];for(int st=0;st<20;st++){P w[8];for(int k=0;k<K;k++){int s,i;do{s=rand()%ns;i=rand()%nv;}while(!ok[s][i]);w[k]=v[s][i];}double e=0;
   for(int it=0;it<60;it++){double sx[8]={0},sy[8]={0},n[8]={0};e=0;for(int s=0;s<ns;s++)for(int i=0;i<nv;i++)if(ok[s][i]){int bk=0;double bd=1e30;for(int k=0;k<K;k++){double d=sq(v[s][i],w[k]);if(d<bd){bd=d;bk=k;}}e+=bd;sx[bk]+=v[s][i].x;sy[bk]+=v[s][i].y;n[bk]++;}for(int k=0;k<K;k++)if(n[k])w[k]=(P){sx[k]/n[k],sy[k]/n[k]};}
   if(e<be){be=e;memcpy(bu,w,sizeof w);}}out("kmeans",bu,K);}
 for(int K=1;K<=KM;K++){int cols=(int)ceil(sqrt(K*X/Y)-1e-9);if(cols<1)cols=1;int rows=(K+cols-1)/cols,n=0;P w[8];for(int r=0;r<rows;r++){int m=K-n<cols?K-n:cols;for(int q=0;q<m;q++)w[n++]=(P){X*(q+.5)/m,Y*(r+.5)/rows};}out("spread",w,K);}
}
