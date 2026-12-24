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

std::shared_ptr<const UserSample::Audio> UserSample::decode (int rate, const std::string& pcm)
{
    if (rate < 8000 || rate > 192000 || pcm.empty() || pcm.size() > maxFrames * 8 / 3) return {};
    juce::MemoryOutputStream bytes;
    if (!juce::Base64::convertFromBase64 (bytes, juce::String (pcm)) || bytes.getDataSize() == 0
        || bytes.getDataSize() % 2 != 0 || bytes.getDataSize() > maxFrames * 2
        || bytes.getDataSize() / 2 > static_cast<size_t> (rate) * 4
        || juce::Base64::toBase64 (bytes.getData(), bytes.getDataSize()).toStdString() != pcm) return {};
    static std::atomic<uint64_t> next { 1 };
    auto result = std::make_shared<Audio>();
    result->identity = next.fetch_add (1, std::memory_order_relaxed);
    result->sampleRate = rate;
    result->pcm = pcm;
    result->samples.resize (bytes.getDataSize() / 2);
    const auto* data = static_cast<const juce::uint8*> (bytes.getData());
    for (size_t i = 0; i < result->samples.size(); ++i)
        result->samples[i] = static_cast<float> (static_cast<int> (juce::ByteOrder::littleEndianShort (data + 2 * i)) - 32768) / 32768.0f;
    return result;
}

juce::Result SoundEngine::readOneShot (const juce::File& file, UserSample& sample)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file.createInputStream()));
    if (!reader) return juce::Result::fail ("Could not open this audio format.");
    if (reader->lengthInSamples <= 0 || !(reader->sampleRate >= 8000 && reader->sampleRate <= 192000)
        || reader->numChannels < 1 || reader->numChannels > 2)
        return juce::Result::fail ("Choose a mono or stereo audio file.");
    // MP3 length is estimated. Read complete granules so that padding past
    // the last frame doesn't cause a short, valid hit to be rejected.
    const bool mp3 = reader->getFormatName().containsIgnoreCase ("mp3");
    const int limit = juce::roundToInt (reader->sampleRate * 4);
    const int capacity = static_cast<int> (std::min<juce::int64> (reader->lengthInSamples, limit + 1));
    juce::AudioBuffer<float> input (static_cast<int> (reader->numChannels), capacity);
    int n = 0;
    while (n < capacity)
    {
        const int frames = mp3 ? std::min (576, capacity - n) : capacity;
        if (!reader->read (&input, n, frames, n, true, true))
        {
            if (mp3 && n > 0) break;
            return juce::Result::fail ("Could not read this sample.");
        }
        n += frames;
    }
    if (n > limit) return juce::Result::fail ("Choose a one-shot up to 4 seconds long.");
    if (input.getNumChannels() == 2)
    {
        input.addFrom (0, 0, input, 1, 0, n);
        input.applyGain (0, 0, n, 0.5f);
    }
    const int factor = static_cast<int> (std::ceil (reader->sampleRate / 48000.0));
    const int rate = juce::roundToInt (reader->sampleRate / factor);
    const auto gain = 0.9f / std::max (0.05f, input.getMagnitude (0, 0, n));
    juce::MemoryOutputStream pcm;
    int start = 0;
    if (mp3)
    {
        // Remove encoder priming silence without cutting into the attack.
        while (start < std::min (n, 2304) && std::abs (input.getSample (0, start)) < 0.0001f) ++start;
        start = std::max (0, start - 16);
    }
    for (int i = start; i < n; i += factor)
    {
        const int count = std::min (factor, n - i);
        float sum = 0;
        for (int j = 0; j < count; ++j) sum += input.getSample (0, i + j);
        if (!std::isfinite (sum)) return juce::Result::fail ("Invalid sample data.");
        const int value = juce::roundToInt (std::clamp (gain * sum / static_cast<float> (count), -1.0f, 1.0f) * 32767.0f) + 32768;
        pcm.writeByte (static_cast<char> (value & 255));
        pcm.writeByte (static_cast<char> (value >> 8));
    }
    sample.audio = UserSample::decode (rate, juce::Base64::toBase64 (pcm.getData(), pcm.getDataSize()).toStdString());
    sample.name = file.getFileNameWithoutExtension().substring (0, 120).toStdString();
    return sample.audio ? juce::Result::ok() : juce::Result::fail ("Could not convert this sample.");
}

void SoundEngine::prepare (double sampleRate, int blockSize)
{
    motion.resize (static_cast<size_t> (std::max (512, blockSize)));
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
        strip.delay.prepare (sampleRate);
        strip.verb.prepare (sampleRate);
        strip.limiterRelease = static_cast<float> (1.0 - std::exp (-1.0 / (0.050 * sampleRate)));
        strip.ladder.prepare (sampleRate, 1);
        strip.peakFilter.prepare (sampleRate, 1);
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
                strip.render (output, position, frames, patchFor (index), synth.preparedSampleRate, tempo, activity[index], synth.scopes[index]);
        }

    position = end;
}

void SoundEngine::Strip::reset()
{
    hits = {};
    filterEnvelope = filterFade = 0;
    next = 0;
    delay.reset();
    module = -1;
    ladder.clear();
    peakFilter.reset();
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
            // A retired mailbox slot can release its audio between blocks. Invalidate
            // all borrowed hit pointers before rendering against a new sample.
            const auto* audio = state.channels[i].userSample.audio.get();
            const auto identity = audio ? audio->identity : 0;
            if (strip.sampleIdentity != identity)
            {
                strip.hits = {};
                strip.sampleIdentity = identity;
            }
            if (strip.module >= 0 && (!sound.enabled || strip.module != sound.selected || static_cast<int> (i) >= state.channelCount))
                strip.reset();
        }
}

