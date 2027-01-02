#include "helpers/native_ui_helpers.h"
#include <PluginEditor.h>
#include <ui/KshFooterMenu.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace ksh;
using namespace ksh::ui;

namespace
{
    juce::TextButton& phoneButton (NativeEditor& editor, const juce::String& label)
    {
        std::function<juce::TextButton* (juce::Component&)> find = [&] (juce::Component& parent) -> juce::TextButton*
        {
            for (auto* child : parent.getChildren())
            {
                if (!child->isVisible())
                    continue;
                if (auto* button = dynamic_cast<juce::TextButton*> (child); button && (button->getTitle() == label || button->getButtonText() == label))
                    return button;
                if (auto* nested = find (*child))
                    return nested;
            }
            return nullptr;
        };
        if (auto* result = find (editor))
            return *result;
        FAIL ("Missing phone button: " + label.toStdString());
        throw std::runtime_error ("Missing phone button");
    }

    PatternGrid& phoneGrid (NativeEditor& editor)
    {
        if (auto* grid = findPatternGrid (editor))
            return *grid;
        throw std::runtime_error ("Missing phone grid");
    }

    juce::MouseEvent phoneEvent (juce::Component& component, juce::Point<float> point, juce::Point<float> origin,
                                int modifiers = juce::ModifierKeys::leftButtonModifier, int clicks = 1)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), point, juce::ModifierKeys (modifiers), 1, 0, 0, 0, 0, &component, &component, now, origin, now, clicks, point.getDistanceFrom (origin) > 0 };
    }

    void capturePhone (NativeEditor& editor, const juce::String& name)
    {
        const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
        if (directory.isEmpty())
            return;
        juce::File root (directory);
        REQUIRE (root.createDirectory().wasOk());
        auto stream = root.getChildFile (name + ".png").createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (stream->setPosition (0));
        REQUIRE (stream->truncate().wasOk());
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), *stream));
    }

    StepPager& openPhoneStepPager (NativeEditor& editor)
    {
        auto* popup = editor.findChildWithID ("stepPagerPopup");
        REQUIRE (popup != nullptr);
        if (!popup->isVisible())
            phoneButton (editor, "Switch step page").onClick();
        CHECK (popup->isVisible());
        auto* pager = dynamic_cast<StepPager*> (popup->findChildWithID ("stepPager"));
        REQUIRE (pager != nullptr);
        REQUIRE (pager->isVisible());
        return *pager;
    }

    void showPhoneStepPage (NativeEditor& editor, int page)
    {
        auto& pager = openPhoneStepPager (editor);
        auto& target = dynamic_cast<juce::Button&> (*pager.getChildComponent (page));
        REQUIRE (target.isVisible());
        target.onClick();
        CHECK_FALSE (pager.isVisible());
    }
}

TEST_CASE ("The step pager selects contiguous views without editing the pattern", "[native-ui][step-pager]")
{
    const bool tablet = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (tablet ? juce::AudioProcessor::wrapperType_AudioUnitv3
                                                       : juce::AudioProcessor::wrapperType_Undefined);
    struct Transport final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override { return position; }
        PositionInfo position;
    } transport;
    PluginProcessor processor;
    processor.prepareToPlay (48000.0, 64);
    processor.setPlayHead (&transport);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::TemporaryFile settingsFile (".settings");
    NativeEditor editor (processor, std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {}));
    editor.layout.touchTracks = tablet;
    editor.setCompactViewport (false, 814, 409, !tablet);
    editor.setSize (Layout::fullWidth, juce::roundToInt (editor.layout.height()));
    const auto& grid = phoneGrid (editor);
    auto* pager = dynamic_cast<StepPager*> (editor.findChildWithID ("stepPager"));
    REQUIRE (pager != nullptr);
    CHECK_FALSE (pager->isVisible());
    const auto settingsBeforePaging = phoneButton (editor, "Settings").getBounds();

    editor.controller.command ("source_steps", { 1, 60 });
    for (int track = 0; track < 7; ++track)
    {
        editor.controller.command ("channel_loop_length", { track + 1, 60, 1 });
        for (int step = track; step < 60; step += 4 + track)
            editor.controller.command ("cell", { 1, track + 1, step + 1, 1, 80 });
    }
    editor.controller.command ("cell", { 1, 1, 1, 1, 73 });
    editor.controller.command ("cell", { 1, 1, 17, 1, 104 });
    editor.setSize (Layout::fullWidth, juce::roundToInt (editor.layout.height()));
    processor.markDocumentClean();
    REQUIRE (pager->isVisible());
    CHECK (pager->getNumChildComponents() == Layout::maxStepPages + 1);
    auto* follow = dynamic_cast<juce::Button*> (pager->findChildWithID ("followPlayback"));
    REQUIRE (follow != nullptr);
    CHECK (follow->getHeight() == pager->getHeight());
    const auto& settings = phoneButton (editor, "Settings");
    CHECK (settings.getBounds() == settingsBeforePaging);
    CHECK (editor.layout.hasFooter());
    CHECK (phoneButton (editor, "Grid").getX() > pager->getRight());
    CHECK (settings.getX() > phoneButton (editor, "Grid").getRight());
    CHECK (pager->getY() == settings.getY());
    CHECK (follow->getWidth() == Layout::touchTarget);
    CHECK (grid.layout.visibleSteps() == 60);
    const float initialWidth = grid.layout.cellWidth();
    auto gesture = [&] (int start, int end, int clicks = 1)
    {
        const auto from = pager->getChildComponent (start)->getBounds().toFloat().getCentre();
        const auto to = pager->getChildComponent (end)->getBounds().toFloat().getCentre();
        pager->mouseDown (phoneEvent (*pager, from, from, juce::ModifierKeys::leftButtonModifier, clicks));
        if (from != to)
            pager->mouseDrag (phoneEvent (*pager, to, from));
        pager->mouseUp (phoneEvent (*pager, to, from, 0, clicks));
    };

    gesture (3, 3);
    const auto clickDeadline = juce::Time::getMillisecondCounterHiRes() + juce::MouseEvent::getDoubleClickTimeout() + 500;
    while (pager->isInteracting() && juce::Time::getMillisecondCounterHiRes() < clickDeadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    CHECK (grid.layout.firstStep == 48);
    CHECK (grid.layout.visibleSteps() == 12);
    CHECK (grid.layout.cellWidth() > initialWidth);
    CHECK (grid.layout.at (grid.layout.cell ({ 0, 59 }).getCentre()) == Location { 0, 59 });
    CHECK (grid.loopHandleBounds (0, false).isEmpty());
    CHECK_FALSE (grid.loopHandleBounds (0, true).isEmpty());
    gesture (2, 1);
    CHECK (grid.layout.firstStep == 16);
    CHECK (grid.layout.visibleSteps() == 32);
    CHECK (grid.loopHandleBounds (0, true).isEmpty());
    capturePhone (editor, tablet ? "ipad-step-pager" : "desktop-step-pager");
    follow->onClick();
    CHECK (follow->getToggleState());
    CHECK (grid.layout.firstStep == 16);
    CHECK (grid.layout.visibleSteps() == 32);
    gesture (2, 2);
    CHECK (grid.layout.firstStep == 16);
    CHECK (grid.layout.visibleSteps() == 32);
    gesture (2, 2, 2);
    CHECK (grid.layout.firstStep == 16);
    CHECK (grid.layout.visibleSteps() == 32);
    CHECK (follow->getToggleState());
    transport.position.setBpm (120.0);
    transport.position.setIsPlaying (true);
    juce::AudioBuffer<float> audio (2, 64);
    juce::MidiBuffer midi;
    const auto playAt = [&] (int step, int displayedStep, int velocity)
    {
        transport.position.setPpqPosition (step * 0.25);
        midi.clear();
        processor.processBlock (audio, midi);
        CHECK (processor.getCurrentStepForUi() == displayedStep);
        CHECK (std::ranges::any_of (midi, [velocity] (const auto& event)
        {
            const auto message = event.getMessage();
            return message.isNoteOn() && message.getVelocity() == velocity;
        }));
    };
    playAt (0, 17, 104);
    pager->updatePlayback (processor.getCurrentStepForUi());
    const auto onBeat = pager->createComponentSnapshot (pager->getLocalBounds());
    transport.position.setPpqPosition (0.22);
    midi.clear();
    processor.processBlock (audio, midi);
    REQUIRE (processor.getCurrentStepForUi() == 17);
    pager->updatePlayback (processor.getCurrentStepForUi());
    const auto offBeat = pager->createComponentSnapshot (pager->getLocalBounds());
    const int outlineX = pager->getChildComponent (1)->getBounds().getCentreX();
    bool outlinePulsed = false;
    for (int y = 0; y < pager->getHeight() / 2 - 9; ++y)
        outlinePulsed |= onBeat.getPixelAt (outlineX, y).getBrightness() > offBeat.getPixelAt (outlineX, y).getBrightness();
    CHECK (outlinePulsed);
    playAt (32, 17, 104);
    gesture (1, 1);
    gesture (1, 1, 2);
    playAt (0, 1, 73);
    CHECK (grid.layout.firstStep == 16);
    CHECK (grid.layout.visibleSteps() == 32);
    follow->onClick();
    CHECK_FALSE (follow->getToggleState());
    gesture (0, 3);
    CHECK (grid.layout.firstStep == 0);
    CHECK (grid.layout.visibleSteps() == 60);
    CHECK_FALSE (processor.isDocumentModified());
    editor.controller.command ("source_steps", { 1, 16 });
    CHECK_FALSE (pager->isVisible());
    CHECK (settings.getBounds() == settingsBeforePaging);
}

#if JUCE_MAC
TEST_CASE ("Wide Mode keeps step size across a continuous 32-step view", "[native-ui][step-pager]")
{
    const auto wrapper = GENERATE (juce::AudioProcessor::wrapperType_Standalone,
                                   juce::AudioProcessor::wrapperType_AudioUnit, juce::AudioProcessor::wrapperType_VST3);
    juce::AudioProcessor::setTypeOfNextNewPlugin (wrapper);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::TemporaryFile settingsFile (".settings");
    juce::PropertiesFile::Options options;
    options.millisecondsBeforeSaving = -1;
    auto preferences = std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), options);
    PluginEditor window (processor, false, preferences);
    auto* editor = dynamic_cast<NativeEditor*> (window.getChildComponent (0));
    REQUIRE (editor != nullptr);
    auto* pager = dynamic_cast<StepPager*> (editor->findChildWithID ("stepPager"));
    REQUIRE (pager != nullptr);
    const auto standard = editor->layout;
    const auto windowBounds = window.getLocalBounds();
    const int zoom = processor.getUserUiScalePercent();
    const auto choosePage = [&] (int page)
    {
        dynamic_cast<juce::Button&> (*pager->getChildComponent (page)).onClick();
    };
    const auto gesture = [&] (int start, int end, int clicks = 1)
    {
        const auto from = pager->getChildComponent (start)->getBounds().toFloat().getCentre();
        const auto to = pager->getChildComponent (end)->getBounds().toFloat().getCentre();
        pager->mouseDown (phoneEvent (*pager, from, from, juce::ModifierKeys::leftButtonModifier, clicks));
        if (from != to)
            pager->mouseDrag (phoneEvent (*pager, to, from));
        pager->mouseUp (phoneEvent (*pager, to, from, 0, clicks));
    };

    editor->controller.command ("source_steps", { 1, 64 });
    choosePage (1);
    REQUIRE (editor->layout.firstStep == 16);
    const auto& firstPattern = phoneButton (*editor, "Select pattern 1");
    const auto& secondPattern = phoneButton (*editor, "Select pattern 2");
    const auto& undo = phoneButton (*editor, "undo");
    const auto& generate = phoneButton (*editor, "Generate");
    const auto& record = phoneButton (*editor, "Arm Record");
    const auto& mutes = phoneButton (*editor, "Mute Mode");
    const auto& settings = phoneButton (*editor, "Settings");
    const auto& saveProjectAs = phoneButton (*editor, "SAVE AS");
    const auto swing = std::ranges::find_if (editor->getChildren(), [] (const auto* child) { return child->getTitle() == "Swing amount"; });
    REQUIRE (swing != editor->getChildren().end());
    const auto swingGap = [&] { return (*swing)->getX() - saveProjectAs.getRight(); };
    const int ordinarySwingGap = swingGap();
    const auto preview = std::ranges::find_if (editor->getChildren(), [] (const auto* child) { return dynamic_cast<const PreviewPanel*> (child) != nullptr; });
    REQUIRE (preview != editor->getChildren().end());
    const auto inspectorChildren = (*preview)->getChildren();
    const auto velocity = std::ranges::find_if (inspectorChildren, [] (const auto* child) { return child->getTitle() == "Selected velocity offset"; });
    const auto remove = std::ranges::find_if (inspectorChildren, [] (const auto* child) { return child->getProperties()["icon"].toString() == "clear"; });
    REQUIRE (velocity != inspectorChildren.end());
    REQUIRE (remove != inspectorChildren.end());
    const auto inspectorInputs = [&]
    {
        return (*velocity)->getBounds().getUnion ((*remove)->getBounds());
    };
    const auto ordinaryInputs = inspectorInputs();
    const auto controlBounds = [&]
    {
        return std::array { firstPattern.getBounds(), secondPattern.getBounds(), undo.getBounds(),
                            generate.getBounds(), record.getBounds(), settings.getBounds(), pager->getBounds(), mutes.getBounds() };
    };
    const auto ordinaryBounds = controlBounds();
    processor.markDocumentClean();
    editor->setWideMode (true);
    CHECK (preferences->getBoolValue ("wideMode"));
    CHECK (editor->layout.visibleTracks() == 8);
    CHECK (editor->layout.visibleSteps() == 32);
    CHECK (editor->layout.gridWidth() == Catch::Approx (standard.gridWidth() * 2.0f));
    CHECK (editor->layout.height() == Catch::Approx (standard.height()));
    CHECK (editor->layout.cellWidth() == Catch::Approx (standard.cellWidth()));
    CHECK (secondPattern.getX() - firstPattern.getRight() == Layout::headerLineGap);
    CHECK (generate.getX() - undo.getRight() > ordinaryBounds[3].getX() - ordinaryBounds[2].getRight());
    CHECK (record.getX() - mutes.getRight() > ordinaryBounds[4].getX() - ordinaryBounds[7].getRight());
    CHECK (settings.getX() - pager->getRight() > ordinaryBounds[5].getX() - ordinaryBounds[6].getRight());
    CHECK (swingGap() > ordinarySwingGap);
    CHECK (swingGap() <= ordinarySwingGap + 12);
    CHECK (inspectorInputs().getWidth() > ordinaryInputs.getWidth());
    CHECK (inspectorInputs().getWidth() < ordinaryInputs.getWidth() + 80);
    CHECK (std::abs (inspectorInputs().getCentreX() - editor->getWidth() / 2) <= 4);
    const auto& grid = phoneGrid (*editor);
    CHECK (grid.layout.cell ({ 0, 15 }).getRight() == Catch::Approx (grid.layout.cell ({ 0, 16 }).getX()));
    CHECK (grid.layout.at (grid.layout.cell ({ 0, 16 }).getCentre()) == Location { 0, 16 });
    CHECK (processor.getUserUiScalePercent() == zoom);
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        CHECK (window.getWidth() <= display->userBounds.getWidth());

    gesture (1, 3);
    CHECK (grid.layout.firstStep == 16);
    CHECK (grid.layout.visibleSteps() == 48);
    gesture (2, 2);
    gesture (2, 2, 2);
    CHECK (pager->getDescription().contains ("Looping visible steps"));
    CHECK (grid.layout.firstStep == 16);
    CHECK (grid.layout.visibleSteps() == 48);
    gesture (2, 2);
    gesture (2, 2, 2);
    CHECK_FALSE (pager->getDescription().contains ("Looping visible steps"));

    choosePage (3);
    CHECK (grid.layout.firstStep == 32);
    CHECK (grid.layout.visibleSteps() == 32);
    editor->setTallMode (true);
    CHECK (grid.layout.visibleTracks() == 16);
    CHECK (grid.layout.visibleSteps() == 32);
    CHECK (grid.layout.cellWidth() == Catch::Approx (standard.cellWidth()));
    capturePhone (*editor, wrapper == juce::AudioProcessor::wrapperType_Standalone ? "standalone-wide-and-tall" : "plugin-wide-and-tall");

    editor->setTallMode (false);
    editor->setWideMode (false);
    CHECK (window.getLocalBounds() == windowBounds);
    CHECK (controlBounds() == ordinaryBounds);
    CHECK (grid.layout.firstStep == 16);
    CHECK (grid.layout.visibleSteps() == 16);
    CHECK_FALSE (processor.isDocumentModified());

    editor->controller.command ("source_steps", { 1, 48 });
    editor->setWideMode (true);
    choosePage (2);
    CHECK (grid.layout.firstStep == 16);
    CHECK (grid.layout.visibleSteps() == 32);
    editor->controller.command ("source_steps", { 1, 16 });
    CHECK (grid.layout.firstStep == 0);
    CHECK (grid.layout.visibleSteps() == 16);
    CHECK (grid.layout.cellWidth() == Catch::Approx (standard.cellWidth()));
}
#endif

TEST_CASE ("Page follow works with host playback and waits for an active grid edit", "[native-ui][step-pager]")
{
    const bool compact = GENERATE (false, true);
    struct Transport final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override { return position; }
        PositionInfo position;
    } transport;
    PluginProcessor processor;
    processor.prepareToPlay (48000.0, 64);
    processor.setPlayHead (&transport);
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, 48 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_loop_length", { 1, 48, 1 }));
    juce::TemporaryFile settingsFile (".settings");
    NativeEditor editor (processor, std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {}));
    if (compact)
        editor.setCompactViewport (true, 814, 409);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.setVisible (true);
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    auto& grid = phoneGrid (editor);
    const auto toggle = [&]
    {
        if (compact)
        {
            auto& pager = openPhoneStepPager (editor);
            auto& follow = dynamic_cast<juce::Button&> (*pager.findChildWithID ("followPlayback"));
            follow.onClick();
            CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
        }
        else
        {
            auto& pager = *editor.findChildWithID ("stepPager");
            auto& showFirst = dynamic_cast<juce::Button&> (*pager.getChildComponent (0));
            showFirst.onClick();
            auto& follow = dynamic_cast<juce::Button&> (*pager.findChildWithID ("followPlayback"));
            follow.onClick();
        }
    };
    toggle();
    transport.position.setBpm (120.0);
    transport.position.setIsPlaying (true);
    juce::AudioBuffer<float> audio (2, 64);
    juce::MidiBuffer midi;
    const auto playAt = [&] (int step)
    {
        transport.position.setPpqPosition (step * 0.25);
        midi.clear();
        processor.processBlock (audio, midi);
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 500.0;
        while (editor.controller.playingStep != step + 1 && juce::Time::getMillisecondCounterHiRes() < deadline)
        {
            juce::Thread::sleep (10);
            juce::Timer::callPendingTimersSynchronously();
        }
        REQUIRE (editor.controller.playingStep == step + 1);
    };
    playAt (16);
    CHECK (grid.layout.firstStep == 16);
    CHECK (grid.layout.visibleSteps() == 16);
    const auto first = grid.layout.cell ({ 0, 16 }).getCentre();
    const auto last = grid.layout.cell ({ 0, 18 }).getCentre();
    grid.mouseDown (phoneEvent (grid, first, first));
    grid.mouseDrag (phoneEvent (grid, last, first));
    REQUIRE (grid.hasActiveGesture());
    playAt (32);
    CHECK (grid.layout.firstStep == 16);
    grid.mouseUp (phoneEvent (grid, last, first, 0));
    playAt (33);
    CHECK (grid.layout.firstStep == 32);
    playAt (0);
    CHECK (grid.layout.firstStep == 0);
    editor.controller.command ("channel_sound", { 1, 0, 0 }, "Add kick");
    phoneButton (editor, "Mod track 1").onClick();
    phoneButton (editor, "Filter").onClick();
    REQUIRE (grid.drawCanFollow());
    playAt (16);
    REQUIRE (grid.layout.firstStep == 16);
    REQUIRE (grid.drawCanFollow());
    const auto point = grid.velocityDrawingBounds().getCentre();
    grid.mouseDown (phoneEvent (grid, point, point));
    playAt (32);
    CHECK (grid.layout.firstStep == 16);
    grid.mouseUp (phoneEvent (grid, point, point, 0));
    playAt (33);
    CHECK (grid.layout.firstStep == 32);
    CHECK (grid.drawCanFollow());
    playAt (0);
    CHECK (grid.layout.firstStep == 0);
    grid.finishVelocityDrawing();
    toggle();
    playAt (16);
    CHECK (grid.layout.firstStep == 0);
}

TEST_CASE ("An iPad AUv3 viewport transition preserves modal state and restores grid access", "[native-ui][auv3][resize]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_AudioUnitv3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    const auto setCompact = [&] (bool compact)
    {
        editor.setCompactViewport (compact, 814, 390, false);
        editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    };
    auto& grid = phoneGrid (editor);
    NoteChooser* chooser = nullptr;
    DiscardChanges* discard = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (auto* noteChooser = dynamic_cast<NoteChooser*> (child)) chooser = noteChooser;
        if (auto* discardDialog = dynamic_cast<DiscardChanges*> (child)) discard = discardDialog;
    }
    REQUIRE (chooser != nullptr);
    REQUIRE (discard != nullptr);
    setCompact (true);

    SECTION ("A dismissed overlay stays closed")
    {
        editor.confirmDiscardingChanges ([] { FAIL ("Unexpected project replacement"); });
        REQUIRE (discard->isVisible());
        discard->dismiss();
        setCompact (false);
        CHECK_FALSE (chooser->isVisible());
        CHECK_FALSE (discard->isVisible());
    }
    SECTION ("An open note chooser can still be dismissed after expansion")
    {
        REQUIRE (grid.trackTitle (0) != nullptr);
        grid.noteChooserRequested (0, *grid.trackTitle (0));
        REQUIRE (chooser->isVisible());
        CHECK (grid.isVisible());
        CHECK_FALSE (chooser->isAlwaysOnTop());
        setCompact (false);
        CHECK (chooser->isVisible());
        CHECK (chooser->isAlwaysOnTop());
        CHECK (chooser->getBounds() == editor.getLocalBounds());
        CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
        CHECK_FALSE (chooser->isVisible());
        CHECK_FALSE (discard->isVisible());
    }
    SECTION ("An anchored color callout closes when its viewport changes")
    {
        REQUIRE (grid.trackTitle (0) != nullptr);
        grid.trackColourRequested (0, *grid.trackTitle (0));
        auto* callout = dynamic_cast<juce::CallOutBox*> (juce::Component::getCurrentlyModalComponent());
        REQUIRE (callout != nullptr);
        editor.sync();
        CHECK (callout->isVisible());
        setCompact (false);
        CHECK (juce::Component::getCurrentlyModalComponent() == nullptr);
        for (auto* child : editor.getChildren())
            CHECK (dynamic_cast<juce::CallOutBox*> (child) == nullptr);
    }

    CHECK (grid.isVisible());
    const auto cell = grid.layout.cell ({ 0, 0 }).getCentre();
    const auto initiallyEnabled = editor.controller.cell ({ 0, 0 }).enabled;
    grid.mouseDown (phoneEvent (grid, cell, cell));
    grid.mouseUp (phoneEvent (grid, cell, cell, 0));
    CHECK (editor.controller.cell ({ 0, 0 }).enabled != initiallyEnabled);
}

TEST_CASE ("iPhone landscape fits eight channels sixteen steps and the inspector", "[native-ui][iphone][render]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    REQUIRE (processor.dispatchUiEngineCommand ("channels", { 8 }));
    const std::array<const char*, 8> names { "Kick", "Snare", "Hat", "Open", "Clap", "Rim", "Tom", "Perc" };
    for (int ch = 0; ch < 8; ++ch)
    {
        REQUIRE (processor.dispatchUiEngineCommand ("channel_label", { ch + 1, names[static_cast<size_t> (ch)] }));
        for (int s = 0; s < 16; ++s)
            if ((s + ch) % (ch % 4 + 2) == 0)
                REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, ch + 1, s + 1, 1, 75 + (s * 7 + ch * 11) % 52, 100, 1, 1, 1 }));
    }
    juce::TemporaryFile settingsFile (".settings");
    auto layoutPrefs = std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {});
    layoutPrefs->setValue ("iphoneVisibleTracks", 8);
    NativeEditor editor (processor, layoutPrefs);
    editor.setCompactViewport (true, 814, 409);
    editor.setSize (814, 409);
    editor.controller.selected.set (0);
    editor.controller.selected.set (4);
    editor.sync();
    auto& grid = phoneGrid (editor);
    CHECK (grid.isVisible());
    CHECK (grid.layout.cellWidth() >= 42.0f);
    CHECK (grid.layout.cellHeight() >= 33.0f);
    CHECK (gridBoundsInEditor (grid).getY() == Layout::compactHeaderHeight);
    CHECK (gridBoundsInEditor (grid).getBottom() + Layout::compactInspectorHeight == editor.getHeight());
    for (int ch = 0; ch < 8; ++ch)
        for (int s = 0; s < 16; ++s)
        {
            const Location location { ch, s };
            const auto bounds = grid.layout.cell (location);
            CHECK (grid.layout.at (bounds.getCentre()) == location);
            CHECK (grid.getLocalBounds().toFloat().contains (bounds));
        }
    for (auto* child : editor.getChildren())
    {
        if (!child->isVisible())
            continue;
        CHECK (editor.getLocalBounds().contains (child->getBounds()));
        if (auto* inspector = dynamic_cast<PreviewPanel*> (child))
        {
            CHECK (inspector->getHeight() == Layout::compactInspectorHeight);
            for (auto* control : inspector->getChildren())
                if (control->isVisible())
                    CHECK (inspector->getLocalBounds().contains (control->getBounds()));
        }
    }
    capturePhone (editor, "iphone-16-inspector");
    auto& tempoButton = dynamic_cast<GestureButton&> (phoneButton (editor, "Set tempo"));
    CHECK (tempoButton.getButtonText() == "120 BPM");
    CHECK (tempoButton.getProperties().contains ("transport"));
    const auto startTempo = tempoButton.getLocalBounds().toFloat().getCentre();
    const auto endTempo = startTempo.translated (0, -40);
    const int fine = juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier;
    tempoButton.mouseDown (phoneEvent (tempoButton, startTempo, startTempo, fine));
    tempoButton.mouseDrag (phoneEvent (tempoButton, endTempo, startTempo, fine));
    tempoButton.mouseUp (phoneEvent (tempoButton, endTempo, startTempo, 0));
    CHECK (processor.getStandaloneTempoBpm() == 124.0);
    editor.controller.undo();
    CHECK (processor.getStandaloneTempoBpm() == 120.0);
    CHECK (tempoButton.getY() == 0);
    tempoButton.onClick();
    CHECK (grid.isVisible());
    juce::Slider* fader = nullptr;
    for (auto* child : editor.getChildren())
        if (child->isVisible() && child->getTitle() == "Tempo")
            for (auto* control : child->getChildren())
                if (control->getTitle() == "Tempo BPM fader")
                    fader = dynamic_cast<juce::Slider*> (control);
    REQUIRE (fader != nullptr);
    CHECK (fader->isVisible());
    CHECK (fader->getTextBoxPosition() == juce::Slider::NoTextBox);
    CHECK (fader->getWidth() < editor.getWidth() / 2);
    CHECK (fader->getSliderSnapsToMousePosition());
    fader->setValue (168, juce::sendNotificationSync);
    CHECK (processor.getStandaloneTempoBpm() == 168.0);
    phoneButton (editor, "Increase tempo by 1 BPM").onClick();
    CHECK (processor.getStandaloneTempoBpm() == 169.0);
    phoneButton (editor, "Decrease tempo by 1 BPM").onClick();
    CHECK (processor.getStandaloneTempoBpm() == 168.0);
    CHECK (phoneButton (editor, "Tap Tempo").getHeight() >= 44);
    fader->setValue (222, juce::sendNotificationSync);
    CHECK (tempoButton.getButtonText() == "222 BPM");
    capturePhone (editor, "iphone-tempo");
    fader->setValue (168, juce::sendNotificationSync);
    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (fader->getParentComponent()->isVisible());
    CHECK (grid.isVisible());
    CHECK (tempoButton.getButtonText() == "168 BPM");
    auto& menu = phoneButton (editor, "Open menu");
    const auto menuBounds = menu.getBounds();
    CHECK_FALSE (menu.getProperties().contains ("dropdown"));
    CHECK (menu.getProperties()["icon"].toString() == "menu");
    CHECK_FALSE (menu.getToggleState());
    menu.onClick();
    CHECK_FALSE (grid.isVisible());
    for (const auto* tab : { "Project", "Feel", "Settings", "About" })
    {
        phoneButton (editor, tab).onClick();
        if (juce::String (tab) == "Project")
        {
            CHECK (phoneButton (editor, "Load").getRight() < phoneButton (editor, "New").getX());
            CHECK (phoneButton (editor, "Save as").getRight() < phoneButton (editor, "Save").getX());
        }
        CHECK (menu.getBounds() == menuBounds);
        CHECK (menu.getToggleState());
        CHECK (menu.getButtonText().isEmpty());
        for (auto* child : editor.getChildren())
            if (child->isVisible())
            {
                CHECK (editor.getLocalBounds().contains (child->getBounds()));
                if (child->getY() < Layout::compactHeaderHeight)
                    CHECK (child->getAlpha() == Catch::Approx (child == &menu ? 1.0f : 0.10f).margin (0.002f));
            }
        capturePhone (editor, "iphone-panel-" + juce::String (tab).toLowerCase());
    }
    auto& backdrop = phoneButton (editor, "Background tone");
    CHECK (phoneButton (editor, "Text brightness").isVisible());
    const juce::Point<int> motifCentre { editor.getWidth() * 3 / 4, editor.getHeight() / 2 };
    CHECK (backdrop.getScreenBounds().contains (editor.localPointToGlobal (motifCentre)));
    phoneButton (editor, "Close menu").onClick();
    CHECK (grid.isVisible());
    CHECK_FALSE (menu.getToggleState());
    {
        auto* trigger = dynamic_cast<TrackTriggerButton*> (grid.trackTitle (0));
        REQUIRE (trigger);
        REQUIRE (trigger->allowColourPickerHold);
        trigger->showColourPicker();
        phoneButton (editor, "Track colors").onClick();
        editor.sync();
        auto* form = dynamic_cast<ColorSchemeControls*> (editor.findChildWithID ("colorSchemes"));
        REQUIRE (form);
        REQUIRE (form->isVisible());
        CHECK_FALSE (form->save.isEnabled());
        form->prepare (true);
        CHECK (form->cloud.getToggleState());
        form->device.onClick();
        CHECK_FALSE (form->cloud.getToggleState());
        CHECK (form->getLocalBounds().contains (form->save.getBounds()));
        CHECK_FALSE (form->name.getBounds().intersects (form->device.getBounds()));
        form->name.setText ("Evening");
        form->name.onTextChange();
        CHECK (form->save.isEnabled());
        capturePhone (editor, "iphone-colors");
        form->close.onClick();
        CHECK_FALSE (form->isVisible());
    }
    grid.channelSettings (1);
    CHECK (grid.isVisible());
    auto& trackSettings = phoneButton (editor, "Settings channel 2");
    grid.openTrackPlayback (1);
    auto& direction = phoneButton (editor, "Playback direction");
    CHECK (direction.getX() > trackSettings.getRight());
    for (const auto& [mode, label] : std::array {
             std::pair { PlaybackMode::reverse, "Reverse" },
             std::pair { PlaybackMode::ping_pong, "Forward ping-pong" },
             std::pair { PlaybackMode::reverse_ping_pong, "Reverse ping-pong" },
             std::pair { PlaybackMode::normal, "Forward" } })
    {
        direction.onClick();
        CHECK (editor.controller.state.playback.channels[1].playbackMode == mode);
        CHECK (direction.getButtonText() == label);
    }
    capturePhone (editor, "iphone-panel-channel");
    trackSettings.onClick();
    auto& patternBank = phoneButton (editor, "Pattern bank");
    const auto patternBankBounds = patternBank.getBounds();
    patternBank.onClick();
    CHECK (patternBank.getBounds() == patternBankBounds);
    CHECK (patternBank.getToggleState());
    for (auto* child : editor.getChildren())
        if (child->isVisible() && child->getY() < Layout::compactHeaderHeight)
            CHECK (child->getAlpha() == Catch::Approx (child == &patternBank ? 1.0f : 0.10f).margin (0.002f));
    CHECK_FALSE (grid.isVisible());
    CHECK (phoneButton (editor, "Muted Pattern").getButtonText() == "Muted Pattern");
    auto* bank = phoneButton (editor, "Choose pattern 1").getParentComponent();
    REQUIRE (bank != nullptr);
    CHECK (bank->getBounds() == editor.getLocalBounds().withTrimmedTop (Layout::compactHeaderHeight));
    std::vector<juce::Rectangle<int>> padBounds;
    for (int i = 1; i <= 16; ++i)
    {
        const auto bounds = phoneButton (editor, "Choose pattern " + juce::String (i)).getBounds();
        CHECK (bank->getLocalBounds().contains (bounds));
        CHECK (bounds.getWidth() >= 88);
        CHECK (bounds.getHeight() >= 120);
        for (const auto& other : padBounds)
            CHECK_FALSE (other.intersects (bounds));
        padBounds.push_back (bounds);
    }
    CHECK (padBounds.back().getRight() == bank->getWidth() - 12);
    capturePhone (editor, "iphone-pattern-bank");
    phoneButton (editor, "Muted Pattern").onClick();
    CHECK (editor.controller.source() == -1);
    CHECK (grid.isVisible());
    CHECK (patternBank.getButtonText() == "M");
    CHECK (patternBank.getBounds() == patternBankBounds);
    patternBank.onClick();
    phoneButton (editor, "Choose pattern 16").onClick();
    CHECK (phoneButton (editor, "Pattern bank").getButtonText() == "16");
    phoneButton (editor, "Pattern bank").onClick();
    phoneButton (editor, "Choose pattern 2").onClick();
    CHECK (phoneButton (editor, "Pattern bank").getButtonText() == "2");
    CHECK (editor.controller.source() == 1);
    CHECK (grid.isVisible());
    editor.controller.selectLatched = true;
    phoneButton (editor, "Pattern bank").onClick();
    phoneButton (editor, "Choose pattern 1").onClick();
    CHECK (editor.controller.source() == 0);
    CHECK (editor.controller.copySource == -1);
    CHECK (grid.isVisible());
    phoneButton (editor, "Pattern bank").onClick();
    for (auto* child : bank->getChildren())
        if (child->getTitle() == "Close pattern picker")
            CHECK_FALSE (child->isVisible());
    juce::Component& sourceTile = phoneButton (editor, "Choose pattern 1");
    const auto tileCentre = sourceTile.getLocalBounds().getCentre().toFloat();
    sourceTile.mouseDown (phoneEvent (sourceTile, tileCentre, tileCentre));
    const auto now = juce::Time::getCurrentTime();
    sourceTile.mouseUp ({ juce::Desktop::getInstance().getMainMouseSource(), tileCentre, juce::ModifierKeys(),
                          1, 0, 0, 0, 0, &sourceTile, &sourceTile, now, tileCentre, now - juce::RelativeTime::milliseconds (600), 1, false });
    REQUIRE (phoneButton (editor, "Cancel copy").isVisible());
    CHECK (patternBank.getToggleState());
    CHECK_FALSE (phoneButton (editor, "Duplicate pattern").isEnabled());
    phoneButton (editor, "Choose pattern 3").onClick();
    REQUIRE (phoneButton (editor, "Copy to P3").isEnabled());
    phoneButton (editor, "Copy to P3").onClick();
    CHECK (editor.controller.source() == 2);
    CHECK (editor.controller.state.playback.sources[2] == editor.controller.state.playback.sources[0]);
    patternBank.onClick();
    patternBank.onClick();
    CHECK_FALSE (patternBank.getToggleState());
    CHECK (grid.isVisible());

    patternBank.onClick();
    auto& stayOpen = phoneButton (editor, "Keep window open");
    CHECK_FALSE (stayOpen.getToggleState());
    stayOpen.setToggleState (true, juce::sendNotificationSync);
    phoneButton (editor, "Choose pattern 5").onClick();
    CHECK (editor.controller.source() == 4);
    CHECK (phoneButton (editor, "Choose pattern 5").getToggleState());
    CHECK_FALSE (grid.isVisible());
    phoneButton (editor, "Muted Pattern").onClick();
    CHECK (editor.controller.source() == -1);
    CHECK (patternBank.getToggleState());
    patternBank.onClick();
    CHECK (grid.isVisible());
    patternBank.onClick();
    CHECK (stayOpen.getToggleState());
    stayOpen.setToggleState (false, juce::sendNotificationSync);
    phoneButton (editor, "Choose pattern 3").onClick();
    CHECK (grid.isVisible());

    editor.setCompactViewport (false, 1338, 900);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    CHECK (phoneButton (editor, "NEW").isVisible());
    for (auto* child : editor.getChildren())
        if (child->getTitle() == "Open controls" || child->getTitle() == "Pattern picker")
            CHECK_FALSE (child->isVisible());
    Layout fullLayout;
    fullLayout.channels = Layout::defaultVisibleTracks;
    CHECK (grid.layout.gridLeft() == Catch::Approx (fullLayout.gridLeft()));
}

