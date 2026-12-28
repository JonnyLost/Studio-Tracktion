// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SamplerInstrumentView.h"
#include "SamplerDesignGeometry.h"
#include <array>
#include <functional>
#include <span>

namespace studio::sampler
{
class SamplerInstrumentDesigner final : public juce::Component
{
    using String=juce::String;
    using Bounds=juce::Rectangle<int>;
    using Kind=DesignControlType;
    using Geo=designGeometry::Rect;
public:
    explicit SamplerInstrumentDesigner(Plugin& p)
        : plugin(p), design(p.instrument().design), revision(p.changeCount()), canvas(*this)
    {
        setSize(1240,690);
        look.setColour(juce::Label::textColourId,samplerColours::text);
        look.setColour(juce::TextButton::textColourOffId,samplerColours::text);
        look.setColour(juce::TextButton::textColourOnId,samplerColours::action);
        look.setColour(juce::TextButton::buttonColourId,samplerColours::control);
        look.setColour(juce::TextButton::buttonOnColourId,samplerColours::selected);
        look.setColour(juce::TextEditor::textColourId,samplerColours::text);
        look.setColour(juce::TextEditor::backgroundColourId,samplerColours::inset);
        look.setColour(juce::TextEditor::outlineColourId,samplerColours::outline);
        look.setColour(juce::ToggleButton::textColourId,samplerColours::text);
        setLookAndFeel(&look);

        for (auto* b:{&addButton,&addKnob,&addFader,&wallpaper,&clearWallpaper,&erase,&left,&top,&distribute,
                      &edit,&full,&dock,&transport,&apply,&close,&controlText,&titleText})
            addAndMakeVisible(*b);
        for (auto* b:{&snap,&guides,&pinFull,&pinDock,&pinTransport}) addAndMakeVisible(*b);
        for (auto* c : std::initializer_list<juce::Component*>{&canvas,&label,&binding,&x,&y,&w,&h,&status,&labelCaption,&bindingCaption,&positionCaption,&pinsCaption,&skinBox,&colourBox,&orientationBox,&swatch,&effectBinding})
            addAndMakeVisible(*c);
        for (auto* f:{&binding,&x,&y,&w,&h}) f->setInputRestrictions(4,"0123456789");
        effectBinding.setTitle("Effect parameter binding");
        effectBinding.setTextWhenNothingSelected("Choose binding");
        effectBinding.onChange=[this]{ storeEffectBinding(); };
        label.setInputRestrictions(64);
        label.setTitle("Control label"); binding.setTitle("MIDI binding number");
        skinBox.setTitle("Control style"); skinBox.setTextWhenNothingSelected("Style");
        colourBox.setTitle("Control colour"); colourBox.setTextWhenNothingSelected("Colour");
        orientationBox.setTitle("Fader orientation"); orientationBox.setTextWhenNothingSelected("Orientation");
        for(int i=0;i<designSkinCount;++i)skinBox.addItem(designSkinNames[static_cast<std::size_t>(i)],i+1);
        orientationBox.addItem("Horizontal",1); orientationBox.addItem("Vertical",2);
        skinBox.onChange=[this]{storeAppearance(skinBox);};
        colourBox.onChange=[this]{storeAppearance(colourBox);};
        orientationBox.onChange=[this]{storeAppearance(orientationBox);};
        x.setTitle("X position"); y.setTitle("Y position"); w.setTitle("Width"); h.setTitle("Height");
        for (auto* f:{&label,&binding,&x,&y,&w,&h})
        {
            f->onReturnKey=[this]{ storeFields(); };
            f->onFocusLost=[this]{ storeFields(); };
        }
        snap.setToggleState(true,juce::dontSendNotification);
        guides.setToggleState(true,juce::dontSendNotification);
        snap.onClick=[this]{canvas.repaint();};
        for (auto* box:{&pinFull,&pinDock,&pinTransport}) box->onClick=[this,box]{storePin(*box);};
        addButton.onClick=[this]{ add(Kind::Button); };
        addKnob.onClick=[this]{ add(Kind::Knob); };
        addFader.onClick=[this]{ add(Kind::Fader); };
        erase.onClick=[this]{ removeSelection(); };
        controlText.onClick=[this]{ editControlTypography(); };
        titleText.onClick=[this]{ editTitleTypography(); };
        left.onClick=[this]{ shape([](std::span<Geo> r){return designGeometry::alignLeft(r);}); };
        top.onClick=[this]{ shape([](std::span<Geo> r){return designGeometry::alignTop(r);}); };
        distribute.onClick=[this]{ shape([](std::span<Geo> r){return designGeometry::distributeHorizontally(r);}); };
        edit.onClick=[this]{setPreview(preview?std::optional<DesignSurface>{}:std::optional<DesignSurface>{editingSurface});};
        full.onClick=[this]{ selectSurface(DesignSurface::full); };
        dock.onClick=[this]{ selectSurface(DesignSurface::dock); };
        transport.onClick=[this]{ selectSurface(DesignSurface::transport); };
        wallpaper.onClick=[this]{ chooseWallpaper(); };
        clearWallpaper.onClick=[this]{
            design.setWallpaper(editingSurface,{}); canvas.decode(); canvas.repaint();
            if (preview) preview->refresh();
        };
        close.onClick=[this]{ if(auto* win=findParentComponentOfClass<juce::DialogWindow>()) win->exitModalState(0); };
        apply.onClick=[this]{
            storeFields();
            if (const auto r=plugin.editInstrumentDesign(design,revision); r.failed())
                tell(r.getErrorMessage());
            else
            {
                revision=plugin.changeCount();
                tell("Design applied. Save the instrument preset to keep it.");
                if (onApplied) onApplied();
            }
        };
        canvas.decode();
        refreshInspector();
        setPreview({});
        tell("Drag to move. Shift-click to select several. Arrows nudge by 1 px.");
    }
    ~SamplerInstrumentDesigner() override { setLookAndFeel(nullptr); }
    std::function<void()> onApplied;

