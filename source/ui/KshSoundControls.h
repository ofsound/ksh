#pragma once
#include "KshStyle.h"
#include "KshLayout.h"
#include "../engine/KshTypes.h"

namespace ksh::ui
{
    class SoundDial final : public juce::Slider, private juce::Timer
    {
    public:
        void configure (TrackSound::Control id, const juce::String& title)
        {
            control = id;
            setTitle (title);
            setName (title);
            setSliderStyle (id == TrackSound::volume ? LinearVertical : RotaryVerticalDrag);
            setTextBoxStyle (NoTextBox, false, 0, 0);
            setRange (id == TrackSound::tune ? -24 : id == TrackSound::filter || id == TrackSound::pan ? -100 : 0,
                      id == TrackSound::tune ? 24 : id == TrackSound::sample ? 9 : id == TrackSound::division ? 5 : 100, 1);
            setMouseDragSensitivity (id == TrackSound::sample ? 135 : 160);
            setDoubleClickReturnValue (true, id == TrackSound::decay ? 100 : id == TrackSound::volume ? 80 : id == TrackSound::division ? 3 : 0);
            setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        }

        std::function<void (int)> chooseType;
        int effectType = 0;

        void mouseDown (const juce::MouseEvent& event) override
        {
            stopTimer();
            pendingPress.reset();
            menuPress = false;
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
            if (!menuPress && !pendingPress)
                juce::Slider::mouseUp (event);
            pendingPress.reset();
            menuPress = false;
        }
        EditorController* wheelController = nullptr;
        WheelSteps wheelSteps;
        void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
        {
            if (!WheelSteps::vertical (wheel) || event.mods.isShiftDown())
                return juce::Component::mouseWheelMove (event, wheel);
            if (!isEnabled() || wheelController == nullptr || isMouseButtonDown())
                return;
            const int delta = wheelSteps.read (event, wheel, getMaximum() <= 24 ? 1 : 5);
            if (delta != 0)
                wheelController->wheelEdit (*this, 0, "Adjust " + getName(), [this, delta]
                {
                    setValue (getValue() + delta, juce::sendNotificationSync);
                });
        }

        static juce::String decayLabel (int value)
        {
            if (value == 100)
                return "Full";
            const double seconds = TrackSound::Patch::decaySeconds (value);
            return seconds < 1.0 ? juce::String (juce::roundToInt (seconds * 1000)) + " ms" : juce::String (seconds, 2) + " s";
        }

        juce::Colour accent;
        TrackSound::Control control = TrackSound::sample;

