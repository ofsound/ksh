#include "KshMelodicSynth.h"
#include "KshConstants.h"
#include <bit>

namespace ksh
{
using P = MelodicPatch;

void MelodicSynth::Envelope::configure (const P& parameters, double sampleRate)
{
    const auto step = [&] (P::Control control) { return static_cast<float> (1.0 / (sampleRate * parameters.seconds (control))); };
    attackStep = step (P::attack);
    decayStep = step (P::decay);
    releaseStep = step (P::release);
    sustain = static_cast<float> (parameters.values[P::sustain]) * 0.01f;
    attackSlope = parameters.values[P::attackSlope];
    decaySlope = parameters.values[P::decaySlope];
    releaseSlope = parameters.values[P::releaseSlope];
}

float MelodicSynth::Envelope::getNextSample()
{
    if (stage == P::sustain) return value = sustain;
    if (!isActive()) return 0;
    progress = std::min (1.0f, progress + (stage == P::attack ? attackStep : stage == P::decay ? decayStep : releaseStep));
    if (stage == P::attack)
        value = P::curve (progress, attackSlope);
    else if (stage == P::decay)
        value = sustain + (1 - sustain) * P::curve (1 - progress, decaySlope);
    else
        value = releaseStart * P::curve (1 - progress, releaseSlope);
    if (progress >= 1)
    {
        progress = 0;
        stage = stage == P::attack ? P::decay : stage == P::decay ? P::sustain : P::count;
    }
    return value;
}

void MelodicSynth::prepare (double sampleRate)
{
    rate = sampleRate;
    delayLine.resize (static_cast<size_t> (std::ceil (rate * 1.5)) + 1);
    juce::Reverb::Parameters params;
    params.dryLevel = 0;
    params.wetLevel = 0.4f;
    params.roomSize = 0.74f;
    verb.setParameters (params);
    verb.setSampleRate (rate);
    ladder.prepare (rate, 2);
    for (auto& voice : voices)
    {
        for (auto& mode : voice.modes)
            mode.gain.reset (rate, 0.012);
    }
    for (auto* smoother : { &level, &drive, &width, &lowPass, &highPass, &room, &echo })
        smoother->reset (rate, 0.012);
    reset();
}

void MelodicSynth::reset()
{
    for (auto& voice : voices)
        voice.envelope.reset();
    if (roomActive) verb.reset();
    roomActive = false;
    ladder.clear();
    low = bass = {};
    written = 0;
    age = keys = 0;
    pedal.fill (false);
    bend.fill (0);
    active = false;
    random = 42;
}

void MelodicSynth::configure (Voice& voice, bool start)
{
    const auto& p = patch.values;
    if (start || !voice.envelope.isActive() || voice.held)
        voice.envelope.configure (patch, rate);

    // Four noise-driven complex poles. Sample the spectral envelope at each
    // resonance so moving XY doesn't require a separate FFT for every note.
    const int transpose = 12 * p[P::octaveShift] + p[P::semitones];
    const double fundamental = 440 * std::exp2 ((voice.note + transpose - 69 + static_cast<double> (bend[static_cast<size_t> (voice.channel)])) / 12);
    const double q = 3 * std::exp2 (p[P::resonance] * 0.07);
    constexpr std::array ratios { 1, 2, 3, 6 };
    std::array<double, 4> gains {};
    double power = 0;
    for (size_t i = 0; i < ratios.size(); ++i)
    {
        auto& mode = voice.modes[i];
        const double hz = fundamental * ratios[i];
        const double omega = juce::MathConstants<double>::twoPi * hz / rate;
        const double radius = std::exp (-omega / (2 * q));
        mode.cosine = static_cast<float> (radius * std::cos (omega));
        mode.sine = static_cast<float> (radius * std::sin (omega));
        mode.excitation = static_cast<float> (std::sqrt (6 * (1 - radius * radius)));
        const double octave = std::log2 (hz / 1000);
        const double db = patch.spectrumDb (octave);
        gains[i] = hz >= 0.46 * rate ? 0 : std::pow (10.0, db / 20) * (i == 0 ? 1 : p[P::harmonics] * 0.015 / std::sqrt (ratios[i]));
        power += gains[i] * gains[i];
    }
    for (size_t i = 0; i < ratios.size(); ++i)
    {
        auto& mode = voice.modes[i];
        const auto target = static_cast<float> (gains[i] / std::sqrt (std::max (1.0e-12, power)));
        if (start)
        {
            // A short initial impulse gets high-Q modes ringing immediately.
            mode.real = std::max (0.0f, 1.25f - 0.05f * static_cast<float> (p[P::attack]));
            mode.imag = 0;
            mode.gain.setCurrentAndTargetValue (target);
        }
        else
            mode.gain.setTargetValue (target);
    }
}

void MelodicSynth::event (int channel, int type, int note, int value)
{
    const auto ch = static_cast<size_t> (channel);
    if (type == 0x90 && value > 0)
    {
        // Prefer idle voices, then released tails, then the oldest held key.
        auto* chosen = &voices.front();
        for (auto& voice : voices)
        {
            if (!voice.envelope.isActive())
            {
                chosen = &voice;
                break;
            }
            if (std::tie (voice.held, voice.age) < std::tie (chosen->held, chosen->age))
                chosen = &voice;
        }
        chosen->envelope.reset();
        chosen->age = ++age;
        chosen->held = true;
        chosen->note = note;
        chosen->channel = channel;
        chosen->velocity = static_cast<float> (value) / 127;
        chosen->pan = static_cast<float> ((note * 7 + 5) % 13 - 6) / 7;
        configure (*chosen, true);
        chosen->envelope.noteOn();
        return;
    }
    if (type == 0xe0)
        bend[ch] = static_cast<float> (note + 128 * value - 8192) / 4096;
    if (type == 0xb0 && note == 64)
        pedal[ch] = value >= 64;
    if (type == 0xb0 && (note == 120 || note == 123))
        pedal[ch] = false;
    for (auto& voice : voices)
    {
        if (voice.channel != channel || !voice.envelope.isActive())
            continue;
        if (type == 0xe0)
            configure (voice, false);
        else if (type == 0xb0 && note == 120)
            voice.envelope.reset();
        else if ((type == 0xb0 && (note == 123 || (note == 64 && !pedal[ch] && !voice.held)))
                 || ((type == 0x80 || type == 0x90) && voice.held && voice.note == note))
        {
            voice.held = false;
            if (!pedal[ch])
                voice.envelope.noteOff();
        }
    }
}

MelodicSynth::Stereo MelodicSynth::effects (Stereo sample, size_t lag)
{
    const float lp = lowPass.getNextValue(), hp = highPass.getNextValue();
    if (!ladder.stereo (sample))
    {
        for (size_t i = 0; i < 2; ++i)
        {
            low[i] += lp * (sample[i] - low[i]);
            bass[i] += hp * (low[i] - bass[i]);
            sample[i] = low[i] - (hp > 0 ? bass[i] : 0);
            if (hp <= 0) bass[i] = 0;
        }
    }
    const float wet = room.getNextValue();
    Stereo tail {};
    if (wet > 0)
    {
        tail = sample;
        verb.processStereo (&tail[0], &tail[1], 1);
        roomActive = true;
    }
    else if (roomActive)
    {
        verb.reset();
        roomActive = false;
    }
    const float amount = echo.getNextValue();
    if (amount > 0)
    {
        const auto repeat = written < lag ? Stereo {} : delayLine[(written - lag) % delayLine.size()];
        auto& next = delayLine[written++ % delayLine.size()];
        for (size_t i = 0; i < 2; ++i)
        {
            next[i] = sample[i] + repeat[i] * amount * 0.55f;
            sample[i] += amount * repeat[i];
        }
    }
    else
        written = 0;
    return { sample[0] + wet * tail[0], sample[1] + wet * tail[1] };
}

void MelodicSynth::render (juce::AudioBuffer<float>& output, const MelodicSettings& settings,
                           const juce::MidiBuffer& midi, const juce::MidiBuffer& live, bool forwarded, double bpm)
{
    if (!settings.enabled || output.getNumChannels() == 0)
    {
        if (active)
            reset();
        return;
    }
    if (!active || patch != settings.patch)
    {
        patch = settings.patch;
        level.setTargetValue (static_cast<float> (patch.values[P::level]) * 0.0015f);
        width.setTargetValue (static_cast<float> (patch.values[P::width]) * 0.01f);
        drive.setTargetValue (1 + static_cast<float> (patch.values[P::drive]) * 0.045f);
        const auto coefficient = [this] (double hz)
        {
            return static_cast<float> (1 - std::exp (-juce::MathConstants<double>::twoPi * hz / rate));
        };
        const bool useLadder = ladder.configure (patch.values[P::filterType], patch.values[P::filter], rate);
        if (useLadder) low = bass = {};
        const double tone = useLadder ? 0 : patch.values[P::filter] * 0.01;
        lowPass.setTargetValue (tone < 0 ? coefficient (20000 * std::pow (0.003, -tone)) : 1.0f);
        highPass.setTargetValue (tone > 0 ? coefficient (25 * std::pow (600.0, tone)) : 0.0f);
        room.setTargetValue (static_cast<float> (patch.values[P::reverb]) * 0.01f);
        echo.setTargetValue (static_cast<float> (patch.values[P::delay]) * 0.01f);
        if (!active)
            for (auto* smoother : { &level, &drive, &width, &lowPass, &highPass, &room, &echo })
                smoother->setCurrentAndTargetValue (smoother->getTargetValue());
        for (auto& voice : voices)
            if (voice.envelope.isActive())
                configure (voice, false);
        active = true;
    }
    const auto nextKeys = keyboard.load (std::memory_order_relaxed);
    for (uint32_t changed = keys ^ nextKeys; changed; changed &= changed - 1)
    {
        const int key = std::countr_zero (changed);
        event (32, (nextKeys & (1u << key)) ? 0x90 : 0x80, firstKey + key, 104);
    }
    keys = nextKeys;
    auto* left = output.getWritePointer (0);
    auto* right = output.getNumChannels() > 1 ? output.getWritePointer (1) : nullptr;
    // Eighth-note delay. Keep processing sends after the final voice ends.
    const auto lag = static_cast<size_t> (std::round (rate * 30 / std::clamp (bpm, 20.0, 300.0)));
    int position = 0;
    const auto mix = [&] (int end)
    {
        if (end <= position)
            return;
        std::array<Voice*, polyphony> playing;
        size_t count = 0;
        for (auto& voice : voices)
            if (voice.envelope.isActive())
                playing[count++] = &voice;
        for (; position < end; ++position)
        {
            float mid = 0, side = 0;
            for (size_t i = 0; i < count; ++i)
            {
                auto& voice = *playing[i];
                float signal = 0;
                for (auto& mode : voice.modes)
                {
                    random ^= random << 13;
                    random ^= random >> 17;
                    random ^= random << 5;
                    const float noise = static_cast<float> (random) * (2.0f / 4294967296.0f) - 1;
                    const float real = mode.cosine * mode.real - mode.sine * mode.imag + noise * mode.excitation;
                    mode.imag = mode.sine * mode.real + mode.cosine * mode.imag;
                    mode.real = real;
                    signal += mode.imag * mode.gain.getNextValue();
                }
                signal *= voice.velocity * voice.envelope.getNextSample();
                mid += signal;
                side += signal * voice.pan;
            }
            const float gain = level.getNextValue(), saturation = drive.getNextValue();
            side *= width.getNextValue();
            const auto shape = [=] (float sample) { return 4 * std::tanh (sample * saturation * 0.25f); };
            const auto frame = effects ({ shape (mid - side), shape (mid + side) }, lag);
            left[position] += gain * (right ? frame[0] : (frame[0] + frame[1]) * 0.5f);
            if (right)
                right[position] += gain * frame[1];
        }
    };
    auto sequence = midi.begin();
    auto input = live.begin();
    while (sequence != midi.end() || input != live.end())
    {
        const bool incoming = input != live.end()
            && (sequence == midi.end() || (*input).samplePosition <= (*sequence).samplePosition);
        const auto message = incoming ? *input++ : *sequence++;
        const auto* bytes = message.data;
        const int type = bytes[0] & 0xf0;
        const bool note = type == 0x80 || type == 0x90;
        // Input precedes generated events at equal offsets. Pattern selectors
        // are filtered before forwarding and therefore have no copy to skip.
        if (incoming && note && message.numBytes >= 3 && bytes[1] <= Constants::sourceCount)
            continue;
        if (incoming && forwarded && sequence != midi.end())
            ++sequence;
        if (message.numBytes != 3 || (!note && !(incoming && (type == 0xb0 || type == 0xe0))))
            continue;
        mix (std::min (output.getNumSamples(), message.samplePosition));
        // Live note-offs and pedals must never cut or sustain sequencer notes.
        event ((bytes[0] & 15) + (incoming ? 16 : 0), type, bytes[1], bytes[2]);
    }
    mix (output.getNumSamples());
}
}
