// Included in PluginEditor.cpp to share its panel typography and LCD glyphs.
class R7Editor::Activation final : public juce::Component, public juce::FileDragAndDropTarget {
    R7Editor& owner;
    r7license::LicenseState& license;
    juce::Image blurred;
    juce::TextEditor key;
    double finishAt=0,dimUntil=0;
    bool pressedID=false;
    void mouseUp(const juce::MouseEvent&) override {pressedID=false;repaint();}
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String error,last;
    int tab=0;
    bool consent=false,drag=false,wasAllowed=false;
    float zoom()const{return std::min(getWidth()/1020.f,getWidth()*225.f/1960.f/148.f);}
    juce::Rectangle<float> area()const{
        return getLocalBounds().toFloat().withSizeKeepingCentre(910*zoom(),136*zoom());
    }
    void closeIfAllowed(){
        if(!license.usable())return;
        setVisible(false);key.clear();blurred={};
        for(auto& z:owner.zones)z.zone->setEnabled(true);
        owner.syncEditPanel();owner.repaint();
    }
    void select(int n){
        if(n==2 && license.trialUsable()){closeIfAllowed();return;}
        tab=n;error.clear();key.setVisible(tab==0&&!license.paid());repaint();
    }
    void load(const juce::File& file){
        if(license.paid())return;
        select(1);
        if(!file.hasFileExtension("verblicense"))error="Choose a .verblicense file.";
        else license.importFile(file,error);
        poll();repaint();
    }
    void execute(){
        error.clear();
        if(license.paid())return;
        if(tab==0){
            if(!license.onlineBusy())license.startOnline(key.getText(),error);
        }else if(tab==1){
            if(chooser)return;
            chooser=std::make_unique<juce::FileChooser>("R7 Verb",juce::File(),"*.verblicense");
            auto safe=juce::Component::SafePointer<Activation>(this);
            chooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,
                [safe](const juce::FileChooser& f){
                    if(!safe)return;
                    auto file=f.getResult();safe->chooser.reset();
                    if(file.existsAsFile())safe->load(file);
                });
        }else if(!license.trialBusy()){
            license.startTrial(consent,error);
        }
        repaint();
    }
    juce::String status()const{
        if(license.paid())return "Activated";
        if(error.isNotEmpty())return error;
        if(license.trialExpired())return license.trialMessage();
        if(tab==1)return "Account / Devices / R7 Verb / Offline     Drop a .verblicense file here";
        if(tab==2)return license.trialMessage().isEmpty()?"7 days of full access. Internet verification required every 24 hours.":license.trialMessage();
        return license.onlineMessage().isEmpty()?"Enter your R7 Verb activation key":license.onlineMessage();
    }
