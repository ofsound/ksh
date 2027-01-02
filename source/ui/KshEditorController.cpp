#include "KshEditorController.h"
#include "KshStyle.h"

namespace ksh::ui
{
    namespace
    {
        constexpr int cellCount = Constants::sourceCount * Constants::cellsPerPattern;

        template <typename Document>
        auto& cellAt (Document& document, int index)
        {
            const auto inPattern = index % Constants::cellsPerPattern;
            return document.sources[static_cast<size_t> (index / Constants::cellsPerPattern)]
                                   [static_cast<size_t> (inPattern / Constants::maxSteps)]
                                   [static_cast<size_t> (inPattern % Constants::maxSteps)];
        }

        // Undo compares stored values exactly, so floating-point fields are compared bit-for-bit on purpose.
        JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wfloat-equal")
        constexpr auto mergeField = [] (auto& current, const auto& expected, const auto& desired)
        {
            if (expected != desired && current == expected)
                current = desired;
        };
        constexpr auto rebaseField = [] (auto& baseline, const auto& own, const auto& now)
        {
            if (own != now)
                baseline = now;
        };
        JUCE_END_IGNORE_WARNINGS_GCC_LIKE

        // Undo granularity is one persisted field: visit(target, a, b) runs on each matching leaf.
        template <typename Visit>
        void visitCell (Cell& target, const Cell& a, const Cell& b, Visit&& visit)
        {
            visit (target.enabled, a.enabled, b.enabled);
            visit (target.velocity, a.velocity, b.velocity);
            visit (target.ccValue, a.ccValue, b.ccValue);
            for (size_t i = 0; i < a.soundLocks.size(); ++i)
                visit (target.soundLocks[i], a.soundLocks[i], b.soundLocks[i]);
            visit (target.soundLocks.glideBits, a.soundLocks.glideBits, b.soundLocks.glideBits);
            visit (target.noteGlide, a.noteGlide, b.noteGlide);
            visit (target.ccGlide, a.ccGlide, b.ccGlide);
            visit (target.probability, a.probability, b.probability);
            visit (target.cycle, a.cycle, b.cycle);
            visit (target.cycleMask, a.cycleMask, b.cycleMask);
            visit (target.roll, a.roll, b.roll);
            visit (target.nudge, a.nudge, b.nudge);
            visit (target.span, a.span, b.span);
            if (a.splitGates == b.splitGates && a.splitVelocities == b.splitVelocities && a.splitCcValues == b.splitCcValues)
                return;
            for (size_t i = 0; i < target.splitGates.size(); ++i)
            {
                visit (target.splitVelocities[i], a.splitVelocities[i], b.splitVelocities[i]);
                visit (target.splitCcValues[i], a.splitCcValues[i], b.splitCcValues[i]);
                auto& gate = target.splitGates[i];
                const auto& first = a.splitGates[i];
                const auto& second = b.splitGates[i];
                if (first == second)
                    continue;
                int chance = gate.probability(), length = gate.cycle(), mask = gate.cycleMask();
                visit (chance, first.probability(), second.probability());
                visit (length, first.cycle(), second.cycle());
                visit (mask, first.cycleMask(), second.cycleMask());
                gate.setProbability (chance);
                gate.setCycle (length, mask);
            }
        }

