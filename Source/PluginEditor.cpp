#include "PluginEditor.h"
#include "DisplayFont.h"
#include "BinaryData.h"
#include "EditLayout.h"
#include "License.h"
#include <cmath>
#include <algorithm>

namespace {
constexpr const char* displayNames[]={"Dim","1","2","3","Bright"};
constexpr const char* themeNames[]={"Classic","Light"};
constexpr const char* editModes[]={"Classic","Edit","Always"};
int selectedTheme(){return R7Processor::sharedTheme();}
float displayIntensity(int n){constexpr float levels[]={.20f,.38f,.62f,.96f,1.f};return levels[juce::jlimit(0,4,n)];}
juce::Colour displayInk(int level){return (level==4?juce::Colour(0xffff9a76):juce::Colour(0xffff6248)).withMultipliedBrightness(displayIntensity(level));}
void dotText(juce::Graphics& g,const juce::String& text,juce::Rectangle<float> box,juce::Colour ink,float maxHeight=15.f){
    if(text.isEmpty())return;
    const float unit=std::min({maxHeight/7.f,box.getHeight()/7.f,box.getWidth()/(6.f*float(text.length())-1.f)});
    float x=box.getX(),y=box.getCentreY()-unit*3.5f;
    g.setColour(ink);
    for(int col=0;col<text.length();++col){auto bits=glyph(char(text[col]));
        for(int r=0;r<7;++r)for(int c=0;c<5;++c)
            if(bits[r]&(1<<(4-c)))g.fillRect(x+(col*6+c)*unit,y+r*unit,unit*.83f,unit*.83f);
    }
}
juce::Font panelFont(float size){
    static auto type=juce::Typeface::createSystemTypefaceFor(R7Artwork::LiberationSansRegular_ttf,R7Artwork::LiberationSansRegular_ttfSize);
    return juce::Font(juce::FontOptions(type).withHeight(size));
}
// A larger, independent popup is deliberate: the rack-height plugin editor
// remains unchanged and the lists are not clipped by the DAW's editor window.
class PresetNameEditor final:public juce::Component {
 juce::TextEditor name;
 juce::TextButton save{"Save"},cancel{"Cancel"};
 std::function<void(juce::String)> submit;
 void finish(bool accept){if(accept&&submit)submit(name.getText().trim().toUpperCase());if(auto* box=findParentComponentOfClass<juce::CallOutBox>())box->dismiss();}
public:
 explicit PresetNameEditor(std::function<void(juce::String)> fn):submit(std::move(fn)){
  name.setTextToShowWhenEmpty("Preset name",juce::Colour(0xff8e8a87));name.setInputRestrictions(16,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz 0123456789_-");
  name.setSelectAllWhenFocused(true);name.onReturnKey=[this]{finish(true);};
  save.onClick=[this]{finish(true);};cancel.onClick=[this]{finish(false);};
  addAndMakeVisible(name);addAndMakeVisible(save);addAndMakeVisible(cancel);setSize(330,94);
 }
 void resized()override{auto r=getLocalBounds().reduced(12);name.setBounds(r.removeFromTop(34));r.removeFromTop(8);cancel.setBounds(r.removeFromRight(82));r.removeFromRight(8);save.setBounds(r.removeFromRight(82));}
 void paint(juce::Graphics& g)override{g.fillAll(juce::Colour(0xff242526));g.setColour(juce::Colour(0xff8d3128));g.drawRect(getLocalBounds(),1);}
 void parentHierarchyChanged()override{if(isShowing())name.grabKeyboardFocus();}
};
class PresetBrowser final : public juce::Component {
    struct Model final : juce::ListBoxModel {
        std::function<int()> size;
        std::function<void(int,juce::Graphics&,int,int,bool)> draw;
        std::function<void(int)> choose,select,onReturn;
        std::function<void(int,const juce::MouseEvent&)> context;
        int getNumRows() override { return size ? size() : 0; }
        void paintListBoxItem(int row,juce::Graphics& g,int w,int h,bool selected) override {
            if(draw)draw(row,g,w,h,selected);
        }
        void selectedRowsChanged(int row) override { if(select&&row>=0)select(row); }
        void listBoxItemClicked(int row,const juce::MouseEvent& e) override { if(row<0)return;if(e.mods.isPopupMenu()&&context)context(row,e);else if(choose)choose(row); }
        void returnKeyPressed(int row) override { if(row>=0) { if(onReturn)onReturn(row); else if(choose)choose(row); } }
    };
    Model bankModel,presetModel;
    struct BrowserList final : juce::ListBox {
        BrowserList(const juce::String& name, juce::ListBoxModel* model) : juce::ListBox(name, model) {}
        bool keyPressed(const juce::KeyPress& key) override {
            return key == juce::KeyPress::spaceKey ? false : juce::ListBox::keyPressed(key);
        }
    };
    struct BrowserButton final : juce::TextButton {
        using juce::TextButton::TextButton;
        bool keyPressed(const juce::KeyPress& key) override {
            return key == juce::KeyPress::spaceKey ? false : juce::TextButton::keyPressed(key);
        }
    };
    BrowserList bankList{"Banks",&bankModel},presetList{"Presets",&presetModel};
    juce::Label heading,description,bankHeading,presetHeading;
    struct BrowserLook final:juce::LookAndFeel_V4 {
        juce::Font getTextButtonFont(juce::TextButton&,int h) override{return panelFont(std::min(15.f,float(h)*.62f));}
    } look;
    BrowserButton close{"Close"};
    std::function<void(int)> selectProgram;
    std::function<void(int)> recallProgram;
    std::function<void(int,int)> setFavorite;
    std::function<int(int)> remembered;
    int bank=0,active=0,preview=0;
    juce::Image enclosure;
    int brightness=3;
    static constexpr juce::uint32 panel=0xff242526, list=0xff171011, line=0xff442422, accent=0xffd84135;
    void paintRow(juce::Graphics& g,int w,int h,bool selected,const juce::String& text,const juce::String& suffix={},bool running=false) {
        auto r=juce::Rectangle<int>(0,0,w,h);
        g.fillAll(juce::Colour(list));
        if(selected){
            g.setColour(juce::Colour(0xff351b18));g.fillRect(r.reduced(2,1));
            g.setColour(juce::Colour(accent));g.fillRect(2,4,3,h-8);
        }
        auto body=r.reduced(10,0);auto tag=body.removeFromRight(suffix.isEmpty()?0:42);
        const auto ink=displayInk(brightness).withMultipliedBrightness(running||selected?1.f:.86f);
        dotText(g,text,body.toFloat().reduced(2,0).withTrimmedRight(suffix.isEmpty()?0.f:5.f),ink,15.f);
        if(suffix.isNotEmpty())dotText(g,suffix,tag.toFloat().reduced(1,0),ink,10.f);
    }
    void selectBank(int b) {
        if(b<0||b>=int(r7::banks.size()))return;
        bank=b;const auto& span=r7::banks[static_cast<size_t>(b)];
        presetHeading.setText(juce::String(span.count)+" presets",juce::dontSendNotification);
        presetList.updateContent();
        const int saved=remembered?remembered(b):span.first;
        const int selected=(preview>=span.first&&preview<span.first+span.count)?preview-span.first:
            juce::jlimit(0,span.count-1,saved-span.first);
        presetList.selectRow(selected,true,true);presetList.scrollToEnsureRowIsOnscreen(selected);
        presetList.repaint();
    }
    void choosePreset(int row) {
        const auto& span=r7::banks[static_cast<size_t>(bank)];
        if(row<0||row>=span.count)return;
        preview=span.first+row;
        if(selectProgram)selectProgram(preview);
        if(recallProgram)recallProgram(preview);
        presetList.repaint();
        const bool empty=preview>=r7::userBankFirst&&R7Processor::programName(preview)=="(Empty)";
        description.setText(empty?"Empty user slot. Store a preset first.":"Loaded: "+R7Processor::programName(preview)+".",juce::dontSendNotification);
    }
public:
    PresetBrowser(int selected,int running,std::function<void(int)> fn,std::function<void(int)> recallFn,std::function<void(int,int)> favoriteFn,std::function<int(int)> bankMemory,int lightLevel):selectProgram(std::move(fn)),recallProgram(std::move(recallFn)),setFavorite(std::move(favoriteFn)),remembered(std::move(bankMemory)),bank(r7::bankForProgram(selected)),active(running),preview(selected),brightness(lightLevel) {
        enclosure=juce::ImageCache::getFromMemory(R7Artwork::browser_jpg,R7Artwork::browser_jpgSize);
        setOpaque(true);
        heading.setText("Preset browser",juce::dontSendNotification);
        heading.setFont(panelFont(20.f));heading.setColour(juce::Label::textColourId,juce::Colour(0xffdeddd7));
        description.setText("Choose a bank, then click a preset to load.",juce::dontSendNotification);
        description.setFont(panelFont(12.f));description.setColour(juce::Label::textColourId,juce::Colour(0xffb8b8b8));
        bankHeading.setText("BANK",juce::dontSendNotification);
        for(auto* label:{&bankHeading,&presetHeading}) {
            label->setFont(panelFont(13.f));
            label->setColour(juce::Label::textColourId,juce::Colour(0xffa6a6a6));
        }
        for(auto* c:{static_cast<juce::Component*>(&bankHeading),static_cast<juce::Component*>(&presetHeading),
                      static_cast<juce::Component*>(&bankList),static_cast<juce::Component*>(&presetList)})
            addAndMakeVisible(c);
        close.setMouseClickGrabsKeyboardFocus(false);close.setLookAndFeel(&look);close.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff363636));
        close.onClick=[this]{if(auto* box=findParentComponentOfClass<juce::CallOutBox>())box->dismiss();};
        for(auto* box:{&bankList,&presetList}){
            box->setMouseClickGrabsKeyboardFocus(false);
            box->setColour(juce::ListBox::backgroundColourId,juce::Colour(list));
            box->setColour(juce::ListBox::outlineColourId,juce::Colour(line));
            box->setOutlineThickness(1);box->setRowHeight(30);
            box->setMultipleSelectionEnabled(false);
            box->getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId,juce::Colour(0xff777575));
        }
        bankModel.size=[]{return int(r7::banks.size());};
        bankModel.draw=[this](int i,juce::Graphics& g,int w,int h,bool selected){
            const auto& b=r7::banks[static_cast<size_t>(i)];
            paintRow(g,w,h,selected,b.name,juce::String(b.count));
        };
        bankModel.select=[this](int i){selectBank(i);};
        bankModel.choose=[this](int i){selectBank(i);};
        bankModel.onReturn=[this](int i){selectBank(i);presetList.grabKeyboardFocus();};
        presetModel.size=[this]{return r7::banks[static_cast<size_t>(bank)].count;};
        presetModel.draw=[this](int i,juce::Graphics& g,int w,int h,bool selected){
            const int program=r7::banks[static_cast<size_t>(bank)].first+i;
            const auto number=juce::String(i+1).paddedLeft('0',2);
            paintRow(g,w,h,selected,number+"   "+juce::String(R7Processor::programName(program)),program==active?"Loaded":"",program==active);
        };
        presetModel.select=[this](int row){if(row>=0&&row<r7::banks[size_t(bank)].count){preview=r7::banks[size_t(bank)].first+row;if(selectProgram)selectProgram(preview);}};
        presetModel.choose=[this](int row){choosePreset(row);};
        presetModel.context=[this](int row,const juce::MouseEvent& event){
            const auto& span=r7::banks[size_t(bank)];if(row<0||row>=span.count)return;
            const int program=span.first+row;preview=program;if(selectProgram)selectProgram(program);
            juce::PopupMenu menu;menu.addSectionHeader("Set quick preset");
            for(int i=0;i<4;++i)menu.addItem(i+1,"Slot "+juce::String(i+1)+"  "+R7Processor::programName(R7Processor::favoritePreset(i)));
            juce::Component::SafePointer<PresetBrowser> safe(this);
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetList),[safe,program](int result){if(safe!=nullptr&&result>=1&&result<=4&&safe->setFavorite)safe->setFavorite(program,result-1);});
            (void)event;
        };
        bankList.setComponentID("preset-banks");presetList.setComponentID("preset-programs");
        setSize(550,390);
        bankList.updateContent();bankList.selectRow(bank,true,true);selectBank(bank);
    }
    ~PresetBrowser() override {close.setLookAndFeel(nullptr);bankList.setModel(nullptr);presetList.setModel(nullptr);}
    void paint(juce::Graphics& g) override {g.fillAll(juce::Colour(panel));if(enclosure.isValid())g.drawImage(enclosure,getLocalBounds().toFloat());}
    void resized() override {
        auto area=getLocalBounds().reduced(19,15);

        auto left=area.removeFromLeft(juce::jlimit(120,175,area.getWidth()/3));area.removeFromLeft(10);
        bankHeading.setBounds(left.removeFromTop(22));presetHeading.setBounds(area.removeFromTop(22));
        bankList.setBounds(left);presetList.setBounds(area);
        if(presetList.getSelectedRow()>=0)presetList.scrollToEnsureRowIsOnscreen(presetList.getSelectedRow());
    }
};
}

