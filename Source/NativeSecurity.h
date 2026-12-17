#pragma once
#include <juce_cryptography/juce_cryptography.h>
#include <juce_events/juce_events.h>
struct R7LicenseTestAccess;
namespace r7auth {
bool verify(const juce::String&,const juce::String&,const char*);
bool paidSignature(const juce::String&,const juce::String&,const char*);
bool trialSignature(const juce::String&,const char*);
class Evidence final {
public:
 Evidence():expected(mix(uint64_t(juce::Random::getSystemRandom().nextInt64())|1u)),expectedWitness(mix(expected^0x53ea79b4d169208full)){}
 void publish(bool permitted) noexcept {value.store(permitted?expected:0,std::memory_order_release);witness.store(permitted?expectedWitness:0,std::memory_order_release);}
 bool valid() const noexcept {return value.load(std::memory_order_acquire)==expected&&witness.load(std::memory_order_acquire)==expectedWitness;}
private:
 static uint64_t mix(uint64_t x) noexcept {x^=x>>30;x*=0xbf58476d1ce4e5b9ull;x^=x>>27;x*=0x94d049bb133111ebull;return (x^(x>>31))|1u;}
 const uint64_t expected,expectedWitness;std::atomic<uint64_t> value{0},witness{0};
};
class Integrity final : private juce::Thread {
public:
 Integrity();~Integrity() override;
 bool trusted() const noexcept {return accepted.load(std::memory_order_acquire);}
private:
 friend struct ::R7LicenseTestAccess;
 std::atomic<bool> accepted{false};
 void run() override;
};
}


namespace r7auth { juce::String nonce(); }
