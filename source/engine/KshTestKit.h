#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include "KshNativePlayback.h"
#include <array>
#include <atomic>
#include <vector>

namespace ksh
{
class TestKit
{
public:
    static constexpr double tailSeconds = 26.0;

    // Decode once per audio sample rate, before entering the audio callback.
    void prepare (double sampleRate);
    void reset();

    struct Activity
    {
        std::array<float, 2> peaks {};
        bool noteOn = false;
    };
    Activity takeActivity (size_t track);

    class Block
    {
    public:
        Block (TestKit&, juce::AudioBuffer<float>&, const PlaybackSnapshot&, double bpm, bool preview);
        void triggerSound (int track, int sampleOffset, int velocity);
        void trigger (int track, int sampleOffset, int velocity);
        void finish();

    private:
        void mixUntil (int end);
        TestKit& kit;
        juce::AudioBuffer<float>& output;
        const PlaybackSnapshot& state;
        double tempo;
        bool previewEnabled;
        int position = 0;
        std::array<Activity, Constants::maxChannels> activity {};
    };

private:
    struct Meter
    {
        std::array<std::atomic<float>, 2> peaks {};
        std::atomic<bool> noteOn { false };
    };
    std::array<Meter, Constants::maxChannels> meters {};
    struct Voice
    {
        const std::vector<float>* sample = nullptr;
        int position = 0;
        float gain = 0;
    };

    struct Strip
    {
        struct Hit
        {
            const std::vector<float>* sample = nullptr;
            size_t cursor = 0;
            float gain = 0;
            float low = 0;
        };
        std::array<Hit, 12> hits {};
        size_t next = 0, written = 0;
        bool reverbActive = false;
        int module = -1;
        std::vector<float> delay;
        juce::Reverb verb;
        void reset();
        void render (juce::AudioBuffer<float>&, int start, int frames, const TrackSound&, double rate, double bpm, Activity&);
    };
    std::unique_ptr<Strip[]> strips;
    std::array<std::vector<float>, 48> samples;
    std::array<Voice, 128> voices {};
    size_t activeVoiceCount = 0;
    double preparedSampleRate = 0.0;
};
} // namespace ksh
