#include "KshScaleInspector.h"
#include "KshFooterMenu.h"

namespace ksh::ui
{
    namespace
    {
        constexpr auto allTracksLabel = "All tracks";
        constexpr float allTracksLabelSize = 24.0f;
        struct FactoryPreset
        {
            const char* label;
            ScalePitches pitches;
            bool fixed = false;
        };
        constexpr std::array factoryPresets {
            FactoryPreset { "Chromatic", { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 } },
            FactoryPreset { "Ruismaker", { 49, 51, 54, 56, 58, 61, 63, 66, -1, -1, -1, -1, -1, -1, -1, -1 }, true },
            FactoryPreset { "Major", { 0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19, 21, 23, 24, 26 } },
            FactoryPreset { "Natural minor", { 0, 2, 3, 5, 7, 8, 10, 12, 14, 15, 17, 19, 20, 22, 24, 26 } },
            FactoryPreset { "Dorian", { 0, 2, 3, 5, 7, 9, 10, 12, 14, 15, 17, 19, 21, 22, 24, 26 } },
            FactoryPreset { "Mixolydian", { 0, 2, 4, 5, 7, 9, 10, 12, 14, 16, 17, 19, 21, 22, 24, 26 } },
            FactoryPreset { "Major pentatonic", { 0, 2, 4, 7, 9, 12, 14, 16, 19, 21, 24, 26, 28, 31, 33, 36 } },
            FactoryPreset { "Minor pentatonic", { 0, 3, 5, 7, 10, 12, 15, 17, 19, 22, 24, 27, 29, 31, 34, 36 } },
            FactoryPreset { "Whole tone", { 0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30 } },
        };
    }

    ScaleInspector::ScaleInspector (EditorController& owner) : controller (owner)
    {
        setTitle ("Scale inspector");
        setAlwaysOnTop (true);
        setFocusContainerType (FocusContainerType::keyboardFocusContainer);
        setWantsKeyboardFocus (true);
        constexpr std::array labels { "−12", "−1", "+1", "+12" };
        constexpr std::array titles { "Transpose all tracks down an octave", "Transpose all tracks down a semitone",
                                      "Transpose all tracks up a semitone", "Transpose all tracks up an octave" };
        for (size_t i = 0; i < transposes.size(); ++i)
        {
            auto& button = transposes[i];
            addAndMakeVisible (button);
            button.setButtonText (juce::String::fromUTF8 (labels[i]));
            button.setTitle (titles[i]);
            button.setMouseClickGrabsKeyboardFocus (false);
            button.onClick = [this, i] { transpose (offsets[i]); };
        }
        for (auto* button : { &factory, &open, &saveAs })
            addAndMakeVisible (*button);
        factory.getProperties().set ("dropdown", true);
        save.getProperties().set ("insetProjectArtwork", true);
        factory.setTitle ("Scale preset");
        open.setTitle ("Open user scale");
        saveAs.setTitle ("Save scale as");
        factory.setTriggeredOnMouseDown (true);
        factory.onClick = [this] { showFactoryPresets(); };
        open.onClick = [this] { showUserPresets(); };
        saveAs.onClick = [this]
        {
            saveEpoch = controller.processor.getUiBridge().getDocumentEpoch();
           #if JUCE_IOS
            ++presetRequest;
            saveToCloud = controller.processor.getIOSProjectLibrary()->hasCloudScales();
            saveLocation.setButtonText (saveToCloud ? "iCloud Drive" : "On This Device");
           #endif
            name.clear();
            setStatus ({});
            setSaving (true);
            if (name.isShowing())
                name.grabKeyboardFocus();
        };
        save.onClick = [this] { savePreset(); };
        cancel.onClick = [this]
        {
            setStatus ({});
            setSaving (false);
            if (saveAs.isShowing())
                saveAs.grabKeyboardFocus();
        };
        name.setTitle ("Scale name");
        name.setFont (font (17));
        name.setIndents (12, 0);
        name.setJustification (juce::Justification::centredLeft);
        name.setInputRestrictions (48);
        name.setTextToShowWhenEmpty ("Scale name", Palette::muted);
        name.onReturnKey = save.onClick;
        name.onEscapeKey = cancel.onClick;
        status.setFont (font (15));
        status.setBorderSize ({});
        for (auto* component : std::array<juce::Component*, 4> { &name, &save, &cancel, &status })
            addChildComponent (*component);
       #if JUCE_IOS
        addChildComponent (saveLocation);
        saveLocation.setTitle ("Scale save location");
        saveLocation.getProperties().set ("dropdown", true);
        saveLocation.setTriggeredOnMouseDown (true);
        saveLocation.onClick = [this]
        {
            juce::PopupMenu menu;
            menu.addItem (1, "On This Device", true, !saveToCloud);
            menu.addItem (2, "iCloud Drive", controller.processor.getIOSProjectLibrary()->hasCloudScales(), saveToCloud);
            showMenu (menu, saveLocation, [this] (int selected)
            {
                saveToCloud = selected == 2;
                saveLocation.setButtonText (saveToCloud ? "iCloud Drive" : "On This Device");
            });
        };
       #endif
    }

