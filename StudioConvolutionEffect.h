// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>
#include "StageConvolution.h"
#include "SpatialPublication.h"

namespace studio::spatial
{
// Independent native mixer insert; not a managed Stage processor.
class ConvolutionPlugin final : public tracktion::Plugin
{
public:
    static constexpr const char* xmlTypeName="studioConvolutionV1";
    explicit ConvolutionPlugin(tracktion::PluginCreationInfo);
    ~ConvolutionPlugin() override;
    juce::String getName() const override { return "Studio Convolution"; }
    juce::String getPluginType() override { return xmlTypeName; }
    juce::String getVendor() override { return "Studio"; }
    juce::String getSelectableDescription() override { return "Native true-stereo convolution insert"; }
    bool canBeAddedToClip() override { return false; }
    bool canBeAddedToRack() override { return false; }
    bool noTail() override { return false; }
    bool producesAudioWhenNoAudioInput() override { return true; }
    double getTailLength() const override { return 4.25; }
    int getNumOutputChannelsGivenInputs(int n) override { return std::max(2,n); }
    BusLayout getBusses() const override { return BusLayout::singleStereoInOut(); }
    void initialise(const tracktion::PluginInitialisationInfo&) override;
    void deinitialise() override;
    void reset() override;
    void applyToBuffer(const tracktion::PluginRenderContext&) override;

    acoustics::Controls controls() const;
    void setControls(acoustics::Controls);
    juce::String selection() const;
    // Changes the snapshot only when stopped and source checksum is valid.
    juce::Result select(const juce::String&);
    juce::String status() const;
    std::array<float,2> levels() const noexcept { return {input.load(),output.load()}; }
    std::size_t wrapperBytes() const noexcept { return memory.load(); }
private:
    void valueTreePropertyChanged(juce::ValueTree&,const juce::Identifier&) override;
    void publish();
    std::unique_ptr<acoustics::Core> dsp;
    Publication<acoustics::Controls> publication;
    unsigned accepted=0;
    bool explicitSelectionChange=false; // settings-thread only
    int maximum=1;
    float meterTime=14400;
    std::atomic<float> input{0},output{0};
    std::atomic<std::size_t> memory{0};
    std::atomic<int> loadState{0}; // 0 unprepared, 1 ready, 2 unavailable, 3 changed
    std::atomic<unsigned> selectionRevision{0},preparedRevision{0};
    std::atomic<bool> hasSelection{false};
};
class ConvolutionWindow final : public juce::DocumentWindow
{
public:
    using Resolve=std::function<ConvolutionPlugin*()>;
    explicit ConvolutionWindow(Resolve);
    void closeButtonPressed() override { setVisible(false); }
    void appearanceChanged();
};
}