public:
    explicit Activation(R7Editor& e):owner(e),license(*e.p.access){
        setComponentID("activation");
        addAndMakeVisible(key);
        key.setAlpha(0.f);key.setInputRestrictions(64,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789- ");
        key.setSelectAllWhenFocused(true);
        key.setJustification(juce::Justification::centredLeft);
        key.setColour(juce::TextEditor::backgroundColourId,juce::Colours::transparentBlack);
        key.setColour(juce::TextEditor::outlineColourId,juce::Colours::transparentBlack);
        key.setColour(juce::TextEditor::focusedOutlineColourId,juce::Colours::transparentBlack);
        key.setColour(juce::TextEditor::textColourId,displayInk(3));
        key.setColour(juce::TextEditor::highlightColourId,juce::Colour(0xff733024));
        key.onReturnKey=[this]{execute();};
        key.onTextChange=[this]{error.clear();repaint();};
        key.onFocusLost=[this]{repaint();};
        license.checkOnOpen();
    }
    void show(){
        if(isVisible())return;
        if(owner.presetCallout!=nullptr)owner.presetCallout->dismiss();
        owner.endNaming();
        auto src=owner.createComponentSnapshot(owner.getLocalBounds(),true,.32f);
        if(src.isValid()){
            blurred=src.createCopy();
            juce::ImageConvolutionKernel blur(11);blur.createGaussianBlur(4.f);
            blur.applyToImage(blurred,src,src.getBounds());
        }
        finishAt=0;consent=false;wasAllowed=license.usable();select(0);
        for(auto& z:owner.zones)z.zone->setEnabled(false);
        owner.editPanel->setEnabled(false);
        setVisible(true);toFront(false);repaint();
    }
    void poll(){
        if(!isVisible()){if(!license.usable())show();return;}
        if(license.trialExpired()&&tab==2)select(0);
        const double now=juce::Time::getMillisecondCounterHiRes();
        if(dimUntil>0&&now>=dimUntil){dimUntil=0;repaint();}
        if(license.paid()){
            if(!finishAt){finishAt=now+1000;key.setVisible(false);key.clear();repaint();}
            else if(now>=finishAt)closeIfAllowed();
            return;
        }
        if(tab==0&&key.hasKeyboardFocus(false))repaint();
        if(!wasAllowed&&license.trialUsable()){closeIfAllowed();return;}
        wasAllowed=license.usable();
        auto s=status();
        if(s!=last){last=s;repaint();}
    }
    void resized() override{
        auto a=area();const float z=zoom();
        key.setBounds(juce::Rectangle<float>(a.getX()+323*z,a.getY()+35*z,436*z,57*z).toNearestInt());
        key.setFont(panelFont(22*z));
    }
    bool isInterestedInFileDrag(const juce::StringArray& files) override {
        return !license.paid()&&files.size()==1&&files[0].endsWithIgnoreCase(".verblicense");
    }
    void fileDragEnter(const juce::StringArray&,int,int) override {drag=true;select(1);}
    void fileDragExit(const juce::StringArray&) override {drag=false;repaint();}
    void filesDropped(const juce::StringArray& files,int,int) override{
        drag=false;if(isInterestedInFileDrag(files))load(juce::File(files[0]));
    }
    void mouseDown(const juce::MouseEvent& e) override{
        auto a=area();
        if(!a.contains(e.position)){closeIfAllowed();return;}
        if(license.paid())return;
        const float x=(e.position.x-a.getX())/zoom(),y=(e.position.y-a.getY())/zoom();
        if(x<284 && y>24 && y<103){
            int n=juce::jlimit(0,2,int((x-8)/92));
            if(n!=2||!license.trialExpired())select(n);
        }else if(x>=778 && y>20 && y<104)execute();
        else if(tab==1 && x>304 && x<771 && y<101){
            juce::SystemClipboard::copyTextToClipboard(r7license::displayDeviceCode(license.deviceCode));
            pressedID=true;dimUntil=juce::Time::getMillisecondCounterHiRes()+150;error="Device code copied. Drop your .verblicense here.";repaint();
        }else if(tab==2 && x>305 && x<769 && y>25 && y<99){
            if(x<462){consent=!consent;error.clear();repaint();}
            else juce::URL(juce::String("https://rainlinemusic.com/")+(x<582?"trial?version=2026-10-18-trial-v1":x<686?"privacy":"eula")).launchInDefaultBrowser();
        }
    }
    void paint(juce::Graphics& g) override{
        if(blurred.isValid())g.drawImage(blurred,getLocalBounds().toFloat());
        g.fillAll(juce::Colour(0x70000000));
        auto a=area();bool light=owner.theme==1;
        g.addTransform(juce::AffineTransform::scale(zoom()).translated(a.getX(),a.getY()));
        g.setColour(juce::Colours::black.withAlpha(.46f));g.fillRoundedRectangle(-2,3,914,136,6);
        g.setGradientFill(juce::ColourGradient(juce::Colour(light?0xffd0cfcc:0xff363638),0,0,juce::Colour(light?0xffacaba8:0xff202022),0,136,false));
        g.fillRoundedRectangle(0,0,910,136,4);
        const juce::Colour ink(light?0xff29292a:0xffdeded9);
        auto label=[&](juce::String t,float x,float y,float width,float height=16.f){
            juce::Graphics::ScopedSaveState save(g);
            g.addTransform(juce::AffineTransform::shear(-.17f,0).translated(x,y));
            g.setFont(panelFont(height));g.setColour(ink);
            g.drawText(t,juce::Rectangle<float>(-width/2,-11,width,22),juce::Justification::centred);
        };
        auto button=[&](int x,juce::String t,bool selected){
            juce::Graphics::ScopedSaveState save(g);
            g.setColour(juce::Colours::black.withAlpha(.22f));g.fillEllipse(float(x-28),39.f,56.f,37.f);
            {juce::Graphics::ScopedSaveState crop(g);juce::Path p;p.addEllipse(float(x-25),36.f,50.f,32.f);
             g.reduceClipRegion(p);g.drawImage(owner.plate,juce::Rectangle<float>(float(x-867),-35,1960,225));}
            label(t,float(x),86,122);
            if(selected){g.setColour(displayInk(3));g.fillEllipse(float(x-3),21.f,6.f,6.f);}
        };
        g.setColour(juce::Colours::black.withAlpha(.5f));g.fillRect(289,15,2,106);
        g.setColour(juce::Colour(0xff101012));g.fillRoundedRectangle(308,26,463,75,4);
        g.setColour(drag?displayInk(3):juce::Colours::black.withAlpha(.5f));g.drawRoundedRectangle(308,26,463,75,4,2);
        {
            button(54,"Online",tab==0);button(146,"Offline",tab==1);
            if(!license.trialExpired())button(238,"Trial",tab==2);
            button(839,tab==0?"Activate":tab==1?"Import":license.trialStarted()?"Verify trial":"Start trial",false);
        }
        auto lcd=[&](juce::String t,float x,float y,float w,float h){
            dotText(g,t,{x,y,w,h},displayInk(3),h);
        };
        if(license.paid())lcd("Activated",335,50,410,24);
        else if(tab==0){
            auto t=key.getText().toUpperCase();
            if(t.isEmpty())lcd("VERB-XXXX-XXXX-XXXX-XXXX",324,53,435,20);
            else {
                const float advance=6.f*std::min(20.f/7.f,435.f/(6.f*t.length()-1));
                auto sel=key.getHighlightedRegion();
                if(key.hasKeyboardFocus(false)){
                    g.setColour(juce::Colour(0xff733024));
                    if(!sel.isEmpty())g.fillRect(324.f+advance*sel.getStart(),51.f,advance*sel.getLength(),24.f);
                    else if((juce::Time::getMillisecondCounter()/500)%2)g.fillRect(324.f+advance*key.getCaretPosition(),51.f,1.f,24.f);
                }
                lcd(t,324,53,435,20);
            }
        }else if(tab==1){
            lcd("Device ID   /   Copy",323,39,425,13);
            dotText(g,r7license::displayDeviceCode(license.deviceCode),{323,69,434,12},displayInk(3).withMultipliedBrightness(pressedID||dimUntil>0?.62f:1.f),12);
        }else{
            g.setColour(displayInk(3));g.drawRect(327,55,16,16,1);
            if(consent)g.fillRect(330,58,10,10);
            lcd("I accept",353,56,102,13);lcd("Trial terms",468,56,109,13);
            lcd("Privacy",595,56,82,13);lcd("EULA",696,56,59,13);
        }
        label(status(),537,118,708,15);
    }
};
