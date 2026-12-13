#pragma once
#include "KshStyle.h"
#include "KshEditorController.h"
#include "../engine/KshTypes.h"

namespace ksh::ui
{
    class SoundDial final : public juce::Slider
    {
    public:
        void configure (TrackSound::Control id, const juce::String& title)
        {
            control = id;
            setTitle (title);
            setName (title);
            setSliderStyle (id == TrackSound::volume ? LinearVertical : RotaryVerticalDrag);
            setTextBoxStyle (NoTextBox, false, 0, 0);
            setRange (id == TrackSound::filter || id == TrackSound::pan ? -100 : 0,
                      id == TrackSound::sample ? 9 : id == TrackSound::division ? 5 : 100, 1);
            setMouseDragSensitivity (id == TrackSound::sample ? 135 : 160);
            setDoubleClickReturnValue (true, id == TrackSound::volume ? 80 : id == TrackSound::division ? 3 : 0);
            setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        }

        EditorController* wheelController = nullptr;
        WheelSteps wheelSteps;
        void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
        {
            if (!WheelSteps::vertical (wheel) || event.mods.isShiftDown())
                return juce::Component::mouseWheelMove (event, wheel);
            if (!isEnabled() || wheelController == nullptr || isMouseButtonDown())
                return;
            const int delta = wheelSteps.read (event, wheel, getMaximum() <= 9 ? 1 : 5);
            if (delta != 0)
                wheelController->wheelEdit (*this, 0, "Adjust " + getName(), [this, delta]
                {
                    setValue (getValue() + delta, juce::sendNotificationSync);
                });
        }