    void paint(juce::Graphics& g) override
    {
        g.fillAll(samplerColours::canvas);
        g.setColour(samplerColours::panel);
        g.fillRoundedRectangle(toolArea.toFloat(),7);
        g.fillRoundedRectangle(inspector.toFloat(),7);
        g.setColour(samplerColours::text);
        g.setFont(juce::FontOptions(17.0f,juce::Font::bold));
        g.drawFittedText("Instrument Design",getLocalBounds().removeFromTop(50).reduced(15,0),
            juce::Justification::centredLeft,1);
    }
    void resized() override
    {
        auto b=getLocalBounds().reduced(12);
        auto head=b.removeFromTop(35);
        for (auto* c:{&transport,&dock,&full,&edit}) c->setBounds(head.removeFromRight(112).reduced(2,0));
        b.removeFromTop(9);
        auto foot=b.removeFromBottom(34);
        close.setBounds(foot.removeFromRight(85).reduced(2,1));
        apply.setBounds(foot.removeFromRight(145).reduced(2,1));
        status.setBounds(foot);
        b.removeFromBottom(7);
        toolArea=b.removeFromLeft(148); b.removeFromLeft(8);
        inspector=b.removeFromRight(230); b.removeFromRight(8);
        auto tools=toolArea.reduced(7);
        for (auto* c:{&addButton,&addKnob,&addFader,&wallpaper,&clearWallpaper,&erase,&controlText,&titleText})
            c->setBounds(tools.removeFromTop(38).reduced(1,3));
        auto prop=inspector.reduced(10);
        labelCaption.setBounds(prop.removeFromTop(25));
        label.setBounds(prop.removeFromTop(29));
        bindingCaption.setBounds(prop.removeFromTop(30));
        binding.setBounds(prop.removeFromTop(29));
        effectBinding.setBounds(prop.removeFromTop(29).reduced(0,2));
        positionCaption.setBounds(prop.removeFromTop(31));
        auto coordinates=prop.removeFromTop(30);
        const int cell=coordinates.getWidth()/4;
        for (auto* c:{&x,&y,&w,&h}) c->setBounds(coordinates.removeFromLeft(cell).reduced(1,0));
        prop.removeFromTop(6);
        skinBox.setBounds(prop.removeFromTop(29).reduced(0,2));
        auto colourRow=prop.removeFromTop(29).reduced(0,2);
        swatch.setBounds(colourRow.removeFromRight(24).reduced(3,4));
        colourBox.setBounds(colourRow);
        orientationBox.setBounds(prop.removeFromTop(29).reduced(0,2));
        prop.removeFromTop(4);
        for (auto* c:{&left,&top,&distribute}) c->setBounds(prop.removeFromTop(30).reduced(0,2));
        pinsCaption.setBounds(prop.removeFromTop(32));
        for (auto* c:{&pinFull,&pinDock,&pinTransport}) c->setBounds(prop.removeFromTop(29));
        auto row=b.removeFromTop(32);
        snap.setBounds(row.removeFromLeft(137));
        guides.setBounds(row.removeFromLeft(134));
        canvas.setBounds(b);
        if (preview)
        {
            preview->setBounds(b.reduced(20));
        }
    }
private:
    class Canvas final : public juce::Component
    {
    public:
        explicit Canvas(SamplerInstrumentDesigner& d) : owner(d) {
            setWantsKeyboardFocus(true); setTitle("Instrument layout canvas");
        }
        void decode()
        {
            const auto& bytes=owner.design.wallpaperFor(owner.editingSurface);
            image=bytes.getSize() ? juce::ImageFileFormat::loadFrom(bytes.getData(),bytes.getSize()) : juce::Image{};
        }
        Bounds area() const
        {
            const auto b=getLocalBounds().reduced(20);
            const auto h=juce::jmin(b.getHeight(),juce::roundToInt(b.getWidth()*owner.canvasH()/float(owner.canvasW())));
            const auto w=juce::jmin(b.getWidth(),juce::roundToInt(h*owner.canvasW()/float(owner.canvasH())));
            return b.withSizeKeepingCentre(w,h);
        }
        juce::Point<int> toGrid(juce::Point<int> point) const
        {
            const auto b=area();
            return {juce::roundToInt((point.x-b.getX())*owner.canvasW()/float(juce::jmax(1,b.getWidth()))),
                    juce::roundToInt((point.y-b.getY())*owner.canvasH()/float(juce::jmax(1,b.getHeight())))};
        }
        void paint(juce::Graphics& g) override
        {
            const auto b=area();
            if (b.isEmpty()) return;
            g.setColour(samplerColours::panel); g.fillRect(b);
            if(image.isValid())
            {
                juce::Graphics::ScopedSaveState clipped(g);
                g.reduceClipRegion(b);
                g.drawImage(image,b.toFloat(),juce::RectanglePlacement::fillDestination);
                g.setColour(samplerColours::rail.withAlpha(.35f));g.fillRect(b);
            }
            if(owner.design.titleFor(owner.editingSurface)!=DesignTitle{})
                SamplerInstrumentView::drawTitle(g,owner.design,owner.plugin.instrument().name,b,owner.editingSurface);
            const auto fx=[b,this](int x){return b.getX()+juce::roundToInt(x*b.getWidth()/float(owner.canvasW()));};
            const auto fy=[b,this](int y){return b.getY()+juce::roundToInt(y*b.getHeight()/float(owner.canvasH()));};
            for(int i=0;i<owner.canvasW();i+=16)
            {
                if(owner.snap.getToggleState())
                { g.setColour(samplerColours::text.withAlpha(.12f));g.drawVerticalLine(fx(i),float(b.getY()),float(b.getBottom())); }
                if(i%96==0)
                {g.setColour(samplerColours::secondary);g.setFont(juce::FontOptions(10.0f));g.drawText(String(i),fx(i),b.getY()-16,26,15,juce::Justification::centredLeft);}
            }
            if(owner.snap.getToggleState()) for(int i=0;i<owner.canvasH();i+=16)
            {g.setColour(samplerColours::text.withAlpha(.12f));g.drawHorizontalLine(fy(i),float(b.getX()),float(b.getRight()));}
            for(std::size_t i=0;i<owner.design.controls.size();++i)
            {
                const auto& c=owner.design.controls[i];
                if(!shownOn(c,owner.editingSurface)) continue;
                const auto r=SamplerInstrumentView::project(owner.boundsFor(i),b,owner.editingSurface);
                const bool picked=owner.picked(i);
                const bool skinned=c.skin!=DesignSkin::Standard;
                if(skinned && c.type==Kind::Button)
                    g.setColour(juce::Colour(designSwatch(c.skin,c.colour).colour).interpolatedWith(samplerColours::control,.66f));
                else
                    g.setColour(picked?samplerColours::selected:samplerColours::control);
                g.fillRoundedRectangle(r.toFloat(),4);
                g.setColour(picked?samplerColours::action:samplerColours::outline);
                g.drawRoundedRectangle(r.toFloat(),4,picked?2.0f:1.0f);
                g.setColour(c.typography.labelColour?juce::Colour(*c.typography.labelColour):samplerColours::text);
                g.setFont(juce::FontOptions(13.0f));
                auto previewArea=r.reduced(4);
                if(c.type!=Kind::Button && (skinned || c.vertical) && r.getHeight()>24)
                {
                    if(c.typography.showLabel)
                        g.drawFittedText(c.label,previewArea.removeFromTop(16),juce::Justification::centred,1);
                    SamplerControlLook(c).paintPreview(g,previewArea.toFloat(),c.type,c.vertical);
                    continue;
                }
                if(c.typography.showLabel)
                    g.drawFittedText(c.label,r.reduced(5),juce::Justification::centred,1);
                if (c.type!=Kind::Button && r.getHeight()>27)
                {
                    g.setColour(samplerColours::action.withAlpha(.7f));
                    if(c.type==Kind::Knob) g.drawEllipse(float(r.getCentreX()-5),float(r.getBottom()-12),10,10,1);
                    else g.drawHorizontalLine(r.getBottom()-7,float(r.getX()+9),float(r.getRight()-9));
                }
            }
            g.setColour(samplerColours::keyswitch);
            if (guideX) g.drawVerticalLine(fx(*guideX),float(b.getY()),float(b.getBottom()));
            if (guideY) g.drawHorizontalLine(fy(*guideY),float(b.getX()),float(b.getRight()));
        }
        void mouseDown(const juce::MouseEvent& e) override
        {
            grabKeyboardFocus();
            origin=toGrid(e.getPosition());
            const auto& controls=owner.design.controls;
            bool hit=false;
            for (std::size_t i=controls.size();i>0;--i)
                if (shownOn(controls[i-1],owner.editingSurface) && owner.boundsFor(i-1).contains(origin))
                {
                    hit=true;
                    if (e.mods.isShiftDown()) owner.toggle(i-1);
                    else if (!owner.picked(i-1)) owner.selection={i-1};
                    break;
                }
            if (!hit && !e.mods.isShiftDown()) owner.selection.clear();
            initial=owner.selectedGeometry();
            siblings.clear();
            for (std::size_t i=0;i<controls.size();++i)
                if (!owner.picked(i) && shownOn(controls[i],owner.editingSurface))
                    siblings.push_back(asGeo(owner.boundsFor(i)));
            owner.refreshInspector();
            repaint();
        }
        void mouseDrag(const juce::MouseEvent& e) override
        {
            if (initial.empty() || initial.size()!=owner.selection.size()) return;
            const auto delta=toGrid(e.getPosition())-origin;
            const auto m=designGeometry::move(initial,siblings,delta.x,delta.y,
                owner.canvasW(),owner.canvasH(),
                owner.snap.getToggleState()?8:0,owner.guides.getToggleState()?5:-1);
            auto next=initial;
            for (auto& r:next){r.x+=m.dx;r.y+=m.dy;}
            owner.setGeometry(next);
            guideX=m.guideX;guideY=m.guideY;
            repaint();
        }
        void mouseUp(const juce::MouseEvent&) override
        { guideX.reset();guideY.reset();initial.clear();owner.refreshInspector();repaint(); }
        bool keyPressed(const juce::KeyPress& k) override
        {
            int dx=0,dy=0;
            const auto n=k.getModifiers().isShiftDown()?8:1;
            if(k.getKeyCode()==juce::KeyPress::leftKey)dx=-n;
            else if(k.getKeyCode()==juce::KeyPress::rightKey)dx=n;
            else if(k.getKeyCode()==juce::KeyPress::upKey)dy=-n;
            else if(k.getKeyCode()==juce::KeyPress::downKey)dy=n;
            else if(k.getKeyCode()==juce::KeyPress::deleteKey || k.getKeyCode()==juce::KeyPress::backspaceKey) {owner.removeSelection();return true;}
            else return false;
            auto rr=owner.selectedGeometry();
            const auto m=designGeometry::move(rr,{},dx,dy,owner.canvasW(),owner.canvasH(),0,-1);
            for(auto& r:rr){r.x+=m.dx;r.y+=m.dy;}
            owner.setGeometry(rr);owner.refreshInspector();repaint();
            return true;
        }
        juce::Image image;
    private:
        SamplerInstrumentDesigner& owner;
        juce::Point<int> origin;
        std::vector<Geo> initial,siblings;
        std::optional<int> guideX,guideY;
    };
    int canvasW() const noexcept {return InstrumentDesign::width(editingSurface);}
    int canvasH() const noexcept {return InstrumentDesign::height(editingSurface);}
    Bounds boundsFor(std::size_t i) const {return surfaceControlBounds(design,i,editingSurface);}
    void putBounds(std::size_t i,Bounds b) {setSurfaceControlBounds(design.controls[i],editingSurface,b);}
    void materialize(DesignSurface surface)
    {
        if(surface==DesignSurface::full) return;
        for(std::size_t i=0;i<design.controls.size();++i)
            if(shownOn(design.controls[i],surface))
                setSurfaceControlBounds(design.controls[i],surface,surfaceControlBounds(design,i,surface));
    }
    void selectSurface(DesignSurface next)
    {
        if(next!=editingSurface)
        {
            storeFields();
            editingSurface=next;
            std::erase_if(selection,[&](auto i){return !shownOn(design.controls[i],next);});
            canvas.decode();
            refreshInspector();
        }
        setPreview({});
        tell("Editing "+String(canvasW())+" × "+String(canvasH())+" surface. Pin controls from other views.");
    }
    Bounds availableBounds(Kind type,DesignSurface surface,std::size_t excluding=std::numeric_limits<std::size_t>::max()) const
    {
        const int cw=InstrumentDesign::width(surface),ch=InstrumentDesign::height(surface);
        const int ww=surface==DesignSurface::full?(type==Kind::Button?160:192)
            :surface==DesignSurface::dock?(type==Kind::Knob?108:224):(type==Kind::Knob?80:144);
        const int hh=surface==DesignSurface::full?(type==Kind::Button?48:96)
            :surface==DesignSurface::dock?(type==Kind::Button?40:96):56;
        const int sy=surface==DesignSurface::full?72:surface==DesignSurface::dock?64:8;
        const int sx=surface==DesignSurface::full?48:8;
        for(int yy=sy;yy+hh<=ch;yy+=8)
            for(int xx=sx;xx+ww<=cw;xx+=8)
            {
                const Bounds candidate{xx,yy,ww,hh};
                bool blocked=false;
                for(std::size_t i=0;i<design.controls.size() && !blocked;++i)
                    if(i!=excluding && shownOn(design.controls[i],surface))
                        blocked=surfaceControlBounds(design,i,surface).expanded(3).intersects(candidate);
                if(!blocked) return candidate;
            }
        return {};
    }
    static Geo asGeo(Bounds r){return {r.getX(),r.getY(),r.getWidth(),r.getHeight()};}
    void setGeometry(std::span<const Geo> next)
    {
        if(next.size()!=selection.size()) return;
        materialize(editingSurface);
        for(std::size_t i=0;i<next.size();++i)
            putBounds(selection[i],{next[i].x,next[i].y,next[i].w,next[i].h});
    }
    std::vector<Geo> selectedGeometry() const
    {
        std::vector<Geo> rr;
        for(const auto i:selection) rr.push_back(asGeo(boundsFor(i)));
        return rr;
    }
    bool picked(std::size_t i) const
    {return std::find(selection.begin(),selection.end(),i)!=selection.end();}
    void toggle(std::size_t i)
    { if(picked(i)) std::erase(selection,i); else selection.push_back(i); }
    void shape(const std::function<bool(std::span<Geo>)>& operation)
    {
        auto rr=selectedGeometry();
        if(operation(rr)) {setGeometry(rr); refreshInspector();canvas.repaint();}
        else tell("Select enough controls with Shift-click to align or distribute them.");
    }
    void tell(String message){status.setText(std::move(message),juce::dontSendNotification);}
    void add(Kind type)
    {
        InstrumentDesignControl next;
        next.showFull=editingSurface==DesignSurface::full;
        next.showDock=editingSurface==DesignSurface::dock;
        next.showTransport=editingSurface==DesignSurface::transport;
        next.id=juce::Uuid().toString();
        next.type=type;
        next.label=type==Kind::Button?"Articulation":type==Kind::Knob?"Knob":"Fader";
        if(type==Kind::Button)
        {
            next.binding=DesignBinding::Keyswitch;
            next.number=24;
            for(const auto& route:plugin.articulations())
                if(route.message==studio::ArticulationMessage::keyswitch)
                {next.number=route.number;next.label=route.name;break;}
        }
        materialize(editingSurface);
        const auto available=availableBounds(type,editingSurface);
        if(available.isEmpty())
        {tell("No room for a new control. Move or resize a control first.");return;}
        setSurfaceControlBounds(next,editingSurface,available);
        design.controls.push_back(next);
        if (const auto r=validateInstrumentDesign(design); r.failed())
        {design.controls.pop_back();tell(r.getErrorMessage());return;}
        selection={design.controls.size()-1};
        setPreview({});
        canvas.grabKeyboardFocus();
        refreshInspector();canvas.repaint();
    }
    void removeSelection()
    {
        if(selection.empty()) return;
        auto sorted=selection;
        std::sort(sorted.rbegin(),sorted.rend());
        for(auto i:sorted) design.controls.erase(design.controls.begin()+static_cast<std::ptrdiff_t>(i));
        selection.clear();refreshInspector();canvas.repaint();
    }
    void storeFields()
    {
        if (writing || selection.size()!=1) return;
        auto& c=design.controls[selection.front()];
        const auto val=[](juce::TextEditor& f,int previous){return f.getText().isEmpty()?previous:f.getText().getIntValue();};
        const auto current=boundsFor(selection.front());
        const int width=juce::jlimit(16,canvasW(),val(w,current.getWidth()));
        const int height=juce::jlimit(16,canvasH(),val(h,current.getHeight()));
        const Bounds changed{juce::jlimit(0,canvasW()-width,val(x,current.getX())),
                  juce::jlimit(0,canvasH()-height,val(y,current.getY())),width,height};
        if(changed!=current) {materialize(editingSurface);putBounds(selection.front(),changed);}
        c.number=juce::jlimit(0,127,val(binding,c.number));
        if(label.getText().trim().isNotEmpty()) c.label=label.getText().trim();
        canvas.repaint();
        if(preview) preview->refresh();
    }
    void storePin(const juce::ToggleButton& button)
    {
        if(writing || selection.empty())return;
        const auto target=&button==&pinFull?DesignSurface::full:&button==&pinDock?DesignSurface::dock:DesignSurface::transport;
        materialize(target);
        for(auto i:selection)
        {
            auto& c=design.controls[i];
            const bool enabled=button.getToggleState();
            if(enabled && !shownOn(c,target))
            {
                const bool prior=target==DesignSurface::full?c.bounds!=Bounds{0,0,160,48}:(target==DesignSurface::dock?c.dockBounds.has_value():c.transportBounds.has_value());
                if(!prior)
                {
                    auto b=availableBounds(c.type,target,i);
                    if(b.isEmpty()) {tell("No free room on that surface. Move existing controls first.");continue;}
                    setSurfaceControlBounds(c,target,b);
                }
            }
            if(target==DesignSurface::full)c.showFull=enabled;
            else if(target==DesignSurface::dock)c.showDock=enabled;
            else c.showTransport=enabled;
        }
        std::erase_if(selection,[&](auto i){return !shownOn(design.controls[i],editingSurface);});
        refreshInspector();canvas.repaint();
        if(preview) preview->refresh();
    }
    void storeAppearance(const juce::ComboBox& changed)
    {
        if(writing || selection.size()!=1 || changed.getSelectedId()<1)return;
        const auto i=selection.front();
        auto& c=design.controls[i];
        if(&changed==&skinBox)
        {
            c.skin=static_cast<DesignSkin>(skinBox.getSelectedId()-1);
            c.colour=0;
        }
        else if(&changed==&colourBox)c.colour=colourBox.getSelectedId()-1;
        else if(c.type==Kind::Fader)
        {
            const bool old=c.vertical;
            c.vertical=orientationBox.getSelectedId()==2;
            if(c.vertical!=old)
            {
                // Fit the rotated control when the area is free; don't move its neighbours.
                const auto current=boundsFor(i);
                const int ww=current.getHeight(), hh=current.getWidth();
                const Bounds turned{juce::jlimit(0,juce::jmax(0,canvasW()-ww),current.getX()),
                    juce::jlimit(0,juce::jmax(0,canvasH()-hh),current.getY()),ww,hh};
                bool free=ww<=canvasW() && hh<=canvasH();
                for(std::size_t j=0;j<design.controls.size() && free;++j)
                    if(j!=i && shownOn(design.controls[j],editingSurface) && turned.intersects(boundsFor(j)))free=false;
                if(free){materialize(editingSurface);putBounds(i,turned);}
            }
        }
        refreshInspector();
        canvas.repaint();
        if(preview)preview->refresh();
    }
    void storeEffectBinding()
    {
        if (writing || selection.size()!=1) return;
        const int id=effectBinding.getSelectedId();
        if (id<=0 || static_cast<std::size_t>(id)>effectTargets.size()) return;
        storeFields();
        auto& c=design.controls[selection.front()];
        c.effect=effectTargets[static_cast<std::size_t>(id-1)];
        c.binding=c.effect.instance.isEmpty() ? (c.type==Kind::Button?DesignBinding::Keyswitch:DesignBinding::MidiCC)
                                             : DesignBinding::Effect;
        refreshInspector();
        if (preview) preview->refresh();
    }
    void populateEffectBindings(const InstrumentDesignControl* c)
    {
        const auto n=juce::dontSendNotification;
        effectBinding.clear(n);
        effectTargets.clear();
        effectBinding.setEnabled(c!=nullptr);
        if (!c) return;
        const bool button=c->type==Kind::Button;
        effectTargets.push_back({});
        effectBinding.addItem(button?"MIDI keyswitch":"MIDI CC",1);
        const auto& rack=plugin.instrument().fxRack;
        int selected=c->binding==DesignBinding::Effect?0:1;
        for (std::size_t lane=0; lane<rack.size(); ++lane)
        {
            juce::PopupMenu laneMenu;
            for (std::size_t i=0; i<rack[lane].size(); ++i)
            {
                const auto& slot=rack[lane][i];
                const auto name=String(static_cast<int>(i+1))+". "+fxSlotName(slot.kind);
                juce::PopupMenu parameters;
                const String instance(fxIdentity(slot,lane,i));
                auto add=[&](String key,String title){
                    effectTargets.push_back({instance,std::move(key)});
                    const int id=static_cast<int>(effectTargets.size());
                    parameters.addItem(id,title);
                    if (c->effect==effectTargets.back()) selected=id;
                };
                if (button) add("enabled","Effect On/Off");
                else for (const auto& p:fxSlotParameters(slot.kind))
                    if (String(p.id)!="bypass") add(p.id,p.label);
                if (parameters.getNumItems()!=0) laneMenu.addSubMenu(name,parameters);
            }
            if (laneMenu.getNumItems()!=0) effectBinding.getRootMenu()->addSubMenu(fxLaneNames[lane],laneMenu);
        }
        if (selected) effectBinding.setSelectedId(selected,n);
        else
        {
            effectTargets.push_back(c->effect);
            const int missing=static_cast<int>(effectTargets.size());
            effectBinding.addItem("Effect unavailable",missing);
            effectBinding.setSelectedId(missing,n);
        }
    }
    void refreshInspector()
    {
        juce::ScopedValueSetter<bool> write(writing,true);
        const bool one=selection.size()==1;
        for (auto* t:{&label,&binding,&x,&y,&w,&h}) t->setEnabled(one);
        for (auto* t:{&pinFull,&pinDock,&pinTransport})t->setEnabled(!selection.empty());
        erase.setEnabled(!selection.empty());
        controlText.setEnabled(one);
        left.setEnabled(selection.size()>=2);
        top.setEnabled(selection.size()>=2);
        distribute.setEnabled(selection.size()>=3);
        const auto n=juce::dontSendNotification;
        populateEffectBindings(one?&design.controls[selection.front()]:nullptr);
        skinBox.setEnabled(one);
        colourBox.clear(n);
        colourBox.setEnabled(one);
        orientationBox.setEnabled(one && design.controls[selection.front()].type==Kind::Fader);
        swatch.setVisible(one);
        if(!one)
        {
            skinBox.setSelectedId(0,n);
            orientationBox.setSelectedId(0,n);
        }
        if (selection.empty())
        {
            for(auto* t:{&label,&binding,&x,&y,&w,&h})t->setText("",false);
            for(auto* t:{&pinFull,&pinDock,&pinTransport})t->setToggleState(false,n);
            binding.setVisible(true);
            bindingCaption.setText("MIDI binding",n);
            return;
        }
        const auto& c=design.controls[selection.back()];
        if(one)
        {
            skinBox.setSelectedId(static_cast<int>(c.skin)+1,n);
            for(int i=0;i<designColourCount(c.skin);++i)
            {
                const auto entry=designSwatch(c.skin,i);
                auto icon=std::make_unique<juce::DrawablePath>();
                juce::Path chip;
                chip.addRoundedRectangle(0,0,14,14,3);
                icon->setPath(chip);
                icon->setFill(juce::Colour(entry.colour));
                icon->setStrokeFill(samplerColours::outline);
                icon->setStrokeThickness(1.f);
                juce::PopupMenu::Item row(entry.name);
                row.setID(i+1);
                row.setImage(std::move(icon));
                colourBox.getRootMenu()->addItem(std::move(row));
            }
            colourBox.setSelectedId(c.colour+1,n);
            colourBox.setEnabled(c.skin!=DesignSkin::Standard);
            orientationBox.setSelectedId(c.type==Kind::Fader?(c.vertical?2:1):0,n);
            swatch.setColour(juce::Label::backgroundColourId,juce::Colour(designSwatch(c.skin,c.colour).colour));
            swatch.setColour(juce::Label::outlineColourId,samplerColours::outline);
        }
        label.setText(one?c.label:String{},false);
        const bool effect=one && c.binding==DesignBinding::Effect;
        binding.setVisible(!effect);
        bindingCaption.setText(effect?"Effect binding":one?(c.type==Kind::Button?"Keyswitch MIDI note (0-127)":"MIDI CC number (0-127)"):"Multiple controls",n);
        binding.setText(one?String(c.number):String{},false);
        const auto b=boundsFor(selection.back());
        x.setText(one?String(b.getX()):String{},false);
        y.setText(one?String(b.getY()):String{},false);
        w.setText(one?String(b.getWidth()):String{},false);
        h.setText(one?String(b.getHeight()):String{},false);
        pinFull.setToggleState(c.showFull,n);
        pinDock.setToggleState(c.showDock,n);
        pinTransport.setToggleState(c.showTransport,n);
    }
    void setPreview(std::optional<DesignSurface> next)
    {
        previewSurface=next;
        preview.reset();
        edit.setToggleState(next.has_value(),juce::dontSendNotification);
        edit.setButtonText(next?"Back to edit":"Preview");
        full.setToggleState(editingSurface==DesignSurface::full,juce::dontSendNotification);
        dock.setToggleState(editingSurface==DesignSurface::dock,juce::dontSendNotification);
        transport.setToggleState(editingSurface==DesignSurface::transport,juce::dontSendNotification);
        canvas.setVisible(!next);
        canvas.repaint();
        if(next)
        {
            preview=std::make_unique<SamplerInstrumentView>(plugin,*next,&design);
            addAndMakeVisible(*preview);
        }
        resized();
    }
    void editControlTypography()
    {
        if(selection.size()!=1) return;
        storeFields();
        const auto c=design.controls[selection.front()];
        auto* dialog=new juce::AlertWindow("Control text", "Use hexadecimal RGB colours (for example 482D70 or FFFFFF). Leave a colour blank for the original skin/theme colour.",
            juce::MessageBoxIconType::NoIcon,this);
        const juce::StringArray choices{"Show","Hide"};
        dialog->addComboBox("labelVisible",choices,"Label / button title");
        dialog->getComboBoxComponent("labelVisible")->setSelectedItemIndex(c.typography.showLabel?0:1,juce::dontSendNotification);
        dialog->addTextEditor("labelInk",designTextColourString(c.typography.labelColour),"Label colour (RGB)");
        const bool hasValue=c.type!=Kind::Button;
        if(hasValue)
        {
            dialog->addComboBox("valueVisible",choices,"Numeric value");
            dialog->getComboBoxComponent("valueVisible")->setSelectedItemIndex(c.typography.showValue?0:1,juce::dontSendNotification);
            dialog->addTextEditor("valueInk",designTextColourString(c.typography.valueColour),"Number colour (RGB)");
        }
        dialog->addButton("Apply",1,juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton("Cancel",0,juce::KeyPress(juce::KeyPress::escapeKey));
        const auto safe=juce::Component::SafePointer<SamplerInstrumentDesigner>(this);
        dialog->enterModalState(true,juce::ModalCallbackFunction::create([safe,dialog,id=c.id,hasValue](int answer)
        {
            if(answer!=1 || !safe) return;
            const auto it=std::find_if(safe->design.controls.begin(),safe->design.controls.end(),[&](const auto& x){return x.id==id;});
            if(it==safe->design.controls.end()) return;
            auto typography=it->typography;
            typography.showLabel=dialog->getComboBoxComponent("labelVisible")->getSelectedItemIndex()==0;
            if(!parseDesignTextColour(dialog->getTextEditorContents("labelInk"),typography.labelColour))
            {safe->tell("Enter a six-character RGB label colour, or leave it blank.");return;}
            if(hasValue)
            {
                typography.showValue=dialog->getComboBoxComponent("valueVisible")->getSelectedItemIndex()==0;
                if(!parseDesignTextColour(dialog->getTextEditorContents("valueInk"),typography.valueColour))
                {safe->tell("Enter a six-character RGB number colour, or leave it blank.");return;}
            }
            it->typography=typography;
            safe->canvas.repaint();
            if(safe->preview)safe->preview->refresh();
            safe->tell("Control text updated. Apply design and save the preset.");
        }),true);
    }
    void editTitleTypography()
    {
        auto t=design.titleFor(editingSurface);
        if(t==DesignTitle{} && editingSurface==DesignSurface::transport) t.bounds={8,16,260,480};
        if(t==DesignTitle{} && editingSurface==DesignSurface::dock) t.bounds={8,4,944,58};
        auto* dialog=new juce::AlertWindow("Instrument title",
            "Choose an installed font (e.g. Snell Roundhand on Mac). Blank title follows the preset name. Title position uses relative X, Y, width, height in a 960 × 540 grid for this selected view.",
            juce::MessageBoxIconType::NoIcon,this);
        dialog->addTextEditor("title",t.text,"Title text");
        dialog->getTextEditor("title")->setInputRestrictions(120);
        auto fonts=juce::Font::findAllTypefaceNames();
        fonts.sort(true); fonts.insert(0,"Default (system)");
        if(t.font.isNotEmpty()&&!fonts.contains(t.font)) fonts.add(t.font);
        dialog->addComboBox("font",fonts,"Font");
        dialog->getComboBoxComponent("font")->setSelectedItemIndex(t.font.isEmpty()?0:fonts.indexOf(t.font),juce::dontSendNotification);
        dialog->addTextEditor("size",String(t.size),"Text size (8–96)");
        dialog->addTextEditor("colour",designTextColourString(t.colour),"Colour (RGB; blank = default)");
        dialog->addComboBox("visible",juce::StringArray{"Show","Hide"},"Title visibility");
        dialog->getComboBoxComponent("visible")->setSelectedItemIndex(t.visible?0:1,juce::dontSendNotification);
        dialog->addComboBox("align",juce::StringArray{"Left","Centre","Right"},"Alignment");
        dialog->getComboBoxComponent("align")->setSelectedItemIndex(t.alignment,juce::dontSendNotification);
        const auto r=t.bounds;
        dialog->addTextEditor("position",String(r.getX())+", "+String(r.getY())+", "+String(r.getWidth())+", "+String(r.getHeight()),"X, Y, Width, Height (960 × 540 relative)");
        dialog->addButton("Apply",1,juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton("Reset",2);
        dialog->addButton("Cancel",0,juce::KeyPress(juce::KeyPress::escapeKey));
        const auto safe=juce::Component::SafePointer<SamplerInstrumentDesigner>(this);
        const auto target=editingSurface;
        dialog->enterModalState(true,juce::ModalCallbackFunction::create([safe,dialog,fonts,target](int answer)
        {
            if(!safe || answer==0)return;
            DesignTitle next;
            if(answer==1)
            {
                next.text=dialog->getTextEditorContents("title");
                const int font=dialog->getComboBoxComponent("font")->getSelectedItemIndex();
                if(font>0 && font<fonts.size())next.font=fonts[font];
                const auto size=dialog->getTextEditorContents("size").trim();
                const auto position=juce::StringArray::fromTokens(dialog->getTextEditorContents("position"),",","");
                const auto numeric=[](const String& v){return v.trim().length()>0 && v.trim().length()<=4 && v.trim().containsOnly("0123456789");};
                bool okay=position.size()==4 && numeric(size);
                for(const auto& value:position) okay=okay && numeric(value);
                if(!okay||!parseDesignTextColour(dialog->getTextEditorContents("colour"),next.colour))
                {safe->tell("Use whole numbers for size/position, and six-digit RGB colour or blank.");return;}
                next.size=size.getIntValue();
                next.bounds={position[0].getIntValue(),position[1].getIntValue(),position[2].getIntValue(),position[3].getIntValue()};
                next.visible=dialog->getComboBoxComponent("visible")->getSelectedItemIndex()==0;
                next.alignment=dialog->getComboBoxComponent("align")->getSelectedItemIndex();
            }
            auto& dest=safe->design.titleFor(target);
            auto saved=dest;
            dest=next;
            if(auto result=validateInstrumentDesign(safe->design);result.failed())
            {dest=saved;safe->tell(result.getErrorMessage());return;}
            safe->canvas.repaint();
            if(safe->preview)safe->preview->refresh();
            safe->tell("Title updated. Apply design and save the preset.");
        }),true);
    }
    void chooseWallpaper()
    {
        if(chooser) return;
        chooser=std::make_unique<juce::FileChooser>("Choose a PNG wallpaper",juce::File(),"*.png");
        auto safe=juce::Component::SafePointer<SamplerInstrumentDesigner>(this);
        const auto target=editingSurface;
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe,target](const juce::FileChooser& fc){
                const auto file=fc.getResult();
                if(!safe) return;
                juce::MessageManager::callAsync([safe,file,target]{
                    if (!safe) return;
                    safe->chooser.reset();
                    if (!file.existsAsFile()) return;
                    if(file.getSize()>InstrumentDesign::maxWallpaperBytes)
                    {safe->tell("Use a PNG under 2 MB, at most 2048 x 2048.");return;}
                    juce::MemoryBlock bytes;
                    if(!file.loadFileAsData(bytes))
                    {safe->tell("Could not read that wallpaper.");return;}
                    auto updated=safe->design;
                    updated.setWallpaper(target,std::move(bytes));
                    if(const auto result=validateInstrumentDesign(updated); result.failed())
                    {safe->tell(result.getErrorMessage());return;}
                    safe->design=std::move(updated);
                    safe->canvas.decode();safe->canvas.repaint();
                    if(safe->preview)safe->preview->refresh();
                    safe->tell("Wallpaper embedded. The source file will not be needed to reopen it.");
                });
            });
    }
    Plugin& plugin;
    InstrumentDesign design;
    unsigned revision;
    juce::LookAndFeel_V4 look;
    Canvas canvas;
    juce::TextButton addButton{"+ Button"},addKnob{"+ Knob"},addFader{"+ Fader"},wallpaper{"Wallpaper..."},clearWallpaper{"Clear wallpaper"},
        erase{"Delete selected"},left{"Align left"},top{"Align tops"},distribute{"Distribute evenly"},
        edit{"Preview"},full{"Full Play"},dock{"Right Dock"},transport{"Transport"},
        apply{"Apply design"},close{"Close"},controlText{"Control text..."},titleText{"Title text..."};
    juce::ToggleButton snap{"Snap to 8 px"},guides{"Smart guides"},pinFull{"Full Play panel"},pinDock{"Instrument dock"},pinTransport{"Transport strip"};
    juce::TextEditor label,binding,x,y,w,h;
    juce::ComboBox skinBox,colourBox,orientationBox,effectBinding;
    std::vector<DesignFxTarget> effectTargets;
    juce::Label swatch;
    juce::Label status,labelCaption{"","Control label"},bindingCaption{"","MIDI binding"},
      positionCaption{"","X / Y / Width / Height"},pinsCaption{"","Show in"};
    std::unique_ptr<juce::FileChooser> chooser;
    DesignSurface editingSurface=DesignSurface::full;
    std::optional<DesignSurface> previewSurface;
    std::unique_ptr<SamplerInstrumentView> preview;
    std::vector<std::size_t> selection;
    Bounds toolArea,inspector;
    bool writing=false;
};
}
