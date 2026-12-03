#pragma once

#include "KshStyle.h"

namespace ksh::ui
{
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
            if (occupied)
            {
                const auto centre = getHeight() < 45 ? juce::Point<float> { getWidth() - 8.0f, getHeight() * 0.5f }
                                                     : juce::Point<float> { getWidth() * 0.5f, getHeight() - 9.0f };
                const auto led = juce::Rectangle<float> (4.0f, 4.0f).withCentre (centre);
                const auto ink = getToggleState() ? Palette::text : Palette::accent;
                g.setGradientFill ({ ink.interpolatedWith (juce::Colours::white, 0.28f), centre,
                                     ink.withAlpha (0.82f), centre.withX (led.getRight()), true });
                g.fillEllipse (led);
            }
            if (showsCopyDestination())
                paintPatternCopyOutline (g, getLocalBounds().toFloat());
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            stopTimer();
            dragged = held = false;
            armed = isEnabled() && e.mods.isLeftButtonDown();
            juce::TextButton::mouseDown (e);
            if (holdEnabled && armed && !e.mods.isPopupMenu() && !e.mods.isShiftDown() && onHold)
                startTimer (holdMs);
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (e.getDistanceFromDragStart() >= 6 || !getLocalBounds().contains (e.getPosition()))
                stopTimer();
            if (!dragged && !held && armed && isEnabled() && e.mods.isLeftButtonDown() && e.getDistanceFromDragStart() >= 6 && onDrag)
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
        static constexpr int holdMs = 550;
        bool armed = false, dragged = false, held = false, occupied = false;
    };
}
