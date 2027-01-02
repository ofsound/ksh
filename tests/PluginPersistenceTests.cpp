#include "../standalone/StandaloneAudioSession.h"
#include "../standalone/StandaloneRecovery.h"
#include <platform/KshLibraryMigration.h>
#include <PluginProcessor.h>
#include <PluginEditor.h>
#include "../standalone/StandalonePreferences.h"

#include <engine/KshMidiPlayback.h>
#include <engine/KshPersistence.h>
#include <platform/KshScalePresetLibrary.h>

#include <juce_core/juce_core.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <exception>
#include <thread>
#include <vector>

using namespace ksh;

class PluginEditorTestPeer
{
public:
    static bool load (PluginEditor& editor, const juce::File& file, juce::String& error) { return editor.loadProjectFile (file, error); }
    static bool loadData (PluginEditor& editor, const juce::File& file, const juce::MemoryBlock& data, juce::String& error) { return editor.loadProjectData (file, data, error); }
    static void layoutMobileViewport (PluginEditor& editor, juce::Rectangle<float> available, bool phone) { editor.layoutNativeView (available, phone); }
    static void keyboard (PluginEditor& editor, juce::TextEditor* field, juce::Rectangle<float> safe, juce::Rectangle<float> keys)
    {
        editor.layoutForKeyboard (field, safe, keys);
    }
    static ksh::ui::NativeEditor& view (PluginEditor& editor) { return *editor.nativeView; }
};

