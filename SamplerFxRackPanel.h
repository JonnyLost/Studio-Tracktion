// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SamplerColourPalette.h"
#include "SamplerFxRack.h"
#include <JuceHeader.h>
#include <functional>
#include <memory>

namespace studio::sampler
{
class FxRackPanel final : public juce::Component, private juce::Timer
{
public:
    using Apply=std::function<juce::Result(FxRack,const FxRack&)>;
    using Read=std::function<std::optional<FxRack>()>;
    FxRackPanel(FxRack initial, Apply apply, Read read)
        : rack(initial), source(std::move(initial)), submit(std::move(apply)), readCurrent(std::move(read))
    {
        assignFxIdentities(rack);
        setLookAndFeel(&theme);
        theme.setColour(juce::Label::textColourId, samplerColours::text);
        theme.setColour(juce::TextButton::buttonColourId, samplerColours::control);
        theme.setColour(juce::TextButton::buttonOnColourId, samplerColours::selected);
        theme.setColour(juce::ComboBox::backgroundColourId, samplerColours::control);
        theme.setColour(juce::ComboBox::textColourId, samplerColours::text);
        theme.setColour(juce::ComboBox::outlineColourId, samplerColours::outline);
        theme.setColour(juce::PopupMenu::backgroundColourId, samplerColours::panel);
        theme.setColour(juce::PopupMenu::textColourId, samplerColours::text);
        theme.setColour(juce::PopupMenu::highlightedBackgroundColourId, samplerColours::selected);
        theme.setColour(juce::PopupMenu::highlightedTextColourId, samplerColours::text);
        theme.setColour(juce::Slider::thumbColourId, samplerColours::action);
        theme.setColour(juce::Slider::trackColourId, samplerColours::divider);
        theme.setColour(juce::Slider::textBoxTextColourId, samplerColours::text);
        theme.setColour(juce::Slider::textBoxBackgroundColourId, samplerColours::inset);
        setSize(760,520);
        for (auto* c : std::initializer_list<juce::Component*> {
            &laneChoice,&addChoice,&add,&remove,&earlier,&later,&bypass,&applyButton,&close,&status,&view })
            addAndMakeVisible(*c);
        for (std::size_t i=0;i<fxLaneNames.size();++i) laneChoice.addItem(fxLaneNames[i],static_cast<int>(i)+1);
        laneChoice.setTitle("Effects lane");
        laneChoice.setSelectedId(1,juce::dontSendNotification);
        laneChoice.onChange=[this]{ selected=0; refresh(); };
        for (std::size_t i=0;i<fxKinds.size();++i) addChoice.addItem(fxSlotName(fxKinds[i]),static_cast<int>(i)+1);
        addChoice.setTitle("New effect type");
        addChoice.setTextWhenNothingSelected("Choose an effect");
        addChoice.onChange=[this]{ updateActions(); };
        add.onClick=[this]
        {
            const int id=addChoice.getSelectedId()-1;
            auto& chain=currentLane();
            if (id<0 || id>=static_cast<int>(fxKinds.size()) || chain.size()>=maxFxSlotsPerLane) return;
            chain.push_back(makeFxSlot(fxKinds[static_cast<std::size_t>(id)]));
            chain.back().instanceId=juce::Uuid().toString().toStdString();
            selected=static_cast<int>(chain.size())-1;
            changed(); refresh();
        };
        remove.onClick=[this]
        {
            if (!selectedSlot()) return;
            auto& chain=currentLane();
            chain.erase(chain.begin()+selected);
            selected=juce::jmax(0,juce::jmin(selected,static_cast<int>(chain.size())-1));
            changed(); refresh();
        };
        earlier.onClick=[this]{ move(-1); };
        later.onClick=[this]{ move(1); };
        bypass.onClick=[this]
        {
            if (auto* slot=selectedSlot())
            {
                slot->bypassed=bypass.getToggleState();
                changed(); updateSlots();
            }
        };
        applyButton.onClick=[this]
        {
            const auto result=submit(rack,source);
            if (result.failed()) { status.setText(result.getErrorMessage(),juce::dontSendNotification); return; }
            source=rack;
            pending=false;
            status.setText("Applied to this instrument. Save the preset to keep it.",juce::dontSendNotification);
            updateActions();
        };
        close.onClick=[this] { if (auto* w=findParentComponentOfClass<juce::DialogWindow>()) w->exitModalState(0); };
        for (std::size_t i=0;i<slots.size();++i)
        {
            addAndMakeVisible(slots[i]);
            slots[i].onClick=[this,i]{ selected=static_cast<int>(i); refresh(); };
        }
        view.setViewedComponent(&params,false);
        view.setScrollBarsShown(true,false);
        status.setText("Choose a lane, then add and order effects. Changes take effect when applied.",
                       juce::dontSendNotification);
        refresh(); resized();
        startTimerHz(8);
    }
    ~FxRackPanel() override { stopTimer(); view.setViewedComponent(nullptr,false); setLookAndFeel(nullptr); }

