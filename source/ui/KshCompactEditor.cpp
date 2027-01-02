#include "KshNativeEditor.h"
#include <numeric>

namespace ksh::ui
{
    namespace
    {
        constexpr std::array<phoneMenu::Icon, 5> menuTabIcons {
            phoneMenu::folder, phoneMenu::grid, phoneMenu::timing, phoneMenu::gear, phoneMenu::info
        };

        void setPhoneHeaderFaded (juce::Component& control, bool faded)
        {
            auto& properties = control.getProperties();
            constexpr auto fadeProperty = "phoneHeaderFaded";
            if (faded == properties.contains (fadeProperty))
                return;
            if (faded)
                properties.set (fadeProperty, true);
            else
                properties.remove (fadeProperty);
            control.setAlpha (faded ? 0.10f : 1.0f);
            control.setInterceptsMouseClicks (!faded, !faded);
        }

        struct PhoneMenuLayout
        {
            PhoneMenuLayout (juce::Rectangle<int> bounds, bool patternPage)
                : modes (patternPage ? juce::Rectangle<int>() : bounds.withTrimmedTop (50).withTrimmedBottom (16).removeFromRight (60)),
                  tabs (bounds.withTrimmedRight (patternPage ? 0 : 72).withTrimmedTop (42).withTrimmedLeft (16).withHeight (44)),
                  body (bounds.withTrimmedRight (patternPage ? 0 : 72).withTrimmedTop (patternPage ? 48 : 100).withTrimmedBottom (16).withTrimmedLeft (16)),
                  left (body.withWidth ((body.getWidth() - 12) / 2)),
                  right (body.withTrimmedLeft (left.getWidth() + 12))
            {
            }

            static juce::Rectangle<int> controls (juce::Rectangle<int> card, int topInset)
            {
                return card.reduced (14, 0).withTrimmedTop (topInset);
            }

            juce::Rectangle<float> aboutBrandColumn() const
            {
                return body.toFloat().withWidth (static_cast<float> (body.getWidth()) * 0.52f);
            }

            juce::Rectangle<int> modes, tabs, body, left, right;
        };
    }

