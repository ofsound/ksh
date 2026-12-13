#pragma once
#include "KshSoundControls.h"
#include "KshPatternGrid.h"

namespace ksh::ui
{
    class ModuleView final : public juce::Component
    {
        struct Strip final : juce::Component
        {
            SoundDial level, pan;
            TrackPlaybackButton mute { "M" }, solo { "S" };
            juce::String title;
            std::unique_ptr<SoundPanel> panel;
            std::array<float, 2> levels {};
            float flash = 0;

            void update (TestKit::Activity activity)
            {
                const auto previous = levels;
                const float lastFlash = flash;
                flash = activity.noteOn ? 1.0f : std::max (0.0f, flash - 0.1f);
                for (size_t ch = 0; ch < levels.size(); ++ch)
                {
                    const float db = juce::Decibels::gainToDecibels (activity.peaks[ch], -60.0f);
                    levels[ch] = std::max (levels[ch] - 0.016f, (db + 60.0f) / 60.0f);
                }
                if (levels != previous || !juce::approximatelyEqual (flash, lastFlash))
                    repaint (0, 0, getWidth(), 34);
            }

            void resized() override
            {
                auto body = getLocalBounds().withTrimmedTop (34).reduced (6, 0);
                if (!panel)
                    return;
                panel->setBounds (body);
                auto mix = panel->mixBounds().translated (body.getX(), body.getY());
                // Short displays put the mixer beside the sound controls.
                constexpr int buttonSize = 44;
                const bool stacked = mix.getWidth() < 2 * buttonSize;
                auto buttons = mix.removeFromBottom ((stacked ? 2 : 1) * buttonSize + 4).withTrimmedBottom (4);
                if (stacked)
                    mute.setBounds (buttons.removeFromTop (buttonSize));
                else
                {
                    buttons = buttons.withSizeKeepingCentre (2 * buttonSize + 4, buttonSize);
                    mute.setBounds (buttons.removeFromLeft (buttonSize));
                    buttons.removeFromLeft (4);
                }
                solo.setBounds (buttons);
                pan.setBounds (mix.removeFromTop (juce::jlimit (84, 120, mix.getHeight() / 3)));
                level.setBounds (mix);
            }

            void paint (juce::Graphics& g) override
            {
                const auto bounds = getLocalBounds().toFloat().reduced (3, 0);
                g.setColour (Palette::surface);
                g.fillRoundedRectangle (bounds, 8);
                auto header = bounds.withHeight (34);
                header.reduce (7, 0);
                g.setColour (Palette::app.interpolatedWith (pan.accent, flash));
                g.fillEllipse (header.removeFromLeft (12).withSizeKeepingCentre (9, 9));
                auto meters = header.removeFromRight (header.getWidth() * 0.4f).reduced (0, 11);
                for (const float reading : levels)
                {
                    auto bar = meters.removeFromTop (5);
                    meters.removeFromTop (2);
                    g.setColour (Palette::app);
                    g.fillRect (bar);
                    g.setColour (reading >= 1 ? juce::Colours::orangered : pan.accent);
                    g.fillRect (bar.withWidth (bar.getWidth() * std::min (1.0f, reading)));
                }
                text (g, title, header, 15, pan.accent, true);
            }
        };

        EditorController& controller;
        PatternGrid& grid;
        std::array<Strip, Constants::maxChannels> strips;
        juce::Component bank;
        juce::Viewport viewport;
        juce::TextButton done { "Done" };
        int count = 0;

        void addPanel (Strip& strip, size_t i)
        {
            strip.panel = std::make_unique<SoundPanel>();
            auto& panel = *strip.panel;
            panel.vertical = true;
            for (auto& dial : panel.dials)
            {
                dial.wheelController = &controller;
                dial.verticalStrip = true;
                dial.setViewportIgnoreDragFlag (true);
            }
            panel.setTitle ("Module track " + juce::String (static_cast<int> (i + 1)));
            panel.gesture = [this] (bool start)
            {
                if (start)
                    controller.begin ("Adjust sound");
                else
                    controller.commit();
            };
            panel.change = [this, i] (int control, int value)
            {
                controller.refresh();
                const auto& state = controller.state.playback;
                if (static_cast<int> (i) >= state.channelCount || !state.channels[i].sound.enabled)
                    return;
                controller.command ("channel_sound", { i + 1, control, value }, "Change sound");
                if (control == TrackSound::sample || control == TrackSound::module)
                    (void) controller.processor.auditionTrackFromUi (static_cast<int> (i));
            };
            strip.addAndMakeVisible (panel, 0);
            strip.resized();
        }

