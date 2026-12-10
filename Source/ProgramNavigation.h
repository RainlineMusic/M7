#pragma once
#include "FactoryPrograms.h"
#include <array>
#include <iterator>

namespace r7 {
// Host program indices stay identical to v0.1.x: laboratory 0..6,
// then the imported V1 programs in original order.
struct BankSpan { const char* name; int first; int count; };
inline constexpr int labPrograms=7;
inline constexpr int userBankSize=50;
inline constexpr int factoryProgramCount=int(std::size(factoryPrograms));
inline constexpr int userBankFirst=labPrograms+factoryProgramCount;
inline constexpr int totalPrograms=userBankFirst+userBankSize;
inline constexpr std::array<const char*,6> factoryBankNames={"Halls","Plates","Rooms","Chambers","Ambience","Spaces"};
constexpr bool sameText(const char* a,const char* b) noexcept {
    while(*a&&*b){if(*a++!=*b++)return false;}return *a==*b;
}
constexpr auto makeBanks() noexcept {
    std::array<BankSpan,8> result{};
    int first=labPrograms;
    for(int b=0;b<6;++b){
        const char* name=factoryBankNames[static_cast<size_t>(b)];
        int count=0;
        while(first+count<userBankFirst&&sameText(factoryPrograms[first+count-labPrograms].bank,name))++count;
        result[static_cast<size_t>(b)]={name,first,count};first+=count;
    }
    result[6]={"Lab",0,labPrograms};
    result[7]={"User",userBankFirst,userBankSize};
    return result;
}
inline constexpr auto banks=makeBanks();
constexpr bool validBanks() noexcept {
    int next=labPrograms;
    for(int b=0;b<6;++b){
        const auto& span=banks[static_cast<size_t>(b)];
        if(span.first!=next||span.count<=0)return false;
        next+=span.count;
    }
    return next==userBankFirst&&banks[7].first==userBankFirst&&banks[7].count==userBankSize;
}
static_assert(validBanks(),"Update the navigator when factory bank ordering changes");
constexpr int wrapIndex(int i,int count) noexcept {return ((i%count)+count)%count;}
constexpr int bankForProgram(int program) noexcept {
    for(int i=0;i<int(banks.size());++i){
        const auto& b=banks[static_cast<size_t>(i)];
        if(program>=b.first&&program<b.first+b.count)return i;
    }
    return 0;
}
constexpr int stepPreset(int program,int delta) noexcept {
    const auto& b=banks[static_cast<size_t>(bankForProgram(program))];
    return b.first+wrapIndex(program-b.first+delta%b.count,b.count);
}
constexpr int stepBank(int program,int delta) noexcept {
    // The panel arrows cycle the seven playable banks (Lab + six factory
    // banks). User presets remain available from the preset browser, but are
    // not an empty stop in the hardware-style bank cycle.
    const int bank=bankForProgram(program);
    const int position=bank==6||bank==7?0:bank+1; // Lab, Halls, Plates, ... Spaces
    const int next=wrapIndex(position+delta%7,7);
    return next==0?banks[6].first:banks[static_cast<size_t>(next-1)].first;
}
// JUCE normalises and denormalises the 0.1 dB parameter. The float
// round-trip (including fused arithmetic on ARM) may leave a tiny residual
// near unity. Snap only this sub-step numerical noise, not an actual gain step.
inline constexpr float unityToleranceDb=0.0001f;
constexpr float inputIndicatorDegrees(float db) noexcept {
    if(db>=-unityToleranceDb&&db<=unityToleranceDb)return 0.f;
    return db<0 ? (db<-24.f?-24.f:db)*(135.f/24.f) : (db>12.f?12.f:db)*(135.f/12.f);
}
}
