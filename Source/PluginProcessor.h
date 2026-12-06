#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Engine.h"
#include "FactoryPrograms.h"
#include "ProgramNavigation.h"
#include <atomic>
#include <memory>
class R7Processor final:public juce::AudioProcessor {
public:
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
 int bankSelection(int bank) const noexcept;
 void rememberProgram(int program) noexcept;
 static constexpr int programCount=7+int(std::size(r7::factoryPrograms));
 static const char* programName(int index);
 std::atomic<float> meterL{0},meterR{0};
 // 0=not prepared, 3=algorithmic ready, 4=initialization error.
 std::atomic<int> modelStatus{0};
private:
 std::atomic<int> currentProgram{0};
 std::array<std::atomic<int>,r7::banks.size()> rememberedPrograms{};
 std::array<std::atomic<float>*,r7::Count> param{};
 std::atomic<float>* inGain{};std::atomic<float>* wet{};std::atomic<float>* power{};std::atomic<float>* motion{};
 std::unique_ptr<r7::Engine> engine;
 double fs=96000;int block=512;
 juce::AudioBuffer<float> dry,input,newWet;
 juce::SmoothedValue<float> gainSm,wetSm,onSm;
 juce::CriticalSection regLock;std::array<juce::ValueTree,4> regs;
 JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(R7Processor)
};