PanelControl::PanelControl(juce::String name,std::function<void()> a,std::function<void(int)> b):press(std::move(a)),step(std::move(b)){
 setName(name);setTitle(name);setTooltip(name);setWantsKeyboardFocus(true);setMouseClickGrabsKeyboardFocus(false);setMouseCursor(step?juce::MouseCursor::UpDownResizeCursor:juce::MouseCursor::PointingHandCursor);
}
void PanelControl::paint(juce::Graphics&g){
 if(down&&!step&&getComponentID()!="display"){g.setColour(juce::Colours::black.withAlpha(.19f));g.fillEllipse(getLocalBounds().toFloat().reduced(3));}
}
void PanelControl::mouseDown(const juce::MouseEvent&){down=true;last=0;dragged=false;repaint();}
void PanelControl::mouseDoubleClick(const juce::MouseEvent&){if((getComponentID()=="input"||getComponentID()=="mix")&&press)press();}
void PanelControl::mouseDrag(const juce::MouseEvent& e){
 if(!step)return;int pos=(e.getDistanceFromDragStartX()-e.getDistanceFromDragStartY())/(dragPixels?dragPixels():4);int delta=pos-last;
 if(delta){step(delta);last=pos;dragged=true;}
}
void PanelControl::mouseUp(const juce::MouseEvent&e){if(down&&!dragged&&!step&&getLocalBounds().contains(e.getPosition())&&press)press();down=false;repaint();}
void PanelControl::mouseWheelMove(const juce::MouseEvent&,const juce::MouseWheelDetails& w){if(step&&!w.isInertial&&std::abs(w.deltaY)>.001f)step(w.deltaY>0?1:-1);}
bool PanelControl::keyPressed(const juce::KeyPress& k){
 if(step&&(k==juce::KeyPress::upKey||k==juce::KeyPress::rightKey)){step(1);return true;}
 if(step&&(k==juce::KeyPress::downKey||k==juce::KeyPress::leftKey)){step(-1);return true;}
 if(press&&k==juce::KeyPress::returnKey){press();return true;}return false;
}
class R7Editor::EditPanel final : public juce::Component {
    using Item=r7::panel::Item;
    R7Editor& owner;