TEST_CASE ("iPhone Capture opens the pads and exposes a larger target to finish the take", "[native-ui][iphone][jam]")
{
    const bool addMidiChord = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::TemporaryFile settingsFile (".settings");
    auto prefs = std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {});
    prefs->setValue ("visiblePadsOnly", false); // Exercise all 12 pads and Capture expansion to 16.
    NativeEditor editor (processor, prefs);
    editor.setCompactViewport (true, 814, 390);
    editor.setSize (814, 390);
    auto& jam = phoneButton (editor, "Capture");
    auto& pads = phoneButton (editor, "Show pads");
    juce::Component* inputRoll = nullptr;
    for (auto* child : editor.getChildren())
        if (child->getTitle() == "Capture input roll")
            inputRoll = child;
    REQUIRE (inputRoll != nullptr);
    CHECK_FALSE (inputRoll->isVisible());
    const auto waitPulse = [&jam] { return static_cast<float> (jam.getProperties()["jamWaitPulse"]); };
    CHECK (jam.isVisible());
    CHECK (jam.getButtonText().isEmpty());
    CHECK (jam.getX() > phoneButton (editor, "redo").getRight());
    CHECK (pads.getX() > jam.getRight());
    processor.setStandaloneTransportPlaying (true);
    jam.onClick();
    CHECK (jam.getTitle() == "Capture waiting for first hit");
    const float initialPulse = waitPulse();
    CHECK (initialPulse > 0.0f);
    juce::Thread::sleep (120);
    editor.sync();
    CHECK (waitPulse() > 0.0f);
    CHECK (std::abs (waitPulse() - initialPulse) > 0.01f);
    CHECK (pads.getToggleState());
    CHECK_FALSE (processor.isStandaloneTransportPlaying());
    jam.onClick();
    CHECK (jam.getTitle() == "Capture");
    CHECK (waitPulse() == Catch::Approx (0.0f));
    CHECK_FALSE (pads.getToggleState());
    CHECK_FALSE (editor.controller.canUndo());

    jam.onClick();
    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK (jam.getTitle() == "Capture");
    CHECK_FALSE (pads.getToggleState());
    CHECK_FALSE (editor.controller.canUndo());

    pads.setToggleState (true, juce::sendNotificationSync);
    jam.onClick();
    REQUIRE (jam.getToggleState());
    pads.setToggleState (false, juce::sendNotificationSync);
    CHECK_FALSE (jam.getToggleState());
    CHECK_FALSE (pads.getToggleState());
    CHECK_FALSE (processor.pollJamCapture());
    CHECK_FALSE (inputRoll->isVisible());

    pads.setToggleState (true, juce::sendNotificationSync);
    auto& velocity = phoneButton (editor, "Pad velocity mode");
    auto* strip = velocity.getParentComponent();
    const auto& controls = strip->getChildren();
    const auto finishControl = std::find_if (controls.begin(), controls.end(), [] (auto* child) { return child->getTitle() == "Finish Capture"; });
    REQUIRE (finishControl != controls.end());
    auto* finish = dynamic_cast<TrackTriggerButton*> (*finishControl);
    REQUIRE (finish != nullptr);
    const auto performanceBounds = [&]
    {
        std::array<juce::Rectangle<int>, 9> bounds;
        for (int ch = 0; ch < 8; ++ch)
        {
            const auto& pad = phoneButton (editor, "Trigger channel " + juce::String (ch + 1));
            bounds[static_cast<size_t> (ch)] = editor.getLocalArea (&pad, pad.getLocalBounds());
        }
        bounds.back() = editor.getLocalArea (&velocity, velocity.getLocalBounds());
        return bounds;
    };
    const auto idleBounds = performanceBounds();
    CHECK_FALSE (finish->isVisible());
    jam.onClick();
    CHECK_FALSE (finish->isVisible());
    CHECK (performanceBounds() == idleBounds);
    const auto& upperPad = phoneButton (editor, "Trigger channel 12");
    const auto& lowerPad = phoneButton (editor, "Trigger channel 4");
    REQUIRE (editor.keyPressed (juce::KeyPress ('a', {}, 'a')));
    editor.sync();
    REQUIRE (finish->isVisible());
    REQUIRE (inputRoll->isVisible());
    CHECK (inputRoll->getBottom() == strip->getY());
    REQUIRE (processor.getJamHitsForUi().size() == 1);
    CHECK (processor.getJamHitsForUi().front().track == 0);
    CHECK (waitPulse() == Catch::Approx (0.0f));
    CHECK (jam.getTitle() == "Capture recording");
    CHECK (performanceBounds() == idleBounds);
    CHECK (velocity.getY() == upperPad.getY());
    CHECK (velocity.getHeight() == upperPad.getHeight());
    CHECK (finish->getY() == lowerPad.getY());
    CHECK (finish->getHeight() == lowerPad.getHeight());
    CHECK (finish->getX() == velocity.getX());
    CHECK (finish->getWidth() == velocity.getWidth());
    CHECK (velocity.getWidth() > 56);
    const auto artworkWidth = [] (juce::TextButton& button)
    {
        const auto image = button.createComponentSnapshot (button.getLocalBounds());
        int width = 0;
        for (int x = 0; x < image.getWidth(); ++x)
            if (image.getPixelAt (x, image.getHeight() / 2).getAlpha() > 128)
                ++width;
        return width;
    };
    const int velocityWidth = artworkWidth (velocity), stopWidth = artworkWidth (*finish);
    CHECK (velocityWidth <= stopWidth);
    CHECK (velocityWidth >= stopWidth - 2);
    for (auto* button : std::array<juce::TextButton*, 2> { &velocity, finish })
    {
        CHECK (button->getX() > upperPad.getRight());
        CHECK (strip->getLocalBounds().contains (button->getBounds()));
        CHECK (strip->getComponentAt (button->getBounds().reduced (1).getTopLeft()) == button);
        CHECK (strip->getComponentAt (button->getBounds().getBottomRight().translated (-2, -2)) == button);
    }
    CHECK (jam.isVisible());
    capturePhone (editor, "iphone-jam-stop-pad");
    if (addMidiChord)
    {
        const double timestamp = (processor.getJamHitsForUi().front().timestampMs + 1.0) / 1000.0;
        for (int pitch = 60; pitch < 75; ++pitch)
        {
            auto note = juce::MidiMessage::noteOn (1, pitch, static_cast<juce::uint8> (92));
            note.setTimeStamp (timestamp);
            processor.captureStandaloneMidiInput (note);
        }
    }
    juce::Thread::sleep (850);
    finish->onClick();
    CHECK_FALSE (finish->isVisible());
    CHECK_FALSE (inputRoll->isVisible());
    if (addMidiChord)
    {
        CHECK (editor.layout.channels == Constants::maxChannels);
        CHECK (phoneButton (editor, "Trigger channel 16").isVisible());
    }
    else
        CHECK (performanceBounds() == idleBounds);
    CHECK (processor.isStandaloneTransportPlaying());
    CHECK (editor.controller.cell ({ 0, 0 }).enabled);
}

TEST_CASE ("Capture closes Generate and keeps it unavailable until the take ends", "[native-ui][jam]")
{
    const bool compact = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    if (compact)
        editor.setCompactViewport (true, 814, 390);
    editor.setSize (compact ? 814 : Layout::fullWidth, compact ? 390 : Layout::fullHeight);

    if (compact) phoneButton (editor, "Open pattern settings").onClick();
    auto& generate = phoneButton (editor, "Generate");
    auto& jam = phoneButton (editor, "Capture");
    generate.onClick();
    REQUIRE (generate.getToggleState());
    jam.onClick();
    REQUIRE (jam.getToggleState());
    CHECK_FALSE (generate.getToggleState());
    CHECK_FALSE (generate.isEnabled());

    REQUIRE (editor.keyPressed (juce::KeyPress ('a', {}, 'a')));
    editor.sync();
    REQUIRE (jam.getTitle() == "Capture recording");
    generate.onClick();
    CHECK (jam.getToggleState());
    CHECK_FALSE (generate.getToggleState());
    CHECK_FALSE (generate.isEnabled());

    jam.onClick();
    CHECK_FALSE (jam.getToggleState());
    REQUIRE (generate.isEnabled());
    generate.onClick();
    CHECK (generate.getToggleState());
}

TEST_CASE ("Capture, Pads and Arm Record settle on the Capture stop press", "[native-ui][jam][render]")
{
    const bool compact = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    if (compact)
        editor.setCompactViewport (true, 814, 390);
    editor.setSize (compact ? 814 : Layout::fullWidth, compact ? 390 : Layout::fullHeight);
    editor.sync();

    auto& jam = phoneButton (editor, "Capture");
    auto& pads = phoneButton (editor, "Show pads");
    auto& record = phoneButton (editor, "Arm Record");
    jam.onClick();
    REQUIRE (jam.getToggleState());
    REQUIRE (pads.getToggleState());
    REQUIRE_FALSE (record.isEnabled());
    auto* strip = phoneButton (editor, "Pad velocity mode").getParentComponent();

    juce::Component& jamTarget = jam;
    const auto point = jam.getLocalBounds().toFloat().getCentre();
    jamTarget.mouseDown (phoneEvent (jam, point, point));
    REQUIRE (jam.isDown());
    CHECK_FALSE (jam.getToggleState());
    CHECK_FALSE (pads.getToggleState());
    CHECK_FALSE (strip->isVisible());
    CHECK (record.isEnabled());
    CHECK_FALSE (record.getToggleState());
    const auto held = jam.createComponentSnapshot (jam.getLocalBounds());

    jamTarget.mouseUp (phoneEvent (jam, point, point, 0));
    jam.setState (juce::Button::buttonOver); // Compare with the pointer still over the button.
    const auto released = jam.createComponentSnapshot (jam.getLocalBounds());
    bool unchanged = true;
    for (int y = 0; y < held.getHeight() && unchanged; ++y)
        for (int x = 0; x < held.getWidth() && unchanged; ++x)
            unchanged = held.getPixelAt (x, y) == released.getPixelAt (x, y);
    CHECK (unchanged);
}

TEST_CASE ("The desktop and iPad footer pad finishes Capture on press", "[native-ui][jam]")
{
    const bool touch = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    processor.showStandaloneMidiOutputMenu = [] (juce::Component&) {};
    juce::TemporaryFile settingsFile (".settings");
    NativeEditor editor (processor, std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {}));
    editor.layout.touchTracks = touch;
    editor.layout.reverseTracks = touch;
    editor.layout.firstTrack = touch ? editor.layout.maxFirstTrack() : 0;
    editor.setSize (Layout::fullWidth, Layout::fullHeight);
    editor.sync();

    juce::Component* help = nullptr;
    juce::Component* inputRoll = nullptr;
    TrackTriggerButton* finish = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (child->getTitle() == "Control help")
            help = child;
        if (child->getTitle() == "Capture input roll")
            inputRoll = child;
        if (child->getTitle() == "Finish Capture")
            finish = dynamic_cast<TrackTriggerButton*> (child);
    }
    REQUIRE (help != nullptr);
    REQUIRE (inputRoll != nullptr);
    REQUIRE (finish != nullptr);
    const auto footer = help->getBounds();
    editor.controller.command ("source_steps", { 1, 64 });
    editor.sync();
    CHECK (help->getWidth() < footer.getWidth());
    const auto& settings = phoneButton (editor, "Settings");
    CHECK (finish->getButtonText() == "STOP");
    CHECK (finish->getProperties()["shortcutHint"].toString() == (touch ? "" : "Space"));
    CHECK (help->isVisible() == !touch);
    CHECK_FALSE (finish->isVisible());
    auto& jam = phoneButton (editor, "Capture");
    jam.onClick();
    CHECK_FALSE (finish->isVisible());
    CHECK (static_cast<float> (jam.getProperties()["jamWaitPulse"]) > 0.0f);
    const auto& grid = phoneGrid (editor);
    REQUIRE (inputRoll->getBounds() == gridBoundsInEditor (grid));
    const auto waiting = inputRoll->createComponentSnapshot (inputRoll->getLocalBounds());
    CHECK (waiting.getPixelAt (0, waiting.getHeight() / 2).isTransparent());
    CHECK (waiting.getPixelAt (waiting.getWidth() / 2, 0).isTransparent());
    REQUIRE (editor.keyPressed (juce::KeyPress ('a', {}, 'a')));
    editor.sync();
    const auto running = inputRoll->createComponentSnapshot (inputRoll->getLocalBounds());
    const auto hitArtwork = grid.layout.cellArtwork (grid.layout.cell ({ 0, grid.layout.firstStep }));
    const int hitY = juce::roundToInt (hitArtwork.getCentreY());
    const int adjacentY = juce::roundToInt (grid.layout.cell ({ 1, grid.layout.firstStep }).getCentreY());
    int changedPixels = 0;
    bool changedAdjacentTrack = false;
    for (int x = 0; x < running.getWidth(); ++x)
    {
        changedPixels += running.getPixelAt (x, hitY) != waiting.getPixelAt (x, hitY);
        changedAdjacentTrack |= running.getPixelAt (x, adjacentY) != waiting.getPixelAt (x, adjacentY);
    }
    CHECK (changedPixels >= hitArtwork.getWidth() * 0.75f);
    CHECK (changedPixels <= hitArtwork.getWidth() + 4.0f);
    CHECK_FALSE (changedAdjacentTrack);
    REQUIRE (finish->isVisible());
    CHECK (static_cast<float> (jam.getProperties()["jamWaitPulse"]) == Catch::Approx (0.0f));
    CHECK_FALSE (help->isVisible());
    CHECK (finish->getBounds() == footer);
    CHECK (finish->getRight() < settings.getX());
    CHECK (settings.isVisible());
    juce::Thread::sleep (850);

    editor.sync();
    const auto moving = inputRoll->createComponentSnapshot (inputRoll->getLocalBounds());
    const int startX = juce::roundToInt (hitArtwork.getCentreX());
    CHECK (moving.getPixelAt (startX, hitY) == waiting.getPixelAt (startX, hitY));
    bool foundMovingHit = false;
    for (int x = startX + 2 * juce::roundToInt (hitArtwork.getWidth()); x < moving.getWidth(); ++x)
        if (moving.getPixelAt (x, hitY) != running.getPixelAt (x, hitY))
            foundMovingHit = true;
    CHECK (foundMovingHit);
    capturePhone (editor, touch ? "ipad-jam-footer" : "desktop-jam-footer");

    const auto point = finish->getLocalBounds().toFloat().getCentre();
    finish->mouseDown (phoneEvent (*finish, point, point));
    CHECK_FALSE (finish->isVisible());
    CHECK (help->isVisible() == !touch);
    CHECK (processor.isStandaloneTransportPlaying());
    CHECK (editor.controller.cell ({ 0, 0 }).enabled);
}

TEST_CASE ("Capture shortcuts finish capture and stop loop playback", "[native-ui][jam]")
{
    using juce::KeyPress;
    const auto [finishKey, stopKey] = GENERATE (std::pair (KeyPress::spaceKey, KeyPress::escapeKey),
                                              std::pair (KeyPress::returnKey, KeyPress::spaceKey),
                                              std::pair (KeyPress::escapeKey, KeyPress::stopKey),
                                              std::pair (KeyPress::stopKey, KeyPress::escapeKey));
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    auto& jam = phoneButton (editor, "Capture");
    auto& pads = phoneButton (editor, "Show pads");
    jam.onClick();
    REQUIRE (editor.keyPressed (juce::KeyPress ('a', {}, 'a')));
    editor.sync();
    REQUIRE (jam.getTitle() == "Capture recording");
    juce::Thread::sleep (850); // A one-bar take at the maximum tempo needs at least 800 ms.

    REQUIRE (editor.keyPressed (KeyPress (finishKey)));
    CHECK (jam.getTitle() == "Capture");
    CHECK_FALSE (pads.getToggleState());
    CHECK (processor.isStandaloneTransportPlaying());
    CHECK (editor.controller.cell ({ 0, 0 }).enabled);
    REQUIRE (editor.keyPressed (KeyPress (stopKey)));
    CHECK_FALSE (processor.isStandaloneTransportPlaying());
    CHECK (editor.controller.cell ({ 0, 0 }).enabled);
    REQUIRE (editor.controller.canUndo());
    editor.controller.undo();
    CHECK_FALSE (editor.controller.cell ({ 0, 0 }).enabled);
}

TEST_CASE ("Capture shortcuts take precedence over focused controls", "[native-ui][jam]")
{
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
        SKIP ("Keyboard focus requires a display.");

    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    editor.setSize (814, 390);
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    editor.setVisible (true);
    auto& jam = phoneButton (editor, "Capture");
    juce::TextEditor field;
    editor.addAndMakeVisible (field);
    field.setBounds (20, 20, 120, 30);
    bool submitted = false;
    bool escaped = false;
    field.onReturnKey = [&] { submitted = true; };
    field.onEscapeKey = [&] { escaped = true; };

    jam.onClick();
    REQUIRE (editor.keyPressed (juce::KeyPress ('a', {}, 'a')));
    field.grabKeyboardFocus();
    auto* messages = juce::MessageManager::getInstance();
    messages->runDispatchLoopUntil (850); // Allow a full bar at the maximum tempo.
    // JUCE reports focus to Desktop listeners asynchronously, sometimes after window activation.
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 2000.0;
    while ((!field.hasKeyboardFocus (false) || !field.isReadOnly()) && juce::Time::getMillisecondCounterHiRes() < deadline)
        messages->runDispatchLoopUntil (10);

    REQUIRE (field.hasKeyboardFocus (false));
    REQUIRE (field.isReadOnly());
    REQUIRE (editor.getPeer()->handleKeyPress (juce::KeyPress (juce::KeyPress::returnKey)));
    messages->runDispatchLoopUntil (25);
    CHECK (jam.getTitle() == "Capture");
    CHECK_FALSE (submitted);
    CHECK_FALSE (field.isReadOnly());
    REQUIRE (processor.isStandaloneTransportPlaying());
    REQUIRE (editor.getPeer()->handleKeyPress (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (processor.isStandaloneTransportPlaying());
    CHECK_FALSE (escaped);
}

TEST_CASE ("The header tempo keeps unchanged digits in place", "[native-ui][tempo]")
{
    LookAndFeel look;
    juce::TextButton button;
    button.setSize (64, GENERATE (32, 64));
    button.getProperties().set ("transport", true);
    button.getProperties().set ("tempoReadout", true);
    const auto render = [&] (int bpm)
    {
        button.setButtonText (juce::String (bpm) + " BPM");
        juce::Image image (juce::Image::ARGB, button.getWidth(), button.getHeight(), true);
        juce::Graphics graphics (image);
        look.drawButtonText (graphics, button, false, false);
        return image;
    };
    const auto first = render (40);
    bool leftDigitVisible = false;
    for (int y = 0; y < first.getHeight() / 2; ++y)
        for (int x = 0; x < first.getWidth() / 2; ++x)
            leftDigitVisible |= first.getPixelAt (x, y).getAlpha() > 0;
    REQUIRE (leftDigitVisible);
    for (int bpm = 41; bpm <= 49; ++bpm)
    {
        CAPTURE (bpm);
        const auto current = render (bpm);
        bool leftDigitMoved = false;
        for (int y = 0; y < current.getHeight(); ++y)
            for (int x = 0; x < current.getWidth() / 2 - 2; ++x)
                leftDigitMoved |= current.getPixelAt (x, y) != first.getPixelAt (x, y);
        CHECK_FALSE (leftDigitMoved);
    }
}

TEST_CASE ("Double-clicking the header tempo focuses and selects its input", "[native-ui][tempo]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::TemporaryFile settingsFile (".settings");
    NativeEditor editor (processor, std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {}));
    if (GENERATE (false, true))
        editor.setCompactViewport (true, 814, 409);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    editor.setVisible (true);
    auto* messages = juce::MessageManager::getInstance();
    messages->runDispatchLoopUntil (25);
    auto& button = dynamic_cast<GestureButton&> (phoneButton (editor, "Set tempo"));
    const auto point = button.getLocalBounds().toFloat().getCentre();
    const auto click = [&] (int count)
    {
        button.mouseDown (phoneEvent (button, point, point, juce::ModifierKeys::leftButtonModifier, count));
        button.mouseUp (phoneEvent (button, point, point, 0, count));
    };
    click (1);
    CHECK (editor.getComponentAt (button.getBounds().getCentre()) == &button);
    click (2);
    auto* input = dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent());
    REQUIRE (input != nullptr);
    REQUIRE (editor.isParentOf (input));
    CHECK (input->getHighlightedRegion() == juce::Range<int> (0, input->getTotalNumChars()));
    input->setText ("137", false);
    REQUIRE (input->keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 1000.0;
    while (!juce::approximatelyEqual (processor.getStandaloneTempoBpm(), 137.0)
           && juce::Time::getMillisecondCounterHiRes() < deadline)
        messages->runDispatchLoopUntil (25);
    CHECK (processor.getStandaloneTempoBpm() == Catch::Approx (137));
}

TEST_CASE ("Desktop and iPad standalone share a tempo popup", "[native-ui][tempo][touch]")
{
    const std::string_view viewport = GENERATE ("desktop", "ipad", "compact-ipad");
    const bool desktop = viewport == "desktop";
    const bool compact = viewport == "compact-ipad";
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    editor.layout.touchTracks = !desktop;
    if (compact)
        editor.setCompactViewport (true, 1024, 480, false);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.sync();

    auto& button = phoneButton (editor, "Set tempo");
    CHECK (button.getButtonText() == "120 BPM");
    button.onClick();
    auto& plus = phoneButton (editor, "Increase tempo by 1 BPM");
    auto& minus = phoneButton (editor, "Decrease tempo by 1 BPM");
    auto& tap = phoneButton (editor, "Tap Tempo");
    CHECK (tap.getButtonText() == "Tap");
    auto* popup = plus.getParentComponent();
    REQUIRE (popup != nullptr);
    CHECK (popup->isVisible());
    CHECK (plus.getWidth() >= 44);
    CHECK (plus.getWidth() == plus.getHeight());
    CHECK (minus.getWidth() == plus.getWidth());
    CHECK (minus.getHeight() == plus.getHeight());
    CHECK (tap.getHeight() == plus.getHeight());
    juce::Slider* fader = nullptr;
    for (auto* child : popup->getChildren())
        if (child->getTitle() == "Tempo BPM fader")
            fader = dynamic_cast<juce::Slider*> (child);
    REQUIRE (fader != nullptr);
    CHECK (fader->getSliderSnapsToMousePosition());
    fader->setValue (299, juce::sendNotificationSync);
    plus.onClick();
    CHECK (processor.getStandaloneTempoBpm() == 300.0);
    CHECK_FALSE (plus.isEnabled());
    minus.onClick();
    CHECK (processor.getStandaloneTempoBpm() == 299.0);
    CHECK (plus.isEnabled());
    CHECK (popup->isVisible());
    if (desktop)
    {
        const auto hit = [&]
        {
            const double now = juce::Time::getMillisecondCounterHiRes();
            tap.onClick();
            return now;
        };
        const auto first = hit();
        juce::Thread::sleep (320);
        hit();
        CHECK (processor.getStandaloneTempoBpm() == 299.0);
        juce::Thread::sleep (320);
        const auto third = hit();
        CHECK (processor.getStandaloneTempoBpm() == Catch::Approx (120000.0 / (third - first)).margin (2.0));
        juce::Thread::sleep (560);
        const auto fourth = hit();
        CHECK (processor.getStandaloneTempoBpm() == Catch::Approx (180000.0 / (fourth - first)).margin (2.0));
        juce::Thread::sleep (3050);
        const double beforeNewTaps = processor.getStandaloneTempoBpm();
        hit();
        juce::Thread::sleep (300);
        hit();
        CHECK (processor.getStandaloneTempoBpm() == Catch::Approx (beforeNewTaps));
        fader->setValue (299, juce::sendNotificationSync);
        juce::Thread::sleep (300);
        hit();
        CHECK (processor.getStandaloneTempoBpm() == 299.0);
    }
    if (!compact)
        capturePhone (editor, desktop ? "desktop-tempo" : "ipad-tempo");
    popup->mouseDown (phoneEvent (*popup, { 0, 0 }, { 0, 0 }));
    CHECK_FALSE (popup->isVisible());
    CHECK (button.getButtonText() == "299 BPM");
    const auto centre = button.getLocalBounds().toFloat().getCentre();
    const auto lower = centre.translated (0, 40);
    const auto upper = centre.translated (0, -20);
    auto& scrub = dynamic_cast<GestureButton&> (button);
    scrub.mouseDown (phoneEvent (scrub, centre, centre));
    scrub.mouseDrag (phoneEvent (scrub, lower, centre));
    CHECK (processor.getStandaloneTempoBpm() == 279.0);
    scrub.mouseDrag (phoneEvent (scrub, upper, centre));
    scrub.mouseUp (phoneEvent (scrub, upper, centre, 0));
    CHECK (processor.getStandaloneTempoBpm() == 300.0);
    CHECK_FALSE (popup->isVisible());
    scrub.mouseDown (phoneEvent (scrub, centre, centre));
    scrub.mouseUp (phoneEvent (scrub, centre, centre, 0));
    CHECK (popup->isVisible());
}

TEST_CASE ("Compact Prob shows grid cycle strips only on tall steps", "[native-ui][iphone][auv3]")
{
    const int height = GENERATE (390, 460, 500);
    const bool tall = height == 500;
    const bool tablet = GENERATE (false, true);
    if (tablet)
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_AudioUnitv3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 90, 50, 4, 5, 1 }));
    juce::TemporaryFile settingsFile (".settings");
    auto layoutPrefs = std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {});
    layoutPrefs->setValue ("iphoneVisibleTracks", 8);
    NativeEditor editor (processor, layoutPrefs);
    editor.layout.touchTracks = tablet;
    editor.setCompactViewport (true, 814, height, !tablet);
    editor.setSize (814, height);
    auto& chance = phoneButton (editor, "Prob editing layer");
    CHECK (chance.getButtonText() == "Prob");
    CHECK (chance.getProperties()["shortcutHint"].toString().isEmpty());
    CHECK (phoneButton (editor, "Select modifier").getProperties()["shortcutHint"].toString().isEmpty());
    auto& grid = phoneGrid (editor);
    CycleEditor* cycle = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* preview = dynamic_cast<PreviewPanel*> (child))
            for (auto* control : preview->getChildren())
            {
                if (auto* candidate = dynamic_cast<CycleEditor*> (control))
                    cycle = candidate;
                if (auto* button = dynamic_cast<juce::TextButton*> (control))
                    CHECK (button->getButtonText() != "Cycle");
            }
    REQUIRE (cycle != nullptr);
    CHECK (cycle->isVisible());
    CHECK_FALSE (cycle->isEnabled());
    CHECK (grid.displayLayer() == Layer::velocity);
    chance.onClick();

    CHECK (grid.layout.showsGridCycleStrip() == tall);
    const auto bounds = grid.cellBounds ({ 0, 2 });
    const auto point = juce::Point<float> (bounds.getCentreX(), bounds.getY() + bounds.getHeight() * 0.9f);
    if (!tall)
    {
        grid.mouseDown (phoneEvent (grid, point, point));
        CHECK (grid.hasActiveGesture());
        grid.cancelGesture();
        editor.controller.selectLatched = true;
    }
    grid.mouseDown (phoneEvent (grid, point, point, juce::ModifierKeys::rightButtonModifier));
    grid.mouseUp (phoneEvent (grid, point, point, 0));
    grid.cancelGesture();
    grid.mouseDown (phoneEvent (grid, point, point));
    grid.mouseUp (phoneEvent (grid, point, point, 0));
    CHECK (editor.controller.selection() == std::vector<Location> { { 0, 2 } });
    CHECK_FALSE (editor.controller.canUndo());
    CHECK_FALSE (grid.hasActiveGesture());
    CHECK (cycle->isEnabled());
    capturePhone (editor, tablet ? "compact-auv3-cycle-footer" : "iphone-cycle-footer");
    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    for (auto* child : grid.getChildren())
        if (child->getTitle() == "Step presets")
            CHECK_FALSE (child->isVisible());
    if (tall)
    {
        editor.setCompactViewport (true, 814, height, !tablet, 814.0f, 0.8f);
        CHECK_FALSE (grid.layout.showsGridCycleStrip());
    }
}

