#include <PluginEditor.h>
#include <ui/KshSampleBrowser.h>
#include <engine/KshMath.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace ksh;
using namespace ksh::ui;

namespace
{
    void writeMidi (const juce::File& file, int amount, int target, int stride = 1)
    {
        constexpr int ticksPerBeat = 960;
        juce::MidiMessageSequence chords, percussion;
        chords.addEvent (juce::MidiMessage::tempoMetaEvent (400000));
        for (int step = 0; step < 32; step += stride)
        {
            const auto time = std::round ((step + swingDelayStepsForPosition (step, amount, target)) * ticksPerBeat / 4.0);
            for (const auto pitch : { 36, 60, 63, 67 })
            {
                auto& track = pitch == 36 ? percussion : chords;
                auto on = juce::MidiMessage::noteOn (1, pitch, juce::uint8 { 90 });
                auto off = juce::MidiMessage::noteOff (1, pitch);
                on.setTimeStamp (time);
                off.setTimeStamp (time + 24);
                track.addEvent (on);
                track.addEvent (off);
            }
        }
        juce::MidiFile midi;
        midi.setTicksPerQuarterNote (ticksPerBeat);
        midi.addTrack (chords);
        midi.addTrack (percussion);
        auto stream = file.createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (midi.writeTo (*stream, 1));
    }

    void writeWave (const juce::File& file, double bpm, int amount, int group, int steps, int stride = 1, bool tagTempo = false)
    {
        constexpr double sampleRate = 22050.0;
        constexpr double leadIn = 0.071;
        const auto stepSeconds = 15.0 / bpm;
        juce::AudioBuffer<float> audio (2, juce::roundToInt ((leadIn + stepSeconds * steps) * sampleRate));
        audio.clear();
        for (int step = 0; step < steps; step += stride)
        {
            const auto delay = (step / group) % 2 == 1 ? group * amount / 200.0 : 0.0;
            const auto time = leadIn + (step + delay) * stepSeconds;
            const auto start = juce::roundToInt (time * sampleRate);
            const auto frequency = step % 4 == 0 ? 120.0 : (step % 2 == 0 ? 260.0 : 1800.0);
            const auto amplitude = step % 4 == 0 ? 0.85 : 0.38;
            for (int i = 0; i < 700 && start + i < audio.getNumSamples(); ++i)
            {
                const auto t = i / sampleRate;
                const auto sample = static_cast<float> (amplitude * std::cos (juce::MathConstants<double>::twoPi * frequency * t) * std::exp (-t * 170.0));
                audio.addSample (step % 2, start + i, sample);
            }
        }

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto options = juce::AudioFormatWriterOptions().withSampleRate (sampleRate).withNumChannels (2).withBitsPerSample (16);
        if (tagTempo)
            options = options.withMetadataValues ({ { juce::WavAudioFormat::acidTempo, juce::String (bpm) },
                                                     { juce::WavAudioFormat::acidBeats, juce::String (steps / 4) } });
        auto writer = wav.createWriterFor (stream, options);
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()));
    }

    void writeDrumRecording (const juce::File& file, double bpm, int swing, int bars, bool tagTempo)
    {
        constexpr double sampleRate = 12000.0, leadIn = 0.064;
        const auto stepSeconds = 15.0 / bpm;
        juce::AudioBuffer<float> audio (1, juce::roundToInt ((leadIn + 16.0 * bars * stepSeconds) * sampleRate));
        audio.clear();

        const auto strike = [&] (int step, double subdivision, double level, const std::array<double, 2>& frequencies)
        {
            const auto start = juce::roundToInt ((leadIn + (step + subdivision
                + swingDelayStepsForPosition (step, swing, 0)) * stepSeconds) * sampleRate);
            for (int i = 0; i < 330 && start + i < audio.getNumSamples(); ++i)
            {
                const auto t = i / sampleRate;
                const auto angle = juce::MathConstants<double>::twoPi * t;
                const auto wave = (std::cos (frequencies[0] * angle) + 0.5 * std::cos (frequencies[1] * angle)) / 1.5;
                audio.addSample (0, start + i, static_cast<float> (level * wave * std::exp (-t * 115.0)));
            }
        };

        for (int bar = 0; bar < bars; ++bar)
        {
            const auto base = bar * 16;
            for (const auto step : { 0, 8 })
                strike (base + step, 0.0, 0.85, { 65.0, 97.0 });
            for (const auto step : { 4, 12 })
                strike (base + step, 0.0, 0.71, { 270.0, 1150.0 });
            strike (base + 4, 0.0, 0.43, { 3410.0, 5420.0 });
            for (const auto step : { 1, 3, 5, 7, 9, 11, 13, 15 })
                strike (base + step, 0.0, step == 1 ? 0.23 : 0.38, { 3410.0, 5420.0 });
            if (bar > 0)
                strike (base + 9, 0.5, 0.25, { 3410.0, 5420.0 });
        }

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto options = juce::AudioFormatWriterOptions().withSampleRate (sampleRate).withNumChannels (1).withBitsPerSample (16);
        if (tagTempo)
            options = options.withMetadataValues ({ { juce::WavAudioFormat::acidTempo, juce::String (bpm) },
                                                     { juce::WavAudioFormat::acidBeats, juce::String (bars * 4) } });
        auto writer = wav.createWriterFor (stream, options);
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()));
    }
}

