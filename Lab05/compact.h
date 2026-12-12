#pragma once
#include <array>
#if defined(__AVX2__)
#include <immintrin.h>
#endif
#include <vector>
#include <fstream>
#include <cmath>
#include <algorithm>
#include <stdexcept>
#include <cstdint>
namespace lab4 {
struct Group {
 int delay;
 alignas(64) float a[16],u[16],v[16],s[16]{},t[16]{};
 float b;
 void load(std::istream &in){
    uint16_t data[18];float w[32];
    if(!in.read((char*)data,sizeof data)||!in.read((char*)w,sizeof w)||data[0]<256||data[0]>48000||data[1]<16||data[1]>1024)throw std::runtime_error("invalid profile");
    delay=data[0];double r=exp(-1./data[1]);b=-r*r;
    for(int i=0;i<16;++i){
        double z=data[i+2]*6.283185307179586/2048.;
        if(data[i+2]<1||data[i+2]>1023||!(std::hypot(w[i],w[i+16])<1))throw std::runtime_error("invalid mode");
        a[i]=2*r*cos(z);u[i]=w[i];v[i]=-r*(w[i]*cos(z)+w[i+16]*sin(z));
    }
 }
#if defined(__AVX2__)
 void process(const float* x,__m256* out,int n){
    auto a0=_mm256_load_ps(a),a1=_mm256_load_ps(a+8),b0=_mm256_set1_ps(b);
    auto s0=_mm256_load_ps(s),s1=_mm256_load_ps(s+8),t0=_mm256_load_ps(t),t1=_mm256_load_ps(t+8);
    auto u0=_mm256_load_ps(u),u1=_mm256_load_ps(u+8),v0=_mm256_load_ps(v),v1=_mm256_load_ps(v+8);
    auto prev=_mm256_set1_ps(x[-1]);
    for(int i=0;i<n;++i){
        auto curr=_mm256_set1_ps(x[i]);
        auto h0=_mm256_fmadd_ps(u0,curr,_mm256_mul_ps(v0,prev));
        auto h1=_mm256_fmadd_ps(u1,curr,_mm256_mul_ps(v1,prev));
        auto q0=_mm256_fmadd_ps(a0,s0,_mm256_fmadd_ps(b0,t0,h0));
        auto q1=_mm256_fmadd_ps(a1,s1,_mm256_fmadd_ps(b0,t1,h1));
        t0=s0;s0=q0;t1=s1;s1=q1;prev=curr;
        out[i]=_mm256_add_ps(out[i],_mm256_add_ps(q0,q1));
    }
    _mm256_store_ps(s,s0);_mm256_store_ps(s+8,s1);_mm256_store_ps(t,t0);_mm256_store_ps(t+8,t1);
 }
#else
 void process(const float* x,float (*out)[16],int n){
    for(int i=0;i<n;++i)for(int j=0;j<16;++j){
        float q=a[j]*s[j]+(b*t[j]+(u[j]*x[i]+v[j]*x[i-1]));
        t[j]=s[j];s[j]=q;out[i][j]+=q;
    }
 }
#endif
};
struct Tail {
 // One-pole shelf, bilinear transform. Both endpoint gains are bounded
 // by unity, so the two cascaded shelves cannot boost the feedback loop.
 struct Shelf {
    float a=0,b=1,c=0,z=0;
    void set(float hz,float lo,float hi){
        float k=std::tan(3.14159265f*hz/96000.f);
        a=(1-k)/(1+k);b=(hi+k*lo)/(1+k);c=(k*lo-hi)/(1+k);
    }
    float tick(float x){float y=b*x+z;z=c*x+a*y;return y;}
 };
 struct Line {
    Shelf low,high;
    int nominal=0,target=0;
    float offset=-1;
    float readRoom(float x){
        if(offset<0)offset=float(target);
        offset+=std::clamp(float(target)-offset,-.125f,.125f);
        const int i=int(offset);
        int q=p+i;
        if(q>=int(z.size()))q-=int(z.size());
        const int next=q+1==int(z.size())?0:q+1;
        const float y=z[q]+(offset-i)*(z[next]-z[q]);
        tick(x);
        return y;
    }
    std::vector<float> z;int p=0;float g=0,lp=0;
    float tick(float x){float v=z[p];z[p]=x;if(++p==int(z.size()))p=0;return v;}
 };
 float scatter=.64f,co=.70710678f,si=.70710678f;
 bool edited=false;
 Line line[8],ap[2][4];float fb[8]{};
 explicit Tail(double rt){
    int d[]={1619,2039,2411,2777,2893,3307,3707,3822};
    for(int i=0;i<8;i++){
        line[i].nominal=d[i];line[i].z.resize(d[i]+d[i]/2);line[i].target=d[i]/2;line[i].g=exp(-6.90775528*d[i]/(96000.*rt));
        int ad[]={113,307,463,809,149,251,521,733};ap[i/4][i%4].z.resize(ad[i]);
    }
 }
 void tick(float l,float r,float& a,float& b){
    float x[2]={l,r};
    for(int j=0;j<2;j++)for(auto& f:ap[j]){
        float z=f.z[f.p]-scatter*x[j];f.tick(x[j]+scatter*z);x[j]=z;
    }
    for(int i=0;i<8;i++){
        auto& f=line[i];float v=f.readRoom(fb[i]+x[i&1]*.5f);
        f.lp+=.65f*(v-f.lp);fb[i]=edited?f.high.tick(f.low.tick(f.lp)):f.lp*f.g;
    }
    for(int m=1;m<8;m*=2)for(int j=0;j<8;j+=2*m)for(int k=j;k<j+m;k++){
        float t=fb[k],u=fb[k+m];
        fb[k]=co*t+si*u;fb[k+m]=si*t-co*u;
    }

    a=fb[3];b=fb[6];
 }
};
struct Bass {
    double seconds=1;
    double c[16]{},s[16]{},u[16]{},v[16]{},x[16]{},y[16]{};int d=0;
    void load(std::istream& f){
        double rt;
        if(!(f>>d>>rt)||d<256||d>48000||!(rt>.1&&rt<10))throw std::runtime_error("invalid LF");
        seconds=rt;
        for(double& a:u)if(!(f>>a)||!(fabs(a)<1))throw std::runtime_error("bad weight");
        for(double& a:v)if(!(f>>a)||!(fabs(a)<1))throw std::runtime_error("bad weight");
        for(int i=0;i<16;++i){
            double z=(28+6*i)*6.283185307179586/96000,r=exp(-10/(rt*96000));
            c[i]=r*cos(z);s[i]=r*sin(z);
        }
    }
    void process(const float* in,float* out,int n){
        for(int i=0;i<n;++i){
            double a=0;
            #pragma omp simd reduction(+:a)
            for(int j=0;j<16;++j){
                double t=c[j]*x[j]-s[j]*y[j]+in[i];
                y[j]=s[j]*x[j]+c[j]*y[j];x[j]=t;
                a+=u[j]*t-v[j]*y[j];
            }
            out[i]+=float(a);
        }
    }
};
struct Engine {
 Bass low[4];
 Tail::Shelf vlf[2];
 void bass(std::istream& f){for(auto& path:low)path.load(f);}
 std::vector<Group> groups[4];std::vector<float> hist[2];int pos=0;
 Tail tail;float gain;int lag;float wet[2][4096]{};
 Engine(std::istream& f,double rt,float level,int offset):tail(rt),gain(level),lag(offset){
    if(!(rt>.1 && rt<=10 && level>=0 && level<=4 && lag>=0 && lag<4096))throw std::runtime_error("invalid tuning");
    uint32_t count;if(!f.read((char*)&count,4)||count<1||count>128)throw std::runtime_error("bad profile");
    for(auto& h:hist)h.resize(131072);
    for(auto& path:groups){path.resize(count);for(auto& g:path)g.load(f);}
 }
 void reset() noexcept {
    pos=0;
    for(auto& h:hist)std::fill(h.begin(),h.end(),0.f);
    for(auto& path:groups)for(auto& g:path)for(int i=0;i<16;++i)g.s[i]=g.t[i]=0;
    for(auto& l:low)for(int i=0;i<16;++i)l.x[i]=l.y[i]=0;
    for(auto& channel:wet)for(auto& v:channel)v=0;
    for(auto& v:tail.fb)v=0;
    for(auto& filter:vlf)filter.z=0;
    auto clear=[](Tail::Line& l){std::fill(l.z.begin(),l.z.end(),0.f);l.lp=0;l.p=0;l.low.z=l.high.z=0;l.offset=-1;};
    for(auto& line:tail.line)clear(line);
    for(auto& channel:tail.ap)for(auto& line:channel)clear(line);
 }
 void process(const float*l,const float*r,int n,float*a,float*b){
    while(n){
        int m=std::min({n,256,65536-pos});
        for(int i=0;i<m;i++){
            hist[0][pos+i]=hist[0][pos+i+65536]=l[i];
            hist[1][pos+i]=hist[1][pos+i+65536]=r[i];
            a[i]=b[i]=0;
        }
        for(int ch=0;ch<2;ch++){
#if defined(__AVX2__)
            __m256 sum[256]{};
#else
            alignas(64) float sum[256][16]{};
#endif
            for(int j=ch;j<4;j+=2)for(auto& g:groups[j])g.process(hist[j/2].data()+65536+pos-g.delay,sum,m);
            for(int i=0;i<m;i++){
#if defined(__AVX2__)
                auto t=_mm_add_ps(_mm256_castps256_ps128(sum[i]),_mm256_extractf128_ps(sum[i],1));
                t=_mm_add_ps(t,_mm_movehl_ps(t,t));
                (ch?b:a)[i]+=_mm_cvtss_f32(_mm_add_ss(t,_mm_shuffle_ps(t,t,85)));
#else
                for(float value:sum[i])(ch?b:a)[i]+=value;
#endif
            }
        }
        for(int i=0;i<m;++i){
            int p=(pos+i)&4095;wet[0][p]=a[i];wet[1][p]=b[i];
            int q=(p+4096-lag)&4095;
            float vl,vr;tail.tick(wet[0][q],wet[1][q],vl,vr);
            a[i]+=gain*vl;b[i]+=gain*vr;
        }
        for(int j=0;j<4;++j)if(low[j].d)low[j].process(hist[j/2].data()+65536+pos-low[j].d,j%2?b:a,m);
        if(tail.edited)for(int i=0;i<m;i++){
            a[i]=vlf[0].tick(a[i]);b[i]=vlf[1].tick(b[i]);
        }
        pos=(pos+m)&65535;n-=m;l+=m;r+=m;a+=m;b+=m;
    }
 }
};
}
