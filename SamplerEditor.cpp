// SPDX-License-Identifier: GPL-3.0-or-later
#include "SamplerEditor.h"
#include "AlchemyLibrary.h"
#include "SamplerColourPalette.h"
#include "SamplerFxRackPanel.h"
#include "SamplerInstrumentDesigner.h"
#include "StudioObsidian.h"
#include "SamplerGuidedBuilder.h"
#include "StudioInstrumentHelp.h"
#include "StudioLibraryManager.h"
#include "SamplerNoteText.h"
#include "StudioLibraryPresentation.h"
#include "SamplerReviewCapture.h"
#include "SamplerSilenceSlices.h"
#include "SamplerPitchAnalysis.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <complex>

namespace studio::sampler
{
using namespace juce;
namespace
{
String noteName (int note) { return MidiMessage::getMidiNoteName (note, true, true, 4); }
// Musical labels for MIDI 1.0 control numbers, with short names for small viewports.
String crossfadeControllerLabel (int cc)
{
    const auto named = [] (int n) -> const char*
    {
        switch (n)
        {
            case 0: return "Bank Select"; case 1: return "Mod Wheel (Modulation)";
            case 2: return "Breath"; case 4: return "Foot Control";
            case 5: return "Portamento Time"; case 6: return "Data Entry (Coarse)";
            case 7: return "Channel Volume"; case 8: return "Balance";
            case 10: return "Pan"; case 11: return "Expression";
            case 12: return "FX Control 1"; case 13: return "FX Control 2";
            case 16: return "General Purpose 1"; case 17: return "General Purpose 2";
            case 18: return "General Purpose 3"; case 19: return "General Purpose 4";
            case 64: return "Sustain Pedal"; case 65: return "Portamento Switch";
            case 66: return "Sostenuto"; case 67: return "Soft Pedal";
            case 68: return "Legato Switch"; case 69: return "Hold 2";
            case 70: return "Sound Variation"; case 71: return "Timbre / Resonance";
            case 72: return "Release Time"; case 73: return "Attack Time";
            case 74: return "Brightness"; case 75: return "Decay Time";
            case 76: return "Vibrato Rate"; case 77: return "Vibrato Depth";
            case 78: return "Vibrato Delay"; case 79: return "Sound Control 10";
            case 80: return "General Purpose 5"; case 81: return "General Purpose 6";
            case 82: return "General Purpose 7"; case 83: return "General Purpose 8";
            case 84: return "Portamento Note"; case 88: return "High-Resolution Velocity";
            case 91: return "Reverb Send"; case 92: return "FX 2 Depth";
            case 93: return "Chorus Send"; case 94: return "FX 4 Depth";
            case 95: return "FX 5 Depth"; case 96: return "Data +1";
            case 97: return "Data -1"; case 98: return "NRPN (Fine)";
            case 99: return "NRPN (Coarse)"; case 100: return "RPN (Fine)";
            case 101: return "RPN (Coarse)"; case 120: return "All Sound Off";
            case 121: return "Reset Controllers"; case 122: return "Local Control";
            case 123: return "All Notes Off"; case 124: return "Omni Off";
            case 125: return "Omni On"; case 126: return "Mono On";
            case 127: return "Poly On"; default: return nullptr;
        }
    };
    const auto prefix = "CC" + String(cc) + ": ";
    if (cc >= 32 && cc < 64)
    {
        if (const auto* name = named(cc - 32))
            return prefix + (cc == 38 ? String("Data Entry") : String(name)) + " (Fine)";
        return prefix + "Unassigned / fine for CC" + String(cc - 32);
    }
    if (const auto* name = named(cc)) return prefix + name;
    return prefix + "Unassigned";
}
bool sampleFile (const String& path)
{
    return File (path).hasFileExtension ("wav;wave;aif;aiff;aifc;caf;flac");
}

bool soundBankFile (const File& file) { return file.hasFileExtension ("sf2;sf3;dls;gig;p1;p3;s1;s3"); }

class BankChooser final : public Component
{
public:
    BankChooser (std::vector<BankProgram> entries, std::function<void(int)> choose)
        : programs (std::move (entries)), selected (std::move (choose))
    {
        setLookAndFeel (&look);
        addAndMakeVisible (description);
        description.setText (String (static_cast<int> (programs.size())) + " programs. Select one instrument to convert.", dontSendNotification);
        addAndMakeVisible (search); search.setTextToShowWhenEmpty ("Search by name, bank or program", samplerColours::secondary);
        search.onTextChange = [this] { refresh(); };
        addAndMakeVisible (list); list.setTextWhenNothingSelected ("No matching programs");
        list.onChange = [this] { accept.setEnabled (list.getSelectedId() > 0); };
        addAndMakeVisible (accept); addAndMakeVisible (cancel);
        accept.onClick = [this]
        {
            const int index = list.getSelectedId() - 1;
            if (index < 0) return;
            auto callback = selected;
            close();
            if (callback) callback (index);
        };
        cancel.onClick = [this] { close(); };
        refresh();
        setSize (620, 220);
    }
    ~BankChooser() override { setLookAndFeel (nullptr); }
    void resized() override
    {
        auto area = getLocalBounds().reduced (16);
        description.setBounds (area.removeFromTop (36));
        area.removeFromTop (8); search.setBounds (area.removeFromTop (32));
        area.removeFromTop (8); list.setBounds (area.removeFromTop (36));
        auto row = area.removeFromBottom (32);
        accept.setBounds (row.removeFromRight (160)); row.removeFromRight (8);
        cancel.setBounds (row.removeFromRight (100));
    }
private:
    StudioLookAndFeel look;
    std::vector<BankProgram> programs;
    std::function<void(int)> selected;
    Label description;
    TextEditor search;
    ComboBox list;
    TextButton accept { "Review instrument" }, cancel { "Cancel" };
    void close() { if (auto* d = findParentComponentOfClass<DialogWindow>()) d->exitModalState (0); }
    void refresh()
    {
        const auto text = search.getText().trim();
        const int previous = list.getSelectedId();
        list.clear (dontSendNotification);
        for (std::size_t i=0;i<programs.size();++i)
        {
            const auto& p = programs[i];
            const auto label = p.name + "  |  Bank " + String (p.bank) + " / Program " + String (p.number)
                + (p.drums ? "  |  Percussion" : "");
            if (text.isEmpty() || label.containsIgnoreCase (text)) list.addItem (label,static_cast<int>(i)+1);
        }
        if (list.indexOfItemId(previous)>=0) list.setSelectedId(previous,dontSendNotification);
        else list.setSelectedItemIndex(0,dontSendNotification);
        accept.setEnabled (list.getSelectedId()>0);
    }
};

class ImportProposal final : public Component
{
public:
    ImportProposal (std::shared_ptr<Instrument> model, String summary, int firstZone, std::function<void()> commit, bool sfzImport = false, bool appendArticulation = false)
        : proposal (std::move (model)), readOnlyMapping (sfzImport)
    {
        setLookAndFeel (&look);
        addAndMakeVisible (report); report.setMultiLine (true); report.setReadOnly (true); report.setText (summary);
        addAndMakeVisible (zones);
        for (std::size_t i = static_cast<std::size_t> (firstZone); i < proposal->zones.size(); ++i) zones.addItem (proposal->zones[i].file.getFileName(), static_cast<int> (i) + 1);
        const StringArray names { "Root note (C4 = 60)", "Lowest key", "Highest key", "Minimum velocity", "Maximum velocity" };
        for (int i = 0; i < 5; ++i)
        {
            addAndMakeVisible (labels[i]); labels[i].setText (names[i], dontSendNotification);
            addAndMakeVisible (values[i]); values[i].setTitle (names[i]); values[i].setTooltip (names[i]); values[i].setRange (i < 3 ? 0 : 1, 127, 1);
            values[i].setSliderStyle (Slider::LinearHorizontal); values[i].setTextBoxStyle (Slider::TextBoxRight, false, 70, 24);
            values[i].onValueChange = [this, i]
            {
                if (updating || zones.getSelectedItemIndex() < 0) return;
                auto& z = proposal->zones[static_cast<std::size_t> (zones.getSelectedId() - 1)].mapping;
                const int n = roundToInt (values[i].getValue());
                if (i == 0) z.root = n;
                if (i == 1) z.low = jmin (n, z.high);
                if (i == 2) z.high = jmax (n, z.low);
                if (i == 3) z.soft = jmin (n, z.hard);
                if (i == 4) z.hard = jmax (n, z.soft);
                update();
            };
        }
        zones.onChange = [this] { update(); }; zones.setSelectedItemIndex (0, sendNotificationSync);
        if (readOnlyMapping)
        {
            zones.setVisible (false);
            for (int i = 0; i < 5; ++i) { labels[i].setVisible (false); values[i].setVisible (false); }
            accept.setButtonText (appendArticulation ? "Add articulation" : "Replace instrument");
        }
        addAndMakeVisible (accept); addAndMakeVisible (cancel);
        accept.onClick = [this, commit] { commit(); close(); };
        cancel.onClick = [this] { close(); };
        setSize (680, 520);
    }
    ~ImportProposal() override { setLookAndFeel (nullptr); }
    void resized() override
    {
        auto area = getLocalBounds().reduced (16);
        if (readOnlyMapping)
        {
            auto row = area.removeFromBottom (32); accept.setBounds (row.removeFromRight (180)); row.removeFromRight (8); cancel.setBounds (row.removeFromRight (120));
            report.setBounds (area.withTrimmedBottom (8)); return;
        }
        report.setBounds (area.removeFromTop (150)); area.removeFromTop (8);
        zones.setBounds (area.removeFromTop (30)); area.removeFromTop (8);
        for (int i = 0; i < 5; ++i)
        { auto row = area.removeFromTop (43); labels[i].setBounds (row.removeFromLeft (180)); values[i].setBounds (row); }
        auto row = area.removeFromBottom (32); accept.setBounds (row.removeFromRight (120)); row.removeFromRight (8); cancel.setBounds (row.removeFromRight (120));
    }
private:
    StudioLookAndFeel look;
    std::shared_ptr<Instrument> proposal;
    TextEditor report; ComboBox zones; Label labels[5]; Slider values[5];
    TextButton accept { "Import" }, cancel { "Cancel" }; bool updating = false, readOnlyMapping = false;
    void close() { if (auto* dialog = findParentComponentOfClass<DialogWindow>()) dialog->exitModalState (0); }
    void update()
    {
        const ScopedValueSetter<bool> guard (updating, true);
        if (zones.getSelectedItemIndex() < 0) return;
        const auto& z = proposal->zones[static_cast<std::size_t> (zones.getSelectedId() - 1)].mapping;
        const int data[] { z.root, z.low, z.high, z.soft, z.hard };
        for (int i = 0; i < 5; ++i) values[i].setValue (data[i], dontSendNotification);
    }
};

class SilenceSplitPanel final : public Component, private Timer
{
public:
    using Apply = std::function<Result(const std::vector<slices::Range>&, int, int)>;
    SilenceSplitPanel(File file, int from, int to, std::shared_ptr<const Sample> recording, int root, Apply apply)
        : source(std::move(file)), begin(from), end(to), sample(std::move(recording)), sampleRate(sample->rate),
          bytes(source.getSize()), modified(source.getLastModificationTime()), commit(std::move(apply))
    {
        setSize(560, 430);
        for (Component* c : std::initializer_list<Component*>{ &intro, &message, &preview, &scan, &create, &cancel })
            addAndMakeVisible(*c);
        intro.setText(source.getFileName() + "\nRegions reference the original recording. No audio is rewritten.",
                      dontSendNotification);
        intro.setJustificationType(Justification::centredLeft);
        preview.setTitle("Detected slice preview");
        preview.setMultiLine(true);
        preview.setReadOnly(true);
        preview.setScrollbarsShown(true);
        preview.setFont(Font(FontOptions(Font::getDefaultMonospacedFontName(), 13.f, Font::plain)));
        constexpr const char* names[] = { "Silence threshold (dBFS)", "Minimum gap (ms)", "Edge padding (ms)",
                                          "First MIDI note", "Semitones per slice", "Expected slices (0 = any)" };
        const int defaults[] = { -55, 180, 20, root, 1, 0 };
        const int mins[] = { -95, 25, 0, 0, 1, 0 };
        const int maxs[] = { -5, 5000, 500, 127, 12, 128 };
        for (int i = 0; i < 6; ++i)
        {
            addAndMakeVisible(labels[i]); addAndMakeVisible(fields[i]);
            labels[i].setText(names[i], dontSendNotification);
            fields[i].setTitle(names[i]);
            fields[i].setRange(mins[i], maxs[i], 1);
            fields[i].setSliderStyle(Slider::LinearHorizontal);
            fields[i].setTextBoxStyle(Slider::TextBoxRight, false, 55, 24);
            fields[i].setValue(defaults[i], dontSendNotification);
            fields[i].onValueChange = [this, i]
            {
                if (i < 3)
                {
                    detected.clear();
                    message.setText("Scan again after changing the silence settings.", dontSendNotification);
                }
                updatePreview();
            };
        }
        create.setEnabled(false);
        scan.onClick = [this] { startScan(); };
        create.onClick = [this]
        {
            if (!validMapping()) return;
            if (source.getSize() != bytes || source.getLastModificationTime() != modified)
            {
                message.setText("The recording changed. Reload it before splitting.", dontSendNotification);
                create.setEnabled(false);
                return;
            }
            const auto result = commit(detected, value(3), value(4));
            if (result.wasOk()) close();
            else message.setText(result.getErrorMessage(), dontSendNotification);
        };
        cancel.onClick = [this] { close(); };
        message.setText("Set the first note, then scan for gaps.", dontSendNotification);
        resized();
    }

    ~SilenceSplitPanel() override
    {
        stopTimer();
        cancelled.store(true);
        if (worker.joinable()) worker.join();
    }

