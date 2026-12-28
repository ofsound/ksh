#pragma once
#include "KshTypes.h"
#include <juce_dsp/juce_dsp.h>

namespace ksh::soundEffects
{
// The UI requests one window at a time. Only the owning thread touches the
// samples until release/acquire transfers ownership. Audio never waits for UI.
class FilterScope
{
public:
    static constexpr int order = 10, size = 1 << order;
    void push (float sample) noexcept
    {
        if (state.load (std::memory_order_relaxed) != requested) return;
        if (position == 0 && state.load (std::memory_order_acquire) != requested) return;
        samples[position++] = sample;
        if (position == samples.size())
        {
            position = 0;
            state.store (ready, std::memory_order_release);
        }
    }

    bool read (std::array<float, 2 * size>& output)
    {
        const auto status = state.load (std::memory_order_acquire);
        if (status == requested) return false;
        if (status == ready) std::copy (samples.begin(), samples.end(), output.begin());
        state.store (requested, std::memory_order_release);
        return status == ready;
    }

private:
    enum Status { idle, requested, ready };
    std::atomic<Status> state { idle };
    std::array<float, size> samples {};
    size_t position = 0;
};

inline float reverbSend (double percent)
{
    const float x = static_cast<float> (percent) * 0.01f;
    return x * x;
}

inline float saturate (float value, float drive, int mode)
{
    if (drive <= 0) return value;
    const float x = value * (1.0f + drive);
    const float shaped = mode == 1 ? std::clamp (x, -1.0f, 1.0f)
                       : mode == 2 ? 1.0f - std::abs (std::remainder (x - 1.0f, 4.0f)) : std::tanh (x);
    return shaped / (1.0f + 0.25f * drive);
}

// Each drum hit and synth channel owns its hold state across audio blocks.
struct Drive
{
    double remaining = 0;
    float held = 0;

    float process (float input, float drive, int mode, double rate)
    {
        if (mode != TrackSound::bitcrusher || drive <= 0)
        {
            remaining = 0;
            return saturate (input, drive, mode);
        }

        const float x = std::min (1.0f, drive * 0.1f);
        if (remaining <= 0)
        {
            // Reduce resolution first, then push the clock down to 1.5 kHz.
            // Carry fractional samples so the clock tracks at any host rate.
            const float steps = std::exp2 (12.0f - 10.0f * x);
            const float gain = 1.0f + 2.0f * x;
            const float signal = std::clamp (input * gain, -1.0f, 1.0f);
            held = std::round (signal * steps) / (steps * gain);
            remaining += std::max (1.0, rate * (1.0 + 31.0 * x * x * x) / 48000.0);
        }
        remaining -= 1;
        // Keep some dry attack and quiet tails even at maximum reduction.
        return input + (held - input) * (0.9f * x * (2 - x));
    }
};

inline size_t delaySamples (double rate, double bpm, int division)
{
    return static_cast<size_t> (std::max (1.0, std::round (rate * TrackSound::delaySeconds (bpm, division))));
}

template <size_t channels>
class Delay
{
public:
    void prepare (double rate)
    {
        line.resize (static_cast<size_t> (std::ceil (3.0 * rate)) + 1);
        amount.reset (rate, 0.015);
        reset();
    }
    void reset() { written = 0; }
    size_t historyLength() const { return written == 0 ? 0 : line.size(); }
    void setSend (float send)
    {
        if (written == 0)
            amount.setCurrentAndTargetValue (send);
        else
            amount.setTargetValue (send);
    }
    void process (float* frame, size_t lag, int mode)
    {
        const float mix = amount.getNextValue();
        if (mix <= 0)
        {
            reset();
            return;
        }
        // Medium retains the original mix-dependent repeat length.
        constexpr std::array scales { 0.0f, 0.5f, 1.0f, 1.35f };
        const float feedback = mix * (0.55f + 0.10f * mix) * scales[static_cast<size_t> (mode)];
        auto& next = line[written % line.size()];
        for (size_t i = 0; i < channels; ++i)
        {
            const float echo = written < lag ? 0.0f : line[(written - lag) % line.size()][i];
            next[i] = frame[i] + echo * feedback;
            frame[i] += mix * echo;
        }
        ++written;
    }

private:
    juce::SmoothedValue<float> amount;
    std::vector<std::array<float, channels>> line;
    size_t written = 0;
};

// Only sleep after the last source has stopped and the effects have stayed
// below -160 dBFS. Keep the whole delay history alive across tempo changes.
struct EffectTail
{
    size_t remaining = 0;