        bool verticalStrip = false;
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
                             : big ? juce::String (value + 1).paddedLeft ('0', 2)
                             : bipolar && value == 0 ? juce::String (control == TrackSound::pan ? "C" : "Off")
                             : bipolar ? juce::String (control == TrackSound::pan ? (value < 0 ? "L " : "R ") : (value < 0 ? "LP " : "HP ")) + juce::String (std::abs (value))
                             : juce::String (value) + "%";
            const bool inlineLabel = verticalStrip && getHeight() < (big ? 65 : 84);
            if (inlineLabel)
            {
                area = area.withSizeKeepingCentre (std::min (area.getWidth(), 164.0f), area.getHeight());
                auto labels = area.removeFromRight (area.getWidth() * 0.55f);
                text (g, getName(), big ? labels : labels.removeFromTop (labels.getHeight() * 0.5f), 13, Palette::muted, true);
                if (!big)
                    text (g, label, labels, 14, Palette::text, true);
            }
            else if (!fader)
                text (g, getName(), area.removeFromTop (19), 13, Palette::muted, true);
            if (!big && !inlineLabel)
                text (g, label, area.removeFromBottom (19), 14, Palette::text, true);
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
            const float radius = std::max (3.0f, std::min ({ area.getWidth() * 0.5f - 5, area.getHeight() * 0.5f - 5, big ? 72.0f : 38.0f }));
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
            g.setColour (isMouseOver() ? Palette::raised.brighter (0.1f) : Palette::raised);
            g.fillEllipse (area.withSizeKeepingCentre (2 * radius - 5, 2 * radius - 5));
            if (big)
            {
                for (int i = 0; i < 10; ++i)
                {
                    g.setColour (i == value ? Palette::text : Palette::muted);
                    g.fillEllipse (area.withSizeKeepingCentre (4, 4).withCentre (centre.getPointOnCircumference (radius, sweep * (static_cast<float> (i) / 9 - 0.5f))));
                }
                text (g, label, area, std::min (34.0f, radius * 0.7f), Palette::text, true);
            }
            g.setColour (accent);
            g.drawLine ({ centre.getPointOnCircumference (radius * (big ? 0.65f : 0.24f), angle),
                          centre.getPointOnCircumference (radius * 0.86f, angle) }, 3);
        }
    };

    class SoundPanel final : public juce::Component
    {
    public:
        std::function<void (int, int)> change;
        std::function<void (bool)> gesture;
        std::array<juce::TextButton, 4> buttons;
        std::array<SoundDial, 6> dials;
        bool vertical = false;
        static constexpr int stackedHeight = 560;

        juce::Rectangle<int> mixBounds() const
        {
            auto area = getLocalBounds();
            if (getHeight() < stackedHeight)
                return area.withTrimmedTop (46).removeFromRight (std::min (90, area.getWidth() / 3));
            return area.removeFromBottom (std::min (area.getHeight() - 340, area.getHeight() * 34 / 100));
        }

        SoundPanel()
        {
            for (size_t i = 0; i < buttons.size(); ++i)
            {
                auto& b = buttons[i];
                b.setButtonText (TrackSound::names[i]);
                b.setTitle (b.getButtonText());
                b.setToggleable (true);
                b.onClick = [this, i] { change (TrackSound::module, static_cast<int> (i)); };
                addAndMakeVisible (b);
            }
            constexpr std::array labels { "Sample", "DJ Filter", "Saturation", "Reverb", "Delay", "Sync" };
            for (size_t i = 0; i < dials.size(); ++i)
            {
                auto& d = dials[i];
                d.configure (static_cast<TrackSound::Control> (i + 1), labels[i]);
                d.onValueChange = [this, &d] { change (d.control, juce::roundToInt (d.getValue())); };
                d.onDragStart = [this] { gesture (true); };
                d.onDragEnd = [this] { gesture (false); };
                addAndMakeVisible (d);
            }
        }
        void sync (const TrackSound& sound, juce::Colour colour)
        {
            for (size_t i = 0; i < buttons.size(); ++i)
            {
                buttons[i].setColour (juce::TextButton::buttonOnColourId, colour);
                buttons[i].setToggleState (static_cast<int> (i) == sound.selected, juce::dontSendNotification);
            }
            const auto& p = sound.current();
            const std::array values { p.sampleIndex, p.tone, p.saturation, sound.room, sound.echo, sound.sync };
            for (size_t i = 0; i < dials.size(); ++i)
            {
                dials[i].accent = colour;
                dials[i].setValue (values[i], juce::dontSendNotification);
            }
            repaint();
        }
        void resized() override
        {
            auto area = getLocalBounds();
            if (vertical)
            {
                const bool sideMix = getHeight() < stackedHeight;
                const int columns = sideMix ? 4 : 2;
                for (int lineIndex = 0; lineIndex < 4 / columns; ++lineIndex)
                {
                    auto line = area.removeFromTop (42);
                    for (int col = 0; col < columns; ++col)
                        buttons[static_cast<size_t> (lineIndex * columns + col)].setBounds (line.removeFromLeft (line.getWidth() / (columns - col)).reduced (1));
                }
                area.removeFromTop (4);
                if (sideMix)
                    area.removeFromRight (mixBounds().getWidth());
                else
                    area.removeFromBottom (mixBounds().getHeight());
                const int extra = juce::jlimit (0, 42, area.getHeight() - 6 * 84);
                for (int i = 0; i < 6; ++i)
                    dials[static_cast<size_t> (i)].setBounds (area.removeFromTop (i == 0 ? (area.getHeight() - extra) / 6 + extra : area.getHeight() / (6 - i)));
                return;
            }
            auto header = area.removeFromTop (42);
            for (int i = 0; i < 4; ++i)
                buttons[static_cast<size_t> (i)].setBounds (header.removeFromLeft (header.getWidth() / (4 - i)).reduced (3, 0));
            area.removeFromTop (4);
            dials[0].setBounds (area.removeFromLeft (area.getWidth() / 4));
            for (int i = 1; i < 6; ++i)
                dials[static_cast<size_t> (i)].setBounds (area.removeFromLeft (area.getWidth() / (6 - i)));
        }
    };
}