    void resized() override
    {
        auto a = getLocalBounds().reduced(12);
        intro.setBounds(a.removeFromTop(48));
        for (auto i = 0; i < 6; i += 2)
        {
            auto row = a.removeFromTop(50);
            auto left = row.removeFromLeft(row.getWidth() / 2).withTrimmedRight(5);
            labels[i].setBounds(left.removeFromTop(20)); fields[i].setBounds(left);
            row.removeFromLeft(5);
            labels[i + 1].setBounds(row.removeFromTop(20)); fields[i + 1].setBounds(row);
        }
        auto actions = a.removeFromBottom(32);
        cancel.setBounds(actions.removeFromRight(85));
        actions.removeFromRight(8);
        create.setBounds(actions.removeFromRight(135));
        scan.setBounds(actions.removeFromLeft(120));
        message.setBounds(a.removeFromBottom(32));
        preview.setBounds(a.reduced(0, 3));
    }

#if STUDIO_SPATIAL_TESTS
    bool review()
    {
        fields[3].setValue(55, sendNotificationSync);
        fields[5].setValue(4, sendNotificationSync);
        scan.onClick();
        const auto timeout = Time::getMillisecondCounter() + 5000;
        while (worker.joinable() && Time::getMillisecondCounter() < timeout)
        { timerCallback(); MessageManager::getInstance()->runDispatchLoopUntil(5); }
        if (worker.joinable() || create.isEnabled() || detected.size() != 3) return false;
        fields[5].setValue(3, sendNotificationSync);
        return create.isEnabled();
    }
    void applyForReview() { create.onClick(); }
#endif
private:
    const File source;
    const int begin, end;
    const std::shared_ptr<const Sample> sample;
    const double sampleRate;
    const int64 bytes;
    const Time modified;
    Apply commit;
    Label intro, message;
    TextEditor preview;
    std::array<Label, 6> labels;
    std::array<Slider, 6> fields;
    TextButton scan { "Scan recording" }, create { "Create zones" }, cancel { "Cancel" };
    std::atomic<bool> cancelled { false }, done { false };
    std::thread worker;
    std::vector<slices::Range> detected, pending;
    String failure;
    int value(int n) const { return roundToInt(fields[n].getValue()); }
    bool validMapping() const
    {
        const int count = static_cast<int>(detected.size());
        return count >= 2 && (value(5) == 0 || value(5) == count)
            && value(3) + (count - 1) * value(4) <= 127;
    }
    void close()
    {
        cancelled.store(true);
        if (auto* w = findParentComponentOfClass<DialogWindow>()) w->exitModalState(0);
    }
    void updatePreview()
    {
        String summary;
        for (std::size_t i = 0; i < detected.size(); ++i)
        {
            const int midi = value(3) + static_cast<int>(i) * value(4);
            const auto& part = detected[i];
            summary += (midi <= 127 ? noteName(midi) + " (MIDI " + String(midi) + ")" : "Outside MIDI range")
                       + "    " + String(part.start / sampleRate, 3) + "–"
                       + String(part.end / sampleRate, 3) + " sec\n";
        }
        preview.setText(summary, false);
        preview.moveCaretToTop(false);
        create.setEnabled(!worker.joinable() && validMapping());
        if (detected.empty()) return;
        const int count = static_cast<int>(detected.size());
        const auto status = count < 2 ? "Fewer than two sounds. Try a shorter gap or lower threshold."
            : value(5) != 0 && value(5) != count ? "Slice count differs from expected. Check the gaps before mapping."
            : !validMapping() ? "The proposed notes extend beyond MIDI 127."
            : "Review the proposed notes. Starting pitch is assigned, not detected.";
        message.setText(String(count) + " found. " + status, dontSendNotification);
    }
    void startScan()
    {
        if (worker.joinable()) return;
        if (source.getSize() != bytes || source.getLastModificationTime() != modified)
        {
            message.setText("The recording changed. Reload it before splitting.", dontSendNotification);
            create.setEnabled(false);
            return;
        }
        detected.clear(); pending.clear(); failure.clear();
        updatePreview();
        scan.setEnabled(false);
        for (auto& field : fields) field.setEnabled(false);
        message.setText("Scanning the recording…", dontSendNotification);
        done.store(false);
        const auto threshold = Decibels::decibelsToGain(static_cast<float>(value(0)), -120.f);
        const int gap = roundToInt(sampleRate * value(1) / 1000.0);
        const int padding = roundToInt(sampleRate * value(2) / 1000.0);
        worker = std::thread([this, threshold, gap, padding]
        {
            try
            {
                AudioFormatManager formats; formats.registerBasicFormats();
                std::unique_ptr<AudioFormatReader> reader(formats.createReaderFor(source));
                if (!reader || reader->lengthInSamples < end || reader->sampleRate != sampleRate
                            || reader->numChannels == 0 || reader->numChannels > 2)
                    failure = "The file could not be read as the loaded mono or stereo recording.";
                else
                {
                    const int hop = jmax(1, roundToInt(sampleRate * .005));
                    const int blockSize = hop * 32;
                    AudioBuffer<float> buffer(static_cast<int>(reader->numChannels), blockSize);
                    slices::Detector detector(gap, roundToInt(sampleRate * .04), padding, threshold);
                    for (int pos = begin; pos < end && !cancelled.load() && !detector.tooMany;)
                    {
                        const int count = jmin(blockSize, end - pos);
                        if (!reader->read(&buffer, 0, count, pos, true, reader->numChannels > 1))
                        { failure = "Could not read the entire recording."; break; }
                        for (int offset = 0; offset < count; offset += hop)
                        {
                            const auto length = jmin(hop, count - offset);
                            float peak = 0.f;
                            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                                peak = jmax(peak, buffer.getMagnitude(channel, offset, length));
                            detector.feed(pos + offset, pos + offset + length, peak);
                        }
                        pos += count;
                    }
                    detector.finish(begin, end);
                    if (detector.tooMany) failure = "More than 128 sounds. Try a longer gap or scan a smaller region.";
                    else
                    {
                        // Warm the standard streaming cache off the message thread.
                        // A large set still uses the cache's existing bounded eviction policy.
                        if (failure.isEmpty() && sample->stream)
                            for (const auto& range : detector.found)
                                if (!cancelled.load() && !sample->stream->prime(range.start))
                                { failure = "Could not preload a slice from disk."; break; }
                        pending = std::move(detector.found);
                    }
                }
            }
            catch (...) { failure = "The recording scan could not finish."; }
            done.store(true);
        });
        startTimerHz(20);
    }
    void timerCallback() override
    {
        if (!done.load() || !worker.joinable()) return;
        stopTimer(); worker.join();
        scan.setEnabled(true);
        for (auto& field : fields) field.setEnabled(true);
        if (failure.isNotEmpty()) message.setText(failure, dontSendNotification);
        else
        {
            detected = std::move(pending);
            if (detected.empty()) message.setText("No sounds found. Try lowering the silence threshold.", dontSendNotification);
            updatePreview();
        }
    }
};

class EnvelopePlot final : public Component
{
public:
    explicit EnvelopePlot (Plugin& p, std::function<const SampleZone*()> selected) : plugin (p), selection (std::move (selected)) { setTitle ("Amplitude envelope"); }
    void paint (Graphics& g) override
    {
        auto area = getLocalBounds().toFloat();
        g.setColour (samplerColours::canvas);
        g.fillRoundedRectangle (area, 6);
        area = area.reduced (12, 9);
        for(int n=0;n<=4;++n){g.setColour(samplerColours::divider);g.drawHorizontalLine(roundToInt(area.getY()+area.getHeight()*n/4.f),area.getX(),area.getRight());}
        for(int n=1;n<8;++n){g.setColour(samplerColours::divider);g.drawVerticalLine(roundToInt(area.getX()+area.getWidth()*n/8.f),area.getY(),area.getBottom());}
        auto s = plugin.instrument().settings;
        if (const auto* entry = selection(); entry && entry->mapping.sfz.enabled)
        { const auto& f = entry->mapping.sfz; s.attack = f.attack; s.decay = f.decay; s.sustain = f.sustain; s.release = f.release; }
        const auto attack = 0.12f + 0.15f * std::sqrt (std::min (s.attack / 10, 1.0f));
        const auto decay = 0.11f + 0.14f * std::sqrt (std::min (s.decay / 10, 1.0f));
        const auto release = 0.12f + 0.15f * std::sqrt (std::min (s.release / 15, 1.0f));
        const auto x = [area] (float v) { return area.getX() + v * area.getWidth(); };
        const auto y = area.getBottom() - s.sustain * area.getHeight();
        Path path;
        path.startNewSubPath (area.getX(), area.getBottom());
        path.lineTo (x (attack), area.getY());
        path.lineTo (x (attack + decay), y);
        path.lineTo (x (1 - release), y);
        path.lineTo (area.getRight(), area.getBottom());
        auto fill = path;
        fill.closeSubPath();
        g.setColour (samplerColours::action.withAlpha (0.18f));
        g.fillPath (fill);
        g.setColour (samplerColours::action);
        g.strokePath (path, PathStrokeType (1.8f));
    }
private:
    Plugin& plugin;
    std::function<const SampleZone*()> selection;
};
}

Editor::Editor (Plugin& p, File library) : plugin (p), authoringLibrary (std::move (library))
{
    setLookAndFeel (&look);
    setName ("Studio Sampler");
    setTitle ("Studio Sampler instrument");
    addAndMakeVisible(viewBadge); viewBadge.setColour(Label::textColourId,samplerColours::action);
    limits.setSizeLimits (460, 320, 3840, 2160);
    limits.setMinimumOnscreenAmounts (0x10000, 30, 28, 30);
    for (Component* c : std::initializer_list<Component*> { &name, &preset, &loadPreset, &savePreset, &audition,
             &play, &basic, &build, &mapping, &groups, &loops, &advanced, &keyboard, &viewport, &cancelImport, &helpButton })
        addAndMakeVisible (*c);

    viewport.setViewedComponent (&body, false);
    viewport.setTitle ("Sampler controls");
    viewport.setScrollBarsShown (true, false);
    for (Component* c : std::initializer_list<Component*> { &filename, &status, &meter, &samples, &mode, &pedalBehavior, &pedalBehaviorLabel,
             &loopEnabled, &display, &load, &locate, &remove, &envelope, &groupList, &groupName, &addGroup, &copyGroup, &importArticulation, &deleteGroup, &moveGroup, &groupRows, &duplicate, &undo, &redo, &editMapping, &groupMute, &groupSolo, &releaseTrigger, &triggerMode, &triggerChannel, &triggerLabel, &channelLabel, &playView, &analyzePitch, &playSummary, &playHelp, &articulationLabel, &soundScope, &articulationChoice, &applyArticulation, &createInstrument, &findMissing })
        body.addAndMakeVisible (*c);

    body.addAndMakeVisible(fxRackButton);
    body.addAndMakeVisible(designButton);
    designButton.setTooltip("Design a custom Play panel and pin its controls to Studio.");
    designButton.onClick=[this]{ showInstrumentDesign(); };
    body.addAndMakeVisible(standardPlayButton);
    standardPlayButton.onClick=[this]{ standardPlay=!standardPlay; refresh(); };

    fxRackButton.setTooltip("Open the instrument’s Samples, Obsidian and Output effects lanes.");
    fxRackButton.onClick=[this]{ showFxRack(); };
    auto* plot = owned.add (new EnvelopePlot (p, [this] { return zone(); }));
    envelope.addAndMakeVisible (*plot);
    envelope.setInterceptsMouseClicks (false, false);
    for (auto* label : { &name, &preset, &filename, &status, &meter })
    {
        label->setBorderSize (BorderSize<int>());
        label->setMinimumHorizontalScale (1);
        label->setColour (Label::textColourId, label == &name ? samplerColours::text : samplerColours::secondary);
    }
    name.setEditable (false, true);
    name.setTooltip ("Double-click to rename the instrument");
    name.setTitle ("Instrument name");
    name.onTextChange = [this] { plugin.rename (name.getText()); };

    for (auto* button : { &loadPreset, &savePreset, &play, &basic, &build, &mapping, &groups, &loops, &advanced,
                          &load, &locate, &remove, &audition })
    {
        button->setTitle (button->getButtonText());
        button->setColour (TextButton::buttonColourId, samplerColours::control);
        button->setColour (TextButton::buttonOnColourId, samplerColours::selected);
        button->setWantsKeyboardFocus (true);
    }
    for (auto* b : { &groups, &duplicate, &undo, &redo, &addGroup, &copyGroup, &importArticulation, &deleteGroup, &moveGroup })
    { b->setTitle (b->getButtonText()); b->setTooltip (b->getButtonText()); }
    moveGroup.setTooltip ("Move the selected zone(s) into the group selected in the list. Group membership does not mute layers.");
    deleteGroup.setTooltip ("Delete this organizational group and move its zones into a remaining group.");
    importArticulation.setTooltip("Add a programmed articulation from another .studiosampler preset.");
    importArticulation.onClick = [this] { chooseArticulationSource(); };
    copyGroup.setTooltip ("Duplicate this group's zones, sharing decoded samples without editing recordings.");
    undo.setTooltip ("Undo the last project edit, including sampler mapping changes.");
    redo.setTooltip ("Redo the last undone project edit.");
    cancelImport.setVisible (false);
    cancelImport.onClick = [this] { if (importTask) importTask->cancelled.store (true); };
    editMapping.onClick = [this] { setPage (Page::mapping); };
    editMapping.setTooltip ("Build the instrument: import recordings, assign notes and create velocity layers.");
    groupMute.setTooltip ("Silence this group, including selected-zone audition.");
    groupSolo.setTooltip ("Hear only soloed groups. Switching rules still apply.");
    releaseTrigger.setTooltip ("Play this group's samples once at note release or sustain-pedal lift. Uses the articulation selected when the note began.");
    triggerMode.addItem ("Normal notes", 1); triggerMode.addItem ("Keyswitch note", 2); triggerMode.addItem ("MIDI CC range", 3);
    triggerLabel.setText ("Group plays when", dontSendNotification);
    channelLabel.setText ("Receiving channel", dontSendNotification);
    triggerChannel.addItem ("Any channel", 1);
    for (int ch = 1; ch <= 16; ++ch) triggerChannel.addItem ("Channel " + String (ch), ch + 1);
    triggerMode.onChange = [this] { if (! updating) editGroup ([this] (Group& g) { g.trigger = static_cast<GroupTrigger> (triggerMode.getSelectedId() - 1); }); };
    triggerChannel.onChange = [this] { if (! updating) editGroup ([this] (Group& g) { g.channel = triggerChannel.getSelectedId() - 1; }); };
    groupMute.onClick = [this] { editGroup ([this] (Group& g) { g.mute = groupMute.getToggleState(); }); };
    groupSolo.onClick = [this] { editGroup ([this] (Group& g) { g.solo = groupSolo.getToggleState(); }); };
    releaseTrigger.onClick = [this] { editGroup ([this] (Group& g) { g.releaseTrigger = releaseTrigger.getToggleState(); }); };
    playView.setTooltip ("Audition the visible waveform region once, without changing sample boundaries or loops.");
    playView.onClick = [this]
    {
        if (auditionNote >= 0) { playAudition(); return; }
        if (const auto* z = zone(); z && z->mapping.sample)
        {
            const int frames = z->mapping.sample->frameCount();
            const int visible = jmax (2, roundToInt (frames / waveZoom));
            const int first = roundToInt ((frames - visible) * waveOffset);
            plugin.previewRange (selection, first, first + visible);
            auditionNote = z->mapping.root; clearAudition = false; audition.setButtonText ("Stop");
        }
    };
    analyzePitch.setColour(TextButton::buttonColourId,samplerColours::action);
    analyzePitch.setTitle ("Analyze pitch of the selected sample");
    analyzePitch.setTooltip ("Measure pitch in the visible part of the selected sample without changing the recording.");
    analyzePitch.onClick = [this] { analyzeSelectedPitch(); };
    load.setColour (TextButton::buttonColourId, samplerColours::action);
    load.setColour (TextButton::textColourOffId, samplerColours::text);
    loadPreset.onClick = [this] {
        PopupMenu menu;
        menu.addItem(1,"Open instrument or ACP sample layers...");
        menu.addItem(2,"Import Alchemy Library...");
        menu.addSeparator();
        menu.addItem(3,"Add Articulation...", !chooser && !importTask && !importReview);
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&loadPreset),[safe=SafePointer<Editor>(this)](int id){
            if(!safe)return;
            if(id==1)safe->choose(true,false,false);
            if(id==2)alchemy::showImporter();
            if(id==3)safe->chooseArticulationSource();
        });
    };
    loadPreset.setTooltip ("Open an instrument, import a library, or add an articulation to the current instrument.");
    savePreset.onClick = [this] { choose (true, true, false); };
    helpButton.onClick=[this]{showContextHelp();};
    helpButton.setTitle("Help for the current sampler page");
    helpButton.setTooltip("Explain the current page and its controls.");
    findMissing.setTitle("Locate the first unavailable recording");
    findMissing.setTooltip("Choose the original audio file to restore a missing recording without changing its mapping.");
    findMissing.onClick=[this]
    {
        const auto& zones=plugin.instrument().zones;
        auto missing=std::find_if(zones.begin(),zones.end(),[](const auto& z){return !z.mapping.sample;});
        if(missing==zones.end())return;
        selectZone(static_cast<int>(missing-zones.begin()));
        choose(false,false,true);
    };
    createInstrument.onClick = [this] { openGuidedBuilder(); };
    createInstrument.setTooltip ("Create a playable instrument from your recordings with guided mapping.");
    play.onClick = [this] { setPage (Page::perform); };
    basic.onClick = [this] { setPage (Page::basic); };
    build.onClick = [this] { setPage (lastBuildPage); };
    play.setTooltip ("Play the complete instrument with its configured articulations.");
    basic.setTooltip ("Adjust instrument volume, tuning and amplitude envelope.");
    build.setTooltip ("Edit individual recordings, keyboard mapping, groups and loops.");
    loadPreset.setButtonText ("Open");
    loadPreset.setTitle ("Open instrument");
    savePreset.setButtonText (authoringLibrary == File() ? "Save" : "Save to Studio");
    savePreset.setTitle ("Save instrument");
    if (authoringLibrary != File())
        savePreset.setTooltip ("Save a native preset in Studio’s Imported Instruments folder. Recordings stay where they are.");
    articulationLabel.setText ("Articulation", dontSendNotification);
    articulationChoice.setTextWhenNothingSelected ("No articulation selected");
    articulationChoice.setTitle ("Available instrument articulations");
    articulationChoice.onChange = [this] { applyArticulation.setEnabled (articulationChoice.getSelectedId() > 0); };
    applyArticulation.setTooltip ("Send the selected instrument's actual keyswitch or MIDI controller message.");
    applyArticulation.onClick = [this]
    {
        const int i = articulationChoice.getSelectedId() - 1;
        if (! isPositiveAndBelow (i, static_cast<int> (playableArticulations.size()))) return;
        if (plugin.sendArticulation (playableArticulations[static_cast<std::size_t> (i)]))
            setStatus ("Sent: " + playableArticulations[static_cast<std::size_t> (i)].name);
        else setStatus ("Articulation unavailable. Check the instrument mapping.");
    };
    for (auto* l : { &playSummary, &playHelp, &soundScope, &articulationLabel })
    {
        l->setColour (Label::textColourId, samplerColours::secondary);
        l->setMinimumHorizontalScale (1.0f);
        l->setBorderSize (BorderSize<int>());
    }
    groups.onClick = [this] { setPage (Page::groups); };
    undo.onClick = [this] { plugin.undoMapping (false); refresh(); };
    redo.onClick = [this] { plugin.undoMapping (true); refresh(); };
    duplicate.onClick = [this]
    {
        auto next = plugin.instrument();
        auto chosen = selectedZones; if (chosen.empty()) chosen.insert (selection);
        if (next.zones.size() + chosen.size() > maxZones) { setStatus ("Zone limit reached (" + String(maxZones) + ")."); return; }
        for (int i : chosen) if (isPositiveAndBelow (i, static_cast<int> (plugin.instrument().zones.size()))) next.zones.push_back (plugin.instrument().zones[static_cast<std::size_t> (i)]);
        plugin.commitImport (std::move (next)); refresh();
    };
    addGroup.onClick = [this]
    {
        auto list = plugin.instrument().groups;
        for (int id = 0; id < maxGroups; ++id)
            if (std::none_of (list.begin(), list.end(), [id] (auto& g) { return g.id == id; }))
            { list.push_back ({ id, "New group" }); plugin.editGroups (list); refresh(); groupList.setSelectedId (id + 1); return; }
        setStatus ("Group limit reached (16).");
    };
    copyGroup.onClick = [this]
    {
        auto next = plugin.instrument(); const int original = groupList.getSelectedId() - 1;
        for (int id = 0; id < maxGroups; ++id)
            if (std::none_of (next.groups.begin(), next.groups.end(), [id] (auto& g) { return g.id == id; }))
            {
                std::vector<SampleZone> copies;
                for (auto z : next.zones) if (z.folder == original) { z.folder = id; copies.push_back (z); }
                if (next.zones.size() + copies.size() > maxZones) { setStatus ("Zone limit reached (" + String(maxZones) + ")."); return; }
                auto copied = *std::find_if (next.groups.begin(), next.groups.end(), [original] (const auto& g) { return g.id == original; });
                copied.id = id; copied.playback.id = id; copied.name += " copy"; next.groups.push_back (copied);
                next.zones.insert (next.zones.end(), copies.begin(), copies.end());
                plugin.commitImport (std::move (next)); refresh(); return;
            }
        setStatus ("Group limit reached (16).");
    };
    deleteGroup.onClick = [this]
    {
        auto list = plugin.instrument().groups;
        if (list.size() <= 1) { setStatus ("Keep at least one group."); return; }
        std::erase_if (list, [this] (auto& g) { return g.id == groupList.getSelectedId() - 1; });
        plugin.editGroups (list); refresh();
    };
    moveGroup.onClick = [this]
    {
        auto next = plugin.instrument(); auto chosen = selectedZones; if (chosen.empty()) chosen.insert (selection);
        for (int i : chosen) if (isPositiveAndBelow (i, static_cast<int> (next.zones.size()))) next.zones[static_cast<std::size_t> (i)].folder = groupList.getSelectedId() - 1;
        plugin.commitImport (std::move (next)); refresh();
    };
    groupName.setEditable (false, true);
    groupName.setTooltip ("Double-click to rename this organizational group. Round robin is configured independently.");
    groupList.onChange = [this]
    {
        for (const auto& g : plugin.instrument().groups)
            if (g.id == groupList.getSelectedId() - 1) groupName.setText (g.name, dontSendNotification);
        if (! updating) refresh();
    };
    groupName.onTextChange = [this]
    {
        if (updating) return;
        auto list = plugin.instrument().groups;
        for (auto& g : list) if (g.id == groupList.getSelectedId() - 1) g.name = groupName.getText().trim().substring (0, 120);
        plugin.editGroups (list);
    };
    mapping.onClick = [this] { setPage (Page::mapping); };
    loops.onClick = [this] { setPage (Page::loops); };
    advanced.onClick = [this] { setPage (Page::advanced); };
    load.onClick = [this] { choose (false, false, false); };
    locate.onClick = [this] { choose (false, false, true); };
    remove.onClick = [this]
    {
        auto next = plugin.instrument(); auto chosen = selectedZones; if (chosen.empty()) chosen.insert (selection);
        for (auto i = chosen.rbegin(); i != chosen.rend(); ++i) if (isPositiveAndBelow (*i, static_cast<int> (next.zones.size()))) next.zones.erase (next.zones.begin() + *i);
        selectedZones.clear(); plugin.commitImport (std::move (next)); refresh();
    };
    audition.onClick = [this] { playAudition(); };

    for (Component* c : std::initializer_list<Component*> { &sampleListTitle, &sampleListCount, &controllerToolsTitle,
             &sampleFilter, &selectMatches, &sampleRows, &splitSilence })
        body.addAndMakeVisible(*c);
    sampleListTitle.setText("SAMPLES", dontSendNotification);
    for (Component* c : std::initializer_list<Component*> { &keyTitle, &velocityTitle, &fadeDirection, &fadeGraph, &listDivider }) body.addAndMakeVisible(*c);
    for (Component* c : std::initializer_list<Component*> { &splitMap, &waveDivider, &trimTitle, &loopTitle, &pitchTitle }) body.addAndMakeVisible(*c);
    for (Component* c : std::initializer_list<Component*> { &eqGraph, &envelopeTitle, &eqTitle, &outputTitle, &articulationTitle, &soundArticulations }) body.addAndMakeVisible(*c);
    envelopeTitle.setText("AMP ENVELOPE", dontSendNotification); eqTitle.setText("EQ - ONE BAND", dontSendNotification); outputTitle.setText("OUTPUT", dontSendNotification);
    articulationTitle.setText("ARTICULATIONS",dontSendNotification);
    trimTitle.setText("TRIM - FRAMES", dontSendNotification);
    loopTitle.setText("LOOP - FRAMES", dontSendNotification);
    pitchTitle.setText("PITCH", dontSendNotification);
    keyTitle.setText("KEY RANGE", dontSendNotification);
    velocityTitle.setText("VELOCITY / GAIN - NOTE-ON", dontSendNotification);
    fadeDirection.addItem("Fade in", 1); fadeDirection.addItem("Fade out", 2);
    fadeDirection.onChange = [this] { if (!updating && fadeDirection.getSelectedId() > 0) {
        crossfadeDirection.slider.setValue(fadeDirection.getSelectedId() - 1, dontSendNotification);
        if (crossfadeDirection.slider.onValueChange) crossfadeDirection.slider.onValueChange();
    } };
    controllerToolsTitle.setText("CONTROLLER FADES", dontSendNotification);
    splitSilence.setTitle("Split selected recording by silence");
    splitSilence.setTooltip("Scan one selected WAV or AIFF and preview playable zones without changing the recording.");
    splitSilence.onClick = [this] { openSilenceSplit(); };
    sampleFilter.setTitle("Filter sample filenames");
    sampleFilter.setTextToShowWhenEmpty("Filter by name", samplerColours::secondary);
    sampleFilter.setTooltip("Filter sample filenames, for example LGFF. Filtering alone does not change which zones are selected.");
    sampleFilter.onTextChange = [this] { refreshSampleRows(); };
    sampleRows.setTitle("Sample zones");
    sampleRows.setMultipleSelectionEnabled(true);
    sampleRows.setColour(ListBox::backgroundColourId, samplerColours::panel);
    selectMatches.setTooltip("Replace the current selection with all visible samples matching the filter.");
    selectMatches.onClick = [this] { selectMatchingSamples(); };

    samples.setTitle ("Sample zones");
    samples.setTextWhenNothingSelected ("Choose a sample zone");
    samples.onChange = [this] { if (! updating) selectZone (samples.getSelectedItemIndex()); };
    mode.setTitle ("Playback mode");
    mode.addItem ("Sustained", 1);
    mode.addItem ("One-shot", 2);
    pedalBehaviorLabel.setText ("Pedal / layer behavior", dontSendNotification);
    pedalBehavior.setTitle ("Instrument pedal behavior");
    pedalBehavior.setTooltip ("Native piano preserves strikes under sustain. Live controller layers switch simple sustained CC-gated groups on held keys; sustain is disabled and complex groups retain note-on selection. Changing either special mode clears active notes. Neither is an automatic Garritan translation.");
    pedalBehavior.addItem ("Standard sustain", 1);
    pedalBehavior.addItem ("Sustain disabled", 2);
    pedalBehavior.addItem ("Orchestral legato", 3);
    pedalBehavior.addItem ("Native piano", 4);
    pedalBehavior.addItem ("Live controller layers", 5);
    pedalBehavior.onChange = [this]
    {
        const auto id=pedalBehavior.getSelectedId();
        if(updating||id<1||id>5)return;
        auto settings=plugin.instrument().settings;
        settings.pedalMode=static_cast<PedalMode>(id-1);
        plugin.editSettings(settings);
        refresh();
    };
    loopEnabled.setTitle ("Enable sample loop");
    loopEnabled.setTooltip ("Sustained playback repeats the marked range while the note plays.");
    const auto setSetting = [this] (auto member, double factor = 1.0)
    {
        return [this, member, factor] (double value)
        {
            auto settings = plugin.instrument().settings;
            using Value = std::remove_reference_t<decltype (settings.*member)>;
            settings.*member = static_cast<Value> (value * factor);
            plugin.editSettings (settings);
            envelope.repaint();
        };
    };
    const auto setEnvelope = [this, setSetting] (float Settings::* native, float SfzRegion::* imported, double factor)
    {
        return [this, setSetting, native, imported, factor] (double value)
        {
            if (const auto* entry = zone(); entry && entry->mapping.sfz.enabled)
            {
                auto z = entry->mapping;
                z.sfz.*imported = static_cast<float> (value * factor);
                plugin.editZone (selection, z);
                envelope.repaint();
            }
            else setSetting (native, factor) (value);
        };
    };
    setup (attack, "Attack", 0, 10000, 1, " ms", setEnvelope (&Settings::attack, &SfzRegion::attack, .001), true);
    setup (decay, "Decay", 0, 10000, 1, " ms", setEnvelope (&Settings::decay, &SfzRegion::decay, .001), true);
    setup (sustain, "Sustain", 0, 100, 1, " %", setEnvelope (&Settings::sustain, &SfzRegion::sustain, .01), true);
    setup (release, "Release", 0, 15000, 1, " ms", setEnvelope (&Settings::release, &SfzRegion::release, .001), true);
    attack.slider.setSkewFactorFromMidPoint (80);
    decay.slider.setSkewFactorFromMidPoint (200);
    release.slider.setSkewFactorFromMidPoint (250);
    setup (pianoVolume, "Release volume", 0, 100, 1, "%", setSetting (&Settings::pianoReleaseVolume, 1.27));
    setup (pianoDecay, "Release decay", 0, 100, 1, "%", setSetting (&Settings::pianoReleaseDecay, 1.27));
    const auto onPianoMacro = [this] (float Settings::* member, double midpoint, double scale)
    {
        return [this, member, midpoint, scale] (double value)
        {
            auto settings = plugin.instrument().settings;
            settings.*member = static_cast<float> (63.5 + (value - midpoint) * scale);
            plugin.editSettings (settings);
        };
    };
    setup (pianoCrossfade, "Release crossfade", -100, 100, 1, "%", onPianoMacro (&Settings::pianoCrossfade, 0, .635));
    setup (pianoRange, "Dynamic range", 67, 133, 1, "%", onPianoMacro (&Settings::pianoDynamicRange, 100, 127. / 66.));
    pianoDecay.slider.setTooltip ("Changes the decay of the recorded damper-release layer using the source instrument curve.");
    pianoRange.slider.setTooltip ("Scales the original velocity-to-volume curve while retaining the recorded velocity layers.");
    setup (gain, "Volume", -60, 12, 0.1, " dB", setSetting (&Settings::gainDb));
    setup (tune, "Tune", -24, 24, 0.1, " st", setSetting (&Settings::semitones));
    setup (eqFrequency, "Frequency", 20, 18000, 1, " Hz", setSetting (&Settings::eqHz), true);
    eqFrequency.slider.setSkewFactorFromMidPoint(1000);
    setup (eqGain, "Gain", -18, 18, .1, " dB", setSetting (&Settings::eqDb), true);
    setup (eqWidth, "Q", .2, 10, .01, {}, setSetting (&Settings::eqQ), true);
    setup (velocityVolume, "Velocity → Volume Amount", 0, 100, 1, "%", setSetting (&Settings::velocityVolumeAmount));
    setup (modWheelVolume, "Mod Wheel → Volume Depth", 0, Settings::maxModWheelDepthDb, 1, " dB", setSetting (&Settings::modWheelDepthDb));
    modWheelVolume.slider.setTooltip ("CC1 lowers sample volume by this amount with the wheel down. Wheel up is unchanged; 0 dB is off. CC fades still control the sample blend.");
    velocityVolume.slider.setTooltip ("0% removes strike-velocity gain. Note-on ranges, layer fades and MIDI CC modulation still work.");
    body.addAndMakeVisible(synthLayerTitle);
    body.addAndMakeVisible(synthSound);
    synthLayerTitle.setText("Obsidian synth layer", dontSendNotification);
    synthLayerTitle.setColour(Label::textColourId,samplerColours::text);
    synthSound.setTitle("Obsidian synth layer");
    synthSound.addItem("Off • samples only", 1);
    for (int i=0;i<obsidian::factoryPresetCount();++i)
        synthSound.addItem(obsidian::factoryPreset(i)["preset"]["name"].toString(),i+2);
    synthSound.onChange=[this]
    {
        if (updating || synthSound.getSelectedId()<1) return;
        auto h=plugin.instrument().hybrid;
        h.factoryId=synthSound.getSelectedId()==1 ? String()
            : obsidian::factoryPreset(synthSound.getSelectedId()-2)["factoryID"].toString();
        const auto result=plugin.editHybrid(h);
        refresh();
        if (result.failed()) setStatus(result.getErrorMessage());
    };
    const auto editSynth=[this](auto edit)
    {
        return [this,edit](double x)
        {
            auto h=plugin.instrument().hybrid;
            edit(h,x);
            const auto result=plugin.editHybrid(h);
            if (result.failed()) setStatus(result.getErrorMessage());
        };
    };
    const auto editMix=[this](float LayerMix::*field, double scale)
    {
        return [this,field,scale](double value)
        {
            auto mix = plugin.instrument().mix;
            mix.*field = static_cast<float>(value * scale);
            const auto result = plugin.editLayerMix(mix);
            if (result.failed()) setStatus(result.getErrorMessage());
        };
    };
    setup(samplesLevel,"Samples level",-60,12,.1," dB",editMix(&LayerMix::samplesLevelDb,1.0));
    setup(samplesPan,"Samples pan",-100,100,1,"%",editMix(&LayerMix::samplesPan,.01));
    setup(synthLevel,"Obsidian level",-60,0,.1," dB",editSynth([](HybridLayer& h,double x){h.levelDb=float(x);}));
    setup(synthPan,"Obsidian pan",-100,100,1,"%",editMix(&LayerMix::synthPan,.01));
    setup(masterPan,"Output pan",-100,100,1,"%",editMix(&LayerMix::masterPan,.01));
    for (auto* pan : { &samplesPan, &synthPan, &masterPan })
    {
        pan->slider.setDoubleClickReturnValue(true,0);
        pan->slider.setTooltip("Stereo balance: negative is left, zero is centre, positive is right.");
    }
    setup(synthLow,"Lowest MIDI note",0,127,1,{},editSynth([](HybridLayer& h,double x){h.low=jmin(h.high,int(x));}));
    setup(synthHigh,"Highest MIDI note",0,127,1,{},editSynth([](HybridLayer& h,double x){h.high=jmax(h.low,int(x));}));
    setup(synthCC,"Fade-in CC (-1 = off)",-1,127,1,{},editSynth([](HybridLayer& h,double x){h.cc=int(x);}));
    setup(synthSwitch,"Keyswitch (-1 = all)",-1,127,1,{},editSynth([](HybridLayer& h,double x){h.keyswitch=int(x);}));
    synthCC.slider.setTooltip("MIDI CC for held-note synth gain; 1 is the mod wheel. -1 disables the fade.");
    synthSwitch.slider.setTooltip("Authored MIDI keyswitch note. -1 keeps the synth available across articulations.");
    setup (voices, "Maximum voices", 1, maxVoices, 1, {}, setSetting (&Settings::polyphony));
    setup (bend, "Pitch-bend range", 0, 24, 1, " st", setSetting (&Settings::bendRange));
    setup (sourceOffset, "Source Offset", -1, 127, 1, {}, setSetting (&Settings::sourceOffsetOverride));
    sourceOffset.slider.textFromValueFunction=[](double n){return n<0?String("Source"):String(roundToInt(n));};
    sourceOffset.slider.valueFromTextFunction=[](const String& t){return t.trim().equalsIgnoreCase("Source")?-1.0:t.getDoubleValue();};
    sourceOffset.slider.setTooltip("GPO5 Offset control (0–127). Source restores each region's original or review default. Changes apply to new notes.");

    const auto editZone = [this] (auto change)
    {
        return [this, change] (double value)
        {
            batchEdit (change, value);
        };
    };
    setup (mapZoom, "Map zoom", 1, 8, 1, " x", [this] (double n) { mapScale = n; display.repaint(); });
    setup (mapPosition, "Map position", 0, 100, 1, " %", [this] (double n) { mapOffset = n / 100; display.repaint(); });
    setup (keySwitch, "Keyswitch (C4 = 60)", 0, 127, 1, {}, [this] (double n) { editGroup ([n] (Group& g) { g.key = roundToInt (n); }); });
    keySwitch.slider.textFromValueFunction = [] (double n) { return noteName (roundToInt (n)); };
    setup (ccNumber, "Controller number", 0, 119, 1, {}, [this] (double n) { editGroup ([n] (Group& g) { g.controller = roundToInt (n); }); });
    setup (ccLow, "Lowest CC value", 0, 127, 1, {}, [this] (double n) { editGroup ([n] (Group& g) { g.ccLow = jmin (g.ccHigh, roundToInt (n)); }); });
    setup (ccHigh, "Highest CC value", 0, 127, 1, {}, [this] (double n) { editGroup ([n] (Group& g) { g.ccHigh = jmax (g.ccLow, roundToInt (n)); }); });
    setup (fadeIn, "Velocity fade in", 0, 127, 1, " steps", editZone ([] (Zone& z, double n) { z.fadeIn = roundToInt (n); }));
    setup (fadeOut, "Velocity fade out", 0, 127, 1, " steps", editZone ([] (Zone& z, double n) { z.fadeOut = roundToInt (n); }));
    fadeIn.slider.setTooltip ("Fade in over this many velocity steps from the lowest velocity. Overlap adjacent zones to crossfade.");
    fadeOut.slider.setTooltip ("Fade out towards the highest velocity. Example: soft 1-95 / fade out 32, loud 64-127 / fade in 32.");
    body.addAndMakeVisible(crossfadeSlotLabel);
    body.addAndMakeVisible(crossfadeSlot);
    crossfadeSlotLabel.setText("Controller fade slot", dontSendNotification);
    crossfadeSlot.setTitle("Controller fade slot");
    crossfadeSlot.setTooltip("Each zone can use eight fades. Assign a CC to activate this slot; choose Off to remove it.");
    for (int slot = 1; slot <= maxControllerFades; ++slot) crossfadeSlot.addItem("Fade " + String(slot) + ": Off", slot);
    crossfadeSlot.setSelectedId(1, dontSendNotification);
    crossfadeSlot.onChange = [this] { refresh(); };
    const auto editFade = [this, &editZone](auto change)
    {
        return editZone([this, change](Zone& zone, double value) { change(zone.controllerFades[selectedCrossfadeSlot()], value); });
    };
    body.addAndMakeVisible(crossfadeCCLabel);
    body.addAndMakeVisible(crossfadeCC);
    crossfadeCCLabel.setText("Crossfade CC", dontSendNotification);
    crossfadeCC.setTitle("Crossfade CC");
    crossfadeCC.setTooltip("Choose a MIDI controller by name and number. For the mod wheel, choose CC1.");
    crossfadeCC.addItem("Off", 1);
    for (int cc = 0; cc < 128; ++cc)
    {
        if (cc == 0) crossfadeCC.addSectionHeading("Performance and general controls");
        if (cc == 32) crossfadeCC.addSectionHeading("Fine controls (LSB)");
        if (cc == 64) crossfadeCC.addSectionHeading("Pedals, sound and effects");
        if (cc == 96) crossfadeCC.addSectionHeading("Data and assignable controls");
        if (cc == 120) crossfadeCC.addSectionHeading("Channel mode (special use)");
        crossfadeCC.addItem(crossfadeControllerLabel(cc), cc + 2);
    }
    crossfadeCC.setSelectedId(1, dontSendNotification);
    crossfadeCC.onChange = [this]
    {
        if (updating || crossfadeCC.getSelectedId() < 1) return;
        const auto slot = selectedCrossfadeSlot();
        const int cc = crossfadeCC.getSelectedId() - 2;
        batchEdit([slot, cc] (Zone& z, double) {
            auto& fade = z.controllerFades[slot];
            if (cc < 0) fade = {};
            else fade.number = cc;
        }, 0);
    };
    setup (crossfadeDirection, "CC fade direction", 0, 1, 1, {}, editFade ([] (ControllerCrossfade& f, double n) { f.falling = n > .5; }));
    crossfadeDirection.slider.textFromValueFunction = [] (double n) { return n > .5 ? String("Fade out") : String("Fade in"); };
    crossfadeDirection.slider.valueFromTextFunction = [] (const String& t) { return t.trim().equalsIgnoreCase("Fade out") ? 1.0 : t.getDoubleValue(); };
    setup (crossfadeLow, "CC fade starts", 0, 126, 1, {}, editFade ([] (ControllerCrossfade& f, double n) { f.low = jmin(roundToInt(n), f.high - 1); }));
    setup (crossfadeHigh, "CC fade ends", 1, 127, 1, {}, editFade ([] (ControllerCrossfade& f, double n) { f.high = jmax(roundToInt(n), f.low + 1); }));
    setup (loopFade, "Loop crossfade (frames)", -1, 1000000, 1, {}, editZone ([] (Zone& z, double n) { z.loopCrossfade = roundToInt (n); }));
    loopFade.slider.textFromValueFunction = [] (double n) { return n < 0 ? String ("Legacy 64") : String (roundToInt (n)); };
    loopFade.slider.setTooltip ("Blend the loop tail with its beginning. Zero disables smoothing; Legacy preserves old presets. Limited to a quarter of the loop length.");
    setup (root, "Root note", 0, 127, 1, {}, editZone ([] (Zone& z, double n) { z.root = roundToInt (n); }));
    setup (low, "Lowest key", 0, 127, 1, {}, editZone ([] (Zone& z, double n) { z.low = jmin (z.high, roundToInt (n)); }));
    setup (high, "Highest key", 0, 127, 1, {}, editZone ([] (Zone& z, double n) { z.high = jmax (z.low, roundToInt (n)); }));
    setup (soft, "Min velocity", 1, 127, 1, {}, editZone ([] (Zone& z, double n) { z.soft = jmin (z.hard, roundToInt (n)); }));
    setup (hard, "Max velocity", 1, 127, 1, {}, editZone ([] (Zone& z, double n) { z.hard = jmax (z.soft, roundToInt (n)); }));
    setup (zoneGain, "Zone gain", -60, 12, 0.1, " dB", editZone ([] (Zone& z, double n) { z.gainDb = static_cast<float> (n); }));
    setup (cents, "Fine tune", -100, 100, 1, " ct", editZone ([] (Zone& z, double n) { z.cents = static_cast<float> (n); }));
    setup (group, "Round-robin group", 0, maxSequences, 1, {}, editZone ([] (Zone& z, double n) { z.group = roundToInt (n); }));
    group.slider.setTooltip ("Zones in a nonzero group take turns when their key and velocity ranges overlap.");
    for(auto* c:{&root,&low,&high,&keySwitch})useMusicalNotes(c->slider);
    // Keep exact mapping and trim values editable; use +/- for discrete steps.
    for (auto* c : { &root, &low, &high, &soft, &hard, &fadeIn, &fadeOut, &crossfadeDirection,
                     &crossfadeLow, &crossfadeHigh, &keySwitch, &ccNumber, &ccLow, &ccHigh,
                     &sampleStart, &sampleEnd, &loopStart, &loopEnd, &loopFade, &voices, &bend, &cents, &group, &sourceOffset })
    {
        c->slider.setSliderStyle (Slider::IncDecButtons);
        c->slider.setIncDecButtonsMode (Slider::incDecButtonsNotDraggable);
        c->slider.setTextBoxStyle (Slider::TextBoxLeft, false, 92, 22);
    }
    mapZoom.label.setText("Zoom",dontSendNotification); mapPosition.label.setText("Pan",dontSendNotification);
    low.label.setText("Low", dontSendNotification); high.label.setText("High", dontSendNotification);
    soft.label.setText("Low", dontSendNotification); hard.label.setText("High", dontSendNotification);
    fadeIn.label.setText("Fade in", dontSendNotification); fadeOut.label.setText("Fade out", dontSendNotification);
    crossfadeLow.label.setText("Start", dontSendNotification); crossfadeHigh.label.setText("End", dontSendNotification);
    root.slider.setTooltip ("The key that plays this sample at its original pitch. Type a note name, such as C4, or MIDI number 60.");
    soft.slider.setTooltip ("Quietest MIDI velocity that triggers this sample zone.");
    hard.slider.setTooltip ("Loudest MIDI velocity that triggers this sample zone.");
    setup (zoom, "Waveform zoom", 1, 16, 1, " x", [this] (double n) { waveZoom = n; display.repaint(); });
    setup (position, "Waveform position", 0, 100, 1, " %", [this] (double n) { waveOffset = n / 100; display.repaint(); });
    setup (sampleStart, "Sample start (frame)", 0, 1, 1, {}, editZone ([] (Zone& z, double n)
    { z.start = jlimit (0, (z.end ? z.end : z.sample->frameCount()) - 2, roundToInt (n)); }));
    setup (sampleEnd, "Sample end (frame)", 0, 1, 1, {}, editZone ([] (Zone& z, double n)
    { z.end = jmax (z.start + 2, roundToInt (n)); }));
    setup (loopStart, "Loop start (frame)", 0, 1, 1, {}, editZone ([] (Zone& z, double n) { z.loopStart = jlimit (0, jmax (0, z.loopEnd - 2), roundToInt (n)); }));
    setup (loopEnd, "Loop end (frame)", 0, 1, 1, {}, editZone ([] (Zone& z, double n) { z.loopEnd = jmax (z.loopStart + 2, roundToInt (n)); }));
    for (auto* control : { &root, &low, &high, &keySwitch })
    {
        control->slider.textFromValueFunction = [] (double value) { return noteName (roundToInt (value)); };
        control->slider.valueFromTextFunction = [] (const String& text)
        {
            for (int i = 0; i < 128; ++i)
                if (noteName (i).equalsIgnoreCase (text.trim())) return static_cast<double> (i);
            return jlimit (0.0, 127.0, text.getDoubleValue());
        };
        control->slider.updateText();
    }
    mode.onChange = [this, set = editZone ([] (Zone& z, double v) { z.oneShot = v != 0; })]
    {
        if (! updating) set (mode.getSelectedId() == 2);
    };
    loopEnabled.onClick = [this, set = editZone ([] (Zone& z, double v)
    {
        z.loop = v != 0 && z.sample && validLoop (z, z.sample->frameCount());
    })] { set (loopEnabled.getToggleState()); };

    keyboard.setTitle ("Sampler audition keyboard");
    keyboard.setOctaveForMiddleC (4);
    keyboard.setLowestVisibleKey (36);
    keyboard.setKeyWidth (16.0f);
    keyboard.setColour (MidiKeyboardComponent::whiteNoteColourId, samplerColours::whiteKey);
    keyboard.setColour (MidiKeyboardComponent::blackNoteColourId, samplerColours::rail);
    keyboard.setColour (MidiKeyboardComponent::textLabelColourId, samplerColours::rail);
    keyboard.setColour (MidiKeyboardComponent::keyDownOverlayColourId, samplerColours::action.withAlpha (0.82f));
    keyboard.setColour (MidiKeyboardComponent::mouseOverKeyOverlayColourId, samplerColours::focus.withAlpha (0.30f));
    keyboard.setWantsKeyboardFocus (true);
    const std::array<int, 4> defaultCC { 1, 11, 74, -1 };
    for (std::size_t i = 0; i < auditionFaders.size(); ++i)
    {
        auto& fader = auditionFaders[i];
        fader.cc.setLookAndFeel(&ccLook);
        addAndMakeVisible (fader.cc);
        addAndMakeVisible (fader.value);
        const auto title = "Audition fader " + String (static_cast<int> (i) + 1);
        fader.cc.setTitle (title + " MIDI controller");
        fader.value.setTitle (title + " value");
        fader.cc.setTooltip ("Assign a MIDI CC for live sampler audition on channel 1.");
        fader.cc.addItem ("Off", 1);
        for (int cc = 0; cc < 128; ++cc)
            fader.cc.addItem ("CC" + String(cc), cc + 2);
        fader.cc.setSelectedId (defaultCC[i] + 2, dontSendNotification);
        fader.value.setSliderStyle (Slider::LinearVertical);
        fader.value.setTextBoxStyle (Slider::TextBoxBelow, false, 48, 19);
        fader.value.setRange (0, 127, 1);
        fader.value.setValue (i == 1 ? 127 : 0, dontSendNotification);
        fader.value.setEnabled (defaultCC[i] >= 0);
        fader.value.setPopupDisplayEnabled (true, true, this);
        fader.cc.onChange = [this, i]
        {
            auto& f = auditionFaders[i];
            f.value.setEnabled (f.cc.getSelectedId() >= 2);
        };
        fader.value.onValueChange = [this, i]
        {
            const auto& f = auditionFaders[i];
            const auto cc = f.cc.getSelectedId() - 2;
            if (cc >= 0) plugin.previewController (1, cc, roundToInt (f.value.getValue()));
        };
    }
    for (auto* c : { &sampleStart, &sampleEnd, &loopStart, &loopEnd, &loopFade })
    { c->slider.setSliderStyle(Slider::IncDecButtons); c->slider.setIncDecButtonsMode(Slider::incDecButtonsNotDraggable); c->slider.setTextBoxStyle(Slider::TextBoxLeft,false,88,26); }
    keys.addListener (this);
    selection = initialZone();
    appearanceChanged();
    refresh();
    setSize (800, 564);
    startTimerHz (24);
}

Editor::~Editor()
{
    stopTimer();
    sampleRows.setModel(nullptr);
    importTask.reset();
    if (importReview) importReview->exitModalState (0);
    if (guidedWindow) guidedWindow->exitModalState (0);
    if (helpWindow) helpWindow->exitModalState (0);
    if (fxRackWindow) fxRackWindow->exitModalState (0);
    if (designWindow) designWindow->exitModalState (0);
    if (silenceWindow) silenceWindow->exitModalState (0);
    keys.removeListener (this);
    for (auto* c : { &root, &low, &high, &soft, &hard, &fadeIn, &fadeOut, &zoneGain, &crossfadeLow, &crossfadeHigh })
        for (auto* child : c->slider.getChildren()) if (auto* label=dynamic_cast<Label*>(child)) label->removeListener(this);
    for (auto& fader : auditionFaders) fader.cc.setLookAndFeel(nullptr);
    setLookAndFeel (nullptr);
    plugin.preview (1, 1, -1, 0);
    plugin.preview (3, 1, -1, 0);
}

void Editor::setup (Control& c, String label, double min, double max, double interval, String suffix,
                    std::function<void(double)> apply, bool dial)
{
    body.addAndMakeVisible (c.label);
    body.addAndMakeVisible (c.slider);
    c.label.setText (label, dontSendNotification);
    c.label.setJustificationType (dial ? Justification::centred : Justification::centredLeft);
    c.label.setBorderSize (BorderSize<int>());
    c.label.setMinimumHorizontalScale (1);
    c.label.setColour (Label::textColourId, samplerColours::text);
    c.slider.setTitle (label);
    c.slider.setTooltip (label);
    c.slider.setSliderStyle (dial ? Slider::RotaryHorizontalVerticalDrag : Slider::LinearHorizontal);
    c.slider.setTextBoxStyle (dial ? Slider::TextBoxBelow : Slider::TextBoxRight, false, 72, 22);
    c.slider.setRange (min, max, interval);
    c.slider.setTextValueSuffix (suffix);
    c.slider.setColour (Slider::rotarySliderFillColourId, samplerColours::action);
    c.slider.setColour (Slider::trackColourId, samplerColours::action);
    c.slider.setColour (Slider::textBoxOutlineColourId, samplerColours::divider);
    c.slider.setWantsKeyboardFocus (true);
    c.slider.onDragEnd = [this] { refresh(); };
    c.slider.onValueChange = [this, &c, apply = std::move (apply)]
    {
        if (! updating) apply (c.slider.getValue());
    };
}

const SampleZone* Editor::zone() const
{
    const auto& zones = plugin.instrument().zones;
    return isPositiveAndBelow (selection, static_cast<int> (zones.size())) ? &zones[static_cast<std::size_t> (selection)] : nullptr;
}

int Editor::initialZone() const
{
    const auto& zones = plugin.instrument().zones;
    const auto missing = std::find_if (zones.begin(), zones.end(), [] (const auto& entry)
    {
        return entry.mapping.sample == nullptr;
    });
    return missing == zones.end() ? 0 : static_cast<int> (missing - zones.begin());
}

void Editor::selectZone (int index)
{
    selection = index;
    selectedZones = { index };
    refresh();
}

int Editor::SampleListModel::getNumRows()
{
    return static_cast<int>(owner.shownSampleZones.size());
}

String Editor::SampleListModel::getNameForRow (int row)
{
    return owner.shownSampleNames[row];
}

