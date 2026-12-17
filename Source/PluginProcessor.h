#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Impulse/Engine.h"
#include "FactoryPrograms.h"
#include "ProgramNavigation.h"
#include <atomic>
#include <memory>
#include <mutex>
namespace r7license { class LicenseState; }
class R7Processor final:public juce::AudioProcessor,private juce::Thread {
public:
 struct UserPreset {bool valid=false;juce::String name; r7::Params params=r7::defaults();};
 juce::SharedResourcePointer<r7license::LicenseState> access;
 R7Processor();~R7Processor() override;
 void prepareToPlay(double,int)override;void releaseResources()override;void reset()override;
 void processBlock(juce::AudioBuffer<float>&,juce::MidiBuffer&)override;
 bool isBusesLayoutSupported(const BusesLayout&)const override;
 juce::AudioProcessorEditor* createEditor()override;
 bool hasEditor()const override{return true;}
 const juce::String getName()const override{return "R7 Verb";}
 bool acceptsMidi()const override{return false;}bool producesMidi()const override{return false;}bool isMidiEffect()const override{return false;}
 double getTailLengthSeconds()const override{return 54.;}
 int getNumPrograms()override{return programCount;}int getCurrentProgram()override{return currentProgram.load();}
 void setCurrentProgram(int i)override{loadProgram(i);}const juce::String getProgramName(int)override;void changeProgramName(int,const juce::String&)override{}
 void getStateInformation(juce::MemoryBlock&)override;void setStateInformation(const void*,int)override;
 juce::AudioProcessorValueTreeState state;
 static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();
 r7::Params parameters()const;
 void setValue(const char*,float);
 float value(const char*)const;
 void loadProgram(int);void saveRegister(int);void recallRegister(int);
 int storeCurrentUserPreset(const juce::String&);
 UserPreset getUserPreset(int slot) const;
 static int sharedWindowWidth();static void setSharedWindowWidth(int);
 bool programValues(int, r7::Params&) const;
 enum EditMode { Classic, Edit, Always };
 static int editMode();static void setEditMode(int);
 static int sharedTheme();static void setSharedTheme(int);
 static int sharedDisplayLevel();static void setSharedDisplayLevel(int);
 static int sharedMotion();static void setSharedMotion(int);
 static int favoritePreset(int slot);static void setFavoritePreset(int slot,int program);
 static juce::String programName(int index);
 int bankSelection(int bank) const noexcept;
 void rememberProgram(int program) noexcept;
 static constexpr int programCount=r7::totalPrograms;
 std::atomic<float> meterL{0},meterR{0};
 // 0=not prepared, 1=waiting for Impulse edits, 2=building, 3=ready, 4=error.
 std::atomic<int> modelStatus{0};
 // 1: missing bank, 2: invalid bank / engine construction failure.
 std::atomic<int> modelError{0};
 std::atomic<int> editorWidth{1470};
 std::atomic<bool> measured{false};
 void retryBank() noexcept {retry.fetch_add(1);}
private:
 std::atomic<unsigned> retry{0},programChange{0};
 std::atomic<int> currentProgram{0};
 std::array<std::atomic<int>,r7::banks.size()> rememberedPrograms{};
 std::array<std::atomic<float>*,r7::Count> param{};
 std::atomic<float>* inGain{};std::atomic<float>* wet{};std::atomic<float>* power{};std::atomic<float>* motion{};
 struct Prepared {
  bool motion=false,measured=false;unsigned generation=0;size_t frames=0;
  r7::Params params{};
  std::unique_ptr<r7imp::MotionEngine> impulse;
  void reset() noexcept {impulse->reset();}
 };
 std::unique_ptr<Prepared> prepareEngine(bool,const r7::Params&);
 void run() override;
 Prepared* active=nullptr; Prepared* old=nullptr;
 std::atomic<Prepared*> pending{nullptr},retired{nullptr};
 int fadeRemaining=0,fadeLength=1,fadeLead=0;
 std::atomic<bool> reschedule{false};
 // Audio-thread owned failure memo: never rebuild a known failing offline
 // request on every block. A new prepare or parameter change retries it.
 int offlineFailedMode=-1;unsigned offlineRetry=0;
 r7::Params offlineFailedParams{};
 // Initialized before starting the loader; only read by that loader.
 bool initialMotion=false;
 r7::Params initialRequestParams{};
 // Kernel preparation is shared by the worker and offline rendering only.
 unsigned bankGeneration=0;
 std::mutex impulseBankMutex;
 std::unique_ptr<r7imp::Bank> impulseBank;
 std::filesystem::path impulseBankPath;
 bool preparedForAudio=false; // host serialises prepare/release/process
 double fs=96000;int block=512;
 juce::AudioBuffer<float> dry,input,newWet,oldWet;
 juce::SmoothedValue<float> gainSm,wetSm,onSm;
 juce::CriticalSection regLock;std::array<juce::ValueTree,4> regs;
 JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(R7Processor)
};
