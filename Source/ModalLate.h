#pragma once
#include "Model.h"
#include <array>
#include <vector>
namespace r7 {
// Streaming recursive model. No IR samples, convolution or runtime allocation.
class ModalLate {
public:
 void prepare(double rate);
 void configure(const Params& p) noexcept;
 void reset() noexcept;
 void tick(float l,float r,float& outL,float& outR,float motion) noexcept;
private:
 struct Mode {double hz,decay;std::array<double,8> residue;};
 std::vector<Mode> modes;
 std::vector<double> pr,pi,ar,ai,br,bi;
 std::array<std::vector<float>,8> weights;
 std::array<const float*,8> weightPointers{};
 std::array<std::vector<float>,2> onset;
 double fs=96000, phase=0, mod=0;int pos=0,delay=648,active=0;
 Params last{};bool configured=false;
};
}
