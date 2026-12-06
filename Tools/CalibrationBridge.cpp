// Lab only: exposes mathematical coefficients and impulse generation to the
// offline fitter. Not linked into the plug-in.
#include "../Source/Engine.h"
#include <algorithm>
#include <vector>
#include <exception>
extern "C" int r7_render(double rate,const float* parameters,const float* values,int frames,float* result,int motion) {
    try {
        if(!parameters||!result||frames<=0) return 1;
        r7::Params p{};
        std::copy_n(parameters,r7::Count,p.begin());
        r7::calibration::Tuning t;
        if(values){
            const float* v=values;
            for(auto& a:t.earlyProfiles){a={v[0],v[1],v[2],v[3],v[4]};v+=5;}
            t.lateGain=v[0];t.lateScatterMs=v[1];t.lateLineMs=v[2];t.lateLeadMs=v[3];t.lateRtScale=v[4];
            t.earlyVlfGain=v[5];t.lateVlfGain=v[6];t.vlfRt=v[7];t.vlfCutoff=v[8];v+=9;
            std::copy_n(v,9,t.earlyEq.begin());std::copy_n(v+9,9,t.lateEq.begin());
            std::copy_n(v+18,5,t.rtGainDb.begin());t.sizeGainDb=v[23];t.vlfMixCoupling=v[24];t.vlfHighpass=v[25];
        }
        r7::Engine e(t);e.prepare(rate,p);
        std::vector<float> a(frames),b(frames);
        a[0]=1;e.process(a.data(),b.data(),frames,result,result+frames,float(motion));
        a[0]=0;b[0]=1;e.reset();e.process(a.data(),b.data(),frames,result+2*frames,result+3*frames,float(motion));
        return 0;
    } catch(...) {return 1;}
}
