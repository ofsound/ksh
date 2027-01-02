#include "KshPatternGrid.h"
#include "../engine/KshScale.h"
#include "../engine/KshControllerCurve.h"
namespace ksh::ui
{
    namespace
    {
        float hitPulse (const EditorController& controller, int channel, int step, double now)
        {
            const double remaining = controller.sourceFlashes[static_cast<size_t> (channel)][static_cast<size_t> (step)] - now;
            return static_cast<float> (std::clamp (remaining / EditorController::sourceFlashDurationMs, 0.0, 1.0));
        }

        constexpr float velocityEdgeHitRadius = 9.0f;
        constexpr float touchVelocityEdgeHitRadius = 13.0f;
        constexpr float velocityAnchorPulseRadius = 30.0f;
        constexpr double hoverDelayMs = 250.0;
        constexpr double velocityAnchorPulseMs = 660.0;
        constexpr int selectHoldMs = 800;
        constexpr int presetHoldMs = 1350;
        constexpr int tabletVelocityHoldMs = 400;
        constexpr int tabletSelectHoldMs = 350;
        constexpr int tabletPresetHoldMs = 1350;
        constexpr int phonePresetHoldMs = 1650;
        constexpr float presetPressSlop = 4.0f;
        constexpr float touchPresetPressSlop = 12.0f;
        constexpr int inspectorFlickMs = 230;
        constexpr float inspectorFlickSpeed = 0.10f; // Grid points per millisecond.
        constexpr float inspectorFlickSlop = 8.0f;
        constexpr float chanceCycleHeightIncrease = 0.05f;
        constexpr int cyclePreviewLingerMs = 800;
        constexpr float playbackGlowExtent = 4.0f;

        PlaybackMode nextPlaybackDirection (PlaybackMode mode)
        {
            switch (mode)
            {
                case PlaybackMode::normal: return PlaybackMode::reverse;
                case PlaybackMode::reverse: return PlaybackMode::ping_pong;
                case PlaybackMode::ping_pong: return PlaybackMode::reverse_ping_pong;
                case PlaybackMode::reverse_ping_pong: return PlaybackMode::normal;
            }
            return PlaybackMode::normal;
        }

        void paintInsetEdge (juce::Graphics& g, juce::Rectangle<float> bounds)
        {
            g.setColour (juce::Colours::black.withAlpha (0.48f));
            g.drawRoundedRectangle (bounds.reduced (0.3f), 1.5f, 0.6f);
            g.setColour (Palette::text.withAlpha (0.12f));
            g.drawHorizontalLine (juce::roundToInt (bounds.getBottom() - 1.0f), bounds.getX() + 1.5f, bounds.getRight() - 1.5f);
        }

        void paintCycleStrip (juce::Graphics& g, juce::Rectangle<float> strip, int length, int mask, juce::Colour ink, juce::Colour trackTint)
        {
            const int bits = juce::jmin (length, 30);
            const float stride = strip.getWidth() / static_cast<float> (bits);
            for (int i = 0; i < bits; ++i)
            {
                // Split the two-pixel gap between both sides to centre the strip.
                const juce::Rectangle<float> bit (strip.getX() + 1.0f + static_cast<float> (i) * stride, strip.getY(),
                                                  juce::jmax (1.0f, stride - 2.0f), strip.getHeight());
                g.setColour ((mask & (1 << i)) != 0 ? ink : trackTint);
                g.fillRoundedRectangle (bit, 2);
                paintInsetEdge (g, bit);
            }
        }

        juce::Rectangle<float> cycleStripBounds (juce::Rectangle<float> body)
        {
            return body.withY (body.getY() + body.getHeight() * (0.8f - chanceCycleHeightIncrease) - 3.0f)
                       .withHeight (body.getHeight() * (0.14f + chanceCycleHeightIncrease) + 3.0f).reduced (3, 0);
        }

        juce::Rectangle<float> splitSegment (juce::Rectangle<float> body, int count, int part)
        {
            const float width = body.getWidth() / static_cast<float> (count);
            return body.withX (body.getX() + static_cast<float> (part) * width).withWidth (width);
        }

        juce::Rectangle<float> probabilityTrack (juce::Rectangle<float> body, bool split, bool showCycleStrip)
        {
            const float inset = split ? juce::jmin (4.0f, body.getWidth() * 0.20f) : 4.0f;
            auto track = body.reduced (inset, 3);
            return showCycleStrip ? track.withBottom (cycleStripBounds (body).getY() - 3.0f) : track;
        }

        juce::Rectangle<int> stepPopupBounds (juce::Rectangle<int> step, juce::Rectangle<int> available, int width, int height)
        {
            // The component already reserves space around its edge for the glow.
            const int below = step.getBottom();
            const int above = step.getY() - height;
            const bool fitsBelow = below + height <= available.getBottom();
            const bool fitsAbove = above >= available.getY();
            if (!fitsBelow && !fitsAbove)
            {
                const int right = step.getRight();
                const int left = step.getX() - width;
                // Prefer the left side so there is room to extend the step to the right.
                const bool fitsLeft = left >= available.getX();
                if (fitsLeft || right + width <= available.getRight())
                    return juce::Rectangle<int> (fitsLeft ? left : right, step.getCentreY() - height / 2, width, height).constrainedWithin (available);
            }
            const int y = fitsBelow || !fitsAbove ? below : above;
            return juce::Rectangle<int> (step.getCentreX() - width / 2, y, width, height).constrainedWithin (available);
        }

        juce::String accessibleDescription (const Cell& value, bool cc)
        {
            return juce::String (value.enabled ? "On" : "Off") + (cc ? ", CC value " : ", velocity ")
                + juce::String (cc ? value.controllerValue() : value.velocity) + ", probability " + juce::String (value.probability) + ", split " + juce::String (value.roll) + ", cycle " + juce::String (value.cycle) + ", nudge " + juce::String (value.nudge) + "%" + (value.span > 1 ? ", span " + juce::String (value.span) + " steps" : juce::String())
                + (!cc && value.noteGlide ? ", glide into note" : "");
        }
    }

    class PatternGrid::PresetMenu final : public juce::Component
    {
    public:
        explicit PresetMenu (PatternGrid& grid) : owner (grid)
        {
            setTitle ("Step presets");
            setAlwaysOnTop (true);
            addMouseListener (this, true);
            for (const auto& preset : rhythmPresets)
            {
                auto* item = items.add (new PresetButton (preset.label));
                addAndMakeVisible (*item);
                item->onClick = [this, preset] { choosePreset (preset); };
            }
            glide.setTitle ("Glide to next");
            glide.setToggleable (true);
            glide.onClick = [this]
            {
                auto& editor = owner.controller;
                editor.refresh();
                if (!isVisible() || !targetsAreCurrent() || !canEditGlide() || editor.editing())
                    return;
                if (editor.cell (press.location).enabled)
                    editor.toggleStepGlide (targets, editor.isControllerTrack (press.location.channel));
                else
                {
                    editor.begin ("Add step with Glide");
                    if (targetsAreCurrent())
                    {
                        auto cell = editor.cell (press.location);
                        cell.enabled = true;
                        if (editor.isControllerTrack (press.location.channel)) cell.ccGlide = 1;
                        else cell.noteGlide = true;
                        editor.editCell (press.location, cell);
                    }
                    editor.commit();
                }
                if (closeAfterChoice)
                    close();
                else
                    refresh();
            };
        }

        bool isTrackingPress() const { return trackingPress; }
        bool needsOutsidePress() const { return dismissOnPress && isVisible(); }

        void open (PresetPress next, bool touchInput)
        {
            if (isVisible())
                repaintAnchor();
            press = next;
            const auto& editor = owner.controller;
            const bool inSelection = editor.selected.test (static_cast<size_t> (press.location.key()));
            fillingEmptySelection = inSelection && !editor.cell (press.location).enabled;
            targets = inSelection ? (fillingEmptySelection ? editor.emptySelection() : editor.selection (true)) : std::vector<Location> {};
            selectionAtOpen.reset();
            if (fillingEmptySelection || targets.size() > 1)
                selectionAtOpen = editor.selected;
            else
                targets = { press.location };
            dismissOnPress = touchInput || owner.layout.touchTracks;
            closeAfterChoice = !touchInput;
            trackingPress = true;
            // Keep the original anchor when the edit reshapes the hit, including swing offsets.
            const auto slot = owner.layout.cell (press.location);
            anchorOffset = (owner.cellBounds (press.location).getX() - slot.getX()) / slot.getWidth();
            anchorSpan = owner.displayedSpan (press.location);
            auto* container = owner.getParentComponent();
            if (owner.viewport != nullptr)
                container = owner.viewport->getParentComponent();
            if (container == nullptr)
                container = &owner;
            container->addChildComponent (*this);
            const int targetSize = owner.layout.touchTracks && !owner.layout.compactOnPhone ? Layout::touchTarget : 52;
            if (canEditGlide())
                addAndMakeVisible (glide);
            else
                removeChildComponent (&glide);
            const int menuItems = tracksPerColumn + (hasGlideSection() ? 1 : 0);
            const int frameHeight = 2 * contentInset + (hasGlideSection() ? sectionGap : 0);
            trackHeight = juce::jlimit (1, targetSize, (container->getHeight() - frameHeight) / menuItems);
            place (*container, 2 * columnWidth + columnGap + 2 * contentInset, frameHeight + menuItems * trackHeight);
            resized();
            setVisible (true);
            toFront (false);
            refresh();
            repaintAnchor();
        }

        void close()
        {
            trackingPress = false;
            if (isVisible())
                repaintAnchor();
            setVisible (false);
        }

        void paintAnchor (juce::Graphics& g)
        {
            if (!isVisible())
                return;

            const auto frame = owner.layout.cellArtwork (owner.cellBounds (press.location)).reduced (0.7f);
            const juce::Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (owner.getLocalBounds().toFloat().withX (owner.layout.gridLeft()).withWidth (owner.layout.gridWidth()).getSmallestIntegerContainer());
            juce::Path outline;
            outline.addRoundedRectangle (frame, 4.5f);
            anchorGlow.setColor (accent.brighter (0.2f).withAlpha (0.82f));
            anchorGlow.render (g, outline, juce::PathStrokeType (2.5f));
            g.setColour (accent.interpolatedWith (Palette::text, 0.22f));
            g.strokePath (outline, juce::PathStrokeType (1.5f));
        }

        void track (juce::Point<int> position)
        {
            const auto* highlighted = itemAt (position);
            const auto highlight = [highlighted] (PresetButton& item)
            {
                if (const bool active = &item == highlighted; item.dragHighlighted != active)
                {
                    item.dragHighlighted = active;
                    item.repaint();
                }
            };
            for (auto* item : items)
                highlight (*item);
            highlight (glide);
        }

        void leaveAnchor (juce::Point<int> position)
        {
            if (isVisible() && !dismissOnPress && !trackingPress
                && !owner.getLocalArea (this, panelBounds()).getUnion (owner.cellBounds (press.location).getSmallestIntegerContainer()).contains (position))
                close();
        }

        void release (juce::Point<float> position)
        {
            trackingPress = false;
            track ({ -1, -1 });
            if (press.position.getDistanceFrom (position) < presetPressSlop)
                return;
            if (auto* item = itemAt (getLocalPoint (&owner, position).roundToInt()))
                item->onClick();
            else if (!dismissOnPress)
                close();
        }

        void refresh()
        {
            if (!isVisible())
                return;
            if (!targetsAreCurrent())
            {
                close();
                return;
            }
            if (auto* container = getParentComponent())
                place (*container, getWidth(), getHeight());
            const auto colour = Palette::channel (press.location.channel);
            if (std::exchange (accent, colour) != colour)
            {
                repaint();
                repaintAnchor();
            }
            glide.setTitle (owner.controller.isControllerTrack (press.location.channel) ? "Glide to next" : "Glide into note");
            glide.setEnabled (canEditGlide());
            glide.setAccent (colour);
            glide.setToggleState (glide.isEnabled() && std::ranges::all_of (targets, [this] (Location p)
                { return owner.controller.isControllerTrack (press.location.channel)
                    ? !owner.controller.isControllerTrack (p.channel) || owner.controller.glidesToNext (p)
                    : !owner.controller.canSlide (p.channel) || owner.controller.stepGlides (p); }), juce::dontSendNotification);
            for (int i = 0; i < items.size(); ++i)
            {
                auto* item = items[i];
                const auto& preset = rhythmPresets[static_cast<size_t> (i)];
                const int length = preset.span (owner.controller.state.playback.beatsPerStep);
                const bool enabled = allowedSpan (length);
                item->setAccent (colour);
                item->setEnabled (enabled);
                item->setToggleState (enabled && std::ranges::all_of (targets, [&] (Location location)
                {
                    const auto& hit = owner.controller.cell (location);
                    return hit.enabled && hit.span == length && hit.roll == preset.split;
                }), juce::dontSendNotification);
            }
        }

        void mouseExit (const juce::MouseEvent& event) override
        {
            const auto position = event.getEventRelativeTo (this).getPosition();
            if (isVisible() && !dismissOnPress && !trackingPress && event.source.canHover() && !hitTest (position.x, position.y))
                close();
        }

        bool hitTest (int x, int y) override
        {
            return panelBounds().contains (x, y) || panelOutline.contains (static_cast<float> (x), static_cast<float> (y));
        }

        void resized() override
        {
            const int presetsY = contentInset + (hasGlideSection() ? trackHeight + sectionGap : 0);
            for (int i = 0; i < items.size(); ++i)
                items[i]->setBounds (columnX (i / tracksPerColumn), presetsY + (i % tracksPerColumn) * trackHeight, columnWidth, trackHeight);
            if (hasGlideSection())
                glide.setBounds (contentInset, contentInset, 2 * columnWidth + columnGap, trackHeight);
        }

        void paint (juce::Graphics& g) override
        {
            paintPopupPanel (g, panelOutline, accent, panelGlow);
            if (hasGlideSection())
            {
                g.setColour (accent.withAlpha (0.28f));
                g.drawHorizontalLine (glide.getBottom() + sectionGap / 2, static_cast<float> (glide.getX()),
                                      static_cast<float> (glide.getRight()));
            }
        }

    private:
        void place (const juce::Component& container, int width, int height)
        {
            const auto step = stepBounds (container);
            setBounds (stepPopupBounds (step, container.getLocalBounds(), width, height));
            const auto targetBounds = step.translated (-getX(), -getY()).toFloat();
            auto outline = popupPanelOutline (panelBounds().toFloat().reduced (0.5f), panelRadius, targetBounds);
            if (outline != panelOutline)
            {
                panelOutline = std::move (outline);
                repaint();
            }
        }

        void repaintAnchor() const
        {
            owner.repaint (owner.cellPaintBounds (press.location).getSmallestIntegerContainer());
        }

        juce::Rectangle<int> stepBounds (const juce::Component& container) const
        {
            const auto slot = owner.layout.cell (press.location);
            const auto anchorBounds = slot.translated (anchorOffset * slot.getWidth(), 0.0f)
                                          .withWidth (slot.getWidth() * static_cast<float> (anchorSpan));
            return container.getLocalArea (&owner, anchorBounds.getSmallestIntegerContainer())
                .getIntersection (container.getLocalArea (&owner, owner.getLocalBounds()));
        }

        class PresetButton final : public juce::TextButton
        {
        public:
            explicit PresetButton (const juce::String& label) : juce::TextButton (label) {}
            void setAccent (juce::Colour colour)
            {
                if (std::exchange (accent, colour) != colour)
                    repaint();
            }
            void paintButton (juce::Graphics& g, bool hovered, bool down) override
            {
                const bool selected = getToggleState();
                const bool highlight = isEnabled() && (hovered || down || dragHighlighted);
                const auto bounds = getLocalBounds().toFloat().reduced (0.5f, 2.0f);
                const auto face = highlight ? Palette::controls.raised : Palette::controls.shell;
                g.setColour (face.interpolatedWith (accent, selected ? 0.18f : 0.04f).withAlpha (isEnabled() ? 1.0f : 0.45f));
                g.fillRoundedRectangle (bounds, 5.0f);
                const bool outlined = selected || highlight || hasKeyboardFocus (false);
                g.setColour ((outlined ? accent : Palette::controls.border).withAlpha (isEnabled() ? 0.92f : 0.42f));
                g.drawRoundedRectangle (bounds.reduced (0.5f), 5.0f, 1.0f);
                const auto ink = !isEnabled() ? Palette::text.withMultipliedAlpha (0.48f) : selected ? accent : Palette::text;
                ksh::ui::text (g, getButtonText(), bounds.withTrimmedLeft (10.0f).withTrimmedRight (6.0f),
                               18, ink, selected, juce::Justification::centredLeft);
            }
            bool dragHighlighted = false;

        private:
            juce::Colour accent;
        };

        void choosePreset (const RhythmPreset& preset)
        {
            auto& editor = owner.controller;
            editor.refresh();
            const int length = preset.span (editor.state.playback.beatsPerStep);
            const auto canApply = [&] { return isVisible() && targetsAreCurrent() && allowedSpan (length); };
            if (editor.editing() || !canApply())
                return;

            const auto wouldChange = [&] (Location location)
            {
                const auto& cell = editor.cell (location);
                return !cell.enabled || cell.span != length || cell.roll != preset.split;
            };
            if (std::ranges::none_of (targets, wouldChange))
            {
                if (closeAfterChoice)
                    close();
                return;
            }

            editor.begin (preset.beats == 0.0 ? "Set roll preset" : "Set triplet preset");
            if (canApply())
                for (const auto location : targets)
                {
                    if (!wouldChange (location))
                        continue;
                    auto cell = editor.cellForRhythmEdit (location);
                    cell.span = length;
                    cell.roll = preset.split;
                    editor.editCell (location, cell);
                }
            editor.commit();
            if (closeAfterChoice)
                close();
            else
                refresh();
        }

        bool targetsAreCurrent() const
        {
            const auto& editor = owner.controller;
            return owner.canSetPreset (press) && (!selectionAtOpen
                || (editor.selected == *selectionAtOpen
                    && (fillingEmptySelection ? editor.emptySelection() : editor.selection (true)) == targets));
        }

        bool allowedSpan (int length) const
        {
            return owner.controller.canFitSpans (targets, length);
        }

        bool canEditGlide() const
        {
            return (owner.controller.isControllerTrack (press.location.channel) || owner.controller.canSlide (press.location.channel)) && (!fillingEmptySelection || targets.size() == 1);
        }

        PresetButton* itemAt (juce::Point<int> position)
        {
            if (hasGlideSection() && glide.isEnabled() && glide.getBounds().contains (position))
                return &glide;
            for (auto* item : items)
                if (item->isVisible() && item->isEnabled() && item->getBounds().contains (position))
                    return item;
            return nullptr;
        }

        juce::Rectangle<int> panelBounds() const { return getLocalBounds().reduced (glowInset); }
        int columnX (int column) const { return contentInset + column * (columnWidth + columnGap); }
        bool hasGlideSection() const { return glide.getParentComponent() == this; }
        static constexpr int glowInset = 12, contentInset = glowInset + 14;
        static constexpr float panelRadius = 7.0f;
        static constexpr int columnWidth = 160, columnGap = 8, sectionGap = 8;
        static constexpr int tracksPerColumn = 3;
        int trackHeight = 0;
        PatternGrid& owner;
        juce::OwnedArray<PresetButton> items;
        PresetButton glide { "Glide" };
        std::vector<Location> targets;
        std::optional<Selection> selectionAtOpen;
        bool fillingEmptySelection = false;
        PresetPress press {};
        juce::Colour accent;
        juce::Path panelOutline;
        melatonin::DropShadow panelGlow { juce::Colours::transparentBlack, 10 };
        melatonin::DropShadow anchorGlow { juce::Colours::transparentBlack, 6, {}, 1 };
        float anchorOffset = 0.0f;
        int anchorSpan = 1;
        bool trackingPress = false, dismissOnPress = false, closeAfterChoice = false;
    };

    PatternGrid::~PatternGrid() = default;

    bool PatternGrid::hasActiveGesture() const
    {
        return liveSweep || muteGesture || drag != Drag::none || velocityTap.has_value() || presetPress.has_value() || cyclePress.has_value() || splitPress.has_value() || trackSwipe.has_value()
            || (presetMenu != nullptr && presetMenu->isVisible());
    }

    bool PatternGrid::handleCellPopupMouseDown (const juce::Component* clicked)
    {
        const auto clickedInside = [clicked] (const juce::Component* popup)
        {
            return clicked == popup || (clicked != nullptr && popup->isParentOf (clicked));
        };
        if (presetMenu == nullptr || !presetMenu->isVisible())
            return false;
        if (clickedInside (presetMenu.get()))
            return true;
        // Grid presses are handled before the editor's listener sees them.
        if (clicked != this)
            presetMenu->close();
        return false;
    }

