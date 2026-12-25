#pragma once
#include "KshEditorController.h"
#include "KshStyle.h"
#include "../engine/KshMath.h"
#include <bitset>
#include <span>

namespace ksh::ui
{
    inline constexpr int generatorDrumTracks = 6;
    inline constexpr int closedHatTrack = 2;
    inline constexpr int openHatTrack = 3;

    struct DrumFill
    {
        int track;
        double beatsBeforeEnd, duration;
        float variation;
        int splits;
        std::array<int, 4> velocities;
    };

    struct DrumGroove
    {
        const char* name;
        std::array<std::string_view, generatorDrumTracks> parts;
        DrumFill answer;
        std::array<DrumFill, 2> turnaround;
    };

    // Each group is one beat of sixteenths. X is the foundation, x and + are
    // density layers, g is a ghost note, s a soft hit, and a an answering-bar hit.
    inline constexpr std::array drumGrooves {
        DrumGroove { "Four on the Floor",
                     { "X... X... X... X...", ".... X... ...g X...", "x.X+ x.Xg x.X+ x.Xg",
                       "..x. ..+. ..a. ..x.", ".... ..x. .... .a+.", ".... ...+ .... .xg." },
                     { 2, 1.0, 0.5, 0.45f, 2, { 54, 28 } },
                     { DrumFill { 5, 0.5, 0.5, 0.34f, 4, { 0, 32, 55, 91 } },
                       DrumFill { 2, 1.0, 0.5, 0.63f, 4, { 49, 26, 63, 36 } } } },
        DrumGroove { "Half-Time",
                     { "X... ..x. ..X. .a+.", "...g .... X... ..g.", "X.x. ..Xg x.X. X.x+",
                       "..x. .... ...+ ....", ".... ..a. .... .x..", ".... .... .x.. ..+." },
                     { 2, 0.5, 0.5, 0.45f, 3, { 55, 26, 68 } },
                     { DrumFill { 2, 1.0, 1.0, 0.32f, 3, { 79, 30, 57 } },
                       DrumFill { 1, 0.5, 0.5, 0.62f, 3, { 0, 0, 85 } } } },
        DrumGroove { "Broken Beat",
                     { "X..X ..X. ...X ..a.", "...g X... ..g. .X..", "x.X. .x+X .xX. x.g+",
                       ".... ..x. .... ..x.", "...x .... a... ..+.", ".... .+.x .... x..." },
                     { 4, 0.5, 0.5, 0.45f, 2, { 61, 39 } },
                     { DrumFill { 1, 0.5, 0.5, 0.37f, 4, { 0, 22, 45, 98 } },
                       DrumFill { 5, 0.75, 0.5, 0.61f, 3, { 71, 31, 64 } } } },
        // DrumComputer Ben 084, pattern 10. Hat rolls from patterns 9 and 11.
        DrumGroove { "Rock",
                     { "X.X. .x.. .... ..X.", ".... X... .... Xg.x", "x.X. x.X. x.Xg x.X.",
                       ".... ..+. .a.. x..+", ".... .... x... ....", ".+.. .+.. .... ...a" },
                     { 2, 0.5, 0.25, 0.45f, 4, { 127, 127, 127, 127 } },
                     { DrumFill { 2, 0.5, 0.25, 0.37f, 4, { 127, 127, 127, 127 } },
                       DrumFill { 2, 0.75, 0.25, 0.67f, 4, { 38, 38, 38, 38 } } } },
        // DrumComputer Ben 081, pattern 12. Preserve the paired soft snare
        // strokes and use pattern 15's percussion doubles for the turnaround.
        DrumGroove { "Funk",
                     { "X.X. .... .X.X ....", ".... X.ss X... X...", ".... .X.. .... ..Xx",
                       "..+. ..x. ..x. g.+.", "...x +a.. .... x+..", "x+.. ...a +... .x.." },
                     { 1, 2.5, 0.5, 0.45f, 4, { 56, 56, 58, 58 } },
                     { DrumFill { 4, 0.75, 0.5, 0.37f, 4, { 118, 118, 115, 115 } },
                       DrumFill { 1, 2.5, 0.5, 0.63f, 4, { 56, 56, 58, 58 } } } }
    };