        template <typename Visit>
        void visitSettings (DocumentSettings& target, const DocumentSettings& a, const DocumentSettings& b, Visit&& visit)
        {
            visit (target.stepCount, a.stepCount, b.stepCount);
            visit (target.generatedStepCount, a.generatedStepCount, b.generatedStepCount);
            visit (target.channelCount, a.channelCount, b.channelCount);
            visit (target.refreshSteps, a.refreshSteps, b.refreshSteps);
            visit (target.generationMode, a.generationMode, b.generationMode);
            visit (target.staticSource, a.staticSource, b.staticSource);
            visit (target.rate, a.rate, b.rate);
            visit (target.tempo, a.tempo, b.tempo);
            visit (target.swing, a.swing, b.swing);
            visit (target.swingSubdivisionIndex, a.swingSubdivisionIndex, b.swingSubdivisionIndex);
            visit (target.velocityHumanize, a.velocityHumanize, b.velocityHumanize);
            visit (target.timingHumanize, a.timingHumanize, b.timingHumanize);
            visit (target.song, a.song, b.song);
            visit (target.melodic.muted, a.melodic.muted, b.melodic.muted);
            visit (target.melodic.enabled, a.melodic.enabled, b.melodic.enabled);
            visit (target.melodic.patch.filterTimeIndex, a.melodic.patch.filterTimeIndex, b.melodic.patch.filterTimeIndex);
            for (size_t i = 0; i < MelodicPatch::count; ++i)
            {
                visit (target.melodic.patch.values[i], a.melodic.patch.values[i], b.melodic.patch.values[i]);
                visit (target.melodic.patch.fine[i], a.melodic.patch.fine[i], b.melodic.patch.fine[i]);
            }
            visit (target.deviceActive, a.deviceActive, b.deviceActive);
            for (size_t ch = 0; ch < target.channels.size(); ++ch)
            {
                auto& t = target.channels[ch];
                const auto &x = a.channels[ch], &y = b.channels[ch];
                visit (t.label, x.label, y.label);
                visit (t.note, x.note, y.note);
                visit (t.controller, x.controller, y.controller);
                visit (t.sound, x.sound, y.sound);
                visit (t.userSample, x.userSample, y.userSample);
                visit (t.ccNumber, x.ccNumber, y.ccNumber);
                visit (t.ccChannel, x.ccChannel, y.ccChannel);
                visit (t.lock, x.lock, y.lock);
                visit (t.loopStart, x.loopStart, y.loopStart);
                visit (t.loopLength, x.loopLength, y.loopLength);
                visit (t.playbackMode, x.playbackMode, y.playbackMode);
            }
            for (size_t src = 0; src < target.sourceSettings.size(); ++src)
            {
                auto& t = target.sourceSettings[src];
                const auto &x = a.sourceSettings[src], &y = b.sourceSettings[src];
                for (size_t ch = 0; ch < t.lines.size(); ++ch)
                    visit (t.lines[ch], x.lines[ch], y.lines[ch]);
                if (x.melodicLocks != y.melodicLocks)
                    for (size_t step = 0; step < t.melodicLocks.size(); ++step)
                        {
                            for (size_t lane = 0; lane < t.melodicLocks[step].size(); ++lane)
                                visit (t.melodicLocks[step][lane], x.melodicLocks[step][lane], y.melodicLocks[step][lane]);
                            visit (t.melodicLocks[step].glideBits, x.melodicLocks[step].glideBits, y.melodicLocks[step].glideBits);
                        }
                visit (t.stepCount, x.stepCount, y.stepCount);
                visit (t.rate, x.rate, y.rate);
                for (size_t ch = 0; ch < t.loopRanges.size(); ++ch)
                {
                    visit (t.loopRanges[ch].loopStart, x.loopRanges[ch].loopStart, y.loopRanges[ch].loopStart);
                    visit (t.loopRanges[ch].loopLength, x.loopRanges[ch].loopLength, y.loopRanges[ch].loopLength);
                    visit (t.playbackModes[ch], x.playbackModes[ch], y.playbackModes[ch]);
                }
                for (size_t ch = 0; ch < target.sourceChannelMutes[src].size(); ++ch)
                    visit (target.sourceChannelMutes[src][ch], a.sourceChannelMutes[src][ch], b.sourceChannelMutes[src][ch]);
            }
        }

        template <typename Visit>
        void visitDocument (DocumentState& target, const DocumentState& a, const DocumentState& b, Visit&& visit)
        {
            visitSettings (target.settings, a.settings, b.settings, visit);
            for (int index = 0; index < cellCount; ++index)
                visitCell (cellAt (target, index), cellAt (a, index), cellAt (b, index), visit);
        }
    }