    void NativeEditor::setupCompactControls()
    {
        addChildComponent (gridMenu);
        gridMenu.setTitle ("Grid");
        gridMenu.getProperties().set ("icon", "mainGrid");
        gridMenu.onClick = [this]
        {
            gridToggle.onClick();
            showPanel (Panel::none);
        };
        addChildComponent (midiMenuViewport);
        midiMenuViewport.setTitle ("MIDI options");
        midiMenuViewport.setViewedComponent (&midiMenuContents, false);
        midiMenuViewport.setScrollBarsShown (true, false);
        for (auto* button : std::initializer_list<juce::Button*> {
                 &compactAccent, &compactClear, &recordOptions, &compactPattern, &controls, &closePanel, &deselect, &page,
                 &duplicate, &tempoButton, &metronomeOptions, &channelDirection, &channelSolo })
            addChildComponent (*button);
        addChildComponent (phoneAboutWordmark);
        tempoButton.setTitle ("Set tempo");
        tempoButton.setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        tempoButton.getProperties().set ("transport", true);
        tempoButton.getProperties().set ("tempoReadout", true);
        tempoButton.setTooltip ("Click for tempo controls. Double-click to type a BPM. Drag or scroll to change it.");
        tempoButton.onWheel = [this] (int delta)
        {
            if (layout.standalone && !tempoScrub && !tempoInput.isVisible())
                controller.wheelEdit (tempoButton, 0, "Change tempo", [this, delta]
                {
                    tempoTaps = {};
                    const int bpm = juce::roundToInt (controller.processor.getStandaloneTempoBpm());
                    controller.command ("standalone_tempo", { juce::jlimit (minimumTempoBpm, maximumTempoBpm, bpm + delta) });
                });
        };
        tempoButton.onClick = [this] { setTempoOpen (!tempoOpen); };
        tempoButton.pressed = [this] (const juce::MouseEvent& e)
        {
            if (tempoScrub || !e.mods.isLeftButtonDown() || e.mods.isPopupMenu())
                return;
            const int bpm = juce::roundToInt (controller.processor.getStandaloneTempoBpm());
            tempoScrub = TempoScrub { e.source, bpm, bpm };
            tempoButton.setState (juce::Button::buttonDown);
        };
        tempoButton.dragged = [this] (const juce::MouseEvent& e)
        {
            if (!tempoScrub || tempoScrub->pointer != e.source)
                return;
            const float delta = e.position.y - e.mouseDownPosition.y;
            if (!tempoScrub->dragging)
            {
                if (std::abs (delta) < 4.0f)
                    return;
                tempoScrub->dragging = true;
                tempoTaps = {};
                controller.begin ("Change tempo");
            }
            const int bpm = juce::jlimit (minimumTempoBpm, maximumTempoBpm, tempoScrub->start - juce::roundToInt (tempoScrub->distance.update (delta, e) * 0.5f));
            if (std::exchange (tempoScrub->requested, bpm) != bpm)
                controller.command ("standalone_tempo", { bpm });
        };
        tempoButton.released = [this] (const juce::MouseEvent& e)
        {
            if (!tempoScrub || tempoScrub->pointer != e.source)
                return;
            if (tempoScrub->dragging || e.getDistanceFromDragStart() >= 4)
                finishTempoScrub();
            else
            {
                tempoScrub.reset();
                const bool inside = tempoButton.getLocalBounds().contains (e.getPosition());
                tempoButton.setState (inside && e.source.canHover() ? juce::Button::buttonOver : juce::Button::buttonNormal);
                if (inside && tempoButton.isEnabled())
                {
                    if (e.getNumberOfClicks() >= 2)
                    {
                        setTempoOpen (true);
                        if (tempoOpen && tempoFader.isShowing())
                        {
                            tempoInput.setText (juce::String (juce::roundToInt (tempoFader.getValue())), false);
                            tempoInput.setVisible (true);
                            tempoInput.grabKeyboardFocus();
                            tempoInput.selectAll();
                        }
                    }
                    else
                        tempoButton.onClick();
                }
            }
        };
        addChildComponent (tempoOverlay);
        tempoOverlay.dismiss = [this] { setTempoOpen (false); };
        tempoOverlay.setTitle ("Tempo");
        tempoOverlay.setWantsKeyboardFocus (true);
        for (auto* component : std::array<juce::Component*, 4> { &tempoFader, &tempoDown, &tempoUp, &tapTempo })
            tempoOverlay.addAndMakeVisible (*component);
        tempoFader.setTitle ("Tempo BPM fader");
        tempoFader.setRange (minimumTempoBpm, maximumTempoBpm, 1);
        tempoFader.setTextValueSuffix (" BPM");
        tempoFader.setColour (juce::Slider::thumbColourId, Palette::text);
        tempoFader.onDragStart = [this] { controller.begin ("Change tempo"); };
        tempoFader.onDragEnd = [this] { controller.commit(); };
        tempoFader.onValueChange = [this]
        {
            tempoTaps = {};
            controller.command ("standalone_tempo", { juce::roundToInt (tempoFader.getValue()) }, "Change tempo");
        };
        tempoOverlay.addChildComponent (tempoInput);
        tempoInput.setTitle ("Enter tempo in BPM");
        tempoInput.setFont (font (20.0f, true));
        tempoInput.setJustification (juce::Justification::centred);
        tempoInput.setInputRestrictions (3, "0123456789");
        tempoInput.onEscapeKey = [this] { tempoInput.setVisible (false); };
        const auto finishTempoInput = [this]
        {
            if (!tempoInput.isVisible())
                return;
            const auto input = tempoInput.getText();
            tempoInput.setVisible (false);
            if (input.isNotEmpty())
                tempoFader.setValue (input.getIntValue(), juce::sendNotificationSync);
        };
        tempoInput.onReturnKey = finishTempoInput;
        tempoInput.onFocusLost = finishTempoInput;
        tempoDown.setTitle ("Decrease tempo by 1 BPM");
        tempoUp.setTitle ("Increase tempo by 1 BPM");
        tempoDown.getProperties().set ("stepper", -1);
        tempoUp.getProperties().set ("stepper", 1);
        for (auto* stepper : { &tempoDown, &tempoUp })
            stepper->setRepeatSpeed (400, 120, 60);
        tempoDown.onClick = [this] { tempoFader.setValue (tempoFader.getValue() - 1, juce::sendNotificationSync); };
        tempoUp.onClick = [this] { tempoFader.setValue (tempoFader.getValue() + 1, juce::sendNotificationSync); };
        tapTempo.setTitle ("Tap Tempo");
        tapTempo.setTooltip ("Tap once per beat. Tempo updates after three taps.");
        tapTempo.onClick = [this] { registerTempoTap(); };

        addChildComponent (gridLengthButton);
        gridLengthButton.setTitle ("Grid Length");
        gridLengthButton.getProperties().set ("controlButtonFontSize", 17.0f);
        gridLengthButton.onClick = [this] { setGridLengthOpen (!gridLengthOverlay.isVisible()); };
        addChildComponent (gridLengthOverlay);
        gridLengthOverlay.setTitle ("Set Grid Length");
        gridLengthOverlay.setWantsKeyboardFocus (true);
        gridLengthOverlay.dismiss = [this] { setGridLengthOpen (false); };
        for (auto* control : std::array<juce::Component*, 3> { &gridLengthSlider, &gridLengthDown, &gridLengthUp })
            gridLengthOverlay.addAndMakeVisible (*control);
        gridLengthDown.setTitle ("Decrease grid length by one step");
        gridLengthUp.setTitle ("Increase grid length by one step");
        gridLengthDown.getProperties().set ("stepper", -1);
        gridLengthUp.getProperties().set ("stepper", 1);
        gridLengthSlider.setTitle ("Grid length in steps");
        gridLengthSlider.getProperties().set ("wideTempoFader", true);
        gridLengthSlider.setTextBoxStyle (juce::Slider::TextBoxAbove, false, 110, 42);
        gridLengthSlider.setRange (1, Constants::maxSteps, 1);
        gridLengthSlider.setChangeNotificationOnlyOnRelease (true);
        gridLengthSlider.onValueChange = [this]
        {
            const int length = juce::roundToInt (gridLengthSlider.getValue());
            controller.refresh();
            if (!gridLengthOverlay.isVisible() || gridLengthSource != controller.source()
                || gridLengthEpoch != controller.state.documentEpoch)
                return;
            if (length != controller.state.playback.stepCount)
                controller.command ("source_steps", { gridLengthSource + 1, length }, "Change grid length");
        };
        gridLengthDown.onClick = [this] { gridLengthSlider.setValue (gridLengthSlider.getValue() - 1, juce::sendNotificationSync); };
        gridLengthUp.onClick = [this] { gridLengthSlider.setValue (gridLengthSlider.getValue() + 1, juce::sendNotificationSync); };
        metronomeOptions.onClick = [this] { metronomeMenu (metronomeOptions); };
        const auto configureRailChoice = [this] (juce::TextButton& button, juce::String label, bool side, int value)
        {
            addChildComponent (button);
            button.setButtonText (label);
            button.setTitle (label == "Menu" ? "Pattern menu" : side ? "Patterns on " + label.toLowerCase() : label);
            button.getProperties().set ("gridToolbarAction", true);
            button.setToggleable (true);
            button.onClick = [this, side, value]
            {
                cancelCompactGestures();
                if (side)
                    layout.railSide = static_cast<Layout::RailSide> (value);
                else
                    layout.railPatterns = value;
                uiPreferences->setValue (side ? "patternRailSide" : "patternRailCount", value);
                uiPreferences->saveIfNeeded();
                sync();
                repaint();
            };
        };
        constexpr std::array sideNames { "Left", "Top", "Right", "Bottom", "Menu" };
        for (size_t i = 0; i < railSides.size(); ++i)
            configureRailChoice (railSides[i], sideNames[i], true, static_cast<int> (i));
        configureRailChoice (railCounts[0], "8 patterns", false, 8);
        configureRailChoice (railCounts[1], "16 patterns", false, 16);
        addChildComponent (trackZoom);
        trackZoom.getProperties().set ("trackCountStepper", true);
        trackZoom.setTitle ("Track zoom");
        trackZoom.setTextBoxStyle (juce::Slider::TextBoxLeft, true, 92, 40);
        trackZoom.textFromValueFunction = [] (double value) { return "Track Zoom " + juce::String (juce::roundToInt (value)); };
        trackZoom.setRange (4, Constants::maxChannels, 1);
        trackZoom.setTooltip ("Set how many tracks fit on screen. Scroll to reach the other tracks.");
        trackZoom.onValueChange = [this] { setCompactVisibleTracks (juce::roundToInt (trackZoom.getValue())); };
        addChildComponent (trackScroll);
        trackScroll.setLookAndFeel (&trackScrollLook);
        trackScroll.setTitle ("Scroll tracks");
        trackScroll.setSingleStepSize (1);
        trackScroll.addListener (this);
        grid.scrollTracks = [this] (int delta) { scrollGridTracks (delta); };
        grid.revealKeyboardCell = [this] (Location location)
        {
            if (gridViewport.hasZoomCanvas())
                gridViewport.resetZoom();
            layout.firstTrack = layout.firstTrackToReveal (location.channel);
            if (!layout.stepVisible (location.step))
            {
                const int target = location.step / Layout::compactStepsPerPage;
                const int span = layout.visibleStepPages();
                setStepPageRange (target < layout.firstStep / Layout::compactStepsPerPage ? target : target - span + 1,
                                  layout.compact ? span : layout.stepPageSpan);
            }
            else
                sync();
        };
        addChildComponent (patternPicker);
        patternPicker.onDismiss = [this]
        {
            sync();
            if (isShowing())
                compactPattern.grabKeyboardFocus();
        };
        compactAccent.setTitle ("Switch accent");
        compactAccent.onClick = [this] { preview.onAccentSelected (!Palette::blueAccentSelected()); };
        compactClear.getProperties().set ("gridToolbarAction", true);
        compactClear.getProperties().set ("clearWithLabel", true);
        compactClear.setTitle ("Clear pattern");
        recordOptions.setTitle ("Recording timing options");
        recordOptions.onClick = [this] { recordingMenu(); };
        compactClear.onClick = [this]
        {
            const auto epoch = controller.processor.getUiBridge().getDocumentEpoch();
            if (confirmPatternClear && clearSource == controller.source() && clearEpoch == epoch)
            {
                controller.clearPattern();
                confirmPatternClear = false;
                if (layout.phoneTrackControls)
                {
                    returnToPhoneGrid();
                    return;
                }
            }
            else
            {
                confirmPatternClear = true;
                clearSource = controller.source();
                clearEpoch = epoch;
            }
            sync();
        };
        compactPattern.setTitle ("Pattern bank");
        controls.setTitle ("Open controls");
        deselect.setTitle ("Deselect cells");
        deselect.setButtonText ("Done");
        duplicate.setTitle ("Copy selected cells when dragging");
        page.setTitle ("Switch step page");
        page.setComponentID ("stepPagerButton");
        page.getProperties().set ("stepPage", true);
        addChildComponent (stepPagerOverlay);
        stepPagerOverlay.setTitle ("Step pager");
        stepPagerOverlay.setComponentID ("stepPagerPopup");
        stepPagerOverlay.setWantsKeyboardFocus (true);
        stepPagerOverlay.dismiss = [this] { setStepPagerOpen (false); };
        page.openSettingsOnHold = true;
        page.showSettings = [this] { toggleStepFollow(); };
        compactPattern.onClick = [this]
        {
            if (patternPicker.isVisible())
                patternPicker.dismiss();
            else
            {
                noteChooser.dismiss();
                cancelCompactGestures();
                patternPicker.open (layout.phoneTrackControls);
                sync();
            }
        };
        controls.onClick = [this]
        {
            const auto firstPage = layout.phoneTrackControls ? Panel::view : lastSettingsPanel;
            showPanel (panel == Panel::none || panel == Panel::generate ? firstPage : Panel::none);
        };
        controls.interceptPress = [this] (const auto& event)
        {
            return layout.phoneTrackControls && !controls.getToggleState() && event.mods.isLeftButtonDown();
        };
        controls.pressed = [this] (const auto&) { controls.onClick(); };
        controls.dragged = [this] (const auto& event)
        {
            for (auto* button : { &gridMenu, &moduleButton, &melodicButton, &songMenu })
                if (button->isVisible())
                    button->setState (button->getLocalBounds().contains (event.getEventRelativeTo (button).getPosition())
                                      ? juce::Button::buttonDown : juce::Button::buttonNormal);
        };
        controls.released = [this] (const auto& event)
        {
            for (auto* button : { &gridMenu, &moduleButton, &melodicButton, &songMenu })
            {
                button->setState (juce::Button::buttonNormal);
                if (controls.getToggleState() && button->isVisible() && button->isEnabled()
                    && button->getLocalBounds().contains (event.getEventRelativeTo (button).getPosition()))
                {
                    button->onClick();
                    return;
                }
            }
        };
        closePanel.onClick = [this] { showPanel (Panel::none); };
        deselect.onClick = [this]
        {
            grid.cancelGesture();
            controller.selected.reset();
            controller.cancelSelect();
            grid.copySelection = false;
            sync();
        };
        duplicate.onClick = [this] { grid.copySelection = !grid.copySelection; sync(); };
        preview.onCopySelection = duplicate.onClick;
        page.onClick = [this]
        {
            if (layout.phoneTrackControls)
            {
                setStepPagerOpen (!stepPagerOverlay.isVisible());
                return;
            }
            const int current = layout.firstStep / Layout::compactStepsPerPage;
            setStepPageRange ((current + 1) % layout.stepPageCount(), 1);
        };
        const std::array<juce::String, 5> names { "Project", "Pattern", "Feel", "View", "Help" };
        for (int i = 0; i < static_cast<int> (names.size()); ++i)
        {
            auto& tab = panelTabs[static_cast<size_t> (i)];
            addChildComponent (tab);
            tab.setButtonText (names[static_cast<size_t> (i)]);
            tab.onClick = [this, i]
            {
                const auto destination = static_cast<Panel> (i + static_cast<int> (Panel::project));
                showPanel (layout.phoneTrackControls && destination == Panel::pattern && panel == destination ? Panel::none : destination);
            };
        }
        grid.channelSettings = [this] (int channel)
        {
            if (showingPhoneChannelSettings())
            {
                if (selectedChannel == channel)
                    showPanel (Panel::none);
                else
                    showNoteChooser (channel, channelNote);
                return;
            }
            selectedChannel = channel;
            showPanel (Panel::channel);
            showNoteChooser (channel, channelNote);
        };
        grid.openTrackPlayback = [this] (int channel)
        {
            selectedChannel = channel;
            showPanel (Panel::channel);
        };
        addChildComponent (trackPlayback);
        trackPlayback.onClick = [this] { grid.openTrackPlayback (selectedChannel); };
        addChildComponent (channelOverlay);
        channelOverlay.dismiss = [this] { showPanel (Panel::none); };
        for (auto* value : { &loopStart, &loopLength })
        {
            addChildComponent (*value);
            value->valueFontSize = 18;
            value->onBegin = [this] { controller.begin ("Channel settings"); };
            value->onEnd = [this] { controller.commit(); };
            value->onCancel = [this] { controller.cancel(); };
        }
        addChildComponent (channelNote);
        channelNote.valueFontSize = 18;
        channelNote.caption = "MIDI note";
        channelNote.setTitle ("Channel MIDI note");
        channelNote.minimum = 0;
        channelNote.maximum = 127;
        channelNote.format = [this] (int note)
        {
            return controller.isControllerTrack (selectedChannel) ? "CC " + juce::String (note)
                : juce::MidiMessage::getMidiNoteName (note, true, true, 4) + " / " + juce::String (note);
        };
        channelNote.onChoose = [this]
        {
            showNoteChooser (selectedChannel, channelNote);
        };
        loopStart.caption = "Loop start";
        loopStart.setTitle ("Channel loop start");
        loopStart.minimum = 1;
        loopStart.onChange = [this] (int v)
        {
            const auto loop = controller.loop (selectedChannel);
            controller.command ("channel_loop_length", { selectedChannel + 1, juce::jmin (loop.loopLength, layout.steps - v + 1), v });
        };
        loopLength.caption = "Loop length";
        loopLength.setTitle ("Channel loop length");
        loopLength.minimum = 1;
        loopLength.onChange = [this] (int v) { controller.command ("channel_loop_length", { selectedChannel + 1, v, controller.loop (selectedChannel).loopStart + 1 }); };
        channelDirection.setTitle ("Playback direction");
        channelDirection.setTooltip ("Tap to advance to the next playback direction.");
        channelDirection.onClick = [this] { grid.advanceDirection (selectedChannel); };
        channelSolo.setTitle ("Track solo");
        channelSolo.setTooltip ("Hold Select while tapping to add or remove this track from the solo group.");
        channelSolo.onClick = [this] { controller.toggleSolo (selectedChannel, controller.useHeldSelect()); };
        addChildComponent (channelClear);
        for (auto* button : { &channelDirection, &channelSolo, &channelClear, &trackPlayback })
            button->getProperties().set ("controlButtonFontSize", 14.0f);
        channelClear.setTitle ("Clear track");
        channelClear.setTooltip ("Double-tap to clear this track");
        channelClear.onClick = [this]
        {
            if (!channelClearFlash.confirm())
                return;
            controller.clearTrack (selectedChannel);
            if (layout.compactOnPhone)
                showPanel (Panel::none);
        };
    }

    void NativeEditor::resetPhoneTrackLayout()
    {
        controller.poll();
        gridToggle.onClick();
        if (layout.compact) showPanel (Panel::none);
        grid.finishVelocityDrawing();
        gridViewport.resetZoom();
        grid.setMuteMode (false);
        controller.cancelSelect();
        controller.selected.reset();
        controller.layer = Layer::velocity;
        controller.chanceHeld = false;
        grid.copySelection = false;
        loopedStepPages.reset();
        layout.firstStep = 0;
        layout.firstTrack = layout.reverseTracks ? layout.maxFirstTrack() : 0;
        generate.setToggleState (false, juce::dontSendNotification);
        showPads.setToggleState (false, juce::dontSendNotification);
        heldPads.reset();
        if (!layout.compactOnPhone)
        {
            sync();
            return;
        }
        preferredCompactZoom = 6;
        uiPreferences->setValue ("iphoneVisibleTracks", preferredCompactZoom);
        layout.firstTrack = layout.reverseTracks ? Constants::maxChannels - preferredCompactZoom : 0;
        sync();
    }