    PatternGrid::PatternGrid (EditorController& c) : controller (c)
    {
        const auto& live = controller.processor.performanceMutesForEditor();
        if (live.documentEpoch == controller.state.documentEpoch)
        {
            performanceMutes = live;
            muteMode = true;
        }
        setWantsKeyboardFocus (true);
        setTitle ("Pattern grid");
        setTooltip ("Drag an active step edge for a velocity line. Click the pulsing marker or double-click a step edge to draw velocity.");
        for (int ch = 0; ch < Constants::maxChannels; ++ch)
            for (int step = 0; step < Constants::maxSteps; ++step)
            {
                const Location location { ch, step };
                auto& cell = accessibleCells[static_cast<size_t> (location.key())];
                addAndMakeVisible (cell);
                cell.setTitle ("Channel " + juce::String (ch + 1) + ", step " + juce::String (step + 1));
                cell.setDescription (accessibleDescription (displayedCells[static_cast<size_t> (location.key())], false));
                cell.onClick = [this, location] { toggleCell (location); };
                cell.navigate = [this, location] (const juce::KeyPress& key) { return handleCellKey (location, key); };
            }
        for (int ch = 0; ch < Constants::maxChannels; ++ch)
        {
            auto& r = tracks[static_cast<size_t> (ch)];
            const std::array<std::pair<juce::TextButton*, const char*>, 2> icons { { { &r.clear, "clear" }, { &r.mute, "power" } } };
            for (auto [button, icon] : icons)
            {
                addAndMakeVisible (*button);
                button->getProperties().set ("icon", icon);
                button->setTitle (juce::String (icon) + " channel " + juce::String (ch + 1));
            }
            addAndMakeVisible (r.direction);
            r.direction.setTitle ("Playback direction channel " + juce::String (ch + 1));
            r.direction.onClick = [this, ch]
            {
                if (layout.canChoosePatternLayout() && openTrackPlayback) openTrackPlayback (ch);
                else advanceDirection (ch);
            };
            addAndMakeVisible (r.label);
            addAndMakeVisible (r.note);
            addChildComponent (r.more);
            r.more.setTitle ("Settings channel " + juce::String (ch + 1));
            r.more.setToggleable (true);
            r.more.setMouseCursor (juce::MouseCursor::PointingHandCursor);
            r.more.onClick = [this, ch] { if (channelSettings) channelSettings (ch); };
            r.more.interceptPress = [this] (const juce::MouseEvent& event)
            {
                return !event.source.isMouse() && layout.touchTracks && !layout.compactOnPhone && controller.selectHeld;
            };
            r.label.setTitle ("Play track " + juce::String (ch + 1));
            r.label.setButtonText (juce::String (ch + 1));
            r.label.getProperties().set ("trackNumber", true);
            r.label.setTooltip ("Triggers this track. Records when armed.");
            r.label.onClick = [this, ch, &r]
            {
                if (controller.isControllerTrack (ch))
                {
                    if (layout.compact && channelSettings)
                        channelSettings (ch);
                    else if (noteChooserRequested)
                        noteChooserRequested (ch, r.note);
                }
                else if (trackTriggered)
                    trackTriggered (ch);
            };
            r.label.showColourPicker = [this, ch]
            {
                if (trackColourRequested)
                    trackColourRequested (ch, tracks[static_cast<size_t> (ch)].label);
            };
            addChildComponent (r.laneMenu);
            r.laneMenu.lanePicker = true;
            r.laneMenu.setTitle ("Mod track " + juce::String (ch + 1));
            r.laneMenu.setTooltip ("Switch parameter lane or return to steps");
            r.laneMenu.onClick = [this, ch]
            {
                if (!hasActiveGesture() && !controller.editing() && controller.source() >= 0)
                    showLockMenu (ch);
            };
            r.laneMenu.pressed = [this, &r] (const juce::MouseEvent& e)
            {
                if (!r.laneMenu.isEnabled() || choicePanel.isVisible()) return;
                r.laneMenu.onClick();
                choicePanel.trackPress (e);
            };
            r.laneMenu.dragged = [this] (const juce::MouseEvent& e) { choicePanel.trackChoice (e, false); };
            r.laneMenu.released = [this] (const juce::MouseEvent& e) { choicePanel.trackChoice (e, true); };
            addChildComponent (r.draw);
            r.draw.setTitle ("Draw velocity track " + juce::String (ch + 1));
            r.draw.setTooltip ("Draw velocity");
            r.draw.onClick = [this, ch]
            {
                if (muteMode || controller.source() < 0 || hasActiveGesture() || gesturePointer || controller.editing())
                    return;
                if (layout.usesTouchInspector() && !layout.clearInTrackSettings())
                {
                    auto& button = tracks[static_cast<size_t> (ch)].draw;
                    choicePanel.reset ("Track " + juce::String (ch + 1), Palette::channel (ch, controller.drumColors));
                    choicePanel.add (21, button.getTooltip());
                    choicePanel.add (23, "Clear track");
                    choicePanel.open (button, button.getLocalBounds(), 2, 0,
                        [this, ch, epoch = controller.state.documentEpoch, source = controller.source()](int id)
                        {
                            if (epoch != controller.state.documentEpoch || source != controller.source() || muteMode || controller.editing()) return;
                            if (id == 21) beginVelocityDrawing (ch);
                            if (id == 23) controller.clearTrack (ch);
                        });
                    return;
                }
                if (isShowing())
                    grabKeyboardFocus();
                beginVelocityDrawing (ch);
            };
            r.clear.getProperties().set ("trackClear", true);
            r.clear.setTooltip ("Double-click to clear track");
            r.clear.onClick = [this, ch, &r]
            {
                if (r.clearFlash.confirm())
                    controller.clearTrack (ch);
            };
            r.note.setTitle ("MIDI note channel " + juce::String (ch + 1));
            r.note.insetTrackArtwork = true;
            r.note.format = [] (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 4); };
            r.note.onChoose = [this, ch, &r] { if (noteChooserRequested) noteChooserRequested (ch, r.note); };
            const auto setupLive = [this, ch] (TrackPlaybackButton& button, LiveControl control, juce::String name, juce::String tip)
            {
                addChildComponent (button);
                button.setTitle (name + " track " + juce::String (ch + 1));
                button.setTooltip (tip + " Drag vertically to extend or shrink the range."
                                   + (controller.keyboardModifiersEnabled ? " Command-click to reset this column." : ""));
                button.setToggleable (true);
                button.setMouseCursor (juce::MouseCursor::PointingHandCursor);
                const auto begin = [this, ch, control] (juce::MouseInputSource pointer, juce::ModifierKeys mods)
                {
                    const int source = controller.source();
                    if (!muteMode || source < 0 || hasActiveGesture())
                        return;
                    liveSweep = LiveSweep { pointer, source, ch, control, performanceMutes.mix[static_cast<size_t> (source)],
                                            mods.isShiftDown(), mods.isCommandDown() };
                    applyLiveSweep (*liveSweep, ch);
                };
                button.pressed = [begin] (const juce::MouseEvent& e)
                {
                    if (e.mods.isLeftButtonDown() && !e.mods.isPopupMenu())
                        begin (e.source, e.mods);
                };
                const auto update = [this, ch, control] (const juce::MouseEvent& e, bool done)
                {
                    if (!liveSweep || liveSweep->pointer != e.source || liveSweep->anchor != ch || liveSweep->control != control)
                        return;
                    const float y = e.getEventRelativeTo (this).position.y;
                    const int offset = static_cast<int> ((y - layout.cellsY()) / layout.trackHeight());
                    const int track = juce::jlimit (layout.firstTrack, layout.lastVisibleTrack(), layout.firstTrack + offset);
                    applyLiveSweep (*liveSweep, layout.channelForTrack (track));
                    if (done)
                        liveSweep.reset();
                };
                button.dragged = [update] (const juce::MouseEvent& e) { update (e, false); };
                button.released = [update] (const juce::MouseEvent& e) { update (e, true); };
                button.onClick = [this, begin]
                {
                    if (liveSweep)
                        return;
                    begin (juce::Desktop::getInstance().getMainMouseSource(), juce::ModifierKeys::getCurrentModifiers());
                    liveSweep.reset();
                };
            };
            setupLive (r.liveMute, LiveControl::mute, "Mute", "Toggle mute. Solo temporarily overrides mutes.");
            setupLive (r.liveSolo, LiveControl::solo, "Solo", controller.keyboardModifiersEnabled
                           ? "Solo this track. Shift-click to add or remove tracks." : "Solo this track. Tap again to release.");
            r.mute.onClick = [this, ch] { if (!controller.exitSolo()) controller.toggleMute (ch); };
            const std::array<std::pair<GestureButton*, TrackControl>, 3> controls {
                std::pair { &r.mute, TrackControl::power },
                std::pair { &r.direction, TrackControl::direction },
                std::pair { &r.more, TrackControl::settings }
            };
            for (auto [button, control] : controls)
            {
                button->pressed = [this, ch, control] (const juce::MouseEvent& event)
                {
                    beginTrackSwipe (ch, control, event);
                };
                button->dragged = [this, ch, control] (const juce::MouseEvent& event)
                {
                    if (trackSwipeMatches (ch, control, event))
                        updateTrackSwipe (event);
                };
                button->released = [this, ch, control, button] (const juce::MouseEvent& event)
                {
                    if (trackSwipeMatches (ch, control, event))
                        endTrackSwipe (event, *button);
                };
            }
        }
    }

    void PatternGrid::advanceDirection (int channel)
    {
        const auto mode = controller.state.playback.channels[static_cast<size_t> (channel)].playbackMode;
        setDirection (channel, nextPlaybackDirection (mode));
    }

    void PatternGrid::setDirection (int channel, PlaybackMode mode)
    {
        controller.command ("channel_playback_mode", { channel + 1, playbackModeToString (mode) }, "Playback direction");
    }

    void PatternGrid::beginTrackSwipe (int channel, TrackControl control, const juce::MouseEvent& event)
    {
        if (!event.mods.isLeftButtonDown() || event.mods.isPopupMenu() || controller.source() < 0 || trackSwipe)
            return;

        const bool power = control == TrackControl::power;
        const bool extendSolo = control != TrackControl::direction && (layout.usesTouchInspector() ? (controller.useHeldSelect() || (layout.compactOnPhone && controller.selectLatched))
                                                            : controller.keyboardModifiersEnabled && event.mods.isShiftDown());
        const bool soloSweep = extendSolo && !event.source.isMouse() && layout.touchTracks && !layout.compactOnPhone;
        trackSwipe = TrackSwipe { event.source, channel, controller.source(), controller.state.documentEpoch, control, extendSolo,
                             true, -1, soloSweep ? std::optional { controller.soloedChannels() } : std::nullopt };
        if (!power)
            return;
        if (extendSolo && event.source.isMouse() && !layout.usesTouchInspector())
        {
            controller.finishWheelEdit();
            if (controller.editing())
            {
                trackSwipe.reset();
                return;
            }
            trackSwipe->mouseSolo = controller.trackMix();
            trackSwipe->clickPending = false;
            trackSwipe->endTrack = layout.displayTrack (channel);
            auto mix = *trackSwipe->mouseSolo;
            mix.solo.flip (static_cast<size_t> (channel));
            controller.begin ("Solo tracks");
            controller.applyModuleMix (mix);
            return;
        }
        const auto press = ++soloPress;
        // Phone power needs Select plus a hold. Elsewhere Select is a tap modifier.
        if (extendSolo != layout.compactOnPhone)
            return;

        const juce::Component::SafePointer<PatternGrid> safe (this);
        juce::Timer::callAfterDelay (soloHoldMs, [safe, press]
        {
            if (safe != nullptr && safe->soloPress == press)
                safe->holdTrackSolo();
        });
    }

    bool PatternGrid::trackSwipeMatches (int channel, TrackControl control, const juce::MouseEvent& event) const
    {
        return trackSwipe && trackSwipe->channel == channel && trackSwipe->control == control && trackSwipe->pointer == event.source;
    }

    bool PatternGrid::trackSwipeCurrent (const TrackSwipe& swipe) const
    {
        return swipe.source == controller.source() && swipe.epoch == controller.processor.getUiBridge().getDocumentEpoch();
    }

    void PatternGrid::holdTrackSolo()
    {
        if (trackSwipe && trackSwipe->control == TrackControl::power && trackSwipe->clickPending && trackSwipeCurrent (*trackSwipe))
        {
            if (layout.compactOnPhone && !(controller.selectHeld || controller.selectLatched))
                return;
            trackSwipe->clickPending = false;
            controller.toggleSolo (trackSwipe->channel, trackSwipe->extendSolo);
        }
    }

    PatternGrid::TrackControlValue PatternGrid::trackControlValue (const TrackSwipe& swipe, int channel) const
    {
        const auto index = static_cast<size_t> (channel);
        const auto& playback = controller.state.playback;
        if (swipe.control == TrackControl::power)
            return playback.sourceChannelMutes[static_cast<size_t> (swipe.source)][index];

        return playback.channels[index].playbackMode;
    }

    void PatternGrid::updateTrackSwipe (const juce::MouseEvent& event)
    {
        if (!trackSwipeCurrent (*trackSwipe)
            || (trackSwipe->endTrack < 0 && (!trackSwipe->clickPending || event.getDistanceFromDragStart() < 4)))
            return;

        const int channel = trackSwipe->channel;
        const bool power = trackSwipe->control == TrackControl::power;
        if (power)
            ++soloPress;

        const float y = event.getEventRelativeTo (this).position.y;
        const int first = layout.firstTrack;
        const int last = layout.lastVisibleTrack();
        const int anchorTrack = layout.displayTrack (channel);
        const int hitChannel = layout.channelAtY (y);
        const int endTrack = hitChannel >= 0 ? layout.displayTrack (hitChannel) : y < layout.cellsY() ? first : last;
        const int previousEnd = trackSwipe->endTrack;
        if (previousEnd == endTrack)
            return;

        if (trackSwipe->mouseSolo)
        {
            trackSwipe->endTrack = endTrack;
            auto mix = *trackSwipe->mouseSolo;
            for (int track = std::min (anchorTrack, endTrack); track <= std::max (anchorTrack, endTrack); ++track)
                mix.solo.flip (static_cast<size_t> (layout.channelForTrack (track)));
            controller.applyModuleMix (mix);
            return;
        }
        if (trackSwipe->initialSolo)
        {
            if (previousEnd < 0 && endTrack == anchorTrack)
                return;
            trackSwipe->clickPending = false;
            trackSwipe->endTrack = endTrack;
            auto group = *trackSwipe->initialSolo;
            for (int track = juce::jmin (anchorTrack, endTrack); track <= juce::jmax (anchorTrack, endTrack); ++track)
                group.flip (static_cast<size_t> (layout.channelForTrack (track)));
            controller.setSoloChannels (group);
            return;
        }

        if (previousEnd < 0)
        {
            if (endTrack == anchorTrack)
                return;
            trackSwipe->clickPending = false;
            if (power && (trackSwipe->extendSolo || controller.soloedChannels().any()))
                return;
            controller.begin (power ? "Set track power" : "Set track direction");
            if (!trackSwipe || !trackSwipeCurrent (*trackSwipe))
                return;
            for (int ch = 0; ch < layout.channels; ++ch)
                trackSwipe->initialValues[static_cast<size_t> (ch)] = trackControlValue (*trackSwipe, ch);
        }
        trackSwipe->endTrack = endTrack;

        const auto inRange = [anchorTrack] (int track, int end)
        {
            return end >= 0 && track >= juce::jmin (anchorTrack, end) && track <= juce::jmax (anchorTrack, end);
        };
        const auto anchorValue = trackSwipe->initialValues[static_cast<size_t> (channel)];
        const TrackControlValue targetValue = power ? TrackControlValue { !std::get<bool> (anchorValue) }
                                                  : TrackControlValue { nextPlaybackDirection (std::get<PlaybackMode> (anchorValue)) };
        for (int track = first; track <= last && trackSwipe && trackSwipeCurrent (*trackSwipe); ++track)
        {
            const bool inside = inRange (track, endTrack);
            if (inside == inRange (track, previousEnd))
                continue;
            const int trackChannel = layout.channelForTrack (track);
            const auto initial = trackSwipe->initialValues[static_cast<size_t> (trackChannel)];
            if (!inside && initial == targetValue)
                continue;

            const auto value = inside ? targetValue : initial;
            if (trackControlValue (*trackSwipe, trackChannel) == value)
                continue;
            if (power)
                controller.command ("source_channel_mute", { trackSwipe->source + 1, trackChannel + 1, std::get<bool> (value) });
            else
                setDirection (trackChannel, std::get<PlaybackMode> (value));
        }
    }

    void PatternGrid::endTrackSwipe (const juce::MouseEvent& event, const GestureButton& button)
    {
        updateTrackSwipe (event);
        const auto swipe = std::exchange (trackSwipe, std::nullopt);
        if (!swipe)
            return;
        if (swipe->endTrack >= 0)
        {
            if (!swipe->initialSolo)
                controller.commit();
            return;
        }
        if (!swipe->clickPending || !trackSwipeCurrent (*swipe) || !button.getLocalBounds().contains (event.getPosition()))
            return;
        if (swipe->control == TrackControl::power)
        {
            const bool held = event.getDistanceFromDragStart() < 4 && event.getLengthOfMousePress() >= soloHoldMs;
            if (layout.compactOnPhone && (held || swipe->extendSolo))
            {
                if (held && swipe->extendSolo && (controller.selectHeld || controller.selectLatched))
                    controller.toggleSolo (swipe->channel, true);
                return;
            }
            if (swipe->extendSolo || held)
            {
                controller.toggleSolo (swipe->channel, swipe->extendSolo);
                return;
            }
        }
        button.onClick();
    }

    juce::Rectangle<float> PatternGrid::loopHandleBounds (int channel, bool end) const
    {
        const auto loop = controller.loop (channel);
        const int boundary = loop.loopStart + (end ? loop.loopLength : 0);
        if (!layout.stepVisible (boundary - (end ? 1 : 0)))
            return {};
        const auto slot = layout.cell ({ channel, boundary });
        const float x = slot.getX() + (end ? Layout::trackVelocityGutter : -Layout::loopEdgeSpace);
        return { x, slot.getCentreY() - Layout::touchTarget * 0.5f, Layout::loopGripWidth, Layout::touchTarget };
    }
    std::optional<bool> PatternGrid::loopHandleAt (juce::Point<float> point) const
    {
        const int track = layout.channelAtY (point.y);
        if (layout.compact || track < 0 || controller.source() < 0 || overviewLayer (displayLayer()))
            return {};
        if (loopHandleBounds (track, false).contains (point))
            return false;
        if (loopHandleBounds (track, true).contains (point))
            return true;
        return {};
    }

    void PatternGrid::updateCursor()
    {
        using Cursor = juce::MouseCursor;
        if (muteMode)
        {
            setMouseCursor (muteGesture && muteGesture->marquee ? Cursor::CrosshairCursor : Cursor::NormalCursor);
            return;
        }
        switch (drag)
        {
            case Drag::copy:         setMouseCursor (Cursor::CopyingCursor); return;
            case Drag::move:         setMouseCursor (Cursor::UpDownLeftRightResizeCursor); return;
            case Drag::value:        setMouseCursor (Cursor::UpDownResizeCursor); return;
            case Drag::paint:        setMouseCursor (Cursor::NormalCursor); return;
            case Drag::marquee:
            case Drag::soundDraw:
            case Drag::velocityLine: setMouseCursor (Cursor::CrosshairCursor); return;
            case Drag::velocityDraw:
                setMouseCursor (drawingCursor());
                return;
            case Drag::loopStart:
            case Drag::loopEnd:      setMouseCursor (horizontalResizeCursor()); return;
            case Drag::pending:
            case Drag::heldSelection:
            case Drag::none: break;
        }

        if (pointerInGrid && loopHandleAt (hoverPosition))
        {
            setMouseCursor (horizontalResizeCursor());
            return;
        }

        if (pointerInGrid && controller.source() >= 0 && !overviewLayer (displayLayer()) && isCopyMode())
        {
            const auto cell = cellAt (hoverPosition);
            if (cell.valid() && controller.selected.test (static_cast<size_t> (cell.key())))
            {
                setMouseCursor (Cursor::CopyingCursor);
                return;
            }
        }

        setMouseCursor (Cursor::NormalCursor);
    }

    void PatternGrid::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
    {
        const auto laneCell = layout.at (event.position);
        const bool overMod = laneCell.valid() && lockLanes[static_cast<size_t> (laneCell.channel)];
        const bool navigation = !event.mods.isCommandDown() && !event.mods.isShiftDown()
            && (zoomEditing ? wheel.isSmooth : layout.maxFirstTrack() > 0 && (wheel.isSmooth || scrollTracks));
        if (!overMod && !navigation && WheelSteps::adjustment (event, wheel) && !muteMode && isEnabled()
            && !hasActiveGesture() && !gesturePointer && controller.source() >= 0 && !overviewLayer (displayLayer())
            && !loopHandleAt (event.position))
        {
            const auto location = cellAt (event.position);
            if (location.valid() && controller.cell (location).enabled
                && layout.cellArtwork (cellBounds (location)).contains (event.position)
                && canSetPreset ({ location, event.position, controller.source(), controller.state.documentEpoch }))
            {
                const auto layer = displayLayer();
                const bool cycle = layer == Layer::chance && cycleStripContains (location, event.position);
                const bool group = !zoomEditing && controller.selected.count() > 1 && controller.selected.test (static_cast<size_t> (location.key()));
                const int part = controller.splitCount (location) > 1 && (!group || cycle) ? splitIndexAt (location, event.position.x) : -1;
                const int wheelTarget = location.key() * (Constants::maxRoll + 1) + part + 1;
                const int delta = cycle ? wheelSteps.read (event, wheel, 1, wheelTarget)
                                        : wheelSteps.readContinuous (event, wheel, layer == Layer::chance ? 100 : 127, wheelTarget);
                if (delta == 0)
                    return;
                const auto label = cycle ? "Cycle length" : layer == Layer::chance ? "Step probability"
                                    : controller.isControllerTrack (location.channel) ? "Step CC value" : "Step velocity";
                controller.wheelEdit (*this, wheelTarget, label, [&]
                {
                    if (controller.chanceHeld)
                        controller.chanceUsed = true;
                    auto cell = controller.cell (location);
                    const bool cc = controller.isControllerTrack (location.channel);
                    if (cycle)
                    {
                        if (part >= 0)
                        {
                            auto& gate = cell.splitGates[static_cast<size_t> (part)];
                            gate.setCycle (gate.cycle() + delta, gate.cycleMask());
                        }
                        else
                        {
                            cell.cycle = juce::jlimit (1, std::max (8, cell.cycle), cell.cycle + delta);
                            cell.cycleMask = normalizeCycleMask (cell.cycleMask, cell.cycle);
                        }
                    }
                    else if (group)
                    {
                        for (const auto p : controller.selection (true))
                            controller.editCell (p, withInspectorOffset (controller.cell (p), layer, delta, controller.isControllerTrack (p.channel)));
                        return;
                    }
                    else if (part < 0)
                        cell = withValue (cell, layer, cellValue (cell, layer, cc) + delta, cc);
                    else if (layer == Layer::chance)
                    {
                        auto& gate = cell.splitGates[static_cast<size_t> (part)];
                        gate.setProbability (gate.probability() + delta);
                    }
                    else
                        setSplitValue (cell, part, juce::jlimit (cc ? 0 : 1, 127, splitValue (cell, part, cc) + delta), cc);
                    controller.editCell (location, cell);
                });
                return;
            }
        }
        if (viewport != nullptr && viewport->scrollPan (event, wheel))
            return;
        if (layout.maxFirstTrack() > 0 && scrollTracks && std::abs (wheel.deltaY) > 0.0001f)
            scrollTracks (wheel.deltaY < 0 ? 1 : -1);
    }
    juce::Rectangle<float> PatternGrid::cellBounds (Location location) const
    {
        const auto& cell = controller.cell (location);
        const auto bounds = layout.cell (location);
        if (cell.enabled)
            return bounds.withX (hitPosition (location).x).withWidth (bounds.getWidth() * static_cast<float> (displayedSpan (location)));
        return location.valid() && controller.selected.test (static_cast<size_t> (location.key())) ? emptyStepBounds (location) : bounds;
    }
    int PatternGrid::displayedSpan (Location location) const
    {
        const auto& cell = controller.cell (location);
        return cell.enabled && cell.span > 1 && controller.canFitSpan (location, cell.span) ? cell.span : 1;
    }
    Location PatternGrid::coveringSpan (Location location) const
    {
        const auto loop = controller.loop (location.channel);
        for (int step = location.step - 1; step >= loop.loopStart; --step)
        {
            const Location previous { location.channel, step };
            if (controller.cell (previous).enabled)
                return step + displayedSpan (previous) > location.step ? previous : Location {};
        }
        return {};
    }
    int PatternGrid::playbackPositionForCell (Location location) const
    {
        const auto loop = controller.loop (location.channel);
        const int offset = location.step - loop.loopStart;
        if (offset < 0 || offset >= loop.loopLength)
            return location.step;
        const auto mode = controller.state.playback.channels[static_cast<size_t> (location.channel)].playbackMode;
        const int length = juce::jmax (1, loop.loopLength);
        // Keep the editing geometry fixed to the first pass through this channel.
        // Later visits can have a different swing phase for odd loops or ping-pong.
        switch (mode)
        {
            case PlaybackMode::normal: return offset;
            case PlaybackMode::reverse: return length - 1 - offset;
            case PlaybackMode::ping_pong:
                return offset;
            case PlaybackMode::reverse_ping_pong:
                return length - 1 - offset;
        }
        return location.step;
    }
    juce::Point<float> PatternGrid::hitPosition (Location location, int rollIndex) const
    {
        const auto& cell = controller.cell (location);
        const int roll = juce::jlimit (1, Constants::maxRoll, controller.splitCount (location));
        const double part = static_cast<double> (juce::jlimit (0, roll - 1, rollIndex)) / static_cast<double> (roll);
        const int span = displayedSpan (location);
        const double offset = static_cast<double> (cell.nudge) / 100.0 + part * span + (span == 1 ? displayedSwingDelay (location, part) : 0.0);
        return layout.cell (location).getTopLeft().translated (static_cast<float> (offset) * layout.cellWidth(), 0);
    }
    double PatternGrid::displayedSwingDelay (Location location, double part) const
    {
        const auto& playback = controller.state.playback;
        return layout.showSwing ? swingDelayStepsForPosition (playbackPositionForCell (location) + part,
                                                             playback.swing, playback.swingSubdivisionIndex) : 0.0;
    }
    juce::Rectangle<float> PatternGrid::cellPaintBounds (Location location) const
    {
        return cellBounds (location).expanded (selectionGlowExtent);
    }

    juce::Path PatternGrid::makeControllerCurve (int channel) const
    {
        const auto& playback = controller.state.playback;
        const auto loop = controller.loop (channel);
        const auto mode = playback.channels[static_cast<size_t> (channel)].playbackMode;
        const bool reverse = mode == PlaybackMode::reverse || mode == PlaybackMode::reverse_ping_pong;
        const double beatsPerStep = playback.beatsPerStep;
        struct Point
        {
            double beat, endBeat;
            int value, endValue, intervals, order;
        };
        std::vector<Point> points;
        std::optional<Point> outgoing;
        bool previousGlides = false;

        // Preview cycle phase one, using unconditional points for the carry-in
        // from before the first pass. Probability previews a hit if it can fire.
        for (int pass = -1; pass <= 1; ++pass)
        {
            const bool backwards = reverse != (pass != 0 && playbackModeIsPingPong (mode));
            for (int offset = 0; offset < loop.loopLength; ++offset)
            {
                const int step = pass * loop.loopLength + offset;
                Location location { channel, loop.loopStart + (backwards ? loop.loopLength - 1 - offset : offset) };
                if (backwards)
                {
                    if (controller.cell (location).enabled && displayedSpan (location) > 1)
                        continue;
                    if (const auto spanStart = coveringSpan (location); spanStart.valid()
                        && spanStart.step + displayedSpan (spanStart) - 1 == location.step)
                        location = spanStart;
                }
                auto cell = controller.cell (location);
                if (!cell.enabled)
                    continue;
                cell.span = displayedSpan (location);
                for (int part = 0; part < cell.roll; ++part)
                {
                    const auto beat = (step + splitOffsetInSteps (cell, part, step, playback.swing,
                                                                 playback.swingSubdivisionIndex)) * beatsPerStep;
                    const auto value = cell.roll == 1 ? cell.controllerValue() : cell.splitControllerValue (part);
                    const bool guaranteed = cell.controllerPointUnconditional (part);
                    if (outgoing)
                    {
                        if (previousGlides && guaranteed && beat > outgoing->beat)
                        {
                            outgoing->endBeat = beat;
                            outgoing->endValue = value;
                            outgoing->intervals = controllerGlideIntervals (beat - outgoing->beat, outgoing->value, value);
                        }
                        points.push_back (*outgoing);
                        outgoing.reset();
                    }
                    const auto& gate = cell.splitGates[static_cast<size_t> (part)];
                    const bool fires = pass < 0 ? guaranteed
                        : cell.probability > 0 && cycleGateMatches (pass, cell.cycle, cell.cycleMask)
                            && (cell.roll == 1 || (gate.probability() > 0 && (gate.cycleMask() & (1 << (pass % gate.cycle()))) != 0));
                    if (fires)
                        outgoing = Point { beat, beat, value, value, 0, static_cast<int> (points.size()) };
                    previousGlides = cell.ccGlide != 0 && guaranteed;
                }
            }
        }
        if (outgoing)
            points.push_back (*outgoing);
        if (points.empty())
            return {};

        // A nudge can change the order of two onsets. Playback sends the new
        // point at that time and stops any preceding ramp.
        std::sort (points.begin(), points.end(), [] (const auto& a, const auto& b)
        {
            return std::tie (a.beat, a.order) < std::tie (b.beat, b.order);
        });
        juce::Path path;
        std::optional<int> value;
        const auto loopEnd = loop.loopLength * beatsPerStep;
        const auto changeAt = [&] (double beat, int next)
        {
            // Fold the opening change into the initial value and stop the final
            // hold at the loop edge so neither edge shows the wraparound jump.
            if (beat >= loopEnd)
                return;
            if (beat > 0.0)
            {
                const auto x = static_cast<float> (beat);
                if (value)
                {
                    if (path.isEmpty())
                        path.startNewSubPath (0.0f, static_cast<float> (*value));
                    path.lineTo (x, static_cast<float> (*value));
                    path.lineTo (x, static_cast<float> (next));
                }
                else
                    path.startNewSubPath (x, static_cast<float> (next));
            }
            value = next;
        };
        for (size_t i = 0; i < points.size(); ++i)
        {
            const auto& point = points[i];
            changeAt (point.beat, point.value);
            for (int update = 1; update < point.intervals; ++update)
            {
                const auto fraction = static_cast<double> (update) / point.intervals;
                const auto beat = point.beat + (point.endBeat - point.beat) * fraction;
                if (i + 1 < points.size() && beat >= points[i + 1].beat)
                    break;
                changeAt (beat, controllerGlideValue (point.value, point.endValue, fraction));
            }
        }
        if (value)
        {
            if (path.isEmpty())
                path.startNewSubPath (0.0f, static_cast<float> (*value));
            path.lineTo (static_cast<float> (loopEnd), static_cast<float> (*value));
        }
        return path;
    }
    juce::Rectangle<float> PatternGrid::emptyStepBounds (Location location) const
    {
        return layout.cell (location).translated (static_cast<float> (displayedSwingDelay (location)) * layout.cellWidth(), 0.0f);
    }
    void PatternGrid::clearTouchStepPreview()
    {
        if (const auto location = std::exchange (touchStepPreview, {}); location.valid())
            repaint (emptyStepBounds (location).expanded (3.0f).getSmallestIntegerContainer());
    }
    void PatternGrid::cancelTouchStepPress()
    {
        inspectorFlick.reset();
        if (addedTouchStep || drag == Drag::heldSelection)
        {
            cancelGesture();
            return;
        }
        if (std::exchange (touchAddAfterDeselect, std::nullopt))
            stopTimer();
        if (touchStepPreview.valid())
        {
            stopTimer();
            drag = Drag::none;
        }
        cancelPresetHold();
    }
    Location PatternGrid::cellAt (juce::Point<float> point) const
    {
        // Match painted hits first, then swung empty selections, then the beat slot.
        const int channel = layout.channelAtY (point.y);
        if (channel >= 0 && point.x >= layout.gridLeft() && point.x < layout.gridLeft() + layout.gridWidth())
        {
            const auto loop = controller.loop (channel);
            Location emptySelection;
            const bool matchEmptySelection = layout.showSwing && controller.state.playback.swing > 0;
            for (int step = juce::jmin (loop.loopStart + loop.loopLength, layout.firstStep + layout.visibleSteps()) - 1; step >= loop.loopStart; --step)
            {
                const Location location { channel, step };
                if (controller.cell (location).enabled)
                {
                    if ((layout.stepVisible (step) || displayedSpan (location) > 1) && cellBounds (location).contains (point))
                        return location;
                }
                else if (matchEmptySelection && !emptySelection.valid() && layout.stepVisible (step)
                         && controller.selected.test (static_cast<size_t> (location.key()))
                         && cellBounds (location).contains (point) && !coveringSpan (location).valid())
                    emptySelection = location;
            }
            if (emptySelection.valid())
                return emptySelection;
        }
        const auto slot = layout.at (point);
        const auto owner = slot.valid() ? coveringSpan (slot) : Location {};
        return owner.valid() ? owner : slot;
    }
    Layer PatternGrid::displayLayer() const
    {
        if (drag != Drag::none && drag != Drag::heldSelection && drag != Drag::marquee && drag != Drag::move && drag != Drag::copy)
            return dragLayer;
        return controller.inspectorHoverLayer.value_or (controller.chanceHeld
            || controller.optionDown (modifiers) ? Layer::chance : controller.layer);
    }
    bool PatternGrid::isCopyMode() const
    {
        return controller.selected.any() && (touchCopyDrag || (copySelection && !controller.selectHeld) || (controller.keyboardModifiersEnabled && modifiers.isShiftDown()));
    }
    void PatternGrid::modifierKeysChanged (const juce::ModifierKeys& m)
    {
        updateModifiers (m);
        juce::Component::modifierKeysChanged (m);
    }
    void PatternGrid::updateModifiers (const juce::ModifierKeys& m)
    {
        if (modifiers != m)
        {
            const auto previousLayer = displayLayer();
            modifiers = m;
            if (drag == Drag::move || drag == Drag::copy)
                drag = isCopyMode() ? Drag::copy : Drag::move;
            if (hoverEdge && velocityHintAt (hoverPosition) != hoverEdge)
                clearHoverMarker();
            repaint();
            if (displayLayer() != previousLayer && layerChanged)
                layerChanged();
        }
        updateCursor();
    }
    bool PatternGrid::velocityEdgeGestureAllowed (const juce::ModifierKeys& mods) const
    {
        if (zoomEditing)
            return !controller.shiftDown (mods) && !isCopyMode();
        return controller.selected.none() && !controller.shiftDown (mods);
    }
    std::optional<PatternGrid::VelocityEdge> PatternGrid::velocityHintAt (juce::Point<float> point) const
    {
        if (muteMode || controller.source() < 0 || displayLayer() != Layer::velocity || !velocityEdgeGestureAllowed (modifiers)
            || modifiers.isAnyMouseButtonDown() || loopHandleAt (point).has_value())
            return {};
        return velocityEdgeAt (point);
    }
    juce::Point<float> PatternGrid::hoverMarkerPoint() const
    {
        return { velocityEdgeX (*hoverEdge), hoverPosition.y };
    }
    std::optional<PatternGrid::VelocityEdge> PatternGrid::velocityEdgeAt (juce::Point<float> point, bool touch) const
    {
        const int channel = layout.channelAtY (point.y);
        if (channel < 0) return {};
        const bool mod = !muteMode && lockLanes[static_cast<size_t> (channel)] != 0;
        if (!mod)
        {
            if (!layout.hasVelocityLines() && !zoomEditing) return {};
            const auto loop = controller.loop (channel);
            int hits = 0;
            for (int step = loop.loopStart; step < loop.loopStart + loop.loopLength && hits < 2; ++step)
            {
                const auto& cell = controller.cell ({ channel, step });
                if (cell.enabled)
                    hits += controller.splitCount ({ channel, step });
            }
            if (hits < 2) return {};
        }
        const auto track = layout.cell ({ channel, layout.firstStep });
        if (point.y < track.getY() || point.y >= track.getBottom())
            return {};
        const float fraction = layout.cellWidth() < 36.0f ? 0.38f : touch ? 0.30f : 0.25f;
        const float scale = juce::jmax (1.0f, getTransform().mat00);
        const float radius = juce::jmin ((touch ? touchVelocityEdgeHitRadius : velocityEdgeHitRadius) / scale, layout.cellWidth() * fraction);
        return nearestVelocityEdge (channel, point.x, true, radius, touch);
    }
    float PatternGrid::velocityEdgeX (VelocityEdge edge) const
    {
        if (!muteMode && lockLanes[static_cast<size_t> (edge.channel)])
            return layout.cell ({ edge.channel, edge.step }).getX();
        const auto loop = controller.loop (edge.channel);
        const int loopEnd = loop.loopStart + loop.loopLength;
        const Location right { edge.channel, edge.step };
        if (edge.split > 0)
            return splitSegment (layout.cellArtwork (cellBounds (right)), controller.cell (right).roll, edge.split).getX();
        if (right.step >= loop.loopStart && right.step < loopEnd && controller.cell (right).enabled)
        {
            const float x = cellBounds (right).getX();
            return right.step == loop.loopStart ? juce::jlimit (layout.gridLeft(), layout.gridLeft() + layout.gridWidth(), x) : x;
        }
        if (edge.step > loop.loopStart && edge.step <= loopEnd)
        {
            const Location left { edge.channel, edge.step - 1 };
            const auto previous = controller.cell (left).enabled ? left : coveringSpan (left);
            if (previous.valid())
            {
                const float x = cellBounds (previous).getRight();
                return edge.step == loopEnd ? juce::jlimit (layout.gridLeft(), layout.gridLeft() + layout.gridWidth(), x) : x;
            }
        }
        return layout.cell (right).getX();
    }
    bool PatternGrid::isVelocityGutter (VelocityEdge edge, float x) const
    {
        if (edge.split > 0)
            return false;
        const auto loop = controller.loop (edge.channel);
        if (edge.step == loop.loopStart)
            return x < velocityEdgeX (edge);
        if (edge.step == loop.loopStart + loop.loopLength)
            return x > velocityEdgeX (edge);
        return false;
    }
    std::optional<PatternGrid::VelocityEdge> PatternGrid::nearestVelocityEdge (int channel, float x, bool start, float distance, bool touch) const
    {
        const auto loop = controller.loop (channel);
        const int loopEnd = loop.loopStart + loop.loopLength;
        const int first = layout.firstStep;
        const int last = first + layout.visibleSteps();
        const float gridRight = layout.gridLeft() + layout.gridWidth();
        std::optional<VelocityEdge> nearest;
        const auto consider = [&] (VelocityEdge edge, float grabRadius)
        {
            const float edgeX = velocityEdgeX (edge);
            const float delta = std::abs (x - edgeX);
            if (edgeX >= layout.gridLeft() && edgeX <= gridRight && delta < distance && delta < grabRadius)
            {
                nearest = edge;
                distance = delta;
            }
        };
        if (!muteMode && lockLanes[static_cast<size_t> (channel)])
        {
            const auto range = hasMelodicMod (channel) ? LoopRange { 0, layout.steps } : loop;
            for (int step = std::max (first, range.loopStart); step <= std::min (last, range.loopStart + range.loopLength); ++step)
                consider ({ channel, step }, distance);
            return nearest;
        }
        // Later steps paint over earlier steps when two shifted edges coincide.
        for (int step = last; step >= juce::jmin (first, loop.loopStart); --step)
        {
            const Location location { channel, step };
            const bool inLoop = step >= loop.loopStart && step < loopEnd;
            const bool active = inLoop && controller.cell (location).enabled;
            if (step >= first && (!inLoop || !coveringSpan (location).valid()))
            {
                const Location left { channel, step - 1 };
                Location previous;
                if (start && !active && step > loop.loopStart && step <= loopEnd)
                    previous = controller.cell (left).enabled ? left : coveringSpan (left);
                if (!start || active || previous.valid() || isVelocityGutter ({ channel, step }, x))
                {
                    float radius = distance;
                    const bool loopBoundary = step == loop.loopStart || step == loopEnd;
                    if (start && touch && layout.touchTracks && loopBoundary && !isVelocityGutter ({ channel, step }, x))
                        radius = juce::jmin (radius, layout.cellWidth() * 0.32f);
                    const auto hit = active ? location : previous;
                    if (start && hit.valid() && controller.splitCount (hit) > 1)
                    {
                        const auto raw = cellBounds (hit);
                        const auto body = layout.cellArtwork (raw);
                        const float width = body.getWidth() / static_cast<float> (controller.splitCount (hit));
                        radius = juce::jmin (radius, body.getX() - raw.getX() + width * (touch ? 0.3f : 0.25f));
                    }
                    consider ({ channel, step }, radius);
                }
            }
            // On a tablet, a hold at a split divider selects the clip. Dividers still snap line ends.
            if (active && !(start && touch && layout.touchTracks && layout.hasVelocityLines() && !zoomEditing))
            {
                const auto roll = controller.splitCount (location);
                if (roll < 2)
                    continue;
                const auto segment = splitSegment (layout.cellArtwork (cellBounds (location)), roll, 0);
                const float radius = start ? segment.getWidth() * (touch ? 0.3f : 0.25f) : distance;
                for (int split = roll - 1; split > 0; --split)
                    consider ({ channel, step, split }, radius);
            }
        }
        return nearest;
    }
    PatternGrid::VelocityEdge PatternGrid::velocityLineEnd() const
    {
        if (std::abs (current.x - origin.x) * juce::jmax (1.0f, getTransform().mat00) < 4.0f)
            return lineStart;
        return nearestVelocityEdge (anchor.channel, current.x, false, std::numeric_limits<float>::infinity()).value_or (lineStart);
    }
    void PatternGrid::clearHoverMarker()
    {
        hoverMarkerTimer.stopTimer();
        if (std::exchange (hoverEdge, std::nullopt))
        {
            repaint();
        }
    }
    void PatternGrid::mouseEnter (const juce::MouseEvent& e) { mouseMove (e); }
    void PatternGrid::mouseMove (const juce::MouseEvent& e)
    {
        if (!e.source.canHover() || (gesturePointer && *gesturePointer != e.source))
            return;
        if (drag == Drag::velocityDraw)
        {
            pointerInGrid = true;
            hoverPosition = e.position;
            updateCursor();
            return;
        }
        if (presetMenu != nullptr)
            presetMenu->leaveAnchor (e.getPosition());
        const auto previousTrack = pointerInGrid ? layout.channelAtY (hoverPosition.y) : -1;
        const auto previousHandle = pointerInGrid ? loopHandleAt (hoverPosition) : std::nullopt;
        pointerInGrid = true;
        hoverPosition = e.position;
        updateModifiers (e.mods);
        const auto handle = loopHandleAt (hoverPosition);
        if (handle != previousHandle || (handle && previousTrack != layout.channelAtY (hoverPosition.y)))
            repaint();
        if (drag != Drag::none)
        {
            clearHoverMarker();
            return;
        }
        const auto nextHoverEdge = velocityHintAt (e.position);
        if (nextHoverEdge && nextHoverEdge == hoverEdge)
        {
            repaint();
            return;
        }
        clearHoverMarker();
        hoverEdge = nextHoverEdge;
        if (hoverEdge)
        {
            hoverMarkerStarted = juce::Time::getMillisecondCounterHiRes();
            hoverMarkerTimer.startTimerHz (30);
        }
    }
    void PatternGrid::mouseExit (const juce::MouseEvent& e)
    {
        if (!e.source.canHover() || (gesturePointer && *gesturePointer != e.source))
            return;
        if (drag == Drag::velocityDraw)
        {
            velocityDrawPoint.reset();
            repaint();
        }
        if (presetMenu != nullptr)
            presetMenu->leaveAnchor (e.getPosition());
        if (pointerInGrid && loopHandleAt (hoverPosition))
            repaint();
        pointerInGrid = false;
        updateCursor();
        clearHoverMarker();
    }
    void PatternGrid::sync()
    {
        setDescription (muteMode ? "Mute Mode. Click a step or use the arrow keys and Return to toggle its temporary mute."
            : controller.keyboardModifiersEnabled
            ? "Use arrows to move, Return to toggle, and Shift-click or hold to select steps."
            : "Select steps with Select mode or a long press.");
        const auto& p = controller.state.playback;
        const std::pair swing { p.swing, p.swingSubdivisionIndex };
        const bool swingChanged = displayedSwing != swing;
        const bool controllerTimingChanged = !juce::approximatelyEqual (controllerCurveRate, p.beatsPerStep);
        controllerCurveRate = p.beatsPerStep;
        layout.channels = p.channelCount;
        layout.steps = p.stepCount;
        const bool patternChanged = displayedSource != controller.source() || displayedEpoch != controller.state.documentEpoch;
        const auto& selectedLock = controller.lockSelection;
        if (selectedLock.channel >= 0 && (patternChanged || muteMode || controller.selected.any()
            || selectedLock.channel >= layout.channels || lockLanes[static_cast<size_t> (selectedLock.channel)] != selectedLock.lane + 1
            || p.channels[static_cast<size_t> (selectedLock.channel)].sound.enabled == selectedLock.melodic
            || (selectedLock.melodic && !hasMelodicMod (selectedLock.channel))))
            controller.lockSelection = {};
        const bool layoutChanged = laidOut.has_value() && laidOut->first != layout;
        if (performanceMutes.documentEpoch != controller.state.documentEpoch)
        {
            lockLanes = {};
            tuneScales = {};
            performanceMutes = {};
            performanceMutes.documentEpoch = controller.state.documentEpoch;
        }
        if (cyclePreviewVisible && (patternChanged || layoutChanged || controller.selected.none()))
            clearCyclePreview();
        if (patternChanged || layoutChanged)
        {
            muteGesture.reset();
            liveSweep.reset();
            updateVelocityAnchorPulse (true);
            velocityTapTimer.stopTimer();
            velocityTap.reset();
            cancelTouchStepPress();
            cyclePress.reset();
            if (const auto split = std::exchange (splitPress, std::nullopt); split && split->scrubbing)
                controller.cancel();
        }
        if (drag == Drag::soundDraw && (selectedLock.channel < 0 || patternChanged || layoutChanged || !controller.editing()))
            cancelGesture();
        // Follow may turn the page between strokes without ending the Draw session.
        bool followed = false;
        if (layoutChanged && drawCanFollow())
        {
            auto previous = laidOut->first;
            previous.firstStep = layout.firstStep;
            followed = previous == layout;
            if (followed)
            {
                anchor.step = layout.firstStep;
                velocityDrawTouchTap = false;
            }
        }
        if (drag == Drag::velocityDraw && (patternChanged || (layoutChanged && !followed) || !controller.editing()))
            finishVelocityDrawing();
        if (presetMenu != nullptr)
            presetMenu->refresh();
        if (patternChanged)
        {
            lastHandleClick.reset();
            displayedSource = controller.source();
            displayedEpoch = controller.state.documentEpoch;
            trackSwipe.reset();
            for (auto& track : tracks)
                track.clearFlash.cancel();
        }
        if (hoverEdge && velocityHintAt (hoverPosition) != hoverEdge)
            clearHoverMarker();
        const auto splitCycle = controller.selectedSplitCycle();
        // Quarter-note triplets land on a beat every three steps, spanning two beats.
        const int beatStride = Layout::beatAccentStride (p.beatsPerStep);
        bool fullPaint = displayedFirstStep != layout.firstStep || displayedSteps != layout.steps || displayedLayer != displayLayer() || displayedColors != controller.drumColors
                               || displayedGraphicalValues != controller.graphicalCellValues || displayedBeatStride != beatStride
                               || displayedSelection.any() != controller.selected.any() || displayedSplitCycle != splitCycle
                               || !laidOut.has_value() || laidOut->first != layout || swingChanged
                               || displayedMuteMode != muteMode || (muteMode && patternChanged);
        displayedMuteMode = muteMode;
        displayedSplitCycle = splitCycle;
        displayedSwing = swing;
        displayedBeatStride = beatStride;
        displayedSteps = layout.steps;
        displayedFirstStep = layout.firstStep;
        displayedLayer = displayLayer();
        displayedColors = controller.drumColors;
        displayedGraphicalValues = controller.graphicalCellValues;
        const auto solo = controller.soloedChannels();
        for (int ch = 0; ch < Constants::maxChannels; ++ch)
        {
            auto& r = tracks[static_cast<size_t> (ch)];
            const auto& channel = p.channels[static_cast<size_t> (ch)];
            const bool visible = layout.channelVisible (ch);
            auto& lane = lockLanes[static_cast<size_t> (ch)];
            const bool synth = hasMelodicMod (ch);
            const bool soundLane = (channel.sound.enabled || synth) && controller.source() >= 0;
            if (!soundLane || lane > static_cast<int> (MelodicRack::lanesFor (synth).size())) lane = 0;
            // Route header taps to the grid so they switch tracks without editing the controls.
            const bool drawing = drag == Drag::velocityDraw;
            for (auto* control : std::array<juce::Component*, 5> { &r.label, &r.note, &r.more, &r.direction, &r.mute })
            {
                control->setInterceptsMouseClicks (!drawing, !drawing);
                control->setAlpha (drawing && ch != anchor.channel ? 0.15f : 1.0f);
            }
            for (auto* button : std::array<juce::TextButton*, 3> { &r.clear, &r.direction, &r.mute })
            {
                button->setVisible (visible && !muteMode && (button != &r.clear || !drawing)
                                    && (!layout.phoneTrackControls || layout.canChoosePatternLayout() || button != &r.direction)
                                    && (!(layout.usesTouchInspector() || soundLane) || button != &r.clear));
                button->setEnabled (!muteMode && controller.source() >= 0);
            }
            r.laneMenu.setVisible (visible && soundLane && !muteMode && !drawing);
            r.draw.setVisible (visible && !soundLane && layout.usesTouchInspector() && !muteMode && !drawing);
            r.draw.setEnabled (controller.source() >= 0);
            r.label.setVisible (visible);
            r.label.setEnabled (!muteMode && (p.deviceActive || channel.controller));
            r.note.setEnabled (!muteMode);
            r.more.setEnabled (!muteMode);
            r.label.allowColourPickerHold = layout.touchTracks || layout.compactOnPhone;
            r.label.setTooltip (channel.controller ? "Edit CC track settings."
                : "Tap to trigger this track. Right-click or hold to choose its color.");
            updateTrackControlColours (ch);
            r.note.setVisible (visible && !layout.compact && !muteMode);
            r.more.setVisible (visible && layout.compact && !muteMode);
            r.note.setTitle ((channel.sound.enabled ? juce::String (channel.soundName()) + " sound track "
                                                   : channel.controller ? "MIDI CC track " : "MIDI note channel ") + juce::String (ch + 1));
            r.note.setSoundName (channel.sound.enabled ? channel.shortSoundName() : "");
            r.note.setValue (channel.controller ? channel.ccNumber : channel.note);
            const int ccMode = channel.controller ? 1 + static_cast<int> (channel.playbackMode) : 0;
            if (displayedCcModes[static_cast<size_t> (ch)] != ccMode)
            {
                displayedCcModes[static_cast<size_t> (ch)] = ccMode;
                r.draw.setTooltip (channel.controller ? "Draw CC values" : "Draw velocity");
                r.note.setStackedCcLabel (channel.controller);

                r.label.setTitle ((channel.controller ? "Edit CC track " : "Play track ") + juce::String (ch + 1));
                r.note.repaint();
                fullPaint = true;
            }
            const auto lanes = MelodicRack::lanesFor (synth);
            const auto label = lane ? juce::String (lanes[static_cast<size_t> (lane - 1)].label) : juce::String();
            const auto src = static_cast<size_t> (controller.source());
            const bool hasLocks = soundLane && (!p.sourceSettings[src].lines[synth ? Constants::maxChannels : static_cast<size_t> (ch)].empty() || (synth
                ? std::ranges::any_of (p.sourceSettings[src].melodicLocks, [] (const auto& locks) { return locks != SoundLocks {}; })
                : std::ranges::any_of (p.sources[src][static_cast<size_t> (ch)], [] (const Cell& cell) { return cell.soundLocks != DrumLocks {}; })));
            if (std::exchange (r.laneMenu.hasLocks, hasLocks) != hasLocks) r.laneMenu.repaint();
            r.laneMenu.setButtonText (label.substring (0, 3));
            r.laneMenu.setTooltip (lane ? label + " - Change parameter, draw or return to steps" : "Choose a Mod lane");
            r.laneMenu.setBounds (r.clear.getBounds());
            const auto action = lane ? "Draw " + label : channel.controller ? juce::String ("Draw CC values") : juce::String ("Draw velocity");
            r.draw.setTitle (action + " track " + juce::String (ch + 1));
            r.draw.setTooltip (action);
            r.more.getProperties().set ("gridToolbarAction", layout.phoneTrackControls && !channel.controller);
            if (r.more.getProperties().set ("trackCcNumber", layout.phoneTrackControls && channel.controller))
                r.more.repaint();
            if (layout.phoneTrackControls)
                r.more.setButtonText (channel.sound.enabled ? channel.shortSoundName() : channel.controller ? "CC " + juce::String (channel.ccNumber) : r.note.format (channel.note));
            else
                r.more.setButtonText (channel.sound.enabled ? channel.shortSoundName() : channel.controller ? "CC" : "...");
            if (displayedNames != controller.noteNames)
                r.note.repaint();
            r.direction.showDirection (channel.playbackMode);
            if (layout.canChoosePatternLayout()) r.direction.setTooltip ("Loop / Play");
            const auto range = controller.loop (ch);
            const auto index = static_cast<size_t> (ch);
            const bool hasSource = controller.source() >= 0;
            const auto sourceIndex = static_cast<size_t> (juce::jmax (0, controller.source()));
            const auto& mix = performanceMutes.mix[sourceIndex];
            const bool off = hasSource && p.sourceChannelMutes[sourceIndex][index];
            const bool muted = off || mix.suppressed (index);
            for (auto* button : { &r.liveMute, &r.liveSolo })
            {
                button->setVisible (visible && muteMode);
                button->setEnabled (hasSource);
            }
            r.liveMute.setToggleState (mix.muted[index], juce::dontSendNotification);
            r.liveSolo.setToggleState (mix.solo[index], juce::dontSendNotification);
            if (displayedLoopStart[index] != range.loopStart || displayedLoopLength[index] != range.loopLength
                || displayedMutes[index] != muted)
                repaint (layout.cell ({ ch, 0 }).withX (layout.gridLeft()).withWidth (layout.gridWidth())
                             .expanded (Layout::loopEdgeSpace + 2.0f, selectionGlowExtent).getSmallestIntegerContainer());
            displayedLoopStart[index] = range.loopStart;
            displayedLoopLength[index] = range.loopLength;
            displayedMutes[index] = muted;
            r.mute.setToggleState (controller.source() >= 0 && !muted, juce::dontSendNotification);
            if (r.mute.getProperties().set ("soloActive", solo.test (index)))
            {
                r.mute.repaint();
            }
            const juce::String muteTip = solo.any() ? "Click to exit solo." : "Click to toggle this track. Drag to set a range and drag back to shrink it.";
            r.mute.setTooltip (muteTip + (layout.compactOnPhone ? juce::String (" With Select active, hold power to add or remove this track from solo.")
                : juce::String (" Hold to solo.") + (layout.usesTouchInspector() ? " Hold Select while tapping to add or remove this track from the solo group."
                   : controller.keyboardModifiersEnabled ? " Shift-drag to add or remove tracks from the solo group." : "")));
        }
        for (int ch = 0; ch < Constants::maxChannels; ++ch)
        {
            auto& curve = controllerCurves[static_cast<size_t> (ch)];
            const auto range = controller.loop (ch);
            const auto& channel = p.channels[static_cast<size_t> (ch)];
            const int mode = channel.controller && controller.source() >= 0 ? 1 + static_cast<int> (channel.playbackMode) : 0;
            bool curveChanged = curve.loop != range || curve.mode != mode || patternChanged || swingChanged || controllerTimingChanged;
            for (int step = 0; step < Constants::maxSteps; ++step)
            {
                const Location location { ch, step };
                auto& accessible = accessibleCells[static_cast<size_t> (location.key())];
                const auto& value = controller.cell (location);
                const auto index = static_cast<size_t> (location.key());
                const auto paintBounds = cellPaintBounds (location);
                if (displayedCells[index] != value || displayedSelection[index] != controller.selected[index] || swingChanged || displayedPaintBounds[index] != paintBounds)
                {
                    repaint (layout.cell (location).getUnion (displayedPaintBounds[index]).getUnion (paintBounds).getSmallestIntegerContainer());
                    accessible.setBounds (cellBounds (location).toNearestInt());
                }
                displayedPaintBounds[index] = paintBounds;
                const int ccMode = displayedCcModes[static_cast<size_t> (ch)];
                const bool mutedStep = muteMode && controller.source() >= 0
                    && performanceMutes.patterns[static_cast<size_t> (controller.source())].test (index);
                if (displayedCells[index] != value || fullPaint || (muteMode && accessible.getToggleState() != mutedStep))
                    accessible.setDescription (accessibleDescription (value, ccMode != 0)
                                               + (mutedStep ? ". Temporarily muted" : ""));
                if (mode != 0 && displayedCells[index] != value)
                    curveChanged = true;
                displayedCells[index] = value;
                accessible.setVisible (layout.channelVisible (ch) && !coveringSpan (location).valid()
                    && step < layout.firstStep + layout.visibleSteps() && step + displayedSpan (location) > layout.firstStep);
                accessible.setEnabled (controller.source() >= 0 && step >= range.loopStart && step < range.loopStart + range.loopLength
                                       && (!muteMode || value.enabled));
                accessible.setToggleState (muteMode ? mutedStep : value.enabled, juce::dontSendNotification);
            }
            if (curveChanged && (mode != 0 || curve.mode != 0))
            {
                curve = { mode != 0 ? makeControllerCurve (ch) : juce::Path {}, range, mode };
                repaint (layout.cell ({ ch, layout.firstStep }).withWidth (layout.gridWidth()).expanded (2.0f).getSmallestIntegerContainer());
            }
        }
        updateCursor();
        displayedSelection = controller.selected;
        displayedNames = controller.noteNames;
        if (laidOut != std::pair { layout, getLocalBounds() })
            resized();
        if (fullPaint)
            repaint();
    }
    void PatternGrid::resized()
    {
        laidOut = { layout, getLocalBounds() };
        for (int ch = 0; ch < Constants::maxChannels; ++ch)
            for (int step = 0; step < Constants::maxSteps; ++step)
            {
                const Location location { ch, step };
                accessibleCells[static_cast<size_t> (location.key())].setBounds (cellBounds (location).toNearestInt());
            }
        const int gridRight = juce::roundToInt (layout.gridLeft() + layout.gridWidth());
        const int clearOffset = layout.trackClearOffset() - layout.trackGridOffset();
        const bool squareClear = !layout.compact && layout.maxFirstTrack() == 0;
        for (int ch = 0; ch < Constants::maxChannels; ++ch)
        {
            auto& r = tracks[static_cast<size_t> (ch)];
            r.clear.getProperties().set ("squareTrackClear", squareClear);
            const auto cell = layout.cell ({ ch, 0 });
            if (layout.compact)
            {
                const int y = juce::roundToInt (cell.getY());
                const int height = juce::roundToInt (layout.trackHeight());
                if (layout.phoneTrackControls)
                {
                    const int width = layout.trackButtonSide();
                    const int side = juce::jmin (width, height - 2);
                    const int buttonY = y + (height - side) / 2;
                    r.label.setBounds (0, y, width - 3, height);
                    r.more.setBounds (width - 1, buttonY, side, side);
                    const int directionWidth = layout.canChoosePatternLayout() ? width + 2 : 0;
                    r.direction.setBounds (2 * width + 1, buttonY, side, side);
                    r.mute.setBounds (2 * (width + 2) + directionWidth, buttonY, side, side);
                }
                else
                {
                    r.label.setBounds (0, y, 30, height);
                    r.more.setBounds (32, y, 16, height);
                    r.direction.setBounds (50, y, 16, height);
                    r.mute.setBounds (68, y, 16, height);
                }
                auto live = r.more.getBounds().getUnion (r.mute.getBounds());
                r.liveMute.setBounds (live.removeFromLeft ((live.getWidth() - 2) / 2));
                r.liveSolo.setBounds (live.withTrimmedLeft (2));
                r.clear.setBounds (gridRight + Layout::compactTrackClearLeadingGap + clearOffset, y, Layout::compactTrackClearWidth, height);
                r.draw.setBounds (r.clear.getBounds());
                r.laneMenu.setBounds (r.clear.getBounds());
                continue;
            }
            const int height = juce::roundToInt (layout.trackHeight());
            const int y = juce::roundToInt (cell.getCentreY()) - height / 2;
            r.label.setBounds (0, y, 48, height);
            constexpr int controlsLeft = 50;
            constexpr int gap = 2;
            const int controlsRight = juce::roundToInt (layout.gridLeft()) - layout.trackGridOffset() - Layout::loopEdgeSpace - 10;
            juce::Rectangle<int> controls (controlsLeft, y, controlsRight - controlsLeft, height);
            const std::array<juce::Component*, 3> buttons { &r.note, &r.direction, &r.mute };
            for (size_t i = 0; i < buttons.size(); ++i)
            {
                const int remaining = static_cast<int> (buttons.size() - i);
                buttons[i]->setBounds (controls.removeFromLeft ((controls.getWidth() - (remaining - 1) * gap) / remaining));
                controls.removeFromLeft (gap);
            }
            auto live = r.note.getBounds().getUnion (r.mute.getBounds());
            const int pairWidth = 2 * (Layout::touchTarget + 2) + gap;
            live = live.withSizeKeepingCentre (std::min (live.getWidth(), pairWidth), height);
            r.liveMute.setBounds (live.removeFromLeft ((live.getWidth() - gap) / 2));
            r.liveSolo.setBounds (live.withTrimmedLeft (gap));
            r.note.valueFontSize = 16;
            const int clearLaneStart = gridRight + Layout::loopEdgeSpace;
            const int gapBeforeClear = squareClear ? std::max (0, getWidth() - clearLaneStart - Layout::trackClearWidth) / 2 : 0;
            r.clear.setBounds (clearLaneStart + gapBeforeClear, y, Layout::trackClearWidth, height);
            r.draw.setBounds (r.clear.getBounds());
            r.laneMenu.setBounds (r.clear.getBounds());
        }
    }
    void PatternGrid::prepareProbabilityLabels (float size)
    {
        if (std::abs (probabilityFontSize - size) < 0.001f)
            return;
        probabilityFontSize = size;
        const auto labelFont = font (size, true);
        const float digitWidth = juce::GlyphArrangement::getStringWidth (labelFont, "0");
        const float percentWidth = juce::GlyphArrangement::getStringWidth (labelFont, "%");
        probabilityBaseline = (labelFont.getAscent() - labelFont.getDescent()) * 0.5f;
        // Gantari has proportional numerals and no tabular-number feature.
        // Cache equal-width digit slots so matching digit counts keep % aligned.
        const auto prepare = [&] (ProbabilityLabel& label, const juce::String& number)
        {
            label.width = static_cast<float> (number.length()) * digitWidth + percentWidth;
            label.glyphs.clear();
            label.glyphs.addLineOfText (labelFont, number + "%", 0.0f, 0.0f);
            for (int i = 0; i < label.glyphs.getNumGlyphs(); ++i)
            {
                auto& glyph = label.glyphs.getGlyph (i);
                const float slot = static_cast<float> (i) * digitWidth;
                const float inset = i < number.length() ? (digitWidth - glyph.getBounds().getWidth()) * 0.5f : 0.0f;
                glyph.moveBy (slot + inset - glyph.getLeft(), 0.0f);
            }
        };
        for (int value = 0; value <= 100; ++value)
            prepare (probabilityLabels[static_cast<size_t> (value)], juce::String (value));
        for (int value = -100; value <= 100; ++value)
            prepare (nudgeLabels[static_cast<size_t> (value + 100)], (value > 0 ? "+" : "") + juce::String (value));
    }
    void PatternGrid::setCyclePreviewPressed (bool pressed)
    {
        if (!pressed)
        {
            if (cyclePreviewVisible)
                cyclePreviewTimer.startTimer (cyclePreviewLingerMs);
            return;
        }
        if (!isVisible() || layout.showsGridCycleStrip())
            return;

        cyclePreviewTimer.stopTimer();
        if (!std::exchange (cyclePreviewVisible, true))
            repaint();
    }

    void PatternGrid::clearCyclePreview()
    {
        cyclePreviewTimer.stopTimer();
        if (std::exchange (cyclePreviewVisible, false))
            repaint();
    }

    void PatternGrid::paint (juce::Graphics& g)
    {
        static constexpr Cell newStep { .enabled = true };
        const auto gridBackdrop = gridBackdropColour();
        const auto loopTint = Palette::accent.withAlpha (0.05f);
        g.fillAll (gridBackdrop);
        const auto layer = cyclePreviewVisible ? Layer::chance : visibleGridLayer (displayLayer());
        const float scaledOutline = 1.0f / juce::jmax (1.0f, getTransform().mat00);
        const float scaledGlow = std::sqrt (scaledOutline);
        const float headingY = layout.cellsY() - 18.0f;
        if (layout.compact && overviewLayer (layer))
        {
            const auto name = layer == Layer::nudge ? "Nudge" : "Split";
            const float y = layout.phoneTrackControls ? headingY : layout.cellsY() - 32.0f;
            text (g, juce::String (name) + " / overview", { 16.0f, y, layout.gridLeft() - 24.0f, layout.phoneTrackControls ? 16.0f : 22.0f }, 12, Palette::accent, true, juce::Justification::centredLeft);
        }
        const auto referenceCell = layout.cellArtwork (layout.cell ({ 0, layout.firstStep }));
        const float valueSize = juce::jmin (18.0f, referenceCell.getWidth() * 0.38f, referenceCell.getHeight() * 0.5f);
        const bool hasSelection = controller.selected.any();
        const bool movingSelection = drag == Drag::move && target.valid();
        const bool draggingSelection = movingSelection || (drag == Drag::copy && target.valid());
        constexpr float moveSourceOpacity = 0.12f;
        const auto selectedSplit = layer == Layer::chance ? controller.selectedSplitCycle() : std::nullopt;
        const bool graphicalValues = controller.graphicalCellValues;
        const bool showCycleStrip = layout.showsGridCycleStrip();
        const auto chanceTrackTint = Palette::shadeBackground (juce::Colour (0xff101212)).withAlpha (0.92f);
        if (!graphicalValues && (layer == Layer::chance || layer == Layer::nudge))
            prepareProbabilityLabels (valueSize * 0.78f);
        const auto paintCycle = [&] (juce::Rectangle<float> strip, int cycle, int mask, juce::Colour foreground, bool split)
        {
            if (split && strip.getWidth() < 2.0f * static_cast<float> (cycle))
            {
                const float active = static_cast<float> (std::popcount (static_cast<unsigned int> (mask))) / static_cast<float> (cycle);
                g.setColour (chanceTrackTint.interpolatedWith (foreground, active));
                g.fillRect (strip);
            }
            else
                paintCycleStrip (g, strip, cycle, mask, foreground, chanceTrackTint);
        };
        const auto paintChance = [&] (juce::Rectangle<float> r, int probability, int cycle, int mask, juce::Colour foreground, float pulse, bool split)
        {
            probability = juce::jlimit (0, 100, probability);
            const auto& label = probabilityLabels[static_cast<size_t> (probability)];
            auto track = probabilityTrack (r, split, showCycleStrip);
            auto strip = cycleStripBounds (r);
            float labelY = r.getCentreY() - (showCycleStrip ? r.getHeight() * chanceCycleHeightIncrease * 0.5f + 3.0f : 0.0f);
            if (cyclePreviewVisible)
            {
                // Reserve two-thirds of the available height for Probability above Cycle.
                auto content = r.reduced (0.0f, juce::jmin (3.0f, r.getHeight() * 0.10f));
                const float gap = juce::jmin (2.0f, content.getHeight() * 0.10f);
                const auto upper = content.removeFromTop ((content.getHeight() - gap) * (2.0f / 3.0f));
                track = track.withY (upper.getY()).withHeight (upper.getHeight());
                strip = content.withTrimmedTop (gap).reduced (3.0f, 0.0f);
                labelY = upper.getCentreY();
            }
            if (graphicalValues || (split && label.width + 4.0f > r.getWidth()))
            {
                if (!track.isEmpty())
                {
                    const float level = static_cast<float> (probability) / 100.0f;
                    const float fillY = track.getBottom() - track.getHeight() * level;
                    g.setColour (chanceTrackTint);
                    g.fillRoundedRectangle (track, 2);
                    const juce::Graphics::ScopedSaveState faderClip (g);
                    juce::Path clip;
                    clip.addRoundedRectangle (track, 2);
                    g.reduceClipRegion (clip);
                    g.setColour (foreground);
                    if (level > 0.0f)
                        g.fillRect (track.withTop (fillY));
                    g.setColour (Palette::text.withAlpha (0.3f + 0.7f * pulse));
                    const float handleY = juce::jlimit (track.getY(), juce::jmax (track.getY(), track.getBottom() - 1.0f), fillY - 0.5f);
                    g.fillRect (track.getX(), handleY, track.getWidth(), 1.0f);
                    paintInsetEdge (g, track);
                }
            }
            else
            {
                g.setColour (Palette::app);
                label.glyphs.draw (g, juce::AffineTransform::translation (r.getCentreX() - label.width * 0.5f,
                                         labelY + probabilityBaseline));
            }
            if (showCycleStrip || cyclePreviewVisible)
            {
                if (split && r.getWidth() < 24.0f)
                    strip = strip.withX (r.getX() + r.getWidth() * 0.15f).withWidth (r.getWidth() * 0.70f);
                paintCycle (strip, cycle, mask, foreground, split);
            }
        };
        const auto paintHit = [&] (const Cell& cell, juce::Rectangle<float> r, juce::Colour colour, int span, float pulse, float slotX, bool cc)
        {
            if (!cc && pulse > 0.0f)
            {
                const auto glow = colour.interpolatedWith (juce::Colours::white, 0.45f);
                g.setColour (glow.withAlpha (0.20f * pulse));
                g.drawRoundedRectangle (r, 5.0f, 2.0f * playbackGlowExtent);
                g.setColour (glow.withAlpha (0.32f * pulse));
                g.drawRoundedRectangle (r, 5.0f, 4.5f);
                g.setColour (glow.withAlpha (0.85f * pulse));
                g.drawRoundedRectangle (r.expanded (0.6f), 5.6f, 1.4f);
            }
            const auto& c = cell;
            const int baseValue = cellValue (c, Layer::velocity, cc);
            const bool ccValues = cc && layer == Layer::velocity;
            if (ccValues)
                colour = colour.interpolatedWith (Palette::app, 0.60f);
            const auto valueColour = ccValues ? Palette::text : Palette::app;
            const auto light = colour.brighter (0.1f);
            paintGridHitFill (g, r, colour, layer == Layer::velocity && (!cc || graphicalValues) ? baseValue : 127);
            const bool spanned = span > 1;
            if (c.roll > 1 && (spanned || !overviewLayer (layer) || layer == Layer::roll))
            {
                juce::Graphics::ScopedSaveState rollClip (g);
                juce::Path clip;
                clip.addRoundedRectangle (r, 5);
                g.reduceClipRegion (clip);
                const bool useSlot = spanned && layer != Layer::chance && layer != Layer::velocity;
                const float rollStart = useSlot ? slotX : r.getX();
                const float rollWidth = useSlot ? layout.cellWidth() * static_cast<float> (span) : r.getWidth();
                const auto rollBoundary = [=] (int part)
                {
                    return rollStart + rollWidth * static_cast<float> (part) / static_cast<float> (c.roll);
                };
                for (int part = 0; part < c.roll; ++part)
                {
                    const float x = part == 0 ? r.getX() : rollBoundary (part);
                    const float end = part + 1 == c.roll ? r.getRight() : rollBoundary (part + 1);
                    const int value = splitValue (c, part, cc);
                    if (layer == Layer::velocity && (!cc || graphicalValues) && value != baseValue)
                        paintGridHitFill (g, r.withX (x).withWidth (end - x), colour, value, 0.0f);
                    if (part % 2 == 1)
                    {
                        g.setColour (Palette::app.withAlpha (0.14f));
                        if (end > x)
                            g.fillRect (x, r.getY(), end - x, r.getHeight());
                    }
                    if (part > 0)
                    {
                        g.setColour (Palette::text.withAlpha (spanned ? 0.35f : 0.18f));
                        g.fillRect (x - 0.375f, r.getY(), 0.75f, r.getHeight());
                    }
                }
            }
            // Each emitted hit retriggers a fast, colour-preserving pulse over the entire body.
            if (pulse > 0.0f)
            {
                const auto flash = colour.brighter (0.5f);
                const auto backgroundFlash = flash.withAlpha (0.9775f * pulse * pulse);
                g.setColour (backgroundFlash);
                if (layer == Layer::velocity && graphicalValues)
                {
                    // Let the unlit background lead the flash; the velocity fill follows more gently.
                    const auto foregroundFlash = flash.withAlpha (0.4f * pulse * pulse);
                    const double shade = 1.0 - baseValue / 127.0;
                    const double edge = juce::jmin (1.0, shade + 0.5 / juce::jmax (1.0, static_cast<double> (r.getHeight())));
                    juce::ColourGradient velocityFlash (foregroundFlash, r.getTopLeft(), foregroundFlash, r.getBottomLeft(), false);
                    if (shade > 0.0)
                    {
                        velocityFlash.clearColours();
                        velocityFlash.addColour (0.0, backgroundFlash);
                        velocityFlash.addColour (shade, backgroundFlash);
                        velocityFlash.addColour (edge, foregroundFlash);
                        velocityFlash.addColour (1.0, foregroundFlash);
                    }
                    g.setGradientFill (velocityFlash);
                }
                g.fillRoundedRectangle (r, 5);
            }
            paintGridHitEdge (g, r, colour);
            if (layer == Layer::chance)
            {
                // Keep the hit visible above the inset graphics without flashing the labels.
                const auto foregroundPulse = 0.9f * pulse * pulse;
                const auto foreground = light.interpolatedWith (Palette::text, foregroundPulse);
                if (c.roll == 1)
                    paintChance (r, c.probability, c.cycle, c.cycleMask, foreground, foregroundPulse, false);
                else
                    for (int part = 0; part < c.roll; ++part)
                    {
                        const auto& gate = c.splitGates[static_cast<size_t> (part)];
                        paintChance (splitSegment (r, c.roll, part), gate.probability(), gate.cycle(), gate.cycleMask(), foreground, foregroundPulse, true);
                    }
            }
            else if (layer == Layer::roll)
            {
                if (!graphicalValues)
                    text (g, juce::String (c.roll), r, valueSize, valueColour);
            }
            else if (layer == Layer::nudge)
            {
                if (!graphicalValues)
                {
                    const auto& label = nudgeLabels[static_cast<size_t> (juce::jlimit (-100, 100, c.nudge) + 100)];
                    g.setColour (valueColour);
                    label.glyphs.draw (g, juce::AffineTransform::translation (r.getCentreX() - label.width * 0.5f,
                                             r.getCentreY() - 3.0f + probabilityBaseline));
                }
                const auto bar = r.withY (r.getY() + r.getHeight() * 0.8f - 3.0f).withHeight (r.getHeight() * 0.14f + 3.0f).reduced (4, 0);
                g.setColour (valueColour.withMultipliedAlpha (0.18f));
                g.fillRoundedRectangle (bar, 1);
                const float end = bar.getCentreX() + bar.getWidth() * 0.5f * static_cast<float> (c.nudge) / 100.0f;
                g.setColour (valueColour.withMultipliedAlpha (0.8f));
                g.fillRect (juce::jmin (bar.getCentreX(), end), bar.getY(), juce::jmax (1.0f, std::abs (end - bar.getCentreX())), bar.getHeight());
                g.fillRect (bar.getCentreX() - 0.5f, bar.getY(), 1.0f, bar.getHeight());
            }
            else if (!graphicalValues)
            {
                for (int part = 0; part < c.roll; ++part)
                {
                    const auto segment = splitSegment (r, c.roll, part);
                    const float size = valueSize * 0.9f;
                    if (c.roll == 1 || segment.getWidth() >= 2.0f * size)
                        text (g, juce::String (c.roll == 1 ? baseValue : splitValue (c, part, cc)), segment.translated (0, 2), size, valueColour, true);
                }
            }
        };
        const auto paintSelectionFrame = [&] (juce::Rectangle<float> frame, int channel, bool muted, bool active)
        {
            frame = frame.expanded (0.65f * scaledOutline);
            const float corner = juce::jmin (5.65f, frame.getWidth() * 0.5f);
            const juce::Graphics::ScopedSaveState selectionClip (g);
            g.reduceClipRegion (juce::Rectangle<float> (layout.gridLeft(), frame.getY() - selectionGlowExtent, layout.gridWidth(), frame.getHeight() + selectionGlowExtent * 2).getSmallestIntegerContainer());
            juce::Path outline;
            outline.addRoundedRectangle (frame, corner);
            {
                const float glowAlpha = (muted ? 0.20f : 0.92f) * (active ? 1.0f : 0.5f) * scaledGlow;
                selectionGlow.setColor (Palette::channel (channel, controller.drumColors).brighter (0.3f).withAlpha (glowAlpha), 0);
                selectionGlow.setColor (Palette::text.withAlpha (0.55f * scaledGlow), 1);
                // Keep the cell interior clear while drawing the outer halo.
                const juce::Graphics::ScopedSaveState glowClip (g);
                juce::Path exterior;
                exterior.setUsingNonZeroWinding (false);
                exterior.addRectangle (frame.expanded (selectionGlowExtent));
                exterior.addRoundedRectangle (frame.reduced (0.6f), corner - 0.6f);
                g.reduceClipRegion (exterior);
                selectionGlow.render (g, outline);
            }
            const float outlineAlpha = std::lerp (muted ? 0.16f : 0.34f, muted ? 0.40f : 0.90f, active ? 1.0f : 0.5f);
            g.setColour (Palette::text.withAlpha (outlineAlpha));
            g.drawRoundedRectangle (frame, corner, scaledOutline);
        };
        const auto paintSelection = [&] (int ch, LoopRange range, bool muted)
        {
            for (int step = range.loopStart; step < juce::jmin (range.loopStart + range.loopLength, layout.firstStep + layout.visibleSteps()); ++step)
            {
                const Location pos { ch, step };
                if ((step < layout.firstStep && displayedSpan (pos) == 1)
                    || !controller.selected.test (static_cast<size_t> (pos.key()))
                    || !g.clipRegionIntersects (cellPaintBounds (pos).getSmallestIntegerContainer()))
                    continue;
                auto frame = layout.cellArtwork (cellBounds (pos));
                if (selectedSplit && selectedSplit->location == pos)
                    frame = splitSegment (frame, controller.cell (pos).roll, selectedSplit->index);
                paintSelectionFrame (frame, ch, muted, drag == Drag::marquee);
            }
        };
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const int headerStride = layout.compact && layout.visibleStepPages() > 1 && layout.cellWidth() < 18.0f ? 4 : 1;
        for (int step = layout.firstStep; step < layout.firstStep + layout.visibleSteps(); step += headerStride)
        {
            auto r = layout.cell ({ 0, step });
            r.setY (headingY);
            r.setHeight (16.0f);
            if (headerStride > 1)
                r = r.withSizeKeepingCentre (r.getWidth() * static_cast<float> (headerStride), r.getHeight());
            text (g, juce::String (step + 1), r, layout.compact ? 10.0f : 12.0f, step + 1 == controller.playingStep ? Palette::accent : Palette::muted);
        }
        for (int ch = 0; ch < layout.channels; ++ch)
        {
            const auto range = controller.loop (ch);
            if (!layout.channelVisible (ch))
                continue;
            const int source = controller.source();
            const auto& channel = controller.state.playback.channels[static_cast<size_t> (ch)];
            const bool muted = displayedMutes[static_cast<size_t> (ch)];
            bool ghostTrack = false;
            if (movingSelection)
                for (int step = range.loopStart; step < juce::jmin (range.loopStart + range.loopLength, layout.firstStep + layout.visibleSteps()) && !ghostTrack; ++step)
                    ghostTrack = controller.selected.test (static_cast<size_t> (Location { ch, step }.key()));
            auto first = layout.cell ({ ch, range.loopStart });
            auto brace = first.withWidth (static_cast<float> (range.loopLength) * layout.cellWidth()).expanded (0, 1);
            brace = brace.getIntersection ({ layout.gridLeft(), brace.getY(), layout.gridWidth(), brace.getHeight() });
            std::array<juce::Rectangle<float>, 2> grips;
            if (!layout.compact && !brace.isEmpty())
            {
                grips = { loopHandleBounds (ch, false), loopHandleBounds (ch, true) };
                if (!grips.front().isEmpty())
                    brace.setLeft (grips.front().getX());
                if (!grips.back().isEmpty())
                    brace.setRight (grips.back().getRight());
                brace = brace.withSizeKeepingCentre (brace.getWidth(), layout.trackHeight());
            }
            g.setColour (loopTint);
            g.fillRoundedRectangle (brace, 6);
            // Lay down all beat slots before drawing shifted hits over them.
            for (int pass = 0; pass < (ghostTrack ? 3 : 2); ++pass)
            {
                const juce::Graphics::ScopedSaveState trackClip (g);
                const bool drawHits = pass != 0;
                const bool ghostPass = ghostTrack && pass == 1;
                const bool fade = ghostPass || (drawHits && muted);
                if (fade)
                {
                    const auto hitArea = brace.withX (layout.gridLeft()).withWidth (layout.gridWidth()).expanded (0.0f, 3.0f);
                    if (!g.reduceClipRegion (hitArea.getSmallestIntegerContainer()))
                        continue;
                    g.beginTransparencyLayer ((ghostPass ? moveSourceOpacity : 1.0f) * (muted ? 0.16f : 1.0f));
                }
                for (int step = drawHits ? range.loopStart : layout.firstStep; step < layout.firstStep + layout.visibleSteps(); ++step)
                {
                    if (step < range.loopStart || step >= range.loopStart + range.loopLength)
                        continue;
                    const Location pos { ch, step };
                    const auto& cell = controller.cell (pos);
                    const bool selected = controller.selected.test (static_cast<size_t> (pos.key()));
                    const bool preview = pos == touchStepPreview && !cell.enabled;
                    if (drawHits && ((!cell.enabled && !preview) || (step < layout.firstStep && displayedSpan (pos) == 1)
                                     || (ghostTrack && selected != ghostPass)))
                        continue;
                    const auto slot = !drawHits ? layout.cell (pos) : preview ? emptyStepBounds (pos) : cellBounds (pos);
                    const auto cellArea = slot.expanded (playbackGlowExtent).getSmallestIntegerContainer();
                    if (!g.clipRegionIntersects (cellArea))
                        continue;
                    const auto& c = preview ? newStep : cell;
                    const auto r = layout.cellArtwork (slot);
                    const juce::Graphics::ScopedSaveState cellClip (g);
                    g.reduceClipRegion (juce::Rectangle<float> (layout.gridLeft(), r.getY() - playbackGlowExtent,
                                                               layout.gridWidth(), r.getHeight() + 2.0f * playbackGlowExtent).getSmallestIntegerContainer());
                    auto colour = Palette::channel (ch, controller.drumColors);
                    if (drawHits && muteMode && source >= 0
                        && performanceMutes.patterns[static_cast<size_t> (source)].test (static_cast<size_t> (pos.key())))
                    {
                        const float inset = juce::jmin (r.getWidth(), r.getHeight()) * 0.3f;
                        const auto mark = r.withSizeKeepingCentre (inset, inset);
                        paintGridHitFill (g, r, gridBackdrop.interpolatedWith (colour, 0.17f), 127);
                        g.setColour (colour.withAlpha (0.68f));
                        g.drawLine ({ mark.getBottomLeft(), mark.getTopRight() }, 1.4f * scaledOutline);
                        continue;
                    }
                    if (c.enabled && hasSelection && !selected)
                        colour = colour.withMultipliedSaturation (0.65f).interpolatedWith (Palette::app, 0.6f);
                    const float pulse = muted ? 0.0f : hitPulse (controller, ch, step, now);
                    if (drawHits)
                        paintHit (c, r, colour, displayedSpan (pos), pulse, slot.getX(), channel.controller);
                    else
                        paintGridSlot (g, r, gridBackdrop, step % displayedBeatStride == 0);
                    if (drawHits && c.noteGlide && controller.canSlide (ch))
                    {
                        const float size = std::min ({ 11.0f, r.getWidth() * 0.32f, r.getHeight() * 0.32f });
                        const auto start = r.getTopLeft().translated (4, 4 + size);
                        const auto end = start.translated (size, -size);
                        g.setColour (juce::Colours::black.withAlpha (0.75f));
                        g.drawArrow ({ start, end }, 3.5f, 7, 5);
                        g.setColour (juce::Colours::white);
                        g.drawArrow ({ start, end }, 1.5f, 4, 3);
                    }
                }
                if (fade)
                    g.endTransparencyLayer();
            }
            if (channel.controller && layer == Layer::velocity && source >= 0)
            {
                const auto& curve = controllerCurves[static_cast<size_t> (ch)].path;
                const juce::Graphics::ScopedSaveState ccClip (g);
                const auto loopBounds = first.withWidth (static_cast<float> (range.loopLength) * layout.cellWidth());
                const auto clip = loopBounds.getIntersection (loopBounds.withX (layout.gridLeft()).withWidth (layout.gridWidth()));
                if (!curve.isEmpty() && g.reduceClipRegion (clip.getSmallestIntegerContainer()))
                {
                    const auto body = layout.cellArtwork (first).reduced (0.0f, 3.0f);
                    const bool reverse = channel.playbackMode == PlaybackMode::reverse || channel.playbackMode == PlaybackMode::reverse_ping_pong;
                    const auto pixelsPerBeat = layout.cellWidth() / static_cast<float> (controller.state.playback.beatsPerStep);
                    const auto transform = juce::AffineTransform::scale (reverse ? -pixelsPerBeat : pixelsPerBeat, -body.getHeight() / 127.0f)
                        .translated (reverse ? loopBounds.getRight() : loopBounds.getX(), body.getBottom());
                    g.setColour (Palette::channel (ch, controller.drumColors).withAlpha (muted ? 0.25f : 1.0f));
                    g.strokePath (curve, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved), transform);
                }
            }
            if (!draggingSelection && hasSelection)
                paintSelection (ch, range, muted);
            // Keep the loop boundary and handles above the cells.
            if (trackOutlinesVisible)
            {
                const bool drawingVelocity = drag == Drag::velocityDraw && anchor.channel == ch;
                g.setColour (drawingVelocity ? Palette::channel (ch, controller.drumColors).withAlpha (0.9f)
                                            : juce::Colours::white.withAlpha (0.084f));
                const auto outline = drawingVelocity ? brace.withTop (first.getY() + 0.75f).withBottom (first.getBottom() - 0.75f) : brace;
                g.drawRoundedRectangle (outline, 6, (drawingVelocity ? 1.5f : 1.0f) * scaledOutline);
            }
            if (!layout.compact)
            {
                for (const bool end : { false, true })
                {
                    const auto bounds = grips[static_cast<size_t> (end)];
                    if (bounds.isEmpty())
                        continue;
                    const auto handleDrag = end ? Drag::loopEnd : Drag::loopStart;
                    const bool highlighted = (drag == handleDrag && anchor.channel == ch)
                        || (drag == Drag::none && pointerInGrid && layout.channelAtY (hoverPosition.y) == ch
                            && loopHandleAt (hoverPosition) == end);
                    paintLengthGrip (g, bounds.withSizeKeepingCentre (bounds.getWidth(), brace.getHeight() - 6),
                                     highlighted ? Palette::accent : Palette::text, 1.0f, Palette::accent);
                }
            }
        }
        if (drag == Drag::marquee)
        {
            auto r = juce::Rectangle<float> (origin, current);
            g.setColour (Palette::accent.withAlpha (0.1f));
            g.fillRect (r);
            g.setColour (Palette::accent);
            g.drawRect (r, 1);
        }
        if (muteGesture && muteGesture->marquee)
        {
            const juce::Rectangle<float> area (muteGesture->start, muteGesture->end);
            g.setColour (Palette::accent.withAlpha (0.12f));
            g.fillRect (area);
            g.setColour (Palette::accent);
            g.drawRect (area, scaledOutline);
        }
        if ((drag == Drag::move || drag == Drag::copy) && target.valid())
        {
            const juce::Graphics::ScopedSaveState previewClip (g);
            g.reduceClipRegion (juce::Rectangle<float> (layout.gridLeft(), 0.0f, layout.gridWidth(), static_cast<float> (getHeight())).getSmallestIntegerContainer());
            for (auto p : controller.selection())
            {
                const Location destination { wrap (target.channel + p.channel - anchor.channel, layout.channels),
                                             wrap (target.step + p.step - anchor.step, layout.steps) };
                if (!layout.channelVisible (destination.channel) || !layout.stepVisible (destination.step))
                    continue;

                const auto& cell = controller.cell (p);
                auto slot = cell.enabled ? layout.cell (destination) : emptyStepBounds (destination);
                const bool cc = controller.isControllerTrack (destination.channel);
                const auto span = displayedSpan (p);
                if (cell.enabled)
                {
                    const auto offset = static_cast<float> (cell.nudge / 100.0 + (span == 1 ? displayedSwingDelay (destination) : 0.0));
                    slot.translate (offset * layout.cellWidth(), 0.0f);
                    slot.setWidth (slot.getWidth() * static_cast<float> (span));
                }
                const auto body = layout.cellArtwork (slot);
                if (cell.enabled)
                    paintHit (cell, body, Palette::channel (destination.channel, controller.drumColors), span, 0.0f, slot.getX(), cc);
                else
                    paintGridSlot (g, body, gridBackdrop, destination.step % displayedBeatStride == 0);

                const auto frame = selectedSplit && selectedSplit->location == p ? splitSegment (body, cell.roll, selectedSplit->index) : body;
                paintSelectionFrame (frame, destination.channel, !cell.enabled, true);
            }
        }
        if (presetMenu != nullptr)
            presetMenu->paintAnchor (g);
    }
    bool PatternGrid::hasMelodicMod (int channel) const
    {
        return juce::isPositiveAndBelow (channel, layout.channels) && controller.canSlide (channel);
    }

    void PatternGrid::openSoundDrawing (int ch, int lane)
    {
        if (hasActiveGesture() || controller.editing() || muteMode || controller.source() < 0
            || !juce::isPositiveAndBelow (ch, layout.channels) || lane <= 0) return;
        showSoundLane (ch, lane);
        if (lockLanes[static_cast<size_t> (ch)] == lane)
            beginVelocityDrawing (ch);
    }

    void PatternGrid::showSoundLane (int channel, int lane)
    {
        if (!juce::isPositiveAndBelow (channel, layout.channels) || lane < 0 || lane > static_cast<int> (MelodicRack::lanesFor (hasMelodicMod (channel)).size())
            || muteMode || controller.source() < 0 || hasActiveGesture() || controller.editing()) return;
        const auto& track = controller.state.playback.channels[static_cast<size_t> (channel)];
        if (!track.sound.enabled && !hasMelodicMod (channel)) return;
        controller.lockSelection = {};
        lockLanes[static_cast<size_t> (channel)] = lane;
        controller.notify();
        sync();
        repaint();
    }

    void PatternGrid::showTuneScales (int ch)
    {
        const auto idx = static_cast<size_t> (ch);
        choicePanel.reset ("Draw Tune  /  Sample root C", Palette::channel (ch, controller.drumColors));
        int count = 0;
        for (size_t i = 1; i < factoryScales.size(); ++i)
        {
            if (factoryScales[i].fixed) continue;
            choicePanel.add (static_cast<int> (i + 1), factoryScales[i].label, tuneScales[idx] == i);
            ++count;
        }
        choicePanel.add (1, "Chromatic", tuneScales[idx] == 0);
        choicePanel.open (*this, modButtonBounds (static_cast<int> (TrackSound::lanes.size()) + 1).toNearestInt(), 2, (count + 1) / 2,
            [this, ch, idx, epoch = controller.state.documentEpoch, source = controller.source()](int id)
            {
                if (!id || epoch != controller.state.documentEpoch || source != controller.source() || muteMode
                    || drag != Drag::velocityDraw || anchor.channel != ch || lockLanes[idx] != 2
                    || !controller.state.playback.channels[idx].sound.enabled) return;
                tuneScales[idx] = static_cast<size_t> (id - 1);
                repaint();
            }, count);
    }

    uint8_t PatternGrid::encodeDrawValue (const TrackSound::Lane& lane, bool synth, float value) const
    {
        const auto scale = tuneScales[static_cast<size_t> (anchor.channel)];
        if (!synth && lane.control == TrackSound::tune && scale)
            return lane.encode (snapTune (value, factoryScales[scale].pitches));
        return lane.encode (juce::roundToInt (value));
    }

    // UI lane IDs are one-based. Zero clears all parameters in this pattern.
    void PatternGrid::clearMod (int ch, int lane)
    {
        const int source = controller.source();
        if (source < 0 || controller.editing() || muteMode) return;
        controller.begin (lane ? "Clear Mod parameter" : "Clear all Mod");
        const int channel = hasMelodicMod (ch) ? Constants::maxChannels : ch;
        if (!lane) controller.command ("mod_line", { source, channel, -1, false, nlohmann::json::array() });
        if (hasMelodicMod (ch))
        {
            auto edits = nlohmann::json::array();
            const auto& locks = controller.state.playback.sourceSettings[static_cast<size_t> (source)].melodicLocks;
            for (size_t step = 0; step < locks.size(); ++step)
                for (size_t i = 0; i < locks[step].size(); ++i)
                    if ((!lane || lane == static_cast<int> (i + 1)) && locks[step][i])
                        edits.push_back ({ source, step, i, 0 });
            if (!edits.empty()) controller.command ("melodic_locks", edits);
        }
        else
        {
            for (int step = 0; step < Constants::maxSteps; ++step)
            {
                auto cell = controller.cell ({ ch, step });
                if (lane) cell.soundLocks.write (static_cast<size_t> (lane - 1), 0);
                else cell.soundLocks = {};
                controller.editCell ({ ch, step }, cell);
            }
        }
        controller.commit();
    }

    void PatternGrid::showLockMenu (int ch)
    {
        const auto idx = static_cast<size_t> (ch);
        auto& button = tracks[idx].laneMenu;
        const auto& state = controller.state.playback;
        const bool synth = !state.channels[idx].sound.enabled;
        if ((synth && !hasMelodicMod (ch)) || controller.source() < 0) return;
        const auto lanes = MelodicRack::lanesFor (synth);
        choicePanel.reset (synth ? juce::String ("Melodic  /  Shared Mod") : "Track " + juce::String (ch + 1) + " Mod",
                           synth ? Palette::accent : button.findColour (juce::TextButton::textColourOnId));
        const auto src = static_cast<size_t> (controller.source());
        const auto& row = state.sources[src][idx];
        // Group the synth macros together without moving the stored lane IDs.
        constexpr std::array<size_t, MelodicRack::lanes.size()> synthOrder {
            1, 0, 11, 7, 18,   // Material, Tone, Motion, Width, Glide
            12, 13, 14, 2,     // ADSR
            15, 16, 3, 17, 9,  // Spectrum X/Y, Filter, Res, Env
            4, 5, 6, 10, 8     // Drive, Reverb, Delay, Sync, Level
        };
        constexpr std::array<size_t, TrackSound::lanes.size()> drumOrder { 0, 1, 2, 3, 11, 9, 4, 5, 6, 10, 7, 8 };
        for (const size_t i : synth ? std::span<const size_t> (synthOrder) : std::span<const size_t> (drumOrder))
        {
            if (i >= lanes.size()) continue;
            const bool used = synth ? std::ranges::any_of (state.sourceSettings[src].melodicLocks, [i] (const auto& locks) { return locks[i] != 0; })
                                    : std::ranges::any_of (row, [i] (const Cell& cell) { return cell.soundLocks[i] != 0; });
            const int id = static_cast<int> (i + 1);
            choicePanel.add (id, lanes[i].label, false, used || state.sourceSettings[src].line (synth ? Constants::maxChannels : idx, i));
        }
        // Velocity belongs to this track's hits, even when the synth Mod lanes are shared.
        choicePanel.add (21, "Velocity");
        choicePanel.add (23, "Clear steps");
        choicePanel.add (22, "Clear all mod");
        if (layout.phoneTrackControls) choicePanel.add (25, "Loop / Play");
        choicePanel.open (button, button.getLocalBounds(), 4, static_cast<int> ((lanes.size() + 4) / 4),
            [this, ch, idx, synth, epoch = controller.state.documentEpoch, source = controller.source()](int id)
            {
                if (!id || epoch != controller.state.documentEpoch || source != controller.source() || muteMode || controller.editing()
                    || controller.state.playback.channels[idx].sound.enabled == synth
                    || lockLanes[idx] != 0 || (synth && !hasMelodicMod (ch))) return;
                if (id == 25 && openTrackPlayback) return openTrackPlayback (ch);
                if (id == 23)
                {
                    controller.begin ("Clear steps");
                    for (int step = 0; step < Constants::maxSteps; ++step)
                    {
                        Cell empty {};
                        empty.soundLocks = controller.cell ({ ch, step }).soundLocks;
                        controller.editCell ({ ch, step }, empty);
                    }
                    controller.commit();
                }
                else if (id == 22)
                    clearMod (ch, 0);
                else
                {
                    if (hasActiveGesture()) return;
                    if (id == 21) beginVelocityDrawing (ch);
                    else openSoundDrawing (ch, id);
                    return;
                }
                sync();
                repaint();
            }, static_cast<int> (lanes.size()) + 1);
    }

    void PatternGrid::paintLocks (juce::Graphics& g, int ch, juce::Rectangle<float> area)
    {
        const auto laneIndex = static_cast<size_t> (lockLanes[static_cast<size_t> (ch)] - 1);
        const auto& state = controller.state.playback;
        const bool synth = !state.channels[static_cast<size_t> (ch)].sound.enabled;
        const auto lane = synth ? MelodicRack::lanes[laneIndex] : state.channels[static_cast<size_t> (ch)].sound.laneFor (laneIndex);
        const auto colour = synth ? Palette::accent : Palette::channel (ch, controller.drumColors);
        g.setColour (gridBackdropColour());
        g.fillRect (area);
        const bool drawingLine = lineMode && drag == Drag::velocityDraw;
        const bool drawTune = !synth && lane.control == TrackSound::tune && drag == Drag::velocityDraw;
        if (drawTune)
        {
            const auto& pitches = factoryScales[tuneScales[static_cast<size_t> (ch)]].pitches;
            for (int pitch = lane.low; pitch <= lane.high; ++pitch)
            {
                const int note = (pitch - lane.low) % 12;
                if (std::ranges::find (pitches, note) == pitches.end()) continue;
                const float fraction = static_cast<float> (pitch - lane.low) / static_cast<float> (lane.high - lane.low);
                const float y = area.getBottom() - 5 - fraction * (area.getHeight() - 7);
                g.setColour (colour.withAlpha (note == 0 ? 0.36f : 0.10f));
                g.drawHorizontalLine (juce::roundToInt (y), area.getX(), area.getRight());
            }
        }
        const auto range = synth ? LoopRange { 0, state.stepCount } : controller.loop (ch);
        const auto now = juce::Time::getMillisecondCounterHiRes();
        for (int step = range.loopStart; step < range.loopStart + range.loopLength; ++step)
        {
            if (!layout.stepVisible (step)) continue;
            const auto& cell = controller.cell ({ ch, step });
            const auto box = area.withX (layout.cell ({ ch, step }).getX()).withWidth (layout.cellWidth()).reduced (1, 2);
            const float pulse = hitPulse (controller, ch, step, now);
            g.setColour (colour.withAlpha ((cell.enabled ? 0.21f : 0.07f) + 0.55f * pulse));
            g.fillRoundedRectangle (box, 3);
            if (cell.enabled)
            {
                const float radius = 2 + 4 * pulse;
                g.setColour (colour.interpolatedWith (juce::Colours::white, pulse));
                g.fillEllipse (box.getCentreX() - radius, box.getY() + 2, 2 * radius, 2 * radius);
            }
            const auto& locks = synth ? state.sourceSettings[static_cast<size_t> (controller.source())].melodicLocks[static_cast<size_t> (step)] : cell.soundLocks;
            if (drawingLine) continue;
            if (const auto code = locks[laneIndex])
            {
                const int value = std::min (lane.high, lane.decode (code));
                const float fraction = static_cast<float> (value - lane.low) / static_cast<float> (lane.high - lane.low);
                const auto bar = box.withTop (box.getBottom() - 3 - fraction * (box.getHeight() - 3));
                g.setColour (colour.withAlpha (0.55f));
                g.fillRoundedRectangle (bar, 2);
                g.setColour (colour);
                g.fillRect (bar.withHeight (2));
                if (drawTune && (!controller.graphicalCellValues || (velocityDrawPoint && box.contains (velocityDrawPoint->withY (box.getCentreY())))))
                {
                    const auto label = box.withHeight (20).withY (bar.getY() > box.getCentreY() ? box.getY() + 8 : box.getBottom() - 23);
                    text (g, juce::MidiMessage::getMidiNoteName (60 + value, true, true, 4), label, 16, Palette::text, true);
                }
                else if (!controller.graphicalCellValues)
                {
                    const auto label = lane.control == TrackSound::glideTime
                        ? juce::String (juce::roundToInt (MelodicPatch::glideMs (value))) + " ms"
                        : juce::String (value + (lane.control == TrackSound::sample ? 1 : 0));
                    text (g, label, box, 14, Palette::text, true);
                }
            }
        }
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (area.getSmallestIntegerContainer());
        if (drawingLine) return paintModLine (g, colour);
        const auto& selection = controller.lockSelection;
        const auto point = [&] (int step, int code)
        {
            const float fraction = static_cast<float> (std::min (lane.high - lane.low, code - 1)) / static_cast<float> (lane.high - lane.low);
            return juce::Point<float> { layout.cell ({ ch, step }).getX() + 1, area.getBottom() - 5 - fraction * (area.getHeight() - 7) };
        };
        const auto& settings = state.sourceSettings[static_cast<size_t> (controller.source())];
        const auto mode = settings.playbackModes[static_cast<size_t> (ch)];
        // The flag belongs to the destination. Trace back to its previous point.
        const int direction = !synth && (mode == PlaybackMode::reverse || mode == PlaybackMode::reverse_ping_pong) ? 1 : -1;
        const auto lockAt = [&] (int step) -> SoundLocks
        {
            return synth ? settings.melodicLocks[static_cast<size_t> (step)] : controller.cell ({ ch, step }).soundLocks;
        };
        for (int step = range.loopStart; step < range.loopStart + range.loopLength; ++step)
        {
            const auto& locks = lockAt (step);
            if (!locks[laneIndex]) continue;
            if (selection.channel == ch && selection.steps[static_cast<size_t> (step)])
            {
                g.setColour (Palette::text);
                g.drawRoundedRectangle (area.withX (layout.cell ({ ch, step }).getX()).withWidth (layout.cellWidth()).reduced (2, 3), 3, 1.5f);
            }
            if (!locks.glides (laneIndex)) continue;
            g.setColour (colour);
            const auto start = point (step, locks[laneIndex]);
            g.fillEllipse (start.x - 2, start.y - 2, 5, 5);
            for (int d = 1; d < range.loopLength; ++d)
            {
                const int previous = range.loopStart + wrap (step + direction * d - range.loopStart, range.loopLength);
                if (const auto code = lockAt (previous)[laneIndex])
                {
                    const auto end = point (step + direction * d, code);
                    const auto left = layout.cell ({ ch, range.loopStart }).getX();
                    const float width = layout.cellWidth() * range.loopLength;
                    juce::Graphics::ScopedSaveState segment (g);
                    g.reduceClipRegion (area.withX (left).withWidth (width).getSmallestIntegerContainer());
                    g.drawLine ({ start, end }, 2);
                    if (previous != step + direction * d)
                        g.drawLine ({ start.translated (-direction * width, 0), end.translated (-direction * width, 0) }, 2);
                    break;
                }
            }
        }
    }

    size_t PatternGrid::lineChannel() const
    {
        return static_cast<size_t> (hasMelodicMod (anchor.channel) ? Constants::maxChannels : anchor.channel);
    }

    juce::Rectangle<float> PatternGrid::lineGraph() const
    {
        const auto range = hasMelodicMod (anchor.channel) ? LoopRange { 0, controller.state.playback.stepCount } : controller.loop (anchor.channel);
        return velocityDrawingBounds().withX (layout.cell ({ anchor.channel, range.loopStart }).getX())
            .withWidth (layout.cellWidth() * static_cast<float> (range.loopLength)).reduced (6, 10);
    }

    ModLine PatternGrid::currentLine (bool convert) const
    {
        const int ch = anchor.channel;
        const auto channel = static_cast<size_t> (ch);
        const auto index = static_cast<size_t> (lockLanes[channel] - 1);
        const auto& state = controller.state.playback;
        const auto& pattern = state.sourceSettings[static_cast<size_t> (controller.source())];
        if (!convert)
            if (const auto* stored = pattern.line (lineChannel(), index)) return *stored;
        const bool synth = hasMelodicMod (ch);
        const auto& sound = state.channels[channel].sound;
        const auto& patch = sound.current();
        const std::array base { patch.sampleIndex, patch.semitones, patch.decayAmount, patch.tone, patch.saturation, sound.room,
                                sound.echo, sound.balance, sound.level, patch.filterEnvelope, sound.sync, juce::roundToInt (sound.resonancePercent()) };
        const int resting = synth ? state.melodic.patch.values[MelodicRack::controls[index]] : base[index];
        const auto lane = synth ? MelodicRack::lanes[index] : sound.laneFor (index);
        const auto range = synth ? LoopRange { 0, state.stepCount } : controller.loop (ch);
        ModLine line { index, true, { { 0, lane.encode (resting) } } };
        if (convert)
            for (int i = 0; i < range.loopLength; ++i)
            {
                const auto step = static_cast<size_t> (range.loopStart + i);
                const auto code = synth ? pattern.melodicLocks[step][index] : controller.cell ({ ch, static_cast<int> (step) }).soundLocks[index];
                if (!code) continue;
                if (!i) line.nodes.front().code = code;
                else line.nodes.push_back ({ i * ModLine::extent / range.loopLength, code });
            }
        line.nodes.push_back ({ ModLine::extent, line.nodes.back().code });
        return line;
    }

    void PatternGrid::writeLine (const ModLine& line)
    {
        if (!controller.editing() || displayedSource < 0 || displayedSource != controller.source()
            || displayedEpoch != controller.state.documentEpoch) return;
        auto nodes = nlohmann::json::array();
        for (const auto& n : line.nodes) nodes.push_back ({ n.x, n.code, n.bend });
        controller.command ("mod_line", { displayedSource, lineChannel(), line.lane, line.active, std::move (nodes) });
        repaint();
    }

    void PatternGrid::setLineMode (bool enabled, bool convert)
    {
        if (controller.source() < 0 || !lockLanes[static_cast<size_t> (anchor.channel)] || (enabled == lineMode && !convert)) return;
        auto line = currentLine (convert);
        lineMode = line.active = enabled;
        writeLine (line);
    }

    void PatternGrid::paintModLine (juce::Graphics& g, juce::Colour ink)
    {
        const auto graph = lineGraph();
        if (graph.isEmpty()) return;
        const auto line = currentLine();
        const auto lane = MelodicRack::lanesFor (hasMelodicMod (anchor.channel))[line.lane];
        const int maximum = lane.high - lane.low + 1;
        const auto point = [&] (float x)
        {
            return graph.getRelativePoint (x / ModLine::extent, 1.0f - (line.sample (x, maximum) - 1) / static_cast<float> (maximum - 1));
        };
        juce::Path path;
        path.startNewSubPath (point (0));
        for (size_t i = 1; i < line.nodes.size(); ++i)
        {
            const auto& a = line.nodes[i - 1];
            const int count = a.bend ? 48 : 1;
            for (int j = 1; j <= count; ++j)
                path.lineTo (point (std::lerp (static_cast<float> (a.x), static_cast<float> (line.nodes[i].x), static_cast<float> (j) / static_cast<float> (count))));
        }
        g.setColour (ink);
        g.strokePath (path, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved));
        path.lineTo (graph.getBottomRight());
        path.lineTo (graph.getBottomLeft());
        path.closeSubPath();
        g.setColour (ink.withAlpha (0.11f));
        g.fillPath (path);
        for (size_t i = 0; i < line.nodes.size(); ++i)
        {
            const auto centre = point (static_cast<float> (line.nodes[i].x));
            const bool held = linePress && !linePress->segment && linePress->index == i;
            const float size = held ? 15.0f : 11.0f;
            auto circle = juce::Rectangle<float> (size, size).withCentre (centre);
            g.setColour (Palette::app);
            g.fillEllipse (circle);
            g.setColour (held ? Palette::white : ink);
            g.drawEllipse (circle, 2.5f);
            if (held)
            {
                const int value = lane.low + line.nodes[i].code - 1;
                const auto label = lane.control == TrackSound::glideTime ? juce::String (juce::roundToInt (MelodicPatch::glideMs (value))) + " ms"
                    : juce::String (value + (lane.control == TrackSound::sample ? 1 : 0));
                const auto box = circle.withSizeKeepingCentre (80, 24).translated (0, centre.y < graph.getCentreY() ? 24.0f : -24.0f)
                    .constrainedWithin (velocityDrawingBounds());
                g.setColour (Palette::shell);
                g.fillRoundedRectangle (box, 5);
                text (g, label, box, 15, Palette::text, true);
            }
        }
    }

    void PatternGrid::drawModLine()
    {
        auto& selection = controller.lockSelection;
        if (!controller.editing() || selection.channel != anchor.channel || selection.lane < 0) return;
        const auto index = static_cast<size_t> (selection.lane);
        const auto lane = selection.melodic ? MelodicRack::lanes[index] : controller.state.playback.channels[static_cast<size_t> (anchor.channel)].sound.laneFor (index);
        const auto area = layout.cell (anchor);
        const auto value = [&] (float y)
        {
            const float fraction = std::clamp ((area.getBottom() - y - 3) / std::max (1.0f, area.getHeight() - 6), 0.0f, 1.0f);
            return static_cast<float> (lane.low) + fraction * static_cast<float> (lane.high - lane.low);
        };
        const int end = velocityLineEnd().step;
        const int direction = end >= lineStart.step ? 1 : -1;
        const int count = std::abs (end - lineStart.step);
        auto next = initialMod; // Retracting the line restores the original lane, including empty steps.
        selection.steps.reset();
        for (int i = 0; i < count; ++i)
        {
            const auto step = static_cast<size_t> (lineStart.step + (direction < 0 ? -1 : 0) + i * direction);
            const float t = count == 1 ? 1.0f : static_cast<float> (i) / static_cast<float> (count - 1);
            next[step] = encodeDrawValue (lane, selection.melodic, std::lerp (value (origin.y), value (current.y), t));
            selection.steps.set (step);
        }
        auto edits = nlohmann::json::array();
        for (int i = 0; i < layout.steps; ++i)
        {
            const auto code = next[static_cast<size_t> (i)];
            if (code == controller.selectedLocks (i)[index]) continue;
            if (selection.melodic)
                edits.push_back ({ controller.source(), i, index, code });
            else
            {
                const Location pos { anchor.channel, i };
                auto cell = controller.cell (pos);
                cell.soundLocks.write (index, code);
                controller.editCell (pos, cell);
            }
        }
        if (!edits.empty()) controller.command ("melodic_locks", edits);
        controller.flush();
        controller.notify();
        repaint();
    }

    PatternGrid::LineHit PatternGrid::hitLine (const ModLine& line, juce::Point<float> point, float hit) const
    {
        const auto graph = lineGraph();
        const auto& nodes = line.nodes;
        const auto lane = MelodicRack::lanesFor (hasMelodicMod (anchor.channel))[line.lane];
        const int range = lane.high - lane.low;
        const int x = std::clamp (juce::roundToInt ((point.x - graph.getX()) * ModLine::extent / graph.getWidth()), 0, ModLine::extent);
        const auto y = [&] (float code) { return graph.getBottom() - graph.getHeight() * (code - 1) / static_cast<float> (range); };
        size_t index = nodes.size();
        float nearest = hit;
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            const juce::Point<float> centre { graph.getX() + graph.getWidth() * static_cast<float> (nodes[i].x) / ModLine::extent, y (static_cast<float> (nodes[i].code)) };
            if (const float d = point.getDistanceFrom (centre); d <= nearest)
            {
                nearest = d;
                index = i;
            }
        }
        return { index, x, x > 0 && std::abs (point.y - y (line.sample (static_cast<float> (x), range + 1))) < hit };
    }

    juce::MouseCursor PatternGrid::drawingCursor() const
    {
        using Cursor = juce::MouseCursor;
        const auto handle = [] (size_t index, size_t count, bool segment)
        {
            return segment || index == 0 || index + 1 == count ? Cursor::UpDownResizeCursor : Cursor::UpDownLeftRightResizeCursor;
        };
        if (linePress) return handle (linePress->index, linePress->original.nodes.size(), linePress->segment);
        if (!pointerInGrid || controller.source() < 0) return Cursor::NormalCursor;
        const auto bounds = velocityDrawingBounds();
        const bool mod = lockLanes[static_cast<size_t> (anchor.channel)] != 0;
        if (mod || modVelocity)
            for (int i = 0; ; ++i)
            {
                const auto button = modButtonBounds (i);
                if (button.isEmpty()) break;
                if (button.contains (hoverPosition)) return Cursor::PointingHandCursor;
            }
        if (mod && (modModeBounds (false).contains (hoverPosition) || modModeBounds (true).contains (hoverPosition)
            || modSoloBounds().contains (hoverPosition) || modClearBounds().contains (hoverPosition)
            || (!lineMode && modConvertBounds().getX() >= bounds.getX() && modConvertBounds().contains (hoverPosition))))
            return Cursor::PointingHandCursor;
        if (!bounds.contains (hoverPosition)) return Cursor::NormalCursor;
        if (!lineMode || !mod) return Cursor::CrosshairCursor;
        const auto graph = lineGraph();
        if (graph.isEmpty() || !graph.expanded (6, 10).contains (hoverPosition)) return Cursor::NormalCursor;
        const auto line = currentLine();
        const auto lineTarget = hitLine (line, hoverPosition, 9.0f);
        if (lineTarget.node < line.nodes.size()) return handle (lineTarget.node, line.nodes.size(), false);
        return lineTarget.segment ? Cursor::UpDownResizeCursor : Cursor::CrosshairCursor;
    }

    void PatternGrid::pressLine (const juce::MouseEvent& e)
    {
        if (controller.source() < 0) return;
        const auto graph = lineGraph();
        if (graph.isEmpty() || !graph.expanded (6, 10).contains (e.position)) return;
        auto line = currentLine();
        auto& nodes = line.nodes;
        const auto lane = MelodicRack::lanesFor (hasMelodicMod (anchor.channel))[line.lane];
        const int range = lane.high - lane.low;
        const auto lineTarget = hitLine (line, e.position, e.source.isMouse() ? 9.0f : 16.0f);
        const int x = lineTarget.x;
        size_t index = lineTarget.node;
        const bool remove = e.mods.isPopupMenu() || e.getNumberOfClicks() > 1;
        if (index < nodes.size())
        {
            if (remove)
            {
                if (index && index + 1 < nodes.size()) nodes.erase (nodes.begin() + static_cast<ptrdiff_t> (index));
                else nodes[index].bend = 0;
                return writeLine (line);
            }
            linePress = LinePress { line, index, e.position, false };
        }
        else
        {
            const auto it = std::ranges::lower_bound (nodes, x, {}, &ModLine::Node::x);
            index = static_cast<size_t> (it - nodes.begin());
            if (lineTarget.segment)
            {
                if (remove)
                {
                    nodes[index - 1].bend = 0;
                    return writeLine (line);
                }
                linePress = LinePress { line, index - 1, e.position, true };
            }
            else if (!remove)
            {
                const int code = 1 + juce::roundToInt (std::clamp ((graph.getBottom() - e.position.y) / graph.getHeight(), 0.0f, 1.0f) * static_cast<float> (range));
                if (it->x == x) it->code = code;
                else if (nodes.size() < ModLine::maxNodes) nodes.insert (it, { x, code });
                else return;
                linePress = LinePress { line, index, e.position, false };
                writeLine (line);
            }
        }
        updateCursor();
        repaint();
    }

    void PatternGrid::dragLine (juce::Point<float> pos)
    {
        if (!linePress) return;
        auto& press = *linePress;
        const auto delta = pos - press.down;
        if (!press.moved && delta.getDistanceFromOrigin() < 3) return;
        press.moved = true;
        const auto graph = lineGraph();
        if (graph.isEmpty()) return;
        auto line = press.original;
        const auto lane = MelodicRack::lanesFor (hasMelodicMod (anchor.channel))[line.lane];
        auto& node = line.nodes[press.index];
        if (press.segment)
            node.bend = std::clamp (node.bend - juce::roundToInt (1000 * delta.y / graph.getHeight()), -1000, 1000);
        else
        {
            const int range = lane.high - lane.low;
            node.code = std::clamp (node.code - juce::roundToInt (delta.y * static_cast<float> (range) / graph.getHeight()), 1, range + 1);
            if (press.index && press.index + 1 < line.nodes.size())
                node.x = std::clamp (node.x + juce::roundToInt (delta.x * ModLine::extent / graph.getWidth()),
                                     line.nodes[press.index - 1].x + 1, line.nodes[press.index + 1].x - 1);
        }
        writeLine (line);
    }

    void PatternGrid::drawLocks (juce::Point<float> point, juce::Rectangle<float> area)
    {
        const auto previous = velocityDrawPoint.value_or (point);
        velocityDrawPoint = point;
        const int ch = anchor.channel;
        const auto id = lockLanes[static_cast<size_t> (ch)];
        if (!id || !controller.editing()) return;
        const auto index = static_cast<size_t> (id - 1);
        const auto& state = controller.state.playback;
        const bool synth = !state.channels[static_cast<size_t> (ch)].sound.enabled;
        const auto lane = synth ? MelodicRack::lanes[index] : state.channels[static_cast<size_t> (ch)].sound.laneFor (index);
        const auto loop = synth ? LoopRange { 0, state.stepCount } : controller.loop (ch);
        auto edits = nlohmann::json::array();
        for (int step = loop.loopStart; step < loop.loopStart + loop.loopLength; ++step)
        {
            const Location pos { ch, step };
            const auto box = layout.cell (pos);
            if (!layout.stepVisible (step) || box.getRight() <= std::min (point.x, previous.x) || box.getX() > std::max (point.x, previous.x)) continue;
            const float t = std::abs (point.x - previous.x) < 1 || (point.x >= box.getX() && point.x < box.getRight())
                ? 1.0f : std::clamp ((box.getCentreX() - previous.x) / (point.x - previous.x), 0.0f, 1.0f);
            const float y = previous.y + t * (point.y - previous.y);
            const float fraction = std::clamp ((area.getBottom() - y - 3) / std::max (1.0f, area.getHeight() - 6), 0.0f, 1.0f);
            const uint8_t code = eraseLocks ? 0 : encodeDrawValue (lane, synth, static_cast<float> (lane.low) + fraction * static_cast<float> (lane.high - lane.low));
            if (synth)
                edits.push_back ({ controller.source(), step, index, code });
            else
            {
                auto cell = controller.cell (pos);
                cell.soundLocks.write (index, code);
                controller.editCell (pos, cell);
            }
        }
        if (!edits.empty()) controller.command ("melodic_locks", edits);
        controller.flush();
        repaint();
    }

    void PatternGrid::paintLineGuide (juce::Graphics& g)
    {
        const float scaledOutline = 1.0f / juce::jmax (1.0f, getTransform().mat00);
        const auto paintBrightRing = [&g] (juce::Rectangle<float> bounds, float width, float opacity)
        {
            const auto white = juce::Colours::white;
            const auto tint = Palette::accent.interpolatedWith (white, 0.45f);
            g.setGradientFill ({ white.withAlpha (opacity), bounds.getTopLeft(), tint.withAlpha (opacity), bounds.getBottomRight(), false });
            g.drawEllipse (bounds, width);
        };
        const auto paintMarker = [&g, &paintBrightRing] (juce::Point<float> point, float scale = 1.0f)
        {
            const float diameter = 7.0f * scale;
            const auto bounds = juce::Rectangle<float> (diameter, diameter).withCentre (point);
            g.setColour (Palette::app);
            g.fillEllipse (bounds.expanded (1.0f * scale));
            paintBrightRing (bounds, 1.25f * scale, 1.0f);
        };
        if (drag == Drag::none && hoverEdge && velocityHintAt (hoverPosition) == hoverEdge)
        {
            constexpr double ripplePeriodMs = 550.0;
            const double elapsed = juce::Time::getMillisecondCounterHiRes() - hoverMarkerStarted - hoverDelayMs;
            if (elapsed >= 0.0)
            {
                const auto point = hoverMarkerPoint();
                const float scale = hoverMarkerScale();
                const float phase = static_cast<float> (std::fmod (elapsed, ripplePeriodMs) / ripplePeriodMs);
                const float radius = juce::jmap (phase, 5.5f, hoverRippleMaxRadius) * scale;
                const auto ripple = juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre (point);
                g.setColour (Palette::accent.withAlpha (0.36f * (1.0f - phase)));
                g.drawEllipse (ripple, hoverRippleStroke * scale);
                paintBrightRing (ripple, 1.0f * scale, 0.94f * (1.0f - phase));
                paintMarker (point, scale);
            }
        }
        const bool drawingMod = drag == Drag::soundDraw && modLine;
        if ((drag == Drag::velocityLine || drawingMod) && anchor.valid())
        {
            if (velocityAnchorPulseTimer.isTimerRunning())
            {
                const auto elapsed = juce::Time::getMillisecondCounterHiRes() - velocityAnchorPulseStarted;
                const float phase = juce::jmin (1.0f, static_cast<float> (elapsed / velocityAnchorPulseMs));
                const float remaining = 1.0f - phase;
                const float radius = juce::jmap (1.0f - remaining * remaining, 10.0f, velocityAnchorPulseRadius);
                const auto ring = juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre (origin.withX (velocityEdgeX (lineStart)));
                for (const auto& [width, alpha] : { std::pair { 6.0f, 0.15f }, { 3.0f, 0.30f } })
                {
                    g.setColour (Palette::accent.withAlpha (alpha * remaining));
                    g.drawEllipse (ring, width);
                }
                paintBrightRing (ring, 1.25f, remaining);
            }
            const auto track = layout.cell (anchor);
            const int minimum = controller.isControllerTrack (anchor.channel) ? 0 : 1;
            const auto start = juce::Point<float> (velocityEdgeX (lineStart),
                drawingMod ? origin.y : track.getBottom() - static_cast<float> (lineVelocity - minimum) / static_cast<float> (127 - minimum) * track.getHeight());
            const auto end = juce::Point<float> (velocityEdgeX (velocityLineEnd()),
                juce::jlimit (track.getY(), track.getBottom(), current.y));
            paintMarker (start, scaledOutline);
            if (std::abs (end.x - start.x) >= scaledOutline)
            {
                g.setColour (Palette::accent.withAlpha (0.75f));
                g.drawLine ({ start, end }, 1.5f * scaledOutline);
                paintMarker (end, scaledOutline);
            }
        }
    }

    void PatternGrid::paintOverChildren (juce::Graphics& g)
    {
        if (drag != Drag::velocityDraw)
        {
            if (!muteMode)
                for (int ch = 0; ch < layout.channels; ++ch)
                    if (layout.channelVisible (ch) && lockLanes[static_cast<size_t> (ch)])
                        paintLocks (g, ch, layout.cell ({ ch, layout.firstStep }).withWidth (layout.gridWidth()));
            paintLineGuide (g);
            return;
        }

        const auto track = velocityDrawingBounds();
        const bool showValues = !controller.graphicalCellValues;
        const auto accent = lockLanes[static_cast<size_t> (anchor.channel)] && hasMelodicMod (anchor.channel)
            ? Palette::accent : Palette::channel (anchor.channel, controller.drumColors);
        const bool cc = controller.isControllerTrack (anchor.channel);
        const auto loop = controller.loop (anchor.channel);
        const float scale = 1.0f / juce::jmax (1.0f, getTransform().mat00);
        const auto& row = tracks[static_cast<size_t> (anchor.channel)];
        g.setColour (Palette::shell.withAlpha (0.85f));
        g.fillRect (getLocalBounds().toFloat().withTop (layout.cellsY()).withLeft (zoomEditing ? 0.0f : static_cast<float> (row.mute.getRight() + 1)));
        const auto frame = track.expanded (3 * scale);
        const auto outline = zoomEditing ? frame : frame.withLeft (std::max (frame.getX(), static_cast<float> (row.mute.getRight()) + scale));
        g.setColour (Palette::shell);
        g.fillRoundedRectangle (outline.expanded (scale), 6 * scale);
        g.setColour (accent);
        g.drawRoundedRectangle (outline, 5 * scale, 1.5f * scale);

        if (lockLanes[static_cast<size_t> (anchor.channel)])
        {
            const auto soloBounds = modSoloBounds();
            for (const bool line : { false, true })
            {
                const auto segment = modModeBounds (line);
                const bool on = lineMode == line;
                LookAndFeel::paintToolbarSegment (g, segment.reduced (0.5f), !line, line, false, on, accent);
                text (g, line ? "Line" : "Steps", segment, layout.compact ? 13 : 15, on ? accent : Palette::text, true);
            }
            if (lineMode)
            {
                const auto help = soloBounds.withLeft (track.getX()).withRight (modClearBounds().getX() - 12);
                if (help.getWidth() > 260)
                    text (g, help.getWidth() >= 420 ? "Tap to add   /   Double-tap to remove   /   Drag a line to bend" : "Tap to add   /   Drag a line to bend",
                          help, layout.compact ? 13 : 15, Palette::muted, false, juce::Justification::centredLeft);
            }
            if (!lineMode && modConvertBounds().getX() >= track.getX())
            {
                const auto convert = modConvertBounds();
                LookAndFeel::paintToolbarSegment (g, convert.reduced (0.5f), true, true, false, false, accent);
                text (g, "Convert to line", convert, layout.compact ? 13 : 15, Palette::text, true);
            }
            const auto clearBounds = modClearBounds();
            LookAndFeel::paintToolbarSegment (g, clearBounds.reduced (0.5f), true, true, false, false, accent);
            text (g, "Clear", clearBounds, layout.compact ? 13 : 15, Palette::text, true);
            const bool soloed = controller.soloedChannels().test (static_cast<size_t> (anchor.channel));
            LookAndFeel::paintToolbarSegment (g, soloBounds.reduced (0.5f), true, true, false, soloed, accent);
            text (g, "S", soloBounds, 18, soloed ? accent : Palette::text, true);
        }
        if (modVelocity || lockLanes[static_cast<size_t> (anchor.channel)])
        {
            const auto lanes = MelodicRack::lanesFor (hasMelodicMod (anchor.channel));
            for (int i = 0; ; ++i)
            {
                const auto button = modButtonBounds (i);
                if (button.isEmpty()) break;
                const bool velocityButton = i == static_cast<int> (lanes.size());
                const bool scaleButton = i > static_cast<int> (lanes.size());
                const auto tuning = tuneScales[static_cast<size_t> (anchor.channel)];
                const bool active = velocityButton ? modVelocity : scaleButton ? tuning != 0 : lockLanes[static_cast<size_t> (anchor.channel)] == i + 1;
                g.setColour (active ? accent : Palette::controls.raised);
                g.fillRoundedRectangle (button, 4);
                const juce::String label = velocityButton ? "Vel" : scaleButton ? "Scale" : lanes[static_cast<size_t> (i)].label;
                text (g, label, button.reduced (2, 0), layout.compact ? 13 : 15, active ? Palette::app : Palette::text, true);
            }
        }
        if (lockLanes[static_cast<size_t> (anchor.channel)])
        {
            juce::Graphics::ScopedSaveState graphClip (g);
            g.reduceClipRegion (track.getSmallestIntegerContainer());
            paintLocks (g, anchor.channel, track);
            return;
        }
        // Keep the original horizontal timing, including swing, nudge, splits and spans.
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (track.getSmallestIntegerContainer());
        const auto backdrop = gridBackdropColour();
        g.setColour (backdrop);
        g.fillRect (track);
        const int last = juce::jmin (layout.firstStep + layout.visibleSteps(), loop.loopStart + loop.loopLength);
        for (int step = juce::jmax (layout.firstStep, loop.loopStart); step < last; ++step)
        {
            const auto slot = layout.cell ({ anchor.channel, step });
            const auto bounds = track.withX (slot.getX()).withWidth (slot.getWidth()).reduced (scale, 0);
            paintGridSlot (g, bounds, backdrop, step % displayedBeatStride == 0, 3 * scale);
        }
        for (int division = 1; division < 8; ++division)
        {
            const float y = track.getY() + track.getHeight() * static_cast<float> (division) / 8.0f;
            g.setColour (Palette::text.withAlpha (division == 4 ? 0.35f : 0.12f));
            g.fillRect (track.getX(), y, track.getWidth(), scale);
        }
        const auto now = juce::Time::getMillisecondCounterHiRes();
        for (int step = loop.loopStart; step < last; ++step)
        {
            const Location location { anchor.channel, step };
            const float pulse = hitPulse (controller, anchor.channel, step, now);
            const auto& cell = controller.cell (location);
            if (!cell.enabled)
                continue;
            const auto bounds = cellBounds (location);
            const int roll = controller.splitCount (location);
            for (int part = 0; part < roll; ++part)
            {
                auto segment = splitSegment (bounds, roll, part).withY (track.getY()).withHeight (track.getHeight()).getIntersection (track);
                if (segment.isEmpty())
                    continue;
                const int value = roll == 1 ? cellValue (cell, Layer::velocity, cc) : splitValue (cell, part, cc);
                const float fraction = cc ? static_cast<float> (value) / 127.0f : static_cast<float> (value - 1) / 126.0f;
                const float barHeight = juce::jmax (2 * scale, track.getHeight() * fraction);
                segment = segment.reduced (juce::jmin (segment.getWidth() * 0.1f, 2 * scale), 0);
                g.setColour (accent.withAlpha (0.14f + 0.55f * pulse));
                g.fillRoundedRectangle (segment, 3 * scale);
                const auto bar = segment.withTop (segment.getBottom() - barHeight);
                g.setColour (accent.interpolatedWith (juce::Colours::white, pulse));
                g.fillRoundedRectangle (bar, juce::jmin (3 * scale, barHeight / 2));
                if (showValues && segment.getWidth() >= 23 * scale)
                {
                    const bool inside = barHeight >= 25 * scale;
                    const auto label = segment.withY (bar.getY() + (inside ? 2 : -22) * scale).withHeight (20 * scale);
                    text (g, juce::String (value), label, juce::jmin (16 * scale, segment.getWidth() * 0.51f),
                          inside ? accent.contrasting() : Palette::text, true);
                }
            }
        }
    }

    void PatternGrid::visibilityChanged()
    {
        if (!isVisible())
        {
            muteGesture.reset();
            if (const auto sweep = std::exchange (liveSweep, std::nullopt))
                publishMix (sweep->source, sweep->before);
            clearCyclePreview();
            clearHoverMarker();
            updateVelocityAnchorPulse (true);
            cancelTouchStepPress();
            cyclePress.reset();
            velocityTapTimer.stopTimer();
            velocityTap.reset();
            finishVelocityDrawing();
        }
    }

    void PatternGrid::focusLost (FocusChangeType)
    {
        if (std::exchange (muteGesture, std::nullopt))
        {
            updateCursor();
            repaint();
        }
        cancelTouchStepPress();
        updateVelocityAnchorPulse (true);
        finishVelocityTap();
        // The Tune scale picker temporarily takes focus from the open drawing.
        if (!choicePanel.isVisible()) finishVelocityDrawing();
    }

    bool PatternGrid::keyPressed (const juce::KeyPress& key)
    {
        if (key.isKeyCode (juce::KeyPress::escapeKey) && liveSweep)
        {
            cancelGesture();
            return true;
        }
        if (key.isKeyCode (juce::KeyPress::escapeKey) && muteGesture)
        {
            muteGesture.reset();
            updateCursor();
            repaint();
            return true;
        }
        if (!key.isKeyCode (juce::KeyPress::escapeKey))
            finishVelocityTap();
        return handleCellKey (keyboardCell, key);
    }

    Selection PatternGrid::selectableCells() const
    {
        Selection cells;
        for (int channel = 0; channel < layout.channels; ++channel)
        {
            const auto loop = controller.loop (channel);
            for (int step = loop.loopStart; step < juce::jmin (layout.steps, loop.loopStart + loop.loopLength);)
            {
                const Location cell { channel, step };
                cells.set (static_cast<size_t> (cell.key()));
                step += displayedSpan (cell);
            }
        }
        return cells;
    }

    bool PatternGrid::selectAllCells()
    {
        if (muteMode)
            return true;
        if (controller.source() < 0)
            return false;
        finishVelocityTap();
        cancelGesture();
        controller.selected = selectableCells();
        controller.notify();
        return true;
    }

    bool PatternGrid::handleCellKey (Location location, const juce::KeyPress& key)
    {
        if (controller.source() < 0 || hasActiveGesture() || controller.editing())
            return false;
        if (key.getModifiers().isAnyModifierKeyDown())
            return false;

        const int horizontal = key.isKeyCode (juce::KeyPress::leftKey) ? -1 : key.isKeyCode (juce::KeyPress::rightKey) ? 1 : 0;
        const int vertical = key.isKeyCode (juce::KeyPress::upKey) ? -1 : key.isKeyCode (juce::KeyPress::downKey) ? 1 : 0;
        const bool toggle = key.isKeyCode (juce::KeyPress::returnKey);
        if (!toggle && horizontal == 0 && vertical == 0)
            return false;

        if (!layout.channelVisible (location.channel) || !layout.stepVisible (location.step))
            location = { layout.channelForTrack (layout.firstTrack), layout.firstStep };
        if (vertical != 0)
            location.channel = layout.channelForTrack (wrap (layout.displayTrack (location.channel) + vertical, layout.channels));
        const auto loop = controller.loop (location.channel);
        location.step = juce::jlimit (loop.loopStart, loop.loopStart + loop.loopLength - 1, location.step);
        if (const auto owner = coveringSpan (location); owner.valid())
            location = owner;
        if (horizontal != 0)
        {
            const int offset = horizontal > 0 ? displayedSpan (location) : -1;
            location.step = loop.loopStart + wrap (location.step - loop.loopStart + offset, loop.loopLength);
            if (const auto owner = coveringSpan (location); owner.valid())
                location = owner;
        }

        if (revealKeyboardCell)
        {
            if (!layout.channelVisible (location.channel) || !layout.stepVisible (location.step)
                || (zoomEditing && viewport != nullptr && !viewport->containsCell (location)))
                revealKeyboardCell (location);
        }
        keyboardCell = location;
        auto& cell = accessibleCells[static_cast<size_t> (location.key())];
        if (cell.isShowing())
            cell.grabKeyboardFocus();
        if (toggle)
            toggleCell (location);
        return true;
    }

    void PatternGrid::toggleCell (Location location)
    {
        if (muteMode)
        {
            if (isMutableStep (location))
                applyStepMutes (Selection().set (static_cast<size_t> (location.key())), location);
            return;
        }
        const auto loop = controller.loop (location.channel);
        if (controller.source() < 0 || controller.editing() || location.step < loop.loopStart
            || location.step >= loop.loopStart + loop.loopLength || coveringSpan (location).valid())
            return;
        toggleCellsFromClick (location, false);
        controller.commit();
        controller.notify();
    }

    void PatternGrid::toggleCellsFromClick (Location location, bool wholeSelection)
    {
        controller.begin (wholeSelection ? "Fill or clear selection" : "Toggle cell");
        const auto cells = wholeSelection ? controller.selection() : std::vector<Location> { location };
        const bool enable = std::any_of (cells.begin(), cells.end(), [this] (Location p) { return !controller.cell (p).enabled; });
        for (auto p : cells)
        {
            if (controller.cell (p).enabled == enable || (enable && coveringSpan (p).valid()))
                continue;
            auto cell = controller.isControllerTrack (p.channel) ? controller.cell (p) : Cell {};
            cell.enabled = enable;
            cell.soundLocks = controller.cell (p).soundLocks;
            controller.editCell (p, cell);
        }
        if (wholeSelection && !enable && cells.size() == 1)
            controller.selected.reset (static_cast<size_t> (location.key()));
    }

    void PatternGrid::setTrackOutlinesVisible (bool visible)
    {
        if (std::exchange (trackOutlinesVisible, visible) != visible)
            repaint();
    }

    void PatternGrid::updateTrackControlColours (int channel)
    {
        auto& track = tracks[static_cast<size_t> (channel)];
        const auto accent = Palette::channel (channel, controller.drumColors);
        track.label.setColour (juce::TextButton::textColourOffId, accent);
        track.laneMenu.setColour (juce::TextButton::textColourOnId, accent);
        for (auto* button : { &track.liveMute, &track.liveSolo })
            button->setColour (juce::TextButton::buttonOnColourId, accent);
        if (layout.phoneTrackControls)
            track.more.setColour (juce::TextButton::buttonOnColourId, accent);
        else
            track.more.removeColour (juce::TextButton::buttonOnColourId);
    }

    void PatternGrid::refreshAccent()
    {
        for (int ch = 0; ch < Constants::maxChannels; ++ch)
            updateTrackControlColours (ch);
        if (presetMenu != nullptr)
            presetMenu->refresh();
        repaint();
    }
    void PatternGrid::updatePlayback()
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        for (int ch = 0; ch < layout.channels; ++ch)
        {
            if (!layout.channelVisible (ch)) continue;
            for (int s = 0; s < layout.steps; ++s)
            {
                const bool flash = controller.sourceFlashes[static_cast<size_t> (ch)][static_cast<size_t> (s)] > now;
                auto& last = lastFlash[static_cast<size_t> (ch)][static_cast<size_t> (s)];
                if (flash || last)
                {
                    auto dirty = cellPaintBounds ({ ch, s });
                    if (drag == Drag::velocityDraw && anchor.channel == ch)
                        dirty = dirty.withY (velocityDrawingBounds().getY()).withHeight (velocityDrawingBounds().getHeight());
                    repaint (dirty.getSmallestIntegerContainer());
                }
                last = flash;
            }
        }
        if (previousStep != controller.playingStep)
        {
            previousStep = controller.playingStep;
            repaint (0, 0, getWidth(), juce::roundToInt (layout.cellsY()));
        }
    }

    PerformanceTrackMix PatternGrid::moduleMix() const
    {
        const int source = controller.source();
        return muteMode && source >= 0 && performanceMutes.documentEpoch == controller.state.documentEpoch
                   ? performanceMutes.mix[static_cast<size_t> (source)] : controller.trackMix();
    }

    void PatternGrid::setModuleMix (const PerformanceTrackMix& mix)
    {
        if (muteMode)
            publishMix (controller.source(), mix);
        else
            controller.applyModuleMix (mix);
    }

    void PatternGrid::publishMix (int source, const PerformanceTrackMix& mix)
    {
        if (!muteMode || source != controller.source() || source < 0
            || performanceMutes.documentEpoch != controller.processor.getUiBridge().getDocumentEpoch())
            return;
        auto& currentMix = performanceMutes.mix[static_cast<size_t> (source)];
        if (currentMix == mix)
            return;
        currentMix = mix;
        controller.processor.setPerformanceStepMutes (performanceMutes);
        controller.notify();
        repaint();
    }

    void PatternGrid::applyLiveSweep (const LiveSweep& sweep, int last)
    {
        // Recompute from the press so reversing a sweep restores every crossed track.
        PerformanceTrackMix::Mask range;
        for (int ch = std::min (last, sweep.anchor); ch <= std::max (last, sweep.anchor); ++ch)
            range.set (static_cast<size_t> (ch));
        if (sweep.control == LiveControl::solo && sweep.shift && !sweep.clear)
        {
            auto mix = sweep.before;
            mix.solo ^= range;
            publishMix (sweep.source, mix);
        }
        else
            publishMix (sweep.source, sweptMix (sweep.before, range, sweep.anchor,
                                                sweep.control == LiveControl::solo, sweep.shift, sweep.clear));
    }

    PerformanceTrackMix PatternGrid::sweptMix (PerformanceTrackMix mix, PerformanceTrackMix::Mask range,
                                               int anchor, bool solo, bool extend, bool clear)
    {
        const auto anchorIndex = static_cast<size_t> (anchor);
        if (!solo)
        {
            if (clear)
                mix.muted.reset();
            else if (extend)
                mix.muted ^= range;
            else if (mix.muted[anchorIndex])
                mix.muted &= ~range;
            else
                mix.muted |= range;
        }
        else if (clear || (!extend && range.count() == 1 && mix.solo == range))
            mix.solo.reset();
        else if (!extend)
            mix.solo = range;
        else if (mix.solo[anchorIndex])
            mix.solo &= ~range;
        else
            mix.solo |= range;
        return mix;
    }

    void PatternGrid::setMuteMode (bool enabled)
    {
        if (muteMode == enabled)
            return;
        controller.finishWheelEdit();
        liveSweep.reset();
        muteMode = enabled;

        performanceMutes = {};
        performanceMutes.documentEpoch = controller.state.documentEpoch;
        controller.processor.setPerformanceStepMutes (enabled ? performanceMutes : PerformanceStepMutes {});
        cancelGesture();
        if (enabled)
        {
            controller.selected.reset();
            copySelection = false;
            controller.cancelSelect();
        }
        controller.notify();
    }

    bool PatternGrid::isMutableStep (Location location) const
    {
        if (!location.valid() || controller.source() < 0 || location.channel >= layout.channels)
            return false;
        const auto loop = controller.loop (location.channel);
        return location.step >= loop.loopStart && location.step < loop.loopStart + loop.loopLength
            && controller.cell (location).enabled && !coveringSpan (location).valid();
    }

    void PatternGrid::applyStepMutes (const Selection& targets, Location startCell, std::optional<bool> paintValue)
    {
        if (targets.none() || controller.source() < 0
            || performanceMutes.documentEpoch != controller.processor.getUiBridge().getDocumentEpoch())
            return;
        auto& muted = performanceMutes.patterns[static_cast<size_t> (controller.source())];
        const bool shouldMute = paintValue ? *paintValue : isMutableStep (startCell) ? !muted.test (static_cast<size_t> (startCell.key()))
                                                           : (targets & ~muted).any();
        if (paintValue && (shouldMute ? (targets & ~muted).none() : (targets & muted).none()))
            return;
        if (shouldMute)
            muted |= targets;
        else
            muted &= ~targets;
        controller.processor.setPerformanceStepMutes (performanceMutes);
        controller.notify();
        repaint();
    }

    void PatternGrid::beginMuteGesture (const juce::MouseEvent& event)
    {
        if (liveSweep || muteGesture || !event.mods.isLeftButtonDown() || event.mods.isPopupMenu() || controller.source() < 0
            || layout.channelAtY (event.position.y) < 0
            || event.position.x < layout.gridLeft() || event.position.x >= layout.gridLeft() + layout.gridWidth())
            return;

        if (isShowing())
            grabKeyboardFocus();
        const auto cell = cellAt (event.position);
        if (cell.valid())
            keyboardCell = cell;
        muteGesture = MuteGesture { event.source, event.position, event.position, cell, controller.source() };
        if (mutePaint)
            dragMuteGesture (event);
    }

    void PatternGrid::dragMuteGesture (const juce::MouseEvent& event)
    {
        if (!muteGesture || muteGesture->pointer != event.source)
            return;
        const juce::Line<float> stroke (muteGesture->end, event.position);
        muteGesture->end = event.position;
        if (mutePaint)
        {
            if (muteGesture->source != controller.source() || controller.source() < 0) return;
            const auto clip = viewport != nullptr ? getLocalArea (viewport, viewport->getLocalBounds().toFloat()) : getLocalBounds().toFloat();
            Selection targets;
            Location first;
            float nearest = std::numeric_limits<float>::max();
            for (int track = layout.firstTrack; track <= layout.lastVisibleTrack(); ++track)
            {
                const int channel = layout.channelForTrack (track);
                const auto loop = controller.loop (channel);
                for (int step = loop.loopStart; step < loop.loopStart + loop.loopLength; ++step)
                {
                    const Location location { channel, step };
                    if (!isMutableStep (location)) continue;
                    const auto face = cellBounds (location).getIntersection (clip);
                    if (face.isEmpty() || !face.intersects (stroke)) continue;
                    targets.set (static_cast<size_t> (location.key()));
                    const float distance = face.getConstrainedPoint (stroke.getStart()).getDistanceFrom (stroke.getStart());
                    if (distance < nearest)
                    {
                        nearest = distance;
                        first = location;
                    }
                }
            }
            if (targets.none()) return;
            if (!muteGesture->paintValue)
                muteGesture->paintValue = !performanceMutes.patterns[static_cast<size_t> (controller.source())].test (static_cast<size_t> (first.key()));
            applyStepMutes (targets, first, muteGesture->paintValue);
            return;
        }
        muteGesture->marquee |= muteGesture->start.getDistanceFrom (event.position) * getTransform().mat00 >= 5.0f;
        updateCursor();
        repaint();
    }

    void PatternGrid::endMuteGesture (const juce::MouseEvent& event)
    {
        if (!muteGesture || muteGesture->pointer != event.source)
            return;
        dragMuteGesture (event);
        if (!muteGesture || mutePaint)
        {
            muteGesture.reset();
            return;
        }
        const auto gesture = *std::exchange (muteGesture, std::nullopt);
        updateCursor();
        repaint();
        if (gesture.source != controller.source())
            return;
        if (!gesture.marquee)
        {
            toggleCell (gesture.anchor);
            return;
        }

        const juce::Rectangle<float> area (gesture.start, gesture.end);
        auto hitArea = area.withWidth (juce::jmax (0.01f, area.getWidth())).withHeight (juce::jmax (0.01f, area.getHeight()));
        if (viewport != nullptr)
            hitArea = hitArea.getIntersection (getLocalArea (viewport, viewport->getLocalBounds().toFloat()));

        Selection targets;
        for (int track = layout.firstTrack; track <= layout.lastVisibleTrack(); ++track)
        {
            const int channel = layout.channelForTrack (track);
            const auto loop = controller.loop (channel);
            for (int step = loop.loopStart; step < loop.loopStart + loop.loopLength; ++step)
            {
                const Location location { channel, step };
                if (hitArea.intersects (cellBounds (location)) && isMutableStep (location))
                    targets.set (static_cast<size_t> (location.key()));
            }
        }
        applyStepMutes (targets, gesture.anchor);
    }

    void PatternGrid::mouseDown (const juce::MouseEvent& e)
    {
        if (onGridPress) onGridPress();
        controller.finishWheelEdit();
        if (viewport != nullptr && viewport->beginPan (e))
            return;
        if (muteMode)
        {
            beginMuteGesture (e);
            return;
        }
        if (gesturePointer && *gesturePointer != e.source)
            return;
        clearCyclePreview();
        gesturePointer = e.source;
        valueDistance = {};
        revealHeaderOnRelease = false;

        const bool popup = e.mods.isPopupMenu();
        const bool touch = !e.source.isMouse();
        const bool tabletTouch = touch && layout.touchTracks && !layout.compactOnPhone;
        const auto lanePos = layout.at (e.position);
        if (drag == Drag::none && lanePos.valid() && lockLanes[static_cast<size_t> (lanePos.channel)])
        {
            anchor = lanePos;
            const auto ch = static_cast<size_t> (anchor.channel);
            const bool synth = !controller.state.playback.channels[ch].sound.enabled;
            const int lane = lockLanes[ch] - 1;
            auto& locks = controller.lockSelection;
            selectLocks = controller.useSelectionModifier (e.mods);
            if (!selectLocks || locks.channel != anchor.channel || locks.lane != lane)
                locks = { anchor.channel, lane, synth, {} };
            controller.selected.reset();
            const auto step = static_cast<size_t> (anchor.step);
            const bool existing = controller.selectedLocks (anchor.step)[static_cast<size_t> (lane)] != 0;
            if (selectLocks) locks.steps.flip (step);
            else locks.steps.set (step);
            if (popup)
            {
                gesturePointer.reset();
                if (existing) controller.toggleLockGlide();
                else controller.notify();
                return;
            }
            controller.begin ("Draw Mod");
            drag = Drag::soundDraw;
            eraseLocks = !selectLocks && e.getNumberOfClicks() >= 2;
            const auto edge = !selectLocks && !eraseLocks && e.mods.isLeftButtonDown() && velocityEdgeGestureAllowed (e.mods)
                ? velocityEdgeAt (e.position, touch) : std::nullopt;
            modLine = edge.has_value();
            if (edge)
            {
                lineStart = *edge;
                origin = current = e.position;
                for (int i = 0; i < layout.steps; ++i)
                    initialMod[static_cast<size_t> (i)] = controller.selectedLocks (i)[static_cast<size_t> (lane)];
            }
            pendingLockDrag = (existing || modLine) && !eraseLocks;
            velocityDrawPoint = e.position;
            if (!selectLocks && !pendingLockDrag)
                drawLocks (e.position, layout.cell (anchor));
            controller.notify();
            repaint();
            return;
        }
        if (drag != Drag::velocityDraw && controller.lockSelection.channel >= 0)
        {
            controller.lockSelection = {};
            controller.notify();
        }
        if (drag == Drag::velocityDraw)
        {
            for (const bool line : { false, true })
                if (modModeBounds (line).contains (e.position))
                {
                    gesturePointer.reset();
                    if (!popup && e.mods.isLeftButtonDown()) setLineMode (line);
                    velocityDrawPoint.reset();
                    velocityDrawTouchTap = false;
                    repaint();
                    return;
                }
            if (lineMode && lockLanes[static_cast<size_t> (anchor.channel)] && velocityDrawingBounds().contains (e.position))
                return pressLine (e);
            if (!lineMode && lockLanes[static_cast<size_t> (anchor.channel)] && modConvertBounds().getX() >= velocityDrawingBounds().getX()
                && modConvertBounds().contains (e.position) && e.mods.isLeftButtonDown())
            {
                gesturePointer.reset();
                return setLineMode (true, true);
            }
            if (!popup && e.mods.isLeftButtonDown() && (modSoloBounds().contains (e.position) || modClearBounds().contains (e.position)))
            {
                const int ch = anchor.channel;
                const int lane = lockLanes[static_cast<size_t> (ch)];
                const bool extend = controller.useHeldSelect() || controller.shiftDown (e.mods);
                gesturePointer.reset();
                const bool clearing = modClearBounds().contains (e.position);
                if (clearing && lineMode)
                {
                    auto line = currentLine();
                    line.nodes.clear();
                    line.active = false;
                    lineMode = false;
                    return writeLine (line);
                }
                finishVelocityDrawing();
                if (clearing) clearMod (ch, lane);
                else controller.toggleSolo (ch, extend);
                openSoundDrawing (ch, lane);
                return;
            }
            for (int i = 0; ; ++i)
            {
                const auto button = modButtonBounds (i);
                if (button.isEmpty()) break;
                if (!button.contains (e.position)) continue;
                const int ch = anchor.channel;
                gesturePointer.reset();
                const auto laneCount = static_cast<int> (MelodicRack::lanesFor (hasMelodicMod (ch)).size());
                if (i > laneCount) return showTuneScales (ch);
                if (i == laneCount)
                {
                    if (!modVelocity)
                    {
                        finishVelocityDrawing();
                        beginVelocityDrawing (ch);
                    }
                    return;
                }
                if (lockLanes[static_cast<size_t> (ch)] != i + 1)
                {
                    finishVelocityDrawing();
                    openSoundDrawing (ch, i + 1);
                }
                return;
            }
            mouseMove (e);
            if (!lockLanes[static_cast<size_t> (anchor.channel)] && !zoomEditing && !popup && e.mods.isLeftButtonDown() && e.position.x < layout.gridLeft())
            {
                const int channel = layout.channelAtY (e.position.y);
                if (channel >= 0 && channel != anchor.channel && layout.channelVisible (channel)
                    && e.position.x < tracks[static_cast<size_t> (channel)].mute.getRight())
                {
                    finishVelocityDrawing();
                    beginVelocityDrawing (channel);
                    return;
                }
            }
            const bool touchExit = touch && velocityDrawTouchTap && e.getNumberOfClicks() >= 2;
            if (!e.mods.isLeftButtonDown() || popup || touchExit || !velocityDrawingBounds().contains (e.position))
                finishVelocityDrawing();
            else
            {
                velocityDrawTouchTap = touch;
                velocityDrawPoint = e.position;
                if (lockLanes[static_cast<size_t> (anchor.channel)])
                    drawLocks (e.position, velocityDrawingBounds());
            }
            return;
        }

        stopTimer();
        inspectorFlick.reset();
        touchAddAfterDeselect.reset();
        updateVelocityAnchorPulse (true);
        pendingVelocityEdge.reset();
        cancelPresetHold();
        cyclePress.reset();
        if (presetMenu != nullptr)
        {
            const bool dismissOnly = presetMenu->needsOutsidePress();
            presetMenu->close();
            if (dismissOnly)
                return;
        }
        // Only a marker already visible at mouse-down changes the single-click action.
        pressedVelocityMarker = !touch && hoverEdge && juce::Time::getMillisecondCounterHiRes() - hoverMarkerStarted >= hoverDelayMs
                                    ? hoverEdge : std::nullopt;
        clearHoverMarker();
        modifiers = e.mods;
        if (velocityTap && velocityTap->touch == touch
            && controller.source() == displayedSource && displayedEpoch == controller.processor.getUiBridge().getDocumentEpoch()
            && e.mods.isLeftButtonDown() && !popup && displayLayer() == Layer::velocity
            && velocityEdgeGestureAllowed (e.mods)
            && !loopHandleAt (e.position) && layout.channelAtY (e.position.y) == velocityTap->edge.channel
            && e.position.getDistanceFrom (velocityTap->position) * juce::jmax (1.0f, getTransform().mat00) <= (touch ? 18.0f : 14.0f)
            && (e.mouseDownTime - velocityTap->time).inMilliseconds() <= juce::MouseEvent::getDoubleClickTimeout())
        {
            const auto edge = velocityTap->edge;
            velocityTapTimer.stopTimer();
            velocityTap.reset();
            if (isShowing())
                grabKeyboardFocus();
            beginVelocityDrawing (edge.channel);
            mouseMove (e);
            return;
        }
        finishVelocityTap();
        if (controller.source() < 0 || (!e.mods.isLeftButtonDown() && !popup))
        {
            lastHandleClick.reset();
            return;
        }
        if (popup)
        {
            lastHandleClick.reset();
            if (layout.usesTouchInspector() && !e.source.isMouse())
                return;
            const PresetPress press { cellAt (e.position), e.position, controller.source(), controller.state.documentEpoch, true };
            if (canSetPreset (press) && !loopHandleAt (e.position))
                showCellPresets (press, false);
            return;
        }
        if (overviewLayer (displayLayer()))
        {
            lastHandleClick.reset();
            return;
        }
        if (isShowing())
            grabKeyboardFocus();
        origin = current = e.position;
        anchor = target = cellAt (e.position);
        if (anchor.valid())
            keyboardCell = anchor;
        if (controller.chanceHeld && anchor.valid())
            controller.chanceUsed = true;
        dragLayer = displayLayer();
        initialSelection = controller.selected;
        additive = controller.useSelectionModifier (e.mods);
        selectedAtStart = anchor.valid() && initialSelection.test (static_cast<size_t> (anchor.key()));
        touchCopyDrag = tabletTouch && controller.selectHeld && selectedAtStart;
        const bool selectMode = controller.selectLatched || controller.selectHeld;
        const bool explicitSelection = (zoomEditing && controller.selectLatched) || controller.selectHeld || (controller.keyboardModifiersEnabled && e.mods.isShiftDown());
        constexpr size_t bulkSelectionSize = 16;
        dismissSelectionOnClick = !explicitSelection && !controller.optionDown (e.mods) && initialSelection.any()
            && (initialSelection.count() >= bulkSelectionSize || (~initialSelection & selectableCells()).none());
        const int track = layout.channelAtY (e.position.y);
        if (touch)
            pointerInGrid = false;
        const auto handle = loopHandleAt (e.position);
        const PresetPress press { anchor, origin, controller.source(), controller.state.documentEpoch };
        if (zoomEditing && dragLayer == Layer::velocity && !handle && velocityEdgeGestureAllowed (e.mods)
            && (pendingVelocityEdge = velocityEdgeAt (origin, touch)))
        {
            lastHandleClick.reset();
            drag = Drag::pending;
            return;
        }
        if (zoomEditing && !handle && !explicitSelection && !isCopyMode() && anchor.valid()
            && (dragLayer == Layer::velocity || (dragLayer == Layer::chance && !cycleStripContains (anchor, origin)))
            && layout.cellArtwork (cellBounds (anchor)).contains (origin)
            && beginSplitPress (press, 0, true))
            return;
        auto emptyPress = press;
        emptyPress.allowEmpty = true;
        if (touch && layout.usesTouchInspector() && openStepInspector && !handle && !isCopyMode()
            && !controller.editing() && canSetPreset (emptyPress))
            inspectorFlick = emptyPress;
        if (touch && !layout.usesTouchInspector() && !handle && !dismissSelectionOnClick)
        {
            auto heldPress = press;
            heldPress.allowEmpty = true;
            if (canSetPreset (heldPress))
            {
                presetPress = heldPress;
                const int delay = tabletTouch ? tabletPresetHoldMs : layout.compactOnPhone ? phonePresetHoldMs : presetHoldMs;
                presetHoldDeadline = juce::Time::getMillisecondCounterHiRes() + delay;
                presetHoldTimer.startTimer (delay);
            }
        }
        const int selectionDelay = tabletTouch ? tabletSelectHoldMs : selectHoldMs;
        if (!dismissSelectionOnClick && dragLayer == Layer::chance && !handle && canClickCycleStrip (e.mods)
            && (!additive || selectedAtStart || controller.splitCount (anchor) > 1)
            && canSetPreset (press) && cycleStripContains (anchor, origin))
        {
            lastHandleClick.reset();
            cyclePress = press;
            if (!selectedAtStart)
            {
                if (touch && !additive && initialSelection.none())
                    startTimer (selectionDelay);
                return;
            }
        }
        if (dragLayer == Layer::chance && !handle && !additive && initialSelection.none() && !isCopyMode()
            && !cyclePress && anchor.valid() && beginSplitPress (press, selectionDelay))
            return;
        if (handle)
        {
            initialLoop = controller.loop (track);
            anchor = { track, initialLoop.loopStart };
            drag = *handle ? Drag::loopEnd : Drag::loopStart;
            updateCursor();
            controller.begin ("Change loop range");
            repaint();
            return;
        }
        lastHandleClick.reset();
        const bool velocityEdges = dragLayer == Layer::velocity && initialSelection.none() && !additive;
        const bool emptyTouchStep = touch && layout.usesTouchInspector() && !additive && !isCopyMode()
            && !controller.editing() && !controller.cell (anchor).enabled && canSetPreset (emptyPress);
        const bool addTouchStep = emptyTouchStep && initialSelection.none();
        if (velocityEdges && !addTouchStep && (pendingVelocityEdge = velocityEdgeAt (e.position, touch)))
        {
            const auto loop = controller.loop (track);
            if (isVelocityGutter (*pendingVelocityEdge, origin.x))
            {
                anchor = {};
                inspectorFlick.reset();
                cancelPresetHold();
            }
            else if (anchor.step < loop.loopStart || anchor.step >= loop.loopStart + loop.loopLength)
                anchor = {};
            selectedAtStart = false;
            drag = Drag::pending;
            if (pendingVelocityEdge->split > 0)
                startTimer (selectionDelay);
            else if (touch)
                startTimer (tabletTouch ? tabletVelocityHoldMs : selectHoldMs);
            if (!tabletTouch || !anchor.valid())
                return;
        }
        if (velocityEdges && !pendingVelocityEdge && !isCopyMode() && beginSplitPress (press, selectionDelay))
            return;
        if (!selectedAtStart && (dismissSelectionOnClick || (initialSelection.any() && !additive)))
        {
            drag = Drag::none;
            controller.selected.reset();
            if (dismissSelectionOnClick)
            {
                copySelection = false;
                controller.cancelSelect();
            }
            else
            {
                if (anchor.valid() && controller.cell (anchor).enabled)
                    controller.selected.set (static_cast<size_t> (anchor.key()));
                controller.notify();
            }
            if (emptyTouchStep)
            {
                touchAddAfterDeselect = emptyPress;
                startTimer (selectionDelay);
            }
            repaint();
            return;
        }
        if (!anchor.valid() && !additive)
            return;

        const bool dragSelectedBlank = selectedAtStart && (selectMode || isCopyMode());
        if (!anchor.valid() || (additive && (!selectedAtStart || (!controller.cell (anchor).enabled && !dragSelectedBlank))))
        {
            drag = Drag::marquee;
            updateCursor();
            if (!anchor.valid() || controller.cell (anchor).enabled)
                updateSelection();
            return;
        }
        const auto loop = controller.loop (anchor.channel);
        if (anchor.step < loop.loopStart || anchor.step >= loop.loopStart + loop.loopLength)
            return;
        original = controller.cell (anchor);
        if (!original.enabled)
            original = Cell {};
        valueStep = anchor.step;
        valueVelocity = cellValue (original, Layer::velocity, controller.isControllerTrack (anchor.channel));
        valueX = origin.x;
        originals.clear();
        if (selectedAtStart)
            for (auto p : controller.selection())
                originals.emplace_back (p, controller.cell (p));
        else
            originals.emplace_back (anchor, original);
        drag = Drag::pending;
        if (e.mods.isLeftButtonDown() && !dismissSelectionOnClick && !additive && !isCopyMode() && !cyclePress && !pendingVelocityEdge)
        {
            startTimer (selectionDelay);
            if (addTouchStep)
            {
                toggleCellsFromClick (anchor, false);
                controller.flush();
                addedTouchStep = controller.editing() && controller.cell (anchor).enabled;
                controller.notify();
            }
            else if (layout.usesTouchInspector() && !original.enabled && !controller.editing())
            {
                // Show the step while the tap, flick and hold gestures are still being resolved.
                touchStepPreview = anchor;
                repaint (emptyStepBounds (anchor).expanded (3.0f).getSmallestIntegerContainer());
            }
        }
    }
    void PatternGrid::timerCallback()
    {
        stopTimer();
        inspectorFlick.reset();
        clearTouchStepPreview();
        if (controller.source() < 0)
            return;
        if (const auto held = std::exchange (touchAddAfterDeselect, std::nullopt))
        {
            if (!canSetPreset (*held) || controller.editing() || controller.selected.any() || controller.cell (held->location).enabled)
                return;
            initialSelection.reset();
            toggleCellsFromClick (held->location, false);
            controller.flush();
            addedTouchStep = controller.editing() && controller.cell (held->location).enabled;
            if (!addedTouchStep)
                return;
        }
        else if (splitPress)
        {
            if (splitPress->scrubbing || !canSetPreset (splitPress->target))
                return;
            splitPress.reset();
        }
        else if (drag != Drag::pending && !cyclePress)
            return;
        if (const auto edge = std::exchange (pendingVelocityEdge, std::nullopt))
        {
            if (edge->split == 0 && velocityEdgeAt (origin, true) == edge)
            {
                cancelPresetHold();
                beginVelocityLine (*edge);
                if (layout.touchTracks)
                {
                    velocityAnchorPulseStarted = juce::Time::getMillisecondCounterHiRes();
                    velocityAnchorPulseTimer.startTimerHz (60);
                    updateVelocityAnchorPulse();
                }
                return;
            }
        }
        if (!anchor.valid())
            return;
        cyclePress.reset();
        // Use the same additive selection toggle as Shift-click, without editing the cell.
        additive = true;
        current = origin;
        drag = Drag::none;
        updateSelection();
        if (gesturePointer && !gesturePointer->isMouse() && controller.selected.test (static_cast<size_t> (anchor.key())))
        {
            drag = Drag::heldSelection;
            // Keep the grid geometry stable for a hold followed by a drag.
            revealHeaderOnRelease = layout.compactGridZen;
        }
    }
    void PatternGrid::updateSelection()
    {
        controller.selected = additive ? initialSelection : Selection {};
        if (origin.getDistanceFrom (current) < 5 && anchor.valid())
        {
            if (controller.cell (anchor).enabled)
                controller.selected.flip (static_cast<size_t> (anchor.key()));
            else
                controller.selected.reset();
        }
        else
        {
            // A straight drag still crosses steps even when one dimension is zero.
            const auto area = juce::Rectangle<float> (origin, current);
            const auto hitArea = area.withWidth (juce::jmax (0.01f, area.getWidth()))
                                     .withHeight (juce::jmax (0.01f, area.getHeight()));
            for (int track = layout.firstTrack; track <= layout.lastVisibleTrack(); ++track)
            {
                const int channel = layout.channelForTrack (track);
                const auto loop = controller.loop (channel);
                for (int s = loop.loopStart; s < juce::jmin (layout.steps, loop.loopStart + loop.loopLength); ++s)
                {
                    const Location location { channel, s };
                    // Empty slots keep a fixed marquee target while their selection outline moves.
                    const auto bounds = controller.cell (location).enabled ? cellBounds (location) : layout.cell (location);
                    if (hitArea.intersects (bounds) && !coveringSpan (location).valid())
                        controller.selected.set (static_cast<size_t> (location.key()));
                }
            }
        }
        controller.notify();
        repaint();
    }
    int PatternGrid::velocityAtY (float y) const
    {
        const auto r = drag == Drag::velocityDraw ? velocityDrawingBounds() : layout.cell (anchor);
        const int minimum = controller.isControllerTrack (anchor.channel) ? 0 : 1;
        return juce::jlimit (minimum, 127, jsRound (static_cast<float> (minimum)
            + (1 - (y - r.getY()) / r.getHeight()) * static_cast<float> (127 - minimum)));
    }
    void PatternGrid::beginVelocityLine (VelocityEdge edge)
    {
        const auto loop = controller.loop (edge.channel);
        anchor = { edge.channel, juce::jmin (edge.step, loop.loopStart + loop.loopLength - 1) };
        drag = Drag::velocityLine;
        lineStart = edge;
        lineVelocity = velocityAtY (origin.y);
        originals.clear();
        for (int step = 0; step < layout.steps; ++step)
        {
            const Location location { anchor.channel, step };
            originals.emplace_back (location, controller.cell (location));
        }
        controller.begin ("Draw velocity line");
        repaint();
    }
    void PatternGrid::updateVelocityAnchorPulse (bool finished)
    {
        if (!velocityAnchorPulseTimer.isTimerRunning())
            return;
        if (finished || juce::Time::getMillisecondCounterHiRes() - velocityAnchorPulseStarted >= velocityAnchorPulseMs)
            velocityAnchorPulseTimer.stopTimer();

        constexpr float diameter = 2.0f * (velocityAnchorPulseRadius + 8.0f);
        const auto centre = origin.withX (velocityEdgeX (lineStart));
        repaint (juce::Rectangle<float> (diameter, diameter).withCentre (centre).getSmallestIntegerContainer());
    }
    void PatternGrid::finishVelocityTap()
    {
        velocityTapTimer.stopTimer();
        const auto tap = std::exchange (velocityTap, std::nullopt);
        if (!tap || zoomEditing || !tap->cell.valid() || controller.editing() || controller.source() != displayedSource
            || displayedEpoch != controller.processor.getUiBridge().getDocumentEpoch()
            || displayLayer() != Layer::velocity || controller.selected.any())
            return;
        toggleCell (tap->cell);
    }

    bool PatternGrid::canClickCycleStrip (const juce::ModifierKeys& mods) const
    {
        // Latched Select still lets a cycle-strip click open the existing selection.
        return !controller.selectHeld && !(controller.keyboardModifiersEnabled && mods.isShiftDown()) && !isCopyMode();
    }

    bool PatternGrid::cycleStripContains (Location location, juce::Point<float> position) const
    {
        if (!layout.showsGridCycleStrip())
            return false;
        const auto body = cellBounds (location);
        const auto artwork = layout.cellArtwork (body);
        if (controller.splitCount (location) > 1)
            return body.contains (position) && position.y >= artwork.getY() + artwork.getHeight() * (2.0f / 3.0f - chanceCycleHeightIncrease);
        const auto strip = cycleStripBounds (body.reduced (layout.cellInsetX(), Layout::cellInsetY));
        const auto paintedStrip = cycleStripBounds (artwork);
        return body.contains (position) && position.y >= juce::jmin (strip.getY(), paintedStrip.getY()) - 3.0f;
    }

    int PatternGrid::splitIndexAt (Location location, float x) const
    {
        const auto body = layout.cellArtwork (cellBounds (location));
        const int count = controller.splitCount (location);
        const float width = body.getWidth() / static_cast<float> (count);
        return width > 0.0f ? juce::jlimit (0, count - 1, static_cast<int> ((x - body.getX()) / width)) : 0;
    }

    bool PatternGrid::beginSplitPress (const PresetPress& press, int selectionDelay, bool focused)
    {
        if (!canSetPreset (press))
            return false;
        const auto& cell = controller.cell (press.location);
        const bool split = controller.splitCount (press.location) > 1;
        if (!split && !(focused && layout.usesTouchInspector() && dragLayer == Layer::chance))
            return false;
        const int index = splitIndexAt (press.location, press.position.x);
        const int value = !split ? cell.probability : dragLayer == Layer::velocity ? splitValue (cell, index, controller.isControllerTrack (press.location.channel))
                            : cell.splitGates[static_cast<size_t> (index)].probability();
        splitPress = SplitPress { press, index, value, false, focused };
        if (!focused)
            startTimer (selectionDelay);
        return true;
    }

    void PatternGrid::setSplitProbability (Location location, int index, int value)
    {
        auto cell = controller.cell (location);
        if (!cell.enabled || cell.roll < 2 || index >= cell.roll)
            return;
        cell.splitGates[static_cast<size_t> (index)].setProbability (value);
        controller.editCell (location, cell);
        controller.notify();
    }

    void PatternGrid::dragSplitValue (const juce::MouseEvent& event)
    {
        const auto delta = event.position - splitPress->target.position;
        if (event.getDistanceFromDragStart() >= 6)
            cancelPresetHold();
        if (!splitPress->scrubbing)
        {
            const float verticalSlop = splitPress->focused ? 3.0f / getTransform().mat00
                                                          : juce::jmax (6.0f, std::abs (delta.x));
            if (std::abs (delta.y) < verticalSlop || controller.editing())
                return;
            controller.begin (dragLayer == Layer::velocity ? "Set split velocity" : "Set split probability");
            if (!splitPress)
                return;
            splitPress->scrubbing = true;
            valueStep = splitPress->target.location.step;
            valueVelocity = splitPress->value;
            valueX = splitPress->target.position.x;
        }
        if (canSetPreset (splitPress->target))
        {
            const float travel = valueDistance.update (-delta.y, hasSecondTouch (event));
            if (dragLayer == Layer::velocity)
            {
                if (splitPress->focused)
                {
                    const auto location = splitPress->target.location;
                    const auto height = layout.cellArtwork (cellBounds (location)).getHeight();
                    const bool cc = controller.isControllerTrack (location.channel);
                    auto cell = controller.cell (location);
                    const int value = juce::jlimit (cc ? 0 : 1, 127, splitPress->value + dragOffset (travel, height / 127.0f));
                    setSplitValue (cell, splitPress->index, value, cc);
                    controller.editCell (location, cell);
                    controller.notify();
                    return;
                }
                const auto track = layout.cell (splitPress->target.location);
                const auto location = cellAt (event.position.withY (track.getCentreY()));
                const auto step = location.valid() ? location.step : event.position.x < layout.gridLeft() ? 0 : layout.steps - 1;
                const int minimum = controller.isControllerTrack (splitPress->target.location.channel) ? 0 : 1;
                dragVelocityValues (event.position.x, step, juce::jlimit (minimum, 127, splitPress->value + dragOffset (travel, 1.25f)));
                controller.notify();
            }
            else
            {
                const auto location = splitPress->target.location;
                const bool split = controller.splitCount (location) > 1;
                const auto track = probabilityTrack (layout.cellArtwork (cellBounds (location)), split, layout.showsGridCycleStrip());
                if (splitPress->focused && layout.usesTouchInspector())
                {
                    // Pointer deltas are already in grid coordinates. One visible bar spans 0–100%.
                    const int value = juce::jlimit (0, 100, splitPress->value + juce::roundToInt (travel * 100.0f / juce::jmax (1.0f, track.getHeight())));
                    if (split)
                        setSplitProbability (location, splitPress->index, value);
                    else
                    {
                        auto cell = controller.cell (location);
                        cell.probability = value;
                        controller.editCell (location, cell);
                        controller.notify();
                    }
                    return;
                }
                const float sensitivity = juce::jmax (0.30f, track.getHeight() / 100.0f);
                setSplitProbability (splitPress->target.location, splitPress->index, splitPress->value + dragOffset (travel, sensitivity));
            }
        }
    }

    void PatternGrid::beginVelocityDrawing (int channel)
    {
        const auto index = static_cast<size_t> (channel);
        modVelocity = !lockLanes[index] && (controller.state.playback.channels[index].sound.enabled || hasMelodicMod (channel));
        lineMode = false;
        linePress.reset();
        eraseLocks = false;
        controller.begin (lockLanes[static_cast<size_t> (channel)] ? "Draw Mod" : "Draw velocity");
        anchor = { channel, layout.firstStep };
        if (lockLanes[index] && controller.source() >= 0)
            if (const auto* line = controller.state.playback.sourceSettings[static_cast<size_t> (controller.source())].line (lineChannel(), static_cast<size_t> (lockLanes[index] - 1)))
                lineMode = line->active;
        velocityDrawPoint.reset();
        dragLayer = Layer::velocity;
        drag = Drag::velocityDraw;
        sync();
        velocityDrawTouchTap = false;
        pointerInGrid = false;
        lastHandleClick.reset();
        updateCursor();
        repaint();
    }

    void PatternGrid::finishVelocityDrawing()
    {
        if (drag != Drag::velocityDraw)
            return;
        stopTimer();
        linePress.reset();
        lineMode = modVelocity = false;
        lockLanes[static_cast<size_t> (anchor.channel)] = 0;
        drag = Drag::none;
        sync();
        velocityDrawPoint.reset();
        updateCursor();
        controller.commit();
        repaint();
    }

    juce::Rectangle<float> PatternGrid::velocityDrawingBounds() const
    {
        if (drag != Drag::velocityDraw)
            return {};
        auto visible = juce::Rectangle<float> (layout.gridLeft(), layout.cellsY(), layout.gridWidth(),
                                               layout.trackHeight() * static_cast<float> (layout.visibleTracks()));
        if (viewport != nullptr)
            visible = visible.getIntersection (getLocalArea (viewport, viewport->getLocalBounds().toFloat()));
        // Leave a dismissal strip above and below, including in a pre-existing selection zoom.
        const float height = juce::jmin (6.0f * layout.trackHeight(), 0.75f * visible.getHeight());
        if (modVelocity || lockLanes[static_cast<size_t> (anchor.channel)])
        {
            const int rows = visible.getWidth() < (hasMelodicMod (anchor.channel) ? 1140 : 820) ? 2 : 1;
            const float footer = std::min (visible.getHeight() * 0.37f, rows * 46.0f + 8);
            const float top = std::min (52.0f, visible.getHeight() * 0.28f);
            const float h = std::min (height, visible.getHeight() - footer - top);
            return visible.withHeight (h).translated (0, std::max (top, (visible.getHeight() - h - footer) / 2));
        }
        return visible.withSizeKeepingCentre (visible.getWidth(), height);
    }

    juce::Rectangle<float> PatternGrid::modSoloBounds() const
    {
        if (drag != Drag::velocityDraw || !lockLanes[static_cast<size_t> (anchor.channel)]) return {};
        const auto graph = velocityDrawingBounds();
        const float top = viewport ? std::max (layout.cellsY(), getLocalArea (viewport, viewport->getLocalBounds().toFloat()).getY()) : layout.cellsY();
        const float side = std::clamp (graph.getY() - top - 10.0f, 1.0f, 42.0f);
        return { graph.getRight() - side, graph.getY() - 8.0f - side, side, side };
    }

    juce::Rectangle<float> PatternGrid::modModeBounds (bool line) const
    {
        const auto solo = modSoloBounds();
        if (solo.isEmpty()) return {};
        const float width = layout.compact ? 62.0f : 76.0f;
        return solo.withWidth (width).withX (solo.getX() - 10 - (line ? width : 2 * width));
    }

    juce::Rectangle<float> PatternGrid::modButtonBounds (int index) const
    {
        if (drag != Drag::velocityDraw) return {};
        const int lane = lockLanes[static_cast<size_t> (anchor.channel)];
        if (!lane && !modVelocity) return {};
        const bool synth = hasMelodicMod (anchor.channel);
        const int count = static_cast<int> (MelodicRack::lanesFor (synth).size()) + 1 + (!synth && lane == 2 ? 1 : 0);
        if (index >= count) return {};
        const auto graph = velocityDrawingBounds();
        const int rows = graph.getWidth() < (synth ? 1140 : 820) ? 2 : 1;
        const int columns = (count + rows - 1) / rows;
        const float w = graph.getWidth() / static_cast<float> (columns);
        const float bottom = viewport ? getLocalArea (viewport, viewport->getLocalBounds().toFloat()).getBottom() : static_cast<float> (getHeight());
        const float h = std::clamp ((bottom - graph.getBottom() - 6) / static_cast<float> (rows), 10.0f, 46.0f);
        return juce::Rectangle<float> (graph.getX() + w * static_cast<float> (index % columns),
            graph.getBottom() + 5 + h * static_cast<float> (index / columns), w, h).reduced (2);
    }

    void PatternGrid::drawVelocity (juce::Point<float> point)
    {
        const auto track = velocityDrawingBounds();
        if (lockLanes[static_cast<size_t> (anchor.channel)])
            return drawLocks (point, track);
        const auto previous = velocityDrawPoint.value_or (point);
        if (!track.contains (point))
        {
            velocityDrawPoint.reset();
            repaint();
            return;
        }
        velocityDrawPoint = point;
        // Connect consecutive positions inside the track so a fast sweep still reaches every active hit.
        const auto start = track.contains (previous) ? previous : point;
        const float left = juce::jmin (start.x, point.x);
        const float right = juce::jmax (start.x, point.x);
        const auto loop = controller.loop (anchor.channel);
        const bool cc = controller.isControllerTrack (anchor.channel);
        const int first = loop.loopStart;
        const int last = juce::jmin (layout.firstStep + layout.visibleSteps(), loop.loopStart + loop.loopLength);
        bool changed = false;
        for (int step = first; step < last; ++step)
        {
            const Location location { anchor.channel, step };
            auto cell = controller.cell (location);
            if (!cell.enabled || (step < layout.firstStep && displayedSpan (location) == 1))
                continue;
            const auto body = cellBounds (location).withY (track.getY()).withHeight (track.getHeight());
            const auto originalCell = cell;
            const int roll = controller.splitCount (location);
            for (int part = 0; part < roll; ++part)
            {
                const auto bounds = splitSegment (body, roll, part).getIntersection (track);
                if (bounds.isEmpty() || bounds.getRight() <= left || bounds.getX() > right)
                    continue;
                const float x = bounds.contains (point) ? point.x : juce::jlimit (left, right, bounds.getCentreX());
                const float fraction = juce::approximatelyEqual (start.x, point.x) ? 1.0f : (x - start.x) / (point.x - start.x);
                const int velocity = velocityAtY (start.y + fraction * (point.y - start.y));
                if (roll == 1)
                    cell = withValue (cell, Layer::velocity, velocity, cc);
                else
                    setSplitValue (cell, part, velocity, cc);
            }
            if (cell != originalCell)
            {
                controller.editCell (location, cell);
                changed = true;
            }
        }
        if (changed)
            controller.notify();
        repaint (track.withLeft (0).getSmallestIntegerContainer().expanded (6));
    }

    void PatternGrid::dragVelocityValues (float x, int step, int velocity)
    {
        const auto loop = controller.loop (anchor.channel);
        const bool cc = controller.isControllerTrack (anchor.channel);
        const int loopEnd = loop.loopStart + loop.loopLength;
        step = juce::jlimit (loop.loopStart, loopEnd - 1, step);
        const int first = juce::jmin (valueStep, step);
        const int last = juce::jmax (valueStep, step);
        const float left = juce::jmin (valueX, x);
        const float right = juce::jmax (valueX, x);
        const auto interpolate = [&] (float fraction)
        {
            return jsRound (static_cast<float> (valueVelocity) + fraction * static_cast<float> (velocity - valueVelocity));
        };
        // Use the painted split geometry, since a spanned or swung hit can cross grid slots.
        for (int s = loop.loopStart; s < loopEnd; ++s)
        {
            const Location location { anchor.channel, s };
            auto next = controller.cell (location);
            if (next.enabled && next.roll > 1)
            {
                const auto body = layout.cellArtwork (cellBounds (location));
                if (body.getRight() <= left || body.getX() > right)
                    continue;
                for (int part = 0; part < next.roll; ++part)
                {
                    const auto segment = splitSegment (body, next.roll, part);
                    if (segment.getRight() <= left || segment.getX() > right)
                        continue;
                    const bool underPointer = x >= segment.getX() && x < segment.getRight();
                    const float sampleX = underPointer ? x : juce::jlimit (left, right, segment.getCentreX());
                    const int drawn = interpolate (juce::approximatelyEqual (valueX, x) ? 1.0f : (sampleX - valueX) / (x - valueX));
                    setSplitValue (next, part, drawn, cc);
                }
            }
            else
            {
                if (s < first || s > last || coveringSpan (location).valid())
                    continue;
                if (!next.enabled && !cc)
                    next = Cell { .enabled = true, .soundLocks = next.soundLocks };
                else
                    next.enabled = true;
                const float fraction = step == valueStep ? 1.0f : static_cast<float> (s - valueStep) / static_cast<float> (step - valueStep);
                next = withValue (next, Layer::velocity, interpolate (fraction), cc);
            }
            controller.editCell (location, next);
        }
        valueStep = step;
        valueVelocity = velocity;
        valueX = x;
    }

    bool PatternGrid::isInspectorFlickCandidate (const juce::MouseEvent& event, const PresetPress& start) const
    {
        const auto travel = event.position - start.position;
        const float vertical = std::abs (travel.y);
        const int elapsed = event.getLengthOfMousePress();
        // Give small initial movements room to establish a direction. Once a scrub takes over,
        // a faster movement later in the same gesture cannot reopen the flick candidate.
        return elapsed <= inspectorFlickMs
            && std::abs (travel.x) <= juce::jmax (5.0f, vertical * 0.85f)
            && (elapsed < 80 || vertical < 6.0f || vertical >= static_cast<float> (elapsed) * inspectorFlickSpeed);
    }

    bool PatternGrid::finishInspectorFlick (const juce::MouseEvent& event)
    {
        const auto start = std::exchange (inspectorFlick, std::nullopt);
        if (!start)
            return false;
        const auto travel = event.position - start->position;
        const float minimumTravel = juce::jlimit (12.0f, 18.0f, layout.cellHeight() * 0.32f);
        if (!isInspectorFlickCandidate (event, *start) || std::abs (travel.y) < minimumTravel
            || !canSetPreset (*start) || (controller.editing() && !addedTouchStep))
        {
            if (travel.getDistanceFromOrigin() >= inspectorFlickSlop)
                mouseDrag (event);
            return false;
        }

        gesturePointer.reset();
        stopTimer();
        cancelPresetHold();
        pendingVelocityEdge.reset();
        cyclePress.reset();
        splitPress.reset();
        touchAddAfterDeselect.reset();
        addedTouchStep = false;
        drag = Drag::none;
        controller.clearSplitCycleSelection();
        const auto key = static_cast<size_t> (start->location.key());
        const bool empty = !controller.cell (start->location).enabled;
        const bool fillEmptySelection = empty && initialSelection.test (key) && initialSelection.count() > 1;
        if (empty && !fillEmptySelection)
            toggleCellsFromClick (start->location, false);
        controller.selected = initialSelection.test (key) ? initialSelection : Selection {};
        controller.selected.set (key);
        controller.commit();
        controller.notify();
        updateCursor();
        repaint();
        if (openStepInspector)
            openStepInspector (fillEmptySelection);
        return true;
    }

    void PatternGrid::mouseDrag (const juce::MouseEvent& e)
    {
        if (viewport != nullptr && viewport->dragPan (e))
            return;
        if (muteMode)
        {
            dragMuteGesture (e);
            return;
        }
        if (!gesturePointer || *gesturePointer != e.source)
            return;

        if (drag == Drag::soundDraw)
        {
            if (pendingLockDrag && e.getDistanceFromDragStart() < 4) return;
            pendingLockDrag = false;
            if (modLine)
            {
                current = e.position;
                return drawModLine();
            }
            const auto hit = layout.at (e.position.withY (layout.cell (anchor).getCentreY()));
            if (hit.valid())
            {
                auto& steps = controller.lockSelection.steps;
                steps.reset();
                for (int s = std::min (anchor.step, hit.step); s <= std::max (anchor.step, hit.step); ++s)
                    steps.set (static_cast<size_t> (s));
            }
            if (selectLocks)
            {
                controller.notify();
                repaint();
                return;
            }
            return drawLocks (e.position, layout.cell (anchor));
        }
        if (drag == Drag::velocityDraw)
        {
            mouseMove (e);
            if (lineMode) return dragLine (e.position);
            if (e.mods.isLeftButtonDown() && e.getDistanceFromDragStart() >= 4)
            {
                velocityDrawTouchTap = false;
                drawVelocity (e.position);
            }
            return;
        }
        current = e.position;
        modifiers = e.mods;
        if (presetMenu != nullptr && presetMenu->isTrackingPress())
        {
            presetMenu->track (presetMenu->getLocalPoint (this, e.getPosition()));
            return;
        }
        if (inspectorFlick)
        {
            if (isInspectorFlickCandidate (e, *inspectorFlick))
            {
                if (origin.getDistanceFrom (current) >= inspectorFlickSlop)
                    stopTimer();
                return;
            }
            inspectorFlick.reset();
        }
        if (splitPress)
        {
            const auto delta = current - origin;
            if (delta.getDistanceFromOrigin() >= 4.0f)
                stopTimer();
            const bool painting = !splitPress->focused && !splitPress->scrubbing && std::abs (delta.x) >= 4.0f && std::abs (delta.x) > std::abs (delta.y)
                                  && !controller.editing() && canSetPreset (splitPress->target);
            if (!painting)
            {
                dragSplitValue (e);
                return;
            }
            splitPress.reset();
            cancelPresetHold();
            original = controller.cell (anchor);
            drag = Drag::pending;
        }
        if (presetPress)
        {
            const auto delta = current - origin;
            const auto slot = layout.at (current);
            const bool crossedStep = touchStepPreview.valid() && std::abs (delta.x) >= 4.0f && std::abs (delta.x) > std::abs (delta.y)
                                     && slot.channel == anchor.channel && slot.step != anchor.step;
            const bool tabletVelocityScrub = layout.touchTracks && !layout.compact && dragLayer == Layer::velocity && drag == Drag::pending
                                             && anchor.valid() && original.enabled && std::abs (delta.y) >= 4.0f && std::abs (delta.y) >= std::abs (delta.x);
            const float slop = drag == Drag::heldSelection ? 5.0f : touchPresetPressSlop;
            if (!crossedStep && !tabletVelocityScrub && delta.getDistanceFromOrigin() < slop)
                return;
            cancelPresetHold();
        }
        if (cyclePress && cyclePress->position.getDistanceFrom (current) >= (drag == Drag::pending ? 5.0f : presetPressSlop))
            cyclePress.reset();
        if ((addedTouchStep && drag == Drag::pending) || touchAddAfterDeselect)
        {
            const auto delta = current - origin;
            const auto slot = layout.at (current);
            const bool crossedStep = std::abs (delta.x) >= 4.0f && std::abs (delta.x) > std::abs (delta.y)
                && slot.channel == anchor.channel && slot.step != anchor.step;
            if (!crossedStep && delta.getDistanceFromOrigin() < touchPresetPressSlop)
                return;
            touchAddAfterDeselect.reset();
        }
        if (origin.getDistanceFrom (current) >= 4.0f)
            stopTimer();
        if (drag == Drag::none)
            return;
        if (drag == Drag::marquee)
        {
            if (origin.getDistanceFrom (current) >= 5.0f)
                updateSelection();
            return;
        }
        if (drag == Drag::loopStart || drag == Drag::loopEnd)
        {
            const int delta = jsRound ((current.x - origin.x) / layout.cellWidth());
            int start = initialLoop.loopStart, end = start + initialLoop.loopLength - 1;
            if (drag == Drag::loopStart)
                start = juce::jlimit (0, end, start + delta);
            else
                end = juce::jlimit (start, layout.steps - 1, end + delta);
            controller.command ("channel_loop_length", { anchor.channel + 1, end - start + 1, start + 1 });
            return;
        }
        const int targetTrack = layout.firstTrack + juce::jlimit (0, layout.visibleTracks() - 1,
            static_cast<int> (std::floor ((current.y - layout.cellsY()) / layout.trackHeight())));
        target = { layout.channelForTrack (targetTrack), juce::jlimit (layout.firstStep, layout.firstStep + layout.visibleSteps() - 1, layout.firstStep + static_cast<int> (std::floor ((current.x - layout.gridLeft()) / layout.cellWidth()))) };
        if (drag == Drag::heldSelection)
        {
            if (origin.getDistanceFrom (current) < 5.0f)
                return;
            drag = Drag::move;
            controller.begin ("Move cells");
        }
        if (drag == Drag::pending)
        {
            const float scale = pendingVelocityEdge && zoomEditing ? juce::jmax (1.0f, getTransform().mat00) : 1.0f;
            if (origin.getDistanceFrom (current) * scale < (selectedAtStart ? 5.0f : 4.0f))
                return;
            const auto edge = std::exchange (pendingVelocityEdge, std::nullopt);
            const bool tabletTouch = !e.source.isMouse() && layout.touchTracks && layout.hasVelocityLines();
            if (edge && (zoomEditing || !tabletTouch || isVelocityGutter (*edge, origin.x)))
                beginVelocityLine (*edge);
            else
            {
                if (!anchor.valid())
                {
                    drag = Drag::none;
                    return;
                }
                if (selectedAtStart && isCopyMode())
                    drag = Drag::copy;
                else if (selectedAtStart)
                {
                    const bool selectMode = controller.selectLatched || controller.selectHeld;
                    const bool vertical = std::abs (current.y - origin.y) > std::abs (current.x - origin.x);
                    const bool adjustValue = (dragLayer == Layer::chance && vertical && (!selectMode || controller.optionDown (e.mods) || controller.chanceHeld));
                    drag = adjustValue ? Drag::value : Drag::move;
                }
                else
                    drag = std::abs (current.x - origin.x) > std::abs (current.y - origin.y) ? Drag::paint : Drag::value;
                controller.begin ("Edit cells");
            }
        }
        if (drag == Drag::move || drag == Drag::copy)
        {
            drag = isCopyMode() ? Drag::copy : Drag::move;
            updateCursor();
            if (displayedSpan (anchor) > 1)
            {
                const int originStep = layout.firstStep + static_cast<int> (std::floor ((origin.x - layout.gridLeft()) / layout.cellWidth()));
                target.step = juce::jlimit (0, layout.steps - 1, target.step - (originStep - anchor.step));
            }
            repaint();
            return;
        }
        if (drag == Drag::paint)
        {
            const auto loop = controller.loop (anchor.channel);
            const bool enable = !original.enabled;
            for (int s = juce::jmax (loop.loopStart, juce::jmin (anchor.step, target.step)); s <= juce::jmin (loop.loopStart + loop.loopLength - 1, juce::jmax (anchor.step, target.step)); ++s)
            {
                const Location location { anchor.channel, s };
                if (controller.cell (location).enabled == enable || (enable && coveringSpan (location).valid()))
                    continue;
                auto cell = controller.isControllerTrack (location.channel) ? controller.cell (location) : Cell {};
                cell.enabled = enable;
                cell.soundLocks = controller.cell (location).soundLocks;
                controller.editCell (location, cell);
            }
        }
        else if (drag == Drag::value)
        {
            const float sensitivity = dragLayer == Layer::velocity ? 1.25f : 2.0f;
            const int offset = dragOffset (valueDistance.update (origin.y - current.y, hasSecondTouch (e)), sensitivity);
            const bool cc = controller.isControllerTrack (anchor.channel);
            if (dragLayer == Layer::velocity && !selectedAtStart)
                dragVelocityValues (current.x, target.step, juce::jlimit (cc ? 0 : 1, 127, cellValue (original, dragLayer, cc) + offset));
            else
                for (const auto& [p, c] : originals)
                {
                    const bool ccTrack = controller.isControllerTrack (p.channel);
                    auto next = withValue (c, dragLayer, cellValue (c, dragLayer, ccTrack) + offset, ccTrack);
                    if (!selectedAtStart)
                        next.enabled = true;
                    controller.editCell (p, next);
                }
        }
        else if (drag == Drag::velocityLine)
        {
            const auto endEdge = velocityLineEnd();
            const int boundary = lineStart.step;
            const int endBoundary = endEdge.step;
            const int velocity = velocityAtY (current.y);
            const int start = endBoundary > boundary ? boundary : boundary - 1;
            const int end = endBoundary > boundary ? endBoundary - 1 : endBoundary;
            const float leftEdge = velocityEdgeX (lineStart);
            const float rightEdge = velocityEdgeX (endEdge);
            const float left = juce::jmin (leftEdge, rightEdge);
            const float right = juce::jmax (leftEdge, rightEdge);
            for (const auto& [p, c] : originals)
            {
                auto next = c;
                if (endEdge != lineStart)
                {
                    const bool cc = controller.isControllerTrack (p.channel);
                    if (c.enabled && c.roll > 1 && right > left)
                    {
                        const auto body = layout.cellArtwork (cellBounds (p));
                        for (int part = 0; part < c.roll; ++part)
                        {
                            const auto segment = splitSegment (body, c.roll, part);
                            if (segment.getRight() <= left + 0.01f || segment.getX() >= right - 0.01f)
                                continue;
                            const float fraction = juce::jlimit (0.0f, 1.0f, (segment.getCentreX() - leftEdge) / (rightEdge - leftEdge));
                            const int drawn = jsRound (static_cast<float> (lineVelocity) + fraction * static_cast<float> (velocity - lineVelocity));
                            setSplitValue (next, part, drawn, cc);
                        }
                    }
                    else if (endBoundary != boundary && p.step >= juce::jmin (start, end) && p.step <= juce::jmax (start, end)
                             && !coveringSpan (p).valid())
                    {
                        const float fraction = static_cast<float> (std::abs (p.step - start)) / static_cast<float> (juce::jmax (1, std::abs (end - start)));
                        next = withValue (next, Layer::velocity,
                                          jsRound (static_cast<float> (lineVelocity) + fraction * static_cast<float> (velocity - lineVelocity)), cc);
                    }
                }
                controller.editCell (p, next);
            }
            // The endpoints can move even when no cell value changes.
            repaint();
        }
        controller.notify();
    }
    void PatternGrid::mouseUp (const juce::MouseEvent& e)
    {
        if (viewport != nullptr && viewport->endPan (e))
            return;
        if (muteMode)
        {
            endMuteGesture (e);
            return;
        }
        if (!gesturePointer || *gesturePointer != e.source)
            return;
        const bool copyOnRelease = std::exchange (touchCopyDrag, false);
        if (finishInspectorFlick (e))
            return;
        gesturePointer.reset();
        const bool alreadyAdded = std::exchange (addedTouchStep, false);
        touchAddAfterDeselect.reset();

        stopTimer();
        updateVelocityAnchorPulse (true);
        cancelPresetHold();
        modifiers = e.mods;
        if (drag == Drag::soundDraw)
        {
            drag = Drag::none;
            velocityDrawPoint.reset();
            controller.commit();
            controller.notify();
            repaint();
            return;
        }
        if (drag == Drag::velocityDraw)
        {
            mouseMove (e);
            if (linePress && linePress->segment && !linePress->moved && lineMode)
            {
                auto line = linePress->original;
                const auto graph = lineGraph();
                const size_t i = linePress->index;
                const auto a = line.nodes[i], b = line.nodes[i + 1];
                const int x = juce::roundToInt ((linePress->down.x - graph.getX()) * ModLine::extent / std::max (1.0f, graph.getWidth()));
                if (a.x < x && x < b.x && line.nodes.size() < ModLine::maxNodes)
                {
                    const auto lane = MelodicRack::lanesFor (hasMelodicMod (anchor.channel))[line.lane];
                    const int code = juce::roundToInt (line.sample (static_cast<float> (x), lane.high - lane.low + 1));
                    const float t = static_cast<float> (x - a.x) / static_cast<float> (b.x - a.x);
                    const auto bend = static_cast<float> (a.bend);
                    line.nodes[i].bend = juce::roundToInt (bend * t * t);
                    line.nodes.insert (line.nodes.begin() + static_cast<ptrdiff_t> (i + 1),
                                       { x, code, juce::roundToInt (bend * (1 - t) * (1 - t)) });
                    writeLine (line);
                }
            }
            linePress.reset();
            updateCursor();
            velocityDrawPoint.reset();
            repaint();
            return;
        }
        if (presetMenu != nullptr && presetMenu->isTrackingPress())
        {
            presetMenu->release (e.position);
            return;
        }
        if (const auto heldSplit = std::exchange (splitPress, std::nullopt))
        {
            const bool touch = !e.source.isMouse();
            if (heldSplit->scrubbing)
                controller.commit();
            else if (!heldSplit->focused && heldSplit->target.position.getDistanceFrom (e.position) < (touch ? touchPresetPressSlop : presetPressSlop)
                     && canSetPreset (heldSplit->target) && heldSplit->index < controller.cell (heldSplit->target.location).roll)
                toggleCell (heldSplit->target.location);
            return;
        }
        if (const auto press = std::exchange (cyclePress, std::nullopt))
        {
            drag = Drag::none;
            const bool touch = !e.source.isMouse();
            if (press->position.getDistanceFrom (e.position) < (touch ? touchPresetPressSlop : presetPressSlop) && canSetPreset (*press))
            {
                const auto step = static_cast<size_t> (press->location.key());
                if (controller.splitCount (press->location) > 1)
                    controller.selectSplitCycle (press->location, splitIndexAt (press->location, press->position.x));
                else if (!controller.selected.test (step))
                {
                    controller.selected.reset();
                    controller.selected.set (step);
                }
                controller.notify();
            }
            updateCursor();
            repaint();
            return;
        }
        controller.clearSplitCycleSelection();
        if (drag == Drag::move || drag == Drag::copy)
            drag = copyOnRelease || isCopyMode() ? Drag::copy : Drag::move;
        if (drag == Drag::marquee && anchor.valid() && !controller.cell (anchor).enabled
            && !e.mouseWasDraggedSinceMouseDown() && origin.getDistanceFrom (e.position) < 5.0f)
            updateSelection();
        if (drag == Drag::loopStart || drag == Drag::loopEnd)
        {
            const auto previous = std::exchange (lastHandleClick, std::nullopt);
            if (!e.mouseWasDraggedSinceMouseDown() && origin.getDistanceFrom (e.position) < 4.0f)
            {
                if (previous && previous->channel == anchor.channel && previous->side == drag
                    && (e.mouseDownTime - previous->time).inMilliseconds() <= juce::MouseEvent::getDoubleClickTimeout())
                {
                    const int delta = drag == Drag::loopStart ? -1 : 1;
                    drag = Drag::none;
                    controller.commit();
                    controller.shift (anchor.channel, delta);
                    updateCursor();
                    repaint();
                    return;
                }
                lastHandleClick = HandleClick { anchor.channel, drag, e.mouseDownTime };
            }
        }
        // Tablet taps inside a step edit immediately. A gutter tap can still start a double-tap to draw.
        const bool tabletStepTap = !e.source.isMouse() && layout.touchTracks && !layout.compactOnPhone && anchor.valid();
        if (drag == Drag::pending && pendingVelocityEdge && (zoomEditing || (!e.mouseWasDraggedSinceMouseDown() && !tabletStepTap)))
        {
            if (!e.mouseWasDraggedSinceMouseDown())
            {
                if (pressedVelocityMarker == pendingVelocityEdge && controller.source() == displayedSource
                    && displayedEpoch == controller.processor.getUiBridge().getDocumentEpoch())
                {
                    const int channel = pendingVelocityEdge->channel;
                    pendingVelocityEdge.reset();
                    pressedVelocityMarker.reset();
                    beginVelocityDrawing (channel);
                    return;
                }
                velocityTap = VelocityTap { *pendingVelocityEdge, anchor, origin, e.mouseDownTime, !e.source.isMouse() };
                const int remaining = juce::MouseEvent::getDoubleClickTimeout() - e.getLengthOfMousePress();
                if (remaining > 0)
                    velocityTapTimer.startTimer (remaining);
                else
                    finishVelocityTap();
            }
        }
        else if (drag == Drag::pending && anchor.valid() && dismissSelectionOnClick)
        {
            controller.selected.reset();
            copySelection = false;
            controller.cancelSelect();
        }
        else if (drag == Drag::pending && anchor.valid() && !alreadyAdded && !(selectedAtStart && isCopyMode() && !additive))
        {
            if (selectedAtStart && additive)
            {
                if (controller.cell (anchor).enabled)
                    controller.selected.reset (static_cast<size_t> (anchor.key()));
                else
                    controller.selected.reset();
            }
            else
                toggleCellsFromClick (anchor, selectedAtStart);
        }
        if ((drag == Drag::move || drag == Drag::copy) && target.valid())
            controller.moveSelection (anchor, target, drag == Drag::copy);
        drag = Drag::none;
        updateCursor();
        controller.commit();
        controller.notify();
        repaint();
        if (std::exchange (revealHeaderOnRelease, false) && revealGridHeader)
            revealGridHeader();
    }
    void PatternGrid::cancelGesture()
    {
        const bool drawing = drag == Drag::velocityDraw;
        if (drawing) lockLanes[static_cast<size_t> (anchor.channel)] = 0;
        lineMode = modVelocity = false;
        linePress.reset();
        if (const auto sweep = std::exchange (liveSweep, std::nullopt))
            publishMix (sweep->source, sweep->before);
        muteGesture.reset();
        clearCyclePreview();
        gesturePointer.reset();
        touchCopyDrag = false;
        inspectorFlick.reset();
        addedTouchStep = false;
        revealHeaderOnRelease = false;
        touchAddAfterDeselect.reset();
        const bool chanceWasHeld = std::exchange (controller.chanceHeld, false);
        stopTimer();
        pendingVelocityEdge.reset();
        updateVelocityAnchorPulse (true);
        velocityTapTimer.stopTimer();
        velocityTap.reset();
        velocityDrawPoint.reset();
        cancelPresetHold();
        cyclePress.reset();
        splitPress.reset();
        if (presetMenu != nullptr)
            presetMenu->close();
        clearHoverMarker();
        drag = Drag::none;
        trackSwipe.reset();
        lastHandleClick.reset();
        updateCursor();
        controller.cancel();
        if (drawing)
            sync();
        if (chanceWasHeld)
            controller.notify();
        repaint();
    }

    void PatternGrid::cancelPresetHold()
    {
        presetHoldTimer.stopTimer();
        presetPress.reset();
        clearTouchStepPreview();
    }

    void PatternGrid::openHeldPreset()
    {
        const auto remaining = juce::roundToInt (std::ceil (presetHoldDeadline - juce::Time::getMillisecondCounterHiRes()));
        if (remaining > 0)
        {
            // JUCE's shared timer can include time elapsed before this press when its queue is busy.
            presetHoldTimer.startTimer (remaining);
            return;
        }
        presetHoldTimer.stopTimer();
        clearTouchStepPreview();
        const auto press = std::exchange (presetPress, std::nullopt);
        if (!press || !canSetPreset (*press))
            return;

        stopTimer();
        if (drag == Drag::velocityLine)
            controller.cancel();
        drag = Drag::none;
        pendingVelocityEdge.reset();
        cyclePress.reset();
        splitPress.reset();
        controller.selected = initialSelection;
        showCellPresets (*press, true);
        controller.notify();
        updateCursor();
        repaint();
    }

    bool PatternGrid::canSetPreset (const PresetPress& press) const
    {
        const auto location = press.location;
        if (press.source != controller.source() || press.epoch != controller.processor.getUiBridge().getDocumentEpoch()
            || !location.valid() || !layout.channelVisible (location.channel)
            || location.step >= layout.firstStep + layout.visibleSteps()
            || location.step + displayedSpan (location) <= layout.firstStep)
            return false;
        const auto loop = controller.loop (location.channel);
        return location.step >= loop.loopStart && location.step < loop.loopStart + loop.loopLength
            && (controller.cell (location).enabled || (press.allowEmpty && !coveringSpan (location).valid()));
    }

    void PatternGrid::showCellPresets (PresetPress press, bool touch)
    {
        if (presetMenu == nullptr)
            presetMenu = std::make_unique<PresetMenu> (*this);
        presetMenu->open (press, touch);
    }

    juce::Component* PatternGrid::openPresetMenu() const
    {
        return presetMenu != nullptr && presetMenu->isVisible() ? presetMenu.get() : nullptr;
    }

    GridViewport::GridViewport (PatternGrid& patternGrid) : grid (patternGrid)
    {
        setComponentID ("patternGridViewport");
        setOpaque (true);
        grid.viewport = this;
        addAndMakeVisible (grid);
    }

    void GridViewport::paint (juce::Graphics& g)
    {
        g.fillAll (gridBackdropColour());
    }

    void GridViewport::setLayout (const Layout& next)
    {
        if (hasZoomCanvas() && (focusSource != grid.controller.source() || focusEpoch != grid.controller.state.documentEpoch))
        {
            base = next;
            resetZoom();
            return;
        }
        if (base == next)
            return;
        base = next;
        resized();
    }

    void GridViewport::resized()
    {
        clearPan();
        if (animation.isTimerRunning() && !zoomed)
        {
            resetZoom();
            return;
        }
        animation.stopTimer();
        layoutCanvas();
        applyCamera (zoomed ? zoomCamera : normalCamera);
        grid.setInterceptsMouseClicks (true, true);
    }

    void GridViewport::visibilityChanged()
    {
        if (!isVisible())
            clearPan();
        grid.setVisible (isVisible());
    }

    bool GridViewport::canZoom() const
    {
        return isZoomed() || (grid.controller.source() >= 0 && grid.controller.selected.any() && getWidth() > 24 && getHeight() > 24);
    }

    bool GridViewport::toggleZoom()
    {
        grid.controller.finishWheelEdit();
        if (zoomed && !grid.gesturePointer)
        {
            clearPan();
            grid.finishVelocityTap();
            grid.finishVelocityDrawing();
        }
        if (!canZoom() || mousePan || touchPanning || grid.hasActiveGesture() || grid.controller.editing())
            return false;

        if (zoomed)
        {
            zoomed = false;
            animateTo (normalCamera);
            return true;
        }

        // Reversing the animation keeps the same canvas and starts from the current view.
        if (!hasZoomCanvas())
        {
            focusCells = grid.controller.selected;
            focusSource = grid.controller.source();
            focusEpoch = grid.controller.state.documentEpoch;
            layoutCanvas();
            if (!hasZoomCanvas())
                return false;
            applyCamera (normalCamera);
        }
        zoomed = true;
        animateTo (zoomCamera);
        return true;
    }

    void GridViewport::resetZoom()
    {
        animation.stopTimer();
        clearPan();
        focusCells.reset();
        zoomed = wholePattern = false;
        layoutCanvas();
        applyCamera (normalCamera);
        grid.setInterceptsMouseClicks (true, true);
    }

    bool GridViewport::containsCell (Location location) const
    {
        const auto bounds = getLocalArea (&grid, grid.cellBounds (location));
        return !bounds.isEmpty() && getLocalBounds().toFloat().contains (bounds.getCentre());
    }

    void GridViewport::layoutCanvas()
    {
        grid.layout = base;
        normalCamera = {};
        if (!hasZoomCanvas())
        {
            grid.setBounds (getLocalBounds());
            return;
        }

        juce::Rectangle<float> selection;
        for (int ch = 0; ch < base.channels; ++ch)
            for (int step = 0; step < base.steps; ++step)
            {
                const Location location { ch, step };
                if (focusCells.test (static_cast<size_t> (location.key())))
                    selection = selection.getUnion (base.cell (location).getUnion (grid.cellBounds (location)));
            }

        const auto available = getLocalBounds().toFloat().reduced (12.0f);
        if (selection.isEmpty() || available.isEmpty())
        {
            resetZoom();
            return;
        }

        // Leave one step and one track of context on each side of a single cell.
        const float stepWidth = base.cellWidth(), trackHeight = base.trackHeight();
        const auto frame = focusCells.count() == 1 ? selection.expanded (stepWidth, trackHeight) : selection;
        const float scale = 0.9f * juce::jmin (available.getWidth() / frame.getWidth(), available.getHeight() / frame.getHeight());
        const auto view = (getLocalBounds().toFloat() / scale).withCentre (selection.getCentre());
        const auto stepAt = [&] (float x) { return static_cast<float> (base.firstStep) + (x - base.gridLeft()) / stepWidth; };
        const auto trackAt = [&] (float y) { return static_cast<float> (base.firstTrack) + (y - base.cellsY()) / trackHeight; };
        const int baseEndStep = base.firstStep + juce::roundToInt (base.gridWidth() / stepWidth);
        const int baseEndTrack = base.firstTrack + base.visibleTracks();

        // Extend the existing page only as far as the camera can see, until the user pans.
        const int firstStep = wholePattern ? 0 : juce::jlimit (0, base.firstStep, static_cast<int> (std::floor (stepAt (view.getX()))));
        const int firstTrack = wholePattern ? 0 : juce::jlimit (0, base.firstTrack, static_cast<int> (std::floor (trackAt (view.getY()))));
        const int endStep = juce::jmax (baseEndStep, wholePattern ? base.steps
            : juce::jmin (base.steps, static_cast<int> (std::ceil (stepAt (view.getRight())))));
        const int endTrack = juce::jmax (baseEndTrack, wholePattern ? base.channels
            : juce::jmin (base.channels, static_cast<int> (std::ceil (trackAt (view.getBottom())))));

        if (firstStep != base.firstStep || endStep != baseEndStep || firstTrack != base.firstTrack || endTrack != baseEndTrack)
        {
            grid.layout.firstStep = firstStep;
            grid.layout.firstTrack = firstTrack;
            grid.layout.gridExtent = Layout::GridExtent { endStep - firstStep, endTrack - firstTrack, stepWidth, trackHeight, base.gridLeft() };
            normalCamera.offset = { static_cast<float> (firstStep - base.firstStep) * stepWidth,
                                    static_cast<float> (firstTrack - base.firstTrack) * trackHeight };
        }
        const int extraWidth = juce::roundToInt (grid.layout.gridWidth() - base.gridWidth());
        const int extraHeight = juce::roundToInt (static_cast<float> (grid.layout.visibleTracks() - base.visibleTracks()) * trackHeight);
        grid.setBounds (0, 0, getWidth() + extraWidth, getHeight() + extraHeight);
        zoomCamera = { scale, available.getCentre() - (selection.getCentre() - normalCamera.offset) * scale };
    }

    void GridViewport::applyCamera (Camera next)
    {
        camera = next;
        grid.zoomEditing = zoomed;
        grid.setTransform (juce::AffineTransform::scale (camera.scale).translated (camera.offset.x, camera.offset.y));
    }

    void GridViewport::animateTo (Camera target)
    {
        clearPan();
        grid.clearHoverMarker();
        grid.setInterceptsMouseClicks (false, false);
        startCamera = camera;
        endCamera = target;
        animationStart = juce::Time::getMillisecondCounterHiRes();
        animation.startTimerHz (60);
    }

    void GridViewport::advanceAnimation()
    {
        constexpr double durationMs = 170.0;
        const float t = static_cast<float> ((juce::Time::getMillisecondCounterHiRes() - animationStart) / durationMs);
        if (t < 1.0f)
        {
            const float eased = t * t * (3.0f - 2.0f * t);
            applyCamera ({ startCamera.scale + (endCamera.scale - startCamera.scale) * eased,
                           startCamera.offset + (endCamera.offset - startCamera.offset) * eased });
            return;
        }
        if (!zoomed)
        {
            resetZoom();
            grid.sync();
            return;
        }
        animation.stopTimer();
        applyCamera (endCamera);
        grid.setInterceptsMouseClicks (true, true);
    }

    void GridViewport::mouseDown (const juce::MouseEvent& event) { beginPan (event); }
    void GridViewport::mouseDrag (const juce::MouseEvent& event) { dragPan (event); }
    void GridViewport::mouseUp (const juce::MouseEvent& event) { endPan (event); }
    void GridViewport::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) { scrollPan (event, wheel); }

    bool GridViewport::beginPan (const juce::MouseEvent& event)
    {
        if (!zoomed || animation.isTimerRunning())
            return false;

        const auto position = event.getEventRelativeTo (this).position;
        if (event.source.isMouse())
        {
            if (!event.mods.isMiddleButtonDown() || grid.hasActiveGesture() || grid.controller.editing())
                return false;
            mousePan = position;
            grid.clearHoverMarker();
            return true;
        }

        if (!panTouches[0])
        {
            panTouches[0] = Touch { event.source.getIndex(), position };
            if (!touchPanning)
                selectionBeforeTouch = grid.controller.selected;
            return touchPanning;
        }
        if (!panTouches[1] && panTouches[0]->index != event.source.getIndex())
        {
            panTouches[1] = Touch { event.source.getIndex(), position };
            if (!std::exchange (touchPanning, true))
            {
                grid.cancelGesture();
                if (grid.controller.selected != selectionBeforeTouch)
                {
                    grid.controller.selected = selectionBeforeTouch;
                    grid.controller.notify();
                }
            }
        }
        return touchPanning;
    }

    bool GridViewport::dragPan (const juce::MouseEvent& event)
    {
        if (!zoomed)
            return false;
        const auto position = event.getEventRelativeTo (this).position;
        if (event.source.isMouse())
        {
            if (!mousePan)
                return false;
            const auto delta = position - *mousePan;
            mousePan = position;
            panBy (delta);
            return true;
        }

        for (auto& touch : panTouches)
        {
            if (!touch || touch->index != event.source.getIndex())
                continue;
            const auto delta = position - touch->position;
            touch->position = position;
            if (panTouches[0] && panTouches[1])
                panBy (delta * 0.5f);
            break;
        }
        return touchPanning;
    }

    bool GridViewport::endPan (const juce::MouseEvent& event)
    {
        if (event.source.isMouse())
            return std::exchange (mousePan, std::nullopt).has_value();

        const bool wasPanning = touchPanning;
        for (auto& touch : panTouches)
            if (touch && touch->index == event.source.getIndex())
                touch.reset();
        if (!panTouches[0] && !panTouches[1])
            touchPanning = false;
        return wasPanning;
    }

    bool GridViewport::scrollPan (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
    {
        if (!hasZoomCanvas())
            return false;
        if (zoomed && !animation.isTimerRunning() && !grid.hasActiveGesture() && !grid.controller.editing() && !touchPanning && !mousePan)
        {
            constexpr float scrollDistance = 240.0f;
            const float x = event.mods.isShiftDown() && !wheel.isSmooth ? wheel.deltaX + wheel.deltaY : wheel.deltaX;
            const float y = event.mods.isShiftDown() && !wheel.isSmooth ? 0.0f : wheel.deltaY;
            panBy ({ scrollDistance * x, scrollDistance * y });
        }
        return true;
    }

    void GridViewport::panBy (juce::Point<float> delta)
    {
        if (delta.isOrigin())
            return;
        if (!wholePattern)
        {
            const Location origin { 0, 0 };
            const auto before = grid.layout.cell (origin).getPosition();
            wholePattern = true;
            layoutCanvas();
            camera.offset += (before - grid.layout.cell (origin).getPosition()) * camera.scale;
            grid.sync();
        }

        const auto area = getLocalBounds().toFloat().reduced (12.0f);
        const auto& canvas = grid.layout;
        const auto first = canvas.cell ({ canvas.channelForTrack (0), 0 });
        const auto last = canvas.cell ({ canvas.channelForTrack (canvas.channels - 1), canvas.steps - 1 });
        const auto content = first.getUnion (last) * camera.scale;
        const auto constrain = [] (float next, float minimum, float maximum, float focus)
        {
            return juce::jlimit (juce::jmin (minimum, focus), juce::jmax (maximum, focus), next);
        };
        const auto next = camera.offset + delta;
        applyCamera ({ camera.scale, {
            constrain (next.x, area.getRight() - content.getRight(), area.getX() - content.getX(), zoomCamera.offset.x),
            constrain (next.y, area.getBottom() - content.getBottom(), area.getY() - content.getY(), zoomCamera.offset.y)
        } });
    }

    void GridViewport::clearPan()
    {
        mousePan.reset();
        panTouches = {};
        touchPanning = false;
    }
}