    const Item* active=nullptr;
    int initial=0;
    r7::Params last{};
    float scale() const { return float(getWidth())/1440.f; }
    juce::Point<float> point(const juce::MouseEvent& e) const {
        return {e.position.x/scale(),e.position.y/scale()+147.f};
    }
    const Item* hit(const juce::MouseEvent& e) const {
        auto pos=point(e);
        for(const auto& item:r7::panel::items)
            if(item.contains(pos.x,pos.y))return &item;
        return nullptr;
    }
    void focus(const Item& item) {
        owner.edit=item.param;
        if(owner.mode==Mode::edit)owner.overlayUntil=0;
        else owner.showValue("panel");
        owner.repaint();
    }
    int current(const Item& item) const {
        const int raw=r7::panel::index(item.param,owner.p.value(r7::descriptors[item.param].id));
        return item.param==r7::Mix ? r7::panel::steps(item.param)-raw : raw;
    }
    void moveTo(int target) {
        const int delta=juce::jlimit(0,r7::panel::steps(active->param),target)-current(*active);
        if(delta){focus(*active);owner.adjustEdit(delta);refresh();}
    }
public:
    explicit EditPanel(R7Editor& o):owner(o) {
        setComponentID("edit-panel");
        setMouseClickGrabsKeyboardFocus(false);

    }
    void refresh(){
        auto now=owner.p.parameters();
        if(now!=last){last=now;repaint();}
    }
    void visibilityChanged() override { active=nullptr; }
    void mouseMove(const juce::MouseEvent& e) override {
        auto* item=hit(e);
        if(item)focus(*item);
        setMouseCursor(!item?juce::MouseCursor::NormalCursor:item->kind==r7::panel::dial?
            juce::MouseCursor::UpDownResizeCursor:item->kind==r7::panel::rail?
            juce::MouseCursor::LeftRightResizeCursor:juce::MouseCursor::PointingHandCursor);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        active=hit(e);
        if(!active || (active->param!=r7::ESelect && e.getNumberOfClicks()>1) || !e.mods.isLeftButtonDown()){
            active=nullptr;return;
        }
        focus(*active);
        initial=current(*active);
        const auto pos=point(e);
        if(active->kind==r7::panel::arrows && pos.y<active->y+28 && std::abs(pos.x-active->x)>15)
            moveTo(initial+(pos.x<active->x?-1:1));
        if(active->kind==r7::panel::rail && pos.y<active->y+17)mouseDrag(e);
    }
    void mouseUp(const juce::MouseEvent&) override {active=nullptr;}
    void mouseDrag(const juce::MouseEvent& e) override {
        if(!active)return;
        const int count=r7::panel::steps(active->param);
        if(active->kind==r7::panel::dial)
            moveTo(initial-juce::roundToInt(e.getDistanceFromDragStartY()*count/165.f));
        if(active->kind==r7::panel::rail)
            moveTo(juce::roundToInt((point(e).x-active->x)*count/active->width));
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        active=nullptr;
        if(auto* item=hit(e)){
            if(item->param==r7::ESelect)return;
            r7::Params base;
            if(owner.p.value("power")<.5f || !owner.p.programValues(owner.p.getCurrentProgram(),base))return;
            focus(*item);
            owner.p.setValue(r7::descriptors[item->param].id,base[item->param]);
            refresh();
        }
    }
    void mouseWheelMove(const juce::MouseEvent& e,const juce::MouseWheelDetails& w) override {
        if(w.isInertial || std::abs(w.deltaY)<.001f)return;
        if(auto* item=hit(e)){focus(*item);owner.adjustEdit(w.deltaY>0?1:-1);refresh();}
    }
    void paint(juce::Graphics& g) override {
        using namespace r7::panel;
        // Continue the rack artwork at both sides, then fade its last scanline
        // into the background. The drawer starts at the lip, above the crop.
        const int join=juce::roundToInt(getWidth()*225./1960.)-getY();
        if(owner.plate.isValid()){
            const auto& image=owner.plate;
            g.drawImage(image,0,join,getWidth(),getHeight()-join,
                        0,image.getHeight()-1,image.getWidth(),1);
            const juce::Colour floorColour(0xff090a0b);
            g.setGradientFill(juce::ColourGradient(floorColour.withAlpha(0.f),0,float(join),
                                                   floorColour,0,float(getHeight()),false));
            g.fillRect(0,join,getWidth(),getHeight()-join);
        }
        g.addTransform(juce::AffineTransform::translation(0,-147).scaled(scale()));
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        const bool light=owner.theme==1;
        g.setColour(juce::Colour(0xff080809));g.fillRoundedRectangle(118,141,1204,348,6);
        g.setColour(juce::Colour(light?0xff646464:0xff343436));g.fillRoundedRectangle(120,141,1200,345,4);
        juce::ColourGradient tray(juce::Colour(light?0xff7c7c7d:0xff09090b),0,147,juce::Colour(light?0xffa09f9d:0xff17181a),0,484,false);
        tray.addColour(.085,juce::Colour(light?0xffa5a4a2:0xff151618));
        tray.addColour(.24,juce::Colour(light?0xffbbbab7:0xff1d1e20));
        tray.addColour(.6,juce::Colour(light?0xffb3b2af:0xff1b1c1e));
        g.setGradientFill(tray);g.fillRoundedRectangle(121,141,1198,343,3);
        for(int x:{519,920}){
            g.setColour(juce::Colour(light?0xff979694:0xff0c0c0d));g.fillRect(x,147,1,337);
            g.setColour(juce::Colour(light?0xffd0cfcc:0xff2a2b2c));g.fillRect(x+1,147,1,337);
        }
        g.setColour(juce::Colour(light?0xff979694:0xff0d0e0f));g.fillRect(122,325,1196,1);
        g.setColour(juce::Colour(light?0xffd0cfcc:0xff2b2c2d));g.fillRect(122,326,1196,1);
        auto metal=[&](float x,float y,float w,float h,bool knob){
            juce::Graphics::ScopedSaveState save(g);
            juce::Rectangle<float> box(x-w/2,y-h/2,w,h);
            juce::ColourGradient shadow(juce::Colours::black.withAlpha(light?.19f:.66f),x,y+h*.1f,juce::Colours::transparentBlack,x+w*(light?1.03f:.87f),y+h*.1f,true);
            shadow.addColour(.50,juce::Colours::black.withAlpha(light?.085f:.38f));
            g.setGradientFill(shadow);g.fillRect(box.expanded(w*.6f,w*.85f));
            juce::Path mask;mask.addEllipse(box);g.reduceClipRegion(mask);
            const float sx=w/(knob?90.f:50.f),sy=h/(knob?92.f:32.f);
            g.setOpacity(light?1.f:.89f);
            g.drawImage(owner.plate,juce::Rectangle<float>(x-(knob?219.f:867.f)*sx,y-(knob?117.4f:87.f)*sy,1960*sx,225*sy));
        };
        g.setFont(panelFont(16.f));
        for(auto& item:items){
            const float x=float(item.x),y=float(item.y),w=float(item.width);
            const float fraction=float(current(item))/steps(item.param);
            float cx=x,baseline=y+53;
            if(item.kind==dial){
                metal(x,y-2,w*90/83,w*92/83,true);
                const float a=juce::MathConstants<float>::pi*(fraction*1.5f-.75f);
                const float r=w*32/83,d=w*3.2f/83;
                g.setColour(juce::Colour(light?0xff141414:0xff242323));
                g.fillEllipse(x+std::sin(a)*r-d,y-std::cos(a)*r-d,d*2,d*2);
                baseline=y+w/2+19;
            }else if(item.kind==rail){
                g.setColour(juce::Colour(0xff424242));g.fillRoundedRectangle(x-6,y-4,w+12,10,5);
                g.setColour(juce::Colour(0xff090909));g.fillRoundedRectangle(x-6,y-5,w+12,10,5);
                const float t=x+w*fraction;
                metal(t,y,31,24,false);
                g.setColour(juce::Colour(light?0xffe0e0dc:0xff414141));g.fillRoundedRectangle(t-1,y-6,2,12,1);
                cx+=w/2;baseline=y+29;
            }else{
                for(float d:{-1.f,1.f}){
                    metal(x+54*d,y,50,32,false);
                    g.setColour(juce::Colour(light?0xff343538:0xffdeded9));
                    g.drawLine(x+94*d,y-10,x+102*d,y,2);
                    g.drawLine(x+94*d,y+10,x+102*d,y,2);
                }
            }
            juce::Graphics::ScopedSaveState save(g);
            g.addTransform(juce::AffineTransform::shear(-.18f,0).translated(cx,baseline-5));
            g.setColour(juce::Colour(light?0xff28292a:0xffd9d9d4));
            g.drawText(item.label,-74,-10,148,20,juce::Justification::centred,false);
        }
    }
};