void Editor::SampleListModel::paintListBoxItem (int row, Graphics& g, int w, int h, bool selected)
{
    if(!isPositiveAndBelow(row,int(owner.shownSampleZones.size()))) return;
    const auto index=owner.shownSampleZones[size_t(row)]; const auto& entry=owner.plugin.instrument().zones[size_t(index)];
    g.fillAll(selected ? samplerColours::selected : (row%2 ? samplerColours::panel : samplerColours::canvas));
    if(selected) { g.setColour(samplerColours::action);g.drawHorizontalLine(0,0,float(w)); }
    auto cell=Rectangle<int>(0,0,w,h).reduced(6,0); auto check=cell.removeFromLeft(16).withSizeKeepingCentre(10,10);
    g.setColour(selected ? samplerColours::action : samplerColours::outline);g.drawRoundedRectangle(check.toFloat(),2,1);
    if(selected) { Path tick;tick.startNewSubPath(float(check.getX()+2),float(check.getCentreY()));tick.lineTo(float(check.getX()+4),float(check.getBottom()-2));tick.lineTo(float(check.getRight()-1),float(check.getY()+2));g.strokePath(tick,PathStrokeType(1.5f)); }
    auto velocity=cell.removeFromRight(jmin(54,cell.getWidth()/3)); auto key=cell.removeFromRight(jmin(42,cell.getWidth()/3));
    g.setFont(uiFont(12));g.setColour(samplerColours::text);g.drawFittedText(entry.file.getFileName(),cell,Justification::centredLeft,1);
    g.setColour(samplerColours::secondary);g.drawText(noteName(entry.mapping.root),key,Justification::centred);
    g.drawText(String(entry.mapping.soft)+"-"+String(entry.mapping.hard),velocity,Justification::centredRight);

}

void Editor::SampleListModel::selectedRowsChanged (int row)
{
    if (owner.syncingSampleRows || owner.updating || (owner.page != Page::mapping && owner.page != Page::loops)) return;
    const auto rows = owner.sampleRows.getSelectedRows();
    std::set<int> zones;
    for (int i = 0; i < rows.size(); ++i)
    {
        const int idx = rows[i];
        if (isPositiveAndBelow(idx, getNumRows())) zones.insert(owner.shownSampleZones[static_cast<std::size_t>(idx)]);
    }
    if (zones.empty())
    {
        // The editor always keeps one inspected zone when the instrument has zones.
        owner.refreshSampleRows();
        return;
    }
    const auto lead = isPositiveAndBelow(row, getNumRows()) ? owner.shownSampleZones[static_cast<std::size_t>(row)] : -1;
    owner.selection = zones.count(lead) ? lead : *zones.begin();
    owner.selectedZones = std::move(zones);
    owner.refresh();
}

void Editor::selectMatchingSamples()
{
    if (shownSampleZones.empty()) return;
    selectedZones = std::set<int>(shownSampleZones.begin(), shownSampleZones.end());
    if (!selectedZones.count(selection)) selection = shownSampleZones.front();
    refresh();
}

void Editor::refreshSampleRows()
{
    const ScopedValueSetter<bool> guard(syncingSampleRows, true);
    const auto filter = sampleFilter.getText().trim();
    const auto& zones = plugin.instrument().zones;
    std::vector<int> indices;
    StringArray labels;
    for (std::size_t i = 0; i < zones.size(); ++i)
    {
        const auto& entry = zones[i];
        const auto file = entry.file.getFileName();
        if (filter.isNotEmpty() && !file.containsIgnoreCase(filter)) continue;
        labels.add(file + " · " + noteName(entry.mapping.root) + " [group " + String(entry.folder + 1) + "]"
                   + (entry.mapping.sample ? "" : " (Unavailable)"));
        indices.push_back(static_cast<int>(i));
    }
    if (shownSampleZones != indices || shownSampleNames != labels)
    {
        shownSampleZones = std::move(indices);
        shownSampleNames = std::move(labels);
        sampleRows.updateContent();
        sampleRows.repaint();
    }
    SparseSet<int> activeRows;
    int shownSelected = 0;
    for (std::size_t row = 0; row < shownSampleZones.size(); ++row)
    {
        const int i = shownSampleZones[row];
        if (selectedZones.count(i) || (selectedZones.empty() && selection == i))
        {
            activeRows.addRange(Range<int>(static_cast<int>(row), static_cast<int>(row) + 1));
            ++shownSelected;
        }
    }
    sampleRows.setSelectedRows(activeRows, dontSendNotification);
    selectMatches.setEnabled(!shownSampleZones.empty());
    const int totalSelected = selectedZones.empty() ? (zone() ? 1 : 0) : static_cast<int>(selectedZones.size());
    const int hiddenSelected = jmax(0, totalSelected - shownSelected);
    sampleListCount.setText(String(static_cast<int>(shownSampleZones.size())) + " shown"
        + (hiddenSelected > 0 ? " | " + String(hiddenSelected) + " selected outside filter" : " | " + String(shownSelected) + " selected"),
        dontSendNotification);
}

void Editor::analyzeSelectedPitch()
{
    const auto* entry = zone();
    if (!entry || !entry->mapping.sample || selectedZones.size() > 1 || pitchAnalysisPending) return;
    const auto sample = entry->mapping.sample;
    const auto& z = entry->mapping;
    const int frames = sample->frameCount();
    if (frames < 2 || !std::isfinite(sample->rate) || sample->rate < 8000 || sample->rate > 384000) return;
    const int visible = jmax (2, roundToInt (frames / waveZoom));
    const int viewStart = roundToInt ((frames - visible) * waveOffset);
    const int first = jmax(z.start, viewStart);
    const int visibleEnd = jmin(z.end > 0 ? z.end : frames, viewStart + visible);
    if (first >= visibleEnd) { setStatus("Zoom to a region inside the sample boundaries."); return; }
    const int last = first + jmin(visibleEnd - first, static_cast<int>(sample->rate * 1.15));
    const auto safe = Component::SafePointer<Editor>(this);
    const auto revision = plugin.changeCount();
    const int index = selection;
    pitchAnalysisPending = true;
    analyzePitch.setEnabled(false);
    analyzePitch.setButtonText("Analyzing...");
    std::thread([safe, sample, first, last, revision, index]
    {
        std::optional<pitch::Estimate> measured;
        try
        {
            const int factor = jmax(1, static_cast<int>(sample->rate / 12000.0));
            std::vector<float> left, right;
            StreamCache::Cursor cursor;
            bool readable = true;
            double energyL = 0, energyR = 0;
            for (int frame = first; frame <= last - factor && readable; frame += factor)
            {
                float l = 0, r = 0;
                for (int k = 0; k < factor; ++k)
                {
                    float a = 0, b = 0;
                    if (!sample->readFrame(frame + k, cursor, a, b, true)) { readable = false; break; }
                    l += a; r += b;
                }
                left.push_back(l / factor); right.push_back(r / factor);
                energyL += l * l; energyR += r * r;
            }
            if (readable) measured = pitch::analyze(energyR > energyL ? right : left, sample->rate / factor);
        }
        catch (...) {}
        MessageManager::callAsync([safe, measured, revision, index]
        {
            if (!safe) return;
            safe->pitchAnalysisPending = false;
            safe->analyzePitch.setButtonText("Analyze Pitch");
            safe->refresh();
            if (safe->selection != index || safe->plugin.changeCount() != revision) return;
            if (!measured)
            {
                AlertWindow::showAsync(MessageBoxOptions().withTitle("Analyze Pitch")
                    .withMessage("No reliable pitch found. Try zooming in on one sustained note, away from the attack or tail.")
                    .withButton("OK", 0).withAssociatedComponent(safe.getComponent()), [](int) {});
                return;
            }
            const auto p = *measured;
            const auto amount = String(std::abs(p.cents), 1) + (p.cents < 0 ? " cents flat" : " cents sharp");
            const auto result = noteName(p.note) + " (MIDI " + String(p.note) + "), " + amount + "\n"
                + String(p.hz, 2) + " Hz · " + String(roundToInt(100 * p.confidence)) + "% pitch confidence\n\n"
                + "Set Root changes the source pitch label, not the playable range. Correct Tuning replaces the zone's fine tune relative to A4 = 440 Hz. The recording stays untouched.";
            AlertWindow::showAsync(MessageBoxOptions().withTitle("Analyze Pitch").withMessage(result)
                .withButton("Set Root", 1).withButton("Correct Tuning", 2).withButton("Close", 0)
                .withAssociatedComponent(safe.getComponent()), [safe, revision, index, p](int choice)
            {
                if (!safe || (choice != 1 && choice != 2) || safe->selection != index
                    || safe->plugin.changeCount() != revision) return;
                if (const auto* selected = safe->zone())
                {
                    auto mapping = selected->mapping;
                    if (choice == 1) mapping.root = p.note;
                    else mapping.cents = static_cast<float>(-p.cents);
                    safe->plugin.editZone(index, mapping);
                    safe->refresh();
                }
            });
        });
    }).detach();
}

void Editor::openSilenceSplit()
{
    if (importTask || importReview || !splitSilence.isEnabled()) return;
    if (silenceWindow) { silenceWindow->toFront(true); return; }
    const auto* entry = zone();
    if (!entry || !entry->mapping.sample) return;
    const auto& z = entry->mapping;
    if (entry->file.getSize() != z.sample->sourceBytes
        || entry->file.getLastModificationTime().toMilliseconds() != z.sample->sourceTime)
    { setStatus("The recording changed on disk. Reload it before splitting."); return; }
    const int end = z.end > 0 ? z.end : z.sample->frameCount();
    if (end - z.start < 2) return;
    const auto safe = Component::SafePointer<Editor>(this);
    const auto revision = plugin.changeCount();
    const int index = selection;
    DialogWindow::LaunchOptions options;
    options.dialogTitle = "Split by Silence";
    options.dialogBackgroundColour = samplerColours::panel;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.componentToCentreAround = this;
    options.content.setOwned(new SilenceSplitPanel(entry->file, z.start, end, z.sample, z.root,
        [safe, revision, index](const std::vector<slices::Range>& parts, int first, int step) -> Result
        {
            if (!safe || safe->plugin.changeCount() != revision)
                return Result::fail("The instrument changed. Open Split by Silence again.");
            auto next = safe->plugin.instrument();
            if (next.zones.size() + parts.size() - 1 > maxZones)
                return Result::fail("These slices would exceed the instrument’s zone limit.");
            const auto original = next.zones[static_cast<std::size_t>(index)];
            std::vector<SampleZone> replacements;
            auto note = first;
            for (const auto& part : parts)
            {
                auto slice = original;
                auto& map = slice.mapping;
                map.root = map.low = map.high = note;
                map.start = part.start; map.end = part.end;
                map.loop = false; map.loopStart = map.loopEnd = 0; map.loopCrossfade = -1;
                map.offsetController = -1; map.offsetDepth = map.randomOffsetDepth = map.sourceOffsetDepth = 0;
                note += step;
                replacements.push_back(std::move(slice));
            }
            auto nextZone = next.zones.erase(next.zones.begin() + index);
            next.zones.insert(nextZone, replacements.begin(), replacements.end());
            safe->plugin.commitImport(std::move(next));
            safe->selectZone(index);
            safe->setStatus("Created " + String(static_cast<int>(parts.size())) + " zones from the original file. Undo restores the source zone.");
            return Result::ok();
        }));
    silenceWindow = options.launchAsync();
}

void Editor::showInstrumentDesign()
{
    if (designWindow) { designWindow->toFront(true); return; }
    DialogWindow::LaunchOptions options;
    options.dialogTitle="Studio Instrument Design";
    options.dialogBackgroundColour=samplerColours::canvas;
    options.useNativeTitleBar=true;
    options.resizable=true;
    options.componentToCentreAround=this;
    auto designer=std::make_unique<SamplerInstrumentDesigner>(plugin);
    const auto safe=Component::SafePointer<Editor>(this);
    designer->onApplied=[safe]{if(safe){safe->standardPlay=false;safe->refresh();}};
    options.content.setOwned(designer.release());
    designWindow=options.launchAsync();
    if(designWindow) designWindow->setResizeLimits(830,590,2200,1500);
}

void Editor::showFxRack()
{
    if (fxRackWindow) { fxRackWindow->toFront(true); return; }
    const auto safe=Component::SafePointer<Editor>(this);
    DialogWindow::LaunchOptions options;
    options.dialogTitle = "Studio Sound Lab • Effects";
    options.dialogBackgroundColour = samplerColours::panel;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.componentToCentreAround = this;
    options.content.setOwned(new FxRackPanel(plugin.instrument().fxRack,
        [safe,revision=plugin.changeCount()](FxRack next,const FxRack& source) mutable -> Result
        {
            if (!safe) return Result::fail("Sampler editor closed.");
            if (safe->plugin.instrument().fxRack!=source ||
                (source==FxRack{} && safe->plugin.changeCount()!=revision))
                return Result::fail("Instrument changed. Reopen Effects to avoid replacing newer edits.");
            const auto result=safe->plugin.editFxRack(std::move(next));
            if (result.wasOk()) { revision=safe->plugin.changeCount(); safe->refresh(); }
            return result;
        },
        [safe]() -> std::optional<FxRack> {
            return safe ? std::optional<FxRack>(safe->plugin.instrument().fxRack) : std::nullopt;
        }));
    fxRackWindow=options.launchAsync();
}

void Editor::showContextHelp()
{
    if(helpWindow){helpWindow->exitModalState(0);helpWindow=nullptr;}
    using T=studio::help::Topic;
    const auto topic=page==Page::perform?T::play:page==Page::basic?T::sound:page==Page::mapping?T::mapping:
                     page==Page::groups?T::groups:page==Page::loops?T::waveform:T::advanced;
    helpWindow=studio::help::show(*this,topic);
}

void Editor::openGuidedBuilder()
{
    if(importTask||importReview)return;
    if(guidedWindow){guidedWindow->toFront(true);return;}
    const auto safe=Component::SafePointer<Editor>(this);
    const auto revision=plugin.changeCount();
    DialogWindow::LaunchOptions options;
    options.dialogTitle="Studio Instrument Builder";options.dialogBackgroundColour=samplerColours::panel;
    options.useNativeTitleBar=true;options.resizable=false;options.componentToCentreAround=this;
    options.content.setOwned(new GuidedBuilder([safe,revision](Instrument proposal)->Result
    {
        if(!safe)return Result::fail("Sampler closed.");
        if(safe->plugin.changeCount()!=revision||safe->importTask||safe->importReview)
            return Result::fail("Instrument changed. Close and reopen the builder.");
        // Check sources once more before replacing the live instrument.
        for(const auto& e:proposal.zones)
            if(!e.mapping.sample||!e.file.existsAsFile()||e.file.getSize()!=e.mapping.sample->sourceBytes
               ||e.file.getLastModificationTime().toMilliseconds()!=e.mapping.sample->sourceTime)
                return Result::fail("A recording changed. Preview again before creating.");
        safe->plugin.commitImport(std::move(proposal));
        if(safe->plugin.changeCount()==revision)return Result::fail("Instrument exceeds native state size limit.");
        library::writePresentation(safe->plugin,{}); // previous patch's portrait must not label a new instrument
        safe->selection=safe->initialZone();safe->selectedZones={safe->selection};
        safe->setPage(Page::perform);safe->setStatus("Instrument created. Play it, then Save to keep a native preset.");
        return Result::ok();
    }));
    guidedWindow=options.launchAsync();
}

void Editor::setPage (Page value)
{
    page = value;
    if (page != Page::perform && page != Page::basic) lastBuildPage = page;
    const bool showMap = page == Page::mapping || page == Page::groups;
    display.setTooltip (showMap ? "Drag from empty grid space to box-select zones. Option-drag starts a selection over a zone; hold Command to add to the selection." : String());
    viewport.setViewPosition (0, 0);
    refresh();
}

void Editor::setStatus (const String& value)
{
    const bool changesLayout = status.getText().isEmpty() != value.isEmpty();
    status.setText (value, dontSendNotification);
    status.setTooltip (value);
    if (changesLayout && ! updating) resized();
}

void Editor::refresh()
{
    const ScopedValueSetter<bool> quiet (updating, true);
    seen = plugin.changeCount();
    const auto& model = plugin.instrument();
    const auto effectCount=fxRackSize(model.fxRack);
    fxRackButton.setButtonText(effectCount>0 ? "Effects ("+String(static_cast<int>(effectCount))+")" : "Effects");
    if (! name.isBeingEdited()) name.setText (model.name, dontSendNotification);
    preset.setText ((model.preset.isEmpty() ? String ("New Instrument") : model.preset)
                        + (model.dirty ? "  |  Unsaved changes" : ""), dontSendNotification);
    preset.setTooltip (preset.getText());
    if (selection >= static_cast<int> (model.zones.size())) selection = jmax (0, static_cast<int> (model.zones.size()) - 1);

    StringArray filenames;
    for (const auto& entry : model.zones)
        filenames.add (entry.file.getFileName() + " [group " + String (entry.folder + 1) + "]" + (entry.mapping.sample ? "" : " (Unavailable)"));
    bool changed = samples.getNumItems() != filenames.size();
    for (int i = 0; ! changed && i < filenames.size(); ++i) changed = samples.getItemText (i) != filenames[i];
    if (changed)
    {
        samples.clear (dontSendNotification);
        samples.addItemList (filenames, 1);
    }
    samples.setSelectedItemIndex (zone() ? selection : -1, dontSendNotification);
    std::erase_if(selectedZones, [&zones = model.zones](int i) { return !isPositiveAndBelow(i, static_cast<int>(zones.size())); });
    if (page == Page::mapping || page == Page::loops) refreshSampleRows();
    const auto* entry = zone();
    const Zone z = entry ? entry->mapping : Zone();
    const auto& s = model.settings;
    const bool playable = entry && z.sample;
    filename.setText (entry ? entry->file.getFileName() + "  |  " + noteName (z.low) + " to " + noteName (z.high)
                            + (z.sfz.enabled ? "  |  SFZ region" : "") + (z.sample && z.sample->stream ? "  |  Disk streaming" : "")
                            : String(), dontSendNotification);
    if(entry && z.sample && (page==Page::loops || page==Page::basic))
        filename.setText(entry->file.getFileName()+"  |  "+String(z.sample->rate/1000.,1)+" kHz  |  "+(z.sample->stereo()?"Stereo":"Mono")+"  |  "+String(z.sample->frameCount())+" frames ("+String(z.sample->frameCount()/z.sample->rate,2)+" s)",dontSendNotification);
    filename.setTooltip (entry ? entry->file.getFullPathName() : String());
    if (plugin.stateError().isNotEmpty()) setStatus (plugin.stateError());
    else if (entry && entry->problem.isNotEmpty()) setStatus (entry->problem + " | " + entry->file.getFileName());
    else if(page==Page::perform||page==Page::basic) setStatus({});
    else
    {
        int overlaps = 0, keyGaps = 0, velocityGaps = 0;
        if (entry)
        {
            std::array<bool, 128> notes {}, velocities {};
            int first = 127, last = 0;
            for (const auto& other : model.zones) if (other.folder == (page == Page::groups ? groupList.getSelectedId() - 1 : entry->folder))
            {
                const auto& m = other.mapping;
                first = jmin (first, m.low); last = jmax (last, m.high);
                for (int n = m.low; n <= m.high; ++n) notes[static_cast<std::size_t> (n)] = true;
                if (z.root >= m.low && z.root <= m.high) for (int v = m.soft; v <= m.hard; ++v) velocities[static_cast<std::size_t> (v)] = true;
                if (&other != entry && m.low <= z.high && m.high >= z.low && m.soft <= z.hard && m.hard >= z.soft) ++overlaps;
            }
            for (int n = first; n <= last; ++n) if (! notes[static_cast<std::size_t> (n)]) ++keyGaps;
            for (int v = 1; v <= 127; ++v) if (! velocities[static_cast<std::size_t> (v)]) ++velocityGaps;
            setStatus (String (selectedZones.empty() ? 1 : static_cast<int> (selectedZones.size())) + " selected | Group: " + String (keyGaps) + " key gaps, "
                + String (velocityGaps) + " velocity gaps at " + noteName (z.root) + ", " + String (overlaps) + " overlaps. Overlaps may be intentional layers or crossfades.");
        }
        else setStatus ({});
    }

    const auto value = [] (Control& c, double v)
    {
        if (! c.slider.isMouseButtonDown() && ! c.slider.hasKeyboardFocus (true))
            c.slider.setValue (v, dontSendNotification);
    };
    const bool sfzEnvelope = z.sfz.enabled;
    if (attack.slider.getMaximum() != (sfzEnvelope ? 100000 : 10000))
    {
        attack.slider.setRange (0, sfzEnvelope ? 100000 : 10000, 1);
        decay.slider.setRange (0, sfzEnvelope ? 100000 : 10000, 1);
        release.slider.setRange (0, sfzEnvelope ? 100000 : 15000, 1);
        attack.slider.setSkewFactorFromMidPoint (80);
        decay.slider.setSkewFactorFromMidPoint (200);
        release.slider.setSkewFactorFromMidPoint (250);
    }
    const int decayLimit = sfzEnvelope ? (z.sfz.shape.active() ? 150000 : 100000) : 10000;
    if (decay.slider.getMaximum() != decayLimit)
    {
        decay.slider.setRange (0, decayLimit, 1);
        decay.slider.setSkewFactorFromMidPoint (200);
    }
    const String scope=sfzEnvelope?" Selected recording only.":" Entire instrument.";
    attack.slider.setTooltip("Time from pressing a key until the sound reaches full level."+scope);
    decay.slider.setTooltip("Time for the sound to settle from its peak to the sustain level."+scope);
    sustain.slider.setTooltip("Level while a key is held."+scope);
    release.slider.setTooltip("Time for the sound to fade after you release the key."+scope);
    value (attack, (sfzEnvelope ? z.sfz.attack : s.attack) * 1000);
    value (decay, (sfzEnvelope ? z.sfz.decay : s.decay) * 1000);
    value (sustain, (sfzEnvelope ? z.sfz.sustain : s.sustain) * 100);
    value (release, (sfzEnvelope ? z.sfz.release : s.release) * 1000);
    value (gain, s.gainDb);
    value (eqFrequency, s.eqHz);
    value (eqGain, s.eqDb);
    value (eqWidth, s.eqQ);
    value (velocityVolume, s.velocityVolumeAmount);
    value (modWheelVolume, s.modWheelDepthDb);
    const auto& hybrid=plugin.instrument().hybrid;
    synthSound.setSelectedId(obsidian::factoryPresetIndex(hybrid.factoryId)+2,dontSendNotification);
    const auto& mix = model.mix;
    value(samplesLevel,mix.samplesLevelDb); value(samplesPan,mix.samplesPan*100);
    value(synthLevel,hybrid.levelDb); value(synthPan,mix.synthPan*100); value(masterPan,mix.masterPan*100);
    value(synthLow,hybrid.low); value(synthHigh,hybrid.high);
    value(synthCC,hybrid.cc); value(synthSwitch,hybrid.keyswitch);
    const bool synthPage=page==Page::advanced;
    synthLayerTitle.setVisible(synthPage); synthSound.setVisible(synthPage);
    for (auto* control : { &synthLow, &synthHigh, &synthCC, &synthSwitch })
    {
        control->label.setVisible(synthPage);
        control->slider.setVisible(synthPage);
        control->slider.setEnabled(hybrid.factoryId.isNotEmpty());
    }
    value (pianoVolume, s.pianoReleaseVolume / 1.27);
    value (pianoDecay, s.pianoReleaseDecay / 1.27);
    value (pianoCrossfade, (s.pianoCrossfade - 63.5) / .635);
    value (pianoRange, 67 + s.pianoDynamicRange * 66. / 127.);
    value (tune, s.semitones);
    value (voices, s.polyphony);
    pedalBehavior.setSelectedId (static_cast<int>(s.pedalMode)+1, dontSendNotification);
    value (bend, s.bendRange);
    value (sourceOffset, s.sourceOffsetOverride);
    const bool hasSourceOffset=std::any_of(plugin.instrument().zones.begin(),plugin.instrument().zones.end(),[](const auto& e){return e.mapping.sourceOffsetDepth!=0;});
    sourceOffset.slider.setEnabled(hasSourceOffset);
    value (fadeIn, z.fadeIn); value (fadeOut, z.fadeOut); value (loopFade, z.loopCrossfade);
    const auto activeFadeSlot = selectedCrossfadeSlot();
    for (int slot = 0; slot < maxControllerFades; ++slot)
    {
        const auto& fade = z.controllerFades[static_cast<std::size_t>(slot)];
        const auto detail = fade.number < 0 ? String("Off") : "CC " + String(fade.number) + (fade.falling ? " Out" : " In");
        crossfadeSlot.changeItemText(slot + 1, "Fade " + String(slot + 1) + ": " + detail);
    }
    // JUCE's reported selection depends on its label matching the item text.
    // Refresh the selected label after renaming items, before querying the slot.
    crossfadeSlot.setSelectedId(int(activeFadeSlot)+1, dontSendNotification);
    const auto& fade = z.controllerFades[activeFadeSlot];
    crossfadeCC.setSelectedId(fade.number + 2, dontSendNotification);
    value (crossfadeDirection, fade.falling ? 1 : 0);
    value (crossfadeLow, fade.low); value (crossfadeHigh, fade.high);
    value (root, z.root);
    value (low, z.low);
    value (high, z.high);
    value (soft, z.soft);
    value (hard, z.hard);
    value (zoneGain, z.gainDb);
    value (cents, z.cents);
    value (group, z.group);
    const auto length = playable ? z.sample->frameCount() : jmax (2, z.loopEnd);
    if (loopStart.slider.getMaximum() != length)
    {
        loopStart.slider.setRange (0, length, 1);
        loopEnd.slider.setRange (0, length, 1);
        sampleStart.slider.setRange (0, length, 1);
        sampleEnd.slider.setRange (0, length, 1);
    }
    value (sampleStart, z.start);
    value (sampleEnd, z.end ? z.end : length);
    sampleStart.slider.setEnabled (playable);
    sampleEnd.slider.setEnabled (playable);
    value (loopStart, z.loopStart);
    value (loopEnd, z.loopEnd);
    mode.setSelectedId (z.oneShot ? 2 : 1, dontSendNotification);
    loopEnabled.setToggleState (z.loop, dontSendNotification);
    loopEnabled.setEnabled (entry && ! z.oneShot && (playable || z.loop));
    loopStart.slider.setEnabled (playable && ! z.oneShot);
    loopEnd.slider.setEnabled (playable && ! z.oneShot);
    mode.setEnabled (entry != nullptr);

    basic.setToggleState (page == Page::basic, dontSendNotification);
    mapping.setToggleState (page == Page::mapping, dontSendNotification);
    groups.setToggleState (page == Page::groups, dontSendNotification);
    const bool grouping = page == Page::groups;
    for (Component* c : std::initializer_list<Component*> { &groupList, &groupName, &addGroup, &copyGroup, &importArticulation, &deleteGroup, &moveGroup, &groupRows }) c->setVisible (grouping);
    for (Component* c : std::initializer_list<Component*> { &duplicate, &undo, &redo }) c->setVisible (page == Page::mapping || grouping);
    groupRows.updateContent();
    const int gid = groupList.getSelectedId();
    groupList.clear (dontSendNotification);
    for (const auto& g : model.groups) groupList.addItem (g.name, g.id + 1);
    groupList.setSelectedId (gid > 0 && groupList.indexOfItemId (gid) >= 0 ? gid : model.groups.front().id + 1, dontSendNotification);
    for (const auto& g : model.groups) if (g.id == groupList.getSelectedId() - 1) groupName.setText (g.name, dontSendNotification);
    for (const auto& g : model.groups) if (g.id == groupList.getSelectedId() - 1)
    {
        const auto& p = g.playback;
        triggerMode.setSelectedId (static_cast<int> (p.trigger) + 1, dontSendNotification);
        triggerChannel.setSelectedId (p.channel + 1, dontSendNotification);
        groupMute.setToggleState (p.mute, dontSendNotification); groupSolo.setToggleState (p.solo, dontSendNotification);
        releaseTrigger.setToggleState (p.releaseTrigger, dontSendNotification);
        value (keySwitch, p.key); value (ccNumber, p.controller); value (ccLow, p.ccLow); value (ccHigh, p.ccHigh);
    }
    for (Component* c : std::initializer_list<Component*> { &groupMute, &groupSolo, &releaseTrigger, &triggerMode, &triggerChannel, &triggerLabel, &channelLabel }) c->setVisible (grouping);
    editMapping.setVisible (page == Page::basic);
    playView.setVisible (page == Page::loops); playView.setEnabled (playable);
    analyzePitch.setVisible (page == Page::loops);
    analyzePitch.setEnabled (playable && selectedZones.size() <= 1 && !pitchAnalysisPending);
    loops.setToggleState (page == Page::loops, dontSendNotification);
    advanced.setToggleState (page == Page::advanced, dontSendNotification);
    const bool main = page == Page::basic, map = page == Page::mapping || page == Page::groups, loop = page == Page::loops;
    load.setButtonText (map ? "Add Sample" : "Load Sample");
    load.setTitle (load.getButtonText());
    load.setVisible (main || map);
    locate.setVisible ((main || map || loop) && entry && (! playable || map));
    locate.setButtonText (playable ? "Replace Sample" : "Locate Sample");
    locate.setTitle (locate.getButtonText());
    remove.setVisible (map);
    remove.setEnabled (entry != nullptr);
    duplicate.setEnabled (entry != nullptr);
    moveGroup.setEnabled (entry != nullptr);
    audition.setVisible (true);
    audition.setEnabled (playable);
    display.setVisible (main || map || loop);
    samples.setVisible (! main && page != Page::mapping && page != Page::loops);
    for (Component* c : std::initializer_list<Component*> { &sampleListTitle, &sampleListCount, &controllerToolsTitle,
             &sampleFilter, &selectMatches, &sampleRows, &splitSilence })
        c->setVisible(page == Page::mapping || page == Page::loops);
    splitSilence.setEnabled(playable && selectedZones.size() <= 1 && !entry->soundFont && !z.sfz.enabled
        && entry->file.hasFileExtension("wav;wave;aif;aiff;aifc"));
    filename.setVisible (main || loop);
    mode.setVisible (loop);
    loopEnabled.setVisible (loop);
    envelope.setVisible (main);
    meter.setVisible (page == Page::advanced);
    pedalBehavior.setVisible (page == Page::advanced);
    pedalBehaviorLabel.setVisible (page == Page::advanced);
    for (auto* c : { &attack, &decay, &sustain, &release, &gain, &tune, &root, &low, &high, &soft, &hard,
                     &zoneGain, &cents, &mapZoom, &mapPosition, &keySwitch, &ccNumber, &ccLow, &ccHigh, &fadeIn, &fadeOut, &crossfadeDirection, &crossfadeLow, &crossfadeHigh, &loopFade, &zoom, &position, &sampleStart, &sampleEnd, &loopStart, &loopEnd, &voices, &bend, &group, &sourceOffset, &velocityVolume, &modWheelVolume })
    {
        const bool show = main ? c == &attack || c == &decay || c == &sustain || c == &release || c == &gain || c == &root
            : map ? (grouping ? (c == &keySwitch && triggerMode.getSelectedId() == 2) || ((c == &ccNumber || c == &ccLow || c == &ccHigh) && triggerMode.getSelectedId() == 3) : c == &root || c == &low || c == &high || c == &soft || c == &hard || c == &zoneGain || c == &fadeIn || c == &fadeOut || c == &crossfadeDirection || c == &crossfadeLow || c == &crossfadeHigh) || c == &mapZoom || c == &mapPosition
            : loop ? c == &root || c == &cents || c == &loopFade || c == &zoom || c == &position || c == &sampleStart || c == &sampleEnd || c == &loopStart || c == &loopEnd : c == &voices || c == &bend || c == &tune || c == &velocityVolume || c == &modWheelVolume || c == &group || c == &cents || (c == &sourceOffset && hasSourceOffset);
        c->label.setVisible (show);
        c->slider.setVisible (show);
    }
    for (auto* c : { &root, &low, &high, &soft, &hard, &zoneGain, &cents, &group })
        c->slider.setEnabled (entry != nullptr);
    for (auto* c : { &fadeIn, &fadeOut })
    {
        c->slider.setEnabled (entry != nullptr && ! z.sfz.enabled);
        c->slider.setTooltip (z.sfz.enabled ? "SFZ crossfade endpoints preserved from the source definition." : "Native velocity crossfade steps.");
    }
    crossfadeSlot.setVisible(map && !grouping);
    crossfadeSlotLabel.setVisible(map && !grouping);
    crossfadeSlot.setEnabled(entry != nullptr);
    crossfadeCC.setVisible(map && !grouping);
    crossfadeCCLabel.setVisible(map && !grouping);
    crossfadeCC.setEnabled(entry != nullptr);
    for (auto* c : { &crossfadeDirection, &crossfadeLow, &crossfadeHigh })
        c->slider.setEnabled(entry != nullptr && fade.number >= 0);
    loopFade.slider.setEnabled (entry != nullptr);
    refreshPerformance();
    for (Component* c : std::initializer_list<Component*> { &keyTitle, &velocityTitle, &fadeDirection, &fadeGraph, &listDivider }) c->setVisible(page == Page::mapping);
    listDivider.setVisible(page == Page::mapping || page == Page::loops);
    controllerToolsTitle.setVisible(page == Page::mapping);
    crossfadeDirection.slider.setVisible(false); crossfadeDirection.label.setVisible(false);
    crossfadeSlotLabel.setVisible(false); crossfadeCCLabel.setVisible(false);
    for (Component* c : std::initializer_list<Component*> { &splitMap, &waveDivider, &trimTitle, &loopTitle, &pitchTitle }) c->setVisible(page == Page::loops);
    fadeDirection.setEnabled(entry && fade.number >= 0);
    fadeDirection.setSelectedId(fade.falling ? 2 : 1, dontSendNotification);
    // A mixed field is only committed by its own edit callback.
    const auto mixed = [&](const auto& get)
    {
        if (page != Page::mapping) return false;
        for (int i : selectedZones) if (isPositiveAndBelow(i, int(plugin.instrument().zones.size())) && get(plugin.instrument().zones[size_t(i)].mapping) != get(z)) return true;
        return false;
    };
    const auto mark = [&](Control& c, const auto& get)
    {
        c.mixed=mixed(get); c.mixedValue=c.slider.getValue();
        for (auto* child : c.slider.getChildren()) if (auto* label = dynamic_cast<Label*>(child))
        {
            // Slider recreates this Label when textbox size/style changes.
            label->addListener(this);
            label->setText(c.mixed ? String("Mixed") : c.slider.getTextFromValue(c.slider.getValue()), dontSendNotification);
        }
    };
    mark(root, [](const Zone& a) { return a.root; }); mark(low, [](const Zone& a) { return a.low; }); mark(high, [](const Zone& a) { return a.high; });
    mark(soft, [](const Zone& a) { return a.soft; }); mark(hard, [](const Zone& a) { return a.hard; });
    mark(fadeIn, [](const Zone& a) { return a.fadeIn; }); mark(fadeOut, [](const Zone& a) { return a.fadeOut; }); mark(zoneGain, [](const Zone& a) { return a.gainDb; });
    const auto slot = selectedCrossfadeSlot();
    mark(crossfadeLow, [slot](const Zone& a) { return a.controllerFades[slot].low; });
    mark(crossfadeHigh, [slot](const Zone& a) { return a.controllerFades[slot].high; });
    crossfadeCC.setTextWhenNothingSelected("Mixed"); fadeDirection.setTextWhenNothingSelected("Mixed");
    if (mixed([slot](const Zone& a) { return a.controllerFades[slot].number; })) crossfadeCC.setSelectedId(0, dontSendNotification);
    if (mixed([slot](const Zone& a) { return a.controllerFades[slot].falling; })) fadeDirection.setSelectedId(0, dontSendNotification);
    playableKeys.fill(false); selectedKeys.fill(false);
    for (size_t i=0;i<plugin.instrument().zones.size();++i)
    {
        const auto& e=plugin.instrument().zones[i];
        if (!e.mapping.sample || e.problem.isNotEmpty()) continue;
        for (int n=jmax(0,e.mapping.low);n<=jmin(127,e.mapping.high);++n)
        {
            playableKeys[size_t(n)]=true;
            if (selectedZones.count(int(i)) || (selectedZones.empty() && int(i)==selection)) selectedKeys[size_t(n)]=true;
        }
    }
    display.setVisible(display.isVisible() || (page==Page::perform && plugin.instrument().zones.empty()));
    const bool performing=page==Page::perform;
    const bool authored=SamplerInstrumentView::hasControls(plugin,DesignSurface::full);
    if(authored && !designedPlay)
    {
        designedPlay=std::make_unique<SamplerInstrumentView>(plugin,DesignSurface::full);
        body.addChildComponent(*designedPlay);
    }
    designButton.setVisible(performing);
    designButton.setEnabled(!importTask && !importReview && !guidedWindow);
    standardPlayButton.setVisible(performing && authored);
    standardPlayButton.setButtonText(standardPlay?"Designed panel":"Standard controls");
    if(designedPlay)
    {
        const bool show=performing && authored && !standardPlay;
        designedPlay->setVisible(show);
        if(show)
        {
            designedPlay->refresh();
            for (auto* c:std::initializer_list<Component*>{&playSummary,&playHelp,&display,&createInstrument,&findMissing,
                  &articulationLabel,&articulationChoice,&applyArticulation,&pedalBehavior,&pedalBehaviorLabel,
                  &gain.label,&gain.slider,&pianoVolume.label,&pianoVolume.slider,&pianoDecay.label,&pianoDecay.slider,
                  &pianoCrossfade.label,&pianoCrossfade.slider,&pianoRange.label,&pianoRange.slider})
                c->setVisible(false);
        }
    }

    resized(); body.repaint();
    fadeGraph.repaint();
    display.repaint(); splitMap.repaint();
    keyboard.repaint();
}

