#include "KshNativeEditor.h"
#include "KshFooterMenu.h"
#include "KshUiScale.h"
#include "../engine/KshMath.h"
#include "../engine/KshMidiExport.h"
#include "../platform/KshScalePresetLibrary.h"
#include "../platform/KshMacProjectFiles.h"
#include "../platform/KshIOSProjectLibrary.h"
namespace ksh::ui
{
    namespace
    {
        constexpr auto backgroundBrightnessPreference = "backgroundBrightness";
        constexpr auto backgroundTintPreference = "backgroundTint";
        constexpr auto textBrightnessPreference = "textBrightness";
       #if JUCE_MAC
        constexpr auto wideModePreference = "wideMode";
       #endif
        constexpr int maxFeelPercent = 99;
        constexpr float gridHeaderValueFontSize = 22.0f;
        const juce::String padShortcutKeys { "ASDFGHJK" };
        constexpr std::array accentColourKeys { "orangeAccentColour", "blueAccentColour" };
        constexpr std::array legacyAccentModeKeys { "orangeAccentColourMode", "blueAccentColourMode" };
        constexpr std::array legacyAccentShadeKeys { "orangeAccentShade", "blueAccentShade" };

        juce::PopupMenu::Options editorPopupOptions (juce::Component& anchor)
        {
            anchor.getProperties().set ("mutedMenuHeader", true);
            return juce::PopupMenu::Options().withTargetComponent (anchor)
                .withParentComponent (anchor.getTopLevelComponent())
                .withMinimumWidth (juce::jmax (206, anchor.getWidth()))
                .withStandardItemHeight (44)
                .withMaximumNumColumns (1);
        }

        std::optional<juce::Colour> readColour (const juce::PropertiesFile& settings, const juce::String& key)
        {
            const auto saved = settings.getValue (key);
            if (saved.length() == 8 && saved.containsOnly ("0123456789abcdefABCDEF"))
                return juce::Colour::fromString (saved).withAlpha (1.0f);
            return std::nullopt;
        }

        std::optional<juce::Colour> readAccentColour (const juce::PropertiesFile& settings, size_t index)
        {
            if (const auto colour = readColour (settings, accentColourKeys[index]);
                colour && settings.getBoolValue (legacyAccentModeKeys[index], true))
                return colour;

            const int shade = juce::jlimit (-100, 100, settings.getIntValue (legacyAccentShadeKeys[index]));
            if (shade == 0)
                return std::nullopt;
            const auto base = index == 1 ? Palette::blueAccent : Palette::orangeAccent;
            const float lightness = base.getLightness();
            const float available = shade < 0 ? lightness : 1.0f - lightness;
            return base.withLightness (lightness + available * static_cast<float> (shade) / 200.0f);
        }


        std::shared_ptr<juce::PropertiesFile> sharedUiPreferences()
        {
            static std::weak_ptr<juce::PropertiesFile> shared;
            if (auto preferences = shared.lock())
                return preferences;

            juce::PropertiesFile::Options options;
            options.applicationName = "KSH";
            options.filenameSuffix = ".ui.settings";
            options.folderName = "ofsound";
            options.osxLibrarySubFolder = "Application Support";
            options.millisecondsBeforeSaving = -1;
            auto preferences = std::make_shared<juce::PropertiesFile> (options);
            shared = preferences;
            return preferences;
        }

        juce::String trackColourKey (int channel)
        {
            return "trackColour" + juce::String (channel + 1);
        }

        class TrackColourPicker final : public juce::Component, private juce::ChangeListener
        {
        public:
            TrackColourPicker (int track, std::shared_ptr<juce::PropertiesFile> settings)
                : channel (track), preferences (std::move (settings))
            {
                setWantsKeyboardFocus (true);
                setDescription ("Up and Down switch tracks.");
                heading.setFont (font (18, true));
                heading.setColour (juce::Label::textColourId, Palette::text);
                selector.setColour (juce::ColourSelector::backgroundColourId, Palette::shell);
                refreshTrack();
                selector.addChangeListener (this);
                for (auto* component : std::array<juce::Component*, 5> { &heading, &selector, &reset, &resetAll, &schemes })
                    addAndMakeVisible (*component);
                reset.onClick = [this]
                {
                    selector.setCurrentColour (Palette::defaultTrackColours()[static_cast<size_t> (channel)], juce::dontSendNotification);
                    changeListenerCallback (&selector);
                    save();
                };
                resetAll.onClick = [this]
                {
                    const auto& defaults = Palette::defaultTrackColours();
                    selector.setCurrentColour (defaults[static_cast<size_t> (channel)], juce::dontSendNotification);
                    for (int ch = 0; ch < Constants::maxChannels; ++ch)
                        preferences->removeValue (trackColourKey (ch));
                    Palette::setTrackColours (defaults);
                    save();
                };
                schemes.setTooltip ("Preview, open or save a color scheme");
            }

            ~TrackColourPicker() override
            {
                selector.removeChangeListener (this);
                changeListenerCallback (&selector);
                save();
            }

            juce::TextButton schemes { "Track colors" };
            std::function<void (int)> onNavigate;
            int getTrack() const { return channel; }
            void setTrack (int track)
            {
                changeListenerCallback (&selector);
                save();
                channel = track;
                refreshTrack();
            }

            bool keyPressed (const juce::KeyPress& key) override
            {
                if ((key != juce::KeyPress::upKey && key != juce::KeyPress::downKey) || !onNavigate)
                    return false;
                onNavigate (key == juce::KeyPress::upKey ? -1 : 1);
                return true;
            }

            void paint (juce::Graphics& g) override { g.fillAll (Palette::shell); }
            void resized() override
            {
                auto bounds = getLocalBounds().reduced (10);
                heading.setBounds (bounds.removeFromTop (28));
                const int buttonHeight = getHeight() < 330 ? 44 : 52;
                schemes.setBounds (bounds.removeFromBottom (buttonHeight));
                bounds.removeFromBottom (6);
                auto actions = bounds.removeFromBottom (buttonHeight);
                reset.setBounds (actions.removeFromLeft ((actions.getWidth() - 8) / 2));
                resetAll.setBounds (actions.withTrimmedLeft (8));
                selector.setBounds (bounds.withTrimmedBottom (6));
            }

        private:
            void refreshTrack()
            {
                const auto title = "Track " + juce::String (channel + 1) + " color";
                heading.setText (title, juce::dontSendNotification);
                setTitle (title);
                selector.setCurrentColour (Palette::channel (channel), juce::dontSendNotification);
            }

            void changeListenerCallback (juce::ChangeBroadcaster*) override
            {
                const auto colour = selector.getCurrentColour();
                auto colours = Palette::trackColours();
                auto& previous = colours[static_cast<size_t> (channel)];
                if (previous == colour)
                    return;
                previous = colour;
                if (colour == Palette::defaultTrackColours()[static_cast<size_t> (channel)])
                    preferences->removeValue (trackColourKey (channel));
                else
                    preferences->setValue (trackColourKey (channel), colour.toString());
                Palette::setTrackColours (colours);
                saveTimer.startTimer (180);
            }

            void save()
            {
                saveTimer.stopTimer();
                preferences->saveIfNeeded();
            }
            int channel;
            std::shared_ptr<juce::PropertiesFile> preferences;
            juce::Label heading;
            juce::ColourSelector selector { juce::ColourSelector::showColourAtTop | juce::ColourSelector::editableColour | juce::ColourSelector::showColourspace };
            juce::TextButton reset { "Reset" }, resetAll { "Reset All" };
            juce::TimedCallback saveTimer { [this] { save(); } };
        };

        class TrackColourCallout final : public juce::CallOutBox
        {
        public:
            using juce::CallOutBox::CallOutBox;

            bool canModalEventBeSentToComponent (const juce::Component* target) override
            {
                const auto* editor = getParentComponent();
                return target != nullptr && editor != nullptr && editor->isParentOf (target)
                    && dynamic_cast<const TrackTriggerButton*> (target) != nullptr
                    && static_cast<bool> (target->getProperties()["trackNumber"])
                    && juce::ModifierKeys::getCurrentModifiersRealtime().isPopupMenu();
            }
        };

        void paintControlGroup (juce::Graphics& g, juce::Rectangle<float> bounds, const juce::String& title, float horizontalPadding = 8.0f)
        {
            g.setColour (Palette::border.withAlpha (0.65f));
            g.drawRoundedRectangle (bounds, 5, 1);
            text (g, title, bounds.reduced (horizontalPadding, 3).withHeight (22), 16, Palette::muted, true, juce::Justification::centredLeft);
        }
    }
    const std::array<juce::String, 8> NativeEditor::rateNames { "Quarter", "Quarter triplet", "Eighth", "Eighth triplet", "16th", "16th triplet", "32nd", "32nd triplet" };

    int NativeEditor::rateControlWidth()
    {
        static const int width = []
        {
            int widest = 0;
            for (const auto& name : rateNames)
                widest = juce::jmax (widest, dropdownWidth (name, gridHeaderValueFontSize));
            return widest;
        }();
        return width;
    }