    EditorController::EditorController (PluginProcessor& p) : processor (p), state (*uiState)
    {
        processor.copyNativeUiState (state);
        epoch = state.documentEpoch;
        // History belongs to this editor; don't adopt hits from before it opened.
        (void) processor.takePatternRecordingEdits();
        processor.getUiBridge().onNoteHit = [this] (const NativeHit& hit) {
            const auto until = juce::Time::getMillisecondCounterHiRes() + 200.0;
            const auto track = hit.uiChannel - 1;
            if (track < 0 || track >= Constants::maxChannels)
                return;
            if (hit.uiGeneratedStep > 0 && hit.uiGeneratedStep <= Constants::maxSteps)
                generatedFlashes[static_cast<size_t> (track)][static_cast<size_t> (hit.uiGeneratedStep - 1)] = until;
            if (hit.uiSource == source() + 1 && hit.uiSourceStep > 0 && hit.uiSourceStep <= Constants::maxSteps)
            {
                sourceFlashes[static_cast<size_t> (track)][static_cast<size_t> (hit.uiSourceStep - 1)] = juce::Time::getMillisecondCounterHiRes() + sourceFlashDurationMs;
            }
            if (onPlaybackHit)
                onPlaybackHit (track, hit.velocity);
        };
        processor.getUiBridge().onCycleVisit = [this] (const NativeCycleVisit& visit) {
            if (visit.source != source() + 1 || visit.channel < 1 || visit.channel > Constants::maxChannels
                || visit.step < 1 || visit.step > Constants::maxSteps)
                return;
            const auto track = static_cast<size_t> (visit.channel - 1);
            const auto step = static_cast<size_t> (visit.step - 1);
            sourceCycleFlashes[track][step] = juce::Time::getMillisecondCounterHiRes() + 200.0;
            sourceCycleSteps[track][step] = visit.cycleStep;
            sourceSplitCycleSteps[track][step] = visit.splitSteps;
        };
    }
    EditorController::~EditorController()
    {
        commit();
        processor.getUiBridge().onNoteHit = {};
        processor.getUiBridge().onCycleVisit = {};
    }
    const Cell& EditorController::cell (Location p) const
    {
        static const Cell empty;
        return source() >= 0 && p.valid() ? state.playback.sources[static_cast<size_t> (source())][static_cast<size_t> (p.channel)][static_cast<size_t> (p.step)] : empty;
    }
    LoopRange EditorController::loop (int channel) const
    {
        return state.playback.sourceSettings[static_cast<size_t> (juce::jmax (0, source()))].loopRanges[static_cast<size_t> (channel)];
    }
    bool EditorController::canFitSpan (Location location, int span) const
    {
        const int pattern = source();
        return pattern >= 0 && location.valid() && span >= 1 && span <= Constants::maxSteps
            && rollSpanFits (state.playback.sources[static_cast<size_t> (pattern)][static_cast<size_t> (location.channel)],
                             loop (location.channel), location.step, span);
    }
    bool EditorController::canFitSpans (std::span<const Location> targets, int span) const
    {
        // Selection targets are ordered by track and step.
        Location previous;
        for (auto location : targets)
        {
            if ((location.channel == previous.channel && location.step < previous.step + span) || !canFitSpan (location, span))
                return false;
            previous = location;
        }
        return !targets.empty();
    }
    std::vector<Location> EditorController::selection (bool enabledOnly) const
    {
        std::vector<Location> result;
        for (int ch = 0; ch < state.playback.channelCount; ++ch)
            for (int step = 0; step < state.playback.stepCount; ++step)
            {
                const Location location { ch, step };
                if (selected.test (static_cast<size_t> (location.key())) && (!enabledOnly || cell (location).enabled))
                    result.push_back (location);
            }
        return result;
    }
    std::vector<Location> EditorController::emptySelection() const
    {
        auto targets = selection();
        std::erase_if (targets, [this] (Location location) { return cell (location).enabled; });
        return targets;
    }
    Cell EditorController::cellForRhythmEdit (Location location) const
    {
        const auto& saved = cell (location);
        auto value = saved.enabled || isControllerTrack (location.channel) ? saved : Cell {};
        value.enabled = true;
        value.soundLocks = saved.soundLocks;
        return value;
    }
    SoundLocks EditorController::selectedLocks (int step) const
    {
        return lockSelection.melodic ? state.playback.sourceSettings[static_cast<size_t> (source())].melodicLocks[static_cast<size_t> (step)]
                                     : cell ({ lockSelection.channel, step }).soundLocks;
    }

    std::optional<bool> EditorController::lockGlideState() const
    {
        if (source() < 0 || lockSelection.steps.none()) return {};
        bool any = false;
        const auto lane = static_cast<size_t> (lockSelection.lane);
        for (int step = 0; step < state.playback.stepCount; ++step)
            if (lockSelection.steps[static_cast<size_t> (step)] && selectedLocks (step)[lane])
            {
                any = true;
                if (!selectedLocks (step).glides (lane)) return false;
            }
        return any ? std::optional { true } : std::nullopt;
    }

    void EditorController::toggleLockGlide()
    {
        const auto glide = lockGlideState();
        if (!glide || editing()) return;
        const auto selection = lockSelection;
        const auto lane = static_cast<size_t> (selection.lane);
        begin ("Glide into Mod value");
        auto edits = nlohmann::json::array();
        for (int step = 0; step < state.playback.stepCount; ++step)
        {
            if (!selection.steps[static_cast<size_t> (step)]) continue;
            const auto code = selectedLocks (step)[lane];
            if (!code) continue;
            if (selection.melodic)
                edits.push_back ({ source(), step, lane, code, !*glide });
            else
            {
                const Location location { selection.channel, step };
                auto next = cell (location);
                next.soundLocks.setGlide (lane, !*glide);
                editCell (location, next);
            }
        }
        if (!edits.empty()) command ("melodic_locks", edits);
        commit();
        notify();
    }