    bool update (bool sourceActive, float peak, int frames, double rate, size_t delayHistory)
    {
        if (sourceActive || peak > 1.0e-8f)
            remaining = std::max (static_cast<size_t> (rate * 0.5), delayHistory);
        else
            remaining -= std::min (remaining, static_cast<size_t> (frames));
        return remaining != 0;
    }
};

template <size_t channels>
class Reverb
{
public:
    void prepare (double rate)
    {
        constexpr std::array times { 0.008, 0.013, 0.021, 0.034, 0.055 };
        for (size_t i = 0; i < taps.size(); ++i)
            taps[i] = static_cast<size_t> (rate * times[i]);
        reflections.resize (taps.back() + 1);
        juce::Reverb::Parameters params;
        params.dryLevel = 0;
        params.wetLevel = 0.4f;
        verb.setParameters (params);
        verb.setSampleRate (rate);
        reset();
    }
    void reset()
    {
        // A bypassed unit has already cleared its buffers. Avoid clearing
        // every comb and all-pass line again when a dry strip goes idle.
        if (active >= 0) verb.reset();
        cursor = 0;
        active = -1;
    }
    void process (float* left, float* right, int frames, int mode)
    {
        if (active != mode)
        {
            reset();
            auto params = verb.getParameters();
            params.roomSize = mode == 1 ? 0.88f : 0.5f;
            params.damping = mode == 1 ? 0.28f : 0.5f;
            verb.setParameters (params);
            active = mode;
        }
        if (mode < 0) return;
        if (mode != 2)
        {
            if constexpr (channels == 1)
                verb.processMono (left, frames);
            else
                verb.processStereo (left, right, frames);
            return;
        }
        constexpr std::array gains { 0.51f, -0.38f, 0.29f, 0.19f, -0.12f };
        for (int n = 0; n < frames; ++n)
        {
            for (size_t ch = 0; ch < channels; ++ch)
            {
                auto& sample = (ch == 0 ? left : right)[n];
                reflections[cursor % reflections.size()][ch] = sample;
                sample = 0;
                for (size_t j = 0; j < taps.size(); ++j)
                    if (cursor >= taps[j])
                        sample += gains[j] * reflections[(cursor - taps[j]) % reflections.size()][ch];
            }
            ++cursor;
        }
    }

private:
    juce::Reverb verb;
    std::vector<std::array<float, channels>> reflections;
    std::array<size_t, 5> taps {};
    size_t cursor = 0;
    int active = -1;
};

class FilterPeak
{
public:
    void prepare (double rate, juce::uint32 channels)
    {
        filter.prepare ({ rate, 1, channels });
        filter.setType (juce::dsp::StateVariableTPTFilterType::bandpass);
        reset();
    }
    void reset() { gain = 0; }
    void configure (double rate, double cutoff, float resonance)
    {
        if (resonance > 0)
        {
            if (gain <= 0) filter.reset();
            filter.setCutoffFrequency (static_cast<float> (std::min (cutoff, rate * 0.45)));
            filter.setResonance (0.7f + 3.5f * resonance);
        }
        gain = resonance * 0.55f;
    }
    float process (int channel, float x)
    {
        return gain > 0 ? x + gain * filter.processSample (channel, x) : x;
    }

private:
    juce::dsp::StateVariableTPTFilter<float> filter;
    float gain = 0;
};
}
