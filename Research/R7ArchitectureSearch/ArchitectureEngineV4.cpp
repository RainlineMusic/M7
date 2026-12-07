#include "ArchitectureEngineV4.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
#include <omp.h>

namespace r7search {
namespace {
constexpr int kSources=2, kDestinations=2, kMaxStages=6;
constexpr int kBands=5;
constexpr double kPi=3.1415926535897932384626433832795;
constexpr double kLog001=6.907755278982137;
constexpr double kFractions[9]={0.,.01,.03,.075,.175,.35,.60,.82,1.};
constexpr int kNetworkRingSlots=kSources*kMaxNetworks*kMaxLines;
constexpr int kAllpassRingSlots=kSources*kDestinations*kMaxStages;
constexpr int kRingSlots=kNetworkRingSlots+kAllpassRingSlots;

inline uint32_t mixBits(uint32_t x) {
    x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu; x^=x>>16;
    return x;
}
inline float unit(uint32_t x) { return float(mixBits(x)&0x00ffffffu)/16777215.f; }
inline float signFor(uint32_t x) { return (mixBits(x)&1u)?1.f:-1.f; }
inline int nextPow2(int x) { int r=1; while(r<x)r<<=1; return r; }
inline float clampf(float x,float lo,float hi) { return std::max(lo,std::min(hi,x)); }

struct BandCoeffs { float b0=0.f,b1=0.f,b2=0.f,a1=0.f,a2=0.f; };
struct FilterState { float z1=0.f,z2=0.f; };
inline float filterBand(float x,const BandCoeffs& c,FilterState& s) {
    const float y=c.b0*x+s.z1;
    s.z1=c.b1*x-c.a1*y+s.z2;
    s.z2=c.b2*x-c.a2*y;
    return y;
}

struct NetConfig {
    int lines=8, matrix=0, routeIn=0, routeOut=0;
    uint32_t seed=1;
    float gain=1.f, t60=2.f, lowT60=1.f, highT60=.65f;
    float lowHz=180.f, highHz=7000.f, vlfHz=0.f;
    std::array<int,kMaxLines> delay{};
    std::array<float,kMaxLines> feedback{}, gLow{}, gHigh{}, aLow{}, aHigh{};
    std::array<float,kMaxLines> bL{},bR{},cL{},cR{},house{};
    std::array<float,kMaxLines> wBL{},wBR{},wCL{},wCR{};
    std::array<float,kMaxLines*kMaxLines> dense{};
};

struct Evaluator {
    double fs,dspFs;
    int frames, ringCap, ringMask;
    std::vector<float> ring;
    std::vector<uint16_t> stamp;
    uint16_t generation=1;
    std::array<int,kRingSlots> pos{};
    std::array<std::array<std::array<float,kMaxLines>,kMaxNetworks>,kSources> lpLow{},lpHigh{};
    std::array<std::array<std::array<float,kDestinations>,kMaxNetworks>,kSources> vlfIn{},vlfOut{};
    std::array<NetConfig,kMaxNetworks> net{};
    std::array<std::array<int,kMaxStages>,kDestinations> apDelay{};
    std::array<std::array<float,kMaxStages>,kDestinations> apGain{};
    std::array<std::array<float,kMaxStages>,kDestinations> apLow{};
    std::array<std::array<float,kMaxLines>,kMaxNetworks> phase{},phaseInc{},modSamples{},modOffset{};
    std::array<std::array<float,kDestinations>,kSources> downLP{},upFrom{},upTo{};
    std::array<BandCoeffs,kBands> bandCoeffs{};
    std::array<std::array<FilterState,kBands>,kSources*kDestinations> bandOutState{},bandTargetState{};
    int networks=1,diffType=0,stages=0;
    float cross=0.f, globalGain=1.f, apBase=.008f,apSpread=.7f;
    float apCoeff=.55f,modDepthMs=0.f,modRateHz=.35f,inputAlpha=1.f;
    int divisor=1;
    uint32_t seed=1;
    std::array<int,9> bounds{};

