// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "StudioSampler.h"
#include "SamplerColourPalette.h"
#include "SamplerControlLook.h"
#include <algorithm>
#include <limits>
#include <optional>
#include <utility>

namespace studio::sampler
{
class SamplerInstrumentView final : public juce::Component, private juce::Timer
{
public:
    SamplerInstrumentView(Plugin& p, DesignSurface destination, const InstrumentDesign* draftDesign=nullptr)
        : plugin(p), surface(destination), draft(draftDesign)
    {
        addAndMakeVisible(viewport);
        viewport.setViewedComponent(&content,false);
        viewport.setTitle("Instrument performance controls");
        setTitle("Instrument performance");
        setLookAndFeel(&look);
        look.setColour(juce::Label::textColourId,samplerColours::text);
        look.setColour(juce::TextButton::buttonColourId,samplerColours::control);
        look.setColour(juce::TextButton::buttonOnColourId,samplerColours::selected);
        look.setColour(juce::TextButton::textColourOnId,samplerColours::action);
        look.setColour(juce::TextButton::textColourOffId,samplerColours::text);
        look.setColour(juce::Slider::thumbColourId,samplerColours::action);
        look.setColour(juce::Slider::trackColourId,samplerColours::action);
        look.setColour(juce::Slider::rotarySliderFillColourId,samplerColours::action);
        look.setColour(juce::Slider::textBoxTextColourId,samplerColours::text);
        look.setColour(juce::Slider::textBoxOutlineColourId,samplerColours::divider);
        refresh();
        if (!draft) startTimerHz(24);
    }
    ~SamplerInstrumentView() override
    {
        stopTimer();
        viewport.setViewedComponent(nullptr,false);
        setLookAndFeel(nullptr);
    }

    static bool hasControls(const Plugin& p, DesignSurface s)
    {
        const auto& design=p.instrument().design;
        const auto& title=design.titleFor(s);
        const bool artwork=s==DesignSurface::full?design.wallpaper.getSize()!=0
            :s==DesignSurface::dock?design.dockWallpaper && design.dockWallpaper->getSize()!=0:
                                     design.transportWallpaper && design.transportWallpaper->getSize()!=0;
        return (title!=DesignTitle{} && title.visible) || artwork
            || std::any_of(design.controls.begin(),design.controls.end(),[s](const auto& c){return shownOn(c,s);});
    }