void Editor::refreshPerformance()
{
    const bool performing = page == Page::perform;
    const bool sound = page == Page::basic;
    const bool hasSynth = plugin.instrument().hybrid.factoryId.isNotEmpty();
    for (auto* c : { &samplesLevel, &samplesPan, &synthLevel, &synthPan, &masterPan })
    {
        c->label.setVisible(sound);
        c->slider.setVisible(sound);
        c->slider.setEnabled((c!=&synthLevel && c!=&synthPan) || hasSynth);
    }
    const bool building = ! performing && ! sound;
    play.setToggleState (performing, dontSendNotification);
    build.setToggleState (building, dontSendNotification);
    for (auto* tab : { &mapping, &groups, &loops, &advanced }) tab->setVisible (building);
    for (auto* c : std::initializer_list<Component*> { &playSummary, &playHelp, &articulationLabel, &articulationChoice, &applyArticulation })
        c->setVisible (performing);
    gain.slider.setSliderStyle(sound ? Slider::RotaryHorizontalVerticalDrag : Slider::LinearHorizontal);
    gain.slider.setTextBoxStyle(sound ? Slider::TextBoxBelow : Slider::TextBoxRight, false, appearance.span(78), appearance.control(23,10));
    soundScope.setVisible (sound);
    fxRackButton.setVisible(sound);
    for (Component* c : std::initializer_list<Component*> { &eqGraph, &envelopeTitle, &eqTitle, &outputTitle, &articulationTitle, &soundArticulations }) c->setVisible(sound);
    for (auto* c : { &eqFrequency, &eqGain, &eqWidth })
    {
        c->label.setVisible(sound);
        c->slider.setVisible(sound);
    }
    createInstrument.setVisible(performing);
    findMissing.setVisible(false);
    createInstrument.setEnabled(!importTask&&!importReview);
    if (sound)
    {
        // Imported envelopes belong to the selected region, not the whole patch.
        const auto* entry = zone();
        soundScope.setText (entry && entry->mapping.sfz.enabled ? "Envelope edits the selected recording; volume and tuning affect the whole instrument."
                                                              : "Envelope, volume and tuning affect the whole instrument.", dontSendNotification);
        samples.setVisible (entry && entry->mapping.sfz.enabled);
        root.label.setVisible (false); root.slider.setVisible (false);
        tune.label.setVisible (true); tune.slider.setVisible (true);
    }
    const auto& model = plugin.instrument();
    const bool hasAuthoredPiano = performing && std::any_of (model.zones.begin(), model.zones.end(),
        [] (const auto& zone) { return zone.mapping.sfz.pianoControls; });
    const bool hasPianoTail = hasAuthoredPiano && std::any_of (model.zones.begin(), model.zones.end(),
        [] (const auto& zone) { return zone.mapping.sfz.pianoReleaseSample; });
    for (const auto& [control, visible] : std::array<std::pair<Control*, bool>, 4> {{
             { &pianoVolume, hasPianoTail }, { &pianoDecay, hasPianoTail && model.settings.pianoDecayAvailable },
             { &pianoCrossfade, hasAuthoredPiano }, { &pianoRange, hasAuthoredPiano } }})
    {
        control->label.setVisible (visible);
        control->slider.setVisible (visible);
    }
    if (! performing) return;
    pedalBehavior.setVisible (! model.zones.empty());
    pedalBehaviorLabel.setVisible (! model.zones.empty());
    int available = 0, missing = 0;
    for (const auto& z : model.zones)
        if (z.mapping.sample && z.problem.isEmpty()) ++available; else ++missing;
    playSummary.setText (model.zones.empty() ? "No instrument loaded" : String (available) + " playable recordings" +
        (missing ? " | " + String (missing) + " unavailable" : " | Ready to play"), dontSendNotification);
    const bool canRepair=std::any_of(model.zones.begin(),model.zones.end(),[](const auto& z){return !z.mapping.sample;});
    findMissing.setVisible(canRepair);
    findMissing.setEnabled(!importTask&&!importReview&&!guidedWindow);
    playHelp.setText(model.zones.empty()?"Open an instrument, choose New Instrument, or drop samples here.":
                     missing?"Some recordings need attention.":"Play your keyboard. Use Sound to shape the instrument.",dontSendNotification);
    const auto previous = articulationChoice.getSelectedId();
    auto next = plugin.articulations();
    std::erase_if (next, [&model] (const auto& a)
    {
        for (const auto& g : model.groups)
            if (a.id == "sampler-group-" + String (g.id))
                return g.playback.mute || std::none_of (model.zones.begin(), model.zones.end(), [&g](const auto& z)
                    { return z.folder == g.id && z.mapping.sample && z.problem.isEmpty(); });
        return true;
    });
    if (next != playableArticulations)
    {
        playableArticulations = std::move (next);
        articulationChoice.clear (dontSendNotification);
        for (std::size_t i=0; i<playableArticulations.size(); ++i)
            articulationChoice.addItem (playableArticulations[i].name, static_cast<int>(i)+1);
        // Do not claim an articulation is active just because it appears first.
        articulationChoice.setSelectedId (0, dontSendNotification);
    }
    else articulationChoice.setSelectedId (previous, dontSendNotification);
    articulationChoice.setEnabled (! playableArticulations.empty());
    articulationChoice.setTextWhenNothingSelected (playableArticulations.empty() ? "No mapped articulations" : "Choose an articulation");
    applyArticulation.setEnabled (articulationChoice.getSelectedId() > 0);
    for (auto* c : std::initializer_list<Component*> { &display, &samples, &filename, &mode, &loopEnabled, &envelope, &load, &locate, &remove, &editMapping, &meter, &audition, &crossfadeSlot, &crossfadeSlotLabel, &crossfadeCC, &crossfadeCCLabel,
        &sampleListTitle, &sampleListCount, &controllerToolsTitle, &sampleFilter, &selectMatches, &sampleRows, &splitSilence })
        c->setVisible (false);
    for (auto* c : { &attack, &decay, &sustain, &release, &gain, &tune, &root, &low, &high, &soft, &hard,
                     &zoneGain, &cents, &mapZoom, &mapPosition, &keySwitch, &ccNumber, &ccLow, &ccHigh, &fadeIn, &fadeOut, &crossfadeDirection, &crossfadeLow, &crossfadeHigh, &loopFade, &zoom, &position, &sampleStart, &sampleEnd, &loopStart, &loopEnd, &voices, &bend, &group, &sourceOffset, &velocityVolume, &modWheelVolume })
    { c->label.setVisible (c == &gain); c->slider.setVisible (c == &gain); }
}

void Editor::appearanceChanged()
{
    name.setFont (FontOptions (20, Font::bold));
    viewBadge.setFont(FontOptions(12));
    for (auto* label : { &preset, &filename, &status, &meter, &playSummary, &playHelp, &articulationLabel, &soundScope, &pedalBehaviorLabel, &crossfadeSlotLabel, &crossfadeCCLabel, &sampleListTitle, &sampleListCount, &controllerToolsTitle })
        label->setFont (FontOptions (12));
    for (auto* c : { &attack, &decay, &sustain, &release, &gain, &tune, &root, &low, &high, &soft, &hard,
                     &zoneGain, &cents, &mapZoom, &mapPosition, &keySwitch, &ccNumber, &ccLow, &ccHigh, &fadeIn, &fadeOut, &crossfadeDirection, &crossfadeLow, &crossfadeHigh, &loopFade, &zoom, &position, &sampleStart, &sampleEnd, &loopStart, &loopEnd, &voices, &bend, &group, &sourceOffset, &velocityVolume, &modWheelVolume })
    {
        c->label.setFont (FontOptions (13));
        const bool note=c==&root||c==&low||c==&high||c==&keySwitch;
        c->slider.setTextBoxStyle (c->slider.getTextBoxPosition(), false, appearance.span (note?67:64), appearance.control (23, 10));
    }
    for (auto* c : { &samplesLevel, &samplesPan, &synthLevel, &synthPan, &masterPan })
    {
        c->label.setFont (FontOptions (12));
        c->slider.setTextBoxStyle (Slider::TextBoxRight, false, appearance.span (52), appearance.control (23, 10));
    }
    for (auto* c : { &eqFrequency, &eqGain, &eqWidth })
    {
        c->label.setFont (FontOptions (13));
        c->slider.setTextBoxStyle (Slider::TextBoxBelow, false, appearance.span (78), appearance.control (23, 10));
    }
    for (auto* label : { &keyTitle, &velocityTitle, &controllerToolsTitle, &trimTitle, &loopTitle, &pitchTitle, &envelopeTitle, &eqTitle, &outputTitle, &articulationTitle })
    { label->setFont(FontOptions(14.f,Font::bold)); label->setColour(Label::textColourId,samplerColours::text); }
    ccLook.setColour(ComboBox::textColourId,samplerColours::text);
    ccLook.setColour(PopupMenu::backgroundColourId,samplerColours::panel);
    ccLook.setColour(PopupMenu::textColourId,samplerColours::text);
    ccLook.setColour(PopupMenu::highlightedBackgroundColourId,samplerColours::selected);
    ccLook.setColour(PopupMenu::highlightedTextColourId,samplerColours::text);
    sampleRows.setRowHeight(appearance.control(28, 8));
    viewport.setScrollBarThickness (appearance.scrollbar());
    keyboard.setKeyWidth (static_cast<float> (appearance.px (16)));
    refresh();
}

int Editor::minimumDockHeight() const
{
    return appearance.line (20, 1) + appearance.line (12, 5) + appearance.control (28, 12) + appearance.px (156);
}

String Editor::viewState() const { return String (static_cast<int> (page)); }

void Editor::restoreView (const String& stored)
{
    setPage (stored.isEmpty() ? Page::perform : static_cast<Page> (jlimit (0, 5, stored.getIntValue())));
}

void Editor::resized()
{
    const auto& m = appearance;
    const auto gap = m.px (9);
    const auto line = m.line (12, 5);
    const auto button = m.control (28, 12);
    auto area = getLocalBounds().reduced (m.px (10), m.px (8));
    const auto put = [gap] (Rectangle<int>& row, Component& c, int width)
    { c.setBounds(row.removeFromLeft(jmin(width,row.getWidth()))); row.removeFromLeft(gap); };
    const bool compactChrome=getWidth()>=m.span(700);
    auto header=area.removeFromTop(compactChrome ? m.px(48) : m.px(84)); headerFrame=header;
    auto row=compactChrome ? header.withSizeKeepingCentre(header.getWidth(),button) : header.removeFromBottom(button);
    const int actionWidth=jmin(m.span(72),row.getWidth()/10);
    helpButton.setBounds(row.removeFromRight(jmin(m.span(42),row.getWidth()/10))); row.removeFromRight(gap);
    savePreset.setBounds(row.removeFromRight(actionWidth)); row.removeFromRight(gap);
    loadPreset.setBounds(row.removeFromRight(actionWidth)); row.removeFromRight(gap);
    audition.setBounds(row.removeFromRight(actionWidth)); row.removeFromRight(gap);
    const int tabWidth=jmin(m.span(80),jmax(0,row.getWidth()/5));
    for(auto* tab:{&build,&basic,&play}) { tab->setBounds(row.removeFromRight(tabWidth)); row.removeFromRight(m.px(3)); }
    auto identity=compactChrome ? header.withX(row.getX()).withWidth(row.getWidth()) : header;
    if(compactChrome && identity.getWidth()>m.span(365)) identity.removeFromLeft(m.span(230));
    name.setBounds(identity.removeFromTop(m.line(18,2)));
    viewBadge.setBounds(identity.removeFromTop(line));
    viewBadge.setText(page==Page::mapping ? "01 / MAPPING DESK" : page==Page::loops ? "02 / SPLIT WORKBENCH" : page==Page::basic ? "03 / SOUND CONSOLE" : page==Page::perform ? "PLAY" : page==Page::groups ? "BUILD / GROUPS" : "BUILD / ADVANCED",dontSendNotification);
    if(importTask) viewBadge.setText(preset.getText(),dontSendNotification);
    else if(plugin.instrument().dirty) viewBadge.setText(viewBadge.getText()+" / UNSAVED",dontSendNotification);
    preset.setBounds({});
    if(importTask) cancelImport.setBounds(header.removeFromRight(m.span(110)));
    area.removeFromTop(m.px(5));
    if(page!=Page::perform && page!=Page::basic)
    {
        auto tools=area.removeFromTop(button);
        const int w=jmin(m.span(142),jmax(0,(tools.getWidth()-3*gap)/4));
        for(auto* tab:{&mapping,&loops,&groups,&advanced}) put(tools,*tab,w);
        area.removeFromTop(m.px(6));
    }
    const int footerHeight=jlimit(m.px(100),m.px(174),jmax(m.px(100),area.getHeight()/4));
    auto footer=area.removeFromBottom(footerHeight); footerFrame=footer;
    const int faderGap = m.px (3);
    const int bankWidth = jmin (m.span (280), footer.getWidth() * 3 / 10);
    const auto keyboardRegion = footer.withTrimmedLeft(bankWidth + gap);
    const int keyboardSpace = jmax (0, keyboardRegion.getWidth());
    constexpr int whiteKeys = 75;
    const auto keyWidth = jlimit (static_cast<float> (m.px (10)), static_cast<float> (m.px (16)),
                                  static_cast<float> (keyboardSpace) / whiteKeys);
    keyboard.setKeyWidth (keyWidth);
    const int keyArea = jmin (keyboardSpace, roundToInt (whiteKeys * keyWidth));
    const int keyboardHeight = jmax(1,footer.getHeight()-m.px(24));
    keyboard.setBounds (keyboardRegion.withHeight(keyboardHeight).withSizeKeepingCentre(keyArea,keyboardHeight));
    auto bank = footer.removeFromLeft (bankWidth);
    const int faderWidth = jmax (0, (bankWidth - 3 * faderGap) / 4);
    for (auto& fader : auditionFaders)
    {
        auto lane = bank.removeFromLeft (faderWidth);
        fader.cc.setBounds (lane.removeFromTop (jmin (lane.getHeight(), m.control (22, 7))));
        lane.removeFromTop (faderGap);
        fader.value.setBounds (lane);
        bank.removeFromLeft (faderGap);
    }
    area.removeFromBottom (gap);
    viewport.setBounds (area);

    const int width = jmax (1, viewport.getMaximumVisibleWidth() - viewport.getScrollBarThickness());
    if (page == Page::perform)
    {
        if(designedPlay && designedPlay->isVisible())
        {
            body.setSize(width,jmax(viewport.getHeight(),m.px(234)));
            auto ui=body.getLocalBounds().reduced(3);
            auto actions=ui.removeFromTop(button);
            put(actions,designButton,m.span(100));
            put(actions,standardPlayButton,m.span(152));
            ui.removeFromTop(gap);
            status.setBounds(ui.removeFromBottom(line));
            designedPlay->setBounds(ui);
            return;
        }
        const int pedalHeight = pedalBehavior.isVisible() ? button + gap : 0;
        const std::array pianoControls { &pianoVolume, &pianoDecay, &pianoCrossfade, &pianoRange };
        const auto visibleControls = static_cast<int> (std::count_if (pianoControls.begin(), pianoControls.end(),
            [] (const auto* c) { return c->slider.isVisible(); }));
        const int pianoColumns = width >= m.span (720) ? 4 : 2;
        const int pianoRows = (visibleControls + pianoColumns - 1) / pianoColumns;
        const int height = line * 3 + button * 3 + gap * 5 + (plugin.instrument().zones.empty() ? m.px(90) : 0) + pedalHeight + pianoRows * (line + button + gap);
        body.setSize (width, jmax (viewport.getHeight(), height));
        auto content = body.getLocalBounds();
        content = content.withSizeKeepingCentre (jmin (width, m.span (680)), content.getHeight());
        const int pianoGridWidth = content.getWidth();
        playSummary.setBounds (content.removeFromTop (line));
        playHelp.setBounds (content.removeFromTop (line));
        content.removeFromTop (gap);
        if (pedalHeight != 0)
        {
            auto pedalRow = content.removeFromTop (button);
            put (pedalRow, pedalBehaviorLabel, jmin (m.span (155), pedalRow.getWidth() / 2));
            pedalBehavior.setBounds (pedalRow.removeFromLeft (jmin (pedalRow.getWidth(), m.span (260))));
            content.removeFromTop (gap);
        }
        auto newRow=content.removeFromTop(button);
        designButton.setBounds(newRow.removeFromRight(jmin(m.span(103),newRow.getWidth()/4)).reduced(2));
        if(standardPlayButton.isVisible())
            standardPlayButton.setBounds(newRow.removeFromRight(jmin(m.span(142),newRow.getWidth()/3)).reduced(2));

        if(findMissing.isVisible())
        {
            findMissing.setBounds(newRow.removeFromRight(newRow.getWidth()/2).reduced(2));
            newRow.removeFromRight(gap);
        }
        createInstrument.setBounds(newRow.removeFromLeft(jmin(m.span(190),newRow.getWidth())));
        content.removeFromTop (gap);
        auto row = content.removeFromTop (button);
        put (row, articulationLabel, m.span (85));
        put (row, applyArticulation, jmin (m.span (145), row.getWidth()/2));
        articulationChoice.setBounds (row);
        content.removeFromTop (gap);
        row = content.removeFromTop (button);
        put (row, gain.label, m.span (85));
        gain.slider.setBounds (row.removeFromLeft (jmin (row.getWidth(), m.span (280))));
        content.removeFromTop (gap);
        const int columnWidth = (pianoGridWidth - (pianoColumns - 1) * gap) / pianoColumns;
        int column = 0;
        Rectangle<int> pianoRow;
        for (auto* c : pianoControls)
        {
            if (! c->slider.isVisible()) continue;
            if (column++ % pianoColumns == 0)
            {
                pianoRow = content.removeFromTop (line + button);
                content.removeFromTop (gap);
            }
            auto cell = pianoRow.removeFromLeft (columnWidth);
            pianoRow.removeFromLeft (gap);
            c->label.setBounds (cell.removeFromTop (line));
            c->slider.setBounds (cell);
        }
        status.setVisible (status.getText().isNotEmpty());
        status.setBounds (content.removeFromTop (line));
        if (plugin.instrument().zones.empty()) display.setBounds(content.removeFromTop(m.px(80)));
        return;
    }
    if(page==Page::mapping)
    {
        const int cell=m.control(26,10), heading=m.line(13,10);
        const int inspectorMin=heading*3+(line+cell)*2+cell*3+gap*3+m.px(95);
        const int top=button+gap;
        body.setSize(width,jmax(viewport.getHeight(),top+inspectorMin+line));
        auto content=body.getLocalBounds();
        auto actions=content.removeFromTop(button); content.removeFromTop(gap);
        const int actionW=jmin(m.span(110),jmax(0,(actions.getWidth()-m.span(350)-8*gap)/7));
        for(auto* c:{&load,&locate,&duplicate,&remove,&undo,&redo}) put(actions,*c,jmax(m.span(65),actionW));
        put(actions,splitSilence,jmin(m.span(140),actions.getWidth()/3));
        const int zoomW=jmax(0,actions.getWidth()/2);
        for(auto* c:{&mapZoom,&mapPosition}) { auto r=actions.removeFromLeft(zoomW); c->label.setBounds(r.removeFromLeft(jmin(m.span(72),r.getWidth()/2))); c->slider.setBounds(r); }
        status.setVisible(status.getText().isNotEmpty()); status.setBounds(content.removeFromBottom(line));
        auto left=content.removeFromLeft(roundToInt(width*listWidth)); listDivider.setBounds(content.removeFromLeft(gap));
        auto right=content.removeFromRight(jmin(m.span(360),width*39/100)); content.removeFromRight(gap); display.setBounds(content);
        sampleListTitle.setBounds(left.removeFromTop(heading));
        auto filter=left.removeFromTop(cell); selectMatches.setBounds(filter.removeFromRight(jmin(m.span(120),filter.getWidth()/2))); filter.removeFromRight(m.px(4)); sampleFilter.setBounds(filter);
        sampleListCount.setBounds(left.removeFromTop(line)); left.removeFromTop(line); sampleRows.setBounds(left);
        const auto field=[&](Rectangle<int> r,Control& c) { c.label.setBounds(r.removeFromLeft(jmin(m.span(62),r.getWidth()/3))); c.slider.setBounds(r); };
        const auto pair=[&](Control& a,Control& b) { auto r=right.removeFromTop(cell); auto first=r.removeFromLeft((r.getWidth()-gap)/2); r.removeFromLeft(gap); field(first,a); field(r,b); };
        const auto columns=[&](std::initializer_list<Control*> controls) { auto r=right.removeFromTop(line+cell); const int w=(r.getWidth()-int(controls.size()-1)*m.px(5))/int(controls.size()); for(auto* c:controls){ auto col=r.removeFromLeft(w); r.removeFromLeft(m.px(5)); c->label.setBounds(col.removeFromTop(line)); c->slider.setBounds(col); } };
        keyTitle.setBounds(right.removeFromTop(heading)); columns({&root,&low,&high}); right.removeFromTop(gap);
        velocityTitle.setBounds(right.removeFromTop(heading)); columns({&soft,&hard}); pair(fadeIn,fadeOut); field(right.removeFromTop(cell),zoneGain); right.removeFromTop(gap);
        auto fadeHeading=right.removeFromTop(heading); crossfadeSlot.setBounds(fadeHeading.removeFromRight(fadeHeading.getWidth()/2)); controllerToolsTitle.setBounds(fadeHeading);
        auto cc=right.removeFromTop(cell); fadeDirection.setBounds(cc.removeFromRight(cc.getWidth()/3)); cc.removeFromRight(m.px(5)); crossfadeCC.setBounds(cc);
        columns({&crossfadeLow,&crossfadeHigh}); right.removeFromTop(m.px(5)); fadeGraph.setBounds(right);
        crossfadeSlotLabel.setBounds({}); crossfadeCCLabel.setBounds({}); crossfadeDirection.label.setBounds({}); crossfadeDirection.slider.setBounds({});
        return;
    }
    if (page == Page::mapping || page == Page::groups)
    {
        const bool groupsPage = page == Page::groups;
        const bool wide = width >= m.span(720);
        const int toolColumns = wide ? 6 : 3;
        const int toolRows = 6 / toolColumns;
        const int topHeight = (toolRows + 1 + (groupsPage ? 1 : 0)) * (button + gap);
        const int statusHeight = line * 2;
        const int groupRow = line + button + m.px(4);
        const int compactButton = m.control(24, 9);
        const int inspectorRow = jmax(line, compactButton) + m.px(3);
        // Eight zone settings, five controller settings, and two section breaks.
        const int inspectorHeight = 8 * inspectorRow + 3 * line + m.px(65) + 2 * gap;
        const int groupPropsHeight = groupsPage && !wide ? 8 * groupRow : 0;
        const int groupActionHeight = 6 * (button + gap) + m.px(72);
        const int graphHeight = jmax(groupsPage ? jmax(m.px(265), groupActionHeight) : inspectorHeight,
                                    viewport.getHeight() - topHeight - statusHeight - groupPropsHeight);
        body.setSize(width, jmax(viewport.getHeight(), topHeight + graphHeight + groupPropsHeight + statusHeight));
        auto content = body.getLocalBounds();
        if (groupsPage) { samples.setBounds(content.removeFromTop(button)); content.removeFromTop(gap); }
        const std::array<Component*, 6> tools { &load, &locate, &duplicate, &undo, &redo, &remove };
        for (int rowIndex = 0; rowIndex < toolRows; ++rowIndex)
        {
            auto row = content.removeFromTop(button);
            for (int col = 0; col < toolColumns; ++col)
                put(row, *tools[static_cast<std::size_t>(rowIndex * toolColumns + col)], jmin(m.span(150), (width - (toolColumns - 1) * gap) / toolColumns));
            content.removeFromTop(gap);
        }
        auto zoomRow = content.removeFromTop(button);
        content.removeFromTop(gap);
        if (!groupsPage)
        {
            splitSilence.setBounds(zoomRow.removeFromRight(jmin(m.span(155), width / 3)));
            zoomRow.removeFromRight(gap);
        }
        const int zoomCell = zoomRow.getWidth() / 2;
        for (auto* c : { &mapZoom, &mapPosition })
        {
            auto cell = zoomRow.removeFromLeft(zoomCell);
            c->label.setBounds(cell.removeFromLeft(m.span(95)));
            c->slider.setBounds(cell.reduced(gap, 0));
        }
        auto graph = content.removeFromTop(graphHeight);
        if (groupsPage)
        {
            auto left = graph.removeFromLeft(jmin(m.span(160), width / 3));
            graph.removeFromLeft(gap);
            groupList.setVisible(false);
            groupName.setBounds(left.removeFromTop(button)); left.removeFromTop(gap);
            for (auto* action : { &moveGroup, &deleteGroup, &copyGroup, &importArticulation, &addGroup })
            { action->setBounds(left.removeFromBottom(button)); left.removeFromBottom(gap); }
            groupRows.setBounds(left);
            auto properties = wide ? graph.removeFromRight(m.span(220)) : content.removeFromTop(groupPropsHeight);
            if (wide) graph.removeFromRight(gap);
            display.setBounds(graph);
            auto row = properties.removeFromTop(button);
            groupMute.setBounds(row.removeFromLeft(row.getWidth() / 2)); groupSolo.setBounds(row);
            triggerLabel.setBounds(properties.removeFromTop(line)); triggerMode.setBounds(properties.removeFromTop(button)); properties.removeFromTop(gap);
            channelLabel.setBounds(properties.removeFromTop(line)); triggerChannel.setBounds(properties.removeFromTop(button)); properties.removeFromTop(gap);
            for (auto* c : { &keySwitch, &ccNumber, &ccLow, &ccHigh }) if (c->slider.isVisible())
            { auto cell = properties.removeFromTop(groupRow); c->label.setBounds(cell.removeFromTop(line)); c->slider.setBounds(cell.removeFromTop(button)); }
            releaseTrigger.setBounds(properties.removeFromTop(button));
        }
        else
        {
            // Independent list scroll, with the mapping and inspector both kept visible.
            auto left = graph.removeFromLeft(roundToInt(width * listWidth));
            listDivider.setBounds(graph.removeFromLeft(gap));
            const int rightWidth = jmin(m.span(410), width * (wide ? 39 : 53) / 100);
            auto right = graph.removeFromRight(rightWidth);
            graph.removeFromRight(gap);
            display.setBounds(graph);
            sampleListTitle.setBounds(left.removeFromTop(line));
            sampleFilter.setBounds(left.removeFromTop(compactButton));
            left.removeFromTop(m.px(3));
            selectMatches.setBounds(left.removeFromTop(compactButton));
            sampleListCount.setBounds(left.removeFromTop(line));
            sampleRows.setBounds(left);

            const auto field = [=](Rectangle<int> cell, Control& c)
            {
                c.label.setBounds(cell.removeFromLeft(jmin(m.span(65), cell.getWidth()/3)));
                c.slider.setBounds(cell);
            };
            const auto pair = [&](Control& a, Control& b)
            {
                auto row = right.removeFromTop(inspectorRow);
                auto first = row.removeFromLeft((row.getWidth()-gap)/2);
                row.removeFromLeft(gap); field(first, a); field(row, b);
            };
            keyTitle.setBounds(right.removeFromTop(line));
            field(right.removeFromTop(inspectorRow), root); pair(low, high);
            right.removeFromTop(gap);
            velocityTitle.setBounds(right.removeFromTop(line));
            pair(soft, hard); pair(fadeIn, fadeOut);
            field(right.removeFromTop(inspectorRow), zoneGain);
            right.removeFromTop(gap);
            controllerToolsTitle.setBounds(right.removeFromTop(line));
            crossfadeSlot.setBounds(right.removeFromTop(compactButton));
            crossfadeSlotLabel.setBounds({});
            right.removeFromTop(m.px(3));
            crossfadeCCLabel.setBounds({});
            auto ccRow = right.removeFromTop(compactButton);
            fadeDirection.setBounds(ccRow.removeFromRight(ccRow.getWidth()/3));
            ccRow.removeFromRight(m.px(3)); crossfadeCC.setBounds(ccRow);
            crossfadeDirection.slider.setBounds({}); crossfadeDirection.label.setBounds({});
            pair(crossfadeLow, crossfadeHigh);
            right.removeFromTop(m.px(3));
            fadeGraph.setBounds(right);

        }
        status.setVisible(groupsPage || status.getText().isNotEmpty());
        status.setBounds(content.removeFromTop(statusHeight));
        return;
    }
    if (page == Page::loops)
    {
        const int rowHeight = jmax(line, m.control(24,9)) + m.px(4);
        const int controlHeight = 10*rowHeight + 3*line + button*2 + gap*3;
        body.setSize(width, jmax(viewport.getHeight(), controlHeight + line));
        auto content=body.getLocalBounds();
        status.setVisible(status.getText().isNotEmpty()); status.setBounds(content.removeFromBottom(line));
        auto left=content.removeFromLeft(roundToInt(width*listWidth));
        listDivider.setBounds(content.removeFromLeft(gap));
        sampleListTitle.setBounds(left.removeFromTop(line)); sampleFilter.setBounds(left.removeFromTop(button));
        selectMatches.setBounds(left.removeFromTop(button)); sampleListCount.setBounds(left.removeFromTop(line)); left.removeFromTop(line); sampleRows.setBounds(left);
        auto right=content.removeFromRight(jmin(m.span(340), width*37/100)); content.removeFromRight(gap);
        const auto place=[&](Control& c)
        {
            auto row=right.removeFromTop(rowHeight);
            c.label.setBounds(row.removeFromLeft(jmin(m.span(145),row.getWidth()/2)));
            c.slider.setBounds(row);
        };
        trimTitle.setBounds(right.removeFromTop(line)); place(sampleStart); place(sampleEnd);
        right.removeFromTop(gap); loopTitle.setBounds(right.removeFromTop(line));
        auto options=right.removeFromTop(button); loopEnabled.setBounds(options.removeFromLeft(options.getWidth()/2)); mode.setBounds(options);
        place(loopStart); place(loopEnd); place(loopFade);
        right.removeFromTop(gap); pitchTitle.setBounds(right.removeFromTop(line));
        analyzePitch.setBounds(right.removeFromTop(button)); place(root); place(cents);
        right.removeFromTop(gap); place(zoom); place(position);
        auto actions=right.removeFromTop(button); playView.setBounds(actions.removeFromLeft(actions.getWidth()/2)); splitSilence.setBounds(actions);
        filename.setBounds(content.removeFromTop(line));
        const bool loaded=zone() && zone()->mapping.sample;
        const int waveHeight=loaded ? roundToInt((content.getHeight()-gap)*(1-splitRatio)) : jmin(m.px(65),content.getHeight()/4);
        display.setBounds(content.removeFromBottom(waveHeight));
        waveDivider.setBounds(content.removeFromBottom(gap)); splitMap.setBounds(content);
        return;
    }
    if(page==Page::basic)
    {
        const int dial=m.px(94)+line, wave=m.px(76), heading=m.line(13,13);
        const int outputKnob=m.control(78,20);
        const int mixHeight=heading + line + outputKnob + 6*(line+button) + gap*2;
        const int minimum=jmax(heading+dial+m.px(115)+wave+line*3+gap*3,
                               mixHeight+wave+line*2+button+gap*2);
        body.setSize(width,jmax(viewport.getHeight(),minimum));
        auto content=body.getLocalBounds();
        auto actions=content.removeFromTop(button);
        fxRackButton.setBounds(actions.removeFromRight(jmin(m.span(126),actions.getWidth()/4)));
        actions.removeFromRight(gap);
        for(auto* action:{&load,&locate,&editMapping}) if(action->isVisible()) put(actions,*action,jmin(m.span(130),width/4));
        soundScope.setBounds(actions); if(samples.isVisible()) samples.setBounds(actions.removeFromRight(actions.getWidth()/2));
        content.removeFromTop(gap);
        status.setVisible(status.getText().isNotEmpty()); status.setBounds(content.removeFromBottom(line));
        auto context=content.removeFromBottom(wave+line); filename.setBounds(context.removeFromTop(line)); display.setBounds(context); content.removeFromBottom(gap);
        auto articulations=content.removeFromLeft(jmin(m.span(200),width*18/100)); content.removeFromLeft(gap);
        articulationTitle.setBounds(articulations.removeFromTop(heading)); soundArticulations.setBounds(articulations);
        const int outputW=jmin(m.span(245),content.getWidth()*25/100);
        auto output=content.removeFromRight(outputW); content.removeFromRight(gap);
        auto env=content.removeFromLeft((content.getWidth()-gap)*52/100); content.removeFromLeft(gap); auto eq=content;
        envelopeTitle.setBounds(env.removeFromTop(heading)); eqTitle.setBounds(eq.removeFromTop(heading)); outputTitle.setBounds(output.removeFromTop(heading));
        auto envDials=env.removeFromBottom(dial); auto eqDials=eq.removeFromBottom(dial);
        envelope.setBounds(env.reduced(m.px(5))); owned[0]->setBounds(envelope.getLocalBounds()); eqGraph.setBounds(eq.reduced(m.px(5)));
        const auto dials=[&](Rectangle<int> row,std::initializer_list<Control*> controls){ const int w=row.getWidth()/int(controls.size()); for(auto* c:controls){auto r=row.removeFromLeft(w).reduced(m.px(3),0); c->label.setBounds(r.removeFromTop(line)); c->slider.setBounds(r);} };
        dials(envDials,{&attack,&decay,&sustain,&release}); dials(eqDials,{&eqFrequency,&eqGain,&eqWidth});
        gain.label.setBounds(output.removeFromTop(line)); gain.slider.setBounds(output.removeFromTop(outputKnob));
        output.removeFromTop(gap);
        for (auto* c : { &masterPan, &samplesLevel, &samplesPan, &synthLevel, &synthPan, &tune })
        {
            c->label.setBounds(output.removeFromTop(line));
            c->slider.setBounds(output.removeFromTop(button));
        }
        return;
    }
    const int waveform = page == Page::basic ? jlimit (m.px (125), m.px (380), viewport.getHeight() * 2 / 5)
                                             : jlimit (m.px (230), m.px (720), viewport.getHeight() - m.px (225));
    const int dialHeight = m.px (74) + line;
    const int gridColumns = page == Page::mapping ? (width < m.span (495) ? 3 : 4)
        : page == Page::loops ? (width >= m.span (720) ? 3 : 2) : (width < m.span (500) ? 2 : 3);
    const int cells = page == Page::mapping || page == Page::groups ? 8 : page == Page::loops ? 7 : page == Page::basic ? 2 : (sourceOffset.slider.isVisible()?8:7);
    const int rows = (cells + gridColumns - 1) / gridColumns;
    const int actionMinimum = m.span (132);
    const int actionColumns = jlimit (1, 4, (width + gap) / (actionMinimum + gap));
    std::array<Component*, 4> actions {};
    int actionCount = 0;
    for (auto* action : { &load, &locate, &remove, &editMapping })
        if (action->isVisible()) actions[static_cast<std::size_t> (actionCount++)] = action;
    const int actionRows = (actionCount + actionColumns - 1) / actionColumns;
    const bool sampleList = page != Page::basic || samples.isVisible();
    const bool hasWaveform = page != Page::advanced;
    const bool sampleName = page == Page::basic || page == Page::loops;
    const bool hasStatus = status.getText().isNotEmpty();
    const int builderRows = (page == Page::mapping ? 1 : page == Page::groups ? 3 : 0);
    const int height = builderRows * (button + gap) + (actionRows + (sampleList ? 1 : 0)) * (button + gap)
        + (sampleName ? line : 0) + (hasWaveform ? waveform + gap : 0) + (hasStatus ? line + gap : 0)
        + (page == Page::basic ? 2 * dialHeight + 2 * gap + line * 2 : 0)
        + (page == Page::loops ? button + gap : 0)
        + rows * (line + button + gap) + (page == Page::advanced
            ? line * 5 + button * 2 + gap * 3 + ((4 + gridColumns - 1)/gridColumns)*(line+button+gap) : 0);
    body.setSize (width, jmax (viewport.getHeight(), height));
    auto content = body.getLocalBounds();
    if (page == Page::advanced)
        content = content.withSizeKeepingCentre (jmin (width, m.span (840)), content.getHeight());
    if (page == Page::mapping || page == Page::groups)
    {
        auto row = content.removeFromTop (button);
        put (row, duplicate, m.span (140)); put (row, undo, m.span (70)); put (row, redo, m.span (70));
        content.removeFromTop (gap);
    }
    if (page == Page::groups)
    {
        auto row = content.removeFromTop (button);
        put (row, groupList, width / 2 - gap); put (row, groupName, width / 2 - gap);
        content.removeFromTop (gap); row = content.removeFromTop (button);
        put (row, addGroup, width / 5 - gap); put (row, copyGroup, width / 5 - gap); put (row, importArticulation, width / 5 - gap); put (row, deleteGroup, width / 5 - gap); put (row, moveGroup, width / 5 - gap);
        content.removeFromTop (gap);
    }
    if (sampleList)
    {
        auto row = content.removeFromTop (button);
        put (row, samples, jmin (m.span (480), width));
        content.removeFromTop (gap);
    }
    for (int first = 0; first < actionCount; first += actionColumns)
    {
        auto row = content.removeFromTop (button);
        const auto w = jmin (m.span (146), (width - gap * (actionColumns - 1)) / actionColumns);
        for (int i = first; i < jmin (first + actionColumns, actionCount); ++i)
            put (row, *actions[static_cast<std::size_t> (i)], w);
        content.removeFromTop (gap);
    }
    if (page == Page::basic) soundScope.setBounds (content.removeFromTop (line * 2));
    if (page == Page::basic || page == Page::loops)
        filename.setBounds (content.removeFromTop (line));
    if (page != Page::advanced)
        {
            auto graph = content.removeFromTop (waveform);
            if (page == Page::groups) { groupRows.setBounds (graph.removeFromLeft (jmin (m.span (180), width / 3))); graph.removeFromLeft (gap); }
            display.setBounds (graph);
        }
    content.removeFromTop (gap);
    status.setVisible (hasStatus);
    if (hasStatus)
    {
        status.setBounds (content.removeFromTop (line));
        content.removeFromTop (gap);
    }

    const auto placeGrid = [=, &content] (std::initializer_list<Control*> items, int columns)
    {
        auto list = items.begin();
        int remaining = static_cast<int> (items.size());
        while (remaining > 0)
        {
            auto row = content.removeFromTop (line + button);
            const auto cellWidth = jmax (1, (row.getWidth() - (columns - 1) * gap) / columns);
            for (int i = 0; i < columns && remaining > 0; ++i, --remaining, ++list)
            {
                auto cell = row.removeFromLeft (cellWidth);
                (*list)->label.setBounds (cell.removeFromTop (line));
                (*list)->slider.setBounds (cell.removeFromLeft (jmin (cell.getWidth(), m.span (310))));
                row.removeFromLeft (gap);
            }
            content.removeFromTop (gap);
        }
    };

    if (page == Page::basic)
    {
        auto shape = content.removeFromTop (dialHeight);
        auto dials = shape.removeFromLeft (shape.getWidth() * 2 / 3);
        const auto dialWidth = dials.getWidth() / 4;
        for (auto* c : { &attack, &decay, &sustain, &release })
        {
            auto cell = dials.removeFromLeft (dialWidth);
            c->label.setBounds (cell.removeFromTop (line));
            c->slider.setBounds (cell);
        }
        envelope.setBounds (shape.reduced (gap));
        owned[0]->setBounds (envelope.getLocalBounds());
        content.removeFromTop (gap);
        placeGrid ({ &tune, &gain }, 2);
        auto eq = content.removeFromTop (dialHeight);
        const int eqWidthEach = jmin (eq.getWidth() / 3, m.span (170));
        for (auto* c : { &eqFrequency, &eqGain, &eqWidth })
        {
            auto cell = eq.removeFromLeft (eqWidthEach);
            c->label.setBounds (cell.removeFromTop (line));
            c->slider.setBounds (cell);
        }
    }
    else if (page == Page::mapping || page == Page::groups)
        placeGrid ({ &root, &low, &high, &soft, &hard, &zoneGain, &cents, &group }, gridColumns);
    else if (page == Page::loops)
    {
        auto options = content.removeFromTop (button);
        const int cell = (options.getWidth() - 3 * gap) / 4;
        for (Component* c : std::initializer_list<Component*>{ &mode, &loopEnabled, &playView, &analyzePitch })
            put (options, *c, jmax (1, cell));
        content.removeFromTop (gap);
        placeGrid ({ &zoom, &position, &sampleStart, &sampleEnd, &loopStart, &loopEnd }, 2);
    }
    else
    {
        if(sourceOffset.slider.isVisible())placeGrid ({ &voices, &bend, &tune, &group, &cents, &velocityVolume, &modWheelVolume, &sourceOffset }, gridColumns);
        else placeGrid ({ &voices, &bend, &tune, &group, &cents, &velocityVolume, &modWheelVolume }, gridColumns);
        pedalBehaviorLabel.setBounds (content.removeFromTop (line));
        pedalBehavior.setBounds (content.removeFromTop (button));
        content.removeFromTop (gap);
        meter.setBounds (content.removeFromTop (line * 3));
        content.removeFromTop(gap);
        synthLayerTitle.setBounds(content.removeFromTop(line));
        synthSound.setBounds(content.removeFromTop(button));
        content.removeFromTop(gap);
        placeGrid({ &synthLow, &synthHigh, &synthCC, &synthSwitch },gridColumns);
    }
}