TEST_CASE ("The iPhone Cycle widget briefly reveals Probability and Cycle across the short grid", "[native-ui][iphone][cycle]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::TemporaryFile settingsFile (".settings");
    auto layoutPrefs = std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {});
    layoutPrefs->setValue ("iphoneVisibleTracks", 8);
    NativeEditor editor (processor, layoutPrefs);
    editor.setCompactViewport (true, 814, 390);
    editor.setSize (814, 390);
    const Location selected { 0, 2 }, other { 1, 4 }, splitStep { 2, 6 };
    const Cell plain { .enabled = true, .velocity = 95, .probability = 50, .cycle = 4, .cycleMask = 5 };
    auto split = plain;
    split.roll = 2;
    split.splitGates[0].setCycle (2, 1);
    split.splitGates[1].setCycle (2, 2);
    editor.controller.begin ("Seed steps");
    editor.controller.editCell (selected, plain);
    editor.controller.editCell (other, plain);
    editor.controller.editCell (splitStep, split);
    editor.controller.commit();
    editor.controller.selected.set (static_cast<size_t> (selected.key()));
    editor.controller.layer = Layer::velocity;
    editor.sync();

    auto& grid = phoneGrid (editor);
    REQUIRE_FALSE (grid.layout.showsGridCycleStrip());
    const auto sample = [&] (Location location, float x, float y)
    {
        const auto cell = grid.layout.cellArtwork (grid.cellBounds (location));
        const auto area = juce::Rectangle<int> (juce::roundToInt (cell.getX() + x * cell.getWidth()),
                                               juce::roundToInt (cell.getY() + y * cell.getHeight()), 1, 1);
        return grid.createComponentSnapshot (area).getPixelAt (0, 0);
    };
    const auto before = sample (other, 0.125f, 0.81f);
    CHECK (sample (other, 0.375f, 0.81f) == before);

    juce::Component* beat = nullptr;
    juce::Component* handle = nullptr;
    for (auto* panel : editor.getChildren())
        if (dynamic_cast<PreviewPanel*> (panel) != nullptr)
            for (auto* control : panel->getChildren())
                if (auto* cycle = dynamic_cast<CycleEditor*> (control))
                    for (auto* child : cycle->getChildren())
                    {
                        if (auto* button = dynamic_cast<juce::TextButton*> (child); button && button->getButtonText() == "2")
                            beat = button;
                        if (child->getTitle() == "Cycle length")
                            handle = child;
                    }
    REQUIRE (beat != nullptr);
    REQUIRE (handle != nullptr);
    for (auto* child : beat->getParentComponent()->getChildren())
        if (dynamic_cast<juce::TextButton*> (child))
            CHECK_FALSE (child->getBounds().intersects (handle->getBounds()));
    const auto beatCentre = beat->getLocalBounds().getCentre().toFloat();
    const auto handleCentre = handle->getLocalBounds().getCentre().toFloat();

    beat->mouseDown (phoneEvent (*beat, beatCentre, beatCentre));
    const auto lit = sample (other, 0.125f, 0.81f);
    const auto unlit = sample (other, 0.375f, 0.81f);
    CHECK (lit.getBrightness() > unlit.getBrightness());
    CHECK (sample (other, 0.50f, 0.50f).getBrightness() > sample (other, 0.50f, 0.20f).getBrightness());
    CHECK (sample (splitStep, 0.16f, 0.81f).getBrightness() > sample (splitStep, 0.34f, 0.81f).getBrightness());
    CHECK (sample (splitStep, 0.66f, 0.81f).getBrightness() < sample (splitStep, 0.84f, 0.81f).getBrightness());
    beat->mouseUp (phoneEvent (*beat, beatCentre, beatCentre));
    CHECK (sample (other, 0.125f, 0.81f) == lit);
    CHECK (grid.displayLayer() == Layer::velocity);

    const auto finishReveal = [&]
    {
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 1500.0;
        do
        {
            juce::Thread::sleep (20);
            juce::Timer::callPendingTimersSynchronously();
        } while (sample (other, 0.125f, 0.81f) != before && juce::Time::getMillisecondCounterHiRes() < deadline);
        CHECK (sample (other, 0.125f, 0.81f) == before);
    };
    finishReveal();

    handle->mouseDown (phoneEvent (*handle, handleCentre, handleCentre));
    CHECK (sample (other, 0.125f, 0.81f) == lit);
    handle->mouseUp (phoneEvent (*handle, handleCentre, handleCentre, 0));
    CHECK (sample (other, 0.375f, 0.81f) == unlit);
    CHECK (grid.displayLayer() == Layer::velocity);
}

TEST_CASE ("iPhone presets and manual span edits work across page boundaries", "[native-ui][iphone][triplets]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, 32 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 15, 1, 90 }));
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    editor.setCompactViewport (true, 814, 390);
    editor.setSize (814, 390);
    const Location step { 0, 14 };
    editor.controller.selected.set (static_cast<size_t> (step.key()));
    editor.sync();

    auto& rhythm = phoneButton (editor, "Span / Split");
    editor.setTransform (juce::AffineTransform::scale (0.78f));
    rhythm.onClick();
    auto& quarterTriplet = phoneButton (editor, "Quarter triplet");
    REQUIRE (quarterTriplet.isEnabled());
    auto* popup = quarterTriplet.getParentComponent();
    REQUIRE (popup != nullptr);
    CHECK (std::ranges::count_if (popup->getChildren(), [] (const auto* child) { return child->isVisible(); }) == 8);
    for (const auto& preset : rhythmPresets)
    {
        const auto& button = phoneButton (editor, preset.label);
        CHECK (static_cast<float> (button.getHeight()) * 0.78f >= 42.0f);
        CHECK (static_cast<float> (button.getWidth()) * 0.78f >= 42.0f);
    }
    quarterTriplet.onClick();
    CHECK_FALSE (popup->isVisible());
    CHECK (editor.controller.cell (step).span == 8);
    CHECK (editor.controller.cell (step).roll == 3);

    showPhoneStepPage (editor, 1);
    auto& grid = phoneGrid (editor);
    REQUIRE (grid.layout.firstStep == 16);
    editor.controller.selected.set (static_cast<size_t> (step.key()));
    editor.sync();
    rhythm.onClick();
    CHECK (quarterTriplet.getToggleState());
    REQUIRE (popup->isVisible());
    ValueControl* span = nullptr;
    for (auto* control : popup->getChildren())
        if (control->getTitle() == "Selected span")
            span = dynamic_cast<ValueControl*> (control);
    REQUIRE (span != nullptr);
    CHECK (span->getY() > quarterTriplet.getBottom());
    CHECK (span->value == 8);
    capturePhone (editor, "iphone-step-presets");
    auto accessibility = span->createAccessibilityHandler();
    accessibility->getValueInterface()->setValue (7);
    CHECK (editor.controller.cell (step).span == 7);
    CHECK (editor.controller.cell (step).roll == 3);
    editor.controller.undo();
    CHECK (editor.controller.cell (step).span == 8);
    rhythm.onClick();
    CHECK_FALSE (popup->isVisible());
}

TEST_CASE ("A second pointer cannot change or end an active grid edit", "[native-ui][iphone][gesture]")
{
    PluginProcessor processor;
    NativeEditor editor (processor);
    editor.setCompactViewport (true, 814, 390);
    editor.setSize (814, 390);
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    auto* peer = editor.getPeer();
    REQUIRE (peer != nullptr);
    const auto now = juce::Time::getCurrentTime();
    peer->handleMouseEvent (juce::MouseInputSource::pen, {}, {}, 0.0f, 0.0f, now.toMilliseconds());
    const auto& sources = juce::Desktop::getInstance().getMouseSources();
    const auto pen = std::find_if (sources.begin(), sources.end(), [] (const auto& pointer) { return pointer.isPen(); });
    REQUIRE (pen != sources.end());
    const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
    auto& grid = phoneGrid (editor);
    const auto start = grid.layout.cell ({ 0, 2 }).getCentre();
    const auto middle = grid.layout.cell ({ 0, 4 }).getCentre();
    const auto end = grid.layout.cell ({ 0, 6 }).getCentre();
    const auto otherCell = grid.layout.cell ({ 1, 3 }).getCentre();
    const auto secondPoint = GENERATE_COPY (juce::Point<float> (0, 0), otherCell);
    constexpr int pressed = juce::ModifierKeys::leftButtonModifier;
    const auto event = [&] (juce::MouseInputSource pointer, juce::Point<float> point, juce::Point<float> origin, int mods)
    {
        return juce::MouseEvent (pointer, point, juce::ModifierKeys (mods), 1, 0, 0, 0, 0,
                                 &grid, &grid, now, origin, now, 1, point != origin);
    };

    grid.mouseDown (event (*pen, start, start, pressed));
    grid.mouseDrag (event (*pen, middle, start, pressed));
    REQUIRE (editor.controller.editing());
    grid.mouseDown (event (mouse, secondPoint, secondPoint, pressed));
    grid.mouseDrag (event (mouse, otherCell, secondPoint, pressed));
    grid.mouseUp (event (mouse, otherCell, secondPoint, 0));
    REQUIRE (editor.controller.editing());
    grid.mouseDrag (event (*pen, end, start, pressed));
    grid.mouseUp (event (*pen, end, start, 0));

    for (int step = 2; step <= 6; ++step)
        CHECK (editor.controller.cell ({ 0, step }).enabled);
    CHECK_FALSE (editor.controller.cell ({ 1, 3 }).enabled);
    CHECK_FALSE (editor.controller.editing());
    editor.controller.undo();
    for (int step = 2; step <= 6; ++step)
        CHECK_FALSE (editor.controller.cell ({ 0, step }).enabled);

    grid.mouseDown (event (mouse, otherCell, otherCell, pressed));
    grid.mouseUp (event (mouse, otherCell, otherCell, 0));
    CHECK (editor.controller.cell ({ 1, 3 }).enabled);
}

TEST_CASE ("Touch on an empty step draws immediately and a swipe paints across the next step", "[native-ui][touch]")
{
    const int viewport = GENERATE (0, 1, 2);
    const auto layer = GENERATE (Layer::velocity, Layer::chance);
    PluginProcessor processor;
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    if (viewport != 0)
        editor.setCompactViewport (true, 814, 390, viewport == 2);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.controller.layer = layer;
    editor.sync();
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    auto* peer = editor.getPeer();
    REQUIRE (peer != nullptr);
    const auto time = juce::Time::getCurrentTime();
    peer->handleMouseEvent (juce::MouseInputSource::pen, {}, {}, 0.0f, 0.0f, time.toMilliseconds());
    const auto& sources = juce::Desktop::getInstance().getMouseSources();
    const auto pointer = std::find_if (sources.begin(), sources.end(), [] (const auto& source) { return source.isPen(); });
    REQUIRE (pointer != sources.end());

    auto& grid = phoneGrid (editor);
    const Location first { 0, 3 }, second { 0, 4 };
    const auto cell = grid.layout.cell (first);
    const auto centre = cell.getCentre();
    const auto event = [&] (juce::Point<float> position, juce::Point<float> origin, int modifiers)
    {
        return juce::MouseEvent (*pointer, position, juce::ModifierKeys (modifiers), 1, 0, 0, 0, 0, &grid, &grid,
                                 juce::Time::getCurrentTime(), origin, time, 1, position != origin);
    };
    const auto pixel = [&]
    {
        return grid.createComponentSnapshot ({ juce::roundToInt (centre.x), juce::roundToInt (centre.y), 1, 1 }).getPixelAt (0, 0);
    };
    constexpr int pressed = juce::ModifierKeys::leftButtonModifier;
    const auto empty = pixel();
    grid.mouseDown (event (centre, centre, pressed));
    const auto preview = pixel();
    CHECK (preview != empty);
    CHECK (editor.controller.cell (first).enabled);
    grid.cancelGesture();
    CHECK (pixel() == empty);
    grid.mouseUp (event (centre, centre, 0));
    CHECK_FALSE (editor.controller.cell (first).enabled);

    grid.mouseDown (event (centre, centre, pressed));
    grid.mouseUp (event (centre, centre, 0));
    CHECK (editor.controller.cell (first).enabled);
    CHECK (pixel() == preview);
    editor.controller.undo();
    CHECK_FALSE (editor.controller.cell (first).enabled);

    const auto holdStep = [&] (bool allowFingerDrift = false)
    {
        grid.mouseDown (event (centre, centre, pressed));
        if (allowFingerDrift)
            grid.mouseDrag (event (centre.translated (0.0f, 6.0f), centre, pressed));
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 1500.0;
        while (editor.controller.selected.none() && juce::Time::getMillisecondCounterHiRes() < deadline)
        {
            juce::Thread::sleep (10);
            juce::Timer::callPendingTimersSynchronously();
        }
        REQUIRE (editor.controller.selection (true) == std::vector { first });
    };
    holdStep();
    grid.mouseUp (event (centre, centre, 0));
    CHECK (editor.controller.cell (first).enabled);
    editor.controller.undo();
    CHECK_FALSE (editor.controller.cell (first).enabled);
    editor.controller.selected.reset();
    editor.sync();

    holdStep();
    const auto destination = grid.layout.cell (second).getCentre();
    grid.mouseDrag (event (destination, centre, pressed));
    grid.mouseUp (event (destination, centre, 0));
    CHECK_FALSE (editor.controller.cell (first).enabled);
    CHECK (editor.controller.cell (second).enabled);
    CHECK (editor.controller.selection (true) == std::vector { second });
    editor.controller.undo();
    CHECK_FALSE (editor.controller.cell (first).enabled);
    CHECK_FALSE (editor.controller.cell (second).enabled);
    CHECK_FALSE (editor.controller.canUndo());
    editor.controller.selected.reset();
    editor.sync();

    const juce::Point<float> origin { cell.getRight() - 3.0f, centre.y };
    const auto next = origin.translated (6.0f, 0.0f);
    grid.mouseDown (event (origin, origin, pressed));
    grid.mouseDrag (event (next, origin, pressed));
    CHECK (editor.controller.cell (first).enabled);
    CHECK (editor.controller.cell (second).enabled);
    grid.mouseUp (event (next, origin, 0));
    editor.controller.undo();
    CHECK_FALSE (editor.controller.cell (first).enabled);
    CHECK_FALSE (editor.controller.cell (second).enabled);

    editor.controller.selected.reset();
    editor.controller.begin ("Seed previous selection");
    editor.controller.editCell (second, Cell { .enabled = true });
    editor.controller.commit();
    editor.controller.selected.set (static_cast<size_t> (second.key()));
    editor.sync();
    grid.mouseDown (event (centre, centre, pressed));
    grid.mouseUp (event (centre, centre, 0));
    CHECK (editor.controller.selected.none());
    CHECK_FALSE (editor.controller.cell (first).enabled);
    editor.controller.selected.set (static_cast<size_t> (second.key()));
    editor.sync();
    holdStep (true);
    grid.mouseUp (event (centre.translated (0.0f, 6.0f), centre, 0));
    CHECK (editor.controller.cell (first).enabled);
    CHECK (editor.controller.cell (second).enabled);
    CHECK (editor.controller.selection() == std::vector { first });
}

TEST_CASE ("Vertical touch flicks open Span and Split for the starting selection", "[native-ui][step-presets][touch]")
{
    const int viewport = GENERATE (0, 1, 2);
    const int targetKind = GENERATE (0, 1, 2, 3, 4);
    const float direction = GENERATE (-1.0f, 1.0f);
    const bool shortFlick = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (viewport == 1 ? juce::AudioProcessor::wrapperType_AudioUnitv3
                                                               : juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    const Location start { 2, 7 }, otherSelected { 2, 9 };
    const bool fillSelection = targetKind == 4;
    if (targetKind != 0 && !fillSelection)
        REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 3, start.step + 1, 1, 91, 50, 1, 1, targetKind == 2 ? 2 : 1 }));
    if (targetKind == 3 || fillSelection)
        REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 3, otherSelected.step + 1, 1, 85 }));

    juce::TemporaryFile settingsFile (".settings");
    NativeEditor editor (processor, std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {}));
    editor.layout.touchTracks = true;
    editor.setCompactViewport (viewport != 0, 814, 390, viewport == 2);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    if (targetKind == 3 || fillSelection)
    {
        editor.controller.selected.set (static_cast<size_t> (start.key()));
        editor.controller.selected.set (static_cast<size_t> (otherSelected.key()));
    }
    if (fillSelection)
        for (int channel = 2; channel < 6; ++channel)
            for (int step = 7; step < 12; ++step)
                editor.controller.selected.set (static_cast<size_t> (Location { channel, step }.key()));
    if (targetKind == 2)
        editor.controller.layer = Layer::chance;
    editor.sync();
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    auto* peer = editor.getPeer();
    REQUIRE (peer != nullptr);
    const auto time = juce::Time::getCurrentTime();
    peer->handleMouseEvent (juce::MouseInputSource::pen, {}, {}, 0.0f, 0.0f, time.toMilliseconds());
    const auto& sources = juce::Desktop::getInstance().getMouseSources();
    const auto pen = std::find_if (sources.begin(), sources.end(), [] (const auto& source) { return source.isPen(); });
    REQUIRE (pen != sources.end());

    auto& grid = phoneGrid (editor);
    const auto origin = grid.cellBounds (start).getCentre();
    const auto end = origin.translated (9.0f, direction * (shortFlick ? 20.0f : grid.layout.trackHeight() * 1.6f));
    const auto event = [&] (juce::Point<float> position, int modifiers, int elapsed)
    {
        return juce::MouseEvent (*pen, position, juce::ModifierKeys (modifiers), 1, 0, 0, 0, 0, &grid, &grid,
                                 time + juce::RelativeTime::milliseconds (elapsed), origin, time, 1, position != origin);
    };
    constexpr int pressed = juce::ModifierKeys::leftButtonModifier;
    const auto initialCell = editor.controller.cell (start);
    grid.mouseDown (event (origin, pressed, 0));
    if (shortFlick)
        grid.mouseDrag (event (origin.translated (4.0f, direction * 6.0f), pressed, 42));
    // A very fast lift can be delivered with its travel only on mouse-up.
    grid.mouseUp (event (end, 0, 130));

    const Location crossed { start.channel + (direction < 0.0f ? -1 : 1), start.step };
    CHECK_FALSE (editor.controller.cell (crossed).enabled);
    if (fillSelection)
    {
        const auto blanks = editor.controller.emptySelection();
        REQUIRE (blanks.size() == 19);
        CHECK_FALSE (editor.controller.canUndo());
        CHECK_FALSE (phoneButton (editor, "16th triplet").isEnabled());
        auto& preset = phoneButton (editor, "3-hit roll");
        REQUIRE (preset.isEnabled());
        if (shortFlick)
        {
            auto* popup = preset.getParentComponent();
            const auto children = popup->getChildren();
            const auto split = std::ranges::find_if (children, [] (const auto* child) { return child->getTitle() == "Selected split"; });
            REQUIRE (split != children.end());
            REQUIRE ((*split)->isEnabled());
            (*split)->createAccessibilityHandler()->getValueInterface()->setValue (3.0);
        }
        else
            preset.onClick();
        for (const auto location : blanks)
        {
            CHECK (editor.controller.cell (location).enabled);
            CHECK (editor.controller.cell (location).roll == 3);
        }
        CHECK (editor.controller.cell (otherSelected).roll == 1);
        CHECK_FALSE (editor.controller.cell ({ 2, 12 }).enabled);
        editor.controller.undo();
        CHECK (editor.controller.emptySelection() == blanks);
        CHECK_FALSE (editor.controller.canUndo());
        return;
    }
    REQUIRE (editor.controller.cell (start).enabled);
    if (initialCell.enabled)
        CHECK (editor.controller.cell (start) == initialCell);
    CHECK (editor.controller.selection (true) == (targetKind == 3 ? std::vector { start, otherSelected } : std::vector { start }));
    CHECK (editor.controller.canUndo() == (targetKind == 0));

    auto& preset = phoneButton (editor, "3-hit roll");
    REQUIRE (preset.isEnabled());
    preset.onClick();
    CHECK (editor.controller.cell (start).roll == 3);
    if (targetKind == 3)
        CHECK (editor.controller.cell (otherSelected).roll == 3);
}

TEST_CASE ("A deliberate vertical touch drag starts scrubbing before release", "[native-ui][step-presets][touch]")
{
    const auto layer = GENERATE (Layer::velocity, Layer::chance);
    const float direction = GENERATE (-1.0f, 1.0f);
    const Location step { 2, 7 };
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 3, 8, 1, 75, 50 }));
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    editor.setCompactViewport (true, 814, 390);
    editor.setSize (814, 390);
    editor.controller.layer = layer;
    editor.sync();
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    auto* peer = editor.getPeer();
    REQUIRE (peer != nullptr);
    const auto time = juce::Time::getCurrentTime();
    peer->handleMouseEvent (juce::MouseInputSource::pen, {}, {}, 0.0f, 0.0f, time.toMilliseconds());
    const auto& sources = juce::Desktop::getInstance().getMouseSources();
    const auto pen = std::find_if (sources.begin(), sources.end(), [] (const auto& pointer) { return pointer.isPen(); });
    REQUIRE (pen != sources.end());

    auto& grid = phoneGrid (editor);
    const auto origin = grid.cellBounds (step).getCentre();
    const auto event = [&] (float travel, int modifiers, int elapsed)
    {
        return juce::MouseEvent (*pen, origin.translated (0.0f, direction * travel), juce::ModifierKeys (modifiers), 1, 0, 0, 0, 0,
                                 &grid, &grid, time + juce::RelativeTime::milliseconds (elapsed), origin, time, 1, travel > 0.0f);
    };
    const auto value = [&]
    {
        const auto& cell = editor.controller.cell (step);
        return layer == Layer::velocity ? cell.velocity : cell.probability;
    };
    const int initial = value();
    constexpr int pressed = juce::ModifierKeys::leftButtonModifier;
    grid.mouseDown (event (0.0f, pressed, 0));
    grid.mouseDrag (event (7.0f, pressed, 105));
    REQUIRE ((value() - initial) * direction < 0.0f);
    // An acceleration after the scrub started must keep editing, even inside the flick time window.
    grid.mouseDrag (event (20.0f, pressed, 145));
    grid.mouseUp (event (20.0f, 0, 165));
    CHECK ((value() - initial) * direction < 0.0f);
    CHECK (editor.controller.selected.none());
    editor.controller.undo();
    CHECK (value() == initial);
}

TEST_CASE ("Selecting a step in touch Zen restores the header and allows moving selected steps", "[native-ui][touch][selection]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 4, 1, 92 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 5, 1, 80 }));
    juce::TemporaryFile settingsFile (".settings");
    NativeEditor editor (processor, std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {}));
    editor.setCompactViewport (true, 814, 390);
    editor.setSize (814, 390);
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    auto* peer = editor.getPeer();
    REQUIRE (peer != nullptr);
    const auto time = juce::Time::getCurrentTime();
    peer->handleMouseEvent (juce::MouseInputSource::pen, {}, {}, 0.0f, 0.0f, time.toMilliseconds());
    const auto& sources = juce::Desktop::getInstance().getMouseSources();
    const auto pen = std::find_if (sources.begin(), sources.end(), [] (const auto& pointer) { return pointer.isPen(); });
    REQUIRE (pen != sources.end());

    const auto controls = editor.getChildren();
    const auto scroll = std::ranges::find_if (controls, [] (const auto* child) { return child->getTitle() == "Scroll tracks"; });
    REQUIRE (scroll != controls.end());
    const auto scrollPoint = (*scroll)->getLocalBounds().toFloat().getCentre();
    constexpr int pressed = juce::ModifierKeys::leftButtonModifier;
    (*scroll)->mouseDown (phoneEvent (**scroll, scrollPoint, scrollPoint, pressed, 2));
    (*scroll)->mouseUp (phoneEvent (**scroll, scrollPoint, scrollPoint, 0, 2));
    REQUIRE (editor.layout.compactGridZen);

    auto& grid = phoneGrid (editor);
    const Location first { 0, 3 }, second { 0, 4 }, destination { 0, 9 }, secondDestination { 0, 10 };
    const auto centre = grid.cellBounds (first).getCentre();
    const auto touchEvent = [&] (juce::Point<float> point, juce::Point<float> origin, int modifiers)
    {
        return juce::MouseEvent (*pen, point, juce::ModifierKeys (modifiers), 1, 0, 0, 0, 0, &grid, &grid,
                                 juce::Time::getCurrentTime(), origin, time, 1, point != origin);
    };
    grid.mouseDown (touchEvent (centre, centre, pressed));
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 1500.0;
    while (editor.controller.selected.none() && juce::Time::getMillisecondCounterHiRes() < deadline)
    {
        juce::Thread::sleep (10);
        juce::Timer::callPendingTimersSynchronously();
    }
    REQUIRE (editor.controller.selection() == std::vector { first });
    grid.mouseUp (touchEvent (centre, centre, 0));
    CHECK_FALSE (editor.layout.compactGridZen);
    CHECK (phoneButton (editor, "Open menu").isVisible());

    editor.controller.selected.set (static_cast<size_t> (second.key()));
    editor.controller.notify();
    const auto origin = grid.cellBounds (first).getCentre();
    const auto end = grid.cellBounds (destination).getCentre();
    grid.mouseDown (touchEvent (origin, origin, pressed));
    grid.mouseDrag (touchEvent (end, origin, pressed));
    grid.mouseUp (touchEvent (end, origin, 0));
    CHECK_FALSE (editor.controller.cell (first).enabled);
    CHECK_FALSE (editor.controller.cell (second).enabled);
    CHECK (editor.controller.cell (destination).enabled);
    CHECK (editor.controller.cell (destination).velocity == 92);
    CHECK (editor.controller.cell (secondDestination).enabled);
    CHECK (editor.controller.cell (secondDestination).velocity == 80);
    editor.controller.undo();
    CHECK_FALSE (editor.controller.cell (destination).enabled);
    CHECK_FALSE (editor.controller.cell (secondDestination).enabled);
}

TEST_CASE ("Touch rhythm presets support CC multiselection and respect overlap", "[native-ui][step-presets][touch]")
{
    const bool phone = GENERATE (false, true);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 1, 1, 74, 4, 0 }));
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    if (phone)
        editor.setCompactViewport (true, 814, 390);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    auto& grid = phoneGrid (editor);
    const Location first { 0, 3 }, last { 0, 12 };
    editor.controller.begin ("Seed CC steps");
    editor.controller.editCell (first, Cell { .enabled = true });
    editor.controller.editCell (last, Cell { .enabled = true });
    editor.controller.commit();
    editor.controller.selected.set (static_cast<size_t> (first.key()));
    editor.controller.selected.set (static_cast<size_t> (last.key()));
    editor.controller.notify();

    const auto origin = grid.cellBounds (first).getCentre();
    grid.mouseDown (phoneEvent (grid, origin, origin, juce::ModifierKeys::rightButtonModifier));
    grid.mouseUp (phoneEvent (grid, origin, origin, 0));
    REQUIRE (grid.openPresetMenu() != nullptr);
    grid.cancelGesture();
    phoneButton (editor, "Span / Split").onClick();
    CHECK_FALSE (phoneButton (editor, "Quarter triplet").isEnabled());
    auto& triplet = phoneButton (editor, "8th triplet");
    REQUIRE (triplet.isEnabled());
    const auto& rhythm = phoneButton (editor, "Span / Split");
    CHECK (editor.getLocalArea (&triplet, triplet.getLocalBounds()).getBottom()
           < editor.getLocalArea (&rhythm, rhythm.getLocalBounds()).getY());
    capturePhone (editor, phone ? "cc-preset-menu-compact" : "cc-preset-menu-tablet");
    triplet.onClick();
    CHECK (editor.controller.cell (first).span == 4);
    CHECK (editor.controller.cell (last).span == 4);
    CHECK (editor.controller.cell (first).roll == 3);
    CHECK (editor.controller.cell (last).roll == 3);

    phoneButton (editor, "Glide to next").onClick();
    CHECK (editor.controller.glidesToNext (first));
    CHECK (editor.controller.glidesToNext (last));
    editor.controller.undo();
    CHECK_FALSE (editor.controller.glidesToNext (first));
    CHECK_FALSE (editor.controller.glidesToNext (last));
}

TEST_CASE ("iPad can scrub velocity and open a roll near the last step's handle", "[native-ui][touch][step-presets]")
{
    const int steps = GENERATE (16, 64);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, steps }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, steps, 1, 90 }));
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.sync();
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    auto* peer = editor.getPeer();
    REQUIRE (peer != nullptr);
    const auto time = juce::Time::getCurrentTime();
    peer->handleMouseEvent (juce::MouseInputSource::pen, {}, {}, 0.0f, 0.0f, time.toMilliseconds());
    const auto& sources = juce::Desktop::getInstance().getMouseSources();
    const auto source = std::find_if (sources.begin(), sources.end(), [] (const auto& pointer) { return pointer.isPen(); });
    REQUIRE (source != sources.end());

    auto& grid = phoneGrid (editor);
    const Location step { 0, steps - 1 };
    const auto cell = grid.cellBounds (step);
    const auto origin = cell.getCentre().withX (cell.getRight() - juce::jmin (17.0f, cell.getWidth() * 0.34f));
    const auto event = [&] (juce::Point<float> position, int modifiers, int elapsed)
    {
        return juce::MouseEvent (*source, position, juce::ModifierKeys (modifiers), 1, 0, 0, 0, 0, &grid, &grid,
                                 time + juce::RelativeTime::milliseconds (elapsed), origin, time, 1, position != origin);
    };
    constexpr int pressed = juce::ModifierKeys::leftButtonModifier;
    auto& controller = editor.controller;
    grid.mouseDown (event (origin, pressed, 0));
    CHECK_FALSE (controller.editing());
    const auto raised = origin.translated (0, -25.0f);
    grid.mouseDrag (event (raised, pressed, 270));
    grid.mouseUp (event (raised, 0, 300));
    CHECK (controller.cell (step).velocity > 90);
    CHECK (controller.loop (0).loopLength == steps);

    controller.selected.set (static_cast<size_t> (step.key()));
    editor.sync();
    phoneButton (editor, "Span / Split").onClick();
    phoneButton (editor, "3-hit roll").onClick();
    CHECK (controller.cell (step).roll == 3);
    CHECK (controller.loop (0).loopLength == steps);
}