    void refresh()
    {
        const auto& d=draft ? *draft : plugin.instrument().design;
        if (!draft && seen == plugin.changeCount()) return;
        seen=plugin.changeCount();
        routes=plugin.articulations();
        const auto& name=plugin.instrument().name;
        if (!draft && renderedDesign==d && renderedName==name) { sync(); return; }
        renderedDesign=d;
        renderedName=name;
        lamps.clear();
        const auto& bytes=d.wallpaperFor(surface);
        image=bytes.getSize()==0?juce::Image{}:juce::ImageFileFormat::loadFrom(bytes.getData(),bytes.getSize());
        for (const auto& spec:d.controls)
        {
            if (!shownOn(spec,surface)) continue;
            auto* w=lamps.add(new Widget(spec,surface==DesignSurface::transport));
            content.addAndMakeVisible(*w);
            w->setTitle(spec.label);
            if (spec.type==DesignControlType::Button)
            {
                w->addAndMakeVisible(w->button);
                w->button.setButtonText(spec.label);
                w->button.setTitle(spec.label);
                w->button.setDescription(spec.label);
                w->button.setTooltip(spec.label);
                if(spec.typography.labelColour)
                {
                    const juce::Colour ink(*spec.typography.labelColour);
                    w->button.setColour(juce::TextButton::textColourOnId,ink);
                    w->button.setColour(juce::TextButton::textColourOffId,ink);
                }
                w->button.onClick=[this,w] {
                    if (draft || !current(w->spec)) return;
                    if (w->spec.binding==DesignBinding::Effect)
                    {
                        if (const auto* slot=plugin.effectTarget(w->spec.effect))
                            reportResult(*w,plugin.editEffectControl(w->spec.effect,slot->bypassed?1.f:0.f));
                        sync();
                    }
                    else if (auto route=keyswitch(w->spec.number)) plugin.sendArticulation(*route);
                };
            }
            else
            {
                w->addAndMakeVisible(w->label);
                w->label.setText(spec.label,juce::dontSendNotification);
                w->label.setVisible(spec.typography.showLabel);
                if(spec.typography.labelColour)
                    w->label.setColour(juce::Label::textColourId,juce::Colour(*spec.typography.labelColour));
                w->label.setFont(juce::FontOptions(13.0f));
                w->label.setJustificationType(juce::Justification::centredLeft);
                w->addAndMakeVisible(w->slider);
                w->slider.setTitle(spec.label);
                w->slider.setDescription(spec.label);
                w->slider.setTooltip(spec.label);
                if(spec.typography.valueColour)
                {
                    w->slider.setColour(juce::Slider::textBoxTextColourId,juce::Colour(*spec.typography.valueColour));
                    w->slider.setColour(juce::Slider::textBoxBackgroundColourId,juce::Colours::transparentBlack);
                }
                w->slider.setRange(0.0,127.0,1.0);
                w->slider.setSliderStyle(spec.type==DesignControlType::Knob
                    ? juce::Slider::RotaryHorizontalVerticalDrag
                    : spec.vertical ? juce::Slider::LinearVertical : juce::Slider::LinearHorizontal);
                w->slider.setTextBoxStyle(!spec.typography.showValue
                    ? juce::Slider::NoTextBox : juce::Slider::TextBoxRight,
                    false,36,18);
                w->slider.onValueChange=[this,w] {
                    if (draft || !current(w->spec)) return;
                    if (w->spec.binding==DesignBinding::Effect)
                    {
                        w->pending=w->slider.getValue();
                        if (!w->slider.isMouseButtonDown()) commit(*w);
                    }
                    else
                        plugin.previewController(1,w->spec.number,juce::roundToInt(w->slider.getValue()));
                    w->valueTime=juce::Time::getMillisecondCounter();
                };
                w->slider.onDragEnd=[this,w]{ if (w->pending) commit(*w); };
            }
            if (draft) w->setEnabled(false);
        }
        sync();
        resized();
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(samplerColours::canvas);
        const auto area=panelArea();
        if (image.isValid())
        {
            const auto target=area.toFloat();
            juce::Graphics::ScopedSaveState restore(g);
            g.reduceClipRegion(target.toNearestInt());
            g.drawImage(image,target,juce::RectanglePlacement::fillDestination);
            g.setColour(samplerColours::rail.withAlpha(.33f));
            g.fillRect(target);
        }
        drawTitle(g,renderedDesign,plugin.instrument().name,area,surface);
    }

    // A legacy preset retains its existing title and size. Authored typography
    // uses a normalised title rectangle, projected into the selected surface.
    static void drawTitle(juce::Graphics& g,const InstrumentDesign& design,const juce::String& name,
                          juce::Rectangle<int> area,DesignSurface surface)
    {
        const auto& t=design.titleFor(surface);
        if(t==DesignTitle{})
        {
            if(surface==DesignSurface::transport) return;
            g.setColour(samplerColours::text);
            g.setFont(juce::FontOptions(surface==DesignSurface::dock ? 15.0f : 19.0f,juce::Font::bold));
            g.drawFittedText(name,area.withHeight(surface==DesignSurface::dock ? 42 : 34).reduced(8,0),
                juce::Justification::centredLeft,1);
            return;
        }
        if(!t.visible || area.isEmpty()) return;
        g.setColour(t.colour?juce::Colour(*t.colour):samplerColours::text);
        const auto titleArea=project(t.bounds,area,DesignSurface::full);
        auto options=juce::FontOptions(juce::jmin(float(t.size),float(juce::jmax(1,titleArea.getHeight()))*.95f));
        if(t.font.isNotEmpty()) options=options.withName(t.font);
        g.setFont(options);
        const auto text=t.text.isEmpty()?name:t.text;
        const auto alignment=t.alignment==1?juce::Justification::centred:
            t.alignment==2?juce::Justification::centredRight:juce::Justification::centredLeft;
        // Titles use normalised placement independent of the view's control canvas.
        g.drawFittedText(text,titleArea,alignment,1,0.65f);
    }