    explicit Evaluator(double rate,int n):fs(rate),dspFs(rate),frames(n) {
        ringCap=nextPow2(std::max(32,int(std::ceil(fs*.13))+4)); ringMask=ringCap-1;
        ring.resize(size_t(kRingSlots)*ringCap);
        stamp.resize(size_t(kRingSlots)*ringCap,0);
        for(int i=0;i<9;++i) bounds[i]=int(std::lround(kFractions[i]*frames));
        const double centers[kBands]={63.,250.,1000.,3500.,6000.};
        for(int b=0;b<kBands;++b){
            const double w=2.*kPi*centers[b]/fs,alpha=std::sin(w)/(2.*.7071067811865476),a0=1.+alpha;
            bandCoeffs[b]={float(alpha/a0),0.f,float(-alpha/a0),float(-2.*std::cos(w)/a0),float((1.-alpha)/a0)};
        }
    }
    inline int netSlot(int src,int ni,int li)const{return (src*kMaxNetworks+ni)*kMaxLines+li;}
    inline int apSlot(int src,int ch,int st)const{return kNetworkRingSlots+src*kDestinations*kMaxStages+ch*kMaxStages+st;}
    inline float read(int slot,int d)const {
        const int at=(pos[slot]-d)&ringMask;
        const size_t ix=size_t(slot)*ringCap+at;
        return stamp[ix]==generation?ring[ix]:0.f;
    }
    inline float readFrac(int slot,int d,float frac)const {
        if(frac<=1.e-6f)return read(slot,d);
        const float t=frac,m=read(slot,d-1),a=read(slot,d),b=read(slot,d+1),c=read(slot,d+2);
        return (-t*(t-1)*(t-2)/6.f)*m
             + ((t+1)*(t-1)*(t-2)*.5f)*a
             - ((t+1)*t*(t-2)*.5f)*b
             + ((t+1)*t*(t-1)/6.f)*c;
    }
    inline void write(int slot,float x) {
        const size_t ix=size_t(slot)*ringCap+pos[slot]; ring[ix]=x; stamp[ix]=generation;
        pos[slot]=(pos[slot]+1)&ringMask;
    }
    void startGeneration() {
        ++generation;
        if(generation==0){std::fill(stamp.begin(),stamp.end(),uint16_t(0));generation=1;}
        pos.fill(0);
        for(auto& src:lpLow)for(auto& n:src)n.fill(0.f);
        for(auto& src:lpHigh)for(auto& n:src)n.fill(0.f);
        for(auto& src:vlfIn)for(auto& n:src)n.fill(0.f);
        for(auto& src:vlfOut)for(auto& n:src)n.fill(0.f);
        for(auto& src:downLP)src.fill(0.f);
        for(auto& src:upFrom)src.fill(0.f);
        for(auto& src:upTo)src.fill(0.f);
        bandOutState={};bandTargetState={};
        for(int ni=0;ni<kMaxNetworks;++ni)for(int li=0;li<kMaxLines;++li)
            phase[ni][li]=float(2.*kPi*unit(net[ni].seed*313u+uint32_t(li*53+29)));
    }
    bool configure(const float* c) {
        networks=std::max(1,std::min(kMaxNetworks,int(std::lround(c[0]))));
        diffType=std::max(0,std::min(3,int(std::lround(c[1]))));
        stages=std::max(0,std::min(kMaxStages,int(std::lround(c[2]))));
        apBase=clampf(c[3],.00025f,.06f); apSpread=clampf(c[4],0.f,1.f);
        apCoeff=clampf(c[5],.05f,.92f);
        cross=clampf(c[6],-1.f,1.f); globalGain=1.f;
        seed=uint32_t(std::max(1.f,std::round(c[8])));
        modDepthMs=clampf(c[9],0.f,1.5f);modRateHz=clampf(c[10],.05f,4.f);
        divisor=int(std::lround(c[11]));if(divisor!=1&&divisor!=2&&divisor!=4&&divisor!=8)divisor=1;
        dspFs=fs/divisor;inputAlpha=divisor==1?1.f:float(1.-std::exp(-2.*kPi*(dspFs*.44)/fs));
        for(int ch=0;ch<kDestinations;++ch)for(int st=0;st<kMaxStages;++st){
            const uint32_t h=seed*131u+uint32_t(ch*911+st*71+17);
            const float ratio=.55f+1.25f*unit(h);
            apDelay[ch][st]=std::max(2,std::min(ringCap-3,int(std::lround(dspFs*apBase*(1.f+apSpread*(ratio-1.f))))));
            apGain[ch][st]=clampf(apCoeff*(.86f+.25f*unit(h+29u)),.05f,.92f);
            apLow[ch][st]=0.f;
        }
        bool stable=true;
        for(int ni=0;ni<networks;++ni){
            const float* p=c+kGlobalHeader+ni*kNetStride;
            NetConfig& q=net[ni];
            q.lines=std::max(4,std::min(kMaxLines,int(std::lround(p[0]))));
            q.matrix=std::max(0,std::min(5,int(std::lround(p[1]))));
            q.gain=clampf(p[2],0.f,3.f); q.t60=clampf(p[3],.08f,12.f);
            q.lowT60=clampf(p[4],.15f,3.f);q.highT60=clampf(p[5],.12f,2.f);
            q.lowHz=clampf(p[6],25.f,float(dspFs*.25));q.highHz=clampf(p[7],100.f,float(dspFs*.47));
            q.routeIn=std::max(0,std::min(4,int(std::lround(p[8]))));
            q.routeOut=std::max(0,std::min(4,int(std::lround(p[9]))));q.seed=uint32_t(std::max(1.f,std::round(p[10])));
            q.vlfHz=clampf(p[11],0.f,float(dspFs*.45));
            const float* delays=p+kNetHeader;const float* feedback=delays+kMaxLines;
            const float* bLWeights=feedback+kMaxLines;const float* bRWeights=bLWeights+kMaxLines;
            const float* cLWeights=bRWeights+kMaxLines;const float* cRWeights=cLWeights+kMaxLines;
            for(int i=0;i<q.lines;++i){
                const double seconds=std::max(.0002,double(delays[i]));
                const int d=int(std::llround(seconds*dspFs));
                if(d<2||d>ringCap-4){stable=false;return false;}
                q.delay[i]=d;
                const double base=std::exp(-kLog001*double(d)/(dspFs*q.t60));
                const double scale=clampf(feedback[i],.45f,1.5f);
                q.feedback[i]=float(base*scale);
                const double gl=std::exp(-kLog001*double(d)/(dspFs*q.t60*q.lowT60))*scale;
                const double gh=std::exp(-kLog001*double(d)/(dspFs*q.t60*q.highT60))*scale;
                if(!std::isfinite(q.feedback[i])||!std::isfinite(gl)||!std::isfinite(gh)
                   ||q.feedback[i]>=.9995f||gl>=.9995||gh>=.9995){stable=false;return false;}
                q.aLow[i]=float(1.-std::exp(-2.*kPi*q.lowHz/dspFs));
                q.aHigh[i]=float(1.-std::exp(-2.*kPi*q.highHz/dspFs));
                // Frequency-dependent feedback is evaluated as a stable pair
                // of complementary one-pole shelves. All poles are contractive.
                q.gLow[i]=float(std::max(0.,gl));
                q.gHigh[i]=float(std::max(0.,gh));
                q.wBL[i]=clampf(bLWeights[i],.1f,3.f);q.wBR[i]=clampf(bRWeights[i],.1f,3.f);
                q.wCL[i]=clampf(cLWeights[i],.1f,3.f);q.wCR[i]=clampf(cRWeights[i],.1f,3.f);
                const float requested=dspFs*.001f*modDepthMs*(.25f+.75f*unit(q.seed*59u+uint32_t(i*19+2)));
                modSamples[ni][i]=std::min(requested,std::max(0.f,float(d-2)-.01f));
                phaseInc[ni][i]=float(2.*kPi*modRateHz*(.65f+.8f*unit(q.seed*229u+uint32_t(i*41)))/dspFs);
            }
            buildVectors(q);
        }
        return stable;
    }
    void buildVectors(NetConfig& q) {
        for(int i=0;i<q.lines;++i){
            const uint32_t h=q.seed*2654435761u+uint32_t(i*197+19);
            const float a=signFor(h),b=signFor(h+0x9e3779b9u);
            const int parity=__builtin_parity(unsigned(i));
            switch(q.routeIn){
                case 0:q.bL[i]=a*q.wBL[i];q.bR[i]=b*q.wBR[i];break;
                case 1:q.bL[i]=(i==0?1.f:0.f);q.bR[i]=(i==1?1.f:0.f);break;
                case 2:q.bL[i]=q.wBL[i];q.bR[i]=(parity?-q.wBR[i]:q.wBR[i]);break;
                case 3:q.bL[i]=((i%2)?0.f:q.wBL[i]);q.bR[i]=((i%2)?q.wBR[i]:0.f);break;
                default:q.bL[i]=a*q.wBL[i];q.bR[i]=((i&1)?-a:a)*q.wBR[i];break;
            }
            switch(q.routeOut){
                case 0:q.cL[i]=a*q.wCL[i];q.cR[i]=b*q.wCR[i];break;
                case 1:q.cL[i]=(i==0?1.f:0.f);q.cR[i]=(i==1?1.f:0.f);break;
                case 2:q.cL[i]=q.wCL[i];q.cR[i]=(parity?-q.wCR[i]:q.wCR[i]);break;
                case 3:q.cL[i]=((i%2)?0.f:q.wCL[i]);q.cR[i]=((i%2)?q.wCR[i]:0.f);break;
                default:q.cL[i]=a*q.wCL[i];q.cR[i]=((i%3)?-a:a)*q.wCR[i];break;
            }
            q.house[i]=signFor(q.seed*911u+uint32_t(i*73+3));
        }
        auto normalise=[&](std::array<float,kMaxLines>& v){double e=0.;for(int i=0;i<q.lines;++i)e+=double(v[i])*v[i];const float k=float(1./std::sqrt(std::max(e,1.e-20)));for(int i=0;i<q.lines;++i)v[i]*=k;};
        normalise(q.bL);normalise(q.bR);normalise(q.cL);normalise(q.cR);
        // Matrix modes are generated as orthogonal transforms at runtime.
        // Dense DCT uses a precomputed orthonormal cosine matrix. Other modes
        // use factored orthogonal transforms and need no candidate IR data.
        if(q.matrix==2){
            for(int row=0;row<q.lines;++row)for(int col=0;col<q.lines;++col){
                const double scale=row==0?std::sqrt(1.0/q.lines):std::sqrt(2.0/q.lines);
                q.dense[row*kMaxLines+col]=float(scale*std::cos(kPi*(col+.5)*row/q.lines));
            }
        } else if(q.matrix==3){
            // Random orthogonal matrix from a reproducible sequence of Givens rotations.
            for(int i=0;i<q.lines;++i)for(int j=0;j<q.lines;++j)q.dense[i*kMaxLines+j]=(i==j?1.f:0.f);
            uint32_t rng=q.seed+0x68bc21ebu;
            const int rotations=2*q.lines;
            for(int k=0;k<rotations;++k){
                rng=mixBits(rng+uint32_t(k+1));int a=int(rng%uint32_t(q.lines));int b=int((rng>>8)%uint32_t(q.lines));if(a==b)b=(b+1)%q.lines;
                const float angle=float((unit(rng+11u)*2.-1.)*kPi);
                const float co=std::cos(angle),si=std::sin(angle);
                for(int col=0;col<q.lines;++col){float x=q.dense[a*kMaxLines+col],y=q.dense[b*kMaxLines+col];q.dense[a*kMaxLines+col]=co*x-si*y;q.dense[b*kMaxLines+col]=si*x+co*y;}
            }
        }
    }
    void matrixMix(const NetConfig& q,std::array<float,kMaxLines>& x)const {
        const int n=q.lines;
        if(q.matrix==0){
            bool power=(n&(n-1))==0;
            if(power){for(int step=1;step<n;step*=2)for(int base=0;base<n;base+=2*step)for(int j=0;j<step;++j){float a=x[base+j],b=x[base+j+step];x[base+j]=a+b;x[base+j+step]=a-b;}const float k=1.f/std::sqrt(float(n));for(int i=0;i<n;++i)x[i]*=k;return;}
        }
        if(q.matrix==1){float dot=0.f;for(int i=0;i<n;++i)dot+=q.house[i]*x[i];const float k=2.f*dot/float(n);for(int i=0;i<n;++i)x[i]-=k*q.house[i];return;}
        if(q.matrix==4){
            for(int step=1;step<n;step*=2)for(int base=0;base<n;base+=2*step)for(int j=0;j<step&&base+j+step<n;++j){
                const float ang=float((unit(q.seed+uint32_t(step*79+j*17+base*3))*1.6-.8)*kPi/2.);const float co=std::cos(ang),si=std::sin(ang);float a=x[base+j],b=x[base+j+step];x[base+j]=co*a+si*b;x[base+j+step]=-si*a+co*b;
            }return;
        }
        if(q.matrix==5){for(int i=0;i+1<n;i+=2){const float ang=float((unit(q.seed+uint32_t(i*29+31))*1.8-.9)*kPi/2.);const float co=std::cos(ang),si=std::sin(ang);float a=x[i],b=x[i+1];x[i]=co*a+si*b;x[i+1]=-si*a+co*b;}return;}
        std::array<float,kMaxLines> y{};
        for(int row=0;row<n;++row){float s=0.f;for(int col=0;col<n;++col)s+=q.dense[row*kMaxLines+col]*x[col];y[row]=s;}
        for(int i=0;i<n;++i)x[i]=y[i];
    }
    inline float allpass(int src,int ch,int stage,float x) {
        const int slot=apSlot(src,ch,stage),d=apDelay[ch][stage];const float g=apGain[ch][stage];
        const float delayed=read(slot,d);const float y=delayed-g*x;write(slot,x+g*y);return y;
    }
    void diffuse(const float input[kSources][kDestinations],float output[kSources][kDestinations]) {
        const float co=std::cos(float(cross*kPi/2.)),si=std::sin(float(cross*kPi/2.));
        for(int src=0;src<kSources;++src){float a=input[src][0],b=input[src][1];
            if(diffType==0||stages==0){output[src][0]=a;output[src][1]=b;continue;}
            for(int st=0;st<stages;++st){
                const float ya=allpass(src,0,st,a),yb=allpass(src,1,st,b);
                if(diffType==1){a=ya;b=yb;} // Schroeder all-pass cascade
                else if(diffType==2){ // Nested all-pass ordering, with a bounded outer feedback feed.
                    const float bleed=.15f*apGain[0][st];a=ya+bleed*b;b=yb-bleed*a;
                } else { // True-stereo multichannel diffuser.
                    a=co*ya+si*yb;b=-si*ya+co*yb;
                }
            }
            output[src][0]=a;output[src][1]=b;
        }
    }
    void processSample(const float raw[kSources][kDestinations],float out[kSources][kDestinations]) {
        float excitation[kSources][kDestinations]{};diffuse(raw,excitation);
        for(int ni=0;ni<networks;++ni)for(int li=0;li<net[ni].lines;++li){
            modOffset[ni][li]=std::sin(phase[ni][li])*modSamples[ni][li];
            phase[ni][li]+=phaseInc[ni][li];if(phase[ni][li]>=float(2.*kPi))phase[ni][li]-=float(2.*kPi);
        }
        // V3 couples the two input-side FDN state vectors inside each network.
        // The rotation is orthogonal, so the cross-stereo links change routing
        // and modal structure without adding energy or compromising stability.
        const float stereoCo=std::sqrt(std::max(0.f,1.f-cross*cross));
        const float stereoSi=cross;
        for(int ni=0;ni<networks;++ni){
            const NetConfig& q=net[ni];
            std::array<std::array<float,kMaxLines>,kSources> delayed{},feedback{};
            std::array<std::array<float,kDestinations>,kSources> ex{};
            float vlfAlpha=0.f;
            if(q.vlfHz>0.f)vlfAlpha=float(1.-std::exp(-2.*kPi*q.vlfHz/dspFs));
            for(int src=0;src<kSources;++src){
                ex[src][0]=excitation[src][0];ex[src][1]=excitation[src][1];
                if(q.vlfHz>0.f){
                    for(int ch=0;ch<kDestinations;++ch){
                        vlfIn[src][ni][ch]+=vlfAlpha*(ex[src][ch]-vlfIn[src][ni][ch]);
                        ex[src][ch]=vlfIn[src][ni][ch];
                    }
                }
                for(int li=0;li<q.lines;++li){
                    const int slot=netSlot(src,ni,li);const float offset=modOffset[ni][li];
                    const int whole=int(std::floor(offset));const float frac=offset-whole;
                    const float d=offset==0.f?read(slot,q.delay[li]):readFrac(slot,q.delay[li]+whole,frac);delayed[src][li]=d;
                    const float low=lpLow[src][ni][li]+q.aLow[li]*(d-lpLow[src][ni][li]);lpLow[src][ni][li]=low;
                    const float high=lpHigh[src][ni][li]+q.aHigh[li]*(d-lpHigh[src][ni][li]);lpHigh[src][ni][li]=high;
                    const float gm=q.feedback[li],gl=q.gLow[li],gh=q.gHigh[li];
                    feedback[src][li]=gm*d+(gl-gm)*low+(gh-gm)*(d-high);
                }
                matrixMix(q,feedback[src]);
            }
            float sums[kSources][kDestinations]{};
            for(int li=0;li<q.lines;++li){
                const float f0=feedback[0][li],f1=feedback[1][li];
                feedback[0][li]=stereoCo*f0+stereoSi*f1;
                feedback[1][li]=-stereoSi*f0+stereoCo*f1;
            }
            for(int src=0;src<kSources;++src){
                for(int li=0;li<q.lines;++li){
                    const float in=feedback[src][li]+q.bL[li]*ex[src][0]+q.bR[li]*ex[src][1];
                    write(netSlot(src,ni,li),in);
                    sums[src][0]+=delayed[src][li]*q.cL[li];
                    sums[src][1]+=delayed[src][li]*q.cR[li];
                }
                if(q.vlfHz>0.f){
                    for(int ch=0;ch<kDestinations;++ch){
                        vlfOut[src][ni][ch]+=vlfAlpha*(sums[src][ch]-vlfOut[src][ni][ch]);
                        sums[src][ch]=vlfOut[src][ni][ch];
                    }
                }
                out[src][0]+=q.gain*sums[src][0];out[src][1]+=q.gain*sums[src][1];
            }
        }
        for(int src=0;src<kSources;++src)for(int ch=0;ch<kDestinations;++ch)out[src][ch]*=globalGain;
    }
    void hostSample(const float raw[kSources][kDestinations],float out[kSources][kDestinations],int frame) {
        float down[kSources][kDestinations]{};
        for(int src=0;src<kSources;++src)for(int ch=0;ch<kDestinations;++ch){
            downLP[src][ch]+=inputAlpha*(raw[src][ch]-downLP[src][ch]);
            down[src][ch]=divisor==1?raw[src][ch]:downLP[src][ch];
        }
        if(frame%divisor==0){
            for(int src=0;src<kSources;++src)for(int ch=0;ch<kDestinations;++ch)upFrom[src][ch]=upTo[src][ch];
            float internalOut[kSources][kDestinations]{};processSample(down,internalOut);
            for(int src=0;src<kSources;++src)for(int ch=0;ch<kDestinations;++ch)upTo[src][ch]=internalOut[src][ch];
        }
        if(divisor==1){for(int src=0;src<kSources;++src)for(int ch=0;ch<kDestinations;++ch)out[src][ch]=upTo[src][ch];return;}
        const float frac=float(frame%divisor)/float(divisor);
        for(int src=0;src<kSources;++src)for(int ch=0;ch<kDestinations;++ch)
            out[src][ch]=upFrom[src][ch]+frac*(upTo[src][ch]-upFrom[src][ch]);
    }
    void evaluate(const float* c,const float* target,float* m) {
        std::fill_n(m,kMetricCount,0.f);
        if(!configure(c)){m[0]=m[1]=m[2]=1.e6f;return;}
        startGeneration();
        double targetE=0.,errorE=0.,outputE=0.;float targetPeak=0.f,errorPeak=0.f;
        double segTarget[8]{},segError[8]{},segOut[8]{};
        double pathTarget[4]{},pathError[4]{},pathOut[4]{};float pathPeak[4]{};
        double bandTarget[kBands]{},bandError[kBands]{},bandOut[kBands]{};
        // The two unit impulses are independent but evaluated in one pass.
        for(int i=0;i<frames;++i){
            float raw[kSources][kDestinations]{};
            if(i==0){raw[0][0]=1.f;raw[1][1]=1.f;}
            float out[kSources][kDestinations]{};
            hostSample(raw,out,i);
            for(int src=0;src<kSources;++src)for(int ch=0;ch<kDestinations;++ch)
                if(!std::isfinite(out[src][ch])||std::abs(out[src][ch])>1.e4f){std::fill_n(m,kMetricCount,1.e6f);return;}
            int seg=0;while(seg<7&&i>=bounds[seg+1])++seg;
            for(int src=0;src<2;++src)for(int ch=0;ch<2;++ch){
                const int path=src*2+ch;const float y=target[path*frames+i],z=out[src][ch],e=z-y;
                const double yy=double(y)*y,ee=double(e)*e,zz=double(z)*z;
                targetE+=yy;errorE+=ee;outputE+=zz;segTarget[seg]+=yy;segError[seg]+=ee;segOut[seg]+=zz;
                pathTarget[path]+=yy;pathError[path]+=ee;pathOut[path]+=zz;
                targetPeak=std::max(targetPeak,std::abs(y));errorPeak=std::max(errorPeak,std::abs(e));pathPeak[path]=std::max(pathPeak[path],std::abs(e));
                for(int b=0;b<kBands;++b){
                    const float fb=filterBand(z,bandCoeffs[b],bandOutState[path][b]);
                    const float fy=filterBand(y,bandCoeffs[b],bandTargetState[path][b]);
                    const double ferror=double(fb)-fy;
                    bandTarget[b]+=double(fy)*fy;bandError[b]+=ferror*ferror;bandOut[b]+=double(fb)*fb;
                }
            }
        }
        const double eps=1.e-30;const float tp=std::max(targetPeak,1.e-30f);
        m[0]=float(std::sqrt(errorE/std::max(targetE,eps)));
        m[1]=errorPeak/tp;m[2]=float(std::sqrt(outputE/std::max(targetE,eps)));
        for(int s=0;s<8;++s){const double r=std::max(segTarget[s],eps);m[3+2*s]=float(std::sqrt(segError[s]/r));m[4+2*s]=float(std::sqrt(segOut[s]/r));}
        for(int p=0;p<4;++p){const double r=std::max(pathTarget[p],eps);m[19+p]=float(std::sqrt(pathError[p]/r));m[23+p]=float(std::sqrt(pathOut[p]/r));m[27+p]=pathPeak[p]/tp;}
        for(int b=0;b<kBands;++b){const double r=std::max(bandTarget[b],eps);m[31+b]=float(std::sqrt(bandError[b]/r));m[36+b]=float(std::sqrt(bandOut[b]/r));}
    }
    bool render(const float* c,const float* input,float* output,int n) {
        if(!configure(c))return false;
        startGeneration();
        for(int i=0;i<n;++i){
            float raw[kSources][kDestinations]{};
            raw[0][0]=input[2*i];raw[1][1]=input[2*i+1];
            float out[kSources][kDestinations]{};hostSample(raw,out,i);
            for(int src=0;src<kSources;++src)for(int ch=0;ch<kDestinations;++ch)
                if(!std::isfinite(out[src][ch])||std::abs(out[src][ch])>1.e4f)return false;
            output[2*i]=out[0][0]+out[1][0];output[2*i+1]=out[0][1]+out[1][1];
        }
        return true;
    }
};
}

int evaluateBatch(double sampleRate,const float* candidates,const float* target,int frames,int count,float* metrics) {
    if(!candidates||!target||!metrics||sampleRate<8000.||frames<16||count<1)return 1;
    try {
        std::atomic<int> completed{0};
#pragma omp parallel
        {
            Evaluator engine(sampleRate,frames);
#pragma omp for schedule(dynamic,8)
            for(int i=0;i<count;++i){
                engine.evaluate(candidates+size_t(i)*kCandidateSize,target,metrics+size_t(i)*kMetricCount);
                const int done=++completed;
                if(done%10000==0){
#pragma omp critical
                    {std::fprintf(stderr,"architecture progress %d/%d\n",done,count);std::fflush(stderr);}
                }
            }
        }
        return 0;
    }catch(...){return 1;}
}

int renderAudio(double sampleRate,const float* candidate,const float* input,int frames,float* output) {
    if(!candidate||!input||!output||sampleRate<8000.||frames<1)return 1;
    try {Evaluator engine(sampleRate,frames);return engine.render(candidate,input,output,frames)?0:2;}
    catch(...){return 1;}
}
}

extern "C" int r7_architecture_search_batch(double sampleRate,const float* candidates,
                                             const float* target,int frames,int count,float* metrics){
    return r7search::evaluateBatch(sampleRate,candidates,target,frames,count,metrics);
}
extern "C" int r7_architecture_render(double sampleRate,const float* candidate,
                                      const float* inputInterleaved,int frames,float* outputInterleaved){
    return r7search::renderAudio(sampleRate,candidate,inputInterleaved,frames,outputInterleaved);
}