namespace
{
juce::MemoryBlock getPluginState (PluginProcessor& plugin)
{
    juce::MemoryBlock state;
    plugin.getStateInformation (state);
    return state;
}

void setPluginState (PluginProcessor& plugin, const juce::MemoryBlock& state)
{
    plugin.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
}

void setPluginStateText (PluginProcessor& plugin, std::string_view text)
{
    plugin.setStateInformation (text.data(), static_cast<int> (text.size()));
}

int countNoteOns (const juce::MidiBuffer& midi)
{
    int count = 0;

    for (const auto metadata : midi)
    {
        if (metadata.getMessage().isNoteOn())
            ++count;
    }

    return count;
}

bool containsNoteOn (const juce::MidiBuffer& midi, int pitch)
{
    for (const auto metadata : midi)
    {
        const auto& message = metadata.getMessage();

        if (message.isNoteOn() && message.getNoteNumber() == pitch)
            return true;
    }

    return false;
}

void configureSnarePattern (PluginProcessor& plugin)
{
    REQUIRE (plugin.dispatchUiEngineCommand ("steps", { 16 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("channels", { 2 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("channel_note", { 2, 38 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("cell", { 1, 2, 5, 1, 90, 100, 1 }));
}

ScaleMapping readScale (PluginProcessor& plugin)
{
    return captureScale (plugin.enginePlaybackSnapshot().channels);
}

const juce::TextEditor* waitForProjectPreview (const ui::ProjectBrowser& browser)
{
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 2000.0;
    auto* messages = juce::MessageManager::getInstance();
    do
    {
        for (auto* child : browser.getChildren())
            if (const auto* editor = dynamic_cast<juce::TextEditor*> (child);
                editor != nullptr && editor->isReadOnly() && editor->isVisible() && editor->getTitle() == "Project description")
                return editor;

        messages->runDispatchLoopUntil (20);
    }
    while (juce::Time::getMillisecondCounterHiRes() < deadline);

    return nullptr;
}
} // namespace

TEST_CASE ("parsePersistencePayload accepts v1 JSON", "[plugin][persistence]")
{
    const std::string json = R"({"v":1,"stepCount":8,"channelCount":2})";
    const auto parsed = parsePersistencePayload (json);

    REQUIRE (parsed.has_value());
    REQUIRE ((*parsed)["v"] == 1);
    REQUIRE ((*parsed)["stepCount"] == 8);
}

TEST_CASE ("parsePersistencePayload rejects M4L pattern wrapper", "[plugin][persistence]")
{
    const std::string wrapped =
        R"({"ksh_pattern_data":[{"v":1,"stepCount":8,"channelCount":2,"refreshSteps":4,"generationMode":"static","staticSource":0,"rate":"16n","tempo":120,"swing":0,"velocityHumanize":0,"timingHumanize":0,"deviceActive":1,"channels":[["Kick",36,-1,16,"normal"],["Snare",38,-1,16,"normal"]],"sourceChannelMutes":[[0,0],[0,0],[0,0],[0,0]],"cells":[]}]})";

    const auto parsed = parsePersistencePayload (wrapped);

    REQUIRE_FALSE (parsed.has_value());
}

TEST_CASE ("parsePersistencePayload rejects chunked M4L atoms", "[plugin][persistence]")
{
    const std::string payload =
        R"({"v":1,"stepCount":8,"channelCount":2,"refreshSteps":4,"generationMode":"static","staticSource":0,"rate":"16n","tempo":120,"swing":0,"velocityHumanize":0,"timingHumanize":0,"deviceActive":1,"channels":[["Kick",36,-1,16,"normal"]],"sourceChannelMutes":[[0],[0],[0],[0]],"cells":[]})";
    const nlohmann::json atoms = nlohmann::json::array ({
        "ksh_json_chunks_v1",
        juce::URL::addEscapeChars (payload, true).toStdString()
    });
    const auto parsed = parsePersistencePayload (atoms.dump());

    REQUIRE_FALSE (parsed.has_value());
}

TEST_CASE ("plugin state roundtrips through getStateInformation", "[plugin][persistence]")
{
    PluginProcessor original;
    configureSnarePattern (original);

    const auto saved = getPluginState (original);

    PluginProcessor restored;
    setPluginState (restored, saved);

    const auto engine = restored.engineStateSnapshot();
    REQUIRE (engine.stepCount == 16);
    REQUIRE (engine.channelCount == Constants::maxChannels);
    REQUIRE (engine.channels[1].note == 38);
    REQUIRE (engine.sources[0][1][4].enabled);
    REQUIRE (engine.sources[0][1][4].velocity == 90);
    CHECK (engine.channels[15].note == Constants::defaultChannelNotes[15]);
    CHECK_FALSE (engine.sources[0][15][4].enabled);
}

TEST_CASE ("Legacy scale lock does not override project or starter track assignments", "[plugin][persistence][scale]")
{
    auto current = std::make_unique<PluginProcessor>();
    auto incoming = std::make_unique<PluginProcessor>();
    REQUIRE (current->dispatchUiEngineCommand ("channel_note", { 1, 63 }));
    REQUIRE (current->dispatchUiEngineCommand ("channel_cc", { 16, 1, 127, 16 }));
    REQUIRE (incoming->dispatchUiEngineCommand ("channel_note", { 1, 29 }));
    REQUIRE (incoming->dispatchUiEngineCommand ("channel_cc", { 2, 1, 0, 3 }));
    REQUIRE (incoming->dispatchUiEngineCommand ("channel_label", { 1, "Incoming" }));
    REQUIRE (incoming->dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 84 }));
    const auto original = readScale (*current);
    const auto incomingScale = readScale (*incoming);
    REQUIRE (original[15].controller);
    REQUIRE (incomingScale[1].controller);
    const auto project = incoming->enginePersistenceState().dump();

    auto legacy = current->enginePersistenceState();
    legacy["scaleLocked"] = true;
    setPluginStateText (*current, legacy.dump());
    CHECK (readScale (*current) == original);
    CHECK_FALSE (getPluginState (*current).toString().contains ("scaleLocked"));
    const bool imported = GENERATE (false, true);
    REQUIRE (current->loadStateFromData (project.data(), static_cast<int> (project.size()), imported));
    const auto loaded = current->enginePlaybackSnapshot();
    CHECK (captureScale (loaded.channels) == incomingScale);
    CHECK (loaded.channels[0].label == "Incoming");
    CHECK (loaded.sources[0][0][0].enabled);

    setPluginStateText (*current, legacy.dump());
    current->resetProject();
    incoming->resetProject();
    CHECK (readScale (*current) == readScale (*incoming));
}

TEST_CASE ("User scale presets round-trip independently of project data", "[plugin][persistence][scale]")
{
    const juce::TemporaryFile temporaryFolder ("-scales");
    const auto folder = temporaryFolder.getFile();
    const juce::ScopeGuard cleanup { [&] { folder.deleteRecursively(); } };
    const ScalePresetLibrary library (folder);
    auto storage = std::make_unique<PluginProcessor>();
    auto& processor = *storage;
    REQUIRE (processor.dispatchUiEngineCommand ("channel_note", { 2, 0 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_note", { 16, 127 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 4, 1, 127, 16 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 5, 0, 0, 1 }));
    const auto saved = readScale (processor);
    REQUIRE (saved[3].controller);
    REQUIRE (library.saveAs ("Mixed outputs", saved).wasOk());
    REQUIRE (library.files().size() == 1);

    auto read = saved;
    read[0].note = 77;
    CHECK (library.saveAs ("Mixed outputs", read).failed());
    CHECK (library.saveAs ("../other", read).failed());
    REQUIRE (library.open (library.files().getFirst(), read).wasOk());
    CHECK (read == saved);
    REQUIRE (processor.dispatchUiEngineCommand ("channel_note", { 2, 64 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 4, 0, 3, 7 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_label", { 4, "Filter" }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 4, 1, 1, 81 }));
    REQUIRE (processor.dispatchUiEngineCommand ("scale_mapping", scaleTracksToJson (read)));
    {
        const auto loaded = processor.enginePlaybackSnapshot();
        CHECK (captureScale (loaded.channels) == saved);
        CHECK (loaded.channels[3].label == "Filter");
        CHECK (loaded.sources[0][3][0].enabled);
    }

    auto corrupt = scaleTracksToJson (saved);
    corrupt.back()[3] = 17;
    CHECK_FALSE (processor.dispatchUiEngineCommand ("scale_mapping", corrupt));
    CHECK (readScale (processor) == saved);
    const auto damaged = folder.getChildFile ("Damaged.kshscale");
    REQUIRE (damaged.replaceWithText (nlohmann::json { { "format", "ksh-scale" }, { "v", 1 }, { "rows", corrupt } }.dump()));
    CHECK (library.open (damaged, read).failed());
    CHECK (read == saved);
}

TEST_CASE ("Color presets round-trip global settings and all sixteen track colors", "[plugin][persistence][colors]")
{
    const juce::TemporaryFile temporaryFolder ("-colors");
    const auto folder = temporaryFolder.getFile();
    const juce::ScopeGuard cleanup { [&] { folder.deleteRecursively(); } };
    const ColorPresetLibrary library (folder);
    ColorPreset saved;
    saved.blue = false;
    saved.accents[0] = juce::Colour (0xffbc4759u);
    saved.backgroundBrightness = -23;
    saved.backgroundTint = 19;
    saved.textBrightness = -15;
    for (size_t track = 0; track < saved.tracks.size(); ++track)
        saved.tracks[track] = juce::Colour (0xff401280u + static_cast<juce::uint32> (track * 0x080402u));
    REQUIRE (library.saveAs ("After Hours", saved).wasOk());
    REQUIRE (library.files().size() == 1);

    auto loaded = saved;
    loaded.tracks.back() = juce::Colours::black;
    CHECK (library.saveAs ("After Hours", loaded).failed());
    CHECK (library.saveAs ("../escape", loaded).failed());
    const auto preset = library.files().getFirst();
    REQUIRE (library.open (preset, loaded).wasOk());
    CHECK (loaded == saved);

    auto damaged = nlohmann::json::parse (preset.loadFileAsString().toStdString());
    damaged["tracks"].erase (damaged["tracks"].size() - 1);
    REQUIRE (preset.replaceWithText (damaged.dump()));
    CHECK (library.open (preset, loaded).failed());
    CHECK (loaded == saved);
}

TEST_CASE ("Factory scales keep octave voicing and skip CC tracks", "[plugin][scale]")
{
    const ScalePitches major { 0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19, 21, 23, 24, 26 };
    ScaleMapping original;
    for (size_t i = 0; i < original.size(); ++i)
        original[i] = { Constants::defaultChannelNotes[i] + 72, false, 1, 1 };
    original[2] = { 38, true, 91, 11 };

    const auto shifted = applyFactoryScale (original, major, false, Constants::maxChannels);
    for (size_t i = 0; i < shifted.size(); ++i)
        CHECK (shifted[i].note == (i == 2 ? original[i].note : 96 + major[i]));
    CHECK (shifted[2] == original[2]);

    const ScalePitches ruismaker { 49, 51, 54, 56, 58, 61, 63, 66, -1, -1, -1, -1, -1, -1, -1, -1 };
    const auto fixed = applyFactoryScale (original, ruismaker, true, Constants::maxChannels);
    for (size_t i = 0; i < fixed.size(); ++i)
        CHECK (fixed[i].note == (i == 2 || i >= 8 ? original[i].note : ruismaker[i]));
    CHECK (fixed[2] == original[2]);
}

TEST_CASE ("Replacing a clean DAW project leaves all patterns recoverable", "[plugin][persistence][project-recovery]")
{
    auto originalStorage = std::make_unique<PluginProcessor>();
    auto& original = *originalStorage;
    original.setProjectMetadata ("DAW project", "All patterns", {}, {});
    for (int pattern = 1; pattern <= Constants::sourceCount; ++pattern)
        REQUIRE (original.dispatchUiEngineCommand ("cell", { pattern, 1, pattern, 1, 60 + pattern }));

    const juce::TemporaryFile temporaryFolder ("-projects");
    const auto folder = temporaryFolder.getFile();
    REQUIRE (folder.createDirectory().wasOk());
    const auto firstFile = folder.getChildFile ("01.kshproject");
    const auto secondFile = folder.getChildFile ("02.kshproject");
    REQUIRE (firstFile.replaceWithText (original.enginePersistenceState().dump()));
    auto replacementStorage = std::make_unique<PluginProcessor>();
    auto& replacement = *replacementStorage;
    replacement.setProjectMetadata ("Replacement", {}, {}, {});
    REQUIRE (secondFile.replaceWithText (replacement.enginePersistenceState().dump()));

    PluginProcessor processor;
    setPluginState (processor, getPluginState (original));
    REQUIRE_FALSE (processor.isDocumentModified());
    REQUIRE_FALSE (processor.canRestorePreviousProject());
    {
        PluginEditor editor (processor);
        auto& view = PluginEditorTestPeer::view (editor);
        SECTION ("New") { view.projectAction (0); }
        SECTION ("Next project")
        {
            processor.setProjectFile (firstFile);
            view.projectAction (4);
        }
        SECTION ("File drop") { editor.filesDropped ({ secondFile.getFullPathName() }, 100, 100); }
    }
    CHECK (processor.getProjectName() != "DAW project");
    REQUIRE (processor.canRestorePreviousProject());

    // A failed open must leave the last successful replacement recoverable.
    const std::string badProject = R"({"v":1,"channelCount":0,"channels":[]})";
    REQUIRE_FALSE (processor.loadStateFromData (badProject.data(), static_cast<int> (badProject.size())));
    PluginEditor reopened (processor);
    auto& view = PluginEditorTestPeer::view (reopened);
    view.projectAction (5);
    ksh::ui::ProjectBrowser* browser = nullptr;
    for (auto* child : view.getChildren())
        if (auto* candidate = dynamic_cast<ksh::ui::ProjectBrowser*> (child); candidate && candidate->isVisible())
            browser = candidate;
    REQUIRE (browser != nullptr);
    for (auto* component : browser->getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*> (component))
            CHECK (button->getButtonText() != "RESTORE PREVIOUS");
    browser->dismiss();
    REQUIRE (processor.restorePreviousProject());
    REQUIRE_FALSE (processor.canRestorePreviousProject());
    CHECK (processor.getProjectName() == "DAW project");
    CHECK (processor.getProjectDescription() == "All patterns");
    CHECK (processor.getProjectFile() == juce::File());
    CHECK (processor.isDocumentModified());
    const auto restored = processor.engineStateSnapshot();
    for (size_t pattern = 0; pattern < Constants::sourceCount; ++pattern)
    {
        CHECK (restored.sources[pattern][0][pattern].enabled);
        CHECK (restored.sources[pattern][0][pattern].velocity == 61 + static_cast<int> (pattern));
    }
    CHECK (folder.deleteRecursively());
}

TEST_CASE ("Unsupported host project versions are saved byte for byte until replaced", "[plugin][persistence]")
{
    auto future = GENERATE (std::string (" \n{\"v\":2, \"future\":true}\n"), std::string (R"({"v":4294967297})"));
    PluginProcessor processor;
    configureSnarePattern (processor);
    const auto supported = getPluginState (processor);
    setPluginStateText (processor, future);
    REQUIRE (processor.hasUnsupportedProjectVersion());
    CHECK (getPluginState (processor) == juce::MemoryBlock (future.data(), future.size()));

    const std::string invalid = "truncated state";
    setPluginStateText (processor, invalid);
    REQUIRE_FALSE (processor.loadStateFromData (future.data(), static_cast<int> (future.size())));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 93 }));
    CHECK (getPluginState (processor) == juce::MemoryBlock (future.data(), future.size()));

    SECTION ("The user chooses New") { processor.resetProject(); }
    SECTION ("The user opens a supported file")
    {
        REQUIRE (processor.loadStateFromData (supported.getData(), static_cast<int> (supported.getSize())));
    }
    SECTION ("The host restores a supported project") { setPluginState (processor, supported); }
    CHECK_FALSE (processor.hasUnsupportedProjectVersion());
    const auto saved = getPluginState (processor);
    CHECK (parsePersistencePayload ({ static_cast<const char*> (saved.getData()), saved.getSize() }).has_value());
}

TEST_CASE ("Rejected host states survive saves verbatim without replacing the working pattern", "[plugin][persistence][session]")
{
    PluginProcessor processor;
    configureSnarePattern (processor);
    const auto supported = getPluginState (processor);
    auto payload = processor.enginePersistenceState();
    std::string rejected;
    SECTION ("Bad JSON including embedded zero bytes") { rejected = std::string ("bad\0state", 9); }
    SECTION ("Invalid recording offset") { payload["patternRecordOffsetMs"] = 101; }
    SECTION ("Invalid recording strength") { payload["patternRecordQuantizeStrength"] = "broken"; }
    SECTION ("Engine validation failed") { payload["cells"] = nlohmann::json::object(); }
    SECTION ("Unknown patch shape") { payload["melodic"] = { { "enabled", true }, { "patch", { 1, 2, 3 } } }; }
    if (rejected.empty()) rejected = "  " + payload.dump() + "\n";
    REQUIRE_FALSE (processor.loadStateFromData (rejected.data(), static_cast<int> (rejected.size())));
    CHECK_FALSE (processor.hasRejectedHostState());
    CHECK (getPluginState (processor) == supported);
    setPluginStateText (processor, rejected);
    CHECK (processor.hostStateError() == PluginProcessor::HostStateError::invalidData);
    CHECK (processor.engineStateSnapshot().sources[0][1][4].enabled);
    const juce::MemoryBlock original (rejected.data(), rejected.size());
    CHECK (getPluginState (processor) == original);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 93 }));
    CHECK (getPluginState (processor) == original);
    setPluginState (processor, supported);
    CHECK_FALSE (processor.hasRejectedHostState());
    CHECK_FALSE (processor.engineStateSnapshot().sources[0][0][0].enabled);
    setPluginStateText (processor, rejected);
    processor.resetProject();
    CHECK_FALSE (processor.hasRejectedHostState());
    CHECK (getPluginState (processor) != original);
}

TEST_CASE ("Solo survives editor recreation without entering the project or host state", "[plugin][persistence][solo]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("source_channel_mute", { 1, 1, true }));
    processor.markDocumentClean();
    const auto project = processor.enginePersistenceState();
    const auto session = getPluginState (processor);
    {
        ui::EditorController controller (processor);
        controller.toggleSolo (0);
        controller.toggleSolo (2, true);
        CHECK (controller.trackMix().muted[0]);
        CHECK_FALSE (controller.state.playback.sourceChannelMutes[0][0]);
        CHECK (controller.state.playback.sourceChannelMutes[0][1]);
        CHECK_FALSE (controller.state.playback.sourceChannelMutes[0][2]);
        CHECK (processor.enginePersistenceState() == project);
        CHECK (getPluginState (processor) == session);
        controller.undo();
        CHECK (controller.soloedChannels().count() == 1);
        controller.redo();
        CHECK (controller.soloedChannels().count() == 2);
        CHECK_FALSE (processor.isDocumentModified());
    }
    CHECK (getPluginState (processor) == session);
    ui::EditorController reopened (processor);
    REQUIRE (reopened.soloedChannels().count() == 2);
    CHECK (processor.enginePlaybackSnapshot().sourceChannelMutes[0][1]);
    REQUIRE (reopened.exitSolo());
    CHECK (reopened.state.playback.sourceChannelMutes[0][0]);
    CHECK_FALSE (reopened.state.playback.sourceChannelMutes[0][1]);
    CHECK (processor.enginePersistenceState() == project);
    reopened.toggleSolo (1);
    reopened.toggleMute (2);
    CHECK (processor.engineStateSnapshot().sourceChannelMutes[0][2]);
    CHECK (reopened.soloedChannels()[1]);
    setPluginState (processor, session);
    reopened.refresh();
    CHECK (reopened.soloedChannels().none());
    CHECK (reopened.state.playback.sourceChannelMutes[0][0]);
    CHECK_FALSE (reopened.state.playback.sourceChannelMutes[0][2]);
}

TEST_CASE ("Closing the editor preserves live mutes and a page loop until the project changes", "[plugin][session][mute-mode]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("steps", { 64 }));
    const auto saved = getPluginState (processor);
    const PlaybackPageLoop loop { 0, 16, 16 };
    processor.setPlaybackPageLoop (loop);
    {
        ui::NativeEditor editor (processor);
        CHECK (editor.layout.firstStep == 16);
        CHECK (editor.layout.visibleSteps() == 16);
    }
    CHECK (processor.getPlaybackPageLoop() == loop);
    {
        ui::EditorController controller (processor);
        ui::PatternGrid grid (controller);
        grid.setMuteMode (true);
        PerformanceTrackMix live;
        live.solo.set (2);
        grid.setModuleMix (live);
    }
    CHECK (processor.getPlaybackPageLoop() == loop);
    CHECK (getPluginState (processor) == saved);
    {
        ui::EditorController controller (processor);
        ui::PatternGrid grid (controller);
        CHECK (grid.isMuteMode());
        CHECK (grid.moduleMix().solo[2]);
    }
    setPluginState (processor, saved);
    ui::EditorController controller (processor);
    ui::PatternGrid grid (controller);
    CHECK_FALSE (grid.isMuteMode());
    CHECK (processor.getPlaybackPageLoop() == PlaybackPageLoop {});
}

TEST_CASE ("restored plugin emits MIDI from saved pattern", "[plugin][persistence]")
{
    PluginProcessor original;
    configureSnarePattern (original);

    const auto saved = getPluginState (original);

    PluginProcessor restored;
    setPluginState (restored, saved);

    MidiPlaybackRunner runner;
    runner.prepare (44100.0);

    const auto snapshot = restored.enginePlaybackSnapshot();
    const auto blockStartBeat = 4.0 * snapshot.beatsPerStep;
    juce::MidiBuffer midi;
    [[maybe_unused]] const auto result = runner.processBlock (snapshot, blockStartBeat, 120.0, true, 512, midi);

    REQUIRE (countNoteOns (midi) == 1);
    REQUIRE (containsNoteOn (midi, 38));
}

TEST_CASE ("plugin state restore works off the message thread", "[plugin][persistence]")
{
    PluginProcessor original;
    configureSnarePattern (original);

    const auto saved = getPluginState (original);

    PluginProcessor restored;
    juce::MemoryBlock restoredState;
    std::exception_ptr error;

    std::thread worker ([&]
    {
        try
        {
            setPluginState (restored, saved);
            restored.getStateInformation (restoredState);
        }
        catch (...)
        {
            error = std::current_exception();
        }
    });

    worker.join();

    if (error != nullptr)
        std::rethrow_exception (error);

    REQUIRE (restoredState.getSize() > 0);
    const auto engine = restored.engineStateSnapshot();
    REQUIRE (engine.channelCount == Constants::maxChannels);
    REQUIRE (engine.sources[0][1][4].enabled);
}

TEST_CASE ("plugin state save flushes pending host macro parameter changes", "[plugin][persistence]")
{
    PluginProcessor plugin;
    auto* swing = plugin.getValueTreeState().getParameter ("swing");

    REQUIRE (swing != nullptr);

    swing->setValueNotifyingHost (swing->convertTo0to1 (64.0f));

    const auto saved = getPluginState (plugin);
    const auto parsed = nlohmann::json::parse (
        std::string_view (static_cast<const char*> (saved.getData()), saved.getSize()));

    REQUIRE (parsed["swing"] == 64);
}

TEST_CASE ("Pattern and track mute overrides roundtrip only in DAW state", "[plugin][persistence]")
{
    PluginProcessor plugin;
    REQUIRE (plugin.dispatchUiEngineCommand ("static_source", { 4 }));
    REQUIRE (plugin.dispatchUiEngineCommand ("source_channel_mute", { 4, 2, 1 }));
    plugin.markDocumentClean();
    const auto project = plugin.enginePersistenceState();

    auto* pattern = plugin.getValueTreeState().getParameter ("pattern");
    auto* mute = plugin.getValueTreeState().getParameter ("row_8_mute");
    REQUIRE (pattern != nullptr);
    REQUIRE (mute != nullptr);
    pattern->setValueNotifyingHost (pattern->convertTo0to1 (16.0f));
    mute->setValueNotifyingHost (1.0f);
    CHECK (plugin.enginePersistenceState() == project);
    CHECK_FALSE (plugin.isDocumentModified());
    const auto saved = getPluginState (plugin);

    PluginProcessor restored;
    setPluginState (restored, saved);
    auto* restoredPattern = restored.getValueTreeState().getParameter ("pattern");
    auto* restoredMute = restored.getValueTreeState().getParameter ("row_8_mute");
    REQUIRE (restoredPattern != nullptr);
    REQUIRE (restoredMute != nullptr);
    CHECK (restoredPattern->getText (restoredPattern->getValue(), 16) == "16");
    CHECK (restoredMute->getValue() == 1.0f);
    CHECK (restored.engineStateSnapshot().staticSource == 3);
    CHECK (restored.engineStateSnapshot().sourceChannelMutes[3][1]);

    const auto projectData = project.dump();
    const auto size = static_cast<int> (projectData.size());
    REQUIRE (restored.loadStateFromData (projectData.data(), size));
    CHECK (restoredMute->getValue() == 1.0f);
    restored.setStateInformation (projectData.data(), size);
    CHECK (restoredPattern->getText (restoredPattern->getValue(), 16) == "Manual");
    CHECK (restoredMute->getValue() == 0.0f);
}

TEST_CASE ("project metadata and editor state roundtrip through plugin state", "[plugin][persistence]")
{
    PluginProcessor original;
    configureSnarePattern (original);
    original.setProjectMetadata ("Pseudoflute",
                                 "External file test",
                                 "2026-07-08T10:00:00Z",
                                 "2026-07-08T11:00:00Z", "ofsound");

    const auto saved = getPluginState (original);
    const auto parsed = nlohmann::json::parse (
        std::string_view (static_cast<const char*> (saved.getData()), saved.getSize()));

    REQUIRE (parsed["projectName"] == "Pseudoflute");
    REQUIRE (parsed["projectDescription"] == "External file test");
    REQUIRE (parsed["projectAuthor"] == "ofsound");
    CHECK_FALSE (parsed.contains ("projectThemeMode"));
    CHECK_FALSE (parsed.contains ("patternViewScale"));
    CHECK_FALSE (parsed.contains ("standaloneTempo"));

    PluginProcessor restored;
    setPluginState (restored, saved);

    REQUIRE (restored.getProjectName() == "Pseudoflute");
    REQUIRE (restored.getProjectDescription() == "External file test");
    REQUIRE (restored.getProjectAuthor() == "ofsound");
    REQUIRE (restored.getProjectCreatedAt() == "2026-07-08T10:00:00Z");
    REQUIRE (restored.getProjectModifiedAt() == "2026-07-08T11:00:00Z");
    REQUIRE (restored.engineStateSnapshot().sources[0][1][4].enabled);
}

TEST_CASE ("Save updates the current project file and keeps author and created date", "[plugin][persistence]")
{
    PluginProcessor processor;
    processor.setProjectMetadata ("Night drive", "Notes", "2026-07-08T10:00:00Z", "2026-07-09T11:00:00Z", "ofsound");
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("ksh-save-current", ".kshproject");
    const auto data = getPluginState (processor);
    REQUIRE (file.replaceWithData (data.getData(), data.getSize()));
    auto editor = std::make_unique<PluginEditor> (processor);
    juce::String error;
    REQUIRE (PluginEditorTestPeer::load (*editor, file, error));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 77 }));
    bool completed = false;
    editor->saveProject ([&] (juce::var result)
    {
        completed = true;
        CHECK (static_cast<int> (result["success"]) == 1);
        CHECK (result["error"].toString().isEmpty());
    });
    CHECK (completed);
    editor.reset();
    PluginEditor reopened (processor);
    CHECK (reopened.getCurrentProjectFileName() == file.getFileName());
    const auto saved = nlohmann::json::parse (file.loadFileAsString().toStdString());
    CHECK (saved["projectAuthor"] == "ofsound");
    CHECK (saved["projectCreatedAt"] == "2026-07-08T10:00:00Z");
    CHECK (saved["projectModifiedAt"] != "2026-07-09T11:00:00Z");
    CHECK_FALSE (processor.isDocumentModified());
    PluginProcessor restored;
    setPluginStateText (restored, saved.dump());
    CHECK (restored.engineStateSnapshot().sources[0][0][0].velocity == 77);
    CHECK (restored.getProjectFile() == juce::File());
    processor.resetProject();
    CHECK (processor.getProjectFile() == juce::File());
    CHECK (file.deleteFile());
}

TEST_CASE ("Standalone keeps the save destination across restarts without adding it to project state", "[plugin][persistence]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("ksh-save-restart", ".kshproject");
    auto data = getPluginState (processor);
    REQUIRE (file.replaceWithData (data.getData(), data.getSize()));
    {
        PluginEditor editor (processor);
        juce::String error;
        REQUIRE (PluginEditorTestPeer::load (editor, file, error));
    }
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 63 }));
    juce::PropertySet settings;
    ksh::saveStandaloneProjectFile (processor, settings);
    data = getPluginState (processor);
    CHECK_FALSE (nlohmann::json::parse (std::string_view (static_cast<const char*> (data.getData()), data.getSize())).contains ("projectFile"));
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor restarted;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    setPluginState (restarted, data);
    ksh::restoreStandaloneProjectFile (restarted, settings);
    const auto restoredFile = restarted.getProjectFile();
    INFO ("Original: " << file.getFullPathName() << ", restored: " << restoredFile.getFullPathName());
    REQUIRE (restoredFile.existsAsFile());
    // Resolving a macOS bookmark can canonicalize an alias such as /var.
    const auto originalFileId = file.getFileIdentifier();
    REQUIRE (originalFileId != 0);
    REQUIRE (restoredFile.getFileIdentifier() == originalFileId);
    CHECK (restarted.isDocumentModified());
    {
        PluginEditor editor (restarted);
        bool completed = false;
        editor.saveProject ([&] (juce::var result)
        {
            completed = true;
            CHECK (static_cast<int> (result["success"]) == 1);
        });
        REQUIRE (completed);
    }
    CHECK_FALSE (restarted.isDocumentModified());
    const auto saved = nlohmann::json::parse (file.loadFileAsString().toStdString());
    CHECK_FALSE (saved.contains ("standaloneDocumentModified"));
    PluginProcessor loaded;
    setPluginState (loaded, data);
    CHECK_FALSE (loaded.isDocumentModified());
    setPluginStateText (loaded, saved.dump());
    CHECK (loaded.engineStateSnapshot().sources[0][0][0].velocity == 63);
    CHECK (loaded.getProjectFile() == juce::File());
    REQUIRE (file.deleteFile());
    ksh::restoreStandaloneProjectFile (restarted, settings);
    CHECK (restarted.getProjectFile() == juce::File());
    processor.resetProject();
    ksh::saveStandaloneProjectFile (processor, settings);
    CHECK (settings.getValue ("projectFile").isEmpty());
}