#include "Activation.inc"
R7Editor::R7Editor(R7Processor& proc):AudioProcessorEditor(proc),p(proc){
 const int width=R7Processor::sharedWindowWidth();
 applyTheme(selectedTheme());
 if(auto xml=juce::XmlDocument::parse(juce::String::fromUTF8(R7Artwork::silkscreen_svg,R7Artwork::silkscreen_svgSize)))labels=juce::Drawable::createFromSVG(*xml);
 auto lightSvg=juce::String::fromUTF8(R7Artwork::silkscreen_svg,R7Artwork::silkscreen_svgSize).replace("#d9d9d4","#343538").replace("#dadbd6","#343538");
 if(auto xml=juce::XmlDocument::parse(lightSvg))lightLabels=juce::Drawable::createFromSVG(*xml);
 browsedProgram=lastObservedProgram=p.getCurrentProgram();
 editPanel=std::make_unique<EditPanel>(*this);addChildComponent(*editPanel);
 setOpaque(true);setResizable(true,true);setResizeLimits(980,112,1960,225);
 if(auto* c=getConstrainer())c->setFixedAspectRatio(1960./225.);
 control("display",623.5f,115.f,383.f,106.f);
 control("input",219,119.4f,83,83,true);control("encoder",1023,120.8f,113,113,true);
 control("prev",867,87.6f,50,31);control("next",867,150.1f,50,31);
 control("prog",1149,62.7f,51,30);control("reg",1215,62.7f,51,30);
 control("system",1149,113.2f,51,30);control("store",1215,113.2f,51,30);
 control("edit",1149,163.8f,51,30);control("enter",1215,163.8f,51,30);
 for(int i=0;i<4;++i)control(("favorite"+std::to_string(i+1)).c_str(),1344.f+85.f*i,67.4f,51,30);
 control("mix",1674,150.6f,54,54,true);control("power",1760,81.1f,54,54);
 setSize(width,juce::roundToInt(width*225./1960.));
 restoringSize=false;resized();syncEditPanel();
 activation=std::make_unique<Activation>(*this);
 addChildComponent(*activation);activation->setBounds(getLocalBounds());activation->poll();
 startTimerHz(25);
}
void R7Editor::applyTheme(int index){
 index=juce::jlimit(0,1,index);
 if(index==theme)return;
 const char* data[]={R7Artwork::hardware_jpg,R7Artwork::hardware_light_jpg};
 const int sizes[]={R7Artwork::hardware_jpgSize,R7Artwork::hardware_light_jpgSize};
 auto next=juce::ImageCache::getFromMemory(data[index],sizes[index]);
 if(next.isValid()){plate=std::move(next);theme=index;repaint();}
}
R7Editor::~R7Editor(){stopTimer();if(presetCallout!=nullptr)presetCallout->dismiss();if(nameCallout!=nullptr)nameCallout->dismiss();}
void R7Editor::control(const char* name,float x,float y,float w,float h,bool rotary){
 juce::String id(name);std::function<void(int)> fn;
 if(rotary)fn=[this,id](int n){if(p.value("power")<.5f)return;
  if(id=="input"){p.setValue("input",juce::jlimit(-24.f,12.f,p.value("input")+.5f*n));showValue("input");}
  else if(id=="mix"){p.setValue("wet",juce::jlimit(0.f,100.f,p.value("wet")+float(n)));showValue("wet");}
  else turn(n);repaint();};
 auto zone=std::make_unique<PanelControl>(id,[this,id]{action(id);},std::move(fn));
 zone->setComponentID(id);
 if(id=="encoder")zone->dragPixels=[this]{return mode==Mode::system&&(system==4||system==6)?35:4;};
 if(id=="display"){zone->setTitle("Preset browser");zone->setTooltip("Open preset browser");}
 else if(id=="prev")zone->setTooltip("Previous bank / parameter");
 else if(id=="next")zone->setTooltip("Next bank / parameter");
 else if(id=="encoder")zone->setTooltip("Browse presets within bank / adjust value");
 else if(id=="mix")zone->setTooltip("Wet mix, 0 to 100 percent; double-click to reset");
 else if(id=="input")zone->setTooltip("Input gain; double-click to reset to 0 dB");

 addAndMakeVisible(*zone);zones.push_back({std::move(zone),{x-w*.5f,y-h*.5f,w,h}});
}
int R7Editor::editorHeight(int width) const {
 return juce::roundToInt(editPanel && editPanel->isVisible()?width*502./1440.:width*225./1960.);
}
void R7Editor::syncEditPanel(){
 const int setting=R7Processor::editMode();
 if(mode!=Mode::edit || setting!=R7Processor::Classic)classicOpen=false;
 const bool expanded=setting==R7Processor::Always || (mode==Mode::edit && (setting==R7Processor::Edit || classicOpen));
 if(expanded!=editPanel->isVisible()){
  const int width=getWidth();
  editPanel->setVisible(expanded);
  restoringSize=true;
  if(auto* c=getConstrainer())c->setFixedAspectRatio(expanded?1440./502.:1960./225.);
  setResizeLimits(980,editorHeight(980),1960,editorHeight(1960));
  setSize(width,editorHeight(width));
  restoringSize=false;
  resized();
 }
 if(expanded){
  editPanel->setEnabled(p.value("power")>=.5f && (!activation||!activation->isVisible()));
  editPanel->refresh();
 }
}
void R7Editor::resized(){
 if(!restoringSize&&getWidth()>=980&&getWidth()<=1960){p.editorWidth.store(getWidth());if(getWidth()!=R7Processor::sharedWindowWidth())R7Processor::setSharedWindowWidth(getWidth());}
 const int rack=juce::roundToInt(getWidth()*225./1960.);
 const int lip=juce::roundToInt(getWidth()*147./1440.);
 if(activation)activation->setBounds(getLocalBounds());
 if(editPanel)editPanel->setBounds(0,lip,getWidth(),std::max(0,getHeight()-lip));
 float sx=getWidth()/1960.f,sy=rack/225.f;
 for(auto& z:zones)z.zone->setBounds(juce::Rectangle<float>(z.logical.getX()*sx,z.logical.getY()*sy,z.logical.getWidth()*sx,z.logical.getHeight()*sy).toNearestInt());
}