    void NativeEditor::setCompactViewport (bool compact, int width, int height, bool phone, float viewportWidth, float viewportScale, bool portrait)
    {
        const bool onPhone = compact && phone;
        const bool auv3 = controller.processor.wrapperType == juce::AudioProcessor::wrapperType_AudioUnitv3;
        const bool tabletPlugin = !phone && layout.touchTracks && auv3;
        const bool usePhoneLayout = onPhone || (compact && tabletPlugin);
        const bool fullTablet = !compact && tabletPlugin;
        constexpr float wideVelocityViewport = 820.0f;
        const bool wideVelocity = compact && !phone && auv3
            && (viewportWidth > 0.0f ? viewportWidth : static_cast<float> (width)) >= wideVelocityViewport;
        const bool hadCycleStrip = layout.showsGridCycleStrip();
        layout.compactViewportScale = viewportScale;
        if (layout.compact == compact && layout.phoneTrackControls == usePhoneLayout && layout.compactOnPhone == onPhone
            && fullTabletPlugin == fullTablet)
        {
            if (compact && (juce::roundToInt (layout.compactWidth) != width || juce::roundToInt (layout.compactHeight) != height
                            || layout.wideCompactVelocity != wideVelocity || hadCycleStrip != layout.showsGridCycleStrip()))
            {
                cancelCompactGestures();
                if (patternPicker.isVisible())
                    patternPicker.dismiss();
                trackColourPopup.reset();
                trackColourContent.reset();
                layout.compactWidth = static_cast<float> (width);
                layout.compactHeight = static_cast<float> (height);
                layout.wideCompactVelocity = wideVelocity;
                sync();
            }
            return;
        }
        cancelCompactGestures();
        if (patternPicker.isVisible())
            patternPicker.dismiss();
        trackColourPopup.reset();
        trackColourContent.reset();
        if (layout.phoneTrackControls && !usePhoneLayout)
            for (auto* control : getChildren())
                setPhoneHeaderFaded (*control, false);
        layout.compact = compact;
        if (!compact)
            setGridLengthOpen (false);
        layout.wideCompactVelocity = wideVelocity;
        layout.phoneTrackControls = usePhoneLayout;
        page.getProperties().set ("stepPagerTrigger", usePhoneLayout);
        page.openSettingsOnHold = !usePhoneLayout;
        page.showSettings = usePhoneLayout ? std::function<void()>() : [this] { toggleStepFollow(); };
        stepPager.setPopupStyle (usePhoneLayout);
        (usePhoneLayout ? static_cast<juce::Component&> (stepPagerOverlay) : *this).addChildComponent (stepPager);
        if (usePhoneLayout)
            stepPager.setVisible (false);
        setCompactGridZen (usePhoneLayout && layout.compactGridZen);
        trackScroll.setAutoHide (!usePhoneLayout);
        if (showingPhoneNoteChooser())
            selectedChannel = noteChooserChannel;
        noteChooser.setMenuPage (usePhoneLayout);
        layout.compactOnPhone = onPhone;
        controlPreview.largeReadout = onPhone;
        melodicView.setPhoneHeader (onPhone);
        layout.railSide = static_cast<Layout::RailSide> (juce::jlimit (0, static_cast<int> (Layout::RailSide::menu), uiPreferences->getIntValue ("patternRailSide", 0)));
        layout.railPatterns = uiPreferences->getIntValue ("patternRailCount", 16) == 8 ? 8 : 16;
        layout.compactHeaderTopInset = usePhoneLayout && auv3 ? 4 : 0;
        padVelocityMode.phonePadStyle = onPhone;
        fullTabletPlugin = fullTablet;
        if (usePhoneLayout)
            grid.copySelection = false;
        compactPattern.getProperties().set ("patternBankNumber", usePhoneLayout);
        controls.setButtonText (usePhoneLayout ? juce::String() : "Settings");
        controls.getProperties().set ("icon", usePhoneLayout ? "menu" : "");
        controls.getProperties().set ("darkSettingsButton", compact && auv3 && usePhoneLayout);
        controls.setTitle (usePhoneLayout ? "Open menu" : "Open controls");
        panelTabs[3].setButtonText (usePhoneLayout ? "Settings" : "View");
        panelTabs[4].setButtonText (usePhoneLayout ? "About" : "Help");
        auto styleMenuButton = [usePhoneLayout] (juce::TextButton& button, phoneMenu::Icon icon, const char* label = "")
        {
            auto& properties = button.getProperties();
            if (usePhoneLayout)
            {
                properties.set ("phoneMenuIcon", static_cast<int> (icon));
                properties.set ("phoneMenuLabel", label);
            }
            else
            {
                properties.remove ("phoneMenuIcon");
                properties.remove ("phoneMenuLabel");
            }
        };
        for (size_t i = 0; i < panelTabs.size(); ++i)
        {
            if (i != 1)
                styleMenuButton (panelTabs[i], i == 2 ? phoneMenu::twoNotes : menuTabIcons[i]);
            panelTabs[i].getProperties().set ("phoneMenuTab", usePhoneLayout && i != 1);
        }
        const std::array<phoneMenu::Icon, 6> projectIcons {
            phoneMenu::add, phoneMenu::folder, phoneMenu::save, phoneMenu::previous, phoneMenu::next, phoneMenu::saveAs
        };
        for (size_t i = 0; i < projectButtons.size(); ++i)
            styleMenuButton (projectButtons[i], projectIcons[i]);
        projectHeader.compactMenu = usePhoneLayout;
        styleMenuButton (recordOptions, phoneMenu::clock);
        styleMenuButton (pinCompact, phoneMenu::grid);
        styleMenuButton (compactPads, phoneMenu::grid);
        styleMenuButton (metronome, phoneMenu::metronome, "Metronome");
        compactLink.getProperties().set ("phoneMenuSurface", usePhoneLayout);
        for (auto& button : railSides) button.getProperties().set ("phoneMenuSurface", usePhoneLayout);
        for (auto& button : railCounts) button.getProperties().set ("phoneMenuSurface", usePhoneLayout);
        styleMenuButton (showSwing, phoneMenu::eye, "Show swing on grid");
        styleMenuButton (dc, phoneMenu::palette, "Track colors");
        styleMenuButton (cellDisplay, phoneMenu::values, "Show values");
        styleMenuButton (trackOrder, phoneMenu::tracks);
        styleMenuButton (compactMutes, phoneMenu::grid);
        if (!usePhoneLayout)
            for (auto* button : { &gridMenu, &moduleButton, &melodicButton, &songMenu })
                button->getProperties().remove ("menuGlyphCentreX");
        moduleButton.getProperties().set ("icon", usePhoneLayout ? "modules" : "");
        songMenu.getProperties().set ("icon", usePhoneLayout ? "song" : "");
        melodicButton.getProperties().set ("icon", usePhoneLayout ? "melodic" : "");
        styleMenuButton (compactAccent, phoneMenu::palette);
        styleMenuButton (metronomeOptions, phoneMenu::twoNotes, "Click sound");
        styleMenuButton (midiOutput, phoneMenu::midi, "MIDI");
        midiOutput.getProperties().set ("phoneMenuTab", usePhoneLayout);
        trackZoom.getProperties().set ("phoneTrackStepper", usePhoneLayout);
        trackZoom.setTextBoxStyle (juce::Slider::TextBoxLeft, true, usePhoneLayout ? 104 : 92, 40);
        for (auto* button : { &compactPattern, &panelTabs[1] })
            if (usePhoneLayout)
                button->getProperties().set ("dropdown", true);
            else
                button->getProperties().remove ("dropdown");
        for (auto* button : std::initializer_list<juce::TextButton*> { &controls, &panelTabs[1] })
            button->getProperties().set ("dropdownInsetReduction", usePhoneLayout ? phoneDropdownInsetReduction - (auv3 ? 4 : 0) : 0);
        jamButton.getProperties().set ("hideJamLabel", usePhoneLayout);
        jamButton.setButtonText (usePhoneLayout ? juce::String() : juce::String ("Capture"));
        metronome.openSettingsOnHold = !usePhoneLayout;
        metronome.showSettings = usePhoneLayout ? std::function<void()>() : [this] { metronomeMenu (metronome); };
        metronome.setTooltip (usePhoneLayout ? "Toggle metronome" : "Right-click or hold for metronome settings");
        chanceLayer.setButtonText (usePhoneLayout ? "Prob" : "Chance");
        preferredCompactZoom = juce::jlimit (4, Constants::maxChannels, uiPreferences->getIntValue ("iphoneVisibleTracks", onPhone ? 6 : tabletPlugin ? 5 : 8));
        layout.compactVisibleTracks = preferredCompactZoom;
        layout.firstTrack = layout.reverseTracks ? layout.maxFirstTrack() : 0;
        layout.compactWidth = static_cast<float> (width);
        layout.compactHeight = static_cast<float> (height);
        layout.firstStep = 0;
        layout.compactStepPageSpan = 1;
        panel = Panel::none;
        midiOutput.setToggleState (false, juce::dontSendNotification);
        layout.randomVisible = false;
        generate.setToggleState (false, juce::dontSendNotification);
        setTempoOpen (false);
        setGridLengthOpen (false);
        preview.setCompact (compact, usePhoneLayout, onPhone);
        muteModeButton.setTitle (onPhone && layout.standalone ? "Mutes" : compact && !usePhoneLayout && !auv3 ? "Exit Mute Mode" : "Mute Mode");
        muteModeButton.getProperties().set ("outlinedIcon", usePhoneLayout || (compact && auv3));
        velocityLayer.setButtonText (compact ? "Vel" : "Velocity");
        const std::array<juce::String, 6> compactLabels { "New", "Load", "Save", "Previous project", "Next project", "Save as" };
        const std::array<juce::String, 6> desktopLabels { "NEW", "LOAD", "SAVE", juce::String::fromUTF8 ("◀"), juce::String::fromUTF8 ("▶"), "SAVE AS" };
        for (size_t i = 0; i < compactLabels.size(); ++i)
            projectButtons[i].setButtonText (compact ? compactLabels[i] : desktopLabels[i]);
        for (const auto index : { 0u, 1u, 2u, 5u })
            projectButtons[index].getProperties().set ("insetProjectArtwork", !compact);
        projectButtons[3].getProperties().set ("icon", compact ? "" : "projectPrevious");
        projectButtons[4].getProperties().set ("icon", compact ? "" : "projectNext");
        if (!compact)
        {
            for (auto* control : std::initializer_list<juce::Component*> {
                     &projectHeader, &swing, &subdivision, &showSwing, &velocityHumanize, &timingHumanize, &mutePattern,
                     &velocityLayer, &chanceLayer, &selectMode, &undoButton, &redoButton, &rate, &steps, &clear,
                     &left, &right, &muteModeButton, &record, &showPads, &generate, &gridViewport, &zoomSelection })
                control->setVisible (true);
            for (auto& button : projectButtons)
                button.setVisible (true);
            for (auto& button : patterns)
                button.setVisible (true);

            const auto compactOnly = std::initializer_list<juce::Component*> {
                &compactMutes, &pinCompact, &compactPads, &compactLink, &gridMenu, &moduleButton, &melodicButton, &songMenu, &trackZoom, &compactAccent, &compactClear, &recordOptions, &compactPattern, &controls,
                &closePanel, &deselect, &page, &duplicate, &channelNote, &trackPlayback, &loopStart, &loopLength,
                &randomPanel, &phoneAboutWordmark, &metronomeOptions, &channelDirection, &channelSolo, &channelClear
            };
            for (auto* control : compactOnly)
                control->setVisible (false);
            for (auto& side : railSides)
                side.setVisible (false);
            for (auto& count : railCounts)
                count.setVisible (false);
            for (auto& tab : panelTabs)
                tab.setVisible (false);
        }
        if (controller.processor.setStarterLayout (onPhone, compact && tabletPlugin, portrait))
            controller.refresh();
        else
            sync();
    }

