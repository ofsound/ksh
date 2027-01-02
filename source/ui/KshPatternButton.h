#pragma once

#include "KshStyle.h"
#include "../engine/KshNativePlayback.h"

namespace ksh::ui
{
    inline bool patternOccupied (const PlaybackSnapshot& state, size_t index)
    {
        for (const auto& lines : state.sourceSettings[index].lines)
            if (!lines.empty()) return true;
        const auto channels = std::span (state.sources[index]).first (static_cast<size_t> (state.channelCount));
        const auto steps = static_cast<size_t> (state.sourceSettings[index].stepCount);
        return std::ranges::any_of (channels, [steps] (const auto& track)
        {
            return std::ranges::any_of (std::span (track).first (steps), &Cell::enabled);
        });
    }

    inline void paintPatternDot (juce::Graphics& g, juce::Rectangle<float> face, bool selected, bool largeTile = false)
    {
        const float baseline = face.getBottom() - (face.getHeight() < 45 ? 6.5f : 8.5f);
        const float numberY = face.withTrimmedBottom (5).getCentreY();
        const juce::Point<float> centre { face.getCentreX(), largeTile ? std::lerp (numberY, baseline, 0.75f) : baseline };
        const float diameter = largeTile ? 6.0f : 4.0f;
        const auto led = juce::Rectangle<float> (diameter, diameter).withCentre (centre);
        const auto ink = selected ? Palette::text : Palette::accent;
        g.setGradientFill ({ ink.interpolatedWith (juce::Colours::white, 0.28f), centre,
                             ink.withAlpha (0.82f), centre.withX (led.getRight()), true });
        g.fillEllipse (led);
    }

    /** Click selects; a deliberate drag exports without selecting or copying the pattern. */
    class PatternButton : public juce::TextButton, private juce::Timer
    {
    public:
        std::function<void()> onDrag, onHold;
        bool holdEnabled = false;
        bool copyDestination = false;
        bool confirmingCopy = false;
        void setOccupied (bool value)
        {
            if (std::exchange (occupied, value) != value)
                repaint();
        }
        bool showsCopyDestination() const { return copyDestination && isEnabled() && (isOver() || confirmingCopy); }
        void paintButton (juce::Graphics& g, bool hover, bool down) override
        {
            juce::TextButton::paintButton (g, hover, down);
            const auto face = patternButtonFace (*this);
            if (occupied) paintPatternDot (g, face, getToggleState());
            if (showsCopyDestination())
                paintPatternCopyOutline (g, face);
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            stopTimer();
            dragged = held = false;
            armed = isEnabled() && e.mods.isLeftButtonDown();
            juce::TextButton::mouseDown (e);
            if (holdEnabled && armed && !e.mods.isPopupMenu() && onHold)
                startTimer (holdMs);
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (e.getDistanceFromDragStart() >= (holdEnabled ? 14 : 6) || !getLocalBounds().contains (e.getPosition()))
                stopTimer();
            if (!dragged && !held && armed && isEnabled() && e.mods.isLeftButtonDown() && e.getDistanceFromDragStart() >= (holdEnabled ? 14 : 6) && onDrag)
            {
                dragged = true;
                setState (juce::Button::buttonNormal);
                const auto callback = onDrag;
                callback();
                return;
            }
            if (!dragged && !held)
                juce::TextButton::mouseDrag (e);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (isTimerRunning() && e.getLengthOfMousePress() >= holdMs && getLocalBounds().contains (e.getPosition()))
                timerCallback();
            stopTimer();
            armed = false;
            if (dragged || held)
            {
                setState (juce::Button::buttonNormal);
                return;
            }
            juce::TextButton::mouseUp (e);
        }
        void visibilityChanged() override
        {
            if (!isVisible())
                stopTimer();
            juce::TextButton::visibilityChanged();
        }

    private:
        void timerCallback() override
        {
            stopTimer();
            if (!holdEnabled || !armed || !isEnabled() || !isVisible() || !onHold)
                return;
            held = true;
            setState (juce::Button::buttonNormal);
            onHold();
        }
        static constexpr int holdMs = 400;
        bool armed = false, dragged = false, held = false, occupied = false;
    };
}
