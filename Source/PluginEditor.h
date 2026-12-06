#pragma once
#include "PluginProcessor.h"
#include <functional>
class PanelControl final:public juce::Component,public juce::SettableTooltipClient {
public:
 PanelControl(juce::String name,std::function<void()> click,std::function<void(int)> turn={});
 void paint(juce::Graphics&)override;
 void mouseDown(const juce::MouseEvent&)override;
 void mouseDrag(const juce::MouseEvent&)override;
 void mouseUp(const juce::MouseEvent&)override;
 void mouseWheelMove(const juce::MouseEvent&,const juce::MouseWheelDetails&)override;
 bool keyPressed(const juce::KeyPress&)override;
private:
 std::function<void()> press;std::function<void(int)> step;
 bool down=false,dragged=false;int last=0;
};
class R7Editor final:public juce::AudioProcessorEditor,private juce::Timer {
public:
 explicit R7Editor(R7Processor&);~R7Editor()override;
 void paint(juce::Graphics&)override;void resized()override;
private:
 void timerCallback()override;
 enum class Mode{program,edit,system,reg,store,tap};
 void action(const juce::String&);
 void turn(int);void select(int);void display(juce::Graphics&);
 std::pair<juce::String,juce::String> lines()const;
 juce::String formatted(int)const;
 struct UI {std::unique_ptr<PanelControl> zone;juce::Rectangle<float> logical;};
 void control(const char* name,float x,float y,float w,float h,bool rotary=false);
 R7Processor& p;juce::Image plate,labels,cache;
 std::vector<UI> zones;
 Mode mode=Mode::program;int edit=0,system=0,slot=0;
 double previousTap=0;float meterL=0,meterR=0;
 JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(R7Editor)
};