    void NativeEditor::setCompactVisibleTracks (int count)
    {
        if (!layout.compact)
            return;
        cancelCompactGestures();
        noteChooser.dismiss();
        const int previousVisibleTracks = layout.visibleTracks();
        preferredCompactZoom = juce::jlimit (4, Constants::maxChannels, count);
        layout.compactVisibleTracks = juce::jmin (preferredCompactZoom, juce::jmax (4, layout.channels));
        if (layout.reverseTracks)
            layout.firstTrack += previousVisibleTracks - layout.visibleTracks();
        uiPreferences->setValue ("iphoneVisibleTracks", preferredCompactZoom);
        uiPreferences->saveIfNeeded();
        sync();
    }

    void NativeEditor::scrollGridTracks (int delta)
    {
        if (gridViewport.hasZoomCanvas())
            return;
        const int next = juce::jlimit (0, layout.maxFirstTrack(), layout.firstTrack + delta);
        if (next == layout.firstTrack)
            return;
        cancelCompactGestures();
        noteChooser.dismiss();
        layout.firstTrack = next;
        sync();
    }

    void NativeEditor::scrollBarMoved (juce::ScrollBar* bar, double start)
    {
        if (bar == &trackScroll)
            scrollGridTracks (juce::roundToInt (start) - layout.firstTrack);
    }

    void NativeEditor::TrackScrollBar::mouseDown (const juce::MouseEvent& event)
    {
        auto& gridLayout = editor.layout;
        if (gridLayout.phoneTrackControls && event.mods.isLeftButtonDown() && !event.mods.isPopupMenu())
        {
            if (event.getNumberOfClicks() == 2)
            {
                editor.setCompactGridZen (!gridLayout.compactGridZen);
                editor.cancelCompactGestures();
                editor.sync();
                return;
            }
        }
        juce::ScrollBar::mouseDown (event);
    }

    void NativeEditor::setCompactGridZen (bool enabled)
    {
        layout.compactGridZen = enabled;
        trackScroll.setTooltip (!layout.phoneTrackControls ? juce::String()
                              : enabled ? "Double-tap to show the header and inspector" : "Double-tap to expand the grid");
    }

