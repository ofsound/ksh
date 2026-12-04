#include "KshScaleInspector.h"
#include "KshFooterMenu.h"

namespace ksh::ui
{
    namespace
    {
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
        constexpr std::array titles { "Transpose all rows down an octave", "Transpose all rows down a semitone",
                                      "Transpose all rows up a semitone", "Transpose all rows up an octave" };
        for (size_t i = 0; i < transposes.size(); ++i)
        {
            auto& button = transposes[i];
            addAndMakeVisible (button);
            button.setButtonText (juce::String::fromUTF8 (labels[i]));
            button.setTitle (titles[i]);
            button.setMouseClickGrabsKeyboardFocus (false);
            button.onClick = [this, i] { transpose (offsets[i]); };
        }
        for (auto* button : { &factory, &open, &saveAs, &done })
            addAndMakeVisible (*button);
        factory.getProperties().set ("dropdown", true);
        for (auto* button : { &open, &saveAs, &save })
            button->getProperties().set ("insetProjectArtwork", true);
        factory.setTitle ("Scale preset");
        open.setTitle ("Open user scale");
        saveAs.setTitle ("Save scale as");
        factory.onClick = [this] { showFactoryPresets(); };
        open.onClick = [this] { showUserPresets(); };
        saveAs.onClick = [this]
        {
            saveEpoch = controller.processor.getUiBridge().getDocumentEpoch();
            name.clear();
            setStatus ({});
            setSaving (true);
            if (name.isShowing())
                name.grabKeyboardFocus();
        };
        done.onClick = [this] { if (onDone) onDone(); };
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
    }

    void ScaleInspector::reset()
    {
        ++menuGeneration;
        if (openAnchoredPopup (factory) != nullptr || openAnchoredPopup (open) != nullptr)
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
        auto presetName = juce::String ("Custom");
        if (namedScale && namedScale->second == mapping)
            presetName = namedScale->first;
        else
            for (const auto& preset : factoryPresets)
            {
                std::optional<int> shift;
                bool matches = true;
                for (size_t row = 0; row < mapping.size(); ++row)
                {
                    if (mapping[row].controller || preset.pitches[row] < 0)
                        continue;
                    const int offset = mapping[row].note - preset.pitches[row];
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
        for (const auto& row : controller.state.playback.channels)
            if (!row.controller)
            {
                hasNotes = true;
                lowest = std::min (lowest, row.note);
                highest = std::max (highest, row.note);
            }
        factory.setEnabled (hasNotes);
        for (size_t i = 0; i < transposes.size(); ++i)
            transposes[i].setEnabled (hasNotes && lowest + offsets[i] >= 0 && highest + offsets[i] <= 127);
    }

    bool ScaleInspector::isPresetMenuTarget (const juce::Component* target) const
    {
        for (const auto* anchor : { &factory, &open })
            if (const auto* popup = openAnchoredPopup (*anchor); popup != nullptr
                && (popup == target || popup->isParentOf (target)))
                return true;
        return false;
    }

    void ScaleInspector::setAreas (juce::Rectangle<int> inspectorBounds, juce::Rectangle<int> compactFormBounds)
    {
        const bool changed = inspectorArea != inspectorBounds || compactFormArea != compactFormBounds;
        inspectorArea = inspectorBounds;
        compactFormArea = compactFormBounds;
        const auto bounds = saving ? inspectorArea.getUnion (compactFormArea) : inspectorArea;
        if (bounds != getBounds())
            setBounds (bounds);
        else if (changed)
            resized();
    }

    void ScaleInspector::setSaving (bool enabled)
    {
        saving = enabled;
        for (auto& button : transposes)
            button.setVisible (!saving);
        for (auto* button : { &factory, &open, &saveAs })
            button->setVisible (!saving);
        for (auto* component : std::array<juce::Component*, 3> { &name, &save, &cancel })
            component->setVisible (saving);
        setAreas (inspectorArea, compactFormArea);
        resized();
        repaint();
    }

    void ScaleInspector::resized()
    {
        const bool compact = !compactFormArea.isEmpty();
        done.setVisible (!saving && !compact);
        auto body = getLocalBounds();
        if (saving && compact)
            body = compactFormArea.translated (-getX(), -getY());
        body = body.reduced (compact ? 12 : 18, 0);
        const int buttonHeight = compact ? 42 : Layout::touchTarget;
        const int gap = compact ? 4 : 8;
        factory.getProperties().set ("dropdownFontSize", compact ? 13 : 16);
        for (auto& button : transposes)
            button.getProperties().set ("controlButtonFontSize", compact ? 12.0f : 16.0f);
        done.getProperties().set ("insetProjectArtwork", !compact);
        auto row = body.withSizeKeepingCentre (body.getWidth(), buttonHeight);
        if (saving)
        {
            auto form = row.withSizeKeepingCentre (std::min (row.getWidth(), 680), buttonHeight);
            if (compact)
                form.translate (0, -8);
            cancel.setBounds (form.removeFromRight (84));
            form.removeFromRight (gap);
            save.setBounds (form.removeFromRight (84));
            form.removeFromRight (gap);
            name.setBounds (form.reduced (0, 1));
            status.setBounds (form.withY (form.getBottom() + 2).withHeight (22));
            return;
        }

        caption = row.removeFromLeft (compact ? 64 : 84);
        row.removeFromLeft (compact ? 16 : 24);
        presetsCaption = row.removeFromLeft (compact ? 56 : 82);
        const auto place = [&row, gap] (juce::Component& component, int width)
        {
            component.setBounds (row.removeFromLeft (width));
            row.removeFromLeft (gap);
        };
        place (factory, compact ? 138 : 162);
        place (open, compact ? 78 : 96);
        place (saveAs, compact ? 74 : 94);
        if (!compact)
            place (done, 76);
        const int labelWidth = compact ? 76 : 96;
        const int buttonCount = static_cast<int> (transposes.size());
        const int groupWidth = labelWidth + buttonCount * buttonHeight + (buttonCount - 1) * gap;
        auto transposeGroup = row.removeFromRight (groupWidth);
        transposeCaption = transposeGroup.removeFromLeft (labelWidth);
        for (auto& button : transposes)
        {
            button.setBounds (transposeGroup.removeFromLeft (buttonHeight));
            transposeGroup.removeFromLeft (gap);
        }
        status.setBounds (compact ? juce::Rectangle<int>() : body.withY (row.getBottom() + 4).withHeight (22));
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
            text (g, "All rows", caption.toFloat(), compact ? 15.0f : 20.0f, Palette::text, true, juce::Justification::centredLeft);
            const float groupLabelSize = compact ? 13.0f : 17.0f;
            text (g, "Presets", presetsCaption.toFloat(), groupLabelSize, Palette::muted, true, juce::Justification::centredLeft);
            text (g, "Transpose", transposeCaption.toFloat(), groupLabelSize, Palette::muted, true, juce::Justification::centredLeft);
        }
    }

    bool ScaleInspector::keyPressed (const juce::KeyPress& key)
    {
        if (key != juce::KeyPress::escapeKey)
            return false;
        (saving ? cancel : done).onClick();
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
        showAnchoredPopup (menu, footerMenuOptions (anchor).withParentComponent (getParentComponent()),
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
        auto files = library.files();
        juce::PopupMenu menu;
        if (files.isEmpty())
            menu.addItem (1, "No saved scales", false);
        else
            for (int i = 0; i < files.size(); ++i)
                menu.addItem (i + 1, files.getReference (i).getFileNameWithoutExtension());
        showMenu (menu, open, [this, presets = std::move (files)] (int selected)
        {
            const auto& file = presets.getReference (selected - 1);
            ScaleMapping mapping;
            if (const auto result = library.open (file, mapping); result.wasOk())
            {
                namedScaleEpoch = controller.state.documentEpoch;
                namedScale = std::pair { file.getFileNameWithoutExtension(), mapping };
                apply (mapping, "Open user scale");
            }
            else
                setStatus (result.getErrorMessage(), true);
        });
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
            const auto mapping = applyFactoryScale (captureScale (playback.channels), preset.pitches, preset.fixed, playback.channelCount);
            namedScale.reset();
            apply (mapping, "Apply factory scale");
        });
    }

