#include "StandaloneAudioSession.h"
#import <AVFoundation/AVFoundation.h>

namespace ksh
{
std::shared_ptr<void> observeSession (std::function<void (SessionEvent)> notify)
{
    // JUCE's device error callback runs under the device lock and omits
    // interruption ends and media resets. Deliver all events after that lock.
    auto* tokens = [NSMutableArray array];
    auto add = ^(NSString* name, void (^handler)(NSNotification*)) {
        [tokens addObject:[NSNotificationCenter.defaultCenter addObserverForName:name object:nil queue:nil
            usingBlock:^(NSNotification* note) {
                dispatch_async (dispatch_get_main_queue(), ^{ handler (note); });
            }]];
    };
    add (AVAudioSessionInterruptionNotification, ^(NSNotification* note) {
        auto type = [note.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue];
        notify (type == AVAudioSessionInterruptionTypeBegan ? SessionEvent::interrupted : SessionEvent::ended);
    });
    add (AVAudioSessionMediaServicesWereLostNotification, ^(NSNotification*) { notify (SessionEvent::lost); });
    add (AVAudioSessionMediaServicesWereResetNotification, ^(NSNotification*) { notify (SessionEvent::reset); });
    add (AVAudioSessionRouteChangeNotification, ^(NSNotification* note) {
        auto reason = [note.userInfo[AVAudioSessionRouteChangeReasonKey] unsignedIntegerValue];
        if (reason == AVAudioSessionRouteChangeReasonOldDeviceUnavailable
            || reason == AVAudioSessionRouteChangeReasonNoSuitableRouteForCategory)
            notify (SessionEvent::disconnected);
        else if (reason == AVAudioSessionRouteChangeReasonNewDeviceAvailable
                 || reason == AVAudioSessionRouteChangeReasonRouteConfigurationChange)
            notify (SessionEvent::routeChanged);
    });
    return { (__bridge_retained void*) tokens, [] (void* handle)
    {
        NSArray* observers = (__bridge_transfer NSArray*) handle;
        for (id token in observers) [NSNotificationCenter.defaultCenter removeObserver:token];
    } };
}
}