    bool EditorController::glidesToNext (Location location) const
    {
        return isControllerTrack (location.channel) && cell (location).ccGlide != 0;
    }
    bool EditorController::canSlide (int track) const
    {
        const auto& stateNow = state.playback;
        return stateNow.melodic.enabled && juce::isPositiveAndBelow (track, stateNow.channelCount)
            && !isControllerTrack (track) && !stateNow.channels[static_cast<size_t> (track)].sound.enabled
            && processor.hasSoundOutput();
    }
    void EditorController::toggleStepGlide (const std::vector<Location>& locations, bool cc)
    {
        if (editing())
            return;

        const auto eligible = [this, cc] (Location p) { return (cc ? isControllerTrack (p.channel) : canSlide (p.channel)) && cell (p).enabled; };
        if (!std::ranges::any_of (locations, eligible))
            return;
        const bool glide = std::ranges::any_of (locations, [&] (Location p) { return eligible (p) && !stepGlides (p); });
        begin (cc ? "Glide to next" : "Glide into note");
        for (const auto location : locations)
        {
            if (!eligible (location))
                continue;
            auto next = cell (location);
            if (cc) next.ccGlide = glide ? 1 : 0;
            else next.noteGlide = glide;
            editCell (location, next);
        }
        commit();
    }
    void EditorController::finishParameter()
    {
        if (gestureParameter.isNotEmpty())
            processor.endUiParameterGesture (gestureParameter);
        gestureParameter.clear();
    }
    void EditorController::finishWheelEdit()
    {
        if (wheelTimer.isTimerRunning() && !applyingWheel)
            commit();
    }
    void EditorController::wheelEdit (juce::Component& owner, int target, const juce::String& label, const std::function<void()>& apply)
    {
        ValueControl::endPendingWheelGesture();
        if (processor.getUiBridge().getDocumentEpoch() != epoch)
        {
            refresh();
            return;
        }
        if (wheelTimer.isTimerRunning() && (wheelOwner.getComponent() != &owner || target != wheelTarget
                                            || source() != wheelSource || label != gestureLabel))
            finishWheelEdit();
        if (!wheelTimer.isTimerRunning())
        {
            if (transaction)
                return;
            begin (label);
            wheelOwner = &owner;
            wheelTarget = target;
            wheelSource = source();
        }
        const juce::ScopedValueSetter<bool> applying (applyingWheel, true);
        apply();
        flush();
        if (transaction)
            wheelTimer.startTimer (350);
        else
            wheelTimer.stopTimer();
        notify();
    }
    void EditorController::begin (const juce::String& label, const juce::String& parameter)
    {
        finishWheelEdit();
        ValueControl::endPendingWheelGesture();
        if (transaction)
            return;
        refresh();
        processor.copyEditorDocument (documents->before);
        documents->lastOwn = documents->before;
        gestureLabel = label;
        gestureParameter = parameter;
        if (parameter.isNotEmpty())
            processor.beginUiParameterGesture (parameter);
        transaction = true;
    }
    void EditorController::commit()
    {
        wheelTimer.stopTimer();
        ValueControl::endPendingWheelGesture();
        if (!transaction)
            return;
        if (epoch != processor.getUiBridge().getDocumentEpoch())
        {
            clearHistory();
            refresh();
            return;
        }
        flush();
        if (!transaction)
            return;
        rebaseExternal();
        const auto& before = documents->before;
        const auto& lastOwn = documents->lastOwn;
        auto mix = std::exchange (moduleMixChange, std::nullopt);
        if (before != lastOwn || (mix && mix->before != mix->after))
        {
            processor.rememberSampleEdit (before.settings, lastOwn.settings, epoch);
            Entry entry { before.settings, lastOwn.settings, {}, gestureLabel, {}, mix };
            for (int index = 0; index < cellCount; ++index)
            {
                const auto& from = cellAt (before, index);
                const auto& to = cellAt (lastOwn, index);
                if (from != to)
                    entry.cells.push_back ({ index, from, to });
            }
            pushHistory (std::move (entry));
        }
        transaction = false;
        finishParameter();
        notify();
    }
    void EditorController::recordUiEdit (const juce::String& label, std::function<void (bool)> apply)
    {
        commit();
        collectRecordingEdits();
        Entry entry;
        entry.label = label;
        entry.applyUiEdit = std::move (apply);
        pushHistory (std::move (entry));
        notify();
    }
    void EditorController::pushHistory (Entry entry)
    {
        undoEntries.push_back (std::move (entry));
        if (undoEntries.size() > 128)
            undoEntries.erase (undoEntries.begin());
        redoEntries.clear();
    }
    void EditorController::rebaseExternal()
    {
        if (!transaction)
            return;
        auto& current = documents->scratch;
        processor.copyEditorDocument (current);
        // External changes become part of the baseline, never part of this gesture's undo action.
        visitDocument (documents->before, documents->lastOwn, current, rebaseField);
        documents->lastOwn = current;
    }
    void EditorController::applyHistory (const Entry& entry, bool redoing)
    {
        if (entry.applyUiEdit)
        {
            entry.applyUiEdit (redoing);
            return;
        }
        // Conditional merge: a field is written only while it still holds the value this entry left behind.
        auto& current = documents->scratch;
        processor.copyEditorDocument (current);
        const double previousTempo = current.settings.tempo;
        visitSettings (current.settings, redoing ? entry.before : entry.after, redoing ? entry.after : entry.before, mergeField);
        for (const auto& change : entry.cells)
            visitCell (cellAt (current, change.index), redoing ? change.before : change.after, redoing ? change.after : change.before, mergeField);
        if (!entry.mix || entry.before != entry.after || !entry.cells.empty())
            applyDocument (current);
        if (entry.mix)
            restoreSolo (entry.mix->source, redoing ? entry.mix->after : entry.mix->before);
        if (std::abs (current.settings.tempo - previousTempo) > 0.01)
            processor.setStandaloneTempoBpm (current.settings.tempo);
    }
    void EditorController::applyDocument (const DocumentState& document)
    {
        (void) processor.applyEditorDocument (document);
        processor.getUiBridge().invalidate();
        refresh();
    }
    void EditorController::cancel()
    {
        wheelTimer.stopTimer();
        ValueControl::endPendingWheelGesture();
        pending.clear();
        if (transaction && epoch == processor.getUiBridge().getDocumentEpoch())
        {
            auto& current = documents->scratch;
            processor.copyEditorDocument (current);
            visitDocument (current, documents->lastOwn, documents->before, mergeField);
            if (!moduleMixChange || documents->lastOwn != documents->before)
                applyDocument (current);
            if (moduleMixChange)
                restoreSolo (moduleMixChange->source, moduleMixChange->before);
        }
        moduleMixChange.reset();
        transaction = false;
        finishParameter();
        refresh();
    }
    void EditorController::clearHistory()
    {
        wheelTimer.stopTimer();
        ValueControl::endPendingWheelGesture();
        pending.clear();
        transaction = false;
        finishParameter();
        moduleMixChange.reset();
        undoEntries.clear();
        redoEntries.clear();
        recordingEntry = {};
        recordingSession = 0;
        selected.reset();
        clearSplitCycleSelection();
        copySource = -1;
    }
    void EditorController::reloadState()
    {
        processor.copyNativeUiState (state);
        if (epoch != state.documentEpoch)
        {
            clearHistory();
            epoch = state.documentEpoch;
        }
    }
    void EditorController::refresh()
    {
        reloadState();
        notify();
    }
    void EditorController::commitRecordingEdits()
    {
        std::erase_if (recordingEntry.cells, [] (const auto& change) { return change.before == change.after; });
        if (recordingEntry.cells.empty())
            return;
        pushHistory (std::exchange (recordingEntry, {}));
    }
    void EditorController::collectRecordingEdits()
    {
        if (epoch != processor.getUiBridge().getDocumentEpoch())
        {
            clearHistory();
            reloadState();
        }
        auto edits = processor.takePatternRecordingEdits();
        if (edits.documentEpoch != epoch)
            return;
        if (recordingSession != edits.session)
        {
            commitRecordingEdits();
            recordingSession = edits.session;
        }
        recordingEntry.label = "Record pattern";
        for (const auto& edit : edits.cells)
        {
            const int index = edit.source * Constants::cellsPerPattern + Location { edit.channel, edit.step }.key();
            const auto existing = std::find_if (recordingEntry.cells.begin(), recordingEntry.cells.end(),
                                               [index] (const auto& change) { return change.index == index; });
            if (existing == recordingEntry.cells.end())
                recordingEntry.cells.push_back ({ index, edit.expected, edit.value });
            else
            {
                visitCell (existing->before, existing->after, edit.expected, rebaseField);
                existing->after = edit.value;
            }
        }
        if (!edits.cells.empty())
            redoEntries.clear();
        if (!edits.armed)
            commitRecordingEdits();
    }
    int EditorController::kitIndex() const
    {
        const auto& p = state.playback;
        const auto current = PluginProcessor::kitSelection (p.channels, p.channelCount);
        if (const int factory = current.factoryIndex(); factory >= 0) return factory;
        if (processor.rememberedKit (state.documentEpoch)) return TrackSound::kitCount;
        const auto& first = current.slots.front();
        return first.module == TrackSound::fxModule ? first.sample / TrackSound::fxPerKit : first.sample;
    }

