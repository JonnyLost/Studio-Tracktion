// SPDX-License-Identifier: GPL-3.0-or-later
// Main-thread presentation only; AVFoundation performs decoding asynchronously.
#import <Foundation/Foundation.h>
#import <AVFoundation/AVFoundation.h>
#import <CoreVideo/CoreVideo.h>
#include <cmath>
#include <cstddef>
#include <dispatch/dispatch.h>

@interface StudioDeskVideo : NSObject
@property(nonatomic,strong) AVURLAsset* asset;
@property(nonatomic,strong) AVPlayer* player;
@property(nonatomic,strong) AVPlayerItemVideoOutput* output;
@property(nonatomic,strong) id endObserver;
@property(nonatomic) BOOL failed;
- (void)stop;
- (void)open:(NSURL*)url;
@end

@implementation StudioDeskVideo
- (void)stop
{
    if (self.endObserver) [[NSNotificationCenter defaultCenter] removeObserver:self.endObserver];
    self.endObserver = nil;
    [self.asset cancelLoading];
    [self.player pause];
    [self.player.currentItem cancelPendingSeeks];
    if (self.output) [self.player.currentItem removeOutput:self.output];
    [self.player replaceCurrentItemWithPlayerItem:nil];
    self.output = nil;
    self.player = nil;
    self.asset = nil;
}
- (void)open:(NSURL*)url
{
    if (!url.isFileURL) { self.failed = YES; return; }
    self.asset = [AVURLAsset URLAssetWithURL:url options:nil];
    AVURLAsset* asset = self.asset;
    __weak StudioDeskVideo* weakSelf = self;
    [asset loadValuesAsynchronouslyForKeys:@[@"tracks", @"duration", @"playable"] completionHandler:^{
        bool valid = true;
        for (NSString* key in @[@"tracks", @"duration", @"playable"])
            if ([asset statusOfValueForKey:key error:nullptr] != AVKeyValueStatusLoaded) valid = false;
        if (valid)
        {
            const double duration = CMTimeGetSeconds(asset.duration);
            NSArray<AVAssetTrack*>* tracks = [asset tracksWithMediaType:AVMediaTypeVideo];
            valid = asset.playable && tracks.count == 1 && asset.tracks.count == 1
                && std::isfinite(duration) && duration >= 0.25 && duration <= 60.0;
            if (valid)
            {
                AVAssetTrack* track = tracks.firstObject;
                const CGSize size = track.naturalSize;
                const float fps = track.nominalFrameRate;
                valid = size.width > 0 && size.height > 0 && size.width <= 1280 && size.height <= 720
                    && std::isfinite(fps) && fps > 0 && fps <= 30.1f;
                if (track.formatDescriptions.count == 0) valid = false;
                for (id format in track.formatDescriptions)
                    if (CMFormatDescriptionGetMediaSubType((__bridge CMFormatDescriptionRef)format) != kCMVideoCodecType_H264)
                        valid = false;
            }
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            StudioDeskVideo* strong = weakSelf;
            if (!strong || strong.asset != asset) return;
            if (!valid) { strong.failed = YES; return; }
            AVPlayerItem* item = [AVPlayerItem playerItemWithAsset:asset];
            strong.output = [[AVPlayerItemVideoOutput alloc] initWithPixelBufferAttributes:
                @{ (__bridge NSString*)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA) }];
            strong.output.suppressesPlayerRendering = YES;
            [item addOutput:strong.output];
            strong.player = [AVPlayer playerWithPlayerItem:item];
            strong.player.muted = YES;
            strong.player.actionAtItemEnd = AVPlayerActionAtItemEndPause;
            strong.endObserver = [[NSNotificationCenter defaultCenter]
                addObserverForName:AVPlayerItemDidPlayToEndTimeNotification object:item
                queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification* notification) {
                    StudioDeskVideo* current = weakSelf;
                    if (!current || current.player.currentItem != notification.object) return;
                    [current.player seekToTime:kCMTimeZero toleranceBefore:kCMTimeZero
                        toleranceAfter:kCMTimeZero completionHandler:^(BOOL finished) {
                            dispatch_async(dispatch_get_main_queue(), ^{
                                StudioDeskVideo* live = weakSelf;
                                if (finished && live && live.player.currentItem == item) [live.player play];
                            });
                        }];
                }];
            [strong.player play];
        });
    }];
}
@end

extern "C" void* studioDeskVideoCreate (const char* path)
{
    if (!path) return nullptr;
    StudioDeskVideo* video = [[StudioDeskVideo alloc] init];
    [video open:[NSURL fileURLWithPath:[NSString stringWithUTF8String:path]]];
    return (__bridge_retained void*)video;
}
extern "C" void studioDeskVideoDestroy (void* opaque)
{
    if (!opaque) return;
    StudioDeskVideo* video = (__bridge_transfer StudioDeskVideo*)opaque;
    [video stop];
}
extern "C" int studioDeskVideoPoll (void* opaque, void* context,
                                   void (*receive)(void*, int, int, const unsigned char*, size_t))
{
    if (!opaque || !receive) return -1;
    StudioDeskVideo* video = (__bridge StudioDeskVideo*)opaque;
    if (video.failed || video.player.status == AVPlayerStatusFailed
        || video.player.currentItem.status == AVPlayerItemStatusFailed) return -1;
    if (!video.output || video.player.currentItem.status != AVPlayerItemStatusReadyToPlay) return 0;
    const CMTime time = video.player.currentTime;
    if (![video.output hasNewPixelBufferForItemTime:time]) return 0;
    CVPixelBufferRef frame = [video.output copyPixelBufferForItemTime:time itemTimeForDisplay:nullptr];
    if (!frame) return 0;
    const size_t w = CVPixelBufferGetWidth(frame), h = CVPixelBufferGetHeight(frame);
    if (w == 0 || h == 0 || w > 1280 || h > 720 || CVPixelBufferGetPixelFormatType(frame) != kCVPixelFormatType_32BGRA)
    { CVPixelBufferRelease(frame); return -1; }
    if (CVPixelBufferLockBaseAddress(frame, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess)
    { CVPixelBufferRelease(frame); return 0; }
    const auto* bytes = static_cast<const unsigned char*>(CVPixelBufferGetBaseAddress(frame));
    const auto stride = CVPixelBufferGetBytesPerRow(frame);
    if (bytes && stride >= w * 4) receive(context, int(w), int(h), bytes, stride);
    CVPixelBufferUnlockBaseAddress(frame, kCVPixelBufferLock_ReadOnly);
    CVPixelBufferRelease(frame);
    return 1;
}