TEST_CASE ("iPad velocity anchor hold pulses outside the touch point and stays armed", "[native-ui][touch][velocity-draw]")
{
    const int firstStep = GENERATE (0, 3);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, firstStep + 1, 1, 90 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 7, 1, 90 }));
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.sync();
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    auto* peer = editor.getPeer();
    REQUIRE (peer != nullptr);

    // A pen source exercises the touch gesture path on macOS.
    const auto time = juce::Time::getCurrentTime();
    peer->handleMouseEvent (juce::MouseInputSource::pen, {}, {}, 0.0f, 0.0f, time.toMilliseconds());
    const auto& sources = juce::Desktop::getInstance().getMouseSources();
    const auto source = std::find_if (sources.begin(), sources.end(), [] (const auto& pointer) { return pointer.isPen(); });
    REQUIRE (source != sources.end());

    auto& grid = phoneGrid (editor);
    const auto cell = grid.cellBounds ({ 0, firstStep });
    const auto origin = juce::Point<float> { cell.getX(), cell.getCentreY() };
    const auto event = [&] (juce::Point<float> position, int modifiers)
    {
        return juce::MouseEvent (*source, position, juce::ModifierKeys (modifiers), 1, 0, 0, 0, 0, &grid, &grid,
                                 juce::Time::getCurrentTime(), origin, time, 1, position != origin);
    };
    constexpr int pressed = juce::ModifierKeys::leftButtonModifier;
    const auto insideEdge = origin.translated (1.0f, 0);
    const auto tap = [&] (int modifiers)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (*source, insideEdge, juce::ModifierKeys (modifiers), 1, 0, 0, 0, 0, &grid, &grid,
                                 now, insideEdge, now, 1, false);
    };
    grid.mouseDown (tap (pressed));
    grid.mouseUp (tap (0));
    REQUIRE_FALSE (editor.controller.cell ({ 0, firstStep }).enabled);
    editor.controller.undo();
    REQUIRE (editor.controller.cell ({ 0, firstStep }).enabled);

    const auto beganAt = juce::Time::getMillisecondCounterHiRes();
    grid.mouseDown (event (origin, pressed));
    CHECK_FALSE (editor.controller.editing());
    const auto area = juce::Rectangle<int> (120, 120).withCentre (origin.roundToInt());
    const auto before = grid.createComponentSnapshot (area);
    while (!editor.controller.editing() && juce::Time::getMillisecondCounterHiRes() < beganAt + 700.0)
    {
        juce::Thread::sleep (10);
        juce::Timer::callPendingTimersSynchronously();
    }
    REQUIRE (editor.controller.editing());
    juce::Thread::sleep (280);
    const auto ripple = grid.createComponentSnapshot (area);
    bool rippleVisible = false;
    for (int x = 60 + 16; x < 60 + 34; ++x)
        rippleVisible |= ripple.getPixelAt (x, 60) != before.getPixelAt (x, 60);
    CHECK (rippleVisible);

    // The rhythm-menu timeout should no longer compete with the armed drag.
    while (juce::Time::getMillisecondCounterHiRes() < beganAt + 1450.0)
    {
        juce::Thread::sleep (10);
        juce::Timer::callPendingTimersSynchronously();
    }
    CHECK (grid.openPresetMenu() == nullptr);
    REQUIRE (editor.controller.editing());

    const auto sameEdge = origin.translated (0, 18.0f);
    const auto markerArea = juce::Rectangle<int> (16, 16).withCentre (sameEdge.roundToInt());
    const auto beforeDrag = grid.createComponentSnapshot (markerArea);
    grid.mouseDrag (event (sameEdge, pressed));
    const auto afterDrag = grid.createComponentSnapshot (markerArea);
    bool secondMarkerAppeared = false;
    for (int y = 0; y < markerArea.getHeight(); ++y)
        for (int x = 0; x < markerArea.getWidth(); ++x)
            secondMarkerAppeared |= beforeDrag.getPixelAt (x, y) != afterDrag.getPixelAt (x, y);
    CHECK_FALSE (secondMarkerAppeared);

    const auto destination = grid.cellBounds ({ 0, 7 }).getTopLeft().translated (0, 2);
    grid.mouseDrag (event (destination, pressed));
    grid.mouseUp (event (destination, 0));
    CHECK (editor.controller.cell ({ 0, firstStep }).velocity == 64);
}

TEST_CASE ("iPad separates the loop grip, velocity scrub and split hold", "[native-ui][touch][velocity-draw]")
{
    PluginProcessor processor;
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    const Location first { 0, 0 }, split { 0, 4 };
    const Cell clip { .enabled = true, .velocity = 84, .roll = 3, .span = 2 };
    editor.controller.begin ("Set up steps");
    editor.controller.editCell (first, Cell { .enabled = true, .velocity = 90 });
    editor.controller.editCell (split, clip);
    editor.controller.commit();
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    auto* peer = editor.getPeer();
    REQUIRE (peer != nullptr);
    const auto time = juce::Time::getCurrentTime();
    peer->handleMouseEvent (juce::MouseInputSource::pen, {}, {}, 0.0f, 0.0f, time.toMilliseconds());
    const auto& sources = juce::Desktop::getInstance().getMouseSources();
    const auto source = std::find_if (sources.begin(), sources.end(), [] (const auto& pointer) { return pointer.isPen(); });
    REQUIRE (source != sources.end());

    auto& grid = phoneGrid (editor);
    const auto event = [&] (juce::Point<float> position, juce::Point<float> origin, int modifiers)
    {
        return juce::MouseEvent (*source, position, juce::ModifierKeys (modifiers), 1, 0, 0, 0, 0, &grid, &grid,
                                 juce::Time::getCurrentTime(), origin, time, 1, position != origin);
    };
    constexpr int pressed = juce::ModifierKeys::leftButtonModifier;
    SECTION ("The grip sits in the gutter and still resizes the loop")
    {
        const auto grip = grid.loopHandleBounds (0, false);
        CHECK (grip.getRight() < grid.cellBounds (first).getX());
        CHECK (grid.trackNoteInput (0).getRight() < grip.getX());
        const auto origin = grip.getCentre();
        const auto end = origin.translated (grid.layout.cellWidth(), 0);
        grid.mouseDown (event (origin, origin, pressed));
        grid.mouseDrag (event (end, origin, pressed));
        grid.mouseUp (event (end, origin, 0));
        CHECK (editor.controller.loop (0).loopStart == 1);
    }
    SECTION ("A quick vertical drag at the first seam scrubs relative velocity")
    {
        const auto cell = grid.cellBounds (first);
        const auto origin = juce::Point<float> { cell.getX() + 1.0f, cell.getCentreY() };
        const auto end = origin.translated (0, -8.0f);
        grid.mouseDown (event (origin, origin, pressed));
        grid.mouseDrag (event (end, origin, pressed));
        grid.mouseUp (event (end, origin, 0));
        CHECK (editor.controller.cell (first).velocity > 90);
        CHECK (editor.controller.cell (split) == clip);
        CHECK (editor.controller.loop (0).loopStart == 0);
    }
    SECTION ("A touch drag from either gutter starts a line without waiting for a hold")
    {
        const bool shortened = GENERATE (false, true);
        const int start = shortened ? 2 : 0;
        const int end = shortened ? 12 : grid.layout.steps;
        editor.controller.command ("channel_loop_length", { 1, end - start, start + 1 });
        editor.controller.begin ("Set up edge steps");
        editor.controller.editCell ({ 0, start }, Cell { .enabled = true, .velocity = 90 });
        editor.controller.editCell ({ 0, end - 1 }, Cell { .enabled = true, .velocity = 90 });
        editor.controller.commit();
        for (const bool closing : { false, true })
        {
            const Location location { 0, closing ? end - 1 : start };
            const auto cell = grid.cellBounds (location);
            const auto origin = juce::Point<float> { closing ? cell.getRight() + 5.0f : cell.getX() - 5.0f, cell.getCentreY() };
            const auto destination = grid.layout.cell ({ 0, closing ? end - 3 : start + 3 }).getTopLeft().translated (0, 2.0f);
            grid.mouseDown (event (origin, origin, pressed));
            grid.mouseDrag (event (destination, origin, pressed));
            grid.mouseUp (event (destination, origin, 0));
            CHECK (editor.controller.cell (location).velocity == 64);
            CHECK (editor.controller.loop (0).loopStart == start);
            CHECK (editor.controller.loop (0).loopLength == end - start);
            editor.controller.undo();
        }
    }
    SECTION ("Holding a split divider selects its clip")
    {
        const auto body = grid.layout.cellArtwork (grid.cellBounds (split));
        const auto origin = juce::Point<float> { body.getX() + body.getWidth() / 3.0f, body.getCentreY() };
        grid.mouseDown (event (origin, origin, pressed));
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 500.0;
        while (editor.controller.selected.none() && juce::Time::getMillisecondCounterHiRes() < deadline)
        {
            juce::Thread::sleep (10);
            juce::Timer::callPendingTimersSynchronously();
        }
        CHECK (editor.controller.selection() == std::vector { split });
        CHECK_FALSE (editor.controller.editing());
        grid.mouseUp (event (origin, origin, 0));
        CHECK (editor.controller.cell (split) == clip);
    }
}

TEST_CASE ("iPhone step pages edit the correct cells and cancel a resized gesture", "[native-ui][iphone]")
{
    PluginProcessor processor;
    const int steps = GENERATE (32, 60, 64);
    NativeEditor editor (processor);
    editor.setCompactViewport (true, 814, 409);
    editor.setSize (814, 409);
    auto& grid = phoneGrid (editor);
    const auto selectBounds = phoneButton (editor, "Select modifier").getBounds();
    const auto gridBounds = gridBoundsInEditor (grid);
    editor.controller.command ("source_steps", { 1, steps });
    REQUIRE (grid.layout.steps == steps);
    CHECK (phoneButton (editor, "Select modifier").getBounds() == selectBounds);
    auto& page = phoneButton (editor, "Switch step page");
    const auto pageCount = juce::String ((steps + 15) / 16);
    CHECK (page.getButtonText() == "1:" + pageCount);
    for (int start = 16; start < steps; start += 16)
    {
        showPhoneStepPage (editor, start / 16);
        REQUIRE (grid.layout.firstStep == start);
        CHECK (page.getButtonText() == juce::String (start / 16 + 1) + ":" + pageCount);
        CHECK (grid.layout.visibleSteps() == juce::jmin (16, steps - start));
    }
    const int lastPage = grid.layout.firstStep;
    showPhoneStepPage (editor, 0);
    REQUIRE (grid.layout.firstStep == 0);
    CHECK (page.getButtonText() == "1:" + pageCount);
    auto& pager = openPhoneStepPager (editor);
    const auto firstTile = pager.getChildComponent (0)->getBounds().toFloat().getCentre();
    const auto lastTile = pager.getChildComponent ((steps - 1) / Layout::compactStepsPerPage)->getBounds().toFloat().getCentre();
    pager.mouseDown (phoneEvent (pager, firstTile, firstTile));
    pager.mouseDrag (phoneEvent (pager, lastTile, firstTile));
    pager.mouseUp (phoneEvent (pager, lastTile, firstTile, 0));
    CHECK_FALSE (pager.isVisible());
    CHECK (grid.layout.visibleSteps() == steps);
    CHECK (gridBoundsInEditor (grid) == gridBounds);
    auto& loopPager = openPhoneStepPager (editor);
    const auto tap = [&] (int clicks)
    {
        loopPager.mouseDown (phoneEvent (loopPager, firstTile, firstTile, juce::ModifierKeys::leftButtonModifier, clicks));
        loopPager.mouseUp (phoneEvent (loopPager, firstTile, firstTile, 0, clicks));
    };
    tap (1);
    tap (2);
    CHECK (loopPager.getDescription().contains ("Looping visible steps"));
    CHECK (grid.layout.visibleSteps() == steps);
    tap (1);
    tap (2);
    CHECK_FALSE (loopPager.getDescription().contains ("Looping visible steps"));
    capturePhone (editor, "iphone-step-pager");
    showPhoneStepPage (editor, lastPage / 16);
    REQUIRE (grid.layout.firstStep == lastPage);
    const Location lastStep { 0, steps - 1 };
    REQUIRE (grid.layout.at (grid.layout.cell (lastStep).getCentre()) == lastStep);
    CHECK_FALSE (grid.layout.at ({ grid.layout.gridLeft() - 1, grid.layout.cell (lastStep).getCentreY() }).valid());
    auto tapCell = [&] (Location location)
    {
        const auto point = grid.layout.cell (location).getCentre();
        grid.mouseDown (phoneEvent (grid, point, point));
        grid.mouseUp (phoneEvent (grid, point, point));
    };
    tapCell (lastStep);
    CHECK (editor.controller.cell (lastStep).enabled);
    CHECK_FALSE (editor.controller.cell ({ 0, 0 }).enabled);
    CHECK_FALSE (editor.controller.cell ({ 1, steps - 1 }).enabled);
    editor.controller.undo();
    CHECK_FALSE (editor.controller.cell (lastStep).enabled);
    const auto first = grid.layout.cell ({ 0, lastPage }).getCentre();
    const auto last = grid.layout.cell ({ 0, lastPage + 3 }).getCentre();
    grid.mouseDown (phoneEvent (grid, first, first));
    grid.mouseDrag (phoneEvent (grid, last, first));
    REQUIRE (editor.controller.editing());
    editor.setCompactViewport (true, 850, 409);
    grid.mouseUp (phoneEvent (grid, last, first));
    CHECK (grid.layout.firstStep == lastPage);
    CHECK_FALSE (editor.controller.editing());
    CHECK_FALSE (editor.controller.cell ({ 0, lastPage }).enabled);
    CHECK_FALSE (editor.controller.cell ({ 0, lastPage + 3 }).enabled);
    CHECK_FALSE (editor.controller.canUndo());
    editor.controller.command ("source_steps", { 1, 16 }, "Shorten");
    CHECK (grid.layout.firstStep == 0);
    CHECK (page.isVisible());
    CHECK_FALSE (page.isEnabled());
    CHECK (page.getButtonText() == "1:1");
}

TEST_CASE ("Grid arrow keys reveal pages and tracks and Return toggles the focused step", "[native-ui][iphone]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("channels", { 8 }));
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, 32 }));
    juce::TemporaryFile settingsFile (".settings");
    NativeEditor editor (processor, std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {}));
    editor.setCompactViewport (true, 814, 409);
    editor.setSize (814, 409);
    editor.setCompactVisibleTracks (4);
    editor.layout.reverseTracks = true;
    editor.layout.firstTrack = 0;
    editor.sync();
    auto& grid = phoneGrid (editor);
    const auto point = grid.layout.cell ({ 4, 15 }).getCentre();
    grid.mouseDown (phoneEvent (grid, point, point));
    grid.mouseUp (phoneEvent (grid, point, point, 0));
    REQUIRE (editor.controller.cell ({ 4, 15 }).enabled);
    REQUIRE (grid.keyPressed (juce::KeyPress (juce::KeyPress::rightKey)));
    CHECK (grid.layout.firstStep == 16);
    REQUIRE (grid.keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    CHECK (grid.layout.firstTrack == 1);
    REQUIRE (grid.keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
    CHECK (editor.controller.cell ({ 3, 16 }).enabled);
    REQUIRE (grid.keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
    CHECK_FALSE (editor.controller.cell ({ 3, 16 }).enabled);
    CHECK (editor.controller.cell ({ 4, 15 }).enabled);
}

TEST_CASE ("Touch inspector values move their full range over one vertical input height", "[native-ui][iphone]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 80, 75, 1, 1, 1 }));
    NativeEditor editor (processor);
    editor.setCompactViewport (true, 814, 409);
    editor.setSize (814, 409);
    editor.controller.selected.set (0);
    editor.sync();
    ValueControl* velocity = nullptr;
    ValueControl* probability = nullptr;
    ValueControl* nudge = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* preview = dynamic_cast<PreviewPanel*> (child))
            for (auto* control : preview->getChildren())
            {
                if (control->getTitle() == "Selected velocity offset")
                    velocity = dynamic_cast<ValueControl*> (control);
                else if (control->getTitle() == "Selected probability offset")
                    probability = dynamic_cast<ValueControl*> (control);
                else if (control->getTitle() == "Selected timing nudge")
                    nudge = dynamic_cast<ValueControl*> (control);
            }
    REQUIRE (velocity != nullptr);
    REQUIRE (probability != nullptr);
    REQUIRE (nudge != nullptr);
    const juce::Point<float> origin { 30, 42 };
    velocity->mouseDown (phoneEvent (*velocity, origin, origin));
    const auto upper = origin.translated (0, -velocity->valueFaceBounds().getHeight());
    velocity->mouseDrag (phoneEvent (*velocity, upper, origin));
    CHECK (editor.controller.cell ({ 0, 0 }).velocity == 127);
    editor.setCompactViewport (true, 850, 409);
    CHECK (editor.controller.cell ({ 0, 0 }).velocity == 80);
    velocity->mouseUp (phoneEvent (*velocity, origin, origin));
    CHECK_FALSE (editor.controller.canUndo());
    velocity->mouseDown (phoneEvent (*velocity, origin, origin));
    velocity->mouseDrag (phoneEvent (*velocity, upper, origin));
    velocity->mouseUp (phoneEvent (*velocity, upper, origin, 0));
    CHECK (editor.controller.cell ({ 0, 0 }).velocity == 127);
    editor.controller.undo();
    CHECK (editor.controller.cell ({ 0, 0 }).velocity == 80);

    const auto dragDown = [&] (ValueControl& control)
    {
        const auto end = origin.translated (0, control.valueFaceBounds().getHeight());
        control.mouseDown (phoneEvent (control, origin, origin));
        control.mouseDrag (phoneEvent (control, end, origin));
        int formatted = 0;
        auto previousFormat = std::exchange (control.format, [&] (int value)
        {
            ++formatted;
            return juce::String (value);
        });
        CHECK_FALSE (control.createComponentSnapshot (control.getLocalBounds()).isNull());
        CHECK (formatted == 0);
        control.format = std::move (previousFormat);
        control.mouseUp (phoneEvent (control, end, origin, 0));
    };
    editor.layout.touchTracks = true;
    for (const bool phone : { true, false })
    {
        editor.setCompactViewport (true, 850, 409, phone);
        CHECK (probability->caption == (phone ? "Prob" : "Chance"));
        if (phone)
            for (const auto* control : { velocity, probability, nudge })
            {
                const int captionWidth = juce::GlyphArrangement::getStringWidthInt (font (control->captionFontSize, true), control->caption);
                CHECK (control->captionWidth - captionWidth == 7);
                CHECK (control->valueFaceBounds().getWidth() == 42.0f);
                CHECK (control->valueFaceBounds().getHeight() == 42.0f);
            }
        dragDown (*velocity);
        CHECK (editor.controller.cell ({ 0, 0 }).velocity == 1);
        editor.controller.undo();
        dragDown (*probability);
        CHECK (editor.controller.cell ({ 0, 0 }).probability == 0);
        editor.controller.undo();
    }

    editor.setCompactViewport (true, 850, 409);
    phoneButton (editor, "Span / Split").onClick();
    auto* popup = phoneButton (editor, "2-hit roll").getParentComponent();
    ValueControl* split = nullptr;
    for (auto* control : popup->getChildren())
        if (control->getTitle() == "Selected split")
            split = dynamic_cast<ValueControl*> (control);
    REQUIRE (split != nullptr);
    CHECK_FALSE (split->horizontalAdjustment);
    split->mouseDown (phoneEvent (*split, origin, origin));
    split->mouseDrag (phoneEvent (*split, origin.translated (80, 0), origin));
    CHECK (editor.controller.cell ({ 0, 0 }).roll == 1);
    const auto splitDrag = [&] (int count)
    {
        return origin.translated (0, -split->valueFaceBounds().getHeight() * static_cast<float> (count - 1) / 7.0f);
    };
    for (const int count : { 2, 3, 4, 8, 4 })
    {
        split->mouseDrag (phoneEvent (*split, splitDrag (count), origin));
        CHECK (editor.controller.cell ({ 0, 0 }).roll == count);
    }
    split->mouseUp (phoneEvent (*split, splitDrag (4), origin, 0));
    CHECK (editor.controller.cell ({ 0, 0 }).roll == 4);
    editor.controller.undo();
    CHECK (editor.controller.cell ({ 0, 0 }).roll == 1);
}

TEST_CASE ("Pencil activates touch scrubbing and long press on numeric controls", "[native-ui][ipad][pen]")
{
    ValueControl control;
    control.setSize (100, 100);
    control.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    control.setVisible (true);
    auto* peer = control.getPeer();
    REQUIRE (peer != nullptr);

    const auto now = juce::Time::getCurrentTime();
    peer->handleMouseEvent (juce::MouseInputSource::pen, {}, {}, 0.0f, 0.0f, now.toMilliseconds());
    const auto& sources = juce::Desktop::getInstance().getMouseSources();
    const auto pen = std::find_if (sources.begin(), sources.end(), [] (const auto& pointer) { return pointer.isPen(); });
    REQUIRE (pen != sources.end());
    const auto pointer = *pen;

    const juce::Point<float> origin { 32, 40 };
    const auto right = origin.translated (20, 0);
    const auto up = origin.translated (0, -20);
    const auto event = [&] (juce::Point<float> position, int modifiers = juce::ModifierKeys::leftButtonModifier)
    {
        return juce::MouseEvent (pointer, position, juce::ModifierKeys (modifiers), 1, 0, 0, 0, 0, &control, &control,
                                 juce::Time::getCurrentTime(), origin, now, 1, position != origin);
    };

    control.value = 50;
    control.horizontalDragOnTouch = true;
    control.mouseDown (event (origin));
    control.mouseDrag (event (up));
    CHECK (control.value == 50);
    control.mouseDrag (event (right));
    control.mouseUp (event (right, 0));
    CHECK (control.value == 54);

    control.mouseDown (phoneEvent (control, origin, origin));
    control.mouseDrag (phoneEvent (control, right, origin));
    CHECK (control.value == 54);
    control.mouseDrag (phoneEvent (control, up, origin));
    control.mouseUp (phoneEvent (control, up, origin, 0));
    CHECK (control.value == 58);

    int menuOpens = 0;
    control.onContextMenu = [&] { ++menuOpens; };
    control.mouseDown (event (origin));
    CHECK (menuOpens == 0);
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 1250.0;
    while (menuOpens == 0 && juce::Time::getMillisecondCounterHiRes() < deadline)
    {
        juce::Thread::sleep (10);
        juce::Timer::callPendingTimersSynchronously();
    }
    CHECK (menuOpens == 1);
    control.mouseUp (event (origin, 0));
    CHECK (menuOpens == 1);
}

TEST_CASE ("Compact AUv3 can replace the pattern strip with the iPhone menu", "[native-ui][iphone][rail]")
{
    using AP = juce::AudioProcessor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_AudioUnitv3);
    PluginProcessor processor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Undefined);
    juce::TemporaryFile file (".settings");
    auto prefs = std::make_shared<juce::PropertiesFile> (file.getFile(), juce::PropertiesFile::Options {});
    NativeEditor editor (processor, prefs);
    editor.layout.touchTracks = true;
    editor.setCompactViewport (true, 814, 390, false);
    editor.setSize (814, 390);
    editor.setVisible (true);
    phoneButton (editor, "Open menu").onClick();
    phoneButton (editor, "8 patterns").onClick();
    phoneButton (editor, "Pattern menu").onClick();
    CHECK_FALSE (phoneButton (editor, "8 patterns").isEnabled());
    CHECK (phoneButton (editor, "Pattern menu").getToggleState());
    phoneButton (editor, "Close menu").onClick();
    CHECK_FALSE (editor.layout.hasPatternRail());
    CHECK (gridBoundsInEditor (phoneGrid (editor)).getWidth() == editor.getWidth());
    auto& bank = phoneButton (editor, "Pattern bank");
    bank.onClick();
    CHECK (phoneButton (editor, "Keep window open").isVisible());
    CHECK (phoneButton (editor, "Muted Pattern").isVisible());
    phoneButton (editor, "Choose pattern 16").onClick();
    CHECK (bank.getButtonText() == "16");
    editor.setCompactViewport (false, 1400, 900, false);
    editor.setCompactViewport (true, 814, 390, false);
    CHECK_FALSE (editor.layout.hasPatternRail());
    phoneButton (editor, "Open menu").onClick();
    phoneButton (editor, "Right").onClick();
    CHECK (phoneButton (editor, "8 patterns").getToggleState());
    CHECK (phoneButton (editor, "8 patterns").isEnabled());
    CHECK (editor.layout.compactPatternRailWidth() == 60);
    CHECK_FALSE (bank.isVisible());
}

TEST_CASE ("Compact AUv3 reserves one or two pattern strips on any edge", "[native-ui][iphone][rail]")
{
    using AP = juce::AudioProcessor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_AudioUnitv3);
    PluginProcessor processor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Undefined);
    juce::TemporaryFile file (".settings");
    auto prefs = std::make_shared<juce::PropertiesFile> (file.getFile(), juce::PropertiesFile::Options {});
    const int side = GENERATE (0, 1, 2, 3);
    const int count = GENERATE (8, 16);
    NativeEditor editor (processor, prefs);
    editor.layout.touchTracks = true;
    editor.setCompactViewport (true, 814, 390, false);
    editor.setSize (814, 390);
    editor.setVisible (true);
    phoneButton (editor, "Open menu").onClick();
    constexpr std::array sides { "Left", "Top", "Right", "Bottom" };
    phoneButton (editor, sides[static_cast<size_t> (side)]).onClick();
    phoneButton (editor, juce::String (count) + " patterns").onClick();
    CHECK (prefs->getIntValue ("patternRailCount") == count);
    CHECK (prefs->getIntValue ("patternRailSide") == side);
    capturePhone (editor, "rail-settings-" + juce::String (side) + "-" + juce::String (count));
    phoneButton (editor, "Close menu").onClick();
    auto& mute = phoneButton (editor, "M");
    const auto rail = editor.layout.patternRailBounds (editor.getLocalBounds());
    CHECK (rail.contains (mute.getBounds()));
    CHECK_FALSE (rail.intersects (gridBoundsInEditor (phoneGrid (editor))));
    CHECK_FALSE (rail.intersects (phoneButton (editor, "Open menu").getBounds()));
    CHECK_FALSE (rail.intersects (editor.mainContentBounds()));
    CHECK (editor.layout.channels == 16);
    int visible = 0;
    for (auto* child : editor.getChildren())
        if (child->isVisible() && child->getTitle().startsWith ("Select pattern "))
        {
            ++visible;
            CHECK (rail.contains (child->getBounds()));
            CHECK_FALSE (mute.getBounds().intersects (child->getBounds()));
        }
    CHECK (visible == count);
    capturePhone (editor, "rail-grid-" + juce::String (side) + "-" + juce::String (count));
}

