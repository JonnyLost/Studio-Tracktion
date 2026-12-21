// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "StudioTrackAutomation.h"
#include "StudioUI.h"

// Included by the generated arrangement after EditViewState is defined.
namespace studio::automation
{
class Lane final : public juce::Component
{
public:
    Lane (EditViewState& v, tracktion::AudioTrack& t, MixerTarget target)
        : view (v), track (t), kind (target), binding (MixerBinding::capture (t, target)),
          changes (binding ? resolve (t, target)->getCurve().state : juce::ValueTree(),
                   [this] { if (isShowing()) repaint(); })
    {
        setTitle (title());
        setWantsKeyboardFocus (true);
    }

    static int height() { return juce::jmax (appearance.px (68), appearance.line (13) * 3); }

    void paint (juce::Graphics& g) override
    {
        const auto accent = kind == MixerTarget::volume ? colours::focus : colours::signal;
        g.fillAll (colours::timeline);
        auto label = getLocalBounds().removeFromLeft (header());
        g.setColour (colours::panel);
        g.fillRect (label);
        label.reduce (appearance.px (10), 0);
        auto* p = parameter();
        const auto mode = p ? tracktion::getAutomationMode (*p) : tracktion::AutomationMode::read;
        const bool armed = mode != tracktion::AutomationMode::read;
        g.setColour (armed ? colours::record : accent);
        g.setFont (uiFont (13, juce::Font::bold));
        g.drawText (title() + (armed ? "  " + tracktion::toString (mode) : juce::String ("  ▾")), label.removeFromTop (getHeight() / 2), juce::Justification::centredLeft);
        g.setColour (colours::secondary);
        g.setFont (uiFont (11));
        g.drawText (p ? (shape == 0 ? "Linear" : shape == 1 ? "Step" : "Smooth") + juce::String (snap ? "   1/16" : "   Free")
                      : juce::String ("Unavailable"), label, juce::Justification::centredLeft);
        if (! p || ! g.reduceClipRegion (header(), 0, width(), getHeight())) return;
        g.setColour (colours::grid);
        g.drawHorizontalLine (getHeight() / 2, (float) header(), (float) getWidth());
        auto& c = p->getCurve();
        const int count = c.getNumPoints();
        g.setColour (accent);
        if (! count)
        {
            g.setOpacity (0.45f);
            g.drawHorizontalLine (juce::roundToInt (y (p->getCurrentNormalisedValue())), (float) header(), (float) getWidth());
            return;
        }
        juce::Path line;
        const auto pointY = [&] (int i) { return y (p->valueRange.convertTo0to1 (c.getPointValue (i))); };
        line.startNewSubPath ((float) header(), pointY (0));
        for (int i = 0; i < count; ++i)
        {
            const float x1 = x (c.getPointTime (i)), y1 = pointY (i);
            line.lineTo (x1, y1);
            if (x1 > getWidth()) break;
            const float r = (float) appearance.px (selected == c.state.getChild (i) ? 5 : 3);
            g.fillEllipse (x1-r, y1-r, 2*r, 2*r);
            if (i + 1 == count) { line.lineTo ((float) getWidth(), y1); break; }
            const float x2 = x (c.getPointTime (i+1)), y2 = pointY (i+1);
            if (auto bend = c.getPointCurve (i); bend != 0)
            {
                double a, b;
                float va, vb;
                if (std::abs (bend) > 0.5f)
                {
                    c.getBezierEnds (i, a, va, b, vb);
                    line.lineTo (x (tracktion::TimePosition::fromSeconds (a)), y (p->valueRange.convertTo0to1 (va)));
                }
                const float k = juce::jlimit (-1.0f, 1.0f, bend * 2);
                const float endX = std::abs (bend) > 0.5f ? x (tracktion::TimePosition::fromSeconds (b)) : x2;
                const float endY = std::abs (bend) > 0.5f ? y (p->valueRange.convertTo0to1 (vb)) : y2;
                line.quadraticTo (x1 + (x2-x1)*(1+k)*0.5f, y1 + (y2-y1)*(1-k)*0.5f, endX, endY);
            }
        }
        g.strokePath (line, juce::PathStrokeType (1.6f));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = drawing = false;
        if (e.x < header()) { menu(); return; }
        auto* p = parameter();
        if (! p) return;
        auto& c = p->getCurve();
        selected = {};
        for (int i = 0; i < c.getNumPoints(); ++i)
            if (std::abs (e.x - x (c.getPointTime (i))) <= appearance.px (6)
                && std::abs (e.y - y (p->valueRange.convertTo0to1 (c.getPointValue (i)))) <= appearance.px (7))
            {
                selected = c.state.getChild (i);
                break;
            }
        cursor = seconds (e);
        repaint();
        if (e.mods.isPopupMenu()) { menu(); return; }
        if (! canEdit (track)) return;
        drawing = e.mods.isShiftDown();
        if (! selected.isValid() || drawing)
        {
            if (! putPoint (track, kind, cursor, value (e), shape)) return;
            selected = c.state.getChild (c.nextIndexAfter (tracktion::TimePosition::fromSeconds (cursor)));
        }
        else track.edit.getUndoManager().beginNewTransaction ("Drag mixer automation");
        lastX = e.x;
        dragging = selected.isValid();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto* p = parameter();
        if (! dragging || ! p || ! canEdit (track)) return;
        auto& c = p->getCurve();
        const int i = c.state.indexOf (selected);
        if (i < 0) return;
        const auto time = seconds (e);
        if (drawing)
        {
            if (std::abs (lastX-e.x) < appearance.px (8) || std::abs (time-cursor) < 0.02) return;
            if (! putPoint (track, kind, time, value (e), shape, false)) return;
            selected = c.state.getChild (c.nextIndexAfter (tracktion::TimePosition::fromSeconds (time)));
            lastX = e.x;
        }
        else if (! movePoint (track, kind, i, time, value (e), false)) return;
        cursor = time;
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        if (e.x >= header()) cursor = seconds (e);
    }