TEST_CASE ("MIDI swing import fits KSH's grouping in beat space across tracks", "[swing-import]")
{
    const auto target = GENERATE (0, 1);
    const auto amount = GENERATE (0, 46, 73);
    const juce::TemporaryFile file (".MIDI");
    writeMidi (file.getFile(), amount, target);
    REQUIRE (swingFileType (file.getFile()) == SwingFileType::midi);
    const auto result = analyseSwingFile (file.getFile(), SwingFileType::midi, 0.25, 120);
    CHECK (result.error.isEmpty());
    CHECK_FALSE (result.bpm.has_value());
    REQUIRE (result.swing.has_value());
    CHECK (result.swing->amount == Catch::Approx (amount).margin (1));
    if (amount > 0)
        CHECK (result.swing->target == target);
}

TEST_CASE ("WAV groove import finds tempo and swing from stereo hits after a lead-in", "[swing-import]")
{
    const auto bpm = GENERATE (91.0, 137.5);
    const auto target = GENERATE (0, 1);
    constexpr int amount = 56;
    CAPTURE (bpm, target);
    const juce::TemporaryFile file (".wave");
    writeWave (file.getFile(), bpm, amount, 1 << target, 32);
    REQUIRE (swingFileType (file.getFile()) == SwingFileType::wave);
    const auto result = analyseSwingFile (file.getFile(), SwingFileType::wave, 0.25, 120);
    CHECK (result.error.isEmpty());
    REQUIRE (result.bpm.has_value());
    CHECK (*result.bpm == Catch::Approx (bpm).margin (1.0));
    REQUIRE (result.swing.has_value());
    CHECK (result.swing->target == target);
    CHECK (result.swing->amount == Catch::Approx (amount).margin (6));
}

TEST_CASE ("WAV tempo stays tied to the file when the project grid is coarser", "[swing-import]")
{
    const juce::TemporaryFile file (".wav");
    writeWave (file.getFile(), 127, 60, 1, 16);
    const auto result = analyseSwingFile (file.getFile(), SwingFileType::wave, 0.5, 120);
    REQUIRE (result.bpm.has_value());
    CHECK (*result.bpm == Catch::Approx (127).margin (1));
    REQUIRE (result.swing.has_value());
    CHECK (result.swing->target == 0);
    CHECK (result.swing->amount == Catch::Approx (60).margin (6));
}

TEST_CASE ("A WAV with a former 4x groove retains detectable tempo and uses supported targets", "[swing-import]")
{
    const juce::TemporaryFile file (".wav");
    writeWave (file.getFile(), 137.5, 56, 4, 32);
    const auto result = analyseSwingFile (file.getFile(), SwingFileType::wave, 0.25, 120);
    REQUIRE (result.bpm.has_value());
    CHECK (*result.bpm == Catch::Approx (137.5).margin (1));
    if (result.swing)
    {
        CHECK (result.swing->target >= 0);
        CHECK (result.swing->target <= 1);
    }
}

