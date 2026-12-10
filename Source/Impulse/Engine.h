#pragma once
#include <juce_dsp/juce_dsp.h>
#include "Model.h"
namespace r7imp {
// Shared-input, nonuniform partitioned True Stereo convolution. The measured
// kernels and resampling law are unchanged; all scheduling is sample-exact.
class MotionEngine final {
public:
 MotionEngine(const Kernel& coherent,const Kernel& fluctuation,double fs,int maxBlock);
 ~MotionEngine();
 void process(const float* left,const float* right,int n,float* outL,float* outR,float motionEnabled=1.f)noexcept;
 void reset()noexcept;
 int latency()const{return 0;}
private:
 class Matrix;
 std::unique_ptr<Matrix> matrix;
 juce::SmoothedValue<float> amount;
 float randomValue()noexcept;
 float nextEnvelope()noexcept;
 double phase=0,increment=0;
 float prev=0,next=0;
 uint32_t rng=0x81bad95du;bool first=true;
};
}
