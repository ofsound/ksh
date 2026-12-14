#pragma once
#include "KshStyle.h"
#include "KshLayout.h"
#include "../engine/KshTypes.h"

namespace ksh::ui
{
    struct SoundHitPulse
    {
        double end = 0;
        float intensity = 0;

        bool update (bool hit, double now)
        {
            if (hit)
                end = now + EditorController::sourceFlashDurationMs;
            const float remaining = static_cast<float> (std::clamp ((end - now) / EditorController::sourceFlashDurationMs, 0.0, 1.0));
            const float previous = std::exchange (intensity, remaining * remaining);
            return !juce::approximatelyEqual (previous, intensity);
        }

        void paint (juce::Graphics& g, const juce::Path& outline, juce::Colour accent) const
        {
            if (intensity <= 0) return;
            g.setColour (accent.withAlpha (0.2f * intensity));
            g.strokePath (outline, juce::PathStrokeType (7.0f));
            g.setColour (accent.interpolatedWith (juce::Colours::white, 0.48f).withAlpha (intensity));
            g.strokePath (outline, juce::PathStrokeType (2.5f));
        }
    };

    class SoundValueSlider : public juce::Slider
    {
    public:
        TrackSound::Control control = TrackSound::volume;
        juce::Colour accent;
        EditorController* wheelController = nullptr;

        static juce::String decayLabel (int value)
        {
            if (value == 100)
                return "Full";
            const double seconds = TrackSound::Patch::decaySeconds (value);
            return seconds < 1.0 ? juce::String (juce::roundToInt (seconds * 1000)) + " ms" : juce::String (seconds, 2) + " s";
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (!isEnabled() || e.mods.isPopupMenu() || e.mods.isAltDown())
                return;
            if (wheelController)
                wheelController->finishWheelEdit();
            if (!input)
            {
                input = std::make_unique<juce::TextEditor>();
                addChildComponent (*input);
                input->setJustification (juce::Justification::centred);
                input->setFont (font (16, true));
                input->setIndents (1, 0);
                input->setInputRestrictions (12);
                input->setColour (juce::TextEditor::backgroundColourId, Palette::shell);
                input->setColour (juce::TextEditor::textColourId, Palette::text);
                input->onReturnKey = [this] { closeInput (true); };
                input->onEscapeKey = [this] { closeInput (false); };
                input->onFocusLost = [this] { closeInput (isShowing()); };
            }
            const int value = juce::roundToInt (getValue());
            input->setText (control == TrackSound::decay ? decayLabel (value)
                           : juce::String (value + (control == TrackSound::sample ? 1 : 0)), false);
            input->setTitle (getTitle());
            input->setColour (juce::TextEditor::focusedOutlineColourId, accent);
            positionInput();
            input->setVisible (true);
            if (isShowing())
                input->grabKeyboardFocus();
            input->selectAll();
        }

        void resized() override
        {
            juce::Slider::resized();
            if (input)
                positionInput();
        }

    private:
        std::unique_ptr<juce::TextEditor> input;

        void positionInput()
        {
            input->setBounds (getLocalBounds().withSizeKeepingCentre (std::min (getWidth(), 90), std::min (getHeight(), 34)));
        }

        std::optional<double> parseInput (juce::String value) const
        {
            value = value.toLowerCase().removeCharacters (" ").replaceCharacter (',', '.');
            if (control == TrackSound::decay && value == "full")
                return 100;
            if ((control == TrackSound::pan && value == "c") || (control == TrackSound::filter && value == "off"))
                return 0;
            const bool seconds = control == TrackSound::decay && value.endsWithChar ('s') && !value.endsWith ("ms");
            const bool percent = value.endsWithChar ('%');
            if (control == TrackSound::decay && value.endsWith ("ms"))
                value = value.dropLastCharacters (2);
            else if (seconds || percent)
                value = value.dropLastCharacters (1);
            else if (control == TrackSound::tune && value.endsWith ("st"))
                value = value.dropLastCharacters (2);
            else if (control == TrackSound::pan && (value.startsWithChar ('l') || value.startsWithChar ('r')))
                value = (value.startsWithChar ('l') ? "-" : "") + value.substring (1);
            else if (control == TrackSound::filter && (value.startsWith ("lp") || value.startsWith ("hp")))
                value = (value.startsWith ("lp") ? "-" : "") + value.substring (2);
            const auto digits = value.substring (value.startsWithChar ('-') || value.startsWithChar ('+') ? 1 : 0);
            if (!digits.containsOnly ("0123456789.") || digits.removeCharacters (".").isEmpty()
                || digits.indexOfChar ('.') != digits.lastIndexOfChar ('.'))
                return {};
            const auto number = value.getDoubleValue();
            if (control == TrackSound::decay && !percent)
            {
                const double ms = seconds ? number * 1000 : number;
                return std::clamp (10.0 * std::log2 (std::max (8.0, ms) / 8.0), 0.0, 99.0);
            }
            return number - (control == TrackSound::sample ? 1 : 0);
        }

