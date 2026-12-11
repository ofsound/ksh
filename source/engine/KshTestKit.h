#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <vector>

namespace ksh
{
class TestKit
{
public:
    static constexpr double tailSeconds = 1.04;

    // Decode once per audio sample rate, before entering the audio callback.
    void prepare (double sampleRate);
    void reset() { activeVoiceCount = 0; }

    class Block
    {
    public:
        Block (TestKit& owner, juce::AudioBuffer<float>& buffer) : kit (owner), output (buffer) {}
        void trigger (int row, int sampleOffset);
        void finish() { mixUntil (output.getNumSamples()); }

    private:
        void mixUntil (int end);
        TestKit& kit;
        juce::AudioBuffer<float>& output;
        int position = 0;
    };

private:
    struct Voice
    {
        const std::vector<float>* sample = nullptr;
        int position = 0;
    };

    std::array<std::vector<float>, 8> samples;
    std::array<Voice, 128> voices {};
    size_t activeVoiceCount = 0;
    double preparedSampleRate = 0.0;
};
} // namespace ksh
