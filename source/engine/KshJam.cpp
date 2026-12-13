#include "KshJam.h"
#include "KshMath.h"

#include <bitset>
#include <limits>
#include <span>
#include <tuple>

namespace ksh
{
namespace
{
    constexpr int maxInferredSwing = 20;
    constexpr int midiPitchCount = 128;

    std::array<int, midiPitchCount> assignPitches (std::span<const JamHit> hits, const JamTracks& layout,
                                                   double origin, double stepMs, JamTake& take)
    {
        struct PitchUse
        {
            std::bitset<Constants::maxSteps> steps;
            std::bitset<Constants::maxSteps / 4> beats;
            int hits = 0;
            int velocity = 0;
        };
        std::array<PitchUse, midiPitchCount> use {};
        std::vector<int> pitches;
        std::bitset<Constants::maxChannels> occupied;
        for (const auto& hit : hits)
        {
            if (hit.pitch < 0)
            {
                occupied.set (static_cast<size_t> (hit.track));
                continue;
            }
            auto& stats = use[static_cast<size_t> (hit.pitch)];
            if (stats.hits++ == 0)
                pitches.push_back (hit.pitch);
            stats.velocity += hit.velocity;
            const double position = (hit.timestampMs - origin) / stepMs;
            const int step = clampInt (static_cast<int> (std::lround (position)), 0, take.steps - 1);
            stats.steps.set (static_cast<size_t> (step));
            if (step % 4 == 0 && std::abs (position - step) <= 0.5)
                stats.beats.set (static_cast<size_t> (step / 4));
        }
        // Give recurring pitches and attacks on the beat priority over isolated notes.
        // Attack count, velocity and order of first appearance break ties.
        const auto importance = [&use] (int pitch)
        {
            const auto& stats = use[static_cast<size_t> (pitch)];
            return std::tuple { stats.steps.count(), stats.beats.count(), stats.hits, stats.velocity };
        };
        std::stable_sort (pitches.begin(), pitches.end(), [&] (int a, int b) { return importance (a) > importance (b); });

        std::array<int, midiPitchCount> tracks;
        tracks.fill (-1);
        const auto matchingTrack = [&] (int pitch, bool reserved)
        {
            for (size_t track = 0; track < layout.size(); ++track)
                if (occupied.test (track) == reserved && !layout[track].controller && layout[track].pitch == pitch)
                    return static_cast<int> (track);
            return -1;
        };
        int freeTracks = Constants::maxChannels - static_cast<int> (occupied.count());
        std::erase_if (pitches, [&] (int pitch)
        {
            if (const int padTrack = matchingTrack (pitch, true); padTrack >= 0)
            {
                tracks[static_cast<size_t> (pitch)] = padTrack;
                return false;
            }
            if (freeTracks > 0)
            {
                --freeTracks;
                return false;
            }
            ++take.droppedPitches;
            return true;
        });

        // Claim matching note tracks before reassigning any, so an unfamiliar pitch
        // cannot displace a note that was already mapped in the project.
        for (const int pitch : pitches)
        {
            auto& track = tracks[static_cast<size_t> (pitch)];
            if (track < 0)
                if (const int matching = matchingTrack (pitch, false); matching >= 0)
                {
                    track = matching;
                    occupied.set (static_cast<size_t> (track));
                }
        }
        for (const int pitch : pitches)
        {
            auto& track = tracks[static_cast<size_t> (pitch)];
            if (track < 0)
            {
                // Use note tracks first, then prefer tracks with the least material
                // in other patterns because track assignments are shared.
                const auto preference = [&layout] (size_t index)
                {
                    return std::tuple { layout[index].controller, layout[index].hitsInOtherPatterns };
                };
                size_t best = layout.size();
                for (size_t index = 0; index < layout.size(); ++index)
                    if (!occupied.test (index) && (best == layout.size() || preference (index) < preference (best)))
                        best = index;
                track = static_cast<int> (best);
                occupied.set (best);
            }
            take.pitches[static_cast<size_t> (track)] = pitch;
        }
        return tracks;
    }