TEST_CASE ("Save As writes project details to nested folders from the project browser", "[plugin][persistence][project-browser]")
{
    using namespace ksh::ui;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("ksh-browser", {});
    const juce::ScopeGuard cleanup { [&] { root.deleteRecursively(); } };
    REQUIRE (root.createDirectory().wasOk());
    const auto original = root.getChildFile ("Original.kshproject");
    PluginProcessor processor;
    REQUIRE (original.replaceWithText (processor.enginePersistenceState().dump()));
    processor.setProjectFile (original);
    const auto previous = original.loadFileAsString();
    PluginEditor editor (processor);
    bool completed = false;
    editor.showSaveProjectDialog ({ "New title", "Original notes" }, [&] (juce::var result)
    {
        completed = static_cast<bool> (result["success"]);
    });
    auto& view = PluginEditorTestPeer::view (editor);
    ProjectBrowser* browser = nullptr;
    for (auto* child : view.getChildren())
        if (auto* projects = dynamic_cast<ProjectBrowser*> (child)) browser = projects;
    REQUIRE (browser != nullptr);
    REQUIRE (browser->isVisible());
    const auto button = [&] (const juce::String& label)
    {
        for (auto* child : browser->getChildren())
            if (auto* control = dynamic_cast<juce::TextButton*> (child); control != nullptr && (control->getButtonText() == label || control->getTitle() == label))
                return control;
        return static_cast<juce::TextButton*> (nullptr);
    };
    const auto field = [&] (const juce::String& title)
    {
        for (auto* child : browser->getChildren())
            if (auto* control = dynamic_cast<juce::TextEditor*> (child); control != nullptr && control->getTitle() == title)
                return control;
        return static_cast<juce::TextEditor*> (nullptr);
    };
    REQUIRE (button ("New Folder") != nullptr);
    REQUIRE (button ("CREATE") != nullptr);
    REQUIRE (field ("Folder name") != nullptr);
    for (const auto* folder : { "Sessions", "Live" })
    {
        button ("New Folder")->onClick();
        REQUIRE (field ("Folder name")->isVisible());
        field ("Folder name")->setText (folder);
        button ("CREATE")->onClick();
    }
    REQUIRE (field ("Project name") != nullptr);
    REQUIRE (field ("Project author") != nullptr);
    REQUIRE (field ("Project description") != nullptr);
    REQUIRE (button ("SAVE") != nullptr);
    field ("Project author")->setText ("ofsound");
    field ("Project description")->setText ("Saved from KSH");
    button ("SAVE")->onClick();
    CHECK (completed);
    CHECK_FALSE (browser->isVisible());
    const auto saved = root.getChildFile ("Sessions/Live/New title.kshproject");
    REQUIRE (saved.existsAsFile());
    CHECK (original.loadFileAsString() == previous);
    CHECK (processor.getProjectFile() == saved);
    CHECK (processor.getProjectName() == "New title");
    CHECK (processor.getProjectAuthor() == "ofsound");
    CHECK (processor.getProjectDescription() == "Saved from KSH");
    const auto payload = nlohmann::json::parse (saved.loadFileAsString().toStdString());
    CHECK (payload["projectName"] == "New title");
    CHECK (payload["projectAuthor"] == "ofsound");
    CHECK (payload["projectDescription"] == "Saved from KSH");

    auto other = payload;
    other["projectDescription"] = "Preview another project";
    REQUIRE (saved.getSiblingFile ("Other.kshproject").replaceWithText (other.dump()));
    view.projectAction (1);
    REQUIRE (browser->isVisible());
    view.controller.selectLatched = true;
    view.sync();
    for (auto* child : view.getChildren())
        if (child->getProperties().contains ("selectMode"))
        {
            const auto* front = view.getComponentAt (child->getBounds().getCentre());
            CHECK ((front == browser || browser->isParentOf (front)));
        }
    juce::ListBox* list = nullptr;
    for (auto* child : browser->getChildren())
    {
        if (auto* projectList = dynamic_cast<juce::ListBox*> (child)) list = projectList;
        if (auto* control = dynamic_cast<juce::TextEditor*> (child); control && control->getTitle().startsWith ("Project"))
            CHECK_FALSE (control->isVisible());
    }
    REQUIRE (list != nullptr);
    CHECK (list->getSelectedRow() == -1);
    list->selectRow (1);
    const auto* preview = waitForProjectPreview (*browser);
    REQUIRE (preview != nullptr);
    CHECK (preview->getText() == "Preview another project");
    CHECK (preview->getX() > list->getRight());
    CHECK (processor.getProjectFile() == saved);
    CHECK (button ("Current Project") == nullptr);
    CHECK (button ("SHOW IN FINDER") == nullptr);
    const auto* browseFiles = button ("Browse Files");
    REQUIRE (browseFiles != nullptr);
    CHECK (browseFiles->isVisible());
    CHECK (browseFiles->getBottom() <= list->getY());
    for (const auto* label : { "CANCEL", "OPEN", "DISCARD AND OPEN" })
        if (const auto* action = button (label); action && action->isVisible())
        {
            CHECK (static_cast<bool> (action->getProperties()["insetProjectArtwork"]));
            CHECK (action->getButtonText() == action->getButtonText().toUpperCase());
            const auto labelFont = font (projectActionLabelSize (action->getHeight()), true);
            CHECK (juce::GlyphArrangement::getStringWidth (labelFont, action->getButtonText())
                   <= footerArtworkBounds (action->getLocalBounds().toFloat()).getWidth());
        }
    const auto captureDir = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (captureDir.isNotEmpty())
    {
        const juce::File directory (captureDir);
        REQUIRE (directory.createDirectory().wasOk());
        auto imageFile = directory.getChildFile ("project-browser.png").createOutputStream();
        REQUIRE (imageFile != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (view.createComponentSnapshot (view.getLocalBounds()), *imageFile));
    }
}

TEST_CASE ("A dropped KSH project opens in place and protects unsaved edits", "[plugin][persistence][file-drop]")
{
    const juce::TemporaryFile temp (".kshproject");
    const auto file = temp.getFile();
    PluginProcessor processor;
    processor.setProjectMetadata ("Dropped project", "Notes from Finder", {}, {});
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 100 }));
    REQUIRE (file.replaceWithText (processor.enginePersistenceState().dump()));
    processor.resetProject();

    PluginEditor editor (processor);
    const juce::StringArray files { file.getFullPathName() };
    CHECK (editor.isInterestedInFileDrag (files));
    CHECK_FALSE (editor.isInterestedInFileDrag ({ files[0], files[0] }));
    editor.filesDropped (files, 100, 100);
    CHECK (processor.getProjectFile() == file);
    CHECK (processor.getProjectName() == "Dropped project");
    CHECK_FALSE (processor.isDocumentModified());

    auto& view = PluginEditorTestPeer::view (editor);
    const ksh::ui::Location savedStep { 0, 2 };
    CHECK (view.controller.cell (savedStep).enabled);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 0 }));
    view.controller.refresh();
    REQUIRE (processor.isDocumentModified());
    editor.filesDropped (files, 100, 100);
    CHECK_FALSE (view.controller.cell (savedStep).enabled);
    REQUIRE (view.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK (processor.isDocumentModified());

    editor.filesDropped (files, 100, 100);
    juce::TextButton* discard = nullptr;
    for (auto* child : view.getChildren())
        if (auto* dialog = dynamic_cast<ksh::ui::DiscardChanges*> (child); dialog && dialog->isVisible())
            for (auto* control : dialog->getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (control); button && button->getButtonText() == "DISCARD CHANGES")
                    discard = button;
    REQUIRE (discard != nullptr);
    discard->onClick();
    CHECK (view.controller.cell (savedStep).enabled);
    CHECK (processor.getProjectFile() == file);
    CHECK_FALSE (processor.isDocumentModified());
}

TEST_CASE ("Project browser breadcrumbs and history navigate folders and restore selection", "[plugin][persistence][project-browser]")
{
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("ksh-browser-navigation", {});
    const juce::ScopeGuard cleanup { [&] { root.deleteRecursively(); } };
    const auto sessions = root.getChildFile ("Sessions");
    const auto nested = sessions.getChildFile ("Live");
    REQUIRE (nested.createDirectory().wasOk());
    REQUIRE (sessions.getChildFile ("Studio").createDirectory().wasOk());
    for (const auto* name : { "Take 2.kshproject", "Take 10.kshproject" })
        REQUIRE (nested.getChildFile (name).create().wasOk());
    const auto deep = nested.getChildFile ("A long folder name/Another long folder name/Even deeper/Final folder");
    REQUIRE (deep.createDirectory().wasOk());

    juce::PropertiesFile preferences (root.getChildFile ("settings.xml"), {});
    PluginProcessor processor;
    ksh::ui::ProjectBrowser browser (preferences, processor);
    browser.setSize (814, 409);
    juce::File browsed;
    auto enumerate = [&] (const juce::File& folder)
    {
        browsed = folder;
        return folder.findChildFiles (juce::File::findFiles, false, "*.kshproject");
    };
    browser.open (root, {}, std::nullopt, enumerate, {}, {}, false, {}, nested);
    const auto button = [&] (const juce::String& title) -> juce::Button*
    {
        for (auto* child : browser.getChildren())
            if (auto* control = dynamic_cast<juce::Button*> (child); control != nullptr && control->getTitle() == title)
                return control;
        return nullptr;
    };
    juce::ListBox* list = nullptr;
    for (auto* child : browser.getChildren())
    {
        if (auto* candidate = dynamic_cast<juce::ListBox*> (child)) list = candidate;
    }
    REQUIRE (list != nullptr);
    REQUIRE (button ("Back") != nullptr);
    REQUIRE (button ("Forward") != nullptr);
    CHECK_FALSE (button ("Back")->isEnabled());
    CHECK_FALSE (button ("Forward")->isEnabled());

    list->selectRow (2);
    REQUIRE (button ("Sessions") != nullptr);
    REQUIRE (button ("Sessions")->isVisible());
    auto navigate = button ("Sessions")->onClick;
    navigate();
    CHECK (browsed == sessions);
    CHECK (list->getSelectedRow() == 0);
    CHECK (button ("Back")->isEnabled());
    button ("Back")->onClick();
    CHECK (browsed == nested);
    CHECK (list->getSelectedRow() == 2);
    CHECK (button ("Forward")->isEnabled());
    button ("Forward")->onClick();
    CHECK (browsed == sessions);
    REQUIRE (button ("Projects") != nullptr);
    REQUIRE (button ("Projects")->isVisible());
    CHECK (list->keyPressed (juce::KeyPress (juce::KeyPress::rightKey)));
    CHECK (browsed == nested);
    CHECK_FALSE (button ("Forward")->isEnabled());

    CHECK (list->getListBoxModel()->getNumRows() == 3);
    CHECK (list->getListBoxModel()->getNameForRow (1) == "Take 2");
    CHECK (list->getListBoxModel()->getNameForRow (2) == "Take 10");
    browser.dismiss();

    browser.open (root, {}, std::nullopt, enumerate, {}, {}, false, {}, deep);
    REQUIRE (button ("Parent folders") != nullptr);
    CHECK (button ("Parent folders")->isVisible());
    REQUIRE (button ("Final folder (current location)") != nullptr);
    CHECK (button ("Final folder (current location)")->isVisible());
    browser.dismiss();

    ksh::ui::ProjectBrowser::StorageLocations storage;
    storage.projectsName = "Documents / ofsound / KSH";
    storage.chooseCloudFolder = [] (auto) {};
    browser.open (root, {}, std::nullopt, enumerate, {}, {}, false, {}, root, storage);
    auto* localRoot = dynamic_cast<juce::TextButton*> (button ("Local Projects (current location)"));
    REQUIRE (localRoot != nullptr);
    CHECK (localRoot->isVisible());
    CHECK (localRoot->getDescription() == storage.projectsName);
    CHECK (localRoot->getTooltip().isEmpty());
    CHECK (localRoot->getWidth() > 160);
}