TEST_CASE ("Compact iPad AUv3 uses the phone layout with iPad touch behavior", "[native-ui][iphone][ipad][auv3][render]")
{
    const bool phone = GENERATE (false, true);
    const bool standalone = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (standalone ? juce::AudioProcessor::wrapperType_Standalone
                                                           : juce::AudioProcessor::wrapperType_AudioUnitv3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::TemporaryFile settingsFile (".settings");
    NativeEditor editor (processor, std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {}));
    editor.layout.touchTracks = true;
    editor.setCompactViewport (true, 814, 390, phone);
    editor.setSize (814, 390);
    editor.setVisible (true);

    const bool usePhoneLayout = phone || !standalone;
    const bool hasPatternRail = !phone && !standalone;
    CHECK (editor.layout.phoneTrackControls == usePhoneLayout);
    CHECK (editor.layout.compactOnPhone == phone);
    CHECK (phoneButton (editor, "Select modifier").getTooltip().contains ("Hold while tapping"));
    const auto visible = [&editor] (const juce::String& title)
    {
        const auto& children = editor.getChildren();
        return std::any_of (children.begin(), children.end(), [&title] (auto* child) { return child->isVisible() && child->getTitle() == title; });
    };
    if (hasPatternRail)
        CHECK_FALSE (visible ("Pattern bank"));
    else
        CHECK (phoneButton (editor, "Pattern bank").getButtonText() == (usePhoneLayout ? "1" : "Pattern 1  v"));
    CHECK (visible ("Play") == standalone);
    if (phone)
    {
        CHECK (editor.layout.channels == 16);
        CHECK (editor.layout.visibleTracks() == 6);
    }
    else if (hasPatternRail)
    {
        CHECK (editor.layout.channels == 16);
        CHECK (editor.layout.visibleTracks() == 5);
    }
    ValueControl* probability = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* inspector = dynamic_cast<PreviewPanel*> (child))
            for (auto* control : inspector->getChildren())
                if (auto* value = dynamic_cast<ValueControl*> (control); value && value->caption == (usePhoneLayout ? "Prob" : "Chance"))
                    probability = value;
    REQUIRE (probability != nullptr);
    CHECK (probability->dragAcrossFullRange);
    CHECK_FALSE (probability->horizontalAdjustment);
    if (!standalone)
    {
        auto& value = *probability;
        REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100, 50 }));
        editor.controller.refresh();
        editor.controller.selected.set (0);
        editor.controller.notify();
        const auto start = value.valueFaceBounds().getCentre();
        const auto end = start.translated (0.0f, -value.valueFaceBounds().getHeight() / 4.0f);
        value.mouseDown (phoneEvent (value, start, start));
        value.mouseDrag (phoneEvent (value, end, start));
        value.mouseUp (phoneEvent (value, end, start, 0));
        CHECK (editor.controller.cell ({ 0, 0 }).probability == 75);
        editor.controller.undo();
        CHECK (editor.controller.cell ({ 0, 0 }).probability == 50);
        editor.controller.selected.reset();
        editor.controller.notify();
    }

    if (!usePhoneLayout)
    {
        CHECK (phoneButton (editor, "Open controls").getButtonText() == "Settings");
        return;
    }

    if (!phone)
        capturePhone (editor, "ipad-auv3-compact-grid");
    auto& grid = phoneGrid (editor);
    const int headerY = standalone ? 0 : 4;
    CHECK (gridBoundsInEditor (grid).getY() == Layout::compactHeaderHeight + 2 * headerY);
    if (!hasPatternRail)
    {
        CHECK (phoneButton (editor, "Pattern bank").getX() == 0);
        CHECK (phoneButton (editor, "Pattern bank").getY() == headerY);
        CHECK (phoneButton (editor, "Pattern bank").getHeight() == Layout::compactHeaderHeight);
    }
    CHECK (phoneButton (editor, "Open menu").getRight() == gridBoundsInEditor (grid).getRight());
    if (!standalone)
    {
        const auto& velocity = phoneButton (editor, "Velocity editing layer");
        const auto& select = phoneButton (editor, "Select modifier");
        const auto& zoom = phoneButton (editor, "Zoom to Selection");
        const auto& undo = phoneButton (editor, "undo");
        const auto& redo = phoneButton (editor, "redo");
        const auto& pads = phoneButton (editor, "Show pads");
        const auto& record = phoneButton (editor, "Arm Record");
        const auto& pattern = phoneButton (editor, "Open pattern settings");
        const auto& menu = phoneButton (editor, "Open menu");
        constexpr int gap = 10;
        CHECK (velocity.getX() == (hasPatternRail ? gridBoundsInEditor (grid).getX() : phoneButton (editor, "Pattern bank").getRight() + gap));
        CHECK (zoom.getX() == select.getRight());
        CHECK (undo.getX() - zoom.getRight() == gap);
        CHECK (redo.getX() == undo.getRight());
        auto& mutes = phoneButton (editor, "Mute Mode");
        CHECK (mutes.getX() - pads.getRight() == gap);
        CHECK (record.getX() - mutes.getRight() == gap);
        CHECK (editor.getComponentAt (mutes.getBounds().getCentre()) == &mutes);
        mutes.onClick();
        CHECK (grid.isMuteMode());
        CHECK (select.isVisible());
        CHECK (mutes.isVisible());
        mutes.onClick();
        CHECK_FALSE (grid.isMuteMode());
        CHECK (menu.getX() - pattern.getRight() == gap);
        CHECK (pattern.getX() - record.getRight() == 2 * gap);
        CHECK (pads.getX() > redo.getRight());
    }
    phoneButton (editor, "Open menu").onClick();
    CHECK (phoneButton (editor, "Close menu").getRight() == gridBoundsInEditor (grid).getRight());
    CHECK (phoneButton (editor, "Close menu").getY() == headerY);
    CHECK_FALSE (grid.isVisible());
    CHECK (phoneButton (editor, "Settings").getToggleState());
    CHECK_FALSE (visible ("Tracks"));
    CHECK (visible ("Track zoom"));
    const auto checkRail = [&]
    {
        auto& first = phoneButton (editor, "Select pattern 1");
        auto& mute = phoneButton (editor, "M");
        CHECK (editor.getComponentAt (first.getBounds().getCentre()) == &first);
        CHECK (editor.getComponentAt (mute.getBounds().getCentre()) == &mute);
    };
    if (hasPatternRail)
        checkRail();
    if (!phone)
        capturePhone (editor, "ipad-auv3-compact-settings");
    phoneButton (editor, "Close menu").onClick();
    CHECK (grid.isVisible());
    if (hasPatternRail)
    {
        phoneButton (editor, "Open pattern settings").onClick();
        checkRail();
        phoneButton (editor, "Close pattern settings").onClick();
        auto& settings = phoneButton (editor, "Settings channel 1");
        settings.onClick();
        checkRail();
        settings.onClick();
        editor.setCompactViewport (true, 1150, 390, false);
        editor.setSize (1150, 390);
        settings.onClick();
        auto& preset = phoneButton (editor, "Scale preset");
        auto& saveScale = phoneButton (editor, "Save scale as");
        auto& transposeFirst = phoneButton (editor, "Transpose all tracks down an octave");
        auto& transposeLast = phoneButton (editor, "Transpose all tracks up an octave");
        CHECK (preset.getX() > 210);
        CHECK (transposeFirst.getX() - saveScale.getRight() > 150);
        CHECK (transposeLast.getParentWidth() - transposeLast.getRight() > 90);
        capturePhone (editor, "compact-auv3-wide-all-tracks");
        settings.onClick();
        editor.setCompactViewport (true, 814, 390, false);
        editor.setSize (814, 390);
        CHECK (grid.layout.visibleSteps() == 16);
        for (const int zoom : { 4, 8 })
        {
            CAPTURE (zoom);
            editor.setCompactVisibleTracks (zoom);
            const auto first = phoneButton (editor, "Select pattern 1").getBounds();
            const auto rightColumn = phoneButton (editor, "Select pattern 9").getBounds();
            const auto mute = phoneButton (editor, "M").getBounds();
            CHECK (first.getX() == 0);
            CHECK (first.getY() == 0);
            CHECK (rightColumn.getY() == first.getY());
            CHECK (rightColumn.getX() > first.getRight());
            CHECK (rightColumn.getRight() < gridBoundsInEditor (grid).getX());
            CHECK (mute.getX() == first.getX());
            CHECK (mute.getRight() == rightColumn.getRight());
            CHECK (mute.getBottom() == editor.getHeight());
            int previousTrackBottom = 0;
            for (int i = 0; i < 16; ++i)
            {
                const auto& button = phoneButton (editor, "Select pattern " + juce::String (i + 1));
                const auto bounds = button.getBounds();
                CHECK (bounds.getX() == (i < 8 ? first.getX() : rightColumn.getX()));
                if (i < 8)
                {
                    CHECK (bounds.getY() >= previousTrackBottom);
                    previousTrackBottom = bounds.getBottom();
                }
                else
                    CHECK (bounds.getY() == phoneButton (editor, "Select pattern " + juce::String (i - 7)).getY());
                CHECK (bounds.getBottom() <= mute.getY());
                CHECK (editor.getComponentAt (bounds.getCentre()) == &button);
                const auto face = patternButtonFace (button);
                CHECK (face.getWidth() > face.getHeight());
                CHECK (face.getWidth() == Catch::Approx (bounds.getWidth() - 1));
            }
        }
        editor.controller.command ("source_steps", { 1, 64 });
        auto* stepPager = &openPhoneStepPager (editor);
        CHECK (editor.getLocalArea (stepPager, stepPager->getLocalBounds()).getY() > phoneButton (editor, "Close step pager").getBottom());
        CHECK (editor.getLocalArea (stepPager, stepPager->getLocalBounds()).getRight() <= gridBoundsInEditor (grid).getRight());
        capturePhone (editor, "ipad-auv3-compact-pager");
        const auto fourthPage = stepPager->getChildComponent (3)->getBounds().toFloat().getCentre();
        stepPager->mouseDown (phoneEvent (*stepPager, fourthPage, fourthPage));
        stepPager->mouseUp (phoneEvent (*stepPager, fourthPage, fourthPage, 0));
        CHECK (grid.layout.firstStep == 48);
        CHECK (grid.layout.visibleSteps() == 16);
        editor.controller.command ("source_steps", { 1, 16 });
        CHECK_FALSE (stepPager->isVisible());

        CHECK_FALSE (grid.layout.hasVelocityLines());
        editor.setCompactViewport (true, 930, 390, false, 930);
        editor.setSize (930, 390);
        CHECK (grid.layout.hasVelocityLines());
        editor.controller.command ("cell", { 1, 1, 2, 1, 90 });
        const auto firstStep = grid.layout.cell ({ 0, 0 });
        const auto start = firstStep.getCentre().withX (firstStep.getX() + 1.0f);
        const auto end = grid.layout.cell ({ 0, 2 }).getTopLeft().translated (0, 2.0f);
        grid.mouseDown (phoneEvent (grid, start, start));
        grid.mouseDrag (phoneEvent (grid, end, start));
        grid.mouseUp (phoneEvent (grid, end, start, 0));
        CHECK (editor.controller.cell ({ 0, 0 }).velocity == 64);
        CHECK (editor.controller.cell ({ 0, 1 }).velocity != 90);
        editor.controller.undo();

        phoneButton (editor, "M").onClick();
        CHECK (editor.controller.source() == -1);
        phoneButton (editor, "Select pattern 3").onClick();
        CHECK (phoneButton (editor, "Select pattern 3").getToggleState());
    }
    else
    {
        phoneButton (editor, "Pattern bank").onClick();
        CHECK_FALSE (grid.isVisible());
        phoneButton (editor, "Choose pattern 3").onClick();
    }
    CHECK (editor.controller.source() == 2);
    CHECK (grid.isVisible());

    auto& padsToggle = phoneButton (editor, "Show pads");
    padsToggle.setToggleState (true, juce::sendNotificationSync);
    const auto& performancePad = phoneButton (editor, "Trigger channel 1");
    REQUIRE (performancePad.isVisible());
    if (hasPatternRail)
    {
        auto& nextPattern = phoneButton (editor, "Select pattern 4");
        REQUIRE (performancePad.getParentComponent()->getX() > phoneButton (editor, "Select pattern 12").getRight());
        nextPattern.onClick();
        CHECK (editor.controller.source() == 3);
        CHECK (performancePad.isVisible());
    }
    CHECK (visible ("Generate"));
    if (!standalone)
    {
        auto& generate = phoneButton (editor, "Generate");
        CHECK (generate.getRight() < padsToggle.getX());
        for (auto* button : editor.getChildren())
            if (button->isVisible() && button->getProperties()["icon"].toString() == "redo")
                CHECK (generate.getX() > button->getRight());
    }
    auto& generateToggle = phoneButton (editor, "Generate");
    CHECK (editor.getComponentAt (generateToggle.getBounds().getCentre()) == &generateToggle);
    CHECK (generateToggle.getAlpha() == Catch::Approx (1.0f));
    CHECK (generateToggle.getY() == padsToggle.getY());
    generateToggle.onClick();
    CHECK (generateToggle.getToggleState());
    CHECK_FALSE (padsToggle.getToggleState());
    CHECK_FALSE (performancePad.getParentComponent()->isVisible());
    padsToggle.setToggleState (true, juce::sendNotificationSync);
    CHECK_FALSE (generateToggle.getToggleState());
    CHECK (performancePad.getParentComponent()->isVisible());
    generateToggle.onClick();
    phoneButton (editor, "Open pattern settings").onClick();
    phoneButton (editor, "Close pattern settings").onClick();
    CHECK (grid.isVisible());
    CHECK_FALSE (performancePad.getParentComponent()->isVisible());

    editor.setCompactViewport (false, 1200, 700, phone);
    CHECK_FALSE (editor.layout.phoneTrackControls);
    CHECK_FALSE (editor.layout.compactOnPhone);
    if (!phone && !standalone)
    {
        editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
        const auto& settings = phoneButton (editor, "Settings");
        const auto& mute = phoneButton (editor, "M");
        const auto lastColumn = phoneButton (editor, "Select pattern 8").getBounds().getUnion (phoneButton (editor, "Select pattern 16").getBounds());
        CHECK (mute.getX() == lastColumn.getRight() + Layout::headerLineGap);
        CHECK (mute.getBounds().getCentreY() == lastColumn.getCentreY());
        CHECK (mute.getHeight() == Layout::touchTarget);
        CHECK (mute.getWidth() == Layout::touchTarget);
        CHECK (settings.getY() == editor.getHeight() - Layout::footerHeight + Layout::footerPadding);
        CHECK (settings.getX() >= phoneButton (editor, "Song").getRight());
        CHECK (editor.getHeight() == Layout::fullHeight);
        CHECK (editor.getHeight() == juce::roundToInt (editor.layout.previewY()) + editor.layout.inspectorHeight() + Layout::footerHeight);
        CHECK_FALSE (visible ("Control help"));
        capturePhone (editor, "ipad-auv3-full");

        editor.setCompactViewport (true, 814, 390, phone);
        CHECK_FALSE (editor.layout.hasFooter());
        CHECK (phoneButton (editor, "Open menu").getButtonText().isEmpty());
        CHECK (phoneButton (editor, "Open menu").getProperties()["icon"].toString() == "menu");
    }
}

TEST_CASE ("Touch cycle taps commit on release and double taps reset without a popup", "[native-ui][iphone][ipad][auv3][cycle]")
{
    const int viewport = GENERATE (0, 1, 2);
    const bool phone = viewport == 2;
    juce::AudioProcessor::setTypeOfNextNewPlugin (phone ? juce::AudioProcessor::wrapperType_Standalone
                                                       : juce::AudioProcessor::wrapperType_AudioUnitv3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 95 }));
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    editor.setCompactViewport (viewport != 0, 814, 390, phone);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.controller.selected.set (0);
    editor.sync();

    juce::Component* beat = nullptr;
    juce::Component* handle = nullptr;
    CycleEditor* widget = nullptr;
    for (auto* container : editor.getChildren())
        if (container->isVisible())
            for (auto* control : container->getChildren())
                if (auto* cycle = dynamic_cast<CycleEditor*> (control); cycle != nullptr && cycle->isVisible())
                {
                    widget = cycle;
                    for (auto* part : cycle->getChildren())
                    {
                        if (auto* button = dynamic_cast<juce::TextButton*> (part); button && button->getButtonText() == "2")
                            beat = button;
                        if (part->getTitle() == "Cycle length")
                            handle = part;
                    }
                }
    REQUIRE (widget != nullptr);
    REQUIRE (beat != nullptr);
    REQUIRE (handle != nullptr);
    if (viewport != 0)
    {
        const auto& rhythm = phoneButton (editor, "Span / Split");
        if (phone)
        {
            for (auto* child : widget->getParentComponent()->getChildren())
                if (child->getTitle() == "Copy selected cells when dragging") CHECK_FALSE (child->isVisible());
        }
        else
            CHECK (widget->getRight() <= phoneButton (editor, "Copy selected cells when dragging").getX());
        CHECK (rhythm.getButtonText() == "Span/Split");
        CHECK (rhythm.getHeight() >= 42);
        CHECK (rhythm.getWidth() < 80);
        CHECK (widget->getX() > rhythm.getRight());
        CHECK (beat->getWidth() >= (phone ? 28 : 14));
        capturePhone (editor, phone ? "iphone-cycle-inspector" : "compact-auv3-cycle-inspector");
    }
    const auto centre = beat->getLocalBounds().getCentre().toFloat();
    beat->mouseDown (phoneEvent (*beat, centre, centre));
    beat->mouseUp (phoneEvent (*beat, centre, centre));
    CHECK (editor.controller.cell ({ 0, 0 }).cycle == 2);
    REQUIRE (editor.controller.canUndo());
    const auto handleCentre = handle->getLocalBounds().getCentre().toFloat();
    const auto tap = phoneEvent (*handle, handleCentre, handleCentre);
    handle->mouseDown (tap);
    handle->mouseUp (tap);
    CHECK (editor.controller.cell ({ 0, 0 }).cycle == 2);
    CHECK_FALSE (handle->keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
    CHECK (juce::Component::getCurrentlyModalComponent() == nullptr);

    const int resetArea = GENERATE (0, 1, 2);
    auto& resetTarget = resetArea == 0 ? *handle : resetArea == 1 ? *beat : static_cast<juce::Component&> (*widget);
    const auto resetPoint = resetArea == 2 ? widget->getLocalBounds().getCentre().toFloat().withX (1.0f)
                                           : resetTarget.getLocalBounds().getCentre().toFloat();
    const auto doubleTap = phoneEvent (resetTarget, resetPoint, resetPoint, juce::ModifierKeys::leftButtonModifier, 2);
    resetTarget.mouseDown (doubleTap);
    resetTarget.mouseUp (doubleTap);
    resetTarget.mouseDoubleClick (doubleTap);
    CHECK (juce::Component::getCurrentlyModalComponent() == nullptr);
    CHECK (editor.controller.cell ({ 0, 0 }).cycle == CellDefaults::cycle);
    CHECK (editor.controller.cell ({ 0, 0 }).cycleMask == CellDefaults::cycleMask);
    editor.controller.undo();
    CHECK (editor.controller.cell ({ 0, 0 }).cycle == 2);

    const auto end = handleCentre.translated (static_cast<float> (beat->getWidth()), 0.0f);
    handle->mouseDown (tap);
    handle->mouseDrag (phoneEvent (*handle, end, handleCentre));
    handle->mouseUp (phoneEvent (*handle, end, handleCentre, 0));
    CHECK (editor.controller.cell ({ 0, 0 }).cycle == 3);
    editor.controller.undo();
    CHECK (editor.controller.cell ({ 0, 0 }).cycle == 2);
    if (!phone)
    {
        phoneButton (editor, "Select pattern 2").onClick();
        phoneButton (editor, "Select pattern 1").onClick();
        CHECK (editor.controller.cell ({ 0, 0 }).cycle == 2);
    }
    editor.controller.undo();
    CHECK (editor.controller.cell ({ 0, 0 }).cycle == 1);
}

TEST_CASE ("A factory scale can be picked from the iPhone track settings", "[native-ui][iphone][scale]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    editor.setCompactViewport (true, 814, 409);
    editor.setSize (814, 409);
    const bool hasDisplay = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() != nullptr;
    if (hasDisplay)
        editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    editor.setVisible (true);

    phoneGrid (editor).trackSettingsButton (6).onClick();
    auto& scale = phoneButton (editor, "Scale preset");
    // The starter kit mixes drum pitches with C minor pentatonic on tracks 7–16.
    REQUIRE (scale.getButtonText() == "Custom");
    if (!hasDisplay)
        SKIP ("JUCE popup menus require a display.");

    const juce::ScopeGuard dismissPopup { [] { juce::PopupMenu::dismissAllActiveMenus(); } };
    const auto before = captureScale (editor.controller.state.playback.channels);
    scale.onClick();
    auto* popup = juce::Component::getCurrentlyModalComponent();
    REQUIRE (popup != nullptr);
    std::set<int> columns;
    juce::AccessibilityHandler* major = nullptr;
    for (auto* item : popup->getChildren())
        if (auto* handler = item->getAccessibilityHandler(); handler != nullptr)
        {
            if (handler->getTitle() == "Major")
                major = handler;
            if (handler->getTitle() == "Major" || handler->getTitle() == "Whole tone")
                columns.insert (item->getX());
        }
    CHECK (columns.size() == 2);
    REQUIRE (major != nullptr);
    auto& item = major->getComponent();
    const auto point = item.getLocalBounds().getCentre();
    REQUIRE (editor.getComponentAt (editor.getLocalPoint (&item, point)) == &item);

    editor.mouseDown (phoneEvent (item, point.toFloat(), point.toFloat()).getEventRelativeTo (&editor));
    REQUIRE (juce::Component::getCurrentlyModalComponent() == popup);
    REQUIRE (scale.isShowing());
    const auto popupCompletionPending = [&scale] { return scale.getProperties().contains (anchoredPopupProperty); };
    REQUIRE (popupCompletionPending());
    REQUIRE (major->getActions().invoke (juce::AccessibilityActionType::press));
    CHECK (juce::Component::getCurrentlyModalComponent() == nullptr);
    // JUCE leaves modal state before delivering the result callback.
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 2000.0;
    while (popupCompletionPending() && juce::Time::getMillisecondCounterHiRes() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    REQUIRE_FALSE (popupCompletionPending());
    CHECK (scale.getButtonText() == "Major");
    CHECK (scale.isShowing());
    CHECK (captureScale (editor.controller.state.playback.channels) != before);
}

TEST_CASE ("iPhone and compact AUv3 can edit a CC track through the note chooser", "[native-ui][iphone][auv3][cc][render]")
{
    const bool phone = GENERATE (true, false);
    juce::AudioProcessor::setTypeOfNextNewPlugin (phone ? juce::AudioProcessor::wrapperType_Standalone
                                                       : juce::AudioProcessor::wrapperType_AudioUnitv3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    for (int track : { 1, 2 })
        REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { track, 0, 1, 1 }));
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    editor.setCompactViewport (true, 814, 390, phone);
    editor.setSize (814, 390);
    editor.layout.firstTrack = editor.layout.firstTrackToReveal (0);
    editor.sync();
    auto& grid = phoneGrid (editor);
    const int pitch = editor.controller.state.playback.channels[0].note;
    editor.controller.begin ("Seed notes");
    editor.controller.editCell ({ 0, 0 }, Cell { .enabled = true, .velocity = 81, .roll = 3 });
    editor.controller.editCell ({ 0, 6 }, Cell { .enabled = true, .velocity = 36 });
    editor.controller.commit();

    editor.setVisible (true);
    NoteInput* input = nullptr;
    juce::Component* loopStart = nullptr;
    juce::Component* loopLength = nullptr;
    NoteChooser* chooser = nullptr;
    PreviewPanel* inspector = nullptr;
    ScaleInspector* scale = nullptr;
    std::vector<std::pair<juce::Component*, juce::Rectangle<int>>> header;
    for (auto* child : editor.getChildren())
    {
        if (auto* choice = dynamic_cast<NoteInput*> (child)) input = choice;
        if (child->getTitle() == "Channel loop start") loopStart = child;
        if (child->getTitle() == "Channel loop length") loopLength = child;
        if (auto* overlay = dynamic_cast<NoteChooser*> (child)) chooser = overlay;
        if (auto* preview = dynamic_cast<PreviewPanel*> (child)) inspector = preview;
        if (auto* panel = dynamic_cast<ScaleInspector*> (child)) scale = panel;
        if (child->isVisible() && !child->getBounds().isEmpty() && child->getBottom() <= editor.layout.compactHeaderBottom())
            header.emplace_back (child, child->getBounds());
    }
    REQUIRE (input != nullptr);
    REQUIRE (loopStart != nullptr);
    REQUIRE (loopLength != nullptr);
    REQUIRE (chooser != nullptr);
    REQUIRE (inspector != nullptr);
    REQUIRE (scale != nullptr);
    REQUIRE (inspector->isVisible());
    REQUIRE_FALSE (header.empty());
    const auto inspectorBounds = inspector->getBounds();
    const auto scaleBounds = inspectorBounds.withWidth (grid.getWidth());

    auto& opener = phoneButton (editor, "Settings channel 1");
    const auto openerBounds = editor.getLocalArea (&grid, opener.getBounds());
    opener.onClick();
    CHECK_FALSE (input->isVisible());
    REQUIRE_FALSE (loopStart->isVisible());
    REQUIRE_FALSE (loopLength->isVisible());
    REQUIRE (chooser->isVisible());
    CHECK (opener.getToggleState());
    CHECK (editor.getComponentAt (openerBounds.getCentre()) == &opener);
    CHECK (chooser->getX() > openerBounds.getRight());
    const auto trackAccent = Palette::channel (0, editor.controller.drumColors);
    CHECK (opener.findColour (juce::TextButton::buttonOnColourId) == trackAccent);
    const auto raised = opener.createComponentSnapshot (opener.getLocalBounds());
    CHECK (raised.getPixelAt (6, 4) != raised.getPixelAt (6, raised.getHeight() - 5));
    CHECK_FALSE (inspector->isVisible());
    CHECK (scale->isVisible());
    CHECK (scale->getBounds() == scaleBounds);
    for (const auto& [control, bounds] : header)
    {
        CHECK (control->isVisible());
        CHECK (control->getBounds() == bounds);
    }
    capturePhone (editor, phone ? "iphone-track-settings" : "compact-auv3-track-settings");
    const auto openerPoint = opener.getLocalBounds().getCentre().toFloat();
    editor.mouseDown (phoneEvent (opener, openerPoint, openerPoint));
    opener.onClick();
    CHECK_FALSE (chooser->isVisible());
    CHECK_FALSE (opener.getToggleState());
    opener.onClick();
    REQUIRE (chooser->isVisible());
    CHECK_FALSE (chooser->isAlwaysOnTop());
    CHECK_FALSE (input->isVisible());
    CHECK_FALSE (loopStart->isVisible());
    CHECK (editor.getComponentAt (openerBounds.getCentre()) == &opener);
    CHECK (grid.isVisible());
    CHECK_FALSE (inspector->isVisible());
    CHECK (scale->isVisible());
    CHECK (inspector->getBounds() == inspectorBounds);
    CHECK (chooser->getY() > editor.layout.compactHeaderBottom());
    CHECK (chooser->getBottom() < inspectorBounds.getY());
    for (const auto& [control, bounds] : header)
    {
        CHECK (control->isVisible());
        CHECK (control->getBounds() == bounds);
    }
    auto& noteMode = phoneButton (editor, "Note mode");
    auto& ccMode = phoneButton (editor, "CC mode");
    const auto switchBounds = noteMode.getBounds().getUnion (ccMode.getBounds());
    CHECK (chooser->getLocalBounds().contains (switchBounds));
    CHECK (editor.getLocalArea (chooser, switchBounds).getX() > openerBounds.getRight());
    CHECK (noteMode.getRight() == ccMode.getX() + 1);
    CHECK (noteMode.getHeight() >= 42);
    CHECK (noteMode.getToggleState());
    const int noteTop = chooser->getY();
    if (phone)
        CHECK (noteTop == editor.mainContentBounds().getY() + 10 + 12);
    capturePhone (editor, phone ? "iphone-note-mode-chooser" : "compact-auv3-note-mode-chooser");
    ccMode.onClick();
    CHECK (chooser->getY() == noteTop);
    REQUIRE (editor.controller.isControllerTrack (0));
    CHECK (ccMode.getToggleState());
    CHECK_FALSE (noteMode.getToggleState());
    CHECK (noteMode.getBounds().getUnion (ccMode.getBounds()) == switchBounds);
    CHECK_FALSE (input->isVisible());
    ValueControl* number = nullptr;
    for (auto* child : chooser->getChildren())
        if (child->getTitle() == "CC number")
            number = dynamic_cast<ValueControl*> (child);
    REQUIRE (number != nullptr);
    REQUIRE (number->isVisible());
    CHECK (number->getY() > switchBounds.getBottom());
    number->createAccessibilityHandler()->getValueInterface()->setValue (74.0);
    CHECK (editor.controller.state.playback.channels[0].ccNumber == 74);
    CHECK_FALSE (editor.controller.glidesToNext ({ 0, 0 }));
    CHECK (std::ranges::none_of (chooser->getChildren(), [] (auto* child) { return child->getTitle().containsIgnoreCase ("Glide"); }));
    capturePhone (editor, phone ? "iphone-cc-chooser" : "compact-auv3-cc-chooser");
    const auto numberPoint = number->valueFaceBounds().getCentre();
    number->mouseDoubleClick (phoneEvent (*number, numberPoint, numberPoint));
    auto* numberField = dynamic_cast<juce::TextEditor*> (number->getChildComponent (0));
    REQUIRE (numberField != nullptr);
    REQUIRE_FALSE (numberField->isReadOnly());
    numberField->setText ("84", false);
    auto& nextTrack = phoneButton (editor, "Settings channel 2");
    const auto switchTrack = [&] (juce::TextButton& button)
    {
        const auto point = button.getLocalBounds().getCentre();
        REQUIRE (editor.getComponentAt (editor.getLocalPoint (&button, point)) == &button);
        editor.mouseDown (phoneEvent (button, point.toFloat(), point.toFloat()));
        CHECK (chooser->isVisible());
        button.onClick();
        CHECK (chooser->isVisible());
        CHECK (scale->isVisible());
        CHECK (button.getToggleState());
    };
    switchTrack (nextTrack);
    CHECK_FALSE (opener.getToggleState());
    CHECK (noteMode.getToggleState());
    CHECK (nextTrack.findColour (juce::TextButton::buttonOnColourId) == Palette::channel (1, editor.controller.drumColors));
    switchTrack (opener);
    CHECK_FALSE (nextTrack.getToggleState());
    CHECK (ccMode.getToggleState());
    CHECK (numberField->isReadOnly());
    CHECK (number->value == 74);
    auto& transpose = phoneButton (editor, "Transpose all tracks up an octave");
    const auto transposePoint = transpose.getLocalBounds().getCentre().toFloat();
    editor.mouseDown (phoneEvent (transpose, transposePoint, transposePoint));
    CHECK (chooser->isVisible());
    CHECK (scale->isVisible());
    auto& menu = phoneButton (editor, "Open menu");
    const auto menuPoint = menu.getLocalBounds().getCentre().toFloat();
    editor.mouseDown (phoneEvent (menu, menuPoint, menuPoint));
    CHECK_FALSE (chooser->isVisible());
    CHECK (inspector->isVisible());
    CHECK_FALSE (scale->isVisible());
    REQUIRE (grid.isVisible());

    editor.controller.selected.set (0);
    editor.controller.notify();
    ValueControl* value = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* panel = dynamic_cast<PreviewPanel*> (child); panel != nullptr && panel->isVisible())
            for (auto* control : panel->getChildren())
                if (control->getTitle() == "Selected CC value")
                    value = dynamic_cast<ValueControl*> (control);
    REQUIRE (value != nullptr);
    CHECK (value->showAdjustmentArrows);
    value->createAccessibilityHandler()->getValueInterface()->setValue (0.0);
    CHECK (editor.controller.cell ({ 0, 0 }).controllerValue() == 0);
    CHECK (editor.controller.cell ({ 0, 0 }).velocity == 81);
    CHECK (editor.controller.cell ({ 0, 0 }).roll == 3);
    editor.controller.selected.set (6);
    editor.controller.notify();
    auto& glide = phoneButton (editor, "Glide to next");
    CHECK (glide.getWidth() == 42);
    CHECK (glide.getHeight() == 42);
    CHECK (glide.getX() > value->getRight());
    if (phone) CHECK (glide.getRight() == glide.getParentWidth() - 54);
    CHECK_FALSE (glide.getToggleState());
    glide.onClick();
    CHECK (glide.getToggleState());
    CHECK (editor.controller.glidesToNext ({ 0, 0 }));
    CHECK (editor.controller.glidesToNext ({ 0, 6 }));
    capturePhone (editor, phone ? "iphone-cc-grid" : "compact-auv3-cc-grid");
    glide.onClick();
    CHECK_FALSE (editor.controller.glidesToNext ({ 0, 0 }));
    CHECK_FALSE (editor.controller.glidesToNext ({ 0, 6 }));
    capturePhone (editor, phone ? "iphone-cc-hold-grid" : "compact-auv3-cc-hold-grid");

    phoneButton (editor, "Settings channel 1").onClick();
    REQUIRE (chooser->isVisible());
    noteMode.onClick();
    CHECK_FALSE (editor.controller.isControllerTrack (0));
    CHECK (editor.controller.state.playback.channels[0].note == pitch);
    CHECK (editor.controller.cell ({ 0, 0 }).velocity == 81);
    CHECK (editor.controller.cell ({ 0, 0 }).roll == 3);
    REQUIRE (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (chooser->isVisible());
}

TEST_CASE ("Phone power requires Select and a long press to solo", "[native-ui][iphone][solo]")
{
    PluginProcessor processor;
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    editor.setCompactViewport (true, 814, 390, true);
    editor.setSize (814, 390);
    editor.setVisible (true);
    auto& power = dynamic_cast<GestureButton&> (phoneButton (editor, "power channel 1"));
    const auto centre = power.getLocalBounds().toFloat().getCentre();
    const auto hold = [&]
    {
        auto event = phoneEvent (power, centre, centre);
        power.mouseDown (event);
        power.mouseUp ({ event.source, centre, {}, 1, 0, 0, 0, 0, &power, &power,
                         event.eventTime + juce::RelativeTime::milliseconds (500), centre, event.eventTime, 1, false });
    };
    const auto before = editor.controller.state.playback.sourceChannelMutes[0];
    hold();
    CHECK (editor.controller.soloedChannels().none());
    CHECK (editor.controller.state.playback.sourceChannelMutes[0] == before);
    phoneButton (editor, "Select modifier").onClick();
    hold();
    CHECK (editor.controller.soloedChannels() == EditorController::SoloChannels { 1 });
    hold();
    CHECK (editor.controller.soloedChannels().none());
    CHECK (editor.controller.state.playback.sourceChannelMutes[0] == before);
}