Editor::SamplerLook::SamplerLook()
{
    setColourScheme(getDarkColourScheme());
    setColour(Label::textColourId,samplerColours::text);
    setColour(ComboBox::textColourId,samplerColours::text);
    setColour(ComboBox::backgroundColourId,samplerColours::inset);
    setColour(ComboBox::outlineColourId,samplerColours::outline);
    setColour(PopupMenu::backgroundColourId,samplerColours::panel);
    setColour(PopupMenu::textColourId,samplerColours::text);
    setColour(PopupMenu::highlightedBackgroundColourId,samplerColours::selected);
    setColour(PopupMenu::highlightedTextColourId,Colours::white);
    setColour(Slider::textBoxTextColourId,samplerColours::text);
    setColour(Slider::textBoxBackgroundColourId,samplerColours::inset);
    setColour(Slider::textBoxOutlineColourId,samplerColours::outline);
    setColour(Slider::thumbColourId,samplerColours::action);
    setColour(TextEditor::backgroundColourId,samplerColours::inset);
    setColour(TextEditor::textColourId,samplerColours::text);
    setColour(TextEditor::outlineColourId,samplerColours::outline);
    setColour(TextEditor::focusedOutlineColourId,samplerColours::action);
    setColour(ListBox::backgroundColourId,samplerColours::inset);
    setColour(ScrollBar::thumbColourId,samplerColours::outline);
}
Font Editor::SamplerLook::getLabelFont(Label& l) { return l.getFont().withHeight(appearance.fontSize(l.getFont().getHeight())); }
Font Editor::SamplerLook::getComboBoxFont(ComboBox&) { return FontOptions(12.f); }
Font Editor::SamplerLook::getTextButtonFont(TextButton&,int h) { return FontOptions(jmin(appearance.fontSize(13.f),h*.65f)); }
Font Editor::SamplerLook::getPopupMenuFont() { return uiFont(14.f); }
void Editor::SamplerLook::drawButtonBackground(Graphics& g,Button& b,const Colour&,bool over,bool down)
{
    auto r=b.getLocalBounds().toFloat().reduced(.7f);
    const bool selected=b.getToggleState() || (b.isEnabled() && b.findColour(TextButton::buttonColourId)==samplerColours::action);
    const auto top=selected ? samplerColours::selectionTop : (over ? samplerColours::hover : samplerColours::control);
    const auto bottom=selected ? samplerColours::selectionBottom : (down ? samplerColours::rail : samplerColours::inset);
    g.setGradientFill(ColourGradient(top,r.getX(),r.getY(),bottom,r.getX(),r.getBottom(),false));
    g.fillRoundedRectangle(r,4);
    g.setColour(selected ? samplerColours::action : samplerColours::outline); g.drawRoundedRectangle(r,4,1);
    g.setColour(Colours::black.withAlpha(.3f)); g.drawHorizontalLine(roundToInt(r.getBottom()-1),r.getX()+4,r.getRight()-4);
}
void Editor::SamplerLook::drawComboBox(Graphics& g,int w,int h,bool,int,int,int,int,ComboBox& box)
{
    auto r=Rectangle<float>(0,0,float(w),float(h)).reduced(.7f);
    g.setGradientFill(ColourGradient(samplerColours::control,0,0,samplerColours::inset,0,float(h),false)); g.fillRoundedRectangle(r,3);
    g.setColour(box.hasKeyboardFocus(true) ? samplerColours::action : samplerColours::outline); g.drawRoundedRectangle(r,3,1);
    Path arrow; const float x=w-12.f,y=h*.5f; arrow.addTriangle(x-4,y-2,x+4,y-2,x,y+3);
    g.setColour(samplerColours::action); g.fillPath(arrow);
}
void Editor::SamplerLook::drawRotarySlider(Graphics& g,int x,int y,int w,int h,float value,float start,float end,Slider& slider)
{
    const float diameter=jmax(4.f,jmin(float(w),float(h))-10.f);
    auto knob=Rectangle<float>(diameter,diameter).withCentre({x+w*.5f,y+h*.5f});
    auto shadow=knob.translated(0,3).expanded(3); g.setColour(Colours::black.withAlpha(.55f)); g.fillEllipse(shadow);
    g.setGradientFill(ColourGradient(samplerColours::metalLight,knob.getX(),knob.getY(),samplerColours::metalDark,knob.getRight(),knob.getBottom(),false)); g.fillEllipse(knob);
    g.setColour(samplerColours::metalRim); g.drawEllipse(knob,1.1f);
    auto face=knob.reduced(3);
    g.setGradientFill(ColourGradient(samplerColours::knobLight,face.getX(),face.getY(),samplerColours::knobDark,face.getRight(),face.getBottom(),false)); g.fillEllipse(face);
    g.setColour(samplerColours::thumbTop.withAlpha(.35f)); g.drawEllipse(face.reduced(1),.8f);
    const auto centre=face.getCentre(); const float angle=start+value*(end-start),radius=face.getWidth()*.5f;
    const Point<float> tip {centre.x+std::sin(angle)*radius*.82f,centre.y-std::cos(angle)*radius*.82f};
    const Point<float> inner {centre.x+std::sin(angle)*radius*.52f,centre.y-std::cos(angle)*radius*.52f};
    g.setColour(slider.isEnabled() ? samplerColours::action : samplerColours::subtle); g.drawLine({inner,tip},2.4f);
}
void Editor::SamplerLook::drawLinearSlider(Graphics& g,int x,int y,int w,int h,float pos,float,float,Slider::SliderStyle style,Slider& slider)
{
    const bool vertical=style==Slider::LinearVertical;
    const float cx=x+w*.5f,cy=y+h*.5f;
    g.setColour(samplerColours::rail);
    if(vertical) g.fillRoundedRectangle(cx-2,float(y),4,float(h),2); else g.fillRoundedRectangle(float(x),cy-2,float(w),4,2);
    g.setColour(samplerColours::action.withAlpha(slider.isEnabled()? .8f:.3f));
    if(vertical) g.fillRect(cx-1,pos,2.f,jmax(0.f,y+h-pos)); else g.fillRect(float(x),cy-1,jmax(0.f,pos-x),2.f);
    auto thumb=vertical ? Rectangle<float>(18,9).withCentre({cx,pos}) : Rectangle<float>(10,16).withCentre({pos,cy});
    g.setColour(Colours::black.withAlpha(.7f)); g.fillRoundedRectangle(thumb.translated(0,2).expanded(1),2);
    g.setGradientFill(ColourGradient(samplerColours::thumbTop,thumb.getX(),thumb.getY(),samplerColours::thumbBottom,thumb.getX(),thumb.getBottom(),false)); g.fillRoundedRectangle(thumb,2);
    g.setColour(samplerColours::thumbTop); g.drawRoundedRectangle(thumb,2,.7f);
}

void Editor::SoundArticulations::paint(Graphics& g)
{
    auto items=owner.plugin.articulations();
    std::erase_if(items,[&](const auto& a) { for(const auto& group:owner.plugin.instrument().groups) if(a.id=="sampler-group-"+String(group.id)) return group.playback.mute || std::none_of(owner.plugin.instrument().zones.begin(),owner.plugin.instrument().zones.end(),[&](const auto& z){return z.folder==group.id && z.mapping.sample && z.problem.isEmpty();}); return true; });
    auto area=getLocalBounds().reduced(6);
    const int row=appearance.control(40,14);
    if(items.empty()) { g.setColour(samplerColours::secondary);g.setFont(uiFont(12));g.drawFittedText("No mapped articulations\n\nAssign switches in Build / Groups.",area,Justification::topLeft,4);return; }
    for(const auto& item:items)
    {
        auto r=area.removeFromTop(row).reduced(0,3);
        if(r.getBottom()>getHeight()) break;
        const bool active=owner.plugin.articulationActive(item,1);
        if(active) {g.setGradientFill(ColourGradient(samplerColours::selectionTop,0,float(r.getY()),samplerColours::selectionBottom,0,float(r.getBottom()),false));g.fillRoundedRectangle(r.toFloat(),4);g.setColour(samplerColours::focus);g.drawRoundedRectangle(r.toFloat(),4,1);}
        g.setColour(active ? samplerColours::action : samplerColours::outline);g.fillEllipse(float(r.getX()+5),float(r.getCentreY()-3),6,6);
        auto label=r.withTrimmedLeft(17);auto key=label.removeFromRight(jmin(appearance.span(48),label.getWidth()/3));
        g.setColour(samplerColours::text);g.setFont(uiFont(13));g.drawFittedText(item.name,label,Justification::centredLeft,1);
        g.setColour(samplerColours::keyswitch);g.setFont(uiFont(11));g.drawText(item.message==studio::ArticulationMessage::keyswitch ? noteName(item.number) : "CC"+String(item.number),key,Justification::centredRight);
    }
}
void Editor::SoundArticulations::mouseDown(const MouseEvent& event)
{
    auto items=owner.plugin.articulations();
    std::erase_if(items,[&](const auto& a) { for(const auto& group:owner.plugin.instrument().groups) if(a.id=="sampler-group-"+String(group.id)) return group.playback.mute || std::none_of(owner.plugin.instrument().zones.begin(),owner.plugin.instrument().zones.end(),[&](const auto& z){return z.folder==group.id && z.mapping.sample && z.problem.isEmpty();}); return true; });
    const int index=(event.y-6)/appearance.control(40,14);
    if(event.y>=6 && isPositiveAndBelow(index,int(items.size()))) { owner.plugin.sendArticulation(items[size_t(index)]); repaint(); }
}

Font Editor::CompactCCLook::getLabelFont(Label&) { return uiFont(12.f); }
Font Editor::CompactCCLook::getPopupMenuFont() { return uiFont(14.f); }
void Editor::CompactCCLook::positionComboBoxText(ComboBox& box, Label& label)
{
    label.setBounds(2,1,jmax(0,box.getWidth()-appearance.px(13)),jmax(0,box.getHeight()-2));
    label.setJustificationType(Justification::centred);
}
void Editor::CompactCCLook::drawComboBox(Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box)
{
    const auto bounds=Rectangle<float>(0,0,float(w),float(h)).reduced(.5f);
    g.setColour(samplerColours::control); g.fillRoundedRectangle(bounds,3);
    g.setColour(box.hasKeyboardFocus(true) ? samplerColours::focus : samplerColours::divider); g.drawRoundedRectangle(bounds,3,1);
    const float x=float(w-appearance.px(7)), y=h*.5f;
    Path arrow; arrow.addTriangle(x-3,y-1,x+3,y-1,x,y+2);
    g.setColour(samplerColours::text); g.fillPath(arrow);
}

void Editor::labelTextChanged(Label* label)
{
    // JUCE first commits the textbox to its slider. A value equal to the lead
    // zone normally produces no value event, but explicitly typing it into a
    // mixed field must still apply it to the other selected zones.
    for (auto* c : { &root, &low, &high, &soft, &hard, &fadeIn, &fadeOut, &zoneGain, &crossfadeLow, &crossfadeHigh })
        if (!updating && c->mixed && c->slider.isParentOf(label) && label->getText() != "Mixed"
            && c->slider.getValue() == c->mixedValue)
        {
            c->mixed=false;
            if (c->slider.onValueChange) c->slider.onValueChange();
        }
}

void Editor::PanelBody::paint(Graphics& g)
{
    const auto panel=[&](Rectangle<int> bounds,int header=0)
    {
        if(bounds.isEmpty()) return;
        auto r=bounds.toFloat().expanded(5);
        g.setGradientFill(ColourGradient(samplerColours::control,r.getX(),r.getY(),samplerColours::inset,r.getX(),r.getBottom(),false));g.fillRoundedRectangle(r,5);
        g.setColour(samplerColours::outline.withAlpha(.8f));g.drawRoundedRectangle(r,5,1);
        g.setColour(samplerColours::rail);g.drawRoundedRectangle(r.expanded(1),5,1);
        if(header>0){const float y=float(bounds.getY()+header);g.setColour(samplerColours::stroke.withAlpha(.5f));g.drawHorizontalLine(roundToInt(y),r.getX()+8,r.getRight()-8);}
    };
    const int heading=appearance.line(13,10);
    if(owner.page==Page::basic)
    {
        const int bottom=owner.release.slider.getBottom();
        panel(owner.articulationTitle.getBounds().getUnion(owner.soundArticulations.getBounds()),heading);
        panel(owner.envelopeTitle.getBounds().getUnion(owner.release.slider.getBounds()).getUnion(owner.envelope.getBounds()),heading);
        panel(owner.eqTitle.getBounds().getUnion(owner.eqWidth.slider.getBounds()).getUnion(owner.eqGraph.getBounds()),heading);
        panel(owner.outputTitle.getBounds().withBottom(bottom),heading);
    }
    if(owner.page==Page::mapping)
    {
        panel(owner.keyTitle.getBounds().getUnion(owner.high.slider.getBounds()),heading);
        panel(owner.velocityTitle.getBounds().getUnion(owner.zoneGain.slider.getBounds()),heading);
        panel(owner.controllerToolsTitle.getBounds().getUnion(owner.fadeGraph.getBounds()),heading);
    }
    if(owner.page==Page::mapping || owner.page==Page::loops)
    {
        panel(owner.sampleListTitle.getBounds().getUnion(owner.sampleRows.getBounds()),heading);
        auto columns=owner.sampleRows.getBounds().withY(owner.sampleRows.getY()-appearance.line(12,5)).withHeight(appearance.line(12,5)).reduced(6,0);
        g.setColour(samplerColours::panel);g.fillRect(columns.expanded(5,0));g.setFont(uiFont(11));g.setColour(samplerColours::secondary);
        auto vel=columns.removeFromRight(jmin(54,columns.getWidth()/3));auto key=columns.removeFromRight(jmin(42,columns.getWidth()/3));
        g.drawText("VEL",vel,Justification::centredRight);g.drawText("KEY",key,Justification::centred);g.drawText("SAMPLE",columns.withTrimmedLeft(16),Justification::centredLeft);
    }
    if(owner.page==Page::loops)
    {
        const int right=owner.loopFade.slider.getRight();
        panel(Rectangle<int>(owner.trimTitle.getX(),owner.trimTitle.getY(),right-owner.trimTitle.getX(),owner.sampleEnd.slider.getBottom()-owner.trimTitle.getY()),heading);
        panel(Rectangle<int>(owner.loopTitle.getX(),owner.loopTitle.getY(),right-owner.loopTitle.getX(),owner.loopFade.slider.getBottom()-owner.loopTitle.getY()),heading);
        panel(Rectangle<int>(owner.pitchTitle.getX(),owner.pitchTitle.getY(),right-owner.pitchTitle.getX(),owner.cents.slider.getBottom()-owner.pitchTitle.getY()),heading);
    }
}

void Editor::EqGraph::paint(Graphics& g)
{
    g.fillAll(samplerColours::canvas);
    auto plot=getLocalBounds().reduced(10,8).toFloat();
    g.setColour(samplerColours::secondary); g.setFont(uiFont(11));
    g.drawText("+18 dB",plot.removeFromTop(16),Justification::centredLeft);
    auto caption=plot.removeFromBottom(18);

    if (plot.getHeight()<8) return;
    const auto& s=owner.plugin.instrument().settings;
    const double rate=std::clamp(owner.plugin.meterSampleRate(),8000.,384000.);
    const auto c=studio::fx::Biquad::make(s.eqDb == 0 ? 0 : 1,s.eqHz,s.eqDb,s.eqQ,rate);
    const double maxHz=jmin(20000.,rate*.49);
    const auto tickText=[](int hz) { return hz<1000 ? String(hz) : String(hz/1000)+"k"; };
    const auto tickBounds=[&](int hz)
    {
        const float x=plot.getX()+plot.getWidth()*float(std::log(hz/20.)/std::log(maxHz/20.));
        const float width=GlyphArrangement::getStringWidth(g.getCurrentFont(),tickText(hz))+4;
        return Rectangle<float>(jlimit(plot.getX(),jmax(plot.getX(),plot.getRight()-width),x-width/2),caption.getY(),width,caption.getHeight());
    };
    int finalTick=20;
    for(int hz:{20,100,1000,10000,20000}) if(hz<=maxHz) finalTick=hz;
    const auto lastTickBounds=tickBounds(finalTick);
    float previousRight=plot.getX()-4;
    for (int hz : {20,100,1000,10000,20000}) if (hz<=maxHz)
    {
        const float x=plot.getX()+plot.getWidth()*float(std::log(hz/20.)/std::log(maxHz/20.));
        g.setColour(samplerColours::control); g.drawVerticalLine(roundToInt(x),plot.getY(),plot.getBottom());
        const auto label=tickBounds(hz);
        if(label.getX()<previousRight+3 || (hz!=finalTick && label.getRight()+3>lastTickBounds.getX())) continue;
        g.setColour(samplerColours::secondary);g.drawText(tickText(hz),label,Justification::centred);
        previousRight=label.getRight();
    }
    for (int db : {-18,0,18})
    {
        g.setColour(samplerColours::control); const float y=plot.getCentreY()-plot.getHeight()*db/36.f;
        g.drawHorizontalLine(roundToInt(y),plot.getX(),plot.getRight());
    }
    Path response;
    for(int i=0;i<=240;++i)
    {
        const double hz=20*std::pow(maxHz/20.,i/240.);
        const auto z=std::polar(1.,-2*std::numbers::pi*hz/rate);
        const auto h=(c.b0+c.b1*z+c.b2*z*z)/(1.+c.a1*z+c.a2*z*z);
        const double db=20*std::log10(jmax(1e-9,std::abs(h)));
        const float x=plot.getX()+plot.getWidth()*i/240.f,y=plot.getCentreY()-plot.getHeight()*float(db)/36.f;
        if (!i) response.startNewSubPath(x,y); else response.lineTo(x,y);
    }
    g.setColour(samplerColours::action); g.strokePath(response,PathStrokeType(2.f));
    g.setColour(samplerColours::secondary); g.drawText("-18 dB",plot.toNearestInt().removeFromBottom(16),Justification::centredLeft);
}

void Editor::StateGraph::paint(Graphics& g)
{
    g.fillAll(samplerColours::inset);
    auto bounds=getLocalBounds().reduced(6);
    g.setFont(uiFont(10));g.setColour(samplerColours::secondary);g.drawText("HELD-NOTE CC GAIN / CHANNEL 1",bounds.removeFromTop(appearance.line(10,4)),Justification::centredLeft);
    auto plot=bounds.withTrimmedLeft(27).withTrimmedRight(8).withTrimmedBottom(18).toFloat();
    if(plot.getHeight()<12) return;
    for(int n=0;n<=4;++n)
    {
        const float y=plot.getBottom()-plot.getHeight()*n/4.f;
        g.setColour(samplerColours::divider);g.drawHorizontalLine(roundToInt(y),plot.getX(),plot.getRight());
        g.setColour(samplerColours::secondary);g.drawText(String(n*.25,2),Rectangle<float>(0,y-7,27,14),Justification::centredRight);
    }
    for(int v:{0,32,64,96,127})
    {
        const float x=plot.getX()+plot.getWidth()*v/127.f;
        g.setColour(samplerColours::divider);g.drawVerticalLine(roundToInt(x),plot.getY(),plot.getBottom());
        g.setColour(samplerColours::secondary);g.drawText(String(v),Rectangle<float>(x-12,plot.getBottom()+2,24,15),Justification::centred);
    }
    auto chosen=owner.selectedZones;if(chosen.empty())chosen.insert(owner.selection);
    int count=0;
    for(int index:chosen)
    {
        if(!isPositiveAndBelow(index,int(owner.plugin.instrument().zones.size()))) continue;
        const auto& zone=owner.plugin.instrument().zones[size_t(index)].mapping;
        const auto& fade=zone.controllerFades[owner.selectedCrossfadeSlot()];if(fade.number<0)continue;
        Path path;
        for(int cc=0;cc<=127;++cc)
        {
            float gain=1;
            for(const auto& f:zone.controllerFades)if(f.number>=0)gain*=f.gain(f.number==fade.number?cc:owner.plugin.controllerValue(f.number));
            const float x=plot.getX()+plot.getWidth()*cc/127.f,y=plot.getBottom()-plot.getHeight()*gain;
            if(cc==0)path.startNewSubPath(x,y);else path.lineTo(x,y);
        }
        g.setColour(fade.falling?samplerColours::secondary:samplerColours::action);g.strokePath(path,PathStrokeType(1.8f));
        if(count++==0)
        {
            const int current=owner.plugin.controllerValue(fade.number);const float x=plot.getX()+plot.getWidth()*current/127.f;
            const float dash[]{3,3};g.setColour(samplerColours::secondary);g.drawDashedLine(Line<float>(x,plot.getY(),x,plot.getBottom()),dash,2,1);
            auto tag=Rectangle<float>(jlimit(plot.getX(),jmax(plot.getX(),plot.getRight()-65),x-30),plot.getY()+2,65,17);
            g.setColour(samplerColours::panel);g.fillRoundedRectangle(tag,3);g.setColour(samplerColours::action);g.drawRoundedRectangle(tag,3,1);
            g.drawText("CC"+String(fade.number)+": "+String(current),tag,Justification::centred);
        }
    }
    if(count==0){g.setColour(samplerColours::subtle);g.drawText("No controller assigned",plot,Justification::centred);}
}