    void EditorController::chooseKit (int index)
    {
        if (editing() || !juce::isPositiveAndBelow (index, kitCount())) return;
        const auto expectedEpoch = state.documentEpoch;
        begin ("Choose kit");
        if (processor.selectKit (index, expectedEpoch))
        {
            processor.copyEditorDocument (documents->lastOwn);
            reloadState();
        }
        commit();
    }

    bool EditorController::useSample (int track, uint64_t documentEpoch, const UserSample& sample)
    {
        finishWheelEdit();
        if (transaction || processor.getUiBridge().getDocumentEpoch() != documentEpoch) return false;
        collectRecordingEdits();
        begin (sample.audio ? "Use sample" : "Restore built-in sample");
        const bool applied = processor.setTrackSample (track, documentEpoch, sample, false);
        processor.copyEditorDocument (documents->lastOwn);
        reloadState();
        commit();
        return applied;
    }

    void EditorController::command (std::string_view selector, const nlohmann::json& args, const juce::String& label)
    {
        finishWheelEdit();
        collectRecordingEdits();
        const bool single = !transaction && label.isNotEmpty();
        if (single)
            begin (label, juce::String (selector.data(), selector.size()));
        flush();
        rebaseExternal();
        (void) processor.dispatchUiEngineCommand (selector, args);
        collectRecordingEdits();
        if (selector == "pattern_record_enabled")
            rebaseExternal();
        if (transaction)
            processor.copyEditorDocument (documents->lastOwn);
        // wheelEdit notifies the editor after the complete adjustment.
        reloadState();
        if (!applyingWheel)
            notify();
        if (single)
            commit();
    }
    void EditorController::editCell (Location location, Cell value)
    {
        editSourceCell (source(), location, value);
    }
    void EditorController::editSourceCell (int pattern, Location location, Cell value)
    {
        if (!juce::isPositiveAndBelow (pattern, Constants::sourceCount) || !location.valid())
            return;
        value = cloneCell (value);
        auto& current = state.playback.sources[static_cast<size_t> (pattern)][static_cast<size_t> (location.channel)][static_cast<size_t> (location.step)];
        if (value == current)
            return;
        auto existing = std::find_if (pending.begin(), pending.end(), [&] (const auto& e) { return e.source == pattern && e.channel == location.channel && e.step == location.step; });
        if (existing == pending.end())
            pending.push_back ({ pattern, location.channel, location.step, current, value });
        else
            existing->value = value;
        current = value;
    }
    void EditorController::flush()
    {
        if (pending.empty())
            return;
        rebaseExternal();
        if (!processor.applyNativeCellEdits (pending, epoch))
        {
            // External recording/restoration won the race. Never write the stale draft.
            pending.clear();
            transaction = false;
            finishParameter();
            refresh();
            return;
        }
        pending.clear();
        if (transaction)
            processor.copyEditorDocument (documents->lastOwn);
        reloadState();
    }
    bool EditorController::poll()
    {
        const auto previousRevision = state.revision;
        if (processor.getUiBridge().getDocumentEpoch() != epoch)
        {
            clearHistory();
            reloadState();
        }
        collectRecordingEdits();
        flush();
        if (processor.getUiBridge().getRevision() != state.revision)
            reloadState();
        playingStep = processor.getCurrentStepForUi();
        playingGlobalStep = playingStep > 0 ? processor.getGlobalStepForUi() : 0;
        const bool revised = previousRevision != state.revision;
        if (revised)
            notify();
        return revised;
    }
    void EditorController::undo()
    {
        refresh();
        commit();
        collectRecordingEdits();
        commitRecordingEdits();
        if (undoEntries.empty())
            return;
        auto entry = std::move (undoEntries.back());
        undoEntries.pop_back();
        applyHistory (entry, false);
        redoEntries.push_back (std::move (entry));
        notify();
    }
    void EditorController::redo()
    {
        refresh();
        commit();
        collectRecordingEdits();
        commitRecordingEdits();
        if (redoEntries.empty())
            return;
        auto entry = std::move (redoEntries.back());
        redoEntries.pop_back();
        applyHistory (entry, true);
        undoEntries.push_back (std::move (entry));
        notify();
    }
    int EditorController::patternTrackMask (juce::Range<int> tracks) const
    {
        int mask = 0;
        for (int ch = 0; ch < state.playback.channelCount; ++ch)
        {
            bool wholeRow = tracks.contains (ch);
            if (tracks.isEmpty() && selected.any())
            {
                int step = 0;
                while (step < state.playback.stepCount && selected.test (static_cast<size_t> (Location { ch, step }.key())))
                    ++step;
                wholeRow = step == state.playback.stepCount;
            }
            if (wholeRow)
                mask |= 1 << ch;
        }
        return mask;
    }