TEST_CASE ("Quarter-note-only files do not provide swing evidence", "[swing-import]")
{
    const juce::TemporaryFile midi (".mid");
    writeMidi (midi.getFile(), 0, 0, 4);
    const auto midiResult = analyseSwingFile (midi.getFile(), SwingFileType::midi, 0.25, 120);
    CHECK_FALSE (midiResult.swing.has_value());

    const juce::TemporaryFile wave (".wav");
    writeWave (wave.getFile(), 113, 0, 1, 32, 4);
    const auto waveResult = analyseSwingFile (wave.getFile(), SwingFileType::wave, 0.25, 120);
    CHECK_FALSE (waveResult.swing.has_value());
    REQUIRE (waveResult.bpm.has_value());
    CHECK (*waveResult.bpm == Catch::Approx (113).margin (0.5));
}

TEST_CASE ("WAV loop metadata gives a tempo for a clip with too few attacks", "[swing-import]")
{
    const juce::TemporaryFile file (".wav");
    writeWave (file.getFile(), 177.5, 0, 1, 16, 16, true);
    const auto result = analyseSwingFile (file.getFile(), SwingFileType::wave, 0.25, 120);
    REQUIRE (result.bpm.has_value());
    CHECK (*result.bpm == Catch::Approx (177.5));
    CHECK_FALSE (result.swing.has_value());
}

TEST_CASE ("A drum recording drop creates a new sequenced project with the source tempo and swing", "[drum-audio-import][native-ui]")
{
    const juce::TemporaryFile file (".wav");
    writeDrumRecording (file.getFile(), 131, 48, 2, false);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    REQUIRE (processor.dispatchUiEngineCommand ("swing", { 12 }));
    processor.markDocumentClean();
    const auto epoch = processor.getUiBridge().getDocumentEpoch();
    PluginEditor editor (processor);
    const juce::StringArray files { file.getFile().getFullPathName() };
    REQUIRE (editor.isInterestedInFileDrag (files));
    CHECK_FALSE (editor.isInterestedInFileDrag ({ "/path/test.txt" }));
    editor.filesDropped (files, 100, 130);

    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 5000.0;
    while (processor.getUiBridge().getDocumentEpoch() == epoch && juce::Time::getMillisecondCounterHiRes() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);

    const auto current = processor.editorDocument();
    REQUIRE (processor.getUiBridge().getDocumentEpoch() != epoch);
    CHECK (current.settings.swing == Catch::Approx (48).margin (6));
    CHECK (current.settings.swingSubdivisionIndex == 0);
    CHECK (processor.getStandaloneTempoBpm() == Catch::Approx (131).margin (1));
    CHECK (current.settings.channelCount == Constants::maxChannels);
    CHECK (current.settings.stepCount == 32);
    CHECK (current.settings.channels[0].note == 36);
    CHECK (current.settings.channels[1].note == 38);
    CHECK (current.settings.channels[2].note == 42);
    CHECK (current.sources[0][0][0].enabled);
    CHECK (current.sources[0][1][4].enabled);
    CHECK (current.sources[0][2][1].enabled);
    CHECK (current.sources[0][2][4].enabled);
    CHECK_FALSE (current.sources[0][2][12].enabled);
    CHECK (current.sources[0][2][1].velocity < current.sources[0][2][3].velocity);
    CHECK (current.sources[0][2][25].roll == 2);
    CHECK (processor.isDocumentModified());
}

TEST_CASE ("Drum transcription fits the first 64 bars across all 16 pattern slots", "[drum-audio-import]")
{
    const juce::TemporaryFile file (".wav");
    writeDrumRecording (file.getFile(), 140, 44, 65, true);
    const auto result = importDrumAudio (file.getFile(), "Acetate.wav", 120.0);
    REQUIRE (result.error.isEmpty());
    CHECK (result.bpm == Catch::Approx (140.0));
    CHECK (result.bars == 64);
    CHECK (result.estimatedTempo);
    const auto json = nlohmann::json::parse (result.projectData);
    CHECK (json.at ("projectName") == "Acetate");
    CHECK (json.at ("stepCount") == 64);
    auto engine = std::make_unique<KickSnareHatEngine>();
    REQUIRE (engine->deserializeForPersistence (json));
    const auto document = engine->documentState();
    CHECK (document.sources[15][0][0].enabled);
    CHECK (document.sources[15][1][60].enabled);
    CHECK (document.sources[15][2][63].enabled);
    CHECK (document.settings.sourceSettings[15].stepCount == 64);
}