void Editor::paint (Graphics& g)
{
    g.fillAll(samplerColours::canvas);
    auto header=headerFrame.toFloat().expanded(10,8);
    g.setGradientFill(ColourGradient(samplerColours::control,0,header.getY(),samplerColours::canvas,0,header.getBottom(),false));g.fillRect(header);
    g.setColour(samplerColours::stroke.withAlpha(.6f));g.drawHorizontalLine(roundToInt(header.getBottom()),0,float(getWidth()));
    if(name.getX()>headerFrame.getX()+appearance.span(220))
    {
        auto brand=headerFrame.withWidth(appearance.span(225));
        g.setColour(samplerColours::action);
        const int base=brand.getCentreY();
        for(int i=0;i<7;++i){const int height=appearance.px(9+(3-std::abs(i-3))*6);g.fillRoundedRectangle(float(brand.getX()+i*4),float(base-height/2),2.f,float(height),1);}
        g.setFont(FontOptions(appearance.fontSize(18.f),Font::bold));g.drawText("STUDIO SAMPLER",brand.withTrimmedLeft(appearance.px(38)),Justification::centredLeft);
    }
    auto foot=footerFrame.toFloat().expanded(4);
    g.setGradientFill(ColourGradient(samplerColours::control,0,foot.getY(),samplerColours::inset,0,foot.getBottom(),false));g.fillRoundedRectangle(foot,5);
    g.setColour(samplerColours::outline);g.drawRoundedRectangle(foot,5,1);
    const int split=auditionFaders.back().cc.getRight()+appearance.px(7);g.drawVerticalLine(split,foot.getY()+8,foot.getBottom()-8);
    auto legend=Rectangle<int>(keyboard.getX(),keyboard.getBottom()+appearance.px(3),keyboard.getWidth(),appearance.px(20));
    g.setFont(uiFont(11));
    for(const auto& item:std::array<std::pair<const char*,Colour>,3>{{{"Mapped keys",samplerColours::playable},{"Keyswitches",samplerColours::keyswitch},{"Selected zones",samplerColours::action}}})
    {auto row=legend.removeFromLeft(jmin(appearance.span(160),legend.getWidth()));g.setColour(item.second);g.fillRoundedRectangle(float(row.getX()),float(row.getCentreY()-4),8,8,1);g.setColour(samplerColours::secondary);g.drawText(item.first,row.withTrimmedLeft(14),Justification::centredLeft);}
}

void Editor::choose (bool presetFile, bool save, bool replace)
{
    if (chooser) return;
    auto destinationFolder = File::getSpecialLocation (File::userDocumentsDirectory);
    if (save && authoringLibrary != File())
    {
        if (plugin.instrument().zones.empty())
        {
            setStatus ("Add recordings before saving an instrument.");
            return;
        }
        if (const auto result = authoringLibrary.createDirectory(); result.failed())
        {
            setStatus (result.getErrorMessage());
            return;
        }
        destinationFolder = authoringLibrary;
    }
    const auto legalName = File::createLegalFileName (plugin.instrument().name).trim();
    const auto fileStem = legalName.isEmpty() ? String ("Studio Instrument") : legalName;
    const auto suggested = authoringLibrary == File() ? destinationFolder.getChildFile (fileStem + ".studiosampler")
                                                      : destinationFolder.getNonexistentChildFile (fileStem, ".studiosampler");
    chooser = std::make_unique<FileChooser> (presetFile ? (save ? "Save Studio Sampler preset" : "Load Studio preset, ACP, SFZ, EXS or sound bank")
                                                       : (replace ? "Locate sample" : "Load sample"),
        save ? suggested : File(),
        presetFile ? (save ? "*.studiosampler" : "*.studiosampler;*.acp;*.sfz;*.sf2;*.sf3;*.dls;*.exs;*.gig;*.p1;*.p3;*.s1;*.s3;*.dspreset;*.dslibrary;*.nki") : (replace ? "*.wav;*.wave;*.aif;*.aiff;*.aifc;*.caf;*.flac" : "*.wav;*.wave;*.aif;*.aiff;*.aifc;*.caf;*.flac;*.sfz;*.sf2;*.sf3;*.dls;*.exs;*.gig;*.p1;*.p3;*.s1;*.s3;*.dspreset;*.dslibrary;*.nki"), true, false, this);
    const auto modeFlags = save ? FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting
                                : FileBrowserComponent::openMode;
    chooser->launchAsync (modeFlags | FileBrowserComponent::canSelectFiles | (! presetFile && ! replace ? FileBrowserComponent::canSelectMultipleItems | FileBrowserComponent::canSelectDirectories : 0),
        [safe = Component::SafePointer<Editor> (this), presetFile, save, replace, index = selection,
         revision = plugin.changeCount()] (const FileChooser& dialog)
        {
            if (safe == nullptr) return;
            const auto files = dialog.getResults();
            const auto file = files.isEmpty() ? File() : files.getFirst();
            MessageManager::callAsync ([safe, file, files, presetFile, save, replace, index, revision]
            {
                if (safe == nullptr) return;
                safe->chooser.reset();
                if (file == File()) return;
                if (replace && safe->plugin.changeCount() != revision)
                {
                    safe->setStatus ("The zone changed. Choose its replacement again.");
                    return;
                }
                if (! presetFile)
                {
                    if (replace) safe->startImport ({ file }, false, index);
                    else { StringArray paths; for (const auto& f : files) paths.add (f.getFullPathName()); safe->importFiles (paths); }
                    return;
                }
                const auto destination = file.withFileExtension (".studiosampler");
                if (save && destination != file && destination.existsAsFile())
                {
                    safe->setStatus ("An existing preset has that name. Select the .studiosampler file to replace it.");
                    return;
                }
                if (save && safe->saveCompositeAsNew && destination.existsAsFile())
                {
                    safe->setStatus ("Choose a new preset filename for the combined instrument.");
                    return;
                }
                if (! save) { safe->startImport ({ file }, false, -1, true); return; }
                if (safe->authoringLibrary != File())
                {
                    for (const auto& zone : safe->plugin.instrument().zones)
                        if (! zone.mapping.sample || zone.problem.isNotEmpty() || ! zone.file.existsAsFile())
                        {
                            safe->setStatus ("Locate the missing recording before saving: " + zone.file.getFileName());
                            return;
                        }
                }
                const auto result = safe->plugin.savePreset (destination);
                if (result.wasOk()) safe->saveCompositeAsNew = false;
                if (result.wasOk() && ! save) safe->selection = safe->initialZone();
                safe->refresh();
                if (result.failed()) safe->setStatus (result.getErrorMessage());
                else if (safe->authoringLibrary != File()) safe->setStatus ("Saved: " + destination.getFileName());
            });
        });
}

void Editor::importFiles (const StringArray& paths)
{
    if (importTask) { setStatus ("An import is already running. Cancel it before starting another."); return; }
    for (const auto& path : paths)
        if (File (path).hasFileExtension ("sfz;exs;dspreset;dslibrary;nki") || soundBankFile (File (path)))
        {
            if (paths.size() != 1) { setStatus ("Import one instrument definition or bank at a time, separately from recordings."); return; }
            startImport ({ File (path) }, false);
            return;
        }
    const auto safe = Component::SafePointer<Editor> (this);
    AlertWindow::showAsync (MessageBoxOptions().withTitle ("Import recordings").withMessage ("Choose a starting map. Review and edit the proposal before committing. Filename notes take priority over file root-note metadata. C4 = MIDI 60; unknown roots are provisional.")
        .withButton ("Map Automatically", 1).withButton ("Map Manually", 2).withButton ("Cancel", 0), [safe, paths] (int choice)
    {
        if (! safe || choice == 0) return;
        Array<File> files; for (const auto& path : paths) files.add (File (path));
        safe->startImport (files, choice == 1);
    });
}
void Editor::startImport (Array<File> files, bool automatic, int replace, bool presetFile, int bankProgram, int64 expectedSize, int64 expectedTime, File exsRoot, bool exsRootChosen)
{
    if (importTask || importReview) { setStatus ("Finish or cancel the current import first."); return; }
    const bool isExs = replace < 0 && files.size() == 1 && files.getFirst().hasFileExtension ("exs");
    if (isExs && ! exsRootChosen) { chooseExsRoot (files.getFirst()); return; }
    auto initial = plugin.instrument();
    importTask = std::make_unique<ImportTask>();
    auto* task = importTask.get(); task->replace = replace; task->preset = presetFile; task->revision = plugin.changeCount();
    task->acp = replace < 0 && files.size() == 1 && files.getFirst().hasFileExtension ("acp");
    task->sfz = replace < 0 && files.size() == 1 && files.getFirst().hasFileExtension ("sfz");
    task->soundBank = replace < 0 && files.size() == 1 && soundBankFile (files.getFirst());
    task->bankProgram = bankProgram;
    task->exs = isExs;
    task->xmlInstrument = replace < 0 && files.size() == 1 && files.getFirst().hasFileExtension ("dspreset;dslibrary;nki");
    if (task->xmlInstrument) task->bankMedia = std::make_shared<BankImportMedia>();
    task->first = task->acp || task->sfz || task->soundBank || task->exs || task->xmlInstrument ? 0 : static_cast<int> (initial.zones.size());
    if (task->soundBank)
    {
        task->bankFile = files.getFirst();
        task->bankSize = task->bankFile.getSize();
        task->bankTime = task->bankFile.getLastModificationTime().toMilliseconds();
        if (bankProgram >= 0 && (task->bankSize != expectedSize || task->bankTime != expectedTime))
        {
            importTask.reset(); setStatus ("The bank changed. Reopen its instrument catalog."); return;
        }
        if (bankProgram >= 0) task->bankMedia = std::make_shared<BankImportMedia>();
    }
    task->worker = std::thread ([task, initial = std::move (initial), files = std::move (files), automatic, exsRoot] () mutable
    {
        const auto result = task->xmlInstrument ? Plugin::prepareXmlInstrument (files.getFirst(), initial, task->proposal, task->summary, *task->bankMedia, &task->cancelled, &task->progress)
            : task->exs ? Plugin::prepareExs (files.getFirst(), exsRoot, initial, task->proposal, task->summary, &task->cancelled, &task->progress)
            : task->soundBank
            ? (task->bankProgram < 0
                ? Plugin::catalogSoundBank (task->bankFile, task->catalog, &task->cancelled)
                : Plugin::prepareSoundBank (task->bankFile, task->bankProgram, task->proposal, task->summary,
                                            *task->bankMedia, &task->cancelled, &task->progress))
            : task->acp ? Plugin::prepareAlchemy(files.getFirst(), task->proposal, task->summary, &task->cancelled)
            : task->sfz ? Plugin::prepareSfz (files.getFirst(), initial, task->proposal, task->summary, &task->cancelled, &task->progress)
            : task->preset ? Plugin::preparePreset (files.getFirst(), initial, task->proposal, &task->cancelled)
            : task->replace >= 0 ? Plugin::prepareSample (std::move (initial), files.getFirst(), task->replace, task->proposal, &task->cancelled)
            : Plugin::prepareImport (std::move (initial), files, automatic, task->proposal, task->summary, &task->cancelled, &task->progress);
        task->error = result.getErrorMessage(); task->done.store (true, std::memory_order_release);
    });
    cancelImport.setVisible (true); resized();
}
void Editor::finishImport()
{
    if (! importTask) return;
    preset.setText (importTask->articulationPhase == 1 ? "Reading source articulations..." :
        importTask->articulationPhase == 2 ? "Preparing the combined instrument..." : importTask->soundBank && importTask->bankProgram < 0 ? "Reading bank catalog..." : "Preparing recordings: " + String (importTask->progress.load()) + "%", dontSendNotification);
    if (! importTask->done.load (std::memory_order_acquire)) return;
    auto task = std::move (importTask);
    cancelImport.setVisible (false);
    if (task->cancelled.load() || task->error.isNotEmpty())
    {
        refresh(); setStatus (task->cancelled.load() ? "Import cancelled; instrument unchanged." : task->error);
        if ((task->acp || task->sfz || task->soundBank || task->exs || task->xmlInstrument || task->articulationPhase) && ! task->cancelled.load() && task->error.isNotEmpty())
            AlertWindow::showAsync (MessageBoxOptions().withTitle ("Instrument import could not complete")
                .withMessage (task->error.substring (0, 5000)).withButton ("OK", 1), nullptr);
        return;
    }
    if (task->revision != plugin.changeCount()) { refresh(); setStatus ("Instrument changed during import. Import again to make a fresh proposal."); return; }
    if (task->articulationPhase == 1)
    {
        refresh(); chooseArticulation(std::move(task->proposal), task->revision); return;
    }
    if (task->soundBank && (task->bankFile.getSize() != task->bankSize
        || task->bankFile.getLastModificationTime().toMilliseconds() != task->bankTime))
    { refresh(); setStatus ("Bank changed during import. Reopen the catalog."); return; }
    if (task->soundBank && task->bankProgram < 0)
    { refresh(); showBankCatalog (*task); return; }
    if (! task->soundBank && ! task->acp && ! task->sfz && ! task->exs && ! task->xmlInstrument && (task->preset || task->replace >= 0))
    {
        const int replaced = task->replace;
        plugin.commitImport (std::move (task->proposal), ! task->preset);
        selection = replaced >= 0 ? replaced : initialZone();
        selectedZones = { selection };
        if (task->preset) { saveCompositeAsNew = false; setPage (Page::perform); } else refresh();
        return;
    }
    auto proposal = std::make_shared<Instrument> (std::move (task->proposal));
    const auto summary = task->summary; const auto revision = task->revision;
    const auto safe = Component::SafePointer<Editor> (this);
    DialogWindow::LaunchOptions dialog;
    dialog.dialogTitle = task->articulationPhase ? "Review articulation import" : task->xmlInstrument ? "Review sample instrument conversion - confirm replacement" : task->exs ? "Review EXS24 conversion - confirm replacement" : task->soundBank ? "Review sound bank conversion - confirm replacement" : task->acp ? "Review Alchemy sample layers - confirm replacement" : task->sfz ? "Review SFZ conversion - confirm replacement" : "Review and revise mapping - C4 = MIDI 60";
    dialog.dialogBackgroundColour = samplerColours::panel;
    dialog.useNativeTitleBar = true; dialog.resizable = true; dialog.componentToCentreAround = this;
    const auto media = task->bankMedia;
    const bool convertedInstrument = task->acp || task->sfz || task->soundBank || task->exs || task->xmlInstrument;
    const bool appendArticulation = task->articulationPhase == 2;
    dialog.content.setOwned (new ImportProposal (proposal, summary, task->first, [safe, proposal, revision, summary, media, convertedInstrument, appendArticulation]
    {
        if (! safe) return;
        if (safe->plugin.changeCount() != revision) { safe->setStatus ("Instrument changed. Import again to make a fresh proposal."); return; }
        if (media) media->keep = true;
        if (appendArticulation)
        {
            const int appended = static_cast<int>(safe->plugin.instrument().zones.size());
            safe->plugin.commitImport(std::move(*proposal));
            safe->saveCompositeAsNew = true;
            safe->selection = appended; safe->selectedZones = { appended };
            safe->setPage(Page::groups);
            safe->setStatus("Articulation added. Save with a new preset name.");
            return;
        }
        if (convertedInstrument) safe->saveCompositeAsNew = false;
        safe->plugin.commitImport (std::move (*proposal)); safe->selection = safe->initialZone(); safe->selectedZones = { safe->selection }; safe->setPage (convertedInstrument ? Page::perform : Page::mapping); safe->setStatus (convertedInstrument ? "Instrument loaded. Compatibility report reviewed." : summary);
    }, convertedInstrument || appendArticulation, appendArticulation));
    refresh(); importReview = dialog.launchAsync();
}
void Editor::chooseArticulationSource()
{
    if (chooser || importTask || importReview) return;
    const auto safe = Component::SafePointer<Editor>(this);
    const auto revision = plugin.changeCount();
    chooser = std::make_unique<FileChooser>("Choose the source Studio instrument", File(),
                                           "*.studiosampler", true, false, this);
    chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
        [safe, revision](const FileChooser& dialog)
    {
        const auto file = dialog.getResult();
        MessageManager::callAsync([safe, revision, file]
        {
            if (!safe) return;
            safe->chooser.reset();
            if (file == File() || safe->importTask || safe->importReview) return;
            if (revision != safe->plugin.changeCount())
            { safe->setStatus("Destination changed; reopen the source preset."); return; }
            safe->importTask = std::make_unique<ImportTask>();
            auto* task = safe->importTask.get();
            task->articulationPhase = 1; task->revision = revision;
            task->worker = std::thread([task, file]
            {
                const auto result = Plugin::readArticulationSource(file, task->proposal);
                if (result.failed()) task->error = result.getErrorMessage();
                task->done.store(true, std::memory_order_release);
            });
            safe->cancelImport.setVisible(true); safe->resized();
        });
    });
}

void Editor::chooseArticulation (Instrument source, unsigned revision)
{
    auto choices = Plugin::articulationChoices(source);
    if (choices.empty()) { setStatus("The source preset has no playable zones."); return; }
    auto shared = std::make_shared<const Instrument>(std::move(source));
    if (choices.size() == 1)
    { chooseArticulationSwitch(std::move(shared), choices.front().key, revision); return; }
    PopupMenu menu;
    menu.addSectionHeader("Source articulation");
    for (const auto& choice : choices)
        menu.addItem(choice.key + 2, choice.name + "  [MIDI " + String(choice.key) + "]");
    const auto safe = Component::SafePointer<Editor>(this);
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(importArticulation.isShowing() ? &importArticulation : &loadPreset),
        [safe, shared, revision](int id)
        {
            if (safe && id > 0) safe->chooseArticulationSwitch(shared, id - 2, revision);
        });
}

void Editor::chooseArticulationSwitch (std::shared_ptr<const Instrument> source, int sourceKey, unsigned revision)
{
    if (revision != plugin.changeCount() || importTask || importReview) return;
    const auto notes = Plugin::articulationNotes(plugin.instrument(), *source);
    if (notes.empty()) { setStatus("No unused keyswitch note is outside the playable ranges."); return; }
    PopupMenu menu;
    menu.addSectionHeader("Destination keyswitch (MIDI note)");
    for (int octave = 0; octave <= 10; ++octave)
    {
        PopupMenu bucket;
        for (int note : notes)
            if (note / 12 == octave)
            {
                auto label = MidiMessage::getMidiNoteName(note, true, true, 4) + " (" + String(note) + ")";
                if (note == sourceKey) label += " - source note";
                bucket.addItem(note + 1, label);
            }
        if (bucket.getNumItems() > 0)
            menu.addSubMenu("Octave " + String(octave - 1), bucket);
    }
    const auto safe = Component::SafePointer<Editor>(this);
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(importArticulation.isShowing() ? &importArticulation : &loadPreset),
        [safe, source, sourceKey, revision](int id)
        {
            if (safe && id > 0) safe->startArticulationCombination(source, sourceKey, id - 1, revision);
        });
}

void Editor::startArticulationCombination (std::shared_ptr<const Instrument> source, int sourceKey, int targetKey, unsigned revision)
{
    if (revision != plugin.changeCount() || importTask || importReview) return;
    auto original = plugin.instrument();
    importTask = std::make_unique<ImportTask>();
    auto* task = importTask.get();
    task->articulationPhase = 2; task->revision = revision;
    task->first = static_cast<int>(original.zones.size());
    task->worker = std::thread([task, source, sourceKey, targetKey, original = std::move(original)]
    {
        const auto result = Plugin::prepareArticulationImport(original, *source, sourceKey, targetKey,
            task->proposal, task->summary, &task->cancelled);
        if (result.failed()) task->error = result.getErrorMessage();
        task->done.store(true, std::memory_order_release);
    });
    cancelImport.setVisible(true); resized();
}

void Editor::chooseExsRoot (const File& definition)
{
    const auto safe = Component::SafePointer<Editor> (this);
    const auto revision = plugin.changeCount();
    AlertWindow::showAsync (MessageBoxOptions().withTitle ("Locate EXS24 recordings")
        .withMessage ("Studio can try stored paths and nearby sample folders, or you can choose a folder containing your relocated recordings. Duplicate filenames are not automatically assigned.")
        .withButton ("Find automatically", 1).withButton ("Choose sample folder", 2).withButton ("Cancel", 0),
        [safe, definition, revision] (int choice)
    {
        if (! safe || choice == 0) return;
        if (safe->plugin.changeCount() != revision || safe->importTask || safe->importReview)
        { safe->setStatus ("Instrument changed. Reopen the EXS file."); return; }
        if (choice == 1)
        { safe->startImport ({definition}, false, -1, false, -1, -1, 0, {}, true); return; }
        safe->chooser = std::make_unique<FileChooser> ("Choose EXS sample folder", definition.getParentDirectory(), "*", true, false, safe.getComponent());
        safe->chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
            [safe, definition, revision] (const FileChooser& dialog)
        {
            const auto root = dialog.getResult();
            MessageManager::callAsync ([safe,definition,root,revision]
            {
                if (! safe) return;
                safe->chooser.reset();
                if (!root.isDirectory()) return;
                if (safe->plugin.changeCount() != revision)
                { safe->setStatus ("Instrument changed. Reopen the EXS file."); return; }
                safe->startImport ({definition},false,-1,false,-1,-1,0,root,true);
            });
        });
    });
}
void Editor::showBankCatalog (const ImportTask& task)
{
    const auto safe = Component::SafePointer<Editor> (this);
    const auto file = task.bankFile; const auto size = task.bankSize; const auto time = task.bankTime;
    const auto revision = task.revision;
    DialogWindow::LaunchOptions dialog;
    dialog.dialogTitle = "Choose instrument - " + file.getFileName();
    dialog.dialogBackgroundColour = samplerColours::panel;
    dialog.useNativeTitleBar = true; dialog.resizable = false; dialog.componentToCentreAround = this;
    dialog.content.setOwned (new BankChooser (task.catalog, [safe,file,size,time,revision] (int index)
    {
        MessageManager::callAsync ([safe,file,size,time,revision,index]
        {
            if (! safe) return;
            safe->importReview = nullptr;
            if (safe->plugin.changeCount() != revision)
            { safe->setStatus ("Instrument changed. Reopen the bank catalog."); return; }
            safe->startImport ({file},false,-1,false,index,size,time);
        });
    }));
    importReview = dialog.launchAsync();
}
void Editor::editGroup (const std::function<void(Group&)>& apply)
{
    auto list = plugin.instrument().groups;
    for (auto& g : list) if (g.id == groupList.getSelectedId() - 1) apply (g.playback);
    plugin.editGroups (std::move (list)); refresh();
}
void Editor::batchEdit (const std::function<void(Zone&, double)>& apply, double value)
{
    std::vector<std::pair<int, Zone>> changes;
    auto chosen = selectedZones;
    if (chosen.empty() || (page != Page::mapping && page != Page::groups)) chosen = { selection };
    for (int i : chosen) if (isPositiveAndBelow (i, static_cast<int> (plugin.instrument().zones.size())))
    { auto z = plugin.instrument().zones[static_cast<std::size_t> (i)].mapping; apply (z, value); changes.emplace_back (i, std::move (z)); }
    const auto result = plugin.editZones (changes);
    refresh();
    if (result.failed()) setStatus (result.getErrorMessage());
}

void Editor::import (const File& file, int replace)
{
    const auto result = plugin.loadSample (file, replace);
    if (result.wasOk())
        selectZone (replace >= 0 ? replace : static_cast<int> (plugin.instrument().zones.size()) - 1);
    else
        setStatus (file.getFileName() + " | " + result.getErrorMessage());
}

void Editor::playAudition()
{
    if (auditionNote >= 0)
    {
        plugin.preview (3, 1, -1, 0);
        auditionNote = -1;
        audition.setButtonText ("Audition");
        return;
    }
    if (const auto* entry = zone())
    {
        const auto& z = entry->mapping;
        auditionNote = z.root;
        plugin.preview (3, 1, auditionNote, 100, selection);
        clearAudition = false;
        audition.setButtonText ("Stop");
    }
}

void Editor::handleNoteOn (MidiKeyboardState*, int channel, int note, float velocity)
{
    plugin.preview (1, channel, note, jlimit (1, 127, roundToInt (velocity * 127)));
}
void Editor::handleNoteOff (MidiKeyboardState*, int channel, int note, float)
{
    plugin.preview (1, channel, note, 0);
}

void Editor::timerCallback()
{
    finishImport();
    fadeGraph.repaint(); eqGraph.repaint(); soundArticulations.repaint();
    for (auto& f : auditionFaders)
        if (!f.value.isMouseButtonDown() && !f.value.hasKeyboardFocus(true) && f.cc.getSelectedId() >= 2)
            f.value.setValue(plugin.controllerValue(f.cc.getSelectedId()-2), dontSendNotification);
    if (seen != plugin.changeCount()) refresh();
    const auto stats = plugin.resourceSnapshot();
    if (page == Page::advanced)
        meter.setText (String (stats.activeVoices.value_or (0)) + " active voices  |  "
            + String (static_cast<double> (stats.memoryBytes.value_or (0)) / (1024 * 1024), 2) + " MiB samples + cache"
            + "\nCC1 controls vibrato unless it is assigned to a controller fade. Channel pressure still controls vibrato.", dontSendNotification);
    if (auditionNote >= 0 && clearAudition && stats.activeVoices.value_or (0) == 0)
    {
        auditionNote = -1;
        audition.setButtonText ("Audition");
    }
    clearAudition = auditionNote >= 0;
    keyboard.repaint();
}

int Editor::getNumRows() { return static_cast<int> (plugin.instrument().groups.size()); }
void Editor::paintListBoxItem (int row, Graphics& g, int width, int height, bool selected)
{
    if (! isPositiveAndBelow (row, getNumRows())) return;
    g.fillAll (selected ? samplerColours::selected : samplerColours::canvas);
    g.setColour (samplerColours::text); g.setFont (uiFont (12));
    g.drawFittedText (plugin.instrument().groups[static_cast<std::size_t> (row)].name, 8, 0, width - 16, height, Justification::centredLeft, 1);
}
void Editor::selectedRowsChanged (int row)
{
    if (isPositiveAndBelow (row, getNumRows())) groupList.setSelectedId (plugin.instrument().groups[static_cast<std::size_t> (row)].id + 1);
}

Editor::Keyboard::Keyboard (Editor& editor, MidiKeyboardState& state)
    : MidiKeyboardComponent (state, horizontalKeyboard), owner (editor) {}

void Editor::Keyboard::drawRange (int note, Graphics& g, Rectangle<float> area)
{
    if (owner.playableKeys[size_t(note)])
    {
        g.setColour(samplerColours::action.withAlpha(.30f)); g.fillRect(area);
    }
    if (owner.plugin.authoredSwitchForInput(1,note)>=0)
    {
        g.setColour(samplerColours::keyswitch); g.fillRect(area.removeFromBottom(jmin(14.f,area.getHeight()/3)));
    }
    if (owner.page != Page::perform && owner.selectedKeys[size_t(note)])
    {
        g.setColour(samplerColours::action); g.fillRect(area.removeFromTop(3));
    }
}
void Editor::Keyboard::drawWhiteNote(int note,Graphics& g,Rectangle<float> area,bool down,bool over,Colour,Colour)
{
    const bool playable=owner.playableKeys[size_t(note)], keySwitch=owner.plugin.authoredSwitchForInput(1,note)>=0;
    const bool active=down || owner.plugin.noteActive(note);
    Colour colour=keySwitch ? samplerColours::keyswitch : playable ? samplerColours::playable : samplerColours::whiteKey;
    if(active) colour=colour.brighter(.35f); else if(over) colour=colour.brighter(.12f);
    g.setGradientFill(ColourGradient(colour.darker(.13f),area.getX(),area.getY(),colour,area.getX(),area.getBottom(),false));g.fillRect(area);
    g.setColour(samplerColours::divider);g.drawRect(area,1);
    if(owner.selectedKeys[size_t(note)] && owner.page!=Page::perform){g.setColour(samplerColours::action);g.fillRect(area.withHeight(3));}
    if(note%12==0 || keySwitch){g.setFont(uiFont(10));g.setColour(samplerColours::ink);g.drawText(noteName(note),area.withTop(area.getBottom()-15),Justification::centred);}
}
void Editor::Keyboard::drawBlackNote(int note,Graphics& g,Rectangle<float> area,bool down,bool over,Colour)
{
    const bool keySwitch=owner.plugin.authoredSwitchForInput(1,note)>=0,active=down || owner.plugin.noteActive(note);
    auto colour=keySwitch ? samplerColours::keyswitchDark : owner.playableKeys[size_t(note)] ? samplerColours::playableDark : samplerColours::rail;
    if(active || over) colour=colour.brighter(.3f);
    g.setGradientFill(ColourGradient(colour.brighter(.1f),area.getX(),area.getY(),colour.darker(.25f),area.getRight(),area.getBottom(),false));g.fillRoundedRectangle(area.reduced(.5f),1.5f);
    g.setColour(samplerColours::rail);g.drawRoundedRectangle(area.reduced(.5f),1.5f,1);
    if(owner.selectedKeys[size_t(note)] && owner.page!=Page::perform){g.setColour(samplerColours::action);g.fillRect(area.withHeight(3));}
}

Editor::Display::Display (Editor& editor, bool mapping) : owner (editor), mapOnly(mapping) { setTitle ("Sample waveform or keyboard mapping"); }
Editor::Display::~Display() { clearThumbnail(); }
void Editor::Display::clearThumbnail()
{
    if (streamThumbnail)
    {
        streamThumbnail->thumbnail.removeChangeListener (this);
        streamThumbnail.reset();
    }
    thumbnailFile = File();
    thumbnailTime = 0;
    thumbnailSize = -1;
}
Rectangle<int> Editor::Display::plot() const
{
    auto area = getLocalBounds().reduced (appearance.px (12), appearance.px (8));
    if (isMap()) area.removeFromLeft (appearance.span (24));
    else if(owner.page==Page::loops) area.removeFromBottom(appearance.line(10,4));
    return area;
}
Rectangle<float> Editor::Display::mappingArea() const
{
    return plot().withTrimmedBottom (appearance.line (10, 4)).toFloat();
}

Rectangle<float> Editor::Display::marqueeAt (Point<float> end) const
{
    return Rectangle<float> (jmin (marqueeStart.x, end.x), jmin (marqueeStart.y, end.y),
                             std::abs (end.x - marqueeStart.x), std::abs (end.y - marqueeStart.y))
        .getIntersection (mappingArea());
}

Rectangle<float> Editor::Display::zoneBounds (const Zone& z) const
{
    const auto area = mappingArea();
    return { area.getX() + (z.low - owner.mapFirst()) * area.getWidth() / owner.mapSpan(), area.getY() + (127 - z.hard) * area.getHeight() / 127,
             (z.high - z.low + 1) * area.getWidth() / owner.mapSpan(), (z.hard - z.soft + 1) * area.getHeight() / 127 };
}

