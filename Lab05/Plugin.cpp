#include "Core.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include "BinaryData.h"
namespace {
const juce::StringArray names{"Gold Hall","Deep Stone","Studio A","Small Room","Medium & Dark","Snare Plate A","Late Base","Early Base"};
using State=juce::AudioProcessorValueTreeState;
State::ParameterLayout layout(){
    State::ParameterLayout p;
    p.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"profile",1},"Profile",names,0));
    auto add=[&](const char* id,const char* label,float lo,float hi,float d,float step){
        p.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id,1},label,juce::NormalisableRange<float>(lo,hi,step),d));
    };
    add("input","Input",-24,12,0,.1f);add("decay","Decay",.5f,2,1,.01f);
    add("tail","Tail",0,200,100,.1f);add("mix","Wet mix",0,100,100,.1f);return p;
}
class Processor final:public juce::AudioProcessor{
public:
    Processor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true).withOutput("Output",juce::AudioChannelSet::stereo(),true)){}
    State state{*this,nullptr,"Lab05",layout()};
    std::atomic<float> *profile=state.getRawParameterValue("profile"),*input=state.getRawParameterValue("input"),
        *decay=state.getRawParameterValue("decay"),*tail=state.getRawParameterValue("tail"),*mix=state.getRawParameterValue("mix");
    juce::SmoothedValue<float> wet,trim;
    std::unique_ptr<lab5::Core> engine;
    bool first=true;
    const juce::String getName()const override{return "R7 Verb Lab 05";}
    bool isBusesLayoutSupported(const BusesLayout& l)const override{return l.getMainInputChannelSet()==juce::AudioChannelSet::stereo()&&l.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();}
    void prepareToPlay(double rate,int)override{
        engine.reset();first=true;
        if(!(rate>=32000&&rate<=192000))return;
        auto d=std::make_unique<lab5::Core>(rate);
        const double seconds[]={2.25,1.8,.875,.6,1.125,1.8,2.4,.55};
        const float levels[]={.35924854f,.21302029f,.3314942f,.35924854f,.25018377f,.22175862f,.27f,0};
        for(int i=0;i<8;i++){
            auto read=[i](const char* suffix){
                int size=0;
                auto id="P"+std::to_string(i+1)+suffix;
                auto* data=BinaryData::getNamedResource(id.c_str(),size);
                if(!data||size<1)throw std::runtime_error("missing profile");
                return std::istringstream(std::string(data,size));
            };
            auto a=read("_r7m"),b=read("_lf");
            d->load(i,a,b,seconds[i],levels[i],i==2?1920:i==7?0:3840);
        }
        engine=std::move(d);wet.reset(rate,.015);trim.reset(rate,.015);
    }
    void reset()override{if(engine)engine->reset();first=true;}
    void releaseResources()override{engine.reset();}
    void processBlock(juce::AudioBuffer<float>& audio,juce::MidiBuffer&)override{
        juce::ScopedNoDenormals no;
        if(!engine||audio.getNumChannels()!=2)return;
        auto* l=audio.getWritePointer(0);auto* r=audio.getWritePointer(1);
        auto m=mix->load()*.01f,t=juce::Decibels::decibelsToGain(input->load());
        if(first){wet.setCurrentAndTargetValue(m);trim.setCurrentAndTargetValue(t);first=false;}
        wet.setTargetValue(m);trim.setTargetValue(t);
        const int j=juce::jlimit(0,7,juce::roundToInt(profile->load()));
        float a[512],b[512];
        for(int p=0;p<audio.getNumSamples();p+=512){
            int n=std::min(512,audio.getNumSamples()-p);
            for(int i=0;i<n;++i){float g=trim.getNextValue();a[i]=g*l[p+i];b[i]=g*r[p+i];}
            engine->process(j,a,b,n,a,b,decay->load(),tail->load()*.01f);
            for(int i=0;i<n;++i){
                float v=wet.getNextValue();
                l[p+i]=(1-v)*l[p+i]+v*a[i];r[p+i]=(1-v)*r[p+i]+v*b[i];
            }
        }
    }
    bool hasEditor()const override{return true;}
    juce::AudioProcessorEditor* createEditor()override;
    double getTailLengthSeconds()const override{return 12.;}
    bool acceptsMidi()const override{return false;}
    bool producesMidi()const override{return false;}
    int getNumPrograms()override{return 1;}
    int getCurrentProgram()override{return 0;}
    void setCurrentProgram(int)override{}
    const juce::String getProgramName(int)override{return {};}
    void changeProgramName(int,const juce::String&)override{}
    void getStateInformation(juce::MemoryBlock& b)override{
        if(auto xml=state.copyState().createXml())copyXmlToBinary(*xml,b);
    }
    void setStateInformation(const void* b,int n)override{
        if(auto xml=getXmlFromBinary(b,n))if(xml->hasTagName("Lab05"))state.replaceState(juce::ValueTree::fromXml(*xml));
    }
};
class Panel final:public juce::AudioProcessorEditor{
    juce::ComboBox selector;
    juce::Slider controls[4];
    std::unique_ptr<State::ComboBoxAttachment> menu;
    std::unique_ptr<State::SliderAttachment> links[4];
public:
    explicit Panel(Processor& p):AudioProcessorEditor(p){
        selector.addItemList(names,1);addAndMakeVisible(selector);selector.setBounds(202,22,313,36);
        selector.setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff100c0c));
        selector.setColour(juce::ComboBox::textColourId,juce::Colour(0xffff674e));
        menu=std::make_unique<State::ComboBoxAttachment>(p.state,"profile",selector);
        const char* ids[]={"input","decay","tail","mix"};const char* units[]={" dB"," x"," %"," %"};
        double defaults[]={0,1,100,100};
        for(int i=0;i<4;i++){
            auto& c=controls[i];addAndMakeVisible(c);c.setBounds(14+i*129,103,124,111);
            c.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            c.setTextBoxStyle(juce::Slider::TextBoxBelow,false,95,22);c.setTextValueSuffix(units[i]);
            c.setColour(juce::Slider::rotarySliderFillColourId,juce::Colour(0xffee5139));
            c.setColour(juce::Slider::textBoxOutlineColourId,juce::Colours::transparentBlack);
            links[i]=std::make_unique<State::SliderAttachment>(p.state,ids[i],c);
            c.setDoubleClickReturnValue(true,defaults[i]);
        }
        selector.onChange=[this]{enableTail();};enableTail();setSize(540,244);
    }
    void enableTail(){for(int i:{1,2})controls[i].setEnabled(selector.getSelectedId()!=8);}
    void paint(juce::Graphics& g)override{
        g.fillAll(juce::Colour(0xff212124));g.setColour(juce::Colours::white);
        g.setFont(24.f);g.drawText("R7 Verb",24,20,110,38,juce::Justification::centredLeft);
        g.setFont(14.f);g.setColour(juce::Colour(0xffff7359));g.drawText("LAB 05",120,22,70,36,juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xffdddddd));const char* labels[]={"INPUT","DECAY","TAIL","WET MIX"};
        for(int i=0;i<4;i++)g.drawText(labels[i],14+i*129,78,124,23,juce::Justification::centred);
    }
};
juce::AudioProcessorEditor* Processor::createEditor(){return new Panel(*this);}
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new Processor;}
