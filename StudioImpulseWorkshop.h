// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <JuceHeader.h>
namespace studio::spatial
{
class WorkshopWindow final : public juce::DocumentWindow
{
public:
    using Resolve=std::function<tracktion::Edit*()>;
    explicit WorkshopWindow(Resolve);
    void closeButtonPressed() override;
    void appearanceChanged();
   #if STUDIO_SPATIAL_TESTS
    bool showPageForReview(int index);
   #endif
};
}
