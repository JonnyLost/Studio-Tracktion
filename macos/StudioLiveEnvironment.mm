// SPDX-License-Identifier: GPL-3.0-or-later
#import <AppKit/AppKit.h>

namespace studio
{
bool deskMotionAllowed()
{
    if (@available(macOS 10.12, *))
        return ! [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion];
    return false;
}
}
