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

            void update (SoundEngine::Activity activity)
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
                const bool sideMix = panel->getHeight() < SoundPanel::stackedHeight;
                auto buttons = mix.removeFromBottom (sideMix ? 48 : 68).withTrimmedBottom (4);
                mute.setBounds (buttons.removeFromLeft ((buttons.getWidth() - 2) / 2));
                solo.setBounds (buttons.withTrimmedLeft (2));
                if (sideMix)
                {
                    pan.setBounds (mix.removeFromTop (juce::jlimit (84, 120, mix.getHeight() / 3)));
                    level.setBounds (mix);
                }
                else
                {
                    level.setBounds (mix.removeFromRight (mix.getWidth() / 2));
                    pan.setBounds (mix);
                }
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

        struct MasterFader final : juce::Slider
        {
            std::array<float, 2> peaks {};
            void update (std::array<float, 2> readings)
            {
                const auto before = peaks;
                for (size_t ch = 0; ch < peaks.size(); ++ch)
                    peaks[ch] = std::max (peaks[ch] - 0.016f, (juce::Decibels::gainToDecibels (readings[ch], -60.0f) + 60.0f) / 60.0f);
                if (before != peaks)
                    repaint();
            }
            void paint (juce::Graphics& g) override
            {
                auto rail = getLocalBounds().toFloat().reduced (10, 0);
                rail = rail.withSizeKeepingCentre (rail.getWidth(), 22);
                const auto x = rail.getX() + rail.getWidth() * static_cast<float> (getValue() / 100.0);
                for (float peak : peaks)
                {
                    auto bar = rail.removeFromTop (10);
                    rail.removeFromTop (2);
                    g.setColour (Palette::app);
                    g.fillRoundedRectangle (bar, 3);
                    g.setColour (peak >= 1 ? juce::Colours::orangered : Palette::accent);
                    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * std::min (1.0f, peak)), 3);
                }
                auto cap = getLocalBounds().toFloat().withSizeKeepingCentre (20, 38).withCentre ({ x, getHeight() * 0.5f });
                controlSurface (g, cap, isMouseButtonDown(), isMouseOver());
                g.setColour (Palette::accent);
                g.fillRect (cap.reduced (9, 4));
            }
        } master;
        EditorController& controller;
        PatternGrid& grid;
        std::array<Strip, Constants::maxChannels> strips;
        juce::Component bank;
        // A broad touch target with a slimmer visible grip below the rack.
        struct RackScrollLook final : juce::LookAndFeel_V4
        {
            void drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                                bool vertical, int start, int length, bool hover, bool down) override
            {
                const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat();
                const auto track = vertical ? bounds.withSizeKeepingCentre (12, bounds.getHeight())
                                            : bounds.withSizeKeepingCentre (bounds.getWidth(), 12);
                g.setColour (Palette::app);
                g.fillRoundedRectangle (track, 6);
                g.setColour (Palette::accent.withAlpha (down || hover ? 1.0f : 0.65f));
                g.fillRoundedRectangle (vertical ? track.withY (static_cast<float> (start)).withHeight (static_cast<float> (length))
                                                 : track.withX (static_cast<float> (start)).withWidth (static_cast<float> (length)), 6);
            }
        } rackScrollLook;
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
            setTitle ("Sound modules");
            addAndMakeVisible (done);
            done.setTitle ("Done");
            done.onClick = [this] { setVisible (false); };
            addAndMakeVisible (viewport);
            addAndMakeVisible (master);
            master.setTitle ("Master volume");
            master.setSliderStyle (juce::Slider::LinearHorizontal);
            master.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            master.setRange (0, 100, 1);
            master.setDoubleClickReturnValue (true, 80);
            master.setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
            master.onValueChange = [this]
            {
                controller.processor.setMasterLevel (juce::roundToInt (master.getValue()));
                repaint (0, 0, getWidth(), master.getBottom());
            };
            viewport.getHorizontalScrollBar().setLookAndFeel (&rackScrollLook);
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
                    button->getProperties().set ("rackSwitch", true);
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

        std::function<void (bool)> onVisibility;
        void visibilityChanged() override
        {
            if (onVisibility)
                onVisibility (isVisible());
        }

        void open()
        {
            master.peaks = {};
            controller.processor.takeMasterPeaks();
            master.setValue (controller.processor.getMasterLevel(), juce::dontSendNotification);
            sync();
            viewport.setViewPosition (0, 0);
            setVisible (true);
            toFront (true);
        }

        void updateActivity()
        {
            if (!isVisible())
                return;
            master.update (controller.processor.takeMasterPeaks());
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
            auto header = area.removeFromTop (grid.layout.touchTracks && !compact ? Layout::touchTarget : 44);
            done.setBounds (header.removeFromRight (94));
            master.setBounds (header.withTrimmedLeft (80).withTrimmedRight (64));
            viewport.setScrollBarThickness (grid.layout.touchTracks && !compact ? Layout::touchTarget : 14);
            viewport.setBounds (area.withTrimmedTop (compact ? 0 : 10));
            const int available = viewport.getWidth();
            const int scrollbar = viewport.getScrollBarThickness();
            const bool shortRack = viewport.getHeight() < SoundPanel::stackedHeight + 34 + scrollbar;
            // The standard 1368-unit rack fits eight strips with two 79-unit dial targets each.
            const int minimum = shortRack ? 256 : 168;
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
            const auto bounds = master.getBounds().toFloat();
            text (g, "Master", bounds.withX (bounds.getX() - 80).withWidth (80), 17, Palette::text, true);
            text (g, juce::String (juce::roundToInt (master.getValue())) + "%", bounds.withX (bounds.getRight()).withWidth (64), 16, Palette::text, true);
            if (count == 0)
                text (g, "Choose Sound on a track to add a module.", getLocalBounds().toFloat(), 18, Palette::muted, true);
        }
    };
}