    void ScaleInspector::reset()
    {
        ++menuGeneration;
        if (openAnchoredPopup (factory) != nullptr || openAnchoredPopup (open) != nullptr
           #if JUCE_IOS
            || openAnchoredPopup (saveLocation) != nullptr
           #endif
            )
            juce::PopupMenu::dismissAllActiveMenus();
        setStatus ({});
        setSaving (false);
    }

    void ScaleInspector::sync()
    {
        if (saving && saveEpoch != controller.processor.getUiBridge().getDocumentEpoch())
            reset();
        if (namedScaleEpoch != controller.state.documentEpoch)
            namedScale.reset();
        const auto mapping = captureScale (controller.state.playback.channels);
        const int first = trackRange.getStart();
        const int end = trackRange.isEmpty() ? Constants::maxChannels : trackRange.getEnd();
        auto presetName = juce::String ("Custom");
        if (namedScale && namedScale->second == mapping)
            presetName = namedScale->first;
        else
            for (const auto& preset : factoryPresets)
            {
                std::optional<int> shift;
                bool matches = true;
                for (size_t track = static_cast<size_t> (first); track < static_cast<size_t> (end); ++track)
                {
                    if (mapping[track].controller || preset.pitches[track - static_cast<size_t> (first)] < 0)
                        continue;
                    const int offset = mapping[track].note - preset.pitches[track - static_cast<size_t> (first)];
                    if (shift && *shift != offset)
                    {
                        matches = false;
                        break;
                    }
                    shift = offset;
                }
                if (matches && shift)
                {
                    presetName = preset.label;
                    break;
                }
            }
        factory.setButtonText (presetName);
        int lowest = 127, highest = 0;
        bool hasNotes = false;
        for (int i = first; i < end; ++i)
            if (const auto& track = mapping[static_cast<size_t> (i)]; !track.controller)
            {
                hasNotes = true;
                lowest = std::min (lowest, track.note);
                highest = std::max (highest, track.note);
            }
        factory.setEnabled (hasNotes);
        for (size_t i = 0; i < transposes.size(); ++i)
            transposes[i].setEnabled (hasNotes && lowest + offsets[i] >= 0 && highest + offsets[i] <= 127);
    }

    bool ScaleInspector::isPresetMenuTarget (const juce::Component* target) const
    {
        for (const auto* anchor : { &factory, &open
                                 #if JUCE_IOS
                                    , &saveLocation
                                 #endif
                                  })
            if (const auto* popup = openAnchoredPopup (*anchor); popup != nullptr
                && (popup == target || popup->isParentOf (target)))
                return true;
        return false;
    }

    void ScaleInspector::setAreas (juce::Rectangle<int> inspectorBounds, juce::Rectangle<int> compactFormBounds, bool wide)
    {
        const bool changed = inspectorArea != inspectorBounds || compactFormArea != compactFormBounds || wideMode != wide;
        inspectorArea = inspectorBounds;
        compactFormArea = compactFormBounds;
        wideMode = wide;
        const auto bounds = saving ? inspectorArea.getUnion (compactFormArea) : inspectorArea;
        if (bounds != getBounds())
            setBounds (bounds);
        else if (changed)
            resized();
    }

