#pragma once

#include <cstddef>

namespace r7search {
// Reconfigurable, pure algorithmic late-field search model. Candidate layout is
// documented in ARCHITECTURE_SEARCH_RU.md. No response samples are embedded.
constexpr int kMaxNetworks = 8;
constexpr int kMaxLines = 32;
constexpr int kNetHeader = 12;
constexpr int kNetStride = kNetHeader + 6 * kMaxLines;
constexpr int kGlobalHeader = 30;
constexpr int kLegacySize = kGlobalHeader + kMaxNetworks * kNetStride;
// 8x8 graph: upper triangle feedforward, lower triangle orthogonal
// feedback rotations; 8 input and 8 output weights.
constexpr int kGraphSize = 80;
constexpr int kCandidateSize = kLegacySize + kGraphSize;
constexpr int kMetricCount = 57;

// One row emits LL, LR, RL, RR for two unit-sample input probes.
int evaluateBatch(double sampleRate, const float* candidates, const float* target,
                  int frames, int count, float* metrics,int threads);
int renderAudio(double sampleRate, const float* candidate, const float* inputInterleaved,
                int frames, float* outputInterleaved);
}

#if defined(_WIN32)
#define R7_API extern "C" __declspec(dllexport)
#else
#define R7_API extern "C" __attribute__((visibility("default")))
#endif
