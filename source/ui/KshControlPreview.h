#pragma once
#include "KshModuleView.h"

namespace ksh::ui
{
    class ControlPreview final : public juce::Component
    {
    public:
        ControlPreview (EditorController& c, ModuleView& rack) : controller (c), modules (rack)
        {
            setAlwaysOnTop (true);
            setInterceptsMouseClicks (false, false);
            setAccessible (false);
            modules.previewDial = [this] (SoundDial& target, size_t row, int control)
            {
                if (inInspector) return;
                const bool filterDial = control == TrackSound::filter || control == TrackSound::filterEnv || control == TrackSound::resonance;
                if (filterDial && (row != track || !isVisible() || !filter))
                {
                    bands.fill (0);
                    controller.processor.filterScopeForUi (row).read (windowData);
                }
                anchor = &target;
                track = row;
                filter = filterDial;
                values = {};
                if (filter || showDialValue()) show();
                else setVisible (false);
            };
            modules.previewCapture = [this] (juce::Component& arm, size_t row, const SoundLocks& held)
            {
                if (inInspector)
                {
                    if (track != row) return;
                    values = held;
                    expires = juce::Time::getMillisecondCounterHiRes() + 450;
                    repaint();
                    return;
                }
                if (!activeDial() || track != row)
                {
                    anchor = &arm;
                    filter = false;
                }
                track = row;
                values = held;
                show();
            };
        }

        static void paintDialValue (juce::Graphics& g, juce::Rectangle<float> label, const juce::String& title, const juce::String& value, juce::Colour accent)
        {
            text (g, title, label.removeFromTop (28), 22, Palette::text, true);
            g.setColour (accent);
            g.setFont (font (40, true));
            SoundDial::drawValue (g, value, label);
        }

        void paintPortraitFilter (juce::Graphics& g, juce::Rectangle<float> plot, size_t row, juce::Colour ink)
        {
            if (row != track) bands.fill (0);
            track = row;
            updateSpectrum();
            paintFilter (g, plot, ink);
        }