TEST_CASE ("The project browser remembers favorites and protects unsaved changes", "[plugin][persistence][project-browser]")
{
    using ksh::ui::ProjectBrowser;
    const bool compact = GENERATE (false, true);
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("ksh-favorites", {});
    const juce::ScopeGuard cleanup { [&] { root.deleteRecursively(); } };
    REQUIRE (root.getChildFile ("Sessions").createDirectory().wasOk());
    const auto project = root.getChildFile ("Sessions/Favorite.kshproject");
    REQUIRE (project.create().wasOk());
    const auto enumerate = [] (const juce::File& directory)
    {
        return directory.findChildFiles (juce::File::findFiles, false, "*.kshproject");
    };
    const auto findButton = [] (juce::Component& browser, const juce::String& label) -> juce::Button*
    {
        for (auto* child : browser.getChildren())
            if (auto* button = dynamic_cast<juce::Button*> (child); button != nullptr && button->getButtonText() == label)
                return button;
        return nullptr;
    };
    const auto settings = root.getChildFile ("settings.xml");
    juce::PropertiesFile::Options options;
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    PluginProcessor processor;
    {
        juce::PropertiesFile preferences (settings, options);
        ProjectBrowser browser (preferences, processor);
        browser.setSize (814, 409);
        browser.open (root, {}, std::nullopt, enumerate, {});
        auto* enter = findButton (browser, "OPEN");
        REQUIRE (enter != nullptr);
        enter->onClick();
        auto* favorite = findButton (browser, "Favorite project");
        REQUIRE (favorite != nullptr);
        REQUIRE (favorite->isVisible());
        REQUIRE (favorite->isEnabled());
        CHECK_FALSE (favorite->getToggleState());
        favorite->onClick();
        CHECK (favorite->getToggleState());
        favorite->onClick();
        CHECK_FALSE (favorite->getToggleState());
        favorite->onClick();
        CHECK (favorite->getToggleState());
    }
    juce::PropertiesFile preferences (settings, options);
    ProjectBrowser browser (preferences, processor);
    browser.setSize (compact ? 814 : 1200, compact ? 409 : 800);
    juce::File opened;
    browser.open (root, {}, std::nullopt, enumerate, [&] (const juce::File& file, const auto&, auto done)
    {
        opened = file;
        done ({});
    }, {}, true, [&] (const juce::File&, auto done)
    {
        done (ProjectBrowser::Details { "Favorite", {}, {}, {}, {} });
    });
    auto* favorites = findButton (browser, "Favorites");
    REQUIRE (favorites != nullptr);
    favorites->onClick();
    const auto* description = waitForProjectPreview (browser);
    juce::ListBox* list = nullptr;
    for (auto* child : browser.getChildren())
        if (auto* candidate = dynamic_cast<juce::ListBox*> (child))
            list = candidate;
    REQUIRE (description != nullptr);
    REQUIRE (list != nullptr);
    CHECK (description->getText() == "No description");
    CHECK (list->getBottom() - description->getBottom() >= 42);
    auto* open = findButton (browser, "OPEN");
    auto* cancel = findButton (browser, "CANCEL");
    REQUIRE (open != nullptr);
    REQUIRE (cancel != nullptr);
    REQUIRE (open->isEnabled());
    CHECK (open->getWidth() == cancel->getWidth());
    const auto openBounds = open->getBounds();
    open->onClick();
    CHECK (opened == juce::File());
    ksh::ui::DiscardChanges* dialog = nullptr;
    for (auto* child : browser.getChildren())
        if (auto* candidate = dynamic_cast<ksh::ui::DiscardChanges*> (child)) dialog = candidate;
    REQUIRE (dialog);
    REQUIRE (dialog->isVisible());
    CHECK (dialog->getBounds() == browser.getLocalBounds());
    CHECK (open->getButtonText() == "OPEN");
    CHECK (open->getBounds() == openBounds);
    CHECK (browser.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (dialog->isVisible());
    CHECK (browser.isVisible());
    CHECK (opened == juce::File());
    open->onClick();
    REQUIRE (dialog->isVisible());
    auto* discard = findButton (*dialog, "DISCARD AND OPEN");
    REQUIRE (discard);
    discard->onClick();
    CHECK (opened == project);
    CHECK_FALSE (browser.isVisible());
}

TEST_CASE ("Mobile keyboard keeps existing text controls clear at the host scale", "[keyboard]")
{
    PluginProcessor processor;
    PluginEditor editor (processor);
    juce::Component panel;
    juce::TextEditor field;
    editor.addAndMakeVisible (panel);
    panel.setBounds (0, 0, 800, 700);
    panel.setTransform (juce::AffineTransform::scale (0.75f).translated (14, 20));
    const auto original = panel.getTransform();
    panel.addAndMakeVisible (field);
    field.setBounds (200, 520, 180, 48);
    const juce::Rectangle<float> safe (14, 20, 600, 525);
    const auto place = [&] (juce::Rectangle<float> keys)
    {
        PluginEditorTestPeer::keyboard (editor, &field, safe, keys);
        const auto bounds = editor.getLocalArea (&field, field.getLocalBounds().toFloat());
        CHECK (safe.contains (bounds));
        CHECK_FALSE (keys.intersects (bounds));
        CHECK (bounds.getHeight() == 36.0f);
    };
    place ({ 14, 250, 600, 295 });
    const auto shifted = panel.getTransform();
    place ({ 14, 250, 600, 295 });
    CHECK (shifted == panel.getTransform());
    place ({ 350, 300, 220, 190 });
    CHECK (original == panel.getTransform());
    place ({ 125, 265, 240, 180 });
    place ({});
    CHECK (original == panel.getTransform());
}

TEST_CASE ("Mobile browser keeps metadata and actions available while typing", "[keyboard][project-browser]")
{
    using ksh::ui::ProjectBrowser;
    juce::TemporaryFile temporary (".settings");
    juce::PropertiesFile preferences (temporary.getFile(), juce::PropertiesFile::Options {});
    PluginProcessor processor;
    const bool presets = GENERATE (false, true);
    ProjectBrowser browser (preferences, processor, presets);
    const auto root = temporary.getFile().getParentDirectory();
    browser.setSize (430, 839);
    browser.open (root, {}, ProjectBrowser::Details { "Sequence", "Author", "Notes" }, {}, {});
    juce::TextEditor *name = nullptr, *author = nullptr, *description = nullptr, *folder = nullptr;
    juce::Button *done = nullptr, *save = nullptr, *add = nullptr, *create = nullptr;
    for (auto* child : browser.getChildren())
    {
        if (auto* field = dynamic_cast<juce::TextEditor*> (child); field && !field->isReadOnly())
        {
            if (field->getTitle() == "Folder name") folder = field;
            else if (field->getTitle().endsWith ("name")) name = field;
            else if (field->getTitle().endsWith ("author")) author = field;
            else if (field->getTitle().endsWith ("description")) description = field;
        }
        if (auto* button = dynamic_cast<juce::Button*> (child))
        {
            if (button->getButtonText() == "DONE") done = button;
            if (button->getButtonText() == "SAVE") save = button;
            if (button->getButtonText() == "New Folder") add = button;
            if (button->getButtonText() == "CREATE") create = button;
        }
    }
    REQUIRE ((name && author && description && folder));
    REQUIRE ((done && save && add && create));
    const auto check = [&] (int w, int h, juce::Rectangle<int> keys)
    {
        browser.portraitPhone = w < 500;
        browser.setSize (w, h);
        browser.resized();
        const auto original = description->getBounds();
        description->setHighlightedRegion ({ 1, 4 });
        for (auto* active : { name, author, description })
        {
            browser.setKeyboardArea (keys, active);
            for (auto* item : std::initializer_list<juce::Component*> { name, author, description, done, save })
            {
                CHECK (item->isVisible());
                CHECK (item->getHeight() >= 40);
                CHECK (browser.getLocalBounds().contains (item->getBounds()));
                CHECK_FALSE (keys.intersects (item->getBounds()));
            }
            CHECK_FALSE (description->getBounds().intersects (author->getBounds()));
            CHECK_FALSE (description->getBounds().intersects (done->getBounds()));
            CHECK (description->getHighlightedRegion() == juce::Range<int> (1, 4));
        }
        const auto dir = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
        if (!presets && dir.isNotEmpty())
        {
            const auto file = juce::File (dir).getChildFile ("keyboard-" + juce::String (w) + "-" + juce::String (keys.getX()) + ".png");
            juce::FileOutputStream output (file);
            REQUIRE (output.setPosition (0));
            REQUIRE (output.truncate().wasOk());
            REQUIRE (juce::PNGImageFormat().writeImageToStream (browser.createComponentSnapshot (browser.getLocalBounds()), output));
        }
        browser.setKeyboardArea ({}, nullptr);
        CHECK_FALSE (done->isVisible());
        CHECK (description->getBounds() == original);
        CHECK (description->getText() == "Notes");
    };
    check (430, 839, { 0, 552, 430, 287 });
    check (375, 647, { 0, 346, 375, 301 });
    check (814, 390, { 0, 106, 814, 284 });
    check (814, 390, { 0, 146, 814, 244 });
    check (1366, 900, { 0, 480, 1366, 420 });
    check (1366, 900, { 880, 430, 405, 350 });
    check (1366, 900, { 360, 0, 600, 425 });
    add->onClick();
    const juce::Rectangle<int> keys (0, 152, 1366, 748);
    browser.setKeyboardArea (keys, folder);
    CHECK_FALSE (keys.intersects (folder->getBounds()));
    CHECK (folder->getHeight() >= 40);
    CHECK (create->getWidth() >= 80);
    CHECK_FALSE (keys.intersects (create->getBounds()));
}

TEST_CASE ("The project browser supports Save As and Open through a cloud folder picker", "[plugin][persistence][project-browser]")
{
    using ksh::ui::ProjectBrowser;
    juce::TemporaryFile temporary (".settings");
    juce::PropertiesFile::Options options;
    juce::PropertiesFile preferences (temporary.getFile(), options);
    PluginProcessor processor;
    ProjectBrowser browser (preferences, processor);
    browser.setSize (814, 409);
    const auto root = temporary.getFile().getParentDirectory();
    const auto local = root.getNonexistentChildFile ("KSH Local", {});
    const auto cloud = root.getNonexistentChildFile ("KSH Cloud", {});

    std::function<void (juce::File)> chooseFolder;
    juce::File destination;
    ProjectBrowser::Details saved;
    browser.open (local, {}, ProjectBrowser::Details { "Sequence", "Author", "Notes" }, {},
        [&] (const juce::File& file, const ProjectBrowser::Details& details, auto done)
        {
            destination = file;
            saved = details;
            done ({});
        }, {}, false, {}, {}, { "Local projects", cloud, [&] (auto done) { chooseFolder = std::move (done); } });

    const auto button = [&] (const juce::String& label) -> juce::Button*
    {
        for (auto* child : browser.getChildren())
            if (auto* control = dynamic_cast<juce::TextButton*> (child); control != nullptr && control->getButtonText() == label)
                return control;
        return nullptr;
    };
    auto* cloudButton = button ("iCloud Drive");
    auto* save = button ("SAVE");
    REQUIRE (cloudButton != nullptr);
    REQUIRE (cloudButton->isVisible());
    REQUIRE (save != nullptr);
    cloudButton->onClick();
    REQUIRE (chooseFolder);
    CHECK_FALSE (save->isEnabled());
    chooseFolder ({});
    CHECK (save->isEnabled());
    CHECK (destination == juce::File());

    cloudButton->onClick();
    chooseFolder (cloud);
    REQUIRE (save->isEnabled());
    save->onClick();
    CHECK (destination == cloud.getChildFile ("Sequence.kshproject"));
    CHECK (saved.name == "Sequence");
    CHECK (saved.author == "Author");
    CHECK (saved.description == "Notes");
    CHECK_FALSE (browser.isVisible());

    const auto cloudProject = cloud.getChildFile ("Sequence.kshproject");
    juce::File opened;
    bool browsedExternal = false;
    browser.open (local, {}, std::nullopt, [&] (const juce::File& folder)
    {
        return folder == cloud ? juce::Array<juce::File> { cloudProject } : juce::Array<juce::File> {};
    }, [&] (const juce::File& file, const auto&, auto done)
    {
        opened = file;
        done ({});
    }, [&] { browsedExternal = true; }, false, {}, {}, { "Local projects", cloud, [&] (auto done) { chooseFolder = std::move (done); } });
    REQUIRE (cloudButton->isVisible());
    const auto* browseFiles = button ("Browse Files");
    const auto* favorites = button ("Favorites");
    REQUIRE (browseFiles != nullptr);
    REQUIRE (favorites != nullptr);
    CHECK (browseFiles->isVisible());
    CHECK (browseFiles->getY() == cloudButton->getY());
    CHECK (browseFiles->getX() > cloudButton->getRight());
    CHECK (favorites->getX() > browseFiles->getRight());
    SECTION ("Browse Files opens the external picker")
    {
        browseFiles->onClick();
        CHECK (browsedExternal);
        CHECK_FALSE (browser.isVisible());
    }
    SECTION ("iCloud Drive opens the in-app project list")
    {
        cloudButton->onClick();
        chooseFolder (cloud);
        auto* open = button ("OPEN");
        REQUIRE (open != nullptr);
        REQUIRE (open->isEnabled());
        open->onClick();
        CHECK (opened == cloudProject);
        CHECK_FALSE (browsedExternal);
    }
}

TEST_CASE ("Separate project libraries keep previous folders available for opening", "[plugin][persistence][project-browser]")
{
    using ksh::ui::ProjectBrowser;
    const juce::TemporaryFile temporary ("-project-libraries");
    const auto root = temporary.getFile();
    const juce::ScopeGuard cleanup { [&] { root.deleteRecursively(); } };
    const auto local = root.getChildFile ("Local/Projects");
    const auto cloud = root.getChildFile ("Cloud/Projects");
    for (const auto& projects : { local, cloud })
    {
        REQUIRE (projects.createDirectory().wasOk());
        REQUIRE (projects.getSiblingFile ("Scales").createDirectory().wasOk());
        REQUIRE (projects.getSiblingFile ("Previous.kshproject").create().wasOk());
    }

    juce::PropertiesFile preferences (root.getChildFile ("settings.xml"), {});
    PluginProcessor processor;
    ProjectBrowser browser (preferences, processor);
    browser.setSize (814, 409);
    const ProjectBrowser::StorageLocations storage { "On My iPad / KSH", cloud, {}, true };
    const auto button = [&] (const juce::String& title) -> juce::Button*
    {
        for (auto* child : browser.getChildren())
            if (auto* control = dynamic_cast<juce::Button*> (child); control != nullptr && control->getTitle() == title)
                return control;
        return nullptr;
    };
    juce::File browsed;
    const auto enumerate = [&] (const juce::File& folder)
    {
        browsed = folder;
        return folder.findChildFiles (juce::File::findFiles, false, "*.kshproject");
    };

    browser.open (local, {}, std::nullopt, enumerate, {}, {}, false, {}, {}, storage);
    CHECK (browsed == cloud);
    auto* cloudParent = button ("iCloud Drive");
    REQUIRE (cloudParent != nullptr);
    auto browseParent = cloudParent->onClick;
    browseParent();
    CHECK (browsed == cloud.getParentDirectory());
    for (auto* child : browser.getChildren())
        if (auto* list = dynamic_cast<juce::ListBox*> (child))
        {
            auto* model = list->getListBoxModel();
            REQUIRE (model->getNumRows() == 2);
            CHECK (model->getNameForRow (0) == "Projects");
            CHECK (model->getNameForRow (1) == "Previous");
        }
    browser.dismiss();

    browser.open (local, local.getSiblingFile ("Previous.kshproject"), ProjectBrowser::Details { "New project", {}, {} },
                  enumerate, {}, {}, false, {}, {}, storage);
    CHECK (browsed == local);
    REQUIRE (button ("Local Projects (current location)") != nullptr);
}

TEST_CASE ("Project arrows wrap within the current folder", "[plugin][persistence][project-browser]")
{
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("ksh-cycle-projects", {});
    const juce::ScopeGuard cleanup { [&] { root.deleteRecursively(); } };
    const auto folder = root.getChildFile ("Sessions");
    const auto nested = folder.getChildFile ("Archive");
    REQUIRE (nested.createDirectory().wasOk());
    const auto first = folder.getChildFile ("Take 2.kshproject");
    const auto second = folder.getChildFile ("Take 10.kshproject");
    PluginProcessor processor;
    const auto contents = processor.enginePersistenceState().dump();
    for (const auto& file : { first, second, nested.getChildFile ("Archived.kshproject"), root.getChildFile ("Other.kshproject") })
        REQUIRE (file.replaceWithText (contents));

    PluginEditor editor (processor);
    auto& view = PluginEditorTestPeer::view (editor);
    view.showProjectBrowser (root, {}, std::nullopt, {}, {});
    ksh::ui::ProjectBrowser* browser = nullptr;
    for (auto* child : view.getChildren())
        if (auto* candidate = dynamic_cast<ksh::ui::ProjectBrowser*> (child))
            browser = candidate;
    REQUIRE (browser != nullptr);
    juce::Button* browserOpen = nullptr;
    for (auto* child : browser->getChildren())
        if (auto* button = dynamic_cast<juce::Button*> (child); button != nullptr && button->getButtonText() == "OPEN")
            browserOpen = button;
    REQUIRE (browserOpen != nullptr);
    browserOpen->onClick();
    browser->dismiss();

    const auto clickArrow = [&] (const juce::String& tooltip)
    {
        for (auto* child : view.getChildren())
            if (auto* button = dynamic_cast<juce::Button*> (child); button != nullptr && button->getTooltip() == tooltip)
            {
                button->onClick();
                return;
            }
        FAIL ("Missing project navigation button: " << tooltip);
    };
    const juce::String next ("Next project in this folder"), previous ("Previous project in this folder");
    clickArrow (next);
    REQUIRE (processor.getProjectFile() == first);
    clickArrow (next);
    CHECK (processor.getProjectFile() == second);
    clickArrow (next);
    CHECK (processor.getProjectFile() == first);
    clickArrow (previous);
    CHECK (processor.getProjectFile() == second);
    REQUIRE (second.deleteFile());
    clickArrow (next);
    CHECK (processor.getProjectFile() == first);

    view.projectAction (0);
    REQUIRE (processor.getProjectFile() == juce::File());
    clickArrow (previous);
    CHECK (processor.getProjectFile() == first);
}

TEST_CASE ("project author survives metadata saves and resets for old or new projects", "[plugin][persistence]")
{
    PluginProcessor processor;
    processor.setProjectMetadata ("Title", "Notes", "created", "modified", "  ofsound  ");
    processor.setProjectMetadata ("Renamed", "Notes", "created", "saved");
    CHECK (processor.getProjectAuthor() == "ofsound");
    auto legacy = processor.enginePersistenceState();
    legacy.erase ("projectAuthor");
    setPluginStateText (processor, legacy.dump());
    CHECK (processor.getProjectAuthor().isEmpty());
    processor.setProjectMetadata ("Title", "Notes", "created", "modified", "ofsound");
    processor.resetProject();
    CHECK (processor.getProjectAuthor().isEmpty());
}

TEST_CASE ("projects saved with retired editor keys still load", "[plugin][persistence]")
{
    PluginProcessor source;
    configureSnarePattern (source);
    const auto saved = getPluginState (source);
    auto payload = nlohmann::json::parse (
        std::string_view (static_cast<const char*> (saved.getData()), saved.getSize()));
    payload["projectThemeMode"] = "sepia";
    payload["patternViewScale"] = 1.5;
    payload["standaloneTempo"] = 140.0;

    PluginProcessor restored;
    setPluginStateText (restored, payload.dump());
    const auto state = restored.engineStateSnapshot();
    CHECK (state.sources[0][1][4].enabled);
    CHECK (std::abs (state.tempo - source.engineStateSnapshot().tempo) < 0.001);
}

TEST_CASE ("resetProject restores default project-owned state", "[plugin][persistence]")
{
    PluginProcessor plugin;
    configureSnarePattern (plugin);
    plugin.setProjectMetadata ("Old Project", "Old description", "created", "modified");

    plugin.resetProject();

    const auto state = plugin.engineStateSnapshot();
    REQUIRE (plugin.getProjectName() == "Untitled Project");
    REQUIRE (plugin.getProjectDescription().isEmpty());
    REQUIRE (state.channelCount == ksh::Constants::defaultChannelCount);
    REQUIRE_FALSE (state.sources[0][0][0].enabled);
    REQUIRE_FALSE (state.sources[0][1][4].enabled);
}

TEST_CASE ("invalid plugin state is ignored", "[plugin][persistence]")
{
    PluginProcessor plugin;
    configureSnarePattern (plugin);

    setPluginStateText (plugin, "not json");
    REQUIRE (plugin.engineStateSnapshot().sources[0][1][4].enabled);

    setPluginStateText (plugin, R"({"v":1,"stepCount":8,"channelCount":2,"cells":})");
    REQUIRE (plugin.engineStateSnapshot().sources[0][1][4].enabled);
}

TEST_CASE ("structurally invalid cells cannot wipe the current pattern", "[plugin][persistence]")
{
    PluginProcessor plugin;
    configureSnarePattern (plugin);

    const auto saved = getPluginState (plugin);
    auto payload = nlohmann::json::parse (
        std::string_view (static_cast<const char*> (saved.getData()), saved.getSize()));

    payload["projectName"] = "Metadata that survived";
    payload["cells"] = nlohmann::json::object();
    setPluginStateText (plugin, payload.dump());

    const auto state = plugin.engineStateSnapshot();
    REQUIRE (state.sources[0][1][4].enabled);
    REQUIRE (state.sources[0][1][4].velocity == 90);
}

TEST_CASE ("iPhone balances its vertical margins inside the safe area", "[native-ui][iphone]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    PluginEditor editor (processor, true);
    editor.setSize (932, 430);
    auto* view = dynamic_cast<ksh::ui::NativeEditor*> (editor.getChildComponent (0));
    REQUIRE (view != nullptr);
    for (const auto available : { juce::Rectangle<float> (59.0f, 0.0f, 814.0f, 430.0f),
                                  juce::Rectangle<float> (59.0f, 0.0f, 814.0f, 409.0f),
                                  juce::Rectangle<float> (59.0f, 24.0f, 814.0f, 406.0f),
                                  juce::Rectangle<float> (101.0f, 0.0f, 730.0f, 430.0f) })
    {
        PluginEditorTestPeer::layoutMobileViewport (editor, available, true);
        REQUIRE (view->layout.compactOnPhone);
        const auto content = view->getLocalBounds().toFloat().transformedBy (view->getTransform());
        CHECK (available.withTrimmedTop (10.0f).expanded (0.01f).contains (content));
        const float bottomMargin = static_cast<float> (editor.getHeight()) - content.getBottom();
        CHECK (std::abs (content.getY() - bottomMargin) < 0.01f);
    }
}

TEST_CASE ("iPad standalone and AUv3 fit the safe area as their windows narrow", "[native-ui][ipad]")
{
    const bool standalone = GENERATE (true, false);
    juce::AudioProcessor::setTypeOfNextNewPlugin (standalone ? juce::AudioProcessor::wrapperType_Standalone
                                                            : juce::AudioProcessor::wrapperType_AudioUnitv3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::TemporaryFile preferences (".settings");
    PluginEditor editor (processor, standalone, std::make_shared<juce::PropertiesFile> (preferences.getFile(), juce::PropertiesFile::Options {}));
    auto& view = PluginEditorTestPeer::view (editor);
    view.layout.touchTracks = true;
    if (!standalone)
        editor.setResizable (true, false);
    processor.setProjectUiScalePercent (85);

    const auto checkViewport = [&] (juce::Rectangle<int> window, juce::BorderSize<int> insets, bool compact, const char* capture = nullptr)
    {
        editor.setBounds (window);
        const auto safe = insets.subtractedFrom (editor.getLocalBounds()).toFloat();
        PluginEditorTestPeer::layoutMobileViewport (editor, safe, false);
        CHECK (view.layout.compact == compact);
        CHECK (view.layout.phoneTrackControls == (compact && !standalone));
        const auto content = view.getLocalBounds().toFloat().transformedBy (view.getTransform());
        CHECK (safe.expanded (0.01f).contains (content));
        CHECK (std::abs (content.getCentreX() - safe.getCentreX()) < 0.01f);
        CHECK (std::abs (content.getCentreY() - safe.getCentreY()) < 0.01f);
        CHECK (processor.getProjectUiScalePercent() == 85);

        const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
        if (capture != nullptr && directory.isNotEmpty())
        {
            const juce::File root (directory);
            REQUIRE (root.createDirectory().wasOk());
            juce::TemporaryFile image (root.getChildFile (capture));
            {
                auto stream = image.getFile().createOutputStream();
                REQUIRE (stream != nullptr);
                REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), *stream));
            }
            REQUIRE (image.overwriteTargetFileWithTemporary());
        }
    };

    checkViewport ({ 0, 0, 1194, 834 }, { 24, 0, 20, 0 }, false, standalone ? "ipad-standalone-safe-area.png" : nullptr);
    checkViewport ({ 596, 0, 598, 834 }, { 24, 8, 20, 6 }, !standalone, standalone ? nullptr : "ipad-auv3-narrow-safe-area.png");
    checkViewport ({ 720, 25, 320, 690 }, { 30, 0, 34, 0 }, !standalone);
    checkViewport ({ 720, 25, 320, 690 }, { 45, 14, 20, 0 }, !standalone);
    checkViewport ({ 0, 0, 900, 450 }, { 0, 0, 0, 0 }, true);
    checkViewport ({ 0, 0, 900, 720 }, { 0, 0, 0, 0 }, false);
    if (!standalone)
    {
        view.samplePreferences().setValue ("alwaysShowPlugin", true);
        checkViewport ({ 0, 0, 1194, 834 }, { 24, 0, 20, 0 }, true, "ipad-auv3-pinned.png");
        view.samplePreferences().setValue ("alwaysShowPlugin", false);
        checkViewport ({ 0, 0, 1194, 834 }, { 24, 0, 20, 0 }, false);
    }
}

