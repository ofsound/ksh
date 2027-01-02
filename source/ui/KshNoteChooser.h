#pragma once
#include "KshLayout.h"
#include "KshStyle.h"
#include "KshSoundControls.h"

namespace ksh::ui
{
    /** A note field opens the keyboard; pointer drags and wheel ticks never retune it. */
    class NoteInput : public ValueControl
    {
    public:
        std::function<void()> onChoose;
        std::function<bool (const juce::MouseEvent&)> beginRange;
        std::function<void (const juce::MouseEvent&)> extendRange;
        bool inScaleRange = false;
        void paintOverChildren (juce::Graphics& g) override
        {
            if (!inScaleRange) return;
            const auto face = valueFaceBounds().reduced (1.0f);
            g.setColour (Palette::accent.withAlpha (0.2f));
            g.fillRoundedRectangle (face, 5);
            g.setColour (Palette::accent);
            g.drawRoundedRectangle (face, 5, 2);
        }
        void setSoundName (juce::String name)
        {
            if (std::exchange (soundName, name) != name)
                repaint();
        }
        void setStackedCcLabel (bool enabled)
        {
            if (std::exchange (stackedCcLabel, enabled) != enabled)
                repaint();
        }
        void paint (juce::Graphics& g) override
        {
            if (soundName.isNotEmpty())
            {
                const auto face = valueFaceBounds().reduced (0.5f);
                controlSurface (g, face, false, isEnabled() && isMouseOver());
                text (g, soundName, face, valueFontSize, Palette::text, true);
                return;
            }
            if (!stackedCcLabel)
            {
                ValueControl::paint (g);
                return;
            }

            const auto face = valueFaceBounds().reduced (0.5f);
            controlSurface (g, face, false, isEnabled() && (isMouseOver() || hasKeyboardFocus (false)));
            drawCcNumber (g, juce::String (value), face, isEnabled() ? Palette::muted : Palette::faint,
                          isEnabled() ? Palette::text : Palette::faint);
        }
        juce::MouseCursor getMouseCursor() override { return juce::MouseCursor::PointingHandCursor; }
        void mouseDown (const juce::MouseEvent& e) override
        {
            armed = isEnabled() && (e.mods.isLeftButtonDown() || e.source.isTouch() || e.source.isPen());
            selectingRange = armed && beginRange && beginRange (e);
            if (selectingRange) armed = false;
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (selectingRange && extendRange) extendRange (e);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            mouseDrag (e);
            selectingRange = false;
            const bool direct = e.source.isTouch() || e.source.isPen();
            const bool clicked = armed && (direct ? getLocalBounds().expanded (5).contains (e.getPosition())
                                                  : e.getDistanceFromDragStart() < 4);
            armed = false;
            if (clicked)
                choose();
        }
        void mouseDoubleClick (const juce::MouseEvent&) override {}
        void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
        {
            juce::Component::mouseWheelMove (event, wheel);
        }
        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress::returnKey || key == juce::KeyPress::spaceKey)
            {
                choose();
                return true;
            }
            return false;
        }
        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
        {
            juce::AccessibilityActions actions;
            actions.addAction (juce::AccessibilityActionType::press, [this] { choose(); });
            return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::button, std::move (actions));
        }
    private:
        juce::String soundName;
        bool armed = false, stackedCcLabel = false, selectingRange = false;
        void choose() { if (isEnabled() && onChoose) onChoose(); }
    };

    class NoteChooser : public juce::Component, private juce::Timer
    {
    public:
        NoteChooser()
        {
            setTitle ("Choose MIDI note");
            setAlwaysOnTop (true);
            setWantsKeyboardFocus (true);
            setFocusContainerType (FocusContainerType::keyboardFocusContainer);
            for (auto* button : { &previous, &next })
                addAndMakeVisible (*button);
            previous.setTitle ("Scroll keyboard left");
            next.setTitle ("Scroll keyboard right");
            previous.getProperties().set ("icon", "keyboardPrevious");
            next.getProperties().set ("icon", "keyboardNext");
            previous.onClick = [this] { scroll (-notesPerOctave); };
            next.onClick = [this] { scroll (notesPerOctave); };
            for (auto* button : { &noteMode, &ccMode, &soundMode })
            {
                addAndMakeVisible (*button);
                button->setToggleable (true);
            }
            addChildComponent (soundPanel);
            addChildComponent (recordMod);
            recordMod.setTitle ("Record sound modulation");
            recordMod.setClickingTogglesState (true);
            noteMode.setConnectedEdges (juce::Button::ConnectedOnRight);
            soundMode.setConnectedEdges (juce::Button::ConnectedOnLeft);
            recordMod.setTooltip ("During playback, turn a dial to record modulation until release.");
            addChildComponent (soundSolo);
            soundSolo.setTitle ("Solo sound track");
            soundSolo.setToggleable (true);
            soundSolo.setTooltip ("Solo this track. Hold Shift or Select to add or remove it from the solo group.");
            soundMode.setTitle ("Sound mode");
            soundMode.onClick = [this] { soundPanel.change (TrackSound::module, soundPanel.userSample.matches (sound) ? UserSample::moduleIndex : sound.selected); };
            noteMode.setTitle ("Note mode");
            ccMode.setTitle ("CC mode");
            noteMode.setToggleState (true, juce::dontSendNotification);
            noteMode.onClick = [this] { if (controllerMode || sound.enabled) updateController (false, ccNumber.value, ccChannel.value); };
            ccMode.onClick = [this] { if (!controllerMode) updateController (true, ccNumber.value, ccChannel.value); };
            for (auto* control : { &ccNumber, &ccChannel })
            {
                addChildComponent (*control);
                control->captionFontSize = 16;
                control->valueFontSize = 22;
                control->captionGap = 5;
                control->sensitivity = 2.0f;
                control->horizontalDragOnTouch = true;
                control->useInlineTextDisplay();
                control->onEnd = [this] { updateController (true, ccNumber.value, ccChannel.value); };
            }
            ccNumber.caption = "CC number";
            ccNumber.setTitle ("CC number");
            ccNumber.maximum = 127;
            ccChannel.caption = "MIDI channel";
            ccChannel.setTitle ("CC MIDI channel");
            ccChannel.minimum = 1;
            ccChannel.maximum = 16;
            addAndMakeVisible (keyboard);
            keyboard.setInterceptsMouseClicks (false, true);
            keyboard.addAndMakeVisible (keyStrip);
            keyStrip.setInterceptsMouseClicks (false, true);
            for (int midi = 0; midi < keyCount; ++midi)
            {
                auto& key = keys[static_cast<size_t> (midi)];
                keyStrip.addChildComponent (key);
                key.black = juce::MidiMessage::isMidiNoteBlack (midi);
                key.setEnabled (midi <= 127);
                const auto name = juce::MidiMessage::getMidiNoteName (juce::jmin (127, midi), true, true, 4);
                key.setButtonText (midi % 12 == 0 ? name : juce::String());
                key.setTitle (midi <= 127 ? name : "Unavailable note");
                key.setTooltip (midi <= 127 ? name + " / MIDI " + juce::String (midi) : "Outside MIDI range");
                key.onClick = [this, midi] { choose (midi, false); };
                key.pressed = [this] (const juce::MouseEvent& event)
                {
                    lastScrubNote = -1;
                    scrub (event.getEventRelativeTo (this).getPosition());
                };
                key.dragged = [this] (const juce::MouseEvent& event) { scrub (event.getEventRelativeTo (this).getPosition()); };
            }
            for (auto& key : keys)
                if (key.black)
                    key.toFront (false);
            keys[static_cast<size_t> (candidate)].setToggleState (true, juce::dontSendNotification);
            noteMode.toFront (false);
            setAccent (Palette::accent);
        }
        std::function<void (int)> onChoose, onNavigate;
        std::function<void (bool, int, int)> onControllerChange;
        std::function<void()> onDismiss;
        class HeaderButton final : public juce::TextButton
        {
        public:
            explicit HeaderButton (const char* label, bool record = false)
                : juce::TextButton (label), showRecord (record) {}

            void paintButton (juce::Graphics& g, bool hover, bool down) override
            {
                const auto bounds = getLocalBounds().toFloat();
                const auto accent = findColour (juce::TextButton::buttonOnColourId, true);
                const bool active = getToggleState();
                const bool lit = hover || down || hasKeyboardFocus (false);
                if (!isEnabled()) g.beginTransparencyLayer (0.4f);
                juce::Path face;
                const bool left = !isConnectedOnLeft(), right = !isConnectedOnRight();
                face.addRoundedRectangle (0.75f, 0.75f, bounds.getWidth() - 1.5f, bounds.getHeight() - 1.5f,
                                          5, 5, left, right, left, right);
                const auto base = Palette::controls.app.withAlpha (1.0f).darker (0.55f);
                g.setColour (base.interpolatedWith (accent, active ? 0.13f : lit ? 0.08f : 0.0f));
                g.fillPath (face);
                g.setColour (accent.withAlpha (active || lit ? 1.0f : 0.58f));
                g.strokePath (face, juce::PathStrokeType (1.5f));
                auto label = bounds;
                if (showRecord)
                {
                    label = bounds.withSizeKeepingCentre (56, bounds.getHeight());
                    g.setColour (active ? Palette::recording : Palette::text);
                    g.fillEllipse (label.removeFromLeft (13).withSizeKeepingCentre (13, 13));
                    label.removeFromLeft (7);
                }
                ksh::ui::text (g, getButtonText(), label, 16, active ? accent : Palette::text, true);
                if (!isEnabled()) g.endTransparencyLayer();
            }
        private:
            const bool showRecord;
        };
        HeaderButton soundSolo { "S" }, recordMod { "Mod", true };
        SoundPanel soundPanel { SoundPanel::Mode::singleTrack };
        TrackSound displayedSound;
        void showPlaybackSound (const TrackSound& value)
        {
            if (displayedSound != value)
            {
                displayedSound = value;
                soundPanel.sync (value, findColour (juce::TextButton::buttonOnColourId));
            }
        }
        bool audioAvailable = false;
        juce::Component::SafePointer<juce::Component> gridToggle, songToggle, mixerToggle, melodicToggle, undoButton, redoButton;
        void setAccent (juce::Colour colour)
        {
            if (isColourSpecified (juce::TextButton::buttonOnColourId) && findColour (juce::TextButton::buttonOnColourId) == colour)
                return;
            soundPanel.sync (displayedSound, colour);
            setColour (juce::TextButton::buttonOnColourId, colour);
            repaint();
        }

        void setTrackOutput (const Channel& track)
        {
            soundPanel.userSample = track.userSample;
            sound = track.sound;
            soundMode.setVisible (audioAvailable || sound.enabled);
            soundMode.setEnabled (audioAvailable);
            soundMode.setToggleState (sound.enabled, juce::dontSendNotification);
            soundPanel.setVisible (sound.enabled);
            soundPanel.setEnabled (audioAvailable);
            displayedSound = sound;
            soundPanel.sync (sound, findColour (juce::TextButton::buttonOnColourId));
            controllerMode = track.controller;
            noteMode.setToggleState (!track.controller && !sound.enabled, juce::dontSendNotification);
            ccMode.setToggleState (track.controller, juce::dontSendNotification);
            (track.controller ? ccMode : sound.enabled ? soundMode : noteMode).toFront (false);
            ccNumber.setValue (track.ccNumber);
            ccChannel.setValue (track.ccChannel);
            for (auto* component : { static_cast<juce::Component*> (&keyboard), static_cast<juce::Component*> (&previous),
                                     static_cast<juce::Component*> (&next) })
                component->setVisible (!track.controller && !sound.enabled);
            ccNumber.setVisible (track.controller);
            ccChannel.setVisible (track.controller);
            resized();
            repaint();
        }
        void setAssignedNote (int note)
        {
            setCandidate (assignedNote = note);
            revealCandidate();
        }
        void setGridCells (juce::Rectangle<float> bounds, juce::Rectangle<float> dimBounds)
        {
            if (gridCells == bounds && gridDimmingBounds == dimBounds)
                return;
            gridCells = bounds;
            gridDimmingBounds = dimBounds;
            resized();
            repaint();
        }

        void setMenuPage (bool enabled)
        {
            if (std::exchange (menuPage, enabled) == enabled)
                return;
            soundPanel.dials.front().largeSampleNumber = enabled;
            setAlwaysOnTop (!enabled);
            resized();
            resetKeyboard();
            repaint();
        }

        int panelLeft() const { return getX() + panel.getX(); }
        void setMenuArea (juce::Rectangle<int> area) { setBounds (area); }

        void open (const juce::String& trackName, const Channel& track, juce::Component* input)
        {
            cancelControllerGestures();
            recordMod.setToggleState (false, juce::dontSendNotification);
            returnFocus = input;
            setDescription ("Editing track " + trackName + ". Up and Down switch tracks.");
            setTrackOutput (track);
            setCandidate (assignedNote = juce::jlimit (0, 127, track.note));
            resetKeyboard();
            setVisible (true);
            toFront (false);
            repaint();
            if (isShowing())
                grabKeyboardFocus();
        }
        void repaintAnchor()
        {
            if (auto* input = dynamic_cast<NoteInput*> (returnFocus.getComponent()); input && !menuPage)
                repaint (getLocalArea (input, input->getLocalBounds()).expanded (10));
        }
        void dismiss()
        {
            if (!isVisible())
                return;
            cancelControllerGestures();
            setVisible (false);
            if (onDismiss)
                onDismiss();
            if (returnFocus != nullptr && returnFocus->isShowing())
                returnFocus->grabKeyboardFocus();
        }
        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress::escapeKey)
                dismiss();
            else if (controllerMode || sound.enabled)
            {
                if ((key == juce::KeyPress::upKey || key == juce::KeyPress::downKey) && onNavigate)
                    onNavigate (key == juce::KeyPress::upKey ? -1 : 1);
                else
                    return false;
            }
            else if (key == juce::KeyPress::returnKey)
                choose (candidate);
            else if ((key == juce::KeyPress::upKey || key == juce::KeyPress::downKey) && onNavigate)
            {
                if (candidate != assignedNote)
                    choose (candidate, false);
                if (isVisible())
                    onNavigate (key == juce::KeyPress::upKey ? -1 : 1);
            }
            else if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)
            {
                setCandidate (juce::jlimit (0, 127, candidate + (key == juce::KeyPress::rightKey ? 1 : -1)));
                revealCandidate();
            }
            else
                return false;
            return true;
        }
        bool hitTest (int x, int y) override
        {
            for (auto* button : { gridToggle.getComponent(), songToggle.getComponent(), mixerToggle.getComponent(), melodicToggle.getComponent(),
                                  sound.enabled ? undoButton.getComponent() : nullptr,
                                  sound.enabled ? redoButton.getComponent() : nullptr })
                if (button != nullptr && button->isVisible() && getLocalArea (button, button->getLocalBounds()).contains (x, y))
                    return false;
            if (!menuPage && !gridCells.isEmpty() && x < gridCells.getX()
                && y >= gridCells.getY() && y < gridCells.getBottom())
                return false;
            return true;
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (!panel.contains (e.getPosition()) && !modeBounds.contains (e.getPosition()))
            {
                ValueControl::endPendingWheelGesture();
                if (menuPage)
                {
                    dismiss();
                    return;
                }
                juce::Component::SafePointer<NoteInput> nextInput;
                if (auto* parent = getParentComponent())
                {
                    const auto position = parent->getLocalPoint (this, e.getPosition());
                    for (int i = parent->getNumChildComponents(); --i >= 0;)
                    {
                        auto* child = parent->getChildComponent (i);
                        if (child == this || !child->isVisible())
                            continue;
                        if (auto* target = child->getComponentAt (child->getLocalPoint (parent, position)))
                        {
                            nextInput = dynamic_cast<NoteInput*> (target);
                            break;
                        }
                    }
                }
                dismiss();
                if (e.mods.isLeftButtonDown() && nextInput != nullptr)
                    nextInput->keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
            }
        }
        void resized() override
        {
            constexpr int modeHeight = 48, modeWidth = 146;
            if (menuPage)
                panel = getLocalBounds();
            else
            {
                const auto area = gridCells.isEmpty() ? getLocalBounds().toFloat() : gridCells;
                // Centre the whole chooser, including the toolbar, independently of the active mode.
                constexpr int modeGap = 8, toolbarHeight = modeHeight + modeGap;
                const auto room = getLocalBounds().reduced (0, 4);
                const int width = std::clamp (juce::roundToInt (area.getWidth()) - 12, 0, 1200);
                const int height = std::clamp (juce::roundToInt (area.getHeight()) - 12, toolbarHeight + 212, toolbarHeight + 356);
                const auto frame = area.withSizeKeepingCentre (static_cast<float> (width), static_cast<float> (height))
                                       .toNearestInt().constrainedWithin (room);
                panel = frame.withTrimmedTop (toolbarHeight);
                panelOutline = popupPanelOutline (panel.toFloat().reduced (0.5f), 9.0f);
                modeBounds = { panel.getX(), panel.getY() - modeGap - modeHeight, std::min (modeWidth, panel.getWidth()), modeHeight };
            }
            const auto content = panel.reduced (menuPage ? menuInset : contentInset, 0);
            if (menuPage)
                modeBounds = content.withWidth (126).withHeight (42);
            if (soundMode.isVisible())
                modeBounds.setWidth (std::min (content.getWidth(), menuPage ? 214 : 238));
            const int segmentWidth = modeBounds.getWidth() / (soundMode.isVisible() ? 3 : 2);
            noteMode.setBounds (modeBounds.withWidth (std::min (modeBounds.getWidth(), segmentWidth + 1)));
            ccMode.setConnectedEdges (juce::Button::ConnectedOnLeft | (soundMode.isVisible() ? juce::Button::ConnectedOnRight : 0));
            ccMode.setBounds (modeBounds.withTrimmedLeft (segmentWidth).withWidth (segmentWidth + (soundMode.isVisible() ? 1 : 0)));
            soundMode.setBounds (modeBounds.withTrimmedLeft (segmentWidth * 2));
            auto header = (menuPage ? content : panel).withY (modeBounds.getY()).withHeight (modeBounds.getHeight());
            header.setLeft (modeBounds.getRight() + 8);
            soundSolo.setVisible (sound.enabled);
            recordMod.setVisible (sound.enabled);
            if (!sound.enabled) recordMod.setToggleState (false, juce::dontSendNotification);
            soundSolo.setBounds (header.removeFromRight (header.getHeight()));
            header.removeFromRight (8);
            recordMod.setBounds (header.removeFromRight (std::clamp (header.getWidth(), 72, menuPage ? 90 : 100)));
            soundPanel.setBounds (menuPage ? content.withTrimmedTop (48) : content.reduced (0, 10));
            const int controlsWidth = std::min (304, content.getWidth());
            auto controls = menuPage ? content.withTrimmedTop (48).withSizeKeepingCentre (controlsWidth, std::min (77, content.getHeight() - 48))
                                     : content.withSizeKeepingCentre (controlsWidth, 77);
            ccNumber.setBounds (controls.removeFromLeft (controls.getWidth() / 2).reduced (5, 0));
            ccChannel.setBounds (controls.reduced (5, 0));
            constexpr int octaveButtonSize = 42;
            constexpr int octaveButtonGap = 8;
            const int desktopKeyHeight = std::clamp (panel.getHeight() - 112, whiteKeyHeight, 204);
            const int keyY = menuPage ? modeBounds.getBottom() + 12 + octaveButtonSize + octaveButtonGap
                                      : panel.getCentreY() + (64 - desktopKeyHeight) / 2;
            const int keyHeight = menuPage ? juce::jmax (0, panel.getBottom() - menuInset - keyY) : desktopKeyHeight;
            const int octaveButtonY = keyY - octaveButtonGap - octaveButtonSize;
            previous.setBounds (content.getX(), octaveButtonY, octaveButtonSize, octaveButtonSize);
            next.setBounds (content.getRight() - octaveButtonSize, octaveButtonY, octaveButtonSize, octaveButtonSize);
            const int keyboardWidth = content.getWidth();
            if (keyboard.getWidth() != keyboardWidth || keyboard.getHeight() != keyHeight || laidOutOctaves != visibleOctaves())
                layoutKeys (keyboardWidth, keyHeight);
            keyboard.setBounds (content.getX(), keyY, keyboardWidth, keyHeight);
            positionKeyboard();
        }
        void visibilityChanged() override
        {
            if (!isVisible())
                stopTimer();
        }
        void paint (juce::Graphics& g) override
        {
            if (!menuPage && !gridDimmingBounds.isEmpty())
            {
                g.setColour (juce::Colours::black.withAlpha (0.80f));
                g.fillRect (gridDimmingBounds);
            }
            const auto accent = findColour (juce::TextButton::buttonOnColourId);
            if (const auto* input = dynamic_cast<NoteInput*> (returnFocus.getComponent()); !menuPage && input != nullptr && input->isVisible())
            {
                juce::Path outline;
                outline.addRoundedRectangle (getLocalArea (input, input->valueFaceBounds()).reduced (0.5f), 5.0f);
                const float pulse = 0.5f + 0.5f * std::cos (juce::MathConstants<float>::twoPi * static_cast<float> (juce::Time::getMillisecondCounter() % 1200) / 1200.0f);
                anchorGlow.setColor (accent.withAlpha (0.25f + 0.55f * pulse));
                anchorGlow.render (g, outline, juce::PathStrokeType (3.0f));
                g.setColour (accent.withAlpha (0.5f + 0.5f * pulse));
                g.strokePath (outline, juce::PathStrokeType (1.25f + pulse));
            }
            const auto r = panel.toFloat();
            if (!menuPage)
                paintPopupPanel (g, panelOutline, accent, panelGlow);
            if (controllerMode || sound.enabled)
                return;
            const auto noteName = juce::MidiMessage::getMidiNoteName (candidate, true, true, 4);
            const auto midiNumber = juce::String (candidate);
            const auto labelFont = font (36, true);
            constexpr float noteWidth = 88, numberWidth = 78, gap = 12;
            const float groupX = r.getCentreX() - (noteWidth + gap + numberWidth) / 2;
            const float noteReadoutY = static_cast<float> (menuPage ? previous.getY() - 3 : keyboard.getY() - 64);
            text (g, noteName, { groupX, noteReadoutY, noteWidth, 48 }, 36, accent, true, juce::Justification::centredRight);

            // Reserve three equal-width digit slots, keeping units in the same place
            // across both proportional glyphs and changes between 1/2/3 digits.
            float digitWidth = 0;
            for (const auto digit : juce::String ("0123456789"))
                digitWidth = juce::jmax (digitWidth, juce::GlyphArrangement::getStringWidth (labelFont, juce::String::charToString (digit)));
            const float numberX = groupX + noteWidth + gap;
            const float baseline = noteReadoutY + 24 + (labelFont.getAscent() - labelFont.getDescent()) * 0.5f;
            g.setColour (Palette::text);
            for (int index = 0; index < midiNumber.length(); ++index)
            {
                juce::GlyphArrangement digit;
                digit.addLineOfText (labelFont, midiNumber.substring (index, index + 1), 0, 0);
                const auto bounds = digit.getBoundingBox (0, -1, true);
                const float slotX = numberX + static_cast<float> (3 - midiNumber.length() + index) * digitWidth;
                digit.draw (g, juce::AffineTransform::translation (slotX + (digitWidth - bounds.getWidth()) * 0.5f - bounds.getX(), baseline));
            }
        }
    private:
        void layoutKeys (int keyboardWidth, int height)
        {
            laidOutOctaves = visibleOctaves();
            const int visibleWhiteKeys = laidOutOctaves * 7;
            const auto whiteKeyX = [keyboardWidth, visibleWhiteKeys] (int index) { return static_cast<double> (index * keyboardWidth) / visibleWhiteKeys; };
            const double whiteWidth = whiteKeyX (1);
            const int blackKeyHeight = juce::roundToInt (74.0f * static_cast<float> (height) / whiteKeyHeight);
            int white = 0;
            for (int index = 0; index < keyCount; ++index)
            {
                auto& key = keys[static_cast<size_t> (index)];
                const double left = whiteKeyX (white);
                if (key.black)
                    key.setBounds (juce::roundToInt (left - whiteWidth * 0.3), 0, juce::roundToInt (whiteWidth * 0.6), blackKeyHeight);
                else
                {
                    const int x = juce::roundToInt (left);
                    const int right = juce::roundToInt (whiteKeyX (++white));
                    key.setBounds (x, 0, juce::jmax (0, right - x - 1), height);
                }
            }
            keyStrip.setSize (juce::roundToInt (whiteKeyX (white)), height);
        }

        class PianoKey : public juce::TextButton
        {
        public:
            bool black = false;
            std::function<void (const juce::MouseEvent&)> pressed, dragged;
            void mouseDown (const juce::MouseEvent& event) override
            {
                if (isEnabled() && event.mods.isLeftButtonDown() && pressed)
                    pressed (event);
            }
            void mouseDrag (const juce::MouseEvent& event) override
            {
                if (event.mods.isLeftButtonDown() && dragged)
                    dragged (event);
            }
            void mouseUp (const juce::MouseEvent&) override {}

            void paintButton (juce::Graphics& g, bool hover, bool down) override
            {
                const auto r = getLocalBounds().toFloat().reduced (0.5f);
                const auto accent = findColour (juce::TextButton::buttonOnColourId, true);
                auto colour = getToggleState() ? accent : black ? Palette::controls.app : Palette::text.darker (0.12f);
                if (isEnabled() && (hover || down || hasKeyboardFocus (false)))
                    colour = colour.interpolatedWith (accent, 0.25f);
                g.setColour (colour.withMultipliedAlpha (isEnabled() ? 1.0f : 0.2f));
                g.fillRoundedRectangle (r, 4);
                g.setColour (Palette::controls.border.withAlpha (0.65f));
                g.drawRoundedRectangle (r, 4, 1);
                ksh::ui::text (g, getButtonText(), r.withTrimmedTop (r.getHeight() - 28), 13, !isEnabled() ? Palette::faint : getToggleState() || !black ? Palette::controls.app : Palette::text, true);
            }
        };
        static constexpr int notesPerOctave = 12;
        static constexpr int keyCount = 132;
        int visibleOctaves() const { return menuPage ? 2 : 4; }
        int visibleNotes() const { return visibleOctaves() * notesPerOctave; }
        int lastFirstNote() const { return keyCount - visibleNotes(); }
        int laidOutOctaves = 0;
        static constexpr double scrollDurationMs = 150.0;
        static constexpr int contentInset = 20, menuInset = 14;
        static constexpr int whiteKeyHeight = 116;
        juce::Component keyboard, keyStrip;
        std::array<PianoKey, keyCount> keys;
        juce::TextButton previous { "<" }, next { ">" };
        HeaderButton noteMode { "NOTE" }, ccMode { "CC" }, soundMode { "SOUND" };
        TrackSound sound;
        ValueControl ccNumber, ccChannel;
        bool controllerMode = false;
        bool menuPage = false;
        juce::Rectangle<float> gridCells, gridDimmingBounds;
        juce::Rectangle<int> panel, modeBounds;
        juce::Path panelOutline;
        melatonin::DropShadow panelGlow { juce::Colours::transparentBlack, 10, {}, 1 };
        melatonin::DropShadow anchorGlow { juce::Colours::transparentBlack, 6, {}, 1 };
        juce::Component::SafePointer<juce::Component> returnFocus;
        int candidate = 36, assignedNote = 36, firstNote = 24, lastScrubNote = -1;
        float displayedOctave = 2.0f, scrollStartOctave = 2.0f;
        double scrollStarted = 0.0;

        void cancelControllerGestures()
        {
            ccNumber.cancelGesture();
            ccChannel.cancelGesture();
        }

        void updateController (bool enabled, int number, int channel)
        {
            if (onControllerChange)
                onControllerChange (enabled, number, channel);
        }

        void setCandidate (int note)
        {
            if (candidate == note)
                return;
            keys[static_cast<size_t> (candidate)].setToggleState (false, juce::dontSendNotification);
            candidate = note;
            keys[static_cast<size_t> (candidate)].setToggleState (true, juce::dontSendNotification);
            repaint();
        }

        void revealCandidate()
        {
            if (candidate < firstNote || candidate >= firstNote + visibleNotes())
                resetKeyboard();
        }

        void updateScrollButtons()
        {
            previous.setEnabled (firstNote > 0);
            next.setEnabled (firstNote < lastFirstNote());
        }

        void positionKeyboard()
        {
            const int left = juce::roundToInt (static_cast<double> (displayedOctave) * keyboard.getWidth() / visibleOctaves());
            keyStrip.setTopLeftPosition (-left, 0);
            const auto visible = keyboard.getLocalBounds().translated (left, 0);
            for (auto& key : keys)
                key.setVisible (visible.intersects (key.getBounds()));
        }

        void resetKeyboard()
        {
            stopTimer();
            firstNote = juce::jlimit (0, lastFirstNote(), (candidate / notesPerOctave - 1) * notesPerOctave);
            displayedOctave = static_cast<float> (firstNote / notesPerOctave);
            updateScrollButtons();
            positionKeyboard();
        }

        void scroll (int offset)
        {
            const int target = juce::jlimit (0, lastFirstNote(), firstNote + offset);
            if (firstNote == target)
                return;
            firstNote = target;
            scrollStartOctave = displayedOctave;
            scrollStarted = juce::Time::getMillisecondCounterHiRes();
            updateScrollButtons();
            startTimerHz (60);
        }

        void timerCallback() override
        {
            const auto elapsed = juce::Time::getMillisecondCounterHiRes() - scrollStarted;
            const float remaining = static_cast<float> (juce::jmax (0.0, 1.0 - elapsed / scrollDurationMs));
            displayedOctave = juce::jmap (1.0f - remaining * remaining * remaining, scrollStartOctave,
                                          static_cast<float> (firstNote / notesPerOctave));
            positionKeyboard();
            if (elapsed >= scrollDurationMs)
                stopTimer();
        }

        void scrub (juce::Point<int> position)
        {
            auto* key = dynamic_cast<PianoKey*> (getComponentAt (position));
            if (key == nullptr || !key->isEnabled())
            {
                lastScrubNote = -1;
                return;
            }
            const int midi = static_cast<int> (key - keys.data());
            if (midi == lastScrubNote)
                return;
            lastScrubNote = midi;
            choose (midi, false);
        }
        void choose (int midi, bool closeAfter = true)
        {
            if (!isVisible() || midi < 0 || midi > 127)
                return;
            setCandidate (assignedNote = midi);
            if (onChoose)
                onChoose (midi);
            if (closeAfter && !menuPage)
                dismiss();
        }
    };
}