    public:
        ModuleView (EditorController& editor, PatternGrid& patternGrid) : controller (editor), grid (patternGrid)
        {
            setAlwaysOnTop (true);
            setWantsKeyboardFocus (true);
            setTitle ("Module view");
            addAndMakeVisible (done);
            done.setTitle ("Done");
            done.onClick = [this] { setVisible (false); };
            addAndMakeVisible (viewport);
            viewport.setViewedComponent (&bank, false);
            viewport.setScrollBarsShown (false, true);
            for (size_t i = 0; i < strips.size(); ++i)
            {
                auto& strip = strips[i];
                bank.addChildComponent (strip);
                strip.level.configure (TrackSound::volume, "Volume");
                strip.pan.configure (TrackSound::pan, "Pan");
                for (auto* d : { &strip.level, &strip.pan })
                {
                    strip.addAndMakeVisible (d);
                    d->wheelController = &controller;
                    d->setViewportIgnoreDragFlag (true);
                    d->setTitle (d->getName() + " track " + juce::String (static_cast<int> (i + 1)));
                    d->onDragStart = [this] { controller.begin ("Adjust mix"); };
                    d->onDragEnd = [this] { controller.commit(); };
                    d->onValueChange = [this, d, i]
                    {
                        controller.command ("channel_sound", { i + 1, static_cast<int> (d->control), juce::roundToInt (d->getValue()) }, "Adjust mix");
                    };
                }
                for (auto* button : { &strip.mute, &strip.solo })
                {
                    const bool solo = button == &strip.solo;
                    const int channel = static_cast<int> (i);
                    strip.addAndMakeVisible (button);
                    button->setTitle (juce::String (solo ? "Solo" : "Mute") + " module track " + juce::String (channel + 1));
                    button->setToggleable (true);
                    button->setMouseCursor (juce::MouseCursor::PointingHandCursor);
                    button->onClick = [this, solo, channel]
                    {
                        const bool extend = grid.layout.touchTracks || juce::ModifierKeys::getCurrentModifiers().isShiftDown();
                        grid.toggleModuleMix (channel, solo, extend);
                    };
                }
            }
        }

        void open()
        {
            sync();
            viewport.setViewPosition (0, 0);
            setVisible (true);
            toFront (true);
        }

        void updateActivity()
        {
            if (isVisible())
                for (size_t i = 0; i < strips.size(); ++i)
                    if (strips[i].isVisible())
                        strips[i].update (controller.processor.takeSoundActivity (i));
        }

        void sync()
        {
            const auto& state = controller.state.playback;
            const auto mix = grid.moduleMix();
            count = 0;
            for (size_t i = 0; i < strips.size(); ++i)
            {
                auto& strip = strips[i];
                const auto& sound = state.channels[i].sound;
                const bool wasVisible = strip.isVisible();
                strip.setVisible (static_cast<int> (i) < state.channelCount && sound.enabled);
                if (!strip.isVisible())
                    continue;
                ++count;
                strip.mute.setEnabled (controller.source() >= 0);
                strip.solo.setEnabled (controller.source() >= 0);
                strip.mute.setToggleState (mix.muted[i], juce::dontSendNotification);
                strip.solo.setToggleState (mix.solo[i], juce::dontSendNotification);
                strip.mute.setTooltip ("Toggle mute. Solo temporarily overrides mutes.");
                strip.solo.setTooltip (grid.layout.touchTracks ? "Tap to add or remove this track from solo."
                                                              : "Solo this track. Shift-click to add or remove tracks.");
                strip.title = juce::String (static_cast<int> (i + 1)) + "  " + sound.name();
                strip.pan.accent = strip.level.accent = Palette::channel (static_cast<int> (i), controller.drumColors);
                if (!strip.panel)
                    addPanel (strip, i);
                if (!wasVisible || !isVisible())
                {
                    controller.processor.takeSoundActivity (i);
                    strip.levels = {};
                    strip.flash = 0;
                }
                strip.panel->sync (sound, strip.pan.accent);
                strip.level.setValue (sound.level, juce::dontSendNotification);
                strip.pan.setValue (sound.balance, juce::dontSendNotification);
            }
            resized();
            repaint();
        }

        void resized() override
        {
            const bool compact = getHeight() < 500;
            auto area = getLocalBounds().reduced (compact ? 4 : 16, compact ? 0 : 10);
            done.setBounds (area.removeFromTop (44).removeFromRight (94));
            viewport.setBounds (area.withTrimmedTop (compact ? 0 : 10));
            const int available = viewport.getWidth();
            const int scrollbar = viewport.getScrollBarThickness();
            const int minimum = viewport.getHeight() < SoundPanel::stackedHeight + 34 + scrollbar ? 192 : 124;
            const int columns = std::max (1, std::min ({ 8, count, available / minimum }));
            const int visibleHeight = viewport.getHeight() - (count > columns ? scrollbar : 0);
            const int height = std::max (332, visibleHeight);
            viewport.setScrollBarsShown (height > visibleHeight, true);
            const int width = available - (height > visibleHeight ? scrollbar : 0);
            int column = 0;
            for (auto& strip : strips)
                if (strip.isVisible())
                {
                    const int x = column * width / columns;
                    ++column;
                    strip.setBounds (x, 0, column * width / columns - x, height);
                }
            bank.setSize (count * width / columns, height);
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key != juce::KeyPress::escapeKey)
                return false;
            setVisible (false);
            return true;
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Palette::shell);
            text (g, getTitle(), { 20, static_cast<float> (done.getY()), 200, 44 }, 24, Palette::text, true, juce::Justification::centredLeft);
            if (count == 0)
                text (g, "Choose Sound on a track to add a module.", getLocalBounds().toFloat(), 18, Palette::muted, true);
        }
    };
}