    double inferTempo (std::span<const JamHit> hits, double duration, double previousTempo, int& measures)
    {
        const double start = hits.front().timestampMs;
        const double tapInterval = duration / static_cast<double> (hits.size());
        const bool steadyTaps = hits.size() >= 3 && tapInterval >= 280.0 && tapInterval <= 1100.0
            && std::all_of (hits.begin(), hits.end(), [&] (const JamHit& hit)
            {
                const double phase = (hit.timestampMs - start) / tapInterval;
                const auto index = static_cast<double> (&hit - hits.data());
                return hit.track == hits.front().track && hit.pitch == hits.front().pitch && std::abs (phase - index) < 0.16;
            });
        // A chord supplies one timing observation, regardless of how many notes it has.
        std::vector<double> onsets;
        for (const auto& hit : hits)
            if (onsets.empty() || hit.timestampMs - onsets.back() > 8.0)
                onsets.push_back (hit.timestampMs);
        const double preferredTempo = std::clamp (previousTempo, 90.0, 145.0);
        double bestScore = std::numeric_limits<double>::infinity();
        double bestTempo = 0.0;
        for (int bars = 1; bars <= 4; ++bars)
        {
            const double bpm = 240000.0 * bars / duration;
            if (bpm < 20.0 || bpm > 300.0)
                continue;
            double rhythmicError = 0.0;
            for (const double onset : onsets)
            {
                const double beat = (onset - start) * bpm / 60000.0;
                const double straight = beat - std::round (beat * 4.0) / 4.0;
                const double triplet = beat - std::round (beat * 3.0) / 3.0;
                rhythmicError += std::min (straight * straight, triplet * triplet + 0.0004);
            }
            const double tempoDistance = std::log2 (bpm / preferredTempo);
            const double tapDistance = std::log2 (bpm * tapInterval / 60000.0);
            // Three bars must fit a little better than a common loop length.
            const double lengthPenalty = bars == 3 ? 0.0015 : 0.0;
            const double score = rhythmicError / static_cast<double> (onsets.size()) + 0.006 * tempoDistance * tempoDistance
                                 + (steadyTaps ? 0.08 * tapDistance * tapDistance : 0.0) + lengthPenalty;
            if (score < bestScore)
            {
                bestScore = score;
                bestTempo = bpm;
                measures = bars;
            }
        }
        return bestTempo;
    }

    // Estimate the swing amount for one target from recurring offbeats. Each
    // hit gets one vote at the nearest playable step within the take.
    std::optional<JamTake::Swing> fitSwing (std::span<const JamHit> hits, double origin, double stepMs, int steps, int target)
    {
        const int group = static_cast<int> (swingSubdivisionValueForIndex (target));
        double bestError = std::numeric_limits<double>::infinity();
        std::optional<JamTake::Swing> best;
        for (int amount = 0; amount <= 100; ++amount)
        {
            const auto shift = swingDelayStepsForPosition (group, amount, target);
            double error = 0.0;
            std::array<int, 2> lastCycle { -1, -1 }, cycleCount {};
            for (const auto& hit : hits)
            {
                const double position = (hit.timestampMs - origin) / stepMs;
                const int centre = static_cast<int> (std::lround (position));
                int nearest = 0;
                double distance = std::numeric_limits<double>::infinity();
                for (int step = std::max (0, centre - 2); step <= std::min (steps - 1, centre + 1); ++step)
                {
                    const double onset = step + (step / group % 2 == 0 ? 0.0 : shift);
                    if (const double candidate = std::abs (position - onset); candidate < distance)
                    {
                        nearest = step;
                        distance = candidate;
                    }
                }
                error += distance * distance;
                const auto branch = static_cast<size_t> (nearest / group % 2);
                const int cycle = nearest / (2 * group);
                if (distance < 0.2 && cycle > lastCycle[branch])
                {
                    lastCycle[branch] = cycle;
                    ++cycleCount[branch];
                }
            }
            if (cycleCount[0] >= 2 && cycleCount[1] >= 2 && error < bestError)
            {
                best = JamTake::Swing { amount, target };
                bestError = error;
            }
        }
        return best;
    }