TEST_CASE ("DAW sessions remember editor zoom independently of project files", "[plugin][persistence]")
{
    PluginProcessor plugin;
    plugin.setProjectUiScalePercent (175);
    const auto saved = getPluginState (plugin);
    auto payload = nlohmann::json::parse (
        std::string_view (static_cast<const char*> (saved.getData()), saved.getSize()));
    REQUIRE (payload["editorZoomPercent"] == 175);
    REQUIRE_FALSE (payload.contains ("projectUiScalePercent"));
    CHECK_FALSE (plugin.enginePersistenceState().contains ("editorZoomPercent"));

    plugin.setProjectUiScalePercent (110);
    setPluginState (plugin, saved);
    CHECK (plugin.getProjectUiScalePercent() == 175);

    plugin.setProjectUiScalePercent (110);
    payload["projectUiScalePercent"] = 50;
    const auto project = payload.dump();
    REQUIRE (plugin.loadStateFromData (project.data(), static_cast<int> (project.size())));
    CHECK (plugin.getProjectUiScalePercent() == 110);

    plugin.resetProject();
    CHECK (plugin.getProjectUiScalePercent() == 110);

    payload.erase ("editorZoomPercent");
    setPluginStateText (plugin, payload.dump());
    CHECK (plugin.getUserUiScalePercent() == 0);
    CHECK (plugin.getProjectUiScalePercent() == 100);
}

TEST_CASE ("persistence keeps hidden channels and steps beyond the current lengths", "[plugin][persistence]")
{
    KickSnareHatEngine original;
    original.setStepCount (32);
    original.setChannelCount (4);
    original.setChannelLabel (3, "Hidden Perc");
    original.setChannelNote (3, 50);
    original.setCell (0, 3, 20, true, 77, 100, 1);
    original.setCell (0, 0, 24, true, 66, 100, 1);
    original.setSourceChannelMute (2, 3, true);
    original.setChannelCount (2);
    original.setStepCount (16);

    KickSnareHatEngine restored;
    REQUIRE (restored.deserializeForPersistence (original.serializeForPersistence()));

    REQUIRE (restored.getChannelCount() == 2);
    REQUIRE (restored.getStepCount() == 16);
    REQUIRE (restored.channelAt (3).label == "Hidden Perc");
    REQUIRE (restored.channelAt (3).note == 50);
    REQUIRE (restored.sourceCellAt (0, 3, 20).enabled);
    REQUIRE (restored.sourceCellAt (0, 3, 20).velocity == 77);
    REQUIRE (restored.sourceCellAt (0, 0, 24).velocity == 66);
    REQUIRE (restored.sourceChannelMutedAt (2, 3));
}

TEST_CASE ("persistence rejects v1 projects with missing or mistyped keys without changing anything", "[plugin][persistence]")
{
    KickSnareHatEngine engine;
    engine.setCell (0, 0, 0, true, 90, 100, 1);
    const auto before = engine.serializeForPersistence();

    for (const auto* key : { "stepCount", "channelCount", "refreshSteps", "staticSource", "rate", "swing",
                             "velocityHumanize", "timingHumanize", "deviceActive" })
    {
        CAPTURE (key);
        auto broken = before;
        broken.erase (key);
        REQUIRE_FALSE (engine.deserializeForPersistence (broken));
        REQUIRE (engine.serializeForPersistence() == before);
    }

    auto mistypedChannel = before;
    mistypedChannel["channels"][0][1] = "loud";
    REQUIRE_FALSE (engine.deserializeForPersistence (mistypedChannel));

    auto mistypedCell = before;
    mistypedCell["cells"][0][4] = "ninety";
    REQUIRE_FALSE (engine.deserializeForPersistence (mistypedCell));

    auto mistypedSettings = before;
    mistypedSettings["sourceSettings"][0][1] = 16;
    REQUIRE_FALSE (engine.deserializeForPersistence (mistypedSettings));

    REQUIRE (engine.serializeForPersistence() == before);
}

TEST_CASE ("loading a project resets channel data the file does not mention", "[plugin][persistence]")
{
    KickSnareHatEngine engine;
    engine.setChannelCount (8);
    engine.setChannelLabel (6, "Old Tom");
    engine.setChannelNote (6, 70);
    engine.setChannelLock (6, 3);

    // Older files only stored the visible tracks.
    auto legacy = KickSnareHatEngine {}.serializeForPersistence();
    legacy["channelCount"] = 2;
    legacy["channels"] = nlohmann::json::array ({ legacy["channels"][0], legacy["channels"][1] });
    REQUIRE (engine.deserializeForPersistence (legacy));

    const KickSnareHatEngine defaults;
    REQUIRE (engine.channelAt (6).label == defaults.channelAt (6).label);
    REQUIRE (engine.channelAt (6).note == defaults.channelAt (6).note);
    REQUIRE (engine.channelAt (6).lock == defaults.channelAt (6).lock);
}

TEST_CASE ("undo-style restores keep the generated pattern instead of re-rolling it", "[plugin][persistence][generation]")
{
    double randomValue = 0.0;
    EngineCallbacks callbacks;
    callbacks.rng = [&randomValue]
    {
        randomValue = std::fmod (randomValue + 0.37, 1.0);
        return randomValue;
    };

    KickSnareHatEngine engine { callbacks };
    engine.setStepCount (8);
    engine.setChannelCount (2);
    engine.setGenerationMode (GenerationMode::perChannel);

    for (int source = 0; source < 4; ++source)
        for (int channel = 0; channel < 2; ++channel)
            engine.setCell (source, channel, 0, true, 50 + source, 100, 1);

    engine.generateWindow (0, 8, false);

    const auto generatedSources = [&engine]
    {
        std::vector<int> sources;
        for (int channel = 0; channel < 2; ++channel)
            for (int step = 0; step < 8; ++step)
                sources.push_back (engine.generatedCellAt (channel, step).source);
        return sources;
    };

    const auto before = generatedSources();
    const auto version = engine.generationVersion();
    const auto state = engine.serializeForPersistence();

    REQUIRE (engine.deserializeForPersistence (state, true));
    REQUIRE (generatedSources() == before);
    REQUIRE (engine.generationVersion() == version);

    REQUIRE (engine.deserializeForPersistence (state));
    REQUIRE (engine.generationVersion() != version);
}

TEST_CASE ("Recording quantization and calibration persist with strict optional defaults", "[plugin][persistence][record-timing]")
{
    PluginProcessor plugin;
    CHECK (plugin.isPatternRecordingQuantized());
    CHECK (plugin.getPatternRecordingOffsetMs() == 0);
    plugin.setPatternRecordingQuantizeStrength (50);
    plugin.setPatternRecordingOffsetMs (-15);
    const auto state = plugin.enginePersistenceState();
    auto payload = state.dump();
    PluginProcessor restored;
    REQUIRE (restored.loadStateFromData (payload.data(), static_cast<int> (payload.size())));
    CHECK (restored.getPatternRecordingQuantizeStrength() == 50);
    CHECK (restored.getPatternRecordingOffsetMs() == -15);
    CHECK_FALSE (restored.isPatternRecordingQuantized());
    for (const auto& bad : { nlohmann::json ("off"), nlohmann::json (50.5), nlohmann::json (-1), nlohmann::json (101) })
    {
        auto invalid = state;
        invalid["patternRecordQuantizeStrength"] = bad;
        payload = invalid.dump();
        CHECK_FALSE (restored.loadStateFromData (payload.data(), static_cast<int> (payload.size())));
        CHECK (restored.getPatternRecordingQuantizeStrength() == 50);
    }
    auto old = state;
    old.erase ("patternRecordQuantizeStrength");
    old.erase ("patternRecordOffsetMs");
    payload = old.dump();
    REQUIRE (restored.loadStateFromData (payload.data(), static_cast<int> (payload.size())));
    CHECK (restored.isPatternRecordingQuantized());
    CHECK (restored.getPatternRecordingOffsetMs() == 0);
    restored.setPatternRecordingQuantized (false);
    restored.setPatternRecordingOffsetMs (25);
    restored.resetProject();
    CHECK (restored.isPatternRecordingQuantized());
    CHECK (restored.getPatternRecordingOffsetMs() == 0);
}

TEST_CASE ("Rejected downloaded projects preserve the current save destination and edits", "[plugin][persistence]")
{
    PluginProcessor processor;
    const auto original = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("original.kshproject");
    const auto incoming = original.getSiblingFile ("downloaded.kshproject");
    processor.setProjectFile (original);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 77 }));
    PluginEditor editor (processor);
    const auto before = getPluginState (processor);
    const auto epoch = processor.getUiBridge().getDocumentEpoch();
    const auto invalid = GENERATE (std::string ("not a project"), std::string (R"({"v":1,"channelCount":0,"channels":[]})"));
    juce::String error;
    CHECK_FALSE (PluginEditorTestPeer::loadData (editor, incoming, juce::MemoryBlock (invalid.data(), invalid.size()), error));
    CHECK (error.isNotEmpty());
    CHECK (processor.getProjectFile() == original);
    CHECK (processor.getUiBridge().getDocumentEpoch() == epoch);
    CHECK (processor.isDocumentModified());
    CHECK (getPluginState (processor) == before);
}

TEST_CASE ("Save as default snapshots the project independently of its file and preserves recovery", "[template]")
{
    using ksh::ui::ProjectBrowser;
    juce::TemporaryFile settings (".settings");
    auto prefs = std::make_shared<juce::PropertiesFile> (settings.getFile(), juce::PropertiesFile::Options {});
    const auto file = ProjectBrowser::defaultFile (*prefs);
    PluginProcessor processor;
    PluginEditor editor (processor, true, prefs);
    processor.setProjectMetadata ("Original", "notes", {}, {}, "Author");
    processor.setPatternRecordingOffsetMs (18);
    ProjectBrowser browser (*prefs, processor);
    browser.setSize (430, 839);
    browser.open (settings.getFile().getParentDirectory(), {}, ProjectBrowser::Details { "Sequence", "Author", "Notes" }, {}, {});
    for (auto* child : browser.getChildren())
        if (child->getTitle() == "Save as default")
        {
            REQUIRE (child->isVisible());
            REQUIRE_FALSE (child->getBounds().isEmpty());
            dynamic_cast<juce::TextButton&> (*child).onClick();
        }
    REQUIRE (file.existsAsFile());
    browser.dismiss();
    CHECK (processor.getProjectName() == "Original");
    processor.setPatternRecordingOffsetMs (-12);
    editor.createNewProject ([] (juce::var result) { REQUIRE (static_cast<bool> (result["success"])); });
    CHECK (processor.getPatternRecordingOffsetMs() == 18);
    CHECK (processor.getProjectName() == "Untitled Project");
    CHECK (processor.getProjectFile() == juce::File());
    CHECK_FALSE (processor.isDocumentModified());
    REQUIRE (processor.restorePreviousProject());
    CHECK (processor.getPatternRecordingOffsetMs() == -12);
    CHECK (processor.getProjectName() == "Original");
    REQUIRE (file.replaceWithText ("bad template"));
    editor.createNewProject ([] (juce::var result) { REQUIRE_FALSE (static_cast<bool> (result["success"])); });
    CHECK (processor.getProjectName() == "Original");
    REQUIRE (file.deleteFile());
}