TEST_CASE ("Holding Select edits the solo group on touch", "[native-ui][touch][solo]")
{
    const int viewport = GENERATE (0, 1, 2);
    const bool phone = viewport == 0;
    if (!phone)
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_AudioUnitv3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    REQUIRE (processor.dispatchUiEngineCommand ("source_channel_mute", { 1, 3, true }));
    juce::TemporaryFile settingsFile (".settings");
    NativeEditor editor (processor, std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {}));
    editor.layout.touchTracks = true;
    editor.setCompactViewport (viewport != 2, 814, 409, phone);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.setVisible (true);
    const auto originalMutes = editor.controller.state.playback.sourceChannelMutes[0];
    auto& grid = phoneGrid (editor);
    auto& select = dynamic_cast<GestureButton&> (phoneButton (editor, "Select modifier"));
    const auto selectPoint = select.getLocalBounds().toFloat().getCentre();
    if (editor.layout.phoneTrackControls)
        grid.channelSettings (0);
    CHECK (editor.getComponentAt (select.getBounds().getCentre()) == &select);
    const auto press = phoneEvent (select, selectPoint, selectPoint);
    select.mouseDown (press);
    editor.mouseDown (press);
    REQUIRE (editor.controller.selectHeld);

    const auto toggleTrack = [&] (int track, bool adding)
    {
        if (editor.layout.phoneTrackControls)
        {
            if (!grid.trackSettingsButton (track).getToggleState())
                grid.channelSettings (track);
            auto& solo = phoneButton (editor, "Track solo");
            CHECK (solo.getButtonText() == (adding ? "Add to solo" : "Remove from solo"));
            solo.onClick();
        }
        else
        {
            auto& power = dynamic_cast<GestureButton&> (phoneButton (editor, "power channel " + juce::String (track + 1)));
            const auto point = power.getLocalBounds().toFloat().getCentre();
            power.mouseDown (phoneEvent (power, point, point));
            power.mouseUp (phoneEvent (power, point, point, 0));
        }
    };
    toggleTrack (0, true);
    toggleTrack (1, true);
    CHECK (editor.controller.soloedChannels() == EditorController::SoloChannels { 0b11 });
    toggleTrack (0, false);
    CHECK (editor.controller.soloedChannels() == EditorController::SoloChannels { 0b10 });
    toggleTrack (1, false);
    CHECK (editor.controller.soloedChannels().none());
    CHECK (editor.controller.state.playback.sourceChannelMutes[0] == originalMutes);
    select.mouseUp (phoneEvent (select, selectPoint, selectPoint, 0));
    CHECK_FALSE (editor.controller.selectHeld);
    CHECK_FALSE (editor.controller.selectLatched);
}

TEST_CASE ("Holding Select on iPad copies steps and sweeps the solo group", "[native-ui][touch][selection][solo]")
{
    const bool compact = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_AudioUnitv3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 4, 1, 92 }));
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    editor.setCompactViewport (compact, 814, 409, false);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    auto* peer = editor.getPeer();
    REQUIRE (peer != nullptr);
    const auto now = juce::Time::getCurrentTime();
    peer->handleMouseEvent (juce::MouseInputSource::pen, {}, {}, 0.0f, 0.0f, now.toMilliseconds());
    const auto& sources = juce::Desktop::getInstance().getMouseSources();
    const auto pen = std::find_if (sources.begin(), sources.end(), [] (const auto& pointer) { return pointer.isPen(); });
    REQUIRE (pen != sources.end());
    const auto touch = [pointer = *pen, now] (juce::Component& control, juce::Point<float> point, juce::Point<float> origin,
                                             int mods = juce::ModifierKeys::leftButtonModifier)
    {
        return juce::MouseEvent (pointer, point, juce::ModifierKeys (mods), 1, 0, 0, 0, 0, &control, &control,
                                 juce::Time::getCurrentTime(), origin, now, 1, point != origin);
    };

    auto& grid = phoneGrid (editor);
    auto& select = dynamic_cast<GestureButton&> (phoneButton (editor, "Select modifier"));
    const auto selectPoint = select.getLocalBounds().toFloat().getCentre();
    auto& controller = editor.controller;

    SECTION ("Copy survives lifting the Select finger before dropping")
    {
        const Location source { 0, 3 }, destination { 0, 6 };
        controller.selected.set (static_cast<size_t> (source.key()));
        select.onClick();
        REQUIRE (controller.selectLatched);
        select.mouseDown (phoneEvent (select, selectPoint, selectPoint));
        const auto from = grid.cellBounds (source).getCentre();
        const auto to = grid.cellBounds (destination).getCentre();
        grid.mouseDown (touch (grid, from, from));
        grid.mouseDrag (touch (grid, to, from));
        select.mouseUp (phoneEvent (select, selectPoint, selectPoint, 0));
        CHECK_FALSE (controller.selectHeld);
        grid.mouseUp (touch (grid, to, from, 0));
        CHECK (controller.cell (source).enabled);
        CHECK (controller.cell (destination) == controller.cell (source));
        CHECK (controller.selectLatched);
        controller.undo();
        CHECK_FALSE (controller.cell (destination).enabled);
        CHECK (controller.cell (source).enabled);
    }

    SECTION ("Sweeping toggles each track in the range and backtracking restores it")
    {
        controller.toggleSolo (0, true);
        controller.toggleSolo (2, true);
        select.mouseDown (phoneEvent (select, selectPoint, selectPoint));
        const auto trackButton = [&] (int channel) -> juce::TextButton&
        {
            return compact ? grid.trackSettingsButton (channel)
                           : phoneButton (editor, "power channel " + juce::String (channel + 1));
        };
        auto& first = dynamic_cast<GestureButton&> (trackButton (0));
        const auto from = first.getLocalBounds().toFloat().getCentre();
        const auto pointIn = [&] (int channel)
        {
            auto& target = trackButton (channel);
            return first.getLocalPoint (&target, target.getLocalBounds().toFloat().getCentre());
        };
        first.mouseDown (touch (first, from, from));
        first.mouseDrag (touch (first, pointIn (2), from));
        CHECK (controller.soloedChannels() == EditorController::SoloChannels { 0b010 });
        first.mouseDrag (touch (first, pointIn (1), from));
        CHECK (controller.soloedChannels() == EditorController::SoloChannels { 0b110 });
        first.mouseUp (touch (first, pointIn (1), from, 0));
        select.mouseUp (phoneEvent (select, selectPoint, selectPoint, 0));
        CHECK (controller.soloedChannels() == EditorController::SoloChannels { 0b110 });
    }
}

TEST_CASE ("Touch track pencil opens freehand drawing for just that track", "[native-ui][iphone][velocity-draw]")
{
    const bool phone = GENERATE (false, true);
    juce::TemporaryFile settings (".settings");
    const auto preferences = std::make_shared<juce::PropertiesFile> (settings.getFile(), juce::PropertiesFile::Options {});
    PluginProcessor processor;
    for (int track : { 1, 2 })
        REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, track, 1, 1, 90 }));
    NativeEditor editor (processor, preferences);
    editor.layout.touchTracks = true;
    if (phone)
        editor.setCompactViewport (true, 814, 390);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.setVisible (true);
    auto& grid = phoneGrid (editor);
    editor.sync();
    auto& draw = phoneButton (editor, "Draw velocity track 2");
    CHECK (editor.getComponentAt (editor.getLocalArea (&draw, draw.getLocalBounds()).getCentre()) == &draw);
    capturePhone (editor, phone ? "phone-pencil" : "ipad-pencil");
    draw.onClick();
    if (!phone) phoneButton (editor, "Draw velocity").onClick();
    capturePhone (editor, phone ? "phone-velocity" : "ipad-velocity");
    CHECK_FALSE (draw.isVisible());
    auto& header = phone ? static_cast<juce::Component&> (grid.trackSettingsButton (0)) : grid.trackNoteInput (0);
    REQUIRE (header.isVisible());
    const auto headerPoint = header.getBounds().toFloat().getCentre();
    CHECK (grid.getComponentAt (headerPoint.toInt()) == &grid);
    const auto bounds = grid.velocityDrawingBounds();
    REQUIRE_FALSE (bounds.isEmpty());
    const auto from = grid.cellBounds ({ 1, 0 }).getCentre().withY (bounds.getCentreY());
    const auto to = from.withY (bounds.getBottom() - 2);
    grid.mouseDown (phoneEvent (grid, from, from));
    grid.mouseDrag (phoneEvent (grid, to, from));
    grid.mouseUp (phoneEvent (grid, to, from, 0));
    grid.mouseDown (phoneEvent (grid, headerPoint, headerPoint));
    grid.mouseUp (phoneEvent (grid, headerPoint, headerPoint, 0));
    REQUIRE_FALSE (grid.velocityDrawingBounds().isEmpty());
    grid.mouseDown (phoneEvent (grid, from, from));
    grid.mouseDrag (phoneEvent (grid, to, from));
    grid.mouseUp (phoneEvent (grid, to, from, 0));
    grid.finishVelocityDrawing();
    CHECK (grid.getComponentAt (headerPoint.toInt()) != &grid);
    CHECK (editor.controller.cell ({ 0, 0 }).velocity < 10);
    editor.controller.undo();
    CHECK (editor.controller.cell ({ 1, 0 }).velocity < 10);
    CHECK (editor.controller.cell ({ 0, 0 }).velocity == 90);
    editor.controller.undo();
    CHECK (editor.controller.cell ({ 1, 0 }).velocity == 90);

    if (phone)
        grid.trackSettingsButton (1).onClick();
    else
        draw.onClick();
    auto& clear = phoneButton (editor, "Clear track");
    CHECK (editor.getComponentAt (editor.getLocalArea (&clear, clear.getLocalBounds()).getCentre()) == &clear);
    if (phone)
    {
        clear.onClick();
        CHECK (editor.controller.cell ({ 1, 0 }).enabled);
    }
    clear.onClick();
    CHECK_FALSE (editor.controller.cell ({ 1, 0 }).enabled);
    CHECK (editor.controller.cell ({ 0, 0 }).enabled);
}

TEST_CASE ("The iPhone track menu clears one track and closes after confirmation", "[native-ui][iphone][track-scroll]")
{
    const int zoom = GENERATE (4, 8);
    juce::TemporaryFile settings (".settings");
    const auto preferences = std::make_shared<juce::PropertiesFile> (settings.getFile(), juce::PropertiesFile::Options {});
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 2, 1, 1, 90 }));
    NativeEditor editor (processor, preferences);
    editor.setCompactViewport (true, 814, 390);
    editor.setSize (814, 390);
    editor.setCompactVisibleTracks (zoom);
    auto& grid = phoneGrid (editor);
    CHECK ((grid.layout.maxFirstTrack() > 0) == (zoom < editor.layout.channels));
    for (const auto* child : grid.getChildren())
        if (child->getTitle().startsWith ("clear channel "))
            CHECK_FALSE (child->isVisible());
    auto& track = grid.trackSettingsButton (0);
    track.onClick();
    auto& clearTrack = phoneButton (editor, "Clear track");
    clearTrack.onClick();
    CHECK (clearTrack.isVisible());
    CHECK (editor.controller.cell ({ 0, 0 }).enabled);
    clearTrack.onClick();
    CHECK_FALSE (clearTrack.isVisible());
    CHECK_FALSE (track.getToggleState());
    CHECK_FALSE (editor.controller.cell ({ 0, 0 }).enabled);
    CHECK (editor.controller.cell ({ 1, 0 }).enabled);
    editor.controller.undo();
    CHECK (editor.controller.cell ({ 0, 0 }).enabled);
}

TEST_CASE ("Inspector transparency follows the viewport across step, Generate and Scale surfaces", "[native-ui][iphone][inspector]")
{
    juce::TemporaryFile settings (".settings");
    const auto preferences = std::make_shared<juce::PropertiesFile> (settings.getFile(), juce::PropertiesFile::Options {});
    PluginProcessor processor;
    preferences->setValue ("transparentInspector", true);
    NativeEditor editor (processor, preferences);
    editor.setCompactViewport (true, 814, 390);
    editor.setSize (814, 390);
    auto& track = phoneGrid (editor).trackSettingsButton (0);
    PreviewPanel* preview = nullptr;
    GeneratorInspector* generator = nullptr;
    ScaleInspector* scale = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (auto* steps = dynamic_cast<PreviewPanel*> (child)) preview = steps;
        if (auto* controls = dynamic_cast<GeneratorInspector*> (child)) generator = controls;
        if (auto* presets = dynamic_cast<ScaleInspector*> (child)) scale = presets;
    }
    REQUIRE (preview != nullptr);
    REQUIRE (generator != nullptr);
    REQUIRE (scale != nullptr);
    const auto checkSurface = [] (juce::Component& panel, bool transparent)
    {
        REQUIRE (panel.isVisible());
        juce::Image image (juce::Image::ARGB, panel.getWidth(), panel.getHeight(), true);
        juce::Graphics g (image);
        panel.paint (g);
        CHECK (image.getPixelAt (panel.getWidth() / 2, 6).isTransparent() == transparent);
    };
    for (auto* child : editor.getChildren())
        CHECK (child->getTitle() != "Transparent inspector");
    checkSurface (*preview, false);
    phoneButton (editor, "Generate").onClick();
    checkSurface (*generator, false);
    phoneButton (editor, "Open pattern settings").onClick();
    phoneButton (editor, "Close pattern settings").onClick();
    track.onClick();
    checkSurface (*scale, false);
    track.onClick();

    preferences->setValue ("transparentInspector", false);
    editor.setCompactViewport (false, Layout::fullWidth, Layout::fullHeight);
    editor.setSize (Layout::fullWidth, Layout::fullHeight);
    checkSurface (*preview, true);
    for (auto* panel : std::array<juce::Component*, 3> { preview, generator, scale })
        CHECK (static_cast<bool> (panel->getProperties()[transparentInspectorProperty]));

    editor.setCompactViewport (true, 814, 390, true);
    editor.setSize (814, 390);
    checkSurface (*preview, false);
}

TEST_CASE ("Compact Copy keeps the Select control and layer indicators independent", "[native-ui][iphone][selection-heading]")
{
    const bool phone = GENERATE (false, true);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 87, 75, 3, 5, 2 }));
    NativeEditor editor (processor);
    editor.setCompactViewport (true, 814, 409, phone);
    editor.setSize (814, 409);
    editor.controller.selected.set (0);
    editor.sync();
    auto& select = dynamic_cast<GestureButton&> (phoneButton (editor, "Select modifier"));
    CHECK (select.getButtonText() == "Select");
    CHECK (select.getToggleState());
    CHECK_FALSE (phoneButton (editor, "Velocity editing layer").getToggleState());
    const auto centre = select.getLocalBounds().toFloat().getCentre();
    select.mouseDown (phoneEvent (select, centre, centre));
    select.mouseUp (phoneEvent (select, centre, centre, 0));
    CHECK (editor.controller.selectLatched);
    if (phone)
    {
        CHECK_FALSE (phoneGrid (editor).isCopyMode());
        return;
    }
    auto& copy = phoneButton (editor, "Copy");
    CHECK (&copy != &select);
    CHECK_FALSE (copy.getToggleState());
    copy.onClick();
    CHECK (copy.getToggleState());
    auto& grid = phoneGrid (editor);
    const auto first = grid.layout.cell ({ 0, 0 }).getCentre();
    const auto last = grid.layout.cell ({ 1, 4 }).getCentre();
    grid.mouseDown (phoneEvent (grid, first, first));
    grid.mouseDrag (phoneEvent (grid, last, first));
    grid.mouseUp (phoneEvent (grid, last, first));
    CHECK (editor.controller.cell ({ 0, 0 }).enabled);
    CHECK (editor.controller.cell ({ 1, 4 }) == editor.controller.cell ({ 0, 0 }));
    editor.controller.undo();
    CHECK (editor.controller.cell ({ 0, 0 }).enabled);
    CHECK_FALSE (editor.controller.cell ({ 1, 4 }).enabled);
}

TEST_CASE ("iPhone pattern navigation ignores selection mode and closes when the project changes", "[native-ui][iphone]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 111, 100, 1, 1, 1 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 3, 1, 1, 1, 44, 100, 1, 1, 1 }));
    NativeEditor editor (processor);
    editor.setCompactViewport (true, 814, 390);
    editor.setSize (814, 390);
    editor.controller.selectLatched = true;
    editor.controller.selected.set (0);
    editor.sync();
    auto& grid = phoneGrid (editor);
    phoneButton (editor, "Pattern bank").onClick();
    CHECK_FALSE (grid.isVisible());
    CHECK (phoneButton (editor, "Pattern bank").getAlpha() == Catch::Approx (1.0f));
    CHECK (phoneButton (editor, "Open menu").isVisible());
    CHECK (phoneButton (editor, "Open menu").getAlpha() == Catch::Approx (0.10f).margin (0.002f));
    CHECK (phoneButton (editor, "Choose pattern 1").getDescription() == "Contains steps");
    CHECK (phoneButton (editor, "Choose pattern 2").getDescription() == "Empty");
    CHECK (phoneButton (editor, "Choose pattern 3").getDescription() == "Contains steps");
    capturePhone (editor, "iphone-pattern-dots");
    phoneButton (editor, "Choose pattern 3").onClick();
    CHECK (grid.isVisible());
    CHECK (phoneButton (editor, "Open menu").getAlpha() == Catch::Approx (1.0f));
    CHECK (editor.controller.source() == 2);
    CHECK (editor.controller.copySource == -1);
    CHECK (editor.controller.cell ({ 0, 0 }).velocity == 44);
    phoneButton (editor, "Pattern bank").onClick();
    phoneButton (editor, "Pattern bank").onClick();
    CHECK (editor.controller.source() == 2);
    phoneButton (editor, "Pattern bank").onClick();
    phoneButton (editor, "Choose pattern 1").onClick();
    CHECK (editor.controller.cell ({ 0, 0 }).velocity == 111);
    phoneButton (editor, "Pattern bank").onClick();
    processor.resetProject();
    editor.controller.poll();
    editor.sync();
    for (auto* child : editor.getChildren())
        if (child->getTitle() == "Pattern picker")
            CHECK_FALSE (child->isVisible());
    CHECK (editor.controller.copySource == -1);

    editor.setCompactViewport (true, 814, 390, false);
    phoneButton (editor, "Pattern bank").onClick();
    auto& tile = phoneButton (editor, "Choose pattern 1");
    CHECK (grid.isVisible());
    CHECK_FALSE (tile.getParentComponent()->isOpaque());
    CHECK (tile.getHeight() == 44);
}

TEST_CASE ("iPhone settings remember context and pattern clearing requires the same pattern twice", "[native-ui][iphone][scale]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 2, 1, 1, 1, 90 }));
    NativeEditor editor (processor);
    editor.setCompactViewport (true, 814, 390);
    editor.setSize (814, 390);
    auto& recordButton = phoneButton (editor, "Arm Record");
    auto& menuButton = phoneButton (editor, "Open menu");
    auto& select = dynamic_cast<GestureButton&> (phoneButton (editor, "Select modifier"));
    const auto tapSelect = [&]
    {
        const auto bounds = select.getBounds();
        const auto point = juce::Point<float> { static_cast<float> (bounds.getWidth() - 4), 18 };
        select.mouseDown (phoneEvent (select, point, point));
        CHECK (select.getBounds() == bounds);
        select.mouseUp (phoneEvent (select, point, point, 0));
    };
    tapSelect();
    CHECK (editor.controller.selectLatched);
    CHECK (select.getToggleState());
    tapSelect();
    CHECK_FALSE (editor.controller.selectLatched);
    CHECK (recordButton.isVisible());
    auto& pattern = phoneButton (editor, "Open pattern settings");
    const auto patternBounds = pattern.getBounds();
    const auto recordBounds = recordButton.getBounds();
    const auto menuBounds = menuButton.getBounds();
    CHECK (pattern.getProperties().contains ("dropdown"));
    CHECK (pattern.getWidth() < dropdownWidth (pattern.getButtonText()));
    CHECK (menuButton.getWidth() == 42);
    pattern.onClick();
    CHECK (pattern.getBounds() == patternBounds);
    CHECK (pattern.getToggleState());
    CHECK (pattern.getAlpha() == Catch::Approx (1.0f));
    CHECK (recordButton.isVisible());
    CHECK (recordButton.getAlpha() == Catch::Approx (0.10f).margin (0.002f));
    CHECK (recordButton.getBounds() == recordBounds);
    CHECK (editor.getComponentAt (recordBounds.getCentre()) != &recordButton);
    CHECK (menuButton.isVisible());
    CHECK (menuButton.getAlpha() == Catch::Approx (0.10f).margin (0.002f));
    CHECK (menuButton.getBounds() == menuBounds);
    auto& clearButton = phoneButton (editor, "Clear pattern");
    CHECK (clearButton.isVisible());
    CHECK (clearButton.getButtonText() == "Clear pattern");
    CHECK_FALSE (clearButton.getProperties().contains ("phoneMenuIcon"));
    capturePhone (editor, "iphone-panel-pattern");
    const auto outside = recordBounds.getCentre().toFloat();
    editor.mouseDown (phoneEvent (editor, outside, outside));
    CHECK_FALSE (pattern.getToggleState());
    CHECK_FALSE (clearButton.isVisible());
    pattern.onClick();
    phoneButton (editor, "Clear pattern").onClick();
    CHECK_FALSE (static_cast<bool> (clearButton.getProperties()["clearPrompt"]));
    CHECK (editor.controller.cell ({ 0, 0 }).enabled);
    editor.controller.selectSource (1);
    phoneButton (editor, "Clear pattern").onClick();
    CHECK (editor.controller.cell ({ 0, 0 }).enabled);
    phoneButton (editor, "Clear pattern").onClick();
    CHECK_FALSE (editor.controller.cell ({ 0, 0 }).enabled);
    CHECK (phoneGrid (editor).isVisible());
    CHECK_FALSE (clearButton.isVisible());
    editor.controller.undo();
    CHECK (editor.controller.cell ({ 0, 0 }).enabled);
    CHECK (phoneButton (editor, "Arm Record").isVisible());
    phoneButton (editor, "Open menu").onClick();
    CHECK (pattern.isVisible());
    CHECK (pattern.getAlpha() == Catch::Approx (0.10f).margin (0.002f));
    CHECK (menuButton.getAlpha() == Catch::Approx (1.0f));
    CHECK_FALSE (clearButton.isVisible());
    phoneButton (editor, "Feel").onClick();
    ValueControl* swingTarget = nullptr;
    for (auto* child : editor.getChildren())
        if (child->isVisible() && child->getTitle() == "Swing target")
            swingTarget = dynamic_cast<ValueControl*> (child);
    REQUIRE (swingTarget != nullptr);
    CHECK (swingTarget->minimum == 0);
    CHECK (swingTarget->maximum == 1);
    CHECK (swingTarget->format (0) == "1x");
    REQUIRE (processor.dispatchUiEngineCommand ("swing_subdivision", { 2 }));
    editor.controller.refresh();
    CHECK (swingTarget->value == 1);
    CHECK (swingTarget->format (swingTarget->value) == "2x");
    phoneButton (editor, "Close menu").onClick();
    phoneButton (editor, "Open menu").onClick();
    CHECK (phoneButton (editor, "Settings").getToggleState());
    phoneButton (editor, "Close menu").onClick();
    auto& trackSettings = phoneButton (editor, "Settings channel 2");
    trackSettings.onClick();
    CHECK (trackSettings.getToggleState());
    CHECK (menuButton.isVisible());
    CHECK (menuButton.getAlpha() == Catch::Approx (1.0f));
    trackSettings.onClick();
    CHECK_FALSE (trackSettings.getToggleState());
    phoneButton (editor, "Open menu").onClick();
    CHECK (phoneButton (editor, "Settings").getToggleState());
    phoneButton (editor, "Close menu").onClick();
}

TEST_CASE ("Compact touch layouts clear selection without moving mode controls", "[native-ui][iphone][auv3]")
{
    const bool phone = GENERATE (false, true);
    const int steps = GENERATE (16, 32);
    juce::AudioProcessor::setTypeOfNextNewPlugin (phone ? juce::AudioProcessor::wrapperType_Standalone
                                                       : juce::AudioProcessor::wrapperType_AudioUnitv3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, steps }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 100 }));
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    editor.setCompactViewport (true, 814, 390, phone);
    editor.setSize (814, 390);
    editor.layout.firstTrack = editor.layout.firstTrackToReveal (0);
    editor.sync();

    auto& grid = phoneGrid (editor);
    auto& velocity = phoneButton (editor, "Velocity editing layer");
    auto& probability = phoneButton (editor, "Prob editing layer");
    auto& select = phoneButton (editor, "Select modifier");
    const auto modeBounds = [&] { return std::array { velocity.getBounds(), probability.getBounds(), select.getBounds() }; };
    const auto idleBounds = modeBounds();
    const auto tap = [] (juce::Component& component, juce::Point<float> point)
    {
        component.mouseDown (phoneEvent (component, point, point));
        component.mouseUp (phoneEvent (component, point, point, 0));
    };
    const auto active = grid.layout.cell ({ 0, 2 }).getCentre();
    const auto empty = grid.layout.cell ({ 0, 3 }).getCentre();

    tap (select, select.getLocalBounds().toFloat().getCentre());
    REQUIRE (editor.controller.selectLatched);
    tap (grid, active);
    REQUIRE (editor.controller.selected.count() == 1);
    CHECK (modeBounds() == idleBounds);
    for (auto* child : editor.getChildren())
        if (child->getTitle() == "Deselect cells")
            CHECK_FALSE (child->isVisible());

    tap (grid, empty);
    CHECK (editor.controller.selected.none());
    CHECK (editor.controller.selectLatched);

    for (auto* layer : { &probability, &velocity })
    {
        if (!editor.controller.selectLatched)
            tap (select, select.getLocalBounds().toFloat().getCentre());
        tap (grid, active);
        REQUIRE (editor.controller.selected.count() == 1);
        tap (*layer, layer->getLocalBounds().toFloat().getCentre());
        CHECK (editor.controller.selected.none());
        CHECK_FALSE (editor.controller.selectLatched);
        CHECK (layer->getToggleState());
        CHECK (modeBounds() == idleBounds);
    }
}

