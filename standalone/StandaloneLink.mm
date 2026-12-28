#include "StandaloneLink.h"
#include "LinkTransport.h"
#include "StandaloneMidiClock.h"
#include <mach/mach_time.h>

#if JUCE_IOS
 #import <UIKit/UIKit.h>
 #include <ABLLink.h>
 #include <ABLLinkSettingsViewController.h>
#else
 #include <ableton/Link.hpp>
 #import <Network/Network.h>
#endif

namespace ksh
{
namespace
{
    // KSH's metronome accents every four beats. Pattern length and rate can
    // change during a set without changing the shared bar or launch boundary.
    constexpr double quantum = 4.0;

   #if JUCE_IOS
    class Session
    {
    public:
        explicit Session (double bpm) : link (ABLLinkNew (bpm))
        {
            linkEnabled.store (ABLLinkIsEnabled (link), std::memory_order_relaxed);
            transportSynced.store (ABLLinkIsStartStopSyncEnabled (link), std::memory_order_relaxed);
            ABLLinkSetIsEnabledCallback (link, updateFlag, &linkEnabled);
            ABLLinkSetIsStartStopSyncEnabledCallback (link, updateFlag, &transportSynced);
        }
        ~Session() { ABLLinkDelete (link); }
        bool enabled() const { return linkEnabled.load (std::memory_order_relaxed); }
        bool syncsTransport() const { return transportSynced.load (std::memory_order_relaxed); }
        auto peers() const { return ABLLinkNumPeers (link); }
        void setActive (bool active) { ABLLinkSetActive (link, active); }
        auto capture() { return ABLLinkCaptureAudioSessionState (link); }
        void commit (ABLLinkSessionStateRef state) { ABLLinkCommitAudioSessionState (link, state); }
        auto appState() const { return ABLLinkCaptureAppSessionState (link); }
        static double tempo (ABLLinkSessionStateRef state) { return ABLLinkGetTempo (state); }
        static auto transportTime (ABLLinkSessionStateRef state) { return static_cast<std::int64_t> (ABLLinkTimeForIsPlaying (state)); }
        static bool playing (ABLLinkSessionStateRef state) { return ABLLinkIsPlaying (state); }
        static void setTempo (ABLLinkSessionStateRef state, double bpm, uint64_t time) { ABLLinkSetTempo (state, bpm, time); }
        static void setPlaying (ABLLinkSessionStateRef state, bool shouldPlay, uint64_t time) { ABLLinkSetIsPlaying (state, shouldPlay, time); }
        static void requestLaunch (ABLLinkSessionStateRef state, uint64_t time) { ABLLinkRequestBeatAtTime (state, 0.0, time, quantum); }
        static void requestSharedLaunch (ABLLinkSessionStateRef state) { ABLLinkRequestBeatAtStartPlayingTime (state, 0.0, quantum); }
        static double beat (ABLLinkSessionStateRef state, uint64_t time) { return ABLLinkBeatAtTime (state, time, quantum); }

        ABLLinkRef link;

    private:
        static void updateFlag (bool value, void* context)
        {
            static_cast<std::atomic<bool>*> (context)->store (value, std::memory_order_relaxed);
        }
        std::atomic<bool> linkEnabled { false }, transportSynced { false };
    };
   #else
    class Session
    {
    public:
        explicit Session (double bpm) : link (bpm) {}
        bool enabled() const { return link.isEnabled(); }
        bool syncsTransport() const { return link.isStartStopSyncEnabled(); }
        auto peers() const { return link.numPeers(); }
        auto capture() { return link.captureAudioSessionState(); }
        void commit (ableton::Link::SessionState state) { link.commitAudioSessionState (state); }
        auto appState() const { return link.captureAppSessionState(); }
        static double tempo (const ableton::Link::SessionState& state) { return state.tempo(); }
        static auto transportTime (const ableton::Link::SessionState& state) { return state.timeForIsPlaying().count(); }
        static bool playing (const ableton::Link::SessionState& state) { return state.isPlaying(); }
        static void setTempo (ableton::Link::SessionState& state, double bpm, std::chrono::microseconds time) { state.setTempo (bpm, time); }
        static void setPlaying (ableton::Link::SessionState& state, bool shouldPlay, std::chrono::microseconds time) { state.setIsPlaying (shouldPlay, time); }
        static void requestLaunch (ableton::Link::SessionState& state, std::chrono::microseconds time) { state.requestBeatAtTime (0.0, time, quantum); }
        static void requestSharedLaunch (ableton::Link::SessionState& state) { state.requestBeatAtStartPlayingTime (0.0, quantum); }
        static double beat (const ableton::Link::SessionState& state, std::chrono::microseconds time) { return state.beatAtTime (time, quantum); }