    inline float drumPatternNoise (int channel, int step, int groove, int family, uint32_t seed)
    {
        auto value = static_cast<juce::uint32> (channel * 193 + step * 977 + family * 7919 + groove * 104729 + 12345);
        value ^= seed;
        value ^= value >> 16;
        value *= 0x7feb352dU;
        value ^= value >> 15;
        return static_cast<float> (value % 1000) / 999.0f;
    }

    struct DrumGenerator
    {
        int groove;
        float density, variation;
        double beatsPerStep;
        uint32_t seed = 0;

        using Steps = std::bitset<Constants::maxSteps>;
        static constexpr float chaosStart = 0.8f;

        void generateTrack (std::span<Cell> track, int channel, const Steps& openHats = {}) const
        {
            const int length = static_cast<int> (track.size());
            const int barSteps = juce::jmax (1, gridSpanForBeats (4.0, beatsPerStep));
            const float chaos = juce::jlimit (0.0f, 1.0f, (variation - chaosStart) / (1.0f - chaosStart));
            Steps anchors;
            if (channel < generatorDrumTracks)
                writeGroove (track, channel, barSteps, anchors);

            // Bring in the two nearby percussion tracks first, then open up the
            // rest of the kit in the last stretch of the pad.
            const float extraStart = channel < 8 ? chaosStart + (channel - generatorDrumTracks) * 0.025f
                                                 : 0.87f + (channel - 8) * 0.008f;
            const float extraAmount = juce::jlimit (0.0f, 1.0f, (variation - extraStart) / (1.0f - extraStart));
            for (int step = 0; step < length; ++step)
            {
                const auto index = static_cast<size_t> (step);
                auto& cell = track[index];
                if (openHats[index])
                {
                    cell = {};
                    continue;
                }

                const auto noise = [=, this] (int family) { return drumPatternNoise (channel, step, groove, family, seed); };
                if (channel >= generatorDrumTracks)
                    cell.enabled = noise (101) < extraAmount * (0.06f + 0.86f * density);
                else if (chaos > 0.0f && noise (103) <= chaos)
                {
                    anchors.reset (index);
                    cell.enabled = noise (101) < 0.06f + 0.86f * density;
                }
                else
                    continue;

                if (cell.enabled)
                    cell.velocity = juce::roundToInt (26.0f + 95.0f * noise (211));
                else
                    cell = {};
            }

            Steps fills;
            if (chaos < 0.5f && channel < generatorDrumTracks)
            {
                const auto& part = drumGrooves[static_cast<size_t> (groove)];
                for (const auto& fill : part.turnaround)
                    writeFill (track, channel, length, fill, anchors, openHats, fills);

                // Give two-bar loops a smaller fill at the midpoint, and longer
                // loops an answer every two bars before the final turnaround.
                const int firstAnswer = length < 3 * barSteps ? barSteps : 2 * barSteps;
                for (int end = firstAnswer; end < length; end += 2 * barSteps)
                    writeFill (track, channel, end, part.answer, anchors, openHats, fills);
            }
            if (chaos > 0.0f)
                addChaos (track, channel, chaos, openHats | fills);
        }

    private:
        void writeGroove (std::span<Cell> track, int channel, int barSteps, Steps& anchors) const
        {
            const auto pattern = drumGrooves[static_cast<size_t> (groove)].parts[static_cast<size_t> (channel)];
            constexpr std::array accentVelocities { 112, 108, 76, 82, 80, 88 };
            const int accent = accentVelocities[static_cast<size_t> (channel)];
            const int length = static_cast<int> (track.size());
            for (int bar = 0, start = 0; start < length; ++bar, start += barSteps)
            {
                for (int pulse = 0; pulse < 16; ++pulse)
                {
                    const char note = pattern[static_cast<size_t> (pulse + pulse / 4)];
                    if (note == '.' || (note == 'a' && bar % 2 == 0))
                        continue;

                    const int step = start + (pulse * barSteps + 8) / 16;
                    if (step >= juce::jmin (length, start + barSteps))
                        continue;

                    const float priority = drumPatternNoise (channel, pulse + 16 * bar, groove, 0, seed);
                    const bool anchor = note == 'X';
                    const bool ghost = note == 'g';
                    const float threshold = ghost ? 0.43f - 0.30f * variation
                                                   : note == '+' ? 0.53f : 0.15f;
                    if (!anchor && density < threshold + 0.18f * priority)
                        continue;

                    const int target = anchor ? accent : ghost ? 27 : note == 's' ? 57 : accent - (note == '+' ? 32 : 20);
                    const int velocity = juce::jlimit (12, 125, target + juce::roundToInt ((priority - 0.5f) * (8.0f + variation * 22.0f)));
                    auto& cell = track[static_cast<size_t> (step)];
                    if (!cell.enabled || velocity > cell.velocity)
                    {
                        cell.enabled = true;
                        cell.velocity = velocity;
                    }
                    if (anchor)
                        anchors.set (static_cast<size_t> (step));
                }
            }

            // At fine grid divisions a short loop can end before its first
            // backbeat. Give it a snare near the middle of the loop.
            if (channel == 1 && length > 1 && anchors.none())
            {
                const auto step = static_cast<size_t> (length / 2);
                track[step] = Cell { .enabled = true, .velocity = accent };
                anchors.set (step);
            }
        }