    void ScaleInspector::transpose (int offset)
    {
        controller.refresh();
        auto mapping = captureScale (controller.state.playback.channels);
        const bool transposeNamedScale = namedScale && namedScale->second == mapping;
        for (auto& row : mapping)
            if (!row.controller)
            {
                const auto pitch = row.note + offset;
                if (!juce::isPositiveAndBelow (pitch, 128))
                    return;
                row.note = pitch;
            }
        if (transposeNamedScale)
            namedScale->second = mapping;
        apply (mapping, "Transpose all row notes");
    }

    void ScaleInspector::apply (const ScaleMapping& mapping, const juce::String& action)
    {
        controller.refresh();
        if (!isVisible())
            return;
        if (onApply && mapping != captureScale (controller.state.playback.channels))
            onApply (mapping, action);
        setStatus ({});
        sync();
    }

    void ScaleInspector::savePreset()
    {
        if (saveEpoch != controller.processor.getUiBridge().getDocumentEpoch())
        {
            reset();
            return;
        }
        controller.refresh();
        const auto title = name.getText().trim();
        const auto result = library.saveAs (title, captureScale (controller.state.playback.channels));
        if (result.failed())
        {
            setStatus (result.getErrorMessage(), true);
            if (name.isShowing())
                name.grabKeyboardFocus();
            return;
        }
        setSaving (false);
        namedScaleEpoch = controller.state.documentEpoch;
        namedScale = std::pair { title, captureScale (controller.state.playback.channels) };
        sync();
        setStatus ("Scale saved");
        if (!compactFormArea.isEmpty())
        {
            saveAs.setButtonText ("SAVED");
            saveFlash.startTimer (1400);
        }
        if (saveAs.isShowing())
            saveAs.grabKeyboardFocus();
    }
}