        ableton::Link link;
    };
   #endif

    class LinkClock final : public StandaloneLink
    {
    public:
        LinkClock (double bpm, [[maybe_unused]] juce::PropertySet* preferences)
            : session (bpm)
           #if !JUCE_IOS
            , settings (preferences)
           #endif
        {
            mach_timebase_info (&timebase);
           #if JUCE_IOS
            session.setActive (true);
           #else
            if (settings != nullptr)
            {
                session.link.enableStartStopSync (settings->getBoolValue ("linkStartStopSync"));
                enableLink (settings->getBoolValue ("linkEnabled"));
            }
           #endif
        }

        ~LinkClock() override
        {
           #if JUCE_IOS
            if (settingsView != nil)
                [settingsView dismissViewControllerAnimated:NO completion:nil];
            settingsView = nil;
            session.setActive (false);
           #else
            if (discoveryPath) nw_connection_cancel (discoveryPath);
           #endif
        }

        void setForeground ([[maybe_unused]] bool inForeground) override
        {
           #if JUCE_IOS
            session.setActive (inForeground || transportActive.load (std::memory_order_relaxed) || session.syncsTransport());
           #endif
        }

        void setOutputLatency (double seconds) override
        {
            outputLatencyNs.store (static_cast<juce::uint64> (std::llround (std::max (0.0, seconds) * 1.0e9)),
                                   std::memory_order_relaxed);
        }

        bool requestPlaying (bool shouldPlay, bool shareWithPeers) override
        {
            if (!session.enabled())
                return false;
            playRequest.store ((shouldPlay ? 1 : -1) * (shareWithPeers ? 2 : 1), std::memory_order_relaxed);
            return true;
        }

        bool requestTempo (double bpm) override
        {
            if (!session.enabled())
                return false;
            tempoRequest.store (bpm, std::memory_order_relaxed);
            return true;
        }

        double sessionTempo() const override
        {
            return session.enabled() ? Session::tempo (session.appState()) : 0.0;
        }