TEST_CASE ("Portrait rotates the live standalone editor without a document transition", "[native-ui][iphone][portrait]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::TemporaryFile settings (".settings");
    auto prefs = std::make_shared<juce::PropertiesFile> (settings.getFile(), juce::PropertiesFile::Options {});
    PluginEditor editor (processor, true, prefs);
    auto& host = PluginEditorTestPeer::view (editor);
    auto& controller = host.controller;
    const auto rotate = [&] (bool upright)
    {
        const auto area = upright ? juce::Rectangle<float> (0, 59, 430, 839) : juce::Rectangle<float> (59, 0, 814, 409);
        PluginEditorTestPeer::layoutMobileViewport (editor, area, true);
    };
    rotate (true);
    auto* portrait = editor.findChildWithID ("portrait");
    REQUIRE (portrait != nullptr);
    CHECK (portrait->isVisible());
    CHECK_FALSE (host.isVisible());
    CHECK (portrait->getBounds() == juce::Rectangle<int> (0, 59, 430, 839));
    const auto epoch = controller.state.documentEpoch;
    const auto event = [&] (float x, float y, int heldMs = 0, bool fineMode = false)
    {
        const auto time = juce::Time::getCurrentTime();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { x, y },
            juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | (fineMode ? juce::ModifierKeys::shiftModifier : 0)), 1, 0, 0, 0, 0, portrait, portrait,
            time, { x, y }, time - juce::RelativeTime::milliseconds (heldMs), 1, false);
    };
    const auto tap = [&] (float x, float y)
    {
        portrait->mouseDown (event (x, y));
        portrait->mouseUp (event (x, y));
    };
    const auto capture = [&] (const juce::String& name)
    {
        const auto image = portrait->createComponentSnapshot (portrait->getLocalBounds());
        REQUIRE (image.isValid());
        const auto dir = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
        if (dir.isEmpty()) return;
        juce::FileOutputStream output (juce::File (dir).getChildFile (name + ".png"));
        REQUIRE (output.openedOk());
        REQUIRE (output.setPosition (0));
        REQUIRE (output.truncate().wasOk());
        REQUIRE (juce::PNGImageFormat().writeImageToStream (image, output));
    };
    const auto openFirstDrum = [&]
    {
        tap (268, 806);
        tap (50, host.layout.reverseTracks ? 738.0f : 250.0f);
    };
    const auto tapPads = [&] { tap (55, 806); };
    const auto tapGrid = [&] { tap (160, 806); };
    SECTION ("Fresh portrait projects open on Pads with a shared kit selector")
    {
        REQUIRE (controller.state.playback.channels[7].sound.enabled);
        REQUIRE_FALSE (controller.state.playback.channels[8].sound.enabled);
        const auto kit = [&] { return controller.state.playback.channels[0].sound.factorySampleIndex() / TrackSound::kitSize; };
        REQUIRE (kit() == 0);
        tap (210, 698);
        tap (60, 120);
        CHECK (kit() == 0);
        tap (210, 698);
        tap (210, 394);
        CHECK (kit() == 1);
        controller.undo();
        CHECK (kit() == 0);
        tap (390, 698);
        CHECK (kit() == 1);
        openFirstDrum();
        tap (36, 750);
        CHECK (kit() == 0);
        tapGrid();
        editor.createNewProject ([] (juce::var result) { REQUIRE (static_cast<bool> (result["success"])); });
        tap (390, 698);
        CHECK (kit() == 1);
        CHECK (controller.state.playback.channels[7].sound.enabled);
        controller.undo();
        CHECK (kit() == 0);
        PluginEditorTestPeer::layoutMobileViewport (editor, { 0, 20, 375, 647 }, true);
        capture ("portrait-se-pads");
        tap (345, 523);
        CHECK (kit() == 1);
    }
    tapGrid();
    SECTION ("Rack sweeps apply immediately, retrace and undo as a single gesture")
    {
        host.layout.reverseTracks = false;
        tap (268, 806);
        const auto before = controller.trackMix();
        portrait->mouseDown (event (330, 280));
        CHECK (controller.trackMix().muted[0]);
        portrait->mouseDrag (event (388, 395));
        CHECK (controller.trackMix().muted.count() == 3);
        CHECK (controller.trackMix().solo.none());
        portrait->mouseDrag (event (330, 325));
        CHECK (controller.trackMix().muted.count() == 2);
        portrait->mouseUp (event (330, 325));
        controller.undo();
        CHECK (controller.trackMix() == before);
        portrait->mouseDown (event (390, 460));
        portrait->mouseDrag (event (390, 185));
        CHECK (controller.trackMix().solo[8]);
        CHECK (controller.trackMix().solo[0]);
        CHECK (controller.trackMix().solo[2]);
        portrait->mouseUp (event (390, 185));
        portrait->mouseDown (event (390, 185));
        portrait->mouseDrag (event (390, 460));
        portrait->mouseUp (event (390, 460));
        CHECK (controller.trackMix() == before);
        portrait->mouseDown (event (330, 280));
        portrait->mouseDrag (event (330, 460));
        rotate (false);
        CHECK (controller.trackMix() == before);
    }
    SECTION ("Tempo opens a horizontal popup with one BPM steps and no vertical scrub")
    {
        processor.setStandaloneTempoBpm (120);
        const auto bpm = [&] { return juce::roundToInt (processor.getStandaloneTempoBpm()); };
        portrait->mouseDown (event (240, 28));
        portrait->mouseDrag (event (240, 150));
        portrait->mouseUp (event (240, 150));
        CHECK (bpm() == 120);
        tap (240, 28);
        capture ("portrait-tempo");
        tap (310, 207); // Tap Tempo spans the full row and keeps the popup open.
        tap (318, 98);
        CHECK (bpm() == 121);
        tap (112, 98);
        CHECK (bpm() == 120);
        portrait->mouseDown (event (215, 150));
        CHECK (bpm() == 160);
        portrait->mouseDrag (event (395, 150));
        CHECK (bpm() == 300);
        portrait->mouseUp (event (395, 150));
        controller.undo();
        CHECK (bpm() == 120);
        tap (60, 200); // Beside the card, over the first step.
        CHECK_FALSE (controller.cell ({ 0, 0 }).enabled);
        tap (60, 300);
        CHECK (controller.cell ({ 0, 4 }).enabled);
    }
    SECTION ("Portrait tempo and settings keep their position across fine adjustment")
    {
        processor.setStandaloneTempoBpm (120);
        const auto bpm = [&] { return juce::roundToInt (processor.getStandaloneTempoBpm()); };
        tap (240, 28);
        portrait->mouseDown (event (215, 150));
        portrait->mouseDrag (event (235, 150));
        const int reference = bpm();
        portrait->mouseDrag (event (225, 150));
        const int normal = bpm();
        REQUIRE (normal == 172);
        portrait->mouseDrag (event (225, 150, 0, true));
        CHECK (bpm() == normal);
        portrait->mouseDrag (event (275, 150, 0, true));
        CHECK (bpm() == reference);
        portrait->mouseDrag (event (275, 150));
        CHECK (bpm() == reference);
        portrait->mouseDrag (event (285, 150));
        CHECK (bpm() == 195);
        portrait->mouseUp (event (285, 150));
        controller.undo();
        CHECK (bpm() == 120);
        tap (60, 200);
        tap (24, 28);
        portrait->mouseDown (event (112, 445));
        portrait->mouseDrag (event (112, 485, 0, true));
        CHECK (processor.getPatternRecordingQuantizeStrength() == 94);
        portrait->mouseDrag (event (112, 485));
        CHECK (processor.getPatternRecordingQuantizeStrength() == 94);
        portrait->mouseDrag (event (112, 477));
        CHECK (processor.getPatternRecordingQuantizeStrength() == 100);
        portrait->mouseUp (event (112, 477));
    }
    SECTION ("Portrait Glide stays accessible with rhythm presets open")
    {
        controller.command ("channel_cc", { 1, 0, 1, 1 }, "Note track");
        REQUIRE (controller.canSlide (0));
        portrait->mouseDown (event (60, 200));
        portrait->mouseUp (event (60, 200, 420));
        tap (375, 690);
        REQUIRE (controller.cell ({ 0, 0 }).noteGlide);
        tap (375, 605);
        capture ("portrait-glide");
        tap (375, 690);
        CHECK_FALSE (controller.cell ({ 0, 0 }).noteGlide);
        controller.undo();
        CHECK (controller.cell ({ 0, 0 }).noteGlide);
    }
    SECTION ("Fine tuning changes sensitivity without losing the previous drag")
    {
        openFirstDrum();
        const auto& sound = controller.state.playback.channels[0].sound;
        const auto tuning = [&] { return sound.precise (TrackSound::tune, sound.current().semitones); };
        const auto fine = [&] (float y)
        {
            return event (210, y, 0, true);
        };
        portrait->mouseDown (event (210, 265));
        portrait->mouseDrag (event (210, 235));
        CHECK (juce::approximatelyEqual (tuning(), 10.0));
        portrait->mouseDrag (fine (229));
        CHECK (juce::approximatelyEqual (tuning(), 10.1));
        capture ("portrait-fine");
        portrait->mouseDrag (event (210, 229));
        CHECK (juce::approximatelyEqual (tuning(), 10.1));
        portrait->mouseUp (event (210, 229));
        controller.undo();
        CHECK (juce::approximatelyEqual (tuning(), 0.0));
    }
    SECTION ("Holding a Sounds tab returns to the corresponding focused track")
    {
        openFirstDrum();
        portrait->mouseDown (event (112, 125));
        portrait->mouseUp (event (112, 125, 430));
        tap (60, 200);
        CHECK (controller.cell ({ 1, 0 }).enabled);
        CHECK_FALSE (controller.cell ({ 0, 0 }).enabled);
    }
    SECTION ("Portrait Rack groups Note tracks and shares solo, levels and transpose with Sounds")
    {
        host.layout.reverseTracks = false;
        const auto& playback = controller.state.playback;
        const auto& patch = playback.melodic.patch;
        tap (268, 806);
        capture ("portrait-rack");
        tap (334, 250);
        CHECK (controller.trackMix().muted[0]);
        tap (334, 250);
        CHECK_FALSE (controller.trackMix().muted[0]);
        const int level = playback.channels[0].sound.level;
        portrait->mouseDown (event (210, 250));
        portrait->mouseDrag (event (155, 250));
        portrait->mouseUp (event (155, 250));
        CHECK (playback.channels[0].sound.level < level);
        controller.undo();
        CHECK (playback.channels[0].sound.level == level);
        tap (390, 250);
        REQUIRE (controller.trackMix().solo[0]);
        tap (390, 185);
        REQUIRE (controller.trackMix().solo[0]);
        REQUIRE (controller.trackMix().solo[8]);
        tap (60, 185);
        tap (230, 185);
        CHECK_FALSE (controller.trackMix().solo[0]);
        CHECK (controller.trackMix().solo[8]);
        CHECK (playback.melodic.enabled);
        tap (230, 185);
        CHECK (controller.trackMix().solo.none());
        const auto original = patch;
        tap (380, 750);
        CHECK (patch.values[MelodicPatch::octaveShift] == 1);
        tap (110, 750);
        CHECK (patch.values[MelodicPatch::semitones] == -1);
        controller.undo();
        CHECK (patch.values[MelodicPatch::semitones] == 0);
        tap (44, 750);
        CHECK (patch == original);
        PluginEditorTestPeer::layoutMobileViewport (editor, { 0, 20, 375, 647 }, true);
        tap (330, 160);
        capture ("portrait-se-rack");
        tap (293, 165);
        CHECK (playback.melodic.muted);
        tap (340, 165);
        CHECK_FALSE (playback.melodic.muted);
        CHECK (controller.trackMix().solo[8]);
        tap (293, 165);
        CHECK (playback.melodic.muted);
        CHECK (controller.trackMix().solo.none());
        controller.undo();
        CHECK_FALSE (playback.melodic.muted);
        CHECK (controller.trackMix().solo[8]);
    }
    SECTION ("Portrait synth exposes XY, Drive and continuous recording strength")
    {
        controller.command ("channel_cc", { 1, 0, 0, 1 }, "Note track");
        tap (268, 806);
        tap (50, 185);
        capture ("portrait-synth");
        const auto before = controller.state.playback.melodic.patch;
        portrait->mouseDown (event (62, 307));
        portrait->mouseDrag (event (17, 284));
        portrait->mouseUp (event (17, 284));
        const auto& patch = controller.state.playback.melodic.patch;
        CHECK (patch.values[ksh::MelodicPatch::tilt] < 20);
        CHECK (patch.values[ksh::MelodicPatch::focus] > 50);
        controller.undo();
        CHECK (patch == before);
        portrait->mouseDown (event (370, 535));
        portrait->mouseDrag (event (370, 487));
        portrait->mouseUp (event (370, 487));
        CHECK (patch.values[ksh::MelodicPatch::drive] > before.values[ksh::MelodicPatch::drive]);
        tap (24, 28);
        portrait->mouseDown (event (112, 480));
        portrait->mouseDrag (event (112, 520));
        portrait->mouseUp (event (112, 520));
        CHECK (processor.getPatternRecordingQuantizeStrength() == 72);
    }
    SECTION ("step edits, tempo, transport and undo are shared")
    {
        processor.setStandaloneTempoBpm (117);
        processor.setStandaloneTransportPlaying (true);
        tap (114, 130);
        tap (60, 308);
        REQUIRE (controller.cell ({ 1, 4 }).enabled);
        capture ("portrait-grid");
        rotate (false);
        REQUIRE (host.isVisible());
        REQUIRE_FALSE (portrait->isVisible());
        CHECK (controller.state.documentEpoch == epoch);
        CHECK (processor.isStandaloneTransportPlaying());
        CHECK (juce::approximatelyEqual (processor.getStandaloneTempoBpm(), 117.0));
        CHECK (controller.cell ({ 1, 4 }).enabled);
        controller.undo();
        CHECK_FALSE (controller.cell ({ 1, 4 }).enabled);
        rotate (true);
        tap (132, 29);
        REQUIRE (controller.cell ({ 1, 4 }).enabled);
        const auto before = controller.cell ({ 1, 4 });
        portrait->mouseDown (event (60, 308));
        portrait->mouseDrag (event (60, 365));
        CHECK (controller.editing());
        CHECK (controller.cell ({ 1, 4 }).velocity < before.velocity);
        rotate (false);
        portrait->mouseUp (event (60, 365));
        CHECK_FALSE (controller.editing());
        CHECK (controller.cell ({ 1, 4 }) == before);
        CHECK (controller.state.documentEpoch == epoch);
    }
    SECTION ("Holding a pattern copies once, with confirmation before overwriting")
    {
        tap (60, 200);
        REQUIRE (controller.cell ({ 0, 0 }).enabled);
        const auto arm = [&]
        {
            portrait->mouseDown (event (40, 80));
            portrait->mouseUp (event (40, 80, 420));
        };
        arm();
        tap (114, 80);
        REQUIRE (controller.source() == 1);
        REQUIRE (controller.cell ({ 0, 0 }).enabled);
        tap (160, 200);
        arm();
        tap (114, 80);
        CHECK (controller.cell ({ 0, 1 }).enabled);
        tap (114, 80);
        CHECK_FALSE (controller.cell ({ 0, 1 }).enabled);
        controller.undo();
        CHECK (controller.cell ({ 0, 1 }).enabled);
    }
    SECTION ("Holding a pad opens its sound and decay preview")
    {
        host.layout.reverseTracks = false;
        tapPads();
        portrait->mouseDown (event (155, 300));
        portrait->mouseUp (event (155, 300, 420));
        const auto& channel = controller.state.playback.channels[1];
        const int before = channel.sound.current().decayAmount;
        portrait->mouseDown (event (350, 265));
        portrait->mouseDrag (event (350, 305));
        capture ("portrait-decay");
        portrait->mouseUp (event (350, 305));
        CHECK (channel.sound.current().decayAmount < before);
        controller.undo();
        CHECK (channel.sound.current().decayAmount == before);
        tap (390, 750);
        CHECK (channel.sound.current().sampleIndex == ksh::TrackSound::kitSample (1, 1));
    }
    SECTION ("pattern, pages, overview, sounds, song and pads")
    {
        tap (114, 80);
        REQUIRE (controller.source() == 1);
        controller.command ("source_steps", { 2, 64 }, "Length");
        tap (46, 590);
        tap (60, 200);
        CHECK (controller.cell ({ 0, 16 }).enabled);
        tap (350, 590);
        capture ("portrait-overview");
        tap (30, 140);
        openFirstDrum();
        capture ("portrait-sounds");
        tap (238, 185);
        REQUIRE (controller.trackMix().solo[0]);
        tap (308, 185); // Test leaves Solo engaged.
        CHECK (controller.trackMix().solo[0]);
        tap (238, 185);
        CHECK (controller.trackMix().solo.none());
        portrait->mouseDown (event (210, 265));
        portrait->mouseDrag (event (210, 218));
        portrait->mouseUp (event (210, 218));
        CHECK (controller.state.playback.channels[0].sound.current().semitones > 0);
        tap (368, 806);
        tap (320, 125);
        REQUIRE (controller.state.playback.song.count == 1);
        CHECK (controller.state.playback.song.blocks[0].source == 1);
        capture ("portrait-song");
        tapPads();
        capture ("portrait-play");
        tap (80, 745);
        tap (64, 620);
        REQUIRE (processor.pollJamCapture());
        rotate (false);
        CHECK (processor.pollJamCapture());
        rotate (true);
        CHECK (processor.pollJamCapture());
        tap (80, 745);
        CHECK_FALSE (processor.pollJamCapture());
        CHECK (controller.state.documentEpoch == epoch);
    }
    SECTION ("Select multiple steps, change their cycle and undo together")
    {
        tap (60, 200);
        tap (160, 200);
        portrait->mouseDown (event (60, 200));
        portrait->mouseUp (event (60, 200, 420));
        tap (160, 200);
        tap (80, 750);
        REQUIRE (controller.cell ({ 0, 0 }).cycle == 2);
        REQUIRE (controller.cell ({ 0, 1 }).cycle == 2);
        CHECK (controller.cell ({ 0, 1 }).enabled);
        capture ("portrait-multi");
        controller.undo();
        CHECK (controller.cell ({ 0, 0 }).cycle == 1);
        CHECK (controller.cell ({ 0, 1 }).cycle == 1);
    }
    SECTION ("holding a step opens a stationary inspector and split edits undo together")
    {
        tap (60, 200);
        portrait->mouseDown (event (60, 200));
        portrait->mouseUp (event (60, 200, 420));
        REQUIRE (controller.cell ({ 0, 0 }).enabled);
        capture ("portrait-inspector");
        portrait->mouseDown (event (297, 722));
        portrait->mouseDrag (event (297, 700));
        portrait->mouseDrag (event (297, 680));
        portrait->mouseUp (event (297, 680));
        CHECK (controller.cell ({ 0, 0 }).roll == 3);
        rotate (false);
        controller.undo();
        CHECK (controller.cell ({ 0, 0 }).roll == 1);
        CHECK (controller.cell ({ 0, 0 }).enabled);
    }
    SECTION ("Standalone Song plays both patterns and loops independently of the edit selection")
    {
        processor.prepareToPlay (48000, 512);
        processor.setStandaloneTempoBpm (120);
        controller.command ("channel_cc", { 1, 0, 1, 1 }, "Note track");
        controller.command ("cell", { 1, 1, 1, 1, 55 }, "First hit");
        controller.command ("cell", { 2, 1, 1, 1, 90 }, "Second hit");
        tap (368, 806);
        tap (320, 125);
        tap (114, 80);
        tap (320, 125);
        const auto& state = controller.state.playback;
        REQUIRE (state.song.enabled);
        REQUIRE (state.song.count == 2);
        REQUIRE (state.song.blocks[0].source == 0);
        REQUIRE (state.song.blocks[1].source == 1);
        tap (385, 28);
        REQUIRE (processor.isStandaloneTransportPlaying());
        juce::AudioBuffer<float> audio (2, 512);
        juce::MidiBuffer midi;
        std::vector<int> velocities;
        for (int loop = 0; loop < 3; ++loop)
        {
            const int start = loop == 0 ? 0 : state.timeline.ends[static_cast<size_t> (loop - 1)];
            for (int i = 0; i < 250; ++i)
            {
                midi.clear();
                processor.processBlock (audio, midi);
                for (const auto metadata : midi)
                    if (metadata.getMessage().isNoteOn()) velocities.push_back (metadata.getMessage().getVelocity());
                if (processor.getGlobalStepForUi() >= start + 1) break;
            }
            (void) controller.poll();
            REQUIRE (controller.playingGlobalStep >= start + 1);
            CHECK (state.timeline.at (state.song, controller.playingGlobalStep).block == loop % 2);
            const auto frame = portrait->createComponentSnapshot (portrait->getLocalBounds());
            // The white progress bar follows playback, including when the edit selection stays on pattern 2.
            CHECK ((frame.getPixelAt (24, 213) == ksh::ui::Palette::white) == (loop % 2 == 0));
            CHECK ((frame.getPixelAt (229, 213) == ksh::ui::Palette::white) == (loop % 2 == 1));
            capture ("portrait-song-playing-" + juce::String (loop));
        }
        CHECK (velocities == std::vector<int> { 55, 90, 55 });
    }
    SECTION ("Appending fills the Song list before scrolling and keeps the last page full")
    {
        tap (368, 806);
        tap (320, 125);
        tap (114, 80);
        for (int i = 1; i < 8; ++i) tap (320, 125);
        const auto& live = controller.state.playback.song;
        REQUIRE (live.count == 8);
        capture ("portrait-song-eight");
        tap (145, 185);
        tap (262, 750); // Change duration on the first visible row.
        CHECK (live.blocks[0].quarters == 8);
        tap (320, 375);
        tap (262, 750);
        CHECK (live.blocks[7].quarters == 8);
        for (int i = 0; i < 13; ++i) tap (320, 125);
        REQUIRE (live.count == 21);
        capture ("portrait-song-twenty-one");
        tap (145, 185);
        tap (262, 750);
        CHECK (live.blocks[6].quarters == 8);
        tap (60, 700);
        tap (145, 185);
        tap (262, 750);
        CHECK (live.blocks[0].quarters == 16);
    }
    SECTION ("Song rows drag in either direction as one undoable move")
    {
        ksh::Song song;
        song.count = 3;
        song.blocks[0] = { 0, 2 };
        song.blocks[1] = { 1, 4 };
        song.blocks[2] = { 2, 8 };
        controller.command ("song", song.json(), "Set song");
        tap (368, 806);
        const auto& live = controller.state.playback.song;
        portrait->mouseDown (event (190, 185));
        portrait->mouseDrag (event (190, 250));
        CHECK (live.blocks[0] == song.blocks[0]);
        capture ("portrait-song-drag");
        portrait->mouseUp (event (190, 250));
        CHECK (live.blocks[0] == song.blocks[1]);
        CHECK (live.blocks[1] == song.blocks[2]);
        CHECK (live.blocks[2] == song.blocks[0]);
        controller.undo();
        REQUIRE (live.blocks[0] == song.blocks[0]);
        portrait->mouseDown (event (150, 250));
        portrait->mouseDrag (event (150, 185));
        portrait->mouseUp (event (150, 185));
        CHECK (live.blocks[0] == song.blocks[2]);
        CHECK (live.blocks[1] == song.blocks[0]);
        CHECK (live.blocks[2] == song.blocks[1]);
        portrait->mouseDown (event (150, 185));
        portrait->mouseDrag (event (150, 250));
        portrait->mouseDrag (event (150, 810));
        capture ("portrait-song-cancel");
        portrait->mouseUp (event (150, 810));
        CHECK (live.blocks[0] == song.blocks[2]);
        portrait->mouseDown (event (150, 185));
        portrait->mouseDrag (event (310, 185));
        portrait->mouseUp (event (310, 185));
        CHECK (live.blocks[1] == song.blocks[2]);
    }
    SECTION ("Play shows the entire pattern and updates on a recorded pad hit")
    {
        host.layout.reverseTracks = true;
        processor.prepareToPlay (48000, 512);
        controller.command ("source_steps", { 1, 64 }, "Length");
        controller.command ("cell", { 1, controller.state.playback.channelCount, 64, 1, 100 }, "Last hit");
        tap (268, 806);
        tap (336, 28);
        REQUIRE (processor.isPatternRecordingEnabled());
        REQUIRE_FALSE (controller.cell ({ 0, 0 }).enabled);
        const auto before = portrait->createComponentSnapshot (portrait->getLocalBounds());
        CHECK (before.getPixelAt (408, 132) != before.getPixelAt (402, 132));
        processor.setStandaloneTransportPlaying (true);
        juce::AudioBuffer<float> audio (2, 512);
        juce::MidiBuffer midi;
        processor.processBlock (audio, midi);
        tap (64, 650);
        (void) controller.poll();
        REQUIRE (controller.cell ({ 0, 0 }).enabled);
        const auto after = portrait->createComponentSnapshot (portrait->getLocalBounds());
        CHECK (after.getPixelAt (22, 212).getRed() > after.getPixelAt (22, 212).getGreen());
        CHECK (after.getPixelAt (22, 212) != before.getPixelAt (22, 212));
        capture ("portrait-recording");
        tapGrid();
        tap (336, 28);
        REQUIRE_FALSE (processor.isPatternRecordingEnabled());
        tap (160, 200);
        CHECK (controller.cell ({ 0, 1 }).enabled);
    }
    SECTION ("Overview follows the actual number of visible steps and wraps with playback")
    {
        const int width = GENERATE (430, 375, 320);
        const int columns = width == 430 ? 8 : width == 375 ? 6 : 5;
        host.layout.reverseTracks = false;
        editor.setVisible (true);
        editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
        PluginEditorTestPeer::layoutMobileViewport (editor, { 0, 0, static_cast<float> (width), 839 }, true);
        const auto buttonX = static_cast<float> (width) - 55;
        tap (32, 28);
        CHECK (portrait->findChildWithID ("colorSchemes") == nullptr);
        tap (32, 28);
        tap (buttonX, 740); // Mini grid opens Overview.
        processor.prepareToPlay (48000, 512);
        processor.setStandaloneTempoBpm (120);
        processor.setStandaloneTransportPlaying (true);
        juce::AudioBuffer<float> audio (2, 512);
        juce::MidiBuffer midi;
        const auto advanceTo = [&] (int step)
        {
            for (int i = 0; i < 210 && processor.getCurrentStepForUi() != step; ++i)
            {
                midi.clear();
                processor.processBlock (audio, midi);
            }
            REQUIRE (processor.getCurrentStepForUi() == step);
            REQUIRE (portrait->isShowing());
            const auto deadline = juce::Time::getMillisecondCounterHiRes() + 500;
            do
            {
                juce::Thread::sleep (40);
                juce::Timer::callPendingTimersSynchronously();
            } while (controller.playingStep != step && juce::Time::getMillisecondCounterHiRes() < deadline);
            REQUIRE (controller.playingStep == step);
        };
        advanceTo (columns);
        portrait->mouseDown (event (80, 140));
        advanceTo (columns + 1);
        portrait->mouseUp (event (80, 140));
        CHECK (controller.cell ({ 0, 0 }).enabled);
        advanceTo (columns + 1);
        tap (80, 140);
        CHECK (controller.cell ({ 0, columns }).enabled);
        advanceTo (1);
        tap (80, 140);
        CHECK_FALSE (controller.cell ({ 0, 0 }).enabled);
        CHECK (controller.cell ({ 0, columns }).enabled);

        const auto lockX = static_cast<float> (width) - 64;
        tap (lockX, 750);
        REQUIRE (processor.getPlaybackPageLoop().stepCount == columns);
        advanceTo (columns);
        advanceTo (1);
        tap (80, 140);
        CHECK (controller.cell ({ 0, 0 }).enabled);
        CHECK (controller.cell ({ 0, columns }).enabled);
        tap (lockX, 750);
        REQUIRE (processor.getPlaybackPageLoop().stepCount == 0);
        advanceTo (columns + 1);
        tap (80, 140);
        CHECK_FALSE (controller.cell ({ 0, columns }).enabled);
        CHECK (controller.cell ({ 0, 0 }).enabled);
    }
    SECTION ("Overview loops only the visible tail and releases it on rotation")
    {
        controller.command ("source_steps", { 1, 11 }, "Length");
        tap (360, 590);
        tap (285, 750);
        tap (175, 750);
        const auto loop = processor.getPlaybackPageLoop();
        REQUIRE (loop.firstStep == 8);
        REQUIRE (loop.stepCount == 3);
        processor.prepareToPlay (48000, 512);
        processor.setStandaloneTempoBpm (120);
        processor.setStandaloneTransportPlaying (true);
        juce::AudioBuffer<float> audio (2, 512);
        juce::MidiBuffer midi;
        std::bitset<3> heard;
        for (int i = 0; i < 90; ++i)
        {
            midi.clear();
            processor.processBlock (audio, midi);
            const int step = processor.getCurrentStepForUi();
            REQUIRE (step >= 9);
            REQUIRE (step <= 11);
            heard.set (static_cast<size_t> (step - 9));
        }
        CHECK (heard.all());
        rotate (false);
        CHECK (processor.getPlaybackPageLoop().stepCount == 0);
    }
    SECTION ("portrait humanize controls share values and undo with landscape")
    {
        controller.command ("velocity_humanize", { 0 });
        controller.command ("timing_humanize", { 0 });
        tap (32, 28);
        const auto drag = [&] (float x)
        {
            portrait->mouseDown (event (x, 725));
            portrait->mouseDrag (event (x, 690));
            portrait->mouseDrag (event (x, 655));
            portrait->mouseUp (event (x, 655));
        };
        drag (100);
        const int amount = controller.state.playback.velocityHumanize;
        REQUIRE (amount > 0);
        CHECK (controller.state.playback.timingHumanize == 0);
        drag (320);
        REQUIRE (controller.state.playback.timingHumanize == amount);
        controller.undo();
        CHECK (controller.state.playback.timingHumanize == 0);
        tap (100, 725);
        tap (100, 725);
        CHECK (controller.state.playback.velocityHumanize == 0);
        controller.undo();
        rotate (false);
        CHECK (controller.state.playback.velocityHumanize == amount);
    }
    SECTION ("the entire pattern strip selects patterns")
    {
        tap (415, 80);
        CHECK (controller.source() == 5);
        tap (15, 80);
        CHECK (controller.source() == 0);
    }
    SECTION ("horizontal strokes fill skipped steps and erase in one undo per stroke")
    {
        controller.command ("source_steps", { 1, 32 }, "Length");
        tap (160, 200);
        portrait->mouseDown (event (60, 200));
        portrait->mouseDrag (event (400, 300));
        REQUIRE (controller.editing());
        portrait->mouseDrag (event (160, 320));
        portrait->mouseUp (event (160, 320));
        for (int i = 0; i < 4; ++i)
        {
            CHECK (controller.cell ({ 0, i }).enabled);
            CHECK_FALSE (controller.cell ({ 0, i + 4 }).enabled);
        }
        portrait->mouseDown (event (370, 200));
        portrait->mouseDrag (event (250, 200));
        portrait->mouseUp (event (5, 200));
        for (int i = 0; i < 4; ++i) CHECK_FALSE (controller.cell ({ 0, i }).enabled);
        controller.undo();
        for (int i = 0; i < 4; ++i) CHECK (controller.cell ({ 0, i }).enabled);
        controller.undo();
        for (int i = 0; i < 4; ++i) CHECK (controller.cell ({ 0, i }).enabled == (i == 1));
        portrait->mouseDown (event (60, 308));
        portrait->mouseDrag (event (370, 308));
        rotate (false);
        CHECK_FALSE (controller.editing());
        for (int i = 4; i < 8; ++i) CHECK_FALSE (controller.cell ({ 0, i }).enabled);
    }
    SECTION ("holding a Grid track opens its Sounds controls")
    {
        portrait->mouseDown (event (114, 130));
        portrait->mouseUp (event (114, 130, 420));
        portrait->mouseDown (event (210, 265));
        portrait->mouseDrag (event (210, 218));
        portrait->mouseUp (event (210, 218));
        CHECK (controller.state.playback.channels[1].sound.current().semitones > 0);
        CHECK (controller.state.playback.channels[0].sound.current().semitones == 0);
        tapGrid();
        tap (60, 200);
        CHECK (controller.cell ({ 1, 0 }).enabled);
    }
    SECTION ("Overview track paging reveals the indicated bank in either track order")
    {
        const bool reverse = GENERATE (false, true);
        host.layout.reverseTracks = reverse;
        tap (360, 590);
        tap (60, 750);
        juce::Thread::sleep (260);
        capture (reverse ? "portrait-upper-reversed" : "portrait-upper");
        const auto last = controller.state.playback.channelCount - 1;
        REQUIRE (last >= 8);
        tap (85, reverse ? 140 : 690);
        CHECK (controller.cell ({ last, 0 }).enabled);
        tap (60, 750);
        juce::Thread::sleep (260);
        tap (85, reverse ? 690 : 140);
        CHECK (controller.cell ({ 0, 0 }).enabled);
    }
    SECTION ("Preview scrubs the focused track at a fixed scale in either track order")
    {
        const bool reverse = GENERATE (false, true);
        host.layout.reverseTracks = reverse;
        const float start = reverse ? 750.0f : 630.0f;
        const float direction = reverse ? -1.0f : 1.0f;
        const auto drag = [&] (float x, float from, float travel)
        {
            portrait->mouseDown (event (x, from));
            portrait->mouseDrag (event (x, from + travel));
            portrait->mouseUp (event (x, from + travel));
        };
        drag (35, start, direction * 12);
        tap (60, 200);
        CHECK (controller.cell ({ 0, 0 }).enabled);
        drag (35, start, direction * 30);
        tap (160, 200);
        CHECK (controller.cell ({ 1, 1 }).enabled);
        portrait->mouseDown (event (190, start));
        portrait->mouseDrag (event (190, start + direction * 120));
        capture ("portrait-scrub");
        portrait->mouseUp (event (190, start + direction * 120));
        tap (160, 200);
        CHECK (controller.cell ({ 5, 1 }).enabled);
        drag (190, start + direction * 120, -direction * 90);
        tap (160, 200);
        CHECK (controller.cell ({ 2, 1 }).enabled);
    }
    SECTION ("cycle phases and rhythm shortcuts edit the held step")
    {
        portrait->mouseDown (event (60, 200));
        portrait->mouseUp (event (60, 200, 420));
        tap (190, 755);
        tap (138, 755);
        REQUIRE (controller.cell ({ 0, 0 }).cycle == 4);
        CHECK (controller.cell ({ 0, 0 }).cycleMask == 5);
        tap (375, 650);
        capture ("portrait-presets");
        tap (375, 650); // Close in place.
        tap (375, 650);
        tap (170, 610);
        CHECK (controller.cell ({ 0, 0 }).roll == 3);
        CHECK (controller.cell ({ 0, 0 }).span == ui::rhythmPresets[1].span (controller.state.playback.beatsPerStep));
        tap (375, 650);
        tap (280, 698);
        CHECK (controller.cell ({ 0, 0 }).roll == 4);
        CHECK (controller.cell ({ 0, 0 }).span == 1);
        CHECK (controller.cell ({ 0, 0 }).cycleMask == 5);
    }
    SECTION ("the Capture pad and header launch the downbeat before release")
    {
        const bool header = GENERATE (false, true);
        processor.prepareToPlay (48000, 512);
        tapPads();
        tap (80, 745);
        REQUIRE (processor.triggerTrackFromUi (0, 115));
        REQUIRE (processor.pollJamCapture());
        juce::Thread::sleep (1000); // A valid Capture must span at least 800 ms.
        juce::AudioBuffer<float> audio (2, 512);
        juce::MidiBuffer midi;
        processor.processBlock (audio, midi);
        processor.takeSoundActivity (0);
        const auto finish = header ? event (390, 27) : event (80, 745);
        portrait->mouseDown (finish);
        REQUIRE (processor.isStandaloneTransportPlaying());
        processor.processBlock (audio, midi);
        CHECK (processor.takeSoundActivity (0).noteOn);
        portrait->mouseUp (finish);
        CHECK (processor.isStandaloneTransportPlaying());
    }
    SECTION ("double taps reset the whole dial tile to its own default")
    {
        controller.command ("channel_sound", { 1, TrackSound::volume, 45 }, "Set volume");
        controller.command ("channel_sound", { 1, TrackSound::decay, 23 }, "Set decay");
        openFirstDrum();
        tap (320, 660);
        tap (320, 260);
        CHECK (controller.state.playback.channels[0].sound.level == 45);
        CHECK (controller.state.playback.channels[0].sound.current().decayAmount == 23);
        tap (390, 280);
        CHECK (controller.state.playback.channels[0].sound.current().decayAmount == 100);
        tap (320, 660);
        tap (390, 680);
        CHECK (controller.state.playback.channels[0].sound.level == 80);
        controller.undo();
        CHECK (controller.state.playback.channels[0].sound.level == 45);
        CHECK (controller.state.playback.channels[0].sound.current().decayAmount == 100);
    }
    SECTION ("filter and envelope previews follow dial drags")
    {
        processor.prepareToPlay (48000, 512);
        openFirstDrum();
        const auto snapshot = [&] { return portrait->createComponentSnapshot (portrait->getLocalBounds()); };
        const auto idle = snapshot();
        portrait->mouseDown (event (210, 265));
        portrait->mouseDrag (event (210, 218));
        capture ("portrait-tune");
        CHECK (snapshot().getPixelAt (50, 80) != idle.getPixelAt (50, 80));
        portrait->mouseUp (event (210, 218));
        CHECK (snapshot().getPixelAt (50, 80) == idle.getPixelAt (50, 80));
        portrait->mouseDown (event (76, 400));
        portrait->mouseDrag (event (76, 444));
        capture ("portrait-filter");
        portrait->mouseUp (event (76, 444));
        CHECK (controller.state.playback.channels[0].sound.current().tone < 0);
        controller.command ("channel_cc", { 1, 0, 1, 1 }, "Note track");
        const int before = controller.state.playback.melodic.patch.values[MelodicPatch::attack];
        portrait->mouseDown (event (60, 400));
        portrait->mouseDrag (event (60, 370));
        capture ("portrait-attack");
        portrait->mouseUp (event (60, 370));
        CHECK (controller.state.playback.melodic.patch.values[MelodicPatch::attack] > before);
        tap (60, 400);
        tap (65, 400);
        CHECK (controller.state.playback.melodic.patch.values[MelodicPatch::attack] == MelodicPatch {}.values[MelodicPatch::attack]);
        PluginEditorTestPeer::layoutMobileViewport (editor, { 0, 20, 375, 647 }, true);
        capture ("portrait-se-synth");
    }
    SECTION ("a new document cannot receive a release from the previous one")
    {
        portrait->mouseDown (event (60, 200));
        processor.resetProject();
        controller.refresh();
        REQUIRE (controller.state.documentEpoch != epoch);
        portrait->mouseUp (event (60, 200));
        CHECK_FALSE (controller.cell ({ 0, 0 }).enabled);
    }
    SECTION ("project browser stays open across rotations")
    {
        host.showProjectBrowser (juce::File::getSpecialLocation (juce::File::tempDirectory), {}, std::nullopt, {}, {});
        REQUIRE (host.isProjectBrowserOpen());
        capture ("portrait-projects");
        rotate (false);
        CHECK (host.isProjectBrowserOpen());
        rotate (true);
        CHECK (host.isProjectBrowserOpen());
    }
    SECTION ("small display and orientation isolation")
    {
        PluginEditorTestPeer::layoutMobileViewport (editor, { 0, 20, 375, 647 }, true);
        capture ("portrait-se");
        tap (34, 21);
        capture ("portrait-settings");
        PluginEditorTestPeer::layoutMobileViewport (editor, { 0, 20, 768, 980 }, false);
        CHECK_FALSE (portrait->isVisible());
        CHECK (host.isVisible());
    }
}


