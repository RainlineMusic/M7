#include "Engine.h"
#include "../Lab05/Core.h"
#include "Calibration.h"
#include "HardwareParameters.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace r7 {
namespace {
constexpr double pi64=3.14159265358979323846;
constexpr float pi=3.14159265358979323846f, twoPi=2*pi, log60=6.907755279f, invSqrt8=.353553390593f;
float limit(float x,float lo,float hi) noexcept {return std::max(lo,std::min(hi,x));}
float db(float x) noexcept {return std::pow(10.f,x*.05f);}
float level(float x) noexcept {return x<=0?0:db(x-20);}
float pole(float f,float fs) noexcept {return std::exp(-twoPi*limit(f,1.f,fs*.48f)/fs);}
float tiny(float x) noexcept {return std::abs(x)<1.e-23f?0.f:x;}
float randomUnit(unsigned seed) noexcept {
    seed^=seed>>16;seed*=0x7feb352du;seed^=seed>>15;seed*=0x846ca68bu;seed^=seed>>16;
    return float(seed&0xffffu)/65535.f;
}
float sign(unsigned seed) noexcept {return randomUnit(seed)>.5f?1.f:-1.f;}
void rotate(float& a,float& b,float c,float s) noexcept {const float u=a,v=b;a=c*u+s*v;b=-s*u+c*v;}
void scatter4(std::array<float,4>& x) noexcept {
    const float a=x[0]+x[1],b=x[0]-x[1],c=x[2]+x[3],d=x[2]-x[3];
    x={(a+c)*.5f,(b+d)*.5f,(a-c)*.5f,(b-d)*.5f};
}
}
void Engine::Delay::prepare(float capacity) {
    unsigned size=8;while(size<unsigned(std::ceil(capacity))+4u)size*=2;
    buffer.assign(size,0.f);mask=size-1;pos=0;length=target=1;step=0;
}
void Engine::Delay::reset() noexcept {std::fill(buffer.begin(),buffer.end(),0.f);pos=0;length=target;step=0;}
void Engine::Delay::configure(float samples,bool immediate) noexcept {
    target=limit(std::round(samples),1.f,float(mask-2));
    if(immediate){length=target;step=0;}
    else step=(target-length)/controlPeriod;
}
float Engine::Delay::read(float mod) noexcept {
    if(step!=0){length+=step;if((step>0&&length>=target)||(step<0&&length<=target)){length=target;step=0;}}
    const float d=limit(length+mod,mod==0?1.f:2.f,float(mask-3));
    const auto whole=unsigned(d);const float frac=d-float(whole);
    const float a=buffer[(pos-whole)&mask];
    // At rest reads are integer, avoiding artificial HF loss. Linear reads
    // are confined to modulation/parameter transitions.
    if(frac==0)return a;
    const float b=buffer[(pos-whole-1)&mask];
    if(mod==0)return a+frac*(b-a);
    // Four-point Lagrange interpolation for time-varying taps, reducing the
    // artificial HF damping of a linear interpolator.
    const float m=buffer[(pos-whole+1)&mask],c=buffer[(pos-whole-2)&mask];
    const float t=frac;
    return (-t*(t-1)*(t-2)/6)*m
          + ((t+1)*(t-1)*(t-2)*.5f)*a
          - ((t+1)*t*(t-2)*.5f)*b
          + ((t+1)*t*(t-1)/6)*c;
}
void Engine::Delay::push(float x) noexcept {buffer[pos]=tiny(x);pos=(pos+1)&mask;}
float Engine::Biquad::tick(float x) noexcept {
    // Double-precision coefficient and state arithmetic keeps the narrow VLF
    // filters well-conditioned even at 192 kHz.
    const double y=b0*double(x)+z1;
    z1=b1*double(x)-a1*y+z2;z2=b2*double(x)-a2*y;
    if(std::abs(z1)<1.e-23)z1=0;
    if(std::abs(z2)<1.e-23)z2=0;
    return static_cast<float>(y);
}
void Engine::Biquad::lowpass(float hz,float rate) noexcept {
    if(hz>=rate*.48f){b0=1;b1=b2=a1=a2=0;return;}
    const double w=2*pi64*double(limit(hz,5.f,rate*.48f))/double(rate),c=std::cos(w),a=std::sin(w)*.7071067811865476,den=1+a;
    b0=(1-c)*.5f/den;b1=2*b0;b2=b0;a1=-2*c/den;a2=(1-a)/den;
}
void Engine::Biquad::highpass(float hz,float rate) noexcept {
    const double w=2*pi64*double(limit(hz,5.f,rate*.48f))/double(rate),c=std::cos(w),a=std::sin(w)*.7071067811865476,den=1+a;
    b0=(1+c)*.5f/den;b1=-2*b0;b2=b0;a1=-2*c/den;a2=(1-a)/den;
}
void Engine::Biquad::onePoleLP(float hz,float rate) noexcept {
    if(hz>=rate*.48f){b0=1;b1=b2=a1=a2=0;return;}
    const double k=std::tan(pi64*double(limit(hz,5.f,rate*.48f))/double(rate));
    b0=b1=k/(1+k);b2=a2=0;a1=(k-1)/(k+1);
}
void Engine::Biquad::relativePole(float fromHz,float toHz,float rate) noexcept {
    // Matched-z pole ratio, unity at DC. The open reference is finite (28 kHz).
    // Using physical pole frequencies avoids the bilinear zero at Nyquist.
    const double a=std::exp(-2*pi64*double(fromHz)/rate),b=std::exp(-2*pi64*double(toHz)/rate);
    const double g=(1-b)/(1-a);
    b0=g;b1=-g*a;b2=a2=0;a1=-b;
}
void Engine::Biquad::blendWithIdentity(float weight) noexcept {
    // Parallel dry/filter interpolation in the same first-order section.
    // In particular, weight=0 is exactly unity, not a stale filter state.
    b0=1+weight*(b0-1);b1=a1+weight*(b1-a1);b2=a2+weight*(b2-a2);
}
void Engine::Biquad::peak(float hz,float gainDb,float q,float rate) noexcept {
    if(hz>=rate*.48f||std::abs(gainDb)<.0001f){b0=1;b1=b2=a1=a2=0;return;}
    const double w=2*pi64*double(hz)/double(rate),A=std::pow(10.,double(gainDb)/40.),alpha=std::sin(w)/(2*double(q)),den=1+alpha/A;
    b0=(1+alpha*A)/den;b1=-2*std::cos(w)/den;b2=(1-alpha*A)/den;a1=b1;a2=(1-alpha/A)/den;
}
void Engine::Scatter::prepare(float rate,int s) {seed=s;for(auto& stage:d)for(auto& line:stage)line.prepare(rate*.15f);}
void Engine::Scatter::reset() noexcept {for(auto& stage:d)for(auto& line:stage)line.reset();}
void Engine::Scatter::configure(float rate,float timeMs,float spread,bool immediate) noexcept {
    for(int s=0;s<stages;++s) for(int i=0;i<scatter;++i) {
        float u=randomUnit(unsigned(seed*113+s*17+i*5+13));
        const float ratio=.1f+1.8f*u;
        const float ms=timeMs*(1.f+spread*(ratio-1.f))*(.81f+.19f*s);
        d[s][i].configure(rate*.001f*std::max(.15f,ms),immediate);
    }
}
float Engine::Scatter::tick(float x) noexcept {
    // Three 4-port orthogonal propagation stages: finite physical delays,
    // not an array of measured impulse amplitudes.
    std::array<float,4> v{x*.5f,x*.5f,-x*.5f,x*.5f};
    for(auto& stage:d){
        for(int i=0;i<scatter;++i)v[i]=stage[i].tick(v[i]);
        scatter4(v);
    }
    return (v[0]-v[1]+v[2]+v[3])*.5f;
}
void Engine::Network::prepare(float rate,int s) {
    seed=s;excite.prepare(rate,s+100);onset.prepare(rate*.15f);
    for(int i=0;i<lines;++i){
        delay[i].prepare(rate*.12f);
        inputSign[i]=sign(unsigned(s*31+i+13))*invSqrt8;
        outputSign[i]=sign(unsigned(s*151+i*17+7))*invSqrt8;
    }
}
void Engine::Network::reset() noexcept {
    excite.reset();onset.reset();
    for(int i=0;i<lines;++i){delay[i].reset();lo[i]=hi[i]=0;phase[i]=twoPi*randomUnit(unsigned(seed*313+i*53));}
}
void Engine::Network::configure(float rate,float t60,float lMult,float hMult,float lCross,float hCross,
                               float scaleMs,float spread,float diffuseMs,float leadMs,float density,
                               float modMs,float modRate,bool immediate,float directMix) noexcept {
    direct=directMix;
    onset.configure(rate*.001f*leadMs,immediate);
    excite.configure(rate,diffuseMs,spread,immediate);
    lowPole=pole(lCross,rate);highPole=pole(hCross,rate);
    // Pair rotations form an orthogonal butterfly; at low density, energy
    // mixes more slowly, without disabling any recursive path.
    const float angle=.12f+.66539816f*density;
    cosAngle=std::cos(angle);sinAngle=std::sin(angle);
    for(int i=0;i<lines;++i) {
        const float ratio=.53f+1.05f*randomUnit(unsigned(seed*911+i*67+9));
        const float samples=std::max(2.f,std::round(rate*.001f*scaleMs*ratio));
        delay[i].configure(samples,immediate);
        const float period=samples/rate;
        gMid[i]=std::exp(-log60*period/t60);
        gLow[i]=std::exp(-log60*period/(t60*lMult));
        highRatio[i]=std::exp(-log60*period/t60*(1/hMult-1));
        phaseInc[i]=twoPi*modRate*(.65f+.8f*randomUnit(unsigned(seed*229+i*41)))/rate;
        depth[i]=rate*.001f*modMs*(.45f+.55f*randomUnit(unsigned(seed*59+i*19+2)));
    }
}
void Engine::Network::read(std::array<float,lines>& out,float moving) noexcept {
    for(int i=0;i<lines;++i){
        float offset=0;
        if(depth[i]>0&&moving>0)offset=std::sin(phase[i])*depth[i]*moving;
        phase[i]+=phaseInc[i];if(phase[i]>=twoPi)phase[i]-=twoPi;
        out[i]=delay[i].read(offset);
    }
}
float Engine::Network::write(float x,std::array<float,lines>& field) noexcept {
    float out=0;
    for(int i=0;i<lines;++i) {
        out+=field[i]*outputSign[i];
        // Complementary one-pole shelves are bounded for positive gains.
        // HF multiplier never boosts, making max(gMid,gLow,gHigh)<1.
        float z=field[i];lo[i]=tiny((1-lowPole)*z+lowPole*lo[i]);
        z=gMid[i]*z+(gLow[i]-gMid[i])*lo[i];
        hi[i]=tiny((1-highPole)*z+highPole*hi[i]);
        field[i]=z*(highRatio[i])+hi[i]*(1-highRatio[i]);
    }
    for(int stride=1;stride<lines;stride*=2)
        for(int start=0;start<lines;start+=2*stride)
            for(int i=0;i<stride;++i)rotate(field[start+i],field[start+i+stride],cosAngle,sinAngle);
    const float z=onset.tick(x);x=excite.tick(z)+direct*z;
    for(int i=0;i<lines;++i)delay[i].push(field[i]+inputSign[i]*x);
    return out;
}
void Engine::prepare(double rate,const Params& initial) {
    if(!std::isfinite(rate)||rate<8000||rate>384000)throw std::invalid_argument("Unsupported sample rate");
    fs=float(rate);outputScale=std::sqrt(fs/96000.f);prepared=false;
    setParams(initial);current=wanted;
    if(useModal&&!lab)modal.prepare(rate);
    if(lab)for(auto& d:propagation)d.prepare(fs*.04f);
    for(int i=0;i<4;++i){
        early[i].prepare(fs,11+i*17);
        if(!useModal)late[i].prepare(fs,101+i*29);
    }
    for(int i=0;i<2;++i){vlf[i].prepare(fs,251+i*101);predelay[i].prepare(fs*.505f);}
    for(auto& voice:voices)voice.d.prepare(fs*1.12f);
    update(true);prepared=true;reset();
}
void Engine::setParams(const Params& p) noexcept {
    for(int i=0;i<Count;++i)wanted[i]=snapParamValue(Param(i),p[i]);
}
void Engine::reset() noexcept {
    if(!prepared)return;
    current=wanted;update(true);untilControl=0;first=true;motion=1;
    if(lab){phaseLab=0;for(auto& d:propagation)d.reset();}
    else if(useModal)modal.reset();
    for(auto& n:early)n.reset();
    for(auto& n:late)n.reset();
    for(auto& n:vlf)n.reset();
    for(int i=0;i<8;++i){voices[i].d.reset();voices[i].filter.reset();voices[i].phase=twoPi*randomUnit(431+i*61);}
    for(int i=0;i<2;++i){
        predelay[i].reset();earlyLP[i].reset();lateLP[i].reset();earlyHP[i].reset();lateHP[i].reset();vlfInLP[i].reset();vlfOutLP[i].reset();vlfHP[i].reset();
        for(auto& b:earlyEQ[i])b.reset();
        for(auto& b:lateEQ[i])b.reset();
        earlyRolloff[i].reset();for(auto& b:lateRolloff[i])b.reset();
    }
}
void Engine::update(bool immediate) noexcept {
    if(!immediate){
        const float t=1-std::exp(-float(controlPeriod)/(fs*.05f));
        for(int i=0;i<Count;++i){float d=wanted[i]-current[i];current[i]=std::abs(d)<.0001f?wanted[i]:current[i]+t*d;}
    }
    const auto& p=current;
    if(useModal&&!lab){
        auto settings=current;
        settings[Pre]=0; // Pre Delay is shared with Lab, applied once before Delay.
        modal.configure(settings);
    }
    if(lab)for(auto& d:propagation)
        d.configure(fs*.001f*(2.f+current[Size]*.62f),immediate);
    const float size=p[Size],diff=p[Diff]*.1f,dens=p[Dens]*.1f,rt=p[RT];
    const int ep=std::min(30,int(p[ESelect]));const float frac=p[ESelect]-float(ep);
    const auto& a=tuning.earlyProfiles[ep];const auto& b=tuning.earlyProfiles[ep+1];
    auto lerp=[&](float x,float y){return x+(y-x)*frac;};
    const float earlyTime=lerp(a.rt,b.rt);
    float shape=.78f+.017f*size;
    float rtShape=limit(std::pow(rt*.5f,.35f),.43f,2.0f);
    float lateDiffuse=tuning.lateScatterMs*shape*rtShape*(1.12f-.24f*diff);
    const float lateLine=tuning.lateLineMs*shape;
    // V1's HF/LF control affects decay, not only the output equalizer.
    const float hf=limit(.45f+.55f*(p[HF]-.60f)/.4f,.45f,1.f);
    const float hfCross=p[HFC]*limit(.15f*std::pow(10.f,(p[HF]-.2f)/.4f),.15f,2.5f);
    const float lf=p[LF]>=1?1+.30f*std::log2(p[LF]):.40f+.60f*(p[LF]-.2f)/.8f;
    for(int i=0;i<4;++i) {
        early[i].configure(fs,earlyTime,1,1,250,4000,lerp(a.delayMs,b.delayMs),
            .78f,lerp(a.scatterMs,b.scatterMs),lerp(a.leadMs,b.leadMs),.91f,.018f,.38f,immediate,.14f);
        // The measured V1 late high-band field is nearly repeatable when
        // modulation is off. No deep chorus; moving delay is intentionally tiny.
        float mod=p[Mod]<-.5f?0:.0015f+.0015f*(p[Mod]+1);
        if(!useModal)late[i].configure(fs,rt*tuning.lateRtScale,lf,hf,p[LFC],hfCross,
            lateLine,.83f,lateDiffuse,tuning.lateLeadMs,.22f+.78f*dens,mod,.31f,immediate,.105f);
    }
    for(int i=0;i<2;++i){
        float vRt=tuning.vlfRt*std::pow(rt*.5f,.35f);
        vlf[i].configure(fs,limit(vRt,.16f,3.f),1,1,100,400,14.f*std::pow(rt*.5f,.12f),.8f,1.2f,1.5f,.8f,.65f,.37f,immediate,.2f);
        predelay[i].configure(std::max(1.f,fs*.001f*p[Pre]),immediate);
        earlyHP[i].highpass(110.f,fs);lateHP[i].highpass(100.f,fs);
        earlyLP[i].lowpass(20000.f,fs);lateLP[i].lowpass(22000.f,fs);
        // V1 measured Rolloff is substantially steeper than Early Rolloff:
        // three one-pole sections vs one. Full opens the added filter.
        const float er=p[ERoll]>=22399.f?fs:p[ERoll]/std::sqrt(std::max(.01f,1-p[ERoll]/22400.f));
        const float lr=p[Roll]>=27999.f?fs:.78f*p[Roll]/std::sqrt(std::max(.01f,1-p[Roll]/28000.f));
        earlyRolloff[i].onePoleLP(er,fs);
        // The steep measured Rolloff curve was captured at the isolated
        // late reference state. Multi-parameter presets in the legacy
        // reference use a relative first-order transfer from open Rolloff.
        // Retain the measured curve near that state, and continuously reduce
        // its contribution as structural/decay parameters leave the sweep.
        const float distance=std::pow(std::log(rt*.5f)/.31f,2.f)
            +std::pow((size-12.f)/3.f,2.f)+std::pow((p[Diff]-5.f)/2.f,2.f)
            +std::pow((p[Dens]-5.f)/2.f,2.f)+std::pow((p[HF]-1.f)/.12f,2.f)
            +std::pow(std::log(p[LF])/.25f,2.f)+std::pow(p[VLF]/5.f,2.f)
            +(lab?0.f:std::pow((p[Mod]+1.f)/2.f,2.f));
        const float measured=std::exp(-.5f*distance);
        // Interpolate the stable first-order coefficients; all poles remain
        // inside the unit circle during parameter changes.
        lateRolloff[i][0].relativePole(28000.f,p[Roll],fs);
        // Blend the two pole profiles without allocating extra audio paths.
        // First-order response is used in the unmeasured combined states;
        // at the isolated sweep use all three original poles.
        auto& firstPole=lateRolloff[i][0];
        Biquad steep;steep.onePoleLP(lr,fs);
        firstPole.b0+=(steep.b0-firstPole.b0)*measured;
        firstPole.b1+=(steep.b1-firstPole.b1)*measured;
        firstPole.a1+=(steep.a1-firstPole.a1)*measured;
        for(int j=1;j<3;++j){
            lateRolloff[i][j].onePoleLP(lr,fs);
            lateRolloff[i][j].blendWithIdentity(measured);
        }
        vlfInLP[i].lowpass(tuning.vlfCutoff,fs);vlfOutLP[i].lowpass(tuning.vlfCutoff,fs);
        if(tuning.vlfHighpass>0)vlfHP[i].highpass(tuning.vlfHighpass,fs);else {vlfHP[i].b0=1;vlfHP[i].b1=vlfHP[i].b2=vlfHP[i].a1=vlfHP[i].a2=0;}
        for(int k=0;k<9;++k){earlyEQ[i][k].peak(calibration::eqFreq[k],tuning.earlyEq[k],1.4f,fs);lateEQ[i][k].peak(calibration::eqFreq[k],tuning.lateEq[k],1.4f,fs);}
    }
    for(int i=0;i<8;++i){
        auto& v=voices[i];const float range=65.f;
        const float offset=(float(i)/7.f-.5f)*range+2.f*(randomUnit(23u+91u*i)-.5f);
        v.d.configure(fs*.001f*(p[DTime]+offset),immediate);
        v.filter.lowpass(std::min(22000.f,p[Roll]),fs);
        v.depth=p[DMod]<-.5f?0:fs*.001f*(.08f+.12f*(p[DMod]+1))*(.6f+.4f*randomUnit(91u+i*53u));
        v.inc=twoPi*(.17f+.037f*i+.016f*std::max(0.f,p[DMod]))/fs;
    }
    eGain=level(earlyMixLevel(p[Mix]))*lerp(a.gain,b.gain);
    const float rtPoints[]={.2f,.5f,2.f,8.f,30.f};
    int rti=0;while(rti<3&&rt>rtPoints[rti+1])++rti;
    const float rtT=std::log(rt/rtPoints[rti])/std::log(rtPoints[rti+1]/rtPoints[rti]);
    const float rtCorrection=tuning.rtGainDb[rti]+rtT*(tuning.rtGainDb[rti+1]-tuning.rtGainDb[rti]);
    lGain=level(reverbMixLevel(p[Mix]))*tuning.lateGain*std::pow(rt*.5f,-.14f)*db(rtCorrection+tuning.sizeGainDb*(size-12.f)/18.f);
    const float ve=level(earlyMixLevel(p[Mix]))*tuning.earlyVlfGain,vl=level(reverbMixLevel(p[Mix]))*tuning.lateVlfGain;
    vGain=useModal?db(p[VLF])*ve:db(p[VLF])*std::sqrt(std::max(0.f,ve*ve+vl*vl-tuning.vlfMixCoupling*ve*vl));
    delayGain=p[DLevel]<=-59.9f?0:db(p[DLevel]);
}
void Engine::couple(std::array<float,lines>& a,std::array<float,lines>& b,float angle) noexcept {
    // Constant-angle lossless inter-component mixing. The exact hardware
    // cross-coupling is not published. This acts on paths sharing a source.
    const float c=std::sqrt(1-angle*angle);for(int i=0;i<lines;++i)rotate(a[i],b[i],c,angle);
}
void Engine::process(const float* l,const float* r,int n,float* ol,float* orr,float motionEnabled) noexcept {
    if(!prepared){std::fill_n(ol,n,0.f);std::fill_n(orr,n,0.f);return;}
    motionEnabled=limit(motionEnabled,0,1);
    float drive[2][controlPeriod],moving[controlPeriod];
    int tile=0;
    if(first){current=wanted;update(true);motion=motionEnabled;first=false;}
    const float mStep=1/(fs*.025f);
    for(int s=0;s<n;++s){
        if(untilControl<=0){if(current!=wanted)update(false);untilControl=controlPeriod;}
        --untilControl;
        motion+=limit(motionEnabled-motion,-mStep,mStep);
        // Separate stereo excitations. Delay voices feed the late field only.
        float in[2]={std::isfinite(l[s])?l[s]:0.f,std::isfinite(r[s])?r[s]:0.f};
        float lateIn[2]={predelay[0].tick(in[0]),predelay[1].tick(in[1])};
        // zero predelay uses direct samples, not the minimum delay-line tap
        if(current[Pre]<.5f){lateIn[0]=in[0];lateIn[1]=in[1];}
        float extra[2]{};
        for(int i=0;i<8;++i) {
            auto& v=voices[i];const float x=v.filter.tick(lateIn[i%2]);
            const float mod=v.depth>0?std::sin(v.phase)*v.depth*motion:0;
            v.phase+=v.inc;if(v.phase>=twoPi)v.phase-=twoPi;
            const float y=v.d.tick(x,mod);
            extra[(i/2)%2]+=sign(unsigned(i*37+5))*.5f*y;
        }
        for(int i=0;i<2;++i)lateIn[i]+=delayGain*extra[i];
        if(useModal){
            if(lab){
                const float depth=current[Mod]<0?0:fs*.0001f*(current[Mod]+1)*motion;
                for(int ch=0;ch<2;ch++)
                    lateIn[ch]=propagation[ch].tick(lateIn[ch],depth*std::sin(phaseLab+ch*1.57f));
                phaseLab+=twoPi*.31f/fs;
                if(phaseLab>=twoPi)phaseLab-=twoPi;
            }
            drive[0][tile]=lateIn[0];drive[1][tile]=lateIn[1];moving[tile++]=motion;
        }
        std::array<std::array<float,lines>,4> ef{},lf{};
        for(int i=0;i<4;++i){early[i].read(ef[i],motion);if(!useModal)late[i].read(lf[i],motion);}
        couple(ef[0],ef[1],.055f);couple(ef[2],ef[3],.055f);
        if(!useModal){couple(lf[0],lf[1],.08f);couple(lf[2],lf[3],.08f);}
        float e[2]{},tail[2]{};
        for(int i=0;i<4;++i){
            e[i%2]+=early[i].write(in[i/2],ef[i]);
            if(!useModal)tail[i%2]+=late[i].write(lateIn[i/2],lf[i]);
        }
        std::array<float,lines> v0{},v1{};vlf[0].read(v0,motion);vlf[1].read(v1,motion);couple(v0,v1,.09f);
        float bass[2]={vlf[0].write(vlfInLP[0].tick((in[0]+in[1])*.70710678f),v0),
                       vlf[1].write(vlfInLP[1].tick((in[0]-in[1])*.70710678f),v1)};
        for(int i=0;i<2;++i){
            e[i]=earlyLP[i].tick(earlyHP[i].tick(e[i]));tail[i]=lateLP[i].tick(lateHP[i].tick(tail[i]));
            for(int j=0;j<9;++j){e[i]=earlyEQ[i][j].tick(e[i]);tail[i]=lateEQ[i][j].tick(tail[i]);}
            e[i]=earlyRolloff[i].tick(e[i]);
            if(!useModal)for(auto& filter:lateRolloff[i])tail[i]=filter.tick(tail[i]);
            bass[i]=vlfHP[i].tick(vlfOutLP[i].tick(bass[i]));
        }
        if(useModal){
            ol[s]=outputScale*(eGain*e[0]+vGain*bass[0]);
            orr[s]=outputScale*(eGain*e[1]+vGain*bass[1]);
            if(untilControl==0||s+1==n){
                float a[controlPeriod],b[controlPeriod];
                if(lab)lab->edited(profile,drive[0],drive[1],tile,a,b,current);
                else modal.process(drive[0],drive[1],moving,tile,a,b);
                const float gain=level(reverbMixLevel(current[Mix]));
                for(int k=0;k<tile;k++){
                    const int index=s+1-tile+k;
                    if(lab){
                        for(auto& f:lateRolloff[0])a[k]=f.tick(a[k]);
                        for(auto& f:lateRolloff[1])b[k]=f.tick(b[k]);
                    }
                    ol[index]+=gain*a[k];orr[index]+=gain*b[k];
                }
                tile=0;
            }
            continue;
        }
        ol[s]=outputScale*(eGain*e[0]+lGain*tail[0]+vGain*bass[0]);
        orr[s]=outputScale*(eGain*e[1]+lGain*tail[1]+vGain*bass[1]);
    }
}
}