    // Find the lowest-error sequence of cells that fits these attacks without
    // overlapping spans. Positions and errors are measured in sixteenth steps.
    double transcribeTrack (std::span<const JamHit> hits, double origin, double stepMs, int steps, JamTake::Swing swing,
                          int timingStrength, std::array<Cell, Constants::maxSteps>& track, int& droppedHits)
    {
        if (hits.empty())
            return 0;
        struct Fit
        {
            double cost = std::numeric_limits<double>::infinity();
            int count = 0, span = 1, nudge = 0;
        };
        const int total = static_cast<int> (hits.size());
        std::vector<double> positions;
        positions.reserve (hits.size());
        for (const auto& hit : hits)
            positions.push_back ((hit.timestampMs - origin) / stepMs);
        const auto width = static_cast<size_t> (total + 1);
        std::vector<Fit> fits (static_cast<size_t> (steps + 1) * width);
        const auto fitAt = [&] (int step, int hit) -> Fit&
        {
            return fits[static_cast<size_t> (step) * width + static_cast<size_t> (hit)];
        };
        for (int i = 0; i <= total; ++i)
            fitAt (steps, i).cost = 16.0 * (total - i);

        for (int step = steps - 1; step >= 0; --step)
        {
            fitAt (step, total).cost = 0.0;
            for (int i = total - 1; i >= 0; --i)
            {
                auto& best = fitAt (step, i);
                best.cost = fitAt (step + 1, i).cost;
                if (const double skip = 16.0 + fitAt (step, i + 1).cost; skip < best.cost)
                    best = { skip, -1 };
                if (std::abs (positions[static_cast<size_t> (i)] - step) > 2.5)
                    continue;

                for (int span : { 1, 2, 4, 8 })
                {
                    if (step + span > steps)
                        break;
                    for (int count = span == 1 ? 1 : 2; count <= Constants::maxRoll && i + count <= total; ++count)
                    {
                        double sum = 0.0, squares = 0.0;
                        for (int part = 0; part < count; ++part)
                        {
                            const double phase = static_cast<double> (part) / count;
                            const double swingDelay = span == 1 ? swingDelayStepsForPosition (step + phase, swing.amount, swing.subdivision) : 0.0;
                            const double error = positions[static_cast<size_t> (i + part)] - (step + span * phase + swingDelay);
                            sum += error;
                            squares += error * error;
                        }
                        const int nudge = clampInt (static_cast<int> (std::lround (timingStrength * sum / count)), -100, 100);
                        const double offset = nudge / 100.0;
                        const double error = squares - 2.0 * offset * sum + count * offset * offset;
                        const double cost = fitAt (step + span, i + count).cost + error
                                            + 0.008 * (count - 1) + 0.006 * (span - 1) + 0.001 * offset * offset;
                        if (cost < best.cost)
                            best = { cost, count, span, nudge };
                    }
                }
            }
        }

        int kept = 0;
        for (int step = 0, i = 0; step < steps && i < total;)
        {
            const auto fit = fitAt (step, i);
            if (fit.count > 0)
            {
                auto& cell = track[static_cast<size_t> (step)];
                cell = { .enabled = true, .velocity = hits[static_cast<size_t> (i)].velocity,
                         .roll = fit.count, .nudge = fit.nudge, .span = fit.span };
                for (int part = 1; part < fit.count; ++part)
                {
                    const int velocity = hits[static_cast<size_t> (i + part)].velocity;
                    if (velocity != cell.velocity)
                        cell.setSplitVelocity (part, velocity);
                }
                kept += fit.count;
            }
            i += std::abs (fit.count);
            if (fit.count >= 0)
                step += fit.span;
        }
        droppedHits += total - kept;
        return fitAt (0, 0).cost;
    }
}

/** Hits use one monotonic clock. The finish press marks the next downbeat. */
std::optional<JamTake> transcribeJam (std::vector<JamHit> hits, double endMs, double previousTempo,
                                     int swing, int swingSubdivision, int quantizeStrength, const JamTracks& layout)
{
    std::erase_if (hits, [endMs] (const JamHit& hit)
    {
        return !std::isfinite (hit.timestampMs) || hit.timestampMs >= endMs
               || (hit.pitch == -1 ? hit.track < 0 || hit.track >= Constants::maxChannels
                                   : hit.pitch < 0 || hit.pitch >= midiPitchCount);
    });
    if (hits.empty() || hits.size() > JamTake::maxHits || !std::isfinite (endMs))
        return std::nullopt;
    std::stable_sort (hits.begin(), hits.end(), [] (const JamHit& a, const JamHit& b) { return a.timestampMs < b.timestampMs; });
    const double origin = hits.front().timestampMs;
    const double duration = endMs - origin;
    if (duration < 800.0 || duration > JamTake::maxDurationMs)
        return std::nullopt;
    JamTake take;
    int measures = 1;
    take.bpm = inferTempo (hits, duration, previousTempo, measures);
    if (take.bpm <= 0.0)
        return std::nullopt;
    take.steps = measures * 16;
    const double stepMs = 15000.0 / take.bpm;
    for (auto& hit : hits)
        hit.velocity = clampInt (hit.velocity, 1, 127);
    const auto pitchTracks = assignPitches (hits, layout, origin, stepMs, take);
    const auto omittedHits = std::erase_if (hits, [&pitchTracks] (const JamHit& hit)
    {
        return hit.pitch >= 0 && pitchTracks[static_cast<size_t> (hit.pitch)] < 0;
    });
    std::array<std::vector<JamHit>, Constants::maxChannels> tracks;
    for (const auto& hit : hits)
    {
        const int track = hit.pitch < 0 ? hit.track : pitchTracks[static_cast<size_t> (hit.pitch)];
        tracks[static_cast<size_t> (track)].push_back (hit);
    }
    const int timingStrength = 100 - clampInt (quantizeStrength, 0, 100);
    const auto fitPattern = [&] (JamTake::Swing feel, SourcePattern& pattern, int& dropped)
    {
        double error = 0.0;
        for (size_t track = 0; track < tracks.size(); ++track)
            error += transcribeTrack (tracks[track], origin, stepMs, take.steps, feel, timingStrength, pattern[track], dropped);
        return error;
    };
    const JamTake::Swing current { swing, swingSubdivision };
    double bestError = fitPattern (current, take.pattern, take.droppedHits);
    if (timingStrength == 0)
    {
        // Avoid changing project swing to explain a few milliseconds of jitter.
        const double improvementFloor = bestError - 0.0064 * static_cast<double> (hits.size());
        const auto trySwing = [&] (JamTake::Swing feel)
        {
            const auto previous = take.swing.value_or (current);
            if (feel.amount == previous.amount && (feel.amount == 0 || feel.subdivision == previous.subdivision))
                return;
            SourcePattern pattern {};
            int dropped = 0;
            const double error = fitPattern (feel, pattern, dropped);
            if (error < std::min (bestError, improvementFloor))
            {
                take.pattern = std::move (pattern);
                take.droppedHits = dropped;
                take.swing = feel;
                bestError = error;
            }
        };
        for (int target = 0; target < Constants::swingSubdivisionCount; ++target)
            if (auto candidate = fitSwing (hits, origin, stepMs, take.steps, target))
            {
                // Detect recurring swing across the full range, then refit the notes to a tighter grid.
                candidate->amount = std::min (candidate->amount, maxInferredSwing);
                if (candidate->amount == 0)
                    candidate->subdivision = swingSubdivision;
                trySwing (*candidate);
            }
    }
    take.droppedHits += static_cast<int> (omittedHits);
    for (size_t track = 0; track < take.pattern.size(); ++track)
        if (std::none_of (take.pattern[track].begin(), take.pattern[track].end(), [](const Cell& cell) { return cell.enabled; }))
            take.pitches[track] = -1;
    return take;
}

int JamTake::requiredTracks() const
{
    for (size_t track = pattern.size(); track > 0; --track)
        if (std::any_of (pattern[track - 1].begin(), pattern[track - 1].end(), [](const Cell& cell) { return cell.enabled; }))
            return static_cast<int> (track);
    return 0;
}
}
