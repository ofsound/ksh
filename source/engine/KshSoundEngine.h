#pragma once
#include "KshLadder.h"
#include "KshSoundEffects.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include "KshNativePlayback.h"
#include <array>
#include <atomic>
#include <vector>

namespace ksh
{
class SoundEngine
{
public:
    static constexpr double tailSeconds = 26.0;

    using Waveform = SampleWaveform;
    static juce::Result readOneShot (const juce::File&, UserSample&);
    // Message-thread only. Never read a live voice or a mutable playback buffer.
    static const Waveform& waveform (size_t index);
    static double playbackSpeed (double semitones) { return std::exp2 (semitones / 12.0); }
    static double decayGain (double remaining, int slope)
    {
        const double e = std::clamp (remaining, 0.0, 1.0);
        const auto squared = e * e;
        return slope == 1 ? e : slope == 2 ? squared * e
             : slope == 3 ? squared * squared * squared : squared;
    }

    // Decode once per audio sample rate, before entering the audio callback.
    void prepare (double sampleRate, int blockSize = 512);
    void reset();

    struct Activity
    {
        std::array<float, 2> peaks {};
        bool noteOn = false;
    };
    void setMasterLevel (int level) { masterLevel.store (std::clamp (level, 0, 100), std::memory_order_relaxed); }
    int getMasterLevel() const { return masterLevel.load (std::memory_order_relaxed); }
    std::array<soundEffects::FilterScope, Constants::maxChannels> scopes;
    float filterLevel (size_t track) const { return meters[track].filter.load (std::memory_order_relaxed); }
    Activity takeActivity (size_t track);

    class Block
    {
    public:
        Block (SoundEngine&, juce::AudioBuffer<float>&, const PlaybackSnapshot&, double bpm);
        void setMelodicLocks (int offset, const SoundLocks& locks)
        {
            if (offset >= output.getNumSamples()) return;
            if (eventCount && synth.motion[eventCount - 1].offset == offset) --eventCount;
            if (eventCount < synth.motion.size()) synth.motion[eventCount++] = { offset, locks };
        }
        std::span<const MelodicLockEvent> melodicEvents() const { return { synth.motion.data(), eventCount }; }
        void addArticulation (MelodicArticulation a)
        {
            if (noteCount < synth.notes.size()) synth.notes[noteCount++] = a;
        }
        std::span<const MelodicArticulation> articulations() const { return { synth.notes.data(), noteCount }; }
        void setLocks (size_t track, int sampleOffset, const SoundLocks&);
        void triggerSound (int track, int sampleOffset, int velocity, const DrumLocks* origin = nullptr);
        void finishTracks (bool soloMelodic);
        void finish();

    private:
        void mixUntil (int end);
        SoundEngine& synth;
        juce::AudioBuffer<float>& output;
        const PlaybackSnapshot& state;
        double tempo;
        size_t eventCount = 0, noteCount = 0;
        int position = 0;
        std::array<TrackSound, Constants::maxChannels> sounds;
        std::array<bool, Constants::maxChannels> locked {};
        std::array<SoundLocks, Constants::maxChannels> onsetGlides {};
        const TrackSound& patchFor (size_t i) const { return locked[i] ? sounds[i] : state.channels[i].sound; }
        std::array<Activity, Constants::maxChannels + 1> activity {};
    };

private:
    std::vector<MelodicArticulation> notes;
    std::vector<MelodicLockEvent> motion;
    struct Meter
    {
        std::array<std::atomic<float>, 2> peaks {};
        std::atomic<float> filter { 0 };
        std::atomic<bool> noteOn { false };
    };
    std::array<Meter, Constants::maxChannels + 1> meters {};
    std::atomic<int> masterLevel { 80 };
    juce::SmoothedValue<float> rackGain { 1.0f };
    juce::SmoothedValue<float> masterGain { 1.0f };
    struct Strip
    {
        struct Hit
        {
            const std::vector<float>* sample = nullptr;
            double cursor = 0, speed = 1, envelope = 1, fadeStep = 0;
            float gain = 0;
            float low = 0;
            soundEffects::Drive shaper;
        };
        std::array<Hit, 12> hits {};
        size_t next = 0;
        double filterEnvelope = 0, filterFade = 0;
        int module = -1;
        uint64_t sampleIdentity = 0;
        soundEffects::Delay<1> delay;
        soundEffects::Reverb<1> verb;
        soundEffects::EffectTail tail;
        Ladder ladder;
        soundEffects::FilterPeak peakFilter;
        float limiterGain = 1, limiterRelease = 0;
        void reset();
        void render (juce::AudioBuffer<float>&, int start, int frames, const TrackSound&, double rate, double bpm, Activity&, soundEffects::FilterScope&);
    };
    std::unique_ptr<Strip[]> strips;
    std::array<std::vector<float>, TrackSound::kitCount * TrackSound::kitSize> samples;
    double preparedSampleRate = 0.0;
};
} // namespace ksh