        void paint (juce::Graphics& g) override
        {
            auto area = getLocalBounds().toFloat().reduced (2);
            const int value = juce::roundToInt (getValue());
            const auto fraction = static_cast<float> (valueToProportionOfLength (getValue()));
            const bool big = control == TrackSound::sample;
            const bool fader = control == TrackSound::volume;
            const bool bipolar = getMinimum() < 0;
            const auto label = control == TrackSound::division ? juce::String (TrackSound::divisions[static_cast<size_t> (value)])
                             : control == TrackSound::tune ? (value > 0 ? "+" : "") + juce::String (value) + " st"
                             : control == TrackSound::decay ? decayLabel (value)
                             : big ? juce::String (value + 1).paddedLeft ('0', 2)
                             : bipolar && value == 0 ? juce::String (control == TrackSound::pan ? "C" : "Off")
                             : bipolar ? juce::String (control == TrackSound::pan ? (value < 0 ? "L " : "R ") : (value < 0 ? "LP " : "HP ")) + juce::String (std::abs (value))
                             : juce::String (value) + "%";
            const bool compact = getHeight() < 100;
            if (!fader)
            {
                // Keep captions close to narrow dials without shrinking the draggable region.
                const bool narrow = !compact && area.getWidth() < 90;
                if (narrow)
                    area = area.withSizeKeepingCentre (area.getWidth(), std::min (area.getHeight(), area.getWidth() + 24));
                text (g, getName(), area.removeFromTop (compact ? 16 : 21), compact ? 13 : narrow ? 14 : 15, Palette::muted, true);
            }
            else
                text (g, label, area.removeFromBottom (20), 15, Palette::text, true);
            const auto centre = area.getCentre();
            if (fader)
            {
                auto track = area.withSizeKeepingCentre (6, std::max (1.0f, area.getHeight() - 18));
                g.setColour (Palette::app);
                g.fillRoundedRectangle (track, 3);
                const float y = track.getBottom() - fraction * track.getHeight();
                g.setColour (accent);
                g.fillRoundedRectangle (track.withTop (y), 3);
                auto cap = track.withSizeKeepingCentre (38, 18).withCentre ({ centre.x, y });
                controlSurface (g, cap, isMouseButtonDown(), isMouseOver());
                g.setColour (accent);
                g.fillRect (cap.reduced (4, 8));
                return;
            }
            const float radius = std::max (3.0f, std::min (area.getWidth(), area.getHeight()) * 0.5f - (compact ? 3 : 6));
            constexpr float sweep = juce::MathConstants<float>::pi * 1.5f;
            const float angle = sweep * (fraction - 0.5f);
            const auto arc = [&] (float from, float to, juce::Colour colour)
            {
                juce::Path path;
                path.addCentredArc (centre.x, centre.y, radius, radius, 0, from, to, true);
                g.setColour (colour);
                g.strokePath (path, juce::PathStrokeType (3, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            };
            arc (-sweep / 2, sweep / 2, Palette::border);
            arc (bipolar ? 0 : -sweep / 2, angle, accent);
            const auto face = area.withSizeKeepingCentre (2 * radius - 6, 2 * radius - 6);
            g.setColour (Palette::app);
            g.fillEllipse (face.translated (0, 2));
            g.setGradientFill (juce::ColourGradient (Palette::raised.brighter (isMouseOver() ? 0.32f : 0.17f), face.getTopLeft(),
                                                    Palette::surface, face.getBottomRight(), false));
            g.fillEllipse (face);
            if (!compact)
            {
                const int divisions = big ? 9 : 12;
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
            text (g, label, face.reduced (2, 0), big ? std::min (32.0f, radius * 0.72f) : juce::jlimit (11.0f, 18.0f, radius * 0.39f), Palette::text, true);
        }

    private:
        std::optional<juce::MouseEvent> pendingPress;
        bool menuPress = false;
        void timerCallback() override
        {
            stopTimer();
            pendingPress.reset();
            menuPress = true;
            if (isShowing() && isEnabled() && isMouseButtonDown())
                showTypes();
        }
        void showTypes()
        {
            juce::PopupMenu menu;
            menu.setLookAndFeel (&getLookAndFeel());
            const auto& names = control == TrackSound::drive ? TrackSound::driveNames : TrackSound::reverbNames;
            for (int i = 0; i < static_cast<int> (names.size()); ++i)
                menu.addItem (i + 1, names[static_cast<size_t> (i)], true, i == effectType);
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withDeletionCheck (*this).withStandardItemHeight (42),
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
        std::array<SoundDial, 8> dials;
        bool vertical = false;
        static constexpr int stackedHeight = 560;

        juce::Rectangle<int> mixBounds() const
        {
            auto area = getLocalBounds();
            if (getHeight() < stackedHeight)
                return area.withTrimmedTop (46).removeFromRight (std::min (90, area.getWidth() / 2));
            return area.removeFromBottom (std::clamp (area.getHeight() / 4, 160, 250));
        }

        SoundPanel()
        {
            addAndMakeVisible (moduleSelector);
            moduleSelector.setTitle ("Sound module");
            moduleSelector.setTooltip ("Choose sound module");
            moduleSelector.getProperties().set ("dropdown", true);
            moduleSelector.getProperties().set ("moduleSelector", true);
            moduleSelector.getProperties().set ("dropdownFontSize", 15.0f);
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
            constexpr std::array labels { "Sample", "Tune", "Decay", "DJ Filter", "Saturation", "Reverb", "Delay", "Sync" };
            constexpr std::array controls { TrackSound::sample, TrackSound::tune, TrackSound::decay, TrackSound::filter,
                                            TrackSound::drive, TrackSound::reverb, TrackSound::delay, TrackSound::division };
            static_assert (controls.size() == std::tuple_size_v<decltype (dials)> && labels.size() == controls.size());
            for (size_t i = 0; i < dials.size(); ++i)
            {
                auto& d = dials[i];
                d.configure (controls[i], labels[i]);
                if (d.control == TrackSound::tune)
                    d.setTooltip ("Pitch and playback speed in semitones. Double-tap to reset.");
                if (d.control == TrackSound::decay)
                    d.setTooltip ("Fade each hit to silence. Double-tap for the full sample.");
                if (d.control == TrackSound::drive || d.control == TrackSound::reverb)
                {
                    const auto type = d.control == TrackSound::drive ? TrackSound::driveType : TrackSound::reverbType;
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
            const auto& p = sound.current();
            const std::array values { p.sampleIndex, p.semitones, p.decayAmount, p.tone, p.saturation, sound.room, sound.echo, sound.sync };
            for (size_t i = 0; i < dials.size(); ++i)
            {
                auto& dial = dials[i];
                if (dial.chooseType)
                {
                    const bool drive = dial.control == TrackSound::drive;
                    dial.effectType = drive ? sound.driveMode : sound.reverbMode;
                    const auto& names = drive ? TrackSound::driveNames : TrackSound::reverbNames;
                    dial.setTooltip (juce::String (names[static_cast<size_t> (dial.effectType)]) + " · Right-click or hold to change");
                }
                dials[i].accent = colour;
                dials[i].setValue (values[i], juce::dontSendNotification);
            }
            repaint();
        }
        void resized() override
        {
            auto area = getLocalBounds();
            auto header = area.removeFromTop (vertical && getHeight() >= stackedHeight ? Layout::touchTarget : 42);
            if (!vertical)
                header = header.removeFromLeft (juce::jlimit (116, 240, header.getWidth() / 4));
            moduleSelector.setBounds (header.reduced (3, 0));
            area.removeFromTop (4);
            if (vertical)
            {
                if (getHeight() < stackedHeight)
                    area.removeFromRight (mixBounds().getWidth());
                else
                    area.removeFromBottom (mixBounds().getHeight());
            }
            const int columns = vertical ? 2 : area.getWidth() < 720 ? 4 : 8;
            const int rows = static_cast<int> (dials.size()) / columns;
            for (int row = 0; row < rows; ++row)
            {
                auto line = area.removeFromTop (area.getHeight() / (rows - row));
                for (int column = 0; column < columns; ++column)
                    dials[static_cast<size_t> (row * columns + column)].setBounds (line.removeFromLeft (line.getWidth() / (columns - column)));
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
