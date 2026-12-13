#include "KshTestKit.h"

#include <BinaryData.h>
#include <juce_audio_formats/juce_audio_formats.h>

namespace ksh
{
void TestKit::prepare (double sampleRate)
{
    reset();
    if (juce::exactlyEqual (sampleRate, preparedSampleRate))
        return;

    const std::array assets {
        std::pair { BinaryData::Kick_wav, BinaryData::Kick_wavSize },
        std::pair { BinaryData::Snare_wav, BinaryData::Snare_wavSize },
        std::pair { BinaryData::Hat_wav, BinaryData::Hat_wavSize },
        std::pair { BinaryData::Clap_wav, BinaryData::Clap_wavSize },
        std::pair { BinaryData::Rim_wav, BinaryData::Rim_wavSize },
        std::pair { BinaryData::Tom_wav, BinaryData::Tom_wavSize },
        std::pair { BinaryData::Cymbal_wav, BinaryData::Cymbal_wavSize },
        std::pair { BinaryData::FX_wav, BinaryData::FX_wavSize },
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
    static_assert (assets.size() == std::tuple_size_v<decltype (samples)>);
    constexpr float gain = 0.35f;
    juce::WavAudioFormat wav;

    for (size_t track = 0; track < samples.size(); ++track)
    {
        const auto [bytes, size] = assets[track];
        const std::unique_ptr<juce::AudioFormatReader> reader (
            wav.createReaderFor (new juce::MemoryInputStream (bytes, static_cast<size_t> (size), false), true));
        auto& sample = samples[track];
        sample.clear();
        if (reader == nullptr || reader->lengthInSamples <= 0)
            continue;

        const int length = static_cast<int> (reader->lengthInSamples);
        const bool stereo = track >= 8 && reader->numChannels > 1;
        juce::AudioBuffer<float> decoded (stereo ? 2 : 1, length);
        if (!reader->read (&decoded, 0, length, 0, true, stereo))
            continue;
        if (stereo)
        {
            decoded.addFrom (0, 0, decoded, 1, 0, length);
            decoded.applyGain (0, 0, length, 0.5f);
        }
        if (track >= 8)
            decoded.applyGain (0, 0, length, 0.9f / std::max (0.05f, decoded.getMagnitude (0, 0, length)));

        const auto* input = decoded.getReadPointer (0);
        const double ratio = reader->sampleRate / sampleRate;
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
        strip.delay.resize (static_cast<size_t> (std::ceil (3.0 * sampleRate)) + 1);
        juce::Reverb::Parameters params;
        params.dryLevel = 0;
        params.wetLevel = 0.4f;
        strip.verb.setParameters (params);
        strip.verb.setSampleRate (sampleRate);
    }
    preparedSampleRate = sampleRate;
}

void TestKit::Block::trigger (int track, int sampleOffset, int velocity)
{
    if (!previewEnabled || track < 0 || track >= 8)
        return;
    const auto& sample = kit.samples[static_cast<size_t> (track)];
    if (sample.empty())
        return;

    mixUntil (sampleOffset);
    auto& count = kit.activeVoiceCount;
    auto& slots = kit.voices;
    const Voice voice { &sample, 0, static_cast<float> (velocity) / 127.0f };
    if (count < slots.size())
    {
        slots[count++] = voice;
        return;
    }

    // Under extreme rolls, replace the voice furthest into its tail.
    *std::max_element (slots.begin(), slots.end(), [] (const Voice& a, const Voice& b)
    {
        return a.position < b.position;
    }) = voice;
}

void TestKit::Block::mixUntil (int end)
{
    const int frames = end - position;
    if (frames <= 0)
        return;

    if (kit.strips)
        for (int i = 0; i < state.channelCount; ++i)
        {
            const auto index = static_cast<size_t> (i);
            auto& strip = kit.strips[index];
            if (strip.module >= 0)
                strip.render (output, position, frames, state.channels[index].sound, kit.preparedSampleRate, tempo, activity[index]);
        }

    auto& count = kit.activeVoiceCount;
    for (size_t i = 0; i < count;)
    {
        auto& voice = kit.voices[i];
        const int remaining = static_cast<int> (voice.sample->size()) - voice.position;
        const int toMix = std::min (frames, remaining);
        for (int channel = 0; channel < output.getNumChannels(); ++channel)
            output.addFrom (channel, position, voice.sample->data() + voice.position, toMix, voice.gain);

        if (toMix == remaining)
            voice = kit.voices[--count];
        else
        {
            voice.position += toMix;
            ++i;
        }
    }
    position = end;
}

void TestKit::Strip::reset()
{
    hits = {};
    next = written = 0;
    module = -1;
    reverbActive = false;
    verb.reset();
}

void TestKit::reset()
{
    activeVoiceCount = 0;
    if (strips)
        for (size_t i = 0; i < Constants::maxChannels; ++i)
            if (strips[i].module >= 0)
                strips[i].reset();
}

TestKit::Block::Block (TestKit& owner, juce::AudioBuffer<float>& buffer, const PlaybackSnapshot& snapshot,
                       double bpm, bool preview)
    : kit (owner), output (buffer), state (snapshot), tempo (bpm), previewEnabled (preview)
{
    if (!preview)
        kit.activeVoiceCount = 0;
    if (kit.strips)
        for (size_t i = 0; i < state.channels.size(); ++i)
        {
            auto& strip = kit.strips[i];
            const auto& sound = state.channels[i].sound;
            if (strip.module >= 0 && (!sound.enabled || strip.module != sound.selected || static_cast<int> (i) >= state.channelCount))
                strip.reset();
        }
}

void TestKit::Block::triggerSound (int track, int sampleOffset, int velocity)
{
    if (!kit.strips)
        return;
    mixUntil (sampleOffset);
    const auto index = static_cast<size_t> (track);
    const auto& sound = state.channels[index].sound;
    auto& strip = kit.strips[index];
    activity[index].noteOn = true;
    strip.module = sound.selected;
    const auto& sample = kit.samples[static_cast<size_t> (8 + sound.selected * 10 + sound.current().sampleIndex)];
    strip.hits[strip.next++ % strip.hits.size()] = { &sample, 0, static_cast<float> (velocity) / 127.0f };
}

TestKit::Activity TestKit::takeActivity (size_t track)
{
    Activity result;
    auto& meter = meters[track];
    result.noteOn = meter.noteOn.exchange (false, std::memory_order_relaxed);
    for (size_t ch = 0; ch < result.peaks.size(); ++ch)
        result.peaks[ch] = meter.peaks[ch].exchange (0.0f, std::memory_order_relaxed);
    return result;
}

void TestKit::Block::finish()
{
    mixUntil (output.getNumSamples());
    for (size_t track = 0; track < activity.size(); ++track)
    {
        auto& meter = kit.meters[track];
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

void TestKit::Strip::render (juce::AudioBuffer<float>& output, int start, int frames, const TrackSound& sound,
                             double rate, double bpm, Activity& activity)
{
    const auto& patch = sound.current();
    const float tone = static_cast<float> (patch.tone) * 0.01f;
    const double cutoff = tone < 0 ? 20000.0 * std::pow (0.003, -tone) : 25.0 * std::pow (600.0, tone);
    const float alpha = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * cutoff / rate));
    const float drive = static_cast<float> (patch.saturation) * 0.1f;
    const float gain = static_cast<float> (sound.level) / 80.0f;
    const float pan = static_cast<float> (sound.balance) * 0.01f;
    const float wet = static_cast<float> (sound.room) * 0.01f;
    const float send = static_cast<float> (sound.echo) * 0.01f;
    const auto lag = static_cast<size_t> (std::max (1.0, std::round (rate * 60.0 / std::clamp (bpm, 20.0, 300.0)
                                                   * TrackSound::beats[static_cast<size_t> (sound.sync)])));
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
                if (hit.cursor == hit.sample->size() && (patch.tone == 0 || std::abs (hit.low) < 1.0e-7f))
                {
                    hit.sample = nullptr;
                    break;
                }
                float value = hit.cursor < hit.sample->size() ? (*hit.sample)[hit.cursor++] : 0.0f;
                hit.low += alpha * (value - hit.low);
                if (patch.tone != 0)
                    value = patch.tone < 0 ? hit.low : value - hit.low;
                if (patch.saturation > 0)
                    value = std::tanh (value * (1.0f + drive)) / (1.0f + 0.25f * drive);
                dry[i] += value * hit.gain;
            }
        }
        for (size_t i = 0; i < static_cast<size_t> (count); ++i)
        {
            auto& x = dry[i];
            const float echo = sound.echo == 0 || written < lag ? 0.0f : delay[(written - lag) % delay.size()];
            if (sound.echo != 0)
                delay[written++ % delay.size()] = x * send + echo * 0.32f;
            else
                written = 0;
            room[i] = x * wet;
            x += echo;
        }
        if (sound.room > 0)
        {
            verb.processMono (room.data(), count);
            reverbActive = true;
        }
        else if (reverbActive)
        {
            verb.reset();
            reverbActive = false;
        }
        for (int ch = 0; ch < std::min (2, output.getNumChannels()); ++ch)
        {
            const float level = gain * (output.getNumChannels() == 1 ? 1.0f : std::sqrt (1.0f + (ch == 0 ? -pan : pan)));
            auto* dest = output.getWritePointer (ch, start);
            for (size_t i = 0; i < static_cast<size_t> (count); ++i)
            {
                const float value = level * (dry[i] + room[i]);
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