        StandaloneSyncBlock process (juce::Optional<juce::uint64> hostTimeNs, double sampleRate,
                                     int numSamples, double localTempo, bool localPlaying) override
        {
            StandaloneSyncBlock result;
            const bool enabled = session.enabled();
            const auto nowNs = StandaloneMidiClock::nanosecondsToHostTicks (mach_absolute_time(), timebase.denom, timebase.numer);
            const auto blockNs = hostTimeNs.orFallback (0);
            auto startNs = blockNs != 0 ? blockNs : nextBlockNs;
            if (startNs == 0 || (blockNs == 0 && (startNs > nowNs + 100000000 || nowNs > startNs + 100000000)))
                startNs = nowNs;
            nextBlockNs = startNs + static_cast<juce::uint64> (std::llround (numSamples * 1.0e9 / sampleRate));
            if (!enabled && !wasEnabled && juce::exactlyEqual (localTempo, lastLocalTempo))
            {
                transportActive.store (localPlaying, std::memory_order_relaxed);
                return result;
            }
            const auto outputLatency = outputLatencyNs.load (std::memory_order_relaxed);
            const auto presentationNs = startNs + outputLatency;
           #if JUCE_IOS
            const auto time = StandaloneMidiClock::nanosecondsToHostTicks (presentationNs, timebase.numer, timebase.denom);
           #else
            const auto time = std::chrono::duration_cast<std::chrono::microseconds> (std::chrono::nanoseconds (presentationNs));
           #endif

            auto state = session.capture();
            if (!enabled)
            {
                // Seed the solo Link timeline before discovery can find a session.
                Session::setTempo (state, localTempo, time);
                session.commit (state);
                lastLocalTempo = localTempo;
                if (wasEnabled)
                {
                    playRequest.store (0, std::memory_order_relaxed);
                    tempoRequest.store (0.0, std::memory_order_relaxed);
                }
                wasEnabled = false;
                transportActive.store (localPlaying, std::memory_order_relaxed);
                return result;
            }

            const bool joining = !wasEnabled;
            wasEnabled = true;
            const bool syncTransport = session.syncsTransport();
            const bool sharedPlaying = Session::playing (state);
            // Joining the session or opting into Start/Stop must never replay
            // an old peer transport command.
            const bool remoteChange = transport.observe (joining, syncTransport, sharedPlaying, Session::transportTime (state));
            if (joining)
            {
                wantsPlayback = localPlaying;
                launched = false;
                if (wantsPlayback)
                    Session::requestLaunch (state, time);
            }

            const auto requestedTempo = tempoRequest.exchange (0.0, std::memory_order_relaxed);
            if (requestedTempo > 0.0)
                Session::setTempo (state, requestedTempo, time);

            const auto requestedPlay = playRequest.exchange (0, std::memory_order_relaxed);
            if (requestedPlay != 0)
            {
                const bool shouldPlay = requestedPlay > 0;
                const bool publish = std::abs (requestedPlay) == 2;
                if (publish)
                    Session::setPlaying (state, shouldPlay, time);
                if (shouldPlay != wantsPlayback)
                {
                    if (shouldPlay)
                    {
                        if (publish) Session::requestSharedLaunch (state);
                        else Session::requestLaunch (state, time);
                    }
                    wantsPlayback = shouldPlay;
                    launched = false;
                }
            }
            else if (remoteChange && sharedPlaying != wantsPlayback)
            {
                wantsPlayback = sharedPlaying;
                launched = false;
                if (wantsPlayback)
                    Session::requestSharedLaunch (state);
            }
            transport.remember (Session::playing (state), Session::transportTime (state));
            if (joining || requestedTempo > 0.0 || requestedPlay != 0 || (remoteChange && wantsPlayback))
                session.commit (state);

            result.presentationTimeNs = presentationNs;
           #if JUCE_IOS
            const auto endTime = StandaloneMidiClock::nanosecondsToHostTicks (
                nextBlockNs + outputLatency, timebase.numer, timebase.denom);
           #else
            const auto endTime = std::chrono::duration_cast<std::chrono::microseconds> (
                std::chrono::nanoseconds (nextBlockNs + outputLatency));
           #endif
            result.ppq = Session::beat (state, time);
            const auto beatSpan = Session::beat (state, endTime) - result.ppq;
            const auto nominalBpm = Session::tempo (state);
            result.bpm = numSamples >= 64 && beatSpan > 0.0 ? beatSpan * sampleRate * 60.0 / numSamples : nominalBpm;
            result.reset = joining;
            if (wantsPlayback && !launched)
            {
                // Negative PPQ is the count-in. Start at the nearest sample
                // when beat zero first falls inside this block.
                const auto samplesUntilLaunch = -result.ppq * sampleRate * 60.0 / result.bpm;
                if (samplesUntilLaunch < numSamples - 0.5)
                {
                    result.firstPlaybackSample = static_cast<int> (std::llround (std::max (0.0, samplesUntilLaunch)));
                    if (samplesUntilLaunch >= -0.5)
                        result.ppq = -result.firstPlaybackSample * result.bpm / (60.0 * sampleRate);
                    result.reset = true;
                    launched = true;
                }
            }
            result.waiting = wantsPlayback && !launched;
            result.playing = wantsPlayback && launched;
            transportActive.store (wantsPlayback, std::memory_order_relaxed);
            return result;
        }