    void mouseUp (const juce::MouseEvent&) override { dragging = drawing = false; }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key.getModifiers().isCommandDown() && ! key.getModifiers().isAltDown())
        {
            const int code = key.getKeyCode();
            if (code == 'C' || code == 'c') { action (8); return true; }
            if (code == 'V' || code == 'v') { action (9); return true; }
        }
        if (key == juce::KeyPress::backspaceKey || key == juce::KeyPress::deleteKey)
        {
            action (7);
            return true;
        }
        return false;
    }

private:
    EditViewState& view;
    tracktion::AudioTrack& track;
    MixerTarget kind;
    std::optional<MixerBinding> binding;
    tracktion::LambdaValueTreeAllEventListener changes;
    juce::ValueTree selected;
    double cursor = 0;
    float shape = 0;
    bool snap = true, dragging = false, drawing = false;
    int lastX = 0;

    juce::String title() const { return kind == MixerTarget::volume ? "Volume" : "Pan"; }
    int header() const { return view.showHeaders ? appearance.trackHeader() : 0; }
    int width() const { return juce::jmax (1, getWidth() - header()); }
    int inset() const { return appearance.px (7); }
    float x (tracktion::TimePosition t) const { return (float) (header() + view.timeToX (t, width())); }
    float y (float v) const { return inset() + (1-v) * (getHeight()-2*inset()); }
    float value (const juce::MouseEvent& e) const
    {
        return juce::jlimit (0.0f, 1.0f, 1.0f - float (e.y-inset()) / juce::jmax (1, getHeight()-2*inset()));
    }
    double seconds (const juce::MouseEvent& e) const
    {
        auto t = view.xToTime (juce::jlimit (0, width(), e.x-header()), width());
        auto& seq = track.edit.tempoSequence;
        if (snap && ! e.mods.isAltDown())
            t = seq.toTime (tracktion::BeatPosition::fromBeats (std::round (seq.toBeats (t).inBeats()*4)/4));
        return std::max (0.0, t.inSeconds());
    }
    tracktion::AutomatableParameter* parameter() const
    {
        return binding ? binding->lookup (track.edit) : nullptr;
    }

    void menu()
    {
        juce::PopupMenu m;
        const int mask = view.lanesFor (&track);
        m.addItem (1, "Volume", true, mask == 1);
        m.addItem (2, "Pan", true, mask == 2);
        m.addItem (3, "Volume and Pan", true, mask == 3);
        m.addItem (11, "Hide Track Automation");
        m.addSeparator();
        auto* p = parameter();
        const auto current = p ? tracktion::getAutomationMode (*p) : tracktion::AutomationMode::read;
        const bool ready = p && ! track.edit.getTransport().isPlaying() && canEdit (track);
        m.addSectionHeader ("Recording • one lane at a time");
        m.addItem (12, "Read / Disarm All", true, current == tracktion::AutomationMode::read);
        m.addItem (13, "Touch", ready, current == tracktion::AutomationMode::touch);
        m.addItem (14, "Latch", ready, current == tracktion::AutomationMode::latch);
        m.addItem (15, "Write • overwrite on playback", ready, current == tracktion::AutomationMode::write);
        m.addSeparator();
        m.addItem (4, "Linear", true, shape == 0);
        m.addItem (5, "Smooth", true, shape == 0.4f);
        m.addItem (6, "Step", true, shape == 1);
        m.addItem (10, "Snap to sixteenths", true, snap);
        m.addSeparator();
        m.addItem (8, "Copy Point", selected.isValid());
        m.addItem (9, "Paste Point", view.copiedAutomation.has_value());
        m.addItem (7, "Delete Point", selected.isValid());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                         [safe = SafePointer<Lane> (this)] (int id) { if (safe && id) safe->action (id); });
    }

    void action (int id)
    {
        if (id <= 3 || id == 11)
        {
            disarm (track.edit);
            view.setLanes (track.itemID, id == 11 ? 0 : id);
            return;
        }
        if (id >= 12 && id <= 15)
        {
            using Mode = tracktion::AutomationMode;
            constexpr Mode modes[] { Mode::read, Mode::touch, Mode::latch, Mode::write };
            if (id == 12 || parameter()) arm (track, kind, modes[id - 12]);
            if (auto* parent = getParentComponent()) parent->repaint();
            return;
        }
        if (id == 10) { snap = ! snap; repaint(); return; }
        auto* p = parameter();
        if (! p) return;
        auto& c = p->getCurve();
        const int i = c.state.indexOf (selected);
        if (id == 9 && view.copiedAutomation)
        {
            putPoint (track, kind, cursor, view.copiedAutomation->first, view.copiedAutomation->second);
            return;
        }
        if (id >= 4 && id <= 6)
        {
            shape = id == 4 ? 0 : id == 5 ? 0.4f : 1;
            repaint();
        }
        if (i < 0) return;
        const float normal = p->valueRange.convertTo0to1 (c.getPointValue (i));
        if (id == 8) view.copiedAutomation = std::make_pair (normal, c.getPointCurve (i));
        if (id == 7) deletePoint (track, kind, i);
        if (id >= 4 && id <= 6) putPoint (track, kind, c.getPointTime (i).inSeconds(), normal, shape);
    }
};
}
