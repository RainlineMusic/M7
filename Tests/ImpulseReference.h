#pragma once
#include <juce_dsp/juce_dsp.h>
#include "../Source/Impulse/Model.h"
// Frozen v0.5.0 reference: test-only, never linked into the plug-in.
namespace r7legacy {
using r7imp::Kernel;
class Engine final {
public:
 Engine(const Kernel& ir,double fs,int maximumBlock);
 void process(const float* left,const float* right,int n,float* outLeft,float* outRight) noexcept;
 void reset() noexcept;
 int maxBlock()const{return block;}
 int latency()const{return convL.getLatency();}
private:
 int block;
 juce::dsp::ConvolutionMessageQueue queue;
 juce::dsp::Convolution convL,convR;
 juce::AudioBuffer<float> a,b;
};
}

namespace r7legacy {
// A measured static field plus a band-limited fluctuating component. The
// envelope is stochastic, not a claim to reconstruct the proprietary delay network.
class MotionEngine final {
public:
 MotionEngine(const Kernel& coherent,const Kernel& fluctuation,double fs,int maxBlock);
 void process(const float* left,const float* right,int n,float* outL,float* outR,float motionEnabled=1.f)noexcept;
 void reset()noexcept;
 int latency()const{return main.latency();}
private:
 float randomValue()noexcept;
 float nextEnvelope()noexcept;
 Engine main;
 std::unique_ptr<Engine> fluctuating;
 juce::AudioBuffer<float> fluct;
 juce::SmoothedValue<float> amount;
 double phase=0,increment=0;
 float prev=0,next=0;
 uint32_t rng=0x81bad95du;bool first=true;
};
}