        void writeFill (std::span<Cell> track, int channel, int end, const DrumFill& fill,
                        const Steps& anchors, const Steps& openHats, Steps& fills) const
        {
            if (fill.track != channel || variation < fill.variation)
                return;

            const int lead = juce::jmax (1, juce::roundToInt (fill.beatsBeforeEnd / beatsPerStep));
            const int tail = juce::roundToInt ((fill.beatsBeforeEnd - fill.duration) / beatsPerStep);
            const int start = end - lead;
            const int span = lead - tail;
            if (start < 0 || span < 1)
                return;

            for (int step = start; step < start + span; ++step)
            {
                const auto index = static_cast<size_t> (step);
                if (fills[index] || openHats[index] || (channel < closedHatTrack && step > start && anchors[index]))
                    return;
            }

            const auto first = static_cast<size_t> (start);
            auto& cell = track[first];
            // Coarse divisions can put an existing kick or snare on the first
            // split. Keep that stroke at the original time and velocity.
            auto velocities = fill.velocities;
            if (channel < closedHatTrack && anchors[first])
                velocities[0] = cell.velocity;

            cell = {};
            cell.enabled = true;
            cell.velocity = *std::max_element (velocities.begin(), velocities.end());
            cell.roll = fill.splits;
            cell.span = span;
            for (int part = 0; part < fill.splits; ++part)
            {
                const auto index = static_cast<size_t> (part);
                // Zero velocity inherits the parent velocity. A zero-probability
                // split leaves a true rest while the last stroke can still play.
                if (velocities[index] == 0)
                    cell.splitGates[index].setProbability (0);
                else
                    cell.setSplitVelocity (part, velocities[index]);
            }

            fills.set (first);
            for (int offset = 1; offset < span; ++offset)
            {
                track[static_cast<size_t> (start + offset)] = {};
                fills.set (static_cast<size_t> (start + offset));
            }
        }

        void addChaos (std::span<Cell> track, int channel, float amount, const Steps& reserved) const
        {
            constexpr std::array rollCounts { 2, 3, 4, 5, 6, 8 };
            const int length = static_cast<int> (track.size());
            const int maxRollIndex = juce::roundToInt (amount * static_cast<float> (rollCounts.size() - 1));

            for (int step = 0; step < length;)
            {
                const auto index = static_cast<size_t> (step);
                auto& cell = track[index];
                if (cell.enabled && !reserved[index])
                {
                    const auto noise = [=, this] (int family) { return drumPatternNoise (channel, step, groove, family, seed); };
                    cell.nudge = juce::roundToInt (amount * (noise (307) - 0.5f) * 90.0f);
                    if (noise (401) <= amount)
                        cell.probability = 100 - juce::jmax (1, juce::roundToInt (amount * juce::jmap (noise (409), 5.0f, 45.0f)));
                    if (noise (419) <= amount)
                    {
                        cell.cycle = 2 + juce::roundToInt (noise (421) * 4.0f);
                        const int skip = juce::roundToInt (noise (431) * static_cast<float> (cell.cycle - 1));
                        cell.cycleMask = cycleMaskForLength (cell.cycle) & ~(1 << skip);
                    }

                    if (noise (503) < amount * 0.76f)
                    {
                        const auto roll = static_cast<size_t> (juce::roundToInt (noise (541) * static_cast<float> (maxRollIndex)));
                        cell.roll = rollCounts[roll];
                        if (noise (509) < amount * 0.66f)
                        {
                            const int maxSpan = juce::jmin (length - step, 2 + juce::roundToInt (noise (547) * amount * 2.0f));
                            while (cell.span < maxSpan && !reserved[index + static_cast<size_t> (cell.span)])
                            {
                                track[index + static_cast<size_t> (cell.span)] = {};
                                ++cell.span;
                            }
                        }

                        for (int part = 0; part < cell.roll; ++part)
                        {
                            const float scale = part == cell.roll - 1 ? 1.15f : juce::jmap (noise (557 + part), 0.20f, 1.0f);
                            cell.setSplitVelocity (part, juce::jlimit (1, 127, juce::roundToInt (cell.velocity * scale)));
                        }
                    }
                }
                step += cell.span;
            }
        }
    };

