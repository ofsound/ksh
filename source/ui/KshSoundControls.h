#pragma once
#include "KshChoiceList.h"
#include "KshLayout.h"
#include "../engine/KshTypes.h"
#include "../engine/KshSoundEngine.h"

namespace ksh::ui
{
    struct SoundAction final : juce::TextButton
    {
        explicit SoundAction (bool record) : juce::TextButton (record ? "Mod" : "S"), showRecord (record) {}

        void paintButton (juce::Graphics& g, bool hover, bool down) override
        {
            const auto bounds = buttonArtworkBounds (*this);
            const auto accent = findColour (juce::TextButton::buttonOnColourId);
            const bool active = getToggleState();
            if (!isEnabled()) g.beginTransparencyLayer (0.4f);
            LookAndFeel::paintToolbarSegment (g, bounds.reduced (0.5f), true, true,
                                              hover || down || hasKeyboardFocus (false), active, accent);
            if (!showRecord)
            {
                ksh::ui::text (g, getButtonText(), bounds, 18, active ? accent : Palette::text, true);
            }
            else
            {
                const bool small = bounds.getHeight() <= Layout::compactHeaderHeight;
                const float dot = small ? 12.0f : 14.0f;
                auto group = bounds.withSizeKeepingCentre (small ? 50 : 58, bounds.getHeight());
                g.setColour (active ? accent : Palette::text);
                g.fillEllipse (group.removeFromLeft (dot).withSizeKeepingCentre (dot, dot));
                group.removeFromLeft (small ? 6 : 8);
                ksh::ui::text (g, getButtonText(), group, small ? 14 : 16, Palette::text, true);
            }
            if (!isEnabled()) g.endTransparencyLayer();
        }

        const bool showRecord;
    };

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

    struct DecayWaveform
    {
        std::shared_ptr<const UserSample::Audio> userWaveform;
        void setDecaySample (const TrackSound& sound, const UserSample& user)
        {
            userWaveform = user.matches (sound) ? user.audio : nullptr;
            waveform = userWaveform ? userWaveform.get() : &SoundEngine::waveform (sound.factorySampleIndex());
            sampleTune = juce::roundToInt (sound.precise (TrackSound::tune, sound.current().semitones) * 100) + sound.current().cents;
        }

        const SoundEngine::Waveform* waveform = nullptr;
        int sampleTune = 0;
        struct DecayPreview
        {
            const SoundEngine::Waveform* source;
            int tune, decayTenths, slope, columns;
            bool operator== (const DecayPreview&) const = default;
        };
        std::optional<DecayPreview> rendered;
        std::vector<juce::Range<float>> peaks;

        void paint (juce::Graphics& g, juce::Rectangle<float> plot, double amount, int effectType, juce::Colour accent)
        {
            if (waveform == nullptr || waveform->samples.empty()) return;
            const int columns = std::max (1, juce::roundToInt (plot.getWidth() * 2));
            const DecayPreview next { waveform, sampleTune, juce::roundToInt (amount * 10), effectType, columns };
            if (rendered != next)
            {
                // Apply the playback ramp before finding extrema. A single gain
                // per pixel would hide transients inside short decays.
                const auto& data = waveform->samples;
                const double step = amount >= 100 ? 0.0 : 1.0 / (waveform->sampleRate * SoundEngine::playbackSpeed (sampleTune * 0.01) * TrackSound::Patch::decaySeconds (amount));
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
        }
    };

    class SoundDial final : public juce::Slider, private juce::Timer
    {
    public:
        TrackSound::Control control = TrackSound::volume;
        juce::Colour accent;
        std::function<bool()> hasMod;
        std::function<void()> jumpToMod;
        std::function<void()> preview;
        static constexpr auto factorySampleTip = "Click the folder to browse your sounds or drop audio here. Drag vertically or use +/- to change slots.";
        juce::String sampleTitle;
        double coarsePitch = 0;
        int finePitch = 0;
        bool pitchDial() const { return control == TrackSound::tune || control == TrackSound::fineTune; }
        void setPitchMode (bool fine)
        {
            control = fine ? TrackSound::fineTune : TrackSound::tune;
            setName (fine ? "Cents" : "Tune");
            setTitle (getName());
            setRange (fine ? -100 : -24, fine ? 100 : 24, fine ? 1.0 : 0.1);
            setValue (fine ? finePitch : coarsePitch, juce::dontSendNotification);
            repaint();
        }
        int folderHeight() const { return rackDial ? std::clamp (getHeight() * 2 / 5, 20, 42) : getHeight() / 2; }
        EditorController* wheelController = nullptr;

        static juce::String decayLabel (double value)
        {
            if (value >= 100)
                return "Full";
            const double seconds = TrackSound::Patch::decaySeconds (value);
            return seconds < 1.0 ? juce::String (seconds * 1000, 1) + " ms" : juce::String (seconds, 2) + " s";
        }

        juce::String shortCaption;
        std::function<juce::String (double)> formatValue;

        static constexpr int resetValue (int id)
        {
            return id == TrackSound::division ? 3 : id == TrackSound::decay ? 100 : id == TrackSound::volume ? 80 : 0;
        }

