#pragma once
#include <array>
namespace r7::calibration {
// Derived by Tools/fit_algorithm.py from measured statistical targets.
// These are network times, scalar gains and IIR coefficients (dB), not sampled responses.
struct EarlyProfile {float leadMs,scatterMs,delayMs,rt,gain;};
inline constexpr std::array<EarlyProfile,32> early = {{
    {6.92708333f, 1.39987335f, 1.30000000f, 0.04988184f, 0.73645181f},
    {6.86458333f, 1.29560742f, 1.30000000f, 0.05719970f, 0.70052567f},
    {6.41666667f, 1.42366683f, 1.30000000f, 0.05984699f, 0.71401078f},
    {6.32500000f, 1.37060447f, 1.41500000f, 0.06379236f, 0.73279540f},
    {7.72135417f, 0.73615063f, 1.50625000f, 0.08442361f, 0.70551768f},
    {7.50468750f, 0.54400000f, 1.67125000f, 0.10019510f, 0.71199760f},
    {9.36406250f, 0.40000000f, 1.88375000f, 0.12242555f, 0.70451225f},
    {8.57291667f, 0.40000000f, 2.50000000f, 0.14746582f, 0.78284000f},
    {7.92656250f, 0.40000000f, 2.88375000f, 0.19256512f, 0.79093565f},
    {5.91666667f, 0.54400000f, 4.62500000f, 0.28277595f, 0.93821146f},
    {10.75260417f, 6.55104046f, 1.48125000f, 0.07778444f, 0.72345995f},
    {9.84531250f, 6.60720989f, 1.92375000f, 0.08180504f, 0.80157073f},
    {9.46927083f, 4.68177865f, 2.16625000f, 0.08892723f, 0.82792307f},
    {8.00260417f, 6.54395287f, 3.23125000f, 0.09260467f, 0.99951001f},
    {7.29843750f, 4.62630887f, 3.76125000f, 0.10138996f, 1.07275676f},
    {6.72656250f, 4.50517994f, 4.11875000f, 0.11339588f, 1.13007485f},
    {6.32291667f, 4.33320888f, 4.40000000f, 0.12774683f, 1.16245379f},
    {5.79114583f, 3.90232524f, 4.78375000f, 0.16422748f, 1.11809889f},
    {4.41822917f, 3.26559053f, 5.89875000f, 0.22187509f, 1.11350163f},
    {6.00000000f, 2.47398459f, 7.34750000f, 0.29794616f, 1.17966586f},
    {11.68750000f, 10.96533994f, 4.87500000f, 0.11678700f, 1.13511206f},
    {10.22760417f, 10.87318577f, 5.15125000f, 0.14350419f, 1.13928186f},
    {10.21718750f, 10.50390140f, 5.35125000f, 0.16647552f, 1.14885240f},
    {8.55312500f, 10.25901721f, 5.75750000f, 0.20073246f, 1.16664936f},
    {3.00000000f, 9.62494444f, 8.43500000f, 0.24248667f, 1.32792305f},
    {3.00000000f, 8.78275654f, 9.34375000f, 0.28873076f, 1.42822882f},
    {18.00000000f, 23.55218961f, 6.00875000f, 0.11871176f, 1.17594584f},
    {18.00000000f, 23.12397823f, 6.27500000f, 0.13423018f, 1.19399269f},
    {15.00000000f, 22.58913133f, 6.53875000f, 0.15311441f, 1.25860926f},
    {8.14375000f, 17.75609430f, 8.16000000f, 0.18101293f, 1.36578483f},
    {6.00000000f, 17.40622666f, 10.00000000f, 0.20484550f, 1.49161874f},
    {3.00000000f, 16.71411714f, 10.00000000f, 0.24512871f, 1.34663248f},
}};
inline constexpr float lateGain=0.67070728f;
inline constexpr float lateScatterMs=23.00000000f;
inline constexpr float lateLineMs=15.00000000f;
inline constexpr float lateLeadMs=7.00000000f;
inline constexpr float lateRtScale=1.04868810f;
inline constexpr float earlyVlfGain=2.22449794f;
inline constexpr float lateVlfGain=2.64054384f;
inline constexpr float vlfRt=0.72000000f;
inline constexpr float vlfCutoff=80.00000000f;
inline constexpr std::array<float,9> eqFreq={63,125,250,500,1000,2000,4000,8000,16000};
inline constexpr std::array<float,9> earlyEq={0.74931957f, 7.11642992f, 4.55439544f, -2.69364105f, 0.94252978f, -1.86630415f, 0.02253909f, -0.52759286f, 0.90874135f};
inline constexpr std::array<float,9> lateEq={11.71844630f, 2.42240489f, 0.64780907f, -0.22102441f, 1.75564392f, 1.87018115f, 1.62162562f, 1.56951742f, -2.65416713f};
inline constexpr std::array<float,5> rtGainDb={-3.26903938f, -2.05003996f, -0.02851711f, -0.44718463f, -6.31660653f};
inline constexpr float sizeGainDb=1.19787798f;
inline constexpr float vlfMixCoupling=0.93632893f;
inline constexpr float vlfHighpass=10.00000000f;
struct Tuning {
    std::array<EarlyProfile,32> earlyProfiles=early;
    float lateGain=calibration::lateGain;
    float lateScatterMs=calibration::lateScatterMs;
    float lateLineMs=calibration::lateLineMs;
    float lateLeadMs=calibration::lateLeadMs;
    float lateRtScale=calibration::lateRtScale;
    float earlyVlfGain=calibration::earlyVlfGain;
    float lateVlfGain=calibration::lateVlfGain;
    float vlfRt=calibration::vlfRt;
    float vlfCutoff=calibration::vlfCutoff;
    std::array<float,5> rtGainDb=calibration::rtGainDb;
    float sizeGainDb=calibration::sizeGainDb;
    float vlfMixCoupling=calibration::vlfMixCoupling;
    float vlfHighpass=calibration::vlfHighpass;
    std::array<float,9> earlyEq=calibration::earlyEq,lateEq=calibration::lateEq;
};
}
