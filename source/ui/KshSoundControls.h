#pragma once
#include "KshChoiceList.h"
#include "KshLayout.h"
#include "../engine/KshTypes.h"
#include "../engine/KshSoundEngine.h"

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

    class SoundDial final : public juce::Slider, private juce::Timer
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

        void configure (TrackSound::Control id, const juce::String& title)
        {
            control = id;
            setTitle (title);
            setName (title);
            setWantsKeyboardFocus (id == TrackSound::sample);
            setTooltip (id == TrackSound::sample ? "Drag vertically or use the +/- buttons and arrow keys to choose a sample. Double-click to reset."
                                                 : "Double-click to reset.");
            setSliderStyle (id == TrackSound::decay ? RotaryHorizontalDrag : RotaryVerticalDrag);
            setTextBoxStyle (NoTextBox, false, 0, 0);
            setRange (id == TrackSound::tune ? -24 : id == TrackSound::filter || id == TrackSound::pan ? -100 : 0,
                      id == TrackSound::tune ? 24 : id == TrackSound::sample ? 9 : 100, 1);
            setMouseDragSensitivity (id == TrackSound::sample ? 135 : 160);
            setDoubleClickReturnValue (true, id == TrackSound::decay ? 100 : id == TrackSound::volume ? 80 : 0);
            setMouseCursor (id == TrackSound::decay ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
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
            if (control == TrackSound::decay)
                return TrackSound::slopeNames;
            if (control == TrackSound::filter)
                return TrackSound::filterNames;
            if (control == TrackSound::delay)
                return TrackSound::divisions;
            return control == TrackSound::drive ? TrackSound::driveNames : TrackSound::reverbNames;
        }

        std::function<void (int)> chooseType, chooseResonance;
        int resonanceAmount = 0;
        int effectType = 0;
        bool moduleDial = true, rackDial = false;

        int sampleButtonWidth() const { return std::clamp ((getWidth() - 48) / 2, 42, 58); }

        void stepSample (int delta)
        {
            if (wheelController)
                wheelController->finishWheelEdit();
            setValue (getValue() + delta, juce::sendNotificationSync);
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (control != TrackSound::sample || !isEnabled() || isMouseButtonDown()
                || (key != juce::KeyPress::upKey && key != juce::KeyPress::downKey))
                return juce::Slider::keyPressed (key);
            stepSample (key == juce::KeyPress::upKey ? 1 : -1);
            return true;
        }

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
            if (chooseType && !event.source.isMouse() && event.mods.isLeftButtonDown() && event.getNumberOfClicks() == 1)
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
            if (control == TrackSound::decay && pressed && waveform != nullptr)
            {
                if (!event.mouseWasDraggedSinceMouseDown()) return;
                const auto plot = decayBounds();
                const double t = std::clamp ((event.position.x - plot.getX()) / plot.getWidth(), 0.0f, 1.0f);
                const double time = std::max (TrackSound::Patch::decaySeconds (0), t * sampleDuration);
                const double amount = 10 * std::log2 (time / TrackSound::Patch::decaySeconds (0));
                setValue (t >= 1 ? 100 : std::clamp (juce::roundToInt (amount), 0, 99), juce::sendNotificationSync);
                return;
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

        void setDecaySample (const TrackSound& sound)
        {
            waveform = &SoundEngine::waveform (static_cast<size_t> (sound.selected * 10 + sound.current().sampleIndex));
            sampleDuration = waveform->seconds / SoundEngine::playbackSpeed (sound.current().semitones);
        }

        juce::Rectangle<float> decayBounds() const
        {
            auto box = getLocalBounds().toFloat().reduced (2);
            box.removeFromTop (getHeight() < 100 ? 16 : 21);
            box = box.reduced (4, 4);
            return box.withSizeKeepingCentre (std::max (1.0f, box.getWidth()), std::max (1.0f, box.getHeight() * (rackDial ? 0.78f : 0.88f)));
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
            const bool reveal = !sample && moduleDial && (pressed || wheelReadout.isTimerRunning());
            g.setColour (reveal ? Palette::text : Palette::muted);
            g.setFont (font (compact ? 15 : narrow ? 16 : 17, true));
            auto caption = area.removeFromTop (compact ? 16 : 21);
            const auto centre = area.getCentre();
            // Inset only the artwork so the entire dial still responds to gestures.
            const float availableRadius = std::min (area.getWidth(), area.getHeight()) * 0.5f - (compact ? 3 : 6);
            const float radius = std::max (3.0f, availableRadius * (rackDial ? 0.73f : 0.85f));
            if (rackDial)
            {
                const float dialTop = centre.y - radius - 1.875f;
                caption = caption.withCentre ({ centre.x, (dialTop - 3.0f) * 0.5f });
            }
            g.drawFittedText (reveal ? label : getName(), caption.toNearestInt(), juce::Justification::centred, 1);
            if (control == TrackSound::decay)
            {
                paintDecay (g, value);
                return;
            }
            if (sample)
            {
                const auto number = area.reduced (static_cast<float> (sampleButtonWidth()), 0);
                g.setFont (font (std::min (27.0f, number.getWidth() * 0.55f), true));
                g.setColour (pressed ? Palette::text : accent);
                g.drawFittedText (label, number.toNearestInt(), juce::Justification::centred, 1);
                return;
            }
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
            const float diameter = 2 * radius - (moduleDial ? 3.5f : 3.0f);
            const auto face = area.withSizeKeepingCentre (diameter, diameter);
            const auto highlight = Palette::raised.brighter (isMouseOver() ? 0.32f : 0.17f);
            const auto inset = moduleDial ? 0.44f : 0.0f;
            g.setGradientFill (juce::ColourGradient (highlight.interpolatedWith (Palette::surface, inset), face.getTopLeft(),
                                                    Palette::surface.interpolatedWith (highlight, inset), face.getBottomRight(), false));
            g.fillEllipse (face);
            if (moduleDial)
            {
                constexpr float innerRatio = 0.67f;
                const float inner = diameter * 0.5f * innerRatio;
                if (startAngle < endAngle)
                {
                    juce::Graphics::ScopedSaveState state (g);
                    juce::Path wedge;
                    wedge.addPieSegment (face, startAngle, endAngle, innerRatio);
                    g.reduceClipRegion (wedge);
                    const float scale = face.getWidth() / (2 * Trail::half);
                    const auto transform = juce::AffineTransform::translation (-Trail::half, -Trail::half)
                        .scaled (angle < origin ? -scale : scale, scale).rotated (angle).translated (centre);
                    g.setColour (accent);
                    g.drawImageTransformed (trail->mask, transform, true);
                }
                g.setColour (accent);
                if (startAngle < endAngle)
                    g.drawLine ({ centre.getPointOnCircumference (inner, origin), centre.getPointOnCircumference (radius - 1, origin) }, 1.0f);
                g.drawLine ({ centre.getPointOnCircumference (inner, angle), centre.getPointOnCircumference (radius - 1, angle) }, compact ? 2.0f : 2.5f);
                return;
            }
            if (!compact)
            {
                constexpr int divisions = 12;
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
            g.setFont (font (juce::jlimit (11.0f, 18.0f, availableRadius * 0.39f), true));
            g.drawFittedText (label, face.reduced (2, 0).toNearestInt(), juce::Justification::centred, 1);
        }

    private:
        const SoundEngine::Waveform* waveform = nullptr;
        double sampleDuration = 0;

        void paintDecay (juce::Graphics& g, int amount) const
        {
            if (waveform == nullptr || sampleDuration <= 0) return;
            const auto plot = decayBounds();
            const float mid = plot.getCentreY(), amplitude = plot.getHeight() / 2;
            const double duration = TrackSound::Patch::decaySeconds (amount);
            const auto gain = [&] (double t)
            {
                return amount == 100 ? 1.0f : static_cast<float> (SoundEngine::decayGain (1 - t * sampleDuration / duration, effectType));
            };
            const auto& peaks = waveform->peaks;
            const auto columns = std::clamp<size_t> (static_cast<size_t> (plot.getWidth() * 2), 1, peaks.size());
            const float width = plot.getWidth() / static_cast<float> (columns);
            g.setColour (Palette::muted.withAlpha (0.45f));
            g.drawLine (plot.getX(), mid, plot.getRight(), mid);
            for (size_t i = 0; i < columns; ++i)
            {
                float lo = 0, hi = 0;
                for (size_t j = i * peaks.size() / columns; j < (i + 1) * peaks.size() / columns; ++j)
                {
                    lo = std::min (lo, peaks[j].low);
                    hi = std::max (hi, peaks[j].high);
                }
                const float x = plot.getX() + static_cast<float> (i) * width;
                const float level = gain ((static_cast<double> (i) + 0.5) / static_cast<double> (columns));
                g.setColour (accent.withAlpha (0.24f + 0.49f * level));
                g.fillRect (x, mid - hi * amplitude, width, (hi - lo) * amplitude);
            }
            const double end = amount == 100 ? 1.0 : std::min (1.0, duration / sampleDuration);
            const auto point = [&] (double t)
            {
                return juce::Point<float> (plot.getX() + static_cast<float> (t) * plot.getWidth(), mid - amplitude * gain (t));
            };
            juce::Path curve;
            curve.startNewSubPath (point (0));
            for (int i = 1; i <= 64; ++i) curve.lineTo (point (end * i / 64));
            if (end < 1) curve.lineTo (plot.getRight(), mid);
            g.setColour (accent.interpolatedWith (Palette::text, pressed ? 0.85f : 0.45f));
            g.strokePath (curve, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved));
            g.fillRect (juce::Rectangle<float> (6, 6).withCentre (point (end)));
        }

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
            if (control == TrackSound::decay)
                menu.addSectionHeader ("Decay slope");
            const auto names = effectNames();
            for (int i = 0; i < static_cast<int> (names.size()); ++i)
                menu.addItem (i + 1, names[static_cast<size_t> (i)], true, i == effectType);
            if (chooseResonance)
            {
                juce::PopupMenu resonance;
                for (size_t i = 0; i < TrackSound::resonanceNames.size(); ++i)
                    resonance.addItem (100 + static_cast<int> (i), TrackSound::resonanceNames[i], true, static_cast<int> (i) == resonanceAmount);
                menu.addSeparator();
                menu.addSubMenu ("Resonance", std::move (resonance));
            }
            menu.showMenuAsync (effectMenuOptions(),
                                [safe = juce::Component::SafePointer<SoundDial> (this)] (int choice)
            {
                if (!safe || !safe->isShowing()) return;
                if (choice >= 100 && safe->chooseResonance)
                    safe->chooseResonance (choice - 100);
                else if (choice > 0 && safe->chooseType)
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
        static constexpr int minimumSampleWidth = 3 * 42;
        static int selectorWidth (int width) { return std::clamp (width / 9, 112, 180); }
        static int sampleWidth (int width) { return std::clamp (width / 6, minimumSampleWidth, 184); }
        static int dialWidth (int width) { return (width - selectorWidth (width) - sampleWidth (width)) / 8; }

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
                juce::StringArray items;
                for (auto name : TrackSound::names) items.add (name);
                moduleList.open (std::move (items), selectedModule, [this] (int index) { selectModule (index); });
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
                    d.setTooltip ("Pitch and playback speed in semitones. Double-click to reset.");
                if (d.control == TrackSound::decay)
                    d.chooseType = [this] (int value) { change (TrackSound::decaySlope, value); };
                if (d.control == TrackSound::filter)
                    d.chooseResonance = [this] (int value) { change (TrackSound::resonance, value); };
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
            for (auto* button : { &previousSample, &nextSample })
            {
                const int delta = button == &previousSample ? -1 : 1;
                button->setTitle (delta < 0 ? "Previous sample" : "Next sample");
                button->setMouseCursor (juce::MouseCursor::PointingHandCursor);
                button->setViewportIgnoreDragFlag (true);
                button->setWantsKeyboardFocus (false);
                button->onClick = [this, delta] { dials.front().stepSample (delta); };
                dials.front().addAndMakeVisible (button);
            }
        }
        void sync (const TrackSound& sound, juce::Colour colour)
        {
            selectedModule = sound.selected;
            moduleSelector.setButtonText (sound.name());
            moduleSelector.setColour (juce::TextButton::buttonOnColourId, colour);
            moduleSelector.setColour (juce::PopupMenu::highlightedTextColourId, colour);
            const auto& p = sound.current();
            dials[2].setDecaySample (sound);
            previousSample.accent = nextSample.accent = colour;
            previousSample.setEnabled (p.sampleIndex > 0);
            nextSample.setEnabled (p.sampleIndex < dials.front().getMaximum());
            const std::array values { p.sampleIndex, p.semitones, p.decayAmount, p.tone, p.saturation, sound.room, sound.echo, sound.balance, sound.level };
            for (size_t i = 0; i < dials.size(); ++i)
            {
                auto& dial = dials[i];
                if (dial.chooseType)
                {
                    dial.setColour (juce::PopupMenu::highlightedTextColourId, colour);
                    dial.resonanceAmount = sound.resonanceAmount;
                    dial.effectType = dial.control == TrackSound::decay ? sound.slope
                                    : dial.control == TrackSound::filter ? sound.filterMode
                                    : dial.control == TrackSound::drive ? sound.driveMode
                                    : dial.control == TrackSound::delay ? sound.sync : sound.reverbMode;
                    const auto names = dial.effectNames();
                    auto description = juce::String (names[static_cast<size_t> (dial.effectType)]);
                    if (dial.control == TrackSound::decay) description += " slope. Drag left to shorten or right to extend the tail.";
                    if (dial.control == TrackSound::filter)
                        description += " - Resonance: " + juce::String (TrackSound::resonanceNames[static_cast<size_t> (sound.resonanceAmount)]);
                    dial.setTooltip (description + " - Right-click or touch and hold to change. Double-click to reset.");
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
                const int width = area.getWidth();
                const int sample = sampleWidth (width);
                auto selector = area.removeFromLeft (singleTrack ? selectorWidth (width) : std::clamp (width / 7, 112, 180));
                moduleSelector.setBounds (selector.withSizeKeepingCentre (selector.getWidth() - 6, Layout::touchTarget));
                placeSample (area.removeFromLeft (sample));
                for (size_t i = 1; i < dials.size(); ++i)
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
                if (row == 0)
                    placeSample (line.removeFromLeft (std::max (minimumSampleWidth, line.getWidth() / columns)));
                for (int column = row == 0 ? 1 : 0; column < remaining; ++column)
                    dials[static_cast<size_t> (row * columns + column)].setBounds (line.removeFromLeft (line.getWidth() / (remaining - column)));
            }
        }
        void selectModule (int index)
        {
            if (index != selectedModule && juce::isPositiveAndBelow (index, static_cast<int> (TrackSound::names.size())) && change)
                change (TrackSound::module, index);
        }

    private:
        struct SampleButton final : juce::TextButton
        {
            using juce::TextButton::TextButton;

            juce::Colour accent;

            void paintButton (juce::Graphics& g, bool hover, bool down) override
            {
                const auto bounds = getLocalBounds().toFloat();
                // Move only the glyph toward the sample number, preserving the full tap target.
                const float offset = (static_cast<float> (getParentWidth()) * 0.5f - getBounds().toFloat().getCentreX()) * 0.12f;
                const auto centre = bounds.getCentre().translated (offset, 0.0f);
                const float span = std::min (bounds.getWidth(), bounds.getHeight()) * 0.27f;
                const float stroke = span * 0.22f;
                g.setColour (!isEnabled() ? accent.withMultipliedAlpha (0.35f)
                                         : accent.interpolatedWith (Palette::text, down ? 0.65f : hover ? 0.25f : 0.0f));
                g.fillRoundedRectangle (juce::Rectangle<float> (span, stroke).withCentre (centre), stroke * 0.3f);
                if (getButtonText() == "+")
                    g.fillRoundedRectangle (juce::Rectangle<float> (stroke, span).withCentre (centre), stroke * 0.3f);
            }
        };

        SampleButton previousSample { "-" }, nextSample { "+" };

        void placeSample (juce::Rectangle<int> bounds)
        {
            auto& sample = dials.front();
            sample.setBounds (bounds);
            const int width = sample.sampleButtonWidth();
            auto buttons = sample.getLocalBounds().withTrimmedTop (bounds.getHeight() < 100 ? 16 : 21);
            buttons = buttons.withSizeKeepingCentre (bounds.getWidth(), std::min (width, buttons.getHeight()));
            previousSample.setBounds (buttons.removeFromLeft (width));
            nextSample.setBounds (buttons.removeFromRight (width));
        }

        ChoiceList moduleList { moduleSelector };
        int selectedModule = 0;
    };
}