    void resized() override
    {
        // Both the editor and all three live hosts use identical authoring
        // coordinates. Scale to the actual surface while preserving aspect.
        viewport.setScrollBarsShown(false,false,false,false);
        const auto area=panelArea();
        viewport.setBounds(area);
        content.setSize(area.getWidth(),area.getHeight());
        const auto& d=draft?*draft:plugin.instrument().design;
        int idx=0;
        for(std::size_t i=0;i<d.controls.size();++i)
            if(shownOn(d.controls[i],surface) && idx<lamps.size())
                lamps[idx++]->setBounds(project(surfaceControlBounds(d,i,surface),content.getLocalBounds(),surface));
    }

    static juce::Rectangle<int> project(juce::Rectangle<int> r,juce::Rectangle<int> into,DesignSurface s=DesignSurface::full)
    {
        const auto sx=into.getWidth()/float(InstrumentDesign::width(s)),sy=into.getHeight()/float(InstrumentDesign::height(s));
        return {into.getX()+juce::roundToInt(r.getX()*sx),into.getY()+juce::roundToInt(r.getY()*sy),
            juce::jmax(1,juce::roundToInt(r.getWidth()*sx)),juce::jmax(1,juce::roundToInt(r.getHeight()*sy))};
    }

private:
    struct Widget final : juce::Component
    {
        explicit Widget(InstrumentDesignControl s,bool compactMode)
            : spec(std::move(s)), controlLook(spec), compact(compactMode)
        {
            if(spec.skin!=DesignSkin::Standard)
                slider.setLookAndFeel(&controlLook);
            if(spec.skin!=DesignSkin::Standard || spec.typography!=ControlTypography{})
                button.setLookAndFeel(&controlLook);
        }
        ~Widget() override
        {
            slider.setLookAndFeel(nullptr);
            button.setLookAndFeel(nullptr);
        }
        void resized() override
        {
            auto area=getLocalBounds().reduced(1);
            button.setBounds(area);
            if (!spec.typography.showLabel)
                label.setBounds({});
            else if (compact && spec.vertical)
                label.setBounds(area.removeFromLeft(juce::jmax(0,area.getWidth()-36)));
            else
                label.setBounds(area.removeFromTop(juce::jmin(18,area.getHeight()/2)));
            slider.setBounds(area);
        }
        InstrumentDesignControl spec;
        SamplerControlLook controlLook;
        bool compact;
        juce::TextButton button;
        juce::Label label;
        juce::Slider slider;
        juce::uint32 valueTime=0, effectTime=0;
        std::optional<double> pending;
        juce::String failure;
    };
    juce::Rectangle<int> panelArea() const
    {
        auto b=getLocalBounds().reduced(4);
        const auto h=juce::jmin(b.getHeight(),juce::roundToInt(b.getWidth()*InstrumentDesign::height(surface)/float(InstrumentDesign::width(surface))));
        const auto w=juce::jmin(b.getWidth(),juce::roundToInt(h*InstrumentDesign::width(surface)/float(InstrumentDesign::height(surface))));
        return b.withSizeKeepingCentre(w,h);
    }
    std::optional<studio::ArticulationMapping> keyswitch(int note) const
    {
        for (const auto& route:routes)
            if (route.message==studio::ArticulationMessage::keyswitch && route.number==note)
                return route;
        return {};
    }
    bool current(const InstrumentDesignControl& spec) const
    {
        const auto& controls=plugin.instrument().design.controls;
        return std::find(controls.begin(),controls.end(),spec)!=controls.end();
    }
    static void reportResult(Widget& w,const juce::Result& result)
    {
        w.failure=result.failed()?result.getErrorMessage():juce::String{};
    }
    void commit(Widget& w)
    {
        const auto value=std::exchange(w.pending,std::nullopt);
        if (!draft && value && current(w.spec))
        {
            reportResult(w,plugin.editEffectControl(w.spec.effect,static_cast<float>(*value)));
            w.effectTime=juce::Time::getMillisecondCounter();
        }
    }
    void syncEffect(Widget& w,juce::uint32 now)
    {
        const auto* slot=plugin.effectTarget(w.spec.effect);
        const auto tip=w.failure.isNotEmpty()?w.failure:
            slot?juce::String(fxSlotName(slot->kind)):"Effect removed. Choose another target in Design.";
        if (w.spec.type==DesignControlType::Button)
        {
            w.button.setEnabled(slot!=nullptr && !draft);
            w.button.setToggleState(slot && !slot->bypassed,juce::dontSendNotification);
            w.button.setTooltip(w.spec.label+": "+tip);
            return;
        }
        const auto index=slot?fxParameterIndex(slot->kind,w.spec.effect.parameter.toStdString()):std::nullopt;
        w.slider.setEnabled(index.has_value() && !draft);
        w.slider.setTooltip(w.spec.label+": "+(index?tip:juce::String("Effect or parameter unavailable. Choose a target in Design.")));
        if (!index)
        {
            w.pending.reset();
            return;
        }
        if (w.pending && now-w.effectTime>=125) { commit(w); return; }
        if (!w.slider.isMouseButtonDown() && !w.pending)
        {
            const auto p=fxSlotParameters(slot->kind)[*index];
            if (w.slider.getMinimum()!=p.low || w.slider.getMaximum()!=p.high || w.slider.getInterval()!=p.step)
                w.slider.setRange(p.low,p.high,p.step);
            w.slider.setValue(slot->values[*index],juce::dontSendNotification);
        }
    }
    void sync()
    {
        // Look up actual authored mappings, not playable notes. Read CC state back
        // from the renderer so every view and a hardware controller agree.
        const auto now=juce::Time::getMillisecondCounter();
        for (auto* w:lamps)
        {
            if (w->spec.binding==DesignBinding::Effect) { syncEffect(*w,now); continue; }
            if (w->spec.type==DesignControlType::Button)
            {
                const auto route=std::find_if(routes.begin(),routes.end(),[w](const auto& r){
                    return r.message==studio::ArticulationMessage::keyswitch && r.number==w->spec.number; });
                const bool valid=route!=routes.end();
                w->button.setEnabled(valid && !draft);
                w->button.setToggleState(valid && plugin.articulationActive(*route,1),juce::dontSendNotification);
            }
            else if (!w->slider.isMouseButtonDown() && now-w->valueTime>125)
                w->slider.setValue(plugin.controllerValue(w->spec.number),juce::dontSendNotification);
        }
    }
    void timerCallback() override { if(isShowing()) { refresh();sync(); } }
    Plugin& plugin;
    DesignSurface surface;
    const InstrumentDesign* draft;
    unsigned seen=std::numeric_limits<unsigned>::max();
    juce::LookAndFeel_V4 look {juce::LookAndFeel_V4::getDarkColourScheme()};
    juce::Component content;
    juce::Viewport viewport;
    juce::OwnedArray<Widget> lamps;
    std::vector<studio::ArticulationMapping> routes;
    juce::Image image;
    InstrumentDesign renderedDesign;
    juce::String renderedName;
};
}
