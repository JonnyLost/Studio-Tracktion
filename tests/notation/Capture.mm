// SPDX-License-Identifier: GPL-3.0-or-later
#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>

static WKWebView* findScore (NSView* root)
{
    if ([root isKindOfClass:WKWebView.class]) return (WKWebView*) root;
    for (NSView* child in root.subviews)
        if (WKWebView* score = findScore (child)) return score;
    return nil;
}

// Test process only. Capture Studio's own view, with no desktop permissions.
extern "C" bool studioCaptureScore (const char* file)
{
    NSString* path = [NSString stringWithUTF8String:file];
    for (NSWindow* window in NSApp.windows)
    {
        WKWebView* web = findScore (window.contentView);
        if (!web || ![web.URL.host isEqualToString:@"juce.backend"]) continue;
        [web takeSnapshotWithConfiguration:nil completionHandler:^(NSImage* image, NSError* error) {
            if (error || !image) return;
            NSBitmapImageRep* bitmap = [NSBitmapImageRep imageRepWithData:image.TIFFRepresentation];
            NSData* data = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
            [data writeToFile:path atomically:YES];
        }];
        return true;
    }
    return false;
}
