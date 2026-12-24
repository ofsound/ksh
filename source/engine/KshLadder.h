#pragma once

#include "KshTypes.h"
#include <juce_dsp/juce_dsp.h>

namespace ksh
{
// One prepared filter per strip or stereo instrument. Classic uses the
// original one-pole path, and crossing the centre clears the ladder's tail.
class Ladder final : private juce::dsp::LadderFilter<float>
{
public:
    static double frequency (int style, double tone)
    {
        const double amount = tone * 0.01;
        // Bandpass spans eight octaves without the DJ filter's centre detent.
        if (style >= TrackSound::firstBandpass) return 1000.0 * std::exp2 (4.0 * amount);
        return tone < 0 ? 20000 * std::pow (0.003, -amount) : 25 * std::pow (600.0, amount);
    }

    void prepare (double rate, juce::uint32 channels)
    {
        juce::dsp::LadderFilter<float>::prepare ({ rate, 1, channels });
        setResonance (0.22f);
        clear();
    }

    void clear()
    {
        active = bandpass = false;
        bandState = {};
        reset();
    }

    bool configure (int style, double tone, double rate, float resonanceValue = 0.22f)
    {
        if (style >= TrackSound::firstBandpass && style <= TrackSound::lastFilter)
        {
            if (!bandpass) bandState = {};
            active = bandpass = true;
            radians = juce::MathConstants<double>::pi / rate;
            constexpr std::array<double, 3> widths { 1.8, 0.72, 0.24 };
            damping = widths[static_cast<size_t> (style - TrackSound::firstBandpass)]
                    / (1.0 + 2.0 * std::clamp ((resonanceValue - 0.22f) / 0.66f, 0.0f, 1.0f));
            moveCutoff (static_cast<float> (std::min (frequency (style, tone), rate * 0.45)));
            return true;
        }
        if (bandpass) clear();
        if (style == 0 || juce::approximatelyEqual (tone, 0.0))
        {
            if (active) clear();
            return false;
        }
        const double cutoff = frequency (style, tone);
        setResonance (resonanceValue);
        setCutoffFrequencyHz (static_cast<float> (std::min (cutoff, rate * 0.45)));
        setMode (style == 1 ? (tone < 0 ? Mode::LPF12 : Mode::HPF12)
                            : (tone < 0 ? Mode::LPF24 : Mode::HPF24));
        if (!active) reset();
        active = true;
        return true;
    }

    void moveCutoff (float hz)
    {
        if (!bandpass) return setCutoffFrequencyHz (hz);
        g = std::tan (radians * hz);
        gain = 1.0 / (1.0 + g * (g + damping));
    }

    float mono (float sample)
    {
        if (bandpass) return processBand (sample, 0);
        updateSmoothers();
        return processSample (sample, 0);
    }

    bool stereo (std::array<float, 2>& samples)
    {
        if (!active) return false;
        if (bandpass)
        {
            for (size_t i = 0; i < samples.size(); ++i)
                samples[i] = processBand (samples[i], i);
            return true;
        }
        updateSmoothers();
        for (size_t i = 0; i < samples.size(); ++i)
            samples[i] = processSample (samples[i], i);
        return true;
    }

private:
    // Trapezoidal state-variable filter with unity peak gain at every width.
    struct Integrators { double band = 0, low = 0; };
    std::array<Integrators, 2> bandState {};
    double radians = 0, damping = 1, g = 0, gain = 1;
    bool active = false, bandpass = false;

    float processBand (float input, size_t channel)
    {
        auto& state = bandState[channel];
        const double band = gain * (state.band + g * (input - state.low));
        const double low = state.low + g * band;
        state.band = 2 * band - state.band;
        state.low = 2 * low - state.low;
        return static_cast<float> (band * damping);
    }
};
}
