#pragma once
#include "compact.h"
#include "../Source/Model.h"
#include <memory>
#include <sstream>
#include <locale>
namespace lab5 {
using lab4::Engine;
// Rate conversion only. Each phase is a normalized windowed sinc.
struct Converter {
    float table[512][48]{},buf[2][2048]{};
    void setup(double ratio) {
        double f=std::min(1.,ratio)*.96;
        for(int p=0;p<512;p++){
            double sum=0;
            for(int i=0;i<48;i++){
                double x=i-23-p/512.,u=3.141592653589793*x;
                sum+=table[p][i]=float((x==0?f:sin(f*u)/u)*(.42+.5*cos(u/24)+.08*cos(u/12)));
            }
            for(auto& a:table[p])a/=float(sum);
        }
    }
    void put(int64_t n,float a,float b){buf[0][n&2047]=a;buf[1][n&2047]=b;}
    float get(int c,double t)const{
        int64_t k=int64_t(floor(t*512+.5));int p=int(k&511);
        auto start=(k-p)/512-23;
        float v=0;for(int i=0;i<48;i++)v+=buf[c][(start+i)&2047]*table[p][i];return v;
    }
    void clear(){for(auto& channel:buf)for(auto& x:channel)x=0;}
};
struct Core {
    double rate,ratio;
    Converter up,down;
    std::unique_ptr<Engine> dsp[8];
    double rt[8]{};float gain[8]{};
    int64_t inPos=0,outPos=0;
    int active=-1,next=-1,fade=0;
    float dec=1,level=1;
    explicit Core(double fs):rate(fs),ratio(96000./fs){
        if(!(fs>=32000 && fs<=192000))throw std::runtime_error("unsupported rate");
        up.setup(ratio);down.setup(1./ratio);
    }
    void load(int j,std::istream& modes,std::istream& bass,double sec,float g,int lag){
        bass.imbue(std::locale::classic());
        auto e=std::make_unique<Engine>(modes,sec,g,lag);e->bass(bass);
        if(rate!=96000){
            // Absorb the fixed SRC delay into the measured propagation delays.
            for(auto& path:e->groups)for(auto& a:path)a.delay-=144;
            for(auto& a:e->low)a.d-=144;
        }
        rt[j]=sec;gain[j]=g;dsp[j]=std::move(e);
    }
    void reset(){
        if(active>=0)dsp[active]->reset();
        if(next>=0)dsp[next]->reset();
        active=next=-1;fade=0;inPos=outPos=0;up.clear();down.clear();
    }
    r7::Params last[8]{};
    bool editing=false;
    void configure(int j,const r7::Params& p){
        using namespace r7;
        auto& e=*dsp[j];auto& t=e.tail;
        auto& old=last[j];
        if(old[Size]==p[Size]&&old[RT]==p[RT]&&old[LF]==p[LF]&&old[LFC]==p[LFC]&&old[HF]==p[HF]&&
           old[HFC]==p[HFC]&&old[Diff]==p[Diff]&&old[Dens]==p[Dens]&&old[VLF]==p[VLF])return;
        old=p;t.edited=true;
        t.scatter=.39f+.05f*p[Diff];
        const float angle=.12f+.066539816f*p[Dens];
        t.co=std::cos(angle);t.si=std::sin(angle);
        // Fitted profile feedback times relative to the measured preset RT.
        constexpr float reference[]={1.8f,1.2f,.7f,.6f,.9f,1.2f,2.f,.55f};
        const double seconds=rt[j]*p[RT]/reference[j];
        for(auto& line:t.line){
            const int length=int(std::lround(line.nominal*(1.+.017*(p[Size]-12.))));
            line.target=int(line.z.size())-length;
            const double k=-6.90775528*length/(96000.*seconds);
            const float lo=float(std::exp(k/p[LF])),mid=float(std::exp(k)),hi=float(std::exp(k/p[HF]));
            const float peak=std::max(lo,mid);
            line.low.set(p[LFC],lo/peak,mid/peak);
            line.high.set(p[HFC],peak,peak*(hi/mid));
        }
        // The fitted modes and FDN also carry sub-bass. Apply the shelf
        // once to their sum, with 120 Hz as the modal VLF transition.
        const float sub=std::pow(10.f,p[VLF]*.05f);
        for(auto& filter:e.vlf)filter.set(120.f/std::sqrt(sub),sub,1.f);
        for(auto& path:e.low)for(int i=0;i<16;++i){
            const double hz=28+6*i,w=hz*6.283185307179586/96000.;
            const double low=1./(1.+std::pow(hz/p[LFC],4.));
            const double decay=path.seconds*p[RT]/reference[j]*std::pow(p[LF],low);
            const double radius=std::exp(-10./(96000.*decay));
            path.c[i]=radius*std::cos(w);path.s[i]=radius*std::sin(w);
        }
    }
    void edited(int j,const float*l,const float*r,int n,float*a,float*b,const r7::Params& p){
        editing=true;
        configure(j,p);
        if(active>=0&&active!=j)configure(active,p);
        if(next>=0&&next!=j)configure(next,p);
        process(j,l,r,n,a,b);
    }
    void render(int j,float*l,float*r,int n,float*a,float*b){
        auto& e=*dsp[j];e.gain=gain[j]*level;
        // P8 has only an early measurement. Supply a synthetic late return
        // when used as a manual excitation profile with the Edit path.
        if(editing&&j==7)e.gain=gain[6];
        if(!editing&&gain[j]!=0)for(auto& z:e.tail.line)z.g=float(exp(-6.90775528*z.nominal/(96000.*rt[j]*dec)));
        e.process(l,r,n,a,b);
    }
    void internal(int j,float*l,float*r,int n,float*a,float*b,float decay,float tail){
        if(active<0){active=j;dec=decay;level=tail;}
        const float k=1.f-expf(-n/2400.f);
        dec+=(decay-dec)*k;level+=(tail-level)*k;
        if(next<0&&active!=j){next=j;fade=0;}
        render(active,l,r,n,a,b);
        if(next>=0){
            float x[512],y[512];render(next,l,r,n,x,y);
            for(int i=0;i<n;++i){
                float p=std::min(1.f,++fade/4800.f);
                a[i]+=p*(x[i]-a[i]);b[i]+=p*(y[i]-b[i]);
            }
            if(fade>=4800){dsp[active]->reset();active=next;next=-1;}
        }
    }
    void process(int j,const float*l,const float*r,int n,float*a,float*b,float decay=1,float tail=1){
        float x[512],y[512],u[512],v[512];
        while(n>0){
            int m=std::min(160,n);
            if(rate==96000){
                std::copy_n(l,m,x);std::copy_n(r,m,y);internal(j,x,y,m,a,b,decay,tail);
            }else{
                for(int i=0;i<m;i++)up.put(inPos+i,l[i],r[i]);
                int count=int(std::ceil((inPos+m)*ratio)-outPos);
                for(int i=0;i<count;i++){
                    double t=(outPos+i-96)/ratio;
                    x[i]=up.get(0,t);y[i]=up.get(1,t);
                }
                if(count)internal(j,x,y,count,u,v,decay,tail);
                for(int i=0;i<count;i++)down.put(outPos+i,u[i],v[i]);
                for(int i=0;i<m;i++){
                    double t=(inPos+i)*ratio-48;
                    a[i]=down.get(0,t);b[i]=down.get(1,t);
                }
                inPos+=m;outPos+=count;
            }
            n-=m;l+=m;r+=m;a+=m;b+=m;
        }
    }
};
}
