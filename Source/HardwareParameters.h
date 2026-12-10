#pragma once
#include "Model.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>

namespace r7 {
// Discrete labels are decoded from the public Freecasti SysEx parameter maps.
// `fullFrequency` is the M7 dump sentinel for the UI label "Full".
inline constexpr float reverbTimes[] = {0.2f, 0.25f, 0.3f, 0.35f, 0.4f, 0.45f, 0.5f, 0.55f, 0.6f, 0.65f, 0.7f, 0.75f, 0.8f, 0.85f, 0.9f, 0.95f, 1.0f, 1.05f, 1.1f, 1.15f, 1.2f, 1.25f, 1.3f, 1.35f, 1.4f, 1.45f, 1.5f, 1.55f, 1.6f, 1.65f, 1.7f, 1.75f, 1.8f, 1.85f, 1.9f, 1.95f, 2.0f, 2.05f, 2.1f, 2.15f, 2.2f, 2.25f, 2.3f, 2.35f, 2.4f, 2.45f, 2.5f, 2.55f, 2.6f, 2.65f, 2.7f, 2.75f, 2.8f, 2.85f, 2.9f, 2.95f, 3.0f, 3.1f, 3.2f, 3.3f, 3.4f, 3.5f, 3.6f, 3.7f, 3.8f, 3.9f, 4.0f, 4.1f, 4.2f, 4.3f, 4.4f, 4.5f, 4.6f, 4.7f, 4.8f, 4.9f, 5.0f, 5.1f, 5.2f, 5.3f, 5.4f, 5.5f, 5.6f, 5.7f, 5.8f, 5.9f, 6.0f, 6.2f, 6.4f, 6.6f, 6.8f, 7.0f, 7.2f, 7.4f, 7.6f, 7.8f, 8.0f, 8.2f, 8.4f, 8.6f, 8.8f, 9.0f, 9.2f, 9.4f, 9.6f, 9.8f, 10.0f, 10.5f, 11.0f, 11.5f, 12.0f, 12.5f, 13.0f, 13.5f, 14.0f, 14.5f, 15.0f, 15.5f, 16.0f, 16.5f, 17.0f, 17.5f, 18.0f, 18.5f, 19.0f, 19.5f, 20.0f, 21.0f, 22.0f, 23.0f, 24.0f, 25.0f, 26.0f, 27.0f, 28.0f, 29.0f, 30.0f};
inline constexpr float preDelayMs[] = {0.0f, 2.0f, 4.0f, 6.0f, 8.0f, 10.0f, 12.0f, 14.0f, 16.0f, 18.0f, 20.0f, 22.0f, 24.0f, 26.0f, 28.0f, 30.0f, 32.0f, 34.0f, 36.0f, 38.0f, 40.0f, 44.0f, 48.0f, 52.0f, 56.0f, 60.0f, 64.0f, 68.0f, 72.0f, 76.0f, 80.0f, 84.0f, 88.0f, 92.0f, 96.0f, 100.0f, 108.0f, 116.0f, 124.0f, 132.0f, 140.0f, 148.0f, 156.0f, 164.0f, 172.0f, 180.0f, 188.0f, 196.0f, 204.0f, 212.0f, 220.0f, 228.0f, 236.0f, 244.0f, 252.0f, 260.0f, 268.0f, 276.0f, 284.0f, 292.0f, 300.0f, 308.0f, 316.0f, 324.0f, 332.0f, 340.0f, 348.0f, 356.0f, 364.0f, 372.0f, 380.0f, 388.0f, 396.0f, 404.0f, 412.0f, 420.0f, 428.0f, 436.0f, 444.0f, 452.0f, 460.0f, 468.0f, 476.0f, 484.0f, 492.0f, 500.0f};
inline constexpr float rolloffHz[] = {80.0f, 120.0f, 160.0f, 200.0f, 240.0f, 280.0f, 320.0f, 360.0f, 400.0f, 480.0f, 560.0f, 640.0f, 720.0f, 800.0f, 1000.0f, 1200.0f, 1400.0f, 1600.0f, 1800.0f, 2000.0f, 2400.0f, 2800.0f, 3200.0f, 3600.0f, 4000.0f, 4400.0f, 4800.0f, 5200.0f, 5600.0f, 6000.0f, 6400.0f, 6800.0f, 7200.0f, 7600.0f, 8000.0f, 8400.0f, 8800.0f, 9200.0f, 9600.0f, 10000.0f, 10400.0f, 10800.0f, 11200.0f, 11600.0f, 12000.0f, 12400.0f, 12800.0f, 13200.0f, 13600.0f, 14000.0f, 14400.0f, 14800.0f, 15200.0f, 15600.0f, 16000.0f, 16400.0f, 16800.0f, 17200.0f, 17600.0f, 18000.0f, 18400.0f, 18800.0f, 19200.0f, 19600.0f, 20000.0f, 20400.0f, 20800.0f, 21200.0f, 21600.0f, 22000.0f, fullFrequency};
inline constexpr float hfCrossoverHz[] = {200.0f, 240.0f, 280.0f, 320.0f, 360.0f, 400.0f, 480.0f, 560.0f, 640.0f, 720.0f, 800.0f, 1000.0f, 1200.0f, 1400.0f, 1600.0f, 1800.0f, 2000.0f, 2400.0f, 2800.0f, 3200.0f, 3600.0f, 4000.0f, 4800.0f, 5600.0f, 6400.0f, 7200.0f, 8000.0f, 8800.0f, 9600.0f, 10400.0f, 11200.0f, 12000.0f, 12800.0f, 13600.0f, 14400.0f, 15200.0f, 16000.0f};
inline constexpr float earlyRolloffHz[] = {80.0f, 120.0f, 160.0f, 200.0f, 240.0f, 280.0f, 320.0f, 360.0f, 400.0f, 480.0f, 560.0f, 640.0f, 720.0f, 800.0f, 1000.0f, 1200.0f, 1400.0f, 1600.0f, 1800.0f, 2000.0f, 2400.0f, 2800.0f, 3200.0f, 3600.0f, 4000.0f, 4400.0f, 4800.0f, 5200.0f, 5600.0f, 6000.0f, 6400.0f, 6800.0f, 7200.0f, 7600.0f, 8000.0f, 8400.0f, 8800.0f, 9200.0f, 9600.0f, 10000.0f, 10400.0f, 10800.0f, 11200.0f, 11600.0f, 12000.0f, 12400.0f, 12800.0f, 13200.0f, 13600.0f, 14000.0f, 14400.0f, 14800.0f, 15200.0f, 15600.0f, 16000.0f, 16400.0f, 16800.0f, 17200.0f, 17600.0f, 18000.0f, 18400.0f, 18800.0f, 19200.0f, 19600.0f, 20000.0f, 20400.0f, 20800.0f, 21200.0f, 21600.0f, 22000.0f, fullFrequency};
inline constexpr float lfCrossoverHz[] = {80.0f, 120.0f, 160.0f, 200.0f, 240.0f, 280.0f, 320.0f, 360.0f, 400.0f, 480.0f, 560.0f, 640.0f, 720.0f, 800.0f, 1000.0f, 1200.0f, 1400.0f, 1600.0f, 1800.0f, 2000.0f, 2400.0f, 2800.0f, 3200.0f, 3600.0f, 4000.0f, 4400.0f, 4800.0f};
inline constexpr float lfMultiply[] = {0.2f, 0.25f, 0.3f, 0.35f, 0.4f, 0.45f, 0.5f, 0.55f, 0.6f, 0.65f, 0.7f, 0.75f, 0.8f, 0.85f, 0.9f, 0.95f, 1.0f, 1.05f, 1.1f, 1.15f, 1.2f, 1.25f, 1.3f, 1.35f, 1.4f, 1.45f, 1.5f, 1.55f, 1.6f, 1.65f, 1.7f, 1.75f, 1.8f, 1.85f, 1.9f, 1.95f, 2.0f, 2.1f, 2.2f, 2.3f, 2.4f, 2.5f, 2.6f, 2.7f, 2.8f, 2.9f, 3.0f, 3.1f, 3.2f, 3.3f, 3.4f, 3.5f, 3.6f, 3.7f, 3.8f, 3.9f, 4.0f};
inline constexpr float delayLevelSteps[] = {-60.f,-20.f,-19.f,-18.f,-17.f,-16.f,-15.f,-14.f,-13.f,-12.f,-11.f,-10.f,-9.f,-8.f,-7.f,-6.f};
inline constexpr float modulationSteps[] = {-1.f,0.f,1.f,2.f,3.f,4.f,5.f,6.f,7.f,8.f,9.f,10.f};

struct ValueTable { const float* values=nullptr; size_t count=0; };
inline ValueTable tableForParam(Param p) noexcept {
 switch(p) {
  case RT:return {reverbTimes,std::size(reverbTimes)};
  case Pre:return {preDelayMs,std::size(preDelayMs)};
  case Roll:return {rolloffHz,std::size(rolloffHz)};
  case HFC:return {hfCrossoverHz,std::size(hfCrossoverHz)};
  case ERoll:return {earlyRolloffHz,std::size(earlyRolloffHz)};
  case LFC:return {lfCrossoverHz,std::size(lfCrossoverHz)};
  case LF:return {lfMultiply,std::size(lfMultiply)};
  case DLevel:return {delayLevelSteps,std::size(delayLevelSteps)};
  case Mod:case DMod:return {modulationSteps,std::size(modulationSteps)};
  default:return {};
 }
}
inline float nearest(const float* values,size_t count,float v) noexcept {
 if(count==0)return v;
 size_t best=0;float distance=std::abs(v-values[0]);
 for(size_t i=1;i<count;++i){const float d=std::abs(v-values[i]);if(d<distance){best=i;distance=d;}}
 return values[best];
}
inline float snapParamValue(Param p,float value) noexcept {
 const auto& d=descriptors[p];value=std::clamp(std::isfinite(value)?value:d.initial,d.min,d.max);
 const auto table=tableForParam(p);
 if(table.count)return nearest(table.values,table.count,value);
 if(d.step<=0)return value;
 return std::clamp(d.min+std::round((value-d.min)/d.step)*d.step,d.min,d.max);
}
inline float stepParamValue(Param p,float value,int delta) noexcept {
 const auto table=tableForParam(p);
 if(table.count){
  size_t best=0;float distance=std::abs(value-table.values[0]);
  for(size_t i=1;i<table.count;++i){const float d=std::abs(value-table.values[i]);if(d<distance){best=i;distance=d;}}
  const auto next=std::clamp<long long>(static_cast<long long>(best)+delta,0,static_cast<long long>(table.count)-1);
  return table.values[static_cast<size_t>(next)];
 }
 const auto& d=descriptors[p];
 return snapParamValue(p,value+float(delta)*d.step);
}
inline float mixEarly(float position) noexcept {return earlyMixLevel(position);}
inline float mixReverb(float position) noexcept {return reverbMixLevel(position);}
inline float mixPositionFromPair(float early,float reverb) noexcept {
 int best=20;float distance=1.e9f;
 for(int i=0;i<=40;++i){const float e=earlyMixLevel(float(i)),r=reverbMixLevel(float(i));const float d=(e-early)*(e-early)+(r-reverb)*(r-reverb);if(d<distance){distance=d;best=i;}}
 return float(best);
}
}