    void ScaleInspector::setSaving (bool enabled)
    {
        saving = enabled;
       #if JUCE_IOS
        if (!saving) ++presetRequest;
        save.setEnabled (true);
        saveLocation.setEnabled (true);
        saveLocation.setVisible (saving && controller.processor.getIOSProjectLibrary()->hasCloudScales());
       #endif
        for (auto& button : transposes)
            button.setVisible (!saving);
        for (auto* button : { &factory, &open, &saveAs })
            button->setVisible (!saving);
        for (auto* component : std::array<juce::Component*, 3> { &name, &save, &cancel })
            component->setVisible (saving);
        setAreas (inspectorArea, compactFormArea, wideMode);
        resized();
        repaint();
    }

    void ScaleInspector::resized()
    {
        const bool compact = !compactFormArea.isEmpty();
        auto body = getLocalBounds();
        if (saving && compact)
            body = compactFormArea.translated (-getX(), -getY());
        body = body.reduced (compact ? 12 : 18, 0);
        const int buttonHeight = compact ? 42 : Layout::touchTarget;
        const int gap = compact ? 4 : wideMode ? 10 : 8;
        factory.getProperties().set ("dropdownFontSize", compact ? 13 : 18);
        for (auto* button : { &factory, &open, &saveAs })
            button->getProperties().set ("gridToolbarAction", !compact);
        for (auto* button : { &open, &saveAs })
        {
            button->getProperties().set ("insetProjectArtwork", compact);
            if (compact)
                button->getProperties().remove ("controlButtonFontSize");
            else
                button->getProperties().set ("controlButtonFontSize", 18.0f);
        }
        for (auto& button : transposes)
        {
            button.getProperties().set ("gridToolbarAction", !compact);
            button.getProperties().set ("controlButtonFontSize", compact ? 12.0f : 18.0f);
        }
        auto toolbar = body.withSizeKeepingCentre (body.getWidth(), buttonHeight);
        if (saving)
        {
            auto form = toolbar.withSizeKeepingCentre (std::min (toolbar.getWidth(), 680), buttonHeight);
            if (compact)
                form.translate (0, -8);
            cancel.setBounds (form.removeFromRight (84));
            form.removeFromRight (gap);
            save.setBounds (form.removeFromRight (84));
            form.removeFromRight (gap);
           #if JUCE_IOS
            if (saveLocation.isVisible())
            {
                saveLocation.setBounds (form.removeFromRight (150));
                form.removeFromRight (gap);
            }
           #endif
            name.setBounds (form.reduced (0, 1));
            status.setBounds (form.withY (form.getBottom() + 2).withHeight (22));
            return;
        }

        if (!compact)
        {
            toolbar = body.withSizeKeepingCentre (body.getWidth(), buttonHeight + Layout::toolbarCaptionSpace);
            toolbar.removeFromTop (Layout::toolbarCaptionSpace);
        }
        const int captionWidth = compact ? 64 : juce::jmax (84, juce::GlyphArrangement::getStringWidthInt (font (allTracksLabelSize, true), allTracksLabel));
        const int captionGap = compact ? 16 : wideMode ? 28 : 24;
        const int buttonCount = static_cast<int> (transposes.size());
        const int transposeLabelWidth = compact ? 76 : 0;
        const int transposePairSpacing = compact ? 4 : 12;
        const int groupWidth = transposeLabelWidth + buttonCount * buttonHeight + (buttonCount - 1) * gap + transposePairSpacing;
        const int presetsLabelWidth = compact ? 56 : 0;
        const int openWidth = compact ? 78 : 96;
        const int saveWidth = compact ? 74 : 94;
        const int availableForPreset = toolbar.getWidth() - captionWidth - captionGap - groupWidth
            - presetsLabelWidth - openWidth - saveWidth - 3 * gap;
        const int presetWidth = compact ? juce::jlimit (82, 168, availableForPreset) : wideMode ? 170 : 162;
        if (wideMode)
        {
            constexpr int groupGap = 28;
            const int contentWidth = captionWidth + captionGap + presetWidth + openWidth + saveWidth
                + 2 * gap + groupGap + groupWidth;
            toolbar = toolbar.withSizeKeepingCentre (contentWidth, toolbar.getHeight());
        }
        caption = toolbar.removeFromLeft (captionWidth);
        toolbar.removeFromLeft (captionGap);
        if (compact)
        {
            const int groupSpacing = juce::jmax (0, availableForPreset - presetWidth) / 3;
            toolbar.removeFromLeft (groupSpacing);
            toolbar.removeFromRight (groupSpacing);
        }
        else
        {
            caption.translate (12, 0);
            const int presetsWidth = presetWidth + openWidth + saveWidth + 2 * gap;
            const int spaceBeforeTranspose = juce::jmax (0, toolbar.getWidth() - presetsWidth - groupWidth);
            toolbar.removeFromLeft (juce::roundToInt (0.15f * static_cast<float> (spaceBeforeTranspose)));
        }
        presetsCaption = toolbar.removeFromLeft (presetsLabelWidth);
        const auto place = [&toolbar, gap] (juce::Component& component, int width)
        {
            component.setBounds (toolbar.removeFromLeft (width));
            toolbar.removeFromLeft (gap);
        };
        place (factory, presetWidth);
        place (open, openWidth);
        place (saveAs, saveWidth);
        auto transposeGroup = toolbar.removeFromRight (groupWidth);
        transposeCaption = transposeGroup.removeFromLeft (transposeLabelWidth);
        if (!compact)
        {
            const int distanceToPresets = juce::jmax (0, transposeGroup.getX() - saveAs.getRight());
            transposeGroup.translate (-distanceToPresets / 2, 0);
            constexpr int labelHeight = 18;
            const int labelY = toolbar.getY() - Layout::toolbarCaptionSpace;
            presetsCaption = factory.getBounds().getUnion (saveAs.getBounds()).withY (labelY).withHeight (labelHeight);
            transposeCaption = transposeGroup.withY (labelY).withHeight (labelHeight);
        }
        for (size_t index = 0; index < transposes.size(); ++index)
        {
            if (index == transposes.size() / 2)
                transposeGroup.removeFromLeft (transposePairSpacing);
            transposes[index].setBounds (transposeGroup.removeFromLeft (buttonHeight));
            transposeGroup.removeFromLeft (gap);
        }
        status.setBounds (compact ? juce::Rectangle<int>() : body.withY (toolbar.getBottom() + 4).withHeight (22));
    }

