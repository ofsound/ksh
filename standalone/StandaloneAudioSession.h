#pragma once
#include <functional>
#include <memory>

namespace ksh
{
enum class SessionEvent { interrupted, ended, lost, reset, disconnected, routeChanged };
std::shared_ptr<void> observeSession (std::function<void (SessionEvent)>);

// Called only on the message thread. Give JUCE time to handle a route change
// before rebuilding the device, and never spin if the hardware stays unavailable.
struct AudioSessionRecovery
{
    bool foreground = true, interrupted = false, lost = false;
    bool resetPending = false;
    int retries = 0;
    enum class Action { none, check, reopen };

    Action event (SessionEvent e)
    {
        if (e == SessionEvent::interrupted) interrupted = true;
        if (e == SessionEvent::lost) lost = true;
        if (e == SessionEvent::ended) interrupted = false;
        if (e == SessionEvent::reset)
        {
            lost = false;
            resetPending = true;
        }
        if (interrupted || lost || !foreground) return Action::none;
        return nextAction (true);
    }

    Action resume (bool deviceOpen)
    {
        foreground = true;
        // iOS can omit the end notification while the app is suspended.
        interrupted = false;
        if (lost) return Action::none;
        return nextAction (deviceOpen);
    }

    bool shouldRetry (bool callbacksAdvanced)
    {
        if (!foreground || interrupted || lost || callbacksAdvanced || retries == 0) return false;
        --retries;
        return true;
    }

private:
    Action nextAction (bool deviceOpen)
    {
        const bool rebuild = !deviceOpen || resetPending;
        resetPending = false;
        return rebuild ? Action::reopen : Action::check;
    }
};
}