    void EditorController::selectSource (int index, bool copy, juce::Range<int> tracks)
    {
        commit();
        if (copy && index >= 0)
        {
            copyTrackMask = patternTrackMask (tracks);
            copySource = index;
            notify();
            return;
        }
        if (copySource >= 0 && index >= 0)
        {
            command ("source_pattern_copy", { copySource + 1, index + 1, copyTrackMask }, copyTrackMask ? "Copy tracks" : "Copy pattern");
            copySource = -1;
        }
        selected.reset();
        if (source() != index)
            exitSolo();
        command ("static_source", index < 0 ? nlohmann::json::array ({ "mute" }) : nlohmann::json::array ({ index + 1 }));
    }
    void EditorController::deleteSelection()
    {
        begin ("Delete cells");
        for (auto p : selection())
            editCell (p, {});
        commit();
        notify();
    }
    void EditorController::moveSelection (Location anchor, Location target, bool copy)
    {
        if (source() < 0)
            return;
        const auto locations = selection();
        std::vector<std::pair<Location, Cell>> destinations;
        for (auto p : locations)
        {
            const Location destination { wrap (target.channel + p.channel - anchor.channel, state.playback.channelCount),
                                         wrap (target.step + p.step - anchor.step, state.playback.stepCount) };
            destinations.emplace_back (destination, cell (p));
        }
        const auto isSpanned = [] (const auto& entry)
        {
            return entry.second.enabled && entry.second.span > 1;
        };
        if (std::any_of (destinations.begin(), destinations.end(), isSpanned))
        {
            auto pattern = state.playback.sources[static_cast<size_t> (source())];
            if (!copy)
                for (auto p : locations)
                    pattern[static_cast<size_t> (p.channel)][static_cast<size_t> (p.step)] = {};
            for (const auto& [p, value] : destinations)
                pattern[static_cast<size_t> (p.channel)][static_cast<size_t> (p.step)] = value;
            for (const auto& entry : destinations)
                if (isSpanned (entry) && !rollSpanFits (pattern[static_cast<size_t> (entry.first.channel)], loop (entry.first.channel),
                                                       entry.first.step, entry.second.span))
                    return;
        }
        if (!copy)
            for (auto p : locations)
                editCell (p, {});
        selected.reset();
        for (const auto& [destination, value] : destinations)
        {
            editCell (destination, value);
            selected.set (static_cast<size_t> (destination.key()));
        }
    }
    void EditorController::shift (int channel, int delta)
    {
        begin ("Shift pattern");
        for (int ch = 0; ch < state.playback.channelCount; ++ch)
        {
            if (channel >= 0 && ch != channel)
                continue;
            const auto range = loop (ch);
            std::vector<Cell> values;
            for (int i = 0; i < range.loopLength; ++i)
                values.push_back (cell ({ ch, range.loopStart + i }));
            for (int i = 0; i < range.loopLength; ++i)
                editCell ({ ch, range.loopStart + i }, values[static_cast<size_t> (wrap (i - delta, range.loopLength))]);
        }
        commit();
        notify();
    }
    void EditorController::clearTrack (int ch)
    {
        if (source() < 0)
            return;
        begin ("Clear channel");
        for (int i = 0; i < Constants::maxSteps; ++i)
            editCell ({ ch, i }, {});
        commit();
    }
    void EditorController::clearPattern()
    {
        if (source() < 0)
            return;
        begin ("Clear pattern");
        if (!state.playback.sourceSettings[static_cast<size_t> (source())].lines.back().empty())
            command ("mod_line", { source(), Constants::maxChannels, -1, false, nlohmann::json::array() });
        auto erase = nlohmann::json::array();
        const auto& motion = state.playback.sourceSettings[static_cast<size_t> (source())].melodicLocks;
        for (size_t step = 0; step < motion.size(); ++step)
            for (size_t lane = 0; lane < motion[step].size(); ++lane)
                if (motion[step][lane]) erase.push_back ({ source(), step, lane, 0 });
        if (!erase.empty()) command ("melodic_locks", erase);
        for (int ch = 0; ch < state.playback.channelCount; ++ch)
        {
            command ("source_channel_reset", { source() + 1, ch + 1 });
            command ("channel_lock", { ch + 1, "random" });
            command ("channel_playback_mode", { ch + 1, "normal" });
        }
        commit();
    }
    bool EditorController::applyJamTake (const JamTake& take, int source, uint64_t documentEpoch)
    {
        commit();
        collectRecordingEdits();
        begin ("Capture recording");
        const bool applied = processor.applyJamTake (take, source, documentEpoch);
        if (applied)
        {
            // Launch the published downbeat before copying undo state or laying out the editor.
            processor.setStandaloneTransportPlaying (true);
            processor.copyEditorDocument (documents->lastOwn);
            selected.reset();
            processor.setTrackSolo (source, {}, documentEpoch);
        }
        refresh();
        commit();
        return applied;
    }
    void EditorController::toggleMute (int ch)
    {
        const int pattern = source();
        if (pattern < 0)
            return;
        if (!juce::isPositiveAndBelow (ch, state.playback.channelCount))
            return;
        begin ("Mute channel");
        auto mix = trackMix();
        mix.muted.flip (static_cast<size_t> (ch));
        applyModuleMix (mix);
        commit();
    }