    void ScaleInspector::paint (juce::Graphics& g)
    {
        const bool compact = !compactFormArea.isEmpty();
        if (!static_cast<bool> (getProperties()[transparentInspectorProperty]))
        {
            auto surfaceBounds = getLocalBounds();
            if (saving && compact)
            {
                g.fillAll (Palette::app.withAlpha (0.8f));
                surfaceBounds = compactFormArea.translated (-getX(), -getY());
            }
            surface (g, surfaceBounds.reduced (compact ? 1 : 0).toFloat());
        }
        if (!saving)
        {
            const auto label = trackRange.isEmpty() ? juce::String (allTracksLabel)
                : trackRange.getLength() == 1 ? "Track " + juce::String (trackRange.getEnd())
                : "Tracks " + juce::String (trackRange.getStart() + 1) + "–" + juce::String (trackRange.getEnd());
            text (g, label, caption.toFloat(), compact ? 15.0f : trackRange.isEmpty() ? allTracksLabelSize : 18.0f,
                  trackRange.isEmpty() ? Palette::text : Palette::accent, true, juce::Justification::centredLeft);
            const float groupLabelSize = compact ? 13.0f : labelFontSize;
            text (g, "Presets", presetsCaption.toFloat(), groupLabelSize, Palette::muted, true, juce::Justification::centredLeft);
            text (g, "Transpose", transposeCaption.toFloat(), groupLabelSize, Palette::muted, true, juce::Justification::centredLeft);
            const auto negative = transposes[1].getBounds();
            const auto positive = transposes[2].getBounds();
            const int dividerX = (negative.getRight() + positive.getX()) / 2;
            const float halfHeight = static_cast<float> (negative.getHeight()) * 0.25f;
            const float centreY = static_cast<float> (negative.getCentreY());
            g.setColour (Palette::controls.border.withMultipliedAlpha (0.5f));
            g.drawVerticalLine (dividerX, centreY - halfHeight, centreY + halfHeight);
        }
    }

    bool ScaleInspector::keyPressed (const juce::KeyPress& key)
    {
        if (key != juce::KeyPress::escapeKey)
            return false;
        if (saving)
            cancel.onClick();
        else if (onDismiss)
            onDismiss();
        return true;
    }