TEST_CASE ("A closed editor's pending drum transcription cannot replace the project after reopening", "[drum-audio-import][native-ui]")
{
    const juce::TemporaryFile older (".wav"), newer (".wav");
    writeDrumRecording (older.getFile(), 92.0, 24, 64, false);
    writeDrumRecording (newer.getFile(), 144.0, 16, 1, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    const auto epoch = processor.getUiBridge().getDocumentEpoch();
    {
        PluginEditor editor (processor);
        editor.filesDropped ({ older.getFile().getFullPathName() }, 100, 130);
    }
    PluginEditor editor (processor);
    editor.filesDropped ({ newer.getFile().getFullPathName() }, 100, 130);

    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 5000.0;
    while (processor.getUiBridge().getDocumentEpoch() == epoch && juce::Time::getMillisecondCounterHiRes() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);

    CHECK (processor.getUiBridge().getDocumentEpoch() == epoch + 1);
    CHECK (processor.getStandaloneTempoBpm() == Catch::Approx (144.0));
}

TEST_CASE ("Rack one-shots audition without edits and travel with the project", "[sample-browser][sound]")
{
    const auto extension = GENERATE (".wav", ".aif", ".mp3");
    const juce::TemporaryFile temp (extension);
    const auto path = temp.getFile();
    if (path.hasFileExtension ("mp3"))
    {
        // 90 ms of generated 400 Hz sine, mono MP3 at 22.05 kHz.
        juce::MemoryOutputStream bytes;
        REQUIRE (juce::Base64::convertFromBase64 (bytes, "SUQzBAAAAAAAI1RTU0UAAAAPAAADTGF2ZjYzLjE2LjEwMAAAAAAAAAAAAAAA//NwxAAAAAAAAAAAAEluZm8AAAAPAAAABgAAAykAWlpaWlpaWlpaWlpaWlpaWnt7e3t7e3t7e3t7e3t7e3t7nJycnJycnJycnJycnJycnL29vb29vb29vb29vb29vb293t7e3t7e3t7e3t7e3t7e3t7/////////////////////AAAAAExhdmM2My4yNAAAAAAAAAAAAAAAAALzfwAAAAAAAAMphVvL6AAAAAAAAAAAAAAAAAD/80DEABNgYohfTxgAAafbbfhD0POc0zTNNRrgWwAjAIwFsFWIeQs62eO8pR5EoCDi4Pg/wxwf8MSnn+UdoD/AjtAf4Edw/ynv6P4PgQEAQBAMA+D74EBA5v6FEkgMAhQwuJPju5IYnf/zQsQNF3FmbAucgADUfGXhiVMn1U6Y2SR8ZnGWx0YdCirpxUNGFkoWGhYT+KSEpCFvyAjMjKk1/kWIEYkVIr/5SIsRYxLpMmX/+Xi8iXS6DQV/4KiIKgqIjx3/9CkSWSWWSQf8zFcRUP/zQMQLEMBOXH/dAAIIwPAQwtEQwBAcxdIA8FikxqF8MFliS5nupYjaPJ91LO30/vvbrb+x2pIXQu/9nb+j+z9P7psU62oiEADMAZAFRgAcMAqAYDAzAQwwL4BGMK0CzzBHAX0wVQU///NCxCMZWFYYAV8AADUWFkowtYL+MMSCLDBDAGgwDIADMBbAYTAMwBcwBsAFBIAKXjT7Yzt/+ln39FPRYMu72/fV/qQrR2u/oV9xLQpq4uoCP/bIBhacxhYMmAxRNQ8ZNEppGcjhvMXl//NAxBkasYJ0y5x4AIeGIgoHyQyaKgSCb11qWGcANAC0JIwzWY40Qlotxh23V5WO/VRopCbP/tSJm6HL91a3f/++NUzu9GaDmLCx///8a1/v/UaDkBEQn/8BB0AmWDYFYPh1YaUCrhH/80LECQK4AbDhwBgAPE1MQU1FNC4xVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVVU="));
        REQUIRE (path.replaceWithData (bytes.getData(), bytes.getDataSize()));
    }
    else if (path.hasFileExtension ("aif"))
    {
        juce::AudioBuffer<float> audio (1, 2205);
        for (int i = 0; i < audio.getNumSamples(); ++i)
            audio.setSample (0, i, std::sin (static_cast<float> (i) * 0.1f));
        juce::AiffAudioFormat format;
        std::unique_ptr<juce::OutputStream> output = path.createOutputStream();
        auto writer = format.createWriterFor (output, juce::AudioFormatWriterOptions().withSampleRate (22050).withNumChannels (1).withBitsPerSample (16));
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()));
    }
    else writeWave (path, 120, 0, 2, 2);
    REQUIRE (isDrumAudioFile (path));
    UserSample hit;
    const auto result = SoundEngine::readOneShot (path, hit);
    CAPTURE (extension, result.getErrorMessage().toStdString());
    REQUIRE (result.wasOk());
    REQUIRE (hit.audio);
    REQUIRE (path.deleteFile());
    PluginProcessor processor;
    EditorController controller (processor);
    controller.command ("channel_sound", { 1, TrackSound::module, 0 });
    controller.command ("channel_sound", { 1, TrackSound::sample, 0 });
    const auto epoch = controller.state.documentEpoch;
    processor.markDocumentClean();
    REQUIRE (processor.setTrackSample (0, epoch, hit, true));
    CHECK_FALSE (processor.enginePersistenceState().contains ("userSamples"));
    CHECK_FALSE (processor.isDocumentModified());
    processor.clearSamplePreview();
    REQUIRE (controller.useSample (0, epoch, hit));
    CHECK (processor.isDocumentModified());
    const auto project = processor.enginePersistenceState();
    REQUIRE (project.contains ("userSamples"));
    CHECK (project.dump().find (path.getParentDirectory().getFullPathName().toStdString()) == std::string::npos);
    auto restored = std::make_unique<KickSnareHatEngine>();
    REQUIRE (restored->deserializeForPersistence (project));
    CHECK (restored->channelAt (0).userSample == hit);
    CHECK_FALSE (restored->channelAt (1).userSample.audio);
    auto legacy = project;
    CHECK (legacy["userSamples"][0].size() == 6);
    legacy.erase ("userSampleModes");
    REQUIRE (restored->deserializeForPersistence (legacy));
    restored->setChannelSound (0, TrackSound::sample, 3);
    CHECK_FALSE (restored->channelAt (0).userSample.matches (restored->channelAt (0).sound));
    REQUIRE (restored->deserializeForPersistence (project));
    restored->setChannelSound (0, TrackSound::sample, 3);
    CHECK (restored->channelAt (0).userSample.matches (restored->channelAt (0).sound));
    restored->setChannelSound (0, TrackSound::module, 0);
    CHECK_FALSE (restored->channelAt (0).userSample.matches (restored->channelAt (0).sound));
    CHECK (restored->channelAt (0).sound.current().sampleIndex == 3);
    restored->setChannelSound (0, TrackSound::module, UserSample::moduleIndex);
    CHECK (restored->channelAt (0).userSample.matches (restored->channelAt (0).sound));
    REQUIRE (restored->deserializeForPersistence (project));
    auto invalid = project;
    invalid["userSampleModes"][0] = 1;
    CHECK_FALSE (restored->deserializeForPersistence (invalid));
    invalid = project;
    invalid["userSamples"][0][5] = "bad!";
    CHECK_FALSE (restored->deserializeForPersistence (invalid));
    CHECK (restored->channelAt (0).userSample == hit);

    auto state = std::make_unique<PlaybackSnapshot>();
    restored->fillPlaybackSnapshot (*state);
    SoundEngine engine;
    engine.prepare (48000);
    juce::AudioBuffer<float> out (2, 24000);
    out.clear();
    SoundEngine::Block block (engine, out, *state, 120);
    block.triggerSound (0, 0, 127);
    block.finishTracks (false);
    block.finish();
    CHECK (out.getMagnitude (0, out.getNumSamples()) > 0.001f);
    controller.undo();
    CHECK_FALSE (controller.state.playback.channels[0].userSample.audio);
    controller.redo();
    CHECK (controller.state.playback.channels[0].userSample == hit);
    REQUIRE (controller.useSample (0, epoch, {}));
    CHECK_FALSE (processor.enginePersistenceState().contains ("userSamples"));
    controller.undo();
    CHECK (controller.state.playback.channels[0].userSample == hit);
    CHECK_FALSE (processor.setTrackSample (0, epoch + 1, hit, true));
}

