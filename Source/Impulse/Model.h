#pragma once
#include "../Model.h"
#include <array>
#include <vector>
#include <filesystem>
#include <string>
#include <cstdint>
#include <list>
namespace r7imp {
using namespace r7;
struct Kernel {
 // input-major, LL RL LR RR (output immediately within each input)
 std::array<std::vector<float>,4> ch;
 size_t size() const {return ch[0].size();}
 void resize(size_t n){for(auto& c:ch)c.resize(n);}
};
struct Anchor {std::string id,mode,source;size_t frames{};Params p{};};
struct Result {Kernel ir;std::string description; bool measured=false;};
class Bank {
public:
 explicit Bank(const std::filesystem::path&);
 bool valid() const {return !anchors.empty();}
 const std::vector<Anchor>& catalog()const{return anchors;}
 Kernel load(const Anchor&,bool motion=false)const;
 Result build(Params,bool motion=false)const;
private:
 std::filesystem::path root;
 std::vector<Anchor> anchors,extras;
 Result components(Params,bool) const;
 void readManifest(const std::filesystem::path&,bool);
 // Decoded anchors, reused while adjusting or browsing nearby presets.
 // Bank access is serialized by the processor; no cache on the audio thread.
 struct Cached {std::string key;Kernel kernel;size_t bytes;};
 mutable std::list<Cached> cache;
 mutable size_t cachedBytes=0;
 static constexpr size_t cacheBudget=32u*1024u*1024u;
 const Anchor& best(const Params&,bool early)const;
 Kernel early(const Params&,bool motion)const;
 Kernel late(const Params&,bool motion)const;
 Kernel delay(const Params&,const Kernel& lateField)const;
};
}
