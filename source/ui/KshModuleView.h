#pragma once
#include "KshSoundControls.h"
#include "KshPatternGrid.h"

namespace ksh::ui
{
    class ModuleView final : public juce::Component
    {
        struct Strip final : juce::Component
        {
            static juce::Rectangle<float> rowFace (juce::Rectangle<int> bounds)
            {
                return bounds.toFloat().withTrimmedTop (3).withTrimmedBottom (6);
            }

            struct PreviewButton final : TrackTriggerButton
            {
                void paintButton (juce::Graphics& g, bool over, bool down) override
                {
                    if (over || down || hasKeyboardFocus (false))
                    {
                        g.setColour (Palette::text.withAlpha (down ? 0.15f : 0.07f));
                        g.fillRoundedRectangle (rowFace (getLocalBounds()).reduced (3, 0), 6);
                    }
                }
            } preview;
            SoundDial level, pan;
            TrackPlaybackButton mute { "M" }, solo { "S" };
            juce::Path number;
            static constexpr int identitySize (bool phone) { return phone ? 42 : 66; }
            static constexpr int endPadding (bool phone) { return phone ? 2 : 8; }
            bool phoneRow = false;
            std::unique_ptr<SoundPanel> panel;
            SoundHitPulse pulse;

            void update (SoundEngine::Activity activity)
            {
                if (pulse.update (activity.noteOn, juce::Time::getMillisecondCounterHiRes()))
                    repaint (preview.getBounds());
            }

            void resized() override
            {
                if (!panel)
                    return;
                preview.setBounds (getLocalBounds().withWidth (identitySize (phoneRow)));
                auto row = getLocalBounds().reduced (0, 3).withTrimmedLeft (identitySize (phoneRow)).withTrimmedRight (endPadding (phoneRow));
                const int side = juce::jlimit (42, Layout::touchTarget, row.getWidth() / 17);
                auto buttons = row.removeFromLeft (2 * side + 4).withSizeKeepingCentre (2 * side + 4, side);
                solo.setBounds (buttons.removeFromRight (side));
                mute.setBounds (buttons.removeFromLeft (side));
                const auto layout = SoundPanel::stripLayout (row.getWidth(), side);
                level.setBounds (row.removeFromRight (layout.dial));
                pan.setBounds (row.removeFromRight (layout.dial));
                row.removeFromRight (layout.gap);
                panel->setRackBounds (row, layout);
            }

            void paint (juce::Graphics& g) override
            {
                const auto bounds = rowFace (getLocalBounds());
                const auto base = Palette::shell.withMultipliedSaturation (0.4f);
                const auto end = bounds.getRelativePoint (0.86f, 0.0f);
                g.setGradientFill (juce::ColourGradient (base.interpolatedWith (pan.accent, 0.06f), bounds.getTopLeft(), base, end, false));
                g.fillRoundedRectangle (bounds, 8);
                g.setGradientFill (juce::ColourGradient (pan.accent.withAlpha (0.18f), bounds.getTopLeft(),
                                                        Palette::border.withSaturation (0).withAlpha (0.3f), end, false));
                g.drawRoundedRectangle (bounds.reduced (0.5f), 8, 1);
                const auto header = bounds.withWidth (identitySize (phoneRow));
                const bool phoneNumber = phoneRow && panel != nullptr && !panel->melodic;
                const float dot = phoneRow ? 7.0f : 10.0f, gap = phoneNumber ? 7.0f : phoneRow ? 4.0f : 20.0f;
                const auto scale = juce::AffineTransform::scale (phoneNumber ? 0.73f : 1.0f);
                const auto ink = number.getBoundsTransformed (scale);
                const float left = header.getCentreX() - (ink.getWidth() + gap + dot) * 0.5f;
                g.setColour (pan.accent);
                g.fillPath (number, scale.translated (left - ink.getX(), header.getCentreY() - ink.getCentreY()));
                g.setColour (Palette::app.interpolatedWith (pan.accent, pulse.intensity));
                g.fillEllipse (left + ink.getWidth() + gap, header.getCentreY() - dot * 0.5f, dot, dot);
            }
        };