        void configure (TrackSound::Control id, const juce::String& title)
        {
            control = id;
            setTitle (title);
            setName (title);
            setWantsKeyboardFocus (id == TrackSound::sample);
            setTooltip (id == TrackSound::sample ? factorySampleTip
                                                 : "Double-click to reset.");
            setSliderStyle (RotaryVerticalDrag);
            setTextBoxStyle (NoTextBox, false, 0, 0);
            setRange (id == TrackSound::tune ? -24 : id == TrackSound::filter || id == TrackSound::pan ? -100 : 0,
                      id == TrackSound::tune ? 24 : id == TrackSound::sample ? TrackSound::kitCount - 1 : 100, id == TrackSound::sample ? 1.0 : 0.1);
            if (id == TrackSound::filterEnv)
                setRange (-100, 100, 0.1);
            if (id == TrackSound::division) setRange (0, TrackSound::lastDivision, 1);
            setMouseDragSensitivity (id == TrackSound::sample ? 135 : 160);
            setDoubleClickReturnValue (true, resetValue (id));
            setMouseCursor (id == TrackSound::division ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::UpDownResizeCursor);
            if (id == TrackSound::division)
            {
                syncList = std::make_unique<ChoiceList> (*this);
                setTooltip ("Choose a tempo-synced delay division.");
                chooseType = [this] (int index) { setValue (index, juce::sendNotificationSync); };
            }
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
            if (pitchDial())
            {
                static constexpr std::array modes { "Semitones", "Cents" };
                return modes;
            }
            if (control == TrackSound::filterEnv)
            {
                static constexpr std::array times { "60%", "80%", "100% (default)", "120%", "140%" };
                return times;
            }
            if (control == TrackSound::decay)
                return TrackSound::slopeNames;
            if (control == TrackSound::filter)
                return TrackSound::filterNames;
            if (control == TrackSound::division)
                return TrackSound::divisions;
            if (control == TrackSound::delay)
                return TrackSound::feedbackNames;
            if (control == TrackSound::drive) return TrackSound::driveNames;
            return TrackSound::reverbNames;
        }

        void syncEffect (int type, juce::Colour colour)
        {
            setColour (juce::PopupMenu::highlightedTextColourId, colour);
            if (std::exchange (effectType, type) != type) repaint();
            auto description = juce::String (effectNames()[static_cast<size_t> (type)]);
            if (control == TrackSound::filterEnv) description = "Filter envelope duration " + description;
            if (control == TrackSound::decay) description += " slope. Drag up to lengthen or down to shorten the tail.";
            setTooltip (description + " - Right-click or touch and hold to change. Double-click to reset.");
        }

        std::function<void (int)> chooseType;
        int effectType = 0;
        bool moduleDial = true, rackDial = false, keepCaption = false;
        bool largeSampleNumber = false;
        int rackArtworkWidth = 0;

        int sampleButtonWidth() const { return std::clamp ((getWidth() - 48) / 2, 42, 58); }

        // Release-only sliders post onValueChange asynchronously. Commit a kit
        // before a pending editor refresh can restore the previous dial value.
        std::function<void(int)> selectKit;
        void valueChanged() override
        {
            if (selectKit) selectKit (juce::roundToInt (getValue()));
        }

        void stepSample (int delta)
        {
            if (sampleTitle.isNotEmpty()) return;
            if (wheelController)
                wheelController->finishWheelEdit();
            setValue (getValue() + delta, juce::sendNotificationSync);
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (sampleTitle.isNotEmpty()) return false;
            if (control != TrackSound::sample || !isEnabled() || isMouseButtonDown()
                || (key != juce::KeyPress::upKey && key != juce::KeyPress::downKey))
                return juce::Slider::keyPressed (key);
            stepSample (key == juce::KeyPress::upKey ? 1 : -1);
            return true;
        }

        // Gantari has proportional digits. Keep signs, units and decimal points
        // stationary while adjacent values change, even in narrow rack slots.
        static void drawValue (juce::Graphics& g, const juce::String& label, juce::Rectangle<float> bounds)
        {
            drawReadout (g, label, bounds, juce::Justification::centred, true);
        }