    void ScaleInspector::setStatus (const juce::String& message, bool error)
    {
        status.setColour (juce::Label::textColourId, error ? Palette::text : Palette::muted);
        status.setText (message, juce::dontSendNotification);
        status.setVisible (message.isNotEmpty());
        if (!saving && !compactFormArea.isEmpty() && error)
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Scale presets", message, {}, this);
    }

    void ScaleInspector::showMenu (juce::PopupMenu& menu, juce::TextButton& anchor, std::function<void (int)> select)
    {
        menu.setLookAndFeel (&getLookAndFeel());
        const auto epoch = controller.processor.getUiBridge().getDocumentEpoch();
        const auto generation = ++menuGeneration;
        const juce::Component::SafePointer<ScaleInspector> safe (this);
        auto options = footerMenuOptions (anchor).withParentComponent (getParentComponent());
        if (!compactFormArea.isEmpty() && (&anchor == &factory || &anchor == &open) && menu.getNumItems() > 5)
            options = options.withMaximumNumColumns (2).withMinimumNumColumns (2);
        showAnchoredPopup (menu, options,
            [safe, epoch, generation, onSelect = std::move (select)] (int selected)
            {
                if (selected > 0 && safe != nullptr && safe->isVisible()
                    && safe->menuGeneration == generation
                    && safe->controller.processor.getUiBridge().getDocumentEpoch() == epoch)
                    onSelect (selected);
            }, !compactFormArea.isEmpty());
    }

    void ScaleInspector::showUserPresets()
    {
        juce::Array<juce::File> presets;
        juce::PopupMenu menu;
        const auto add = [&] (const juce::Array<juce::File>& files)
        {
            for (const auto& file : files)
            {
                auto label = file.getFileNameWithoutExtension();
               #if JUCE_IOS
                if (file.getParentDirectory() == ScalePresetLibrary::defaultDirectory())
                    label += " (Previous Folder)";
               #endif
                presets.add (file);
                menu.addItem (presets.size(), label);
            }
        };
       #if JUCE_IOS
        const auto storage = controller.processor.getIOSProjectLibrary();
        for (const bool cloud : { true, false })
        {
            const auto files = storage->scaleFiles (cloud);
            if (files.isEmpty()) continue;
            if (storage->hasCloudScales()) menu.addSectionHeader (cloud ? "iCloud Drive" : "On This Device");
            add (files);
        }
       #else
        add (library.files());
       #endif
        if (presets.isEmpty())
            menu.addItem (1, "No saved scales", false);
        showMenu (menu, open, [this, entries = std::move (presets)] (int selected)
        {
            if (juce::isPositiveAndBelow (selected - 1, entries.size()))
                openPreset (entries.getReference (selected - 1));
        });
    }

    void ScaleInspector::openPreset (const juce::File& file)
    {
        const auto complete = [this, title = file.getFileNameWithoutExtension()] (const juce::Result& result, const ScaleMapping& mapping)
        {
            if (result.wasOk())
            {
                namedScaleEpoch = controller.state.documentEpoch;
                auto target = mapping;
                if (!trackRange.isEmpty())
                {
                    target = captureScale (controller.state.playback.channels);
                    std::copy_n (mapping.begin(), trackRange.getLength(), target.begin() + trackRange.getStart());
                }
                namedScale = std::pair { title, target };
                apply (target, "Open user scale", true);
            }
            else
                setStatus (result.getErrorMessage(), true);
        };
       #if JUCE_IOS
        const auto request = ++presetRequest;
        const auto epoch = controller.processor.getUiBridge().getDocumentEpoch();
        const auto revision = controller.processor.getUiBridge().getRevision();
        const juce::Component::SafePointer<ScaleInspector> safe (this);
        controller.processor.getIOSProjectLibrary()->openScale (file, [safe, request, epoch, revision, complete] (juce::Result result, ScaleMapping mapping)
        {
            if (safe != nullptr && safe->isVisible() && safe->presetRequest == request
                && safe->controller.processor.getUiBridge().getDocumentEpoch() == epoch
                && safe->controller.processor.getUiBridge().getRevision() == revision)
                complete (result, mapping);
        });
       #else
        ScaleMapping mapping {};
        const auto result = library.open (file, mapping);
        complete (result, mapping);
       #endif
    }