    void resized() override
    {
        auto area=getLocalBounds().reduced(12);
        auto top=area.removeFromTop(30);
        laneChoice.setBounds(top.removeFromLeft(juce::jmin(190,top.getWidth()/3)));
        top.removeFromLeft(8); add.setBounds(top.removeFromRight(100)); top.removeFromRight(8); addChoice.setBounds(top);
        area.removeFromTop(8);
        auto strip=area.removeFromTop(40);
        for (std::size_t i=0;i<slots.size();++i)
            slots[i].setBounds(strip.removeFromLeft(strip.getWidth()/static_cast<int>(slots.size()-i)).reduced(2));
        area.removeFromTop(8);
        auto edit=area.removeFromTop(29);
        earlier.setBounds(edit.removeFromLeft(104).reduced(2));
        later.setBounds(edit.removeFromLeft(104).reduced(2));
        remove.setBounds(edit.removeFromLeft(84).reduced(2));
        bypass.setBounds(edit.removeFromLeft(95).reduced(2));
        area.removeFromTop(8);
        auto bottom=area.removeFromBottom(32);
        close.setBounds(bottom.removeFromRight(86).reduced(2));
        applyButton.setBounds(bottom.removeFromRight(128).reduced(2));
        status.setBounds(bottom);
        area.removeFromBottom(8); view.setBounds(area);
        layoutParameters();
    }

private:
    juce::LookAndFeel_V4 theme { juce::LookAndFeel_V4::getDarkColourScheme() };
    FxRack rack,source;
    Apply submit;
    Read readCurrent;
    void timerCallback() override
    {
        if (pending || !isShowing()) return;
        if (auto current=readCurrent(); current && *current!=source)
        {
            source=*current;
            rack=std::move(*current);
            assignFxIdentities(rack);
            selected=juce::jlimit(0,juce::jmax(0,static_cast<int>(currentLane().size())-1),selected);
            refresh();
        }
    }
    int selected=0;
    bool pending=false;
    juce::ComboBox laneChoice,addChoice;
    juce::TextButton add{"Add effect"},remove{"Remove"},earlier{"Move earlier"},later{"Move later"},
        applyButton{"Apply to instrument"},close{"Close"};
    juce::ToggleButton bypass{"Bypass slot"};
    juce::Label status;
    std::array<juce::TextButton,maxFxSlotsPerLane> slots;
    juce::Viewport view;
    juce::Component params;
    struct ParamControl
    {
        juce::Label label;
        juce::Slider slider;
        juce::ComboBox choices;
        bool menu=false;
    };
    std::vector<std::unique_ptr<ParamControl>> controls;

