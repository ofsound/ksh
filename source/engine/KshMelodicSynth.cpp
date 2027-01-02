#include "KshMelodicSynth.h"
#include "KshConstants.h"
#include <bit>

namespace ksh
{
using P = MelodicPatch;

namespace
{
    float ladderResonance (int style, float amount)
    {
        if (style >= TrackSound::firstBandpass) return 0.22f + 0.66f * amount;
        return 0.22f + 0.76f * amount * (1.6f - 0.6f * amount);
    }

    void configureSynthPeak (soundEffects::FilterPeak& peak, double rate, double hz, float amount)
    {
        // The drum peak is intentionally gentle. For pitched material, drive
        // both its Q and its return harder as the control approaches maximum.
        peak.configure (rate, hz, amount * (2.4f + 0.6f * amount));
    }

    float applySynthPeak (soundEffects::FilterPeak& peak, int channel, float input)
    {
        // Limit only the resonant return when a harmonic crosses the cutoff.
        const float ring = peak.process (channel, input) - input;
        return input + ring / std::sqrt (1.0f + 0.25f * ring * ring);
    }
}

void MelodicSynth::Envelope::configure (const P& parameters, double sampleRate)
{
    const auto step = [&] (P::Control control) { return static_cast<float> (1.0 / std::max (1.0, sampleRate * parameters.seconds (control))); };
    attackStep = step (P::attack);
    decayStep = step (P::decay);
    releaseStep = step (P::release);
    sustain = static_cast<float> (parameters.precise (P::sustain)) * 0.01f;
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
    delay.prepare (rate);
    verb.prepare (rate);
    peakFilter.prepare (rate, 2);
    ladder.prepare (rate, 2);
    burstDecay = static_cast<float> (std::exp (-1.0 / (rate * 0.024)));
    for (size_t i = 1; i < brightnessDecay.size(); ++i)
        brightnessDecay[i] = static_cast<float> (std::exp (-static_cast<double> (i) / (rate * 0.135)));
    for (auto& voice : voices)
    {
        voice.ladder.prepare (rate, 1);
        voice.peak.prepare (rate, 1);
        for (auto& mode : voice.modes)
            mode.gain.reset (rate, 0.012);
    }
    for (auto* smoother : { &level, &drive, &width, &lowPass, &highPass, &room, &impactAmount, &motionAmount, &depth, &muteGain })
        smoother->reset (rate, 0.012);
    reset();
}

void MelodicSynth::reset()
{
    // MIDI-only and bypassed instances may request a reset on every block.
    if (!active) return;
    filterLevel.store (0, std::memory_order_relaxed);
    clearVoices();
    clockSamples = 0;
    effectTail = {};
    verb.reset();
    delay.reset();
    peakFilter.reset();
    ladder.clear();
    low = bass = {};
    shapers = {};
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
    {
        voice.envelope.configure (patch, rate);
        voice.filterEnvelope.configure (patch, rate * TrackSound::filterTimeScale[static_cast<size_t> (patch.filterTimeIndex)]);
    }

    if (start) voice.burst = 1;
    const bool lowSide = p[P::filterType] < TrackSound::firstBandpass && patch.precise (P::filter) < 0;
    const int modeId = voiceFilter ? (lowSide ? -1 : 1) * (1 + p[P::filterType]) : 0;
    if (start || voice.filterMode != modeId)
    {
        voice.filterMode = modeId;
        voice.low = voice.coefficient = voice.increment = 0;
        voice.filterCountdown = 0;
        voice.peak.reset();
        voice.ladder.clear();
    }
    if (voiceFilter && p[P::filterType] != 0)
        voice.ladder.configure (p[P::filterType], patch.precise (P::filter), rate, ladderResonance (p[P::filterType], filterQ));

    tune (voice, start);
}

void MelodicSynth::tune (Voice& voice, bool start)
{
    const auto& p = patch.values;
    // Four noise-driven complex poles. Sample the spectral envelope at each
    // resonance so moving XY doesn't require a separate FFT for every note.
    const int transpose = 12 * p[P::octaveShift] + p[P::semitones];
    const double fundamental = 440 * std::exp2 ((voice.pitch + transpose - 69 + static_cast<double> (bend[static_cast<size_t> (voice.channel)])) / 12);
    // Tone moves from breath to a focused mallet. The exponential Q
    // needs a slower rise at the top to leave room for pitched sounds.
    const double hardness = patch.precise (P::impact) * 0.01;
    const double air = 1 - hardness;
    const double focus = 1 - air * air * (0.52 + 0.48 * air);
    const double q = 3 * std::exp2 (7 * focus);

    // Material crossfades harmonic levels only. Even during a glide the
    // resonators stay on the root, octave, twelfth and double-octave fifth.
    constexpr std::array ratios { 1.0, 2.0, 3.0, 6.0 };
    constexpr std::array<std::array<double, 4>, 3> levels {{
        { 1, 0, 0, 0 }, { 1, 0.09, 0.55, 0.06 }, { 1, 0.92, 0.68, 0.45 }
    }};
    const double position = patch.precise (P::material) * 0.02;
    const size_t index = position < 1 ? 0 : 1;
    const double x = position - static_cast<double> (index);
    const double mix = x * x * (3 - 2 * x);
    const double movement = patch.precise (P::motion) * 0.01;
    const double depthAmount = std::abs (movement);
    std::array<double, 6> gains {};
    double power = 0;
    for (size_t i = 0; i < ratios.size(); ++i)
    {
        auto& mode = voice.modes[i];
        const double ratio = ratios[i];
        const double hz = fundamental * ratio;
        const double omega = juce::MathConstants<double>::twoPi * hz / rate;
        // Let high modes ring long enough to survive a short strike.
        const double ringing = i == 0 ? 1 : std::sqrt (ratio) * (1 + 0.65 * movement * hardness);
        const double radius = std::exp (-omega / (2 * q * ringing));
        mode.cosine = static_cast<float> (radius * std::cos (omega));
        mode.sine = static_cast<float> (radius * std::sin (omega));
        mode.excitation = static_cast<float> (std::sqrt (6 * (1 - radius * radius)));
        const double octave = std::log2 (hz / 1000);
        const double db = patch.spectrumDb (octave);
        // Give Motion some energy to move even on the softest material.
        const double amount = std::lerp (levels[index][i], levels[index + 1][i], mix);
        const double weight = i == 0 ? 1 : amount * (0.65 + 0.5 * hardness) + depthAmount * (0.58 - 0.25 * amount);
        const double rolloff = std::clamp ((0.46 - hz / rate) * 25, 0.0, 1.0);
        gains[i] = rolloff * std::pow (10.0, db / 20) * weight;
        // Motion only exposes the upper modes for part of a short note. Count
        // half their power at full travel to recover up to 3 dB of the loss.
        power += gains[i] * gains[i] * (i == 0 ? 1 : 1 - 0.5 * depthAmount);
    }
    // At the dark edge, fade in two resonators locked to the gliding root.
    const double sub = std::clamp (1.0 - patch.precise (P::tilt) / 20.0, 0.0, 1.0);
    const double blend = sub * sub * (3 - 2 * sub);
    for (size_t i = 4; i < gains.size(); ++i)
    {
        auto& mode = voice.modes[i];
        // No sub tuning during an ordinary glide. Finish a previous fade first.
        if (blend <= 0 && (start || (!mode.gain.isSmoothing() && mode.gain.getCurrentValue() == 0.0f)))
            continue;
        const double hz = fundamental * (i == 4 ? 0.5 : 0.25);
        const double omega = juce::MathConstants<double>::twoPi * hz / rate;
        const double radius = std::exp (-omega / (2 * q));
        mode.cosine = static_cast<float> (radius * std::cos (omega));
        mode.sine = static_cast<float> (radius * std::sin (omega));
        mode.excitation = static_cast<float> (std::sqrt (6 * (1 - radius * radius)));
        gains[i] = gains[0] * blend * (i == 4 ? 0.68 : 0.42) * std::clamp ((hz - 15) / 10, 0.0, 1.0);
        power += gains[i] * gains[i];
    }
    // Attacks line up in phase, so reserve peak headroom for both subs.
    const double normalizer = std::sqrt (std::max (1.0e-12, power)) + gains[4] + gains[5];
    for (size_t i = 0; i < gains.size(); ++i)
    {
        auto& mode = voice.modes[i];
        const auto target = static_cast<float> (gains[i] / normalizer);
        if (start)
        {
            // A short initial impulse gets high-Q modes ringing immediately.
            mode.real = std::max (0.0f, 1.25f - 0.05f * static_cast<float> (patch.precise (P::attack)));
            mode.real += 0.009f * static_cast<float> (patch.precise (P::impact));
            mode.imag = 0;
            mode.brightness = 1;
            mode.gain.setCurrentAndTargetValue (target);
        }
        else
            mode.gain.setTargetValue (target);
    }
}

void MelodicSynth::clearVoices()
{
    for (auto& voice : voices)
    {
        voice.envelope.reset();
        voice.held = false;
        voice.holdUntil = voice.age = 0;
    }
    heldCount = keys = 0;
    for (auto& chord : *chords) chord.valid = false;
}

void MelodicSynth::startNote (HeldKey key, MelodicArticulation articulation)
{
    const auto mode = patch.values[P::voiceMode];
    const auto port = patch.values[P::portamento];
    const bool sequence = key.channel < 16;
    const bool marked = sequence && articulation.slide;
    const bool selective = sequence && port == P::steps;
    const int duration = juce::roundToInt (rate * P::glideMs (patch.precise (P::glide)) / 1000);
    auto* chosen = &voices.front();
    double from = key.note;
    bool connected = false;
    if (mode == P::poly)
    {
        // Snapshot the preceding chord before idle voices get reused. Each
        // origin may seed only one destination, even with staggered key presses.
        auto& chord = (*chords)[static_cast<size_t> (key.channel)];
        const auto window = sequence ? uint64_t { 0 } : static_cast<uint64_t> (rate * 0.030);
        if (!chord.valid || clockSamples - chord.start > window)
        {
            chord.count = 0;
            if (chord.valid)
                for (const auto& voice : voices)
                    if (voice.age && voice.channel == key.channel && voice.onset >= chord.start)
                        chord.origins[chord.count++] = { voice.pitch, voice.held || voice.holdUntil > clockSamples };
            chord.start = clockSamples;
            chord.valid = true;
        }
        size_t nearest = chord.count;
        double distance = 129;
        for (size_t i = 0; i < chord.count; ++i)
        {
            const auto& origin = chord.origins[i];
            const double delta = std::abs (origin.pitch - key.note);
            if (delta < distance && (port == P::always || (origin.held && (!selective || marked))))
            {
                nearest = i;
                distance = delta;
            }
        }
        if (nearest < chord.count)
        {
            from = chord.origins[nearest].pitch;
            chord.origins[nearest] = chord.origins[--chord.count];
        }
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
    }
    else
    {
        const bool overlap = chosen->held || chosen->holdUntil > clockSamples;
        const bool transition = overlap && (!selective || marked);
        connected = mode == P::legato && transition && chosen->envelope.isActive();
        if (chosen->age && (transition || port == P::always)) from = chosen->pitch;
    }

    if (sequence)
        for (auto& voice : voices)
            if (voice.bridging && !voice.held && voice.onset < clockSamples && (&voice != chosen || !connected))
                voice.release();

    chosen->age = ++age;
    chosen->onset = clockSamples;
    chosen->held = true;
    chosen->bridging = articulation.bridge;
    chosen->holdUntil = articulation.holdSamples > 0 ? clockSamples + static_cast<uint64_t> (articulation.holdSamples) : 0;
    chosen->note = key.note;
    chosen->channel = key.channel;
    chosen->remaining = juce::exactlyEqual (from, static_cast<double> (key.note)) ? 0 : duration;
    chosen->pitch = chosen->remaining ? from : key.note;
    chosen->pitchStep = chosen->remaining ? (key.note - from) / duration : 0;
    if (!connected)
    {
        chosen->velocity = static_cast<float> (key.velocity) / 127;
        chosen->pan = static_cast<float> ((key.note * 7 + 5) % 13 - 6) / 7;
    }
    configure (*chosen, !connected);
    if (!connected)
    {
        chosen->envelope.noteOn();
        chosen->filterEnvelope.noteOn();
    }
    noteHit.store (true, std::memory_order_relaxed);
}

void MelodicSynth::event (int channel, int type, int note, int value, MelodicArticulation articulation)
{
    const auto ch = static_cast<size_t> (channel);
    const bool on = type == 0x90 && value > 0;
    const bool off = type == 0x80 || (type == 0x90 && !value);
    const bool panic = type == 0xb0 && (note == 120 || note == 123);
    const bool mono = patch.values[P::voiceMode] != P::poly;
    if (mono && (on || off || panic))
    {
        const auto end = heldKeys->begin() + static_cast<ptrdiff_t> (heldCount);
        const auto next = std::remove_if (heldKeys->begin(), end, [=] (HeldKey k)
        {
            return k.channel == channel && (panic || k.note == note);
        });
        heldCount = static_cast<size_t> (next - heldKeys->begin());
    }
    if (on)
    {
        const HeldKey key { channel, note, value };
        if (mono && heldCount < heldKeys->size()) (*heldKeys)[heldCount++] = key;
        startNote (key, articulation);
        return;
    }
    if (type == 0xe0)
        bend[ch] = static_cast<float> (note + 128 * value - 8192) / 4096;
    if (type == 0xb0 && note == 64)
        pedal[ch] = value >= 64;
    if (panic)
    {
        pedal[ch] = false;
        (*chords)[ch].valid = false;
    }
    for (auto& voice : voices)
    {
        if (voice.channel != channel || !voice.envelope.isActive()) continue;
        if (type == 0xe0)
            configure (voice, false);
        else if (panic || (type == 0xb0 && note == 64 && !pedal[ch] && !voice.held)
                 || (off && voice.held && voice.note == note))
        {
            if (mono && heldCount)
            {
                startNote ((*heldKeys)[heldCount - 1], {});
                return;
            }
            voice.held = false;
            if (panic && note == 120) voice.envelope.reset();
            if (panic || (!pedal[ch] && voice.holdUntil <= clockSamples))
                voice.release();
        }
    }
}

float MelodicSynth::filterVoice (Voice& voice, float sample, float octaves)
{
    // Each note owns its filter state. Update frequency every eight samples,
    // interpolating the Classic pole between updates. Ladder smooths internally.
    if (voice.filterCountdown == 0)
    {
        const float hz = std::clamp (cutoffHz * std::exp2 (octaves), 20.0f, static_cast<float> (rate * 0.45));
        if (std::abs (voice.filterMode) > 1)
            voice.ladder.moveCutoff (hz);
        else
        {
            const auto target = static_cast<float> (1 - std::exp (-juce::MathConstants<double>::twoPi * hz / rate));
            if (voice.coefficient <= 0) voice.coefficient = target;
            voice.increment = (target - voice.coefficient) * 0.125f;
            configureSynthPeak (voice.peak, rate, hz, filterQ);
        }
        voice.filterCountdown = 8;
    }
    --voice.filterCountdown;
    if (std::abs (voice.filterMode) > 1)
        return voice.ladder.mono (sample);
    voice.coefficient += voice.increment;
    voice.low += voice.coefficient * (sample - voice.low);
    const float filtered = voice.filterMode < 0 ? voice.low : sample - voice.low;
    return filterQ > 0 ? applySynthPeak (voice.peak, 0, filtered) : filtered;
}

MelodicSynth::Stereo MelodicSynth::effects (Stereo sample, size_t lag)
{
    const float lp = lowPass.getNextValue(), hp = highPass.getNextValue();
    if (!voiceFilter && !ladder.stereo (sample))
    {
        for (size_t i = 0; i < 2; ++i)
        {
            low[i] += lp * (sample[i] - low[i]);
            bass[i] += hp * (low[i] - bass[i]);
            const float filtered = low[i] - (hp > 0 ? bass[i] : 0);
            sample[i] = filterQ > 0 && !juce::approximatelyEqual (patch.precise (P::filter), 0.0)
                      ? applySynthPeak (peakFilter, static_cast<int> (i), filtered) : filtered;
            if (hp <= 0) bass[i] = 0;
        }
    }
    scope.push (0.5f * (sample[0] + sample[1]));
    const float wet = room.getNextValue();
    Stereo tail { wet * sample[0], wet * sample[1] };
    verb.process (&tail[0], &tail[1], 1, wet > 0 ? patch.values[P::reverbType] : -1);
    delay.process (sample.data(), lag, patch.values[P::delayFeedback]);
    return { sample[0] + tail[0], sample[1] + tail[1] };
}

void MelodicSynth::render (juce::AudioBuffer<float>& output, const MelodicSettings& settings,
                           const juce::MidiBuffer& midi, const juce::MidiBuffer& live, bool forwarded, double bpm,
                           std::span<const MelodicLockEvent> motion, std::span<const MelodicArticulation> articulations, bool transportPlaying, LiveDrums drums)
{
    if (!settings.enabled || output.getNumChannels() == 0)
    {
        if (active)
            reset();
        return;
    }
    if (!active) muteGain.setCurrentAndTargetValue (settings.muted ? 0.0f : 1.0f);
    else muteGain.setTargetValue (settings.muted ? 0.0f : 1.0f);
    const auto updatePatch = [&] (const SoundLocks& locks)
    {
        auto next = settings.patch;
        MelodicRack::apply (next, locks);
        if (active && patch == next) return;
        if (active && patch.values[P::voiceMode] != next.values[P::voiceMode])
            clearVoices();
        patch = next;
        // Preserve the original 60 level and softer patches. Ease in up to +6 dB above 60.
        const auto volume = static_cast<float> (patch.precise (P::level));
        const float boost = std::max (0.0f, (volume - 60.0f) / 40.0f);
        level.setTargetValue (volume * 0.0015f * (1.0f + boost * boost));
        width.setTargetValue (static_cast<float> (patch.precise (P::width)) * 0.01f);
        drive.setTargetValue (static_cast<float> (patch.precise (P::drive)) * 0.1f);
        const auto coefficient = [this] (double hz)
        {
            return static_cast<float> (1 - std::exp (-juce::MathConstants<double>::twoPi * hz / rate));
        };
        impactAmount.setTargetValue (static_cast<float> (patch.precise (P::impact)) * 0.01f);
        motionAmount.setTargetValue (static_cast<float> (patch.precise (P::motion)) * 0.01f);
        depth.setTargetValue (static_cast<float> (patch.precise (P::filterEnv)) * 0.05f);
        filterQ = static_cast<float> (patch.precise (P::filterResonance)) * 0.01f;
        const double toneValue = patch.precise (P::filter);
        const double tone = toneValue * 0.01;
        const int style = patch.values[P::filterType];
        const double cutoff = Ladder::frequency (style, toneValue);
        cutoffHz = static_cast<float> (cutoff);
        voiceFilter = (!juce::approximatelyEqual (toneValue, 0.0) || style >= TrackSound::firstBandpass) && !juce::approximatelyEqual (patch.precise (P::filterEnv), 0.0);
        const bool useLadder = ladder.configure (voiceFilter ? 0 : style, toneValue, rate, ladderResonance (style, filterQ));
        if (useLadder || voiceFilter) low = bass = {};
        const bool classic = !voiceFilter && !useLadder;
        configureSynthPeak (peakFilter, rate, cutoff, classic && !juce::approximatelyEqual (toneValue, 0.0) ? filterQ : 0.0f);
        lowPass.setTargetValue (classic && tone < 0 ? coefficient (cutoff) : 1.0f);
        highPass.setTargetValue (classic && tone > 0 ? coefficient (cutoff) : 0.0f);
        room.setTargetValue (soundEffects::reverbSend (patch.precise (P::reverb)));
        delay.setSend (static_cast<float> (patch.precise (P::delay)) * 0.01f);
        if (!active)
            for (auto* smoother : { &level, &drive, &width, &lowPass, &highPass, &room, &impactAmount, &motionAmount, &depth })
                smoother->setCurrentAndTargetValue (smoother->getTargetValue());
        for (auto& voice : voices)
            if (voice.envelope.isActive())
                configure (voice, false);
        active = true;
    };
    if (!motion.empty() && motion.front().offset == 0)
    {
        updatePatch (motion.front().locks);
        motion = motion.subspan (1);
    }
    else updatePatch ({});
    if (!transportPlaying)
        for (auto& voice : voices)
            if (voice.channel < 16 && voice.holdUntil)
            {
                voice.holdUntil = 0;
                if (!voice.held) voice.release();
            }
    const auto nextKeys = keyboard.load (std::memory_order_relaxed);
    for (uint32_t changed = keys ^ nextKeys; changed; changed &= changed - 1)
    {
        const int key = std::countr_zero (changed);
        event (32, (nextKeys & (1u << key)) ? 0x90 : 0x80, firstKey + key, 104);
    }
    keys = nextKeys;
    float envelopePeak = 0;
    int position = 0;
    const auto mixSegment = [&] (int end)
    {
        if (end <= position)
            return;
        std::array<Voice*, polyphony> playing;
        size_t count = 0;
        size_t modeCount = patch.precise (P::tilt) < 20 ? 6 : 4;
        for (auto& voice : voices)
            if (voice.envelope.isActive())
            {
                playing[count++] = &voice;
                // Include sub-octaves until the fade out has finished.
                if (voice.modes[4].gain.isSmoothing() || voice.modes[5].gain.isSmoothing())
                    modeCount = 6;
            }
        const auto frames = end - position;
        if (count == 0 && effectTail.remaining == 0)
        {
            // This segment ends at the next MIDI or Mod event. Keep glide
            // timing and control ramps moving even while the output is silent.
            for (auto* smoother : { &level, &drive, &width, &lowPass, &highPass, &room, &impactAmount, &motionAmount, &depth, &muteGain })
                smoother->skip (frames);
            clockSamples += static_cast<uint64_t> (frames);
            position = end;
            return;
        }
        auto* left = output.getWritePointer (0);
        auto* right = output.getNumChannels() > 1 ? output.getWritePointer (1) : nullptr;
        const auto lag = soundEffects::delaySamples (rate, bpm, patch.values[P::division]);
        float tailPeak = 0;
        for (; position < end; ++position, ++clockSamples)
        {
            const float impact = impactAmount.getNextValue();
            const float movement = motionAmount.getNextValue();
            const float sweep = depth.getNextValue();
            float mid = 0, side = 0;
            for (size_t i = 0; i < count; ++i)
            {
                auto& voice = *playing[i];
                if (!voice.held && voice.holdUntil && clockSamples >= voice.holdUntil)
                    voice.release();
                if (voice.remaining > 0)
                {
                    voice.pitch += voice.pitchStep;
                    if (--voice.remaining == 0) voice.pitch = voice.note;
                    if (voice.remaining % 8 == 0) tune (voice, false);
                }
                float signal = 0;
                // Shorten the exciter towards the hammer end of Tone.
                const float burst = voice.burst * (1 - impact * impact * (1 - voice.burst));
                const float feed = 1.0f - impact * (1.0f - burst);
                // A little sustained energy lets positive Motion speak after a hard hit.
                const float upperFeed = feed + 0.24f * std::max (0.0f, movement) * (1 - feed);
                voice.burst *= burstDecay;
                for (size_t partial = 0; partial < modeCount; ++partial)
                {
                    auto& mode = voice.modes[partial];
                    const bool subMode = partial >= 4;
                    if (subMode && !mode.gain.isSmoothing() && mode.gain.getCurrentValue() == 0.0f) continue;
                    if (!subMode)
                    {
                        random ^= random << 13;
                        random ^= random >> 17;
                        random ^= random << 5;
                    }
                    const float noise = static_cast<float> (random) * (2.0f / 4294967296.0f) - 1;
                    const float real = mode.cosine * mode.real - mode.sine * mode.imag + noise * mode.excitation * (partial == 0 || subMode ? feed : upperFeed);
                    mode.imag = mode.sine * mode.real + mode.cosine * mode.imag;
                    mode.real = real;
                    float gain = mode.gain.getNextValue();
                    if (partial != 0 && !subMode)
                    {
                        // Negative Motion damps overtones. Positive Motion lets them build.
                        gain *= movement < 0 ? 1 + movement * (1 - mode.brightness * mode.brightness) : 1 - movement * mode.brightness;
                        mode.brightness *= brightnessDecay[partial];
                    }
                    signal += mode.imag * gain;
                }
                const float envelope = voice.envelope.getNextSample();
                const float sweepShape = voice.filterEnvelope.getNextSample();
                envelopePeak = std::max (envelopePeak, sweepShape);
                if (voiceFilter)
                    signal = filterVoice (voice, signal, sweep * sweepShape);
                signal *= voice.velocity * envelope;
                mid += signal;
                side += signal * voice.pan;
            }
            const float gain = level.getNextValue() * muteGain.getNextValue(), saturation = drive.getNextValue();
            side *= width.getNextValue();
            const int mode = patch.values[P::driveType];
            const auto frame = effects ({ shapers[0].process (mid - side, saturation, mode, rate),
                                          shapers[1].process (mid + side, saturation, mode, rate) }, lag);
            if (count == 0)
                tailPeak = std::max (tailPeak, std::max (std::abs (frame[0]), std::abs (frame[1])));
            left[position] += gain * (right ? frame[0] : (frame[0] + frame[1]) * 0.5f);
            if (right)
                right[position] += gain * frame[1];
        }
        if (!effectTail.update (count != 0, tailPeak, frames, rate, delay.historyLength()))
        {
            verb.reset();
            delay.reset();
            low = bass = {};
            shapers = {};
        }
    };
    // Apply step changes before any MIDI event at that sample, including note-offs.
    const auto mix = [&] (int end)
    {
        while (!motion.empty() && motion.front().offset <= end)
        {
            mixSegment (motion.front().offset);
            updatePatch (motion.front().locks);
            motion = motion.subspan (1);
        }
        mixSegment (end);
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
        // Skip the attack after consuming its MIDI Thru copy. Let releases through
        // in case the key was already held when its track switched to drums.
        if (incoming && type == 0x90 && bytes[2] && drums.trackFor (bytes[1]) >= 0)
            continue;
        mix (std::min (output.getNumSamples(), message.samplePosition));
        // Live note-offs and pedals must never cut or sustain sequencer notes.
        MelodicArticulation articulation;
        if (!incoming && type == 0x90 && bytes[2] && !articulations.empty())
        {
            articulation = articulations.front();
            articulations = articulations.subspan (1);
        }
        event ((bytes[0] & 15) + (incoming ? 16 : 0), type, bytes[1], bytes[2], articulation);
    }
    mix (output.getNumSamples());
    filterLevel.store (envelopePeak, std::memory_order_relaxed);
}
}