        bool sculpted = false;
        bool fineDrag = false;
        double snapValue (double attempted, DragMode mode) override
        {
            if (mode == notDragging || fineDrag || getInterval() >= 1 || juce::approximatelyEqual (attempted, getValue())) return attempted;
            return std::round (attempted);
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            if (!touchDrag.accepts (event)) return;
            touchDrag.start (event);
            fineDrag = event.source.isMouse() && event.mods.isShiftDown();
            stopTimer();
            pendingPress.reset();
            menuPress = false;
            wheelReadout.stopTimer();
            const int distance = control == TrackSound::sample ? 135 : 160;
            setMouseDragSensitivity (event.source.isPen() ? distance * 3 : event.source.isTouch() ? distance * 2 : distance);
            pressed = event.mods.isLeftButtonDown() && !event.mods.isPopupMenu();
            repaint();
            const bool modMenu = hasMod && hasMod();
            if (((chooseType || modMenu) && event.mods.isPopupMenu()) || (chooseType && control == TrackSound::division))
            {
                menuPress = true;
                pressed = false;
                if (syncList && !(modMenu && event.mods.isPopupMenu()))
                {
                    juce::StringArray items;
                    for (const auto* division : TrackSound::divisions) items.add (division);
                    syncList->open (std::move (items), juce::roundToInt (getValue()), chooseType,
                                    syncFace().toNearestInt(), event.source.isMouse() ? 32 : 42);
                }
                else
                    showTypes();
                return;
            }
            if (pressed && preview && sampleTitle.isEmpty()) preview();
            // Wait for a deliberate drag before starting a sample edit.
            if (pressed && (control == TrackSound::sample || ((event.source.isTouch() || ((chooseType || modMenu) && !event.source.isMouse()))
                                           && event.getNumberOfClicks() == 1)))
            {
                pendingPress.emplace (event);
                if (chooseType || modMenu) startTimer (450);
                return;
            }
            juce::Slider::mouseDown (event);
        }
        void mouseDrag (const juce::MouseEvent& event) override
        {
            if (sampleTitle.isNotEmpty() || !touchDrag.accepts (event) || menuPress || (pendingPress && event.getDistanceFromDragStart() < 4))
                return;
            if (pendingPress)
            {
                stopTimer();
                // Start at the first deliberate finger movement, after contact settles.
                if (event.source.isTouch()) touchDrag.start (event);
                juce::Slider::mouseDown (event.source.isTouch() ? event : *pendingPress);
                pendingPress.reset();
            }
            fineDrag = event.source.isMouse() ? event.mods.isShiftDown() : hasSecondTouch (event);
            auto point = touchDrag.position (event);
            if (event.source.isMouse()) point.y = touchDrag.y.update (event.position.y, fineDrag, control == TrackSound::tune ? 0.025f : 0.2f);
            juce::Slider::mouseDrag (event.withNewPosition (point));
        }
        void mouseUp (const juce::MouseEvent& event) override
        {
            if (!touchDrag.accepts (event)) return;
            touchDrag.pointer.reset();
            stopTimer();
            pressed = false;
            repaint();
            if (!menuPress && !pendingPress)
                juce::Slider::mouseUp (event);
            pendingPress.reset();
            menuPress = false;
        }
        bool linearWheel = false;
        WheelSteps wheelSteps;
        void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
        {
            if (!WheelSteps::adjustment (event, wheel))
                return juce::Component::mouseWheelMove (event, wheel);
            if (sampleTitle.isNotEmpty() || !isEnabled() || wheelController == nullptr || isMouseButtonDown())
                return;
            const bool normalEnvelope = linearWheel && !event.mods.isShiftDown() && !event.mods.isCommandDown();
            const int resolution = getInterval() >= 1 ? 1 : event.mods.isShiftDown() ? 10
                                 : normalEnvelope ? (wheel.isSmooth ? 10 : 2) : 1;
            auto motion = wheel;
            if (control == TrackSound::tune && event.mods.isShiftDown() && wheel.isSmooth)
            {
                motion.deltaX *= 0.125f;
                motion.deltaY *= 0.125f;
            }
            const double delta = static_cast<double> (wheelSteps.readContinuous (event, motion,
                juce::roundToInt (getMaximum() - getMinimum()), 0, linearWheel, resolution)) / resolution;
            if (!juce::approximatelyEqual (delta, 0.0))
                wheelController->wheelEdit (*this, 0, "Adjust " + getName(), [this, delta]
                {
                    if (preview) preview();
                    wheelReadout.startTimer (550);
                    repaint();
                    setValue (getValue() + delta, juce::sendNotificationSync);
                });
        }

        bool previewActive() const { return pressed || wheelReadout.isTimerRunning(); }
        int releaseSlope = 0;

        DecayWaveform decayWave;