    EditorController::SoloChannels EditorController::soloedChannels() const
    {
        return state.trackMix.solo;
    }

    PerformanceTrackMix EditorController::trackMix() const
    {
        return state.trackMix;
    }

    void EditorController::restoreSolo (int pattern, const PerformanceTrackMix& mix)
    {
        processor.setTrackSolo (pattern, mix.solo, epoch);
        reloadState();
    }

    void EditorController::applyModuleMix (const PerformanceTrackMix& mix)
    {
        const int pattern = source();
        if (!transaction || pattern < 0 || (moduleMixChange && moduleMixChange->source != pattern))
            return;
        if (!moduleMixChange)
            moduleMixChange = MixChange { pattern, trackMix(), mix };
        moduleMixChange->after = mix;
        // Only explicit mute edits belong to the document. Solo affects playback snapshots.
        for (int ch = 0; ch < state.playback.channelCount; ++ch)
        {
            const auto i = static_cast<size_t> (ch);
            if (!transaction || pattern != source() || epoch != processor.getUiBridge().getDocumentEpoch())
                return;
            if (state.trackMix.muted[i] != mix.muted[i])
                command ("source_channel_mute", { pattern + 1, ch + 1, mix.muted.test (i) });
        }
        if (transaction && pattern == source())
            restoreSolo (pattern, mix);
        notify();
    }