    void ScaleInspector::showFactoryPresets()
    {
        juce::PopupMenu menu;
        for (size_t i = 0; i < factoryPresets.size(); ++i)
            menu.addItem (static_cast<int> (i) + 1, factoryPresets[i].label);
        showMenu (menu, factory, [this] (int selected)
        {
            controller.refresh();
            const auto& playback = controller.state.playback;
            const auto& preset = factoryPresets[static_cast<size_t> (selected - 1)];
            auto mapping = captureScale (playback.channels);
            if (trackRange.isEmpty())
                mapping = applyFactoryScale (mapping, preset.pitches, preset.fixed, playback.channelCount);
            else
            {
                ScaleMapping local {};
                std::copy_n (mapping.begin() + trackRange.getStart(), trackRange.getLength(), local.begin());
                local = applyFactoryScale (local, preset.pitches, preset.fixed, trackRange.getLength());
                std::copy_n (local.begin(), trackRange.getLength(), mapping.begin() + trackRange.getStart());
            }
            namedScale.reset();
            apply (mapping, "Apply factory scale", true);
        });
    }

    void ScaleInspector::transpose (int offset)
    {
        controller.refresh();
        auto mapping = captureScale (controller.state.playback.channels);
        const bool transposeNamedScale = namedScale && namedScale->second == mapping;
        const int end = trackRange.isEmpty() ? Constants::maxChannels : trackRange.getEnd();
        for (int i = trackRange.getStart(); i < end; ++i)
            if (auto& track = mapping[static_cast<size_t> (i)]; !track.controller)
            {
                const auto pitch = track.note + offset;
                if (!juce::isPositiveAndBelow (pitch, 128))
                    return;
                track.note = pitch;
            }
        if (transposeNamedScale)
            namedScale->second = mapping;
        apply (mapping, trackRange.isEmpty() ? "Transpose all track notes" : "Transpose selected tracks", false);
    }

    void ScaleInspector::apply (const ScaleMapping& mapping, const juce::String& action, bool preset)
    {
        controller.refresh();
        if (!isVisible())
            return;
        const auto& channels = controller.state.playback.channels;
        const bool switchesOutput = preset && std::any_of (channels.begin(), channels.end(), [] (const auto& track) { return track.sound.enabled; });
        if (onApply && (switchesOutput || mapping != captureScale (channels)))
            onApply (mapping, action, preset);
        setStatus ({});
        sync();
    }

    void ScaleInspector::savePreset()
    {
        if (!save.isEnabled()) return;
        if (saveEpoch != controller.processor.getUiBridge().getDocumentEpoch())
        {
            reset();
            return;
        }
        controller.refresh();
        const auto title = name.getText().trim();
        const auto mapping = captureScale (controller.state.playback.channels);
        const auto complete = [this, title, mapping] (const juce::Result& result)
        {
            if (result.failed())
            {
                setStatus (result.getErrorMessage(), true);
                if (name.isShowing())
                    name.grabKeyboardFocus();
                return;
            }
            setSaving (false);
            namedScaleEpoch = controller.state.documentEpoch;
            namedScale = std::pair { title, mapping };
            sync();
            setStatus ("Scale saved");
            if (!compactFormArea.isEmpty())
            {
                saveAs.setButtonText ("SAVED");
                saveFlash.startTimer (1400);
            }
            if (saveAs.isShowing())
                saveAs.grabKeyboardFocus();
        };
       #if JUCE_IOS
        const auto request = ++presetRequest;
        const juce::Component::SafePointer<ScaleInspector> safe (this);
        save.setEnabled (false);
        saveLocation.setEnabled (false);
        controller.processor.getIOSProjectLibrary()->saveScale (saveToCloud, title, mapping, [safe, request, epoch = saveEpoch, complete] (juce::Result result)
        {
            if (safe == nullptr || safe->presetRequest != request || safe->controller.processor.getUiBridge().getDocumentEpoch() != epoch)
                return;
            safe->save.setEnabled (true);
            safe->saveLocation.setEnabled (true);
            complete (result);
        });
       #else
        complete (library.saveAs (title, mapping));
       #endif
    }
}