void SoundEngine::Block::setLocks (size_t track, int sampleOffset, const SoundLocks& locks)
{
    mixUntil (sampleOffset);
    // Only interpolated controls can fill gaps in a nudged hit's own onset patch.
    for (size_t lane = 0; lane < 3; ++lane)
        onsetGlides[track][lane] = locks.glides (lane) ? locks[lane] : 0;
    locked[track] = locks != SoundLocks {};
    if (!locked[track]) return;
    sounds[track] = state.channels[track].sound;
    sounds[track].applyLocks (locks);
}

void SoundEngine::Block::triggerSound (int track, int sampleOffset, int velocity, const DrumLocks* origin)
{
    if (!synth.strips)
        return;
    mixUntil (sampleOffset);
    const auto index = static_cast<size_t> (track);
    auto sound = state.channels[index].sound;
    sound.applyLocks (onsetGlides[index]);
    if (origin != nullptr) sound.applyLocks (*origin);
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
    hit.speed = playbackSpeed (sound.precise (TrackSound::tune, patch.semitones) + patch.cents * 0.01);
    const auto& replacement = state.channels[index].userSample;
    if (replacement.matches (sound))
    {
        hit.sample = &replacement.audio->samples;
        hit.gain *= 0.35f;
        hit.speed *= replacement.audio->sampleRate / synth.preparedSampleRate;
    }
    const auto decay = sound.precise (TrackSound::decay, patch.decayAmount);
    if (decay < 100)
        hit.fadeStep = 1.0 / (synth.preparedSampleRate * TrackSound::Patch::decaySeconds (decay));
    // Retrigger a short filter envelope independently of sample tuning and amplitude decay.
    strip.filterEnvelope = 1;
    strip.filterFade = 1.0 / (synth.preparedSampleRate * 0.150 * TrackSound::filterTimeScale[static_cast<size_t> (sound.filterTimeIndex)]);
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
        if (synth.strips && track < Constants::maxChannels)
        {
            const auto level = static_cast<float> (synth.strips[track].filterEnvelope);
            meter.filter.store (level * level, std::memory_order_relaxed);
        }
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
                             double rate, double bpm, Activity& activity, soundEffects::FilterScope& scope)
{
    const auto& patch = sound.current();
    const double tone = sound.precise (TrackSound::filter, patch.tone);
    const double depth = juce::approximatelyEqual (tone, 0.0) && sound.filterMode < TrackSound::firstBandpass ? 0.0 : sound.precise (TrackSound::filterEnv, patch.filterEnvelope) * 0.05;
    const float baseQ = static_cast<float> (sound.resonanceAmount) / 4;
    const float resonance = baseQ + (1.0f - baseQ) * static_cast<float> (std::abs (depth) * 0.13);
    const bool useLadder = ladder.configure (sound.filterMode, tone, rate, 0.22f + 0.66f * resonance);
    const double classicTone = useLadder ? 0 : tone;
    const double cutoff = Ladder::frequency (sound.filterMode, tone);
    if (depth == 0.0 || useLadder) peakFilter.configure (rate, cutoff, !juce::approximatelyEqual (classicTone, 0.0) ? resonance : 0.0f);
    float alpha = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * cutoff / rate));
    const float drive = static_cast<float> (sound.precise (TrackSound::drive, patch.saturation)) * 0.1f;
    const float gain = static_cast<float> (sound.precise (TrackSound::volume, sound.level)) / 80.0f;
    const float pan = std::clamp (static_cast<float> (sound.precise (TrackSound::pan, sound.balance)) * 0.01f, -1.0f, 1.0f);
    const float wet = soundEffects::reverbSend (sound.precise (TrackSound::reverb, sound.room));
    const float send = static_cast<float> (sound.precise (TrackSound::delay, sound.echo)) * 0.01f;
    delay.setSend (send);
    const auto lag = soundEffects::delaySamples (rate, bpm, sound.sync);
    // Link both channels after pan so overload protection preserves the stereo image.
    const bool stereo = output.getNumChannels() > 1;
    const float maxLevel = gain * (stereo ? std::sqrt (1.0f + std::abs (pan)) : 1.0f);
    std::array<float, 256> dry, room;
    while (frames > 0)
    {
        const int count = std::min (frames, depth != 0.0 && filterEnvelope > 0.0 ? 8 : static_cast<int> (dry.size()));
        if (depth != 0.0)
        {
            const double hz = std::clamp (cutoff * std::exp2 (depth * filterEnvelope * filterEnvelope), 20.0, rate * 0.45);
            if (useLadder)
                ladder.moveCutoff (static_cast<float> (hz));
            else
            {
                alpha = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * hz / rate));
                peakFilter.configure (rate, hz, resonance);
            }
        }
        filterEnvelope = std::max (0.0, filterEnvelope - count * filterFade);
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
                if (hit.envelope <= 0 || (index >= hit.sample->size() && (juce::approximatelyEqual (classicTone, 0.0) || std::abs (hit.low) < 1.0e-7f)))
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
                if (!juce::approximatelyEqual (classicTone, 0.0))
                    value = classicTone < 0 ? hit.low : value - hit.low;
                value = hit.shaper.process (value, drive, sound.driveMode, rate);
                dry[i] += value * hit.gain * static_cast<float> (decayGain (hit.envelope, sound.slope));
                hit.envelope -= hit.fadeStep;
            }
        }
        for (size_t i = 0; i < static_cast<size_t> (count); ++i)
        {
            auto& x = dry[i];
            if (useLadder) x = ladder.mono (x);
            x = peakFilter.process (0, x);
            scope.push (x);
            room[i] = x * wet;
            delay.process (&x, lag, sound.feedbackMode);
        }
        verb.process (room.data(), nullptr, count, wet > 0 ? sound.reverbMode : -1);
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