    std::vector<FxSlot>& currentLane() { return rack[static_cast<std::size_t>(juce::jlimit(0,2,laneChoice.getSelectedId()-1))]; }
    FxSlot* selectedSlot()
    {
        auto& chain=currentLane();
        return juce::isPositiveAndBelow(selected,static_cast<int>(chain.size())) ? &chain[static_cast<std::size_t>(selected)] : nullptr;
    }
    void changed()
    {
        pending=true;
        status.setText("Changes pending. Apply to audition them in the instrument.",juce::dontSendNotification);
        updateActions();
    }
    void move(int delta)
    {
        auto& chain=currentLane(); const int other=selected+delta;
        if (!selectedSlot() || !juce::isPositiveAndBelow(other,static_cast<int>(chain.size()))) return;
        std::swap(chain[static_cast<std::size_t>(selected)],chain[static_cast<std::size_t>(other)]);
        selected=other; changed(); refresh();
    }
    void updateActions()
    {
        const auto count=static_cast<int>(currentLane().size());
        add.setEnabled(addChoice.getSelectedId()>0 && count<static_cast<int>(maxFxSlotsPerLane));
        remove.setEnabled(selectedSlot()!=nullptr); bypass.setEnabled(selectedSlot()!=nullptr);
        earlier.setEnabled(selected>0 && selected<count);
        later.setEnabled(selected>=0 && selected+1<count);
        applyButton.setEnabled(pending);
    }
    void updateSlots()
    {
        auto& chain=currentLane();
        for (std::size_t i=0;i<slots.size();++i)
        {
            auto& button=slots[i]; const bool active=i<chain.size();
            const juce::String title=active ? juce::String(fxSlotName(chain[i].kind)).replace("Studio ","") : "Empty";
            button.setButtonText(juce::String(static_cast<int>(i)+1)+". "+title);
            button.setTooltip(active && chain[i].bypassed ? title+" (bypassed)" : title);
            button.setToggleState(active && static_cast<int>(i)==selected,juce::dontSendNotification);
            button.setEnabled(active);
            button.setAlpha(!active || chain[i].bypassed ? .60f : 1.f);
        }
    }
    static juce::StringArray choicesFor(FxKind k, std::string_view id)
    {
        if (k==FxKind::filter && id=="type") return {"Low-pass","High-pass","Band-pass"};
        if (k==FxKind::equalizer && (id=="t1"||id=="t2"||id=="t3"||id=="t4"))
            return {"Off","Bell","Low shelf","High shelf","High-pass","Low-pass","Notch","Band-pass"};
        if (k==FxKind::modulation && id=="mode")
            return {"Tremolo","Auto-pan","Chorus","Flanger","Vibrato","Phaser","Rotary speaker"};
        if (id=="sync") return {"Milliseconds / Hertz","Project tempo"};
        if (id=="leftDivision"||id=="rightDivision"||id=="division")
            return {"1/16","Dotted 1/16","1/8 triplet","1/8","1/4","Dotted 1/4","1/2","1/4 triplet","1/2 triplet","Dotted 1/8"};
        return {};
    }
    void refresh()
    {
        updateSlots(); updateActions();
        controls.clear();
        auto* slot=selectedSlot();
        bypass.setToggleState(slot && slot->bypassed,juce::dontSendNotification);
        if (slot)
        {
            const auto spec=fxSlotParameters(slot->kind);
            for (std::size_t i=0;i<spec.size();++i)
            {
                const auto& p=spec[i];
                if (std::string_view(p.id)=="bypass") continue;
                auto entry=std::make_unique<ParamControl>();
                auto& e=*entry;
                e.label.setText(p.label,juce::dontSendNotification);
                e.label.setTooltip(p.label);
                params.addAndMakeVisible(e.label);
                if (const auto opts=choicesFor(slot->kind,p.id); !opts.isEmpty())
                {
                    e.menu=true; e.choices.addItemList(opts,1);
                    e.choices.setSelectedId(juce::roundToInt(slot->values[i])+1,juce::dontSendNotification);
                    e.choices.setTitle(p.label);
                    e.choices.onChange=[this,i,&choice=e.choices]
                    {
                        if (auto* active=selectedSlot(); active && choice.getSelectedId()>0)
                        { active->values[i]=static_cast<float>(choice.getSelectedId()-1); changed(); }
                    };
                    params.addAndMakeVisible(e.choices);
                }
                else
                {
                    e.slider.setRange(p.low,p.high,p.step);
                    e.slider.setSliderStyle(juce::Slider::LinearHorizontal);
                    e.slider.setTextBoxStyle(juce::Slider::TextBoxRight,false,84,24);
                    e.slider.setValue(slot->values[i],juce::dontSendNotification);
                    e.slider.setTitle(p.label);
                    e.slider.onValueChange=[this,i,&slider=e.slider]
                    {
                        if (auto* active=selectedSlot())
                        { active->values[i]=static_cast<float>(slider.getValue()); changed(); }
                    };
                    params.addAndMakeVisible(e.slider);
                }
                controls.push_back(std::move(entry));
            }
        }
        layoutParameters(); view.setViewPosition(0,0);
    }
    void layoutParameters()
    {
        constexpr int row=30;
        const int width=juce::jmax(0,view.getWidth()-view.getScrollBarThickness());
        params.setSize(width,static_cast<int>(controls.size())*row);
        auto area=params.getLocalBounds();
        for (auto& control : controls)
        {
            auto r=area.removeFromTop(row).reduced(3,2);
            control->label.setBounds(r.removeFromLeft(r.getWidth()*45/100));
            if (control->menu) control->choices.setBounds(r);
            else control->slider.setBounds(r);
        }
    }
};
}