    bool EditorController::exitSolo()
    {
        if (soloedChannels().none())
            return false;
        setSoloChannels ({});
        return true;
    }

    void EditorController::toggleSolo (int ch, bool extend)
    {
        const int pattern = source();
        if (pattern < 0 || !juce::isPositiveAndBelow (ch, state.playback.channelCount))
            return;
        const auto previous = soloedChannels();
        const auto channel = static_cast<size_t> (ch);
        auto next = extend ? previous : SoloChannels {};
        if (extend)
            next.flip (channel);
        else if (previous.count() != 1 || !previous.test (channel))
            next.set (channel);
        setSoloChannels (next);
    }

    void EditorController::setSoloChannels (SoloChannels next)
    {
        const int pattern = source();
        if (pattern < 0)
            return;
        if (next == soloedChannels() || (next >> static_cast<size_t> (state.playback.channelCount)).any())
            return;
        begin (next.any() ? "Solo channel" : "Exit solo");
        auto mix = trackMix();
        mix.solo = next;
        applyModuleMix (mix);
        commit();
    }
    void EditorController::selectSplitCycle (Location location, int index)
    {
        selected.reset();
        selected.set (static_cast<size_t> (location.key()));
        splitCycleSelection = SplitCycleSelection { location, index };
        splitCycleSource = source();
    }

    std::optional<EditorController::SplitCycleSelection> EditorController::selectedSplitCycle() const
    {
        if (!splitCycleSelection || source() != splitCycleSource || selected.count() != 1)
            return {};
        const auto [location, index] = *splitCycleSelection;
        if (location.channel >= state.playback.channelCount || location.step >= state.playback.stepCount
            || !selected.test (static_cast<size_t> (location.key())))
            return {};
        const auto& step = cell (location);
        return step.enabled && step.roll > 1 && juce::isPositiveAndBelow (index, step.roll) ? splitCycleSelection : std::nullopt;
    }

    void EditorController::setCycle (int length, int mask, const std::vector<Location>& locations, bool editAllSplits)
    {
        const auto split = editAllSplits ? selectedSplitCycle() : std::nullopt;
        for (auto p : locations)
        {
            auto c = cell (p);
            if (split && split->location == p)
                c.splitGates[static_cast<size_t> (split->index)].setCycle (length, mask);
            else if (editAllSplits && splitCount (p) > 1)
            {
                for (int part = 0; part < c.roll; ++part)
                    c.splitGates[static_cast<size_t> (part)].setCycle (length, mask);
            }
            else
            {
                c.cycle = juce::jlimit (1, 64, length);
                c.cycleMask = normalizeCycleMask (mask, c.cycle);
            }
            editCell (p, c);
        }
        notify();
    }
}
