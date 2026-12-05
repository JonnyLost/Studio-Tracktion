// SPDX-License-Identifier: GPL-3.0-or-later
// A separate, main-thread-owned AVPlayer. No Tracktion graph or DAW bus.
#import <Foundation/Foundation.h>
#import <AVFoundation/AVFoundation.h>
#include <cmath>
#include <dispatch/dispatch.h>

@interface StudioListeningPlayer : NSObject <AVPlayerItemMetadataOutputPushDelegate>
@property(nonatomic,strong) AVPlayer* player;
@property(nonatomic,strong) id endObserver;
@property(nonatomic) BOOL ended;
@property(nonatomic,strong) AVPlayerItemMetadataOutput* metadataOutput;
@property(nonatomic,strong) NSMutableDictionary<NSString*, NSString*>* tags;
@property(nonatomic,copy) NSString* metadataJSON;
- (void)stop;
- (void)acceptMetadata:(AVMetadataItem*)item;
- (bool)play:(NSURL*)url volume:(float)volume;
@end
@implementation StudioListeningPlayer
- (void)stop
{
    if (self.endObserver)
        [[NSNotificationCenter defaultCenter] removeObserver:self.endObserver];
    self.endObserver = nil;
    if (self.metadataOutput) { [self.metadataOutput setDelegate:nil queue:nullptr]; [self.player.currentItem removeOutput:self.metadataOutput]; }
    self.metadataOutput = nil;
    self.tags = nil;
    self.metadataJSON = nil;
    [self.player pause];
    [self.player.currentItem cancelPendingSeeks];
    [self.player.currentItem.asset cancelLoading];
    [self.player replaceCurrentItemWithPlayerItem:nil];
    self.player = nil;
    self.ended = NO;
}
- (bool)play:(NSURL*)url volume:(float)volume
{
    [self stop];
    if (!url) return false;
    AVPlayerItem* item = [AVPlayerItem playerItemWithURL:url];
    if (!item) return false;
    self.player = [AVPlayer playerWithPlayerItem:item];
    if (!self.player) return false;
    self.player.volume = volume;
    self.tags = [NSMutableDictionary dictionary];
    self.metadataOutput = [[AVPlayerItemMetadataOutput alloc] initWithIdentifiers:nil];
    [self.metadataOutput setDelegate:self queue:dispatch_get_main_queue()];
    [item addOutput:self.metadataOutput];
    __weak StudioListeningPlayer* weakSelf = self;
    // Tags for local recordings are loaded asynchronously. No synchronous
    // asset-property reads of remote streams, or separate network metadata API.
    if (url.isFileURL)
    {
        AVAsset* asset = item.asset;
        __weak AVPlayerItem* weakItem = item;
        [asset loadValuesAsynchronouslyForKeys:@[@"commonMetadata"] completionHandler:^{
            if ([asset statusOfValueForKey:@"commonMetadata" error:nullptr] != AVKeyValueStatusLoaded) return;
            for (AVMetadataItem* tag in asset.commonMetadata)
            {
                [tag loadValuesAsynchronouslyForKeys:@[@"value"] completionHandler:^{
                    if ([tag statusOfValueForKey:@"value" error:nullptr] != AVKeyValueStatusLoaded) return;
                    dispatch_async(dispatch_get_main_queue(), ^{
                        StudioListeningPlayer* strong = weakSelf;
                        AVPlayerItem* current = weakItem;
                        if (strong && current && strong.player.currentItem == current) [strong acceptMetadata:tag];
                    });
                }];
            }
        }];
    }
    self.endObserver = [[NSNotificationCenter defaultCenter]
        addObserverForName:AVPlayerItemDidPlayToEndTimeNotification object:item
        queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification* notification)
        {
            StudioListeningPlayer* strong = weakSelf;
            if (strong && strong.player.currentItem == notification.object) strong.ended = YES;
        }];
    [self.player play];
    return true;
}
- (void)acceptMetadata:(AVMetadataItem*)item
{
    NSString* key = item.commonKey;
    NSString* identifier = item.identifier.lowercaseString;
    NSString* destination = nil;
    if ([key isEqualToString:AVMetadataCommonKeyTitle] || [identifier containsString:@"streamtitle"])
        destination = @"title";
    else if ([key isEqualToString:AVMetadataCommonKeyArtist]) destination = @"artist";
    else if ([key isEqualToString:AVMetadataCommonKeyAlbumName]) destination = @"album";
    if (!destination) return;
    NSString* value = [item.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (!value.length) return;
    if (value.length > 512) value = [value substringToIndex:512];
    if ([self.tags[destination] isEqualToString:value]) return;
    self.tags[destination] = value;
    NSData* json = [NSJSONSerialization dataWithJSONObject:self.tags options:0 error:nullptr];
    if (json) self.metadataJSON = [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding];
}
- (void)metadataOutput:(AVPlayerItemMetadataOutput*)output
    didOutputTimedMetadataGroups:(NSArray<AVTimedMetadataGroup*>*)groups
    fromPlayerItemTrack:(AVPlayerItemTrack*)track
{
    if (output != self.metadataOutput) return;
    for (AVTimedMetadataGroup* group in groups)
    {
        // Ignore unrelated metadata (e.g. advertisements and timestamps).
        // A changed song title invalidates the previous artist and album.
        // Collect the title first because groups need not order tags.
        for (AVMetadataItem* item in group.items)
        {
            if (![item.commonKey isEqualToString:AVMetadataCommonKeyTitle]
                && ![item.identifier.lowercaseString containsString:@"streamtitle"]) continue;
            NSString* title = [item.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            if (title.length && ![self.tags[@"title"] isEqualToString:title])
            {
                [self.tags removeAllObjects];
                self.metadataJSON = nil;
            }
            [self acceptMetadata:item];
        }
        for (AVMetadataItem* item in group.items) [self acceptMetadata:item];
    }
}
@end
extern "C" void* studioListeningCreate()
{ return (__bridge_retained void*)[[StudioListeningPlayer alloc] init]; }
extern "C" void studioListeningDestroy(void* opaque)
{
    StudioListeningPlayer* service = (__bridge_transfer StudioListeningPlayer*)opaque;
    [service stop];
}
extern "C" bool studioListeningPlay(void* opaque, const char* source, bool local, float volume)
{
    if (!opaque || !source) return false;
    NSString* value = [NSString stringWithUTF8String:source];
    if (!value) return false;
    NSURL* url = local ? [NSURL fileURLWithPath:value] : [NSURL URLWithString:value];
    if (!local && (![url.scheme.lowercaseString isEqualToString:@"https"]
        || !url.host.length || url.user.length || url.password.length)) return false;
    return [(__bridge StudioListeningPlayer*)opaque play:url volume:volume];
}
extern "C" void studioListeningStop(void* opaque)
{ [(__bridge StudioListeningPlayer*)opaque stop]; }
extern "C" void studioListeningVolume(void* opaque, float volume)
{ ((__bridge StudioListeningPlayer*)opaque).player.volume = volume; }
// -1 error, 0 waiting, 1 playing, 2 ended, 3 idle.
extern "C" int studioListeningState(void* opaque)
{
    StudioListeningPlayer* service = (__bridge StudioListeningPlayer*)opaque;
    AVPlayer* player = service.player;
    if (!player) return 3;
    if (player.error || player.status == AVPlayerStatusFailed || player.currentItem.status == AVPlayerItemStatusFailed) return -1;
    if (service.ended) return 2;
    return player.timeControlStatus == AVPlayerTimeControlStatusPlaying ? 1 : 0;
}
extern "C" double studioListeningPosition(void* opaque)
{
    AVPlayer* player = ((__bridge StudioListeningPlayer*)opaque).player;
    if (!player) return 0;
    double seconds = CMTimeGetSeconds(player.currentTime);
    return std::isfinite(seconds) && seconds >= 0 ? seconds : 0;
}
extern "C" double studioListeningDuration(void* opaque)
{
    AVPlayerItem* item = ((__bridge StudioListeningPlayer*)opaque).player.currentItem;
    if (!item) return 0;
    double seconds = CMTimeGetSeconds(item.duration);
    return std::isfinite(seconds) && seconds > 0 ? seconds : 0;
}
extern "C" void studioListeningSeek(void* opaque, double seconds)
{
    AVPlayer* player = ((__bridge StudioListeningPlayer*)opaque).player;
    if (player && std::isfinite(seconds) && seconds >= 0)
        [player seekToTime:CMTimeMakeWithSeconds(seconds, 600)];
}

extern "C" void studioListeningPause(void* opaque, bool paused)
{
    AVPlayer* player = ((__bridge StudioListeningPlayer*)opaque).player;
    if (paused) [player pause]; else [player play];
}
extern "C" const char* studioListeningMetadata(void* opaque)
{ return ((__bridge StudioListeningPlayer*)opaque).metadataJSON.UTF8String; }
