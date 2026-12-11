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
    };
    static_assert (assets.size() == std::tuple_size_v<decltype (samples)>);
    constexpr float gain = 0.35f;
    juce::WavAudioFormat wav;

    for (size_t row = 0; row < samples.size(); ++row)
    {
        const auto [bytes, size] = assets[row];
        const std::unique_ptr<juce::AudioFormatReader> reader (
            wav.createReaderFor (new juce::MemoryInputStream (bytes, static_cast<size_t> (size), false), true));
        auto& sample = samples[row];
        sample.clear();
        if (reader == nullptr || reader->lengthInSamples <= 0)
            continue;

        const int length = static_cast<int> (reader->lengthInSamples);
        juce::AudioBuffer<float> decoded (1, length);
        if (!reader->read (&decoded, 0, length, 0, true, false))
            continue;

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
    preparedSampleRate = sampleRate;
}

void TestKit::Block::trigger (int row, int sampleOffset)
{
    if (row < 0 || row >= static_cast<int> (kit.samples.size()))
        return;
    const auto& sample = kit.samples[static_cast<size_t> (row)];
    if (sample.empty())
        return;

    mixUntil (sampleOffset);
    auto& count = kit.activeVoiceCount;
    auto& slots = kit.voices;
    if (count < slots.size())
    {
        slots[count++] = { &sample, 0 };
        return;
    }

    // Under extreme rolls, replace the voice furthest into its tail.
    *std::max_element (slots.begin(), slots.end(), [] (const Voice& a, const Voice& b)
    {
        return a.position < b.position;
    }) = { &sample, 0 };
}

void TestKit::Block::mixUntil (int end)
{
    const int frames = end - position;
    if (frames <= 0)
        return;

    auto& count = kit.activeVoiceCount;
    for (size_t i = 0; i < count;)
    {
        auto& voice = kit.voices[i];
        const int remaining = static_cast<int> (voice.sample->size()) - voice.position;
        const int toMix = std::min (frames, remaining);
        for (int channel = 0; channel < output.getNumChannels(); ++channel)
            output.addFrom (channel, position, voice.sample->data() + voice.position, toMix);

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
} // namespace ksh
