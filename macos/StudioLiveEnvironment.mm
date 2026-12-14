// SPDX-License-Identifier: GPL-3.0-or-later
#import <AppKit/AppKit.h>
#include <IOKit/ps/IOPowerSources.h>
#include <IOKit/ps/IOPSKeys.h>

namespace studio
{
bool deskMotionAllowed()
{
    if (@available(macOS 10.12, *))
        return ! [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion];
    return false;
}

bool deskOnACPower()
{
    const auto info = IOPSCopyPowerSourcesInfo();
    if (info == nullptr) return false;
    const auto type = IOPSGetProvidingPowerSourceType (info);
    const bool onAC = type != nullptr && CFEqual (type, CFSTR (kIOPSACPowerValue));
    CFRelease (info);
    return onAC;
}
}
