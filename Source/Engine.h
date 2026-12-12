#pragma once
#include "Model.h"
#include "Calibration.h"
#include "ModalLate.h"
#include <array>
#include <vector>
#include <cstddef>

namespace lab5 { struct Core; }
namespace r7 {
// Standalone, sample-streaming DSP. All storage is allocated in prepare().
// No JUCE, impulse assets, convolution or file IO in this engine.
class Engine final {
public:
    explicit Engine(const calibration::Tuning& t = {}, bool newLate=false) : tuning(t), useModal(newLate) {}
    // The owning processor keeps the profile data alive until release.
    void attachLab(lab5::Core* core,int index) noexcept { lab=core; profile=index; }
    void prepare(double sampleRate, const Params& initial);
    void reset() noexcept;
    void setParams(const Params&) noexcept;
    void process(const float* left, const float* right, int n,
                 float* outLeft, float* outRight, float motionEnabled=1.f) noexcept;
    int latency() const noexcept { return 0; }
private:
    static constexpr int lines=8, scatter=4, stages=3, controlPeriod=64;
    struct Delay {
        std::vector<float> buffer;
        unsigned pos=0,mask=0;
        float length=1, target=1, step=0;
        void prepare(float capacity);
        void reset() noexcept;
        void configure(float samples,bool immediate) noexcept;
        float read(float modulation=0) noexcept;
        void push(float x) noexcept;
        float tick(float x,float mod=0) noexcept {float y=read(mod);push(x);return y;}
    };
    struct Biquad {
        double b0=1,b1=0,b2=0,a1=0,a2=0,z1=0,z2=0;
        float tick(float x) noexcept;
        void lowpass(float hz,float fs) noexcept;
        void highpass(float hz,float fs) noexcept;
        void onePoleLP(float hz,float fs) noexcept;
        void relativePole(float fromHz,float toHz,float fs) noexcept;
        void blendWithIdentity(float weight) noexcept;
        void peak(float hz,float db,float q,float fs) noexcept;
        void reset() noexcept {z1=z2=0;}
    };
    struct Scatter {
        std::array<std::array<Delay,scatter>,stages> d;
        int seed=0;
        void prepare(float fs,int s);
        void reset() noexcept;
        void configure(float fs,float timeMs,float spread,bool immediate) noexcept;
        float tick(float x) noexcept;
    };
    // One mono reverb component. Orthogonal scattering is an explicit
    // hypothesis, not a reverse-engineered proprietary matrix.
    struct Network {
        Scatter excite;
        std::array<Delay,lines> delay;
        std::array<float,lines> lo{},hi{},gMid{},gLow{},highRatio{},phase{},phaseInc{},depth{};
        std::array<float,lines> inputSign{},outputSign{};
        float lowPole=0,highPole=0,cosAngle=0.70710678f,sinAngle=0.70710678f;
        float direct=0; Delay onset;
        int seed=0;
        void prepare(float fs,int s);
        void reset() noexcept;
        void configure(float fs,float t60,float lMult,float hMult,float lCross,float hCross,
                       float scaleMs,float spread,float diffuseMs,float leadMs,float density,
                       float modulationMs,float modulationRate,bool immediate,float directMix=0) noexcept;
        void read(std::array<float,lines>&,float motion) noexcept;
        float write(float input,std::array<float,lines>& field) noexcept;
    };
    struct DelayVoice {
        Delay d;
        Biquad filter;
        float phase=0,inc=0,depth=0;
    };
    std::array<Network,4> early,late;
    std::array<Network,2> vlf;
    std::array<DelayVoice,8> voices;
    std::array<Delay,2> predelay;
    std::array<Biquad,2> earlyLP,lateLP,earlyHP,lateHP,vlfInLP,vlfOutLP,vlfHP;
    std::array<std::array<Biquad,9>,2> earlyEQ,lateEQ;
    std::array<Biquad,2> earlyRolloff;
    std::array<std::array<Biquad,3>,2> lateRolloff;
    calibration::Tuning tuning;
    lab5::Core* lab=nullptr;
    int profile=0;
    float phaseLab=0;
    std::array<Delay,2> propagation;
    bool useModal=false; ModalLate modal;
    Params wanted=defaults(),current=defaults();
    float fs=48000, outputScale=1, eGain=0,lGain=0,vGain=0,delayGain=0,motion=1;
    int untilControl=0;
    bool prepared=false,first=true;
    void update(bool immediate) noexcept;
    static void couple(std::array<float,lines>& a,std::array<float,lines>& b,float angle) noexcept;
};
}
