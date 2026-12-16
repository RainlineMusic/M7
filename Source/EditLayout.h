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
        if (kind == rail) return px >= x-16 && px <= x+width+16 && py >= y-15 && py <= y+33;
        if (kind == arrows) return std::abs(px-x)<=116 && py>=y-32 && py<=y+60;
        const float radius=width*.5f;
        return std::abs(px-x)<=radius+13 && py>=y-radius-8 && py<=y+radius+24;
    }
};
inline constexpr Item items[] = {
    {LF,dial,231,209,64,"LF Multiply"}, {HF,dial,408,209,64,"HF Multiply"},
    {LFC,rail,165,285,132,"LF Crossover"}, {HFC,rail,342,285,132,"HF Crossover"},
    {RT,dial,637,205,72,"Reverb Time"}, {Size,dial,803,205,72,"Size"},
    {Pre,rail,578,285,284,"Pre Delay"},
    {ESelect,arrows,1120,206,50,"Early Select"}, {Mix,rail,978,285,284,"Early / Reverb"},
    {Roll,rail,178,346,284,"Rolloff"}, {ERoll,rail,178,396,284,"Early Rolloff"},
    {VLF,rail,178,446,284,"VLF Cut"},
    {Diff,dial,604,393,63,"Diffusion"}, {Dens,dial,720,393,63,"Density"},
    {Mod,dial,836,393,63,"Modulation"},
    {DLevel,rail,978,346,284,"Delay Level"}, {DTime,rail,978,396,284,"Delay Time"},
    {DMod,rail,978,446,284,"Delay Mod"}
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
