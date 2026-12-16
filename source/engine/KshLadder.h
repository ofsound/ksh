#pragma once

#include <juce_dsp/juce_dsp.h>

namespace ksh
{
// One prepared filter per strip or stereo instrument. Classic uses the
// original one-pole path, and crossing the centre clears the ladder's tail.
class Ladder final : private juce::dsp::LadderFilter<float>
{
public:
    void prepare (double rate, juce::uint32 channels)
    {
        juce::dsp::LadderFilter<float>::prepare ({ rate, 1, channels });
        setResonance (0.22f);
        clear();
    }

    void clear()
    {
        active = false;
        reset();
    }

    bool configure (int style, int tone, double rate, float resonanceValue = 0.22f)
    {
        if (style == 0 || tone == 0)
        {
            if (active) clear();
            return false;
        }
        const double amount = tone * 0.01;
        const double cutoff = tone < 0 ? 20000 * std::pow (0.003, -amount) : 25 * std::pow (600.0, amount);
        setResonance (resonanceValue);
        setCutoffFrequencyHz (static_cast<float> (std::min (cutoff, rate * 0.45)));
        setMode (style == 1 ? (tone < 0 ? Mode::LPF12 : Mode::HPF12)
                            : (tone < 0 ? Mode::LPF24 : Mode::HPF24));
        if (!active) reset();
        active = true;
        return true;
    }

    void moveCutoff (float hz) { setCutoffFrequencyHz (hz); }

    float mono (float sample)
    {
        updateSmoothers();
        return processSample (sample, 0);
    }

    bool stereo (std::array<float, 2>& samples)
    {
        if (!active) return false;
        updateSmoothers();
        for (size_t i = 0; i < samples.size(); ++i)
            samples[i] = processSample (samples[i], i);
        return true;
    }

private:
    bool active = false;
};
}