void R7Editor::paint(juce::Graphics& g){
 g.fillAll(juce::Colour(0xff181818));g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
 if(plate.isValid())g.drawImage(plate,juce::Rectangle<float>(0,0,float(getWidth()),getWidth()*225.f/1960.f));
 if(auto* activeLabels=(theme==1?lightLabels.get():labels.get()))activeLabels->draw(g,1.f,juce::AffineTransform::scale(getWidth()/1960.f,getWidth()/1960.f));
 juce::Graphics::ScopedSaveState save(g);g.addTransform(juce::AffineTransform::scale(getWidth()/1960.f,getWidth()/1960.f));
 auto dot=[&](float x,float y,float radius,float deg,float size){float a=deg*juce::MathConstants<float>::pi/180.f;float px=x+std::sin(a)*radius,py=y-std::cos(a)*radius;g.setColour(juce::Colour(0xff110a06));g.fillEllipse(px-size,py-size,2*size,2*size);g.setColour(juce::Colour(0xff793526));g.fillEllipse(px-size*.63f,py-size*.63f,size*1.26f,size*1.26f);};
 dot(219,119.4f,32,r7::inputIndicatorDegrees(p.value("input")),3.2f);
 dot(1760,81.1f,20,p.value("power")>.5f?43.f:-43.f,3.f);
 dot(1674,150.6f,20,-135.f+2.7f*p.value("wet"),3.f);
 display(g);
}
juce::String R7Editor::formatted(int i)const{
 float v=p.value(r7::descriptors[i].id);
 if((i==r7::Mod||i==r7::DMod)&&v<0)return "Off";
 if(i==r7::DLevel&&v<-20.5f)return "Off";
 if(i==r7::Size&&v==0)return "Small";if(i==r7::Size&&v==30)return "Large";
 if((i==r7::Diff||i==r7::Dens||i==r7::Mod||i==r7::DMod)&&v==0)return "Low";
 if((i==r7::Diff||i==r7::Dens||i==r7::Mod||i==r7::DMod)&&v==10)return "High";
 if(i==r7::RT)return juce::String(v,2)+" s";
 if(i==r7::HF||i==r7::LF)return juce::String(v,2)+" x";
 if(i==r7::Mix)return juce::String(int(r7::earlyMixLevel(v)))+"/"+juce::String(int(r7::reverbMixLevel(v)));
 if((i==r7::Roll||i==r7::ERoll)&&v>=r7::fullFrequency-.5f)return "Full";
 if(i==r7::HFC||i==r7::LFC||i==r7::Roll||i==r7::ERoll)return juce::String(int(v))+" Hz";
 if(i==r7::Pre||i==r7::DTime)return juce::String(int(v))+" ms";
 if(i==r7::VLF||i==r7::DLevel)return juce::String(int(v))+" dB";
 return juce::String(int(v));
}
std::pair<juce::String,juce::String> R7Editor::lines()const{
 if(juce::Time::getMillisecondCounterHiRes()<overlayUntil){if(overlayParameter=="input")return {"Input Gain",juce::String(p.value("input"),1)+" dB"};if(overlayParameter=="wet")return {"Wet Mix",juce::String(p.value("wet"),1)+" %"};}
 if(juce::Time::getMillisecondCounterHiRes()<overlayUntil&&overlayParameter=="empty")return {"Quick Preset","Empty Slot"};
 if(juce::Time::getMillisecondCounterHiRes()<overlayUntil&&overlayParameter=="full")return {"User Bank","Full"};
 if(mode==Mode::program&&p.modelStatus.load()==4)return {"Impulse Error",p.modelError.load()==1?"No bank found":"Invalid bank"};
 if(mode==Mode::edit || (overlayParameter=="panel" && juce::Time::getMillisecondCounterHiRes()<overlayUntil)){
  auto label=juce::String(r7::descriptors[edit].label);
  if(p.modelStatus.load()==1||p.modelStatus.load()==2)label+=" ...";
  return {label,formatted(edit)};
 }
 if(mode==Mode::system){switch(system){case 7:return {p.access->trialUsable()?"Activate":"Activation",p.access->paid()?"Activated":p.access->trialUsable()?"Trial":"Not activated"};case 0:return {"Wet Mix",juce::String(p.value("wet"),1)+" %"};case 1:return {"Input Gain",juce::String(p.value("input"),1)+" dB"};case 2:return {"Motion",R7Processor::sharedMotion()?"Motion on":"Motion off"};case 3:return {"Display Level",juce::String(displayNames[displayPending])+(displayPending!=R7Processor::sharedDisplayLevel()?" *":"")};case 6:return {"Edit Mode",editModes[R7Processor::editMode()]};case 4:return {"Theme",themeNames[juce::jlimit(0,1,theme)]};default:return {"Impulse Bank",p.modelStatus.load()==4?(p.modelError.load()==1?"Missing - Enter":"Error - Enter"):p.modelStatus.load()==1?"Waiting":p.modelStatus.load()==2?"Loading":p.modelStatus.load()==3?(p.measured.load()?"Measured":"Interpolated"):"Not prepared"};}}
 if(mode==Mode::recall)return {"Recall Preset",R7Processor::programName(browsedProgram)+" ?"};
 if(mode==Mode::store){const bool blink=((juce::Time::getMillisecondCounter()/500)&1)==0;return {"Store Preset",saveName+(blink?"_":" ")};}
 const int program=browsedProgram;
 const auto& bank=r7::banks[static_cast<size_t>(r7::bankForProgram(program))];
 juce::String name=R7Processor::programName(program);
 if(program!=p.getCurrentProgram())name=name.substring(0,15).paddedRight(' ',15)+"*";
 const int number=program>=r7::userBankFirst?program-r7::userBankFirst+1:program>=r7::labPrograms?r7::factoryPrograms[program-r7::labPrograms].slot:program+1;
 if(program==p.getCurrentProgram()&&(p.modelStatus.load()==1||p.modelStatus.load()==2))
  return {name,"Loading..."};
 return {name,juce::String(bank.name)+" "+juce::String(number).paddedLeft('0',2)};
}
void R7Editor::display(juce::Graphics& g){
 if(p.value("power")<.5f)return;
 const int light=(mode==Mode::system&&system==3)?displayPending:R7Processor::sharedDisplayLevel();
 const float intensity=displayIntensity(light);
 auto [line1,line2]=lines();juce::String values[2]={line1,line2};
 for(int row=0;row<2;++row)for(int col=0;col<16;++col){
  char c=col<values[row].length()?char(values[row][col]):' ';auto bitmap=glyph(c);
  float x=369.5f+68+col*22.4f,y=62+15+row*46;
  for(int dy=0;dy<7;++dy)for(int dx=0;dx<5;++dx){
   float xx=x+dx*3.10f,yy=y+dy*3.68f;bool on=(bitmap[dy]&(1<<(4-dx)))!=0;
   g.setColour(on?juce::Colour(0xffff4230).withMultipliedBrightness(intensity):juce::Colour(0x1b5b0c0c));g.fillRect(xx,yy,2.5f,3.05f);
   if(on){g.setColour(displayInk(light));g.fillRect(xx+.25f,yy+.30f,2.0f,2.5f);}
  }
 }
 for(int c=0;c<2;++c)for(int i=0;i<9;++i){
  float v=c?meterR:meterL;float d=juce::Decibels::gainToDecibels(v,-80.f);bool on=d>=(-6.f*i);
  g.setColour(on?juce::Colour(i<2?0xffee3429:0xffbc3827):juce::Colour(0x3670271c));g.fillRect(369.5f+17+c*10,62.f+9+i*10,7.4f,3.f);
 }
}
void R7Editor::adjustEdit(int delta){
 if(p.value("power")<.5f)return;
 // Keep the host and saved preset scale intact. Position zero is reverb only.
 const auto d=r7::descriptors[edit];
 p.setValue(d.id,r7::stepParamValue(r7::Param(edit),p.value(d.id),edit==r7::Mix?-delta:delta));
}
void R7Editor::turn(int n){
 if(p.value("power")<.5f)return;
 overlayUntil=0;
 if(mode==Mode::edit){adjustEdit(n);
 }else if(mode==Mode::program){syncProgram();browsedProgram=r7::stepPreset(browsedProgram,n);p.rememberProgram(browsedProgram);}
 else if(mode==Mode::system){if(system==0)p.setValue("wet",juce::jlimit(0.f,100.f,p.value("wet")+n));if(system==1)p.setValue("input",juce::jlimit(-24.f,12.f,p.value("input")+n*.5f));if(system==2){R7Processor::setSharedMotion(n>0?1:0);p.setValue("motion",float(R7Processor::sharedMotion()));}if(system==3)displayPending=juce::jlimit(0,4,displayPending+n);if(system==6){R7Processor::setEditMode(R7Processor::editMode()+n);syncEditPanel();}if(system==4){
  const int chosen=juce::jlimit(0,1,theme+n);
  if(chosen!=theme){R7Processor::setSharedTheme(chosen);applyTheme(chosen);}
 }}
 repaint();
}
void R7Editor::select(int n){
 overlayUntil=0;
 if(mode==Mode::edit)edit=(edit+n+r7::Count)%r7::Count;else if(mode==Mode::system){system=(system+n+8)%8;displayPending=R7Processor::sharedDisplayLevel();}else if(mode==Mode::program){syncProgram();p.rememberProgram(browsedProgram);const int bank=r7::bankForProgram(r7::stepBank(browsedProgram,n));browsedProgram=p.bankSelection(bank);}else turn(n);repaint();
}
void R7Editor::action(const juce::String& id){
 if(id=="input"){p.setValue("input",0.f);showValue("input");repaint();return;}
 if(id=="mix"){p.setValue("wet",100.f);showValue("wet");repaint();return;}
 overlayUntil=0;
 if(id=="power"){p.setValue("power",p.value("power")>.5f?0.f:1.f);repaint();return;}
 if(p.value("power")<.5f)return;
 if(id=="prev")select(-1);else if(id=="next")select(1);
 else if(id=="display"){
  if(mode==Mode::system){if(!p.access->paid())activation->show();return;}
  if(mode==Mode::edit && R7Processor::editMode()==R7Processor::Classic){
   classicOpen=!classicOpen;
   syncEditPanel();return;
  }
  if(mode==Mode::store)showNameEditor();else showPresetBrowser();return;}
 else if(id=="prog"){if(mode==Mode::program)browsedProgram=p.getCurrentProgram();mode=Mode::program;syncProgram();}else if(id=="edit")mode=Mode::edit;else if(id=="system"){mode=Mode::system;if(p.access->trialUsable())system=7;displayPending=R7Processor::sharedDisplayLevel();}
 else if(id=="reg"){browsedProgram=p.getCurrentProgram();mode=Mode::recall;}else if(id=="store"){mode=Mode::store;saveName.clear();}
 else if(id=="enter"){
  if(mode==Mode::program){syncProgram();loadBrowsedProgram(browsedProgram);}
  else if(mode==Mode::recall)loadBrowsedProgram(browsedProgram);
  else if(mode==Mode::store){const int saved=p.storeCurrentUserPreset(saveName);if(saved<0){showValue("full");repaint();return;}browsedProgram=lastObservedProgram=saved;saveName.clear();mode=Mode::program;}
  else if(mode==Mode::system&&system==7){if(!p.access->paid())activation->show();return;}
  else if(mode==Mode::system&&system==5){p.retryBank();repaint();return;}
  else if(mode==Mode::system&&system==3){R7Processor::setSharedDisplayLevel(displayPending);p.setValue("displayLevel",float(displayPending));repaint();return;}
  mode=Mode::program;syncProgram();
 }
 else if(id.startsWith("favorite")){
  slot=juce::jlimit(0,3,id.getTrailingIntValue()-1);const int program=R7Processor::favoritePreset(slot);
  if(program>=r7::userBankFirst&&!p.getUserPreset(program-r7::userBankFirst).valid){showValue("empty");}
  else loadBrowsedProgram(program);mode=Mode::program;
 }

 syncEditPanel();
 for(auto& z:zones)if(z.zone->getComponentID()=="display"){
  const auto title=mode==Mode::system?"Activation":mode==Mode::edit && R7Processor::editMode()==R7Processor::Classic?"Edit parameters":"Preset browser";
  z.zone->setTooltip(title);z.zone->setTitle(title);
 }
 repaint();
}
void R7Editor::syncProgram(){
 const int running=p.getCurrentProgram();
 if(running!=lastObservedProgram){lastObservedProgram=running;browsedProgram=running;p.rememberProgram(running);}
}
void R7Editor::loadBrowsedProgram(int program){
 if(program<0||program>=R7Processor::programCount)return;
 if(program>=r7::userBankFirst&&!p.getUserPreset(program-r7::userBankFirst).valid){showValue("empty");repaint();return;}
 p.loadProgram(program);lastObservedProgram=browsedProgram=program;
 if(mode!=Mode::edit)mode=Mode::program;
 overlayUntil=0;syncEditPanel();repaint();
}
std::unique_ptr<juce::Component> R7Editor::createPresetBrowserContent(){
 syncProgram();
 return std::make_unique<PresetBrowser>(browsedProgram,p.getCurrentProgram(),
    [safe=juce::Component::SafePointer<R7Editor>(this)](int program){if(safe!=nullptr){safe->browsedProgram=program;safe->p.rememberProgram(program);safe->repaint();}},
    [safe=juce::Component::SafePointer<R7Editor>(this)](int program){if(safe!=nullptr){safe->loadBrowsedProgram(program);if(safe->presetCallout!=nullptr)safe->presetCallout->dismiss();}},
    [](int program,int slot){R7Processor::setFavoritePreset(slot,program);},
    [safe=juce::Component::SafePointer<R7Editor>(this)](int bank){return safe!=nullptr?safe->p.bankSelection(bank):r7::banks[size_t(bank)].first;},R7Processor::sharedDisplayLevel());
}
void R7Editor::showPresetBrowser(){
 syncProgram();
 if(presetCallout!=nullptr){presetCallout->dismiss();return;}
 const auto target=juce::Rectangle<float>(440.f,62.f,369.f,106.f).transformedBy(
    juce::AffineTransform::scale(getWidth()/1960.f,getWidth()/1960.f)).toNearestInt();
 auto screenTarget=localAreaToGlobal(target);
 auto content=createPresetBrowserContent();
 if(const auto* monitor=juce::Desktop::getInstance().getDisplays().getDisplayForRect(screenTarget)){
    const auto area=monitor->userArea;
    content->setSize(juce::jlimit(330,550,area.getWidth()-40),juce::jlimit(230,390,area.getHeight()-50));
 }
 auto& popup=juce::CallOutBox::launchAsynchronously(std::move(content),screenTarget,nullptr);
 popup.setDismissalMouseClicksAreAlwaysConsumed(true);
 presetCallout=&popup;
}
void R7Editor::showNameEditor(){
 if(nameCallout!=nullptr){nameCallout->dismiss();return;}
 const auto target=juce::Rectangle<float>(440.f,108.f,369.f,44.f).transformedBy(juce::AffineTransform::scale(getWidth()/1960.f,getWidth()/1960.f)).toNearestInt();
 auto screenTarget=localAreaToGlobal(target);
 auto content=std::make_unique<PresetNameEditor>([safe=juce::Component::SafePointer<R7Editor>(this)](juce::String name){if(safe!=nullptr){safe->saveName=name;safe->repaint();}});
 if(const auto* monitor=juce::Desktop::getInstance().getDisplays().getDisplayForRect(screenTarget))content->setSize(juce::jlimit(300,420,monitor->userArea.getWidth()-40),94);
 auto& popup=juce::CallOutBox::launchAsynchronously(std::move(content),screenTarget,nullptr);popup.setDismissalMouseClicksAreAlwaysConsumed(true);nameCallout=&popup;
}
void R7Editor::showValue(const char* parameter){overlayParameter=parameter;overlayUntil=juce::Time::getMillisecondCounterHiRes()+1800.;}
void R7Editor::timerCallback(){activation->poll();syncEditPanel();const int width=R7Processor::sharedWindowWidth();if(width!=getWidth())setSize(width,editorHeight(width));if(theme!=selectedTheme())applyTheme(selectedTheme());syncProgram();meterL=std::max(p.meterL.load(),meterL*.85f);meterR=std::max(p.meterR.load(),meterR*.85f);repaint(0,0,getWidth(),juce::roundToInt(getWidth()*225./1960.));}
