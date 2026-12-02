// SPDX-License-Identifier: GPL-3.0-or-later
// A separate, main-thread-owned AVPlayer. No Tracktion graph or DAW bus.
#import <Foundation/Foundation.h>
#import <AVFoundation/AVFoundation.h>
#include <cmath>

@interface StudioListeningPlayer : NSObject
@property(nonatomic,strong) AVPlayer* player;
@property(nonatomic,strong) id endObserver;
@property(nonatomic) BOOL ended;
- (void)stop;
- (bool)play:(NSURL*)url volume:(float)volume;
@end
@implementation StudioListeningPlayer
- (void)stop
{
    if (self.endObserver)
        [[NSNotificationCenter defaultCenter] removeObserver:self.endObserver];
    self.endObserver = nil;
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
    __weak StudioListeningPlayer* weakSelf = self;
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