TEST_CASE ("iPhone toolbar avoids overlapping page recording and selection controls at its minimum size", "[native-ui][iphone][render]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    bool openedLink = false;
    processor.showLinkSettings = [&openedLink] (juce::Component&) { openedLink = true; };
    bool openedMidi = false;
    processor.showStandaloneMidiOutputMenu = [&openedMidi] (juce::Component&) { openedMidi = true; };
    processor.standaloneMidiMenuItems = [&openedMidi] (juce::Component&)
    {
        juce::PopupMenu options;
        options.addSectionHeader ("MIDI output destination");
        options.addItem ("KSH Output", true, true, [] {});
        options.addSectionHeader ("MIDI routing");
        options.addItem ("MIDI Thru", [&openedMidi] { openedMidi = true; });
        return options;
    };
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, 32 }));
    NativeEditor editor (processor);
    editor.setCompactViewport (true, 814, 390);
    editor.setSize (814, 390);
    editor.layout.firstTrack = editor.layout.firstTrackToReveal (0);
    editor.sync();
    editor.controller.selected.set (0);
    editor.sync();
    std::vector<juce::Rectangle<int>> buttons;
    for (auto* child : editor.getChildren())
    {
        if (!child->isVisible() || child->getY() >= Layout::compactHeaderHeight)
            continue;
        CHECK (editor.getLocalBounds().contains (child->getBounds()));
        for (const auto& bounds : buttons)
            CHECK_FALSE (bounds.intersects (child->getBounds()));
        buttons.push_back (child->getBounds());
    }
    CHECK (phoneGrid (editor).layout.cellHeight() >= 31.0f);
    const auto& undo = phoneButton (editor, "undo");
    const auto& redo = phoneButton (editor, "redo");
    const auto& pads = phoneButton (editor, "Show pads");
    const auto& record = phoneButton (editor, "Arm Record");
    const auto& tempo = phoneButton (editor, "Set tempo");
    const auto& children = editor.getChildren();
    const auto metro = std::find_if (children.begin(), children.end(),
                                     [] (auto* child) { return child->getTitle() == "Metronome"; });
    REQUIRE (metro != children.end());
    CHECK_FALSE ((*metro)->isVisible());
    const auto& play = phoneButton (editor, "Play");
    const auto& pattern = phoneButton (editor, "Open pattern settings");
    const auto& menu = phoneButton (editor, "Open menu");
    CHECK (phoneButton (editor, "Pattern bank").getX() == 0);
    CHECK (menu.getRight() == editor.getWidth());
    std::sort (buttons.begin(), buttons.end(), [] (const auto& a, const auto& b) { return a.getX() < b.getX(); });
    std::vector<int> gaps;
    for (size_t i = 1; i < buttons.size(); ++i)
        if (const int gap = buttons[i].getX() - buttons[i - 1].getRight(); gap > 0)
            gaps.push_back (gap);
    REQUIRE_FALSE (gaps.empty());
    const auto [smallestGap, largestGap] = std::minmax_element (gaps.begin(), gaps.end());
    CHECK (*largestGap - *smallestGap <= 1);
    CHECK (undo.getRight() == redo.getX());
    CHECK (redo.getRight() < pads.getX());
    CHECK (tempo.getWidth() == 46);
    CHECK (phoneButton (editor, "Pattern bank").getWidth() == 50);
    const auto& headerMutes = phoneButton (editor, "Mutes");
    CHECK (headerMutes.getX() > pads.getRight());
    CHECK (headerMutes.getRight() < record.getX());
    const int padGap = record.getX() - pads.getRight();
    CHECK (padGap > 0);
    CHECK (record.getRight() < tempo.getX());
    CHECK (tempo.getRight() < play.getX());
    CHECK (pattern.getRight() < menu.getX());
    CHECK (play.getRight() < pattern.getX());
    capturePhone (editor, "iphone-32-minimum");
    phoneButton (editor, "Open menu").onClick();
    for (const auto* page : { "Project", "Feel", "Settings", "About" })
    {
        CAPTURE (page);
        auto& tab = phoneButton (editor, page);
        tab.onClick();
        CHECK (tab.getToggleState());
        CHECK (tab.getProperties().contains ("phoneMenuIcon"));
        buttons.clear();
        for (auto* child : editor.getChildren())
        {
            if (!child->isVisible())
                continue;
            CHECK (editor.getLocalBounds().contains (child->getBounds()));
            for (const auto& bounds : buttons)
                CHECK_FALSE (bounds.intersects (child->getBounds()));
            buttons.push_back (child->getBounds());
        }
        capturePhone (editor, "iphone-minimum-menu-" + juce::String (page).toLowerCase());
    }
    auto& midiOutput = phoneButton (editor, "MIDI settings");
    CHECK (midiOutput.getY() == phoneButton (editor, "About").getY());
    CHECK (phoneButton (editor, "Settings").getRight() < midiOutput.getX());
    CHECK (phoneButton (editor, "About").getRight() < phoneButton (editor, "Grid").getX());
    midiOutput.onClick();
    auto& link = phoneButton (editor, "Ableton Link");
    link.onClick();
    CHECK (openedLink);
    auto& midiThru = phoneButton (editor, "MIDI Thru");
    CHECK (midiThru.getScreenY() > midiOutput.getScreenY());
    CHECK (phoneButton (editor, "KSH Output").getToggleState());
    capturePhone (editor, "iphone-midi-menu");
    midiThru.onClick();
    CHECK (openedMidi);
    phoneButton (editor, "Close menu").onClick();
    auto& generate = phoneButton (editor, "Generate");
    CHECK (generate.getWidth() >= 42);
    CHECK (generate.getX() > redo.getRight());
    CHECK (generate.getRight() < pads.getX());
    generate.onClick();
    GeneratorInspector* generator = nullptr;
    for (auto* child : editor.getChildren())
        if (child->getTitle() == "Generate inspector")
            generator = dynamic_cast<GeneratorInspector*> (child);
    REQUIRE (generator != nullptr);
    juce::Slider* density = nullptr;
    juce::Slider* chaos = nullptr;
    for (auto* child : generator->getChildren())
    {
        if (child->getTitle() == "Density") density = dynamic_cast<juce::Slider*> (child);
        if (child->getTitle() == "Complexity") chaos = dynamic_cast<juce::Slider*> (child);
    }
    REQUIRE (density != nullptr);
    REQUIRE (chaos != nullptr);
    CHECK (generate.getToggleState());
    pattern.onClick();
    CHECK (generate.getY() == pattern.getY());
    CHECK (generate.getAlpha() < 1.0f);
    auto& gridLength = phoneButton (editor, "Grid Length");
    CHECK (gridLength.getButtonText() == "32 steps");
    CHECK (gridLength.getHeight() >= 44);
    const auto patternPanel = editor.createComponentSnapshot (editor.getLocalBounds());
    const int panelSampleX = editor.getWidth() / 2;
    CHECK (patternPanel.getPixelAt (panelSampleX, gridLength.getBottom() + 32) == Palette::shell);
    CHECK (patternPanel.getPixelAt (panelSampleX, editor.getHeight() - 24) == Palette::shell);
    CHECK (patternPanel.getPixelAt (panelSampleX, editor.getHeight() - 8) != Palette::shell);
    capturePhone (editor, "iphone-pattern-menu");
    gridLength.onClick();
    auto& increase = phoneButton (editor, "Increase grid length by one step");
    increase.onClick();
    CHECK (editor.controller.state.playback.stepCount == 33);
    juce::Slider* lengthSlider = nullptr;
    for (auto* child : increase.getParentComponent()->getChildren())
        if (child->getTitle() == "Grid length in steps")
            lengthSlider = dynamic_cast<juce::Slider*> (child);
    REQUIRE (lengthSlider != nullptr);
    lengthSlider->setValue (64, juce::sendNotificationSync);
    CHECK (editor.controller.state.playback.stepCount == 64);
    capturePhone (editor, "iphone-grid-length");
    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (increase.getParentComponent()->isVisible());
    pattern.onClick();
    REQUIRE (generate.isVisible());
    generate.onClick();
    REQUIRE (density->isVisible());
    REQUIRE (chaos->isVisible());
    auto& stepGrid = phoneGrid (editor);
    CHECK (stepGrid.isVisible());
    CHECK (gridBoundsInEditor (stepGrid).getBottom() == generator->getY());
    CHECK (generator->getLocalBounds().contains (density->getBounds().getUnion (chaos->getBounds())));
    CHECK (density->getRight() < chaos->getX());
    CHECK (density->getHeight() >= 42);
    const auto centre = density->getLocalBounds().getCentre().toFloat();
    REQUIRE (editor.controller.cell ({ 0, 0 }).enabled);
    const auto defaultPattern = editor.controller.state.playback.sources[0];
    density->mouseDown (phoneEvent (*density, centre, centre));
    CHECK (editor.controller.cell ({ 0, 0 }).enabled);
    CHECK (editor.controller.cell ({ 0, 16 }).enabled);
    CHECK (editor.controller.cell ({ 0, 48 }).enabled);
    density->mouseUp (phoneEvent (*density, centre, centre, 0));
    CHECK (chaos->getValue() == 0.0);
    const auto firstGroovePattern = editor.controller.state.playback.sources[0];
    auto& firstGroove = phoneButton (editor, "Groove A, Four on the Floor");
    auto& nextGroove = phoneButton (editor, "Groove B, Half-Time");
    CHECK (firstGroove.getButtonText() == "A");
    CHECK (phoneButton (editor, "Groove C, Broken Beat").getButtonText() == "C");
    auto& rock = phoneButton (editor, "Groove D, Rock");
    auto& lastGroove = phoneButton (editor, "Groove E, Funk");
    CHECK (rock.getButtonText() == "D");
    CHECK (lastGroove.getButtonText() == "E");
    const auto grooveButtonCount = std::count_if (generator->getChildren().begin(), generator->getChildren().end(),
                                                 [] (juce::Component* child) { return child->getTitle().startsWith ("Groove "); });
    CHECK (grooveButtonCount == 5);
    CHECK (firstGroove.getToggleState());
    CHECK (firstGroove.getRight() < nextGroove.getX());
    CHECK (density->getX() - lastGroove.getRight() >= 24);
    CHECK (chaos->getX() - density->getRight() >= 24);
    CHECK (firstGroove.getHeight() == density->getHeight());
    capturePhone (editor, "iphone-generate");
    rock.onClick();
    CHECK (rock.getToggleState());
    const auto rockPattern = editor.controller.state.playback.sources[0];
    lastGroove.onClick();
    CHECK (lastGroove.getToggleState());
    CHECK_FALSE (rock.getToggleState());
    CHECK (editor.controller.state.playback.sources[0] != rockPattern);
    editor.controller.undo();
    CHECK (editor.controller.state.playback.sources[0] == rockPattern);
    editor.controller.undo();
    CHECK (editor.controller.state.playback.sources[0] == firstGroovePattern);
    nextGroove.onClick();
    CHECK (nextGroove.getToggleState());
    CHECK_FALSE (firstGroove.getToggleState());
    CHECK (editor.controller.state.playback.sources[0] != firstGroovePattern);
    editor.controller.undo();
    CHECK (editor.controller.state.playback.sources[0] == firstGroovePattern);
    editor.controller.undo();
    CHECK (editor.controller.state.playback.sources[0] == defaultPattern);
    auto& select = phoneButton (editor, "Select modifier");
    select.onClick();
    CHECK (generate.getToggleState());
    const auto& kicks = defaultPattern[0];
    const auto nextHit = std::find_if (kicks.begin() + 1, kicks.begin() + 16, [] (const Cell& cell) { return cell.enabled; });
    REQUIRE (nextHit != kicks.begin() + 16);
    const Location step { 0, static_cast<int> (nextHit - kicks.begin()) };
    const auto stepPoint = stepGrid.cellBounds (step).getCentre();
    stepGrid.mouseDown (phoneEvent (stepGrid, stepPoint, stepPoint));
    stepGrid.mouseUp (phoneEvent (stepGrid, stepPoint, stepPoint, 0));
    CHECK (editor.controller.selected.test (static_cast<size_t> (step.key())));
    CHECK (select.getToggleState());
    CHECK_FALSE (generate.getToggleState());
    CHECK_FALSE (generator->isVisible());
    phoneButton (editor, "Open menu").onClick();
    CHECK (generate.getAlpha() < 1.0f);

    phoneButton (editor, "Settings").onClick();
    auto& metronome = phoneButton (editor, "Metronome");
    const auto& metronomeSound = phoneButton (editor, "Metronome sound...");
    CHECK (metronome.getRight() < metronomeSound.getX());
    CHECK (std::abs (metronome.getWidth() - metronomeSound.getWidth()) <= 1);
    CHECK (metronome.getHeight() == phoneButton (editor, "Recording timing options").getHeight());
    CHECK (metronome.getY() == metronomeSound.getY());
    metronome.setToggleState (true, juce::sendNotificationSync);
    CHECK (processor.isStandaloneMetronomeEnabled());
    editor.setVisible (true);
    const auto& moduleView = phoneButton (editor, "Sound modules");
    const auto& melodic = phoneButton (editor, "Melodic");
    const auto& song = phoneButton (editor, "Song");
    const auto& mainGrid = phoneButton (editor, "Grid");
    CHECK (mainGrid.getBottom() < moduleView.getY());
    CHECK (moduleView.getBottom() < melodic.getY());
    CHECK (melodic.getBottom() < song.getY());
    for (const auto* mode : { &mainGrid, &moduleView, &melodic, &song })
    {
        CHECK (mode->getRight() == editor.getWidth());
        CHECK (buttonArtworkBounds (*mode).getCentreX() + mode->getX() == Catch::Approx (menu.getBounds().getCentreX()));
        CHECK (mode->getHeight() >= 42);
        CHECK (editor.getComponentAt (mode->getBounds().getCentre()) == mode);
    }
    for (auto* child : editor.getChildren())
        if (child->getTitle() == "Switch accent")
            CHECK_FALSE (child->isVisible());
    CHECK (midiOutput.isVisible());
    CHECK (midiOutput.getBottom() <= metronome.getY());
    phoneButton (editor, "Close menu").onClick();
    editor.setCompactViewport (true, 850, 390);
    editor.setSize (850, 390);
    CHECK (record.getX() - pads.getRight() >= padGap);

    // The full iPad editor moves MIDI into Settings.
    openedMidi = false;
    editor.layout.touchTracks = true;
    editor.setCompactViewport (false, 0, 0);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    CHECK_FALSE (midiOutput.isVisible());
    CHECK (phoneButton (editor, "Settings").isVisible());
    CHECK_FALSE (openedMidi);
}

TEST_CASE ("iOS performance pads replace the inspector independently of record arm", "[native-ui][iphone][ipad][track-trigger][render]")
{
    const bool compact = GENERATE (false, true);
    const bool reversed = GENERATE (false, true);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("channels", { 8 }));
    const std::array<const char*, 8> names { "Kick", "Snare", "Hat", "Open", "Clap", "Rim", "Tom", "Perc" };
    for (int ch = 0; ch < 8; ++ch)
    {
        REQUIRE (processor.dispatchUiEngineCommand ("channel_label", { ch + 1, names[static_cast<size_t> (ch)] }));
        for (int step = 0; step < 16; ++step)
            if ((step + ch) % (ch % 4 + 2) == 0)
                REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, ch + 1, step + 1, 1, 80 + step % 40 }));
    }
    juce::TemporaryFile settingsFile (".settings");
    auto layoutPrefs = std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {});
    layoutPrefs->setValue ("visiblePadsOnly", false); // Keep disabled pads in the strip when the track count shrinks.
    layoutPrefs->setValue ("iphoneVisibleTracks", 8);
    layoutPrefs->setValue ("compactTracks", 8);
    NativeEditor editor (processor, layoutPrefs);
    editor.layout.touchTracks = true;
    editor.layout.reverseTracks = reversed;
    editor.setCompactViewport (compact, 814, 409);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.sync();
    auto& grid = phoneGrid (editor);
    const auto gridBounds = gridBoundsInEditor (grid);
    for (int ch = 0; ch < 8; ++ch)
    {
        auto* title = dynamic_cast<juce::TextButton*> (grid.trackTitle (ch));
        REQUIRE (title != nullptr);
        CHECK (title->getButtonText() == juce::String (ch + 1));
        CHECK (title->getTriggeredOnMouseDown());
    }
    auto& showPads = phoneButton (editor, "Show pads");
    const auto& select = phoneButton (editor, "Select modifier");
    const auto selectBounds = select.getBounds();
    CHECK (showPads.getRight() <= phoneButton (editor, "Arm Record").getX());
    showPads.setToggleState (true, juce::sendNotificationSync);
    CHECK_FALSE (processor.isPatternRecordingEnabled());
    for (int ch = 0; ch < 8; ++ch)
    {
        auto& trigger = phoneButton (editor, "Trigger channel " + juce::String (ch + 1));
        CHECK (trigger.getWidth() == trigger.getHeight());
        CHECK (trigger.getParentComponent()->getLocalBounds().contains (trigger.getBounds()));
        if (compact)
            CHECK (trigger.getWidth() >= 80);
        else
            CHECK (trigger.getParentComponent()->getY() == gridBoundsInEditor (grid).getBottom());
        CHECK (trigger.getButtonText().isEmpty());
    }
    CHECK (gridBoundsInEditor (grid) == gridBounds);
    auto& playbackPad = phoneButton (editor, "Trigger channel 1");
    const auto flashBrightness = [&]
    {
        const auto image = playbackPad.createComponentSnapshot (playbackPad.getLocalBounds());
        return image.getPixelAt (image.getWidth() / 2, image.getHeight() / 2).getBrightness();
    };
    const float idleBrightness = flashBrightness();
    processor.getUiBridge().emitNoteHit ({ .velocity = 40, .uiChannel = 1 });
    const float quietBrightness = flashBrightness();
    processor.getUiBridge().emitNoteHit ({ .velocity = 127, .uiChannel = 1 });
    CHECK (flashBrightness() > quietBrightness);
    CHECK (quietBrightness > idleBrightness);
    if (compact)
    {
        for (int ch = 1; ch <= 8; ++ch)
        {
            const auto& lower = phoneButton (editor, "Trigger channel " + juce::String (ch));
            const auto& higher = phoneButton (editor, "Trigger channel " + juce::String (ch + 8));
            CHECK (lower.getX() == higher.getX());
            if (editor.layout.reverseTracks) CHECK (lower.getY() > higher.getBottom());
            else CHECK (higher.getY() > lower.getBottom());
        }
        CHECK (select.isVisible());
        CHECK (select.getBounds() == selectBounds);
        CHECK_FALSE (grid.isVisible());
        const juce::Point<int> previewPoint { editor.getWidth() / 2, Layout::compactHeaderHeight + 30 };
        CHECK (editor.getComponentAt (previewPoint) == nullptr);
        const auto before = processor.editorDocument();
        editor.mouseDown (phoneEvent (editor, previewPoint.toFloat(), previewPoint.toFloat()));
        CHECK (processor.editorDocument() == before);
        CHECK (grid.layout.cellWidth() >= 42.0f);
        CHECK (grid.layout.cellHeight() >= 33.0f);
    }
    else
        CHECK (grid.isVisible());
    auto& velocityMode = phoneButton (editor, "Pad velocity mode");
    const auto velocityPreference = velocityMode.getToggleState();
    if (compact)
        CHECK (velocityMode.getWidth() > 56);
    else
        CHECK (velocityMode.getWidth() == 64);
    CHECK (velocityMode.getHeight() == phoneButton (editor, "Trigger channel 8").getHeight());
    CHECK (velocityMode.hitTest (1, 1));
    const auto captureName = compact ? "iphone-recording-pads" : "ipad-recording-pads";
    velocityMode.setToggleState (false, juce::dontSendNotification);
    capturePhone (editor, captureName);
    velocityMode.setToggleState (true, juce::dontSendNotification);
    capturePhone (editor, juce::String (captureName) + "-velocity-on");
    velocityMode.setToggleState (velocityPreference, juce::dontSendNotification);
    if (!compact)
    {
        const Location location { 0, 0 };
        const auto* padStrip = phoneButton (editor, "Trigger channel 1").getParentComponent();
        REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100 }));
        editor.controller.poll();
        editor.controller.selected.set (static_cast<size_t> (location.key()));
        editor.sync();
        CHECK_FALSE (padStrip->isVisible());
        CHECK (showPads.getToggleState());
        editor.controller.selected.reset();
        editor.sync();
        CHECK (padStrip->isVisible());
    }
    REQUIRE (processor.dispatchUiEngineCommand ("channels", { 3 }));
    editor.controller.poll();
    CHECK (phoneButton (editor, "Trigger channel 3").isEnabled());
    CHECK_FALSE (phoneButton (editor, "Trigger channel 4").isEnabled());
    editor.controller.command ("pattern_record_enabled", { true, 1 });
    auto* strip = phoneButton (editor, "Trigger channel 3").getParentComponent();
    showPads.setToggleState (false, juce::sendNotificationSync);
    CHECK_FALSE (strip->isVisible());
    CHECK (grid.isVisible());
    CHECK (processor.isPatternRecordingEnabled());
}

TEST_CASE ("Only standalone consumes QWERTY pad shortcuts", "[native-ui][track-trigger]")
{
    using Processor = juce::AudioProcessor;
    const auto wrapper = GENERATE (Processor::wrapperType_Standalone, Processor::wrapperType_VST3, Processor::wrapperType_AudioUnitv3);
    Processor::setTypeOfNextNewPlugin (wrapper);
    PluginProcessor processor;
    Processor::setTypeOfNextNewPlugin (Processor::wrapperType_Undefined);
    REQUIRE (processor.dispatchUiEngineCommand ("channels", { 8 }));
    NativeEditor editor (processor);

    const bool standalone = wrapper == Processor::wrapperType_Standalone;
    for (const auto key : juce::String ("asdfghjk"))
        CHECK (editor.keyPressed (juce::KeyPress (static_cast<int> (key), {}, key)) == standalone);
}

TEST_CASE ("Incoming MIDI flashes pads assigned to the note with transport stopped", "[native-ui][iphone][ipad][track-trigger][midi-input]")
{
    const bool compact = GENERATE (false, true);
    const bool standalone = GENERATE (false, true);
    if (standalone)
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    processor.setTimestampedStandaloneMidiInput (standalone);
    processor.prepareToPlay (48000.0, 64);
    REQUIRE (processor.dispatchUiEngineCommand ("channels", { 8 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_note", { 1, 60 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_note", { 2, 60 }));
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    editor.setCompactViewport (compact, 814, 409);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.sync();
    phoneButton (editor, "Show pads").setToggleState (true, juce::sendNotificationSync);

    auto& first = phoneButton (editor, "Trigger channel 1");
    auto& second = phoneButton (editor, "Trigger channel 2");
    auto& third = phoneButton (editor, "Trigger channel 3");
    const auto centrePixel = [] (juce::Component& pad)
    {
        const auto centre = pad.getLocalBounds().getCentre();
        return pad.createComponentSnapshot ({ centre.x, centre.y, 1, 1 }).getPixelAt (0, 0);
    };
    const auto firstIdle = centrePixel (first), secondIdle = centrePixel (second), thirdIdle = centrePixel (third);
    const int thirdNote = editor.controller.state.playback.channels[2].note;
    juce::AudioBuffer<float> audio (2, 64);
    juce::MidiBuffer midi;
    for (const auto& message : { juce::MidiMessage::noteOn (6, 60, juce::uint8 (95)),
                                 juce::MidiMessage::noteOn (6, thirdNote, juce::uint8 (0)) })
    {
        if (standalone)
            processor.captureStandaloneMidiInput (message);
        midi.addEvent (message, 0);
    }
    if (standalone)
        REQUIRE (processor.emitPendingNoteHitsForUi() == 1);
    processor.processBlock (audio, midi);
    REQUIRE (processor.emitPendingNoteHitsForUi() == (standalone ? 0 : 1));
    CHECK (centrePixel (first) != firstIdle);
    CHECK (centrePixel (second) != secondIdle);
    CHECK (centrePixel (third) == thirdIdle);
    int noteOns = 0;
    for (const auto event : midi)
        if (event.getMessage().isNoteOn())
        {
            ++noteOns;
            CHECK (event.getMessage().getNoteNumber() == 60);
            CHECK (event.getMessage().getVelocity() == 95);
        }
    CHECK (noteOns == (standalone ? 0 : 1));
}

TEST_CASE ("Pads triggered by the same touch event share their MIDI timing", "[native-ui][iphone][ipad][track-trigger][latency]")
{
    const bool compact = GENERATE (false, true);
    constexpr int blockSize = 8192;
    PluginProcessor processor;
    processor.prepareToPlay (48000.0, blockSize);
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    if (compact)
        editor.setCompactViewport (true, 814, 409);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.sync();
    phoneButton (editor, "Show pads").setToggleState (true, juce::sendNotificationSync);
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    auto* peer = editor.getPeer();
    REQUIRE (peer != nullptr);

    // The macOS runner uses a pen source to exercise the non-mouse pad path.
    const auto time = juce::Time::getCurrentTime();
    peer->handleMouseEvent (juce::MouseInputSource::pen, {}, {}, 0.0f, 0.0f, time.toMilliseconds());
    const auto& sources = juce::Desktop::getInstance().getMouseSources();
    const auto source = std::find_if (sources.begin(), sources.end(), [] (const auto& pointer) { return pointer.isPen(); });
    REQUIRE (source != sources.end());
    const auto pointer = *source;
    const auto event = [&] (juce::Component& pad, juce::ModifierKeys mods)
    {
        const auto centre = pad.getLocalBounds().getCentre().toFloat();
        return juce::MouseEvent (pointer, centre, mods, 1, 0, 0, 0, 0, &pad, &pad, time, centre, time, 1, false);
    };
    auto& first = dynamic_cast<TrackTriggerButton&> (phoneButton (editor, "Trigger channel 1"));
    auto& second = dynamic_cast<TrackTriggerButton&> (phoneButton (editor, "Trigger channel 2"));
    const auto centrePixel = [] (TrackTriggerButton& pad)
    {
        const auto centre = pad.getLocalBounds().getCentre();
        return pad.createComponentSnapshot ({ centre.x, centre.y, 1, 1 }).getPixelAt (0, 0);
    };
    const auto firstIdle = centrePixel (first), secondIdle = centrePixel (second);
    const juce::ModifierKeys pressed (juce::ModifierKeys::leftButtonModifier);
    first.mouseDown (event (first, pressed));
    juce::Thread::sleep (6); // Simulate a slow main thread between dispatches of the same event.
    second.mouseDown (event (second, pressed));

    juce::AudioBuffer<float> audio (2, blockSize);
    juce::MidiBuffer midi;
    processor.processBlock (audio, midi);
    std::vector<std::pair<int, int>> hits;
    for (const auto& message : midi)
        if (message.getMessage().isNoteOn())
            hits.emplace_back (message.getMessage().getNoteNumber(), message.samplePosition);
    REQUIRE (hits.size() == 2);
    CHECK (hits[0].first == 36);
    CHECK (hits[1].first == 37);
    CHECK (hits[0].second > 0);
    CHECK (hits[0].second == hits[1].second);
    CHECK (centrePixel (first) != firstIdle);
    CHECK (centrePixel (second) != secondIdle);
    first.mouseUp (event (first, {}));
    const auto afterFlash = juce::Time::getMillisecondCounterHiRes() + 101.0;
    first.updateFlash (afterFlash);
    second.updateFlash (afterFlash);
    CHECK (centrePixel (first) == firstIdle);
    CHECK (centrePixel (second) == secondIdle);
    second.mouseUp (event (second, {}));
}

TEST_CASE ("iOS track pads audition on touch down and record into the armed pattern with undo", "[native-ui][iphone][ipad][track-trigger][record]")
{
    const bool compact = GENERATE (false, true);
    class PadPlayHead final : public juce::AudioPlayHead
    {
    public:
        bool playing = true;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (20.0);
            info.setPpqPosition (0.0);
            info.setIsPlaying (playing);
            return info;
        }
    } playHead;
    PluginProcessor processor;
    processor.setPlayHead (&playHead);
    processor.prepareToPlay (48000.0, 64);
    REQUIRE (processor.dispatchUiEngineCommand ("channels", { 8 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_note", { 3, 65 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_note", { 6, 72 }));
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    editor.layout.reverseTracks = true;
    editor.setCompactViewport (compact, 814, 409);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.controller.clearPattern();
    editor.controller.selected.set (0);
    editor.controller.selectLatched = true;
    editor.sync();
    const auto before = std::make_unique<DocumentState>();
    const auto current = std::make_unique<DocumentState>();
    processor.copyEditorDocument (*before);
    auto& trackNumber = *phoneGrid (editor).trackTitle (2);
    const auto trackPoint = trackNumber.getLocalBounds().toFloat().getCentre();
    trackNumber.mouseDown (phoneEvent (trackNumber, trackPoint, trackPoint));
    trackNumber.mouseUp (phoneEvent (trackNumber, trackPoint, trackPoint));
    phoneButton (editor, "Show pads").setToggleState (true, juce::sendNotificationSync);
    auto& velocityMode = phoneButton (editor, "Pad velocity mode");
    const auto velocityPreference = velocityMode.getToggleState();
    velocityMode.setToggleState (false, juce::sendNotificationSync);
    juce::AudioBuffer<float> audio (2, 64);
    juce::MidiBuffer midi;
    auto& practicePad = static_cast<juce::Component&> (phoneButton (editor, "Trigger channel 6"));
    const auto padPoint = practicePad.getLocalBounds().toFloat().getCentre();
    practicePad.mouseDown (phoneEvent (practicePad, padPoint, padPoint));
    practicePad.mouseUp (phoneEvent (practicePad, padPoint, padPoint));
    midi.clear();
    processor.processBlock (audio, midi);
    std::vector<int> practiceNotes;
    for (const auto event : midi)
        if (event.getMessage().isNoteOn())
            practiceNotes.push_back (event.getMessage().getNoteNumber());
    CHECK (practiceNotes == std::vector<int> { 65, 72 });
    editor.controller.poll();
    processor.copyEditorDocument (*current);
    CHECK (*current == *before);

    editor.controller.command ("pattern_record_enabled", { 1, 2 });
    midi.clear();
    auto& first = static_cast<juce::Component&> (phoneButton (editor, "Trigger channel 3"));
    auto& second = static_cast<juce::Component&> (phoneButton (editor, "Trigger channel 6"));
    const auto firstPoint = first.getLocalBounds().toFloat().getCentre();
    const auto secondPoint = second.getLocalBounds().toFloat().getCentre();
    first.mouseDown (phoneEvent (first, firstPoint, firstPoint));
    second.mouseDown (phoneEvent (second, secondPoint, secondPoint));
    // Both fingers can remain down while the audio callback emits the hits.
    processor.processBlock (audio, midi);
    std::vector<int> notes;
    for (const auto event : midi)
        if (event.getMessage().isNoteOn())
        {
            notes.push_back (event.getMessage().getNoteNumber());
            CHECK (event.getMessage().getVelocity() == 100);
        }
    CHECK (notes == std::vector<int> { 65, 72 });
    editor.controller.poll();
    const auto recorded = std::make_unique<DocumentState>();
    processor.copyEditorDocument (*recorded);
    CHECK (recorded->sources[1][2][0].enabled);
    CHECK (recorded->sources[1][2][0].velocity == 100);
    CHECK (recorded->sources[1][5][0].enabled);
    CHECK (recorded->sources[0] == before->sources[0]);
    CHECK (editor.controller.selected.test (0));
    CHECK (editor.controller.selectLatched);
    first.mouseUp (phoneEvent (first, firstPoint, firstPoint));
    second.mouseUp (phoneEvent (second, secondPoint, secondPoint));
    midi.clear();
    processor.processBlock (audio, midi);
    for (const auto event : midi)
        CHECK_FALSE (event.getMessage().isNoteOn());
    // A fresh tap retriggers the track; holding, dragging, and releasing do not repeat it.
    first.mouseDown (phoneEvent (first, firstPoint, firstPoint));
    first.mouseDrag (phoneEvent (first, firstPoint.translated (0, -10), firstPoint));
    first.mouseUp (phoneEvent (first, firstPoint, firstPoint));
    midi.clear();
    processor.processBlock (audio, midi);
    int repeats = 0;
    for (const auto event : midi)
        if (event.getMessage().isNoteOn())
        {
            CHECK (event.getMessage().getNoteNumber() == 65);
            ++repeats;
        }
    CHECK (repeats == 1);
    editor.controller.command ("pattern_record_enabled", { 0, 2 });
    editor.controller.undo();
    processor.copyEditorDocument (*current);
    CHECK (*current == *before);
    editor.controller.redo();
    processor.copyEditorDocument (*current);
    CHECK (*current == *recorded);
    playHead.playing = false;
    midi.clear();
    processor.processBlock (audio, midi);
    editor.controller.command ("pattern_record_enabled", { 1, 2 });
    auto& stoppedPad = static_cast<juce::Component&> (phoneButton (editor, "Trigger channel 4"));
    const auto point = stoppedPad.getLocalBounds().toFloat().getCentre();
    stoppedPad.mouseDown (phoneEvent (stoppedPad, point, point));
    stoppedPad.mouseUp (phoneEvent (stoppedPad, point, point));
    midi.clear();
    processor.processBlock (audio, midi);
    int stoppedHits = 0;
    for (const auto event : midi)
        if (event.getMessage().isNoteOn())
        {
            CHECK (event.getMessage().getNoteNumber() == 39);
            ++stoppedHits;
        }
    CHECK (stoppedHits == 1);
    editor.controller.poll();
    processor.copyEditorDocument (*current);
    CHECK (*current == *recorded);
    velocityMode.setToggleState (true, juce::sendNotificationSync);
    for (const int velocity : { 127, 1 })
    {
        const auto hit = point.withY (velocity == 127 ? 0.0f : static_cast<float> (stoppedPad.getHeight() - 1));
        stoppedPad.mouseDown (phoneEvent (stoppedPad, hit, hit));
        stoppedPad.mouseUp (phoneEvent (stoppedPad, hit, hit));
        midi.clear();
        processor.processBlock (audio, midi);
        std::vector<int> velocities;
        for (const auto event : midi)
            if (event.getMessage().isNoteOn())
                velocities.push_back (event.getMessage().getVelocity());
        CHECK (velocities == std::vector<int> { velocity });
    }
    velocityMode.setToggleState (velocityPreference, juce::sendNotificationSync);
}

TEST_CASE ("iPhone visible tracks enlarge the grid and scroll without changing the pattern", "[native-ui][iphone][track-scroll][render]")
{
    const bool reversed = GENERATE (false, true);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("channels", { 8 }));
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, 32 }));
    juce::TemporaryFile settingsFile (".settings");
    auto layoutPrefs = std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {});
    layoutPrefs->setValue ("iphoneVisibleTracks", 8);
    layoutPrefs->setValue ("compactTracks", 8);
    NativeEditor editor (processor, layoutPrefs);
    editor.setCompactViewport (true, 814, 409);
    editor.setSize (814, 409);
    editor.layout.reverseTracks = reversed;
    editor.sync();
    auto& grid = phoneGrid (editor);
    const float fullHeight = grid.layout.trackHeight();
    processor.markDocumentClean();
    phoneButton (editor, "Open menu").onClick();
    phoneButton (editor, "Settings").onClick();
    juce::Slider* trackZoom = nullptr;
    juce::Slider* tracks = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (child->getTitle() == "Track zoom") trackZoom = dynamic_cast<juce::Slider*> (child);
        if (child->getTitle() == "Tracks") tracks = dynamic_cast<juce::Slider*> (child);
    }
    REQUIRE (trackZoom != nullptr);
    CHECK (tracks == nullptr);
    CHECK (trackZoom->isVisible());
    CHECK (trackZoom->getX() > phoneButton (editor, "Recording timing options").getRight());
    CHECK (trackZoom->getY() < phoneButton (editor, "Channel colors").getY());
    const auto& pads = phoneButton (editor, "Show pads for visible tracks");
    CHECK (pads.getHeight() == trackZoom->getHeight());
    CHECK (pads.getProperties().contains ("phoneMenuIcon"));
    CHECK (phoneButton (editor, "Channel colors").getWidth() == phoneButton (editor, "Reverse track order").getWidth());
    CHECK (trackZoom->getValue() == Catch::Approx (8));
    {
        auto* stepper = trackZoom;
        juce::Label* readout = nullptr;
        juce::Button* increment = nullptr;
        juce::Button* decrement = nullptr;
        for (auto* child : stepper->getChildren())
        {
            if (auto* label = dynamic_cast<juce::Label*> (child))
                readout = label;
            if (auto* button = dynamic_cast<juce::Button*> (child))
            {
                const int direction = static_cast<int> (button->getProperties()["stepper"]);
                if (direction < 0) decrement = button;
                if (direction > 0) increment = button;
            }
        }
        REQUIRE (readout != nullptr);
        REQUIRE (decrement != nullptr);
        REQUIRE (increment != nullptr);
        const juce::String label = "Track Zoom ";
        CHECK_FALSE (readout->isEditable());
        CHECK (readout->getText() == label + "8");
        decrement->onClick();
        CHECK (readout->getText() == label + "7");
        increment->onClick();
        CHECK (readout->getText() == label + "8");
    }
    capturePhone (editor, "iphone-settings-tracks");
    CHECK_FALSE (editor.controller.keyboardModifiersEnabled);
    CHECK (std::ranges::none_of (editor.getChildren(), [] (const auto* child)
    {
        return child->isVisible() && child->getTitle() == "Shift/Option shortcuts";
    }));
    phoneButton (editor, "Close menu").onClick();
    CHECK_FALSE (trackZoom->isVisible());
    CHECK (grid.layout.cellsY() == 18.0f);
    juce::ScrollBar* scroll = nullptr;
    for (auto* child : editor.getChildren())
        if (child->getTitle() == "Scroll tracks") scroll = dynamic_cast<juce::ScrollBar*> (child);
    REQUIRE (scroll != nullptr);
    REQUIRE (scroll->isVisible());
    const auto scrollPoint = scroll->getLocalBounds().toFloat().getCentre();
    scroll->mouseDown (phoneEvent (*scroll, scrollPoint, scrollPoint, juce::ModifierKeys::leftButtonModifier, 2));
    scroll->mouseUp (phoneEvent (*scroll, scrollPoint, scrollPoint, 0, 2));
    CHECK (editor.layout.compactGridZen);
    CHECK (gridBoundsInEditor (grid) == editor.getLocalBounds());
    CHECK (grid.layout.trackHeight() > fullHeight);
    scroll->mouseDown (phoneEvent (*scroll, scrollPoint, scrollPoint));
    scroll->mouseUp (phoneEvent (*scroll, scrollPoint, scrollPoint, 0));
    CHECK (editor.layout.compactGridZen);
    scroll->mouseDown (phoneEvent (*scroll, scrollPoint, scrollPoint, juce::ModifierKeys::leftButtonModifier, 2));
    scroll->mouseUp (phoneEvent (*scroll, scrollPoint, scrollPoint, 0, 2));
    CHECK_FALSE (editor.layout.compactGridZen);
    CHECK (grid.layout.trackHeight() == Catch::Approx (fullHeight));
    for (const int count : { 4, 5, 6, 7, 8 })
    {
        editor.setCompactVisibleTracks (count);
        CHECK (trackZoom->getValue() == Catch::Approx (count));
        CHECK (scroll->isVisible());
        CHECK (gridBoundsInEditor (grid).getBottom() + Layout::compactInspectorHeight == editor.getHeight());
        CHECK (grid.layout.trackHeight() == Catch::Approx (fullHeight * 8.0f / static_cast<float> (count)));
        for (int start = 0; start <= 8 - count; ++start)
        {
            scroll->setCurrentRangeStart (start, juce::sendNotificationSync);
            CHECK (editor.layout.firstTrack == start);
            for (int channel = 0; channel < 8; ++channel)
            {
                const int display = reversed ? 7 - channel : channel;
                const bool visible = display >= start && display < start + count;
                CHECK (grid.layout.channelVisible (channel) == visible);
                CHECK (grid.trackTitle (channel)->isVisible() == visible);
                if (visible)
                {
                    const auto bounds = grid.layout.cell ({ channel, 0 });
                    CHECK (grid.getLocalBounds().toFloat().contains (bounds));
                    CHECK (grid.layout.at (bounds.getCentre()) == Location { channel, 0 });
                }
            }
        }
        CHECK_FALSE (processor.isDocumentModified());
    }
    editor.setCompactVisibleTracks (4);
    scroll->setCurrentRangeStart (2, juce::sendNotificationSync);
    const int channel = reversed ? 5 : 2;
    const auto point = grid.layout.cell ({ channel, 0 }).getCentre();
    grid.mouseDown (phoneEvent (grid, point, point));
    grid.mouseUp (phoneEvent (grid, point, point));
    CHECK (editor.controller.cell ({ channel, 0 }).enabled);
    editor.controller.undo();
    CHECK_FALSE (editor.controller.cell ({ channel, 0 }).enabled);
    capturePhone (editor, reversed ? "iphone-four-tracks-reversed" : "iphone-four-tracks");
    showPhoneStepPage (editor, 1);
    CHECK (grid.layout.firstStep == 16);
    CHECK (grid.layout.at (grid.layout.cell ({ channel, 16 }).getCentre()) == Location { channel, 16 });
    REQUIRE (processor.dispatchUiEngineCommand ("channels", { 4 }));
    editor.controller.refresh();
    CHECK (editor.layout.firstTrack == 0);
    CHECK (scroll->isVisible());
    phoneButton (editor, "Open menu").onClick();
    CHECK (trackZoom->isVisible());
    CHECK (trackZoom->getValue() == Catch::Approx (4));
    phoneButton (editor, "Close menu").onClick();
    CHECK_FALSE (trackZoom->isVisible());
    CHECK (grid.isVisible());
    phoneButton (editor, "Open menu").onClick();
    CHECK (trackZoom->isVisible());
    editor.setCompactViewport (true, 814, 409, false);
    editor.setCompactVisibleTracks (2);
    CHECK (editor.layout.compactVisibleTracks == 4);
    REQUIRE (processor.dispatchUiEngineCommand ("channels", { 16 }));
    editor.controller.refresh();
    CHECK (grid.layout.channels == 16);
    trackZoom->setValue (13, juce::sendNotificationSync);
    CHECK (grid.layout.visibleTracks() == 13);
    CHECK (scroll->isVisible());
    CHECK_FALSE (trackZoom->isVisible());
    editor.setCompactViewport (false, 1338, 900);
    CHECK_FALSE (trackZoom->isVisible());
    CHECK (editor.layout.channels == 16);
    CHECK (editor.layout.firstTrack == (reversed ? 8 : 0));
}

