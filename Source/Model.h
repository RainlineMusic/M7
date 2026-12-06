#pragma once
#include <array>
namespace r7 {
constexpr int captureRate=96000;
enum Param { RT, Size, Diff, Dens, Roll, HF, HFC, LF, LFC, VLF, ESelect, ERoll, Mod, Pre, EMix, LMix, DTime, DLevel, DMod, Count };
struct Descriptor { const char* id; const char* label; float min,max,step,initial; };
inline constexpr Descriptor descriptors[Count]={
 {"rt","Reverb Time",.2f,30,.05f,2},{"size","Size",0,30,1,12},
 {"diff","Diffusion",0,10,1,5},{"dens","Density",0,10,1,5},
 {"roll","Rolloff",80,28000,40,28000},{"hf","HF RT Multiply",.2f,1,.05f,1},
 {"hfc","HF RT Cross",200,16000,10,4000},{"lf","LF RT Multiply",.2f,4,.05f,1},
 {"lfc","LF RT Cross",80,4800,10,250},{"vlf","VLF Cut",-20,0,1,0},
 {"esel","Early Select",0,31,1,10},{"eroll","Early Rolloff",80,22400,40,22400},
 {"mod","Modulation",-1,10,1,-1},{"pre","Pre Delay",0,500,1,0},
 {"emix","Early Level",0,20,1,20},{"lmix","Late Level",0,20,1,20},
 {"dtime","Delay Time",100,1000,1,500},{"dlevel","Delay Level",-60,-6,1,-60},
 {"dmod","Delay Mod",-1,10,1,-1}
};
using Params=std::array<float,Count>;
inline Params defaults(){Params p{};for(int i=0;i<Count;++i)p[i]=descriptors[i].initial;return p;}
}
