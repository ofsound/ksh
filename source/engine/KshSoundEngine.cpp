#include "KshSoundEngine.h"

#include <BinaryData.h>
#include <juce_audio_formats/juce_audio_formats.h>

namespace ksh
{
namespace
{
double decodeSample (size_t index, juce::AudioBuffer<float>& decoded)
{
    static const std::array assets {
        std::pair { BinaryData::kick027_wav, BinaryData::kick027_wavSize },
        std::pair { BinaryData::kick040_wav, BinaryData::kick040_wavSize },
        std::pair { BinaryData::kick110_wav, BinaryData::kick110_wavSize },
        std::pair { BinaryData::kick185_wav, BinaryData::kick185_wavSize },
        std::pair { BinaryData::kick186_wav, BinaryData::kick186_wavSize },
        std::pair { BinaryData::kick226_wav, BinaryData::kick226_wavSize },
        std::pair { BinaryData::kick267_wav, BinaryData::kick267_wavSize },
        std::pair { BinaryData::kick269_wav, BinaryData::kick269_wavSize },
        std::pair { BinaryData::kick311_wav, BinaryData::kick311_wavSize },
        std::pair { BinaryData::kick323_wav, BinaryData::kick323_wavSize },
        std::pair { BinaryData::snare023_wav, BinaryData::snare023_wavSize },
        std::pair { BinaryData::snare032_wav, BinaryData::snare032_wavSize },
        std::pair { BinaryData::snare134_wav, BinaryData::snare134_wavSize },
        std::pair { BinaryData::snare177_wav, BinaryData::snare177_wavSize },
        std::pair { BinaryData::snare188_wav, BinaryData::snare188_wavSize },
        std::pair { BinaryData::snare217_wav, BinaryData::snare217_wavSize },
        std::pair { BinaryData::snare285_wav, BinaryData::snare285_wavSize },
        std::pair { BinaryData::snare369_wav, BinaryData::snare369_wavSize },
        std::pair { BinaryData::snare410_wav, BinaryData::snare410_wavSize },
        std::pair { BinaryData::snare415_wav, BinaryData::snare415_wavSize },
        std::pair { BinaryData::hat008_wav, BinaryData::hat008_wavSize },
        std::pair { BinaryData::hat011_wav, BinaryData::hat011_wavSize },
        std::pair { BinaryData::hat013_wav, BinaryData::hat013_wavSize },
        std::pair { BinaryData::hat014_wav, BinaryData::hat014_wavSize },
        std::pair { BinaryData::hat024_wav, BinaryData::hat024_wavSize },
        std::pair { BinaryData::hat033_wav, BinaryData::hat033_wavSize },
        std::pair { BinaryData::hat053_wav, BinaryData::hat053_wavSize },
        std::pair { BinaryData::hat060_wav, BinaryData::hat060_wavSize },
        std::pair { BinaryData::hat086_wav, BinaryData::hat086_wavSize },
        std::pair { BinaryData::hat088_wav, BinaryData::hat088_wavSize },
        std::pair { BinaryData::fx005_wav, BinaryData::fx005_wavSize },
        std::pair { BinaryData::fx006_wav, BinaryData::fx006_wavSize },
        std::pair { BinaryData::fx011_wav, BinaryData::fx011_wavSize },
        std::pair { BinaryData::fx027_wav, BinaryData::fx027_wavSize },
        std::pair { BinaryData::fx064_wav, BinaryData::fx064_wavSize },
        std::pair { BinaryData::fx175_wav, BinaryData::fx175_wavSize },
        std::pair { BinaryData::fx205_wav, BinaryData::fx205_wavSize },
        std::pair { BinaryData::fx240_wav, BinaryData::fx240_wavSize },
        std::pair { BinaryData::fx249_wav, BinaryData::fx249_wavSize },
        std::pair { BinaryData::fx250_wav, BinaryData::fx250_wavSize },
    };
    static_assert (assets.size() == TrackSound::names.size() * 10);
    juce::WavAudioFormat wav;
    const auto [bytes, size] = assets[index];
    const std::unique_ptr<juce::AudioFormatReader> reader (
        wav.createReaderFor (new juce::MemoryInputStream (bytes, static_cast<size_t> (size), false), true));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return 0;

    const int length = static_cast<int> (reader->lengthInSamples);
    const bool stereo = reader->numChannels > 1;
    decoded.setSize (stereo ? 2 : 1, length);
    if (!reader->read (&decoded, 0, length, 0, true, stereo))
        return 0;
    if (stereo)
    {
        decoded.addFrom (0, 0, decoded, 1, 0, length);
        decoded.applyGain (0, 0, length, 0.5f);
    }
    decoded.applyGain (0, 0, length, 0.9f / std::max (0.05f, decoded.getMagnitude (0, 0, length)));

    return reader->sampleRate;
}
}

const SoundEngine::Waveform& SoundEngine::waveform (size_t index)
{
    static std::array<Waveform, TrackSound::names.size() * 10> cache;
    auto& preview = cache[index];
    if (preview.samples.empty())
    {
        juce::AudioBuffer<float> data;
        preview.sampleRate = decodeSample (index, data);
        if (preview.sampleRate > 0)
        {
            const auto* input = data.getReadPointer (0);
            preview.samples.assign (input, input + data.getNumSamples());
        }
    }
    return preview;
}

void SoundEngine::prepare (double sampleRate)
{
    reset();
    rackGain.reset (sampleRate, 0.005);
    masterGain.reset (sampleRate, 0.01);
    masterGain.setCurrentAndTargetValue (static_cast<float> (getMasterLevel()) / 80.0f);
    if (juce::exactlyEqual (sampleRate, preparedSampleRate))
        return;

    constexpr float gain = 0.35f;
    for (size_t track = 0; track < samples.size(); ++track)
    {
        auto& sample = samples[track];
        sample.clear();
        juce::AudioBuffer<float> decoded;
        const double rate = decodeSample (track, decoded);
        if (rate <= 0) continue;
        const int length = decoded.getNumSamples();
        const auto* input = decoded.getReadPointer (0);
        const double ratio = rate / sampleRate;
        sample.resize (static_cast<size_t> (std::ceil (length / ratio)));
        for (size_t i = 0; i < sample.size(); ++i)
        {
            const double source = static_cast<double> (i) * ratio;
            const auto index = std::min (static_cast<int> (source), length - 1);
            const float fraction = static_cast<float> (source - index);
            const float next = index + 1 < length ? input[index + 1] : 0.0f;
            sample[i] = gain * (input[index] + fraction * (next - input[index]));
        }
    }
    strips = std::make_unique<Strip[]> (Constants::maxChannels);
    for (int i = 0; i < Constants::maxChannels; ++i)
    {
        auto& strip = strips[static_cast<size_t> (i)];
        constexpr std::array times { 0.008, 0.013, 0.021, 0.034, 0.055 };
        for (size_t tap = 0; tap < times.size(); ++tap)
            strip.taps[tap] = static_cast<size_t> (sampleRate * times[tap]);
        strip.reflections.resize (strip.taps.back() + 1);
        strip.delayAmount.reset (sampleRate, 0.015);
        strip.delay.resize (static_cast<size_t> (std::ceil (3.0 * sampleRate)) + 1);
        juce::Reverb::Parameters params;
        params.dryLevel = 0;
        params.wetLevel = 0.4f;
        strip.verb.setParameters (params);
        strip.verb.setSampleRate (sampleRate);
        strip.limiterRelease = static_cast<float> (1.0 - std::exp (-1.0 / (0.050 * sampleRate)));
        strip.ladder.prepare (sampleRate, 1);
        strip.peakFilter.prepare ({ sampleRate, 1, 1 });
        strip.peakFilter.setType (juce::dsp::StateVariableTPTFilterType::bandpass);
    }
    preparedSampleRate = sampleRate;
}

void SoundEngine::Block::mixUntil (int end)
{
    const int frames = end - position;
    if (frames <= 0)
        return;

    if (synth.strips)
        for (int i = 0; i < state.channelCount; ++i)
        {
            const auto index = static_cast<size_t> (i);
            auto& strip = synth.strips[index];
            if (strip.module >= 0)
                strip.render (output, position, frames, state.channels[index].sound, synth.preparedSampleRate, tempo, activity[index]);
        }

    position = end;
}

void SoundEngine::Strip::reset()
{
    hits = {};
    next = written = 0;
    module = -1;
    activeVerb = -1;
    reflectionCursor = 0;
    ladder.clear();
    peakActive = false;
    limiterGain = 1;
    verb.reset();
}

void SoundEngine::reset()
{
    if (strips)
        for (size_t i = 0; i < Constants::maxChannels; ++i)
            if (strips[i].module >= 0)
                strips[i].reset();
}

SoundEngine::Block::Block (SoundEngine& owner, juce::AudioBuffer<float>& buffer, const PlaybackSnapshot& snapshot,
                       double bpm)
    : synth (owner), output (buffer), state (snapshot), tempo (bpm)
{
    if (synth.strips)
        for (size_t i = 0; i < state.channels.size(); ++i)
        {
            auto& strip = synth.strips[i];
            const auto& sound = state.channels[i].sound;
            if (strip.module >= 0 && (!sound.enabled || strip.module != sound.selected || static_cast<int> (i) >= state.channelCount))
                strip.reset();
        }
}

void SoundEngine::Block::triggerSound (int track, int sampleOffset, int velocity)
{
    if (!synth.strips)
        return;
    mixUntil (sampleOffset);
    const auto index = static_cast<size_t> (track);
    const auto& sound = state.channels[index].sound;
    auto& strip = synth.strips[index];
    activity[index].noteOn = true;
    strip.module = sound.selected;
    const auto& sample = synth.samples[static_cast<size_t> (sound.selected * 10 + sound.current().sampleIndex)];
    // Latch rate and amplitude envelope per hit so overlapping rolls have independent tails.
    const auto& patch = sound.current();
    auto& hit = strip.hits[strip.next++ % strip.hits.size()];
    hit = {};
    hit.sample = &sample;
    hit.gain = static_cast<float> (velocity) / 127.0f;
    hit.speed = playbackSpeed (patch.semitones);
    if (patch.decayAmount < 100)
        hit.fadeStep = 1.0 / (synth.preparedSampleRate * TrackSound::Patch::decaySeconds (patch.decayAmount));
}

SoundEngine::Activity SoundEngine::takeActivity (size_t track)
{
    Activity result;
    auto& meter = meters[track];
    result.noteOn = meter.noteOn.exchange (false, std::memory_order_relaxed);
    for (size_t ch = 0; ch < result.peaks.size(); ++ch)
        result.peaks[ch] = meter.peaks[ch].exchange (0.0f, std::memory_order_relaxed);
    return result;
}

void SoundEngine::Block::finishTracks (bool soloMelodic)
{
    mixUntil (output.getNumSamples());
    synth.rackGain.setTargetValue (soloMelodic ? 0.0f : 1.0f);
    if (soloMelodic || synth.rackGain.isSmoothing())
        synth.rackGain.applyGain (output, output.getNumSamples());
}

void SoundEngine::Block::finish()
{
    mixUntil (output.getNumSamples());
    synth.masterGain.setTargetValue (static_cast<float> (synth.getMasterLevel()) / 80.0f);
    synth.masterGain.applyGain (output, output.getNumSamples());
    for (int ch = 0; ch < std::min (2, output.getNumChannels()); ++ch)
        activity.back().peaks[static_cast<size_t> (ch)] = output.getMagnitude (ch, 0, output.getNumSamples());
    for (size_t track = 0; track < activity.size(); ++track)
    {
        auto& meter = synth.meters[track];
        const auto& current = activity[track];
        if (current.noteOn)
            meter.noteOn.store (true, std::memory_order_relaxed);
        for (size_t ch = 0; ch < current.peaks.size(); ++ch)
        {
            const float peak = current.peaks[ch];
            // Only the UI can lower the stored peak, by draining it to zero.
            if (peak > 0 && peak > meter.peaks[ch].load (std::memory_order_relaxed))
                meter.peaks[ch].store (peak, std::memory_order_relaxed);
        }
    }
}

void SoundEngine::Strip::render (juce::AudioBuffer<float>& output, int start, int frames, const TrackSound& sound,
                             double rate, double bpm, Activity& activity)
{
    const auto& patch = sound.current();
    const float resonance = static_cast<float> (sound.resonanceAmount) / 4;
    const bool useLadder = ladder.configure (sound.filterMode, patch.tone, rate, 0.22f + 0.66f * resonance);
    const int classicTone = useLadder ? 0 : patch.tone;
    const float tone = static_cast<float> (classicTone) * 0.01f;
    const double cutoff = tone < 0 ? 20000.0 * std::pow (0.003, -tone) : 25.0 * std::pow (600.0, tone);
    const bool peakEnabled = classicTone != 0 && resonance > 0;
    if (peakEnabled)
    {
        if (!peakActive) peakFilter.reset();
        peakFilter.setCutoffFrequency (static_cast<float> (std::min (cutoff, rate * 0.45)));
        peakFilter.setResonance (0.7f + 3.5f * resonance);
    }
    peakActive = peakEnabled;
    const float alpha = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * cutoff / rate));
    const float drive = static_cast<float> (patch.saturation) * 0.1f;
    const float gain = static_cast<float> (sound.level) / 80.0f;
    const float pan = static_cast<float> (sound.balance) * 0.01f;
    const float wet = static_cast<float> (sound.room) * 0.01f;
    const float send = static_cast<float> (sound.echo) * 0.01f;
    if (written == 0)
        delayAmount.setCurrentAndTargetValue (send);
    else
        delayAmount.setTargetValue (send);
    const auto lag = static_cast<size_t> (std::max (1.0, std::round (rate * 60.0 / std::clamp (bpm, 20.0, 300.0)
                                                   * TrackSound::beats[static_cast<size_t> (sound.sync)])));
    // Link both channels after pan so overload protection preserves the stereo image.
    const bool stereo = output.getNumChannels() > 1;
    const float maxLevel = gain * (stereo ? std::sqrt (1.0f + std::abs (pan)) : 1.0f);
    std::array<float, 256> dry, room;
    while (frames > 0)
    {
        const int count = std::min (frames, static_cast<int> (dry.size()));
        std::fill_n (dry.data(), count, 0.0f);
        for (auto& hit : hits)
        {
            if (hit.sample == nullptr)
                continue;
            // Shape each hit before velocity gain so drive cannot flatten accents
            // and a new split never changes the level of a previous hit's tail.
            for (size_t i = 0; i < static_cast<size_t> (count); ++i)
            {
                const auto index = static_cast<size_t> (hit.cursor);
                if (hit.envelope <= 0 || (index >= hit.sample->size() && (classicTone == 0 || std::abs (hit.low) < 1.0e-7f)))
                {
                    hit.sample = nullptr;
                    break;
                }
                float value = 0;
                if (index < hit.sample->size())
                {
                    const auto& data = *hit.sample;
                    const float fraction = static_cast<float> (hit.cursor - static_cast<double> (index));
                    const float nextValue = index + 1 < data.size() ? data[index + 1] : 0.0f;
                    value = data[index] + fraction * (nextValue - data[index]);
                    hit.cursor += hit.speed;
                }
                hit.low += alpha * (value - hit.low);
                if (classicTone != 0)
                    value = classicTone < 0 ? hit.low : value - hit.low;
                if (patch.saturation > 0)
                {
                    const float x = value * (1.0f + drive);
                    const float shaped = sound.driveMode == 1 ? std::clamp (x, -1.0f, 1.0f)
                                       : sound.driveMode == 2 ? std::remainder (x - 1.0f, 4.0f) : std::tanh (x);
                    value = (sound.driveMode == 2 ? 1.0f - std::abs (shaped) : shaped) / (1.0f + 0.25f * drive);
                }
                dry[i] += value * hit.gain * static_cast<float> (decayGain (hit.envelope, sound.slope));
                hit.envelope -= hit.fadeStep;
            }
        }
        for (size_t i = 0; i < static_cast<size_t> (count); ++i)
        {
            auto& x = dry[i];
            if (useLadder) x = ladder.mono (x);
            if (peakEnabled) x += resonance * 0.55f * peakFilter.processSample (0, x);
            room[i] = x * wet;
            const float amount = delayAmount.getNextValue();
            if (amount > 0.0f)
            {
                // Keep the first repeat proportional. The tail opens up toward the top of the dial.
                const float feedback = amount * (0.55f + 0.10f * amount);
                const float echo = written < lag ? 0.0f : delay[(written - lag) % delay.size()];
                delay[written++ % delay.size()] = x + echo * feedback;
                x += amount * echo;
            }
            else
                written = 0;
        }
        const int mode = sound.room > 0 ? sound.reverbMode : -1;
        if (mode != activeVerb)
        {
            verb.reset();
            reflectionCursor = 0;
            auto params = verb.getParameters();
            params.roomSize = mode == 1 ? 0.88f : 0.5f;
            params.damping = mode == 1 ? 0.28f : 0.5f;
            verb.setParameters (params);
            activeVerb = mode;
        }
        if (mode == 2)
        {
            constexpr std::array gains { 0.51f, -0.38f, 0.29f, 0.19f, -0.12f };
            for (size_t i = 0; i < static_cast<size_t> (count); ++i)
            {
                reflections[reflectionCursor % reflections.size()] = room[i];
                room[i] = 0;
                for (size_t j = 0; j < taps.size(); ++j)
                    if (reflectionCursor >= taps[j])
                        room[i] += gains[j] * reflections[(reflectionCursor - taps[j]) % reflections.size()];
                ++reflectionCursor;
            }
        }
        else if (mode >= 0)
            verb.processMono (room.data(), count);
        for (size_t i = 0; i < static_cast<size_t> (count); ++i)
        {
            constexpr float ceiling = 0.9885531f; // -0.1 dBFS sample peak, before the master sum.
            const float mixed = dry[i] + room[i];
            const float peak = std::abs (mixed) * maxLevel;
            const float limit = peak > ceiling ? ceiling / peak : 1.0f;
            limiterGain = std::min (limit, limiterGain + (1.0f - limiterGain) * limiterRelease);
            dry[i] = mixed * limiterGain;
        }
        for (int ch = 0; ch < std::min (2, output.getNumChannels()); ++ch)
        {
            const float level = gain * (output.getNumChannels() == 1 ? 1.0f : std::sqrt (1.0f + (ch == 0 ? -pan : pan)));
            auto* dest = output.getWritePointer (ch, start);
            for (size_t i = 0; i < static_cast<size_t> (count); ++i)
            {
                const float value = level * dry[i];
                dest[i] += value;
                auto& peak = activity.peaks[static_cast<size_t> (ch)];
                peak = std::max (peak, std::abs (value));
            }
        }
        start += count;
        frames -= count;
    }
}
} // namespace ksh
