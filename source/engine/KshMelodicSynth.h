#pragma once
#include "KshLadder.h"
#include "KshSoundEffects.h"
#include "KshMelodic.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace ksh
{
class MelodicSynth
{
public:
    static constexpr size_t polyphony = 32;
    void prepare (double);
    void reset();
    void render (juce::AudioBuffer<float>&, const MelodicSettings&, const juce::MidiBuffer&,
                 const juce::MidiBuffer& live, bool forwarded, double bpm = 120, std::span<const MelodicLockEvent> motion = {},
                 std::span<const MelodicArticulation> articulations = {}, bool playing = true, LiveDrums drums = {});
    soundEffects::FilterScope scope;
    std::atomic<float> filterLevel { 0 };
    std::atomic<bool> noteHit { false };
    std::atomic<uint32_t> keyboard { 0 };
    static constexpr int firstKey = 48;

private:
    struct Mode
    {
        float real = 0, imag = 0, cosine = 0, sine = 0, excitation = 0;
        juce::SmoothedValue<float> gain;
        float brightness = 1;
    };
    struct Envelope
    {
        using P = MelodicPatch;
        P::Control stage = P::count;
        float progress = 0, value = 0, releaseStart = 0, sustain = 0;
        float attackStep = 0, decayStep = 0, releaseStep = 0;
        int attackSlope = 0, decaySlope = 0, releaseSlope = 0;
        void configure (const P&, double);
        bool isActive() const { return stage != P::count; }
        void reset() { stage = P::count; progress = value = 0; }
        void noteOn() { reset(); stage = P::attack; }
        void noteOff()
        {
            if (!isActive() || stage == P::release) return;
            stage = P::release;
            releaseStart = value;
            progress = 0;
        }
        float getNextSample();
    };
    struct Voice
    {
        std::array<Mode, 6> modes;
        Envelope envelope, filterEnvelope;
        uint64_t age = 0;
        int note = 0, channel = 0;
        bool held = false, bridging = false;
        uint64_t holdUntil = 0, onset = 0;
        double pitch = 0, pitchStep = 0;
        int remaining = 0;
        void release()
        {
            held = bridging = false;
            holdUntil = 0;
            envelope.noteOff();
            filterEnvelope.noteOff();
        }
        float velocity = 0, pan = 0;
        float burst = 1, low = 0, coefficient = 0, increment = 0;
        int filterCountdown = 0, filterMode = 0;
        Ladder ladder;
        soundEffects::FilterPeak peak;
    };
    std::array<Voice, polyphony> voices;
    struct HeldKey { int channel, note, velocity; };
    using KeyStack = std::array<HeldKey, 128 * 33>;
    const std::unique_ptr<KeyStack> heldKeys = std::make_unique<KeyStack>();
    size_t heldCount = 0;
    uint64_t clockSamples = 0;
    struct Chord
    {
        struct Origin { double pitch; bool held; };
        std::array<Origin, polyphony> origins {};
        size_t count = 0;
        uint64_t start = 0;
        bool valid = false;
    };
    using ChordHistory = std::array<Chord, 33>;
    const std::unique_ptr<ChordHistory> chords = std::make_unique<ChordHistory>();
    void clearVoices();
    void startNote (HeldKey, MelodicArticulation);
    void tune (Voice&, bool start);
    std::array<bool, 33> pedal {};
    std::array<float, 33> bend {};
    MelodicPatch patch;
    juce::SmoothedValue<float> muteGain, level, drive, width, impactAmount, motionAmount, depth;
    float burstDecay = 0, cutoffHz = 0, filterQ = 0;
    std::array<float, 4> brightnessDecay {};
    bool voiceFilter = false;
    float filterVoice (Voice&, float sample, float octaves);
    using Stereo = std::array<float, 2>;
    juce::SmoothedValue<float> lowPass, highPass, room;
    Stereo low {}, bass {};
    std::array<soundEffects::Drive, 2> shapers {};
    Ladder ladder;
    soundEffects::Reverb<2> verb;
    soundEffects::Delay<2> delay;
    soundEffects::EffectTail effectTail;
    soundEffects::FilterPeak peakFilter;
    Stereo effects (Stereo, size_t lag);
    double rate = 48000;
    uint64_t age = 0;
    uint32_t random = 42, keys = 0;
    bool active = false;
    void configure (Voice&, bool start);
    void event (int channel, int type, int note, int value, MelodicArticulation = {});
};
}