void Editor::Display::paint (Graphics& g)
{
    g.setColour (draggingFiles ? samplerColours::selected : samplerColours::canvas);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 7);
    auto area = plot();
    const auto* entry = owner.zone();
    if (isMap() && entry)
    {
        if (streamThumbnail) clearThumbnail();
        const auto keys = area.removeFromBottom (appearance.line (10, 4));
        g.setFont (uiFont (10));
        g.setColour (samplerColours::secondary);
        const auto legend = Rectangle<int> (appearance.px (4), area.getY(), area.getX() - appearance.px (8), area.getHeight());
        g.drawText ("127", legend, Justification::topRight);
        g.drawText ("1", legend, Justification::bottomRight);
        for (int i = owner.mapFirst(); i < owner.mapFirst() + owner.mapSpan(); ++i)
        {
            const float left = static_cast<float> (keys.getX()) + static_cast<float> ((i - owner.mapFirst()) * keys.getWidth()) / owner.mapSpan();
            const auto w = static_cast<float> (keys.getWidth()) / owner.mapSpan();
            g.setColour (MidiMessage::isMidiNoteBlack (i) ? samplerColours::rail : samplerColours::secondary);
            g.fillRect (Rectangle<float> (left, static_cast<float> (keys.getY()), jmax (1.0f, w - 0.5f), 5));
            if (i % 12 != 0 && owner.mapSpan() > 32) continue;
            g.setColour (samplerColours::divider);
            g.drawVerticalLine (roundToInt (left), static_cast<float> (area.getY()), static_cast<float> (area.getBottom()));
            g.setFont (uiFont (10));
            g.setColour (samplerColours::secondary);
            g.drawText (noteName (i), roundToInt (left), keys.getY() + 4, roundToInt (12 * w), keys.getHeight() - 4, Justification::centredLeft);
        }
        const auto draw = [&] (const SampleZone& sample, const Zone& z, bool selected)
        {
            auto block = zoneBounds (z).getIntersection (area.toFloat());
            if (block.isEmpty()) return;
            const bool related = owner.page != Page::groups || sample.folder == owner.groupList.getSelectedId() - 1;
            selected = selected && related;
            const std::array<Colour,4> palette {samplerColours::zoneA,samplerColours::zoneB,samplerColours::zoneC,samplerColours::zoneD};
            auto colour=palette[size_t(jmax(0,sample.folder))%palette.size()].withAlpha(related ? (selected?.72f:.45f):.15f);
            g.setColour (colour);
            g.fillRect (block);
            g.setColour (related ? (selected ? samplerColours::action : samplerColours::playable.withAlpha(.55f)) : samplerColours::divider.withAlpha (.2f));
            g.drawRect (block, selected ? 1.5f : 1.0f);
            const auto rootX = plot().getX() + (z.root - owner.mapFirst() + 0.5f) * plot().getWidth() / owner.mapSpan();
            if (rootX >= block.getX() && rootX <= block.getRight()) { g.setColour (samplerColours::warning.withAlpha (related ? 1.0f : .2f)); g.drawVerticalLine (roundToInt (rootX), block.getY(), block.getBottom()); }
            g.setColour (samplerColours::text.withAlpha (related ? 1.0f : .25f));
            g.setFont (uiFont (12));
            g.drawFittedText (sample.file.getFileNameWithoutExtension(), block.toNearestInt().reduced (5, 1),
                              Justification::centred, 1, 1.0f);
        };
        for (const auto& sample : owner.plugin.instrument().zones)
            if (&sample != entry) draw (sample, sample.mapping, owner.selectedZones.count (static_cast<int> (&sample - owner.plugin.instrument().zones.data())) != 0);
        draw (*entry, marker != 0 ? dragZone : entry->mapping, true);
        if (selectingMarquee && ! marquee.isEmpty())
        {
            g.setColour (samplerColours::focus.withAlpha (0.18f));
            g.fillRect (marquee);
            g.setColour (samplerColours::focus);
            g.drawRect (marquee, 1.0f);
        }
        return;
    }

    if (! entry || ! entry->mapping.sample)
    {
        if (streamThumbnail) clearThumbnail();
        g.setColour (samplerColours::text);
        g.setFont (uiFont (16));
        const auto empty = owner.page == Page::perform ? "Drop WAV/AIFF files or a sample folder here."
            : isMap() ? (owner.page == Page::loops ? "Drop a sample here." : "Drop a sample here or choose Add Sample.")
            : owner.page == Page::loops ? "Select or drop one sample to trim, loop, or analyze it."
            : "Drop WAV/AIFF files or a sample folder here. Or choose Load Sample.";
        g.drawFittedText (entry ? "Sample unavailable" : empty,
                          area, Justification::centred, 2, 1.0f);
        return;
    }

    const auto& z = marker != 0 ? dragZone : entry->mapping;
    const auto& sample = *z.sample;
    const auto length = sample.frameCount();
    if (area.getWidth() <= 0) return;
    const int visible = jmax (2, roundToInt (length / owner.waveZoom));
    const int origin = roundToInt ((length - visible) * owner.waveOffset);
    const auto position = [area, visible, origin] (int frame)
    {
        return area.getX() + static_cast<float> (area.getWidth()) * (frame - origin) / visible;
    };
    if (!isMap() && owner.page == Page::loops)
    {
        const auto start = position (jlimit (0, length, z.loopStart));
        const auto end = position (jlimit (0, length, z.loopEnd));
        g.setColour (samplerColours::action.withAlpha (z.loop && ! z.oneShot ? 0.20f : 0.07f));
        g.fillRect (Rectangle<float> (start, static_cast<float> (area.getY()), end - start, static_cast<float> (area.getHeight())));
        const int blend = jmin (z.loopCrossfade < 0 ? 64 : z.loopCrossfade, (z.loopEnd - z.loopStart) / 4);
        if (z.loop && blend > 0)
        { g.setColour (samplerColours::warning.withAlpha (.28f)); g.fillRect (Rectangle<float> (position (z.loopEnd - blend), static_cast<float> (area.getY()), end - position (z.loopEnd - blend), static_cast<float> (area.getHeight()))); }
    }

    const auto wave = [&] (const std::vector<float>& data, Rectangle<int> lane)
    {
        const float center = lane.getCentreY(), scale = lane.getHeight() * 0.45f;
        g.setColour (samplerColours::divider);
        g.drawHorizontalLine (lane.getCentreY(), static_cast<float> (lane.getX()), static_cast<float> (lane.getRight()));
        g.setColour (samplerColours::action);
        for (int x = 0; x < lane.getWidth(); ++x)
        {
            const auto first = static_cast<int> (origin + static_cast<int64> (x) * visible / lane.getWidth());
            const auto end = jmax (first + 1, static_cast<int> (origin + static_cast<int64> (x + 1) * visible / lane.getWidth()));
            const auto stride = jmax (1, (end - first) / 64);
            float lo = 1, hi = -1;
            for (int frame = first; frame < end; frame += stride)
            {
                const auto v = data[static_cast<std::size_t> (frame)];
                lo = jmin (lo, v);
                hi = jmax (hi, v);
            }
            g.drawVerticalLine (lane.getX() + x, center - hi * scale,
                               jmax (center - hi * scale + 1, center - lo * scale));
        }
    };
    if (sample.stream)
    {
        // A thumbnail is an overview of the source file, not the attack
        // buffer. JUCE scans it asynchronously at a bounded resolution.
        if (! streamThumbnail || thumbnailFile != entry->file
            || thumbnailTime != sample.sourceTime || thumbnailSize != sample.sourceBytes)
        {
            clearThumbnail();
            streamThumbnail = std::make_unique<StreamThumbnail> (jmax (512, length / 32768 + 1));
            thumbnailFile = entry->file;
            thumbnailTime = sample.sourceTime;
            thumbnailSize = sample.sourceBytes;
            streamThumbnail->thumbnail.addChangeListener (this);
            streamThumbnail->thumbnail.setSource (new FileInputSource (entry->file));
        }
        auto& thumbnail = streamThumbnail->thumbnail;
        g.setColour (samplerColours::action);
        thumbnail.drawChannels (g, area, origin / sample.rate, (origin + static_cast<double> (visible)) / sample.rate, 0.9f);
        if (! thumbnail.isFullyLoaded())
        {
            g.setColour (samplerColours::secondary);
            g.setFont (uiFont (11));
            g.drawText ("Building streamed waveform…", area.withTrimmedTop (18).withHeight (18), Justification::centred);
        }
    }
    else
    {
        if (streamThumbnail) clearThumbnail();
        if (sample.right.empty()) wave (sample.left, area);
        else
        {
            auto stereo = area;
            wave (sample.left, stereo.removeFromTop (stereo.getHeight() / 2));
            wave (sample.right, stereo);
        }
    }
    if (!isMap() && owner.page == Page::loops)
    {
        g.setFont (uiFont (11));
        g.setColour (samplerColours::text);
        const std::array<int,4> points{z.loopStart,z.loopEnd,z.start,z.end?z.end:length};
        for(size_t i=0;i<points.size();++i)
        {
            const float x=position(jlimit(0,length,points[i]));if(x<area.getX() || x>area.getRight())continue;
            const auto colour=i<2?samplerColours::action:samplerColours::keyswitch;g.setColour(colour);g.drawVerticalLine(roundToInt(x),float(area.getY()),float(area.getBottom()));
            if(i<2)
            {
                auto tag=Rectangle<float>(jlimit(float(area.getX()),jmax(float(area.getX()),float(area.getRight()-60)),x-25),float(area.getY()+2),60,18);
                g.fillRoundedRectangle(tag,3);g.setColour(samplerColours::panel);g.drawText(i==0?"Loop In":"Loop Out",tag,Justification::centred);
            }
            else {Path triangle;triangle.addTriangle(x-5,float(area.getY()),x+5,float(area.getY()),x,float(area.getY()+8));g.fillPath(triangle);}
        }
        g.setFont(uiFont(10));g.setColour(samplerColours::secondary);
        for(int i=0;i<=4;++i)
        {
            const float x=area.getX()+area.getWidth()*i/4.f;
            const auto text=String((origin+visible*i/4.)/sample.rate,2)+" s";
            g.drawText(text,Rectangle<float>(jlimit(float(area.getX()),jmax(float(area.getX()),float(area.getRight()-52)),x-26),float(area.getBottom()+1),52,float(appearance.line(10,4))),Justification::centred);
        }

    }
}

void Editor::Display::mouseDown (const MouseEvent& event)
{
    dragRevision = owner.plugin.changeCount();
    selectingMarquee = false;
    marquee = {};
    marker = 0;
    if (isMap())
    {
        if (! event.mods.isLeftButtonDown()) return;
        const auto& zones = owner.plugin.instrument().zones;
        const auto inScope = [&] (const SampleZone& z)
        {
            return owner.page != Page::groups || z.folder == owner.groupList.getSelectedId() - 1;
        };
        const auto hit = [&] (const Zone& z) { return zoneBounds (z).expanded (4, 2).contains (event.position); };
        if (mappingArea().contains (event.position)
            && (event.mods.isAltDown()
                || std::none_of (zones.begin(), zones.end(), [&] (const auto& z) { return inScope (z) && hit (z.mapping); })))
        {
            marqueeStart = event.position;
            selectingMarquee = true;
            addingMarquee = event.mods.isCommandDown();
            return;
        }
        const auto* entry = owner.zone();
        if (owner.page == Page::groups && entry && entry->folder != owner.groupList.getSelectedId() - 1) entry = nullptr;
        if (event.mods.isCommandDown() || ! entry || ! hit (entry->mapping))
            for (int i = static_cast<int> (zones.size()); --i >= 0;)
                if ((owner.page != Page::groups || zones[static_cast<std::size_t> (i)].folder == owner.groupList.getSelectedId() - 1) && hit (zones[static_cast<std::size_t> (i)].mapping) && (! event.mods.isCommandDown() || ! owner.selectedZones.count (i)))
                {
                    if (event.mods.isCommandDown())
                    {
                        if (owner.selectedZones.count (i)) owner.selectedZones.erase (i); else owner.selectedZones.insert (i);
                        owner.selection = i; owner.refresh();
                    }
                    else owner.selectZone (i);
                    break;
                }
        if ((entry = owner.zone()) && (owner.page != Page::groups || entry->folder == owner.groupList.getSelectedId() - 1) && hit (entry->mapping))
        {
            dragSelection = owner.selection;
            dragZone = entry->mapping;
            const auto bounds = zoneBounds (dragZone);
            const auto x = event.position.x;
            if (std::abs (x - bounds.getX()) < 8) marker = 1;
            else if (std::abs (x - bounds.getRight()) < 8) marker = 2;
            else marker = event.mods.isShiftDown() ? 4 : 3;
        }
    }
    else if (!isMap() && owner.page == Page::loops)
        if (const auto* entry = owner.zone(); entry && entry->mapping.sample)
        {
            dragSelection = owner.selection;
            dragZone = entry->mapping;
            const auto area = plot();
            const int length = dragZone.sample->frameCount();
            const double visible = length / owner.waveZoom;
            const auto frame = (length - visible) * owner.waveOffset + (event.position.x - area.getX()) * visible / jmax (1, area.getWidth());
            if (! dragZone.oneShot && event.position.y < area.getCentreY()) marker = std::abs (frame - dragZone.loopStart) < std::abs (frame - dragZone.loopEnd) ? 1 : 2;
            else marker = std::abs (frame - dragZone.start) < std::abs (frame - (dragZone.end ? dragZone.end : dragZone.sample->frameCount())) ? 3 : 4;
        }
}

void Editor::Display::mouseDrag (const MouseEvent& event)
{
    if (selectingMarquee)
    {
        marquee = marqueeAt (event.position);
        repaint();
        return;
    }
    if (marker == 0 || dragRevision != owner.plugin.changeCount()) return;
    const auto area = plot();
    const auto ratio = jlimit (0.0f, 1.0f, (event.position.x - area.getX()) / jmax (1, area.getWidth()));
    if (isMap())
    {
        const int note = jlimit (0, 127, roundToInt (ratio * owner.mapSpan()) + owner.mapFirst() - (marker == 2 ? 1 : 0));
        if (marker == 1) dragZone.low = jmin (note, dragZone.high);
        else if (marker == 2) dragZone.high = jmax (note, dragZone.low);
        else if (marker == 4) dragZone.root = note;
        else
        {
            const auto& original = owner.plugin.instrument().zones[static_cast<std::size_t> (dragSelection)].mapping;
            int leftLimit = -original.low, rightLimit = 127 - original.high;
            for (int i : owner.selectedZones)
                if (isPositiveAndBelow (i, static_cast<int> (owner.plugin.instrument().zones.size())))
                { const auto& z = owner.plugin.instrument().zones[static_cast<std::size_t> (i)].mapping; leftLimit = jmax (leftLimit, -z.low); rightLimit = jmin (rightLimit, 127 - z.high); }
            const int delta = jlimit (leftLimit, rightLimit, roundToInt (event.getDistanceFromDragStartX() * owner.mapSpan() / jmax (1, area.getWidth())));
            dragZone.low = original.low + delta; dragZone.high = original.high + delta;
            dragZone.root = jlimit (0, 127, original.root + delta);
        }
    }
    else
    {
        const int length = dragZone.sample->frameCount();
        const double visible = length / owner.waveZoom;
        const int frame = roundToInt ((length - visible) * owner.waveOffset + ratio * visible);
        if (marker == 1) dragZone.loopStart = jlimit (0, jmax (0, dragZone.loopEnd - 2), frame);
        else if (marker == 2) dragZone.loopEnd = jlimit (jmin (length, dragZone.loopStart + 2), length, frame);
        else if (marker == 3) dragZone.start = jlimit (0, (dragZone.end ? dragZone.end : length) - 2, frame);
        else dragZone.end = jlimit (dragZone.start + 2, length, frame);
    }
    repaint();
}

void Editor::Display::mouseUp (const MouseEvent& event)
{
    if (selectingMarquee)
    {
        const auto box = marqueeAt (event.position);
        selectingMarquee = false;
        marquee = {};
        if (event.mouseWasDraggedSinceMouseDown() && ! box.isEmpty()
            && dragRevision == owner.plugin.changeCount()
            && isMap())
        {
            const auto& zones = owner.plugin.instrument().zones;
            const auto inScope = [&] (int i)
            {
                return isPositiveAndBelow (i, static_cast<int> (zones.size()))
                    && (owner.page != Page::groups || zones[static_cast<std::size_t> (i)].folder == owner.groupList.getSelectedId() - 1);
            };
            std::set<int> hits;
            for (int i = 0; i < static_cast<int> (zones.size()); ++i)
                if (inScope (i) && zoneBounds (zones[static_cast<std::size_t> (i)].mapping).intersects (box))
                    hits.insert (i);
            if (! hits.empty())
            {
                if (addingMarquee)
                {
                    // The first selected zone is implicit in a freshly opened instrument.
                    if (owner.selectedZones.empty() && inScope (owner.selection))
                        hits.insert (owner.selection);
                    for (const int i : owner.selectedZones)
                        if (inScope (i)) hits.insert (i);
                }
                if (hits.count (owner.selection) == 0) owner.selection = *hits.begin();
                owner.selectedZones = std::move (hits);
                owner.refresh();
            }
        }
        repaint();
        return;
    }
    if (marker != 0 && event.mouseWasDraggedSinceMouseDown() && dragRevision == owner.plugin.changeCount())
    {
        if (marker == 3 && isMap() && owner.selectedZones.size() > 1)
        {
            auto next = owner.plugin.instrument();
            const int delta = dragZone.low - next.zones[static_cast<std::size_t> (dragSelection)].mapping.low;
            for (int i : owner.selectedZones) if (isPositiveAndBelow (i, static_cast<int> (next.zones.size())))
            { auto& z = next.zones[static_cast<std::size_t> (i)].mapping; z.low += delta; z.high += delta; z.root = jlimit (0, 127, z.root + delta); }
            owner.plugin.commitImport (std::move (next));
        }
        else owner.plugin.editZone (dragSelection, dragZone);
    }
    marker = 0;
    dragZone = {};
    owner.refresh();
}

bool Editor::Display::isInterestedInFileDrag (const StringArray& files)
{
    for (const auto& file : files)
        if (sampleFile (file) || File (file).hasFileExtension ("sfz;exs;dspreset;dslibrary;nki") || soundBankFile (File (file)) || File (file).isDirectory()) return true;
    return false;
}
void Editor::Display::fileDragEnter (const StringArray&, int, int) { draggingFiles = true; repaint(); }
void Editor::Display::fileDragExit (const StringArray&) { draggingFiles = false; repaint(); }
void Editor::Display::filesDropped (const StringArray& files, int, int)
{
    draggingFiles = false;
    owner.importFiles (files);
    repaint();
}