    void NativeEditor::dragPattern (int source)
    {
       #if !JUCE_IOS && !JUCE_ANDROID
        controller.commit();
        const auto name = projectTitle() + " - P" + juce::String (source + 1);
        // Keep the source after the drag ends: some hosts import asynchronously or retain its path.
        // The OS temporary directory owns cleanup; each drag gets an immutable, unique file.
        const auto directory = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                   .getChildFile ("ofsound-KSH-MIDI")
                                   .getChildFile (juce::Uuid().toString());
        const auto file = directory.getChildFile (juce::File::createLegalFileName (name).substring (0, 120) + ".mid");
        auto result = directory.createDirectory();
        if (result.wasOk())
            result = writePatternMidiFile (controller.processor.enginePlaybackSnapshot(), source, file, name);
        if (result.wasOk()
            && !juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false,
                                                                           &patterns[static_cast<size_t> (source)]))
            result = juce::Result::fail ("The MIDI file was created, but the system could not start the drag. Try dragging the pattern again.");
        if (result.failed())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "MIDI export", result.getErrorMessage());
       #else
        juce::ignoreUnused (source);
       #endif
    }

    NativeEditor::NativeEditor (PluginProcessor& processor, std::shared_ptr<juce::PropertiesFile> preferences, [[maybe_unused]] bool canGrowWindow)
        : controller (processor), uiPreferences (preferences ? std::move (preferences) : sharedUiPreferences()),
       #if JUCE_MAC
          windowCanGrow (canGrowWindow),
       #endif
          grid (controller), preview (controller), randomPanel (controller), projectBrowser (*uiPreferences, processor)
    {
       #if JUCE_IOS
        layout.touchTracks = true;
       #endif
        Palette::setBackgroundTone ({ uiPreferences->getIntValue (backgroundBrightnessPreference),
                                      uiPreferences->getIntValue (backgroundTintPreference) });
        Palette::setTextBrightness (uiPreferences->getIntValue (textBrightnessPreference));
        look.refreshPalette();
        footerHelp.refreshInk();
        Palette::setAccentPreferences (uiPreferences->getBoolValue ("blueAccent", true),
                                       { readAccentColour (*uiPreferences, 0), readAccentColour (*uiPreferences, 1) });
        auto trackColours = Palette::defaultTrackColours();
        for (int ch = 0; ch < Constants::maxChannels; ++ch)
            if (const auto saved = readColour (*uiPreferences, trackColourKey (ch)))
                trackColours[static_cast<size_t> (ch)] = *saved;
        Palette::setTrackColours (trackColours);
        // Carry forward display settings from projects opened before 0.3.0.
        for (const auto& [legacy, current] : { std::pair { "reverseRows", "reverseTracks" },
                                               std::pair { "iphoneVisibleRows", "iphoneVisibleTracks" } })
            if (!uiPreferences->containsKey (current) && uiPreferences->containsKey (legacy))
                uiPreferences->setValue (current, uiPreferences->getValue (legacy));
        layout.reverseTracks = uiPreferences->getBoolValue ("reverseTracks", processor.usesStarterKit());
        layout.firstTrack = layout.reverseTracks ? layout.maxFirstTrack() : 0;
        layout.showSwing = uiPreferences->getBoolValue ("showSwing", true);
        addChildComponent (midiOutput);
        midiOutput.setTitle ("MIDI settings");
        midiOutput.getProperties().set ("footerControl", true);
        lastMidiActivity = processor.getStandaloneMidiActivity();
        midiOutput.onClick = [this]
        {
            if (layout.compact && controller.processor.standaloneMidiMenuItems)
                showPanel (panel == Panel::midi ? Panel::none : Panel::midi);
            else if (controller.processor.showStandaloneMidiOutputMenu)
                controller.processor.showStandaloneMidiOutputMenu (midiOutput);
        };
        controller.graphicalCellValues = uiPreferences->getBoolValue ("graphicalCellValues", true);
        addChildComponent (cellDisplay);
        cellDisplay.setTitle ("Show values");
        cellDisplay.setTooltip ("Switch between numbers and graphs");
        cellDisplay.onClick = [this]
        {
            controller.graphicalCellValues = !controller.graphicalCellValues;
            uiPreferences->setValue ("graphicalCellValues", controller.graphicalCellValues);
            uiPreferences->saveIfNeeded();
            sync();
        };
        addChildComponent (trackOrder);
        addChildComponent (pinCompact);
        pinCompact.setTitle ("Always show plugin");
        pinCompact.setToggleable (true);
        pinCompact.onClick = [this]
        {
            const bool enabled = !uiPreferences->getBoolValue ("alwaysShowPlugin", false);
            uiPreferences->setValue ("alwaysShowPlugin", enabled);
            uiPreferences->saveIfNeeded();
            if (settingsView.isVisible()) showSettingsView (false);
            pinCompact.setToggleState (enabled, juce::dontSendNotification);
            settingsView.pinCompact.setToggleState (enabled, juce::dontSendNotification);
            if (compactPreferenceChanged) compactPreferenceChanged();
        };
        settingsView.pinCompact.onClick = pinCompact.onClick;
        addChildComponent (compactPads);
        compactPads.setTitle ("Show pads for visible tracks");
        compactPads.setToggleable (true);
        compactPads.getProperties().set ("gridToolbarAction", true);
        compactLink.getProperties().set ("gridToolbarAction", true);
        compactPads.onClick = [this]
        {
            uiPreferences->setValue ("visiblePadsOnly", !visiblePadsOnly);
            uiPreferences->saveIfNeeded();
            sync();
            layoutRecordingPads();
        };
        addChildComponent (compactLink);
        compactLink.setTitle ("Ableton Link");
        compactLink.onClick = [this]
        {
            if (auto& open = controller.processor.showLinkSettings) open (compactLink);
        };
        addChildComponent (songView);
        addChildComponent (grid.choicePanel);
        addChildComponent (songToggle);
        addChildComponent (songMenu);
        songMenu.setTitle ("Song");
        songToggle.setTitle ("Song");
        songToggle.getProperties().set ("icon", "song");
        songToggle.setToggleable (true);
        songView.onVisibility = [this] { syncViewButtons(); };
        songMenu.onClick = songToggle.onClick = [this]
        {
            showSettingsView (false);
            if (layout.compact) showPanel (Panel::none);
            grid.finishVelocityDrawing();
            noteChooser.dismiss();
            moduleView.setVisible (false);
            melodicView.setVisible (false);
            songView.setVisible (true);
            songView.toFront (true);
        };
        addChildComponent (gridToggle);
        gridToggle.setTitle ("Grid");
        gridToggle.getProperties().set ("icon", "mainGrid");
        gridToggle.setToggleable (true);
        gridToggle.onClick = [this]
        {
            showSettingsView (false);
            songView.setVisible (false);
            noteChooser.dismiss();
            melodicView.setVisible (false);
            moduleView.setVisible (false);
        };
        addChildComponent (melodicView);
        addChildComponent (melodicButton);
        melodicButton.setTitle ("Melodic");
        melodicButton.onClick = [this]
        {
            showSettingsView (false);
            if (!controller.processor.hasSoundOutput()) return;
            grid.finishVelocityDrawing();
            if (layout.compact) showPanel (Panel::none);
            noteChooser.dismiss();
            songView.setVisible (false);
            if (!layout.compact) moduleView.setVisible (false);
            melodicView.open();
        };
        addChildComponent (melodicToggle);
        melodicToggle.setTitle ("Melodic");
        melodicToggle.getProperties().set ("icon", "melodic");
        melodicToggle.setToggleable (true);
        melodicToggle.onClick = [this]
        {
            showSettingsView (false);
            if (!melodicView.isVisible())
                melodicButton.onClick();
        };
        melodicView.onVisibility = [this] (bool)
        {
            syncViewButtons();
            if (layout.hasFooter() && !syncing) sync();
        };
        addChildComponent (moduleView);
        if (controller.processor.wrapperType == juce::AudioProcessor::wrapperType_AudioUnitv3 && controller.processor.hasSoundOutput())
            headerMaster = &moduleView.attachHeaderMaster (*this);
        addChildComponent (controlPreview);
        controlPreview.spectrumArea = [this]
        {
            if (layout.compact || !melodicView.isVisible()) return juce::Rectangle<int>();
            return getLocalArea (&melodicView, melodicView.spectrumBounds().toNearestInt());
        };
        melodicView.bindDials ([this] (SoundDial& dial, int control)
        {
            moduleView.bindPreview (dial, Constants::maxChannels, control);
        });
        melodicView.showModMenu = [this] (bool spectrum)
        {
            using P = MelodicPatch;
            juce::PopupMenu menu;
            for (size_t i = 0; i < MelodicRack::controls.size(); ++i)
            {
                const auto key = MelodicRack::controls[i];
                if (!(spectrum ? key == P::tilt || key == P::focus : key >= P::attack && key <= P::release)) continue;
                if (moduleView.modTrack (Constants::maxChannels, i) >= 0)
                    menu.addItem (static_cast<int> (i + 1), "Go to " + juce::String (MelodicRack::lanes[i].label) + " Mod lane");
            }
            if (menu.getNumItems() == 0) return;
            menu.setLookAndFeel (&getLookAndFeel());
            menu.showMenuAsync (juce::PopupMenu::Options().withParentComponent (this).withMousePosition()
                                    .withDeletionCheck (melodicView).withStandardItemHeight (42),
                [safe = juce::Component::SafePointer<NativeEditor> (this)] (int id)
                {
                    if (!safe || !safe->melodicView.isVisible() || id <= 0) return;
                    const int ch = safe->moduleView.modTrack (Constants::maxChannels, static_cast<size_t> (id - 1));
                    if (ch >= 0) safe->moduleView.jumpToLane (ch, id);
                });
        };
        moduleView.jumpToLane = [this] (int channel, int lane)
        {
            controller.finishWheelEdit();
            if (controller.editing()) return;
            controller.cancelSelect();
            controller.selected.reset();
            grid.copySelection = false;
            gridToggle.onClick();
            if (layout.compact) showPanel (Panel::none);
            if (gridViewport.hasZoomCanvas()) gridViewport.resetZoom();
            layout.firstTrack = layout.firstTrackToReveal (channel);
            sync();
            grid.openSoundDrawing (channel, lane);
        };
        melodicView.playbackPatch = [this] { return moduleView.displayedMelodicPatch(); };
        melodicView.captureControls = [this] (const MelodicPatch& patch, std::initializer_list<MelodicPatch::Control> keys)
        {
            return moduleView.captureMelodic (melodicView.recordMod, patch, keys);
        };
        melodicView.endControlGesture = [this] { moduleView.endControlGesture(); };
        moduleView.openMelodic = [this] { melodicButton.onClick(); };
        addChildComponent (moduleToggle);
        moduleToggle.setTitle ("Sound modules");
        moduleToggle.setTooltip ("Sound modules");
        moduleToggle.getProperties().set ("icon", "modules");
        moduleToggle.setToggleable (true);
        moduleToggle.onClick = [this]
        {
            showSettingsView (false);
            melodicView.setVisible (false);
            if (moduleView.isVisible())
            {
                if (layout.compact)
                    moduleView.setVisible (false);
                return;
            }
            noteChooser.dismiss();
            moduleButton.onClick();
        };
        moduleView.onVisibility = [this] (bool)
        {
            syncViewButtons();
            if (layout.compact)
                resizedCompact();
        };
        addChildComponent (moduleButton);
        moduleButton.setTitle ("Sound modules");
        moduleButton.onClick = [this]
        {
            if (layout.compact)
                showPanel (Panel::none);
            grid.finishVelocityDrawing();
            if (gridViewport.hasZoomCanvas())
                gridViewport.resetZoom();
            songView.setVisible (false);
            moduleView.open();
        };
        trackOrder.setTitle ("Reverse track order");
        trackOrder.onClick = [this]
        {
            cancelCompactGestures();
            layout.reverseTracks = !layout.reverseTracks;
            layout.firstTrack = layout.maxFirstTrack() - layout.firstTrack;
            if (layout.tallMode)
                firstTrackBeforeTallMode = juce::jmax (0, layout.channels - Layout::defaultVisibleTracks - firstTrackBeforeTallMode);
            uiPreferences->setValue ("reverseTracks", layout.reverseTracks);
            layoutRecordingPads();
            uiPreferences->saveIfNeeded();
            sync();
            repaint();
        };
        addAndMakeVisible (footerHelp);
        addChildComponent (stepPager);
        followStepPages = uiPreferences->getBoolValue ("followStepPages", false);
        stepPager.onRangeChanged = [this] (int first, int span)
        {
            setStepPagerOpen (false);
            setStepPageRange (first, span);
        };
        stepPager.onFollowToggled = [this] { toggleStepFollow(); };
        stepPager.onLoopToggled = [this] { toggleStepPageLoop(); };
        setLookAndFeel (&look);
        setOpaque (true);
        setWantsKeyboardFocus (true);
        addMouseListener (this, true);
        fineTouch.setAlwaysOnTop (true);
        fineTouch.setMouseClickGrabsKeyboardFocus (false);
        addChildComponent (fineTouch);
        addAndMakeVisible (gridViewport);
        grid.trackTriggered = [this] (int channel) { triggerPad (channel); };
        grid.trackColourRequested = [this] (int channel, juce::Component& track)
        {
            const auto anchor = getLocalArea (&track, track.getLocalBounds());
            if (trackColourPopup != nullptr && trackColourPopup->isVisible())
            {
                auto& picker = static_cast<TrackColourPicker&> (*trackColourContent);
                picker.setTrack (channel);
                trackColourPopup->updatePosition (anchor, getLocalBounds());
                if (picker.isShowing())
                    picker.grabKeyboardFocus();
                return;
            }

            trackColourPopup.reset();
            auto picker = std::make_unique<TrackColourPicker> (channel, uiPreferences);
            auto* content = picker.get();
            content->setSize (310, std::min (354, getHeight() - 52));
            content->schemes.setTitle ("Track colors");
            content->schemes.onClick = [this]
            {
                trackColourPopup->exitModalState (0);
                trackColourPopup->setVisible (false);
                if (!colorSchemes.saving) colorSchemes.update ({});
                colorSchemes.prepare (cloudColorsAvailable());
                colorSchemes.setVisible (true);
                colorSchemes.toFront (true);
            };
            content->onNavigate = [this, content] (int delta)
            {
                const int position = layout.displayTrack (content->getTrack()) + delta;
                if (!juce::isPositiveAndBelow (position, layout.channels))
                    return;
                const int next = layout.channelForTrack (position);
                if (!layout.channelVisible (next))
                {
                    layout.firstTrack = layout.firstTrackToReveal (next);
                    sync();
                }
                if (auto* nextTrack = grid.trackTitle (next))
                {
                    content->setTrack (next);
                    if (auto* callout = dynamic_cast<juce::CallOutBox*> (content->getParentComponent()))
                        callout->updatePosition (getLocalArea (nextTrack, nextTrack->getLocalBounds()), getLocalBounds());
                }
            };
            trackColourContent = std::move (picker);
            trackColourPopup = std::make_unique<TrackColourCallout> (*content, anchor, this);
            trackColourPopup->setAlwaysOnTop (true);
            trackColourPopup->setDismissalMouseClicksAreAlwaysConsumed (true);
            trackColourPopup->enterModalState (false);
            if (content->isShowing())
                content->grabKeyboardFocus();
        };
        addChildComponent (noteChooser);
        noteChooser.songToggle = &songToggle;
        noteChooser.gridToggle = &gridToggle;
        noteChooser.mixerToggle = &moduleToggle;
        noteChooser.melodicToggle = &melodicToggle;
        noteChooser.undoButton = &undoButton;
        noteChooser.redoButton = &redoButton;
        noteChooser.audioAvailable = controller.processor.hasSoundOutput();
        noteChooser.soundPanel.filterRes.wheelController = noteChooser.soundPanel.filterEG.wheelController = noteChooser.soundPanel.delaySync.wheelController = &controller;
        for (auto& dial : noteChooser.soundPanel.dials)
            dial.wheelController = &controller;
        noteChooser.soundSolo.onClick = [this]
        {
            if (!noteChooserMatches() || controller.source() < 0) return;
            const bool extend = controller.useHeldSelect() || controller.shiftDown (juce::ModifierKeys::getCurrentModifiers());
            if (grid.isMuteMode())
            {
                PerformanceTrackMix::Mask track;
                track.set (static_cast<size_t> (noteChooserChannel));
                grid.setModuleMix (PatternGrid::sweptMix (grid.moduleMix(), track, noteChooserChannel, true, extend));
            }
            else
                controller.toggleSolo (noteChooserChannel, extend);
        };
        noteChooser.soundPanel.gesture = [this] (bool start)
        {
            if (start)
                controller.begin ("Adjust sound");
            else
                moduleView.endControlGesture();
        };
        noteChooser.soundPanel.change = [this] (int control, double value)
        {
            controller.refresh();
            if (!noteChooserMatches())
                return;
            const juce::ScopedValueSetter<bool> editing (noteChooserEditing, true);
            if (moduleView.captureControl (noteChooser.recordMod, static_cast<size_t> (noteChooserChannel), control, value))
                return;
            controller.command ("channel_sound", { noteChooserChannel + 1, control, value }, "Change sound");
            noteChooserOriginal = controller.state.playback.channels[static_cast<size_t> (noteChooserChannel)];
            noteChooser.setTrackOutput (noteChooserOriginal);
        };
        grid.noteChooserRequested = [this] (int ch, juce::Component& input) { showNoteChooser (ch, input); };
        noteChooser.onDismiss = [this]
        {
            noteChooser.recordMod.setToggleState (false, juce::dontSendNotification);
            grid.setTrackOutlinesVisible (true);
            if (layout.phoneTrackControls)
            {
                if (panel == Panel::channel)
                    panel = Panel::none;
            }
            sync();
            repaint();
        };
        noteChooser.onChoose = [this] (int note)
        {
            controller.refresh();
            if (noteChooserMatches() && !noteChooserOriginal.controller && !noteChooserOriginal.sound.enabled)
            {
                // Accept subsequent scrub notes, while still rejecting external edits.
                const juce::ScopedValueSetter<bool> editing (noteChooserEditing, true);
                controller.command ("channel_note", { noteChooserChannel + 1, note }, "Change channel note");
                noteChooserOriginal.note = note;
                (void) controller.processor.auditionTrackFromUi (noteChooserChannel);
            }
        };
        noteChooser.onControllerChange = [this] (bool enabled, int number, int midiChannel)
        {
            controller.refresh();
            if (!noteChooserMatches())
                return;
            const auto& original = noteChooserOriginal;
            if (!original.sound.enabled && enabled == original.controller && number == original.ccNumber
                && midiChannel == original.ccChannel)
                return;
            const juce::ScopedValueSetter<bool> editing (noteChooserEditing, true);
            controller.command ("channel_cc", { noteChooserChannel + 1, enabled ? 1 : 0, number, midiChannel },
                                enabled == original.controller ? "Change CC settings" : "Change track MIDI mode");
            noteChooserOriginal = controller.state.playback.channels[static_cast<size_t> (noteChooserChannel)];
            noteChooser.setTrackOutput (noteChooserOriginal);
        };
        noteChooser.onNavigate = [this] (int delta)
        {
            const int track = layout.displayTrack (noteChooserChannel) + delta;
            if (!juce::isPositiveAndBelow (track, layout.channels))
                return;
            const int channel = layout.channelForTrack (track);
            if (!layout.channelVisible (channel))
            {
                layout.firstTrack = layout.firstTrackToReveal (channel);
                sync();
            }
            if (layout.compact)
            {
                selectedChannel = channel;
                syncChannel();
                showNoteChooser (channel, channelNote);
            }
            else
                showNoteChooser (channel, grid.trackNoteInput (channel));
        };
        addAndMakeVisible (preview);
        preview.setCycleInteractionCallback ([this] (bool pressed) { grid.setCyclePreviewPressed (pressed); });
        grid.revealGridHeader = [this]
        {
            setCompactGridZen (false);
            sync();
        };
        grid.openStepInspector = [this] (bool fillEmptySelection)
        {
            if (layout.compactGridZen)
                setCompactGridZen (false);
            if (layout.compact && panel != Panel::none)
                showPanel (Panel::none);
            else if (!layout.compact && layout.randomVisible)
                showDesktopRandomizer (false);
            else
                sync();
            preview.showStepPopup (fillEmptySelection);
        };
        addChildComponent (scaleInspector);
        for (int ch = 0; ch < Constants::maxChannels; ++ch)
        {
            auto& input = grid.trackNoteInput (ch);
            input.setViewportIgnoreDragFlag (true);
            input.setTooltip ("Choose a note or module. Hold Select or Shift and drag across tracks to copy them or assign a scale.");
            input.beginRange = [this, ch] (const juce::MouseEvent& e)
            {
                if (layout.compact || e.mods.isPopupMenu() || !controller.useSelectionModifier (e.mods))
                    return false;
                scaleRangeEpoch = controller.state.documentEpoch;
                setScaleRange ({ ch, ch + 1 });
                return true;
            };
            input.extendRange = [this, ch] (const juce::MouseEvent& e)
            {
                if (scaleInspector.trackRange.isEmpty()) return;
                const auto y = e.getEventRelativeTo (&grid).position.y;
                const int hit = grid.layout.channelAtY (y);
                const int last = hit >= 0 ? hit : grid.layout.channelForTrack (y < grid.layout.cellsY() ? grid.layout.firstTrack : grid.layout.lastVisibleTrack());
                setScaleRange ({ std::min (ch, last), std::max (ch, last) + 1 });
            };
        }
        scaleInspector.onDismiss = [this]
        {
            setScaleRange ({});
            noteChooser.dismiss();
        };
        scaleInspector.onApply = [this] (const ScaleMapping& mapping, const juce::String& action, bool preset)
        {
            const auto range = scaleInspector.trackRange;
            if (!range.isEmpty())
            {
                if (scaleRangeEpoch != controller.processor.getUiBridge().getDocumentEpoch()
                    || range.getEnd() > controller.state.playback.channelCount) return;
                controller.begin (action);
                for (int ch = range.getStart(); ch < range.getEnd(); ++ch)
                {
                    const auto& output = mapping[static_cast<size_t> (ch)];
                    const auto& previous = controller.state.playback.channels[static_cast<size_t> (ch)];
                    if (preset && (previous.sound.enabled || previous.controller != output.controller
                        || previous.ccNumber != output.ccNumber || previous.ccChannel != output.ccChannel))
                        controller.command ("channel_cc", { ch + 1, int (output.controller), output.ccNumber, output.ccChannel });
                    if (previous.note != output.note)
                        controller.command ("channel_note", { ch + 1, output.note });
                }
                controller.commit();
                return;
            }
            if (!noteChooserMatches())
                return;
            const juce::ScopedValueSetter<bool> editing (noteChooserEditing, true);
            controller.commit();
            controller.command (preset ? "scale_preset" : "scale_mapping", scaleTracksToJson (mapping), action);
            const auto& track = controller.state.playback.channels[static_cast<size_t> (noteChooserChannel)];
            if (track.note != noteChooserOriginal.note)
                noteChooser.setAssignedNote (track.note);
            noteChooserOriginal = track;
            noteChooser.setTrackOutput (track);
        };
        addChildComponent (randomPanel);
        preview.onTextBrightnessEdited = [this] (int value)
        {
            auto theme = currentTheme();
            theme.textBrightness = value;
            editTheme (theme);
        };
        preview.onThemeGesture = [this] (bool started)
        {
            if (started)
                themeBeforeGesture = currentTheme();
            else
                finishThemeGesture();
        };
        preview.onAccentSelected = [this] (bool blue)
        {
            auto theme = currentTheme();
            theme.blue = blue;
            editTheme (theme);
        };
        preview.onAccentColourEdited = [this] (bool blue, std::optional<juce::Colour> colour)
        {
            auto theme = currentTheme();
            theme.colours[blue ? 1 : 0] = colour;
            editTheme (theme);
        };
        preview.onBackgroundToneEdited = [this] (Palette::BackgroundTone tone)
        {
            auto theme = currentTheme();
            theme.backdrop = tone;
            editTheme (theme);
        };
        for (auto* logo : { &settingsView.wordmark, &phoneAboutWordmark })
        {
            logo->onAccentSelected = preview.onAccentSelected;
            logo->onThemeGesture = preview.onThemeGesture;
            logo->onAccentColourEdited = preview.onAccentColourEdited;
            logo->onBackgroundToneEdited = preview.onBackgroundToneEdited;
            logo->onTextBrightnessEdited = preview.onTextBrightnessEdited;
        }
        const std::array<juce::String, 6> projectLabels { "NEW", "LOAD", "SAVE", juce::String::fromUTF8 ("◀"), juce::String::fromUTF8 ("▶"), "SAVE AS" };
        const std::array<juce::String, 6> projectTips { "", "", "", "Previous project in this folder", "Next project in this folder", "" };
        for (int i = 0; i < static_cast<int> (projectButtons.size()); ++i)
        {
            auto& button = projectButtons[static_cast<size_t> (i)];
            if (i != 3 && i != 4)
                button.getProperties().set ("insetProjectArtwork", true);
            addAndMakeVisible (button);
            button.setMouseClickGrabsKeyboardFocus (false);
            button.setButtonText (projectLabels[static_cast<size_t> (i)]);
            button.setTooltip (projectTips[static_cast<size_t> (i)]);
            button.onClick = [this, i] { controller.commit(); if (projectAction) projectAction (i); };
        }
        projectHeader.setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (projectHeader);
        projectHeader.onClick = [this]
        {
            projectButtons[5].onClick();
            if (projectBrowser.isVisible())
                projectBrowser.editCurrentProject();
        };
        addChildComponent (projectBrowser);
        projectBrowser.onDismiss = [this] (const juce::File& folder)
        {
            if (projectBrowserDismissed) projectBrowserDismissed (folder);
            sync();
            repaint();
            if (isShowing()) grabKeyboardFocus();
        };
        addChildComponent (discardChanges);
        discardChanges.onClose = [this]
        {
            if (layout.compact)
                resized();
            repaint();
        };
       #if JUCE_IOS
        projectBrowser.onShare = [this] { if (projectAction) projectAction (6); };
       #endif
        addChildComponent (recordingStrip);
        recordingStrip.setTitle ("Performance pads");
        controller.onPlaybackHit = [this] (int channel, int velocity)
        {
            flashUntilMs = juce::Time::getMillisecondCounterHiRes() + EditorController::sourceFlashDurationMs;
            if (recordingStrip.isVisible() && juce::isPositiveAndBelow (channel, layout.channels))
                recordingPads[static_cast<size_t> (channel)].flash (velocity);
        };
        controller.processor.getUiBridge().onMidiInputNote = [this] (int note, int velocity, double timestampMs)
        {
            if (!recordingStrip.isVisible())
                return;
            const auto& playback = controller.state.playback;
            const int drum = controller.processor.liveDrums (playback).trackFor (note);
            for (size_t index = 0; index < static_cast<size_t> (layout.channels); ++index)
            {
                if ((drum >= 0 ? static_cast<int> (index) == drum : playback.channels[index].note == note) && recordingPads[index].isEnabled())
                    recordingPads[index].flash (velocity, timestampMs);
            }
        };
        for (int channel = 0; channel < static_cast<int> (recordingPads.size()); ++channel)
        {
            auto& pad = recordingPads[static_cast<size_t> (channel)];
            recordingStrip.addAndMakeVisible (pad);
            pad.onClick = [this, channel]
            {
                const auto& pressedPad = recordingPads[static_cast<size_t> (channel)];
                triggerPad (channel, pressedPad.pressedVelocity(), pressedPad.pressedTouchTime());
            };
        }
        padKit.addChildComponent (kits);
        const auto showKits = [this] (juce::TextButton& opener)
        {
            controller.finishWheelEdit();
            auto& picker = grid.choicePanel;
            picker.reset ("Kits", Palette::accent);
            for (int i = 1; i <= TrackSound::kitCount; ++i)
                picker.add (i, "Kit " + juce::String (i));
            if (controller.kitCount() > TrackSound::kitCount)
                picker.add (TrackSound::kitCount + 1, "Kit U");
            picker.open (opener, opener.getLocalBounds(), 2, 1,
                [this, epoch = controller.state.documentEpoch] (int id)
                {
                    if (id < 1 || id > controller.kitCount() || controller.editing() || epoch != controller.processor.getUiBridge().getDocumentEpoch()) return;
                    chooseKit (id - 1);
                });
        };
        for (auto* button : { &kits, &moduleView.rackKits })
        {
            button->setTitle ("Factory kits");
            button->setTooltip ("Set the first eight Sound tracks to Kick, Snare, Hat and five FX samples");
            button->getProperties().set ("dropdown", true);
            button->onClick = [showKits, button] { showKits (*button); };
        }
        moduleView.kitDown.setTitle ("Previous kit");
        moduleView.kitUp.setTitle ("Next kit");
        moduleView.kitDown.onClick = [this] { padKit.stepSample (-1); };
        moduleView.kitUp.onClick = [this] { padKit.stepSample (1); };
        recordingStrip.addChildComponent (padKit);
        padKit.configure (TrackSound::sample, "Kit");
        padKit.setTooltip ("Drag vertically or use minus and plus to choose a factory kit");
        padKit.setChangeNotificationOnlyOnRelease (true);
        padKit.formatValue = [] (double v) { return juce::roundToInt (v) == TrackSound::kitCount ? juce::String ("U") : juce::String (juce::roundToInt (v) + 1); };
        padKit.selectKit = [this] (int index) { chooseKit (index); };
        for (auto* button : { &previousKit, &nextKit })
        {
            const int delta = button == &previousKit ? -1 : 1;
            button->setTitle (delta < 0 ? "Previous kit" : "Next kit");
            button->onClick = [this, delta] { padKit.stepSample (delta); };
            padKit.addAndMakeVisible (*button);
        }
        for (auto* button : { &padsUp, &padsDown })
        {
            const bool up = button == &padsUp;
            button->setTitle (up ? "Scroll pads up" : "Scroll pads down");
            button->getProperties().set ("icon", up ? "padsUp" : "padsDown");
            button->getProperties().set ("gridToolbarAction", true);
            button->setRepeatSpeed (400, 125);
            button->onClick = [this, up] { scrollGridTracks (up ? -1 : 1); };
            recordingStrip.addChildComponent (*button);
        }
        recordingStrip.addAndMakeVisible (padVelocityMode);
        padVelocityMode.setTitle ("Pad velocity mode");
        padVelocityMode.setTooltip ("Hit higher on a pad for more velocity");
        padVelocityMode.setToggleState (uiPreferences->getBoolValue ("padVelocityMode", false), juce::dontSendNotification);
        padVelocityMode.onClick = [this]
        {
            uiPreferences->setValue ("padVelocityMode", padVelocityMode.getToggleState());
            uiPreferences->saveIfNeeded();
            syncRecordingPads();
        };
        for (auto* b : { &mutePattern, &velocityLayer, &clear, &record, &left, &right, &undoButton, &redoButton, &rate, &play })
            addAndMakeVisible (*b);
        addChildComponent (dc);
        addAndMakeVisible (chanceLayer);
        for (juce::TextButton* button : std::array<juce::TextButton*, 4> { &generate, &jamButton, &showPads, &metronome })
        {
            addAndMakeVisible (*button);
            button->setClickingTogglesState (true);
            button->getProperties().set ("outlinedIcon", true);
        }
        generate.setButtonText ("Generate");
        generate.setTitle ("Generate");
        generate.getProperties().set ("icon", "computer");
        generate.setTooltip ("Show or hide the pattern generator");
        generate.setClickingTogglesState (false);
        generate.onClick = [this]
        {
            if (jamTarget)
                return;
            if (layout.compact)
                showPanel (panel == Panel::generate ? Panel::none : Panel::generate);
            else
                showDesktopRandomizer (!layout.randomVisible);
        };
        jamButton.setButtonText ("Capture");
        jamButton.setTitle ("Capture");
        jamButton.getProperties().set ("icon", "jam");
        jamButton.setClickingTogglesState (false);
        jamButton.setTriggeredOnMouseDown (true);
        jamButton.onClick = [this] { toggleJam(); };
        addChildComponent (jamInputRoll);
        recordingStrip.addChildComponent (finishJamButton);
        finishJamButton.setTitle ("Finish Capture");
        finishJamButton.setTooltip ("Tap on the next downbeat to close the loop");
        finishJamButton.getProperties().set ("jamStopPad", true);
        finishJamButton.setAppearance (Palette::recording, {}, {});
        finishJamButton.onClick = [this] { if (jamTarget) toggleJam(); };
        addChildComponent (footerJamPad);
        footerJamPad.setButtonText ("STOP");
        footerJamPad.setTitle (finishJamButton.getTitle());
        footerJamPad.setTooltip (finishJamButton.getTooltip());
        footerJamPad.setAppearance (Palette::recording, {}, {});
        footerJamPad.onClick = finishJamButton.onClick;
        showPads.getProperties().set ("icon", "pads");
        showPads.setTitle ("Show pads");
        showPads.onClick = [this]
        {
            if (jamTarget && !showPads.getToggleState() && !controller.processor.pollJamCapture())
            {
                cancelJam();
                showPads.setToggleState (false, juce::dontSendNotification);
            }
            noteChooser.dismiss();
            preview.cancelGesture();
            if (showPads.getToggleState() && generate.getToggleState())
            {
                controller.selected.reset();
                if (layout.compact)
                    showPanel (Panel::none);
                else
                    showDesktopRandomizer (false);
                return;
            }
            if (layout.phoneTrackControls)
                grid.cancelGesture();
            sync();
        };
        metronome.getProperties().set ("icon", "metronome");
        metronome.getProperties().set ("transport", true);
        metronome.setTitle ("Metronome");
        metronome.setTooltip ("Right-click or hold for metronome settings");
        metronome.openSettingsOnHold = true;
        metronome.showSettings = [this] { metronomeMenu (metronome); };
        metronome.onClick = [this] { controller.processor.setStandaloneMetronomeEnabled (metronome.getToggleState()); };
        if (processor.hasStandaloneTransport())
        {
            processor.setMetronomeSound (static_cast<PluginProcessor::MetronomeSound> (juce::jlimit (0, 2, uiPreferences->getIntValue ("metronomeSound", 0))));
            processor.setMetronomePitch (uiPreferences->getIntValue ("metronomePitch", 0));
            processor.setMetronomeVolume (uiPreferences->getIntValue ("metronomeVolume", 100));
        }
        addAndMakeVisible (selectMode);
        addAndMakeVisible (stop);
        for (auto* button : { &play, &stop })
        {
            button->getProperties().set ("transport", true);
            button->getProperties().set ("icon", button == &play ? "play" : "stop");
            button->setTitle (button == &play ? "Play" : "Stop");
            button->setTooltip ("Space to play or stop");
        }
        selectMode.getProperties().set ("selectMode", true);
        selectMode.setTitle ("Select modifier");
        selectMode.onClick = [this] { controller.selectLatched = !controller.selectLatched; controller.notify(); };
        selectMode.pressed = [this] (const juce::MouseEvent& event)
        {
            if (event.mods.isLeftButtonDown() && !event.mods.isPopupMenu() && !controller.selectHeld)
                controller.beginSelect();
        };
        selectMode.dragged = [this, start = -1] (const juce::MouseEvent& event) mutable
        {
            if (!controller.selectHeld || layout.compact) return;
            if (scaleInspector.trackRange.isEmpty()) start = -1;
            for (int ch = 0; ch < layout.channels; ++ch)
            {
                auto& input = grid.trackNoteInput (ch);
                if (!input.isVisible() || !input.getLocalBounds().contains (event.getEventRelativeTo (&input).getPosition())) continue;
                if (start < 0 && input.beginRange (event)) start = ch;
                if (start >= 0) grid.trackNoteInput (start).extendRange (event);
                break;
            }
        };
        selectMode.released = [this] (const juce::MouseEvent& event)
        {
            controller.endSelect (event.getLengthOfMousePress() >= 300, selectMode.getLocalBounds().contains (event.getPosition()));
        };
        for (int i = 0; i < 16; ++i)
        {
            auto& b = patterns[static_cast<size_t> (i)];
            addAndMakeVisible (b);
            b.setButtonText (juce::String (i + 1));
            b.setTitle ("Select pattern " + b.getButtonText());
            b.getProperties().set ("patternNumber", true);
            b.onStateChange = [this, &b]
            {
                if (b.copyDestination)
                    repaint (b.getBounds().expanded (patternGlowExtent));
            };
            b.onHold = [this, i]
            {
                if (isProjectDialogOpen() || jamTarget)
                    return;
                controller.selectSource (i, true, scaleInspector.trackRange);
                touchCopyDestination = -1;
                showFooterNotice (controller.copyTrackMask ? "Tap a destination for selected tracks" : "Tap a destination for P" + juce::String (i + 1));
                updatePatternButtons();
            };
            b.onClick = [this, i]
            {
                if (controller.selectHeld)
                    controller.selectUsed = true;
                const bool shiftCopy = controller.keyboardModifiersEnabled && juce::ModifierKeys::getCurrentModifiersRealtime().isShiftDown();
                if (!shiftCopy && touchCopyDestination && controller.copySource >= 0)
                {
                    if (i == controller.copySource)
                    {
                        controller.copySource = -1;
                        showFooterNotice ("Copy cancelled");
                        controller.notify();
                        return;
                    }
                    if (i != *touchCopyDestination)
                    {
                        touchCopyDestination = i;
                        showFooterNotice ("Tap P" + juce::String (i + 1) + (controller.copyTrackMask ? " again to replace selected tracks" : " again to replace it"));
                        updatePatternButtons();
                        return;
                    }
                }
                if (touchCopyDestination && !shiftCopy)
                    showFooterNotice ("Copied to P" + juce::String (i + 1));
                touchCopyDestination.reset();
                controller.selectSource (i, shiftCopy, scaleInspector.trackRange);
                if (!shiftCopy)
                    setScaleRange ({});
            };
           #if !JUCE_IOS && !JUCE_ANDROID
            b.onDrag = [this, i] { dragPattern (i); };
           #endif
        }
        velocityLayer.getProperties().set ("layerSegment", 0);
        chanceLayer.getProperties().set ("layerSegment", 1);
        undoButton.getProperties().set ("historySegment", 0);
        redoButton.getProperties().set ("historySegment", 1);
        const std::array<std::pair<juce::TextButton*, const char*>, 8> icons { { { &clear, "clear" }, { &record, "record" }, { &left, "previous" }, { &right, "next" }, { &undoButton, "undo" }, { &redoButton, "redo" }, { &projectButtons[3], "projectPrevious" }, { &projectButtons[4], "projectNext" } } };
        for (auto [button, icon] : icons)
        {
            button->getProperties().set ("icon", icon);
            button->setTitle (icon);
        }
        for (auto* button : { &record, &left, &right, &clear })
            button->getProperties().set ("outlinedIcon", true);
        mutePattern.onClick = [this]
        {
            if (touchCopyDestination)
                controller.copySource = -1;
            controller.selectSource (-1);
        };
        mutePattern.getProperties().set ("patternNumberFont", true);
        mutePattern.setTooltip ("Mute pattern playback");
        for (juce::TextButton* button : { &velocityLayer, static_cast<juce::TextButton*> (&chanceLayer) })
            button->onClick = [this, button]
            {
                controller.commit();
                controller.layer = button == &velocityLayer ? Layer::velocity : Layer::chance;
                controller.selectLatched = false;
                if (!gridViewport.isZoomed())
                    controller.selected.reset();
                else
                    grid.copySelection = false;
                sync();
            };
        chanceLayer.pressed = [this] (const juce::MouseEvent& e)
        {
            if (!e.mods.isLeftButtonDown() || e.mods.isPopupMenu())
                return;
            controller.chanceHeld = true;
            controller.chanceUsed = false;
            controller.notify();
        };
        chanceLayer.released = [this] (const juce::MouseEvent& e)
        {
            if (!std::exchange (controller.chanceHeld, false))
                return;
            if (!controller.chanceUsed && e.getLengthOfMousePress() < 300
                && chanceLayer.getLocalBounds().contains (e.getPosition()))
                chanceLayer.onClick();
            else
                controller.notify();
        };
        grid.onGridPress = [this] { optionTapStarted.reset(); shiftTapStarted.reset(); };
        grid.layerChanged = [this] { updateLayerHeading(); };
        addAndMakeVisible (layerHint);
        layerHint.setFont (font (12, true));
        layerHint.setColour (juce::Label::textColourId, Palette::accent);
        layerHint.setBorderSize ({});
        layerHint.setJustificationType (juce::Justification::centredLeft);
        layerHint.setInterceptsMouseClicks (false, false);
        clear.setTooltip ("Double-click to clear pattern");
        clear.onClick = [this]
        {
            const int source = controller.source();
            if (source < 0)
                return;
            const auto epoch = controller.processor.getUiBridge().getDocumentEpoch();
            if (source != clearSource || epoch != clearEpoch)
                patternClearFlash.cancel();
            clearSource = source;
            clearEpoch = epoch;
            if (patternClearFlash.confirm())
                controller.clearPattern();
        };
        record.setTitle ("Arm Record");
        record.onClick = [this] { controller.command ("pattern_record_enabled", { !controller.processor.isPatternRecordingEnabled(), controller.source() + 1 }); };
        for (auto* button : { &muteLasso, &mutePaint })
        {
            addChildComponent (*button);
            button->getProperties().set ("gridToolbarAction", true);
            button->setToggleable (true);
            button->onClick = [this, button] { grid.setMutePaint (button == &mutePaint); };
        }
        addChildComponent (muteLabel);
        muteLabel.setText ("Mute steps with", juce::dontSendNotification);
        muteLabel.setFont (font (18, true));
        muteLabel.setJustificationType (juce::Justification::centredRight);
        muteLasso.setTooltip ("Drag a rectangle to mute or unmute steps on release.");
        mutePaint.setTooltip ("Drag to mute or unmute each active step you cross.");
        addAndMakeVisible (muteModeButton);
        muteModeButton.setTitle ("Mute Mode");
        muteModeButton.setTooltip ("Tap or drag across steps to mute them temporarily. Exit to restore playback.");
        muteModeButton.getProperties().set ("icon", "mutes");
        muteModeButton.setToggleable (true);
        muteModeButton.onClick = [this]
        {
            preview.cancelGesture();
            preview.closeStepPopup();
            if (!grid.isMuteMode() && !jamTarget)
            {
                showPads.setToggleState (false, juce::dontSendNotification);
                if (panel == Panel::generate) showPanel (Panel::none);
                if (layout.randomVisible) showDesktopRandomizer (false);
            }
            grid.setMuteMode (!grid.isMuteMode());
            repaint();
        };
        addChildComponent (compactMutes);
        compactMutes.setTitle ("Mute Mode");
        compactMutes.setToggleable (true);
        compactMutes.onClick = [this]
        {
            showPanel (Panel::none);
            muteModeButton.onClick();
        };
        left.onClick = [this] { controller.shift (-1, -1); };
        right.onClick = [this] { controller.shift (-1, 1); };
        left.setTooltip ("Shift tracks left within their loops");
        right.setTooltip ("Shift tracks right within their loops");
        undoButton.onClick = [this] { controller.undo(); };
        redoButton.onClick = [this] { controller.redo(); };
        rate.getProperties().set ("dropdown", true);
        rate.getProperties().set ("gridHeaderValue", true);
        rate.setTitle ("Pattern rate");
        rate.onClick = [this] { rateMenu (rateList); };
        play.onClick = [this] { controller.command ("standalone_transport_playing", { true }); };
        stop.onClick = [this]
        {
            jamPlayback = JamPlayback::stopped;
            globalFocusChanged (getCurrentlyFocusedComponent());
            controller.command ("standalone_transport_playing", { false });
        };
        controller.drumColors = !uiPreferences->getBoolValue ("noTrackColors", false);
        dc.onClick = [this]
        {
            controller.drumColors = !controller.drumColors;
            uiPreferences->setValue ("noTrackColors", !controller.drumColors);
            uiPreferences->saveIfNeeded();
            sync();
        };
        configureValue (swing, "Amount", 0, maxFeelPercent, "swing");
        configureValue (subdivision, "Target", 0, Constants::swingSubdivisionCount - 1, "swing_subdivision");
        swing.setTitle ("Swing amount");
        swing.setTooltip (juce::String::fromUTF8 ("Double-click to type • Right-click or touch and hold to choose Regular or MPC scale"));
        swing.onContextMenu = [this] { swingMenu(); };
        updateSwingScale();
        addAndMakeVisible (showSwing);
        showSwing.getProperties().set ("icon", "eye");
        showSwing.setTitle ("Show swing on grid");
        showSwing.setTooltip ("Grid display only");
        showSwing.setClickingTogglesState (true);
        showSwing.onClick = [this]
        {
            layout.showSwing = showSwing.getToggleState();
            grid.cancelGesture();
            uiPreferences->setValue ("showSwing", layout.showSwing);
            uiPreferences->saveIfNeeded();
            sync();
        };
        subdivision.setTitle ("Swing target");
        subdivision.setTooltip ("Swing groups of 1 or 2 steps");
        subdivision.format = [] (int v) { return juce::String (static_cast<int> (swingSubdivisionValueForIndex (v))) + "x"; };
        subdivision.resetValue = Constants::defaultSwingSubdivisionIndex;
        configureValue (velocityHumanize, "Velocity", 0, maxFeelPercent, "velocity_humanize");
        configureValue (timingHumanize, "Timing", 0, maxFeelPercent, "timing_humanize");
        velocityHumanize.setTitle ("Velocity humanization");
        timingHumanize.setTitle ("Timing humanization");
        velocityHumanize.setTooltip ("Random velocity variation per hit");
        timingHumanize.setTooltip ("Random timing variation up to 1/5 of a step");
        for (auto* control : { &swing, &velocityHumanize, &timingHumanize })
        {
            control->suffix = "%";
            control->reserveDigitSlots = false;
            control->limitDisplayedValue = true;
        }
        configureValue (steps, "Grid Length", 1, Constants::maxSteps, "source_steps");
        steps.getProperties().set ("gridHeaderValue", true);
        steps.captionFontSize = 12;
        steps.captionColour = Palette::muted;
        steps.resetValue = 16;
        addChildComponent (scale);
        scale.setTitle ("UI scale percent");
        scale.setTooltip ("Double-click to enter a scale");
        scale.minimum = UiScale::minimumPercent;
        scale.maximum = UiScale::maximumPercent;
        scale.resetValue = 100;
        scale.suffix = "%";
        scale.valueFontSize = 18;
        addAndMakeVisible (settings);
        settings.setTitle ("Settings");
        settings.setTooltip ("Settings");
        settings.getProperties().set ("icon", "gear");
        setupSettingsView();
        dc.setTitle ("Channel colors");
        settings.getProperties().set ("footerControl", true);
        addAndMakeVisible (zoomSelection);
        zoomSelection.setComponentID ("zoomToSelection");
        zoomSelection.getProperties().set ("icon", "zoomSelection");
        zoomSelection.onClick = [this] { toggleGridZoom(); };
        scale.getProperties().set ("footerControl", true);
        scale.onChange = [this] (int v) { controller.processor.setProjectUiScalePercent (v); if (preferredSizeChanged) preferredSizeChanged(); };
        controller.changed = [this] { sync(); };
        setupCompactControls();
        Palette::changes().addChangeListener (this);
        changeListenerCallback (&Palette::changes());
        if (const auto loop = processor.getPlaybackPageLoop(); loop.appliesTo (controller.source()))
        {
            loopedStepPages = std::pair { controller.source(), controller.state.documentEpoch };
            layout.firstStep = loop.firstStep;
            layout.stepPageSpan = layout.compactStepPageSpan = (loop.stepCount + Layout::compactStepsPerPage - 1) / Layout::compactStepsPerPage;
        }
        sync();
        if (layout.standalone)
            juce::Desktop::getInstance().addFocusChangeListener (this);
        startTimerHz (60);
    }
    NativeEditor::~NativeEditor()
    {
        stopTimer();
        juce::Desktop::getInstance().removeFocusChangeListener (this);
        if (jamTarget)
            controller.processor.cancelJamCapture();
        jamTarget.reset();
        jamPlayback = JamPlayback::stopped;
        heldJamStopKey.reset();
        globalFocusChanged (nullptr);
        Palette::changes().removeChangeListener (this);
        removeMouseListener (this);
        juce::PopupMenu::dismissAllActiveMenus();
        trackColourPopup.reset();
        trackColourContent.reset();
        controller.changed = {};
        controller.onPlaybackHit = {};
        controller.processor.getUiBridge().onMidiInputNote = {};
        setLookAndFeel (nullptr);
    }
    NativeEditor::Theme NativeEditor::currentTheme()
    {
        return { Palette::blueAccentSelected(), { Palette::accentOverride (false), Palette::accentOverride (true) },
                 Palette::backgroundTone(), Palette::textBrightness(), Palette::trackColours() };
    }
    void NativeEditor::applyTheme (const Theme& theme, juce::PropertiesFile& preferences)
    {
        const auto previous = currentTheme();
        if (previous.blue != theme.blue)
            preferences.setValue ("blueAccent", theme.blue);
        for (size_t i = 0; i < theme.colours.size(); ++i)
        {
            if (previous.colours[i] == theme.colours[i])
                continue;
            if (theme.colours[i])
                preferences.setValue (accentColourKeys[i], theme.colours[i]->toString());
            else
                preferences.removeValue (accentColourKeys[i]);
            preferences.removeValue (legacyAccentModeKeys[i]);
            preferences.removeValue (legacyAccentShadeKeys[i]);
        }
        Palette::setAccentPreferences (theme.blue, theme.colours);
        Palette::setBackgroundTone (theme.backdrop);
        Palette::setTextBrightness (theme.textBrightness);
        if (previous.textBrightness != Palette::textBrightness())
            preferences.setValue (textBrightnessPreference, Palette::textBrightness());
        const auto appliedTone = Palette::backgroundTone();
        if (previous.backdrop.brightness != appliedTone.brightness)
            preferences.setValue (backgroundBrightnessPreference, appliedTone.brightness);
        if (previous.backdrop.tint != appliedTone.tint)
            preferences.setValue (backgroundTintPreference, appliedTone.tint);
        for (size_t i = 0; i < theme.tracks.size(); ++i)
            if (previous.tracks[i] != theme.tracks[i])
            {
                const auto key = trackColourKey (static_cast<int> (i));
                if (theme.tracks[i] == Palette::defaultTrackColours()[i])
                    preferences.removeValue (key);
                else
                    preferences.setValue (key, theme.tracks[i].toString());
            }
        Palette::setTrackColours (theme.tracks);
    }
    void NativeEditor::editTheme (const Theme& theme)
    {
        const bool singleEdit = !themeBeforeGesture;
        if (singleEdit)
            themeBeforeGesture = currentTheme();
        applyTheme (theme, *uiPreferences);
        if (singleEdit)
            finishThemeGesture();
    }
    void NativeEditor::finishThemeGesture()
    {
        const auto startingTheme = std::exchange (themeBeforeGesture, std::nullopt);
        const auto after = currentTheme();
        uiPreferences->saveIfNeeded();
        if (!startingTheme || *startingTheme == after)
            return;
        controller.recordUiEdit ("Change interface colors", [prefs = uiPreferences, before = *startingTheme, after] (bool redoing)
        {
            const auto& from = redoing ? before : after;
            const auto& to = redoing ? after : before;
            auto theme = currentTheme();
            const auto merge = [] (auto& value, const auto& original, const auto& replacement)
            {
                if (value == original)
                    value = replacement;
            };
            merge (theme.blue, from.blue, to.blue);
            for (size_t i = 0; i < theme.colours.size(); ++i)
                merge (theme.colours[i], from.colours[i], to.colours[i]);
            merge (theme.backdrop.brightness, from.backdrop.brightness, to.backdrop.brightness);
            merge (theme.backdrop.tint, from.backdrop.tint, to.backdrop.tint);
            merge (theme.textBrightness, from.textBrightness, to.textBrightness);
            for (size_t i = 0; i < theme.tracks.size(); ++i)
                merge (theme.tracks[i], from.tracks[i], to.tracks[i]);
            applyTheme (theme, *prefs);
            prefs->saveIfNeeded();
        });
    }
    void NativeEditor::setZenMode (bool enabled)
    {
        zenMode = enabled;
        if (!enabled)
            scale.cancelGesture();
        scale.minimum = UiScale::minimumPercent;
        scale.maximum = UiScale::maximumPercent;
        scale.setValue (controller.processor.getProjectUiScalePercent());
       #if JUCE_MAC
        sync();
       #endif
        resized();
        repaint (0, getHeight() - Layout::footerHeight, getWidth(), Layout::footerHeight);
    }
   #if JUCE_MAC
    void NativeEditor::setTallMode (bool enabled)
    {
        if (!tallModeAvailable() || enabled == layout.tallMode)
            return;
        cancelCompactGestures();
        noteChooser.dismiss();
        uiPreferences->setValue ("tallMode", enabled);
        uiPreferences->saveIfNeeded();
        sync();
        repaint();
    }

    void NativeEditor::setWideMode (bool enabled)
    {
        if (!windowModesAvailable() || enabled == layout.wideMode)
            return;
        cancelCompactGestures();
        noteChooser.dismiss();
        trackColourPopup.reset();
        trackColourContent.reset();
        uiPreferences->setValue (wideModePreference, enabled);
        uiPreferences->saveIfNeeded();
        sync();
        repaint();
    }
   #endif
    void NativeEditor::setZenScaleLimit (int maximumPercent)
    {
        scale.maximum = juce::jlimit (1, UiScale::maximumPercent, maximumPercent);
        scale.minimum = juce::jmin (UiScale::minimumPercent, scale.maximum);
        scale.setValue (juce::jmin (controller.processor.getProjectUiScalePercent(), scale.maximum));
    }
    void NativeEditor::setScaleRange (juce::Range<int> range)
    {
        if (scaleInspector.trackRange == range) return;
        scaleInspector.reset();
        scaleInspector.trackRange = range;
        for (int ch = 0; ch < Constants::maxChannels; ++ch)
        {
            auto& input = grid.trackNoteInput (ch);
            if (std::exchange (input.inScaleRange, range.contains (ch)) != range.contains (ch))
                input.repaint();
        }
        sync();
        scaleInspector.repaint();
    }

    void NativeEditor::showNoteChooser (int ch, juce::Component& input)
    {
        if (!layout.phoneTrackControls && noteChooser.isVisible() && noteChooserChannel == ch)
            return noteChooser.dismiss();
        setScaleRange ({});
        cancelCompactGestures();
        controller.commit();
        controller.refresh();
        if (!juce::isPositiveAndBelow (ch, controller.state.playback.channelCount))
            return;
        const auto& channel = controller.state.playback.channels[static_cast<size_t> (ch)];
        if (layout.phoneTrackControls)
        {
            setTempoOpen (false);
            setCompactGridZen (false);
            selectedChannel = ch;
            panel = Panel::channel;
        }
        moduleView.setVisible (false);
        controller.processor.takeSoundActivity (static_cast<size_t> (ch));
        noteChooserChannel = ch;
        auto& sound = noteChooser.soundPanel;
        sound.sampleTrack = ch;
        for (auto& dial : sound.dials)
            moduleView.bindPreview (dial, static_cast<size_t> (ch), dial.control);
        for (auto* dial : { &sound.filterRes, &sound.filterEG, &sound.delaySync })
            moduleView.bindPreview (*dial, static_cast<size_t> (ch), dial->control);
        noteChooserOriginal = channel;
        noteChooserEpoch = controller.processor.getUiBridge().getDocumentEpoch();
        channelClearFlash.cancel();
        noteChooser.open (juce::String (ch + 1), channel, layout.phoneTrackControls ? &grid.trackSettingsButton (ch) : &input);
        grid.setTrackOutlinesVisible (false);
        sync();
        repaint();
    }
    void NativeEditor::syncNoteChooserGrid()
    {
        if (layout.phoneTrackControls)
            return;
        juce::Rectangle<float> cells, dimBounds;
        if (grid.isVisible() || layout.compact)
        {
            const int tracks = layout.visibleTracks();
            cells = { layout.gridLeft(), layout.cellsY(), layout.gridWidth(),
                      static_cast<float> (tracks - 1) * layout.trackHeight() + layout.cellHeight() };
            if (grid.isVisible())
            {
                const auto bounds = grid.getLocalBounds().toFloat();
                auto dim = cells;
                if (!layout.compact && controller.source() >= 0)
                    dim = dim.expanded (static_cast<float> (Layout::loopEdgeSpace), (layout.trackHeight() - layout.cellHeight()) * 0.5f);
                if (gridViewport.hasZoomCanvas())
                    cells = dimBounds = getLocalArea (&gridViewport, gridViewport.getLocalBounds().toFloat());
                else
                {
                    cells = getLocalArea (&grid, cells.getIntersection (bounds));
                    dimBounds = getLocalArea (&grid, dim.getIntersection (bounds));
                }
            }
            else
                cells.translate (0.0f, layout.gridY());
        }
        noteChooser.setGridCells (cells, dimBounds);
    }
    bool NativeEditor::showingSoundControls() const
    {
        // Mode changes notify the editor before the chooser swaps its child panels.
        return noteChooser.isVisible() && (!layout.compact || layout.phoneTrackControls)
            && juce::isPositiveAndBelow (noteChooserChannel, controller.state.playback.channelCount)
            && controller.state.playback.channels[static_cast<size_t> (noteChooserChannel)].sound.enabled;
    }

    void NativeEditor::syncSoundInspector()
    {
        controlPreview.setInspector (noteChooser.soundPanel, !layout.touchTracks && !layout.compactOnPhone && showingSoundControls() ? noteChooserChannel : -1, scaleInspector.getBounds().withX (noteChooser.panelLeft()));
    }

    void NativeEditor::syncNoteChooserControls()
    {
        noteChooser.recordMod.setEnabled (controller.source() >= 0 && !grid.isMuteMode() && noteChooser.audioAvailable);
        if (!noteChooser.recordMod.isEnabled()) noteChooser.recordMod.setToggleState (false, juce::dontSendNotification);
        noteChooser.soundSolo.setEnabled (controller.source() >= 0);
        noteChooser.soundSolo.setToggleState (grid.moduleMix().solo[static_cast<size_t> (noteChooserChannel)], juce::dontSendNotification);
        noteChooser.setAccent (Palette::channel (noteChooserChannel, controller.drumColors));
    }
    bool NativeEditor::noteChooserMatches (bool allowSoundChanges) const
    {
        if (!noteChooser.isVisible() || noteChooserEpoch != controller.processor.getUiBridge().getDocumentEpoch()
            || !juce::isPositiveAndBelow (noteChooserChannel, controller.state.playback.channelCount))
            return false;
        const auto& track = controller.state.playback.channels[static_cast<size_t> (noteChooserChannel)];
        return TrackOutput::from (track) == TrackOutput::from (noteChooserOriginal)
            && (track.sound == noteChooserOriginal.sound
                || (allowSoundChanges && track.sound.enabled && noteChooserOriginal.sound.enabled));
    }
    void NativeEditor::configureValue (ValueControl& control, const juce::String& caption, int minimum, int maximum, const std::string& command)
    {
        addAndMakeVisible (control);
        control.caption = caption;
        control.minimum = minimum;
        control.maximum = maximum;
        control.setTitle (caption.isEmpty() ? juce::String (command) : caption);
        control.setTooltip (juce::String::fromUTF8 ("Double-click to type • Right-click to reset"));
        control.onBegin = [this, command] { controller.begin ("Change " + juce::String (command), command == "source_steps" ? juce::String() : juce::String (command)); };
        control.onChange = [this, command] (int v) { controller.command (command, command == "source_steps" ? nlohmann::json::array ({ controller.source() + 1, v }) : nlohmann::json::array ({ v })); };
        control.onEnd = [this] { controller.commit(); };
        control.onCancel = [this] { controller.cancel(); };
    }
    void NativeEditor::setStepPageRange (int firstPage, int pageSpan)
    {
        grid.cancelGesture();
        if (gridViewport.hasZoomCanvas())
            gridViewport.resetZoom();
        layout.firstStep = firstPage * Layout::compactStepsPerPage;
        if (layout.compact)
            layout.compactStepPageSpan = juce::jlimit (1, layout.stepPageCount(), pageSpan);
        else
            layout.stepPageSpan = pageSpan;
        const int step = controller.playingStep - 1;
        manualPlaybackPage = step < 0 ? -1 : step / Layout::compactStepsPerPage;
        sync();
    }

    void NativeEditor::toggleStepFollow()
    {
        followStepPages = !followStepPages;
        manualPlaybackPage = -1;
        uiPreferences->setValue ("followStepPages", followStepPages);
        uiPreferences->saveIfNeeded();
        if (followStepPages)
            updateStepFollow();
        sync();
    }

    void SettingsView::paintReflection (juce::Graphics& g)
    {
        const std::array colours { Palette::accentColour (false), Palette::white, Palette::accentColour (true) };
        // Mirror the actual artwork once per palette. Each ripple samples a
        // narrow strip of the letters so custom colours and spacing stay intact.
        if (reflection.isNull() || colours != reflectedColours)
        {
            reflectedColours = colours;
            reflection = juce::Image (juce::Image::ARGB, 576, 354, true);
            juce::Graphics mirror (reflection);
            mirror.addTransform (juce::AffineTransform::scale (2, -2).translated (0, 354));
            AccentWordmark::paintBranding (mirror, { 0, 0, 288, 177 }, 1, false, true);
        }
        const int width = std::min (288, about.getWidth());
        const int centre = about.getWidth() / 2;
        const int surface = wordmark.getBottom() - 23;
        const int depth = website.getY() - 88 - surface;
        if (depth < 1 || width < 1) return;
        juce::Graphics::ScopedSaveState state (g);
        const auto horizon = [&] (int y, int half, float alpha)
        {
            juce::ColourGradient wash (colours[0].withAlpha (0.0f), static_cast<float> (centre - half), 0,
                                       colours[2].withAlpha (0.0f), static_cast<float> (centre + half), 0, false);
            wash.addColour (0.28, colours[0].withAlpha (alpha));
            wash.addColour (0.50, colours[1].withAlpha (alpha * 0.65f));
            wash.addColour (0.72, colours[2].withAlpha (alpha));
            g.setGradientFill (wash);
            g.fillRect (centre - half, y, 2 * half, 1);
        };
        horizon (surface - 4, std::min (centre, width * 2 / 3), 0.42f);
        juce::Random water (4721);
        for (int y = 0; y < depth;)
        {
            const float t = static_cast<float> (y) / static_cast<float> (depth);
            const float fade = (1 - t) * (1 - t);
            const int thickness = 1 + water.nextInt (2 + juce::roundToInt (3 * t));
            const int drift = juce::roundToInt ((3 + 26 * t) * (std::sin (t * 42) * 0.52f + water.nextFloat() - 0.5f));
            const int span = width + juce::roundToInt (t * 72);
            const int sample = 70 + juce::roundToInt (174 * std::pow (t, 0.76f));
            g.setOpacity ((0.27f + water.nextFloat() * 0.31f) * fade);
            g.drawImage (reflection, centre - span / 2 + drift, surface + y, span, thickness,
                         0, sample, reflection.getWidth(), thickness * 2);
            horizon (surface + y, std::min (centre, width / 2 + water.nextInt (55)), fade * 0.13f);
            for (int band = 0; band < 3; ++band)
            {
                const int x = centre + (band - 1) * width / 4 + drift + water.nextInt (80) - 40;
                const int length = 3 + water.nextInt (32);
                g.setColour (colours[static_cast<size_t> (band)].withAlpha ((0.08f + water.nextFloat() * 0.35f) * (1 - t)));
                g.fillRect (x - length / 2, surface + y, length, 1);
            }
            y += thickness + 1 + water.nextInt (2);
        }
    }

    void NativeEditor::toggleStepPageLoop()
    {
        const int source = controller.source();
        if (source < 0)
            return;
        if (loopedStepPages)
        {
            loopedStepPages.reset();
            controller.processor.setPlaybackPageLoop ({});
        }
        else
            loopedStepPages = std::pair { source, controller.state.documentEpoch };
        sync();
    }

    void NativeEditor::setTabletPortraitHeight (int height)
    {
        if (layout.tabletPortraitHeight == height) return;
        cancelCompactGestures();
        layout.tabletPortraitHeight = height;
        sync();
    }

    void NativeEditor::updateStepFollow()
    {
        if (gridViewport.hasZoomCanvas())
            return;
        const int step = controller.playingStep - 1;
        const int playingPage = step < 0 ? -1 : step / Layout::compactStepsPerPage;
        if (manualPlaybackPage != playingPage)
            manualPlaybackPage = -1;
        if (!followStepPages || loopedStepPages || manualPlaybackPage == playingPage || !juce::isPositiveAndBelow (step, layout.steps)
            || layout.stepVisible (step) || controller.source() < 0 || !grid.isVisible()
            || jamTarget || isProjectDialogOpen() || noteChooser.isVisible() || tempoOpen
            || (layout.compact && (panel != Panel::none || patternPicker.isVisible()))
            || ((grid.hasActiveGesture() || controller.editing()) && !grid.drawCanFollow()) || preview.openStepPopup() != nullptr
            || stepPager.isInteracting() || page.isDown())
            return;

        const int span = layout.visibleStepPages();
        const int first = Layout::firstPageContaining (playingPage, span, layout.stepPageCount());
        layout.firstStep = first * Layout::compactStepsPerPage;
        sync();
    }

    bool NativeEditor::toggleGridZoom()
    {
        if (!grid.isVisible() || settingsView.isVisible() || jamTarget || isProjectDialogOpen() || noteChooser.isVisible() || tempoOpen
            || patternPicker.isVisible() || stepPagerOverlay.isVisible() || gridLengthOverlay.isVisible()
            || (layout.compact && (panel != Panel::none || showingPhoneChannelSettings())) || !gridViewport.toggleZoom())
            return false;

        if (gridViewport.isZoomed())
        {
            // Keep the visible Select mode until the user chooses an edit layer.
            controller.selectLatched = controller.selectLatched || controller.selected.any();
            controller.useHeldSelect();
            grid.copySelection = false;
        }
        else
        {
            const int step = controller.playingStep - 1;
            manualPlaybackPage = step < 0 ? -1 : step / Layout::compactStepsPerPage;
        }
        if (grid.isShowing())
            grid.grabKeyboardFocus();
        sync();
        return true;
    }

    void NativeEditor::syncGridZoomButton()
    {
        const bool zoomed = gridViewport.isZoomed();
        const bool enabled = !settingsView.isVisible() && gridViewport.canZoom() && !jamTarget;
        zoomSelection.setEnabled (enabled);
        zoomSelection.setToggleState (zoomed, juce::dontSendNotification);
        const juce::String action = zoomed ? "Zoom Out" : "Zoom to Selection";
        zoomSelection.setTitle (action);
        zoomSelection.getProperties().set ("shortcutHint", layout.standalone && !layout.usesTouchInspector() ? "Z" : "");
        zoomSelection.setTooltip (enabled ? action + (layout.standalone ? " (Z)" : "") : juce::String ("Select cells to zoom"));
    }

    void NativeEditor::sync()
    {
        if (syncing)
            return;
        syncing = true;
        const bool touch = layout.usesTouchInspector();
        controller.keyboardModifiersEnabled = !touch;
        if (!controller.keyboardModifiersEnabled)
        {
            optionTapStarted.reset();
            shiftTapStarted.reset();
        }
        undoButton.setTooltip (touch ? juce::String ("Undo") : juce::String::fromUTF8 ("Undo • Cmd-Z"));
        redoButton.setTooltip (touch ? juce::String ("Redo") : juce::String::fromUTF8 ("Redo • Cmd-Shift-Z"));
        const auto& p = controller.state.playback;
        const auto oldHeight = layout.height(), oldWidth = layout.width();
        const int requestedScale = controller.processor.getUserUiScalePercent();
        const bool scaleChanged = previousScale != requestedScale;
        previousScale = requestedScale;
        visiblePadsOnly = uiPreferences->getBoolValue ("visiblePadsOnly", true);
        compactPads.setToggleState (visiblePadsOnly, juce::dontSendNotification);
        layout.channels = p.channelCount;
        if (layout.compact)
        {
            const bool tabletStandalone = layout.touchTracks && !layout.compactOnPhone && controller.processor.hasStandaloneTransport();
            const int zoomTracks = tabletStandalone ? Layout::defaultVisibleTracks : preferredCompactZoom;
            layout.compactVisibleTracks = juce::jmin (zoomTracks, juce::jmax (4, layout.channels));
        }
        layout.steps = p.stepCount;
        layout.standalone = controller.processor.hasStandaloneTransport();
       #if JUCE_MAC
        const bool wide = windowModesAvailable() && uiPreferences->getBoolValue (wideModePreference);
        if (wide != layout.wideMode)
        {
            layout.wideMode = wide;
            if (wide)
            {
                stepRangeBeforeWideMode = { layout.firstStep, layout.stepPageSpan };
                layout.stepPageSpan = 0;
                layout.firstStep = Layout::firstPageContaining (layout.firstStep / Layout::compactStepsPerPage,
                                      layout.visibleStepPages(), layout.stepPageCount()) * Layout::compactStepsPerPage;
            }
            else
            {
                layout.firstStep = stepRangeBeforeWideMode.first;
                layout.stepPageSpan = stepRangeBeforeWideMode.second;
            }
        }
       #endif
        for (auto* inspector : std::array<juce::Component*, 3> { &preview, &randomPanel, &scaleInspector })
            if (inspector->getProperties().set (transparentInspectorProperty, layout.usesTransparentInspector()))
                inspector->repaint();
        footerHelp.setHelpEnabled (!layout.touchTracks && uiPreferences->getBoolValue ("footerTooltips", true));
        if (layout.firstStep >= layout.steps)
            layout.firstStep = 0;
        const int lastFirstStep = (layout.stepPageCount() - layout.visibleStepPages()) * Layout::compactStepsPerPage;
        layout.firstStep = juce::jmin (lastFirstStep, layout.firstStep);
        if (layout.compact)
            layout.compactStepPageSpan = juce::jmin (layout.compactStepPageSpan, layout.stepPageCount());
        const bool showPager = (!layout.compact || layout.phoneTrackControls) && layout.stepPageCount() > 1;
        if (!showPager || jamTarget)
            setStepPagerOpen (false);
        if (loopedStepPages && !portraitOwnsPageLoop)
        {
            if (!showPager || *loopedStepPages != std::pair { controller.source(), controller.state.documentEpoch })
            {
                loopedStepPages.reset();
                controller.processor.setPlaybackPageLoop ({});
            }
            else
            {
                controller.processor.setPlaybackPageLoop ({ static_cast<int8_t> (controller.source()), static_cast<uint8_t> (layout.firstStep),
                                                            static_cast<uint8_t> (layout.visibleSteps()) });
            }
        }
        const bool pagerVisible = showPager && !jamTarget;
        const bool pagerChanged = !layout.compact && stepPager.isVisible() != pagerVisible;
        if (pagerChanged)
            stepPager.setVisible (pagerVisible);
        if (showPager)
        {
            stepPager.sync (layout, followStepPages, loopedStepPages.has_value());
            stepPager.updatePlayback (controller.playingStep);
        }
        bool tall = layout.tabletPortraitHeight > 0 && !layout.compact;
       #if JUCE_MAC
        tall = tall || (tallModeAvailable() && uiPreferences->getBoolValue ("tallMode"));
       #endif
        if (tall != layout.tallMode)
        {
            layout.tallMode = tall;
            if (tall)
                firstTrackBeforeTallMode = layout.firstTrack;
            else
                layout.firstTrack = firstTrackBeforeTallMode;
        }
        if (controller.selected.any())
            for (int key = layout.channels * Constants::maxSteps; key < Constants::cellsPerPattern; ++key)
                controller.selected.reset (static_cast<size_t> (key));
        if (controller.selected.none())
            grid.copySelection = false;
        if ((layout.compact ? panel == Panel::generate : layout.randomVisible) && grid.hasNewSelection())
        {
            // Keep the selection gesture active while the inspector changes.
            if (layout.compact)
                panel = Panel::none;
            else
                layout.randomVisible = false;
            generate.setToggleState (false, juce::dontSendNotification);
        }
        if (jamTarget && (jamTarget->source != controller.source() || jamTarget->epoch != controller.state.documentEpoch))
            cancelJam();
        syncJamButton();
        generate.setEnabled (!jamTarget && !grid.isMuteMode());
        record.setEnabled (controller.source() >= 0 && !jamTarget);
        record.setToggleState (controller.processor.isPatternRecordingEnabled(), juce::dontSendNotification);
        record.setTooltip (!layout.standalone ? "Record incoming MIDI or play the pads"
            : "Record MIDI, pads, or " + padShortcutKeys + (layout.usesTouchInspector() ? "" : ". Press R to arm or disarm."));
        syncMidiOutput();
        midiOutput.setVisible (false); // Compact menus place their own MIDI tab.
        if (layout.compact) showSettingsView (false);
        settings.setVisible (!layout.compact);
        const bool hasModules = controller.processor.hasSoundOutput()
            && (p.melodic.enabled || std::any_of (p.channels.begin(), p.channels.begin() + p.channelCount, [] (const auto& track) { return track.sound.enabled; }));
        const bool showModules = hasModules && (layout.hasFooter() || (layout.compact && !layout.phoneTrackControls && moduleView.isVisible()));
        const bool showMelodic = layout.hasFooter() && controller.processor.hasSoundOutput()
            && (melodicView.isVisible() || p.hasMelodicRow());
        const bool modulesChanged = showModules != moduleToggle.isVisible() || showMelodic != melodicToggle.isVisible();
        gridToggle.setVisible (layout.hasFooter());
        songToggle.setVisible (layout.hasFooter());
        if (songView.isVisible()) songView.sync();
        melodicToggle.setVisible (showMelodic);
        if (settingsView.isVisible()) syncSettingsView();
        moduleToggle.setVisible (showModules);
        if (!hasModules)
            moduleView.setVisible (false);
        compactMutes.setToggleState (grid.isMuteMode(), juce::dontSendNotification);
        selectMode.setEnabled (!grid.isMuteMode());
        if (!layout.compact)
            for (auto* button : { &dc, &cellDisplay, &trackOrder })
                button->setVisible (false);
        layout.firstTrack = juce::jlimit (0, layout.maxFirstTrack(), layout.firstTrack);
        gridViewport.setLayout (layout);
        if (moduleView.isVisible())
            moduleView.sync();
        if (melodicView.isVisible())
        {
            melodicView.recordMod.setEnabled (controller.source() >= 0 && !grid.isMuteMode() && p.melodic.enabled);
            if (!melodicView.recordMod.isEnabled()) melodicView.recordMod.setToggleState (false, juce::dontSendNotification);
            melodicView.sync();
        }
        trackZoom.setRange (4, juce::jmax (5, layout.channels), 1);
        trackZoom.setEnabled (layout.channels > 4);
        trackZoom.setValue (layout.compactVisibleTracks, juce::dontSendNotification);
        trackScroll.setEnabled (!gridViewport.isZoomed());
        trackScroll.setAlpha (gridViewport.isZoomed() ? 0.0f : 1.0f);
        trackScroll.setRangeLimits (0, layout.channels, juce::dontSendNotification);
        trackScroll.setCurrentRange (layout.firstTrack, layout.visibleTracks(), juce::dontSendNotification);
        const int source = controller.source();
        const auto slot = juce::String (source + 1);
        const auto patternLabel = layout.phoneTrackControls
            ? (source < 0 ? juce::String ("M") : slot)
            : (source < 0 ? juce::String ("Muted  v") : "Pattern " + slot + "  v");
        compactPattern.setButtonText (patternLabel);
        compactPattern.setToggleState (patternPicker.isVisible(), juce::dontSendNotification);
        if (clearSource != controller.source() || clearEpoch != controller.processor.getUiBridge().getDocumentEpoch())
        {
            confirmPatternClear = false;
            patternClearFlash.cancel();
        }
        compactClear.setButtonText (confirmPatternClear ? "Confirm clear P" + juce::String (controller.source() + 1) : "Clear pattern");
        compactClear.setEnabled (controller.source() >= 0);
        if (patternPicker.isVisible())
            patternPicker.sync();
        const int pageIndex = layout.firstStep / Layout::compactStepsPerPage;
        const int pageCount = layout.stepPageCount();
        page.setEnabled (pageCount > 1);
        page.setButtonText (juce::String (pageIndex + 1) + ":" + juce::String (pageCount));
        page.setDescription ("Showing steps " + juce::String (layout.firstStep + 1) + " to "
                             + juce::String (layout.firstStep + layout.visibleSteps())
                             + (followStepPages ? ". Following playback." : ". Playback follow is off."));
        page.setToggleState (pageCount > 1 && followStepPages, juce::dontSendNotification);
        page.setTooltip (pageCount == 1 ? "All steps fit on one page" : layout.phoneTrackControls ? "Open the step pager"
            : followStepPages ? "Show the next step page. Hold to turn off playback follow."
                                         : "Show the next step page. Hold to follow playback.");
        duplicate.setToggleState (grid.isCopyMode(), juce::dontSendNotification);
        const bool scopedCopy = controller.copySource >= 0 ? controller.copyTrackMask != 0 : controller.patternTrackMask (scaleInspector.trackRange) != 0;
        juce::String patternTip = scopedCopy ? (touch ? "Hold to copy selected tracks, then tap a destination twice" : "Shift-click to copy selected tracks, then pick a slot")
                                : touch ? "Hold to copy, then tap a destination twice"
                                : controller.keyboardModifiersEnabled ? "Shift-click to copy, then pick a slot" : "";
       #if !JUCE_IOS && !JUCE_ANDROID
        if (!touch)
            patternTip += patternTip.isEmpty() ? "Drag to DAW to export" : ". Drag to DAW to export.";
       #endif
        for (size_t i = 0; i < patterns.size(); ++i)
        {
            patterns[i].setTooltip (patternTip);
            patterns[i].setOccupied (patternOccupied (p, i));
        }
        updatePatternButtons();
        updateLayerHeading();
        for (auto* b : { &clear, &left, &right })
            b->setEnabled (controller.source() >= 0 && !grid.isMuteMode());
        rate.setEnabled (controller.source() >= 0);
        play.setEnabled (!jamTarget);
        steps.setEnabled (controller.source() >= 0 && !grid.isMuteMode());
        gridLengthButton.setEnabled (controller.source() >= 0);
        gridLengthButton.setButtonText (juce::String (p.stepCount) + " steps");
        if (gridLengthOverlay.isVisible() && (gridLengthSource != controller.source() || gridLengthEpoch != controller.state.documentEpoch))
            setGridLengthOpen (false);
        if (gridLengthOverlay.isVisible() && !gridLengthSlider.isMouseButtonDown())
            gridLengthSlider.setValue (p.stepCount, juce::dontSendNotification);
        gridLengthDown.setEnabled (p.stepCount > 1);
        gridLengthUp.setEnabled (p.stepCount < Constants::maxSteps);
        undoButton.setEnabled (controller.canUndo());
        redoButton.setEnabled (controller.canRedo());
        swing.setValue (p.swing);
        showSwing.setToggleState (layout.showSwing, juce::dontSendNotification);
        subdivision.setValue (p.swingSubdivisionIndex);
        velocityHumanize.setValue (p.velocityHumanize);
        timingHumanize.setValue (p.timingHumanize);
        steps.setValue (p.stepCount);
        syncTempo();
        scale.setValue (zenMode ? juce::jmin (controller.processor.getProjectUiScalePercent(), scale.maximum) : controller.processor.getProjectUiScalePercent());
        const auto& rates = Constants::rates;
        auto value = p.sourceSettings[static_cast<size_t> (juce::jmax (0, controller.source()))].rate;
        auto found = std::find (rates.begin(), rates.end(), value);
        rate.setButtonText (found == rates.end() ? juce::String (value) : rateNames[static_cast<size_t> (found - rates.begin())]);
        const bool playing = controller.processor.isStandaloneTransportPlaying();
        if (jamPlayback != JamPlayback::stopped && (playing || jamPlayback == JamPlayback::playing))
        {
            jamPlayback = playing ? JamPlayback::playing : JamPlayback::stopped;
            if (!playing)
                globalFocusChanged (getCurrentlyFocusedComponent());
        }
        lastStandalonePlaying = playing;
        lastStandaloneLaunchPending = controller.processor.isStandaloneLaunchPending();
        stop.getProperties().set ("launchPending", lastStandaloneLaunchPending);
        stop.setTitle (lastStandaloneLaunchPending ? "Cancel Link launch" : "Stop");
        play.setVisible (layout.standalone && !playing);
        stop.setVisible (layout.standalone && playing);
        stop.setTooltip (lastStandaloneLaunchPending ? "Waiting for the next Link bar. Click to cancel."
                                                    : jamPlayback != JamPlayback::stopped ? "Space or Esc to stop" : "Space to stop");
        if (!layout.compact)
            tempoButton.setVisible (layout.standalone);
        if (!layout.compact)
            metronome.setVisible (layout.standalone);
        metronome.setToggleState (controller.processor.isStandaloneMetronomeEnabled(), juce::dontSendNotification);
        play.setToggleState (playing, juce::dontSendNotification);
        stop.setToggleState (!playing, juce::dontSendNotification);
        syncRecordingPads();
        muteModeButton.setToggleState (grid.isMuteMode(), juce::dontSendNotification);
        dc.setToggleState (controller.drumColors, juce::dontSendNotification);
        cellDisplay.setToggleState (!controller.graphicalCellValues, juce::dontSendNotification);
        trackOrder.setToggleState (layout.reverseTracks, juce::dontSendNotification);
        projectHeader.setProjectName (controller.processor.hasRejectedHostState() ? juce::String ("Project could not be restored")
                                                                                         : controller.processor.getProjectName());
        projectBrowser.refreshCurrentProject();
        if (noteChooser.isVisible() && !noteChooserEditing)
        {
            if (!noteChooserMatches (true))
                noteChooser.dismiss();
            else
            {
                // Undo and redo can restore a different patch on the same Sound track.
                const auto& track = p.channels[static_cast<size_t> (noteChooserChannel)];
                if (track.sound != noteChooserOriginal.sound || track.userSample != noteChooserOriginal.userSample)
                {
                    noteChooserOriginal = track;
                    noteChooser.setTrackOutput (track);
                }
                syncNoteChooserControls();
                if (!layout.phoneTrackControls)
                    noteChooser.toBehind (&scaleInspector);
            }
        }
        if (!scaleInspector.trackRange.isEmpty() && (layout.compact || scaleRangeEpoch != controller.state.documentEpoch
            || scaleInspector.trackRange.getEnd() > layout.channels || moduleView.isVisible() || melodicView.isVisible() || songView.isVisible()))
            setScaleRange ({});
        const bool choosingTrack = noteChooser.isVisible() || !scaleInspector.trackRange.isEmpty();
        const bool showScale = choosingTrack && !showingSoundControls();
        if (scaleInspector.isVisible() && !showScale)
            scaleInspector.reset();
        scaleInspector.setVisible (showScale);
        if (showScale)
            scaleInspector.sync();
        const bool generating = layout.randomVisible && !choosingTrack;
        muteLasso.setToggleState (!grid.isMutePaint(), juce::dontSendNotification);
        mutePaint.setToggleState (grid.isMutePaint(), juce::dontSendNotification);
        preview.setTouchRhythm (layout.usesTouchInspector());
        preview.setStepInspectorVisible (!choosingTrack && !generating && !grid.isMuteMode());
        if (!layout.compact)
        {
            const bool padsVisible = showingRecordingPads() && !choosingTrack && !generating;
            recordingStrip.setVisible (padsVisible);
            const bool muteTools = grid.isMuteMode() && !padsVisible && !choosingTrack && !generating;
            muteLasso.setVisible (muteTools);
            mutePaint.setVisible (muteTools);
            preview.setVisible (!padsVisible);
            muteLabel.setVisible (muteTools);
            randomPanel.setVisible (generating);
            gridViewport.setVisible (true);
            jamInputRoll.setVisible (jamTarget.has_value());
            trackScroll.setVisible (layout.maxFirstTrack() > 0);
        }
        grid.sync();
        syncGridZoomButton();
        preview.sync();
        randomPanel.sync();
        if (layout.compact)
            syncChannel();
        // The compact layout also decides visibility from editor state, so it always re-runs.
        if (layout.compact || pagerChanged || modulesChanged || laidOut != std::pair { layout, getLocalBounds() })
            resized();
        if (!layout.compact) syncSoundInspector();
        if (jamInputRoll.isVisible())
            jamInputRoll.updateFlashes();
        if (projectBrowser.isVisible())
            projectBrowser.toFront (false);
        if (discardChanges.isVisible())
        {
            if (discardEpoch != controller.processor.getUiBridge().getDocumentEpoch())
                discardChanges.dismiss();
            else
                discardChanges.toFront (false);
        }
        if (!layout.compact)
            repaint (getWidth() / 2, juce::roundToInt (layout.toolbarY()), getWidth() - getWidth() / 2, 68);
        if (layout.hasFooter())
            repaint (0, getHeight() - Layout::footerHeight, getWidth(), Layout::footerHeight);
        syncing = false;
        if ((scaleChanged || std::abs (oldHeight - layout.height()) > 0.01f || std::abs (oldWidth - layout.width()) > 0.01f) && preferredSizeChanged)
            preferredSizeChanged();
    }
    void NativeEditor::syncViewButtons()
    {
        const bool editingSettings = settingsView.isVisible();
        settings.setToggleState (editingSettings, juce::dontSendNotification);
        songToggle.setToggleState (!editingSettings && songView.isVisible(), juce::dontSendNotification);
        const bool melodic = melodicView.isVisible();
        melodicToggle.setToggleState (!editingSettings && melodic, juce::dontSendNotification);
        moduleToggle.setToggleState (!editingSettings && !melodic && moduleView.isVisible(), juce::dontSendNotification);
        gridToggle.setToggleState (!editingSettings && !songView.isVisible() && !melodic && !moduleView.isVisible(), juce::dontSendNotification);
    }

    void NativeEditor::resized()
    {
        colorSchemes.setBounds (getLocalBounds());
        fineTouch.setBounds (getLocalBounds());
        melodicView.setBackVisible (!layout.hasFooter() && !layout.phoneTrackControls);
        const auto moduleArea = mainContentBounds();
        melodicView.setBounds (moduleArea);
        moduleView.setBounds (moduleArea);
        songView.setBounds (moduleArea);
        if (!layout.compact) settingsView.setBounds (moduleArea);
        laidOut = { layout, getLocalBounds() };
        preview.setImmediateCycleTaps (layout.compact || layout.touchTracks);
        if (!layout.phoneTrackControls)
            noteChooser.setBounds (getLocalBounds());
        const auto projectArea = layout.phoneTrackControls ? getLocalBounds() : moduleArea;
        if (projectBrowser.getParentComponent() == this)
        {
            projectBrowser.setTrackArea (projectArea, layout.compact || layout.phoneTrackControls);
            projectBrowser.setBounds (getLocalBounds());
            discardChanges.setBounds (projectArea);
        }
        constexpr int target = Layout::touchTarget;
        const bool phoneMenu = layout.phoneTrackControls && panel >= Panel::project && panel <= Panel::midi;
        steps.valueWidth = phoneMenu ? 0 : target;
        steps.valueFontSize = layout.compact ? 13.0f : gridHeaderValueFontSize;
        steps.captionGap = layout.compact ? 2 : 5;
        rate.getProperties().set ("dropdownFontSize", phoneMenu ? 17.0f : steps.valueFontSize);
        controlPreview.projectBounds = {};
        if (layout.compact)
            steps.captionFontSize = layout.phoneTrackControls ? 10.0f : 12.0f;
        for (auto* value : { &swing, &subdivision, &velocityHumanize, &timingHumanize })
        {
            value->valueWidth = phoneMenu ? 0 : layout.compact ? 42 : target;
            value->valueFontSize = layout.compact && !phoneMenu ? 12.0f : 18.0f;
            value->captionInset = 3;
        }
        for (auto* button : { &settings, &zoomSelection, &gridToggle, &songToggle, &moduleToggle, &melodicToggle })
        {
            button->getProperties().set ("footerControl", layout.hasFooter());
            button->getProperties().set ("insetFooterArtwork", layout.hasFooter());
        }
        scale.getProperties().set ("insetFooterArtwork", !layout.compact);
        for (auto* button : std::array<juce::TextButton*, 8> { &generate, &jamButton, &showPads, &muteModeButton, &record, &left, &right, &clear })
            button->getProperties().set ("gridToolbarAction", !layout.compact);
        if (headerMaster != nullptr)
        {
            headerMaster->setSliderStyle (layout.compact ? juce::Slider::LinearHorizontal : juce::Slider::LinearVertical);
            headerMaster->setMouseCursor (layout.compact ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
        }
        syncViewButtons();
        scale.setVisible (layout.standalone && !layout.compact && zenMode);
        randomPanel.setWideMode (layout.wideMode);
        if (layout.compact)
        {
            resizedCompact();
            return;
        }
        const int rightEdge = getWidth() - Layout::outerGutter;
        constexpr int headerTop = Layout::headerPadding;
        constexpr int secondLineY = headerTop + target + Layout::headerLineGap;
        const int wideInset = layout.wideMode ? 6 : 0;
        const int projectGap = layout.wideMode ? 14 : 6;
        const int projectWidth = layout.wideMode ? 84 : 74;
        const int projectLeft = Layout::outerGutter + wideInset;
        // Project actions and navigation share the left header column.
        for (int index = 0; index < 3; ++index)
            projectButtons[static_cast<size_t> (index)].setBounds (projectLeft + index * (projectWidth + projectGap), headerTop, projectWidth, target);
        projectButtons[5].setBounds (projectButtons[2].getRight() + projectGap, headerTop, 94 + 2 * wideInset, target);
        projectButtons[3].setBounds (projectLeft, secondLineY, target, target);
        projectButtons[4].setBounds (projectButtons[5].getRight() - target, secondLineY, target, target);
        const int projectNameX = projectButtons[3].getRight() + projectGap;
        projectHeader.setBounds (projectNameX, secondLineY, projectButtons[4].getX() - projectGap - projectNameX, target);
        controlPreview.projectBounds = projectButtons[0].getBounds().getUnion (projectButtons[4].getBounds()).expanded (12 - footerArtworkInset);
        const int patternGap = Layout::headerLineGap;
        const int transportGap = layout.wideMode ? 17 : patternGap;
        constexpr int masterWidth = 72;
        const int patternInset = headerMaster != nullptr ? masterWidth + 6 : layout.standalone ? target + transportGap : 0;
        const int muteX = rightEdge - target - patternInset;
        const int patternRight = muteX - patternGap;
        const int patternLeft = patternRight - (8 * target + 7 * patternGap);
        constexpr int macroBottomPadding = 8;
        constexpr int macroCaptionGap = 6;
        constexpr int macroHeight = target + 18 + macroCaptionGap;
        constexpr int macroY = secondLineY + target - macroBottomPadding - macroHeight;
        const int macroWidth = layout.wideMode ? 82 : 72;
        const int macroControlGap = layout.wideMode ? 12 : 6;
        const int macroGroupGap = layout.wideMode ? 38 : 22;
        const int macrosLeft = projectButtons[5].getRight() + (layout.wideMode ? 28 : 20);
        swing.setBounds (macrosLeft, macroY, macroWidth, macroHeight);
        subdivision.setBounds (swing.getRight() + macroControlGap, macroY, macroWidth, macroHeight);
        showSwing.setBounds (subdivision.getRight() + 6 - target, 0, target, target);
        velocityHumanize.setBounds (subdivision.getRight() + macroGroupGap, macroY, macroWidth, macroHeight);
        timingHumanize.setBounds (velocityHumanize.getRight() + macroControlGap, macroY, macroWidth, macroHeight);
        if (headerMaster != nullptr)
        {
            headerMaster->setBounds (rightEdge - masterWidth, headerTop, masterWidth, secondLineY + target - headerTop);
            headerMaster->setVisible (true);
        }
        for (auto* value : { &swing, &subdivision, &velocityHumanize, &timingHumanize })
        {
            value->captionFontSize = labelFontSize;
            value->captionGap = macroCaptionGap;
        }
        for (int i = 0; i < 16; ++i)
            patterns[static_cast<size_t> (i)].setBounds (patternLeft + (i % 8) * (target + patternGap), headerTop + (i / 8) * (target + Layout::headerLineGap), target, target);
        mutePattern.setBounds (muteX, layout.standalone ? secondLineY : (headerTop + secondLineY) / 2, target, target);
        if (layout.standalone)
        {
            play.setBounds (rightEdge - target, headerTop, target, target);
            stop.setBounds (play.getBounds());
            tempoButton.setBounds (muteX, headerTop, target, target);
            metronome.setBounds (rightEdge - target, secondLineY, target, target);
            if (tempoOpen)
                layoutTempoPopup();
        }
        const int inputY = juce::roundToInt (layout.toolbarY()) + Layout::toolbarPadding + Layout::toolbarCaptionSpace;
        const int modeWidth = layout.wideMode ? 112 : 104;
        velocityLayer.setBounds (projectLeft, inputY, modeWidth, target);
        chanceLayer.setBounds (velocityLayer.getRight() - 1, inputY, modeWidth, target);
        selectMode.setBounds (chanceLayer.getRight() - 1, inputY, modeWidth, target);
        layerHint.setBounds (velocityLayer.getBounds().getUnion (selectMode.getBounds())
                                 .withTrimmedLeft (60).withY (inputY - 22).withHeight (20));
        const int historyX = selectMode.getRight() + (layout.wideMode ? 26 : 14);
        undoButton.setBounds (historyX, inputY, target, target);
        redoButton.setBounds (undoButton.getRight() - 1, inputY, target, target);
        const int divisionWidth = juce::jmax (layout.wideMode ? 160 : 144, rateControlWidth());
        rate.setBounds (rightEdge - divisionWidth, inputY, divisionWidth, target);
        steps.captionFontSize = labelFontSize;
        steps.setBounds (rate.getX() - 100 - wideInset, inputY - 23, 90, target + 23);
        clear.setBounds (steps.getX() - 78 - 2 * wideInset, inputY, target, target);
        right.setBounds (clear.getX() - 74 - 2 * wideInset, inputY, target, target);
        left.setBounds (right.getX() - 66, inputY, target, target);
        constexpr int redoClearance = 8;
        const int actionCount = layout.standalone ? 5 : 4;
        const int actionSpace = left.getX() - redoButton.getRight() - actionCount * target - redoClearance;
        const int recordGroupGap = layout.wideMode ? 12 : 0;
        const int actionGap = layout.wideMode ? 24 : juce::jmax (0, actionSpace / (actionCount + 1));
        // Centre the performance controls between Undo and the grid settings.
        const int actionRightGap = layout.wideMode
            ? juce::jmax (0, (actionSpace - (actionCount - 1) * actionGap - recordGroupGap) / 2) : actionGap;
        record.setBounds (left.getX() - actionRightGap - target, inputY, target, target);
        muteModeButton.setBounds (record.getX() - actionGap - recordGroupGap - target, inputY, target, target);
        showPads.setBounds (muteModeButton.getX() - actionGap - target, inputY, target, target);
        jamButton.setBounds (showPads.getX() - actionGap - target, inputY, target, target);
        generate.setBounds ((layout.standalone ? jamButton : showPads).getX() - actionGap - target, inputY, target, target);
        gridViewport.setBounds (0, juce::roundToInt (layout.gridY()), getWidth(), juce::roundToInt (layout.gridHeight()));
        jamInputRoll.setBounds (gridViewport.getBounds());
        layoutTrackScroll();
        trackScroll.setVisible (layout.maxFirstTrack() > 0);
        syncNoteChooserGrid();
        preview.setBounds (0, juce::roundToInt (layout.previewY()), getWidth(), layout.inspectorHeight());
        const int inspectorLeft = juce::roundToInt (layout.gridLeft()) - Layout::loopEdgeSpace;
        const juce::Rectangle<int> stepInspector (inspectorLeft, 8, rightEdge - inspectorLeft, layout.inspectorHeight() - 16);
        preview.setInspectorBounds (stepInspector, layout.wideMode);
        const auto alternateInspector = layout.wideMode
            ? stepInspector.withX ((getWidth() - Layout::wideInspectorWidth) / 2).withWidth (Layout::wideInspectorWidth)
            : stepInspector;
        randomPanel.setBounds (getLocalArea (&preview, alternateInspector));
        scaleInspector.setAreas (getLocalArea (&preview, alternateInspector), {}, layout.wideMode);
        syncSoundInspector();
        muteLasso.setBounds (alternateInspector.getCentreX() - 36, preview.getBounds().getCentreY() - 24, 106, 48);
        muteLabel.setBounds (muteLasso.getBounds().translated (-164, 0).withWidth (152));
        mutePaint.setBounds (muteLasso.getBounds().translated (114, 0));
        recordingStrip.setBounds (preview.getBounds());
        layoutRecordingPads();
        if (!layout.hasFooter())
            return;
        const int footerControlY = getHeight() - Layout::footerHeight + Layout::footerPadding;
        // Align the inset footer faces with the header while keeping full-size hit targets.
        int footerRight = rightEdge + footerArtworkInset;
        const auto placeFooter = [&] (juce::Component& control, int width = Layout::touchTarget)
        {
            control.setBounds (footerRight - width, footerControlY, width, target);
            footerRight -= width + Layout::footerGap + (layout.wideMode ? 10 : 0);
        };
        if (scale.isVisible())
            placeFooter (scale, 88);
        placeFooter (settings);
        int remaining = static_cast<int> (std::count_if (viewButtons.begin(), viewButtons.end(), [] (auto* b) { return b->isVisible(); }));
        bool rightmost = true;
        for (auto* button : std::views::reverse (viewButtons))
        {
            if (!button->isVisible()) continue;
            button->setConnectedEdges ((remaining > 1 ? juce::Button::ConnectedOnLeft : 0)
                                       | (rightmost ? 0 : juce::Button::ConnectedOnRight));
            const auto shortcut = layout.standalone ? juce::String (remaining) : juce::String();
            if (button->getProperties().set ("shortcutHint", layout.usesTouchInspector() ? juce::String() : shortcut))
                button->repaint();
            button->setTooltip (button->getTitle() + (shortcut.isEmpty() ? juce::String() : " (" + shortcut + ")"));
            const int width = target + 6;
            button->setBounds (footerRight - width, footerControlY, width, target);
            footerRight -= width;
            rightmost = false;
            --remaining;
        }
        footerRight -= Layout::footerGap + (layout.wideMode ? 10 : 0);

        if (stepPager.isVisible())
        {
            if (!layout.wideMode)
                footerRight -= 6;
            placeFooter (stepPager, StepPager::widthForPages (layout.stepPageCount()));
        }
        placeFooter (zoomSelection);
        footerHelp.setBounds (projectLeft, footerControlY, footerRight - 2 * projectLeft, target);
        footerJamPad.getProperties().set ("shortcutHint", layout.usesTouchInspector() ? "" : "Space");
        footerJamPad.setBounds (footerHelp.getBounds());
    }
    void NativeEditor::showProjectSaved()
    {
        showFooterNotice ("Project saved");
    }

    void NativeEditor::showFooterNotice (juce::String message)
    {
        footerNotice = std::move (message);
        footerHelp.setAlpha (0.0f);
        noticeStart = juce::Time::getMillisecondCounterHiRes();
        noticeTimer.startTimer (1800);
        repaint();
    }

    void NativeEditor::paintOverChildren (juce::Graphics& g)
    {
        if (isProjectDialogOpen())
        {
            const auto dim = Palette::app.withAlpha (0.75f);
            if (layout.phoneTrackControls)
                return;
            if (layout.compact)
            {
                g.setColour (dim);
                g.fillRect (getLocalBounds().withHeight (layout.compactHeaderBottom()));
            }
            else
            {
                const int projectRight = projectButtons[5].getRight();
                g.setGradientFill (juce::ColourGradient (dim.withAlpha (0.0f), static_cast<float> (projectRight), 0.0f,
                                                         dim, static_cast<float> (swing.getX() - 8), 0.0f, false));
                g.fillRect (getLocalBounds().withHeight (Layout::headerHeight).withTrimmedLeft (projectRight));
            }
            return;
        }
        if (!noticeTimer.isTimerRunning())
            return;
        auto bounds = footerHelp.getBounds().toFloat();
        if (layout.compact || footerJamPad.isVisible() || bounds.getWidth() < 150)
        {
            bounds = juce::Rectangle<float> (juce::jmin (600.0f, getWidth() - 24.0f), 40)
                         .withCentre ({ getWidth() * 0.5f, getHeight() - 62.0f });
        }
        const auto face = bounds.reduced (3, footerArtworkInset + 0.75f);
        const float age = static_cast<float> (juce::Time::getMillisecondCounterHiRes() - noticeStart);
        const float flash = std::max (0.0f, 1.0f - age / 600.0f);
        controlSurface (g, face, true);
        g.setColour (Palette::accent.withAlpha (0.15f + 0.12f * flash));
        g.fillRoundedRectangle (face, 6);
        g.setColour (Palette::accent.withAlpha (0.18f * flash));
        g.drawRoundedRectangle (face.reduced (2.25f), 4, 6);
        g.setColour (Palette::accent.withAlpha (0.75f + 0.25f * flash));
        g.drawRoundedRectangle (face, 6, 1.5f);
        text (g, footerNotice, face.reduced (8, 0), 18, Palette::text, true);
    }

    void NativeEditor::paint (juce::Graphics& g)
    {
        g.fillAll (Palette::app);
        if (layout.compact)
        {
            if (isProjectDialogOpen())
                return;
            if (showingCompactPadPreview())
                paintCompactPadPreview (g);
            if (layout.hasPatternRail() && patterns.front().isVisible())
            {
                g.setColour (Palette::shell);
                g.fillRect (layout.patternRailBounds (getLocalBounds()));
            }
            if (layout.phoneTrackControls && panel >= Panel::project && panel <= Panel::midi)
            {
                paintPhoneMenu (g);
                return;
            }
            if (panel != Panel::none && panel != Panel::generate && !showingPhoneNoteChooser() && !showingPhoneChannelSettings())
            {
                if (!layout.phoneTrackControls || panel == Panel::channel)
                {
                    const juce::String menuTitle = "Settings";
                    const auto heading = panel == Panel::channel ? "Track " + juce::String (selectedChannel + 1)
                                         : panel == Panel::pattern ? menuTitle + (controller.source() < 0 ? " / Muted Pattern" : " / Pattern " + juce::String (controller.source() + 1))
                                                                   : menuTitle;
                    const auto headingColour = panel == Panel::channel && layout.phoneTrackControls
                        ? Palette::channel (selectedChannel, controller.drumColors) : Palette::text;
                    text (g, heading, { 16, 2, static_cast<float> (getWidth() - 328), 30 }, 15, headingColour, true, juce::Justification::centredLeft);
                }
                surface (g, { 6, layout.gridY() + 4, static_cast<float> (getWidth() - 12), static_cast<float> (getHeight()) - layout.gridY() - 10 });
                if (panel == Panel::pattern)
                {
                    paintControlGroup (g, { 16, 108, 324, 98 }, "Pattern grid");
                    paintControlGroup (g, { 356, 108, static_cast<float> (getWidth() - 372), 98 }, "Recording");
                    text (g, "Grid length", { 28, 126, 120, 18 }, 12, Palette::muted, true, juce::Justification::centredLeft);
                    text (g, "Division", { 164, 126, 160, 18 }, 12, Palette::muted, true, juce::Justification::centredLeft);
                    text (g, "Record", { 372, 126, 64, 18 }, 12, Palette::muted, true);
                    text (g, "Shift steps", { 28, 224, 140, 18 }, 12, Palette::muted, true, juce::Justification::centredLeft);
                    text (g, "Use Undo to revert pattern edits.", { 28, 310, static_cast<float> (getWidth() - 56), 24 }, 12, Palette::muted, false, juce::Justification::centredLeft);
                }
                else if (panel == Panel::feel)
                {
                    const float cardHeight = static_cast<float> (getHeight() - 120);
                    paintControlGroup (g, { 12, 104, 336, cardHeight }, "Swing");
                    paintControlGroup (g, { 356, 104, 392, cardHeight }, "Humanize");
                }
                else if (panel == Panel::view)
                {
                    text (g, "Appearance", { 28, 104, 300, 18 }, 12, Palette::muted, true, juce::Justification::centredLeft);
                    text (g, "Hardware keyboard", { 28, 198, 300, 18 }, 12, Palette::muted, true, juce::Justification::centredLeft);
                }
                else if (panel == Panel::channel)
                {
                    const auto heading = controller.isControllerTrack (selectedChannel) ? "MIDI CC and loop" : "MIDI note and loop";
                    text (g, heading, { 28, 64, 160, 24 }, 16, Palette::channel (selectedChannel, controller.drumColors), true, juce::Justification::centredLeft);
                }
                else if (panel == Panel::help)
                {
                    const std::array<juce::String, 5> lines {
                        "Hold a step to select it, then drag to move it.",
                        "Drag across the grid to paint. Drag up or down to edit a value.",
                        "Turn Select off to move steps. Turn Copy on to duplicate them.",
                        "Drag Velocity or Chance up or down to adjust selected steps.",
                        "Hold the track power button to solo." };
                    for (int i = 0; i < static_cast<int> (lines.size()); ++i)
                        text (g, lines[static_cast<size_t> (i)], { 20, 100.0f + static_cast<float> (i) * 38, static_cast<float> (getWidth() - 284), 34 }, labelFontSize, Palette::text, false, juce::Justification::centredLeft);
                }
            }
            return;
        }
        const auto headerTop = Palette::raised.interpolatedWith (Palette::info, 0.14f).interpolatedWith (Palette::app, 0.66f);
        const auto headerBottom = Palette::shell.interpolatedWith (Palette::app, 0.66f);
        const auto paintBar = [&] (juce::Rectangle<float> bounds)
        {
            g.setGradientFill (juce::ColourGradient (headerTop, bounds.getTopLeft(), headerBottom, bounds.getBottomRight(), false));
            g.fillRect (bounds);
        };
        paintBar (getLocalBounds().withHeight (Layout::headerHeight).toFloat());
        if (layout.hasFooter())
            paintBar (getLocalBounds().withTrimmedTop (getHeight() - Layout::footerHeight).toFloat());
        const auto toolbarCaption = [&] (const juce::String& label, juce::Rectangle<int> bounds)
        {
            text (g, label, bounds.withY (steps.getY()).withHeight (18).toFloat(),
                  steps.captionFontSize, Palette::muted, true, juce::Justification::centredLeft);
        };
        toolbarCaption ("Mode", velocityLayer.getBounds().getUnion (selectMode.getBounds()));
        toolbarCaption ("Undo", undoButton.getBounds().getUnion (redoButton.getBounds()));
        toolbarCaption ("Generate", generate.getBounds().withRight ((layout.standalone ? jamButton : showPads).getX()));
        if (layout.standalone)
            toolbarCaption ("Capture", jamButton.getBounds());
        toolbarCaption ("Pads", showPads.getBounds());
        toolbarCaption ("Mutes", muteModeButton.getBounds());
        toolbarCaption ("Record", record.getBounds());
        toolbarCaption ("Shift", left.getBounds().getUnion (right.getBounds()));
        toolbarCaption ("Clear", clear.getBounds());
        toolbarCaption ("Grid Division", rate.getBounds());
        g.setColour (Palette::border.withAlpha (0.5f));
        g.drawHorizontalLine (Layout::headerHeight, 0, static_cast<float> (getWidth()));
        g.drawHorizontalLine (static_cast<int> (layout.gridY()), 0, static_cast<float> (getWidth()));
        const auto patternLines = patterns.front().getBounds().getUnion (patterns.back().getBounds());
        const auto groupY = static_cast<float> (patternLines.getY()) + 0.5f;
        const auto groupHeight = static_cast<float> (patternLines.getHeight()) - 1.0f;
        paintControlGroup (g, { static_cast<float> (swing.getX() - 8), groupY, static_cast<float> (subdivision.getRight() - swing.getX() + 16), groupHeight }, "Swing");
        paintControlGroup (g, { static_cast<float> (velocityHumanize.getX() - 8), groupY, static_cast<float> (timingHumanize.getRight() - velocityHumanize.getX() + 16), groupHeight }, "Humanize");
        // Paint in the parent so the halo can extend beyond the button's clip bounds.
        const auto paintPatternGlow = [this, &g] (const juce::TextButton& button, bool copyDestinationHovered = false)
        {
            if (!button.isVisible() || !(button.getToggleState() || copyDestinationHovered))
                return;
            const auto bounds = button.getBounds().toFloat().reduced (0.5f);
            if (!g.clipRegionIntersects (bounds.expanded (static_cast<float> (patternGlowExtent)).getSmallestIntegerContainer()))
                return;
            const auto colour = copyDestinationHovered ? Palette::accent.brighter (0.18f) : Palette::accent;
            patternGlow.setColor (colour.withAlpha ((copyDestinationHovered ? 0.50f : 0.8f) * button.getAlpha()), 0);
            patternGlow.setColor (colour.withAlpha (0.55f * button.getAlpha()), 1);
            juce::Path silhouette;
            silhouette.addRoundedRectangle (bounds, 4);
            patternGlow.render (g, silhouette);
        };
        for (const auto& button : patterns)
            paintPatternGlow (button, button.showsCopyDestination());
        paintPatternGlow (mutePattern);
    }
    void NativeEditor::captureFineTouch (const juce::MouseEvent& event)
    {
        auto* target = event.originalComponent;
        if (event.source.isMouse() || target == &fineTouch || fineTouch.active() || dynamic_cast<NoteInput*> (target)) return;
        if (dynamic_cast<SoundDial*> (target) || dynamic_cast<ValueControl*> (target)
            || dynamic_cast<ValueSlider*> (target) || target == &tempoButton
            || (target == &melodicView && controller.editing())
            || (target == &grid && grid.adjustingValue()))
        {
            fineTouch.owner = event.source;
            fineTouch.setVisible (true);
            fineTouch.toFront (false);
        }
    }

    void NativeEditor::mouseDrag (const juce::MouseEvent& event)
    {
        captureFineTouch (event);
    }

    void NativeEditor::mouseUp (const juce::MouseEvent& event)
    {
        if (fineTouch.owner == event.source)
        {
            fineTouch.owner.reset();
            fineTouch.setVisible (false);
        }
    }

    void NativeEditor::mouseDown (const juce::MouseEvent& event)
    {
        if (settingsView.isVisible() && footerHelp.getBounds().contains (event.getEventRelativeTo (this).getPosition()))
            return showSettingsView (false);
        if (event.originalComponent == &fineTouch) return;
        if (layout.phoneTrackControls && (event.originalComponent == this || event.originalComponent == getParentComponent()))
        {
            const auto point = event.getEventRelativeTo (this).getPosition();
            if (patternPicker.isVisible() && !patternPicker.getBounds().contains (point))
            {
                patternPicker.dismiss();
                return;
            }
            if (panel >= Panel::project && panel <= Panel::midi && !phoneMenuContains (point))
            {
                showPanel (Panel::none);
                return;
            }
        }
        captureFineTouch (event);
        controller.finishWheelEdit();
        optionTapStarted.reset();
        shiftTapStarted.reset();
        if (!scaleInspector.trackRange.isEmpty() && event.originalComponent != &scaleInspector
            && !scaleInspector.isParentOf (event.originalComponent) && !scaleInspector.isPresetMenuTarget (event.originalComponent)
            && dynamic_cast<PatternButton*> (event.originalComponent) == nullptr
            && event.originalComponent != &selectMode && dynamic_cast<NoteInput*> (event.originalComponent) == nullptr)
            setScaleRange ({});
        if (jamTarget || jamPlayback != JamPlayback::stopped || heldJamStopKey)
            globalFocusChanged (getCurrentlyFocusedComponent());
        if (projectBrowser.isVisible())
        {
            if (event.originalComponent == getParentComponent()) projectBrowser.dismiss();
            return;
        }
        if (!settingsView.isVisible() && melodicView.isVisible() && melodicView.browsing()) return;
        if (tempoOpen && event.originalComponent != this && !isParentOf (event.originalComponent))
        {
            setTempoOpen (false);
            return;
        }
        if (channelOverlay.isVisible())
        {
            const auto* clicked = event.originalComponent;
            if (scaleInspector.isPresetMenuTarget (clicked))
                return;
            const std::array<const juce::Component*, 10> settingsControls {
                &channelOverlay, &trackPlayback, &loopStart, &loopLength, &channelDirection, &channelSolo, &channelClear, &noteChooser, &scaleInspector, &selectMode
            };
            bool inside = std::ranges::any_of (settingsControls, [clicked] (const auto* control) { return control == clicked || control->isParentOf (clicked); });
            for (int track = layout.firstTrack; !inside && track <= layout.lastVisibleTrack(); ++track)
                inside = clicked == &grid.trackSettingsButton (layout.channelForTrack (track));
            if (!inside)
                showPanel (Panel::none);
        }
        if (event.originalComponent == &grid && event.mods.isLeftButtonDown() && !grid.isMuteMode())
            preview.commitPendingCycleEdit();
        if (event.originalComponent != &grid && event.originalComponent != &grid.choicePanel && !grid.choicePanel.isParentOf (event.originalComponent))
            grid.finishVelocityDrawing();
        if (settingsView.isVisible() || showingCompactPadPreview() || event.originalComponent == &stepPagerOverlay || (layout.phoneTrackControls && patternPicker.isVisible())
            || grid.handleCellPopupMouseDown (event.originalComponent)
            || !event.mods.isLeftButtonDown() || controller.selected.none()
            || discardChanges.isVisible())
            return;
        // Child listeners receive clicks on nested labels and editors too.
        // Keep selection available to every control that can act on it.
        for (auto* component = event.originalComponent; component != nullptr && component != this && isParentOf (component); component = component->getParentComponent())
            if (component == &grid || (component == &gridViewport && gridViewport.hasZoomCanvas())
                || component == &stepPager || dynamic_cast<juce::Button*> (component) != nullptr
                || dynamic_cast<ValueControl*> (component) != nullptr
                || dynamic_cast<CycleEditor*> (component) != nullptr
                || dynamic_cast<juce::TextEditor*> (component) != nullptr
                || dynamic_cast<juce::Slider*> (component) != nullptr
                || dynamic_cast<juce::ComboBox*> (component) != nullptr
                || dynamic_cast<juce::ScrollBar*> (component) != nullptr
                || component->getWantsKeyboardFocus())
                return;
        controller.commit();
        controller.selected.reset();
        controller.notify();
    }
    NativeEditor::DivisionInput::DivisionInput()
    {
        setAlwaysOnTop (true);
        addAndMakeVisible (field);
        addAndMakeVisible (apply);
        addAndMakeVisible (cancel);
        field.setTitle ("Custom grid division");
        field.setJustification (juce::Justification::centred);
        field.setFont (font (22, true));
        field.setColour (juce::TextEditor::backgroundColourId, Palette::surface);
        field.setColour (juce::TextEditor::textColourId, Palette::text);
        field.setColour (juce::TextEditor::focusedOutlineColourId, Palette::accent);
        field.setTextToShowWhenEmpty ("5/32", Palette::muted);
        field.onTextChange = [this]
        {
            apply.setEnabled (Constants::fractionBeats (field.getText().trim().toStdString()) > 0);
        };
        apply.onClick = field.onReturnKey = [this]
        {
            const auto value = field.getText().trim().toStdString();
            if (Constants::fractionBeats (value) <= 0) return;
            auto commit = std::move (accept);
            close();
            if (commit) commit (value);
        };
        cancel.onClick = field.onEscapeKey = [this] { close(); };
    }

    void NativeEditor::DivisionInput::open (juce::Component& root, const juce::String& value, std::function<void (std::string)> commit)
    {
        accept = std::move (commit);
        setBounds (root.getLocalBounds());
        panel = getLocalBounds().withSizeKeepingCentre (std::min (340, getWidth() - 12), 178);
        panel.setY (std::max (0, (getHeight() - panel.getHeight()) / 4));
        auto body = panel.reduced (14);
        body.removeFromTop (56);
        field.setBounds (body.removeFromTop (44));
        auto buttons = body.removeFromBottom (42);
        cancel.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2).withTrimmedRight (4));
        apply.setBounds (buttons.withTrimmedLeft (4));
        field.setText (value, false);
        field.onTextChange();
        root.addAndMakeVisible (*this);
        toFront (false);
        field.grabKeyboardFocus();
        field.selectAll();
    }

    void NativeEditor::DivisionInput::paint (juce::Graphics& g)
    {
        g.fillAll (juce::Colours::black.withAlpha (0.52f));
        g.setColour (Palette::surface);
        g.fillRoundedRectangle (panel.toFloat(), 9);
        auto header = panel.reduced (10).toFloat();
        text (g, "Custom Grid Division", header.removeFromTop (27), 19, Palette::text, true);
        text (g, "Enter a fraction from 1/1024 to 4/1", header.removeFromTop (23), 15, Palette::muted);
    }

    void NativeEditor::DivisionInput::mouseDown (const juce::MouseEvent& e)
    {
        if (!panel.contains (e.getPosition())) close();
    }

    void NativeEditor::DivisionInput::close()
    {
        accept = {};
        if (auto* parent = getParentComponent()) parent->removeChildComponent (this);
    }

    void NativeEditor::rateMenu (ChoiceList& list, juce::Rectangle<int> face)
    {
        const int source = controller.source();
        if (source < 0) return;
        const auto epoch = controller.processor.getUiBridge().getDocumentEpoch();
        const auto previous = controller.state.playback.sourceSettings[static_cast<size_t> (source)].rate;
        const auto change = [this, source, epoch, previous] (const std::string& value)
        {
            if (source != controller.source() || epoch != controller.processor.getUiBridge().getDocumentEpoch()
                || controller.state.playback.sourceSettings[static_cast<size_t> (source)].rate != previous || previous == value) return;
            controller.begin ("Change rate", "rate");
            controller.command ("source_rate", { source + 1, value });
            controller.commit();
        };
        juce::StringArray names;
        for (const auto& name : rateNames) names.add (name);
        const auto& rates = Constants::rates;
        const int selected = static_cast<int> (std::find (rates.begin(), rates.end(), previous) - rates.begin());
        names.add (juce::String::fromUTF8 ("Custom…"));
        list.open (std::move (names), selected, [this, change, previous] (int index)
        {
            if (index == static_cast<int> (Constants::rates.size()))
                divisionInput.open (*getTopLevelComponent(), Constants::fractionBeats (previous) > 0 ? juce::String (previous) : juce::String(), change);
            else
                change (std::string (Constants::rates[static_cast<size_t> (index)]));
        }, face);
    }
    void NativeEditor::showDesktopRandomizer (bool visible)
    {
        randomPanel.cancelGesture();
        controller.commit();
        grid.cancelGesture();
        layout.randomVisible = visible;
        generate.setToggleState (visible, juce::dontSendNotification);
        if (visible)
        {
            noteChooser.dismiss();
            showPads.setToggleState (false, juce::dontSendNotification);
            randomPanel.generatePattern();
        }
        sync();
        if (isShowing())
            grabKeyboardFocus();
        repaint();
    }
    bool NativeEditor::textFocused() const { return dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr; }
    void NativeEditor::showProjectBrowser (juce::File root, juce::File current, std::optional<ProjectBrowser::Details> details,
                                          ProjectBrowser::ListProjects list, ProjectBrowser::Submit submit,
                                          std::function<void()> importExternal, bool confirmOpen, ProjectBrowser::ReadDetails readDetails,
                                          juce::File lastFolder, ProjectBrowser::StorageLocations locations)
    {
        cancelCompactGestures();
        setTempoOpen (false);
        noteChooser.dismiss();
        if (patternPicker.isVisible())
            patternPicker.dismiss();
        juce::PopupMenu::dismissAllActiveMenus();
        projectBrowser.open (std::move (root), std::move (current), std::move (details),
                             std::move (list), std::move (submit), std::move (importExternal), confirmOpen, std::move (readDetails),
                             std::move (lastFolder), std::move (locations));
        if (layout.compact)
            resized();
        repaint();
    }

    void NativeEditor::confirmDiscardingChanges (std::function<void()> proceed)
    {
        cancelCompactGestures();
        noteChooser.dismiss();
        discardEpoch = controller.processor.getUiBridge().getDocumentEpoch();
        discardChanges.open (controller.processor.getProjectName(), std::move (proceed));
        if (layout.compact)
            resized();
        repaint();
    }
    bool NativeEditor::keyPressed (const juce::KeyPress& key)
    {
        if (colorSchemes.isVisible()) return colorSchemes.keyPressed (key);
        optionTapStarted.reset();
        shiftTapStarted.reset();
        if (handleJamStopKey (key))
            return true;
        if (grid.choicePanel.isVisible())
            return grid.choicePanel.keyPressed (key);
        if (!settingsView.isVisible() && melodicView.isVisible() && melodicView.browsing())
            return melodicView.keyPressed (key);
        if (projectBrowser.isVisible())
            return projectBrowser.keyPressed (key);
        if (patternPicker.isVisible())
            return patternPicker.keyPressed (key);
        if (discardChanges.isVisible())
            return discardChanges.keyPressed (key);
        if (textFocused())
            return false;
        if (layout.standalone && layout.hasFooter() && !tempoOpen && !key.getModifiers().isAnyModifierKeyDown()
            && key.getKeyCode() >= '1' && key.getKeyCode() <= '4')
        {
            int shortcut = '1';
            for (auto* button : viewButtons)
                if (button->isVisible() && key.isKeyCode (shortcut++))
                {
                    button->onClick();
                    return true;
                }
        }
        if (settingsView.isVisible())
        {
            if (key == juce::KeyPress::escapeKey)
                showSettingsView (false);
            else if (layout.standalone && key == juce::KeyPress::spaceKey)
                controller.command ("standalone_transport_playing", { !controller.processor.isStandaloneTransportPlaying() });
            else
                return false;
            return true;
        }
        if (key.getModifiers().isCommandDown() && key.isKeyCode ('Z'))
        {
            if (grid.isMuteMode())
                return true;
            grid.finishVelocityDrawing();
            if (key.getModifiers().isShiftDown())
                controller.redo();
            else
                controller.undo();
            return true;
        }
        if (songView.isVisible() && !(layout.standalone && key == juce::KeyPress::spaceKey))
            return songView.keyPressed (key);
        if (melodicView.isVisible() && !(layout.standalone && key == juce::KeyPress::spaceKey))
            return melodicView.keyPressed (key);
        if (!scaleInspector.trackRange.isEmpty() && scaleInspector.keyPressed (key))
            return true;
        if (noteChooser.isVisible() && !(layout.standalone && key == juce::KeyPress::spaceKey))
            return noteChooser.keyPressed (key);
        if (layout.standalone && !key.getModifiers().isAnyModifierKeyDown() && (key.isKeyCode ('Z') || key.isKeyCode ('z')))
        {
            if (heldZoomShortcut)
                return true;
            if (toggleGridZoom())
            {
                heldZoomShortcut = juce::KeyPress::isKeyCurrentlyDown ('Z');
                return true;
            }
        }
        if (key.getModifiers().isCommandDown() && key.isKeyCode ('A') && grid.isVisible() && !jamTarget && !tempoOpen)
            return grid.selectAllCells();
        if (key == juce::KeyPress::escapeKey)
        {
            if (grid.isMuteMode() && grid.keyPressed (key))
                return true;
            if (stepPagerOverlay.isVisible())
            {
                setStepPagerOpen (false);
                return true;
            }
            if (gridLengthOverlay.isVisible())
            {
                setGridLengthOpen (false);
                return true;
            }
            if (preview.openStepPopup() != nullptr)
            {
                preview.closeStepPopup();
                return true;
            }
            if (tempoOpen)
            {
                setTempoOpen (false);
                return true;
            }
            if (showingPhoneChannelSettings())
            {
                showPanel (Panel::none);
                return true;
            }
            if (controller.exitSolo())
                return true;
            const bool exitZen = zenMode && zenModeChanged;
            const bool closeCompactPanel = layout.compact && panel != Panel::none;
            const bool handled = exitZen || closeCompactPanel || layout.randomVisible
                || controller.selected.any() || controller.selectHeld || controller.selectLatched || controller.copySource >= 0
                || grid.hasActiveGesture() || controller.editing();
            if (!handled)
                return false;
            if (exitZen)
                zenModeChanged (false);
            if (layout.compact)
                closePanel.onClick();
            controller.selected.reset();
            grid.copySelection = false;
            controller.copySource = -1;
            controller.cancelSelect();
            if (layout.randomVisible)
                showDesktopRandomizer (false);
            grid.cancelGesture();
            return true;
        }
        if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        {
            if (!grid.isMuteMode())
                controller.deleteSelection();
            return true;
        }
        if (key == juce::KeyPress::spaceKey && layout.standalone)
        {
            controller.command ("standalone_transport_playing", { !controller.processor.isStandaloneTransportPlaying() });
            return true;
        }
        if (layout.standalone && !key.getModifiers().isCommandDown())
        {
            const auto character = juce::CharacterFunctions::toUpperCase (key.getTextCharacter());
            if (!layout.usesTouchInspector() && !tempoOpen && record.isEnabled() && !key.getModifiers().isAnyModifierKeyDown()
                && (character == 'R' || key.isKeyCode ('R') || key.isKeyCode ('r')))
            {
                if (!heldRecordShortcut)
                {
                    heldRecordShortcut = juce::KeyPress::isKeyCurrentlyDown ('R');
                    record.onClick();
                }
                return true;
            }
            const int index = padShortcutKeys.indexOfChar (character);
            if (juce::isPositiveAndBelow (index, layout.channels))
            {
                if (!heldPads.test (static_cast<size_t> (index)))
                {
                    heldPads.set (static_cast<size_t> (index));
                    triggerPad (index);
                }
                return true;
            }
        }
        return grid.isVisible() && hasKeyboardFocus (false) && grid.keyPressed (key);
    }
    bool NativeEditor::keyStateChanged (bool down)
    {
        if (!down)
        {
            if (heldRecordShortcut && !juce::KeyPress::isKeyCurrentlyDown ('R'))
                heldRecordShortcut = false;
            if (heldZoomShortcut && !juce::KeyPress::isKeyCurrentlyDown ('Z'))
                heldZoomShortcut = false;
            if (heldJamStopKey && !juce::KeyPress::isKeyCurrentlyDown (*heldJamStopKey))
            {
                heldJamStopKey.reset();
                globalFocusChanged (getCurrentlyFocusedComponent());
            }
            if (layout.standalone && heldPads.any())
                for (int i = 0; i < padShortcutKeys.length(); ++i)
                    if (heldPads.test (static_cast<size_t> (i)) && !juce::KeyPress::isKeyCurrentlyDown (padShortcutKeys[i]))
                        heldPads.reset (static_cast<size_t> (i));
        }
        return false;
    }
    void NativeEditor::focusLost (FocusChangeType)
    {
        heldPads.reset();
        heldRecordShortcut = false;
        heldZoomShortcut = false;
        if (!hasKeyboardFocus (true))
        {
            if (layout.compact)
                cancelCompactGestures();
            controller.cancelSelect();
            grid.cancelGesture();
        }
    }
    void NativeEditor::updatePatternButtons()
    {
        if (controller.copySource < 0)
            touchCopyDestination.reset();
        const bool muted = controller.source() < 0;
        if (mutePattern.getToggleState() != muted)
            repaint (mutePattern.getBounds().expanded (patternGlowExtent));
        mutePattern.setToggleState (muted, juce::dontSendNotification);
        // Keep the armed source highlighted; pulse smoothly between 70% and full opacity.
        const auto phase = static_cast<double> (juce::Time::getMillisecondCounter() % 200u) / 200.0;
        const float copyAlpha = 0.85f + 0.15f * static_cast<float> (std::cos (juce::MathConstants<double>::twoPi * phase));
        for (int i = 0; i < 16; ++i)
        {
            auto& button = patterns[static_cast<size_t> (i)];
            button.holdEnabled = layout.touchTracks && (!layout.compact || layout.hasPatternRail());
            const bool active = controller.copySource == i || controller.source() == i;
            const bool copyDestination = controller.copySource >= 0 && controller.copySource != i;
            const bool copyDestinationChanged = std::exchange (button.copyDestination, copyDestination) != copyDestination;
            const bool confirming = touchCopyDestination == i;
            const bool confirmationChanged = std::exchange (button.confirmingCopy, confirming) != confirming;
            const float alpha = controller.copySource == i ? copyAlpha : 1.0f;
            if (copyDestinationChanged || confirmationChanged || button.getToggleState() != active || !juce::approximatelyEqual (button.getAlpha(), alpha))
                repaint (button.getBounds().expanded (patternGlowExtent));
            if (confirmationChanged)
                button.repaint();
            button.setToggleState (active, juce::dontSendNotification);
            button.setAlpha (alpha);
        }
    }
    void NativeEditor::updateLayerHeading()
    {
        const auto layer = visibleGridLayer (grid.displayLayer());
        preview.setDisplayedLayer (layer);
        layerHint.setVisible (!layout.compact && overviewLayer (layer));
        layerHint.setText (overviewLayer (layer) ? juce::String (layer == Layer::nudge ? "Nudge" : "Split") + " / overview" : juce::String(), juce::dontSendNotification);
        const bool selecting = grid.isSelectMode() || controller.selected.any();
        const bool touch = layout.usesTouchInspector();
        const char* selectTip = touch
            ? (layout.compactOnPhone
                ? "Tap a step or drag across steps to select. Use Copy in the inspector to duplicate by dragging."
                : "Tap a step or drag across steps to select. Hold Select and drag selected steps to duplicate them.")
            : controller.keyboardModifiersEnabled
                ? "Click a step or drag across steps to select. Drag selected steps to move them. Shift-drag to copy. Hold Option to edit Chance. Use the inspector to edit the selection."
                : layout.compact
                    ? "Click a step or drag across steps to select. Drag selected steps to move them. Turn on Copy and drag to duplicate. Use the inspector to edit the selection."
                    : "Click a step or drag across steps to select. Drag selected steps to move them. Use the inspector to edit the selection.";
        if (grid.isMuteMode())
            grid.setTooltip ("Click an active step to mute or unmute it. Drag from an active step to apply the same change to a group.");
        else if (gridViewport.isZoomed() && !grid.isSelectMode())
            grid.setTooltip (layer == Layer::velocity
                ? "Drag a step edge or split divider for a velocity line. Double-click or double-tap it to draw freehand."
                : "Drag a split vertically to adjust its probability.");
        else
            grid.setTooltip (selecting ? selectTip : "Drag an active step edge for a velocity line. Double-click or double-tap the edge to draw velocity.");
        if (!touch && !grid.isMuteMode())
            grid.setTooltip (grid.getTooltip() + (grid.layout.maxFirstTrack() > 0
                ? " Scroll to move through tracks. Hold Shift or Command while scrolling to edit a hit."
                : " Scroll over a hit to adjust its value or over the cycle strip to change length."));
        selectMode.setTooltip (layout.compactOnPhone ? "Tap to toggle Select. Hold while tapping steps to extend selection. With Select active, hold track power to change solo."
                                     : touch ? "Tap to toggle Select. Hold while tapping a step or a track's Solo or power button to extend the selection or solo group."
                                     : selecting ? selectTip : "Hold for temporary Select");
        chanceLayer.setTooltip (layout.phoneTrackControls ? "Hold for temporary Prob"
                                : controller.keyboardModifiersEnabled ? "Hold here or hold Option for temporary Chance"
                                                                     : "Hold for temporary Chance");
        duplicate.setTooltip ("Turn on Copy, then drag selected steps to duplicate them.");
        preview.setCopyMode (grid.isCopyMode());
        const bool chance = layer == Layer::chance;
        const bool highlightSelect = gridViewport.isZoomed() ? grid.isSelectMode() : selecting;
        velocityLayer.setToggleState (!highlightSelect && layer == Layer::velocity, juce::dontSendNotification);
        chanceLayer.setToggleState (!highlightSelect && chance, juce::dontSendNotification);
        selectMode.setToggleState (highlightSelect, juce::dontSendNotification);
        // Shared seams belong to the active segment; inactive neighbors must
        // not paint over its orange edge.
        juce::TextButton& activeLayer = highlightSelect ? selectMode : chance ? chanceLayer : velocityLayer;
        if (songView.isVisible())
            activeLayer.toBehind (&songView);
        else if (!layout.compact && moduleView.isVisible())
            activeLayer.toBehind (&moduleView);
        else if (!layout.compact && melodicView.isVisible())
            activeLayer.toBehind (&melodicView);
        else if (settingsView.isVisible())
            activeLayer.toBehind (&settingsView);
        else
            activeLayer.toFront (false);
        velocityLayer.setTitle ("Velocity editing layer");
        chanceLayer.setTitle (layout.phoneTrackControls ? "Prob editing layer" : "Chance editing layer");
        const auto setShortcutHint = [this] (juce::TextButton& button, const char* hint)
        {
            const juce::String label = controller.keyboardModifiersEnabled ? hint : "";
            if (button.getProperties().set ("shortcutHint", label))
                button.repaint();
        };
        setShortcutHint (chanceLayer, "Option");
        setShortcutHint (selectMode, "Shift");
    }
    void NativeEditor::modifierKeysChanged (const juce::ModifierKeys& mods)
    {
        const bool canTap = controller.keyboardModifiersEnabled && (getPeer() == nullptr || hasKeyboardFocus (true))
            && !mods.isCtrlDown() && !mods.isCommandDown() && !mods.isAnyMouseButtonDown()
            && !isProjectDialogOpen() && !settingsView.isVisible() && !noteChooser.isVisible() && !textFocused();
        const auto tapped = [canTap] (bool down, bool& lastDown, std::optional<double>& started, bool eligible)
        {
            const bool wasDown = std::exchange (lastDown, down);
            if (!canTap || !eligible)
                started.reset();
            else if (down && !wasDown)
                started = juce::Time::getMillisecondCounterHiRes();
            else if (!down && wasDown)
            {
                const auto start = std::exchange (started, std::nullopt);
                return start && juce::Time::getMillisecondCounterHiRes() - *start < 300.0;
            }
            return false;
        };
        if (tapped (mods.isAltDown(), lastOptionDown, optionTapStarted, hasKeyboardFocus (true) && !mods.isShiftDown() && controller.layer == Layer::chance))
        {
            controller.layer = Layer::velocity;
            controller.notify();
        }
        if (tapped (mods.isShiftDown(), lastShiftDown, shiftTapStarted, !mods.isAltDown() && grid.isVisible()
                && !grid.isMuteMode() && !controller.selectHeld && (controller.selectLatched || (!gridViewport.isZoomed() && controller.selected.any()))))
            velocityLayer.onClick();
        grid.updateModifiers (mods);
        duplicate.setToggleState (grid.isCopyMode(), juce::dontSendNotification);
        updateLayerHeading();
    }
    void NativeEditor::metronomeMenu (juce::Component& anchor)
    {
        constexpr int soundId = 1, pitchId = 10, volumeId = 100;
        const auto& current = controller.processor;
        juce::PopupMenu menu, pitch, volume;
        menu.setLookAndFeel (&look);
        const std::array<const char*, 3> sounds { "Classic", "Woodblock", "Claves" };
        for (int index = 0; index < static_cast<int> (sounds.size()); ++index)
            menu.addItem (soundId + index, sounds[static_cast<size_t> (index)], true, static_cast<int> (current.getMetronomeSound()) == index);
        for (int offset = -1; offset <= 1; ++offset)
            pitch.addItem (pitchId + offset, offset < 0 ? "Low" : offset > 0 ? "High" : "Normal", true, offset == current.getMetronomePitch());
        for (const int percent : { 0, 10, 25, 50, 75, 100 })
            volume.addItem (volumeId + percent, juce::String (percent) + "%", true, percent == current.getMetronomeVolume());
        menu.addSubMenu ("Pitch", pitch);
        menu.addSubMenu ("Volume: " + juce::String (current.getMetronomeVolume()) + "%", volume);
        const auto options = editorPopupOptions (anchor);
        const juce::Component::SafePointer<NativeEditor> safe (this);
        showAnchoredPopup (menu, options, [safe] (int result)
        {
            if (safe == nullptr || result == 0)
                return;
            auto& processor = safe->controller.processor;
            if (result >= volumeId)
            {
                processor.setMetronomeVolume (result - volumeId);
                safe->uiPreferences->setValue ("metronomeVolume", processor.getMetronomeVolume());
            }
            else if (result >= pitchId - 1)
            {
                processor.setMetronomePitch (result - pitchId);
                safe->uiPreferences->setValue ("metronomePitch", processor.getMetronomePitch());
            }
            else
            {
                processor.setMetronomeSound (static_cast<PluginProcessor::MetronomeSound> (result - soundId));
                safe->uiPreferences->setValue ("metronomeSound", static_cast<int> (processor.getMetronomeSound()));
            }
            safe->uiPreferences->saveIfNeeded();
        });
    }

    void NativeEditor::setupSettingsView()
    {
        addChildComponent (settingsView);
        settingsView.setWantsKeyboardFocus (true);
        settings.setToggleable (true);
        settings.onClick = [this] { showSettingsView (!settingsView.isVisible()); };
        settingsView.visiblePads.onClick = compactPads.onClick;
        settingsView.midiThru.onClick = [this]
        {
            auto& processor = controller.processor;
            if (processor.changeMidiThru) processor.changeMidiThru (!processor.isStandaloneMidiThruEnabled());
            settingsView.syncRouting (processor);
        };
        settingsView.linkEnabled.onClick = [this]
        {
            if (auto* link = controller.processor.linkControls)
                link->enableLink (!link->status().enabled);
            settingsView.syncRouting (controller.processor);
        };
        settingsView.startStop.onClick = [this]
        {
            if (auto* link = controller.processor.linkControls)
                link->enableStartStop (!link->status().startStop);
            settingsView.syncRouting (controller.processor);
        };
        settingsView.link.onClick = [this]
        {
            if (auto& open = controller.processor.showLinkSettings) open (settingsView.link);
        };
        settingsView.reverse.onClick = trackOrder.onClick;
        settingsView.values.onClick = cellDisplay.onClick;
        settingsView.channelColors.onClick = dc.onClick;
        settingsView.tips.onClick = [this]
        {
            uiPreferences->setValue ("footerTooltips", !footerHelp.isHelpEnabled());
            uiPreferences->saveIfNeeded();
            sync();
            footerHelp.refresh();
        };
       #if JUCE_MAC
        settingsView.tall.onClick = [this] { setTallMode (!layout.tallMode); };
        settingsView.wide.onClick = [this] { setWideMode (!layout.wideMode); };
       #endif
        settingsView.zen.onClick = [this]
        {
            if (zenModeChanged) zenModeChanged (!zenMode);
            settingsView.zen.setToggleState (zenMode, juce::dontSendNotification);
        };
        settingsView.melodic.onClick = melodicButton.onClick;
        addChildComponent (colorSchemes);
        colorSchemes.open.onClick = [this]
        {
            auto menu = colorPresetFiles();
            menu.setLookAndFeel (&look);
            showAnchoredPopup (menu, editorPopupOptions (colorSchemes.open), [] (int) {}, layout.touchTracks || layout.compact);
        };
        colorSchemes.save.onClick = [this] { saveColorPreset (colorSchemes); };
        settingsView.midi.onClick = [this]
        {
            auto& processor = controller.processor;
            if (processor.standaloneMidiMenuItems)
            {
                auto menu = processor.standaloneMidiMenuItems (settingsView.midi);
                menu.setLookAndFeel (&look);
                showAnchoredPopup (menu, editorPopupOptions (settingsView.midi), [] (int) {}, layout.touchTracks);
            }
            else if (processor.showStandaloneMidiOutputMenu)
                processor.showStandaloneMidiOutputMenu (settingsView.midi);
        };
        settingsView.audio.onClick = [this]
        {
            if (controller.processor.showStandaloneAudioSettings)
                controller.processor.showStandaloneAudioSettings();
        };
        settingsView.quantize.onChange = [this] (int value)
        {
            controller.processor.setPatternRecordingQuantizeStrength (value);
            syncSettingsView();
        };
        settingsView.offset.onChange = [this] (int value)
        {
            controller.processor.setPatternRecordingOffsetMs (value);
            syncSettingsView();
        };
        settingsView.earlier.onClick = [this] { settingsView.offset.onChange (controller.processor.getPatternRecordingOffsetMs() - 1); };
        settingsView.later.onClick = [this] { settingsView.offset.onChange (controller.processor.getPatternRecordingOffsetMs() + 1); };
    }

    void NativeEditor::showSettingsView (bool open)
    {
        if (open == settingsView.isVisible()) return;
        if (open)
        {
            grid.finishVelocityDrawing();
            cancelCompactGestures();
            preview.closeStepPopup();
            noteChooser.dismiss();
            setScaleRange ({});
            syncSettingsView();
        }
        else
            settingsView.quantize.cancelGesture();
            settingsView.offset.cancelGesture();
        settingsView.setVisible (open);
        syncViewButtons();
        syncGridZoomButton();
        if (open)
        {
            syncMidiOutput();
            settingsView.toFront (true);
            if (settingsView.isShowing()) settingsView.grabKeyboardFocus();
        }
        else if (isShowing())
            grabKeyboardFocus();
    }

    void NativeEditor::syncSettingsView()
    {
        auto& view = settingsView;
        auto& processor = controller.processor;
        const auto check = [] (juce::Button& button, bool active, bool available = true)
        {
            button.setVisible (available);
            button.setToggleState (active, juce::dontSendNotification);
        };
        check (view.pinCompact, uiPreferences->getBoolValue ("alwaysShowPlugin", false),
               layout.touchTracks && processor.wrapperType == juce::AudioProcessor::wrapperType_AudioUnitv3);
        check (view.visiblePads, visiblePadsOnly);
        view.link.setVisible (layout.standalone && controller.processor.showLinkSettings);
        check (view.reverse, layout.reverseTracks);
        check (view.values, !controller.graphicalCellValues);
        check (view.channelColors, !controller.drumColors);
        check (view.tips, footerHelp.isHelpEnabled(), !layout.touchTracks);
       #if JUCE_MAC
        check (view.tall, layout.tallMode, tallModeAvailable());
        check (view.wide, layout.wideMode, windowModesAvailable());
       #else
        view.tall.setVisible (false);
        view.wide.setVisible (false);
       #endif
       #if JUCE_IOS
        view.zen.setVisible (false);
       #else
        check (view.zen, zenMode, layout.standalone && zenModeChanged);
       #endif
        view.melodic.setVisible (processor.hasSoundOutput() && !melodicToggle.isVisible());
        const bool inlineRouting = layout.standalone && processor.chooseMidiDestination && processor.changeMidiThru;
        view.showRouting (inlineRouting, inlineRouting && processor.linkControls != nullptr);
        if (inlineRouting) view.syncRouting (processor);
        view.midi.setVisible (!inlineRouting && layout.standalone && (processor.standaloneMidiMenuItems || processor.showStandaloneMidiOutputMenu));
        view.audio.setVisible (layout.standalone && processor.showStandaloneAudioSettings);
        view.quantize.setValue (processor.getPatternRecordingQuantizeStrength());
        const int offset = processor.getPatternRecordingOffsetMs();
        view.offset.setValue (offset);
        view.earlier.setEnabled (offset > view.offset.minimum);
        view.later.setEnabled (offset < view.offset.maximum);
        view.layoutSections();
    }

    void NativeEditor::updateSwingScale()
    {
        const bool mpc = uiPreferences->getBoolValue ("mpcSwingScale", false);
        swing.maximum = mpc ? 100 : maxFeelPercent;
        swing.displayScale = mpc ? 0.25 : 1.0;
        swing.displayOffset = mpc ? 50.0 : 0.0;
        swing.displayDecimalPlaces = mpc ? 2 : 0;
        swing.repaint();
        if (auto* handler = swing.getAccessibilityHandler())
            handler->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
    }

    void NativeEditor::swingMenu()
    {
        const bool mpc = uiPreferences->getBoolValue ("mpcSwingScale", false);
        juce::PopupMenu menu;
        menu.setLookAndFeel (&look);
        menu.addItem (1, "Regular", true, !mpc);
        menu.addItem (2, "MPC", true, mpc);
        const auto options = editorPopupOptions (swing);
        const juce::Component::SafePointer<NativeEditor> safe (this);
        menu.showMenuAsync (options, [safe] (int result)
        {
            if (safe == nullptr || result == 0)
                return;
            safe->uiPreferences->setValue ("mpcSwingScale", result == 2);
            safe->uiPreferences->saveIfNeeded();
            safe->updateSwingScale();
        });
    }

    void NativeEditor::recordingMenu()
    {
        juce::PopupMenu menu;
        menu.setLookAndFeel (&look);
        addRecordingSettings (menu);
        showAnchoredPopup (menu, editorPopupOptions (recordOptions), [] (int) {}, layout.phoneTrackControls);
    }

    juce::PopupMenu NativeEditor::colorPresetFiles()
    {
        const juce::Component::SafePointer<NativeEditor> safe (this);
       #if JUCE_IOS
        const auto storage = controller.processor.getIOSProjectLibrary();
        const bool cloudAvailable = storage->hasCloudScales();
        const auto files = [&] (bool cloud) { return storage->colorFiles (cloud); };
       #else
       #if JUCE_MAC
        const auto cloudRoot = MacProjectFiles::iCloudColorsDirectory();
       #else
        const juce::File cloudRoot;
       #endif
        const bool cloudAvailable = cloudRoot != juce::File();
        const auto files = [&] (bool cloud) { return ColorPresetLibrary (cloud ? cloudRoot : ColorPresetLibrary::defaultDirectory()).files(); };
       #endif
        juce::PopupMenu open;
        for (const bool cloud : { false, true })
        {
            if (cloud && !cloudAvailable)
                continue;
            open.addSectionHeader (cloud ? "iCloud Drive" : "On This Device");
            const auto schemes = files (cloud);
            if (schemes.isEmpty())
                open.addItem (1, "No saved color schemes", false);
            for (const auto& scheme : schemes)
                open.addItem (scheme.getFileNameWithoutExtension(), [safe, scheme]
                {
                    if (safe != nullptr)
                        safe->openColorPreset (scheme);
                });
        }
        return open;
    }

    void NativeEditor::openColorPreset (const juce::File& file)
    {
        const juce::Component::SafePointer<NativeEditor> safe (this);
        const auto request = ++colorPresetRequest;
        auto done = [safe, request] (juce::Result result, const ColorPreset& colors)
        {
            if (safe == nullptr || safe->colorPresetRequest != request)
                return;
            if (result.failed())
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Colors", result.getErrorMessage(), {}, safe.getComponent());
                return;
            }
            safe->trackColourPopup.reset();
            safe->trackColourContent.reset();
            safe->finishThemeGesture();
            safe->editTheme ({ colors.blue, colors.accents, { colors.backgroundBrightness, colors.backgroundTint },
                               colors.textBrightness, colors.tracks });
            safe->colorSchemes.prepare (safe->cloudColorsAvailable());
            safe->colorSchemes.update ("Colors loaded");
        };
       #if JUCE_IOS
        controller.processor.getIOSProjectLibrary()->openColors (file, std::move (done));
       #else
       #if JUCE_MAC
        const bool cloud = file.getParentDirectory() == MacProjectFiles::iCloudColorsDirectory();
       #else
        const bool cloud = false;
       #endif
        juce::Thread::launch ([file, cloud, done]
        {
            ColorPreset colors;
            const auto result = ColorPresetLibrary (file.getParentDirectory(), cloud).open (file, colors);
            juce::MessageManager::callAsync ([done, result, colors] { done (result, colors); });
        });
       #endif
    }

    bool NativeEditor::cloudColorsAvailable() const
    {
       #if JUCE_IOS
        return controller.processor.getIOSProjectLibrary()->hasCloudScales();
       #elif JUCE_MAC
        return MacProjectFiles::iCloudColorsDirectory() != juce::File();
       #else
        return false;
       #endif
    }

    void NativeEditor::saveColorPreset (ColorSchemeControls& form)
    {
        const auto name = form.name.getText().trim();
        if (form.saving || name.isEmpty()) return;
        const bool cloud = form.cloud.getToggleState();
        const auto theme = currentTheme();
        const ColorPreset colors { theme.blue, theme.colours, theme.backdrop.brightness, theme.backdrop.tint, theme.textBrightness, theme.tracks };
        form.saving = true;
        form.update ("Saving...");
        const juce::Component::SafePointer<ColorSchemeControls> safe (&form);
        const auto done = [safe] (juce::Result result)
        {
            if (safe == nullptr) return;
            safe->saving = false;
            if (result.wasOk()) safe->name.setText ({}, false);
            safe->update (result.wasOk() ? juce::String ("Colors saved") : result.getErrorMessage());
        };
       #if JUCE_IOS
        controller.processor.getIOSProjectLibrary()->saveColors (cloud, name, colors, done);
       #else
        auto directory = ColorPresetLibrary::defaultDirectory();
       #if JUCE_MAC
        if (cloud)
            directory = MacProjectFiles::iCloudColorsDirectory();
       #else
        juce::ignoreUnused (cloud);
       #endif
        if (directory == juce::File())
        {
            done (juce::Result::fail ("The iCloud Colors folder is unavailable."));
            return;
        }
        juce::Thread::launch ([directory, name, colors, cloud, done]
        {
            const auto result = ColorPresetLibrary (directory, cloud).saveAs (name, colors);
            juce::MessageManager::callAsync ([done, result] { done (result); });
        });
       #endif
    }

    void NativeEditor::addRecordingSettings (juce::PopupMenu& menu)
    {
        struct Strength final : juce::PopupMenu::CustomComponent
        {
            ValueControl value;
            Strength() : CustomComponent (false)
            {
                addAndMakeVisible (value);
                value.setTitle ("Recording Quantize");
                value.minimum = 0;
                value.maximum = value.resetValue = 100;
                value.format = [] (int v) { return juce::String (v) + "%"; };
            }
            void resized() override { value.setBounds (getLocalBounds().reduced (6, 2)); }
            void getIdealSize (int& w, int& h) override { w = 240; h = 56; }
        };
        juce::PopupMenu offsets;
        const juce::Component::SafePointer<NativeEditor> safe (this);
        auto strength = std::make_unique<Strength>();
        strength->value.setValue (controller.processor.getPatternRecordingQuantizeStrength());
        strength->value.onChange = [safe] (int value)
        {
            if (safe != nullptr) safe->controller.processor.setPatternRecordingQuantizeStrength (value);
        };
        menu.addSectionHeader ("Record Quantize");
        menu.addCustomItem (1, std::move (strength));
        offsets.addSectionHeader ("Negative advances, positive delays");
        const auto offset = controller.processor.getPatternRecordingOffsetMs();
        for (const int value : { -100, -50, -25, -20, -15, -10, -5, -2, -1, 0, 1, 2, 5, 10, 15, 20, 25, 50, 100 })
            offsets.addItem ((value > 0 ? "+" : "") + juce::String (value) + " ms", true, offset == value, [safe, value]
            {
                if (safe != nullptr)
                    safe->controller.processor.setPatternRecordingOffsetMs (value);
            });
        menu.addSubMenu ("Recording Offset (" + juce::String (offset) + " ms)", offsets);
    }

    void NativeEditor::changeListenerCallback (juce::ChangeBroadcaster*)
    {
        look.refreshPalette();
        trackScroll.setColour (juce::ScrollBar::thumbColourId, Palette::white.withAlpha (0.10f));
        footerHelp.refreshInk();
        steps.captionColour = Palette::muted;
        layerHint.setColour (juce::Label::textColourId, Palette::accent);
        tempoFader.setColour (juce::Slider::trackColourId, Palette::accent);
        tempoFader.setColour (juce::Slider::thumbColourId, Palette::text);
        const bool blue = Palette::blueAccentSelected();
        compactAccent.setButtonText (Palette::accentOverride (blue) ? (blue ? "Accent: H" : "Accent: K")
                                                                   : (blue ? "Accent: Blue" : "Accent: Orange"));
        grid.refreshAccent();
        if (stepPager.isVisible())
            stepPager.sync (layout, followStepPages, loopedStepPages.has_value());
        preview.sync();
        randomPanel.sync();
        syncRecordingPads();
        if (noteChooser.isVisible())
            syncNoteChooserControls();
        sendLookAndFeelChange();
        repaint();
    }
    void NativeEditor::triggerPad (int channel, int velocity, std::optional<juce::Time> touchTime)
    {
        auto timestampMs = juce::Time::getMillisecondCounterHiRes();
        if (touchTime)
        {
            // JUCE dispatches each finger in the same iOS touch event separately.
            if (!lastPadTouch || lastPadTouch->first != *touchTime)
                lastPadTouch.emplace (*touchTime, timestampMs);
            timestampMs = lastPadTouch->second;
        }
        if (controller.processor.triggerTrackFromUi (channel, velocity, timestampMs) && recordingStrip.isVisible()
            && juce::isPositiveAndBelow (channel, layout.channels))
            recordingPads[static_cast<size_t> (channel)].flash (velocity, timestampMs);
    }

    void NativeEditor::parentHierarchyChanged()
    {
        if (layout.standalone)
            globalFocusChanged (getCurrentlyFocusedComponent());
    }

    void NativeEditor::globalFocusChanged (juce::Component* focused)
    {
        // A focused control can consume these keys before they bubble to the editor.
        juce::Component* target = nullptr;
        // JUCE targets the top-level peer when no child has keyboard focus.
        const bool transport = layout.standalone && isTimerRunning()
            && (focused == nullptr || focused->isParentOf (this) || isParentOf (focused));
        const bool jamKeys = jamTarget || jamPlayback != JamPlayback::stopped || heldJamStopKey;
        if (jamKeys || transport)
        {
            auto* root = getTopLevelComponent();
            auto* recipient = focused != nullptr ? focused : root;
            if (recipient->getTopLevelComponent() == root)
            {
                // JUCE sends keys to a blocking popup even when focus stays in the editor.
                if (recipient->isCurrentlyBlockedByAnotherModalComponent())
                    target = jamKeys ? getCurrentlyModalComponent() : nullptr;
                else if (recipient != this)
                    target = recipient;
            }
        }
        if (jamKeyComponent != target)
        {
            if (jamKeyComponent != nullptr)
            {
                jamKeyComponent->removeKeyListener (this);
                if (restoreJamTextInput)
                    static_cast<juce::TextEditor*> (jamKeyComponent.getComponent())->setReadOnly (false);
            }
            restoreJamTextInput = false;
            jamKeyComponent = target;
            if (target != nullptr)
                target->addKeyListener (this);
        }
        // Native text input can consume Space before JUCE dispatches a key press.
        if (auto* field = dynamic_cast<juce::TextEditor*> (target))
        {
            if ((jamTarget || heldJamStopKey) && !field->isReadOnly())
            {
                restoreJamTextInput = true;
                field->setReadOnly (true);
            }
            else if (!jamTarget && !heldJamStopKey && std::exchange (restoreJamTextInput, false))
                field->setReadOnly (false);
        }
    }

    bool NativeEditor::keyPressed (const juce::KeyPress& key, juce::Component*)
    {
        if (handleJamStopKey (key))
            return true;
        return layout.standalone && key == juce::KeyPress::spaceKey
            && !textFocused() && !isProjectDialogOpen() && !patternPicker.isVisible()
            && !grid.choicePanel.isVisible() && !melodicView.browsing()
            && getCurrentlyModalComponent() == nullptr && keyPressed (key);
    }

    bool NativeEditor::keyStateChanged (bool down, juce::Component*)
    {
        return (jamTarget || jamPlayback != JamPlayback::stopped || heldJamStopKey) && keyStateChanged (down);
    }

    bool NativeEditor::handleJamStopKey (const juce::KeyPress& key)
    {
        const int code = key.getKeyCode();
        if (heldJamStopKey == code)
            return true;
        const bool stopKey = code == juce::KeyPress::spaceKey || code == juce::KeyPress::escapeKey || code == juce::KeyPress::stopKey;
        const bool finish = jamTarget && (stopKey || code == juce::KeyPress::returnKey);
        const bool stopPlayback = stopKey && jamPlayback != JamPlayback::stopped;
        if (!finish && !stopPlayback)
            return false;
        // A held Space must not toggle transport again after finishing or stopping Capture.
        if (juce::KeyPress::isKeyCurrentlyDown (code))
            heldJamStopKey = code;
        if (finish)
            toggleJam();
        else
            stop.onClick();
        return true;
    }

    NativeEditor::JamInputRoll::JamInputRoll (const NativeEditor& owner) : editor (owner)
    {
        setTitle ("Capture input roll");
        resetFlashes();
    }

    namespace { constexpr double jamFlashMs = 1800.0; }

    void NativeEditor::JamInputRoll::visibilityChanged()
    {
        resetFlashes();
    }

    void NativeEditor::JamInputRoll::resetFlashes()
    {
        flashes.clear();
        consumedHits = 0;
        pitchPreviewTracks.fill (-1);
        nextPitchTrack = 0;
    }

    int NativeEditor::JamInputRoll::previewTrackForPitch (int pitch)
    {
        auto& track = pitchPreviewTracks[static_cast<size_t> (pitch)];
        if (track >= 0)
            return track;
        const auto& geometry = editor.layout;
        const auto& channels = editor.controller.state.playback.channels;
        const bool mini = editor.showingCompactPadPreview();
        const int first = mini ? 0 : geometry.firstTrack;
        const int count = mini ? geometry.channels : geometry.visibleTracks();
        for (int visible = first; visible < first + count; ++visible)
        {
            const int channel = geometry.channelForTrack (visible);
            const auto& output = channels[static_cast<size_t> (channel)];
            if (!output.controller && output.note == pitch)
                return track = channel;
        }
        if (count > 0)
            track = geometry.channelForTrack (first + (nextPitchTrack++ % count));
        return track;
    }

    juce::Rectangle<float> NativeEditor::JamInputRoll::artworkForHit (int track, float progress) const
    {
        const auto& geometry = editor.layout;
        const bool mini = editor.showingCompactPadPreview();
        if (!juce::isPositiveAndBelow (track, geometry.channels) || (!mini && !geometry.channelVisible (track)))
            return {};
        const int columns = mini ? geometry.steps : geometry.visibleSteps();
        if (columns <= 0)
            return {};
        const Location firstCell { track, mini ? 0 : geometry.firstStep };
        const auto tracks = Layout::padPreviewTracks (getLocalBounds().toFloat());
        const auto start = mini ? geometry.padPreviewCellArtwork (tracks, firstCell) : geometry.cellArtwork (geometry.cell (firstCell));
        const auto stepWidth = mini ? tracks.getWidth() / static_cast<float> (columns) : geometry.cellWidth();
        return start.translated (progress * static_cast<float> (columns - 1) * stepWidth, 0.0f);
    }

    void NativeEditor::JamInputRoll::updateFlashes()
    {
        const auto hits = editor.controller.processor.getJamHitsForUi();
        if (hits.size() < consumedHits)
        {
            resetFlashes();
            repaint();
        }
        if (consumedHits == 0 && !hits.empty())
            repaint(); // Remove the waiting message.
        const auto now = juce::Time::getMillisecondCounterHiRes();
        for (const auto& hit : hits.subspan (consumedHits))
        {
            const int track = juce::isPositiveAndBelow (hit.pitch, static_cast<int> (pitchPreviewTracks.size()))
                ? previewTrackForPitch (hit.pitch) : hit.track;
            if (juce::isPositiveAndBelow (track, Constants::maxChannels) && now - hit.timestampMs < jamFlashMs)
                flashes.push_back ({ track, hit.velocity, now, {} });
        }
        consumedHits = hits.size();
        for (auto& flash : flashes)
        {
            const auto progress = static_cast<float> (juce::jmin (1.0, (now - flash.startedMs) / jamFlashMs));
            const auto previous = flash.artwork;
            flash.artwork = progress < 1.0f ? artworkForHit (flash.track, progress) : juce::Rectangle<float>();
            const float fade = juce::jmin (1.0f, (1.0f - progress) / 0.68f);
            flash.strength = fade * juce::jmap (static_cast<float> (flash.velocity), 1.0f, 127.0f, 0.52f, 0.96f);
            const auto dirty = previous.getUnion (flash.artwork);
            if (!dirty.isEmpty())
                repaint (dirty.expanded (2.0f).getSmallestIntegerContainer());
        }
        std::erase_if (flashes, [now] (const Flash& flash) { return now - flash.startedMs >= jamFlashMs; });
    }

    bool NativeEditor::JamInputRoll::hitTest (int x, int)
    {
        const auto& geometry = editor.layout;
        return !editor.showingCompactPadPreview() && x >= geometry.gridLeft() && x < geometry.gridLeft() + geometry.gridWidth();
    }

    void NativeEditor::JamInputRoll::paint (juce::Graphics& g)
    {
        const auto& geometry = editor.layout;
        const auto& state = editor.controller;
        const bool mini = editor.showingCompactPadPreview();
        const int firstTrack = mini ? 0 : geometry.firstTrack;
        const int lastTrack = mini ? geometry.channels - 1 : geometry.lastVisibleTrack();
        const int firstStep = mini ? 0 : geometry.firstStep;
        const int stepCount = mini ? geometry.steps : geometry.visibleSteps();
        if (lastTrack < firstTrack || stepCount <= 0)
            return;

        const int lastStep = firstStep + stepCount - 1;
        const auto tracks = mini ? Layout::padPreviewTracks (getLocalBounds().toFloat())
                                 : geometry.cell ({ geometry.channelForTrack (firstTrack), firstStep })
                                       .getUnion (geometry.cell ({ geometry.channelForTrack (lastTrack), lastStep }));
        if (tracks.isEmpty())
            return;
        const auto cellArtwork = [&] (Location p)
        {
            return mini ? geometry.padPreviewCellArtwork (tracks, p) : geometry.cellArtwork (geometry.cell (p));
        };
        const float radius = mini ? 1.0f : 5.0f;
        const auto backdrop = gridBackdropColour();
        juce::Path clip;
        clip.addRectangle (tracks);
        g.reduceClipRegion (clip);
        g.setColour (backdrop);
        g.fillRect (tracks);
        for (int track = firstTrack; track <= lastTrack; ++track)
        {
            const int channel = geometry.channelForTrack (track);
            const auto band = cellArtwork ({ channel, firstStep }).getUnion (cellArtwork ({ channel, lastStep }));
            g.setColour (Palette::channel (channel, state.drumColors).withAlpha (0.055f));
            g.fillRoundedRectangle (band, radius);
        }

        if (consumedHits == 0)
        {
            text (g, "Waiting for first hit", tracks, mini ? 12.0f : 17.0f, Palette::text.withAlpha (0.68f), true);
            return;
        }

        for (const auto& flash : flashes)
        {
            const auto step = flash.artwork;
            if (step.isEmpty() || !g.clipRegionIntersects (step.expanded (2.0f).getSmallestIntegerContainer()))
                continue;
            const auto colour = Palette::channel (flash.track, state.drumColors).brighter (0.3f);
            g.setColour (colour.withAlpha (flash.strength * 0.20f));
            g.fillRoundedRectangle (step.expanded (1.5f), radius + 1.5f);
            g.setGradientFill ({ colour.withAlpha (flash.strength * 0.45f), step.getTopLeft(),
                                 colour.withAlpha (flash.strength), step.getTopRight(), false });
            g.fillRoundedRectangle (step, radius);
        }
    }

    void NativeEditor::toggleJam()
    {
        auto& processor = controller.processor;
        const double boundary = juce::Time::getMillisecondCounterHiRes();
        if (const auto target = std::exchange (jamTarget, std::nullopt))
        {
            showPads.setToggleState (target->padsOpen, juce::dontSendNotification);
            globalFocusChanged (getCurrentlyFocusedComponent());
            auto take = processor.finishJamCapture (boundary);
            if (take && target->source == controller.source() && target->epoch == processor.getUiBridge().getDocumentEpoch())
            {
                layout.firstStep = 0;
                if (controller.applyJamTake (*take, target->source, target->epoch))
                {
                    // Link can start playback asynchronously on the audio thread.
                    jamPlayback = JamPlayback::starting;
                    globalFocusChanged (getCurrentlyFocusedComponent());
                    if (take->droppedHits > 0)
                    {
                        const auto omittedPitches = take->droppedPitches > 0
                            ? juce::String (take->droppedPitches) + (take->droppedPitches == 1 ? " pitch exceeded the 16-track limit. "
                                                                                           : " pitches exceeded the 16-track limit. ")
                            : juce::String();
                        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Capture",
                            omittedPitches + juce::String (take->droppedHits) + (take->droppedHits == 1 ? " note-on could not fit in the pattern."
                                                                                                       : " note-ons could not fit in the pattern."));
                    }
                }
            }
            sync();
            return;
        }

        if (controller.source() < 0 || !processor.hasStandaloneTransport())
            return;
        noteChooser.dismiss();
        cancelCompactGestures();
        controller.commit();
        if (layout.compact && panel != Panel::none)
            showPanel (Panel::none);
        if (layout.randomVisible)
            showDesktopRandomizer (false);
        if (!processor.startJamCapture())
            return;
        jamPlayback = JamPlayback::stopped;
        jamTarget = JamTarget { controller.source(), processor.getUiBridge().getDocumentEpoch(), showPads.getToggleState(),
                                juce::Time::getMillisecondCounterHiRes() };
        controller.selected.reset();
        heldPads.reset();
        showPads.setToggleState (true, juce::dontSendNotification);
        if (isShowing())
            grabKeyboardFocus();
        globalFocusChanged (getCurrentlyFocusedComponent());
        sync();
    }

    void NativeEditor::cancelJam()
    {
        if (const auto target = std::exchange (jamTarget, std::nullopt))
        {
            globalFocusChanged (getCurrentlyFocusedComponent());
            controller.processor.cancelJamCapture();
            showPads.setToggleState (target->padsOpen, juce::dontSendNotification);
        }
    }

    void NativeEditor::syncJamButton()
    {
        const bool active = jamTarget.has_value();
        const bool capturing = active && controller.processor.pollJamCapture();
        jamButton.setEnabled (layout.standalone && (active || controller.source() >= 0));
        if (!layout.compact)
            jamButton.setVisible (layout.standalone);
        jamButton.setToggleState (active, juce::dontSendNotification);
        float waitPulse = 0.0f;
        if (jamTarget && !capturing)
        {
            constexpr double periodMs = 1100.0;
            const auto elapsed = juce::Time::getMillisecondCounterHiRes() - jamTarget->armedAtMs;
            waitPulse = 0.675f + 0.325f * static_cast<float> (std::cos (juce::MathConstants<double>::twoPi * elapsed / periodMs));
        }
        if (jamButton.getProperties().set ("jamWaitPulse", waitPulse))
            jamButton.repaint();
        jamButton.setTitle (capturing ? "Capture recording" : active ? "Capture waiting for first hit" : "Capture");
        jamButton.setTooltip (capturing ? "Press Capture, Space, Enter or Esc on the next downbeat to close the loop"
                                       : active ? "Play a pad, MIDI note or drum key to start"
                                                : "Stop playback and capture a new drum loop");
        finishJamButton.setVisible (layout.compactOnPhone && capturing);
        const bool hasFooter = layout.hasFooter();
        const bool showFooterPad = hasFooter && capturing;
        footerJamPad.setVisible (showFooterPad);
        footerHelp.setVisible (hasFooter && !showFooterPad && !layout.touchTracks);
    }

    void NativeEditor::chooseKit (int index)
    {
        controller.chooseKit (index);
    }

    void NativeEditor::syncRecordingPads()
    {
        const auto& playback = controller.state.playback;
        const auto end = playback.channels.begin() + layout.channels;
        const auto sound = std::find_if (playback.channels.begin(), end, [] (const auto& track) { return track.sound.enabled; });
        const bool hasKits = controller.processor.hasSoundOutput() && sound != end;
        kits.setVisible (hasKits && !layout.compactOnPhone);
        padKit.shortCaption = layout.compactOnPhone ? "Kit" : "";
        padKit.setVisible (hasKits);
        moduleView.kitGroup.setEnabled (hasKits);
        if (padKit.isVisible())
        {
            const int kit = controller.kitIndex();
            const int lastKit = controller.kitCount() - 1;
            if (juce::roundToInt (padKit.getMaximum()) != lastKit)
                padKit.setRange (0, lastKit, 1);
            if (!padKit.isMouseButtonDown()) padKit.setValue (kit, juce::dontSendNotification);
            padKit.accent = previousKit.accent = nextKit.accent = Palette::accent;
            moduleView.rackKits.setButtonText ("Kit " + padKit.formatValue (kit));
            moduleView.kitDown.accent = moduleView.kitUp.accent = Palette::accent;
            moduleView.kitDown.setEnabled (kit > 0);
            moduleView.kitUp.setEnabled (kit < lastKit);
            previousKit.setEnabled (kit > 0);
            nextKit.setEnabled (kit < lastKit);
        }
        const bool scrollPads = layout.phoneTrackControls && visiblePadsOnly && layout.maxFirstTrack() > 0;
        padsUp.setVisible (scrollPads);
        padsDown.setVisible (scrollPads);
        padsUp.setEnabled (layout.firstTrack > 0);
        padsDown.setEnabled (layout.firstTrack < layout.maxFirstTrack());
        for (int channel = 0; channel < static_cast<int> (recordingPads.size()); ++channel)
        {
            const auto index = static_cast<size_t> (channel);
            auto& pad = recordingPads[index];
            const bool visible = !visiblePadsOnly || layout.channelVisible (channel);
            const auto key = layout.standalone && channel < padShortcutKeys.length()
                ? juce::String::charToString (padShortcutKeys[channel]) : juce::String();
            const auto& track = playback.channels[index];
            const auto note = track.controller ? "CC " + juce::String (track.ccNumber)
                                             : juce::MidiMessage::getMidiNoteName (track.note, true, true, 4);
            pad.setTitle ("Trigger channel " + juce::String (channel + 1));
            pad.setVisible (visible);
            pad.setAppearance (Palette::channel (channel, controller.drumColors), key, note);
            pad.setEnabled (channel < layout.channels && playback.deviceActive && !track.controller);
            pad.positionSensitive = padVelocityMode.getToggleState();
        }
    }

    void NativeEditor::layoutRecordingPads()
    {
        const int kitSpace = padKit.isVisible() ? 140 : padsUp.isVisible() ? 104 : 0;
        const auto layoutKit = [this, kitSpace] (int x, int top, int availableHeight)
        {
            if (!padKit.isVisible()) return;
            const int height = std::min (96, availableHeight);
            padKit.setBounds (x, top + (availableHeight - height) / 2, kitSpace - 8, height);
            auto row = padKit.getLocalBounds();
            kits.setBounds (row.removeFromTop (padKit.folderHeight()).withTrimmedBottom (2));
            const int width = padKit.sampleButtonWidth();
            previousKit.setBounds (row.removeFromLeft (width));
            nextKit.setBounds (row.removeFromRight (width));
        };
        const int count = visiblePadsOnly ? layout.visibleTracks() : Constants::maxChannels;
        if (count <= 0) return;
        const int first = visiblePadsOnly ? std::min (layout.channelForTrack (layout.firstTrack), layout.channelForTrack (layout.lastVisibleTrack())) : 0;
        if (layout.phoneTrackControls)
        {
            constexpr int gap = 8, switchWidth = 56, controlWidth = 68;
            const int columns = (count + 1) / 2;
            const auto bounds = recordingStrip.getLocalBounds().reduced (12, 6).withTrimmedLeft (kitSpace);
            const int widthLimitedSide = (bounds.getWidth() - columns * gap - controlWidth) / columns;
            const int side = juce::jmax (0, juce::jmin (widthLimitedSide, (bounds.getHeight() - gap) / 2));
            const int totalWidth = columns * (side + gap) + controlWidth;
            const int x = bounds.getCentreX() - totalWidth / 2;
            const int y = bounds.getCentreY() - side - gap / 2;
            for (int index = 0; index < count; ++index)
            {
                const int line = index / columns;
                const int displayLine = layout.reverseTracks ? 1 - line : line;
                recordingPads[static_cast<size_t> (first + index)].setBounds (x + (index % columns) * (side + gap), y + displayLine * (side + gap), side, side);
            }
            const int kitX = x - kitSpace;
            layoutKit (kitX, y, padsUp.isVisible() ? side : 2 * side + gap);
            if (padsUp.isVisible())
            {
                const int half = (kitSpace - gap) / 2;
                const int top = y + side + gap + std::max (0, (side - 54) / 2);
                padsUp.setBounds (kitX, top, half - 2, std::min (54, side));
                padsDown.setBounds (kitX + half + 2, top, half - 2, std::min (54, side));
            }
            const int controlX = x + columns * (side + gap);
            if (layout.compactOnPhone)
            {
                const juce::Rectangle<int> topControl { controlX, y, bounds.getRight() - controlX, side };
                padVelocityMode.setBounds (topControl);
                finishJamButton.setBounds (topControl.translated (0, side + gap));
            }
            else
                padVelocityMode.setBounds (controlX + (controlWidth - switchWidth) / 2, bounds.getCentreY() - switchWidth / 2, switchWidth, switchWidth);
            return;
        }
        const int gap = layout.wideMode ? 12 : 6;
        constexpr int verticalPadding = 2;
        const int switchWidth = layout.compact ? 30 : 64;
        const int available = recordingStrip.getWidth() - kitSpace - 2 * Layout::outerGutter - count * gap - switchWidth;
        const int side = juce::jmax (0, juce::jmin (recordingStrip.getHeight() - 2 * verticalPadding, available / count));
        const int leftEdge = (recordingStrip.getWidth() + kitSpace - count * (side + gap) - switchWidth) / 2;
        const int y = (recordingStrip.getHeight() - side) / 2;
        layoutKit (leftEdge - kitSpace, y, side);
        for (int index = 0; index < count; ++index)
            recordingPads[static_cast<size_t> (first + index)].setBounds (leftEdge + index * (side + gap), y, side, side);
        padVelocityMode.setBounds (leftEdge + count * (side + gap), y, switchWidth, side);
    }

    void NativeEditor::syncMidiOutput()
    {
        const auto outputName = controller.processor.standaloneMidiOutputName ? controller.processor.standaloneMidiOutputName() : juce::String();
        if (!layout.compact)
        {
            if (settingsView.isVisible())
                settingsView.midi.setButtonText (outputName.isEmpty() ? "Choose MIDI output" : outputName);
            settings.setTooltip (outputName.isEmpty() ? "Settings" : juce::String::fromUTF8 ("Settings • MIDI out: ") + outputName);
            return;
        }
        midiOutput.setButtonText (layout.phoneTrackControls ? "MIDI" : "MIDI Output: " + outputName);
        midiOutput.setTooltip ("MIDI out: " + outputName);
    }

    void NativeEditor::timerCallback()
    {
        if (!isShowing())
            return;
        if (panel == Panel::midi && midiMenuViewport.isVisible() && juce::Time::getMillisecondCounter() - lastMidiPageUpdate >= 1000)
            refreshCompactMidiMenu();
        const auto error = controller.processor.hostStateError();
        if (error != PluginProcessor::HostStateError::none && error != warnedHostStateError)
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                error == PluginProcessor::HostStateError::unsupportedVersion ? "Unsupported KSH project version" : "KSH could not restore the project",
                "KSH will preserve the original project data when the session is saved. Edits here will not be saved. Try opening the session in a compatible build, or choose New or Load to replace the project.",
                {}, this);
        warnedHostStateError = error;
        if (jamTarget || jamPlayback != JamPlayback::stopped || heldJamStopKey)
            globalFocusChanged (getCurrentlyFocusedComponent());
        if (jamTarget)
            syncJamButton();
        footerHelp.refresh();
        const auto nowMs = juce::Time::getMillisecondCounter();
        if (nowMs - lastRoutingUpdate >= 250)
        {
            lastRoutingUpdate = nowMs;
            syncMidiOutput();
            if (settingsView.isVisible() && settingsView.midiThru.isVisible())
                settingsView.syncRouting (controller.processor);
        }
        if (controller.processor.hasStandaloneSync())
        {
            if (lastStandalonePlaying != controller.processor.isStandaloneTransportPlaying()
                || lastStandaloneLaunchPending != controller.processor.isStandaloneLaunchPending())
                sync();

            syncTempo();
            if (lastStandaloneLaunchPending && stop.isVisible())
                stop.repaint();
        }
        auto& midiIndicator = layout.compact ? midiOutput : settings;
        if (layout.standalone && midiIndicator.isVisible())
        {
            constexpr double pulseLengthMs = 150.0;
            const auto now = juce::Time::getMillisecondCounterHiRes();
            const auto activity = controller.processor.getStandaloneMidiActivity();
            if (lastMidiActivity != activity)
            {
                lastMidiActivity = activity;
                lastMidiActivityMs = now;
            }
            const float pulse = juce::jmax (0.0f, static_cast<float> (1.0 - (now - lastMidiActivityMs) / pulseLengthMs));
            if (midiIndicator.getProperties().set ("midiActivity", pulse * pulse))
                midiIndicator.repaint();
        }
        if (layout.standalone)
        {
            float pulse = 0.0f;
            if (controller.processor.isStandaloneTransportPlaying() && !controller.processor.isStandaloneLaunchPending())
            {
                const double position = controller.processor.getStandaloneTransportPpqForUi();
                const double beatAgeMs = (position - std::floor (position)) * 60000.0 / tempoFader.getValue();
                pulse = juce::jmax (0.0f, static_cast<float> (1.0 - beatAgeMs / 150.0));
            }
            if (tempoButton.getProperties().set ("tempoPulse", pulse * pulse))
                tempoButton.repaint();
        }
        // Drain hits immediately before repainting, without an audio-thread wakeup
        // or an additional frame of delay between the processor and editor timers.
        controller.processor.emitPendingNoteHitsForUi();
        if (noticeTimer.isTimerRunning())
            repaint (0, getHeight() - 100, getWidth(), 100);
        if (noteChooser.isVisible()) noteChooser.repaintAnchor();
        moduleView.updateActivity();
        controlPreview.refresh();
        if (melodicView.isVisible()) melodicView.updatePlayback();
        if (noteChooser.isVisible() && !moduleView.isVisible() && juce::isPositiveAndBelow (noteChooserChannel, Constants::maxChannels))
        {
            controller.processor.takeSoundActivity (static_cast<size_t> (noteChooserChannel));
            if (noteChooserOriginal.sound.enabled && !noteChooserEditing && !controller.editing())
                noteChooser.showPlaybackSound (moduleView.displayedSound (static_cast<size_t> (noteChooserChannel)));
        }
        const bool wasPlaying = controller.playingStep > 0;
        const bool revised = controller.poll();
        if (songView.isVisible()) songView.updatePlayback();
        updateStepFollow();
        if (stepPager.isVisible())
            stepPager.updatePlayback (controller.playingStep);
        if (controller.copySource >= 0 || touchCopyDestination)
            updatePatternButtons();
        if (record.getToggleState())
        {
            record.getProperties().set ("recordPulse", controller.processor.getRecordingPulseForUi());
            record.repaint();
        }
        const auto mods = juce::ModifierKeys::getCurrentModifiersRealtime();
        if (mods != juce::ModifierKeys() || lastOptionDown || lastShiftDown || grid.hasModifiers())
            modifierKeysChanged (mods);
        if (jamInputRoll.isVisible())
            jamInputRoll.updateFlashes();
        else if (wasPlaying || controller.playingStep > 0 || revised || flashUntilMs > 0)
        {
            if (flashUntilMs <= juce::Time::getMillisecondCounterHiRes())
                flashUntilMs = 0;
            if (showingCompactPadPreview())
                repaint (compactPadPreviewBounds());
            else if (grid.isVisible())
                grid.updatePlayback();
        }
        if (recordingStrip.isVisible())
        {
            const auto now = juce::Time::getMillisecondCounterHiRes();
            for (auto& pad : recordingPads)
                pad.updateFlash (now);
        }
        if (wasPlaying || controller.playingStep > 0)
            preview.updatePlayback();
        keyStateChanged (false);
    }
}
