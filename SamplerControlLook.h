// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SamplerInstrumentDesign.h"
#include "SamplerColourPalette.h"
#include <array>

namespace studio::sampler
{
struct DesignSwatch { const char* name; juce::uint32 colour; };
inline constexpr std::array<const char*,designSkinCount> designSkinNames {
    "Standard", "Ice Console", "Machined Carbon", "Frost Glass", "Solid Crayon", "Crayon Glass"
};
inline constexpr std::array<DesignSwatch,6> originalSwatches {{
    {"Signal Red",0xffff737e}, {"Gold Yellow",0xffffd264}, {"Electric Blue",0xff75b7ff},
    {"Emerald Green",0xff69db9e}, {"Onyx Black",0xff080a0d}, {"Porcelain White",0xfff8f8f5}
}};
inline constexpr std::array<DesignSwatch,9> crayonSwatches {{
    {"Red",0xffef282d}, {"Orange",0xffff8500}, {"Yellow",0xffffdb00}, {"Green",0xff00be45},
    {"Blue",0xff1677ff}, {"Indigo",0xff4b3cbe}, {"Purple",0xffbc32d6},
    {"Black",0xff08090b}, {"White",0xfff8f8f5}
}};
inline DesignSwatch designSwatch(DesignSkin skin,int colour) noexcept
{
    if(skin==DesignSkin::Standard || colour<0 || colour>=designColourCount(skin)) return {"Default",0xff96caff};
    const auto i=static_cast<std::size_t>(colour);
    return skin==DesignSkin::SolidCrayon || skin==DesignSkin::CrayonGlass ? crayonSwatches[i] : originalSwatches[i];
}

// Based on the vector control artwork. Geometry and moving indicators are drawn
// from live slider positions rather than baking an example CC value into an SVG.
class SamplerControlLook final : public juce::LookAndFeel_V4
{
    using Rect=juce::Rectangle<float>;
    using Colour=juce::Colour;
    using Graphics=juce::Graphics;
public:
    explicit SamplerControlLook(const InstrumentDesignControl& c)
        : skin(c.skin), tint(designSwatch(c.skin,c.colour).colour), typography(c.typography) {}
    void drawButtonBackground(Graphics& g,juce::Button& b,const Colour& colour,bool over,bool down) override
    {
        if(skin==DesignSkin::Standard)
        {
            juce::LookAndFeel_V4::drawButtonBackground(g,b,colour,over,down); return;
        }
        auto r=b.getLocalBounds().toFloat().reduced(1.0f);
        if(r.isEmpty()) return;
        const bool active=b.getToggleState();
        const auto radius=juce::jmin(skin==DesignSkin::FrostGlass || glass()?9.0f:5.0f,r.getHeight()*0.35f);
        face(g,r,radius,active,over,down);
        if(active && r.getWidth()>22 && r.getHeight()>12)
        {
            g.setColour(labelInk(active).withAlpha(.7f));
            g.drawRoundedRectangle(r.reduced(2.5f),juce::jmax(1.0f,radius-2),1);
        }
        if(r.getHeight()>9 && r.getWidth()>24)
        {
            g.setColour(active?labelInk(true):Colour(0xff8390a2));
            g.fillEllipse(r.getX()+6,r.getCentreY()-2.5f,5,5);
        }
        if(b.hasKeyboardFocus(true))
        {
            g.setColour(Colour(0xffcbdcf0));
            g.drawRoundedRectangle(r.reduced(0.75f),radius,1.4f);
        }
    }
    void drawButtonText(Graphics& g,juce::TextButton& b,bool over,bool down) override
    {
        if(!typography.showLabel) return;
        if(skin==DesignSkin::Standard)
        {
            juce::LookAndFeel_V4::drawButtonText(g,b,over,down);return;
        }
        const auto r=b.getLocalBounds();
        const auto ink=typography.labelColour?Colour(*typography.labelColour):labelInk(b.getToggleState());
        g.setColour(ink.withAlpha(b.isEnabled()?1.f:.70f));
        g.setFont(juce::FontOptions(juce::jlimit(9.f,15.f,b.getHeight()*.49f),b.getToggleState()?juce::Font::bold:juce::Font::plain));
        g.drawFittedText(b.getButtonText(),r.reduced(2).withTrimmedLeft(12).withTrimmedRight(3),
                         juce::Justification::centred,1);
    }
    void drawRotarySlider(Graphics& g,int x,int y,int w,int h,float pos,float start,float end,juce::Slider& s) override
    {
        const juce::Rectangle<float> r(static_cast<float>(x),static_cast<float>(y),
            static_cast<float>(w),static_cast<float>(h));
        paintKnob(g,r,pos,start,end,s.isEnabled()?1.f:.72f);
        if(s.hasKeyboardFocus(true)) focus(g,r.reduced(1));
    }
    int getSliderThumbRadius(juce::Slider&) override {return 9;}
    void drawLinearSlider(Graphics& g,int x,int y,int w,int h,float sliderPos,float,float,
                          juce::Slider::SliderStyle style,juce::Slider& s) override
    {
        const bool vertical=style==juce::Slider::LinearVertical;
        const float length=static_cast<float>(vertical?h:w);
        if(length<=0) return;
        const float pos=vertical?(float(y+h)-sliderPos)/length:(sliderPos-float(x))/length;
        const Rect r {float(x),float(y),float(w),float(h)};
        paintFader(g,r,pos,vertical,s.isEnabled()?1.f:.72f);
        if(s.hasKeyboardFocus(true)) focus(g,r.reduced(1));
    }
    void paintPreview(Graphics& g,Rect r,DesignControlType kind,bool vertical) const
    {
        if(kind==DesignControlType::Knob) paintKnob(g,r,.56f,2.35f,7.07f,1.f);
        else if(kind==DesignControlType::Fader) paintFader(g,r,.68f,vertical,1.f);
    }
private:
    bool glass() const noexcept {return skin==DesignSkin::CrayonGlass || skin==DesignSkin::FrostGlass;}
    bool solid() const noexcept {return skin==DesignSkin::SolidCrayon;}
    bool black() const noexcept {return tint.getPerceivedBrightness()<.10f;}
    Colour edge() const {return black()?Colour(0xff9da9b8):tint.interpolatedWith(juce::Colours::white,.46f);}
    Colour body() const
    {
        if(solid()) return tint;
        if(glass()) return tint.interpolatedWith(Colour(0xff1b2635),.29f);
        return tint.interpolatedWith(Colour(0xff26313e),skin==DesignSkin::MachinedCarbon?.58f:.68f);
    }
    Colour labelInk(bool active) const
    {
        if(active && body().getPerceivedBrightness()>.61f) return Colour(0xff101723);
        return Colour(0xfff4f7fd);
    }
    void focus(Graphics& g,Rect r) const
    {
        if(r.isEmpty())return;
        g.setColour(Colour(0xffcbdcf0));
        g.drawRoundedRectangle(r,3,1);
    }
    void face(Graphics& g,Rect r,float radius,bool active=true,bool over=false,bool down=false) const
    {
        if(r.isEmpty()) return;
        Colour base=active?body():Colour(0xff232b38).interpolatedWith(tint,.10f);
        if(over)base=base.brighter(.15f);
        if(down)base=base.darker(.18f);
        if(glass() && r.getHeight()>6)
        {
            auto rim=edge();
            juce::ColourGradient shine(base.interpolatedWith(rim,active?.68f:.27f).withAlpha(.94f),
              r.getX(),r.getY(),base.interpolatedWith(rim,.35f).withAlpha(.84f),r.getX(),r.getBottom(),false);
            shine.addColour(.30,base.withAlpha(.81f));
            shine.addColour(.53,base.darker(.55f).withAlpha(.77f));
            g.setGradientFill(shine);
        }
        else g.setColour(base);
        g.fillRoundedRectangle(r,radius);
        g.setColour(edge().withAlpha(active?.95f:.38f));
        g.drawRoundedRectangle(r,radius,1.f);
        if(glass() && active && r.getHeight()>9)
        {
            g.setColour(juce::Colours::white.withAlpha(.21f));
            g.fillRoundedRectangle(r.reduced(2).withHeight(r.getHeight()*.25f),juce::jmax(1.0f,radius-2));
        }
    }
    void paintKnob(Graphics& g,Rect r,float pos,float start,float end,float alpha) const
    {
        const float rad=juce::jmin(r.getWidth(),r.getHeight())*.42f;
        if(rad<2) return;
        const auto center=r.getCentre();
        const auto point=[&](float radius,float angle){
            return center.getPointOnCircumference(radius,angle);
        };
        for(int i=0;i<11;++i)
        {
            const float u=float(i)/10, a=start+u*(end-start);
            g.setColour((u<=pos?edge():Colour(0xff69778a)).withMultipliedAlpha(alpha));
            g.drawLine({point(rad*.86f,a),point(rad*1.11f,a)},1.f);
        }
        const auto disc=r.withSizeKeepingCentre(rad*1.56f,rad*1.56f);
        face(g,disc,disc.getWidth()/2);
        if(skin==DesignSkin::MachinedCarbon && rad>8)
        {
            g.setColour(edge().withAlpha(.52f));
            for(int i=0;i<28;++i)
            {
                const float a=juce::MathConstants<float>::twoPi*float(i)/28;
                g.drawLine({point(rad*.63f,a),point(rad*.74f,a)},.9f);
            }
        }
        const float a=start+juce::jlimit(0.f,1.f,pos)*(end-start);
        juce::Line<float> indicator(point(rad*.16f,a),point(rad*.59f,a));
        g.setColour(Colour(0xff121925));
        g.drawLine(indicator,juce::jmax(2.f,rad*.17f));
        g.setColour(Colour(0xfff7faff).withMultipliedAlpha(alpha));
        g.drawLine(indicator,juce::jmax(1.f,rad*.09f));
    }
    void paintFader(Graphics& g,Rect r,float pos,bool vertical,float alpha) const
    {
        const float length=vertical?r.getHeight():r.getWidth();
        const float breadth=juce::jmin(vertical?r.getWidth():r.getHeight(),28.f);
        if(length<2 || breadth<3) return;
        const auto channel=vertical?r.withSizeKeepingCentre(breadth,r.getHeight()):r.withSizeKeepingCentre(r.getWidth(),breadth);
        face(g,channel.reduced(.65f),juce::jmin(7.f,breadth/3),false);
        const float rail=juce::jlimit(2.f,5.f,breadth*.20f);
        const float l=juce::jlimit(1.f,length, length*.97f);
        const auto groove=vertical?channel.withSizeKeepingCentre(rail,l):channel.withSizeKeepingCentre(l,rail);
        g.setColour(Colour(0xff0d1420));
        g.fillRoundedRectangle(groove,rail/2);
        pos=juce::jlimit(0.f,1.f,pos);
        const auto lit=vertical?groove.withTop(groove.getBottom()-l*pos):groove.withWidth(l*pos);
        g.setColour(edge().withMultipliedAlpha(alpha));
        g.fillRoundedRectangle(lit,rail/2);
        const float capLong=juce::jmin(length*.55f,juce::jlimit(5.f,17.f,breadth*.65f));
        const float capWide=juce::jmax(3.f,breadth*.72f);
        const float center=vertical?r.getBottom()-pos*r.getHeight():r.getX()+pos*r.getWidth();
        auto cap=vertical?Rect(channel.getCentreX()-capWide*.5f,center-capLong*.5f,capWide,capLong)
                         :Rect(center-capLong*.5f,channel.getCentreY()-capWide*.5f,capLong,capWide);
        // The slider layout excludes half a thumb at either end; allow that margin.
        face(g,cap,juce::jmin(5.f,capLong*.34f));
        g.setColour(labelInk(true));
        if(vertical)g.drawLine(cap.getX()+2,cap.getCentreY(),cap.getRight()-2,cap.getCentreY(),1.35f);
        else g.drawLine(cap.getCentreX(),cap.getY()+2,cap.getCentreX(),cap.getBottom()-2,1.35f);
    }
    DesignSkin skin;
    Colour tint;
    ControlTypography typography;
};
}
