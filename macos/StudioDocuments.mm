// SPDX-License-Identifier: GPL-3.0-or-later
#import <AppKit/AppKit.h>

// Called on JUCE's main/message thread only after a document is accepted.
extern "C" void studioNoteRecentDocument (const char* path, bool directory)
{
    if (path == nullptr || *path == '\0') return;
    @autoreleasepool
    {
        NSString* filename = [NSString stringWithUTF8String:path];
        if (filename != nil)
            [[NSDocumentController sharedDocumentController] noteNewRecentDocumentURL:
                [NSURL fileURLWithPath:filename isDirectory:directory ? YES : NO]];
    }
}