        std::function<juce::Rectangle<int>()> spectrumArea;
        juce::Rectangle<int> projectBounds;
        ChoiceList filterList { *this };
        bool largeReadout = false;
        void setInspector (juce::Component& panel, int channel, juce::Rectangle<int> area)
        {
            if (channel < 0)
            {
                if (!inInspector) return;
                filterList.close();
                inInspector = false;
                setVisible (false);
                setInterceptsMouseClicks (false, false);
                setAlwaysOnTop (true);
                anchor = nullptr;
                values = {};
                return;
            }
            const auto row = static_cast<size_t> (channel);
            if (!inInspector || track != row || epoch != controller.state.documentEpoch)
            {
                overSpectrum = false;
                inInspector = true;
                filter = true;
                track = row;
                anchor = &panel;
                epoch = controller.state.documentEpoch;
                values = {};
                bands.fill (0);
                setAlwaysOnTop (false);
                setInterceptsMouseClicks (true, false);
                toFront (false);
            }
            setBounds (area.withWidth (std::min (600, area.getWidth())));
            setVisible (true);
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            setMouseCursor (inInspector && filterLabel.contains (e.position) && !melodic() ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (!inInspector || !filterLabel.contains (e.position) || melodic()) return;
            juce::StringArray types;
            for (const auto* name : TrackSound::filterNames) types.add (name);
            filterList.open (std::move (types), controller.state.playback.channels[track].sound.filterMode,
                [safe = SafePointer<ControlPreview> (this), row = track, document = epoch] (int choice)
                {
                    if (!safe || !safe->inInspector || !safe->isShowing() || row != safe->track
                        || document != safe->controller.processor.getUiBridge().getDocumentEpoch()) return;
                    if (auto* panel = dynamic_cast<SoundPanel*> (safe->anchor.getComponent()))
                        panel->change (TrackSound::filterType, choice);
                }, filterLabel.toNearestInt().withWidth (190).constrainedWithin (getLocalBounds()), 34);
        }

        void refresh()
        {
            if (!isVisible()) return;
            if (inInspector)
            {
                if (values != SoundLocks {})
                {
                    const auto now = juce::Time::getMillisecondCounterHiRes();
                    if (modules.capturing()) expires = now + 280;
                    else if (now > expires) values = {};
                }
                updateSpectrum();
                repaint();
                return;
            }
            const bool held = activeDial() || (values != SoundLocks {} && modules.capturing());
            if (!anchor || !anchor->isShowing() || controller.state.documentEpoch != epoch
                || (!held && juce::Time::getMillisecondCounterHiRes() > expires))
                return setVisible (false);
            if (filter) updateSpectrum();
            if (held) expires = juce::Time::getMillisecondCounterHiRes() + 280;
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            if (!anchor) return;
            const auto accent = melodic() ? Palette::accent : Palette::channel (static_cast<int> (track), controller.drumColors);
            if (overSpectrum)
            {
                g.fillAll (Palette::shell);
                paintFilter (g, getLocalBounds().toFloat().reduced (8), accent);
                return;
            }
            if (inInspector) g.fillAll (Palette::shell);
            auto body = getLocalBounds().toFloat().reduced (inInspector ? 1 : 12);
            const auto target = getLocalArea (anchor, anchor->getLocalBounds()).toFloat();
            paintPopupPanel (g, (filter || showDialValue()) ? popupPanelOutline (body, 8) : popupPanelOutline (body, 8, target), accent, glow);
            body.reduce (10, 6);
            if (showDialValue())
                if (auto* dial = dynamic_cast<SoundDial*> (anchor.getComponent()))
                {
                    auto label = !filter && values == SoundLocks {} ? body.withSizeKeepingCentre (body.getWidth(), 76) : body.removeFromTop (76);
                    paintDialValue (g, label, dial->getName(), dial->displayValue(), accent);
                }
            if (filter)
            {
                const auto plot = inInspector && values != SoundLocks {}
                    ? body.removeFromLeft (body.getWidth() * 0.55f)
                    : body.removeFromTop (inInspector ? body.getHeight() : largeReadout ? 88.0f : 124.0f);
                paintFilter (g, plot, accent);
                if (inInspector) body.removeFromLeft (16);
            }
            const auto position = modules.previewPosition();
            if (values == SoundLocks {} || position.source < 0) return;
            const auto& state = controller.state.playback;
            const auto src = static_cast<size_t> (position.source);
            const auto& pattern = state.sourceSettings[src];
            const int playing = controller.processor.getCurrentStepForUi() <= 0 ? -1 : melodic() ? melodicLockStep (state, position.globalStep, position.source, position.loop)
                                          : soundLockStep (state, static_cast<int> (track), position.globalStep, position.source, position.loop);
            const auto lanes = MelodicRack::lanesFor (melodic());
            const bool compact = inInspector && body.getHeight() < 72;
            const float laneHeight = compact ? body.getHeight() : 72.0f;
            for (size_t i = 0; i < lanes.size() && body.getHeight() >= laneHeight; ++i)
            {
                if (!values[i]) continue;
                auto plot = body.removeFromTop (laneHeight);
                const auto& lane = lanes[i];
                const int value = lane.decode (values[i]) + (lane.control == TrackSound::sample ? 1 : 0);
                const auto title = plot.removeFromTop (compact ? 17 : 22);
                const auto readout = lane.control == TrackSound::glideTime ? juce::String (juce::roundToInt (MelodicPatch::glideMs (value))) + " ms"
                                                                          : juce::String (value);
                text (g, juce::String (lane.label) + "   " + readout, title, 15, Palette::text, true, juce::Justification::centredLeft);
                text (g, "REC MOD", title, 11, Palette::recording, true, juce::Justification::centredRight);
                plot.removeFromBottom (3);
                const float width = plot.getWidth() / static_cast<float> (pattern.stepCount);
                for (int step = 0; step < pattern.stepCount; ++step)
                {
                    const auto index = static_cast<size_t> (step);
                    const auto code = melodic() ? pattern.melodicLocks[index][i] : state.sources[src][track][index].soundLocks[i];
                    auto bar = plot.withX (plot.getX() + width * static_cast<float> (step)).withWidth (width - 1);
                    g.setColour (accent.withAlpha (step == playing ? 0.45f : step % 4 == 0 ? 0.20f : 0.10f));
                    g.fillRect (bar);
                    if (!code) continue;
                    const float amount = static_cast<float> (lane.decode (code) - lane.low) / static_cast<float> (lane.high - lane.low);
                    bar.removeFromTop ((bar.getHeight() - 2) * (1 - amount));
                    g.setColour (step == playing ? Palette::text : accent);
                    g.fillRect (bar);
                }
            }
        }

    private:
        bool inInspector = false;
        EditorController& controller;
        ModuleView& modules;
        juce::Component::SafePointer<juce::Component> anchor;
        melatonin::DropShadow glow { juce::Colours::transparentBlack, 10, {}, 1 };
        SoundLocks values {};
        size_t track = 0;
        juce::Rectangle<float> filterLabel;
        bool filter = false, overSpectrum = false;
        uint64_t epoch = 0;
        double expires = 0;
        bool melodic() const { return track == Constants::maxChannels; }
        bool activeDial() const
        {
            auto* dial = dynamic_cast<SoundDial*> (anchor.getComponent());
            return dial && dial->previewActive();
        }
        bool showDialValue() const
        {
            return (largeReadout || modules.isVisible()) && dynamic_cast<SoundDial*> (anchor.getComponent()) != nullptr;
        }

        void show()
        {
            auto* parent = getParentComponent();
            if (!parent || !anchor) return;
            epoch = controller.state.documentEpoch;
            expires = juce::Time::getMillisecondCounterHiRes() + 450;
            const auto target = parent->getLocalArea (anchor, anchor->getLocalBounds());
            const int rows = std::min (2, static_cast<int> (std::ranges::count_if (values, [] (auto v) { return v != 0; })));
            const bool showValue = showDialValue();
            const auto spectrum = filter && melodic() && spectrumArea ? spectrumArea() : juce::Rectangle<int>();
            overSpectrum = !spectrum.isEmpty();
            const int height = 36 + (showValue ? 76 : 0) + (filter ? (largeReadout ? 88 : 124) : 0) + 72 * rows;
            const int width = std::min (parent->getWidth(), rows ? 400 : largeReadout ? 300 : 344);
            const int y = target.getY() >= height ? target.getY() - height : target.getBottom();
            // Keep the plot in one place as the user moves between filter controls.
            const auto bounds = filter || showValue
                ? juce::Rectangle<int> (0, 0, showValue && largeReadout ? std::min (width, parent->getWidth() / 4) : width, height)
                : juce::Rectangle<int> (target.getCentreX() - width / 2, y, width, height);
            const bool projectReadout = !projectBounds.isEmpty() && modules.isVisible() && showValue && !filter && !rows;
            setBounds (projectReadout ? projectBounds : overSpectrum ? spectrum : bounds.constrainedWithin (parent->getLocalBounds()));
            setVisible (true);
            toFront (false);
            repaint();
        }

        using Scope = soundEffects::FilterScope;
        juce::dsp::FFT transformFFT { Scope::order };
        juce::dsp::WindowingFunction<float> hann { Scope::size, juce::dsp::WindowingFunction<float>::hann };
        std::array<float, 2 * Scope::size> windowData {};
        std::array<float, 24> bands {};

        void updateSpectrum()
        {
            for (auto& band : bands) band *= 0.87f;
            if (!controller.processor.filterScopeForUi (track).read (windowData)) return;
            hann.multiplyWithWindowingTable (windowData.data(), Scope::size);
            transformFFT.performFrequencyOnlyForwardTransform (windowData.data(), true);
            const double binHz = controller.processor.getSampleRate() / Scope::size;
            for (size_t bin = 1; bin <= Scope::size / 2; ++bin)
            {
                const double hz = static_cast<double> (bin) * binHz;
                if (hz < 20 || hz >= 20000) continue;
                auto& level = bands[static_cast<size_t> (8 * std::log10 (hz / 20))];
                const float db = juce::Decibels::gainToDecibels (windowData[bin] * (2.0f / Scope::size), -72.0f);
                level = std::max (level, std::min (1.0f, (db + 72) / 72));
            }
        }

        void paintFilter (juce::Graphics& g, juce::Rectangle<float> plot, juce::Colour accent)
        {
            int mode;
            double tone, env, resonance;
            if (melodic())
            {
                const auto patch = modules.displayedMelodicPatch();
                tone = patch.precise (MelodicPatch::filter);
                mode = patch.values[MelodicPatch::filterType];
                env = patch.precise (MelodicPatch::filterEnv);
                resonance = patch.precise (MelodicPatch::filterResonance);
            }
            else
            {
                const auto sound = modules.displayedSound (track);
                tone = sound.precise (TrackSound::filter, sound.current().tone);
                mode = sound.filterMode;
                env = sound.precise (TrackSound::filterEnv, sound.current().filterEnvelope);
                resonance = sound.resonancePercent();
            }
            const bool band = mode >= TrackSound::firstBandpass;
            const bool bypass = !band && juce::approximatelyEqual (tone, 0.0);
            const double base = Ladder::frequency (mode, tone);
            const double hz = std::clamp (base * std::exp2 (0.05 * env * controller.processor.filterLevelForUi (track)), 20.0, 20000.0);
            const bool compact = plot.getHeight() < 60;
            auto title = compact ? plot.removeFromLeft (190) : plot.removeFromTop (22);
            const auto frequency = title.removeFromRight (64);
            if (inInspector && !melodic())
            {
                filterLabel = title.withWidth (std::min (120.0f, title.getWidth()));
                const auto arrow = filterLabel.withTrimmedRight (6).getRight();
                const auto y = filterLabel.getCentreY();
                g.setColour (accent);
                g.drawLine (arrow - 8, y - 2, arrow - 4, y + 2, 1.5f);
                g.drawLine (arrow - 4, y + 2, arrow, y - 2, 1.5f);
                title = filterLabel.withTrimmedRight (16);
            }
            text (g, TrackSound::filterNames[static_cast<size_t> (mode)], title.withTrimmedRight (4), 14, Palette::text, true, juce::Justification::centredLeft);
            text (g, bypass ? juce::String ("Bypass") : juce::String (juce::roundToInt (hz)) + " Hz", frequency, 14, accent, true, juce::Justification::centredRight);
            if (compact) plot.removeFromLeft (10);
            else plot.removeFromBottom (4);
            g.setColour (Palette::app.withAlpha (0.6f));
            g.fillRoundedRectangle (plot, 4);
            const auto xFor = [&] (double f) { return plot.getX() + plot.getWidth() * static_cast<float> (std::log10 (f / 20) / 3); };
            g.setColour (Palette::text.withAlpha (0.14f));
            for (double f : { 100., 1000., 10000. }) g.drawVerticalLine (juce::roundToInt (xFor (f)), plot.getY(), plot.getBottom());
            const float width = plot.getWidth() / static_cast<float> (bands.size());
            g.setColour (accent.withAlpha (0.38f));
            for (size_t i = 0; i < bands.size(); ++i)
            {
                const float height = bands[i] * (plot.getHeight() - 4);
                g.fillRect (plot.getX() + static_cast<float> (i) * width + 1, plot.getBottom() - height - 2, width - 2, height);
            }
            // Schematic response on a logarithmic frequency axis.
            juce::Path curve;
            for (int i = 0; i <= 128; ++i)
            {
                const double f = 20 * std::pow (1000., i / 128.);
                const double oct = std::log2 (f / hz);
                const double attenuation = band ? std::abs (oct) * (mode - 2) : std::max (0., tone < 0 ? oct : -oct) * (mode == 2 ? 4 : mode == 1 ? 2 : 1);
                const double level = bypass ? 0.68 : 0.68 * std::exp (-attenuation) + 0.0028 * resonance * std::exp (-oct * oct * 12);
                const auto point = plot.getRelativePoint (static_cast<float> (i) / 128, 0.98f - 0.96f * static_cast<float> (level));
                if (i == 0) curve.startNewSubPath (point);
                else curve.lineTo (point);
            }
            g.setColour (accent);
            g.strokePath (curve, juce::PathStrokeType (2));
            if (!bypass)
            {
                g.setColour (Palette::text.withAlpha (0.6f));
                g.drawVerticalLine (juce::roundToInt (xFor (hz)), plot.getY(), plot.getBottom());
            }
        }
    };
}