        void closeInput (bool apply)
        {
            if (!input || !input->isVisible())
                return;
            const auto next = parseInput (input->getText());
            input->setVisible (false);
            if (apply && next && isEnabled())
                setValue (*next, juce::sendNotificationSync);
        }
    };

    class SoundDial final : public SoundValueSlider, private juce::Timer
    {
    public:
        void configure (TrackSound::Control id, const juce::String& title)
        {
            control = id;
            setTitle (title);
            setName (title);
            setTooltip ("Double-click to enter a value.");
            setSliderStyle (RotaryVerticalDrag);
            setTextBoxStyle (NoTextBox, false, 0, 0);
            setRange (id == TrackSound::tune ? -24 : id == TrackSound::filter || id == TrackSound::pan ? -100 : 0,
                      id == TrackSound::tune ? 24 : id == TrackSound::sample ? 9 : 100, 1);
            setMouseDragSensitivity (id == TrackSound::sample ? 135 : 160);
            setDoubleClickReturnValue (true, id == TrackSound::decay ? 100 : id == TrackSound::volume ? 80 : 0);
            setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        }

        juce::PopupMenu::Options effectMenuOptions()
        {
            // Keep long-press menus inside the editor on iOS.
            return juce::PopupMenu::Options().withTargetComponent (this).withDeletionCheck (*this)
                .withParentComponent (getTopLevelComponent()).withMaximumNumColumns (1)
                .withMinimumWidth (168).withStandardItemHeight (42);
        }

        std::span<const char* const> effectNames() const
        {
            if (control == TrackSound::filter)
                return TrackSound::filterNames;
            if (control == TrackSound::delay)
                return TrackSound::divisions;
            return control == TrackSound::drive ? TrackSound::driveNames : TrackSound::reverbNames;
        }

        std::function<void (int)> chooseType;
        int effectType = 0;
        bool moduleDial = true, rackDial = false;

        void mouseDown (const juce::MouseEvent& event) override
        {
            stopTimer();
            pendingPress.reset();
            menuPress = false;
            wheelReadout.stopTimer();
            pressed = event.mods.isLeftButtonDown() && !event.mods.isPopupMenu();
            repaint();
            if (chooseType && event.mods.isPopupMenu())
            {
                menuPress = true;
                showTypes();
                return;
            }
            if (chooseType && event.mods.isLeftButtonDown() && event.getNumberOfClicks() == 1)
            {
                pendingPress.emplace (event);
                startTimer (450);
                return;
            }
            juce::Slider::mouseDown (event);
        }
        void mouseDrag (const juce::MouseEvent& event) override
        {
            if (menuPress || (isTimerRunning() && event.getDistanceFromDragStart() < 4))
                return;
            if (pendingPress)
            {
                stopTimer();
                juce::Slider::mouseDown (*pendingPress);
                pendingPress.reset();
            }
            juce::Slider::mouseDrag (event);
        }
        void mouseUp (const juce::MouseEvent& event) override
        {
            stopTimer();
            pressed = false;
            repaint();
            if (!menuPress && !pendingPress)
                juce::Slider::mouseUp (event);
            pendingPress.reset();
            menuPress = false;
        }
        WheelSteps wheelSteps;
        void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
        {
            if (!WheelSteps::vertical (wheel) || event.mods.isShiftDown())
                return juce::Component::mouseWheelMove (event, wheel);
            if (!isEnabled() || wheelController == nullptr || isMouseButtonDown())
                return;
            const int delta = wheelSteps.readContinuous (event, wheel, juce::roundToInt (getMaximum() - getMinimum()));
            if (delta != 0)
                wheelController->wheelEdit (*this, 0, "Adjust " + getName(), [this, delta]
                {
                    wheelReadout.startTimer (550);
                    repaint();
                    setValue (getValue() + delta, juce::sendNotificationSync);
                });
        }

