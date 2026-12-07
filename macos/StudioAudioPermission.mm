// SPDX-License-Identifier: GPL-3.0-or-later
#import <AVFoundation/AVFoundation.h>
#include <dispatch/dispatch.h>
#include <functional>

int studioAudioInputAuthorization()
{
    switch ([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio])
    {
        case AVAuthorizationStatusAuthorized: return 1;
        case AVAuthorizationStatusNotDetermined: return 0;
        default: return 2;
    }
}
void studioRequestAudioInputPermission (std::function<void(bool)> callback)
{
    const int status = studioAudioInputAuthorization();
    if (status != 0)
    {
        callback (status == 1);
        return;
    }
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL granted)
    {
        dispatch_async(dispatch_get_main_queue(), ^{ callback (granted == YES); });
    }];
}
