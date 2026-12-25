// Throwaway simulation of four answering-machine chips in a circle. Not plugin code.
#pragma once
#include <cmath>
#include <vector>
#include <cstdint>
#include <algorithm>
namespace gb {
constexpr double FS=48000, BASE=8000; constexpr int CELLS=64000; constexpr double PI=3.14159265358979323846;
inline uint32_t hsh(uint32_t a){a^=a>>16;a*=0x7feb352dU;a^=a>>15;a*=0x846ca68bU;a^=a>>16;return a;}
inline float rnd(uint32_t a,uint32_t b){return (hsh(a*2654435761u+hsh(b+77u))&0xffffff)/float(0xffffff);}   // 0..1
struct SVF{ double a=0,b=0; void run(double x,double fc,double q,double&lp,double&hp){fc=std::min(fc,FS*0.45);double x_=PI*fc/FS; double g=x_*(1+x_*x_*(1/3.0+x_*x_*(2/15.0+x_*x_*17/315.0))),k=1/q,d=1/(1+g*(g+k));
  double v3=x-b,v1=d*(a+g*v3),v2=b+g*v1;a=2*v1-a;b=2*v2-b;lp=v2;hp=x-k*v1-v2;} };
struct LP4{SVF s1,s2;double run(double x,double fc){double l,h;s1.run(x,fc,0.5412,l,h);s2.run(l,fc,1.3066,l,h);return l;}};
struct OneP{double z=0;double lp(double x,double fc){double a=1-std::exp(-2*PI*fc/FS);z+=a*(x-z);return z;}double hp(double x,double fc){return x-lp(x,fc);}};

struct Wear { // everything WEAR does to one copy, w = 0..1
  double topFc,lowFc,noise,drive,holes,holeDepth,wow,corner,lo,hi;
  explicit Wear(double w){ topFc=40000*std::pow(1500.0/40000,std::pow(w,0.85)); lowFc=std::pow(30.0,w); noise=w<=0?0:std::pow(10,(-78+36*w)/20);
    drive=0.05+1.2*w; holes=1.7*std::pow(w,1.7); holeDepth=0.3+0.65*w; wow=0.0045*w*w; corner=0.425*(1+6*std::pow(1-w,3)); lo=0.12+0.28*w; hi=0.65-0.22*w;} };

// the one-knob filter, as a separate piece so that the feed can have it too
struct KnobFilter{SVF l,h; double run(double x,double v){double lp,hp,d; double a=std::fabs(v); double lf=v<0?4500*std::pow(170.0/4500,std::pow(a,0.85)):9000; double hf=v>0?25*std::pow(1500.0/25,std::pow(a,0.7)):12;
   l.run(x,lf,0.7071,lp,d); h.run(v<0?x:x,hf,0.7071,d,hp); double b=std::clamp((a-0.02)/0.05,0.0,1.0); return x+b*((v<0?lp:hp*(1+1.8*a*a))-x);}};
struct Channel {
  std::vector<float> mem=std::vector<float>(CELLS+4,0.f); double len=0; // recorded length in cells (fractional, so loops keep time)
  // settings
  double pitch=0,mod=0,filt=0,clicks=0.4;
  // play
  bool playing=false; double pos=0; LP4 smooth, feedSmooth; SVF k1; OneP modLp; double pop=0; double lastOut=0,lastFeed=0,fsm=0; double silence=0;
  // record
  bool rec=false; bool fromCopy=false; double rpos=0,rtarget=0,rlen=0; LP4 aa; OneP top,low,low2; double env=0,gain=1; uint32_t seed=1; double prevCell=0;
  std::vector<float> hole;
  static double clockFor(double semis){return BASE*std::pow(2,std::clamp(semis,-24.0,24.0)/12);}
  void startRec(double seconds,bool copy,uint32_t sd,double w){rec=true;fromCopy=copy;rpos=0;rlen=seconds;rt=0;lastCell=-1;xWas=stepWas=0;seed=sd;env=0;gain=1;aa=LP4();top=OneP();low=OneP();low2=OneP();
    // the places where cells have given up in this copy
    hole.assign(CELLS+4,1.f); if(copy){Wear W(w);double secs=seconds;double n=W.holes*secs;int cnt=(int)std::floor(n+rnd(sd,5));double f=clockFor(pitch);
      for(int i=0;i<cnt;++i){double c=rnd(sd,100+i)*secs*f,l=(0.012+0.10*rnd(sd,200+i)*rnd(sd,300+i))*f,d=1-W.holeDepth*(0.35+0.65*rnd(sd,400+i));
        for(int j=std::max(0,int(c-l*1.5));j<std::min(CELLS,int(c+l*1.5));++j){double t=std::fabs(j-c)/l;double g=t<0.7?d:(t<1.3?d+(1-d)*(0.5-0.5*std::cos(PI*(t-0.7)/0.6)):1);hole[j]=std::min(hole[j],(float)g);}}}}
  double rt=0; int lastCell=-1; double xWas=0,stepWas=0; KnobFilter kf,kfeed;
  // one sample. in = what it would record; partner = the partner's output. returns the output, 'feed' is what the next one records
  double run(double in,double partner,double w,double&feed){
    double m=modLp.lp(partner,700); double md=mod*mod*36*m; double f=clockFor(pitch+md); 
    if(rec){ Wear W(fromCopy?w:0.35); double x=low.hp(in,fromCopy?W.lowFc:40.0);
      double a=std::fabs(x); env+= (a>env?(1-std::exp(-1/(0.004*FS))):(1-std::exp(-1/(0.9*FS))))*(a-env);
      double want=env<0.004?1.0:env<W.lo?W.lo/env:env>W.hi?W.hi/env:1.0; want=std::clamp(want,0.25,fromCopy?2.5:3.0); gain+=(want-gain)*0.0006; x*=gain;
      double dr=fromCopy?W.drive:0.7; x=std::tanh(x*dr)/dr; if(fromCopy) x=top.lp(x,W.topFc);
      x=aa.run(x,(fromCopy?W.corner:0.425)*f);
      double wob=fromCopy?1+W.wow*std::sin(2*PI*std::max(1.0,std::round(rlen*(0.8+1.4*rnd(seed,9))))*rt/rlen):1;
      int c=(int)rpos; if(c!=lastCell&&c<CELLS){lastCell=c; double nz=(fromCopy?W.noise:0.0007); double fr=stepWas>0?(rpos-c)/stepWas:0; double xc=x-fr*(x-xWas);
        double v=xc*hole[c]+nz*(rnd(seed,c+1000)+rnd(seed,c+900000)-1)*(1+3*std::fabs(xc)); v=std::round(v*380)/380; mem[c]=(float)std::clamp(v,-1.0,1.0);}
      xWas=x; stepWas=f*wob/FS;
      rpos+=f*wob/FS; rt+=1/FS;
      if(rt>=rlen-0.5/FS||rpos>=CELLS){rec=false;len=std::min<double>(rpos,CELLS);} }
    double y=0,yf=0;
    if(playing&&len>1){ int c=(int)pos; double st=f/FS; double nx=pos+st; double v; // box-averaged hold: keeps the steps, not host-rate aliasing
      if((int)nx==c||nx>=len) v=mem[c]; else {double fr=(nx-(c+1))/st; int c2=c+1<(int)len?c+1:0; v=mem[c]*(1-fr)+mem[c2]*fr;}
      double gap=0.084*clicks*f; double gg=pos>len-gap?0:1; {int L=std::max(1,(int)len);auto M=[&](int i){return (double)mem[((i%L)+L)%L];};double t=pos-c,p0=M(c-1),p1=M(c),p2=M(c+1),p3=M(c+2);if(c==0)p0=p1;if(c+1>=L)p2=p3=p1;else if(c+2>=L)p3=p2;yf=p1+0.5*t*(p2-p0+t*(2*p0-5*p1+4*p2-p3+t*(3*(p1-p2)+p3-p0)));} y=v*gg; // the chip powers down at the end mark, then starts again
      if(gg==0&&silence==0){pop=0.16*clicks+0.35*clicks*mem[c];silence=1;} 
      pos=nx; if(pos>=len){pos-=len;silence=0;pop=-0.22*clicks;} }
    double sm=smooth.run(y,0.425*f); double fd=yf;
    pop*=std::exp(-1/(0.0022*FS)); double pp=pop;
    double o=kf.run(sm+pp,filt); feed=lastFeed=kfeed.run(fd,filt); return lastOut=o; }
};
struct Limiter{double g=1;double run(double x,double c=0.7){double a=std::fabs(x);double want=a>c?c/a:1;if(want<g)g=want;else g+=(1-g)*0.0004;return x*g;}};
}