    void NativeEditor::TrackScrollLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar& bar, int x, int y, int width, int height,
                                                          bool vertical, int thumbStart, int thumbSize, bool hovered, bool pressed)
    {
        // Trim only the painted edge facing Mod. Keep the thumb length and drag target intact.
        juce::LookAndFeel_V4::drawScrollbar (g, bar, x + artworkInset + modGap, y, juce::jmin (artworkWidth, width) - modGap, height,
                                            vertical, thumbStart, thumbSize, hovered, pressed);
    }

    int NativeEditor::TrackScrollLookAndFeel::getMinimumScrollbarThumbSize (juce::ScrollBar& bar)
    {
        return 2 * juce::jmin (artworkWidth, bar.getHeight());
    }

    void NativeEditor::layoutTrackScroll()
    {
        const int padding = layout.trackEndPadding();
        const int width = padding + (layout.compact ? Layout::compactTrackClearTrailingGap : 0);
        trackScrollLook.modGap = layout.phoneTrackControls ? 4 : 0;
        trackScrollLook.artworkWidth = juce::jmin (Layout::trackScrollWidth, padding);
        const int clearInkInset = (Layout::trackClearWidth - 20) / 2;
        trackScrollLook.artworkInset = layout.compact ? (width - trackScrollLook.artworkWidth) / 2
                                                   : (width - trackScrollLook.artworkWidth - clearInkInset) / 2;
        const int top = juce::roundToInt (layout.gridY() + layout.cellsY());
        const int bottom = juce::roundToInt (layout.gridY() + layout.cellsY()
                                           + (layout.visibleTracks() - 1) * layout.trackHeight() + layout.cellHeight());
        trackScroll.setBounds (gridViewport.getRight() - width, top, width, bottom - top);
    }

    void NativeEditor::cancelCompactGestures()
    {
        setStepPagerOpen (false);
        finishTempoScrub();
        preview.cancelGesture();
        randomPanel.cancelGesture();
        for (auto* value : { &swing, &subdivision, &velocityHumanize, &timingHumanize, &steps, &loopStart, &loopLength })
            value->cancelGesture();
        grid.cancelGesture();
    }

    void NativeEditor::showPanel (Panel next)
    {
        cancelCompactGestures();
        controller.commit();
        noteChooser.dismiss();
        if (patternPicker.isVisible())
            patternPicker.dismiss();
        confirmPatternClear = false;
        channelClearFlash.cancel();
        setTempoOpen (false);
        if (next != Panel::none)
        {
            songView.setVisible (false);
            melodicView.setVisible (false);
            moduleView.setVisible (false);
        }
        panel = next;
        if (panel == Panel::generate)
        {
            showPads.setToggleState (false, juce::dontSendNotification);
            randomPanel.generatePattern();
        }
        if (panel == Panel::midi)
            refreshCompactMidiMenu();
        if (next >= Panel::project && next <= Panel::midi && !phonePatternPanel())
            lastSettingsPanel = next;
        if (isShowing())
            grabKeyboardFocus();
        sync();
        repaint();
    }

    void NativeEditor::refreshCompactMidiMenu()
    {
        lastMidiPageUpdate = juce::Time::getMillisecondCounter();
        const auto& items = controller.processor.standaloneMidiMenuItems;
        if (!items)
            return;
        const auto menu = items (midiMenuViewport);
        decltype (midiMenuState) state;
        midiMenuActions.clear();
        for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
        {
            const auto& item = it.getItem();
            if (item.isSeparator)
                continue;
            state.emplace_back (item.text, item.isSectionHeader, item.isEnabled, item.isTicked);
            midiMenuActions.push_back (item.action);
        }
        if (state == midiMenuState)
            return;
        midiMenuState = std::move (state);
        midiMenuItems.clear();
        for (size_t i = 0; i < midiMenuState.size(); ++i)
        {
            const auto& [label, heading, enabled, checked] = midiMenuState[i];
            if (heading)
            {
                auto* title = new juce::Label ({}, label);
                midiMenuItems.add (title);
                title->setFont (font (15, true));
                title->setColour (juce::Label::textColourId, Palette::muted);
                midiMenuContents.addAndMakeVisible (title);
                continue;
            }
            auto* button = new juce::TextButton (checked ? juce::String::fromUTF8 ("✓  ") + label : label);
            midiMenuItems.add (button);
            button->setTitle (label);
            button->getProperties().set ("controlButtonFontSize", layout.phoneTrackControls ? 14.0f : 16.0f);
            button->getProperties().set ("phoneMenuSurface", layout.phoneTrackControls);
            button->setToggleState (checked, juce::dontSendNotification);
            button->setEnabled (enabled && midiMenuActions[i] != nullptr);
            button->onClick = [this, i]
            {
                const auto action = midiMenuActions[i];
                const juce::Component::SafePointer<NativeEditor> safe (this);
                if (action)
                    action();
                juce::MessageManager::callAsync ([safe]
                {
                    if (safe != nullptr && safe->panel == Panel::midi)
                        safe->refreshCompactMidiMenu();
                });
            };
            midiMenuContents.addAndMakeVisible (*button);
        }
        layoutCompactMidiMenu();
    }

    void NativeEditor::layoutCompactMidiMenu()
    {
        const int width = juce::jmax (0, midiMenuViewport.getWidth() - midiMenuViewport.getScrollBarThickness());
        constexpr int padding = 12, columnGap = 14;
        const int columnWidth = juce::jmax (0, (width - 2 * padding - columnGap) / 2);
        int column = 0, headingCount = 0;
        std::array<int, 2> y { padding, padding };
        for (size_t i = 0; i < midiMenuState.size(); ++i)
        {
            const bool heading = std::get<1> (midiMenuState[i]);
            if (heading && ++headingCount > 1)
                column = 1;
            auto& top = y[static_cast<size_t> (column)];
            const int height = heading ? 28 : layout.phoneTrackControls ? 48 : 42;
            midiMenuItems[static_cast<int> (i)]->setBounds (padding + column * (columnWidth + columnGap), top, columnWidth, height);
            top += height + 6;
        }
        midiMenuContents.setSize (width, juce::jmax (midiMenuViewport.getHeight(), juce::jmax (y[0], y[1]) + padding));
    }

    bool NativeEditor::phonePatternPanel() const
    {
        return layout.phoneTrackControls && panel == Panel::pattern;
    }

    void NativeEditor::ChannelOverlay::mouseDown (const juce::MouseEvent& event)
    {
        if (!card.contains (event.getPosition()))
            dismiss();
    }

    void NativeEditor::ChannelOverlay::paint (juce::Graphics& g)
    {
        {
            const juce::Graphics::ScopedSaveState clip (g);
            for (const auto& opener : trackOpeners)
                g.excludeClipRegion (opener);
            // Keep partially covered step numbers out of the phone popup's top margin.
            if (card.getRight() == getWidth())
            {
                g.setColour (Palette::app);
                g.fillRect (card.withTop (0).withBottom (card.getY() + 8));
            }
            g.fillAll (juce::Colours::black.withAlpha (0.65f));
        }
        phoneMenu::card (g, card.toFloat());
        text (g, "Play mode", playModeLabel.toFloat(), 12, Palette::text, true, juce::Justification::centredLeft);
    }

    void NativeEditor::returnToPhoneGrid()
    {
        if (layout.phoneTrackControls)
        {
            showPads.setToggleState (false, juce::dontSendNotification);
            showPanel (Panel::none);
        }
    }

    void NativeEditor::ControlOverlay::paint (juce::Graphics& g)
    {
        {
            const juce::Graphics::ScopedSaveState clip (g);
            g.excludeClipRegion (triggerBounds);
            g.fillAll (juce::Colours::black.withAlpha (0.28f));
        }
        paintPopupPanel (g, outline, Palette::accent, panelGlow);
    }

    void NativeEditor::ControlOverlay::mouseDown (const juce::MouseEvent& event)
    {
        if (!card.contains (event.getPosition()) && !outline.contains (event.position) && dismiss)
            dismiss();
    }

    void NativeEditor::setStepPagerOpen (bool open)
    {
        if (open == stepPagerOverlay.isVisible()
            || (open && (!layout.phoneTrackControls || layout.stepPageCount() <= 1 || !page.isVisible())))
            return;
        if (open)
        {
            cancelCompactGestures();
            setTempoOpen (false);
        }
        page.getProperties().set ("stepPopupOpen", open);
        page.setTitle (open ? "Close step pager" : "Switch step page");
        page.repaint();
        stepPager.setVisible (open);
        stepPagerOverlay.setVisible (open);
        if (open)
        {
            layoutStepPagerPopup();
            stepPagerOverlay.toFront (false);
        }
        if (isShowing() && (open || page.isShowing()))
            (open ? static_cast<juce::Component&> (stepPagerOverlay) : page).grabKeyboardFocus();
    }

    void NativeEditor::layoutStepPagerPopup()
    {
        constexpr int padding = 12, height = 66, anchorGap = 10;
        stepPagerOverlay.setBounds (getLocalBounds());
        stepPagerOverlay.triggerBounds = page.getBounds();
        const auto anchor = stepPagerOverlay.triggerBounds;
        const auto available = layout.compactContent (getLocalBounds()).reduced (8);
        const int width = juce::jmin (available.getWidth(), StepPager::popupWidthForPages (layout.stepPageCount()) + 2 * padding);
        stepPagerOverlay.card = juce::Rectangle<int> (anchor.getCentreX() - width / 2, anchor.getBottom() + anchorGap,
                                                    width, height + 2 * padding).constrainedWithin (available);
        stepPagerOverlay.outline = popupPanelOutline (stepPagerOverlay.card.toFloat().reduced (0.5f), 8.0f, anchor.toFloat());
        stepPager.setBounds (stepPagerOverlay.card.reduced (padding));
        stepPagerOverlay.repaint();
    }

    void NativeEditor::setTempoOpen (bool open)
    {
        if (tempoOpen == open || (open && (!layout.standalone || !tempoButton.isVisible() || patternPicker.isVisible())))
            return;
        if (open)
        {
            cancelCompactGestures();
            syncTempo();
        }
        tempoTaps = {};
        tempoOpen = open;
        if (!open)
            tempoInput.setVisible (false);
        tempoButton.getProperties().set ("tempoPopupOpen", open);
        tempoButton.repaint();
        tempoOverlay.setVisible (open);
        if (open)
        {
            layoutTempoPopup();
            tempoOverlay.toFront (false);
        }
        if (isShowing())
            (open ? static_cast<juce::Component&> (tempoOverlay) : tempoButton).grabKeyboardFocus();
    }

    void NativeEditor::layoutTempoPopup()
    {
        const bool wide = !layout.compactOnPhone;
        const int target = layout.compact ? 52 : Layout::touchTarget;
        const int inset = wide ? 20 : 12;
        const int width = wide ? 360 : 340;
        const int gap = 8;
        const int popupGap = 16;
        const int height = 2 * target + gap + 2 * inset;
        tempoOverlay.setBounds (getLocalBounds());
        tempoOverlay.triggerBounds = tempoOverlay.getLocalArea (&tempoButton, tempoButton.getLocalBounds());
        tempoOverlay.card = juce::Rectangle<int> (tempoOverlay.triggerBounds.getCentreX() - width / 2,
                                                  tempoOverlay.triggerBounds.getBottom() + popupGap, width, height)
                                .constrainedWithin (getLocalBounds().reduced (8));
        tempoOverlay.outline = popupPanelOutline (tempoOverlay.card.toFloat().reduced (0.5f), wide ? 10.0f : 8.0f,
                                                  tempoOverlay.triggerBounds.toFloat());
        auto controlsLine = tempoOverlay.card.reduced (inset);
        const auto tapLine = controlsLine.removeFromBottom (target);
        tapTempo.getProperties().set ("controlButtonFontSize", target >= 60 ? 19.0f : 16.0f);
        tapTempo.setBounds (tapLine.withSizeKeepingCentre (2 * target, target));
        controlsLine.removeFromBottom (gap);
        tempoDown.setBounds (controlsLine.removeFromLeft (target));
        tempoUp.setBounds (controlsLine.removeFromRight (target));
        tempoFader.getProperties().set ("wideTempoFader", wide);
        tempoFader.setBounds (controlsLine.reduced (10, 0));
        tempoInput.setBounds (controlsLine.withSizeKeepingCentre (96, target));
        tempoOverlay.repaint();
    }

    void NativeEditor::setGridLengthOpen (bool open)
    {
        if (gridLengthOverlay.isVisible() == open)
            return;
        if (open)
        {
            controller.refresh();
            if (!layout.compact || panel != Panel::pattern || controller.source() < 0)
                return;
            gridLengthSource = controller.source();
            gridLengthEpoch = controller.state.documentEpoch;
            gridLengthSlider.setValue (controller.state.playback.stepCount, juce::dontSendNotification);
            layoutGridLengthPopup();
        }
        else
            gridLengthSlider.hideTextBox (true);
        gridLengthButton.setToggleState (open, juce::dontSendNotification);
        gridLengthOverlay.setVisible (open);
        if (open)
            gridLengthOverlay.toFront (false);
        if (isShowing())
            (open ? static_cast<juce::Component&> (gridLengthOverlay) : gridLengthButton).grabKeyboardFocus();
    }

    void NativeEditor::layoutGridLengthPopup()
    {
        constexpr int width = 384, height = 118, target = 52;
        const auto menuBounds = layout.compactContent (getLocalBounds());
        gridLengthOverlay.setBounds (menuBounds);
        gridLengthOverlay.triggerBounds = gridLengthOverlay.getLocalArea (this, gridLengthButton.getBounds());
        const auto anchor = gridLengthOverlay.triggerBounds;
        gridLengthOverlay.card = juce::Rectangle<int> (anchor.getCentreX() - width / 2, anchor.getBottom() + 10, width, height)
                                     .constrainedWithin (gridLengthOverlay.getLocalBounds().reduced (8));
        gridLengthOverlay.outline = popupPanelOutline (gridLengthOverlay.card.toFloat().reduced (0.5f), 8.0f, anchor.toFloat());
        auto controlsArea = gridLengthOverlay.card.reduced (14);
        gridLengthDown.setBounds (controlsArea.removeFromLeft (target).withTrimmedTop (36).withHeight (target));
        gridLengthUp.setBounds (controlsArea.removeFromRight (target).withTrimmedTop (36).withHeight (target));
        gridLengthSlider.setBounds (controlsArea.reduced (10, 0));
        gridLengthOverlay.repaint();
    }

    void NativeEditor::syncTempo()
    {
        const int bpm = tempoScrub && tempoScrub->dragging ? tempoScrub->requested
            : juce::roundToInt (controller.processor.getStandaloneTempoBpm());
        tempoButton.setButtonText (juce::String (bpm) + " BPM");
        if (!tempoFader.isMouseButtonDown())
            tempoFader.setValue (bpm, juce::dontSendNotification);
        tempoDown.setEnabled (bpm > minimumTempoBpm);
        tempoUp.setEnabled (bpm < maximumTempoBpm);
    }

    void NativeEditor::finishTempoScrub()
    {
        if (const auto scrub = std::exchange (tempoScrub, std::nullopt))
        {
            tempoButton.setState (juce::Button::buttonNormal);
            if (scrub->dragging)
                controller.commit();
        }
    }

    void NativeEditor::registerTempoTap()
    {
        constexpr double msPerMinute = 60000.0;
        const double now = juce::Time::getMillisecondCounterHiRes();
        const double interval = now - tempoTaps.lastMs.value_or (now);
        if (!tempoTaps.lastMs || interval > msPerMinute / minimumTempoBpm)
        {
            tempoTaps = {};
            tempoTaps.lastMs = now;
            return;
        }
        if (interval < msPerMinute / maximumTempoBpm)
            return;

        tempoTaps.lastMs = now;
        tempoTaps.intervals[tempoTaps.next] = interval;
        tempoTaps.next = (tempoTaps.next + 1) % tempoTaps.intervals.size();
        tempoTaps.count = juce::jmin (tempoTaps.count + 1, tempoTaps.intervals.size());
        if (tempoTaps.count >= 2)
        {
            const double total = std::accumulate (tempoTaps.intervals.begin(), tempoTaps.intervals.end(), 0.0);
            const int bpm = juce::roundToInt (msPerMinute * static_cast<double> (tempoTaps.count) / total);
            controller.command ("standalone_tempo", { bpm });
        }
    }

    void NativeEditor::syncChannel()
    {
        selectedChannel = juce::jlimit (0, layout.channels - 1, selectedChannel);
        const auto& channel = controller.state.playback.channels[static_cast<size_t> (selectedChannel)];
        channelNote.setSoundName (channel.sound.enabled ? channel.shortSoundName() : "");
        const juce::String caption = channel.sound.enabled ? "Sound" : channel.controller ? "MIDI CC" : "MIDI note";
        if (channelNote.caption != caption)
        {
            channelNote.caption = caption;
            channelNote.setTitle (caption);
            channelNote.repaint();
        }
        channelNote.setValue (channel.controller ? channel.ccNumber : channel.note);
        const auto loop = controller.loop (selectedChannel);
        loopStart.maximum = layout.steps;
        loopStart.setValue (loop.loopStart + 1);
        loopLength.maximum = layout.steps - loop.loopStart;
        loopLength.setValue (loop.loopLength);
        loopStart.setEnabled (controller.source() >= 0);
        loopLength.setEnabled (controller.source() >= 0);
        const auto* direction = playbackDirectionLabel (channel.playbackMode);
        channelDirection.setButtonText (direction);
        channelDirection.setDescription (direction);
        channelDirection.setToggleState (channel.playbackMode != PlaybackMode::normal, juce::dontSendNotification);
        const auto soloGroup = controller.soloedChannels();
        const bool solo = soloGroup.test (static_cast<size_t> (selectedChannel));
        channelSolo.setButtonText (controller.selectHeld ? (solo ? "Remove from solo" : "Add to solo")
                                                        : (solo && soloGroup.count() == 1 ? "Exit solo" : "Solo"));
        channelSolo.setToggleState (solo, juce::dontSendNotification);
        for (auto* button : { &channelDirection, &channelSolo })
            button->setEnabled (controller.source() >= 0);
    }

    bool NativeEditor::showingCompactPadPreview() const
    {
        return layout.phoneTrackControls && !layout.compactGridZen && panel == Panel::none && showingRecordingPads()
            && !patternPicker.isVisible() && !showingPhoneNoteChooser();
    }

    bool NativeEditor::showingRecordingPads() const
    {
        return showPads.getToggleState() && (controller.selected.none() || controller.selection (true).empty());
    }

    juce::Rectangle<int> NativeEditor::compactPadPreviewBounds() const
    {
        return mainContentBounds().withHeight (76);
    }

    void NativeEditor::paintCompactPadPreview (juce::Graphics& g) const
    {
        const auto bounds = compactPadPreviewBounds().toFloat();
        g.setColour (Palette::shell);
        g.fillRect (bounds);
        if (layout.channels <= 0 || layout.steps <= 0)
            return;

        const auto tracks = Layout::padPreviewTracks (bounds);
        const float stepWidth = tracks.getWidth() / static_cast<float> (layout.steps);
        const float trackHeight = tracks.getHeight() / static_cast<float> (layout.channels);
        const int playhead = controller.playingStep - 1;
        if (!jamTarget && juce::isPositiveAndBelow (playhead, layout.steps))
        {
            g.setColour (Palette::accent.withAlpha (0.28f));
            g.fillRect (tracks.withX (tracks.getX() + static_cast<float> (playhead) * stepWidth).withWidth (stepWidth));
        }

        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto& playback = controller.state.playback;
        const int beatStride = Layout::beatAccentStride (playback.beatsPerStep);
        const int source = controller.source();
        for (int track = 0; track < layout.channels; ++track)
        {
            const int channel = layout.channelForTrack (track);
            const auto index = static_cast<size_t> (channel);
            const auto loop = controller.loop (channel);
            const bool muted = source >= 0 && playback.sourceChannelMutes[static_cast<size_t> (source)][index];
            const auto colour = Palette::channel (channel, controller.drumColors);
            const float y = tracks.getY() + static_cast<float> (track) * trackHeight;
            g.setColour (colour.withAlpha (muted ? 0.28f : 0.75f));
            g.fillRoundedRectangle (14.0f, y + 1.0f, 12.0f, trackHeight - 2.0f, 1.0f);
            if (jamTarget)
                continue;
            for (int step = 0; step < layout.steps; ++step)
            {
                const bool inLoop = step >= loop.loopStart && step < loop.loopStart + loop.loopLength;
                const bool active = inLoop && controller.cell ({ channel, step }).enabled;
                const bool hit = active && !muted && controller.sourceFlashes[index][static_cast<size_t> (step)] > now;
                const float opacity = muted ? 0.13f : 0.8f;
                g.setColour (hit ? colour.brighter (0.6f) : active ? colour.withAlpha (opacity)
                                                                 : Palette::border.withAlpha (inLoop && step % beatStride == 0 ? 0.75f : 0.32f));
                g.fillRoundedRectangle (layout.padPreviewCellArtwork (tracks, { channel, step }), 1.0f);
            }
        }
    }

    void NativeEditor::resizedCompact()
    {
        // Grid tools belong to editing; settings and channel pages have their own navigation.
        std::vector<juce::Component*> visible;
        const int w = getWidth();
        const auto contentBounds = layout.compactContent (getLocalBounds());
        const int gridX = contentBounds.getX();
        const int gridAreaWidth = contentBounds.getWidth();
        auto finish = [this, &visible, gridAreaWidth, gridX]
        {
            if (auto* popup = preview.openStepPopup())
            {
                if (std::ranges::find (visible, &preview) != visible.end())
                    visible.push_back (popup);
                else
                    preview.closeStepPopup();
            }
            if (auto* presets = grid.openPresetMenu(); presets != nullptr && presets->getParentComponent() == this)
                visible.push_back (presets);
            if (tempoOpen)
            {
                layoutTempoPopup();
                visible.push_back (&tempoOverlay);
            }
            if (stepPagerOverlay.isVisible())
            {
                if (std::ranges::find (visible, &page) != visible.end() && !patternPicker.isVisible()
                    && !noteChooser.isVisible() && !isProjectDialogOpen() && (panel == Panel::none || panel == Panel::generate))
                {
                    layoutStepPagerPopup();
                    visible.push_back (&stepPagerOverlay);
                }
                else
                    setStepPagerOpen (false);
            }
            if (gridLengthOverlay.isVisible())
            {
                if (std::ranges::find (visible, &gridLengthButton) != visible.end())
                {
                    layoutGridLengthPopup();
                    visible.push_back (&gridLengthOverlay);
                }
                else
                    setGridLengthOpen (false);
            }
            if (songView.isVisible())
                visible.push_back (&songView);
            if (moduleView.isVisible())
                visible.push_back (&moduleView);
            if (melodicView.isVisible())
                visible.push_back (&melodicView);
            if (projectBrowser.isVisible())
                visible.push_back (&projectBrowser);
            if (noteChooser.isVisible())
            {
                visible.push_back (&noteChooser);
                const int inspectorY = juce::roundToInt (layout.previewY());
                scaleInspector.setAreas ({ gridX, inspectorY, gridAreaWidth, Layout::compactInspectorHeight },
                                         { gridX + 12, layout.compactHeaderBottom() + 8, gridAreaWidth - 24, 98 });
                if (!showingSoundControls()) visible.push_back (&scaleInspector);
            }
            syncSoundInspector();
            if (discardChanges.isVisible())
                visible.push_back (&discardChanges);
            if (patternPicker.isVisible())
                visible.push_back (&patternPicker);
            if (trackColourPopup != nullptr && trackColourPopup->isVisible())
                visible.push_back (trackColourPopup.get());
            // Anchored panels and dropdowns manage their own visibility.
            for (auto* child : getChildren())
                if (child != &colorSchemes && child != &fineTouch && child != &controlPreview && child != &grid.choicePanel && dynamic_cast<ChoiceList*> (child) == nullptr)
                    child->setVisible (std::find (visible.begin(), visible.end(), child) != visible.end());
            syncNoteChooserGrid();
            if (tempoOpen)
                tempoOverlay.toFront (false);
            if (stepPagerOverlay.isVisible())
                stepPagerOverlay.toFront (false);
            if (gridLengthOverlay.isVisible())
                gridLengthOverlay.toFront (false);
            if (patternPicker.isVisible())
                patternPicker.toFront (false);
            if (projectBrowser.isVisible())
                projectBrowser.toFront (false);
        };
        auto place = [&visible] (juce::Component& component, int x, int y, int width, int height)
        {
            component.setBounds (x, y, width, height);
            visible.push_back (&component);
        };
        const bool phone = layout.phoneTrackControls;
        const bool projectDialog = isProjectDialogOpen();
        if (projectDialog && phone)
        {
            finish();
            return;
        }
        if (layout.hasPatternRail())
        {
            const auto rail = layout.patternRailBounds (getLocalBounds());
            const bool horizontal = layout.horizontalRail();
            constexpr int gap = 4;
            const int length = horizontal ? rail.getWidth() : rail.getHeight();
            const int depth = horizontal ? rail.getHeight() : rail.getWidth();
            const int stride = depth / (layout.railPatterns / 8);
            const int inset = layout.railSide == Layout::RailSide::right || layout.railSide == Layout::RailSide::bottom ? gap : 0;
            const auto tile = [&] (juce::Component& button, int index, int cross, int size)
            {
                const int start = index * (length + gap) / 9;
                const int extent = (index + 1) * (length + gap) / 9 - start - gap;
                if (horizontal)
                    place (button, rail.getX() + start, rail.getY() + inset + cross, extent, size - gap);
                else
                    place (button, rail.getX() + inset + cross, rail.getY() + start, size - gap, extent);
            };
            for (int i = 0; i < layout.railPatterns; ++i)
                tile (patterns[static_cast<size_t> (i)], i % 8, i / 8 * stride, stride);
            tile (mutePattern, 8, 0, depth);
        }
        const bool phoneChooser = !projectDialog && showingPhoneNoteChooser();
        const bool trackSettings = showingPhoneChannelSettings();
        auto& zoomSlot = !phone && moduleView.isVisible() ? moduleToggle : zoomSelection;
        const bool dedicatedMutes = phone || controller.processor.wrapperType == juce::AudioProcessor::wrapperType_AudioUnitv3;
        juce::TextButton& selectionSlot = grid.isMuteMode() && !dedicatedMutes ? muteModeButton : selectMode;
        const bool gridHeader = projectDialog || phoneChooser || trackSettings || panel == Panel::none || panel == Panel::generate;
        const bool patternOpen = !projectDialog && phonePatternPanel();
        const bool menuOpen = !projectDialog && phone && !patternOpen && panel >= Panel::project && panel <= Panel::midi;
        auto& patternButton = panelTabs[1];
        const int toolbarInset = phone ? 0 : 2;
        const int toolbarY = toolbarInset + layout.compactHeaderTopInset + layout.railTopInset();
        const int toolbarHeight = Layout::compactHeaderHeight - 2 * toolbarInset;
        const int headerBottom = layout.compactHeaderBottom();
        for (int channel = 0; channel < Constants::maxChannels; ++channel)
            grid.trackSettingsButton (channel).setToggleState (trackSettings && selectedChannel == channel, juce::dontSendNotification);
        controls.setToggleState (menuOpen, juce::dontSendNotification);
        generate.setToggleState (panel == Panel::generate, juce::dontSendNotification);
        if (phone)
        {
            patternButton.setToggleState (patternOpen, juce::dontSendNotification);
            patternButton.setTitle (patternOpen ? "Close pattern settings" : "Open pattern settings");
        }
        else
            patternButton.setTitle ({});
        if (phone)
            controls.setTitle (menuOpen ? "Close menu" : "Open menu");
        patternPicker.setBounds (gridX, headerBottom, gridAreaWidth, contentBounds.getBottom() - headerBottom);
        auto placePlay = [&] (int x, int width)
        {
            play.setBounds (x, toolbarY, width, toolbarHeight);
            stop.setBounds (play.getBounds());
            visible.push_back (controller.processor.isStandaloneTransportPlaying() ? &stop : &play);
        };
        const bool patternBankOpen = phone && patternPicker.isVisible();
        const bool auv3 = controller.processor.wrapperType == juce::AudioProcessor::wrapperType_AudioUnitv3;
        const bool showPage = !jamTarget && (auv3 || layout.compactOnPhone || layout.stepPageCount() > 1);
        if (phone && !layout.compactGridZen && (gridHeader || menuOpen || patternOpen))
        {
            const bool standalone = layout.standalone;
            const int buttonWidth = headerMaster != nullptr && gridAreaWidth < 750 ? 40 : 42;
            constexpr int groupGap = 10;
            const int patternWidth = dropdownWidth (patternButton.getButtonText()) - 2 * phoneDropdownInsetReduction + (auv3 ? 8 : 0);
            const int menuWidth = buttonWidth;
            auto& transport = controller.processor.isStandaloneTransportPlaying() ? stop : play;
            struct HeaderControl
            {
                juce::Component& component;
                int width;
                bool startsGroup = true;
            };
            const int pageWidth = auv3 ? 38 : 42;
            const HeaderControl header[] {
                { compactPattern, layout.hasPatternRail() ? 0 : 50 },
                { velocityLayer, 42 },
                { chanceLayer, 46, false },
                { selectionSlot, 52, false },
                { zoomSlot, buttonWidth, false },
                { page, auv3 ? 0 : pageWidth, false },
                { undoButton, 38 },
                { redoButton, 38, false },
                { page, auv3 ? pageWidth : 0 },
                { generate, buttonWidth },
                { jamButton, standalone ? buttonWidth : 0 },
                { showPads, buttonWidth },
                { muteModeButton, dedicatedMutes ? buttonWidth : 0 },
                { record, buttonWidth },
                { tempoButton, standalone ? 46 : 0 },
                { transport, standalone ? buttonWidth : 0 },
                { patternButton, patternWidth },
                { controls, menuWidth },
            };
            const juce::Component* opener = patternOpen ? &patternButton : menuOpen ? &controls : patternBankOpen ? &compactPattern : nullptr;
            int freeWidth = gridAreaWidth, gaps = -1;
            for (const auto& item : header)
            {
                freeWidth -= item.width;
                if (item.width > 0 && item.startsGroup)
                    ++gaps;
            }

            // Audio AUv3 shares the space between Page and Generate with Master.
            int masterWidth = 0;
            if (headerMaster != nullptr)
            {
                setPhoneHeaderFaded (*headerMaster, opener != nullptr);
                ++gaps;
                masterWidth = std::clamp (freeWidth - 2 * (gaps + 1), 0, 160);
                freeWidth -= masterWidth;
            }
            int x = 0, gapIndex = 0, distributed = 0;
            const auto spreadGap = [&]
            {
                const int next = ++gapIndex * freeWidth / gaps;
                x += next - distributed;
                distributed = next;
            };
            for (const auto& item : header)
            {
                setPhoneHeaderFaded (item.component, opener != nullptr && opener != &item.component);
                if (item.width == 0)
                    continue;
                if (x != 0 && item.startsGroup)
                {
                    if (auv3)
                    {
                        const int gap = std::clamp (freeWidth / (gaps + 1), 1, groupGap);
                        if (&item.component == &generate)
                        {
                            const int rightGroup = gridAreaWidth - patternWidth - menuWidth - (dedicatedMutes ? 4 : 3) * buttonWidth
                                                   - (dedicatedMutes ? 6 : 5) * gap;
                            if (headerMaster != nullptr)
                                place (*headerMaster, gridX + (x + rightGroup - masterWidth) / 2, toolbarY, masterWidth, toolbarHeight);
                            x = rightGroup;
                        }
                        else x += &item.component == &patternButton ? 2 * gap : gap;
                    }
                    else
                    {
                        spreadGap();
                        if (&item.component == &generate && headerMaster != nullptr)
                        {
                            place (*headerMaster, gridX + x, toolbarY, masterWidth, toolbarHeight);
                            x += masterWidth;
                            spreadGap();
                        }
                    }
                }
                if (&item.component != &page || showPage)
                    place (item.component, gridX + x, toolbarY, item.width, toolbarHeight);
                x += item.width;
            }
            if (standalone)
                (&transport == &play ? stop : play).setBounds (transport.getBounds());
        }
        if (gridHeader)
        {
            if (!projectDialog && patternBankOpen)
            {
                finish();
                return;
            }
            if (!phone)
            {
                place (compactPattern, 6, toolbarY, 104, toolbarHeight);
                place (velocityLayer, 114, toolbarY, 45, toolbarHeight);
                place (chanceLayer, 159, toolbarY, 49, toolbarHeight);
                place (selectionSlot, 208, toolbarY, 45, toolbarHeight);
                if (controller.selected.any() || controller.shiftDown ({}))
                {
                    place (deselect, 253, toolbarY, 34, toolbarHeight);
                    if (controller.selected.any() && !layout.usesTouchInspector())
                        place (duplicate, 287, toolbarY, 34, toolbarHeight);
                }
                place (zoomSlot, 321, toolbarY, 34, toolbarHeight);
                if (showPage)
                    place (page, 355, toolbarY, 34, toolbarHeight);
                place (undoButton, 389, toolbarY, 28, toolbarHeight);
                place (redoButton, 417, toolbarY, 28, toolbarHeight);
                if (layout.standalone)
                {
                    int edge = w - 6;
                    const auto fromRight = [&] (juce::Component& button, int width)
                    {
                        place (button, edge - width, toolbarY, width, toolbarHeight);
                        edge -= width + 2;
                    };
                    fromRight (controls, 61);
                    fromRight (record, 32);
                    fromRight (showPads, 32);
                    fromRight (jamButton, 32);
                    fromRight (generate, 68);
                    fromRight (metronome, 32);
                    fromRight (tempoButton, 58);
                    placePlay (edge - 32, 32);
                }
                else
                {
                    place (controls, w - 74, toolbarY, 68, toolbarHeight);
                    place (record, w - 110, toolbarY, 32, toolbarHeight);
                    place (showPads, w - 146, toolbarY, 32, toolbarHeight);
                    if (dedicatedMutes)
                        place (muteModeButton, showPads.getX() - 36, toolbarY, 32, toolbarHeight);
                    place (generate, (dedicatedMutes ? muteModeButton : showPads).getX() - 78, toolbarY, 74, toolbarHeight);
                    if (headerMaster != nullptr)
                        place (*headerMaster, 451, toolbarY, std::min (160, generate.getX() - 457), toolbarHeight);
                }
            }
            if (!layout.compactGridZen && !projectDialog && showingCompactPadPreview())
            {
                const auto bounds = compactPadPreviewBounds();
                if (jamTarget)
                    place (jamInputRoll, bounds.getX(), bounds.getY(), bounds.getWidth(), bounds.getHeight());
                place (recordingStrip, bounds.getX(), bounds.getBottom(), bounds.getWidth(), contentBounds.getBottom() - bounds.getBottom());
                layoutRecordingPads();
                repaint (bounds);
                finish();
                return;
            }
            const int inspectorY = juce::roundToInt (layout.previewY());
            if (!layout.compactGridZen && !noteChooser.isVisible())
            {
                if (!projectDialog && panel == Panel::generate)
                    place (randomPanel, gridX, inspectorY, gridAreaWidth, Layout::compactInspectorHeight);
                else if (!projectDialog && !trackSettings && showingRecordingPads())
                {
                    place (recordingStrip, gridX, inspectorY, gridAreaWidth, Layout::compactInspectorHeight);
                    layoutRecordingPads();
                }
                else if (grid.isMuteMode())
                {
                    const int centre = gridX + gridAreaWidth / 2 + 74;
                    place (muteLabel, centre - 270, inspectorY + 3, 154, 42);
                    place (muteLasso, centre - 108, inspectorY + 3, 104, 42);
                    place (mutePaint, centre + 4, inspectorY + 3, 104, 42);
                }
                else
                {
                    place (preview, gridX, inspectorY, gridAreaWidth, Layout::compactInspectorHeight);
                    preview.setInspectorBounds (preview.getLocalBounds());
                }
            }
            const bool showJamRoll = !projectDialog && jamTarget.has_value();
            const juce::Rectangle<int> gridBounds { gridX, juce::roundToInt (layout.gridY()), gridAreaWidth, juce::roundToInt (layout.gridHeight()) };
            place (gridViewport, gridBounds.getX(), gridBounds.getY(), gridBounds.getWidth(), gridBounds.getHeight());
            if (layout.compactGridZen && gridViewport.isZoomed())
                place (zoomSelection, gridX + 4, layout.railTopInset() + 2, 42, 36);
            if (showJamRoll)
                place (jamInputRoll, gridBounds.getX(), gridBounds.getY(), gridBounds.getWidth(), gridBounds.getHeight());
            if (layout.phoneTrackControls || layout.maxFirstTrack() > 0)
            {
                layoutTrackScroll();
                visible.push_back (&trackScroll);
            }
            if (trackSettings)
            {
                const bool soundStrip = phoneChooser && showingSoundControls();
                const bool expandSound = layout.compactOnPhone && soundStrip;
                auto area = gridViewport.getBounds();
                if (expandSound)
                    area.setBottom (contentBounds.getBottom());
                const auto& opener = grid.trackSettingsButton (selectedChannel);
                channelOverlay.trackOpeners.clear();
                for (int track = layout.firstTrack; track <= layout.lastVisibleTrack(); ++track)
                {
                    const auto& button = grid.trackSettingsButton (layout.channelForTrack (track));
                    channelOverlay.trackOpeners.add (gridViewport.getLocalArea (&button, button.getLocalBounds()));
                }
                channelOverlay.card = area.withZeroOrigin().reduced (8, 4).withLeft (opener.getRight() + 12);
                if (phoneChooser && layout.compactOnPhone)
                {
                    constexpr int popupGap = 10;
                    channelOverlay.card.setTop (popupGap);
                    channelOverlay.card.setRight (area.getWidth());
                    if (expandSound)
                        channelOverlay.card.setBottom (area.getHeight() - popupGap);
                }
                if (!phoneChooser)
                    channelOverlay.card = channelOverlay.card.withSizeKeepingCentre (std::min (460, channelOverlay.card.getWidth()), std::min (110, channelOverlay.card.getHeight()));
                channelOverlay.playModeLabel = {};
                channelOverlay.setBounds (area);
                channelOverlay.toFront (false);
                channelOverlay.repaint();
                visible.push_back (&channelOverlay);

                auto content = getLocalArea (&channelOverlay, channelOverlay.card).reduced (14, 12);
                auto settingsArea = content;
                if (phoneChooser && !soundStrip)
                {
                    settingsArea = content.reduced (14, 0).removeFromTop (42);
                    settingsArea.removeFromLeft (222);
                }
                if (phoneChooser)
                {
                    noteChooser.setMenuArea (content);
                    noteChooser.toFront (false);
                }
                const auto placeControl = [&place] (juce::Component& component, juce::Rectangle<int> bounds)
                {
                    place (component, bounds.getX(), bounds.getY(), bounds.getWidth(), bounds.getHeight());
                    component.toFront (false);
                };
                if (!phoneChooser)
                {
                    settingsArea = settingsArea.withSizeKeepingCentre (settingsArea.getWidth(), std::min (68, settingsArea.getHeight()));
                    auto direction = settingsArea.removeFromRight (settingsArea.getWidth() * 2 / 5);
                    channelOverlay.playModeLabel = channelOverlay.getLocalArea (this, direction.removeFromTop (20));
                    placeControl (channelDirection, direction);
                    placeControl (loopStart, settingsArea.removeFromLeft (settingsArea.getWidth() / 2).withTrimmedRight (8));
                    placeControl (loopLength, settingsArea.withTrimmedRight (8));
                }
                else if (!soundStrip)
                {
                    const int width = std::min (112, (settingsArea.getWidth() - 12) / 3);
                    channelClear.setEnabled (controller.source() >= 0);
                    placeControl (channelClear, settingsArea.removeFromRight (width));
                    settingsArea.removeFromRight (6);
                    placeControl (trackPlayback, settingsArea.removeFromRight (width));
                    settingsArea.removeFromRight (6);
                    placeControl (channelSolo, settingsArea.removeFromRight (width));
                }
            }
            finish();
            return;
        }
        if (menuOpen || patternOpen)
        {
            layoutPhoneMenu (visible);
            finish();
            return;
        }
        else
        {
            place (undoButton, w - 300, toolbarY, 34, toolbarHeight);
            place (redoButton, w - 264, toolbarY, 34, toolbarHeight);
            if (layout.standalone)
            {
                placePlay (w - 220, 36);
                place (tempoButton, w - 180, toolbarY, 86, toolbarHeight);
            }
            place (closePanel, w - 84, toolbarY, 78, toolbarHeight);
        }
        if (panel != Panel::channel)
        {
            const int tabCount = static_cast<int> (panelTabs.size());
            const int tabWidth = (w - 24) / tabCount;
            for (int i = 0; i < tabCount; ++i)
            {
                auto& tab = panelTabs[static_cast<size_t> (i)];
                place (tab, 12 + i * tabWidth, 46, tabWidth - 6, 40);
                tab.setToggleState (panel == static_cast<Panel> (i + static_cast<int> (Panel::project)), juce::dontSendNotification);
            }
        }
        switch (panel)
        {
            case Panel::project:
                place (projectHeader, 24, 108, w - 48, 44);
                place (projectButtons[1], 24, 180, 124, 48);
                place (projectButtons[0], 158, 180, 124, 48);
                place (projectButtons[5], 292, 180, 124, 48);
                place (projectButtons[2], 426, 180, 124, 48);
                place (projectButtons[3], 24, 256, 172, 44);
                place (projectButtons[4], 206, 256, 172, 44);
                break;
            case Panel::pattern:
                place (gridLengthButton, 28, 146, 120, 46);
                place (rate, 164, 146, 160, 46);
                place (record, 372, 146, 64, 46);
                place (left, 28, 248, 60, 44);
                place (right, 94, 248, 60, 44);
                place (compactClear, w - 224, 248, 196, 44);
                break;
            case Panel::feel:
                place (showSwing, 300, 104, 44, 44);
                place (swing, 22, 128, 152, 76);
                place (subdivision, 190, 128, 100, 76);
                place (velocityHumanize, 366, 128, 176, 76);
                place (timingHumanize, 562, 128, 176, 76);
                break;
            case Panel::view:
                place (dc, 28, 130, 168, 48);
                place (cellDisplay, 212, 130, 168, 48);
                place (trackOrder, 396, 130, 168, 48);
                place (compactAccent, 580, 130, 206, 48);
                place (trackZoom, 418, 224, 150, 44);
                place (compactMutes, 28, 180, 208, 42);
                place (recordOptions, 580, 292, 206, 44);
                place (songMenu, 255, 342, 98, 44);
                if (controller.processor.hasSoundOutput())
                {
                    place (moduleButton, 365, 342, 196, 44);
                    place (melodicButton, 580, 342, 206, 44);
                }
                if (layout.standalone && (controller.processor.showStandaloneMidiOutputMenu || controller.processor.standaloneMidiMenuItems))
                    place (midiOutput, 255, 292, 300, 44);
                break;
            case Panel::midi:
                place (midiMenuViewport, 16, 100, w - 32, getHeight() - 116);
                layoutCompactMidiMenu();
                break;
            case Panel::channel:
                place (channelNote, 28, 106, 152, 68);
                place (loopStart, 28, 206, 156, 68);
                place (loopLength, 200, 206, 156, 68);
                if (phone)
                {
                    place (channelDirection, 372, 226, 176, 48);
                    place (channelSolo, 560, 226, 118, 48);
                }
                break;
            case Panel::help:
                place (phoneAboutWordmark, w - 264, 120, 244, 128);
                phoneAboutWordmark.setArtworkBounds ({});
                break;
            case Panel::generate:
            case Panel::none: break;
        }
        finish();
    }

    bool NativeEditor::phoneMenuContains (juce::Point<int> point) const
    {
        const PhoneMenuLayout menu (layout.compactContent (getLocalBounds()), phonePatternPanel());
        return menu.body.contains (point) || (!phonePatternPanel() && (menu.tabs.contains (point) || menu.modes.contains (point)));
    }

    void NativeEditor::layoutPhoneMenu (std::vector<juce::Component*>& visible)
    {
        const PhoneMenuLayout menu (layout.compactContent (getLocalBounds()), phonePatternPanel());
        auto place = [&visible] (juce::Component& component, juce::Rectangle<int> bounds)
        {
            component.setBounds (bounds);
            visible.push_back (&component);
        };
        auto placeLine = [&place] (juce::Rectangle<int> bounds, std::initializer_list<juce::Component*> components)
        {
            const int count = static_cast<int> (components.size());
            const int available = bounds.getWidth() - 8 * (count - 1);
            int index = 0;
            for (auto* component : components)
            {
                const int start = index * available / count;
                const int end = (index + 1) * available / count;
                place (*component, bounds.withX (bounds.getX() + start + index * 8).withWidth (end - start));
                ++index;
            }
        };
        if (!phonePatternPanel())
        {
            auto modes = menu.modes;
            const int count = controller.processor.hasSoundOutput() ? 4 : 2;
            const int height = std::min (76, (modes.getHeight() - (count - 1) * 6) / count);
            const std::array buttons { &gridMenu, count == 4 ? &moduleButton : &songMenu, &melodicButton, &songMenu };
            for (int i = 0; i < count; ++i)
            {
                auto& button = *buttons[static_cast<size_t> (i)];
                button.getProperties().set ("menuGlyphCentreX", controls.getBounds().toFloat().getCentreX() - static_cast<float> (modes.getX()));
                place (button, modes.removeFromTop (height));
                modes.removeFromTop (6);
            }
            if (layout.standalone && (controller.processor.showStandaloneMidiOutputMenu || controller.processor.standaloneMidiMenuItems))
                placeLine (menu.tabs, { &panelTabs[0], &panelTabs[2], &panelTabs[3], &midiOutput, &panelTabs[4] });
            else
                placeLine (menu.tabs, { &panelTabs[0], &panelTabs[2], &panelTabs[3], &panelTabs[4] });
        }
        for (size_t i = 0; i < panelTabs.size(); ++i)
            panelTabs[i].setToggleState (panel == static_cast<Panel> (static_cast<int> (Panel::project) + static_cast<int> (i)), juce::dontSendNotification);
        midiOutput.setToggleState (panel == Panel::midi, juce::dontSendNotification);

        const int topInset = panel == Panel::project ? 14 : 44;
        auto leftControls = PhoneMenuLayout::controls (menu.left, topInset);
        auto rightControls = PhoneMenuLayout::controls (menu.right, topInset);
        const int lineStride = panel == Panel::view ? std::min (56, rightControls.getHeight() / (layout.canChoosePatternLayout() ? 4 : 3))
                                                   : std::min (58, rightControls.getHeight() / 4);
        const int buttonHeight = std::min (48, lineStride - 2);
        switch (panel)
        {
            case Panel::project:
                place (projectHeader, leftControls.withHeight (68));
                placeLine (leftControls.withTrimmedTop (82).withHeight (buttonHeight),
                     { &projectButtons[3], &projectButtons[4] });
                placeLine (rightControls.withHeight (buttonHeight), { &projectButtons[1], &projectButtons[0] });
                placeLine (rightControls.withTrimmedTop (lineStride).withHeight (buttonHeight), { &projectButtons[5], &projectButtons[2] });
                break;
            case Panel::pattern:
            {
                const auto gridControls = leftControls.withTrimmedTop (20).withHeight (buttonHeight);
                const auto editControls = PhoneMenuLayout::controls (menu.body, std::min (194, menu.body.getHeight() - buttonHeight - 8)).withHeight (buttonHeight);
                place (gridLengthButton, gridControls.withWidth (114));
                place (rate, gridControls.withTrimmedLeft (122));
                place (left, editControls.withWidth (52));
                place (right, left.getBounds().translated (60, 0));
                place (compactClear, editControls.withLeft (editControls.getRight() - 190));
                break;
            }
            case Panel::feel:
                placeLine (leftControls.withHeight (80), { &swing, &subdivision });
                placeLine (rightControls.withHeight (80), { &velocityHumanize, &timingHumanize });
                place (showSwing, leftControls.withTrimmedTop (100).withHeight (buttonHeight));
                break;
            case Panel::view:
            {
                if (layout.standalone)
                    placeLine (leftControls.removeFromTop (lineStride).withHeight (buttonHeight), { &metronome, &metronomeOptions });
                place (recordOptions, leftControls.removeFromTop (lineStride).withHeight (buttonHeight));
                compactPads.setButtonText ("Show pads for visible tracks");

                place (compactPads, leftControls.removeFromTop (lineStride).withHeight (buttonHeight));
                if (controller.processor.wrapperType == juce::AudioProcessor::wrapperType_AudioUnitv3)
                {
                    pinCompact.setToggleState (uiPreferences->getBoolValue ("alwaysShowPlugin", false), juce::dontSendNotification);
                    place (pinCompact, leftControls.removeFromTop (lineStride).withHeight (buttonHeight));
                }
                if (layout.canChoosePatternLayout())
                {
                    for (auto& count : railCounts)
                        count.setEnabled (layout.hasPatternRail());
                    for (size_t i = 0; i < railSides.size(); ++i)
                        railSides[i].setToggleState (static_cast<size_t> (layout.railSide) == i, juce::dontSendNotification);
                    railCounts[0].setToggleState (layout.railPatterns == 8, juce::dontSendNotification);
                    railCounts[1].setToggleState (layout.railPatterns == 16, juce::dontSendNotification);
                    placeLine (rightControls.withTrimmedTop (2 * lineStride).withHeight (buttonHeight), { &railCounts[0], &railCounts[1] });
                    // Give Bottom extra room even beside the two-column strip.
                    auto choices = rightControls.withTrimmedTop (3 * lineStride).withHeight (buttonHeight);
                    constexpr int gap = 4, extra = 14;
                    const int width = (choices.getWidth() - 4 * gap - extra) / 5;
                    for (auto& side : railSides)
                    {
                        const bool bottom = &side == &railSides[static_cast<size_t> (Layout::RailSide::bottom)];
                        place (side, choices.removeFromLeft (width + (bottom ? extra : 0)));
                        choices.removeFromLeft (gap);
                    }
                }
                place (trackZoom, rightControls.removeFromTop (lineStride).withHeight (buttonHeight));
                place (cellDisplay, rightControls.removeFromTop (lineStride).withHeight (buttonHeight));
                auto row = (layout.canChoosePatternLayout() ? leftControls : rightControls).withHeight (buttonHeight);
                const int halfWidth = (row.getWidth() - 8) / 2;
                trackOrder.setButtonText (row.getWidth() < 300 ? "Reverse" : "Reverse tracks");
                place (trackOrder, row.removeFromLeft (halfWidth));
                place (dc, row.removeFromRight (halfWidth));
                break;
            }
            case Panel::midi:
            {
                auto devices = menu.body;
                if (layout.standalone && controller.processor.showLinkSettings)
                {
                    devices.removeFromTop (8);
                    place (compactLink, devices.removeFromTop (48).reduced (12, 0));
                }
                place (midiMenuViewport, devices);
                layoutCompactMidiMenu();
                break;
            }
            case Panel::help:
            {
                const auto brand = menu.aboutBrandColumn();
                place (phoneAboutWordmark, menu.body);
                phoneAboutWordmark.setArtworkBounds (brand.withSizeKeepingCentre (juce::jmin (314.0f, brand.getWidth() - 24), 134.0f)
                                                          .translated (static_cast<float> (-menu.body.getX()), static_cast<float> (-menu.body.getY() - 20)));
                break;
            }
            case Panel::generate:
            case Panel::none:
            case Panel::channel: break;
        }
    }

    void NativeEditor::paintPhoneMenu (juce::Graphics& g) const
    {
        const PhoneMenuLayout menu (layout.compactContent (getLocalBounds()), phonePatternPanel());
        const auto body = menu.body.toFloat();
        const auto leftCard = menu.left.toFloat();
        const auto rightCard = menu.right.toFloat();
        const auto labelAbove = [&g] (juce::Rectangle<int> bounds, const juce::String& label)
        {
            text (g, label, bounds.translated (0, -20).withHeight (18).toFloat(),
                  12, Palette::muted, true, juce::Justification::centredLeft);
        };

        switch (panel)
        {
            case Panel::project:
                phoneMenu::card (g, body);
                break;
            case Panel::pattern:
            {
                const auto patternName = controller.source() < 0 ? juce::String ("Muted pattern") : "Pattern " + juce::String (controller.source() + 1);
                phoneMenu::card (g, body, patternName + " grid");
                labelAbove (gridLengthButton.getBounds(), "Grid length");
                labelAbove (rate.getBounds(), "Grid division");
                labelAbove (left.getBounds().getUnion (right.getBounds()), "Nudge pattern");
                break;
            }
            case Panel::feel:
                phoneMenu::card (g, leftCard, "Swing");
                phoneMenu::card (g, rightCard, "Humanize");
                break;
            case Panel::view:
                phoneMenu::card (g, leftCard, "Performance");
                phoneMenu::card (g, rightCard, "Interface");
                break;
            case Panel::midi:
                phoneMenu::card (g, body);
                break;
            case Panel::help:
            {
                const auto brand = menu.aboutBrandColumn();
                surface (g, body);
                text (g, "MIDI step sequencer",
                      brand.withY (brand.getCentreY() + 52).withHeight (26), 14, Palette::muted);

                const auto motif = body.withTrimmedLeft (brand.getWidth()).reduced (28, 42);
                const float width = motif.getWidth() / 16.0f;
                const float height = motif.getHeight() / 8.0f;
                for (int track = 0; track < 8; ++track)
                    for (int step = 0; step < 16; ++step)
                    {
                        const bool hit = (step + track * 3) % (track % 3 + 4) == 0;
                        g.setColour (hit ? Palette::channel (track).withAlpha (0.72f) : Palette::app.withAlpha (0.58f));
                        g.fillRoundedRectangle (motif.getX() + step * width + 2, motif.getY() + track * height + 2, width - 4, height - 4, 2);
                    }
                break;
            }
            case Panel::generate:
            case Panel::none:
            case Panel::channel: break;
        }
    }
}
