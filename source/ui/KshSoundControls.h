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
            sampleTune = sound.current().semitones;
        }

        juce::Rectangle<float> artworkBounds() const
        {
            auto box = getLocalBounds().toFloat().reduced (2);
            // Keep captions close to narrow controls without shrinking the draggable region.
            if (getHeight() >= 100 && box.getWidth() < 90)
                box = box.withSizeKeepingCentre (box.getWidth(), std::min (box.getHeight(), box.getWidth() + 24));
            return box;
        }

        juce::Rectangle<float> decayBounds() const
        {
            auto box = artworkBounds();
            box.removeFromTop (getHeight() < 100 ? 16 : 21);
            box = box.reduced (4, 4);
            return box.withSizeKeepingCentre (std::max (1.0f, box.getWidth()), std::max (1.0f, box.getHeight() * (rackDial ? 0.78f : 0.88f)));
        }

        void paint (juce::Graphics& g) override
        {
            auto area = artworkBounds();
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
            const bool narrow = !compact && area.getWidth() < 90;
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
            auto captionText = reveal ? label : getName();
            if (moduleDial && control == TrackSound::drive && !reveal
                && juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), captionText) + 4 > caption.getWidth())
                captionText = "Sat";
            g.drawFittedText (captionText, caption.toNearestInt(), juce::Justification::centred, 1);
            if (control == TrackSound::decay)
            {
                paintDecay (g, value);
                return;
            }
            if (sample)
            {
                const auto number = area.reduced (static_cast<float> (sampleButtonWidth()), 0);
                const auto type = font (std::min (24.0f, number.getWidth() * 0.50f), true);
                // Gantari has proportional digits. Keep the tens and units in fixed slots.
                const float slot = juce::GlyphArrangement::getStringWidth (type, "0") + type.getHeight() * 0.05f;
                auto digits = number.withSizeKeepingCentre (2 * slot, number.getHeight());
                g.setFont (type);
                g.setColour (pressed ? Palette::text : accent);
                g.drawText (label.substring (0, 1), digits.removeFromLeft (slot), juce::Justification::centred, false);
                g.drawText (label.substring (1), digits, juce::Justification::centred, false);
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
            arc (-sweep / 2, sweep / 2, moduleDial ? Palette::text.withSaturation (0).withAlpha (0.14f) : Palette::border);
            if (!moduleDial && startAngle < endAngle)
                arc (startAngle, endAngle, accent);
            const float diameter = 2 * radius - (moduleDial ? 3.5f : 3.0f);
            const auto face = area.withSizeKeepingCentre (diameter, diameter);
            if (moduleDial)
                g.setColour (juce::Colours::white.withAlpha (isMouseOver() ? 0.07f : 0.025f));
            else
                g.setGradientFill (juce::ColourGradient (Palette::raised.brighter (isMouseOver() ? 0.32f : 0.17f), face.getTopLeft(),
                                                        Palette::surface, face.getBottomRight(), false));
            g.fillEllipse (face);
            if (moduleDial)
            {
                // One continuous sector keeps the rim and the fill flush at both ends.
                const float outer = radius + 1.875f;
                const float inner = diameter * 0.5f * 0.67f;
                if (startAngle < endAngle)
                {
                    juce::Path sector;
                    sector.addPieSegment (area.withSizeKeepingCentre (2 * outer, 2 * outer), startAngle, endAngle, inner / outer);
                    g.setColour (accent);
                    g.fillPath (sector);

                    // Clip two offset hairlines to the inside of the solid ring.
                    juce::Graphics::ScopedSaveState state (g);
                    g.reduceClipRegion (sector);
                    const juce::PathStrokeType bevel (0.7f);
                    g.setColour (juce::Colours::white.withAlpha (0.20f));
                    g.strokePath (sector, bevel, juce::AffineTransform::translation (0.35f, 0.55f));
                    g.setColour (juce::Colours::black.withAlpha (0.18f));
                    g.strokePath (sector, bevel, juce::AffineTransform::translation (-0.35f, -0.55f));
                }
                g.setColour (accent);
                const auto edge = [&] (float position, float thickness)
                {
                    const auto tip = centre.getPointOnCircumference (outer, position);
                    const auto base = centre.getPointOnCircumference (inner, position);
                    g.drawLine ({ base, tip }, thickness);
                };
                if (startAngle < endAngle && endAngle - startAngle < sweep)
                    edge (origin, 1.0f);
                edge (angle, 1.5f);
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
        int sampleTune = 0;
        struct DecayPreview
        {
            const SoundEngine::Waveform* source;
            int tune, amount, slope, columns;
            bool operator== (const DecayPreview&) const = default;
        };
        std::optional<DecayPreview> rendered;
        std::vector<juce::Range<float>> peaks;

        void paintDecay (juce::Graphics& g, int amount)
        {
            if (waveform == nullptr || waveform->samples.empty()) return;
            const auto plot = decayBounds();
            const int columns = std::max (1, juce::roundToInt (plot.getWidth() * 2));
            const DecayPreview next { waveform, sampleTune, amount, effectType, columns };
            if (rendered != next)
            {
                // Apply the playback ramp before finding extrema. A single gain
                // per pixel would hide transients inside short decays.
                const auto& data = waveform->samples;
                const double step = amount == 100 ? 0.0 : 1.0 / (waveform->sampleRate * SoundEngine::playbackSpeed (sampleTune) * TrackSound::Patch::decaySeconds (amount));
                peaks.assign (static_cast<size_t> (columns), juce::Range<float> {});
                for (size_t i = 0; i < data.size(); ++i)
                {
                    const double remaining = 1.0 - static_cast<double> (i) * step;
                    if (remaining <= 0) break;
                    const float sample = data[i] * static_cast<float> (SoundEngine::decayGain (remaining, effectType));
                    auto& peak = peaks[i * peaks.size() / data.size()];
                    peak = peak.getUnionWith (sample);
                }
                rendered = next;
            }

            const float mid = plot.getCentreY(), amplitude = plot.getHeight() / 2;
            const float width = plot.getWidth() / static_cast<float> (columns);
            g.setColour (Palette::muted.withAlpha (0.28f));
            g.drawLine (plot.getX(), mid, plot.getRight(), mid);
            g.setColour (accent);
            for (size_t i = 0; i < peaks.size(); ++i)
            {
                const auto peak = peaks[i];
                if (peak.getLength() > 0)
                    g.fillRect (plot.getX() + static_cast<float> (i) * width, mid - peak.getEnd() * amplitude, width, peak.getLength() * amplitude);
            }
            constexpr float halfHeight = 5.0f, head = 2.5f;
            const float x = plot.getRight() - 4, y = plot.getBottom() - 7;
            juce::Path arrow;
            arrow.startNewSubPath (x, y - halfHeight);
            arrow.lineTo (x, y + halfHeight);
            for (const float direction : { -1.0f, 1.0f })
            {
                const float tip = y + halfHeight * direction;
                arrow.startNewSubPath (x - head, tip - head * direction);
                arrow.lineTo (x, tip);
                arrow.lineTo (x + head, tip - head * direction);
            }
            g.setColour ((pressed ? Palette::text : Palette::muted).withMultipliedAlpha (0.5f));
            g.strokePath (arrow, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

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
        struct StripLayout
        {
            int selector, sample, gap, dial, buttonHeight;
        };

        static StripLayout stripLayout (int width, int buttonHeight)
        {
            const int selector = selectorWidth (width), sample = sampleWidth (width);
            const int available = width - selector - sample;
            // Spend only surplus width on the three gaps between control groups.
            const int gap = std::max (0, std::min ({ (available - 8 * 42) / 6, available / 24, 40 }));
            return { selector, sample, gap, (available - 3 * gap) / 8, buttonHeight };
        }

        void setRackBounds (juce::Rectangle<int> bounds, StripLayout layout)
        {
            const bool sameSize = getWidth() == bounds.getWidth() && getHeight() == bounds.getHeight();
            rackLayout = layout;
            setBounds (bounds);
            if (sameSize) resized();
        }

        enum class Mode { rack, singleTrack };
        std::vector<SoundDial> dials;
        explicit SoundPanel (Mode mode = Mode::rack) : dials (mode == Mode::singleTrack ? 9 : 7)
        {
            addAndMakeVisible (moduleSelector);
            moduleSelector.setTitle ("Sound module");
            moduleSelector.setTooltip ("Choose sound module");
            moduleSelector.getProperties().set ("dropdown", true);
            moduleSelector.getProperties().set ("moduleSelector", true);
            moduleSelector.getProperties().set ("rackSelector", mode == Mode::rack);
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
                    if (dial.control == TrackSound::decay) description += " slope. Drag up to lengthen or down to shorten the tail.";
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
            if (!singleTrack || area.getWidth() >= 112 + minimumSampleWidth + 8 * 42)
            {
                if (singleTrack)
                    area = area.withSizeKeepingCentre (area.getWidth(), std::min (112, area.getHeight()));
                const auto layout = singleTrack ? stripLayout (area.getWidth(), Layout::touchTarget) : rackLayout;
                auto selector = area.removeFromLeft (layout.selector);
                moduleSelector.setBounds (selector.withSizeKeepingCentre (selector.getWidth() - 6, layout.buttonHeight));
                placeSample (area.removeFromLeft (layout.sample));
                int remaining = area.getWidth() - (singleTrack ? 3 : 2) * layout.gap;
                for (size_t i = 1; i < dials.size(); ++i)
                {
                    if (i == 3 || i == 5 || i == 7)
                        area.removeFromLeft (layout.gap);
                    const int width = remaining / static_cast<int> (dials.size() - i);
                    dials[i].setBounds (area.removeFromLeft (width));
                    remaining -= width;
                }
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
        StripLayout rackLayout {};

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
