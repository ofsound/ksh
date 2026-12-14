#pragma once
#include "KshLadder.h"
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
                 const juce::MidiBuffer& live, bool forwarded, double bpm = 120);
    std::atomic<uint32_t> keyboard { 0 };
    static constexpr int firstKey = 48;

private:
    struct Mode
    {
        float real = 0, imag = 0, cosine = 0, sine = 0, excitation = 0;
        juce::SmoothedValue<float> gain;
    };
    struct Voice
    {
        std::array<Mode, 4> modes;
        juce::ADSR envelope;
        uint64_t age = 0;
        int note = 0, channel = 0;
        bool held = false;
        float velocity = 0, pan = 0;
    };
    std::array<Voice, polyphony> voices;
    std::array<bool, 33> pedal {};
    std::array<float, 33> bend {};
    MelodicPatch patch;
    juce::SmoothedValue<float> level, drive, width;
    using Stereo = std::array<float, 2>;
    juce::SmoothedValue<float> lowPass, highPass, room, echo;
    Stereo low {}, bass {};
    Ladder ladder;
    juce::Reverb verb;
    std::vector<Stereo> delayLine;
    size_t written = 0;
    bool roomActive = false;
    Stereo effects (Stereo, size_t lag);
    double rate = 48000;
    uint64_t age = 0;
    uint32_t random = 42, keys = 0;
    bool active = false;
    void configure (Voice&, bool start);
    void event (int channel, int type, int note, int value);
};
}