TEST_CASE ("Tall iPhone AUv3 panes never activate standalone portrait", "[native-ui][iphone][portrait]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_AudioUnitv3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    PluginEditor editor (processor, true);
    PluginEditorTestPeer::layoutMobileViewport (editor, { 0, 0, 390, 720 }, true);
    CHECK (editor.findChildWithID ("portrait") == nullptr);
    CHECK (PluginEditorTestPeer::view (editor).isVisible());
}

TEST_CASE ("A stale desktop save never replaces another instance's edits", "[persistence][reliability]")
{
    juce::TemporaryFile temp (".kshproject");
    const auto file = temp.getFile();
    PluginProcessor first, second;
    REQUIRE (file.replaceWithText (first.enginePersistenceState().dump()));
    PluginEditor a (first), b (second);
    juce::String error;
    REQUIRE (PluginEditorTestPeer::load (a, file, error));
    REQUIRE (PluginEditorTestPeer::load (b, file, error));
    juce::PropertySet settings;
    ksh::saveStandaloneProjectFile (second, settings);
    auto save = [] (PluginEditor& editor)
    {
        juce::var response;
        editor.saveProject ([&] (juce::var result) { response = result; });
        return response;
    };
    REQUIRE (first.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 73 }));
    const auto firstSave = save (a);
    INFO (firstSave["error"].toString().toStdString());
    REQUIRE (static_cast<bool> (firstSave["success"]));
    REQUIRE (first.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 74 }));
    REQUIRE (static_cast<bool> (save (a)["success"]));
    const auto latest = file.loadFileAsString();
    REQUIRE (second.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 92 }));
    SECTION ("existing editor") {}
    SECTION ("restored bookmark") { ksh::restoreStandaloneProjectFile (second, settings); }
    SECTION ("legacy settings without a baseline") { second.setProjectFile (file); }
    auto result = save (b);
    REQUIRE (result.isObject());
    CHECK_FALSE (static_cast<bool> (result["success"]));
    CHECK (second.isDocumentModified());
    CHECK (file.loadFileAsString() == latest);
}