        juce::Rectangle<float> artworkBounds() const
        {
            auto box = getLocalBounds().toFloat().reduced (2);
            if (rackArtworkWidth > 0)
                box = box.withSizeKeepingCentre (std::min (getWidth(), rackArtworkWidth) - 4.0f, box.getHeight());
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

        juce::String displayValue() const
        {
            if (sampleTitle.isNotEmpty()) return sampleTitle;
            const int value = juce::roundToInt (getValue());
            const bool bipolar = getMinimum() < 0;
            if (control == TrackSound::division) return TrackSound::divisions[static_cast<size_t> (value)];
            if (control == TrackSound::fineTune) return (value > 0 ? "+" : "") + juce::String (value) + " ct";
            const auto exact = std::round (getValue() * 10) / 10;
            const int decimals = juce::approximatelyEqual (exact, static_cast<double> (value)) ? 0 : 1;
            const auto number = juce::String (exact, decimals);
            return formatValue ? formatValue (exact)
                             : control == TrackSound::release ? releaseLabel (exact)
                             : control == TrackSound::tune ? (exact > 0 ? "+" : "") + number + " st"
                             : control == TrackSound::decay ? decayLabel (exact)
                             : control == TrackSound::sample ? juce::String (value + 1)
                             : bipolar && (control == TrackSound::volume || control == TrackSound::filterEnv || control == TrackSound::motion) ? (exact > 0 ? "+" : "") + number + "%"
                             : control == TrackSound::filter && effectType >= TrackSound::firstBandpass ? bandpassLabel (exact)
                             : bipolar && juce::approximatelyEqual (exact, 0.0) ? juce::String (control == TrackSound::pan ? "C" : "Off")
                             : bipolar ? juce::String (control == TrackSound::pan ? (exact < 0 ? "L " : "R ") : (exact < 0 ? "LP " : "HP ")) + juce::String (std::abs (exact), decimals)
                             : number + "%";
        }

        void paint (juce::Graphics& g) override
        {
            auto area = artworkBounds();
            const int value = juce::roundToInt (getValue());
            const auto fraction = static_cast<float> (valueToProportionOfLength (getValue()));
            const bool sample = control == TrackSound::sample;
            const bool bipolar = getMinimum() < 0;
            const auto label = displayValue();
            if (static_cast<bool> (getProperties()["headerGlide"]))
            {
                const auto face = getLocalBounds().toFloat().reduced (2.5f, 0.5f);
                LookAndFeel::paintToolbarSegment (g, face, true, true, isMouseOver() || pressed, false);
                g.setColour (pressed ? accent : Palette::text);
                g.setFont (font (18, true));
                drawValue (g, label, face.reduced (5, 0));
                drawDragArrow (g, face.getRight() - 9, face.getY() + 11, pressed);
                return;
            }
            const bool compact = getHeight() < 100;
            const bool narrow = !compact && area.getWidth() < 90;
            const bool reveal = !sample && control != TrackSound::division && moduleDial && !keepCaption && previewActive();
            g.setColour (reveal ? Palette::text : Palette::muted);
            g.setFont (font (compact ? 15 : narrow ? 16 : 17, true));
            auto caption = area.removeFromTop (sample ? static_cast<float> (folderHeight()) : compact ? 16.0f : 21.0f);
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
            if (! reveal && shortCaption.isNotEmpty() && caption.getWidth() < (control == TrackSound::release ? 52.0f : 76.0f))
                captionText = shortCaption;
            if (reveal) drawValue (g, captionText, caption);
            else if (!sample || shortCaption.isNotEmpty()) g.drawFittedText (captionText, caption.toNearestInt(), juce::Justification::centred, 1);
            if (control == TrackSound::glideTime && getHeight() <= 56)
            {
                g.setColour (accent);
                g.setFont (font (15, true));
                drawValue (g, label, area);
                return;
            }
            if (control == TrackSound::division)
            {
                auto face = syncFace();
                g.setColour (accent.withAlpha (pressed || isMouseOver() ? 0.20f : 0.07f));
                g.fillRoundedRectangle (face, 5);
                g.setColour (accent.withAlpha (0.4f));
                g.drawRoundedRectangle (face.reduced (0.5f), 5, 1);
                const auto arrow = face.removeFromRight (face.getWidth() < 42 ? 9 : 12).getCentre();
                g.setColour (accent);
                g.drawLine (arrow.x - 4, arrow.y - 2, arrow.x - 1, arrow.y + 1, 1.5f);
                g.drawLine (arrow.x - 1, arrow.y + 1, arrow.x + 2, arrow.y - 2, 1.5f);
                g.setFont (font (face.getWidth() < 28 ? 12 : compact ? 14 : 16, true));
                g.drawFittedText (TrackSound::divisions[static_cast<size_t> (value)], face.toNearestInt(), juce::Justification::centred, 1);
                return;
            }
            if (control == TrackSound::release)
            {
                const auto plot = decayBounds().reduced (2, 1);
                const float length = plot.getWidth() * (0.08f + 0.92f * fraction);
                juce::Path curve;
                curve.startNewSubPath (plot.getX(), plot.getY());
                for (int i = 1; i <= 40; ++i)
                {
                    const float t = static_cast<float> (i) / 40;
                    curve.lineTo (plot.getX() + length * t, plot.getY() + (1 - MelodicPatch::curve (1 - t, releaseSlope)) * plot.getHeight());
                }
                g.setColour (accent);
                g.strokePath (curve, juce::PathStrokeType (2.0f));
                g.fillEllipse (plot.getX() + length - 2, plot.getBottom() - 2, 4, 4);
                curve.lineTo (plot.getX(), plot.getBottom());
                curve.closeSubPath();
                g.setColour (accent.withAlpha (0.16f));
                g.fillPath (curve);
                return;
            }
            if (control == TrackSound::decay)
            {
                const auto plot = decayBounds();
                decayWave.paint (g, plot, getValue(), effectType, accent);
                drawDragArrow (g, plot.getRight() - 4, rackDial ? plot.getBottom() - 7 : plot.getY() + 7, pressed);
                return;
            }
            if (sample)
            {
                if (sampleTitle.isNotEmpty())
                {
                    g.setColour (pressed ? Palette::text : accent);
                    g.setFont (font (compact ? 13.0f : 16.0f, true));
                    g.drawText (sampleTitle, area.reduced (3, 0), juce::Justification::centred, true);
                    return;
                }
                if (!rackDial && moduleDial) area.removeFromBottom (static_cast<float> (std::max (0, (folderHeight() - 48) / 2)));
                const auto number = area.reduced (static_cast<float> (sampleButtonWidth()), 0);
                const float size = !rackDial && moduleDial ? std::min (32.0f, number.getHeight()) : largeSampleNumber ? std::min (rackDial ? 22.0f : 28.0f, number.getHeight())
                                                     : 0.7f * std::min ({ 32.0f, number.getWidth() * 0.82f, number.getHeight() });
                const auto type = font (size, true);
                g.setFont (label.length() > 1 ? type.withExtraKerningFactor (0.05f) : type);
                g.setColour (pressed ? Palette::text : accent);
                drawValue (g, label, number);
                return;
            }
            paintRing (g, area, radius, fraction, bipolar, accent, moduleDial, isMouseOver(), compact, sculpted);
            if (moduleDial) return;
            g.setColour (Palette::text);
            g.setFont (font (juce::jlimit (11.0f, 18.0f, availableRadius * 0.39f), true));
            drawValue (g, label, area.withSizeKeepingCentre (2 * radius - 3, 2 * radius - 3).reduced (2, 0));
        }

        static void paintRing (juce::Graphics& g, juce::Rectangle<float> area, float radius, float fraction,
                               bool bipolar, juce::Colour ink, bool moduleStyle, bool hover, bool compact, bool sculpt = false)
        {
            const auto centre = area.getCentre();
            const float sweep = moduleStyle ? juce::MathConstants<float>::twoPi : juce::MathConstants<float>::pi * 1.5f;
            const float angle = sweep * (fraction - 0.5f);
            const float origin = bipolar ? 0.0f : -sweep / 2;
            const auto [startAngle, endAngle] = std::minmax (origin, angle);
            const auto arc = [&] (float from, float to, juce::Colour colour)
            {
                juce::Path path;
                path.addCentredArc (centre.x, centre.y, radius, radius, 0, from, to, true);
                g.setColour (colour);
                g.strokePath (path, juce::PathStrokeType (moduleStyle ? 3.75f : 3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            };
            arc (-sweep / 2, sweep / 2, moduleStyle ? Palette::text.withSaturation (0).withAlpha (0.14f) : Palette::border);
            if (!moduleStyle && startAngle < endAngle)
                arc (startAngle, endAngle, ink);
            const float diameter = 2 * radius - (moduleStyle ? 3.5f : 3.0f);
            const auto face = area.withSizeKeepingCentre (diameter, diameter);
            if (sculpt)
                g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (hover ? 0.12f : 0.085f), face.getTopLeft(),
                                                        juce::Colours::white.withAlpha (hover ? 0.035f : 0.005f), face.getBottomRight(), false));
            else if (moduleStyle)
                g.setColour (juce::Colours::white.withAlpha (hover ? 0.07f : 0.025f));
            else
                g.setGradientFill (juce::ColourGradient (Palette::raised.brighter (hover ? 0.32f : 0.17f), face.getTopLeft(),
                                                        Palette::surface, face.getBottomRight(), false));
            g.fillEllipse (face);
            if (moduleStyle)
            {
                // One continuous sector keeps the rim and the fill flush at both ends.
                const float outer = radius + 1.875f;
                const float inner = diameter * 0.5f * 0.67f;
                if (startAngle < endAngle)
                {
                    juce::Path sector;
                    sector.addPieSegment (area.withSizeKeepingCentre (2 * outer, 2 * outer), startAngle, endAngle, inner / outer);
                    g.setColour (ink);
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
                g.setColour (ink);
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
            g.setColour (ink);
            g.drawLine ({ centre.getPointOnCircumference (radius * 0.68f, angle),
                          centre.getPointOnCircumference (radius - 2, angle) }, compact ? 2.0f : 3.5f);
        }

    private:
        static juce::String bandpassLabel (double value)
        {
            const double hz = Ladder::frequency (TrackSound::firstBandpass, value);
            return hz >= 1000.0 ? juce::String (hz / 1000.0, 2) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
        }

        static juce::String releaseLabel (double amount)
        {
            MelodicPatch p;
            p.set (MelodicPatch::release, amount);
            const auto seconds = p.seconds (MelodicPatch::release);
            return seconds < 1 ? juce::String (seconds * 1000, 1) + " ms" : juce::String (seconds, 2) + " s";
        }

        bool pressed = false;
        juce::TimedCallback wheelReadout { [this]
        {
            wheelReadout.stopTimer();
            repaint();
        } };
        TouchDrag touchDrag;
        std::optional<juce::MouseEvent> pendingPress;
        std::unique_ptr<ChoiceList> syncList;
        juce::Rectangle<float> syncFace() const
        {
            auto area = artworkBounds();
            area.removeFromTop (getHeight() < 100 ? 16 : 21);
            area = area.reduced (2, 0);
            return area.withSizeKeepingCentre (area.getWidth(), std::min (32.0f, area.getHeight()));
        }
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
            if (hasMod && hasMod())
            {
                menu.addItem (200, "Go to Mod lane");
                if (chooseType) menu.addSeparator();
            }
            if (control == TrackSound::decay && chooseType)
                menu.addSectionHeader ("Decay slope");
            if (control == TrackSound::filterEnv) menu.addSectionHeader ("Filter envelope duration");
            const int active = pitchDial() ? static_cast<int> (control == TrackSound::fineTune) : control == TrackSound::division ? juce::roundToInt (getValue()) : effectType;
            const auto names = chooseType ? effectNames() : std::span<const char* const> {};
            for (int i = 0; i < static_cast<int> (names.size()); ++i)
                menu.addItem (i + 1, names[static_cast<size_t> (i)], true, i == active);
            menu.showMenuAsync (effectMenuOptions(),
                                [safe = juce::Component::SafePointer<SoundDial> (this)] (int choice)
            {
                if (!safe || !safe->isShowing()) return;
                if (choice == 200 && safe->jumpToMod)
                    safe->jumpToMod();
                else if (choice > 0 && safe->chooseType)
                    safe->chooseType (choice - 1);
            });
        }
    };

    class SoundPanel final : public juce::Component
    {
    public:
        int sampleTrack = -1;
        UserSample userSample;
        std::function<void (int, double)> change;
        std::function<void (bool)> gesture;
        juce::TextButton moduleSelector;
        static constexpr int minimumSampleWidth = 3 * 42;
        static constexpr int compactSelector = 54, compactSample = 108;
        static constexpr int minimumStripWidth = compactSelector + compactSample + 11 * 42 + 6;
        static int selectorWidth (int width) { return std::clamp (width / 10, 76, 132); }
        static int sampleWidth (int width) { return std::clamp (width / 7, minimumSampleWidth, 162); }
        struct StripLayout
        {
            int selector, sample, gap, dial, buttonHeight;
        };

        static StripLayout stripLayout (int width, int buttonHeight)
        {
            const bool tight = width < 76 + minimumSampleWidth + 11 * 42 + 6;
            const int selector = tight ? compactSelector : selectorWidth (width);
            const int sample = tight ? compactSample : sampleWidth (width);
            const int available = width - selector - sample;
            // Spend only surplus width on the three gaps between control groups.
            const int gap = std::max (0, std::min ({ (available - 11 * 42) / 3, available / 34, 28 }));
            return { selector, sample, gap, (available - 3 * gap) / 11, buttonHeight };
        }

        void setRackBounds (juce::Rectangle<int> bounds, StripLayout layout)
        {
            const bool sameSize = getWidth() == bounds.getWidth() && getHeight() == bounds.getHeight();
            rackLayout = layout;
            updateSelectorLabel();
            setBounds (bounds);
            if (sameSize) resized();
        }

        enum class Mode { rack, singleTrack, melodic };
        const bool melodic;
        std::vector<SoundDial> dials;
        SoundDial filterRes, filterEG, delaySync;
        explicit SoundPanel (Mode mode = Mode::rack) : melodic (mode == Mode::melodic), dials (mode == Mode::singleTrack ? 9 : 7)
        {
            addAndMakeVisible (moduleSelector);
            moduleSelector.setTitle ("Sound module");
            moduleSelector.setTooltip ("Choose sound module");
            if (!melodic) moduleSelector.getProperties().set ("dropdown", true);
            moduleSelector.getProperties().set ("moduleSelector", true);
            moduleSelector.getProperties().set ("rackSelector", mode == Mode::rack);
            moduleSelector.getProperties().set ("dropdownFontSize", 17.0f);
            moduleSelector.onClick = [this]
            {
                juce::StringArray items;
                for (auto name : TrackSound::names) items.add (name);
                if (userSample.audio) items.add ("User");
                moduleList.open (std::move (items), selectedModule, [this] (int index) { selectModule (index); });
            };
            if (melodic)
            {
                moduleSelector.setButtonText ("Melodic");
                moduleSelector.setTitle ("Open Melodic");
                moduleSelector.setTooltip ("Open Noise Spectrum and the full synth controls.");
                moduleSelector.getProperties().set ("rackSelector", true);
                moduleSelector.getProperties().set ("gridToolbarAction", true);
                moduleSelector.onClick = nullptr;
            }
            const auto lanes = MelodicRack::lanesFor (melodic);
            for (size_t i = 0; i < dials.size(); ++i)
            {
                auto& d = dials[i];
                const auto& lane = lanes[melodic ? MelodicRack::rackDials[i] : i];
                d.configure (lane.control, lane.label);
                if (melodic)
                {
                    d.setTitle ("Melodic " + d.getName());
                    d.setDoubleClickReturnValue (true, MelodicPatch {}.values[MelodicRack::controls[MelodicRack::rackDials[i]]]);
                    d.setRange (lane.low, lane.high, 0.1);
                    if (i == 2) d.shortCaption = "Rel";
                }
                if (d.control == TrackSound::tune)
                {
                    d.setTooltip ("Right-click or hold to switch between semitones and cents. Double-click to reset the current adjustment.");
                    d.chooseType = [&d] (int value) { d.setPitchMode (value == 1); };
                }
                if (d.control == TrackSound::decay)
                    d.chooseType = [this] (int value) { change (TrackSound::decaySlope, value); };
                if (d.control == TrackSound::filter || d.control == TrackSound::drive || d.control == TrackSound::reverb || d.control == TrackSound::delay)
                {
                    const auto type = d.control == TrackSound::filter ? TrackSound::filterType
                                    : d.control == TrackSound::drive ? TrackSound::driveType
                                    : d.control == TrackSound::delay ? TrackSound::delayFeedback : TrackSound::reverbType;
                    d.chooseType = [this, type] (int value) { change (type, value); };
                }
                d.onValueChange = [this, &d] { change (d.control, d.getValue()); };
                d.onDragStart = [this] { gesture (true); };
                d.onDragEnd = [this] { gesture (false); };
                addAndMakeVisible (d);
            }
            filterRes.configure (TrackSound::resonance, "Res");
            filterRes.setTitle (melodic ? "Melodic Filter Res" : "Filter Res");
            filterRes.setTooltip ("Emphasize the cutoff or tighten the bandpass width.");
            filterEG.configure (TrackSound::filterEnv, "Env");
            filterEG.chooseType = [this] (int value) { change (TrackSound::filterTime, value); };
            delaySync.configure (TrackSound::division, "Sync");
            for (auto* dial : { &filterRes, &filterEG, &delaySync })
            {
                dial->onValueChange = [this, dial] { change (dial->control, dial->getValue()); };
                dial->onDragStart = [this] { gesture (true); };
                dial->onDragEnd = [this] { gesture (false); };
                addAndMakeVisible (*dial);
            }
            if (melodic) return;
            browseButton.onClick = [this]
            {
                if (auto* editor = dials.front().wheelController; editor && editor->browseSamples && sampleTrack >= 0)
                    editor->browseSamples (sampleTrack);
            };
            browseButton.setTitle ("Browse samples");
            browseButton.setTooltip ("Browse and audition samples on this track");
            browseButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);
            dials.front().addAndMakeVisible (browseButton);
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
        void syncMelodic (const MelodicPatch& patch, juce::Colour colour)
        {
            using P = MelodicPatch;
            const auto& values = patch.values;
            moduleSelector.setColour (juce::TextButton::buttonOnColourId, colour);
            moduleSelector.setColour (juce::PopupMenu::highlightedTextColourId, colour);
            filterRes.accent = filterEG.accent = delaySync.accent = colour;
            filterRes.setValue (patch.precise (P::filterResonance), juce::dontSendNotification);
            filterEG.syncEffect (patch.filterTimeIndex, colour);
            delaySync.setColour (juce::PopupMenu::highlightedTextColourId, colour);
            filterEG.setValue (patch.precise (P::filterEnv), juce::dontSendNotification);
            delaySync.setValue (values[P::division], juce::dontSendNotification);
            dials[2].releaseSlope = values[P::releaseSlope];
            constexpr std::array types { P::filterType, P::driveType, P::reverbType, P::delayFeedback };
            for (size_t i = 0; i < dials.size(); ++i)
            {
                auto& dial = dials[i];
                if (i >= 3) dial.syncEffect (values[types[i - 3]], colour);
                dial.accent = colour;
                dial.setValue (patch.precise (MelodicRack::controls[MelodicRack::rackDials[i]]), juce::dontSendNotification);
            }
            repaint();
        }
        void sync (const TrackSound& sound, juce::Colour colour)
        {
            const bool user = userSample.matches (sound);
            selectedModule = user ? UserSample::moduleIndex : sound.selected;
            updateSelectorLabel();
            previousSample.setVisible (!user);
            nextSample.setVisible (!user);
            moduleSelector.setColour (juce::TextButton::buttonOnColourId, colour);
            moduleSelector.setColour (juce::PopupMenu::highlightedTextColourId, colour);
            const auto& p = sound.current();
            filterRes.accent = filterEG.accent = delaySync.accent = colour;
            filterRes.setValue (sound.resonancePercent(), juce::dontSendNotification);
            filterEG.syncEffect (sound.filterTimeIndex, colour);
            delaySync.setColour (juce::PopupMenu::highlightedTextColourId, colour);
            filterEG.setValue (sound.precise (TrackSound::filterEnv, p.filterEnvelope), juce::dontSendNotification);
            delaySync.setValue (sound.sync, juce::dontSendNotification);
            auto& sample = dials.front();
            const int maximum = TrackSound::sampleCount (sound.selected) - 1;
            if (juce::roundToInt (sample.getMaximum()) != maximum) sample.setRange (0, maximum, 1);
            const juce::String filename = user ? juce::String (userSample.name.empty() ? "User" : userSample.name) : juce::String();
            if (sample.sampleTitle != filename)
            {
                sample.sampleTitle = filename;
                sample.setTooltip (user ? filename : juce::String (SoundDial::factorySampleTip));
                sample.setMouseCursor (user ? juce::MouseCursor::NormalCursor : juce::MouseCursor::UpDownResizeCursor);
                sample.setDoubleClickReturnValue (!user, 0);
                browseButton.setTooltip (user ? filename : juce::String ("Browse and audition samples on this track"));
                sample.repaint();
            }
            dials[1].setColour (juce::PopupMenu::highlightedTextColourId, colour);
            dials[1].coarsePitch = sound.precise (TrackSound::tune, p.semitones);
            dials[1].finePitch = p.cents;
            dials[2].decayWave.setDecaySample (sound, userSample);
            previousSample.accent = nextSample.accent = colour;
            previousSample.setEnabled (p.sampleIndex > 0);
            nextSample.setEnabled (p.sampleIndex < dials.front().getMaximum());
            const std::array values { p.sampleIndex, dials[1].control == TrackSound::fineTune ? p.cents : p.semitones, p.decayAmount, p.tone, p.saturation, sound.room, sound.echo, sound.balance, sound.level };
            for (size_t i = 0; i < dials.size(); ++i)
            {
                auto& dial = dials[i];
                if (dial.chooseType && !dial.pitchDial())
                {
                    const auto type = dial.control == TrackSound::decay ? sound.slope
                                    : dial.control == TrackSound::filter ? sound.filterMode
                                    : dial.control == TrackSound::drive ? sound.driveMode
                                    : dial.control == TrackSound::delay ? sound.feedbackMode : sound.reverbMode;
                    dial.syncEffect (type, colour);
                }
                dials[i].accent = colour;
                dials[i].setValue (sound.precise (dial.control, values[i]), juce::dontSendNotification);
            }
            repaint();
        }
        void resized() override
        {
            auto area = getLocalBounds();
            const bool singleTrack = dials.size() == 9;
            const std::array<SoundDial*, 12> ordered { &dials[0], &dials[1], &dials[2], &dials[3], &filterRes, &filterEG, &dials[4],
                &dials[5], &dials[6], &delaySync, singleTrack ? &dials[7] : nullptr, singleTrack ? &dials[8] : nullptr };
            if (singleTrack && area.getHeight() >= 134)
            {
                auto top = area.removeFromTop (area.getHeight() / 2);
                auto selector = top.removeFromLeft (std::clamp (top.getWidth() / 6, 76, 166));
                moduleSelector.setBounds (selector.withSizeKeepingCentre (selector.getWidth() - 6, Layout::touchTarget));
                placeSample (top.removeFromLeft (std::max (minimumSampleWidth, top.getWidth() / 5)));
                const int gap = std::clamp (top.getWidth() - 4 * Layout::touchTarget, 0, 16);
                const int pairWidth = (top.getWidth() - gap) / 2;
                auto tuning = top.removeFromLeft (pairWidth);
                dials[1].setBounds (tuning.removeFromLeft (pairWidth / 2));
                dials[2].setBounds (tuning);
                top.removeFromLeft (gap);
                dials[7].setBounds (top.removeFromLeft (top.getWidth() / 2));
                dials[8].setBounds (top);

                // Let Sync yield spare width to the six effect dials.
                delaySync.setBounds (area.removeFromRight (std::min (128, area.getWidth() / 7)));
                for (size_t i = 3; i < 9; ++i)
                    ordered[i]->setBounds (area.removeFromLeft (area.getWidth() / static_cast<int> (9 - i)));
                return;
            }
            if (!singleTrack || area.getWidth() >= 88 + minimumSampleWidth + 11 * 42)
            {
                if (singleTrack)
                    area = area.withSizeKeepingCentre (area.getWidth(), std::min (112, area.getHeight()));
                const auto layout = singleTrack ? stripLayout (area.getWidth(), Layout::touchTarget) : rackLayout;
                auto selector = area.removeFromLeft (layout.selector);
                moduleSelector.setBounds (selector.withSizeKeepingCentre (selector.getWidth() - 6, layout.buttonHeight));
                const int inset = std::clamp ((layout.sample - minimumSampleWidth) / 3, 0, 12);
                auto sampleSlot = area.removeFromLeft (layout.sample - inset);
                if (melodic) dials[0].setBounds (sampleSlot);
                else placeSample (sampleSlot);
                dials[1].setBounds (area.removeFromLeft (layout.dial));
                area.removeFromLeft (inset);
                int remaining = area.getWidth() - (singleTrack ? 3 : 2) * layout.gap;
                // Share the effects gap around Drive without shrinking the dial targets.
                const int driveGap = layout.gap * 3 / 5;
                const size_t end = singleTrack ? 12 : 10;
                for (size_t i = 2; i < end; ++i)
                {
                    if (i == 3 || i == 10) area.removeFromLeft (layout.gap);
                    if (i == 6) area.removeFromLeft (driveGap);
                    if (i == 7) area.removeFromLeft (layout.gap - driveGap);
                    const int width = remaining / static_cast<int> (end - i);
                    ordered[i]->setBounds (area.removeFromLeft (width));
                    remaining -= width;
                }
                if (melodic)
                {
                    // Keep the wider hit areas over the sample slot, but match the Filter artwork.
                    dials[0].rackArtworkWidth = dials[1].rackArtworkWidth = dials[3].getWidth();
                }
                return;
            }
            auto header = area.removeFromTop (42);
            moduleSelector.setBounds (header.removeFromLeft (juce::jlimit (116, 240, header.getWidth() / 4)).reduced (3, 0));
            area.removeFromTop (4);
            constexpr int columns = 6, rows = 2;
            for (int row = 0; row < rows; ++row)
            {
                auto line = area.removeFromTop (area.getHeight() / (rows - row));
                const int remaining = std::min (columns, static_cast<int> (ordered.size()) - row * columns);
                line = line.withSizeKeepingCentre (line.getWidth() * remaining / columns, line.getHeight());
                if (row == 0)
                    placeSample (line.removeFromLeft (std::max (minimumSampleWidth, line.getWidth() / columns)));
                const int driveGap = row == 0 ? std::clamp (line.getWidth() - (columns - 1) * Layout::touchTarget, 0, 12) : 0;
                for (int column = row == 0 ? 1 : 0; column < remaining; ++column)
                {
                    const int width = (line.getWidth() - driveGap) / (remaining - column);
                    if (column == columns - 1) line.removeFromLeft (driveGap);
                    ordered[static_cast<size_t> (row * columns + column)]->setBounds (line.removeFromLeft (width));
                }
            }
        }
        void selectModule (int index)
        {
            if (index != selectedModule && juce::isPositiveAndBelow (index, UserSample::moduleIndex + (userSample.audio ? 1 : 0)) && change)
                change (TrackSound::module, index);
        }

    private:
        StripLayout rackLayout {};

        void updateSelectorLabel()
        {
            if (melodic || selectedModule < 0) return;
            const bool compact = rackLayout.selector == compactSelector;
            if (selectedModule == UserSample::moduleIndex)
                moduleSelector.setButtonText (compact ? "U" : "User");
            else
            {
                const juce::String name = TrackSound::names[static_cast<size_t> (selectedModule)];
                moduleSelector.setButtonText (compact && selectedModule != TrackSound::fxModule ? name.substring (0, 1) : name);
            }
        }

    public:
        struct SampleButton final : juce::TextButton
        {
            using juce::TextButton::TextButton;
            bool kit = false;
            juce::Colour accent;

            void paintButton (juce::Graphics& g, bool hover, bool down) override
            {
                const auto bounds = getLocalBounds().toFloat();
                // Move only the glyph toward the sample number, preserving the full tap target.
                const float offset = (static_cast<float> (getParentWidth()) * 0.5f - getBounds().toFloat().getCentreX()) * 0.12f;
                const auto centre = bounds.getCentre().translated (offset, 0.0f);
                const float span = std::min (bounds.getWidth(), bounds.getHeight()) * (kit ? 0.45f : 0.27f);
                const float stroke = span * (kit ? 0.16f : 0.22f);
                g.setColour (!isEnabled() ? accent.withMultipliedAlpha (0.35f)
                                         : accent.interpolatedWith (Palette::text, down ? 0.65f : hover ? 0.25f : 0.0f));
                g.fillRoundedRectangle (juce::Rectangle<float> (span, stroke).withCentre (centre), stroke * 0.3f);
                if (getButtonText() == "+")
                    g.fillRoundedRectangle (juce::Rectangle<float> (stroke, span).withCentre (centre), stroke * 0.3f);
            }
        };

    private:
        struct BrowseButton final : juce::Button
        {
            BrowseButton() : Button ("Browse samples") {}
            int artworkInset = 0;

            void paintButton (juce::Graphics& g, bool hover, bool down) override
            {
                const auto face = getLocalBounds().withTrimmedTop (artworkInset).toFloat();
                const auto accent = static_cast<SoundDial*> (getParentComponent())->accent;
                const auto ink = accent.interpolatedWith (Palette::text, down ? 0.65f : hover || hasKeyboardFocus (false) ? 0.35f : 0.0f);
                const float size = std::min (static_cast<SoundDial*> (getParentComponent())->rackDial ? 27.0f : 40.0f, face.getHeight() + 2);
                phoneMenu::drawIcon (g, phoneMenu::folder, face.withSizeKeepingCentre (size, size), ink);
            }
        } browseButton;
        SampleButton previousSample { "-" }, nextSample { "+" };

        void placeSample (juce::Rectangle<int> bounds)
        {
            auto& sample = dials.front();
            sample.setBounds (bounds);
            const int width = sample.sampleButtonWidth();
            auto buttons = sample.getLocalBounds();
            // Keep the glyph aligned with the rack selector without shrinking the hit area.
            browseButton.artworkInset = sample.rackDial
                ? std::clamp (moduleSelector.getY() - bounds.getY() + 1, 0, sample.folderHeight() - 20)
                : 0;
            auto folder = buttons.removeFromTop (sample.folderHeight()).reduced (12, 0);
            if (!sample.rackDial && sample.moduleDial)
            {
                const int inset = std::max (0, (folder.getHeight() - 48) / 2);
                folder.removeFromTop (inset);
                buttons.removeFromBottom (inset);
            }
            browseButton.setBounds (folder);
            buttons = buttons.withSizeKeepingCentre (bounds.getWidth(), std::min (width, buttons.getHeight()));
            previousSample.setBounds (buttons.removeFromLeft (width));
            nextSample.setBounds (buttons.removeFromRight (width));
        }

        ChoiceList moduleList { moduleSelector };
        int selectedModule = 0;
    };
}