       #if !JUCE_IOS
        Status status() const override
        {
            bool denied = false;
            if (@available (macOS 15.0, *))
                if (discoveryPath)
                    if (auto path = nw_connection_copy_current_path (discoveryPath))
                        denied = nw_path_get_status (path) == nw_path_status_unsatisfied
                              && nw_path_get_unsatisfied_reason (path) == nw_path_unsatisfied_reason_local_network_denied;
            return { session.enabled(), session.syncsTransport(), session.peers(), denied };
        }

        void enableLink (bool enabled) override
        {
            session.link.enable (enabled);
            // Link reports a peer count even when only loopback works. Ask
            // Network.framework about the discovery route without sending
            // packets or joining a second multicast group.
            if (@available (macOS 15.0, *))
            {
                if (discoveryPath) nw_connection_cancel (discoveryPath);
                discoveryPath = nullptr;
                if (enabled)
                {
                    auto endpoint = nw_endpoint_create_host ("224.76.78.75", "20808");
                    auto parameters = nw_parameters_create_secure_udp (NW_PARAMETERS_DISABLE_PROTOCOL,
                                                                NW_PARAMETERS_DEFAULT_CONFIGURATION);
                    discoveryPath = nw_connection_create (endpoint, parameters);
                    if (discoveryPath)
                    {
                        nw_connection_set_queue (discoveryPath, dispatch_get_main_queue());
                        nw_connection_start (discoveryPath);
                    }
                }
            }
            if (settings != nullptr)
                settings->setValue ("linkEnabled", enabled);
        }

        void enableStartStop (bool enabled) override
        {
            session.link.enableStartStopSync (enabled);
            if (settings != nullptr)
                settings->setValue ("linkStartStopSync", enabled);
        }

    private:
        nw_connection_t discoveryPath = nullptr;
        juce::PropertySet* settings;
       #else
        void openSettings (juce::Component& target) override
        {
            auto* peer = target.getPeer();
            auto* view = peer != nullptr ? (__bridge UIView*) peer->getNativeHandle() : nil;
            auto* presenter = view.window.rootViewController;
            if (presenter == nil || presenter.presentedViewController != nil)
                return;
            auto* pane = [ABLLinkSettingsViewController instance:session.link];
            auto* navigation = [[UINavigationController alloc] initWithRootViewController:pane];
            __weak auto weakNavigation = navigation;
            pane.navigationItem.title = @"Ableton Link";
            pane.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc]
                initWithBarButtonSystemItem:UIBarButtonSystemItemDone
                primaryAction:[UIAction actionWithHandler:^(UIAction*)
                {
                    [weakNavigation dismissViewControllerAnimated:YES completion:nil];
                }]];
            navigation.modalPresentationStyle = UIModalPresentationFormSheet;
            settingsView = navigation;
            [presenter presentViewController:navigation animated:YES completion:nil];
        }
    private:
        __weak UINavigationController* settingsView = nil;
       #endif
        Session session;
        mach_timebase_info_data_t timebase { 1, 1 };
        std::atomic<juce::uint64> outputLatencyNs { 0 };
        std::atomic<int> playRequest { 0 };
        std::atomic<double> tempoRequest { 0.0 };
        std::atomic<bool> transportActive { false };

        // Audio thread state.
        juce::uint64 nextBlockNs = 0;
        double lastLocalTempo = 0.0;
        bool wasEnabled = false;
        LinkTransport transport;
        bool wantsPlayback = false;
        bool launched = false;
    };
}

    std::unique_ptr<StandaloneLink> StandaloneLink::create (double initialTempo, juce::PropertySet* preferences)
    {
        return std::make_unique<LinkClock> (initialTempo, preferences);
    }
}