TEST_CASE ("Recovery restores the last dirty snapshot as a detached copy", "[persistence][reliability]")
{
    juce::TemporaryFile temp;
    const auto root = temp.getFile();
    const juce::ScopeGuard cleanup { [&] { root.deleteRecursively(); } };
    REQUIRE (root.createDirectory().wasOk());
    auto original = root.getChildFile ("Original.kshproject");
    REQUIRE (original.replaceWithText ("untouched"));
    {
        auto instance = std::make_unique<PluginProcessor>();
        auto& p = *instance;
        p.setProjectFile (original);
        StandaloneRecovery recovery (p, root);
        REQUIRE (recovery.start() == StandaloneRecovery::Startup::normal);
        REQUIRE (p.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 88 }));
        recovery.poll();
        recovery.drain();
        CHECK (p.isDocumentModified());
        CHECK (original.loadFileAsString() == "untouched");
       #if JUCE_MAC
        auto other = std::make_unique<PluginProcessor>();
        StandaloneRecovery concurrent (*other, root);
        REQUIRE (concurrent.start() == StandaloneRecovery::Startup::normal);
       #endif
    }
    {
        auto instance = std::make_unique<PluginProcessor>();
        auto& p = *instance;
        p.setProjectFile (original);
        StandaloneRecovery afterCrash (p, root);
        REQUIRE (afterCrash.start() == StandaloneRecovery::Startup::recovered);
        CHECK (p.engineStateSnapshot().sources[0][0][0].velocity == 88);
        CHECK (p.getProjectFile() == juce::File());
        CHECK (p.isDocumentModified());
        afterCrash.persisted();
    }
    PluginProcessor clean;
    StandaloneRecovery restart (clean, root);
    CHECK (restart.start() == StandaloneRecovery::Startup::normal);
    CHECK (original.loadFileAsString() == "untouched");
}

TEST_CASE ("Unreadable checkpoints are retained without replacing the working document", "[persistence][reliability]")
{
    juce::TemporaryFile temp;
    const auto root = temp.getFile();
    const juce::ScopeGuard cleanup { [&] { root.deleteRecursively(); } };
    REQUIRE (root.createDirectory().wasOk());
    REQUIRE (root.getChildFile ("Session-1.kshproject").replaceWithText ("damaged"));
    PluginProcessor p;
    REQUIRE (p.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 79 }));
    StandaloneRecovery recovery (p, root);
    CHECK (recovery.start() == StandaloneRecovery::Startup::unreadable);
    CHECK (p.engineStateSnapshot().sources[0][0][0].velocity == 79);
    recovery.persisted();
    const auto files = root.findChildFiles (juce::File::findFiles, false, "*.kshproject");
    REQUIRE (files.size() == 1);
    CHECK (files[0].loadFileAsString() == "damaged");
}

#if JUCE_MAC
TEST_CASE ("App Group migration preserves both private libraries and retries without duplicates", "[persistence][reliability]")
{
    juce::TemporaryFile temp;
    const auto root = temp.getFile();
    const juce::ScopeGuard cleanup { [&] { root.deleteRecursively(); } };
    const auto shared = root.getChildFile ("group"), support = root.getChildFile ("support");
    const auto app = root.getChildFile ("app"), extension = root.getChildFile ("extension");
    const auto path = "Projects/Live/Beat.kshproject";
    for (const auto& folder : { app, extension })
    {
        REQUIRE (folder.getChildFile ("Projects/Live").createDirectory().wasOk());
        REQUIRE (folder.getChildFile (path).replaceWithText (folder.getFileName()));
        REQUIRE (folder.getChildFile ("Melodic").createDirectory().wasOk());
        REQUIRE (folder.getChildFile ("Melodic/Bass.kshmelodic").replaceWithText ("same"));
    }
    REQUIRE (support.getChildFile ("Scales").createDirectory().wasOk());
    REQUIRE (support.getChildFile ("Scales/Custom.kshscale").replaceWithText ("scale"));
    REQUIRE (app.getChildFile ("Colors").createDirectory().wasOk());
    REQUIRE (app.getChildFile ("Colors/Blue.kshcolors").replaceWithText ("colors"));
    REQUIRE (importPrivateLibrary (app, support, shared, "app"));
    REQUIRE (importLibraryFolder (extension, shared));
    REQUIRE (importPrivateLibrary (extension, support, shared, "extension"));
    CHECK (shared.getChildFile (path).loadFileAsString() == "app");
    CHECK (shared.getChildFile ("Projects/Live/Beat (Imported 1).kshproject").loadFileAsString() == "extension");
    CHECK (extension.getChildFile (path).loadFileAsString() == "extension");
    CHECK (shared.findChildFiles (juce::File::findFiles, true, "*.kshproject").size() == 2);
    CHECK (shared.findChildFiles (juce::File::findFiles, true, "*.kshmelodic").size() == 1);
    CHECK (shared.getChildFile ("Scales/Custom.kshscale").loadFileAsString() == "scale");
    CHECK (shared.getChildFile ("Colors/Blue.kshcolors").loadFileAsString() == "colors");
    REQUIRE (shared.getChildFile (path).deleteFile());
    REQUIRE (importPrivateLibrary (app, support, shared, "app"));
    CHECK_FALSE (shared.getChildFile (path).exists());
}
#endif

TEST_CASE ("Audio session recovery respects interruptions, suspension and bounded restart attempts", "[standalone][reliability]")
{
    AudioSessionRecovery session;
    using Action = AudioSessionRecovery::Action;
    CHECK (session.event (SessionEvent::interrupted) == Action::none);
    CHECK (session.event (SessionEvent::routeChanged) == Action::none);
    CHECK (session.event (SessionEvent::ended) == Action::check);
    CHECK (session.event (SessionEvent::lost) == Action::none);
    CHECK (session.resume (true) == Action::none);
    CHECK (session.event (SessionEvent::reset) == Action::reopen);
    session.foreground = false;
    CHECK (session.event (SessionEvent::disconnected) == Action::none);
    CHECK (session.event (SessionEvent::reset) == Action::none);
    CHECK (session.resume (true) == Action::reopen);
    CHECK (session.resume (false) == Action::reopen);
    session.retries = 2;
    CHECK_FALSE (session.shouldRetry (true));
    CHECK (session.shouldRetry (false));
    CHECK (session.shouldRetry (false));
    CHECK_FALSE (session.shouldRetry (false));
}