        struct MasterFader final : ValueSlider
        {
            bool inHeader = false;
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
                const auto bounds = getLocalBounds().toFloat();
                const float level = static_cast<float> (getValue() / 100.0);
                if (inHeader)
                {
                    g.setColour (Palette::border.withAlpha (0.65f));
                    g.drawRoundedRectangle (bounds.reduced (0.5f), 5, 1);
                }
                if (isVertical())
                {
                    auto rail = bounds.withSizeKeepingCentre (26, bounds.getHeight() - 28);
                    const float y = rail.getBottom() - level * rail.getHeight();
                    for (float peak : peaks)
                    {
                        auto bar = rail.removeFromLeft (12);
                        rail.removeFromLeft (2);
                        g.setColour (inHeader ? Palette::raised : Palette::app);
                        g.fillRoundedRectangle (bar, 3);
                        g.setColour (peak >= 1 ? juce::Colours::orangered : Palette::accent);
                        g.fillRoundedRectangle (bar.withTop (bar.getBottom() - bar.getHeight() * std::min (1.0f, peak)), 3);
                    }
                    const auto cap = bounds.reduced (5, 0).withHeight (28).withCentre ({ bounds.getCentreX(), y });
                    controlSurface (g, cap, isMouseButtonDown(), isMouseOver());
                    text (g, juce::String (juce::roundToInt (getValue())) + "%", cap, 15, Palette::accent, true);
                    return;
                }
                auto rail = bounds.reduced (inHeader ? 6 : 10, 0);
                rail = rail.withSizeKeepingCentre (rail.getWidth(), 22);
                const auto x = 10.0f + (bounds.getWidth() - 20.0f) * level;
                for (float peak : peaks)
                {
                    auto bar = rail.removeFromTop (10);
                    rail.removeFromTop (2);
                    g.setColour (inHeader ? Palette::raised : Palette::app);
                    g.fillRoundedRectangle (bar, 3);
                    g.setColour (peak >= 1 ? juce::Colours::orangered : Palette::accent);
                    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * std::min (1.0f, peak)), 3);
                }
                auto cap = bounds.withSizeKeepingCentre (20, std::min (38.0f, bounds.getHeight())).withCentre ({ x, getHeight() * 0.5f });
                controlSurface (g, cap, isMouseButtonDown(), isMouseOver());
                g.setColour (Palette::accent);
                g.fillRect (cap.reduced (9, 4));
            }
        } master;
        EditorController& controller;
        PatternGrid& grid;
        static constexpr size_t synthRow = Constants::maxChannels;
        std::array<Strip, synthRow + 1> strips;
        juce::Component bank;
        // A broad touch target with a slimmer visible grip below the rack.
        struct RackScrollLook final : juce::LookAndFeel_V4
        {
            void drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                                bool vertical, int start, int length, bool hover, bool down) override
            {
                const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat();
                const auto track = vertical ? bounds.withSizeKeepingCentre (12.0f, bounds.getHeight())
                                            : bounds.withSizeKeepingCentre (bounds.getWidth(), 12);
                g.setColour (Palette::app);
                g.fillRoundedRectangle (track, 6);
                g.setColour (Palette::accent.withAlpha (down || hover ? 1.0f : 0.65f));
                g.fillRoundedRectangle (vertical ? track.withY (static_cast<float> (start)).withHeight (static_cast<float> (length))
                                                 : track.withX (static_cast<float> (start)).withWidth (static_cast<float> (length)), 6);
            }
        } rackScrollLook;
        juce::LookAndFeel& gridScrollLook;
        juce::Viewport viewport;
        int count = 0;

        SoundAction recordLocks { true };
        juce::Component::SafePointer<juce::TextButton> captureButton;
        int shownStep = -1;
        std::array<SoundLocks, synthRow + 1> heldLocks {};
        int heldSource = -1;

        struct LockPosition
        {
            int source;
            int globalStep;
            PlaybackPageLoop loop;
        };

        LockPosition lockPosition() const
        {
            const auto& state = controller.state.playback;
            const auto& processor = controller.processor;
            const int global = processor.getGlobalStepForUi();
            if (state.song.enabled)
            {
                const auto pos = state.timeline.at (state.song, global);
                return { pos.source, pos.step, {} };
            }
            return { controller.source(), global, processor.getPlaybackPageLoop() };
        }

        void writeLocks()
        {
            if (!captureButton || !captureButton->getToggleState() || !captureButton->isVisible() || grid.isMuteMode() || heldSource < 0 || controller.source() != heldSource
                || !controller.editing() || controller.state.documentEpoch != controller.processor.getUiBridge().getDocumentEpoch())
                return;
            if (controller.processor.getCurrentStepForUi() <= 0) return;
            const auto position = lockPosition();
            if (position.source < 0) return;
            for (size_t i = 0; i < heldLocks.size(); ++i)
            {
                if (heldLocks[i] == SoundLocks {} || (i != synthRow && !controller.state.playback.channels[i].sound.enabled)) continue;
                if (i == synthRow)
                {
                    const auto& state = controller.state.playback;
                    const int step = melodicLockStep (state, position.globalStep, position.source, position.loop);
                    const auto& locks = state.sourceSettings[static_cast<size_t> (position.source)].melodicLocks[static_cast<size_t> (step)];
                    auto edits = nlohmann::json::array();
                    for (size_t j = 0; j < locks.size(); ++j)
                        if (heldLocks[i][j] && heldLocks[i][j] != locks[j])
                            edits.push_back ({ position.source, step, j, heldLocks[i][j] });
                    if (!edits.empty()) controller.command ("melodic_locks", edits);
                    continue;
                }
                const int ch = static_cast<int> (i);
                const Location pos { ch, soundLockStep (controller.state.playback, ch, position.globalStep, position.source, position.loop) };
                if (!pos.valid()) continue;
                auto cell = controller.state.playback.sources[static_cast<size_t> (position.source)][i][static_cast<size_t> (pos.step)];
                for (size_t j = 0; j < cell.soundLocks.size(); ++j)
                    if (heldLocks[i][j]) cell.soundLocks[j] = heldLocks[i][j];
                controller.editSourceCell (position.source, pos, cell);
            }
            controller.flush();
        }

        bool capture (const nlohmann::json& edits, juce::TextButton& arm)
        {
            if (!arm.getToggleState() || !arm.isEnabled() || grid.isMuteMode() || controller.processor.getCurrentStepForUi() <= 0 || controller.source() < 0)
                return false;
            const bool single = !controller.editing();
            if (single) controller.begin ("Record Mod");
            if (single || captureButton != &arm || heldSource != controller.source())
                heldLocks = {};
            captureButton = &arm;
            heldSource = controller.source();
            for (const auto& edit : edits)
            {
                const int control = edit[1].get<int>();
                const auto track = edit[0].get<size_t>() - 1;
                const auto lanes = MelodicRack::lanesFor (track == synthRow);
                for (size_t i = 0; i < lanes.size(); ++i)
                {
                    const auto& lane = lanes[i];
                    if (control == lane.control)
                        heldLocks[track][i] = lane.encode (juce::roundToInt (edit[2].get<double>()));
                }
            }
            writeLocks();
            if (previewCapture && !edits.empty())
            {
                const auto& first = edits.front();
                const auto track = first[0].get<size_t>() - 1;
                previewCapture (arm, track, heldLocks[track]);
            }
            if (single) finishCapture();
            else if (&arm == &recordLocks)
                for (size_t i = 0; i < strips.size(); ++i)
                    if (heldLocks[i] != SoundLocks {} && strips[i].isVisible()) syncDials (i);
            return true;
        }

        void applyEdits (const nlohmann::json& edits, bool lockable)
        {
            if (lockable && std::ranges::none_of (edits, [] (const auto& edit) { return edit[1] == static_cast<int> (TrackSound::fineTune); })
                && capture (edits, recordLocks)) return;
            auto drums = nlohmann::json::array();
            auto synth = controller.state.playback.melodic;
            using P = MelodicPatch;
            for (const auto& edit : edits)
            {
                if (edit[0] != synthRow + 1)
                {
                    drums.push_back (edit);
                    continue;
                }
                const int id = edit[1].get<int>(), value = edit[2].get<int>();
                auto& values = synth.patch.values;
                for (size_t j = 0; j < MelodicRack::lanes.size(); ++j)
                    if (MelodicRack::lanes[j].control == id) synth.patch.set (MelodicRack::controls[j], edit[2].get<double>());
                if (id == TrackSound::filterTime) synth.patch.filterTimeIndex = value;
                if (id == TrackSound::delayFeedback) values[P::delayFeedback] = value;
                if (id == TrackSound::division) values[P::division] = value;
                if (id == TrackSound::driveType) values[P::driveType] = value;
                if (id == TrackSound::reverbType) values[P::reverbType] = value;
                if (id == TrackSound::filterType) values[P::filterType] = value;
            }
            if (drums.empty())
                controller.command ("melodic", synth.json(), "Adjust Melodic");
            else if (drums.size() != edits.size())
                controller.command ("mixer_group", { drums, synth.json() }, "Adjust selected controls");
            else if (drums.size() == 1)
                controller.command ("channel_sound", drums.front(), "Change sound");
            else
                controller.command ("channel_sound_group", drums, "Adjust selected controls");
        }

        void finishCapture()
        {
            heldLocks = {};
            heldSource = -1;
            controller.commit();
        }

        GestureButton select { "Select" };
        juce::TextButton deselect { "Deselect" }, undo, redo;

        struct MixSweep
        {
            juce::MouseInputSource pointer;
            int source, anchor;
            uint64_t epoch;
            bool solo, extend, live, invert;
            PerformanceTrackMix before;
            PerformanceTrackMix::Mask range;
        };
        std::optional<MixSweep> sweep;

        PerformanceTrackMix::Mask melodicTracks() const
        {
            PerformanceTrackMix::Mask notes;
            const auto& state = controller.state.playback;
            for (size_t i = 0; i < static_cast<size_t> (state.channelCount); ++i)
                if (!state.channels[i].controller && !state.channels[i].sound.enabled)
                    notes.set (i);
            return notes;
        }

        bool melodicSoloed (const PerformanceTrackMix& mix) const
        {
            const auto notes = melodicTracks();
            return notes.any() && (mix.solo & notes) == notes;
        }

        void sweepTo (juce::Point<int> point)
        {
            if (!sweep)
                return;
            const auto& start = strips[static_cast<size_t> (sweep->anchor)];
            const auto span = start.getBounds().getUnion ({ point.x, point.y, 1, 1 });
            PerformanceTrackMix::Mask range;
            for (size_t i = 0; i < synthRow; ++i)
                if (strips[i].isVisible() && span.intersects (strips[i].getBounds()))
                    range.set (i);
            if (range == sweep->range)
                return;
            sweep->range = range;
            if (sweep->invert)
            {
                auto mix = sweep->before;
                mix.solo ^= range;
                grid.setModuleMix (mix);
                return;
            }
            const bool removeSolo = sweep->solo && range.count() > 1 && sweep->before.solo[static_cast<size_t> (sweep->anchor)];
            grid.setModuleMix (PatternGrid::sweptMix (sweep->before, range, sweep->anchor, sweep->solo, sweep->extend || removeSolo));
        }

        void startSweep (int channel, bool solo, juce::MouseInputSource pointer, juce::ModifierKeys mods)
        {
            if (sweep)
                return;
            controller.finishWheelEdit();
            controller.refresh();
            if (controller.editing() || controller.source() < 0 || !strips[static_cast<size_t> (channel)].isVisible())
                return;
            const bool extend = solo && (grid.layout.touchTracks || mods.isShiftDown() || melodicSoloed (grid.moduleMix()));
            if (!grid.isMuteMode())
                controller.begin (solo ? "Solo tracks" : "Mute tracks");
            sweep = MixSweep { pointer, controller.source(), channel, controller.state.documentEpoch,
                               solo, extend, grid.isMuteMode(), solo && mods.isShiftDown(), grid.moduleMix(), {} };
            sweepTo (strips[static_cast<size_t> (channel)].getBounds().getCentre());
        }

        void finishSweep (bool cancel = false)
        {
            const auto active = std::exchange (sweep, std::nullopt);
            if (!active)
                return;
            if (active->live)
            {
                if (cancel && grid.isMuteMode() && active->source == controller.source()
                    && active->epoch == controller.state.documentEpoch)
                    grid.setModuleMix (active->before);
            }
            else if (cancel)
                controller.cancel();
            else
                controller.commit();
        }

        void layoutHeader()
        {
            const bool compact = grid.layout.compact || getHeight() < 500;
            const bool phone = grid.layout.compactOnPhone;
            auto header = getLocalBounds().reduced (phone ? 8 : compact ? 4 : 16, compact ? 0 : 10)
                                          .removeFromTop (phone ? 50 : grid.layout.touchTracks && !compact ? Layout::touchTarget : 44);
            // Balance the gap above the controls against the inset of the first rack row.
            if (phone)
                header.removeFromTop (5);
            for (auto* button : std::initializer_list<juce::Button*> { &select, &deselect, &undo, &redo, &recordLocks, &resetDrums, &rackKits })
                button->getProperties().set ("toolbarArtworkHeight", grid.layout.phoneTrackControls ? Layout::compactHeaderHeight : 0);
            const int side = phone ? 44 : header.getHeight();
            undo.setBounds (header.removeFromLeft (side));
            redo.setBounds (header.removeFromLeft (side - 1).withTrimmedLeft (-1));
            header.removeFromLeft (6);
            recordLocks.setBounds (header.removeFromLeft (compact ? 82 : 94));
            header.removeFromLeft (6);
            const int stepWidth = 44;
            kitGroup.setBounds (header.removeFromLeft ((compact ? 85 : 96) + 2 * stepWidth));
            auto kitArea = kitGroup.getLocalBounds();
            kitDown.setBounds (kitArea.removeFromLeft (stepWidth));
            kitUp.setBounds (kitArea.removeFromRight (stepWidth));
            rackKits.setBounds (kitArea);
            header.removeFromLeft (6);
            resetDrums.setBounds (header.removeFromLeft (108));
            header.removeFromLeft (6);
            select.setBounds (header.removeFromLeft (compact ? 76 : 94));
            if (deselect.isVisible())
            {
                header.removeFromLeft (4);
                deselect.setBounds (header.removeFromLeft (compact ? 80 : 98));
            }
            if (master.inHeader)
                return;
            const auto space = header.withTrimmedLeft (compact ? 8 : 48).withTrimmedRight (compact ? 4 : 32);
            const int width = std::clamp (space.getWidth(), 0, Layout::fullGridStart - Layout::loopEdgeSpace);
            master.setBounds (space.getRight() - width, space.getY(), width, space.getHeight());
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

            void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
            {
                for (const auto& target : targets)
                    if (rack.strips[target.track].isVisible() && boundsOf (target).contains (event.getPosition()))
                        return target.dial->mouseWheelMove (event.getEventRelativeTo (target.dial), wheel);
                juce::Component::mouseWheelMove (event, wheel);
            }

            bool hitTest (int, int) override { return held || latched; }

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

            void change (size_t track, int control, double value)
            {
                auto& editor = rack.controller;
                if (editor.processor.getUiBridge().getDocumentEpoch() != epoch)
                {
                    editor.refresh();
                    return;
                }
                if (!rack.strips[track].isVisible() || origin)
                    return;
                const int parameter = control == TrackSound::filterType ? TrackSound::filter
                                    : control == TrackSound::decaySlope ? TrackSound::decay
                                    : control == TrackSound::driveType ? TrackSound::drive
                                    : control == TrackSound::filterTime ? TrackSound::filterEnv
                                    : control == TrackSound::delayFeedback ? TrackSound::delay
                                    : control == TrackSound::reverbType ? TrackSound::reverb
                                    : control;
                const auto source = std::ranges::find_if (targets, [=] (const Target& t)
                {
                    return t.selected && t.track == track && t.dial->control == parameter;
                });
                if (source == targets.end())
                {
                    if (any())
                        clear();
                    rack.applyEdits ({{ track + 1, control, value }}, parameter == control && control != TrackSound::module);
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
                    edits.push_back ({ t.track + 1, static_cast<int> (t.dial->control), t.dial->getNormalisableRange().snapToLegalValue (next) });
                }
                rack.applyEdits (edits, parameter == control);
            }
        } selection { *this };

        void connectDial (SoundDial& dial, size_t track)
        {
            bindPreview (dial, track, track == synthRow && dial.control == TrackSound::pan ? TrackSound::width : dial.control);
            dial.rackDial = true;
            selection.targets.push_back ({ &dial, track });
            dial.wheelController = &controller;
            dial.setViewportIgnoreDragFlag (true);
            dial.onDragStart = [this] { controller.begin (selection.any() ? "Adjust selected controls" : "Adjust sound"); };
            dial.onDragEnd = [this] { finishCapture(); };
            dial.onValueChange = [this, &dial, track]
            {
                selection.change (track, dial.control, dial.getValue());
            };
        }

        void addPanel (Strip& strip, size_t i)
        {
            strip.panel = std::make_unique<SoundPanel> (i == synthRow ? SoundPanel::Mode::melodic : SoundPanel::Mode::rack);
            auto& panel = *strip.panel;

            for (auto& dial : panel.dials)
                connectDial (dial, i);
            connectDial (panel.filterRes, i);
            connectDial (panel.filterEG, i);
            connectDial (panel.delaySync, i);
            panel.setTitle ("Module track " + juce::String (static_cast<int> (i + 1)));
            if (i == synthRow)
            {
                panel.setTitle ("Melodic mixer");
                panel.moduleSelector.onClick = [this] { if (openMelodic) openMelodic(); };
            }
            panel.change = [this, i] (int control, double value)
            {
                selection.change (i, control, value);
            };
            strip.addAndMakeVisible (panel, 0);
            strip.resized();
        }

    public:
        juce::TextButton rackKits { "Kits" }, resetDrums { "Reset drums" };
        juce::Component kitGroup;
        SoundPanel::SampleButton kitDown { "-" }, kitUp { "+" };
        static SoundPanel* stripPanel (juce::Component& component)
        {
            if (auto* strip = dynamic_cast<Strip*> (&component)) return strip->panel.get();
            return nullptr;
        }

        std::function<void (juce::Component&, size_t, const SoundLocks&)> previewCapture;
        std::function<void (SoundDial&, size_t, int)> previewDial;
        std::function<void (int, int)> jumpToLane;
        auto previewPosition() const { return lockPosition(); }
        bool capturing() const { return heldSource >= 0 && captureButton && captureButton->getToggleState(); }

        int modTrack (size_t track, size_t lane) const
        {
            const auto& state = controller.state.playback;
            if (controller.source() < 0 || grid.isMuteMode()) return -1;
            const auto src = static_cast<size_t> (controller.source());
            if (track != synthRow)
            {
                if (track >= static_cast<size_t> (grid.layout.channels) || !state.channels[track].sound.enabled) return -1;
                for (const auto& cell : state.sources[src][track])
                    if (cell.soundLocks[lane]) return static_cast<int> (track);
                return -1;
            }
            if (!state.melodic.enabled || !std::ranges::any_of (state.sourceSettings[src].melodicLocks,
                    [lane] (const auto& locks) { return locks[lane] != 0; })) return -1;
            int fallback = -1;
            for (int ch = 0; ch < grid.layout.channels; ++ch)
            {
                const auto& channel = state.channels[static_cast<size_t> (ch)];
                if (channel.controller || channel.sound.enabled) continue;
                if (grid.layout.channelVisible (ch)) return ch;
                if (fallback < 0) fallback = ch;
            }
            return fallback;
        }

        void bindPreview (SoundDial& dial, size_t track, int control)
        {
            dial.preview = [this, &dial, track, control]
            {
                if (previewDial) previewDial (dial, track, control);
            };
            const auto lanes = MelodicRack::lanesFor (track == synthRow);
            for (size_t lane = 0; lane < lanes.size(); ++lane)
                if (lanes[lane].control == control)
                {
                    dial.hasMod = [this, track, lane] { return modTrack (track, lane) >= 0; };
                    dial.jumpToMod = [this, track, lane]
                    {
                        const int ch = modTrack (track, lane);
                        if (ch >= 0 && jumpToLane) jumpToLane (ch, static_cast<int> (lane + 1));
                    };
                    break;
                }
        }

        bool captureControl (juce::TextButton& arm, size_t track, int control, double value)
        {
            const auto lanes = MelodicRack::lanesFor (track == synthRow);
            if (!arm.getToggleState() || !std::ranges::any_of (lanes, [control] (auto lane) { return lane.control == control; }))
                return false;
            return capture ({{ track + 1, control, value }}, arm);
        }

        // Capture both axes of a gesture at one playhead position.
        bool captureMelodic (juce::TextButton& arm, const MelodicPatch& patch, std::initializer_list<MelodicPatch::Control> keys)
        {
            if (!arm.getToggleState()) return false;
            auto edits = nlohmann::json::array();
            for (const auto key : keys)
            {
                const auto& controls = MelodicRack::controls;
                const auto it = std::ranges::find (controls, key);
                if (it == controls.end()) return false;
                const auto lane = static_cast<size_t> (it - controls.begin());
                edits.push_back ({ synthRow + 1, MelodicRack::lanes[lane].control, patch.values[key] });
            }
            return capture (edits, arm);
        }

        void endControlGesture()
        {
            finishCapture();
        }

        std::function<void()> openMelodic;
        ModuleView (EditorController& editor, PatternGrid& patternGrid, juce::LookAndFeel& scrollLook) : controller (editor), grid (patternGrid), gridScrollLook (scrollLook)
        {
            setWantsKeyboardFocus (true);
            setTitle ("Sound modules");
            for (auto* button : { &undo, &redo })
            {
                addAndMakeVisible (button);
                button->setTitle (button == &undo ? "Undo" : "Redo");
                button->setTooltip (button->getTitle());
                button->getProperties().set ("icon", button == &undo ? "undo" : "redo");
                button->getProperties().set ("historySegment", button == &undo ? 0 : 1);
            }
            undo.onClick = [this] { controller.undo(); };
            redo.onClick = [this] { controller.redo(); };
            addAndMakeVisible (viewport);
            addAndMakeVisible (master);
            select.getProperties().set ("gridToolbarAction", true);
            deselect.getProperties().set ("gridToolbarAction", true);
            recordLocks.getProperties().set ("gridToolbarAction", true);
            addAndMakeVisible (recordLocks);
            addAndMakeVisible (resetDrums);
            resetDrums.setTitle ("Reset drums");
            resetDrums.setTooltip ("Reset drum controls, keeping samples and modulation. Undo restores your settings.");
            resetDrums.onClick = [this]
            {
                controller.finishWheelEdit();
                if (controller.editing() || grid.isMuteMode()) return;
                auto edits = nlohmann::json::array();
                const auto& state = controller.state.playback;
                for (int ch = 0; ch < state.channelCount; ++ch)
                {
                    const auto& channel = state.channels[static_cast<size_t> (ch)];
                    if (!channel.sound.enabled || channel.controller) continue;
                    for (const auto& lane : TrackSound::lanes)
                        if (lane.control != TrackSound::sample)
                            edits.push_back ({ ch + 1, lane.control, SoundDial::resetValue (lane.control) });
                    edits.push_back ({ ch + 1, TrackSound::fineTune, 0 });
                }
                if (!edits.empty()) controller.command ("channel_sound_group", edits, "Reset drums");
            };
            rackKits.getProperties().set ("dropdownFontSize", 17.0f);
            kitDown.kit = kitUp.kit = true;
            addAndMakeVisible (kitGroup);
            kitGroup.addAndMakeVisible (rackKits);
            kitGroup.addAndMakeVisible (kitDown);
            kitGroup.addAndMakeVisible (kitUp);
            recordLocks.setTitle ("Record Mod");
            recordLocks.setTooltip ("While playing, turn a dial to overwrite its lane until release.");
            recordLocks.setClickingTogglesState (true);
            recordLocks.setColour (juce::TextButton::buttonOnColourId, Palette::recording);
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
            master.setTooltip ("Double-click for unity gain (80%).");
            master.setSliderStyle (juce::Slider::LinearHorizontal);
            master.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            master.setRange (0, 100, 1);
            master.setDoubleClickReturnValue (true, 80);
            master.setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
            master.onValueChange = [this]
            {
                controller.processor.setMasterLevel (juce::roundToInt (master.getValue()));
                if (!master.inHeader)
                    repaint (0, 0, getWidth(), master.getBottom());
            };
            viewport.getHorizontalScrollBar().setLookAndFeel (&rackScrollLook);
            viewport.getVerticalScrollBar().setLookAndFeel (&rackScrollLook);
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
                if (i == synthRow)
                {
                    strip.pan.configure (TrackSound::width, "Width");
                    strip.level.configure (TrackSound::volume, "Level");
                    strip.pan.setDoubleClickReturnValue (true, MelodicPatch {}.values[MelodicPatch::width]);
                    strip.level.setDoubleClickReturnValue (true, MelodicPatch {}.values[MelodicPatch::level]);
                    strip.pan.setTitle ("Melodic Width");
                    strip.level.setTitle ("Melodic Level");
                    strip.addAndMakeVisible (strip.preview);
                    strip.preview.setTitle ("Edit Noise Spectrum");
                    strip.preview.onClick = [this] { if (openMelodic) openMelodic(); };
                    strip.number.startNewSubPath (0, 20);
                    strip.number.cubicTo (7, 19, 5, 1, 11, 3);
                    strip.number.cubicTo (16, 4, 14, 17, 23, 5);
                    juce::PathStrokeType (2.2f).createStrokedPath (strip.number, strip.number);
                    for (auto* button : { &strip.mute, &strip.solo })
                    {
                        strip.addAndMakeVisible (button);
                        button->getProperties().set ("rackSwitch", true);
                        button->setToggleable (true);
                        button->setMouseCursor (juce::MouseCursor::PointingHandCursor);
                    }
                    strip.mute.setTitle ("Mute Melodic");
                    strip.mute.setTooltip ("Mute Melodic while keeping its controls available.");
                    strip.mute.onClick = [this]
                    {
                        auto synth = controller.state.playback.melodic;
                        synth.muted = !synth.muted;
                        controller.command ("melodic", synth.json(), "Mute Melodic");
                    };
                    strip.solo.setTitle ("Solo Melodic");
                    strip.solo.setTooltip ("Solo the Note tracks alongside other soloed tracks.");
                    strip.solo.onClick = [this, &strip]
                    {
                        controller.finishWheelEdit();
                        if (controller.editing() || controller.source() < 0) return;
                        auto mix = grid.moduleMix();
                        const auto notes = melodicTracks();
                        if (notes.none()) return;
                        if (melodicSoloed (mix))
                            mix.solo &= ~notes;
                        else
                        {
                            if (controller.state.playback.melodic.muted) strip.mute.onClick();
                            mix.solo |= notes;
                        }
                        if (!grid.isMuteMode()) controller.begin ("Solo Melodic");
                        grid.setModuleMix (mix);
                        if (!grid.isMuteMode()) controller.commit();
                        sync();
                    };
                    continue;
                }
                juce::GlyphArrangement digits;
                digits.addLineOfText (font (30, true), juce::String (static_cast<int> (i + 1)), 0, 0);
                digits.createPath (strip.number);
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
                    button->setViewportIgnoreDragFlag (true);
                    button->pressed = [this, channel, solo] (const juce::MouseEvent& e)
                    {
                        if (e.mods.isLeftButtonDown() && !e.mods.isPopupMenu())
                            startSweep (channel, solo, e.source, e.mods);
                    };
                    const auto update = [this, channel, solo] (const juce::MouseEvent& e, bool release)
                    {
                        if (!sweep || sweep->anchor != channel || sweep->solo != solo || sweep->pointer != e.source)
                            return;
                        const auto point = e.getEventRelativeTo (&viewport).getPosition();
                        if (!release && viewport.autoScroll (viewport.getWidth() / 2, point.y, 18, 16))
                            juce::Component::beginDragAutoRepeat (35);
                        sweepTo (e.getEventRelativeTo (&bank).getPosition());
                        if (release)
                            finishSweep();
                    };
                    button->dragged = [update] (const auto& e) { update (e, false); };
                    button->released = [update] (const auto& e) { update (e, true); };
                    button->onClick = [this, solo, channel]
                    {
                        if (sweep)
                            return;
                        startSweep (channel, solo, juce::Desktop::getInstance().getMainMouseSource(), juce::ModifierKeys::getCurrentModifiers());
                        finishSweep();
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
                || target == &undo || target == &redo || target == &select || target == &selection || target == &deselect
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
            {
                controller.processor.setMelodicSolo (false);
                finishSweep (true);
                if (heldSource >= 0) finishCapture();
                recordLocks.setToggleState (false, juce::dontSendNotification);
                selection.clear();
            }
            if (onVisibility)
                onVisibility (isVisible());
        }

        juce::Slider& attachHeaderMaster (juce::Component& parent)
        {
            master.inHeader = true;
            parent.addAndMakeVisible (master);
            master.setValue (controller.processor.getMasterLevel(), juce::dontSendNotification);
            return master;
        }

        void open()
        {
            if (!master.inHeader)
            {
                master.peaks = {};
                controller.processor.takeMasterPeaks();
            }
            controller.processor.takeMelodicHit();
            strips[synthRow].pulse = {};
            master.setValue (controller.processor.getMasterLevel(), juce::dontSendNotification);
            sync();
            setVisible (true);
            toFront (true);
            viewport.setViewPosition (0, grid.layout.compactOnPhone && grid.layout.reverseTracks ? bank.getHeight() : 0);
        }

        void updateActivity()
        {
            if (heldSource >= 0 && (!controller.editing() || heldSource != controller.source() || !captureButton || !captureButton->getToggleState()))
            {
                heldLocks = {};
                heldSource = -1;
            }
            if (isVisible() || master.inHeader)
                master.update (controller.processor.takeMasterPeaks());
            if (!isVisible() && heldSource < 0) return;
            const int step = controller.processor.getCurrentStepForUi() > 0 ? controller.processor.getGlobalStepForUi() : -1;
            const bool changed = std::exchange (shownStep, step) != step;
            if (changed) writeLocks();
            if (!isVisible()) return;
            const int source = step < 0 ? -1 : lockPosition().source;
            for (size_t i = 0; i < strips.size(); ++i)
                if (strips[i].isVisible() && (changed || (source >= 0 && controller.state.playback.glideLanes[static_cast<size_t> (source)][i])))
                    syncDials (i);
            if (strips[synthRow].isVisible())
                strips[synthRow].update ({ {}, controller.processor.takeMelodicHit() });
            for (size_t i = 0; i < synthRow; ++i)
                if (strips[i].isVisible())
                    strips[i].update (controller.processor.takeSoundActivity (i));
        }

        TrackSound displayedSound (size_t i) const
        {
            const auto position = lockPosition();
            auto sound = controller.state.playback.channels[i].sound;
            if (position.source >= 0 && controller.processor.getCurrentStepForUi() > 0)
            {
                const auto ramp = parameterRamp (controller.state.playback, static_cast<int> (i), position.globalStep, position.source, position.loop);
                sound.applyLocks (ramp.at (controller.processor.getStepFractionForUi()));
            }
            sound.applyLocks (heldLocks[i]);
            return sound;
        }

        MelodicPatch displayedMelodicPatch() const
        {
            const auto position = lockPosition();
            const auto& state = controller.state.playback;
            auto patch = state.melodic.patch;
            if (position.source >= 0 && controller.processor.getCurrentStepForUi() > 0)
            {
                const auto ramp = parameterRamp (state, Constants::maxChannels, position.globalStep, position.source, position.loop);
                MelodicRack::apply (patch, ramp.at (controller.processor.getStepFractionForUi()));
            }
            MelodicRack::apply (patch, heldLocks[synthRow]);
            return patch;
        }

        void syncDials (size_t i)
        {
            auto& strip = strips[i];
            if (i == synthRow)
            {
                const auto patch = displayedMelodicPatch();
                strip.panel->syncMelodic (patch, Palette::accent);
                strip.pan.setValue (patch.precise (MelodicPatch::width), juce::dontSendNotification);
                strip.level.setValue (patch.precise (MelodicPatch::level), juce::dontSendNotification);
                return;
            }
            const auto sound = displayedSound (i);
            strip.panel->sampleTrack = static_cast<int> (i);
            strip.panel->userSample = controller.state.playback.channels[i].userSample;
            strip.panel->sync (sound, strip.pan.accent);
            strip.level.setValue (sound.precise (TrackSound::volume, sound.level), juce::dontSendNotification);
            strip.pan.setValue (sound.precise (TrackSound::pan, sound.balance), juce::dontSendNotification);
        }

        void sync()
        {
            if (sweep && (sweep->source != controller.source() || sweep->epoch != controller.state.documentEpoch
                          || sweep->live != grid.isMuteMode() || (!sweep->live && !controller.editing())))
                finishSweep (true);
            if (!controller.editing() || heldSource != controller.source() || selection.epoch != controller.state.documentEpoch)
            {
                heldSource = -1;
                heldLocks = {};
            }
            resetDrums.setEnabled (kitGroup.isEnabled() && !grid.isMuteMode());
            recordLocks.setEnabled (controller.source() >= 0 && !grid.isMuteMode());
            if (!recordLocks.isEnabled() || selection.epoch != controller.state.documentEpoch)
                recordLocks.setToggleState (false, juce::dontSendNotification);
            undo.setEnabled (!grid.isMuteMode() && !sweep && controller.canUndo());
            redo.setEnabled (!grid.isMuteMode() && !sweep && controller.canRedo());
            const auto& state = controller.state.playback;
            const auto mix = grid.moduleMix();
            count = 0;
            for (size_t i = 0; i < strips.size(); ++i)
            {
                auto& strip = strips[i];
                if (i == synthRow)
                {
                    strip.setVisible (state.melodic.enabled);
                    if (!state.melodic.enabled || state.melodic.muted || selection.epoch != controller.state.documentEpoch)
                        controller.processor.setMelodicSolo (false);
                    if (!strip.isVisible()) continue;
                    ++count;
                    strip.pan.accent = strip.level.accent = Palette::accent;
                    for (auto* button : { &strip.mute, &strip.solo })
                        button->setColour (juce::TextButton::buttonOnColourId, Palette::accent);
                    strip.mute.setToggleState (state.melodic.muted, juce::dontSendNotification);
                    strip.solo.setEnabled (controller.source() >= 0 && melodicTracks().any());
                    strip.solo.setToggleState (melodicSoloed (mix), juce::dontSendNotification);
                    if (!strip.panel) addPanel (strip, i);
                    syncDials (i);
                    continue;
                }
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
                                                              : "Solo this track. Shift-drag to toggle a range of tracks.");
                strip.pan.accent = strip.level.accent = Palette::channel (static_cast<int> (i), controller.drumColors);
                for (auto* button : { &strip.mute, &strip.solo })
                    button->setColour (juce::TextButton::buttonOnColourId, strip.pan.accent);
                if (!strip.panel)
                    addPanel (strip, i);
                if (!wasVisible || !isVisible())
                {
                    controller.processor.takeSoundActivity (i);
                    strip.pulse = {};
                }
                syncDials (i);
            }
            selection.sync();
            resized();
            repaint();
        }

        void resized() override
        {
            const bool compact = grid.layout.compact || getHeight() < 500;
            auto area = getLocalBounds().reduced (compact ? 4 : 16, compact ? 0 : 10);
            layoutHeader();
            area.setTop (select.getBottom());
            const bool phone = grid.layout.compactOnPhone;
            for (const auto& target : selection.targets)
            {
                target.dial->keepCaption = phone;
                target.dial->largeSampleNumber = grid.layout.phoneTrackControls;
            }
            auto& vertical = viewport.getVerticalScrollBar();
            vertical.setLookAndFeel (phone ? &gridScrollLook : &rackScrollLook);
            if (phone) vertical.setColour (juce::ScrollBar::thumbColourId, Palette::white.withAlpha (0.10f));
            viewport.setScrollBarThickness (phone ? grid.layout.trackEndPadding() + Layout::compactTrackClearTrailingGap
                                                  : grid.layout.touchTracks && !compact ? Layout::touchTarget : 14);
            viewport.setBounds (area.withTrimmedTop (compact ? 0 : 10));
            const int available = viewport.getWidth() - (compact && !phone ? 8 : 0);
            const int scrollbar = viewport.getScrollBarThickness();
            const int minimumWidth = Strip::identitySize (phone) + Strip::endPadding (phone) + 2 * 42 + 4 + SoundPanel::minimumStripWidth;
            const int rows = phone ? 4 : count >= 9 && strips[synthRow].isVisible() ? 9 : 8;
            const int usable = viewport.getHeight() - (available - scrollbar < minimumWidth && count > rows ? scrollbar : 0);
            const int height = juce::jlimit (phone ? 60 : compact ? 82 : rows == 9 ? 64 : 72, 140, usable / rows);
            const int width = std::max (minimumWidth, available - (count * height > viewport.getHeight() ? scrollbar : 0));
            viewport.setScrollBarsShown (true, width == minimumWidth);
            int row = 0;
            for (size_t i = 0; i < strips.size(); ++i)
            {
                auto& strip = strips[grid.layout.reverseTracks ? strips.size() - 1 - i : i];
                if (std::exchange (strip.phoneRow, phone) != phone)
                    strip.resized();
                if (strip.isVisible())
                    strip.setBounds (0, row++ * height, width, height);
            }
            bank.setSize (width, count * height);
            selection.setBounds (bank.getLocalBounds());
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key != juce::KeyPress::escapeKey)
                return false;
            if (sweep)
                finishSweep (true);
            else if (selection.any() || selection.latched || selection.held)
                selection.clear();
            else
                setVisible (false);
            return true;
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Palette::shell);
            if (!master.inHeader)
            {
                const auto bounds = master.getBounds().toFloat();
                text (g, "Master", bounds.withX (bounds.getX() - 80).withWidth (80), 17, Palette::text, true);
                g.setFont (font (16, true));
                g.setColour (Palette::text);
                SoundDial::drawValue (g, juce::String (juce::roundToInt (master.getValue())) + "%", bounds.withX (bounds.getRight()).withWidth (64));
            }
            if (count == 0)
                text (g, "Choose Sound on a track to add a module.", getLocalBounds().toFloat(), 18, Palette::muted, true);
        }
    };
}