TEST_CASE ("Sample browser follows the latest arrow key, cancels previews and commits once", "[sample-browser][native-ui]")
{
    const auto library = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("rack-audio", {});
    const juce::ScopeGuard cleanup { [&] { library.deleteRecursively(); } };
    const auto kicks = library.getChildFile ("Kicks");
    REQUIRE (kicks.createDirectory().wasOk());
    REQUIRE (library.getChildFile ("Claps").createDirectory().wasOk());
    writeWave (kicks.getChildFile ("Kick 10.wav"), 120, 0, 2, 2);
    writeWave (kicks.getChildFile ("Kick 2.wav"), 120, 0, 2, 3);
    juce::TemporaryFile settingsFile (".settings");
    juce::PropertiesFile::Options options;
    options.millisecondsBeforeSaving = -1;
    juce::PropertiesFile prefs (settingsFile.getFile(), options);
    prefs.setValue ("sampleRoot", library.getFullPathName());

    PluginProcessor processor;
    EditorController controller (processor);
    controller.command ("channel_sound", { 1, TrackSound::module, 0 });
    juce::ThreadPool pool (1);
    SampleBrowser browser (controller, prefs, pool);
    browser.setSize (814, 409);
    const auto drain = [&]
    {
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 3000;
        while (pool.getNumJobs() > 0 && juce::Time::getMillisecondCounterHiRes() < deadline)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    };
    browser.open (0);
    drain();
    juce::ListBox* folders = nullptr;
    juce::ListBox* files = nullptr;
    for (auto* child : browser.getChildren())
        if (auto* list = dynamic_cast<juce::ListBox*> (child))
            (list->getName() == "Sample folders" ? folders : files) = list;
    REQUIRE (folders);
    REQUIRE (files);
    REQUIRE (folders->getListBoxModel()->getNumRows() == 2);
    folders->selectRow (1);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    drain();
    CHECK (prefs.getValue ("sampleFolder") == kicks.getFullPathName());
    REQUIRE (files->getListBoxModel()->getNumRows() == 2);
    files->selectRow (0);
    drain();
    CHECK_FALSE (processor.enginePersistenceState().contains ("userSamples"));
    const auto dir = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (dir.isNotEmpty())
    {
        const auto capture = [&] (const char* name)
        {
            auto stream = juce::File (dir).getChildFile (name).createOutputStream();
            REQUIRE (stream);
            REQUIRE (juce::PNGImageFormat().writeImageToStream (browser.createComponentSnapshot (browser.getLocalBounds()), *stream));
        };
        capture ("samples.png");
        browser.setSize (1400, 800);
        capture ("samples-full.png");
        browser.setSize (814, 409);
    }
    browser.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
    CHECK_FALSE (controller.canUndo());
    browser.open (0);
    drain();
    browser.keyPressed (juce::KeyPress (juce::KeyPress::downKey));
    browser.keyPressed (juce::KeyPress (juce::KeyPress::downKey));
    browser.keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
    drain();
    CHECK_FALSE (browser.isVisible());
    CHECK (controller.state.playback.channels[0].userSample.name == "Kick 10");
    controller.undo();
    CHECK_FALSE (controller.state.playback.channels[0].userSample.audio);
    CHECK_FALSE (controller.canUndo());
    browser.open (0, kicks.getChildFile ("Kick 2.wav"));
    drain();
    CHECK (controller.state.playback.channels[0].userSample.name == "Kick 2");
}