    class PatternGenerator
    {
    public:
        int trackLimit = Constants::maxChannels;
        explicit PatternGenerator (EditorController& c) : controller (c) {}
        ~PatternGenerator() { cancelGesture(); }
        float getDensity() const { return density; }
        float getChaos() const { return variation; }

        void beginGesture()
        {
            if (controller.source() < 0)
                return;
            controller.commit();
            controller.begin ("Generate drum pattern");
            gesture = Gesture { controller.source(), controller.processor.getUiBridge().getDocumentEpoch() };
        }
        void updateGesture (float nextDensity, float nextChaos)
        {
            if (!gestureIsCurrent())
                return;
            if (controller.state.playback.generationMode != GenerationMode::staticSource)
                controller.command ("mode", { "static" });
            density = nextDensity;
            variation = nextChaos;
            generate();
        }
        void endGesture()
        {
            const bool current = gestureIsCurrent();
            gesture.reset();
            if (current)
            {
                controller.commit();
                controller.notify();
            }
        }
        void cancelGesture()
        {
            const bool current = gestureIsCurrent();
            gesture.reset();
            if (current)
                controller.cancel();
        }
        void selectGroove (int next)
        {
            groove = next;
            regenerate ("Generate drum groove");
        }
        void apply() { regenerate ("Generate drum pattern"); }
    private:
        bool gestureIsCurrent() const
        {
            return gesture && controller.editing() && gesture->source == controller.source()
                && gesture->epoch == controller.processor.getUiBridge().getDocumentEpoch();
        }
        void regenerate (const juce::String& action)
        {
            if (controller.source() < 0)
                return;
            cancelGesture();
            controller.commit();
            controller.begin (action);
            controller.command ("mode", { "static" });
            generate();
            controller.commit();
        }
        void generate()
        {
            const auto& pattern = controller.state.playback;
            const DrumGenerator generator { groove, density, variation, pattern.beatsPerStep };
            const int tracks = juce::jmin (pattern.channelCount, trackLimit);
            DrumGenerator::Steps openHatSteps;
            const auto generateTrack = [&] (int channel)
            {
                if (controller.isControllerTrack (channel))
                    return;
                const auto loop = controller.loop (channel);
                std::array<Cell, Constants::maxSteps> cells;
                const int length = juce::jlimit (0, loop.loopLength, pattern.stepCount - loop.loopStart);
                const auto track = std::span (cells).first (static_cast<size_t> (length));
                generator.generateTrack (track, channel, channel == closedHatTrack ? openHatSteps >> static_cast<size_t> (loop.loopStart) : DrumGenerator::Steps {});
                for (int step = 0; step < length; ++step)
                {
                    const auto& cell = track[static_cast<size_t> (step)];
                    const int position = loop.loopStart + step;
                    if (channel == openHatTrack && cell.enabled)
                        for (int part = 0; part < cell.span; ++part)
                            openHatSteps.set (static_cast<size_t> (position + part));
                    controller.editCell ({ channel, position }, cell);
                }
            };
            // Generate open hats first so closed hats can respect their actual loop and splits.
            if (tracks > openHatTrack)
                generateTrack (openHatTrack);
            for (int channel = 0; channel < tracks; ++channel)
                if (channel != openHatTrack)
                    generateTrack (channel);
            controller.flush();
            controller.notify();
        }
        struct Gesture { int source; uint64_t epoch; };
        EditorController& controller;
        std::optional<Gesture> gesture;
        int groove = 0;
        float density = 0.4f, variation = 0.0f;
    };
}