        void paint (juce::Graphics& g) override
        {
            auto area = getLocalBounds().toFloat().reduced (2);
            const int value = juce::roundToInt (getValue());
            const auto fraction = static_cast<float> (valueToProportionOfLength (getValue()));
            const bool sample = control == TrackSound::sample;
            const bool bipolar = getMinimum() < 0;
            const auto label = control == TrackSound::tune ? (value > 0 ? "+" : "") + juce::String (value) + " st"
                             : control == TrackSound::decay ? decayLabel (value)
                             : sample ? juce::String (value + 1).paddedLeft ('0', 2)
                             : bipolar && value == 0 ? juce::String (control == TrackSound::pan ? "C" : "Off")
                             : bipolar ? juce::String (control == TrackSound::pan ? (value < 0 ? "L " : "R ") : (value < 0 ? "LP " : "HP ")) + juce::String (std::abs (value))
                             : juce::String (value) + "%";
            const bool compact = getHeight() < 100;
            // Keep captions close to narrow dials without shrinking the draggable region.
            const bool narrow = !compact && area.getWidth() < 90;
            if (narrow)
                area = area.withSizeKeepingCentre (area.getWidth(), std::min (area.getHeight(), area.getWidth() + 24));
            const bool reveal = moduleDial && (pressed || wheelReadout.isTimerRunning());
            g.setColour (reveal ? Palette::text : Palette::muted);
            g.setFont (font (compact ? 15 : narrow ? 16 : 17, true));
            g.drawFittedText (reveal ? label : getName(), area.removeFromTop (compact ? 16 : 21).toNearestInt(), juce::Justification::centred, 1);
            const auto centre = area.getCentre();
            // Inset only the artwork so the entire dial still responds to gestures.
            const float availableRadius = std::min (area.getWidth(), area.getHeight()) * 0.5f - (compact ? 3 : 6);
            const float radius = std::max (3.0f, availableRadius * (rackDial ? 0.73f : 0.85f));
            const float sweep = moduleDial ? juce::MathConstants<float>::twoPi : juce::MathConstants<float>::pi * 1.5f;
            const float angle = sweep * (fraction - 0.5f);
            const float origin = bipolar ? 0.0f : -sweep / 2;
            const auto [startAngle, endAngle] = std::minmax (origin, angle);
            const auto arc = [&] (float from, float to, juce::Colour colour)
            {
                juce::Path path;
                path.addCentredArc (centre.x, centre.y, radius, radius, 0, from, to, true);
                g.setColour (colour);
                g.strokePath (path, juce::PathStrokeType (moduleDial ? 3.75f : 3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            };
            arc (-sweep / 2, sweep / 2, Palette::border);
            if (startAngle < endAngle)
                arc (startAngle, endAngle, moduleDial ? accent.withAlpha (0.65f) : accent);
            const auto face = area.withSizeKeepingCentre (2 * radius - 6, 2 * radius - 6);
            g.setColour (Palette::app);
            g.fillEllipse (face.translated (0, 2));
            const auto highlight = Palette::raised.brighter (isMouseOver() ? 0.32f : 0.17f);
            const auto inset = moduleDial ? 0.44f : 0.0f;
            g.setGradientFill (juce::ColourGradient (highlight.interpolatedWith (Palette::surface, inset), face.getTopLeft(),
                                                    Palette::surface.interpolatedWith (highlight, inset), face.getBottomRight(), false));
            g.fillEllipse (face);
            if (moduleDial)
            {
                if (startAngle < endAngle)
                {
                    juce::Graphics::ScopedSaveState state (g);
                    juce::Path wedge;
                    wedge.addPieSegment (face, startAngle, endAngle, 0.0f);
                    g.reduceClipRegion (wedge);
                    const float scale = face.getWidth() / (2 * Trail::half);
                    const auto transform = juce::AffineTransform::translation (-Trail::half, -Trail::half)
                        .scaled (angle < origin ? -scale : scale, scale).rotated (angle).translated (centre);
                    g.setColour (accent);
                    g.drawImageTransformed (trail->mask, transform, true);
                }
                g.setColour (accent);
                g.drawLine ({ centre, centre.getPointOnCircumference (radius - 1, angle) }, compact ? 2.0f : 2.5f);
                return;
            }
            if (!compact)
            {
                const int divisions = sample ? 9 : 12;
                for (int i = 0; i <= divisions; ++i)
                {
                    const float tick = sweep * (static_cast<float> (i) / static_cast<float> (divisions) - 0.5f);
                    g.setColour (i == 0 || i == divisions || i * 2 == divisions ? Palette::text : Palette::muted);
                    g.drawLine ({ centre.getPointOnCircumference (radius + 3, tick), centre.getPointOnCircumference (radius + 5, tick) }, 1.4f);
                }
            }
            g.setColour (accent);
            g.drawLine ({ centre.getPointOnCircumference (radius * 0.68f, angle),
                          centre.getPointOnCircumference (radius - 2, angle) }, compact ? 2.0f : 3.5f);
            g.setColour (Palette::text);
            g.setFont (font (sample ? juce::jlimit (11.0f, 20.0f, availableRadius * 0.45f) : juce::jlimit (11.0f, 18.0f, availableRadius * 0.39f), true));
            g.drawFittedText (label, face.reduced (2, 0).toNearestInt(), juce::Justification::centred, 1);
        }

    private:
        // Keep a translucent base across the wedge. Mirror the brighter
        // trailing edge for negative values so it always fades toward zero.
        struct Trail
        {
            static constexpr float half = 96.0f;
            juce::Image mask { juce::Image::SingleChannel, 192, 192, false };
            Trail()
            {
                juce::Image::BitmapData pixels (mask, juce::Image::BitmapData::writeOnly);
                for (int y = 0; y < pixels.height; ++y)
                    for (int x = 0; x < pixels.width; ++x)
                    {
                        float lag = std::atan2 (half - static_cast<float> (x) - 0.5f, half - static_cast<float> (y) - 0.5f);
                        if (lag < 0) lag += juce::MathConstants<float>::twoPi;
                        const float fade = std::max (0.0f, 1.0f - lag / juce::degreesToRadians (120.0f));
                        pixels.getLinePointer (y)[x] = static_cast<juce::uint8> (80.0f + 10.0f * fade);
                    }
            }
        };
        juce::SharedResourcePointer<Trail> trail;
        bool pressed = false;
        juce::TimedCallback wheelReadout { [this]
        {
            wheelReadout.stopTimer();
            repaint();
        } };
        std::optional<juce::MouseEvent> pendingPress;
        bool menuPress = false;
        void timerCallback() override
        {
            stopTimer();
            pendingPress.reset();
            menuPress = true;
            pressed = false;
            repaint();
            if (isShowing() && isEnabled() && isMouseButtonDown())
                showTypes();
        }
        void showTypes()
        {
            juce::PopupMenu menu;
            menu.setLookAndFeel (&getLookAndFeel());
            const auto names = effectNames();
            for (int i = 0; i < static_cast<int> (names.size()); ++i)
                menu.addItem (i + 1, names[static_cast<size_t> (i)], true, i == effectType);
            menu.showMenuAsync (effectMenuOptions(),
                                [safe = juce::Component::SafePointer<SoundDial> (this)] (int choice)
            {
                if (safe != nullptr && safe->isShowing() && choice > 0 && safe->chooseType)
                    safe->chooseType (choice - 1);
            });
        }
    };

    class SoundPanel final : public juce::Component
    {
    public:
        std::function<void (int, int)> change;
        std::function<void (bool)> gesture;
        juce::TextButton moduleSelector;
        enum class Mode { rack, singleTrack };
        std::vector<SoundDial> dials;
        explicit SoundPanel (Mode mode = Mode::rack) : dials (mode == Mode::singleTrack ? 9 : 7)
        {
            addAndMakeVisible (moduleSelector);
            moduleSelector.setTitle ("Sound module");
            moduleSelector.setTooltip ("Choose sound module");
            moduleSelector.getProperties().set ("dropdown", true);
            moduleSelector.getProperties().set ("moduleSelector", true);
            moduleSelector.getProperties().set ("dropdownFontSize", 21.0f);
            moduleSelector.onClick = [this]
            {
                juce::PopupMenu menu;
                menu.setLookAndFeel (&getLookAndFeel());
                for (size_t i = 0; i < TrackSound::names.size(); ++i)
                    menu.addItem (static_cast<int> (i) + 1, TrackSound::names[i], true, static_cast<int> (i) == selectedModule);
                moduleSelector.setToggleState (true, juce::dontSendNotification);
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&moduleSelector).withDeletionCheck (*this)
                                        .withParentComponent (getTopLevelComponent()).withMaximumNumColumns (1)
                                        .withMinimumWidth (juce::jmax (144, moduleSelector.getWidth())).withStandardItemHeight (44),
                                    [safe = juce::Component::SafePointer<SoundPanel> (this)] (int choice)
                {
                    if (safe == nullptr)
                        return;
                    safe->moduleSelector.setToggleState (false, juce::dontSendNotification);
                    if (safe->isShowing() && choice > 0)
                        safe->selectModule (choice - 1);
                });
            };
            constexpr std::array labels { "Sample", "Tune", "Decay", "Filter", "Saturation", "Reverb", "Delay", "Pan", "Volume" };
            constexpr std::array controls { TrackSound::sample, TrackSound::tune, TrackSound::decay, TrackSound::filter,
                                            TrackSound::drive, TrackSound::reverb, TrackSound::delay, TrackSound::pan, TrackSound::volume };
            static_assert (labels.size() == controls.size());
            for (size_t i = 0; i < dials.size(); ++i)
            {
                auto& d = dials[i];
                d.configure (controls[i], labels[i]);
                if (d.control == TrackSound::tune)
                    d.setTooltip ("Pitch and playback speed in semitones. Double-click to enter semitones.");
                if (d.control == TrackSound::decay)
                    d.setTooltip ("Fade each hit to silence. Enter milliseconds, seconds with s, or Full.");
                if (d.control == TrackSound::filter || d.control == TrackSound::drive || d.control == TrackSound::reverb || d.control == TrackSound::delay)
                {
                    const auto type = d.control == TrackSound::filter ? TrackSound::filterType
                                    : d.control == TrackSound::drive ? TrackSound::driveType
                                    : d.control == TrackSound::delay ? TrackSound::division : TrackSound::reverbType;
                    d.chooseType = [this, type] (int value) { change (type, value); };
                }
                d.onValueChange = [this, &d] { change (d.control, juce::roundToInt (d.getValue())); };
                d.onDragStart = [this] { gesture (true); };
                d.onDragEnd = [this] { gesture (false); };
                addAndMakeVisible (d);
            }
        }
        void sync (const TrackSound& sound, juce::Colour colour)
        {
            selectedModule = sound.selected;
            moduleSelector.setButtonText (sound.name());
            moduleSelector.setColour (juce::TextButton::buttonOnColourId, colour);
            moduleSelector.setColour (juce::PopupMenu::highlightedTextColourId, colour);
            const auto& p = sound.current();
            const std::array values { p.sampleIndex, p.semitones, p.decayAmount, p.tone, p.saturation, sound.room, sound.echo, sound.balance, sound.level };
            for (size_t i = 0; i < dials.size(); ++i)
            {
                auto& dial = dials[i];
                if (dial.chooseType)
                {
                    dial.setColour (juce::PopupMenu::highlightedTextColourId, colour);
                    dial.effectType = dial.control == TrackSound::filter ? sound.filterMode
                                    : dial.control == TrackSound::drive ? sound.driveMode
                                    : dial.control == TrackSound::delay ? sound.sync : sound.reverbMode;
                    const auto names = dial.effectNames();
                    dial.setTooltip (juce::String (names[static_cast<size_t> (dial.effectType)]) + " · Right-click or hold to change. Double-click to enter a value.");
                }
                dials[i].accent = colour;
                dials[i].setValue (values[i], juce::dontSendNotification);
            }
            repaint();
        }
        void resized() override
        {
            auto area = getLocalBounds();
            const bool singleTrack = dials.size() == 9;
            if (!singleTrack || area.getWidth() >= 720)
            {
                if (singleTrack)
                    area = area.withSizeKeepingCentre (area.getWidth(), std::min (112, area.getHeight()));
                auto selector = area.removeFromLeft (juce::jlimit (112, 180, area.getWidth() / (singleTrack ? 9 : 7)));
                moduleSelector.setBounds (selector.withSizeKeepingCentre (selector.getWidth() - 6, Layout::touchTarget));
                for (size_t i = 0; i < dials.size(); ++i)
                    dials[i].setBounds (area.removeFromLeft (area.getWidth() / static_cast<int> (dials.size() - i)));
                return;
            }
            auto header = area.removeFromTop (42);
            moduleSelector.setBounds (header.removeFromLeft (juce::jlimit (116, 240, header.getWidth() / 4)).reduced (3, 0));
            area.removeFromTop (4);
            constexpr int columns = 5;
            const int rows = (static_cast<int> (dials.size()) + columns - 1) / columns;
            for (int row = 0; row < rows; ++row)
            {
                auto line = area.removeFromTop (area.getHeight() / (rows - row));
                const int remaining = std::min (columns, static_cast<int> (dials.size()) - row * columns);
                line = line.withSizeKeepingCentre (line.getWidth() * remaining / columns, line.getHeight());
                for (int column = 0; column < remaining; ++column)
                    dials[static_cast<size_t> (row * columns + column)].setBounds (line.removeFromLeft (line.getWidth() / (remaining - column)));
            }
        }
        void selectModule (int index)
        {
            if (index != selectedModule && juce::isPositiveAndBelow (index, static_cast<int> (TrackSound::names.size())) && change)
                change (TrackSound::module, index);
        }

    private:
        int selectedModule = 0;
    };
}
