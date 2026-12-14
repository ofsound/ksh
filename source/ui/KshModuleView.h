#pragma once
#include "KshSoundControls.h"
#include "KshPatternGrid.h"

namespace ksh::ui
{
    class ModuleView final : public juce::Component
    {
        struct Strip final : juce::Component
        {
            struct PreviewButton final : TrackTriggerButton
            {
                void paintButton (juce::Graphics& g, bool over, bool down) override
                {
                    if (over || down || hasKeyboardFocus (false))
                    {
                        g.setColour (Palette::text.withAlpha (down ? 0.15f : 0.07f));
                        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (3), 6);
                    }
                }
            } preview;
            SoundDial level, pan;
            TrackPlaybackButton mute { "M" }, solo { "S" };
            juce::String title;
            static constexpr int identityWidth = 68;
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
                    repaint (panel->inlineSelector ? getLocalBounds().withWidth (identityWidth)
                                                   : getLocalBounds().withHeight (34));
            }

            void resized() override
            {
                auto body = getLocalBounds().withTrimmedTop (34).reduced (6, 0);
                if (!panel)
                    return;
                preview.setBounds (panel->inlineSelector ? getLocalBounds().withWidth (identityWidth)
                                                         : getLocalBounds().withHeight (34));
                if (panel->inlineSelector)
                {
                    auto row = getLocalBounds().reduced (0, 3).withTrimmedLeft (identityWidth).withTrimmedRight (8);
                    const int side = juce::jlimit (42, Layout::touchTarget, row.getWidth() / 16);
                    auto buttons = row.removeFromLeft (2 * side + 4).withSizeKeepingCentre (2 * side + 4, side);
                    solo.setBounds (buttons.removeFromRight (side));
                    mute.setBounds (buttons.removeFromLeft (side));
                    const int dialWidth = (row.getWidth() - juce::jlimit (112, 180, row.getWidth() / 9)) / 9;
                    level.setBounds (row.removeFromRight (dialWidth));
                    pan.setBounds (row.removeFromRight (dialWidth));
                    panel->setBounds (row);
                    return;
                }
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
                const bool isRow = panel && panel->inlineSelector;
                const auto bounds = getLocalBounds().toFloat().reduced (isRow ? 0 : 3, isRow ? 3 : 0);
                g.setGradientFill (surfaceGradient (bounds, Palette::backgrounds, false, [this] (juce::Colour colour)
                {
                    return colour.interpolatedWith (pan.accent, 0.08f);
                }));
                g.fillRoundedRectangle (bounds, 8);
                g.setColour (pan.accent.withAlpha (0.22f));
                g.drawRoundedRectangle (bounds.reduced (0.5f), 8, 1);
                auto header = bounds.withHeight (34);
                if (isRow)
                    header = bounds.withWidth (identityWidth).withSizeKeepingCentre (identityWidth, 46);
                header.reduce (7, 0);
                auto meters = isRow ? header.removeFromBottom (12) : header.removeFromRight ((header.getWidth() - 12) * 0.4f).reduced (0, 11);
                g.setColour (Palette::app.interpolatedWith (pan.accent, flash));
                g.fillEllipse (header.removeFromLeft (12).withSizeKeepingCentre (9, 9));
                for (const float reading : levels)
                {
                    auto bar = meters.removeFromTop (5);
                    meters.removeFromTop (2);
                    g.setColour (Palette::app);
                    g.fillRect (bar);
                    g.setColour (reading >= 1 ? juce::Colours::orangered : pan.accent);
                    g.fillRect (bar.withWidth (bar.getWidth() * std::min (1.0f, reading)));
                }
                text (g, isRow ? title.upToFirstOccurrenceOf (" ", false, false) : title, header, isRow ? 19 : 15, pan.accent, true);
            }
        };

        struct MasterFader final : juce::Slider
        {
            std::array<float, 2> peaks {};
            WheelSteps wheelSteps;
            void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
            {
                if (isEnabled() && !isMouseButtonDown())
                    setValue (getValue() + wheelSteps.readContinuous (e, wheel, 100), juce::sendNotificationSync);
            }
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
        bool horizontal = true;

        GestureButton select { "Select" };
        juce::TextButton deselect { "Deselect" };

        void layoutHeader()
        {
            const bool compact = getHeight() < 500;
            auto header = getLocalBounds().reduced (compact ? 4 : 16, compact ? 0 : 10)
                                          .removeFromTop (grid.layout.touchTracks && !compact ? Layout::touchTarget : 44);
            done.setBounds (header.removeFromRight (94));
            select.setBounds (header.removeFromLeft (94));
            if (deselect.isVisible())
            {
                header.removeFromLeft (4);
                deselect.setBounds (header.removeFromLeft (98));
            }
            master.setBounds (header.withTrimmedLeft (80).withTrimmedRight (64));
            repaint (0, 0, getWidth(), header.getBottom());
        }

        // Keep the selection in bank coordinates, independent of the viewport and rack orientation.
        struct SelectionLayer final : juce::Component
        {
            struct Target
            {
                SoundDial* dial;
                size_t track;
                double initial = 0;
                bool selected = false, before = false;
            };
            ModuleView& rack;
            std::vector<Target> targets;
            SoundDial* leader = nullptr;
            std::optional<juce::Point<int>> origin;
            juce::Rectangle<int> marquee;
            uint64_t epoch = 0;
            bool held = false, used = false, latched = false;
            bool startedOnDial = false;
            int pointer = -1;

            explicit SelectionLayer (ModuleView& owner) : rack (owner)
            {
                setViewportIgnoreDragFlag (true);
                setMouseCursor (juce::MouseCursor::CrosshairCursor);
                setWantsKeyboardFocus (false);
            }

            bool hitTest (int x, int y) override
            {
                if (held || latched)
                    return true;
                if (!rack.controller.keyboardModifiersEnabled || !juce::ModifierKeys::getCurrentModifiers().isShiftDown())
                    return false;
                // Preserve Shift-click for extending a solo group.
                for (auto& strip : rack.strips)
                    if (strip.isVisible() && (getLocalArea (&strip.solo, strip.solo.getLocalBounds()).contains (x, y)
                                          || getLocalArea (&strip.mute, strip.mute.getLocalBounds()).contains (x, y)))
                        return false;
                return true;
            }

            void updateButton()
            {
                rack.select.setToggleState (held || latched, juce::dontSendNotification);
                const bool showDeselect = any();
                if (rack.deselect.isVisible() != showDeselect)
                {
                    rack.deselect.setVisible (showDeselect);
                    rack.layoutHeader();
                }
                repaint();
            }

            bool any() const
            {
                return std::ranges::any_of (targets, &Target::selected);
            }

            void clear()
            {
                origin.reset();
                marquee = {};
                held = used = latched = false;
                leader = nullptr;
                for (auto& t : targets)
                    t.selected = false;
                updateButton();
            }

            void sync()
            {
                const auto currentEpoch = rack.controller.state.documentEpoch;
                if (epoch != currentEpoch)
                {
                    clear();
                    epoch = currentEpoch;
                }
                if (!rack.controller.editing())
                    leader = nullptr;
                const bool hadSelection = any();
                for (auto& t : targets)
                {
                    if (!rack.strips[t.track].isVisible())
                        t.selected = t.before = false;
                    if (!leader)
                        t.initial = t.dial->getValue();
                }
                if (hadSelection && !any())
                    updateButton();
            }

            juce::Rectangle<int> boundsOf (const Target& t) const
            {
                return getLocalArea (t.dial, t.dial->getLocalBounds());
            }

            void mouseDown (const juce::MouseEvent& e) override
            {
                if (origin || !e.mods.isLeftButtonDown() || e.mods.isPopupMenu())
                    return;
                rack.controller.finishWheelEdit();
                if (rack.controller.editing())
                    return;
                used = true;
                pointer = e.source.getIndex();
                origin = e.getPosition();
                Target* hit = nullptr;
                for (auto& t : targets)
                {
                    t.before = t.selected;
                    if (rack.strips[t.track].isVisible() && boundsOf (t).contains (*origin))
                        hit = &t;
                }
                startedOnDial = hit != nullptr;
                if (hit && e.getNumberOfClicks() == 2)
                {
                    for (auto& t : targets)
                        if (rack.strips[t.track].isVisible() && t.dial->control == hit->dial->control)
                            t.selected = true;
                }
                else if (hit)
                    hit->selected = !hit->selected;
                repaint();
            }

            void mouseDrag (const juce::MouseEvent& e) override
            {
                if (!origin || pointer != e.source.getIndex() || (marquee.isEmpty() && e.getDistanceFromDragStart() < 4))
                    return;
                auto point = e.getEventRelativeTo (&rack.viewport).getPosition();
                if (rack.viewport.autoScroll (point.x, point.y, 18, 16))
                    juce::Component::beginDragAutoRepeat (35);
                marquee = juce::Rectangle<int> (*origin, getLocalPoint (&rack.viewport, point)).expanded (1);
                for (auto& t : targets)
                    if (rack.strips[t.track].isVisible())
                        t.selected = t.before != marquee.intersects (boundsOf (t).reduced (2));
                repaint();
            }

            void mouseUp (const juce::MouseEvent& e) override
            {
                if (!origin || pointer != e.source.getIndex())
                    return;
                if (!startedOnDial && marquee.isEmpty())
                    return clear();
                origin.reset();
                marquee = {};
                updateButton();
            }

            void paint (juce::Graphics& g) override
            {
                for (const auto& t : targets)
                    if (t.selected)
                    {
                        const auto box = boundsOf (t).toFloat().reduced (2);
                        g.setColour (t.dial->accent.withAlpha (0.09f));
                        g.fillRoundedRectangle (box, 6);
                        g.setColour (t.dial->accent.withAlpha (0.85f));
                        g.drawRoundedRectangle (box, 6, 1.6f);
                    }
                if (!marquee.isEmpty())
                {
                    g.setColour (Palette::accent.withAlpha (0.12f));
                    g.fillRect (marquee);
                    g.setColour (Palette::accent);
                    g.drawRect (marquee);
                }
            }

            void change (size_t track, int control, int value)
            {
                auto& editor = rack.controller;
                if (editor.processor.getUiBridge().getDocumentEpoch() != epoch)
                {
                    editor.refresh();
                    return;
                }
                if (!rack.strips[track].isVisible() || origin)
                    return;
                const int parameter = control == TrackSound::driveType ? TrackSound::drive
                                    : control == TrackSound::reverbType ? TrackSound::reverb
                                    : control == TrackSound::division ? TrackSound::delay : control;
                const auto source = std::ranges::find_if (targets, [=] (const Target& t)
                {
                    return t.selected && t.track == track && t.dial->control == parameter;
                });
                if (source == targets.end())
                {
                    if (any())
                        clear();
                    editor.command ("channel_sound", { track + 1, control, value }, "Change sound");
                    return;
                }

                // Always measure from gesture start. Clamped or quantised followers can then
                // return to their original values when the driver returns to its starting point.
                const auto range = [] (const SoundDial& dial) { return dial.getMaximum() - dial.getMinimum(); };
                if (leader && leader != source->dial)
                    return;
                leader = source->dial;
                const double delta = (value - source->initial) / range (*leader);
                auto edits = nlohmann::json::array();
                for (const auto& t : targets)
                {
                    if (!t.selected)
                        continue;
                    if (parameter != control)
                    {
                        if (t.dial->control == parameter)
                            edits.push_back ({ t.track + 1, control, value });
                        continue;
                    }
                    const auto next = std::clamp (t.initial + delta * range (*t.dial), t.dial->getMinimum(), t.dial->getMaximum());
                    edits.push_back ({ t.track + 1, static_cast<int> (t.dial->control), juce::roundToInt (next) });
                }
                editor.command ("channel_sound_group", edits, "Adjust selected controls");
            }
        } selection { *this };

        void connectDial (SoundDial& dial, size_t track)
        {
            selection.targets.push_back ({ &dial, track });
            dial.wheelController = &controller;
            dial.setViewportIgnoreDragFlag (true);
            dial.onDragStart = [this] { controller.begin (selection.any() ? "Adjust selected controls" : "Adjust sound"); };
            dial.onDragEnd = [this] { controller.commit(); };
            dial.onValueChange = [this, &dial, track]
            {
                selection.change (track, dial.control, juce::roundToInt (dial.getValue()));
            };
        }

        void configureStrip (Strip& strip)
        {
            strip.panel->vertical = !horizontal;
            strip.panel->inlineSelector = horizontal;
            strip.level.setSliderStyle (horizontal ? juce::Slider::RotaryVerticalDrag : juce::Slider::LinearVertical);
            strip.resized();
            strip.panel->resized();
        }

        void addPanel (Strip& strip, size_t i)
        {
            strip.panel = std::make_unique<SoundPanel>();
            auto& panel = *strip.panel;

            for (auto& dial : panel.dials)
                connectDial (dial, i);
            panel.setTitle ("Module track " + juce::String (static_cast<int> (i + 1)));
            panel.change = [this, i] (int control, int value)
            {
                selection.change (i, control, value);
                if (control == TrackSound::module)
                    (void) controller.processor.auditionTrackFromUi (static_cast<int> (i));
            };
            strip.addAndMakeVisible (panel, 0);
            configureStrip (strip);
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
            addAndMakeVisible (select);
            addChildComponent (deselect);
            deselect.setTitle ("Deselect module controls");
            deselect.onClick = [this] { selection.clear(); };
            addMouseListener (this, true);
            select.setTitle ("Select module controls");
            select.setToggleable (true);
            select.setTooltip ("Hold or toggle Select to drag a rectangle or tap controls. Double-tap a control to select it on every track.");
            select.onClick = [this]
            {
                selection.latched = !selection.latched;
                selection.updateButton();
            };
            select.pressed = [this] (const juce::MouseEvent&)
            {
                selection.held = true;
                selection.used = false;
                selection.updateButton();
            };
            select.released = [this] (const juce::MouseEvent& e)
            {
                if (selection.held && !selection.used && e.getLengthOfMousePress() < 300 && select.getLocalBounds().contains (e.getPosition()))
                    selection.latched = !selection.latched;
                selection.held = false;
                selection.updateButton();
            };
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
                    connectDial (*d, i);
                    d->setTitle (d->getName() + " track " + juce::String (static_cast<int> (i + 1)));
                }
                strip.addAndMakeVisible (strip.preview);
                strip.preview.setTitle ("Play module track " + juce::String (static_cast<int> (i + 1)));
                strip.preview.setTooltip ("Triggers this track. Records when armed.");
                strip.preview.setMouseCursor (juce::MouseCursor::PointingHandCursor);
                strip.preview.onClick = [this, i]
                {
                    if (grid.trackTriggered)
                        grid.trackTriggered (static_cast<int> (i));
                };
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
            bank.addAndMakeVisible (selection);
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            // Wait for release so a swipe through empty space can scroll the rack.
            auto* target = e.originalComponent;
            if ((!selection.any() && !selection.latched) || selection.held || selection.origin
                || e.mouseWasDraggedSinceMouseDown() || e.mods.isPopupMenu()
                || (controller.keyboardModifiersEnabled && e.mods.isShiftDown())
                || target == &select || target == &selection || target == &deselect
                || target == &viewport.getHorizontalScrollBar() || target == &viewport.getVerticalScrollBar())
                return;
            for (const auto& t : selection.targets)
                if (t.selected && (target == t.dial || t.dial->isParentOf (target)))
                    return;
            selection.clear();
        }

        std::function<void (bool)> onVisibility;
        void visibilityChanged() override
        {
            if (!isVisible())
                selection.clear();
            if (onVisibility)
                onVisibility (isVisible());
        }

        void setHorizontal (bool enabled)
        {
            if (horizontal == enabled)
                return;
            horizontal = enabled;
            for (auto& strip : strips)
                if (strip.panel)
                    configureStrip (strip);
            resized();
            viewport.setViewPosition (0, 0);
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
            selection.sync();
            resized();
            repaint();
        }

        void resized() override
        {
            const bool compact = getHeight() < 500;
            auto area = getLocalBounds().reduced (compact ? 4 : 16, compact ? 0 : 10);
            layoutHeader();
            area.removeFromTop (master.getHeight());
            viewport.setScrollBarThickness (grid.layout.touchTracks && !compact ? Layout::touchTarget : 14);
            viewport.setBounds (area.withTrimmedTop (compact ? 0 : 10));
            const int available = viewport.getWidth();
            const int scrollbar = viewport.getScrollBarThickness();
            if (horizontal)
            {
                const int rows = std::clamp (count, 1, 8);
                const int height = juce::jlimit (90, 140, viewport.getHeight() / rows);
                constexpr int minimumWidth = Strip::identityWidth + 8 + 2 * 42 + 4 + 112 + 9 * 42;
                const int width = std::max (minimumWidth, available - (count * height > viewport.getHeight() ? scrollbar : 0));
                viewport.setScrollBarsShown (true, width == minimumWidth);
                int row = 0;
                for (size_t i = 0; i < strips.size(); ++i)
                {
                    auto& strip = strips[grid.layout.reverseTracks ? strips.size() - 1 - i : i];
                    if (strip.isVisible())
                        strip.setBounds (0, row++ * height, width, height);
                }
                bank.setSize (width, count * height);
                selection.setBounds (bank.getLocalBounds());
                return;
            }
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
            selection.setBounds (bank.getLocalBounds());
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key != juce::KeyPress::escapeKey)
                return false;
            if (selection.any() || selection.latched || selection.held)
                selection.clear();
            else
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
