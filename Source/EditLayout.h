#pragma once
#include "HardwareParameters.h"

namespace r7::panel {
enum Kind { dial, rail, arrows };
struct Item {
    Param param;
    Kind kind;
    int x, y, width;
    const char* label;
    bool contains(float px, float py) const {
        if (kind == rail) return px >= x-16 && px <= x+width+16 && py >= y-18 && py <= y+34;
        if (kind == arrows) return std::abs(px-x)<=116 && py>=y-32 && py<=y+62;
        const float radius=width*.5f;
        return std::abs(px-x)<=radius+13 && py>=y-radius-8 && py<=y+radius+26;
    }
};
inline constexpr Item items[] = {
    {LF,dial,248,256,68,"LF Multiply"}, {HF,dial,422,256,68,"HF Multiply"},
    {LFC,rail,184,350,128,"LF Crossover"}, {HFC,rail,358,350,128,"HF Crossover"},
    {RT,dial,643,252,80,"Reverb Time"}, {Size,dial,797,252,80,"Size"},
    {Pre,rail,580,350,280,"Pre Delay"},
    {ESelect,arrows,1105,256,50,"Early Select"}, {Mix,rail,965,350,280,"Early / Reverb"},
    {Roll,rail,195,427,280,"Rolloff"}, {ERoll,rail,195,484,280,"Early Rolloff"},
    {VLF,rail,195,541,280,"VLF Cut"},
    {Diff,dial,607,481,72,"Diffusion"}, {Dens,dial,720,481,72,"Density"},
    {Mod,dial,833,481,72,"Modulation"},
    {DLevel,rail,965,427,280,"Delay Level"}, {DTime,rail,965,484,280,"Delay Time"},
    {DMod,rail,965,541,280,"Delay Mod"}
};
static_assert(std::size(items)==Count);
inline int steps(Param p) {
    const auto t=tableForParam(p);
    const auto& d=descriptors[p];
    return t.count ? int(t.count)-1 : int(std::round((d.max-d.min)/d.step));
}
inline int index(Param p,float value) {
    const auto t=tableForParam(p);
    const auto& d=descriptors[p];
    if (!t.count) return int(std::round((value-d.min)/d.step));
    const auto snapped=snapParamValue(p,value);
    return int(std::find(t.values,t.values+t.count,snapped)-t.values);
}
}