TEST_CASE ("Synth dials show large values only on iPhone", "[native-ui][iphone][melodic]")
{
    using AP = juce::AudioProcessor;
    const bool phone = GENERATE (true, false);
    const bool standalone = GENERATE (true, false);
    AP::setTypeOfNextNewPlugin (standalone ? AP::wrapperType_Standalone : AP::wrapperType_AudioUnitv3);
    PluginProcessor processor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Undefined);
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    const bool compact = phone || !standalone;
    editor.setCompactViewport (compact, 814, 390, phone);
    editor.setSize (compact ? 814 : 1338, compact ? 390 : 900);
    editor.setVisible (true);
    MelodicView* synth = nullptr;
    ControlPreview* preview = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (auto* view = dynamic_cast<MelodicView*> (child)) synth = view;
        if (auto* popup = dynamic_cast<ControlPreview*> (child)) preview = popup;
    }
    REQUIRE (synth);
    REQUIRE (preview);
    synth->open();
    int count = 0;
    for (auto* child : synth->getChildren())
        if (auto* dial = dynamic_cast<SoundDial*> (child))
        {
            CAPTURE (dial->getTitle());
            REQUIRE (dial->preview);
            dial->preview();
            const auto title = dial->getTitle();
            const bool filter = title == "Filter" || title == "Filter Res" || title == "Filter Env";
            CHECK (preview->isVisible() == (phone || filter));
            if (phone)
            {
                CHECK (preview->getY() == 0);
                CHECK (preview->getBounds().getCentreX() == editor.getWidth() / 8);
            }
            if (filter && !compact)
                CHECK (preview->getBounds() == editor.getLocalArea (synth, synth->spectrumBounds().toNearestInt()));
            else if (filter || phone)
                CHECK (preview->getHeight() == 36 + (phone ? 76 : 0) + (filter ? (phone ? 88 : 124) : 0));
            if (title == "Material" || title == "Filter")
                capturePhone (editor, juce::String (phone ? "phone-" : "tablet-") + (standalone ? "app-" : "auv3-") + title);
            ++count;
        }
    CHECK (count == 17);
}

TEST_CASE ("Phone sound controls and Sound modules fit the track and settings menus", "[native-ui][iphone][sound]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::TemporaryFile settings (".settings");
    juce::PropertiesFile::Options options;
    options.millisecondsBeforeSaving = -1;
    auto prefs = std::make_shared<juce::PropertiesFile> (settings.getFile(), options);
    prefs->setValue ("verticalModules", true);
    prefs->setValue ("reverseTracks", true);
    NativeEditor editor (processor, prefs);
    editor.layout.touchTracks = true;
    editor.setCompactViewport (true, 814, 390, true);
    editor.setSize (814, 390);
    editor.setVisible (true);
    auto& opener = phoneButton (editor, "Settings channel 1");
    opener.onClick();
    phoneButton (editor, "Sound mode").onClick();
    ScaleInspector* footer = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* scale = dynamic_cast<ScaleInspector*> (child)) footer = scale;
    REQUIRE (footer != nullptr);
    CHECK_FALSE (footer->isVisible());
    auto* chooser = phoneButton (editor, "Sound mode").findParentComponentOfClass<NoteChooser>();
    REQUIRE (chooser != nullptr);
    const auto content = editor.mainContentBounds();
    const int topGap = chooser->getY() - content.getY() - 12;
    CHECK (topGap == 10);
    CHECK (content.getBottom() - chooser->getBottom() - 12 == topGap);
    capturePhone (editor, "phone-sound-expanded");
    auto& selector = phoneButton (editor, "Sound module");
    CHECK (selector.getHeight() >= 42);
    CHECK (editor.getComponentAt (editor.getLocalArea (&selector, selector.getLocalBounds()).getCentre()) == &selector);
    auto* panel = dynamic_cast<SoundPanel*> (selector.getParentComponent());
    REQUIRE (panel != nullptr);
    selector.onClick();
    editor.sync();
    auto* list = dynamic_cast<ChoiceList*> (editor.getComponentAt (editor.getLocalPoint (&selector, juce::Point<int> (12, selector.getHeight() + 14))));
    REQUIRE (list != nullptr);
    REQUIRE (list->keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    REQUIRE (list->keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    REQUIRE (list->keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
    CHECK (selector.getButtonText() == "Hat");
    REQUIRE (editor.controller.state.playback.channels[0].sound.selected == 2);
    for (const auto* title : { "Next sample", "Previous sample" })
    {
        auto& button = phoneButton (editor, title);
        CHECK (button.getWidth() >= 42);
        CHECK (button.getHeight() >= 42);
        CHECK (editor.getComponentAt (editor.getLocalPoint (&button, button.getLocalBounds().getCentre())) == &button);
        button.onClick();
    }
    CHECK (editor.controller.state.playback.channels[0].sound.current().sampleIndex == 0);
    for (auto& dial : panel->dials)
    {
        CHECK (dial.getWidth() >= 42);
        CHECK (dial.getHeight() >= 42);
        CHECK (editor.getComponentAt (editor.getLocalPoint (&dial, dial.getLocalBounds().getCentre())) == &dial);
    }
    CHECK (panel->dials[0].getBounds().getCentreY() == selector.getBounds().getCentreY());
    CHECK (panel->dials[3].getY() >= selector.getBottom());
    CHECK (panel->filterEG.getY() == panel->dials[3].getY());
    CHECK (panel->dials[1].getWidth() >= 72);
    auto& tuning = panel->dials[1];
    tuning.chooseType (1);
    tuning.setValue (37, juce::sendNotificationSync);
    CHECK (editor.controller.state.playback.channels[0].sound.current().cents == 37);
    tuning.chooseType (0);
    CHECK (juce::roundToInt (tuning.getValue()) == 0);
    tuning.setValue (-3, juce::sendNotificationSync);
    CHECK (editor.controller.state.playback.channels[0].sound.current().cents == 37);
    CHECK (editor.controller.state.playback.channels[0].sound.current().semitones == -3);
    auto& phoneSolo = phoneButton (editor, "Solo sound track");
    auto& mod = phoneButton (editor, "Record sound modulation");
    CHECK (mod.getRight() < phoneSolo.getX());
    CHECK (mod.getY() == phoneButton (editor, "Sound mode").getY());
    for (auto* action : { &phoneSolo, &mod })
        CHECK (editor.getComponentAt (editor.getLocalArea (action, action->getLocalBounds()).getCentre()) == action);
    // Show both directions and a neutral pan in the dial captures.
    panel->dials[1].setValue (-12, juce::sendNotificationSync);
    panel->dials[3].setValue (65, juce::sendNotificationSync);
    ControlPreview* readout = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* candidate = dynamic_cast<ControlPreview*> (child)) readout = candidate;
    REQUIRE (readout);
    CHECK_FALSE (readout->isVisible());
    CHECK_FALSE (panel->dials[1].keepCaption);
    panel->dials[1].preview();
    CHECK (readout->isVisible());
    CHECK (readout->getBounds().getCentreX() == editor.getWidth() / 8);
    panel->dials[3].preview();
    REQUIRE (readout->isVisible());
    const auto plot = readout->getBounds();
    panel->filterEG.preview();
    CHECK (readout->getBounds() == plot);
    CHECK (plot.getY() == 0);
    CHECK (plot.getCentreX() == editor.getWidth() / 8);
    capturePhone (editor, "phone-sound");
    opener.onClick();
    readout->refresh();
    CHECK_FALSE (readout->isVisible());
    phoneButton (editor, "Open menu").onClick();
    phoneButton (editor, "Settings").onClick();
    capturePhone (editor, "phone-sound-settings");
    phoneButton (editor, "Close menu").onClick();
    for (int track = 2; track <= 8; ++track)
        editor.controller.command ("channel_sound", { track, 0, track % 4 }, "Add module");
    auto& mutes = phoneButton (editor, "Mutes");
    CHECK (editor.getComponentAt (mutes.getBounds().getCentre()) == &mutes);
    mutes.onClick();
    editor.sync();
    CHECK (mutes.getToggleState());
    CHECK (phoneGrid (editor).isMuteMode());
    CHECK (phoneButton (editor, "Lasso").getToggleState());
    phoneButton (editor, "Paint").onClick();
    CHECK (phoneGrid (editor).isMutePaint());
    CHECK_FALSE (phoneButton (editor, "Lasso").getToggleState());
    auto& liveSolo = phoneButton (editor, "Solo track 1");
    auto& liveMute = phoneButton (editor, "Mute track 1");
    CHECK (liveSolo.getX() > liveMute.getRight());
    CHECK (phoneGrid (editor).getComponentAt (liveSolo.getBounds().getCentre()) == &liveSolo);
    liveSolo.onClick();
    CHECK (liveSolo.getToggleState());
    liveSolo.onClick();
    phoneButton (editor, "Mutes").onClick();
    CHECK_FALSE (phoneGrid (editor).isMuteMode());
    CHECK_FALSE (mutes.getToggleState());
    phoneButton (editor, "Open menu").onClick();
    phoneButton (editor, "Sound modules").onClick();
    auto& mute = phoneButton (editor, "Mute module track 1");
    auto& solo = phoneButton (editor, "Solo module track 1");
    auto& secondSolo = phoneButton (editor, "Solo module track 2");
    for (auto* button : { &mute, &solo })
    {
        CHECK (button->getWidth() >= 42);
        CHECK (button->getHeight() >= 42);
        CHECK (editor.getComponentAt (editor.getLocalPoint (button, button->getLocalBounds().getCentre())) == button);
    }
    CHECK_FALSE (mute.getBounds().intersects (solo.getBounds()));
    mute.onClick();
    secondSolo.onClick();
    capturePhone (editor, "phone-modules");
    auto& rackSelect = phoneButton (editor, "Select module controls");
    auto& rackRecord = phoneButton (editor, "Record Mod");
    for (auto* action : { &rackSelect, &rackRecord })
    {
        CHECK (action->getHeight() >= 42);
        CHECK (buttonArtworkBounds (*action).getHeight() == Catch::Approx (Layout::compactHeaderHeight));
        CHECK (editor.getComponentAt (editor.getLocalPoint (action, juce::Point<int> (4, 1))) == action);
    }
    solo.onClick();
    CHECK (editor.controller.soloedChannels().count() == 2);
    secondSolo.onClick();
    solo.onClick();
    CHECK (editor.controller.soloedChannels().none());
    CHECK (editor.controller.state.playback.sourceChannelMutes[0][0]);
    mute.onClick();
    auto* module = dynamic_cast<SoundPanel*> (mute.getParentComponent()->getChildComponent (0));
    REQUIRE (module != nullptr);
    const auto chooserBounds = mute.getParentComponent()->getLocalArea (&module->moduleSelector, module->moduleSelector.getLocalBounds());
    CHECK (chooserBounds.getY() == mute.getY());
    CHECK (chooserBounds.getHeight() == solo.getHeight());
    for (auto* dial : { &module->dials[1], &module->dials[3], &module->dials.back() })
    {
        CHECK (dial->keepCaption);
        dial->preview();
        REQUIRE (readout->isVisible());
        CHECK (readout->getBounds().getCentreX() == editor.getWidth() / 8);
        CHECK (readout->getY() == 0);
        if (dial == &module->dials[3]) capturePhone (editor, "phone-rack-filter");
    }
    CHECK (module->dials[3].getX() > module->dials[2].getRight());
    CHECK (module->dials[5].getX() > module->dials[4].getRight());
    REQUIRE (module->dials.front().getRight() <= module->dials.back().getX());
    auto* viewport = module->findParentComponentOfClass<juce::Viewport>();
    REQUIRE (viewport != nullptr);
    REQUIRE (viewport->getVerticalScrollBar().isVisible());
    CHECK (viewport->getVerticalScrollBar().getWidth() == editor.layout.trackEndPadding() + Layout::compactTrackClearTrailingGap);
    CHECK (viewport->getViewPositionY() > 0);
    for (int i = 0; i < 4; ++i)
    {
        const auto* row = viewport->getViewedComponent()->getChildComponent (i);
        REQUIRE (row != nullptr);
        CHECK (viewport->getViewArea().contains (row->getBounds()));
    }
    const auto checkDial = [&] (const SoundDial& dial)
    {
        CHECK (dial.getWidth() >= 42);
        CHECK (dial.getHeight() >= 42);
        const auto centre = viewport->getViewedComponent()->getLocalPoint (&dial, dial.getLocalBounds().getCentre());
        viewport->setViewPosition (0, centre.y - viewport->getViewHeight() / 2);
        CHECK (editor.getComponentAt (editor.getLocalPoint (&dial, dial.getLocalBounds().getCentre())) == &dial);
    };
    for (const auto* child : module->getParentComponent()->getChildren())
        if (const auto* dial = dynamic_cast<const SoundDial*> (child))
            checkDial (*dial);
    module->dials[0].setValue (3, juce::sendNotificationSync);
    editor.setSize (812, 390);
    REQUIRE (module->findParentComponentOfClass<ModuleView>()->isVisible());
    CHECK (editor.controller.state.playback.channels[0].sound.current().sampleIndex == 3);
    checkDial (module->filterRes);
    for (const auto& dial : module->dials)
        checkDial (dial);
    for (auto* child : editor.getChildren())
        if (dynamic_cast<juce::Button*> (child) && child->getTitle() == "Sound modules") CHECK_FALSE (child->isVisible());
    phoneButton (editor, "Open menu").onClick();
    CHECK_FALSE (module->findParentComponentOfClass<ModuleView>()->isVisible());
    phoneButton (editor, "Grid").onClick();
    CHECK (phoneGrid (editor).isVisible());
}

TEST_CASE ("New audio projects start with eight sounds and follow grid order", "[native-ui][sound][starter-kit]")
{
    using AP = juce::AudioProcessor;
    const auto wrapper = GENERATE (AP::wrapperType_Standalone, AP::wrapperType_AudioUnitv3, AP::wrapperType_VST3);
    AP::setTypeOfNextNewPlugin (wrapper);
    PluginProcessor processor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Undefined);
    const bool audio = wrapper != AP::wrapperType_AudioUnitv3;
    const auto checkKit = [&]
    {
        const auto document = processor.editorDocument();
        for (size_t i = 0; i < document.settings.channels.size(); ++i)
        {
            const auto& sound = document.settings.channels[i].sound;
            CHECK (sound.enabled == (audio && i < 8));
            if (sound.enabled)
            {
                CHECK (sound.selected == std::min (static_cast<int> (i), 3));
                CHECK (sound.current().sampleIndex == std::max (0, static_cast<int> (i) - 3));
            }
        }
        if (audio)
        {
            constexpr std::array notes { 48, 51, 53, 55, 58, 60, 63, 65 };
            for (size_t i = 0; i < notes.size(); ++i)
                CHECK (document.settings.channels[i + 8].note == notes[i]);
            CHECK (document.settings.melodic.enabled);
        }
        CHECK_FALSE (processor.isDocumentModified());
    };
    checkKit();
    REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 1, 0, 1, 1 }));
    juce::MemoryBlock saved;
    processor.getStateInformation (saved);
    processor.resetProject();
    checkKit();
    if (wrapper == AP::wrapperType_Standalone)
    {
        juce::TemporaryFile settings (".settings");
        auto prefs = std::make_shared<juce::PropertiesFile> (settings.getFile(), juce::PropertiesFile::Options {});
        NativeEditor editor (processor, prefs);
        editor.setCompactViewport (true, 814, 390, true);
        editor.setSize (814, 390);
        editor.setVisible (true);
        phoneButton (editor, "Open menu").onClick();
        phoneButton (editor, "Settings").onClick();
        phoneButton (editor, "Sound modules").onClick();
        REQUIRE (editor.layout.channels == 16);
        REQUIRE (editor.layout.reverseTracks);
        auto& first = phoneButton (editor, "Mute module track 1");
        auto& last = phoneButton (editor, "Mute module track 8");
        CHECK (editor.getLocalPoint (&first, juce::Point<int> {}).y > editor.getLocalPoint (&last, juce::Point<int> {}).y);
        capturePhone (editor, "starter-kit");
        editor.layout.reverseTracks = false;
        editor.sync();
        CHECK (editor.getLocalPoint (&first, juce::Point<int> {}).y < editor.getLocalPoint (&last, juce::Point<int> {}).y);
    }
    processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    CHECK_FALSE (processor.editorDocument().settings.channels[0].sound.enabled);
}

TEST_CASE ("Phone menu slides directly into rack and New Project restores the six visible drum pads", "[native-ui][iphone][fast-menu]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::TemporaryFile file (".settings");
    auto prefs = std::make_shared<juce::PropertiesFile> (file.getFile(), juce::PropertiesFile::Options {});
    prefs->setValue ("compactTracks", 16);
    prefs->setValue ("iphoneVisibleTracks", 8);
    NativeEditor editor (processor, prefs);
    editor.layout.touchTracks = true;
    editor.setCompactViewport (true, 814, 390);
    editor.setSize (814, 390);
    editor.setVisible (true);
    processor.resetProject();
    editor.resetPhoneTrackLayout();
    CHECK (editor.layout.channels == 16);
    CHECK (editor.layout.visibleTracks() == 6);
    auto& grid = phoneGrid (editor);
    auto& menu = dynamic_cast<GestureButton&> (phoneButton (editor, "Open menu"));
    const auto start = menu.getLocalBounds().getCentre().toFloat();
    menu.mouseDown (phoneEvent (menu, start, start));
    REQUIRE (menu.getToggleState());
    auto& rack = phoneButton (editor, "Sound modules");
    const auto end = menu.getLocalPoint (&rack, rack.getLocalBounds().getCentre()).toFloat();
    menu.mouseDrag (phoneEvent (menu, end, start));
    menu.mouseUp (phoneEvent (menu, end, start, 0));
    CHECK_FALSE (menu.getToggleState());
    CHECK_FALSE (grid.isShowing());
}

TEST_CASE ("iPhone Project New loads six drums and six pentatonic notes", "[native-ui][iphone][phone-new]")
{
    using AP = juce::AudioProcessor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Standalone);
    PluginProcessor processor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Undefined);
    juce::TemporaryFile file (".settings");
    auto prefs = std::make_shared<juce::PropertiesFile> (file.getFile(), juce::PropertiesFile::Options {});
    prefs->setValue ("compactTracks", 16);
    prefs->setValue ("iphoneVisibleTracks", 8);
    for (int i = 0; i < 16; ++i)
    {
        REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { i + 1, 0, 1, 1 }));
        REQUIRE (processor.dispatchUiEngineCommand ("channel_note", { i + 1, 36 + i }));
    }
    processor.markDocumentClean();
    PluginEditor window (processor, false, prefs);
    auto* view = dynamic_cast<NativeEditor*> (window.getChildComponent (0));
    REQUIRE (view);
    auto& editor = *view;
    editor.layout.touchTracks = true;
    editor.setCompactViewport (true, 814, 390, true);
    editor.setSize (814, 390);
    phoneButton (editor, "Open menu").onClick();
    phoneButton (editor, "Project").onClick();
    phoneButton (editor, "New").onClick();
    // The desktop wrapper reapplies its own viewport after completing a project operation.
    editor.setCompactViewport (true, 814, 390, true);
    editor.setSize (814, 390);
    const auto& state = editor.controller.state.playback;
    CHECK (editor.layout.channels == 16);
    CHECK (editor.layout.visibleTracks() == 6);
    CHECK_FALSE (processor.isDocumentModified());
    CHECK (state.melodic.enabled);
    constexpr std::array notes { 48, 51, 53, 55, 58, 60, 63, 65, 67, 70 };
    for (size_t i = 0; i < 6; ++i)
    {
        CHECK (editor.layout.channelVisible (static_cast<int> (i)));
        const auto& drum = state.channels[i];
        CHECK (drum.sound.enabled);
        CHECK (drum.sound.selected == std::min (3, static_cast<int> (i)));
    }
    for (size_t i = 0; i < notes.size(); ++i)
    {
        const auto& pitch = state.channels[i + 6];
        CHECK_FALSE (pitch.sound.enabled);
        CHECK_FALSE (pitch.controller);
        CHECK (pitch.note == notes[i]);
    }
    capturePhone (editor, "phone-new-drums");
    editor.layout.firstTrack = editor.layout.reverseTracks ? 0 : 6;
    editor.resized();
    capturePhone (editor, "phone-new-notes");
}

TEST_CASE ("Audio AUv3 keeps a single master in the header and restores full navigation", "[native-ui][auv3][render]")
{
    // The test target normally builds the Apple MIDI effect variant.
    struct AudioProcessorForTest final : PluginProcessor
    {
        bool isMidiEffect() const override { return false; }
    };
    using AP = juce::AudioProcessor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_AudioUnitv3);
    AudioProcessorForTest processor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Undefined);
    processor.resetProject();
    processor.setMasterLevel (72);
    juce::TemporaryFile file (".settings");
    NativeEditor editor (processor, std::make_shared<juce::PropertiesFile> (file.getFile(), juce::PropertiesFile::Options {}));
    editor.layout.touchTracks = true;
    editor.setVisible (true);
    juce::Slider* master = nullptr;
    for (auto* child : editor.getChildren())
        if (child->getTitle() == "Master volume")
            master = dynamic_cast<juce::Slider*> (child);
    REQUIRE (master != nullptr);
    CHECK (juce::roundToInt (master->getValue()) == 72);
    editor.setCompactViewport (true, 814, 390, false);
    editor.setSize (814, 390);
    auto& page = phoneButton (editor, "Switch step page");
    CHECK_FALSE (page.isEnabled());
    CHECK (page.getButtonText() == "1:1");
    const auto pageBounds = page.getBounds();
    const auto volumeBounds = master->getBounds();
    capturePhone (editor, "audio-auv3-single");
    editor.controller.command ("source_steps", { 1, 64 });
    REQUIRE (master->isVisible());
    CHECK (master->isHorizontal());
    CHECK (master->getWidth() >= 100);
    CHECK (phoneButton (editor, "Generate").getX() > master->getRight());
    CHECK (page.isEnabled());
    CHECK (page.getBounds() == pageBounds);
    CHECK (master->getBounds() == volumeBounds);
    for (auto* child : editor.getChildren())
        if (child->isVisible() && dynamic_cast<juce::Button*> (child))
            CHECK_FALSE (child->getBounds().intersects (master->getBounds()));
    capturePhone (editor, "audio-auv3-compact");
    phoneButton (editor, "Open menu").onClick();
    CHECK (master->getAlpha() < 0.2f);
    CHECK (phoneButton (editor, "Always show plugin").isVisible());
    phoneButton (editor, "Always show plugin").onClick();
    CHECK (editor.samplePreferences().getBoolValue ("alwaysShowPlugin"));
    phoneButton (editor, "Close menu").onClick();
    CHECK (master->getAlpha() > 0.99f);
    master->setValue (55, juce::sendNotificationSync);
    CHECK (processor.getMasterLevel() == 55);
    editor.setCompactViewport (false, 1200, 700, false);
    editor.setSize (Layout::fullWidth, juce::roundToInt (editor.layout.height()));
    REQUIRE (master->isVisible());
    CHECK (master->isVertical());
    CHECK (juce::roundToInt (master->getValue()) == 55);
    CHECK (master->getY() == phoneButton (editor, "Select pattern 1").getY());
    CHECK (master->getBottom() == phoneButton (editor, "Select pattern 9").getBottom());
    CHECK (master->getRight() == editor.getWidth() - Layout::outerGutter);
    CHECK (master->getX() > phoneButton (editor, "M").getRight());
    auto* pager = editor.findChildWithID ("stepPager");
    REQUIRE (pager != nullptr);
    CHECK (pager->isVisible());
    CHECK (pager->getY() == phoneButton (editor, "Settings").getY());
    for (auto* child : editor.getChildren())
        if (child->getTitle() == "Timing humanization")
            CHECK (phoneButton (editor, "Select pattern 1").getX() > child->getRight() + 8);
    capturePhone (editor, "audio-auv3-full");
    for (auto title : { "Sound modules", "Melodic", "Song", "Grid" })
    {
        auto& button = phoneButton (editor, title);
        CHECK (button.getY() >= editor.mainContentBounds().getBottom());
        button.onClick();
        CHECK (button.getToggleState());
        CHECK (master->isVisible());
        CHECK (editor.isRackOpen() == (juce::String (title) == "Sound modules"));
    }
    editor.setCompactViewport (true, 814, 390, true);
    editor.setSize (814, 390);
    CHECK (master->isHorizontal());
    CHECK (master->isVisible());
    CHECK (juce::roundToInt (master->getValue()) == 55);
    capturePhone (editor, "audio-auv3-phone");
}

TEST_CASE ("Phone pads step through kits and reach every track without closing pads", "[native-ui][iphone][kits]")
{
    using AP = juce::AudioProcessor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Standalone);
    PluginProcessor processor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Undefined);
    juce::TemporaryFile file (".settings");
    NativeEditor editor (processor, std::make_shared<juce::PropertiesFile> (file.getFile(), juce::PropertiesFile::Options {}));
    editor.layout.touchTracks = true;
    editor.setCompactViewport (true, 814, 390);
    editor.setSize (814, 390);
    editor.setVisible (true);
    phoneButton (editor, "Show pads").setToggleState (true, juce::sendNotificationSync);
    auto& next = phoneButton (editor, "Next kit");
    auto& previous = phoneButton (editor, "Previous kit");
    auto* dial = dynamic_cast<SoundDial*> (next.getParentComponent());
    REQUIRE (dial);
    CHECK_FALSE (previous.isEnabled());
    next.onClick();
    const auto& channels = editor.controller.state.playback.channels;
    CHECK (channels[0].sound.current().sampleIndex == 1);
    CHECK (channels[5].sound.current().sampleIndex == TrackSound::kitSample (1, 5));
    CHECK_FALSE (channels[6].sound.enabled);
    previous.onClick();
    CHECK (channels[0].sound.current().sampleIndex == 0);
    capturePhone (editor, "phone-pad-kit");
    const auto start = dial->getLocalBounds().toFloat().getCentre();
    const auto end = start.translated (0, -140);
    dial->mouseDown (phoneEvent (*dial, start, start));
    dial->mouseDrag (phoneEvent (*dial, end, start));
    CHECK (channels[0].sound.current().sampleIndex == 0);
    dial->mouseUp (phoneEvent (*dial, end, start, 0));
    editor.sync();
    CHECK (juce::roundToInt (dial->getValue()) == 3);
    CHECK (channels[0].sound.current().sampleIndex == 3);
    CHECK_FALSE (next.isEnabled());
    const auto initial = editor.layout.firstTrack;
    auto& up = phoneButton (editor, "Scroll pads up");
    auto& down = phoneButton (editor, "Scroll pads down");
    for (int step = 0; step < editor.layout.maxFirstTrack(); ++step)
        (editor.layout.reverseTracks ? up : down).onClick();
    CHECK (editor.layout.firstTrack != initial);
    CHECK (phoneButton (editor, "Trigger channel 16").isVisible());
    CHECK_FALSE ((editor.layout.reverseTracks ? up : down).isEnabled());
    capturePhone (editor, "phone-pad-scrolled");
}