#if STUDIO_SPATIAL_TESTS
bool Editor::runReview (const File& first, const File& second, const File& output,
                        const std::function<bool()>& auditionCheck)
{
    const auto reviewFailure = [] (int line) { std::fprintf (stderr, "Sampler editor review failed at line %d\n", line); return false; };
    // Run the same estimator as the Waveform command. Equal-tempered
    // detuning must retain its sign; noise and DC have no usable pitch.
    {
        constexpr double rate = 12000;
        constexpr double tau = 6.283185307179586;
        std::vector<float> signal(12000);
        const auto synth = [&](double hz)
        {
            for (std::size_t i = 0; i < signal.size(); ++i)
            {
                const auto a = tau * hz * static_cast<double>(i) / rate;
                signal[i] = static_cast<float>(.3 * std::sin(a) + .16 * std::sin(2 * a) + .08 * std::sin(3 * a));
            }
        };
        synth(440 * std::exp2(.12 / 12));
        const auto sharp = pitch::analyze(signal, rate);
        if (!sharp || sharp->note != 69 || std::abs(sharp->cents - 12) > 3)
            return reviewFailure(__LINE__);
        synth(27.5);
        const auto low = pitch::analyze(signal, rate);
        if (!low || low->note != 21 || std::abs(low->cents) > 3) return reviewFailure(__LINE__);
        std::fill(signal.begin(), signal.end(), .3f);
        if (pitch::analyze(signal, rate)) return reviewFailure(__LINE__);
        unsigned rng = 12345;
        for (auto& x : signal)
        {
            rng = rng * 1664525u + 1013904223u;
            x = static_cast<float>(rng >> 16) / 32768.f - 1;
        }
        if (pitch::analyze(signal, rate)) return reviewFailure(__LINE__);
    }
    const auto awaitDismissal = [] (const auto& window)
    {
        const auto deadline = Time::getMillisecondCounter() + 5000;
        while (window && Time::getMillisecondCounter() < deadline)
            MessageManager::getInstance()->runDispatchLoopUntil(10);
        return window == nullptr;
    };
    const auto capture = [this, &output, &reviewFailure] (const char* file)
    {
        if (output == File()) return true;
        if (output.createDirectory().failed()) return reviewFailure (__LINE__);
        captureNativeScreen (*this, output.getChildFile (String ("native-") + file));
        FileOutputStream stream (output.getChildFile (file));
        return stream.openedOk() && stream.setPosition (0) && stream.truncate().wasOk()
            && PNGImageFormat().writeImageToStream (createComponentSnapshot (getLocalBounds()), stream);
    };
    if (page != Page::perform || zone() || audition.isVisible() || mapping.isVisible() || ! capture ("sampler-empty.png")) return reviewFailure (__LINE__);
    if(!createInstrument.isVisible()||createInstrument.getBounds().isEmpty()||findMissing.isVisible()||helpButton.getBounds().isEmpty())return reviewFailure(__LINE__);
    const auto emptyRevision=plugin.changeCount();
    setSize(1366,768);
    mapping.onClick(); if (!capture("three-views-empty-mapping.png")) return reviewFailure(__LINE__);
    loops.onClick(); if (!capture("three-views-empty-split.png") || display.getHeight()>90) return reviewFailure(__LINE__);
    basic.onClick(); if (!capture("three-views-empty-sound.png")) return reviewFailure(__LINE__);
    for (const auto scenario : {Point<int>(1920,1080),Point<int>(1024,640)})
    {
        appearance.set(100,scenario.x==1024 ? 130 : 100); appearanceChanged(); setSize(scenario.x,scenario.y);
        for (const auto emptyPage : {Page::perform,Page::mapping,Page::loops,Page::basic})
        {
            setPage(emptyPage);
            const auto layout=emptyPage==Page::perform ? "play" : emptyPage==Page::mapping ? "mapping" : emptyPage==Page::loops ? "split" : "sound";
            const auto image="three-views-empty-"+String(layout)+"-"+String(scenario.x)+"x"+String(scenario.y)+".png";
            if (!capture(image.toRawUTF8()) || plugin.changeCount()!=emptyRevision || zone()) return reviewFailure(__LINE__);
            if (emptyPage==Page::perform && (!createInstrument.isVisible() || !display.isVisible()
                || !viewport.getViewArea().contains(createInstrument.getBounds()) || !viewport.getViewArea().contains(display.getBounds())))
                return reviewFailure(__LINE__);
        }
    }
    if (plugin.changeCount()!=emptyRevision) return reviewFailure(__LINE__);
    appearance.set(100,100); appearanceChanged(); play.onClick(); setSize(800,564);
    helpButton.onClick();
    if(!helpWindow||!helpWindow->getContentComponent())return reviewFailure(__LINE__);
    if(output!=File())
    {
        FileOutputStream file(output.getChildFile("sampler-context-help.png"));
        if(!PNGImageFormat().writeImageToStream(helpWindow->createComponentSnapshot(helpWindow->getLocalBounds()),file))return reviewFailure(__LINE__);
    }
    helpWindow->exitModalState(0);
    if (!awaitDismissal(helpWindow)) return reviewFailure(__LINE__);
    createInstrument.onClick();
    if(!guidedWindow||!guidedWindow->getContentComponent())return reviewFailure(__LINE__);
    if(output!=File())
    {
        FileOutputStream file(output.getChildFile("sampler-guided-builder.png"));
        if(!PNGImageFormat().writeImageToStream(guidedWindow->createComponentSnapshot(guidedWindow->getLocalBounds()),file))
            return reviewFailure(__LINE__);
    }
    guidedWindow->exitModalState(0);
    if (!awaitDismissal(guidedWindow)) return reviewFailure(__LINE__);
    if(!plugin.instrument().zones.empty())return reviewFailure(__LINE__);
    startImport ({ first, second }, true);
    cancelImport.onClick();
    const auto importDeadline = Time::getMillisecondCounter() + 5000;
    while (importTask && Time::getMillisecondCounter() < importDeadline) { timerCallback(); MessageManager::getInstance()->runDispatchLoopUntil (10); }
    if (importTask || ! plugin.instrument().zones.empty()) return reviewFailure (__LINE__);
    startImport ({ first }, true);
    while (importTask && Time::getMillisecondCounter() < importDeadline + 5000) { timerCallback(); MessageManager::getInstance()->runDispatchLoopUntil (10); }
    if (importTask || ! importReview) return reviewFailure (__LINE__);
    if (output != File())
    {
        captureNativeScreen (*importReview, output.getChildFile ("native-sampler-import-review.png"));
        FileOutputStream file (output.getChildFile ("sampler-import-review.png"));
        if (! PNGImageFormat().writeImageToStream (importReview->createComponentSnapshot (importReview->getLocalBounds()), file)) return reviewFailure (__LINE__);
    }
    bool accepted = false;
    for (auto* child : importReview->getContentComponent()->getChildren())
        if (auto* button = dynamic_cast<TextButton*> (child); button && button->getButtonText() == "Import") { button->onClick(); accepted = true; break; }
    if (!awaitDismissal(importReview)) return reviewFailure(__LINE__);
    if (! accepted) return reviewFailure (__LINE__);
    play.onClick();
    if (page != Page::perform || display.isVisible() || root.slider.isVisible() || !gain.slider.isVisible()
        || ! pedalBehavior.isVisible() || ! pedalBehaviorLabel.isVisible() || pedalBehavior.getBounds().isEmpty()
        || !capture ("sampler-play.png")) return reviewFailure (__LINE__);
    const auto savedPlay = viewState();
    const auto beforeViewChange = plugin.changeCount();
    setSize (460, 320);
    if (! getLocalBounds().contains (keyboard.getBounds()) || gain.slider.getBounds().isEmpty()
        || ! capture ("sampler-play-compact.png")) return reviewFailure (__LINE__);
    build.onClick();
    if (! mapping.isVisible() || ! groups.isVisible() || ! loops.isVisible() || ! advanced.isVisible()
        || page != Page::mapping) return reviewFailure (__LINE__);
    restoreView (savedPlay);
    if (page != Page::perform || mapping.isVisible() || plugin.changeCount() != beforeViewChange)
        return reviewFailure (__LINE__);
    setSize (800, 564);
    basic.onClick();
    if (! zone() || ! zone()->mapping.sample || ! audition.isEnabled() || ! capture ("sampler-basic.png")) return reviewFailure (__LINE__);
    attack.slider.setValue (23, sendNotificationSync);
    if (std::abs (plugin.instrument().settings.attack - .023f) > .0001f)
    {
        std::fprintf (stderr, "Sampler Attack control did not change the instrument\n");
        return reviewFailure (__LINE__);
    }

    const auto rect = keyboard.getRectangleForKey (60);
    const Point<float> key { rect.getCentreX(), rect.getBottom() - 7 };
    const auto time = Time::getCurrentTime();
    const auto mouse = Desktop::getInstance().getMainMouseSource();
    const auto event = [&] (int flags)
    {
        return MouseEvent (mouse, key, ModifierKeys (flags), 0, 0, 0, 0, 0,
                           &keyboard, &keyboard, time, key, time, 1, false);
    };
    const bool pointerCanReachKeyboard = keyboard.reallyContains (key, false);
    if (pointerCanReachKeyboard)
        keyboard.mouseDown (event (ModifierKeys::leftButtonModifier));
    else
    {
        // CI can draw native windows without WindowServer exposing them for
        // hit-testing. In that environment send the notes from the same JUCE
        // keyboard state that mouse and QWERTY interaction normally update.
        std::puts ("Sampler keyboard: testing note dispatch through JUCE keyboard state (window is unavailable to pointer hit-testing).");
        keys.noteOn (1, 60, 0.9f);
    }
    const bool down = keys.isNoteOn (1, 60);
    const bool sounded = auditionCheck();
    if (pointerCanReachKeyboard)
        keyboard.mouseUp (event (0));
    else
        keys.noteOff (1, 60, 0.0f);
    if (! down || ! sounded || keys.isNoteOn (1, 60))
    {
        std::fprintf (stderr, "Sampler keyboard did not sound and release (%u voices, key %d,%d).\n",
                      plugin.resourceSnapshot().activeVoices.value_or (0), roundToInt (key.x), roundToInt (key.y));
        return reviewFailure (__LINE__);
    }
    auditionCheck(); // Pump the queued release before checking the active key meter.
    if (plugin.noteActive (60)) return reviewFailure (__LINE__);

    audition.onClick();
    if (! auditionCheck() || audition.getButtonText() != "Stop") return reviewFailure (__LINE__);
    audition.onClick();
    auditionCheck();
    if (plugin.noteActive (60) || audition.getButtonText() != "Audition") return reviewFailure (__LINE__);

    mapping.onClick();
    if (page != Page::mapping || !sampleRows.isVisible() || samples.isVisible()) return reviewFailure (__LINE__);
    import (second, -1);
    if (samples.getNumItems() != 2 || selection != 1 || ! zone() || ! zone()->mapping.sample) return reviewFailure (__LINE__);
    root.slider.setValue (67, sendNotificationSync);
    low.slider.setValue (65, sendNotificationSync);
    samples.setSelectedItemIndex (0, sendNotificationSync);
    if (selection != 0 || ! zone()) return reviewFailure (__LINE__);
    high.slider.setValue (64, sendNotificationSync);
    if (zone()->mapping.high != 64 || ! capture ("sampler-mapping.png")) return reviewFailure (__LINE__);

    loops.onClick();
    if (page != Page::loops || ! loopEnabled.isEnabled()) return reviewFailure (__LINE__);
    loopStart.slider.setValue (12000, sendNotificationSync);
    loopEnd.slider.setValue (48000, sendNotificationSync);
    loopEnabled.setToggleState (true, sendNotificationSync);
    if (! zone()->mapping.loop || zone()->mapping.loopStart != 12000 || zone()->mapping.loopEnd != 48000
        || ! capture ("sampler-loops.png")) return reviewFailure (__LINE__);
    const auto preserved = plugin.instrument();
    auto layered = preserved;
    layered.name = "Synthetic Studio Keys";
    layered.groups = { { 0, "Piano Soft" }, { 1, "Piano Loud" } };
    for (auto& entry : layered.zones) { entry.mapping.hard = 63; entry.folder = 0; }
    for (auto entry : preserved.zones) { entry.mapping.soft = 64; entry.folder = 1; layered.zones.push_back (entry); }
    plugin.commitImport (layered); setSize (960, 700); mapping.onClick();
    if (! capture ("sampler-velocity-layers.png")) return reviewFailure (__LINE__);
    groups.onClick();
    if (! capture ("sampler-groups.png")) return reviewFailure (__LINE__);
    loops.onClick();
    if (!analyzePitch.isVisible() || !analyzePitch.isEnabled() || analyzePitch.getBounds().isEmpty()) return reviewFailure(__LINE__);
    sampleStart.slider.setValue (100, sendNotificationSync); sampleEnd.slider.setValue (60000, sendNotificationSync);
    if (zone()->mapping.start != 100 || zone()->mapping.end != 60000 || ! capture ("sampler-waveform.png")) return reviewFailure (__LINE__);
    basic.onClick(); if (! capture ("sampler-builder-basic.png")) return reviewFailure (__LINE__);
    const auto reopened = output == File() ? first.getSiblingFile ("Builder.studiosampler") : output.getChildFile ("Builder.studiosampler");
    if (plugin.savePreset (reopened).failed() || plugin.loadPreset (reopened).failed()) return reviewFailure (__LINE__);
    mapping.onClick(); if (! capture ("sampler-reopened.png")) return reviewFailure (__LINE__);
    auto crossfaded = layered;
    for (auto& z : crossfaded.zones)
        if (z.folder == 0) { z.mapping.hard = 95; z.mapping.fadeOut = 32; }
        else { z.mapping.soft = 64; z.mapping.fadeIn = 32; }
    plugin.commitImport (crossfaded); selectZone (0); mapping.onClick();
    if (! capture ("sampler-velocity-crossfade.png")) return reviewFailure (__LINE__);
    if (crossfadeCC.getNumItems() != 129 || crossfadeCC.getSelectedId() != 1
        || crossfadeCC.getItemText(2) != "CC1: Mod Wheel (Modulation)"
        || crossfadeCC.getItemText(12) != "CC11: Expression"
        || crossfadeCC.getItemText(128) != "CC127: Poly On")
        return reviewFailure (__LINE__);
    for (int id = 1; id <= 129; ++id)
        if (crossfadeCC.getItemId(id - 1) != id || crossfadeCC.getItemText(id - 1).isEmpty())
            return reviewFailure (__LINE__);
    crossfadeCC.setSelectedId(74 + 2, sendNotificationSync);
    crossfadeDirection.slider.setValue(1, sendNotificationSync);
    crossfadeLow.slider.setValue(24, sendNotificationSync);
    crossfadeHigh.slider.setValue(100, sendNotificationSync);
    const auto mapped = plugin.instrument().zones[0].mapping.controllerFades.front();
    if (mapped.number != 74 || !mapped.falling || mapped.low != 24 || mapped.high != 100)
        return reviewFailure (__LINE__);
    crossfadeSlot.setSelectedId(2, sendNotificationSync);
    crossfadeCC.setSelectedId(1 + 2, sendNotificationSync);
    crossfadeLow.slider.setValue(100, sendNotificationSync);
    const auto& programmed = plugin.instrument().zones[0].mapping.controllerFades;
    if (crossfadeSlot.getSelectedId()!=2 || programmed.front() != mapped || programmed[1] != ControllerCrossfade { 1, 100, 127, false })
        return reviewFailure (__LINE__);
    if (! capture ("sampler-controller-crossfade.png")) return reviewFailure (__LINE__);
    crossfadeSlot.setSelectedId(1, sendNotificationSync);
    if (crossfadeCC.getSelectedId() != 74 + 2 || crossfadeHigh.slider.getValue() != 100)
        return reviewFailure (__LINE__);
    plugin.commitImport (crossfaded);

    // Mirror the real-world case: opaque filenames carry PP/FF while
    // every recording still belongs to the same articulation group.
    auto namedLayers = crossfaded;
    namedLayers.zones[0].file = first.getSiblingFile("VI LGPP C6.wav");
    namedLayers.zones[1].file = first.getSiblingFile("VI LGPP G3.wav");
    namedLayers.zones[2].file = first.getSiblingFile("VI LGFF C6.wav");
    namedLayers.zones[3].file = first.getSiblingFile("VI LGFF#C3.wav");
    plugin.commitImport(namedLayers); selectZone(0); setSize(1050, 720); mapping.onClick();
    const auto beforeSelect = plugin.changeCount();
    sampleFilter.setText("lgff", false); refreshSampleRows();
    if (shownSampleZones != std::vector<int> { 2, 3 } || selectedZones != std::set<int> { 0 })
        return reviewFailure (__LINE__);
    selectMatches.onClick();
    if (selectedZones != std::set<int> { 2, 3 } || sampleRows.getNumSelectedRows() != 2
        || plugin.changeCount() != beforeSelect) return reviewFailure (__LINE__);
    crossfadeCC.setSelectedId(1 + 2, sendNotificationSync);
    crossfadeLow.slider.setValue(80, sendNotificationSync);
    const auto& filteredEdit = plugin.instrument().zones;
    if (filteredEdit[0].mapping.controllerFades[0].number != -1 || filteredEdit[1].mapping.controllerFades[0].number != -1
        || filteredEdit[2].mapping.controllerFades[0] != ControllerCrossfade { 1, 80, 127, false }
        || filteredEdit[3].mapping.controllerFades[0] != ControllerCrossfade { 1, 80, 127, false })
        return reviewFailure (__LINE__);
    if (sampleRows.getRight() > display.getX() || crossfadeSlot.getX() < display.getRight()
        || crossfadeCC.getX() < display.getRight() || !viewport.getViewArea().contains(crossfadeHigh.slider.getBounds())
        || !capture("sampler-mapping-filtered-ff.png")) return reviewFailure (__LINE__);
    // Mixed selections keep every unedited value, including the other fade endpoint.
    auto mixedLayers = plugin.instrument();
    mixedLayers.zones[2].mapping.controllerFades[0].high = 100;
    mixedLayers.zones[3].mapping.controllerFades[0].high = 120;
    mixedLayers.zones[3].mapping.gainDb = -9;
    plugin.commitImport(mixedLayers); refresh();
    crossfadeLow.slider.setValue(81, sendNotificationSync);
    for (int i : {2, 3})
    {
        const auto& actual = plugin.instrument().zones[size_t(i)].mapping;
        const auto& before = mixedLayers.zones[size_t(i)].mapping;
        if (actual.controllerFades[0].low != 81 || actual.controllerFades[0].high != before.controllerFades[0].high
            || actual.root != before.root || actual.low != before.low || actual.high != before.high
            || actual.soft != before.soft || actual.hard != before.hard || actual.gainDb != before.gainDb)
            return reviewFailure(__LINE__);
    }
    // Re-entering the lead zone's current value still resolves a mixed field.
    for (auto* child : crossfadeHigh.slider.getChildren())
        if (auto* label=dynamic_cast<Label*>(child)) label->setText("100",sendNotificationSync);
    if (plugin.instrument().zones[2].mapping.controllerFades[0].high!=100
        || plugin.instrument().zones[3].mapping.controllerFades[0].high!=100) return reviewFailure(__LINE__);
    const auto viewRevision = plugin.changeCount();
    loops.onClick();
    if (selectedZones != std::set<int>{2,3} || plugin.changeCount() != viewRevision || !splitMap.isVisible()) return reviewFailure(__LINE__);
    mapping.onClick();
    if (selectedZones != std::set<int>{2,3} || plugin.changeCount() != viewRevision) return reviewFailure(__LINE__);
    for (const auto size : {Point<int>(1366,768), Point<int>(1920,1080)})
    {
        setSize(size.x,size.y);
        if (!viewport.getViewArea().contains(crossfadeHigh.slider.getBounds())
            || fadeGraph.getHeight() < 45 || selectedZones != std::set<int>{2,3}
            || plugin.changeCount() != viewRevision) return reviewFailure(__LINE__);
    }
    sampleFilter.setText("no matches here", false); refreshSampleRows();
    if (selectMatches.isEnabled() || selectedZones != std::set<int> { 2, 3 }) return reviewFailure (__LINE__);
    sampleFilter.setText({}, false); refreshSampleRows();
    sampleRows.selectRowsBasedOnModifierKeys(0, ModifierKeys(), true);
    sampleRows.selectRowsBasedOnModifierKeys(3, ModifierKeys(ModifierKeys::commandModifier), true);
    if (selectedZones != std::set<int> { 0, 3 }) return reviewFailure (__LINE__);
    sampleRows.selectRowsBasedOnModifierKeys(0, ModifierKeys(), true);
    sampleRows.selectRowsBasedOnModifierKeys(3, ModifierKeys(ModifierKeys::shiftModifier), true);
    if (selectedZones != std::set<int> { 0, 1, 2, 3 }) return reviewFailure (__LINE__);
    plugin.commitImport(crossfaded); selectZone(0); setSize(960, 700);

    {
        TemporaryFile recording(".wav"), mappedPreset(".studiosampler");
        const auto originalFile = recording.getFile();
        AudioBuffer<float> signal(2, 72000); signal.clear();
        constexpr int starts[] { 2400, 26400, 50400 };
        for (int n = 0; n < 3; ++n)
            for (int frame = 0; frame < 11520; ++frame)
                signal.setSample(n % 2, starts[n] + frame, .4f * std::sin(frame * (.024f + .002f * n)));
        {
            WavAudioFormat wav;
            std::unique_ptr<OutputStream> stream = originalFile.createOutputStream();
            auto writer = wav.createWriterFor(stream, AudioFormatWriterOptions().withSampleRate(48000)
                .withNumChannels(2).withBitsPerSample(24));
            if (!writer || !writer->writeFromAudioSampleBuffer(signal, 0, signal.getNumSamples()))
                return reviewFailure(__LINE__);
        }
        const auto originalSize = originalFile.getSize();
        const auto originalTime = originalFile.getLastModificationTime();
        if (plugin.loadSample(originalFile, 0).failed()) return reviewFailure(__LINE__);
        auto raw = plugin.instrument();
        raw.zones[0].mapping.start = raw.zones[0].mapping.end = 0;
        raw.zones[0].mapping.loop = false;
        plugin.commitImport(std::move(raw)); selectZone(0);
        const auto singleSource = plugin.instrument();
        const auto before = plugin.changeCount();
        splitSilence.onClick();
        auto* panel = silenceWindow ? dynamic_cast<SilenceSplitPanel*>(silenceWindow->getContentComponent()) : nullptr;
        if (!panel || !panel->review() || plugin.changeCount() != before) return reviewFailure(__LINE__);
        panel->applyForReview();
        if (!awaitDismissal(silenceWindow)) return reviewFailure(__LINE__);
        const auto& sliced = plugin.instrument().zones;
        if (sliced.size() != singleSource.zones.size() + 2 || sliced[3].file != singleSource.zones[1].file
            || originalFile.getSize() != originalSize || originalFile.getLastModificationTime() != originalTime)
            return reviewFailure(__LINE__);
        for (int n = 0; n < 3; ++n)
        {
            const auto& part = sliced[static_cast<std::size_t>(n)];
            const auto& m = part.mapping;
            if (part.file != originalFile || m.sample != sliced.front().mapping.sample || m.root != 55 + n
                || m.low != m.root || m.high != m.root || m.loop || m.start < starts[n] - 1200
                || m.start > starts[n] || m.end < starts[n] + 11520 || m.end > starts[n] + 12800)
                return reviewFailure(__LINE__);
        }
        // Saving itself is a sampler transaction. Test Undo directly after
        // creating the slices, then redo before testing preset persistence.
        undo.onClick();
        if (plugin.instrument().zones.size() != singleSource.zones.size()
            || plugin.instrument().zones.front().file != originalFile
            || plugin.instrument().zones.front().mapping.end != 0) return reviewFailure(__LINE__);
        redo.onClick();
        if (plugin.instrument().zones.size() != singleSource.zones.size() + 2
            || plugin.savePreset(mappedPreset.getFile()).failed()) return reviewFailure(__LINE__);
        if (plugin.loadPreset(mappedPreset.getFile()).failed() || plugin.instrument().zones.size() != singleSource.zones.size() + 2
            || plugin.instrument().zones[2].mapping.root != 57 || plugin.instrument().zones[2].mapping.start <= starts[1])
            return reviewFailure(__LINE__);
        plugin.commitImport(crossfaded); selectZone(0);
    }

    auto boxFixture = crossfaded;
    if (boxFixture.zones.size() != 4) return reviewFailure (__LINE__);
    for (int i = 0; i < 4; ++i)
    {
        auto& z = boxFixture.zones[static_cast<std::size_t> (i)].mapping;
        z.low = z.root = 36 + 12 * i;
        z.high = z.low + 5;
    }
    plugin.commitImport (boxFixture);
    selectZone (3);
    const auto rectFor = [&] (int i) { return display.zoneBounds (boxFixture.zones[static_cast<std::size_t> (i)].mapping); };
    const auto dragBox = [&] (Point<float> from, Point<float> to, int flags)
    {
        const auto makeEvent = [&] (Point<float> where, bool dragged, int modifiers)
        {
            const auto time = Time::getCurrentTime();
            return MouseEvent (Desktop::getInstance().getMainMouseSource(), where, ModifierKeys (modifiers), 0, 0, 0, 0, 0,
                               &display, &display, time, from, time, 1, dragged);
        };
        display.mouseDown (makeEvent (from, false, flags | ModifierKeys::leftButtonModifier));
        display.mouseDrag (makeEvent (to, true, flags | ModifierKeys::leftButtonModifier));
        display.mouseUp (makeEvent (to, true, flags));
    };
    const auto reviewRevision = plugin.changeCount();
    const auto from = Point<float> (rectFor (0).getX() - 8, rectFor (2).getY() + 4);
    const auto to = rectFor (1).getCentre();
    dragBox (from, to, 0);
    if (selectedZones != std::set<int> { 0, 1 } || plugin.changeCount() != reviewRevision) return reviewFailure (__LINE__);
    soft.slider.setValue (2, sendNotificationSync);
    if (plugin.instrument().zones[0].mapping.soft != 2 || plugin.instrument().zones[1].mapping.soft != 2
        || plugin.instrument().zones[2].mapping.soft != 64 || plugin.instrument().zones[3].mapping.soft != 64) return reviewFailure (__LINE__);
    plugin.undoMapping (false); refresh();
    if (plugin.instrument().zones[0].mapping.soft != 1 || plugin.instrument().zones[1].mapping.soft != 1) return reviewFailure (__LINE__);
    const auto c = rectFor (2).getCentre();
    dragBox (c, c + Point<float> (8, 8), ModifierKeys::altModifier | ModifierKeys::commandModifier);
    if (selectedZones != std::set<int> { 0, 1, 2 }) return reviewFailure (__LINE__);
    groups.onClick(); groupRows.selectRow (1);
    dragBox (rectFor (1).getCentre(), rectFor (2).getCentre(), ModifierKeys::altModifier | ModifierKeys::commandModifier);
    if (selectedZones != std::set<int> { 2 }) return reviewFailure (__LINE__);
    plugin.commitImport (crossfaded);
    selectZone (0);
    selectedZones = { 0 }; setSize (1100, 800); loops.onClick(); loopFade.slider.setValue (256, sendNotificationSync);
    zoom.slider.setValue (8, sendNotificationSync); position.slider.setValue (69, sendNotificationSync);
    if (plugin.instrument().zones[0].mapping.loopCrossfade != 256 || ! capture ("sampler-loop-crossfade.png")) return reviewFailure (__LINE__);
    zoom.slider.setValue (1, sendNotificationSync); position.slider.setValue (0, sendNotificationSync);
    auto violin = preserved; violin.name = "Synthetic Violin"; violin.groups.clear(); violin.zones.clear();
    const StringArray names { "Sustain", "Staccato", "Pizzicato" };
    for (int i = 0; i < 3; ++i)
    {
        InstrumentGroup g { i, names[i] }; g.playback.id = i; g.playback.trigger = GroupTrigger::keyswitch; g.playback.key = 24 + i;
        violin.groups.push_back (g);
        auto z = preserved.zones[0]; z.folder = i; z.mapping.low = 48; z.mapping.high = 84; z.mapping.soft = 1; z.mapping.hard = 127;
        z.mapping.oneShot = i != 0; if (i) { z.mapping.loop = false; z.mapping.end = i == 1 ? 12000 : 8000; }
        violin.zones.push_back (z);
    }
    plugin.commitImport (violin); selectZone (0); setSize (1000, 760); groups.onClick(); groupRows.selectRow (1);
    const Point<float> groupPoint { display.getWidth() * .53f, display.getHeight() * .5f };
    const MouseEvent groupClick (Desktop::getInstance().getMainMouseSource(), groupPoint, ModifierKeys (ModifierKeys::leftButtonModifier), 0, 0, 0, 0, 0,
        &display, &display, Time::getCurrentTime(), groupPoint, Time::getCurrentTime(), 1, false);
    display.mouseDown (groupClick); display.mouseUp (groupClick);
    if (selection != 1) return reviewFailure (__LINE__);
    if (triggerMode.getSelectedId() != 2 || keySwitch.slider.getValue() != 25 || ! capture ("sampler-articulation-groups.png")) return reviewFailure (__LINE__);
    keySwitch.slider.setValue (30, sendNotificationSync);
    if (plugin.instrument().groups[1].playback.key != 30 || ! capture ("sampler-keyswitch.png")) return reviewFailure (__LINE__);
    triggerMode.setSelectedId (3, sendNotificationSync); ccNumber.slider.setValue (20, sendNotificationSync); ccLow.slider.setValue (64, sendNotificationSync);
    if (plugin.instrument().groups[1].playback.trigger != GroupTrigger::controller || ! capture ("sampler-cc-range.png")) return reviewFailure (__LINE__);
    releaseTrigger.setToggleState (true, sendNotificationSync);
    if (! plugin.instrument().groups[1].playback.releaseTrigger || ! capture ("sampler-release-trigger.png")) return reviewFailure (__LINE__);
    plugin.commitImport (violin); groupRows.selectRow (0); groups.onClick();
    const auto violinFile = first.getSiblingFile ("Violin.studiosampler");
    if (plugin.savePreset (violinFile).failed() || plugin.loadPreset (violinFile).failed()
        || plugin.instrument().groups[2].playback.key != 26 || plugin.articulations().size() != 3) return reviewFailure (__LINE__);
    // Visual review uses actual synthetic recordings, mapped articulations and
    // working CC curves. It never substitutes mockup values into the editor.
    auto visual = violin;
    visual.name = "Synthetic Violin / Sustain";
    for (std::size_t i = 0; i < visual.zones.size(); ++i)
        visual.zones[i].mapping.controllerFades[0] = { 1, 24, 110, i == 0 };
    plugin.commitImport (visual); selectZone (0); selectedZones = { 0, 1, 2 }; refresh();
    for (const auto size : { Point<int>(1366,768), Point<int>(1920,1080) })
    {
        setSize(size.x,size.y);
        for (const auto view : { Page::mapping, Page::loops, Page::basic })
        {
            setPage(view);
            const auto mode = view == Page::mapping ? "mapping" : view == Page::loops ? "split" : "sound";
            const auto file = "visual-" + String(mode) + "-" + String(size.x) + "x" + String(size.y) + ".png";
            if (!capture(file.toRawUTF8())) return reviewFailure(__LINE__);
        }
    }
    plugin.commitImport (preserved); selectZone (0);
    advanced.onClick();
    if (page != Page::advanced || ! voices.slider.isVisible()) return reviewFailure (__LINE__);
    voices.slider.setValue (16, sendNotificationSync);
    if (plugin.instrument().settings.polyphony != 16) return reviewFailure (__LINE__);
    if (! velocityVolume.slider.isVisible() || velocityVolume.slider.getValue() != 100)
        return reviewFailure (__LINE__);
    velocityVolume.slider.setValue (0, sendNotificationSync);
    if (plugin.instrument().settings.velocityVolumeAmount != 0) return reviewFailure (__LINE__);
    velocityVolume.slider.setValue (100, sendNotificationSync);
    if (!modWheelVolume.slider.isVisible() || modWheelVolume.slider.getValue()!=0)
        return reviewFailure (__LINE__);
    modWheelVolume.slider.setValue (18, sendNotificationSync);
    if (plugin.instrument().settings.modWheelDepthDb!=18) return reviewFailure (__LINE__);
    modWheelVolume.slider.setValue (0, sendNotificationSync);
    if (!synthSound.isVisible() || synthSound.getBounds().isEmpty() || synthSound.getSelectedId()!=1)
        return reviewFailure(__LINE__);
    synthSound.setSelectedId(2,sendNotificationSync);
    if (plugin.instrument().hybrid.factoryId!="obsidian:z1:1" || !synthCC.slider.isEnabled())
        return reviewFailure(__LINE__);
    synthCC.slider.setValue(1,sendNotificationSync);
    if (plugin.instrument().hybrid.cc!=1) return reviewFailure(__LINE__);
    synthSound.setSelectedId(1,sendNotificationSync);
    if (plugin.instrument().hybrid.factoryId.isNotEmpty()) return reviewFailure(__LINE__);
    synthCC.slider.setValue(-1,dontSendNotification);
    setPage(Page::basic);
    if (!samplesPan.slider.isVisible() || !masterPan.slider.isVisible()
        || samplesPan.slider.getBounds().isEmpty() || synthPan.slider.isEnabled()) return reviewFailure(__LINE__);
    samplesLevel.slider.setValue(-6,sendNotificationSync);
    samplesPan.slider.setValue(-50,sendNotificationSync);
    masterPan.slider.setValue(25,sendNotificationSync);
    if (plugin.instrument().mix != LayerMix{-6.f,-.5f,0.f,.25f}) return reviewFailure(__LINE__);
    if (plugin.editLayerMix({}).failed()) return reviewFailure(__LINE__);
    const ScopedValueSetter<AppearanceMetrics> appearanceScope (appearance, appearance);
    appearance.set (175, 130);
    appearanceChanged();
    setSize (618, 460);
    basic.onClick();
    if (! getLocalBounds().contains (keyboard.getBounds()) || viewport.getHeight() <= 0
        || ! body.getLocalBounds().contains (gain.slider.getBounds())
        || ! getLocalBounds().contains (loadPreset.getBounds()) || loadPreset.getBounds().intersects (savePreset.getBounds()))
        return reviewFailure (__LINE__);
    if(std::abs(plugin.instrument().settings.attack-.023f)>=.0001f)return reviewFailure(__LINE__);
    // Capture the actual editor across laptop dimensions at normal and
    // largest text settings. Controls in the scrollable body must have
    // usable bounds, not necessarily be visible simultaneously.
    const auto revision=plugin.changeCount();
    for(int text:{100,130})
        for(const auto size:{Point<int>(1366,768),Point<int>(1920,1080),Point<int>(1024,640)})
        {
            appearance.set(100,text);appearanceChanged();setSize(size.x,size.y);
            for(const auto view:{Page::perform,Page::basic,Page::mapping,Page::loops})
            {
                setPage(view);
                for(auto* c:{&play,&basic,&build,&helpButton,&loadPreset,&savePreset})
                    if(!c->isVisible()||c->getBounds().isEmpty()||!getLocalBounds().contains(c->getBounds()))
                        return reviewFailure(__LINE__);
                if(play.getBounds().intersects(basic.getBounds())||basic.getBounds().intersects(build.getBounds())
                   ||build.getBounds().intersects(helpButton.getBounds())||viewport.getHeight()<=0
                   ||viewport.getBounds().intersects(keyboard.getBounds())||!getLocalBounds().contains(keyboard.getBounds()))
                    return reviewFailure(__LINE__);
                for (const auto& fader : auditionFaders)
                    if (! fader.cc.isVisible() || fader.cc.getBounds().isEmpty() || fader.value.getBounds().isEmpty()
                        || ! getLocalBounds().contains(fader.cc.getBounds()) || ! getLocalBounds().contains(fader.value.getBounds())
                        || fader.value.getRight() > keyboard.getX() || fader.cc.getRight() > keyboard.getX()
                        || fader.cc.getBounds().intersects(fader.value.getBounds()))
                        return reviewFailure(__LINE__);
                if (std::abs (keyboard.getBounds().getCentreX() - footerFrame.withTrimmedLeft(jmin(appearance.span(280),footerFrame.getWidth()*3/10)+appearance.px(9)).getCentreX()) > 1)
                    return reviewFailure(__LINE__);
                if(view==Page::perform&&(!body.getLocalBounds().contains(createInstrument.getBounds())||
                    !body.getLocalBounds().contains(gain.slider.getBounds())||mapping.isVisible()))
                    return reviewFailure(__LINE__);
                if(fxRackButton.isVisible()!=(view==Page::basic)) return reviewFailure(__LINE__);
                if(view==Page::basic&&(!body.getLocalBounds().contains(fxRackButton.getBounds())
                    || fxRackButton.getBounds().isEmpty() || fxRackButton.getBounds().intersects(soundScope.getBounds())))
                    return reviewFailure(__LINE__);
                if(view==Page::basic&&(!body.getLocalBounds().contains(attack.slider.getBounds())||
                    !body.getLocalBounds().contains(tune.slider.getBounds())))
                    return reviewFailure(__LINE__);
                if(view==Page::basic && size.x==1366 && text==100 &&
                    (!viewport.getViewArea().contains(eqWidth.slider.getBounds()) || !viewport.getViewArea().contains(release.slider.getBounds())
                     || !viewport.getViewArea().contains(tune.slider.getBounds()))) return reviewFailure(__LINE__);
                if(view==Page::mapping&&(!mapping.isVisible()||!body.getLocalBounds().contains(root.slider.getBounds())))
                    return reviewFailure(__LINE__);
                if (view==Page::mapping && size.x==1366 && text==100 &&
                    (!viewport.getViewArea().contains(crossfadeHigh.slider.getBounds()) || !viewport.getViewArea().contains(fadeGraph.getBounds())
                     || !viewport.getViewArea().contains(zoneGain.slider.getBounds()))) return reviewFailure(__LINE__);
                if (view==Page::loops && size.x==1366 && text==100 &&
                    (!viewport.getViewArea().contains(loopFade.slider.getBounds()) || !viewport.getViewArea().contains(analyzePitch.getBounds())
                     || !viewport.getViewArea().contains(sampleEnd.slider.getBounds()) || splitMap.getBounds().intersects(display.getBounds()))) return reviewFailure(__LINE__);
                const auto mode=view==Page::perform?"play":view==Page::basic?"sound":view==Page::loops?"split":"build";
                const auto file="m32-sampler-"+String(mode)+"-"+String(size.x)+"x"+String(size.y)+"-text"+String(text)+".png";
                if(output!=File())
                {
                    FileOutputStream stream(output.getChildFile(file));
                    if(!stream.openedOk()||!stream.setPosition(0)||stream.truncate().failed()||
                       !PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()),stream))
                        return reviewFailure(__LINE__);
                }
            }
        }
    if(plugin.changeCount()!=revision)return reviewFailure(__LINE__);
    appearance.set(100,100);appearanceChanged();setSize(800,564);setPage(Page::perform);
    // The guided builder intentionally replaces the instrument. Preserve the
    // two-zone round-trip fixture for the caller, not its transient builder result.
    const auto beforeGuidedReview = plugin.instrument();
    openGuidedBuilder();
    auto* guided=guidedWindow?dynamic_cast<GuidedBuilder*>(guidedWindow->getContentComponent()):nullptr;
    if(!guided||!guided->review(first,output))return reviewFailure(__LINE__);
    MessageManager::getInstance()->runDispatchLoopUntil(20);
    if(plugin.instrument().name!="M32 revised review"||plugin.instrument().zones.size()!=1||
       !plugin.instrument().zones[0].mapping.sample||page!=Page::perform)
        return reviewFailure(__LINE__);
    // The review catalog is isolated from the user's real catalog.
    TemporaryFile libraryFixture(".xml");
    library::Catalog catalog;library::Entry catalogViolin,catalogCello;
    catalogViolin.name="Review Violin";catalogViolin.family="Strings";catalogViolin.source=first;catalogViolin.format="sfz";
    catalogCello.name="Review Cello";catalogCello.family="Strings";catalogCello.source=second;catalogCello.format="sfz";
    catalog.entries={catalogViolin,catalogCello};
    if(library::save(catalog,libraryFixture.getFile()).failed())return reviewFailure(__LINE__);
    library::Manager manager([](Instrument,library::Presentation){},libraryFixture.getFile());
    if(!manager.review(output))return reviewFailure(__LINE__);
    plugin.commitImport(beforeGuidedReview, beforeGuidedReview.dirty);
    selectZone(0);
    if(plugin.instrument().zones.size()!=2 || !plugin.instrument().zones[0].mapping.loop
       || std::abs(plugin.instrument().settings.attack-.023f)>=.0001f)
        return reviewFailure(__LINE__);
    // Exercise the real async Open path with a filtered selection from the
    // previous instrument. Its row highlight must not outlive the inspected zone.
    TemporaryFile reloadFixture(".studiosampler");
    if(plugin.savePreset(reloadFixture.getFile()).failed()) return reviewFailure(__LINE__);
    setPage(Page::mapping); sampleFilter.setText(second.getFileName(),false); selectZone(1);
    startImport({reloadFixture.getFile()},false,-1,true);
    const auto reloadDeadline=Time::getMillisecondCounter()+5000;
    while(importTask && Time::getMillisecondCounter()<reloadDeadline)
        MessageManager::getInstance()->runDispatchLoopUntil(10);
    if(importTask || selection!=initialZone() || selectedZones!=std::set<int>{selection}) return reviewFailure(__LINE__);
    setPage(Page::mapping);
    if(first!=second && sampleRows.getNumSelectedRows()!=0) return reviewFailure(__LINE__);
    sampleFilter.setText({},false);
    // Two keyed companions, a CC-triggered release, and a separate
    // articulation. The real review button must append rather than replace.
    {
        Instrument base, source;
        base.name = "Sustain"; source.name = "Garritan import fixture";
        auto makeZone = [](File path, int folder)
        {
            SampleZone z; z.file = path; z.folder = folder;
            z.mapping.folder = folder; z.mapping.root = 55; z.mapping.low = 52; z.mapping.high = 60;
            z.mapping.soft = 11; z.mapping.hard = 106; z.mapping.start = 1;
            return z;
        };
        base.zones.push_back(makeZone(first, 0));
        base.zones[0].mapping.group = 1;
        base.zones[0].mapping.chokeGroup = 1;
        source.groups = { {0, "Pizzicato", {}}, {1, "Pizzicato", {}}, {2, "Release", {}}, {3, "Tremolo", {}} };
        for (int i = 0; i < 4; ++i)
        {
            auto& g = source.groups[static_cast<std::size_t>(i)].playback;
            g.id = i; g.trigger = GroupTrigger::keyswitch; g.key = i == 3 ? 27 : 26;
            source.zones.push_back(makeZone(second, i));
        }
        auto& loud = source.zones[1].mapping;
        loud.group = 1; loud.chokeGroup = 1;
        loud.controllerFades[0] = { 1, 70, 127, false };
        source.groups[1].playback.extraCc[0] = { 19, 65, 127 }; source.groups[1].playback.extraCcCount = 1;
        auto& release = source.groups[2].playback;
        release.trigger = GroupTrigger::controller; release.controller = 64;
        release.ccLow = 65; release.releaseTrigger = true;
        source.zones[2].mapping.offBy = 1;
        const auto noteChoices = Plugin::articulationChoices(source);
        if (noteChoices.size()!=2 || noteChoices[0].key!=26 || noteChoices[1].key!=27) return reviewFailure(__LINE__);
        TemporaryFile authored(".studiosampler");
        if (!authored.getFile().replaceWithText(instrumentDocument(source, authored.getFile().getParentDirectory())))
            return reviewFailure(__LINE__);
        Instrument read;
        if (Plugin::readArticulationSource(authored.getFile(), read).failed()) return reviewFailure(__LINE__);
        String summary; Instrument rejected;
        if (Plugin::prepareArticulationImport(base, read, 26, 55, rejected, summary).wasOk()) return reviewFailure(__LINE__);
        auto incompatible = base; incompatible.settings.pedalMode = PedalMode::legato;
        if (Plugin::prepareArticulationImport(incompatible, read, 26, 1, rejected, summary).wasOk()) return reviewFailure(__LINE__);
        auto missing = read; missing.zones[0].file = authored.getFile().getSiblingFile("missing-articulation-review.wav");
        if (Plugin::prepareArticulationImport(base, missing, 26, 1, rejected, summary).wasOk()) return reviewFailure(__LINE__);
        plugin.commitImport(base);
        setPage(Page::groups);
        // The button must be in the scrollable group panel, not behind the viewport.
        const auto originalSize = getBounds();
        for (const auto size : { Point<int>(1366, 768), Point<int>(1024, 640), Point<int>(460, 320) })
        {
            setSize(size.x, size.y);
            if (importArticulation.getParentComponent() != &body || !importArticulation.isVisible()
                || importArticulation.getBounds().isEmpty() || !body.getLocalBounds().contains(importArticulation.getBounds())
                || body.getComponentAt(importArticulation.getBounds().getCentre()) != &importArticulation
                || importArticulation.getBounds().intersects(groupRows.getBounds()))
                return reviewFailure(__LINE__);
        }
        setSize(originalSize.getWidth(), originalSize.getHeight());
        startArticulationCombination(std::make_shared<const Instrument>(std::move(read)), 26, 1, plugin.changeCount());
        const auto deadline = Time::getMillisecondCounter() + 5000;
        while (importTask && Time::getMillisecondCounter()<deadline)
            MessageManager::getInstance()->runDispatchLoopUntil(10);
        if (importTask || !importReview || plugin.instrument().zones.size()!=1) return reviewFailure(__LINE__);
        bool confirmed = false;
        for (auto* child : importReview->getContentComponent()->getChildren())
            if (auto* button=dynamic_cast<TextButton*>(child); button && button->getButtonText()=="Add articulation")
            { button->onClick(); confirmed=true; break; }
        if (!confirmed || !awaitDismissal(importReview) || !saveCompositeAsNew) return reviewFailure(__LINE__);
        const auto verify = [&] (const Instrument& checked)
        {
            if (checked.zones.size()!=4 || checked.groups.size()!=4) return false;
            const auto& g = checked.groups;
            const auto& z = checked.zones;
            return g[0].playback.switchDefault==0 && g[0].playback.key==0
                && g[1].playback.key==1 && g[2].playback.key==1 && g[3].playback.key==1
                && g[2].playback.extraCcCount==1 && g[2].playback.extraCc[0]==CcCondition{19,65,127}
                && g[3].playback.extraCcCount==1 && g[3].playback.extraCc[0]==CcCondition{64,65,127}
                && g[3].playback.releaseTrigger && z[2].mapping.controllerFades[0]==loud.controllerFades[0]
                && z[2].mapping.group!=z[0].mapping.group && z[2].mapping.chokeGroup!=z[0].mapping.chokeGroup
                && z[3].mapping.offBy==z[2].mapping.chokeGroup && z[2].file==second
                && z[2].mapping.root==55 && z[2].mapping.soft==11 && z[2].mapping.start==1;
        };
        if (!verify(plugin.instrument())) return reviewFailure(__LINE__);
        TemporaryFile composite(".studiosampler");
        if (plugin.savePreset(composite.getFile()).failed() || plugin.loadPreset(composite.getFile()).failed()
            || !verify(plugin.instrument())) return reviewFailure(__LINE__);
        saveCompositeAsNew=false;
    }
    {
        // Exercise the real designer entry, authenticated model revision and
        // both the custom and standard Play layouts, then leave the fixture clean.
        setPage(Page::perform);
        if (!designButton.isVisible() || designButton.getBounds().isEmpty()) return reviewFailure(__LINE__);
        designButton.onClick();
        if (!designWindow || !designWindow->getContentComponent()) return reviewFailure(__LINE__);
        auto* designer=designWindow->getContentComponent();
        const auto press=[designer](const String& caption)
        {
            for(auto* child:designer->getChildren())
                if(auto* b=dynamic_cast<TextButton*>(child);b && b->getButtonText()==caption && b->isEnabled())
                {b->onClick();return true;}
            return false;
        };
        const auto choose=[designer](const String& title,int id)
        {
            for(auto* child:designer->getChildren())
                if(auto* b=dynamic_cast<ComboBox*>(child);b && b->getTitle()==title && b->isEnabled())
                {b->setSelectedId(id,sendNotificationSync);return b->getSelectedId()==id;}
            return false;
        };
        const auto pin=[designer](const String& title)
        {
            for(auto* child:designer->getChildren())
                if(auto* b=dynamic_cast<ToggleButton*>(child);b && b->getButtonText()==title && b->isEnabled())
                {b->setToggleState(true,dontSendNotification);b->onClick();return true;}
            return false;
        };
        if(!press("+ Fader") || !choose("Control style",6) || !choose("Control colour",5) || !choose("Fader orientation",2)
            || !pin("Instrument dock") || !pin("Transport strip")
            || !press("+ Knob") || !choose("Control style",5) || !choose("Control colour",2) || !pin("Instrument dock")
            || !press("+ Button") || !choose("Control style",2) || !choose("Control colour",4)
            || !pin("Instrument dock") || !pin("Transport strip")) return reviewFailure(__LINE__);
        if(output!=File())
        {
            FileOutputStream shot(output.getChildFile("sampler-instrument-designer.png"));
            if(!shot.openedOk() || !shot.setPosition(0) || shot.truncate().failed()
                || !PNGImageFormat().writeImageToStream(designer->createComponentSnapshot(designer->getLocalBounds()),shot))
                return reviewFailure(__LINE__);
        }
        if(!press("Apply design") || plugin.instrument().design.controls.size()!=3
            || !designedPlay || !designedPlay->isVisible() || !standardPlayButton.isVisible())
            return reviewFailure(__LINE__);
        const auto& controls=plugin.instrument().design.controls;
        if(!controls[0].vertical || controls[0].skin!=DesignSkin::CrayonGlass || controls[0].colour!=4
            || !controls[0].showDock || !controls[0].showTransport || controls[1].skin!=DesignSkin::SolidCrayon
            || controls[2].skin!=DesignSkin::IceConsole) return reviewFailure(__LINE__);
        // Surface tabs now select the independently editable canvas. The Preview
        // button renders that canvas using the same view as the live host.
        const auto captureSurface=[&](const String& name,const String& filename)
        {
            if(!press(name) || !press("Preview"))return false;
            const auto children=designer->getChildren();
            const bool rendered=std::any_of(children.begin(),children.end(),[](auto* child)
            {
                const auto* view=dynamic_cast<SamplerInstrumentView*>(child);
                return view!=nullptr && view->isVisible() && !view->getBounds().isEmpty();
            });
            if(!rendered)return false;
            if(output==File())return true;
            FileOutputStream shot(output.getChildFile(filename));
            return shot.openedOk() && shot.setPosition(0) && shot.truncate().wasOk()
                && PNGImageFormat().writeImageToStream(designer->createComponentSnapshot(designer->getLocalBounds()),shot);
        };
        if(!captureSurface("Full Play","sampler-skinned-full.png")
            || !captureSurface("Right Dock","sampler-skinned-dock.png")
            || !captureSurface("Transport","sampler-skinned-transport.png")) return reviewFailure(__LINE__);
        designWindow->exitModalState(0);
        if(!awaitDismissal(designWindow) || !capture("sampler-designed-play.png")) return reviewFailure(__LINE__);
        standardPlayButton.onClick();
        if(designedPlay->isVisible() || !createInstrument.isVisible()) return reviewFailure(__LINE__);
        standardPlay=false;
    }
    plugin.commitImport(beforeGuidedReview,beforeGuidedReview.dirty);selectZone(0);setPage(Page::perform);
    return true;
}
#endif

std::unique_ptr<tracktion::Plugin::EditorComponent> Plugin::createEditor()
{
    return std::make_unique<Editor> (*this);
}
}
