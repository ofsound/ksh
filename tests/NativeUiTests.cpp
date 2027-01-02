#include <BinaryData.h>
#include "helpers/test_helpers.h"
#include "helpers/native_ui_helpers.h"
#include <PluginEditor.h>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <ui/KshEditorController.h>
#include <ui/KshLayout.h>
#include <ui/KshUiScale.h>
#include <ui/KshSampleBrowser.h>
#include <engine/KshMath.h>
#include "../standalone/StandalonePreferences.h"

using namespace ksh;
using namespace ksh::ui;

TEST_CASE ("All sixteen tracks are reachable in either track order", "[native-ui][track-scroll]")
{
    const int viewport = GENERATE (0, 1, 2, 3);
    juce::TemporaryFile settingsFile (".settings");
    juce::PropertiesFile::Options options;
    options.millisecondsBeforeSaving = -1;
    auto preferences = std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), options);
    preferences->setValue ("visiblePadsOnly", false);
    preferences->setValue ("compactTracks", 8);
    preferences->setValue ("iphoneVisibleTracks", 8);
    if (viewport == 3)
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_AudioUnitv3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor, preferences);
    if (viewport == 3)
        editor.layout.touchTracks = true;
    if (viewport != 0)
        editor.setCompactViewport (true, 814, 409, viewport == 2);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.setVisible (true);

    auto* grid = findPatternGrid (editor);
    juce::ScrollBar* scroll = nullptr;
    juce::TextButton* reverse = nullptr;
    juce::Slider* tracks = nullptr;
    juce::TextButton* showPads = nullptr;
    juce::Component* padStrip = nullptr;
    for (auto* component : editor.getChildren())
    {
        if (component->getTitle() == "Scroll tracks")
            scroll = dynamic_cast<juce::ScrollBar*> (component);
        if (component->getTitle() == "Reverse track order")
            reverse = dynamic_cast<juce::TextButton*> (component);
        if (component->getTitle() == "Tracks")
            tracks = dynamic_cast<juce::Slider*> (component);
        if (component->getTitle() == "Show pads")
            showPads = dynamic_cast<juce::TextButton*> (component);
        if (component->getTitle() == "Performance pads")
            padStrip = component;
    }
    REQUIRE (grid != nullptr);
    REQUIRE (scroll != nullptr);
    REQUIRE (reverse != nullptr);
    CHECK (tracks == nullptr);
    CHECK (editor.layout.channels == 16);
    CHECK (scroll->isVisible());
    CHECK (editor.controller.state.playback.channelCount == 16);
    REQUIRE (showPads != nullptr);
    REQUIRE (padStrip != nullptr);
    showPads->setToggleState (true, juce::sendNotificationSync);
    REQUIRE (padStrip->isVisible());
    std::vector<juce::Rectangle<int>> padBounds;
    for (auto* child : padStrip->getChildren())
        if (child->isVisible() && child->getTitle().startsWith ("Trigger channel "))
        {
            CHECK_FALSE (child->getBounds().isEmpty());
            CHECK (padStrip->getLocalBounds().contains (child->getBounds()));
            for (const auto& other : padBounds)
                CHECK_FALSE (child->getBounds().intersects (other));
            padBounds.push_back (child->getBounds());
        }
    CHECK (padBounds.size() == 16);
    showPads->setToggleState (false, juce::sendNotificationSync);
    REQUIRE (scroll->isVisible());
    REQUIRE (editor.layout.channels == 16);
    REQUIRE (editor.layout.visibleTracks() == 8);
    const auto gridBounds = gridBoundsInEditor (*grid);
    const auto cellInFirstSlot = editor.layout.cell ({ 0, 0 });
    CHECK (scroll->getX() > cellInFirstSlot.getRight());
    juce::Component* clear = nullptr;
    juce::Component* power = nullptr;
    for (auto* child : grid->getChildren())
    {
        if (child->getTitle() == "clear channel 1")
            clear = child;
        if (child->getTitle() == "power channel 1")
            power = child;
    }
    REQUIRE (clear != nullptr);
    const auto clearBounds = editor.getLocalArea (grid, clear->getBounds());
    const int y = clearBounds.getCentreY();
    if (editor.layout.phoneTrackControls)
    {
        REQUIRE (power != nullptr);
        CHECK (static_cast<float> (power->getRight()) < cellInFirstSlot.getX());
        CHECK (grid->layout.cell ({ 0, 15 }).getRight() < static_cast<float> (scroll->getX()));
        CHECK_FALSE (clear->isVisible());
        grid->trackSettingsButton (0).onClick();
        const auto children = editor.getChildren();
        const auto clearTrack = std::ranges::find_if (children, [] (auto* child) { return child->getTitle() == "Clear track"; });
        REQUIRE (clearTrack != children.end());
        CHECK ((*clearTrack)->isVisible());
        grid->trackSettingsButton (0).onClick();
        CHECK_FALSE ((*clearTrack)->isVisible());
    }
    else
    {
        CHECK (editor.getComponentAt (clearBounds.getRight() - 1, y) == clear);
        CHECK (editor.getComponentAt (clearBounds.getRight(), y) == scroll);
    }
    CHECK (editor.getComponentAt (scroll->getBounds().getCentreX(), y) == scroll);
    CHECK (editor.getComponentAt (gridBoundsInEditor (*grid).getRight() - 1, y) == scroll);
    CHECK (grid->trackTitle (0)->isVisible());
    CHECK_FALSE (grid->trackTitle (15)->isVisible());

    scroll->setCurrentRangeStart (8, juce::sendNotificationSync);
    CHECK (gridBoundsInEditor (*grid) == gridBounds);
    CHECK (grid->trackTitle (15)->isVisible());
    CHECK (grid->layout.at (cellInFirstSlot.getCentre()) == Location { 8, 0 });

    reverse->onClick();
    CHECK (editor.layout.firstTrack == 0);
    CHECK (scroll->getCurrentRangeStart() == Catch::Approx (0));
    CHECK (grid->layout.at (cellInFirstSlot.getCentre()) == Location { 15, 0 });
    auto* lastTrackStep = dynamic_cast<juce::Button*> (grid->getChildComponent (15 * Constants::maxSteps));
    REQUIRE (lastTrackStep != nullptr);
    lastTrackStep->onClick();
    CHECK (editor.controller.cell ({ 15, 0 }).enabled);

    scroll->setCurrentRangeStart (8, juce::sendNotificationSync);
    CHECK (grid->layout.at (cellInFirstSlot.getCentre()) == Location { 7, 0 });
    CHECK_FALSE (grid->trackTitle (15)->isVisible());
    CHECK (editor.controller.cell ({ 15, 0 }).enabled);

    processor.markDocumentClean();
    editor.sync();
    CHECK (editor.layout.visibleTracks() == 8);
    CHECK (scroll->isVisible());
    if (editor.layout.compact)
    {
        if (editor.layout.clearInTrackSettings())
            CHECK_FALSE (clear->isVisible());
        else
            CHECK (clear->getRight() == (scroll->isVisible() ? scroll->getX() : grid->getWidth() - Layout::compactTrackClearTrailingGap));
    }
    else
    {
        CHECK (clear->getRight() == scroll->getX());
        CHECK_FALSE (static_cast<bool> (clear->getProperties()["squareTrackClear"]));
    }
    CHECK (editor.layout.gridLeft() == Catch::Approx (cellInFirstSlot.getX()));
    CHECK (editor.layout.cellWidth() == Catch::Approx (cellInFirstSlot.getWidth()));
    CHECK (editor.controller.cell ({ 15, 0 }).enabled);
    CHECK_FALSE (processor.isDocumentModified());
    if (editor.layout.compact) editor.setCompactVisibleTracks (6);
    CHECK (scroll->isVisible());
    CHECK (editor.controller.cell ({ 15, 0 }).enabled);
    if (editor.layout.phoneTrackControls)
    {
        REQUIRE (processor.dispatchUiEngineCommand ("channel_note", { 1, 61 }));
        editor.controller.refresh();
        CHECK (grid->trackSettingsButton (0).getButtonText() == "C#4");
        REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 1, 1, 127, 1 }));
        editor.controller.refresh();
        CHECK (grid->trackSettingsButton (0).getButtonText() == "CC 127");
    }
    if (!editor.layout.compact)
    {
        REQUIRE (processor.dispatchUiEngineCommand ("channels", { 8 }));
        editor.controller.refresh();
        CHECK (editor.layout.channels == 8);
        CHECK_FALSE (scroll->isVisible());
        const int handleEnd = juce::roundToInt (grid->loopHandleBounds (0, true).getRight());
        CHECK (clear->getX() - handleEnd == grid->getWidth() - clear->getRight());
        CHECK (static_cast<bool> (clear->getProperties()["squareTrackClear"]));
        juce::Image image (juce::Image::ARGB, clear->getWidth(), clear->getHeight(), true);
        juce::Graphics g (image);
        auto& button = dynamic_cast<juce::TextButton&> (*clear);
        button.getLookAndFeel().drawButtonBackground (g, button, {}, true, false);
        const int centre = clear->getWidth() / 2;
        const int faceTop = (clear->getHeight() - clear->getWidth()) / 2;
        CHECK (image.getPixelAt (centre, faceTop - 2).isTransparent());
        CHECK_FALSE (image.getPixelAt (centre, faceTop + 2).isTransparent());
    }
}

#if JUCE_MAC
TEST_CASE ("Tall Mode adds eight tracks and fits the desktop display", "[native-ui][track-scroll]")
{
    juce::TemporaryFile settingsFile (".settings");
    juce::PropertiesFile::Options options;
    options.millisecondsBeforeSaving = -1;
    auto preferences = std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), options);
    preferences->setValue ("show16Rows", false);
    const auto wrapper = GENERATE (juce::AudioProcessor::wrapperType_Standalone,
                                   juce::AudioProcessor::wrapperType_AudioUnit, juce::AudioProcessor::wrapperType_VST3);
    juce::AudioProcessor::setTypeOfNextNewPlugin (wrapper);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    PluginEditor window (processor, false, preferences);
    auto* view = dynamic_cast<NativeEditor*> (window.getChildComponent (0));
    CHECK_FALSE (preferences->containsKey ("show16Tracks"));
    REQUIRE (view != nullptr);
    auto& editor = *view;
    auto* grid = findPatternGrid (editor);
    juce::ScrollBar* scroll = nullptr;
    for (auto* component : editor.getChildren())
    {
        if (component->getTitle() == "Scroll tracks")
            scroll = dynamic_cast<juce::ScrollBar*> (component);
    }
    REQUIRE (grid != nullptr);
    REQUIRE (scroll != nullptr);
    REQUIRE (scroll->isVisible());
    juce::Component* clear = nullptr;
    for (auto* child : grid->getChildren())
        if (child->getTitle() == "clear channel 1")
            clear = child;
    REQUIRE (clear != nullptr);
    const int scrollX = scroll->getX();
    scroll->setCurrentRangeStart (8, juce::sendNotificationSync);
    const auto original = editor.layout;
    const auto windowBounds = window.getLocalBounds();

    editor.setTallMode (true);
    CHECK (editor.layout.visibleTracks() == 16);
    CHECK (editor.layout.firstTrack == 0);
    CHECK (editor.layout.trackHeight() == Catch::Approx (original.trackHeight()));
    CHECK (editor.layout.cellWidth() == Catch::Approx (original.cellWidth()));
    CHECK (editor.getWidth() == Layout::fullWidth);
    CHECK (editor.getHeight() == juce::roundToInt (original.height() + 8 * original.trackHeight()));
    const auto laptopScale = UiScale::fitToDesktop (UiScale::baseline, editor.layout.width(), editor.layout.height(), 1440.0f, 845.0f);
    CHECK (editor.layout.height() * laptopScale == Catch::Approx (733.0f));
    float scale = UiScale::factor (processor.getProjectUiScalePercent());
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        scale = UiScale::fitToDesktop (scale, editor.layout.width(), editor.layout.height(), display->userBounds.getWidth(), display->userBounds.getHeight());
    CHECK (window.getWidth() == juce::roundToInt (editor.layout.width() * scale));
    CHECK (window.getHeight() == juce::roundToInt (editor.layout.height() * scale));
    CHECK_FALSE (scroll->isVisible());
    CHECK (clear->getRight() > scrollX);
    const auto handleEnd = juce::roundToInt (grid->loopHandleBounds (0, true).getRight());
    CHECK (clear->getX() - handleEnd == grid->getWidth() - clear->getRight());
    CHECK (grid->trackTitle (0)->isVisible());
    CHECK (grid->trackTitle (15)->isVisible());

    editor.setZenMode (true);
    CHECK (editor.layout.tallMode);
    editor.setTallMode (false);
    CHECK (editor.getHeight() == Layout::fullHeight);
    CHECK (window.getLocalBounds() == windowBounds);
    CHECK (editor.layout.firstTrack == 8);
    CHECK (scroll->isVisible());
    CHECK (clear->getRight() == scrollX);
    editor.setTallMode (true);
    CHECK (editor.layout.tallMode);
    editor.setZenMode (false);
    CHECK (editor.layout.tallMode);
}

TEST_CASE ("Tall Mode ignores the retired eight-track restriction and restores the chosen zoom", "[native-ui][track-scroll]")
{
    struct HostWindow : juce::Component
    {
        int resizeRequests = 0;
        void childBoundsChanged (juce::Component*) override { ++resizeRequests; }
    } host;

    juce::TemporaryFile settingsFile (".settings");
    juce::PropertiesFile::Options options;
    options.millisecondsBeforeSaving = -1;
    auto preferences = std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), options);
    preferences->setValue ("show16Tracks", false);
    const auto wrapper = GENERATE (juce::AudioProcessor::wrapperType_Standalone,
                                   juce::AudioProcessor::wrapperType_AudioUnit, juce::AudioProcessor::wrapperType_VST3);
    juce::AudioProcessor::setTypeOfNextNewPlugin (wrapper);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    const int zoom = GENERATE (50, 200);
    processor.setProjectUiScalePercent (zoom);
    PluginEditor window (processor, false, preferences);
    auto* view = dynamic_cast<NativeEditor*> (window.getChildComponent (0));
    REQUIRE (view != nullptr);
    REQUIRE (view->layout.channels == 16);
    REQUIRE (view->layout.visibleTracks() == 8);
    const auto originalBounds = window.getLocalBounds();
    host.setSize (originalBounds.getWidth(), originalBounds.getHeight());
    host.addAndMakeVisible (window);

    view->setTallMode (true);
    CHECK (view->layout.visibleTracks() == 16);
    CHECK (host.resizeRequests == 1);
    const auto tallBounds = window.getLocalBounds();
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
    {
        CHECK (tallBounds.getWidth() <= display->userBounds.getWidth());
        CHECK (tallBounds.getHeight() <= display->userBounds.getHeight());
    }

    if (wrapper != juce::AudioProcessor::wrapperType_Standalone)
    {
        // A host can keep its old viewport until it processes the resize request.
        host.setSize (tallBounds.getWidth() / 2, tallBounds.getHeight() / 2);
        CHECK (host.getLocalBounds().contains (window.getLocalArea (view, view->getLocalBounds())));
        host.setSize (tallBounds.getWidth(), tallBounds.getHeight());
    }
    const auto contentBounds = window.getLocalArea (view, view->getLocalBounds());
    CHECK (tallBounds.contains (contentBounds));
    CHECK (contentBounds.getWidth() == Catch::Approx (tallBounds.getWidth()).margin (1));
    CHECK (contentBounds.getHeight() == Catch::Approx (tallBounds.getHeight()).margin (1));
    CHECK (processor.getProjectUiScalePercent() == zoom);

    view->setTallMode (false);
    CHECK (view->layout.visibleTracks() == 8);
    CHECK (window.getLocalBounds() == originalBounds);
    CHECK (host.resizeRequests == 2);
}
#endif

TEST_CASE ("Escape passes through unless the editor has something to cancel", "[native-ui][escape]")
{
    PluginProcessor processor;
    NativeEditor editor (processor);
    editor.layout.compact = GENERATE (false, true);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    const juce::KeyPress escape (juce::KeyPress::escapeKey);
    CHECK_FALSE (editor.keyPressed (escape));

    SECTION ("Select mode")
    {
        editor.controller.selectLatched = true;
        CHECK (editor.keyPressed (escape));
        CHECK_FALSE (editor.controller.selectLatched);
    }
    SECTION ("Pattern copying")
    {
        editor.controller.copySource = 0;
        CHECK (editor.keyPressed (escape));
        CHECK (editor.controller.copySource == -1);
    }
    SECTION ("An edit in progress")
    {
        editor.controller.begin ("Edit cell");
        CHECK (editor.keyPressed (escape));
        CHECK_FALSE (editor.controller.editing());
    }
    CHECK_FALSE (editor.keyPressed (escape));
}

TEST_CASE ("Graphical cell values preserve editing data and distinguish empty and full probability", "[native-ui][render][cell-display]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90, 25, 2, 4, 1 }));
    EditorController controller (processor);
    REQUIRE (controller.graphicalCellValues);
    controller.layer = Layer::chance;
    controller.graphicalCellValues = false;
    PatternGrid grid (controller);
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();
    processor.markDocumentClean();
    const auto original = controller.cell ({ 0, 0 });
    const auto capture = [&] { return grid.createComponentSnapshot (grid.cellBounds ({ 0, 0 }).toNearestInt()); };
    const auto numeric = capture();
    controller.graphicalCellValues = true;
    grid.sync();
    const auto graphical = capture();
    bool changed = false;
    for (int y = 0; y < numeric.getHeight(); ++y)
        for (int x = 0; x < numeric.getWidth(); ++x)
            changed = changed || numeric.getPixelAt (x, y) != graphical.getPixelAt (x, y);
    CHECK (changed);
    CHECK (controller.cell ({ 0, 0 }) == original);
    CHECK_FALSE (processor.isDocumentModified());
    REQUIRE (processor.dispatchUiEngineCommand ("cell_probability", { 1, 1, 1, 0 }));
    controller.refresh();
    grid.sync();
    const auto empty = capture();
    REQUIRE (processor.dispatchUiEngineCommand ("cell_probability", { 1, 1, 1, 100 }));
    controller.refresh();
    grid.sync();
    const auto full = capture();
    CHECK (empty.getPixelAt (empty.getWidth() / 2, empty.getHeight() / 2 - 3)
           != full.getPixelAt (full.getWidth() / 2, full.getHeight() / 2 - 3));
    CHECK (empty.getPixelAt (empty.getWidth() / 2, empty.getHeight() / 2 - 3).getPerceivedBrightness()
           < full.getPixelAt (full.getWidth() / 2, full.getHeight() / 2 - 3).getPerceivedBrightness());
    CHECK (full.getPixelAt (full.getWidth() / 2, full.getHeight() / 2 - 3).getPerceivedBrightness() > 0.2f);
    CHECK (grid.getChildComponent (0)->getDescription().contains ("probability 100"));
    controller.graphicalCellValues = false;
    grid.sync();
    CHECK (controller.cell ({ 0, 0 }).probability == 100);
}

TEST_CASE ("Track power ink reflects mute after a tap and remains stable when hovered", "[native-ui][mute-indicator]")
{
    PluginProcessor processor;
    NativeEditor editor (processor);
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid != nullptr);
    TrackPlaybackButton* power = nullptr;
    for (auto* child : grid->getChildren())
        if (child->getTitle() == "power channel 1") power = dynamic_cast<TrackPlaybackButton*> (child);
    REQUIRE (power != nullptr);
    const auto ink = [&] (bool hover, bool down)
    {
        power->setSize (30, 30);
        constexpr int scale = 3;
        juce::Image image (juce::Image::ARGB, 30 * scale, 30 * scale, true);
        juce::Graphics graphics (image);
        graphics.addTransform (juce::AffineTransform::scale (static_cast<float> (scale)));
        power->paintButton (graphics, hover, down);
        return image.getPixelAt (15 * scale, 12 * scale);
    };
    const auto active = ink (false, false);
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent press (juce::Desktop::getInstance().getMainMouseSource(), { 15, 15 },
        juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 1, 0, 0, 0, 0,
        power, power, now, { 15, 15 }, now, 1, false);
    power->mouseDown (press);
    CHECK_FALSE (editor.controller.state.playback.sourceChannelMutes[0][0]);
    power->mouseUp (press);
    REQUIRE (editor.controller.state.playback.sourceChannelMutes[0][0]);
    REQUIRE_FALSE (power->getToggleState());
    CHECK (active == Palette::accent);
    CHECK (ink (false, false) == Palette::text);
    CHECK (ink (true, false) == Palette::text);
    CHECK (ink (true, true) == Palette::text);
    editor.controller.undo();
    CHECK (power->getToggleState());
}

TEST_CASE ("Draggable numeric inputs keep suffix pixels fixed across value changes", "[native-ui][numeric-layout][render]")
{
    ValueControl control;
    control.setBounds (0, 0, 240, 48);
    control.valueFontSize = 18;
    const auto suffix = GENERATE (juce::String (" BPM"), juce::String (" steps"), juce::String ("%"));
    control.suffix = suffix;
    control.minimum = suffix == " BPM" ? 20 : 0;
    control.maximum = suffix == " BPM" ? 300 : suffix == " steps" ? 32 : 100;
    const auto capture = [&] (int value)
    {
        control.setValue (value);
        return control.createComponentSnapshot (control.getLocalBounds(), true, 2);
    };
    const auto reference = capture (22);
    for (const int value : { 9, 11, 18, 28, 88, 99, 100, 111, 288 })
    {
        if (value < control.minimum || value > control.maximum)
            continue;
        INFO ("suffix=" << suffix.toStdString() << ", value=" << value);
        const auto image = capture (value);
        // The suffix is to the right of the centre. Compare the rendered
        // pixels there, rather than mirroring the layout calculation.
        for (int y = 4; y < image.getHeight() - 4; ++y)
            for (int x = image.getWidth() / 2 + 32; x < image.getWidth() - 4; ++x)
                REQUIRE (image.getPixelAt (x, y) == reference.getPixelAt (x, y));
    }
}

TEST_CASE ("Numeric controls repaint their outlines when focus and hover change", "[native-ui]")
{
    struct RepaintTracker : juce::CachedComponentImage
    {
        int invalidations = 0;
        void paint (juce::Graphics&) override {}
        bool invalidateAll() override { ++invalidations; return true; }
        bool invalidate (const juce::Rectangle<int>&) override { ++invalidations; return true; }
        void releaseResources() override {}
    };
    ValueControl control;
    control.setBounds (0, 0, 100, 42);
    control.setVisible (true);
    auto* tracker = new RepaintTracker;
    control.setCachedComponentImage (tracker);
    auto expectRepaint = [&] (auto callback)
    {
        const auto before = tracker->invalidations;
        callback();
        CHECK (tracker->invalidations > before);
    };
    expectRepaint ([&] { control.focusGained (juce::Component::focusChangedByTabKey); });
    expectRepaint ([&] { control.focusLost (juce::Component::focusChangedByMouseClick); });
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent event (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 1, 0, 0, 0, 0,
                                  &control, &control, now, {}, now, 0, false);
    expectRepaint ([&] { control.mouseEnter (event); });
    expectRepaint ([&] { control.mouseExit (event); });
}

TEST_CASE ("Zen keeps the standalone viewport fixed while scaling its centered interface", "[native-ui][zen][render]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    PluginEditor editor (processor, true);
    const juce::Rectangle<int> viewport (1920, 1080);
    editor.setBounds (viewport);
    auto* view = dynamic_cast<NativeEditor*> (editor.getChildComponent (0));
    REQUIRE (view != nullptr);
    ValueControl* scaleControl = nullptr;
    for (auto* child : view->getChildren())
    {
        if (auto* value = dynamic_cast<ValueControl*> (child); value && value->getTitle().startsWith ("UI scale"))
            scaleControl = value;
    }
    REQUIRE (scaleControl != nullptr);
    CHECK_FALSE (scaleControl->isVisible());
    editor.setZenMode (true);
    CHECK (editor.isZenMode());
    CHECK (scaleControl->isVisible());
    CHECK (scaleControl->isEnabled());
    // An embedded editor fits its own viewport, independent of the host display.
    const auto expectedCentre = editor.getLocalBounds().toFloat().getCentre();
    for (int percent : { 50, 75, 120, 200, 400 })
    {
        processor.setProjectUiScalePercent (percent);
        view->sync();
        CHECK (editor.getBounds() == viewport);
        CHECK (processor.getProjectUiScalePercent() == percent);
        const auto content = view->getLocalBounds().toFloat().transformedBy (view->getTransform());
        CHECK (content.getCentreX() == Catch::Approx (expectedCentre.x));
        CHECK (content.getCentreY() == Catch::Approx (expectedCentre.y));
        CHECK (content.getX() >= -0.01f);
        CHECK (content.getY() >= -0.01f);
        CHECK (content.getRight() <= 1920.01f);
        CHECK (content.getBottom() <= 1080.01f);
        if (percent == 50)
        {
            const auto image = editor.createComponentSnapshot (editor.getLocalBounds());
            CHECK (image.getPixelAt (0, 0) == juce::Colours::black);
        }
        if (percent == 75)
        {
            const auto image = editor.createComponentSnapshot (editor.getLocalBounds());
            const auto inside = content.getSmallestIntegerContainer().reduced (1);
            for (const int x : { inside.getX(), inside.getRight() - 1 })
                for (const int y : { inside.getY(), inside.getBottom() - 1 })
                    CHECK (image.getPixelAt (x, y) == juce::Colours::black);
            CHECK (image.getPixelAt (inside.getCentreX(), inside.getY()) != juce::Colours::black);
            CHECK (image.getPixelAt (inside.getCentreX(), inside.getBottom() - 1) != juce::Colours::black);
        }
    }
    CHECK (view->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (editor.isZenMode());
    CHECK_FALSE (scaleControl->isVisible());
    CHECK (editor.getBounds() == viewport);
    const auto content = view->getLocalBounds().toFloat().transformedBy (view->getTransform()).getSmallestIntegerContainer().reduced (1);
    const auto image = editor.createComponentSnapshot (editor.getLocalBounds());
    CHECK (image.getPixelAt (content.getX(), content.getY()) != juce::Colours::black);
}

TEST_CASE ("Hosted plugins do not expose or enter Zen", "[native-ui][zen]")
{
    PluginProcessor processor;
    PluginEditor editor (processor);
    editor.setZenMode (true);
    CHECK_FALSE (editor.isZenMode());
    auto* view = dynamic_cast<NativeEditor*> (editor.getChildComponent (0));
    REQUIRE (view != nullptr);
    for (auto* child : view->getChildren())
        if (child->getTitle() == "Zen mode" || child->getTitle() == "UI scale percent")
            CHECK_FALSE (child->isVisible());
}

TEST_CASE ("Portrait iPad limits tracks to square cells and balances spare height", "[native-ui][ipad][layout]")
{
    Layout layout;
    layout.standalone = layout.touchTracks = layout.tallMode = true;
    layout.tabletPortraitHeight = GENERATE (1410, 1867, 2100);
    layout.channels = GENERATE (8, 16);
    layout.steps = GENERATE (16, 32, 64);
    layout.stepPageSpan = GENERATE (0, 1);
    const auto last = layout.cell ({ layout.channels - 1, 0 });
    const auto face = layout.cellArtwork (last);
    CHECK (face.getHeight() <= face.getWidth() + 0.001f);
    CHECK (std::abs (layout.gridHeight() - last.getBottom()) < 0.01f);
    CHECK (layout.at (last.getCentre()) == Location { layout.channels - 1, 0 });
    CHECK (layout.channelAtY (last.getBottom() + 1) == -1);
    CHECK (juce::roundToInt (layout.height()) == layout.tabletPortraitHeight);
    const float above = layout.gridY() - layout.fullGridTop();
    const float below = layout.height() - Layout::footerHeight - layout.inspectorHeight() - layout.gridY() - layout.gridHeight();
    CHECK (std::abs (above - below) < 0.01f);
    if (above > 0.01f)
    {
        CHECK (std::abs (face.getHeight() - face.getWidth()) < 0.001f);
        CHECK (layout.toolbarY() > Layout::headerHeight);
        CHECK (layout.previewY() > layout.gridY() + layout.gridHeight());
        CHECK (layout.previewY() + layout.inspectorHeight() < layout.height() - Layout::footerHeight);
    }
}

TEST_CASE ("Fullscreen standalone fits small viewports despite saved zoom", "[native-ui][render]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    processor.setProjectUiScalePercent (120);
    PluginEditor editor (processor, true);
    auto* view = dynamic_cast<NativeEditor*> (editor.getChildComponent (0));
    REQUIRE (view != nullptr);
    CHECK_FALSE (editor.isResizable());
    for (const auto viewport : { juce::Rectangle<int> (1024, 768), juce::Rectangle<int> (768, 1024), juce::Rectangle<int> (320, 700) })
    {
        editor.setBounds (viewport);
        if (viewport.getHeight() > viewport.getWidth())
        {
            CHECK (view->layout.tallMode);
            CHECK (view->layout.visibleTracks() == view->layout.channels);
            CHECK (view->getHeight() > view->getWidth());
            const auto last = view->layout.cell ({ view->layout.channelForTrack (view->layout.lastVisibleTrack()), 0 });
            CHECK (std::abs (last.getBottom() - view->layout.gridHeight()) < 0.01f);
        }
        else
        {
            CHECK_FALSE (view->layout.tallMode);
            CHECK (view->getWidth() * 3 == view->getHeight() * 4);
        }
        for (const int savedScale : { 50, 100, 120 })
        {
            processor.setProjectUiScalePercent (savedScale);
            view->sync();
            CHECK (editor.getBounds() == viewport);
            CHECK (processor.getProjectUiScalePercent() == savedScale);
            const auto content = view->getLocalBounds().toFloat().transformedBy (view->getTransform());
            CHECK (content.getX() >= -0.01f);
            CHECK (content.getY() >= -0.01f);
            CHECK (content.getRight() <= static_cast<float> (editor.getWidth()) + 0.01f);
            CHECK (content.getBottom() <= static_cast<float> (editor.getHeight()) + 0.01f);
        }
        const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
        if (directory.isNotEmpty())
        {
            auto stream = juce::File (directory).getChildFile ("native-ipad-fit-" + juce::String (viewport.getWidth()) + ".png").createOutputStream();
            REQUIRE (stream != nullptr);
            const auto image = editor.createComponentSnapshot (editor.getLocalBounds());
            REQUIRE (juce::PNGImageFormat().writeImageToStream (image, *stream));
        }
    }
}

TEST_CASE ("iPad AUv3 keeps the first host viewport through later editor updates", "[native-ui][ipad][auv3][render]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_AudioUnitv3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    processor.setProjectUiScalePercent (50);
    PluginEditor editor (processor);
    auto* view = dynamic_cast<NativeEditor*> (editor.getChildComponent (0));
    REQUIRE (view != nullptr);
    view->layout.touchTracks = true; // Exercise the tablet viewport policy in the desktop test runner.

    for (const auto viewport : { juce::Rectangle<int> (1024, 336), juce::Rectangle<int> (1366, 336),
                                 juce::Rectangle<int> (1024, 620), juce::Rectangle<int> (814, 409) })
    {
        editor.setBounds (viewport);
        CHECK (view->layout.compact == (viewport.getHeight() <= 500));
        const auto checkFit = [&]
        {
            CHECK (editor.getBounds() == viewport);
            const auto content = view->getLocalBounds().toFloat().transformedBy (view->getTransform());
            CHECK (content.getX() >= -0.01f);
            CHECK (content.getY() >= -0.01f);
            CHECK (content.getRight() <= static_cast<float> (viewport.getWidth()) + 0.01f);
            CHECK (content.getBottom() <= static_cast<float> (viewport.getHeight()) + 0.01f);
            if (view->layout.compact)
            {
                CHECK (content.getX() == Catch::Approx (6.0f).margin (0.5f));
                CHECK (content.getY() == Catch::Approx (6.0f).margin (0.5f));
                CHECK (content.getWidth() == Catch::Approx (viewport.getWidth() - 12).margin (1.0));
                CHECK (content.getHeight() == Catch::Approx (viewport.getHeight() - 12).margin (1.0));
                CHECK (view->layout.visibleSteps() == 16);
            }
            else
                CHECK (juce::jmax (content.getWidth() / static_cast<float> (viewport.getWidth()),
                                   content.getHeight() / static_cast<float> (viewport.getHeight())) == Catch::Approx (1.0));
        };
        checkFit();

        for (const int savedScale : { 50, 120 })
        {
            processor.setProjectUiScalePercent (savedScale);
            view->sync();
            view->preferredSizeChanged();
            checkFit();
            CHECK (processor.getProjectUiScalePercent() == savedScale);
        }
        for (const int channels : { 4, 8 })
        {
            view->controller.command ("channels", { channels });
            CHECK (view->layout.channels == channels);
            checkFit();
        }
    }
    editor.setSize (0, 0);
    view->preferredSizeChanged();
    CHECK (editor.getLocalBounds().isEmpty());
}

TEST_CASE ("The full editor uses a shared 4:3 canvas with header transport only in standalone", "[native-ui][header-layout]")
{
    const bool standalone = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (standalone ? juce::AudioProcessor::wrapperType_Standalone : juce::AudioProcessor::wrapperType_VST3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::TemporaryFile settingsFile (".settings");
    juce::PropertiesFile::Options options;
    options.millisecondsBeforeSaving = -1;
    auto preferences = std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), options);
    PluginEditor editor (processor, false, preferences);
    auto* view = dynamic_cast<NativeEditor*> (editor.getChildComponent (0));
    REQUIRE (view != nullptr);
    REQUIRE (editor.getConstrainer() != nullptr);
    CHECK (editor.getConstrainer()->getFixedAspectRatio() == Catch::Approx (4.0 / 3.0));
    CHECK (view->getWidth() * 3 == view->getHeight() * 4);

    for (const auto* caption : { "NEW", "LOAD", "SAVE", "SAVE AS" })
    {
        const juce::TextButton* button = nullptr;
        for (auto* child : view->getChildren())
            if (auto* action = dynamic_cast<juce::TextButton*> (child); action && action->getButtonText() == caption)
                button = action;
        REQUIRE (button);
        CHECK_FALSE (button->getMouseClickGrabsKeyboardFocus());
        CHECK (button->getWantsKeyboardFocus());
    }

    auto layoutAt16 = view->layout;
    layoutAt16.steps = 16;
    const auto standardCell = layoutAt16.cell ({ 0, 0 }).reduced (layoutAt16.cellInsetX(), Layout::cellInsetY);
    for (const int steps : { 16, 24, 32, 48, 64 })
    {
        auto layout = view->layout;
        layout.steps = steps;
        const Location location { 0, steps - 1 };
        const auto body = layout.cell (location).reduced (layout.cellInsetX(), Layout::cellInsetY);
        CHECK (body.getWidth() == Catch::Approx (layout.gridWidth() / static_cast<float> (steps) - 2.0f * layout.cellInsetX()));
        CHECK (body.getHeight() == Catch::Approx (standardCell.getHeight()));
        CHECK (layout.visibleSteps() == steps);
        CHECK (body.getCentreY() == Catch::Approx (view->layout.cell ({ 0, 0 }).getCentreY()));
        CHECK (layout.at (body.getCentre()) == location);
    }

    const juce::Component* play = nullptr;
    const juce::Component* tempo = nullptr;
    const juce::Component* metronome = nullptr;
    const juce::Component* mute = nullptr;
    const juce::Component* timing = nullptr;
    juce::Rectangle<int> bank;
    for (auto* child : view->getChildren())
    {
        if (child->getTitle() == "Play")
            play = child;
        else if (child->getTitle() == "Set tempo")
            tempo = child;
        else if (child->getTitle() == "Metronome")
            metronome = child;
        else if (child->getTitle() == "Timing humanization")
            timing = child;
        if (auto* button = dynamic_cast<juce::TextButton*> (child))
        {
            if (button->getButtonText() == "M")
                mute = button;
            else if (button->getProperties().contains ("patternNumber"))
                bank = bank.getUnion (button->getBounds());
        }
    }
    REQUIRE (play != nullptr);
    REQUIRE (tempo != nullptr);
    REQUIRE (metronome != nullptr);
    REQUIRE (mute != nullptr);
    REQUIRE (timing != nullptr);
    REQUIRE_FALSE (bank.isEmpty());
    CHECK (timing->getRight() < bank.getX());
    CHECK (bank.getRight() < mute->getX());
    CHECK (play->isVisible() == standalone);
    CHECK (tempo->isVisible() == standalone);
    CHECK (metronome->isVisible() == standalone);
    const int rightEdge = view->getWidth() - Layout::outerGutter;
    if (standalone)
    {
        CHECK (tempo->getBottom() < view->layout.toolbarY());
        CHECK (mute->getRight() < play->getX());
        CHECK (tempo->getY() == play->getY());
        CHECK (mute->getX() == tempo->getX());
        CHECK (play->getBottom() < metronome->getY());
        CHECK (mute->getY() == metronome->getY());
        CHECK (play->getRight() == metronome->getRight());
        CHECK (metronome->getRight() == rightEdge);
    }
    else
    {
        CHECK (mute->getRight() == rightEdge);
        CHECK (bank.getCentreY() == mute->getBounds().getCentreY());
    }
}

TEST_CASE ("Standalone transport swaps Play and Stop in one position with clicks and Space", "[native-ui][render]")
{
    const bool compact = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    auto editor = std::make_unique<PluginEditor> (processor, compact);
    if (compact)
        editor->setSize (814, 409);
    auto* view = dynamic_cast<NativeEditor*> (editor->getChildComponent (0));
    REQUIRE (view != nullptr);
    juce::TextButton* play = nullptr;
    juce::TextButton* stop = nullptr;
    for (auto* child : view->getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*> (child); button && button->getProperties().contains ("transport"))
        {
            if (button->getTitle() == "Play")
                play = button;
            else if (button->getTitle() == "Stop")
                stop = button;
        }
    REQUIRE (play != nullptr);
    REQUIRE (stop != nullptr);
    const auto checkTransport = [&] (bool playing)
    {
        CHECK (processor.isStandaloneTransportPlaying() == playing);
        CHECK (play->isVisible() == !playing);
        CHECK (stop->isVisible() == playing);
        CHECK (play->getBounds() == stop->getBounds());
    };
    checkTransport (false);
    play->onClick();
    play->onClick();
    checkTransport (true);
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        auto stream = juce::File (directory).getChildFile (compact ? "native-transport-compact.png" : "native-transport.png").createOutputStream();
        REQUIRE (stream != nullptr);
        auto image = editor->createComponentSnapshot (editor->getLocalBounds());
        REQUIRE (juce::PNGImageFormat().writeImageToStream (image, *stream));
    }
    stop->onClick();
    stop->onClick();
    checkTransport (false);
    view->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
    checkTransport (true);
    view->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
    checkTransport (false);
}

TEST_CASE ("R toggles pattern record arm on desktop standalone", "[native-ui][record]")
{
    const bool standalone = GENERATE (false, true);
    const bool touch = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (standalone ? juce::AudioProcessor::wrapperType_Standalone
                                                           : juce::AudioProcessor::wrapperType_VST3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::TemporaryFile settingsFile (".settings");
    NativeEditor editor (processor, std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {}));
    editor.layout.touchTracks = touch;
    editor.setSize (Layout::fullWidth, Layout::fullHeight);
    editor.sync();

    const bool available = standalone && !touch;
    const juce::KeyPress key ('r', {}, 'r');
    CHECK_FALSE (processor.isPatternRecordingEnabled());
    CHECK_FALSE (editor.keyPressed (juce::KeyPress ('R', juce::ModifierKeys::commandModifier, 'r')));
    CHECK (editor.keyPressed (key) == available);
    CHECK (processor.isPatternRecordingEnabled() == available);
    CHECK (editor.keyPressed (key) == available);
    CHECK_FALSE (processor.isPatternRecordingEnabled());
}

TEST_CASE ("Discard confirmation fills the project overlay and only proceeds on explicit discard", "[native-ui][discard][render]")
{
    PluginProcessor processor;
    processor.setProjectMetadata ("Night drive", "", "", "");
    NativeEditor editor (processor);
    const bool compact = GENERATE (false, true);
    if (compact)
        editor.setCompactViewport (true, 814, 409);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    DiscardChanges* dialog = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* candidate = dynamic_cast<DiscardChanges*> (child))
            dialog = candidate;
    REQUIRE (dialog != nullptr);
    CHECK_FALSE (dialog->isVisible());
    int discarded = 0;
    const auto open = [&] { editor.confirmDiscardingChanges ([&] { ++discarded; }); };
    open();
    editor.sync();
    REQUIRE (dialog->isVisible());
    CHECK (dialog->isCurrentlyModal());
    const int projectTop = compact ? editor.layout.compactHeaderBottom() : Layout::headerHeight;
    const auto expectedBounds = editor.layout.phoneTrackControls ? editor.getLocalBounds()
        : editor.getLocalBounds().withTop (projectTop).withTrimmedBottom (editor.layout.hasFooter() ? Layout::footerHeight : 0);
    CHECK (dialog->getBounds() == expectedBounds);
    juce::TextButton* cancel = nullptr;
    juce::TextButton* discard = nullptr;
    for (auto* child : dialog->getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*> (child))
        {
            if (button->getButtonText() == "CANCEL") cancel = button;
            if (button->getButtonText() == "DISCARD CHANGES") discard = button;
        }
    REQUIRE (cancel != nullptr);
    REQUIRE (discard != nullptr);
    CHECK (discard->findColour (juce::TextButton::buttonColourId) == cancel->findColour (juce::TextButton::buttonColourId));
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        REQUIRE (juce::File (directory).createDirectory().wasOk());
        auto stream = juce::File (directory).getChildFile (compact ? "discard-compact.png" : "discard-desktop.png").createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds()), *stream));
    }
    cancel->onClick();
    CHECK_FALSE (dialog->isVisible());
    CHECK_FALSE (dialog->isCurrentlyModal());
    CHECK (discarded == 0);
    open();
    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (dialog->isVisible());
    CHECK (discarded == 0);
    open();
    discard->onClick();
    CHECK_FALSE (dialog->isVisible());
    CHECK_FALSE (dialog->isCurrentlyModal());
    CHECK (discarded == 1);
    open();
    processor.resetProject();
    editor.controller.refresh();
    editor.sync();
    CHECK_FALSE (dialog->isVisible());
    CHECK (discarded == 1);
}

TEST_CASE ("Project name opens the save form and Load previews selected projects", "[native-ui][project-details][render]")
{
    PluginProcessor processor;
    processor.setProjectMetadata ("Night drive", "A sparse rhythm", {}, {}, "ofsound");
    juce::TemporaryFile settingsFile (".settings");
    juce::PropertiesFile::Options options;
    options.millisecondsBeforeSaving = -1;
    auto preferences = std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), options);
    const int viewport = GENERATE (0, 1, 2);
    NativeEditor editor (processor, preferences);
    if (viewport != 0)
        editor.setCompactViewport (true, 814, 409, viewport == 2);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    if (viewport != 0)
    {
        for (const auto& caption : { juce::String (viewport == 2 ? "Menu" : "Settings"), juce::String ("Project") })
            for (auto* child : editor.getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (child); button && button->getButtonText() == caption)
                    button->onClick();
    }
    ProjectHeader* header = nullptr;
    ProjectBrowser* browser = nullptr;
    juce::TextButton* load = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (auto* candidate = dynamic_cast<ProjectHeader*> (child)) header = candidate;
        if (auto* candidate = dynamic_cast<ProjectBrowser*> (child)) browser = candidate;
        if (auto* button = dynamic_cast<juce::TextButton*> (child); button && button->getButtonText() == (viewport == 0 ? "LOAD" : "Load"))
            load = button;
    }
    REQUIRE (header != nullptr);
    REQUIRE (load != nullptr);
    REQUIRE (browser != nullptr);
    CHECK (header->isVisible());
    CHECK_FALSE (header->getWantsKeyboardFocus());

    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("ksh-project-details", {});
    const auto existing = root.getChildFile ("Night drive.kshproject");
    const auto listing = [&] (const juce::File&) { return juce::Array<juce::File> { existing }; };
    const auto readDetails = [&] (const juce::File& file, auto completion)
    {
        CHECK (file == existing);
        completion (ProjectBrowser::Details { "Night drive", "ofsound", "A sparse rhythm" });
    };
    const auto capture = [&] (const juce::String& name)
    {
        const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
        if (directory.isEmpty())
            return;
        const auto suffix = viewport == 0 ? "-desktop" : viewport == 1 ? "-compact" : "-phone";
        auto stream = juce::File (directory).getChildFile (name + suffix + ".png").createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds()), *stream));
    };
    juce::File saved;
    ProjectBrowser::Details savedDetails;
    int action = -1;
    editor.projectAction = [&] (int value)
    {
        action = value;
        if (value == 1)
            editor.showProjectBrowser (root, existing, std::nullopt, listing, {}, {}, false, readDetails);
        if (value == 5)
            editor.showProjectBrowser (root, processor.getProjectFile(), ProjectBrowser::Details { "Night drive", "ofsound", "A sparse rhythm" }, listing,
                [&] (const juce::File& file, const ProjectBrowser::Details& details, ProjectBrowser::Completion done)
                {
                    saved = file;
                    savedDetails = details;
                    done ({});
                });
    };

    juce::TextEditor* name = nullptr;
    juce::TextEditor* author = nullptr;
    juce::TextEditor* description = nullptr;
    juce::TextEditor* readOnlyDescription = nullptr;
    juce::ListBox* list = nullptr;
    juce::Button* favorite = nullptr;
    juce::TextButton* primary = nullptr;
    for (auto* child : browser->getChildren())
    {
        if (auto* field = dynamic_cast<juce::TextEditor*> (child))
        {
            if (field->getTitle() == "Project name") name = field;
            if (field->getTitle() == "Project author") author = field;
            if (field->getTitle() == "Project description")
                (field->isReadOnly() ? readOnlyDescription : description) = field;
        }
        if (auto* candidate = dynamic_cast<juce::ListBox*> (child)) list = candidate;
        if (auto* button = dynamic_cast<juce::Button*> (child); button && button->getTitle() == "Favorite project") favorite = button;
        if (auto* button = dynamic_cast<juce::TextButton*> (child); button && button->getButtonText() == "OPEN") primary = button;
    }
    REQUIRE (name != nullptr);
    REQUIRE (author != nullptr);
    REQUIRE (description != nullptr);
    REQUIRE (readOnlyDescription != nullptr);
    REQUIRE (list != nullptr);
    REQUIRE (favorite != nullptr);
    REQUIRE (primary != nullptr);

    load->onClick();
    CHECK (action == 1);
    REQUIRE (browser->isVisible());
    CHECK (browser->getTitle() == "Load Project");
   #if JUCE_MAC
    CHECK (list->getVerticalScrollBar().getSingleStepSize() == Catch::Approx (12));
   #else
    CHECK (list->getVerticalScrollBar().getSingleStepSize() == Catch::Approx (list->getRowHeight() / 2));
   #endif
    CHECK (list->getSelectedRow() == -1);
    for (auto* field : { name, author, description, readOnlyDescription })
        CHECK_FALSE (field->isVisible());
    CHECK_FALSE (favorite->isVisible());
    CHECK_FALSE (primary->isEnabled());
    list->selectRow (0);
    CHECK (primary->isEnabled());
    CHECK (favorite->isVisible());
   #if JUCE_MODAL_LOOPS_PERMITTED
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 2000.0;
    while (!readOnlyDescription->isVisible() && juce::Time::getMillisecondCounterHiRes() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    CHECK (readOnlyDescription->isVisible());
    CHECK (readOnlyDescription->getText() == "A sparse rhythm");
   #endif
    CHECK_FALSE (description->isVisible());
    capture ("project-load");
    const auto overlay = browser->createComponentSnapshot (browser->getLocalBounds());
    const int listTop = list->getY();
    const int previewSampleX = favorite->getX() - 32;
    CHECK (overlay.getPixelAt (previewSampleX, listTop + 2) == Palette::controls.app);
    CHECK (overlay.getPixelAt (previewSampleX, listTop - 2) != Palette::controls.app);
    if (viewport == 2)
    {
        CHECK (overlay.getPixelAt (0, 0).getAlpha() == 255);
        CHECK (overlay.getPixelAt (0, browser->getHeight() - 1).getAlpha() == 255);
    }
    else
    {
        const int top = viewport == 0 ? Layout::headerHeight : editor.layout.compactHeaderBottom();
        const int bottom = editor.getHeight() - (editor.layout.hasFooter() ? Layout::footerHeight : 0);
        CHECK (overlay.getPixelAt (0, top - 1).getAlpha() == 0);
        CHECK (overlay.getPixelAt (0, top).getAlpha() == 255);
        CHECK (overlay.getPixelAt (0, bottom - 1).getAlpha() == 255);
        if (bottom < overlay.getHeight())
            CHECK (overlay.getPixelAt (0, bottom).getAlpha() == 0);
    }
    browser->dismiss();

    header->onClick();
    CHECK (action == 5);
    REQUIRE (browser->isVisible());
    CHECK (browser->getTitle() == "Save Project");
    browser->dismiss();

    processor.setProjectFile (existing);
    header->onClick();
    CHECK (action == 5);
    REQUIRE (browser->isVisible());
    CHECK (browser->getTitle() == "Edit Project");
    CHECK (author->getText() == "ofsound");
    CHECK (list->isVisible() == (viewport == 0));
    if (viewport == 0)
        CHECK (name->getY() + 1 == list->getY());
    else
    {
        CHECK (description->getWidth() > browser->getWidth() * 3 / 4);
        CHECK (std::abs (description->getBounds().getCentreX() - browser->getWidth() / 2) <= 1);
        CHECK (name->getX() == description->getX());
        CHECK (favorite->getRight() == description->getRight());
    }
    CHECK (author->getY() == name->getY());
    CHECK (favorite->getX() > author->getRight());
    for (auto* field : { name, author, description })
    {
        CHECK (field->isVisible());
        CHECK (field->getHeight() >= 42);
    }
    CHECK_FALSE (readOnlyDescription->isVisible());
    if (!editor.layout.phoneTrackControls)
    {
        const int inspectorTop = juce::roundToInt (editor.layout.previewY());
        CHECK (primary->getBottom() > inspectorTop);
        CHECK (primary->getBottom() <= editor.getHeight() - (editor.layout.hasFooter() ? Layout::footerHeight : 0));
    }
    capture ("project-edit");
    CHECK_FALSE (list->isEnabled());
    CHECK (list->getAlpha() < 0.4f);
    if (viewport == 0)
        CHECK (browser->getComponentAt (list->getBounds().getCentre()) == browser);
    name->setText ("Updated title");
    primary->onClick();
    CHECK_FALSE (browser->isVisible());
    CHECK (saved == existing);
    CHECK (savedDetails.name == "Updated title");
    for (auto* child : editor.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*> (child); button && button->getButtonText().equalsIgnoreCase ("Save As"))
            button->onClick();
    REQUIRE (browser->isVisible());
    CHECK (browser->getTitle() == "Save Project");
    CHECK (list->isVisible());
    CHECK (list->isEnabled());
    CHECK (list->getAlpha() == 1.0f);
    capture ("project-save");
    name->setText ("Morning drive");
    author->setText (" Ben ");
    description->setText ("Updated notes");
    REQUIRE (favorite->isEnabled());
    favorite->onClick();
    const auto favoritePath = root.getChildFile ("Morning drive.kshproject");
    CHECK (favorite->getToggleState());
    CHECK (preferences->getValue ("favoriteProjectPaths").isEmpty());
    primary->onClick();
    CHECK_FALSE (browser->isVisible());
    CHECK (saved == favoritePath);
    CHECK (savedDetails.name == "Morning drive");
    CHECK (savedDetails.author == "Ben");
    CHECK (savedDetails.description == "Updated notes");
    editor.showProjectBrowser (root, {}, ProjectBrowser::Details { "New", {}, {} }, listing, {});
    CHECK (author->getText() == "Ben");
    author->setText ("Cancelled");
    browser->dismiss();
    editor.showProjectBrowser (root, {}, ProjectBrowser::Details { "New", {}, {} }, listing, {});
    CHECK (author->getText() == "Ben");
    browser->dismiss();
    editor.showProjectBrowser (root, existing, ProjectBrowser::Details { "Existing", "Other", {} }, listing, {});
    CHECK (author->getText() == "Other");
    browser->dismiss();
    CHECK (preferences->getValue ("favoriteProjectPaths").contains ("Morning drive.kshproject"));
}

TEST_CASE ("Track order preference reverses presentation without editing the project", "[native-ui][render][track-order]")
{
    PluginProcessor processor;
    for (int ch = 1; ch <= 8; ++ch)
        REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, ch, ch, 1, 100 }));
    NativeEditor editor (processor);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    juce::TextButton* toggle = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*> (child))
        {
            if (button->getTitle() == "Reverse track order") toggle = button;
        }
    REQUIRE (toggle != nullptr);
    CHECK_FALSE (toggle->isVisible());
    const bool originalOrder = editor.layout.reverseTracks;
    if (originalOrder)
        toggle->onClick();
    const auto before = processor.editorDocument();
    editor.controller.selected.set (0);
    toggle->onClick();
    CHECK (toggle->getToggleState());
    CHECK (editor.layout.cell ({ 0, 0 }).getY() > editor.layout.cell ({ 7, 0 }).getY());
    CHECK (processor.editorDocument() == before);
    CHECK (editor.controller.selected.test (0));
    CHECK_FALSE (editor.controller.canUndo());
    {
        NativeEditor reopened (processor);
        CHECK (reopened.layout.reverseTracks);
    }
    const auto image = editor.createComponentSnapshot (editor.getLocalBounds());
    toggle->onClick();
    CHECK_FALSE (toggle->getToggleState());
    if (originalOrder)
        toggle->onClick();
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        auto stream = juce::File (directory).getChildFile ("reverse-tracks.png").createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (image, *stream));
    }
}

TEST_CASE ("Footer hints fit, skip obvious controls and resolve nested children", "[native-ui][render]")
{
    PluginProcessor processor;
    juce::TemporaryFile settings (".settings");
    auto preferences = std::make_shared<juce::PropertiesFile> (settings.getFile(), juce::PropertiesFile::Options {});
    preferences->setValue ("footerTooltips", true);
    NativeEditor editor (processor, preferences);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    FooterHelp* help = nullptr;
    juce::TextButton* select = nullptr;
    juce::TextButton* rate = nullptr;
    PreviewPanel* inspector = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (auto* candidate = dynamic_cast<FooterHelp*> (child)) help = candidate;
        if (auto* panel = dynamic_cast<PreviewPanel*> (child); panel != nullptr && panel->isVisible()) inspector = panel;
        if (auto* button = dynamic_cast<juce::TextButton*> (child))
        {
            if (button->getProperties().contains ("selectMode")) select = button;
            if (button->getTitle() == "Pattern rate") rate = button;
        }
    }
    REQUIRE (help != nullptr);
    REQUIRE (select != nullptr);
    REQUIRE (rate != nullptr);
    REQUIRE (inspector != nullptr);
    CHECK (help->getFont().getHeight() > font (14).getHeight());
    help->setHelpEnabled (true);
    std::function<void (juce::Component&)> audit = [&] (juce::Component& component)
    {
        if (auto* client = dynamic_cast<juce::TooltipClient*> (&component); client && client->getTooltip().isNotEmpty())
        {
            INFO (component.getTitle().toStdString());
            help->showHelpFor (&component);
            CHECK (help->getText() == (inspector->isParentOf (&component) && !component.isEnabled() ? juce::String() : client->getTooltip()));
            juce::TextLayout textLayout;
            juce::AttributedString text (client->getTooltip());
            text.setFont (help->getFont());
            textLayout.createLayout (text, static_cast<float> (help->getWidth()));
            CHECK (textLayout.getHeight() <= static_cast<float> (help->getHeight()));
        }
        for (auto* child : component.getChildren()) audit (*child);
    };
    audit (editor);
    ValueControl* velocity = nullptr;
    for (auto* child : inspector->getChildren())
        if (auto* control = dynamic_cast<ValueControl*> (child); control != nullptr && control->caption == "Velocity")
            velocity = control;
    REQUIRE (velocity != nullptr);
    REQUIRE_FALSE (velocity->isEnabled());
    help->showHelpFor (select);
    REQUIRE (help->getText().isNotEmpty());
    help->showHelpFor (velocity);
    CHECK (help->getText().isEmpty());
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90 }));
    editor.controller.refresh();
    editor.controller.selected.set (0);
    editor.controller.notify();
    REQUIRE (velocity->isEnabled());
    help->showHelpFor (velocity);
    CHECK (help->getText() == velocity->getTooltip());
    help->showHelpFor (rate);
    CHECK (help->getText().isEmpty());
    REQUIRE (select->getTooltip().isNotEmpty());
    juce::Component nested;
    select->addAndMakeVisible (nested);
    const auto now = juce::Time::getCurrentTime();
    help->mouseMove (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { 2, 2 }, {}, 1, 0, 0, 0, 0,
        &nested, &nested, now, { 2, 2 }, now, 0, false));
    CHECK (help->getText() == select->getTooltip());
    select->setEnabled (false);
    help->showHelpFor (&nested);
    CHECK (help->getText() == select->getTooltip());
    select->setEnabled (true);
    help->setHelpEnabled (false);
    help->showHelpFor (select);
    CHECK (help->getText().isEmpty());
    help->setHelpEnabled (true);
    help->showHelpFor (select);
    CHECK (help->getText() == select->getTooltip());
    help->showHelpFor (nullptr);
    CHECK (help->getText().isEmpty());
    help->showHelpFor (&editor);
    CHECK (help->getText().isEmpty());
    juce::TextButton unrelated;
    unrelated.setTooltip ("Another editor's help");
    help->showHelpFor (&unrelated);
    CHECK (help->getText().isEmpty());
    help->showHelpFor (select);
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        auto stream = juce::File (directory).getChildFile ("footer-help.png").createOutputStream();
        REQUIRE (stream != nullptr);
        stream->setPosition (0);
        REQUIRE (stream->truncate().wasOk());
        const auto footer = editor.getLocalBounds().removeFromBottom (Layout::footerHeight);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (footer, true, 2), *stream));
    }
    editor.layout.touchTracks = true;
    editor.sync();
    CHECK_FALSE (help->isHelpEnabled());
    CHECK_FALSE (help->isVisible());
    help->showHelpFor (select);
    CHECK (help->getText().isEmpty());
    CHECK (preferences->getBoolValue ("footerTooltips"));
    editor.layout.touchTracks = false;
    editor.sync();
    CHECK (help->isHelpEnabled());
}

TEST_CASE ("Keyboard modifier toggle gates Shift and Option without disabling explicit modes", "[native-ui]")
{
    PluginProcessor processor;
    EditorController controller (processor);
    PatternGrid grid (controller);
    const juce::ModifierKeys shift (juce::ModifierKeys::shiftModifier);
    const juce::ModifierKeys option (juce::ModifierKeys::altModifier);
    CHECK (controller.useSelectionModifier (shift));
    grid.modifierKeysChanged (option);
    CHECK (grid.displayLayer() == Layer::chance);
    controller.selected.set (0);
    CHECK_FALSE (grid.isCopyMode());
    CHECK (grid.displayLayer() == Layer::chance);
    grid.modifierKeysChanged (shift);
    CHECK (grid.isCopyMode());

    controller.keyboardModifiersEnabled = false;
    CHECK_FALSE (controller.useSelectionModifier (shift));
    CHECK_FALSE (grid.isCopyMode());
    controller.selected.reset();
    CHECK (grid.displayLayer() == Layer::velocity);
    controller.selectLatched = true;
    CHECK (controller.useSelectionModifier ({}));
    controller.selectLatched = false;
    controller.beginSelect();
    CHECK (controller.useSelectionModifier ({}));
    controller.cancelSelect();
    controller.selected.set (0);
    grid.copySelection = true;
    CHECK (grid.isCopyMode());
    grid.copySelection = false;

    controller.keyboardModifiersEnabled = true;
    CHECK (controller.useSelectionModifier (shift));
    CHECK (grid.isCopyMode());
}

TEST_CASE ("Layer segments keep one active highlight across Select and Option transitions", "[native-ui][render]")
{
    PluginProcessor processor;
    NativeEditor editor (processor);
    const bool compact = GENERATE (false, true);
    if (compact)
    {
        editor.setCompactViewport (true, 814, 409);
        editor.setSize (814, 409);
    }
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    juce::TextButton* velocity = nullptr;
    juce::TextButton* chance = nullptr;
    juce::TextButton* select = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*> (child))
        {
            if (button->getProperties().contains ("layerSegment"))
                (static_cast<int> (button->getProperties()["layerSegment"]) == 0 ? velocity : chance) = button;
            if (button->getProperties().contains ("selectMode")) select = button;
        }
    REQUIRE (velocity != nullptr);
    REQUIRE (chance != nullptr);
    REQUIRE (select != nullptr);
    const auto checkActive = [&] (juce::TextButton* active)
    {
        for (auto* button : { velocity, chance, select })
            CHECK (button->getToggleState() == (button == active));
    };
    checkActive (velocity);
    chance->onClick();
    checkActive (chance);
    select->onClick();
    checkActive (select);
    select->onClick();
    checkActive (chance);
    editor.modifierKeysChanged (juce::ModifierKeys (juce::ModifierKeys::shiftModifier));
    checkActive (compact ? chance : select);
    editor.modifierKeysChanged ({});
    checkActive (chance);
    select->onClick();
    editor.controller.selected.set (0);
    editor.controller.selected.set (3);
    const auto selectedCell = editor.controller.cell ({ 0, 0 });
    velocity->onClick();
    CHECK_FALSE (editor.controller.selectLatched);
    CHECK (editor.controller.selected.none());
    CHECK (editor.controller.cell ({ 0, 0 }) == selectedCell);
    checkActive (velocity);
    // A selected step keeps Select lit after the modifier is released.
    editor.controller.selected.set (0);
    editor.controller.notify();
    checkActive (select);
    chance->onClick();
    CHECK (editor.controller.selected.none());
    CHECK (editor.controller.cell ({ 0, 0 }) == selectedCell);
    checkActive (chance);
    velocity->onClick();
    checkActive (velocity);
    editor.modifierKeysChanged (juce::ModifierKeys (juce::ModifierKeys::altModifier));
    checkActive (compact ? velocity : chance);
    editor.modifierKeysChanged ({});
    checkActive (velocity);

    // Reproduce the screenshot: layer control keeps focus while Select is active.
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    editor.setVisible (true);
    velocity->grabKeyboardFocus();
    select->onClick();
    checkActive (select);
    const auto image = velocity->createComponentSnapshot (velocity->getLocalBounds());
    CHECK (image.getPixelAt (velocity->getWidth() / 2, 0) != Palette::accent);
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        const auto bounds = velocity->getBounds().getUnion (chance->getBounds()).getUnion (select->getBounds()).expanded (2);
        for (auto* active : { select, velocity, chance })
        {
            if (active != select)
                active->onClick();
            checkActive (active);
            auto stream = juce::File (directory).getChildFile ((compact ? "compact-layer-" : "desktop-layer-") + active->getButtonText().toLowerCase() + ".png").createOutputStream();
            REQUIRE (stream != nullptr);
            stream->setPosition (0);
            REQUIRE (stream->truncate().wasOk());
            REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (bounds, true, 3), *stream));
        }
    }
}

TEST_CASE ("Select modifier supports tap latch momentary use and physical Shift feedback", "[native-ui]")
{
    PluginProcessor processor;
    NativeEditor editor (processor);
    GestureButton* select = nullptr;
    auto* grid = findPatternGrid (editor);
    for (auto* child : editor.getChildren())
    {
        if (auto* button = dynamic_cast<GestureButton*> (child); button && button->getProperties().contains ("selectMode"))
            select = button;
    }
    REQUIRE (select != nullptr);
    REQUIRE (grid != nullptr);
    auto event = [] (juce::Component& component, juce::Point<float> point, int duration = 0)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), point, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 1, 0, 0, 0, 0,
                                &component, &component, now, point, now - juce::RelativeTime::milliseconds (duration), 1, false);
    };
    auto press = [&] { select->mouseDown (event (*select, { 10, 10 })); };
    auto release = [&] (int duration = 0) { select->mouseUp (event (*select, { 10, 10 }, duration)); };

    SECTION ("Tap latches and toggles off without changing the editing layer")
    {
        editor.controller.layer = Layer::chance;
        press();
        CHECK (select->getToggleState());
        release();
        CHECK (editor.controller.selectLatched);
        CHECK (editor.controller.layer == Layer::chance);
        press();
        release();
        CHECK_FALSE (editor.controller.shiftDown ({}));
    }
    SECTION ("Holding without another action is momentary")
    {
        press();
        CHECK (editor.controller.shiftDown ({}));
        release (400);
        CHECK_FALSE (editor.controller.shiftDown ({}));
        CHECK_FALSE (select->getToggleState());
    }
    SECTION ("Using a second touch makes even a short press momentary")
    {
        editor.controller.selected.set (1);
        press();
        const auto point = grid->layout.cell ({ 0, 0 }).getCentre();
        grid->mouseDown (event (*grid, point));
        grid->mouseUp (event (*grid, point));
        CHECK (editor.controller.selected.none());
        CHECK_FALSE (editor.controller.cell ({ 0, 0 }).enabled);
        release (100);
        CHECK_FALSE (editor.controller.shiftDown ({}));
    }
    SECTION ("Physical Shift lights Select and a solo tap exits latched Select")
    {
        editor.modifierKeysChanged (juce::ModifierKeys (juce::ModifierKeys::shiftModifier));
        CHECK (select->getToggleState());
        editor.modifierKeysChanged ({});
        CHECK_FALSE (select->getToggleState());
        press();
        release();
        editor.controller.layer = Layer::chance;
        editor.controller.selected.set (0);
        editor.modifierKeysChanged (juce::ModifierKeys (juce::ModifierKeys::shiftModifier));
        editor.modifierKeysChanged (juce::ModifierKeys (juce::ModifierKeys::shiftModifier | juce::ModifierKeys::leftButtonModifier));
        editor.modifierKeysChanged ({});
        CHECK (select->getToggleState());
        editor.modifierKeysChanged (juce::ModifierKeys (juce::ModifierKeys::shiftModifier));
        editor.modifierKeysChanged ({});
        CHECK (editor.controller.selected.none());
        CHECK_FALSE (select->getToggleState());
        CHECK_FALSE (editor.controller.shiftDown ({}));
        CHECK (editor.controller.layer == Layer::velocity);
    }
    SECTION ("Releasing outside cancels a tap")
    {
        press();
        select->mouseUp (event (*select, { -10, -10 }));
        CHECK_FALSE (editor.controller.shiftDown ({}));
    }
    SECTION ("Latched Select toggles cells and drags a marquee without painting")
    {
        press();
        release();
        const auto first = grid->layout.cell ({ 0, 0 }).getCentre();
        const auto last = grid->layout.cell ({ 0, 2 }).getCentre().translated (0, 10);
        grid->mouseDown (event (*grid, first));
        grid->mouseDrag (event (*grid, last));
        grid->mouseUp (event (*grid, last));
        CHECK (editor.controller.selected.count() == 3);
        grid->mouseDown (event (*grid, first));
        grid->mouseUp (event (*grid, first));
        CHECK (editor.controller.selected.none());
        CHECK_FALSE (editor.controller.cell ({ 0, 0 }).enabled);
        CHECK_FALSE (editor.controller.cell ({ 0, 2 }).enabled);
    }
    SECTION ("A straight first marquee movement keeps its starting step selected")
    {
        const bool horizontal = GENERATE (false, true);
        const Location start { 2, 3 };
        const Location end = horizontal ? Location { 2, 5 } : Location { 4, 3 };
        REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, start.channel + 1, start.step + 1, 1, 90 }));
        editor.controller.refresh();
        press();
        release();

        const auto first = grid->layout.cell (start).getCentre();
        const auto last = grid->layout.cell (end).getCentre();
        grid->mouseDown (event (*grid, first));
        REQUIRE (editor.controller.selected.test (static_cast<size_t> (start.key())));
        grid->mouseDrag (event (*grid, last));
        CHECK (editor.controller.selected.test (static_cast<size_t> (start.key())));
        CHECK (editor.controller.selected.test (static_cast<size_t> (end.key())));
        CHECK (editor.controller.selected.count() == 3);
        grid->mouseUp (event (*grid, last));
        CHECK (editor.controller.selected.count() == 3);
    }
    SECTION ("Pattern switching does not borrow Shift from Select mode")
    {
        const bool latched = GENERATE (false, true);
        press();
        if (latched)
            release();
        for (auto* child : editor.getChildren())
            if (auto* button = dynamic_cast<juce::TextButton*> (child); button && button->getButtonText() == "2")
                button->onClick();
        CHECK (editor.controller.source() == 1);
        CHECK (editor.controller.copySource == -1);
        if (!latched)
            release (100);
        CHECK (editor.controller.shiftDown ({}) == latched);
    }
    SECTION ("Only holding power solos a channel, and tapping power restores mutes")
    {
        press();
        GestureButton* mute = nullptr;
        for (auto* child : grid->getChildren())
            if (auto* button = dynamic_cast<GestureButton*> (child); button && button->getTitle() == "power channel 1")
                mute = button;
        REQUIRE (mute != nullptr);
        const auto point = mute->getLocalBounds().toFloat().getCentre();
        mute->mouseDown (event (*mute, point));
        mute->mouseUp (event (*mute, point));
        CHECK (editor.controller.soloedChannels().none());
        const auto originalMutes = editor.controller.state.playback.sourceChannelMutes[0];
        mute->mouseDown (event (*mute, point));
        mute->mouseUp (event (*mute, point, 500));
        CHECK (editor.controller.soloedChannels().count() == 1);
        CHECK (editor.controller.soloedChannels().test (0));
        const auto& mutes = editor.controller.state.playback.sourceChannelMutes[0];
        CHECK_FALSE (mutes[0]);
        CHECK (mutes[1]);
        mute->mouseDown (event (*mute, point));
        mute->mouseUp (event (*mute, point));
        CHECK (editor.controller.soloedChannels().none());
        CHECK (mutes == originalMutes);
        release (500);
        CHECK_FALSE (editor.controller.shiftDown ({}));
    }
    SECTION ("Track power follows a held swipe across skipped tracks and reversals")
    {
        const bool startMuted = GENERATE (false, true);
        constexpr int leftButton = juce::ModifierKeys::leftButtonModifier;
        const auto swipeEvent = [] (juce::Component& component, juce::Point<float> position, juce::Point<float> origin, int mods)
        {
            const auto now = juce::Time::getCurrentTime();
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), position, juce::ModifierKeys (mods), 1, 0, 0, 0, 0,
                                    &component, &component, now, origin, now, 1, position != origin);
        };
        const auto muteFor = [&] (int channel) -> GestureButton&
        {
            for (auto* child : grid->getChildren())
                if (auto* button = dynamic_cast<GestureButton*> (child); button && button->getTitle() == "power channel " + juce::String (channel + 1))
                    return *button;
            FAIL ("Missing track power button");
            std::terminate();
        };
        auto& startButton = muteFor (2);
        const auto centre = startButton.getLocalBounds().toFloat().getCentre();
        const auto bottom = startButton.getLocalPoint (&muteFor (5), centre);
        const auto top = startButton.getLocalPoint (&muteFor (0), centre);
        const auto nearTop = startButton.getLocalPoint (&muteFor (1), centre);
        const bool targetMute = !startMuted;
        REQUIRE (processor.dispatchUiEngineCommand ("source_channel_mute", { 1, 3, startMuted }));
        REQUIRE (processor.dispatchUiEngineCommand ("source_channel_mute", { 1, 4, targetMute }));
        REQUIRE (processor.dispatchUiEngineCommand ("source_channel_mute", { 1, 5, startMuted }));
        editor.controller.refresh();
        const auto initialMutes = editor.controller.state.playback.sourceChannelMutes[0];
        startButton.mouseDown (swipeEvent (startButton, centre, centre, leftButton));
        startButton.mouseDrag (swipeEvent (startButton, bottom, centre, leftButton));
        const auto& mutes = editor.controller.state.playback.sourceChannelMutes[0];
        for (size_t channel : { 2u, 3u, 4u, 5u })
            CHECK (mutes[channel] == targetMute);
        CHECK (mutes[0] == initialMutes[0]);
        startButton.mouseDrag (swipeEvent (startButton, centre, centre, leftButton));
        CHECK (mutes[2] == targetMute);
        for (size_t channel : { 3u, 4u, 5u })
            CHECK (mutes[channel] == initialMutes[channel]);
        startButton.mouseDrag (swipeEvent (startButton, top, centre, leftButton));
        CHECK (mutes[0] == targetMute);
        CHECK (mutes[1] == targetMute);
        startButton.mouseUp (swipeEvent (startButton, nearTop, centre, 0));
        CHECK (mutes[0] == initialMutes[0]);
        CHECK (mutes[1] == targetMute);
        CHECK (mutes[2] == targetMute);
        editor.controller.undo();
        CHECK (mutes == initialMutes);

        constexpr int shiftClick = leftButton | juce::ModifierKeys::shiftModifier;
        for (int track : { 2, 5 })
        {
            auto& button = muteFor (track);
            button.mouseDown (swipeEvent (button, centre, centre, shiftClick));
            button.mouseUp (swipeEvent (button, centre, centre, 0));
        }
        const auto solo = editor.controller.soloedChannels();
        CHECK (solo.count() == 2);
        CHECK (solo.test (2));
        CHECK (solo.test (5));
        startButton.mouseDown (swipeEvent (startButton, centre, centre, shiftClick));
        CHECK_FALSE (editor.controller.soloedChannels()[2]);
        startButton.mouseDrag (swipeEvent (startButton, bottom, centre, shiftClick));
        CHECK (editor.controller.soloedChannels().to_ulong() == 24);
        startButton.mouseDrag (swipeEvent (startButton, nearTop, centre, shiftClick));
        CHECK (editor.controller.soloedChannels().to_ulong() == 34);
        startButton.mouseUp (swipeEvent (startButton, nearTop, centre, 0));
        editor.controller.undo();
        CHECK (editor.controller.soloedChannels() == solo);
        CHECK (editor.controller.exitSolo());
        CHECK (mutes == initialMutes);
    }
}

TEST_CASE ("Native batch edits are atomic and reject stale cells", "[native-ui]")
{
    PluginProcessor processor;
    auto state = processor.nativeUiState();
    Cell active;
    active.enabled = true;
    std::vector<PluginProcessor::CellEdit> edits { { 0, 0, 0, {}, active }, { 0, 1, 4, {}, active } };
    REQUIRE (processor.applyNativeCellEdits (edits, state.documentEpoch));
    auto after = processor.nativeUiState();
    CHECK (after.playback.sources[0][0][0].enabled);
    CHECK (after.playback.sources[0][1][4].enabled);
    CHECK (after.revision > state.revision);
    edits[0] = { 0, 2, 0, {}, active };
    REQUIRE_FALSE (processor.applyNativeCellEdits (edits, state.documentEpoch));
    CHECK_FALSE (processor.nativeUiState().playback.sources[0][2][0].enabled);
    processor.resetProject();
    REQUIRE_FALSE (processor.applyNativeCellEdits ({ { 0, 0, 0, {}, active } }, state.documentEpoch));
}

TEST_CASE ("Native gestures undo once and preserve unrelated recorded cells", "[native-ui]")
{
    PluginProcessor processor;
    EditorController editor (processor);
    editor.begin ("Paint");
    for (int s : { 0, 4, 8, 12 })
    {
        Cell c;
        c.enabled = true;
        editor.editCell ({ 0, s }, c);
    }
    editor.flush();
    Cell extra;
    extra.enabled = true;
    extra.velocity = 72;
    REQUIRE (processor.applyNativeCellEdits ({ { 0, 3, 1, {}, extra } }, editor.state.documentEpoch));
    editor.commit();
    REQUIRE (editor.canUndo());
    editor.undo();
    CHECK_FALSE (editor.cell ({ 0, 0 }).enabled);
    CHECK_FALSE (editor.cell ({ 0, 12 }).enabled);
    CHECK (editor.cell ({ 3, 1 }).velocity == 72);
    CHECK (editor.cell ({ 3, 1 }).enabled);
    CHECK_FALSE (editor.canUndo());
    editor.redo();
    CHECK (editor.cell ({ 0, 4 }).enabled);
    CHECK (editor.cell ({ 3, 1 }).enabled);
}

TEST_CASE ("Undo redo shortcuts use keyboard Shift independently of Select mode", "[native-ui]")
{
    const bool standalone = GENERATE (false, true);
    const bool selectLatched = GENERATE (false, true);
    const bool selectHeld = GENERATE (false, true);
    // macOS sends Command shortcuts with a key code but no text character.
    const bool textCharacterPresent = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (standalone ? juce::AudioProcessor::wrapperType_Standalone : juce::AudioProcessor::wrapperType_Undefined);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    auto& controller = editor.controller;
    auto cell = controller.cell ({ 0, 0 });
    const bool original = cell.enabled;
    cell.enabled = !original;
    controller.begin ("Toggle cell");
    controller.editCell ({ 0, 0 }, cell);
    controller.commit();
    REQUIRE (controller.canUndo());
    controller.selectLatched = selectLatched;
    controller.selectHeld = selectHeld;

    CHECK (editor.keyPressed (juce::KeyPress ('Z', juce::ModifierKeys::commandModifier, textCharacterPresent ? 'z' : 0)));
    CHECK (controller.cell ({ 0, 0 }).enabled == original);
    CHECK (controller.canRedo());
    CHECK_FALSE (controller.canUndo());

    CHECK (editor.keyPressed (juce::KeyPress ('Z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, textCharacterPresent ? 'Z' : 0)));
    CHECK (controller.cell ({ 0, 0 }).enabled == !original);
    CHECK (controller.canUndo());
    CHECK_FALSE (controller.canRedo());
    CHECK (controller.selectLatched == selectLatched);
    CHECK (controller.selectHeld == selectHeld);
    CHECK_FALSE (controller.selectUsed);
}

TEST_CASE ("Native cancelled gesture restores only its own fields", "[native-ui]")
{
    PluginProcessor processor;
    EditorController editor (processor);
    editor.begin ("Draw");
    Cell c;
    c.enabled = true;
    editor.editCell ({ 0, 0 }, c);
    editor.flush();
    REQUIRE (processor.dispatchUiEngineCommand ("channel_note", { 2, 60 }));
    editor.cancel();
    CHECK_FALSE (editor.cell ({ 0, 0 }).enabled);
    CHECK (editor.state.playback.channels[1].note == 60);
    CHECK_FALSE (editor.canUndo());
}

TEST_CASE ("Native draft yields to recording and document restoration", "[native-ui]")
{
    PluginProcessor processor;
    EditorController editor (processor);
    editor.begin ("Draw");
    Cell draft;
    draft.enabled = true;
    draft.velocity = 33;
    editor.editCell ({ 0, 0 }, draft);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 119, 100, 1, 1, 1 }));
    editor.flush();
    CHECK (editor.cell ({ 0, 0 }).velocity == 119);
    CHECK_FALSE (editor.editing());
    editor.begin ("Draft after recording");
    editor.editCell ({ 0, 1 }, draft);
    processor.resetProject();
    editor.poll();
    CHECK_FALSE (editor.cell ({ 0, 1 }).enabled);
    CHECK_FALSE (editor.canUndo());
}

TEST_CASE ("Native move and copy preserve wrapped stencil and overlap", "[native-ui]")
{
    PluginProcessor processor;
    EditorController editor (processor);
    editor.begin ("Setup");
    Cell a;
    a.enabled = true;
    a.velocity = 87;
    Cell b = a;
    b.velocity = 42;
    editor.editCell ({ 0, 14 }, a);
    editor.editCell ({ 0, 15 }, b);
    editor.commit();
    editor.selected.set (14);
    editor.selected.set (15);
    editor.begin ("Move");
    editor.moveSelection ({ 0, 14 }, { 7, 15 }, false);
    editor.commit();
    CHECK_FALSE (editor.cell ({ 0, 14 }).enabled);
    CHECK (editor.cell ({ 7, 15 }).velocity == 87);
    CHECK (editor.cell ({ 7, 0 }).velocity == 42);
    editor.undo();
    CHECK (editor.cell ({ 0, 14 }).velocity == 87);
    editor.selected.reset();
    editor.selected.set (14);
    editor.selected.set (15);
    editor.begin ("Copy");
    editor.moveSelection ({ 0, 14 }, { 0, 15 }, true);
    editor.commit();
    CHECK (editor.cell ({ 0, 14 }).velocity == 87);
    CHECK (editor.cell ({ 0, 15 }).velocity == 87);
    CHECK (editor.cell ({ 0, 0 }).velocity == 42);
}

TEST_CASE ("Native layout and gesture constants match reference", "[native-ui]")
{
    CHECK (dragOffset (4, 2) == 0);
    CHECK (dragOffset (5, 2) == 1);
    CHECK (dragOffset (-5, 2) == -1);
    CHECK (jsRound (-0.5) == 0);
    CHECK (jsRound (0.5) == 1);
    for (int steps : { 1, 16, 32 })
    {
        Layout layout;
        layout.steps = steps;
        for (int ch = 0; ch < 8; ++ch)
            for (int s = 0; s < steps; ++s)
            {
                const Location p { ch, s };
                CHECK (layout.at (layout.cell (p).getCentre()) == p);
                CHECK (layout.cell (p).getRight() < layout.width());
            }
    }
    Cell c;
    c.velocity = 120;
    c.cycle = 64;
    c.cycleMask = 7;
    CHECK (withValue (c, Layer::velocity, 140).velocity == 127);
    CHECK (withValue (c, Layer::chance, -10).probability == 0);
    CHECK (withValue (c, Layer::chance, 2).cycleMask == c.cycleMask);
}

TEST_CASE ("Select mode preserves cell data in both layers", "[native-ui][render]")
{
    PluginProcessor processor;
    EditorController controller (processor);
    controller.layer = GENERATE (Layer::velocity, Layer::chance);
    const int mode = GENERATE (0, 1, 2);
    controller.selectLatched = mode == 0;
    controller.selectHeld = mode == 1;
    PatternGrid grid (controller);
    grid.layout.compact = GENERATE (false, true);
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    grid.modifierKeysChanged (juce::ModifierKeys (mode == 2 ? juce::ModifierKeys::shiftModifier : 0));
    const auto render = [&] (bool alternate)
    {
        REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1,
            alternate ? 127 : 30, alternate ? 100 : 25, alternate ? 8 : 2, alternate ? 85 : 1, alternate ? 4 : 1 }));
        controller.refresh();
        grid.sync();
        return grid.createComponentSnapshot (grid.layout.cell ({ 0, 0 }).getSmallestIntegerContainer());
    };
    const auto equalPixels = [] (const juce::Image& a, const juce::Image& b)
    {
        for (int y = 0; y < a.getHeight(); ++y)
            for (int x = 0; x < a.getWidth(); ++x)
                if (a.getPixelAt (x, y) != b.getPixelAt (x, y))
                    return false;
        return true;
    };
    const auto first = render (false);
    CHECK_FALSE (equalPixels (first, render (true)));
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (mode == 0 && directory.isNotEmpty())
    {
        auto stream = juce::File (directory).getChildFile ("select-cell-" + juce::String (grid.layout.compact ? "compact-" : "desktop-") + juce::String (static_cast<int> (controller.layer)) + ".png").createOutputStream();
        REQUIRE (stream != nullptr);
        stream->setPosition (0);
        REQUIRE (stream->truncate().wasOk());
        REQUIRE (juce::PNGImageFormat().writeImageToStream (grid.createComponentSnapshot (grid.layout.cell ({ 0, 0 }).getSmallestIntegerContainer(), true, 4), *stream));
    }
    controller.selectLatched = controller.selectHeld = false;
    grid.modifierKeysChanged ({});
    const auto detailed = render (false);
    CHECK (equalPixels (first, detailed));
    CHECK_FALSE (equalPixels (detailed, render (true)));
}

TEST_CASE ("A playing note lights the area just outside its step", "[native-ui][render][playback-glow]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 2, 1, 100 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.layout.compact = GENERATE (false, true);
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();
    const auto body = grid.layout.cellArtwork (grid.layout.cell ({ 0, 1 }));
    const auto sample = juce::Rectangle<int> (juce::roundToInt (body.getCentreX()), static_cast<int> (std::floor (body.getY() - 2.0f)), 1, 1);
    const auto pixel = [&] { return grid.createComponentSnapshot (sample).getPixelAt (0, 0); };
    const auto resting = pixel();
    auto& flash = controller.sourceFlashes[0][1];
    flash = juce::Time::getMillisecondCounterHiRes() + 2.0 * EditorController::sourceFlashDurationMs;
    CHECK (pixel().getPerceivedBrightness() > resting.getPerceivedBrightness());
    flash = 0.0;
    CHECK (pixel() == resting);
}

TEST_CASE ("Native editor constructs renders and tears down without a browser", "[native-ui][render]")
{
    PluginProcessor processor;
    processor.setProjectMetadata ("Untitled Project", "", "2026-10-14T12:00:00Z", "2026-10-14T23:15:00Z");
    for (int ch = 0; ch < 4; ++ch)
        for (int s = 0; s < 16; ++s)
            if ((s + ch) % (ch + 2) == 0)
                REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, ch + 1, s + 1, 1, 100 - s, 100, 1, 1, 1 }));
    for (int iteration = 0; iteration < 3; ++iteration)
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
        REQUIRE (editor->getWidth() > 600);
        auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        REQUIRE (image.isValid());
        const auto headerLeft = image.getPixelAt (2, 2);
        const auto headerRight = image.getPixelAt (image.getWidth() - 3, 2);
        CHECK (headerLeft.getPerceivedBrightness() > headerRight.getPerceivedBrightness());
        CHECK (image.getPixelAt (2, image.getHeight() - 2).isOpaque());
        const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
        if (iteration == 0 && directory.isNotEmpty())
        {
            juce::File root (directory);
            REQUIRE (root.createDirectory().wasOk());
            auto stream = root.getChildFile ("native-16.png").createOutputStream();
            REQUIRE (stream != nullptr);
            REQUIRE (juce::PNGImageFormat().writeImageToStream (image, *stream));
        }
    }
}

namespace
{
    juce::MouseEvent gridEvent (juce::Component& grid, juce::Point<float> position, juce::Point<float> origin, int modifiers, bool dragged = false, int clicks = 1)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), position, juce::ModifierKeys (modifiers), 1, 0, 0, 0, 0, &grid, &grid, now, origin, now, clicks, dragged };
    }
}

TEST_CASE ("Selection zoom fits the live grid and edits one roll hit at a time", "[native-ui][selection-zoom]")
{
    const bool compact = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, 32 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 2, 16, 1, 80, 60, 1, 1, 3 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 2, 15, 1, 80, 70 }));
    juce::TemporaryFile settingsFile (".settings");
    auto preferences = std::make_shared<juce::PropertiesFile> (settingsFile.getFile(), juce::PropertiesFile::Options {});
    preferences->setValue ("iphoneVisibleTracks", 8);
    NativeEditor editor (processor, preferences);
    if (compact)
        editor.setCompactViewport (true, 814, 390);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    auto* grid = findPatternGrid (editor);
    auto* zoom = dynamic_cast<juce::TextButton*> (editor.findChildWithID ("zoomToSelection"));
    REQUIRE (grid != nullptr);
    REQUIRE (zoom != nullptr);
    CHECK (zoom->isVisible());
    CHECK_FALSE (zoom->isEnabled());
    const Location roll { 1, 15 };
    auto& viewport = *grid->getParentComponent();
    const auto originalView = editor.layout;
    const auto originalCell = viewport.getLocalArea (grid, grid->cellBounds (roll));
    CAPTURE (compact);
    const auto waitForAnimation = [grid]
    {
        // The viewport restores input after applying the final transform. On a
        // busy runner the last timer callback can arrive well after its due time.
        const auto acceptsClicks = [grid]
        {
            bool self = false, children = false;
            grid->getInterceptsMouseClicks (self, children);
            return self && children;
        };
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 3000.0;
        while (!acceptsClicks() && juce::Time::getMillisecondCounterHiRes() < deadline)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        REQUIRE (acceptsClicks());
    };

    editor.controller.selectLatched = true;
    editor.controller.selected.set (static_cast<size_t> (roll.key()));
    const auto selection = editor.controller.selected;
    editor.sync();
    REQUIRE (zoom->isEnabled());
    zoom->onClick();
    REQUIRE (zoom->getToggleState());
    CHECK (editor.controller.selectLatched);
    waitForAnimation();
    juce::TextButton* velocity = nullptr;
    for (auto* child : editor.getChildren())
        if (child->getTitle() == "Velocity editing layer")
            velocity = dynamic_cast<juce::TextButton*> (child);
    REQUIRE (velocity != nullptr);
    CHECK_FALSE (velocity->getToggleState());
    velocity->onClick();
    CHECK (velocity->getToggleState());
    CHECK_FALSE (editor.controller.selectLatched);
    CHECK (editor.controller.selected == selection);
    const auto largerCell = viewport.getLocalArea (grid, grid->cellBounds (roll));
    const auto available = viewport.getLocalBounds().toFloat().reduced (12.0f);
    const auto context = viewport.getLocalArea (grid, grid->cellBounds (roll).expanded (grid->layout.cellWidth(), grid->layout.trackHeight()));
    CHECK (available.expanded (0.1f).contains (context));
    CHECK (largerCell.getCentreX() == Catch::Approx (available.getCentreX()));
    CHECK (largerCell.getCentreY() == Catch::Approx (available.getCentreY()));
    CHECK (grid->layout.stepVisible (roll.step + 1));
    CHECK (grid->layout.stepVisible (roll.step + 2));
    CHECK (largerCell.getWidth() / originalCell.getWidth() == Catch::Approx (largerCell.getHeight() / originalCell.getHeight()));
    CHECK (juce::jmax (context.getWidth() / available.getWidth(), context.getHeight() / available.getHeight()) == Catch::Approx (0.9f));

    constexpr int leftButton = juce::ModifierKeys::leftButtonModifier;
    const auto face = grid->layout.cellArtwork (grid->cellBounds (roll));
    const auto divider = face.getPosition().translated (face.getWidth() / 3.0f, 3.0f);
    const auto nextDivider = divider.translated (face.getWidth() / 3.0f, 8.0f);
    const auto originalRoll = editor.controller.cell (roll);
    grid->mouseDown (gridEvent (*grid, divider, divider, leftButton));
    grid->mouseDrag (gridEvent (*grid, nextDivider, divider, leftButton, true));
    grid->mouseUp (gridEvent (*grid, nextDivider, divider, 0, true));
    CHECK (editor.controller.cell (roll).splitVelocity (0) == 80);
    CHECK (editor.controller.cell (roll).splitVelocity (1) > 80);
    CHECK (editor.controller.cell (roll).splitVelocity (2) == 80);
    CHECK (editor.controller.selected == selection);
    editor.controller.undo();
    CHECK (editor.controller.cell (roll) == originalRoll);

    for (int click = 1; click <= 2; ++click)
    {
        grid->mouseDown (gridEvent (*grid, divider, divider, leftButton, false, click));
        grid->mouseUp (gridEvent (*grid, divider, divider, 0, false, click));
        CHECK (editor.controller.selected == selection);
        CHECK (editor.controller.cell (roll) == originalRoll);
    }
    REQUIRE (editor.controller.editing());
    const auto drawing = grid->velocityDrawingBounds();
    REQUIRE_FALSE (drawing.isEmpty());
    const auto outsideDraw = drawing.getCentre().withY (drawing.getY() - 2);
    grid->mouseDown (gridEvent (*grid, outsideDraw, outsideDraw, leftButton));
    grid->mouseUp (gridEvent (*grid, outsideDraw, outsideDraw, 0));
    CHECK (viewport.getLocalArea (grid, grid->cellBounds (roll)) == largerCell);
    CHECK (editor.controller.selected == selection);
    CHECK_FALSE (editor.controller.editing());

    const auto dragMiddleHit = [&]
    {
        const auto start = face.getCentre().withY (face.getY() + face.getHeight() * 0.3f);
        const auto end = start.translated (face.getWidth() * 0.24f, face.getHeight() * 0.2f);
        grid->mouseDown (gridEvent (*grid, start, start, leftButton));
        grid->mouseDrag (gridEvent (*grid, end, start, leftButton, true));
        grid->mouseUp (gridEvent (*grid, end, start, 0, true));
        CHECK (editor.controller.selected == selection);
    };
    dragMiddleHit();
    CHECK (editor.controller.cell (roll).splitVelocity (0) == 80);
    CHECK (editor.controller.cell (roll).splitVelocity (1) < 80);
    CHECK (editor.controller.cell (roll).splitVelocity (2) == 80);
    juce::TextButton* chance = nullptr;
    for (auto* component : editor.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*> (component);
            button != nullptr && button->getTitle() == (compact ? "Prob editing layer" : "Chance editing layer"))
            chance = button;
    REQUIRE (chance != nullptr);
    chance->onClick();
    CHECK (chance->getToggleState());
    CHECK (editor.controller.selected == selection);
    dragMiddleHit();
    CHECK (editor.controller.cell (roll).splitGates[0].probability() == 100);
    CHECK (editor.controller.cell (roll).splitGates[1].probability() < 100);
    CHECK (editor.controller.cell (roll).splitGates[2].probability() == 100);
    CHECK (editor.controller.cell (roll).probability == 60);
    if (compact)
    {
        juce::TextButton* select = nullptr;
        for (auto* child : editor.getChildren())
            if (child->getTitle() == "Select modifier")
                select = dynamic_cast<juce::TextButton*> (child);
        REQUIRE (select != nullptr);
        select->onClick();
        CHECK (select->getToggleState());
        CHECK_FALSE (chance->getToggleState());
        chance->onClick();
        CHECK_FALSE (select->getToggleState());
        REQUIRE_FALSE (grid->layout.showsGridCycleStrip());
        const auto dragHalfBar = [&] (Location target)
        {
            auto bar = grid->layout.cellArtwork (grid->cellBounds (target)).reduced (0, 3);
            const auto start = bar.getCentre();
            const auto end = start.translated (0, bar.getHeight() * 0.5f);
            grid->mouseDown (gridEvent (*grid, start, start, leftButton));
            grid->mouseDrag (gridEvent (*grid, end, start, leftButton, true));
            grid->mouseUp (gridEvent (*grid, end, start, 0, true));
        };
        const auto previous = editor.controller.cell (roll).splitGates[1].probability();
        dragHalfBar (roll);
        CHECK (editor.controller.cell (roll).splitGates[1].probability() == previous - 50);
        const Location single { 1, 14 };
        dragHalfBar (single);
        CHECK (editor.controller.cell (single).probability == 20);
        CHECK (editor.controller.selected == selection);
    }

    if (const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", ""); directory.isNotEmpty())
    {
        const juce::File root (directory);
        REQUIRE (root.createDirectory().wasOk());
        auto stream = root.getChildFile (compact ? "selection-zoom-phone.png" : "selection-zoom-desktop.png").createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (stream->setPosition (0));
        REQUIRE (stream->truncate().wasOk());
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds(), true), *stream));
    }

    auto wheel = juce::MouseWheelDetails {};
    wheel.deltaX = -0.4f;
    wheel.isSmooth = true;
    grid->mouseWheelMove (gridEvent (*grid, {}, {}, 0), wheel);
    CHECK (viewport.getLocalArea (grid, grid->cellBounds (roll)).getX() < largerCell.getX());
    CHECK (editor.layout == originalView);
    CHECK (editor.keyPressed (juce::KeyPress ('z', {}, 'z')));
    CHECK_FALSE (zoom->getToggleState());
    waitForAnimation();
    CHECK (grid->getTransform().isIdentity());
    CHECK (editor.layout == originalView);
    CHECK (editor.controller.selected == selection);
    CHECK (viewport.getLocalArea (grid, grid->cellBounds (roll)) == originalCell);

    const Location oppositeCorner { 4, 19 };
    editor.controller.selected.set (static_cast<size_t> (oppositeCorner.key()));
    editor.sync();
    zoom->onClick();
    waitForAnimation();
    REQUIRE (grid->layout.stepVisible (oppositeCorner.step));
    const auto zoomedArea = viewport.getLocalArea (grid, grid->cellBounds (roll).getUnion (grid->cellBounds (oppositeCorner)));
    CHECK (available.expanded (0.1f).contains (zoomedArea));
    CHECK (juce::jmax (zoomedArea.getWidth() / available.getWidth(), zoomedArea.getHeight() / available.getHeight()) == Catch::Approx (0.9f));
    editor.controller.selected.reset();
    editor.sync();
    REQUIRE (zoom->isEnabled());
    zoom->onClick();
    waitForAnimation();
    CHECK_FALSE (zoom->isEnabled());
    CHECK (editor.controller.selected.none());
    CHECK (editor.layout == originalView);
}

TEST_CASE ("Wheel edits follow the hovered step and group consecutive ticks", "[native-ui][wheel]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 80, 60 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 4, 1, 70, 55, 1, 1, 3 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();
    const Location hit { 0, 2 }, split { 0, 3 }, empty { 0, 4 };
    const auto tick = [&] (Location loc, int mods = 0, bool inertia = false)
    {
        const auto point = grid.layout.cellArtwork (grid.cellBounds (loc)).getRelativePoint (0.5f, 0.25f);
        juce::MouseWheelDetails wheel {};
        wheel.deltaY = 0.1f;
        wheel.isInertial = inertia;
        grid.mouseWheelMove (gridEvent (grid, point, point, mods), wheel);
    };
    tick (empty);
    CHECK_FALSE (controller.cell (empty).enabled);
    tick (hit);
    tick (hit);
    tick (hit, 0, true);
    CHECK (controller.cell (hit).velocity == 72);
    controller.finishWheelEdit();
    controller.undo();
    CHECK (controller.cell (hit).velocity == 80);
    tick (split);
    CHECK (controller.cell (split).splitVelocities[1] == 66);
    CHECK (controller.cell (split).velocity == 70);
    controller.layer = Layer::chance;
    grid.sync();
    tick (hit, juce::ModifierKeys::commandModifier);
    CHECK (controller.cell (hit).probability == 55);
    grid.setMuteMode (true);
    tick (hit);
    CHECK (controller.cell (hit).probability == 55);
}

TEST_CASE ("Mute Mode gestures change playback without editing the pattern", "[native-ui][mute-mode]")
{
    struct Transport final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override { return position; }
        PositionInfo position;
    } transport;
    PluginProcessor processor;
    processor.setPlayHead (&transport);
    transport.position.setBpm (120.0);
    transport.position.setPpqPosition (0.0);
    transport.position.setIsPlaying (true);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 77 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 2, 2, 1, 93 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 2, 1, 1, 1, 77 }));
    NativeEditor editor (processor);
    editor.setSize (Layout::fullWidth, Layout::fullHeight);
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid != nullptr);
    const auto first = grid->cellBounds ({ 0, 0 }).getCentre();
    const auto second = grid->cellBounds ({ 1, 1 }).getCentre();
    const auto empty = grid->cellBounds ({ 0, 2 }).getCentre();
    const auto originalCells = editor.controller.state.playback.sources[0];
    const auto play = [&]
    {
        constexpr int samples = 12000;
        processor.prepareToPlay (48000.0, samples);
        juce::AudioBuffer<float> audio (2, samples);
        juce::MidiBuffer midi;
        processor.processBlock (audio, midi);
        std::vector<int> velocities;
        for (const auto event : midi)
        {
            const auto message = event.getMessage();
            if (message.isNoteOn())
                velocities.push_back (message.getVelocity());
        }
        return velocities;
    };
    const auto gesture = [&] (juce::Point<float> start, juce::Point<float> end)
    {
        constexpr int left = juce::ModifierKeys::leftButtonModifier;
        grid->mouseDown (gridEvent (*grid, start, start, left));
        if (start != end)
            grid->mouseDrag (gridEvent (*grid, end, start, left, true));
        grid->mouseUp (gridEvent (*grid, end, start, 0, start != end));
    };

    CHECK (play() == std::vector { 77, 93 });
    grid->setMuteMode (true);
    const auto live = [&] (const juce::String& name) -> GestureButton&
    {
        for (auto* child : grid->getChildren())
            if (child->getTitle() == name && child->isVisible())
                if (auto* button = dynamic_cast<GestureButton*> (child))
                    return *button;
        throw std::runtime_error ("Missing live control " + name.toStdString());
    };
    const auto tap = [&] (GestureButton& button, int mods = 0)
    {
        const auto point = button.getLocalBounds().toFloat().getCentre();
        button.mouseDown (gridEvent (button, point, point, juce::ModifierKeys::leftButtonModifier | mods));
        button.mouseUp (gridEvent (button, point, point, mods));
    };
    auto& mute = live ("Mute track 1");
    auto& solo = live ("Solo track 1");
    CHECK (solo.getX() - mute.getRight() == 2);
    CHECK (solo.getWidth() <= Layout::touchTarget + 2);
    tap (mute);
    CHECK (play() == std::vector { 93 });
    tap (solo);
    CHECK (play() == std::vector { 77 });
    tap (live ("Solo track 2"), juce::ModifierKeys::shiftModifier);
    CHECK (play() == std::vector { 77, 93 });
    tap (solo, juce::ModifierKeys::shiftModifier);
    CHECK (play() == std::vector { 93 });
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        auto stream = juce::File (directory).getChildFile ("live.png").createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds()), *stream));
    }
    tap (solo, juce::ModifierKeys::commandModifier);
    CHECK_FALSE (live ("Solo track 2").getToggleState());
    CHECK (play() == std::vector { 93 });
    tap (mute);
    const auto start = mute.getBounds().toFloat().getCentre();
    const auto end = live ("Mute track 4").getBounds().toFloat().getCentre();
    constexpr int down = juce::ModifierKeys::leftButtonModifier;
    mute.mouseDown (gridEvent (*grid, start, start, down).getEventRelativeTo (&mute));
    mute.mouseDrag (gridEvent (*grid, end, start, down, true).getEventRelativeTo (&mute));
    CHECK (play().empty());
    CHECK (live ("Mute track 3").getToggleState());
    mute.mouseDrag (gridEvent (*grid, start, start, down, true).getEventRelativeTo (&mute));
    CHECK (play() == std::vector { 93 });
    CHECK_FALSE (live ("Mute track 3").getToggleState());
    REQUIRE (grid->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK (play() == std::vector { 77, 93 });
    grid->setMutePaint (true);
    grid->mouseDown (gridEvent (*grid, first, first, down));
    CHECK (play() == std::vector { 93 });
    grid->mouseDrag (gridEvent (*grid, second, first, down, true));
    CHECK (play().empty());
    grid->mouseUp (gridEvent (*grid, first, first, 0, true));
    CHECK (play().empty());
    gesture (second, first);
    CHECK (play() == std::vector { 77, 93 });
    grid->setMutePaint (false);
    gesture (empty, empty);
    CHECK (play() == std::vector { 77, 93 });
    gesture (first, first);
    CHECK (play() == std::vector { 93 });
    gesture (first, second); // A muted anchor unmutes the whole marquee.
    CHECK (play() == std::vector { 77, 93 });
    gesture (first, second);
    CHECK (play().empty());
    CHECK (editor.controller.selected.none());
    CHECK_FALSE (editor.controller.canUndo());
    CHECK (editor.controller.state.playback.sources[0] == originalCells);

    editor.controller.selectSource (1);
    CHECK (play() == std::vector { 77 });
    editor.controller.selectSource (0);
    CHECK (play().empty());
    grid->setMuteMode (false);
    CHECK (play() == std::vector { 77, 93 });
}

TEST_CASE ("Grid cell artwork has a small inset and keeps full hit zones", "[native-ui][render]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 80, 60, 4, 5, 3 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.layout.compact = GENERATE (false, true);
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    const Location hit { 0, 2 };
    const auto hitBounds = grid.cellBounds (hit);
    const auto fullFace = hitBounds.reduced (grid.layout.cellInsetX(), Layout::cellInsetY);
    const auto face = grid.layout.cellArtwork (hitBounds);
    CHECK (face.getWidth() == Catch::Approx (fullFace.getWidth() * 0.95f));
    CHECK (face.getHeight() == Catch::Approx (fullFace.getHeight() * 0.95f));

    controller.layer = Layer::velocity;
    grid.sync();
    const Location empty { 0, 6 };
    const auto slot = grid.layout.cell (empty);
    const auto paintedSlot = grid.layout.cellArtwork (slot);
    const auto gap = slot.getCentre().withX ((slot.getX() + grid.layout.cellInsetX() + paintedSlot.getX()) * 0.5f);
    REQUIRE_FALSE (grid.layout.cellArtwork (slot).contains (gap));
    grid.mouseDown (gridEvent (grid, gap, gap, juce::ModifierKeys::leftButtonModifier));
    grid.mouseUp (gridEvent (grid, gap, gap, 0));
    CHECK (controller.cell (empty).enabled);
}

TEST_CASE ("Empty grid slots distinguish beat starts at the current division", "[native-ui][render]")
{
    PluginProcessor processor;
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.layout.compact = GENERATE (false, true);
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    for (const auto& [rate, stride] : { std::pair { "16n", 4 }, { "8n", 2 }, { "4nt", 3 } })
    {
        REQUIRE (processor.dispatchUiEngineCommand ("source_rate", { 1, rate }));
        controller.refresh();
        grid.sync();
        const auto image = grid.createComponentSnapshot (grid.getLocalBounds());
        const auto brightness = [&] (int step)
        {
            const auto centre = grid.layout.cell ({ 0, step }).getCentre().roundToInt();
            return image.getPixelAt (centre.x, centre.y).getPerceivedBrightness();
        };
        for (int step = 0; step < 16; ++step)
        {
            if (step % stride == 0)
                CHECK (brightness (step) + 0.02f < brightness (1));
            else
                CHECK (brightness (step) == Catch::Approx (brightness (1)).margin (0.005f));
        }
    }
}

TEST_CASE ("Empty slot artwork stays flat across text brightness settings", "[native-ui][render]")
{
    const int previousBrightness = Palette::textBrightness();
    const juce::ScopeGuard restore { [previousBrightness] { Palette::setTextBrightness (previousBrightness); } };
    const auto capture = [] (int brightness)
    {
        Palette::setTextBrightness (brightness);
        juce::Image image (juce::Image::RGB, 40, 40, true);
        juce::Graphics g (image);
        const auto backdrop = gridBackdropColour();
        g.fillAll (backdrop);
        paintGridSlot (g, { 2, 2, 36, 36 }, backdrop, false);
        return image;
    };
    const auto dim = capture (Palette::minimumTextBrightness);
    const auto bright = capture (Palette::maximumTextBrightness);
    CHECK (dim.getPixelAt (20, 8) == dim.getPixelAt (20, 31));
    CHECK (dim.getPixelAt (20, 2) == bright.getPixelAt (20, 2));
    CHECK (dim.getPixelAt (20, 20) == bright.getPixelAt (20, 20));
}

TEST_CASE ("Editor cursors follow the control and ignore disabled actions", "[native-ui][cursor]")
{
    using Cursor = juce::MouseCursor;
    LookAndFeel look;
    juce::Component panel;
    juce::TextButton button;
    juce::ComboBox menu;
    juce::TextEditor text;
    juce::Slider fader (juce::Slider::LinearHorizontal, juce::Slider::NoTextBox);
    ValueControl value;
    for (auto* component : std::array<juce::Component*, 5> { &button, &menu, &text, &fader, &value })
        panel.addChildComponent (component);
    CHECK (look.getMouseCursorFor (panel) == Cursor::NormalCursor);
    CHECK (look.getMouseCursorFor (button) == Cursor::PointingHandCursor);
    CHECK (look.getMouseCursorFor (menu) == Cursor::PointingHandCursor);
    CHECK (look.getMouseCursorFor (text) == Cursor::IBeamCursor);
    CHECK (look.getMouseCursorFor (fader) == Cursor::LeftRightResizeCursor);
    CHECK (look.getMouseCursorFor (value) == Cursor::UpDownResizeCursor);
    value.horizontalAdjustment = true;
    CHECK (look.getMouseCursorFor (value) == Cursor::LeftRightResizeCursor);
    button.setMouseCursor (Cursor::UpDownLeftRightResizeCursor);
    CHECK (look.getMouseCursorFor (button) == Cursor::UpDownLeftRightResizeCursor);
    panel.setEnabled (false);
    CHECK (look.getMouseCursorFor (button) == Cursor::NormalCursor);
    CHECK (look.getMouseCursorFor (value) == Cursor::NormalCursor);
}

TEST_CASE ("Pattern copy highlights only the hovered destination", "[native-ui][pattern-copy]")
{
    PluginProcessor processor;
    NativeEditor editor (processor);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    const auto findPattern = [&] (const juce::String& label)
    {
        for (auto* child : editor.getChildren())
            if (auto* button = dynamic_cast<PatternButton*> (child); button != nullptr && button->getButtonText() == label)
                return button;
        return static_cast<PatternButton*> (nullptr);
    };
    auto* source = findPattern ("1");
    auto* destination = findPattern ("2");
    REQUIRE (source != nullptr);
    REQUIRE (destination != nullptr);

    destination->setState (juce::Button::buttonOver);
    CHECK_FALSE (destination->showsCopyDestination());
    editor.controller.selectSource (0, true);
    CHECK (destination->showsCopyDestination());
    destination->setState (juce::Button::buttonNormal);
    CHECK_FALSE (destination->showsCopyDestination());
    source->setState (juce::Button::buttonOver);
    CHECK_FALSE (source->showsCopyDestination());
    destination->setState (juce::Button::buttonOver);
    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (destination->showsCopyDestination());
}

TEST_CASE ("iPad pattern buttons hold to arm and tap twice to copy", "[native-ui][pattern-copy]")
{
    const int viewport = GENERATE (0, 1, 2);
    const auto wrapper = viewport == 0 ? juce::AudioProcessor::wrapperType_Standalone : juce::AudioProcessor::wrapperType_AudioUnitv3;
    juce::AudioProcessor::setTypeOfNextNewPlugin (wrapper);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 2, 1, 3, 1, 89 }));
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    editor.setCompactViewport (viewport == 2, 814, 390, false);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.sync();
    const auto find = [&editor] (const juce::String& label) -> PatternButton*
    {
        for (auto* child : editor.getChildren())
            if (auto* pattern = dynamic_cast<PatternButton*> (child); pattern && pattern->getButtonText() == label)
                return pattern;
        return nullptr;
    };
    auto* source = find ("2");
    auto* firstTarget = find ("3");
    auto* target = find ("4");
    REQUIRE (source != nullptr);
    REQUIRE (source->isVisible());
    REQUIRE (source->holdEnabled);
    REQUIRE (firstTarget != nullptr);
    REQUIRE (target != nullptr);
    const auto centre = source->getLocalBounds().getCentre().toFloat();
    source->mouseDown (gridEvent (*source, centre, centre, juce::ModifierKeys::leftButtonModifier));
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 1500.0;
    while (editor.controller.copySource < 0 && juce::Time::getMillisecondCounterHiRes() < deadline)
    {
        juce::Thread::sleep (10);
        juce::Timer::callPendingTimersSynchronously();
    }
    REQUIRE (editor.controller.copySource == 1);
    source->mouseUp (gridEvent (*source, centre, centre, 0));
    CHECK (editor.controller.source() == 0);
    firstTarget->onClick();
    CHECK (firstTarget->showsCopyDestination());
    target->onClick();
    CHECK (target->showsCopyDestination());
    CHECK_FALSE (firstTarget->showsCopyDestination());
    CHECK_FALSE (editor.controller.state.playback.sources[3][0][2].enabled);
    CHECK_FALSE (editor.controller.canUndo());
    target->onClick();
    CHECK (editor.controller.copySource == -1);
    CHECK (editor.controller.source() == 3);
    CHECK (editor.controller.state.playback.sources[3][0][2].velocity == 89);
    editor.controller.undo();
    CHECK_FALSE (editor.controller.state.playback.sources[3][0][2].enabled);
}

TEST_CASE ("Grid cursor signals copying on the selected cells", "[native-ui][cursor]")
{
    using Cursor = juce::MouseCursor;
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 4, 1, 90 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    const Location selected { 0, 3 };
    controller.selected.set (static_cast<size_t> (selected.key()));
    grid.copySelection = true;
    grid.sync();
    const auto centre = grid.cellBounds (selected).getCentre();
    const auto other = grid.layout.cell ({ 0, 4 }).getCentre();
    grid.mouseMove (gridEvent (grid, centre, centre, 0));
    CHECK (grid.getMouseCursor() == Cursor::CopyingCursor);
    grid.mouseMove (gridEvent (grid, other, other, 0));
    CHECK (grid.getMouseCursor() == Cursor::NormalCursor);
}

TEST_CASE ("Step presets apply and close on release after a right drag", "[native-ui][step-presets]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 4, 3, 1, 90, 100, 4, 7 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 90 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();
    const Location step { 3, 2 };
    const auto active = grid.cellBounds (step).getCentre();
    const auto empty = grid.cellBounds ({ 3, 3 }).getCentre();
    constexpr int right = juce::ModifierKeys::rightButtonModifier;
    grid.mouseDown (gridEvent (grid, empty, empty, right));
    CHECK (grid.hasActiveGesture());
    grid.mouseUp (gridEvent (grid, empty, empty, 0));
    CHECK_FALSE (controller.cell ({ 3, 3 }).enabled);
    grid.mouseDown (gridEvent (grid, active, active, right));
    juce::Component* menu = nullptr;
    for (auto* child : grid.getChildren())
        if (child->getTitle() == "Step presets")
            menu = child;
    REQUIRE (menu != nullptr);
    CHECK (menu->isVisible());
    CHECK_FALSE (menu->getBounds().intersects (grid.cellBounds (step).getSmallestIntegerContainer()));
    const auto findPreset = [menu] (const juce::String& label) -> juce::TextButton*
    {
        for (auto* child : menu->getChildren())
            if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->getButtonText() == label)
                return button;
        return nullptr;
    };
    CHECK (findPreset ("First of 2") == nullptr);
    auto* roll = findPreset ("3-hit roll");
    REQUIRE (roll != nullptr);
    const auto release = grid.getLocalPoint (roll, roll->getLocalBounds().getCentre()).toFloat();
    grid.mouseDrag (gridEvent (grid, release, active, right, true));
    grid.mouseUp (gridEvent (grid, release, active, 0, true));
    CHECK_FALSE (menu->isVisible());
    CHECK (controller.cell (step).roll == 3);
    controller.undo();
    grid.mouseDown (gridEvent (grid, active, active, right));
    grid.mouseUp (gridEvent (grid, active, active, 0));
    CHECK (menu->isVisible());
    CHECK (controller.cell (step).roll == 1);
    auto* triplet = findPreset ("8th triplet");
    REQUIRE (triplet != nullptr);
    triplet->onClick();
    CHECK_FALSE (menu->isVisible());
    CHECK (controller.cell (step).cycle == 4);
    CHECK (controller.cell (step).cycleMask == 7);
    CHECK (controller.cell (step).roll == 3);
    CHECK (controller.cell (step).span == 4);
    CHECK_FALSE (grid.hasActiveGesture());
    CHECK (controller.cell (step).enabled);
    CHECK (controller.selected.none());
    controller.undo();
    CHECK_FALSE (controller.canUndo());
    const auto nearTop = grid.cellBounds ({ 0, 2 }).getCentre();
    grid.mouseDown (gridEvent (grid, nearTop, nearTop, right));
    CHECK (menu->isVisible());
    CHECK_FALSE (menu->getBounds().intersects (grid.cellBounds ({ 0, 2 }).getSmallestIntegerContainer()));
    CHECK (menu->getY() == grid.cellBounds ({ 0, 2 }).getSmallestIntegerContainer().getBottom());
    CHECK (std::abs (menu->getBounds().getCentreX() - juce::roundToInt (nearTop.x)) <= 1);
    CHECK (grid.getLocalBounds().contains (menu->getBounds()));

    grid.mouseDown (gridEvent (grid, empty, empty, right));
    grid.mouseUp (gridEvent (grid, empty, empty, 0));
    REQUIRE (menu->isVisible());
    triplet->onClick();
    CHECK_FALSE (menu->isVisible());
    CHECK (controller.cell ({ 3, 3 }).enabled);
    CHECK (controller.cell ({ 3, 3 }).span == 4);
    CHECK (controller.cell ({ 3, 3 }).roll == 3);
    controller.undo();
    CHECK_FALSE (controller.cell ({ 3, 3 }).enabled);
    CHECK_FALSE (controller.canUndo());
}

TEST_CASE ("Chance cycle strip targets a step or split without editing the cycle", "[native-ui][cycle-selection]")
{
    PluginProcessor processor;
    const int selectionMode = GENERATE (0, 1, 2, 3);
    const bool split = GENERATE (false, true);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 75, 48, 4, 5, split ? 3 : 1 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 4, 1, 55, 42, 3, 2, 2 }));
    EditorController controller (processor);
    controller.layer = Layer::chance;
    PatternGrid grid (controller);
    grid.layout.phoneTrackControls = grid.layout.compact = GENERATE (false, true);
    if (grid.layout.compact)
        grid.layout.compactHeight = 500.0f;
    const Location step { 0, 2 }, other { 0, 3 };
    if (selectionMode > 0)
        controller.selected.set (static_cast<size_t> (other.key()));
    if (selectionMode > 1)
        controller.selected.set (static_cast<size_t> (step.key()));
    controller.selectLatched = selectionMode == 3;
    const auto original = controller.cell (step);
    const auto otherOriginal = controller.cell (other);
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();
    const auto bounds = grid.cellBounds (step);
    const auto point = bounds.getCentre().withY (bounds.getY() + bounds.getHeight() * 0.90f);
    const auto expected = !split && selectionMode > 1 ? std::vector { step, other } : std::vector { step };
    for (int clicks : { 1, 2 })
    {
        grid.mouseDown (gridEvent (grid, point, point, juce::ModifierKeys::leftButtonModifier, false, clicks));
        grid.mouseUp (gridEvent (grid, point, point, 0, false, clicks));
        CHECK (controller.selection() == expected);
        const auto splitCycle = controller.selectedSplitCycle();
        REQUIRE (splitCycle.has_value() == split);
        if (splitCycle)
            CHECK (splitCycle->index == 1);
        CHECK_FALSE (grid.hasActiveGesture());
        CHECK_FALSE (controller.canUndo());
        CHECK (controller.cell (step) == original);
        CHECK (controller.cell (other) == otherOriginal);
    }
}


TEST_CASE ("Velocity and Probability step clicks remove immediately and recreate with defaults", "[native-ui][cycle-reset]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 75, 48, 4, 5, 3 }));
    EditorController controller (processor);
    controller.layer = GENERATE (Layer::velocity, Layer::chance);
    PatternGrid grid (controller);
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();
    const Location step { 0, 2 };
    const auto original = controller.cell (step);
    const auto bounds = grid.cellBounds (step);
    const juce::Point<float> point { bounds.getCentreX(), bounds.getY() + bounds.getHeight() * 0.25f };
    const auto enabledDefault = Cell { .enabled = true };
    for (int clicks : { 1, 2 })
    {
        grid.mouseDown (gridEvent (grid, point, point, juce::ModifierKeys::leftButtonModifier, false, clicks));
        grid.mouseUp (gridEvent (grid, point, point, 0, false, clicks));
        CHECK (controller.cell (step) == (clicks == 1 ? Cell {} : enabledDefault));
    }
    controller.undo();
    CHECK (controller.cell (step) == Cell {});
    controller.undo();
    CHECK (controller.cell (step) == original);
}

TEST_CASE ("Triplet presets set span and roll while both remain independently editable", "[native-ui][step-presets][triplets]")
{
    const bool cc = GENERATE (false, true);
    PluginProcessor processor;
    if (cc)
        REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 1, 1, 74, 4, 0 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90, 67, 4, 5, 2 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 8, 1, 80 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 16, 1, 95 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();
    const Location anchor { 0, 0 };
    const auto openMenu = [&] (Location location)
    {
        const auto point = grid.layout.cell (location).getCentre();
        grid.mouseDown (gridEvent (grid, point, point, juce::ModifierKeys::rightButtonModifier));
        grid.mouseUp (gridEvent (grid, point, point, 0));
    };
    openMenu (anchor);
    const auto preset = [&] (const juce::String& label) -> juce::TextButton&
    {
        for (auto* child : grid.getChildren())
            if (child->getTitle() == "Step presets" && child->isVisible())
                for (auto* entry : child->getChildren())
                    if (auto* button = dynamic_cast<juce::TextButton*> (entry); button && button->getButtonText() == label)
                        return *button;
        FAIL ("Missing preset " + label.toStdString());
        std::terminate();
    };
    PreviewPanel inspector (controller);
    inspector.setSize (1200, 174);
    inspector.setInspectorBounds ({ 288, 0, 890, 174 });
    const auto input = [&] (const juce::String& title) -> ValueControl&
    {
        for (auto* child : inspector.getChildren())
            if (auto* field = dynamic_cast<ValueControl*> (child); field && field->getTitle() == title)
                return *field;
        FAIL ("Missing inspector control " + title.toStdString());
        std::terminate();
    };
    auto& span = input ("Selected span");
    auto& split = input ("Selected split");
    CHECK (grid.openPresetMenu()->getNumChildComponents() == (cc ? 7 : 6));
    if (cc)
    {
        const Location other { 0, 7 };
        controller.selected.set (static_cast<size_t> (anchor.key()));
        controller.selected.set (static_cast<size_t> (other.key()));
        openMenu (anchor);
        CHECK (preset ("Glide").getBottom() < preset ("16th triplet").getY());
        CHECK (preset ("Glide").getBottom() < preset ("2-hit roll").getY());
        CHECK_FALSE (preset ("Glide").getToggleState());
        preset ("Glide").onClick();
        CHECK (controller.glidesToNext (anchor));
        CHECK (controller.glidesToNext (other));
        CHECK_FALSE (controller.glidesToNext ({ 0, 15 }));
        controller.undo();
        CHECK_FALSE (controller.glidesToNext (anchor));
        CHECK_FALSE (controller.glidesToNext (other));
        controller.selected.reset();
        grid.sync();
        const Location empty { 0, 11 };
        REQUIRE_FALSE (controller.cell (empty).enabled);
        openMenu (empty);
        preset ("Glide").onClick();
        CHECK (controller.cell (empty).enabled);
        CHECK (controller.glidesToNext (empty));
        controller.undo();
        CHECK_FALSE (controller.cell (empty).enabled);
        openMenu (anchor);
    }
    CHECK_FALSE (preset ("Quarter triplet").isEnabled());
    REQUIRE (preset ("8th triplet").isEnabled());
    preset ("8th triplet").onClick();
    CHECK (grid.openPresetMenu() == nullptr);
    const auto triplet = controller.cell (anchor);
    CHECK (triplet.span == 4);
    CHECK (triplet.roll == 3);
    CHECK (triplet.velocity == 90);
    CHECK (triplet.probability == 67);
    CHECK (triplet.cycleMask == 5);
    CHECK (grid.cellBounds (anchor).getWidth() == Catch::Approx (4 * grid.layout.cellWidth()));
    CHECK (grid.hitPosition (anchor, 2).x - grid.hitPosition (anchor, 0).x == Catch::Approx (8 * grid.layout.cellWidth() / 3));
    controller.selected.set (static_cast<size_t> (anchor.key()));
    inspector.sync();
    CHECK (span.value == 4);
    CHECK (split.value == 3);
    CHECK (span.getRight() < split.getX());
    CHECK (span.valueFaceBounds().getWidth() == Catch::Approx (span.valueFaceBounds().getHeight()));
    CHECK (split.valueFaceBounds().getWidth() == Catch::Approx (split.valueFaceBounds().getHeight()));
    auto splitAccessibility = split.createAccessibilityHandler();
    splitAccessibility->getValueInterface()->setValue (5.0);
    CHECK (controller.cell (anchor).roll == 5);
    CHECK (controller.cell (anchor).span == 4);
    CHECK (span.keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    CHECK (controller.cell (anchor).roll == 5);
    CHECK (controller.cell (anchor).span == 3);
    controller.undo();
    controller.undo();
    CHECK (controller.cell (anchor) == triplet);
    openMenu ({ 0, 2 });
    CHECK (preset ("8th triplet").getToggleState());
    CHECK (preset ("8th triplet").getHeight() == 52);
    for (int hits : { 2, 3, 4 })
    {
        auto& roll = preset (juce::String (hits) + "-hit roll");
        REQUIRE (roll.isEnabled());
        roll.onClick();
        auto expected = triplet;
        expected.span = 1;
        expected.roll = hits;
        CHECK (controller.cell (anchor) == expected);
        CHECK (grid.openPresetMenu() == nullptr);
        controller.undo();
        CHECK (controller.cell (anchor) == triplet);
        openMenu ({ 0, 2 });
    }
    openMenu ({ 0, 15 });
    CHECK_FALSE (preset ("16th triplet").isEnabled());
    controller.selected.reset();
    controller.selected.set (static_cast<size_t> (Location { 0, 15 }.key()));
    inspector.sync();
    CHECK (span.value == 1);
    CHECK (span.maximum == 1);
    CHECK_FALSE (span.isEnabled());
    CHECK (split.isEnabled());
    CHECK (preset ("2-hit roll").isEnabled());
    CHECK (controller.cell ({ 0, 15 }).roll == 1);
}

TEST_CASE ("Rhythm menu edits apply to all selected hits in a single undo", "[native-ui][step-presets]")
{
    const bool adjacent = GENERATE (false, true);
    const Location anchor { 0, 3 }, other = adjacent ? Location { 0, 4 } : Location { 1, 5 };
    const Location unrelated { 2, 5 }, empty { 4, 6 };
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, anchor.channel + 1, anchor.step + 1, 1, 90, 78, 4, 5, 2 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, other.channel + 1, other.step + 1, 1, 56, 62 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, unrelated.channel + 1, unrelated.step + 1, 1, 82 }));
    EditorController controller (processor);
    for (const auto location : { anchor, other, empty })
        controller.selected.set (static_cast<size_t> (location.key()));
    const auto selection = controller.selected;
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();

    const auto openMenu = [&] (Location location)
    {
        const auto point = grid.cellBounds (location).getCentre();
        grid.mouseDown (gridEvent (grid, point, point, juce::ModifierKeys::rightButtonModifier));
        grid.mouseUp (gridEvent (grid, point, point, 0));
        REQUIRE (grid.openPresetMenu() != nullptr);
    };
    openMenu (anchor);
    const auto preset = [&] (const juce::String& label) -> juce::TextButton&
    {
        for (auto* entry : grid.openPresetMenu()->getChildren())
            if (auto* button = dynamic_cast<juce::TextButton*> (entry); button && button->getButtonText() == label)
                return *button;
        FAIL ("Missing preset " + label.toStdString());
        std::terminate();
    };
    PreviewPanel inspector (controller);
    inspector.sync();
    const auto input = [&] (const juce::String& title) -> ValueControl&
    {
        for (auto* child : inspector.getChildren())
            if (auto* field = dynamic_cast<ValueControl*> (child); field && field->getTitle() == title)
                return *field;
        FAIL ("Missing inspector control " + title.toStdString());
        std::terminate();
    };

    const auto originalAnchor = controller.cell (anchor);
    const auto originalOther = controller.cell (other);
    const auto originalUnrelated = controller.cell (unrelated);
    const auto checkBatch = [&] (int span, int roll)
    {
        auto expectedAnchor = originalAnchor;
        expectedAnchor.span = span;
        expectedAnchor.roll = roll;
        auto expectedOther = originalOther;
        expectedOther.span = span;
        expectedOther.roll = roll;
        CHECK (controller.cell (anchor) == expectedAnchor);
        CHECK (controller.cell (other) == expectedOther);
        CHECK (controller.cell (unrelated) == originalUnrelated);
        CHECK_FALSE (controller.cell (empty).enabled);
        CHECK (controller.selected == selection);
        REQUIRE (controller.canUndo());
        controller.undo();
        CHECK (controller.cell (anchor) == originalAnchor);
        CHECK (controller.cell (other) == originalOther);
        CHECK_FALSE (controller.canUndo());
        grid.sync();
        inspector.sync();
    };

    auto& split = input ("Selected split");
    CHECK (split.mixed);
    CHECK_FALSE (preset ("2-hit roll").getToggleState());
    split.createAccessibilityHandler()->getValueInterface()->setValue (2.0);
    CHECK_FALSE (split.mixed);
    checkBatch (1, 2);
    auto& roll = preset ("4-hit roll");
    REQUIRE (roll.isEnabled());
    roll.onClick();
    CHECK (grid.openPresetMenu() == nullptr);
    checkBatch (1, 4);

    openMenu (anchor);
    auto& triplet = preset ("16th triplet");
    CHECK (triplet.isEnabled() == !adjacent);
    CHECK (input ("Selected span").isEnabled() == !adjacent);
    triplet.onClick();
    if (adjacent)
    {
        CHECK (controller.cell (anchor) == originalAnchor);
        CHECK (controller.cell (other) == originalOther);
        CHECK_FALSE (controller.canUndo());
    }
    else
    {
        checkBatch (2, 3);
        CHECK (input ("Selected span").keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
        CHECK (controller.cell (anchor).span == 2);
        CHECK (controller.cell (other).span == 2);
        CHECK (controller.cell (anchor).roll == originalAnchor.roll);
        CHECK (controller.cell (other).roll == originalOther.roll);
        controller.undo();
        CHECK (controller.cell (anchor) == originalAnchor);
        CHECK (controller.cell (other) == originalOther);
        CHECK_FALSE (controller.canUndo());
    }

    openMenu (unrelated);
    preset ("3-hit roll").onClick();
    CHECK (controller.cell (unrelated).roll == 3);
    CHECK (controller.cell (anchor) == originalAnchor);
    CHECK (controller.cell (other) == originalOther);
    CHECK (controller.selected == selection);
}

TEST_CASE ("A desktop preset fills every selected blank in one undo", "[native-ui][step-presets]")
{
    PluginProcessor processor;
    const Location occupied { 2, 7 }, unselected { 1, 10 }, anchor { 1, 4 };
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 3, 8, 1, 76 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();
    const auto start = grid.layout.cell (anchor).getCentre();
    const auto end = grid.layout.cell ({ 4, 8 }).getCentre();
    constexpr int shift = juce::ModifierKeys::shiftModifier;
    constexpr int left = juce::ModifierKeys::leftButtonModifier;
    grid.mouseDown (gridEvent (grid, start, start, shift | left));
    grid.mouseDrag (gridEvent (grid, end, start, shift | left, true));
    grid.mouseUp (gridEvent (grid, end, start, shift, true));
    const auto blanks = controller.emptySelection();
    REQUIRE (blanks.size() == 19);
    REQUIRE (controller.selected.test (static_cast<size_t> (occupied.key())));

    grid.mouseDown (gridEvent (grid, start, start, juce::ModifierKeys::rightButtonModifier));
    grid.mouseUp (gridEvent (grid, start, start, 0));
    auto* menu = grid.openPresetMenu();
    REQUIRE (menu != nullptr);
    CHECK_FALSE (controller.canUndo());
    for (auto* entry : menu->getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*> (entry))
        {
            if (button->getButtonText() == "16th triplet")
                CHECK_FALSE (button->isEnabled());
            if (button->getButtonText() == "3-hit roll")
            {
                REQUIRE (button->isEnabled());
                button->onClick();
            }
        }
    for (const auto location : blanks)
    {
        CHECK (controller.cell (location).enabled);
        CHECK (controller.cell (location).roll == 3);
    }
    CHECK (controller.cell (occupied).roll == 1);
    CHECK_FALSE (controller.cell (unselected).enabled);
    controller.undo();
    CHECK (controller.emptySelection() == blanks);
    CHECK_FALSE (controller.canUndo());
}

TEST_CASE ("Step presets dismiss on clicks elsewhere in the editor", "[native-ui][step-presets]")
{
    PluginProcessor processor;
    const int channels = GENERATE (1, 8);
    REQUIRE (processor.dispatchUiEngineCommand ("channels", { channels }));
    NativeEditor editor (processor);
    editor.setSize (Layout::fullWidth, Layout::fullHeight);
    auto* grid = findPatternGrid (editor);
    juce::Component* inspectorControl = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (auto* inspector = dynamic_cast<PreviewPanel*> (child))
            for (auto* control : inspector->getChildren())
                if (inspector->isVisible() && control->getTitle() == "Selected velocity offset")
                    inspectorControl = control;
    }
    REQUIRE (grid != nullptr);
    REQUIRE (inspectorControl != nullptr);
    REQUIRE_FALSE (inspectorControl->isEnabled());
    const Location edited { grid->layout.channelForTrack (channels == 1 ? 0 : 6), 2 };
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, edited.channel + 1, edited.step + 1, 1, 90 }));
    editor.controller.refresh();
    const auto step = grid->cellBounds (edited).getCentre();
    const auto open = [&]
    {
        const auto press = gridEvent (*grid, step, step, juce::ModifierKeys::rightButtonModifier);
        grid->mouseDown (press);
        editor.mouseDown (press);
        grid->mouseUp (gridEvent (*grid, step, step, 0));
        REQUIRE (grid->hasActiveGesture());
    };
    open();
    auto* menu = grid->openPresetMenu();
    REQUIRE (menu != nullptr);
    REQUIRE (menu->getParentComponent() == &editor);
    CHECK (editor.getLocalBounds().contains (menu->getBounds()));
    CHECK (menu->getY() > editor.getLocalPoint (grid, step).y);
    REQUIRE (menu->getNumChildComponents() > 0);
    for (auto* item : menu->getChildren())
        CHECK (menu->getLocalBounds().contains (item->getBounds()));
    const auto selected = static_cast<size_t> (edited.key());
    editor.controller.selected.set (selected);
    editor.mouseDown (gridEvent (*menu, { 1, 1 }, { 1, 1 }, juce::ModifierKeys::leftButtonModifier));
    CHECK (editor.controller.selected.test (selected));
    editor.mouseDown (gridEvent (*menu->getChildComponent (0), { 1, 1 }, { 1, 1 }, juce::ModifierKeys::leftButtonModifier));
    CHECK (grid->hasActiveGesture());
    editor.mouseDown (gridEvent (editor, { 1, 1 }, { 1, 1 }, juce::ModifierKeys::leftButtonModifier));
    CHECK_FALSE (grid->hasActiveGesture());
    open();
    editor.mouseDown (gridEvent (*inspectorControl, { 1, 1 }, { 1, 1 }, juce::ModifierKeys::leftButtonModifier));
    CHECK_FALSE (grid->hasActiveGesture());
    CHECK (editor.controller.cell (edited).enabled);
    CHECK_FALSE (editor.controller.canUndo());
}

TEST_CASE ("Chance strip click opens the track-coloured Cycle inspector for the selection", "[native-ui][cycle-selection]")
{
    PluginProcessor processor;
    const int track = GENERATE (0, 7);
    const int otherTrack = track == 0 ? 7 : 0;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, track + 1, 3, 1, 85, 60, 4, 9, 1 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, track + 1, 4, 1, 90, 50, 4, 5, 1 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, otherTrack + 1, 3, 1, 90, 50, 4, 5, 1 }));
    NativeEditor editor (processor);
    editor.setSize (Layout::fullWidth, Layout::fullHeight);
    auto& controller = editor.controller;
    controller.layer = Layer::chance;
    controller.drumColors = true;
    const Location first { track, 2 }, clicked { track, 3 }, mixed { otherTrack, 2 };
    controller.selected.set (static_cast<size_t> (first.key()));
    controller.selected.set (static_cast<size_t> (clicked.key()));
    editor.sync();

    auto* grid = findPatternGrid (editor);
    CycleEditor* cycle = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (auto* inspector = dynamic_cast<PreviewPanel*> (child); inspector != nullptr && inspector->isVisible())
            for (auto* control : inspector->getChildren())
                if (auto* candidate = dynamic_cast<CycleEditor*> (control); candidate != nullptr && candidate->isVisible())
                    cycle = candidate;
    }
    REQUIRE (grid != nullptr);
    REQUIRE (cycle != nullptr);
    const auto bounds = grid->cellBounds (clicked);
    const auto point = bounds.getCentre().withY (bounds.getY() + bounds.getHeight() * 0.9f);
    grid->mouseDown (gridEvent (*grid, point, point, juce::ModifierKeys::leftButtonModifier));
    grid->mouseUp (gridEvent (*grid, point, point, 0));
    CHECK (controller.selection() == std::vector { first, clicked });
    CHECK_FALSE (grid->hasActiveGesture());
    CHECK (cycle->isEnabled());
    CHECK_FALSE (controller.canUndo());

    juce::TextButton* firstBeat = nullptr;
    juce::TextButton* secondBeat = nullptr;
    for (auto* child : cycle->getChildren())
        if (auto* beat = dynamic_cast<juce::TextButton*> (child))
        {
            if (beat->getButtonText() == "1") firstBeat = beat;
            if (beat->getButtonText() == "2") secondBeat = beat;
        }
    REQUIRE (firstBeat != nullptr);
    REQUIRE (secondBeat != nullptr);
    const auto beatFill = [firstBeat]
    {
        const auto image = firstBeat->createComponentSnapshot (firstBeat->getLocalBounds());
        return image.getPixelAt (5, image.getHeight() / 2);
    };
    CHECK (beatFill() == Palette::channel (track));
    secondBeat->onClick();
    CHECK (controller.cell (first).cycleMask == 11);
    CHECK (controller.cell (clicked).cycleMask == 11);
    CHECK (controller.cell (mixed).cycleMask == 5);
    controller.undo();
    CHECK (controller.cell (first).cycleMask == 9);
    CHECK (controller.cell (clicked).cycleMask == 5);
    controller.selected.set (static_cast<size_t> (mixed.key()));
    editor.sync();
    CHECK (beatFill() == Palette::accent);
    controller.selected.reset (static_cast<size_t> (mixed.key()));
    controller.drumColors = false;
    editor.sync();
    CHECK (beatFill() == Palette::accent);
}


TEST_CASE ("Selected cells highlight Select on desktop and touch", "[native-ui][selection-heading]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100 }));
    NativeEditor editor (processor);
    const bool compact = GENERATE (false, true);
    if (compact)
        editor.setCompactViewport (true, 814, 409);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.controller.layer = GENERATE (Layer::velocity, Layer::chance);
    auto* grid = findPatternGrid (editor);
    juce::TextButton* velocity = nullptr;
    juce::TextButton* chance = nullptr;
    juce::TextButton* select = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (auto* button = dynamic_cast<juce::TextButton*> (child))
        {
            if (button->getProperties().contains ("layerSegment"))
                (static_cast<int> (button->getProperties()["layerSegment"]) == 0 ? velocity : chance) = button;
            if (button->getProperties().contains ("selectMode")) select = button;
        }
    }
    REQUIRE (grid != nullptr);
    REQUIRE (velocity != nullptr);
    REQUIRE (chance != nullptr);
    REQUIRE (select != nullptr);
    const auto checkSelect = [&]
    {
        CHECK (select->getButtonText() == "Select");
        CHECK (select->getToggleState());
        CHECK_FALSE (velocity->getToggleState());
        CHECK_FALSE (chance->getToggleState());
    };
    const auto point = grid->layout.cell ({ 0, 0 }).getCentre();
    const int shift = compact ? 0 : juce::ModifierKeys::shiftModifier;
    if (compact)
        editor.controller.beginSelect();
    editor.modifierKeysChanged (juce::ModifierKeys (shift));
    grid->mouseDown (gridEvent (*grid, point, point, shift | juce::ModifierKeys::leftButtonModifier));
    grid->mouseUp (gridEvent (*grid, point, point, shift));
    REQUIRE (editor.controller.selected.test (0));
    if (compact)
        editor.controller.endSelect (true, true);
    editor.modifierKeysChanged ({});
    CHECK_FALSE (grid->isSelectMode());
    checkSelect();
    editor.controller.cancelSelect();
    checkSelect();
    editor.controller.inspectorHoverLayer = Layer::chance;
    editor.controller.notify();
    checkSelect();
    editor.controller.inspectorHoverLayer.reset();
    velocity->onClick();
    CHECK (editor.controller.selected.none());
    CHECK (velocity->getToggleState());
    CHECK_FALSE (select->getToggleState());
    editor.controller.selected.set (0);
    editor.controller.notify();
    checkSelect();
    chance->onClick();
    CHECK (editor.controller.selected.none());
    CHECK (chance->getToggleState());
    CHECK_FALSE (select->getToggleState());
    editor.mouseDown (gridEvent (editor, {}, {}, juce::ModifierKeys::leftButtonModifier));
    CHECK (editor.controller.selected.none());
    CHECK (chance->getToggleState());
    CHECK_FALSE (select->getToggleState());
    CHECK_FALSE (velocity->getToggleState());
    CHECK_FALSE (editor.controller.canUndo());
}

TEST_CASE ("Background clicks deselect while grid and nested controls keep the selection", "[native-ui][background-deselect]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90 }));
    NativeEditor editor (processor);
    if (GENERATE (false, true))
        editor.setCompactViewport (true, 814, 409);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    const auto before = processor.editorDocument();
    const auto select = [&]
    {
        editor.controller.selected.set (0);
        editor.controller.selected.set (1);
        editor.controller.notify();
    };
    const auto click = [&] (juce::Component& target)
    {
        const auto point = target.getLocalBounds().toFloat().getCentre();
        editor.mouseDown (gridEvent (target, point, point, juce::ModifierKeys::leftButtonModifier).getEventRelativeTo (&editor));
    };
    select();
    click (editor);
    CHECK (editor.controller.selected.none());
    for (auto* child : editor.getChildren())
    {
        if (dynamic_cast<PreviewPanel*> (child) != nullptr || dynamic_cast<FooterHelp*> (child) != nullptr)
        {
            select();
            click (*child);
            CHECK (editor.controller.selected.none());
        }
    }
    const auto checkControls = [&] (auto&& self, juce::Component& parent) -> void
    {
        for (auto* child : parent.getChildren())
        {
            if (dynamic_cast<juce::Button*> (child) != nullptr || dynamic_cast<ValueControl*> (child) != nullptr
                || dynamic_cast<juce::TextEditor*> (child) != nullptr || dynamic_cast<PatternGrid*> (child) != nullptr
                || child->getTitle() == "Cycle length")
            {
                select();
                click (*child);
                REQUIRE (editor.controller.selected.count() == 2);
                // Events delivered relative to the editor still retain their
                // original nested target, such as a label inside a button.
                juce::Component nested;
                child->addChildComponent (nested);
                click (nested);
                REQUIRE (editor.controller.selected.count() == 2);
            }
            self (self, *child);
        }
    };
    checkControls (checkControls, editor);
    CHECK (processor.editorDocument() == before);
    CHECK_FALSE (editor.controller.canUndo());
}

TEST_CASE ("Clicks on margins around the scaled editor deselect cells", "[native-ui][background-deselect]")
{
    PluginProcessor processor;
    PluginEditor editor (processor);
    NativeEditor* native = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* view = dynamic_cast<NativeEditor*> (child))
            native = view;
    REQUIRE (native != nullptr);
    native->controller.selected.set (0);
    const juce::Point<float> point { 0, 0 };
    editor.mouseDown (gridEvent (editor, point, point, juce::ModifierKeys::leftButtonModifier));
    CHECK (native->controller.selected.none());
    CHECK_FALSE (native->controller.canUndo());
}

TEST_CASE ("Reversed track geometry keeps clicks drags and loop handles on their logical channel", "[native-ui][track-order]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("channels", { 8 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.layout.compact = GENERATE (false, true);
    grid.layout.reverseTracks = true;
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();
    for (int ch = 0; ch < grid.layout.channels; ++ch)
    {
        const Location location { ch, 3 };
        CHECK (grid.layout.at (grid.layout.cell (location).getCentre()) == location);
    }
    CHECK (grid.layout.channelAtY (grid.layout.cellsY() - 1) == -1);
    CHECK (grid.layout.channelAtY (grid.layout.cellsY() + grid.layout.trackHeight() * static_cast<float> (grid.layout.channels)) == -1);
    const auto start = grid.layout.cell ({ 0, 0 }).getCentre();
    const int left = juce::ModifierKeys::leftButtonModifier;
    controller.layer = Layer::chance;
    grid.mouseDown (gridEvent (grid, start, start, left));
    grid.mouseUp (gridEvent (grid, start, start, 0));
    CHECK (controller.cell ({ 0, 0 }).enabled);
    CHECK_FALSE (controller.cell ({ 7, 0 }).enabled);
    controller.layer = Layer::velocity;
    controller.selected.set (0);
    const auto destination = grid.layout.cell ({ 1, 0 }).getCentre();
    REQUIRE (destination.y < start.y);
    grid.mouseDown (gridEvent (grid, start, start, left));
    grid.mouseDrag (gridEvent (grid, destination, start, left, true));
    grid.mouseUp (gridEvent (grid, destination, start, 0, true));
    CHECK_FALSE (controller.cell ({ 0, 0 }).enabled);
    CHECK (controller.cell ({ 1, 0 }).enabled);
    controller.undo();
    CHECK (controller.cell ({ 0, 0 }).enabled);
    if (!grid.layout.compact)
    {
        controller.selected.reset();
        const auto handle = grid.loopHandleBounds (0, false).getCentre();
        const auto moved = handle.translated (grid.layout.cellWidth(), 0);
        grid.mouseDown (gridEvent (grid, handle, handle, left));
        grid.mouseDrag (gridEvent (grid, moved, handle, left, true));
        grid.mouseUp (gridEvent (grid, moved, handle, 0, true));
        CHECK (controller.loop (0).loopStart == 1);
        CHECK (controller.loop (7).loopStart == 0);
    }
}

TEST_CASE ("Native mouse gestures respect thresholds cancellation and one-step undo", "[native-ui]")
{
    PluginProcessor processor;
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();
    const auto start = grid.layout.cell ({ 0, 0 }).getCentre();
    auto down = gridEvent (grid, start, start, juce::ModifierKeys::leftButtonModifier);
    grid.mouseDown (down);
    grid.mouseUp (down);
    REQUIRE (controller.cell ({ 0, 0 }).enabled);
    controller.undo();
    REQUIRE_FALSE (controller.cell ({ 0, 0 }).enabled);
    grid.mouseDown (down);
    grid.mouseDrag (gridEvent (grid, grid.layout.cell ({ 0, 4 }).getCentre(), start, juce::ModifierKeys::leftButtonModifier, true));
    grid.mouseUp (down);
    for (int s = 0; s <= 4; ++s)
        CHECK (controller.cell ({ 0, s }).enabled);
    controller.undo();
    for (int s = 0; s <= 4; ++s)
        CHECK_FALSE (controller.cell ({ 0, s }).enabled);
    CHECK_FALSE (controller.canUndo());
    grid.mouseDown (down);
    grid.mouseDrag (gridEvent (grid, start.translated (0, -20), start, juce::ModifierKeys::leftButtonModifier, true));
    CHECK (controller.cell ({ 0, 0 }).velocity == 113);
    grid.cancelGesture();
    CHECK_FALSE (controller.cell ({ 0, 0 }).enabled);
    const auto beforeRightClick = controller.cell ({ 0, 0 });
    const auto rightClick = gridEvent (grid, start, start, juce::ModifierKeys::rightButtonModifier);
    grid.mouseDown (rightClick);
    grid.mouseUp (rightClick);
    CHECK (controller.cell ({ 0, 0 }) == beforeRightClick);
    CHECK_FALSE (controller.canUndo());
}

TEST_CASE ("Velocity edge hints require a neighboring hit and two active steps inside the loop", "[native-ui]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    const bool leftActive = GENERATE (false, true);
    const bool rightActive = GENERATE (false, true);
    const bool loopStartsHere = GENERATE (false, true);
    const bool distantActive = GENERATE (false, true);
    CAPTURE (leftActive, rightActive, loopStartsHere, distantActive);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, leftActive ? 1 : 0, 90 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 2, rightActive ? 1 : 0, 90 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 6, distantActive ? 1 : 0, 90 }));
    if (loopStartsHere)
        REQUIRE (processor.dispatchUiEngineCommand ("channel_loop_length", { 1, 15, 2 }));
    EditorController controller (processor);
    REQUIRE (controller.cell ({ 0, 0 }).enabled == leftActive);
    REQUIRE (controller.cell ({ 0, 1 }).enabled == rightActive);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();
    const auto bounds = grid.layout.cell ({ 0, 1 });
    const auto edge = juce::Point<float> (loopStartsHere ? grid.loopHandleBounds (0, false).getRight() + 3.0f : bounds.getX(), bounds.getCentreY());
    const auto marker = juce::Point<float> (bounds.getX(), edge.y);
    const auto rippleRegion = juce::Rectangle<float> (68.0f, 68.0f).withCentre (marker).getSmallestIntegerContainer()
                                  .getIntersection (grid.getLocalBounds());
    const auto markerRegion = juce::Rectangle<float> (8.0f, 8.0f).withCentre (marker).getSmallestIntegerContainer()
                                  .translated (-rippleRegion.getX(), -rippleRegion.getY());
    const auto snapshot = [&] { return grid.createComponentSnapshot (rippleRegion); };
    const auto pixelsDiffer = [] (const juce::Image& first, const juce::Image& second, juce::Rectangle<int> area)
    {
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                if (first.getPixelAt (x, y) != second.getPixelAt (x, y))
                    return true;
        return false;
    };
    const auto hidden = snapshot();
    grid.mouseMove (gridEvent (grid, edge.translated (loopStartsHere ? -2.0f : -8.0f, 0), edge, 0));
    juce::Thread::sleep (305);
    const auto visible = snapshot();
    const bool changed = pixelsDiffer (hidden, visible, markerRegion);
    const bool activeLeftInLoop = leftActive && !loopStartsHere;
    const int activeSteps = static_cast<int> (activeLeftInLoop) + static_cast<int> (rightActive) + static_cast<int> (distantActive);
    REQUIRE (changed == (activeSteps >= 2 && (activeLeftInLoop || rightActive)));
    if (changed)
    {
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 1000.0;
        bool animated = false;
        while (!animated && juce::Time::getMillisecondCounterHiRes() < deadline)
        {
            juce::Thread::sleep (20);
            animated = pixelsDiffer (visible, snapshot(), visible.getBounds());
        }
        CHECK (animated);
    }
    for (const float dx : { 8.0f, -8.0f, 2.0f })
    {
        grid.mouseMove (gridEvent (grid, edge.translated (loopStartsHere ? dx * 0.25f : dx, 0), edge, 0));
        grid.sync();
        REQUIRE_FALSE (pixelsDiffer (visible, snapshot(), markerRegion));
    }
    if (changed)
    {
        const auto before = controller.cell ({ 0, 1 });
        grid.mouseDown (gridEvent (grid, edge, edge, juce::ModifierKeys::leftButtonModifier));
        CHECK (grid.velocityDrawingBounds().isEmpty());
        grid.mouseUp (gridEvent (grid, edge, edge, 0));
        REQUIRE_FALSE (grid.velocityDrawingBounds().isEmpty());
        CHECK_FALSE (grid.modButtonBounds (0).isEmpty());
        grid.finishVelocityDrawing();
        CHECK (controller.cell ({ 0, 1 }) == before);
        CHECK_FALSE (controller.canUndo());
    }
    grid.mouseExit (gridEvent (grid, edge, edge, 0));
    REQUIRE_FALSE (pixelsDiffer (hidden, snapshot(), markerRegion));
    if (activeSteps == 1 && !loopStartsHere)
    {
        const int leftButton = juce::ModifierKeys::leftButtonModifier;
        grid.mouseDown (gridEvent (grid, edge, edge, leftButton));
        grid.mouseDrag (gridEvent (grid, edge.translated (0, -12), edge, leftButton, true));
        CHECK (grid.getMouseCursor() != juce::MouseCursor::CrosshairCursor);
        grid.cancelGesture();
    }
}

TEST_CASE ("Loop handles stay on their step boundaries when edge hits shift", "[native-ui][nudge]")
{
    const bool customLoop = GENERATE (false, true);
    const int nudge = GENERATE (-40, 40);
    const int start = customLoop ? 14 : 0;
    const int length = customLoop ? 11 : 16;
    const int end = start + length;
    const Location first { 0, start }, last { 0, end - 2 };
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, customLoop ? 32 : 16 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_loop_length", { 1, length, start + 1 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.layout.wideMode = customLoop;
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    const auto editEdgeHits = [&] (int shift)
    {
        controller.begin ("Edit edge hits");
        controller.editCell (first, Cell { .enabled = true, .nudge = shift });
        controller.editCell (last, Cell { .enabled = true, .roll = 3, .nudge = -shift, .span = 2 });
        controller.commit();
        grid.sync();
    };
    editEdgeHits (0);
    const auto startGrip = grid.loopHandleBounds (0, false);
    const auto endGrip = grid.loopHandleBounds (0, true);
    REQUIRE (startGrip.getRight() == Catch::Approx (grid.layout.cell (first).getX() - Layout::trackVelocityGutter));
    REQUIRE (endGrip.getX() == Catch::Approx (grid.layout.cell ({ 0, end }).getX() + Layout::trackVelocityGutter));

    editEdgeHits (nudge);
    const float shift = static_cast<float> (nudge) * grid.layout.cellWidth() / 100.0f;
    CHECK (grid.cellBounds (first).getX() == Catch::Approx (grid.layout.cell (first).getX() + shift));
    CHECK (grid.cellBounds (last).getRight() == Catch::Approx (grid.layout.cell ({ 0, end }).getX() - shift));
    CHECK (grid.loopHandleBounds (0, false) == startGrip);
    CHECK (grid.loopHandleBounds (0, true) == endGrip);
    CHECK (controller.loop (0) == LoopRange { start, length });
}

TEST_CASE ("Velocity lines can start beside either loop handle", "[native-ui]")
{
    const bool closing = GENERATE (false, true);
    const bool shortened = GENERATE (false, true);
    const int first = shortened ? 2 : 0;
    const int end = shortened ? 12 : 16;
    const int steps = end - first;
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("channel_loop_length", { 1, steps, first + 1 }));
    const int step = closing ? end - 1 : first;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, step + 1, 1, 90 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, closing ? first + 1 : end, 1, 90 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (Layout::fullWidth, 554);
    grid.sync();
    const auto handle = grid.loopHandleBounds (0, closing);
    const auto track = grid.layout.cell ({ 0, step });
    const float seamX = closing ? track.getRight() : track.getX();
    const float gutter = closing ? handle.getX() - seamX : seamX - handle.getRight();
    CHECK (gutter == Catch::Approx (Layout::trackVelocityGutter));
    const auto edge = juce::Point<float> (seamX + (closing ? 5.0f : -5.0f), track.getCentreY());
    const auto seam = juce::Point<float> (seamX, edge.y).roundToInt();
    const auto marker = juce::Rectangle<int> (closing ? seam.x - 7 : seam.x + 3, seam.y - 6, 4, 12);
    const auto snapshot = [&] { return grid.createComponentSnapshot (grid.getLocalBounds()); };
    const auto changedBrightness = [&] (const juce::Image& before, const juce::Image& after)
    {
        float brightest = 0.0f;
        for (int y = marker.getY(); y < marker.getBottom(); ++y)
            for (int x = marker.getX(); x < marker.getRight(); ++x)
                if (const auto pixel = after.getPixelAt (x, y); pixel != before.getPixelAt (x, y))
                    brightest = juce::jmax (brightest, pixel.getPerceivedBrightness());
        return brightest;
    };
    const auto idle = snapshot();
    grid.mouseMove (gridEvent (grid, edge, edge, 0));
    juce::Thread::sleep (305);
    const auto hovered = snapshot();
    CHECK (changedBrightness (idle, hovered) > 0.75f);
    grid.mouseExit (gridEvent (grid, edge, edge, 0));
    CHECK (changedBrightness (idle, snapshot()) == 0.0f);
    const auto destination = grid.layout.cell ({ 0, closing ? end - 3 : first + 3 }).getTopLeft().translated (0, 2);
    const int left = juce::ModifierKeys::leftButtonModifier;
    const auto drawLine = [&] (juce::Point<float> press)
    {
        grid.mouseDown (gridEvent (grid, press, press, left));
        grid.mouseDrag (gridEvent (grid, destination, press, left, true));
        grid.mouseUp (gridEvent (grid, destination, press, 0, true));
        CHECK (controller.cell ({ 0, step }).velocity == 64);
        CHECK (controller.cell ({ 0, step }).enabled);
        CHECK (controller.loop (0).loopStart == first);
        CHECK (controller.loop (0).loopLength == steps);
        controller.undo();
        CHECK (controller.cell ({ 0, step }).velocity == 90);
    };
    drawLine (edge);
    drawLine (edge.withX (seamX + (closing ? -8.0f : 8.0f)));
    // A drag inside the cell still scrubs velocity.
    const auto body = edge.withX (seamX + (closing ? -12.0f : 12.0f));
    const auto raised = body.translated (0, -20.0f);
    grid.mouseDown (gridEvent (grid, body, body, left));
    grid.mouseDrag (gridEvent (grid, raised, body, left, true));
    grid.mouseUp (gridEvent (grid, raised, body, 0, true));
    CHECK (controller.cell ({ 0, step }).velocity > 90);
    CHECK (controller.loop (0).loopLength == steps);

}

TEST_CASE ("Freeform velocity drawing edits only active steps on the focused track", "[native-ui][velocity-draw]")
{
    PluginProcessor processor;
    const int stepCount = GENERATE (16, 64);
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, stepCount }));
    for (const int step : { 2, 4, 6, 8 })
        REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, step, 1, 90 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_loop_length", { 1, 6, 1 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 2, 4, 1, 90 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 8, 4, 1, 90 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();
    const auto startCell = grid.cellBounds ({ 0, 1 });
    const auto edge = juce::Point<float> (startCell.getX(), startCell.getCentreY());
    const auto inactive = controller.cell ({ 0, 2 });
    const auto other = grid.cellBounds ({ 7, 3 }).getCentre();
    const auto snapshot = [&] { return grid.createComponentSnapshot (grid.getLocalBounds()); };
    const auto idle = snapshot();
    const auto firstClick = juce::Time::getCurrentTime();
    const auto tapEdge = [&] (juce::Point<float> point, juce::Time time)
    {
        const auto event = [&] (int modifiers)
        {
            return juce::MouseEvent { juce::Desktop::getInstance().getMainMouseSource(), point, juce::ModifierKeys (modifiers),
                                      1, 0, 0, 0, 0, &grid, &grid, time, point, time, 1, false };
        };
        grid.mouseDown (event (juce::ModifierKeys::leftButtonModifier));
        grid.mouseUp (event (0));
    };

    tapEdge (edge, firstClick);
    CHECK (controller.cell ({ 0, 1 }).enabled);
    CHECK_FALSE (controller.canUndo());
    tapEdge (edge.translated (6.0f, 0.0f), firstClick + juce::RelativeTime::milliseconds (220));
    REQUIRE (controller.editing());
    CHECK (controller.cell ({ 0, 1 }).velocity == 90);
    const auto focused = snapshot();
    const auto pixel = other.roundToInt();
    CHECK (focused.getPixelAt (pixel.x, pixel.y).getPerceivedBrightness()
           < idle.getPixelAt (pixel.x, pixel.y).getPerceivedBrightness());

    const auto drawing = grid.velocityDrawingBounds();
    for (const int step : { 0, 2, 4 })
    {
        const auto slot = grid.layout.cell ({ 0, step }).getCentre();
        const auto drawSlot = slot.withY (drawing.getY() + drawing.getHeight() / 16.0f);
        CHECK (focused.getPixelAt (juce::roundToInt (drawSlot.x), juce::roundToInt (drawSlot.y))
               == idle.getPixelAt (juce::roundToInt (slot.x), juce::roundToInt (slot.y)));
    }
    CHECK (drawing.getHeight() == Catch::Approx (6.0f * grid.layout.trackHeight()));
    CHECK (drawing.getCentreY() == Catch::Approx (grid.layout.cellsY() + 4.0f * grid.layout.trackHeight()));
    const auto high = startCell.getCentre().withY (drawing.getY() + 1.0f);
    const auto endCell = grid.cellBounds ({ 0, 5 });
    const auto low = endCell.getCentre().withY (drawing.getBottom() - 1.0f);
    grid.mouseMove (gridEvent (grid, high, edge, 0));
    CHECK (grid.getMouseCursor() == juce::MouseCursor::CrosshairCursor);
    grid.mouseMove (gridEvent (grid, other, edge, 0));
    CHECK (grid.getMouseCursor() == juce::MouseCursor::NormalCursor);
    const auto trackControls = high.withX (grid.layout.gridLeft() - 8.0f);
    grid.mouseMove (gridEvent (grid, trackControls, edge, 0));
    CHECK (grid.getMouseCursor() == juce::MouseCursor::NormalCursor);
    grid.mouseMove (gridEvent (grid, low, edge, 0));
    CHECK (grid.getMouseCursor() == juce::MouseCursor::CrosshairCursor);
    grid.mouseExit (gridEvent (grid, low, edge, 0));
    CHECK (grid.getMouseCursor() == juce::MouseCursor::NormalCursor);
    CHECK (controller.cell ({ 0, 1 }).velocity == 90);
    CHECK (controller.cell ({ 0, 5 }).velocity == 90);

    const auto press = high.translated (0.0f, 6.0f);
    const int left = juce::ModifierKeys::leftButtonModifier;
    grid.mouseDown (gridEvent (grid, press, press, left));
    grid.mouseDrag (gridEvent (grid, high, press, left, true));
    grid.mouseDrag (gridEvent (grid, low, press, left, true));
    CHECK (controller.cell ({ 0, 1 }).velocity > 120);
    CHECK (controller.cell ({ 0, 3 }).velocity > 60);
    CHECK (controller.cell ({ 0, 3 }).velocity < 70);
    CHECK (controller.cell ({ 0, 5 }).velocity <= 5);
    CHECK (controller.cell ({ 0, 2 }) == inactive);
    const auto barsOnly = snapshot();
    controller.graphicalCellValues = false;
    grid.sync();
    const auto numbered = snapshot();
    const auto labelVisible = [&] (juce::Rectangle<int> area)
    {
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                if (barsOnly.getPixelAt (x, y) != numbered.getPixelAt (x, y))
                    return true;
        return false;
    };
    // At 64 steps the bars are too narrow for text even when values are enabled.
    CHECK (labelVisible (drawing.withX (startCell.getX()).withWidth (startCell.getWidth()).toNearestInt()) == (stepCount == 16));
    CHECK_FALSE (labelVisible (drawing.withX (0).withWidth (drawing.getX() - 16).toNearestInt()));
    CHECK (grid.trackNoteInput (0).isVisible());
    CHECK (grid.trackNoteInput (7).isVisible());
    controller.graphicalCellValues = true;
    grid.sync();
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty() && stepCount == 16)
    {
        auto stream = juce::File (directory).getChildFile ("draw.png").createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (snapshot(), *stream));
    }
    grid.mouseDrag (gridEvent (grid, grid.cellBounds ({ 0, 7 }).getCentre(), press, left, true));
    grid.mouseDrag (gridEvent (grid, other, press, left, true));
    grid.mouseUp (gridEvent (grid, other, press, 0, true));
    CHECK (grid.hasActiveGesture());
    CHECK (controller.cell ({ 0, 7 }).velocity == 90);
    CHECK (controller.cell ({ 1, 3 }).velocity == 90);

    grid.mouseDown (gridEvent (grid, other, other, left));
    grid.mouseUp (gridEvent (grid, other, other, 0));
    CHECK_FALSE (grid.hasActiveGesture());
    CHECK (grid.velocityDrawingBounds().isEmpty());
    CHECK (grid.cellBounds ({ 0, 1 }) == startCell);
    CHECK_FALSE (controller.editing());
    CHECK (controller.cell ({ 1, 3 }).enabled);
    CHECK (controller.cell ({ 7, 3 }).enabled);
    CHECK (controller.cell ({ 7, 3 }).velocity == 90);
    CHECK (snapshot().getPixelAt (pixel.x, pixel.y) == idle.getPixelAt (pixel.x, pixel.y));
    controller.undo();
    for (const int step : { 1, 3, 5, 7 })
        CHECK (controller.cell ({ 0, step }).velocity == 90);
    CHECK_FALSE (controller.canUndo());
}

TEST_CASE ("Holding a split segment selects the span's step without changing it", "[native-ui][split-edits]")
{
    PluginProcessor processor;
    EditorController controller (processor);
    controller.layer = GENERATE (Layer::velocity, Layer::chance);
    const Location step { 0, 4 };
    const Cell original { .enabled = true, .velocity = 84, .roll = 3, .span = 4 };
    controller.begin ("Set up span");
    controller.editCell (step, original);
    controller.commit();
    controller.clearHistory();
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();

    const bool divider = GENERATE (false, true);
    const auto body = grid.layout.cellArtwork (grid.cellBounds (step));
    const auto point = body.getCentre().withX (body.getX() + body.getWidth() * (divider ? 2.0f / 3.0f : 5.0f / 6.0f));
    grid.mouseMove (gridEvent (grid, point, point, 0));
    grid.mouseDown (gridEvent (grid, point, point, juce::ModifierKeys::leftButtonModifier));
    CHECK (controller.selected.none());
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 1600.0;
    while (controller.selected.none() && juce::Time::getMillisecondCounterHiRes() < deadline)
    {
        juce::Thread::sleep (10);
        juce::Timer::callPendingTimersSynchronously();
    }
    const std::vector<Location> expected { step };
    CHECK (controller.selection() == expected);
    grid.mouseUp (gridEvent (grid, point, point, 0));
    CHECK (controller.selection() == expected);
    CHECK (controller.cell (step) == original);
    CHECK_FALSE (controller.canUndo());
}

TEST_CASE ("Tightly packed splits target one cycle strip and still scrub individual probabilities", "[native-ui][split-edits]")
{
    PluginProcessor processor;
    const int steps = GENERATE (16, 64);
    const int splits = steps == 16 ? 3 : 8;
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, steps }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 4, 1, 90, 65, 3, 5, splits }));
    EditorController controller (processor);
    controller.layer = Layer::chance;
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();

    const Location step { 0, 3 };
    const auto original = controller.cell (step);
    const auto bounds = grid.layout.cellArtwork (grid.cellBounds (step));
    const auto point = juce::Point<float> (bounds.getRight() - bounds.getWidth() / (2.0f * static_cast<float> (splits)),
                                          bounds.getY() + bounds.getHeight() * 0.9f);
    const int left = juce::ModifierKeys::leftButtonModifier;
    grid.mouseDown (gridEvent (grid, point, point, left));
    grid.mouseUp (gridEvent (grid, point, point, 0));
    CHECK (controller.selection() == std::vector { step });
    REQUIRE (controller.selectedSplitCycle());
    CHECK (controller.selectedSplitCycle()->index == splits - 1);
    CHECK_FALSE (grid.hasActiveGesture());
    CHECK (controller.cell (step) == original);
    CHECK_FALSE (controller.canUndo());
    controller.selected.reset();
    grid.sync();

    const auto fader = point.withY (bounds.getY() + bounds.getHeight() * 0.3f);
    const auto end = fader.translated (0, 20);
    grid.mouseDown (gridEvent (grid, fader, fader, left));
    grid.mouseDrag (gridEvent (grid, end, fader, left, true));
    grid.mouseUp (gridEvent (grid, end, fader, 0, true));
    const auto& edited = controller.cell (step);
    const int probability = edited.splitGates[static_cast<size_t> (splits - 1)].probability();
    CHECK (probability < 80);
    auto expected = original;
    expected.splitGates[static_cast<size_t> (splits - 1)].setProbability (probability);
    CHECK (edited == expected);
    controller.undo();
    CHECK (controller.cell (step) == original);
}

TEST_CASE ("Velocity line and freeform drawing interpolate individual split hits", "[native-ui][split-edits][velocity-draw]")
{
    const bool freeform = GENERATE (false, true);
    PluginProcessor processor;
    EditorController controller (processor);
    const Location step { 0, 1 };
    Cell original { .enabled = true, .velocity = 84, .roll = 3, .span = 3 };
    original.splitGates[1].setProbability (23);
    controller.begin ("Set up steps");
    controller.editCell (step, original);
    controller.editCell ({ 0, 7 }, Cell { .enabled = true, .velocity = 70 });
    controller.commit();
    controller.clearHistory();
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();
    const auto region = grid.cellBounds (step);
    const auto start = region.getTopLeft().translated (0, 2);
    const auto end = region.getBottomRight().translated (-2, -2);
    const int left = juce::ModifierKeys::leftButtonModifier;
    if (freeform)
    {
        for (int click = 1; click <= 2; ++click)
        {
            grid.mouseDown (gridEvent (grid, start, start, left, false, click));
            grid.mouseUp (gridEvent (grid, start, start, 0, false, click));
        }
        REQUIRE (controller.editing());
    }
    const auto drawStart = freeform ? start.translated (2, 0).withY (grid.velocityDrawingBounds().getY() + 2) : start;
    const auto drawEnd = freeform ? end.withY (grid.velocityDrawingBounds().getBottom() - 2) : end;
    grid.mouseDown (gridEvent (grid, drawStart, drawStart, left));
    grid.mouseDrag (gridEvent (grid, drawEnd, drawStart, left, true));
    grid.mouseUp (gridEvent (grid, drawEnd, drawStart, 0, true));
    if (freeform)
        grid.finishVelocityDrawing();
    const auto changed = controller.cell (step);
    CHECK (changed.velocity == original.velocity);
    CHECK (changed.splitGates == original.splitGates);
    CHECK (changed.splitVelocity (0) > changed.splitVelocity (1));
    CHECK (changed.splitVelocity (1) > changed.splitVelocity (2));
    CHECK (controller.cell ({ 0, 7 }).velocity == 70);
    REQUIRE (controller.canUndo());
    controller.undo();
    CHECK (controller.cell (step) == original);
}

TEST_CASE ("A lone split step accepts velocity lines and sweeps within its painted divisions", "[native-ui][split-edits][velocity-draw]")
{
    const int span = GENERATE (1, 3);
    const int stepCount = GENERATE (16, 64);
    const bool cc = GENERATE (false, true);
    PluginProcessor processor;
    if (cc)
        REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 1, 1, 74, 4, 0 }));
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, stepCount }));
    EditorController controller (processor);
    const Location step { 0, 5 };
    Cell original { .enabled = true, .velocity = 84, .roll = 3, .span = span };
    original.splitGates[1].setProbability (23);
    controller.begin ("Set up split step");
    controller.editCell (step, original);
    controller.commit();
    controller.clearHistory();
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();

    const auto body = grid.layout.cellArtwork (grid.cellBounds (step));
    const float width = body.getWidth() / 3.0f;
    const int left = juce::ModifierKeys::leftButtonModifier;
    SECTION ("A line between two internal dividers edits only the segment between them")
    {
        const juce::Point<float> start { body.getX() + width, body.getY() + 3.0f };
        const juce::Point<float> end { body.getX() + 2.0f * width, body.getY() + 12.0f };
        grid.mouseMove (gridEvent (grid, start, start, 0));
        grid.mouseDown (gridEvent (grid, start, start, left));
        grid.mouseDrag (gridEvent (grid, end, start, left, true));
        grid.mouseUp (gridEvent (grid, end, start, 0, true));
        const auto changed = controller.cell (step);
        CHECK (splitValue (changed, 0, cc) == original.velocity);
        CHECK (splitValue (changed, 1, cc) > original.velocity);
        CHECK (splitValue (changed, 2, cc) == original.velocity);
    }
    SECTION ("A manual drag sweeps from one split body into the next")
    {
        const juce::Point<float> start { body.getX() + 0.5f * width, body.getCentreY() };
        const auto raised = start.translated (0, -12);
        const auto end = start.translated (width, -24);
        grid.mouseDown (gridEvent (grid, start, start, left));
        grid.mouseDrag (gridEvent (grid, raised, start, left, true));
        grid.mouseDrag (gridEvent (grid, end, start, left, true));
        grid.mouseUp (gridEvent (grid, end, start, 0, true));
        const auto changed = controller.cell (step);
        CHECK (splitValue (changed, 0, cc) > original.velocity);
        CHECK (splitValue (changed, 1, cc) > splitValue (changed, 0, cc));
        CHECK (splitValue (changed, 2, cc) == original.velocity);
    }
    SECTION ("A double-click on a divider starts freeform drawing")
    {
        const juce::Point<float> divider { body.getX() + width, body.getCentreY() };
        for (int click = 1; click <= 2; ++click)
        {
            grid.mouseDown (gridEvent (grid, divider, divider, left, false, click));
            grid.mouseUp (gridEvent (grid, divider, divider, 0, false, click));
        }
        REQUIRE (controller.editing());
        const auto drawing = grid.velocityDrawingBounds();
        const auto start = divider.translated (width * 0.5f, 0).withY (drawing.getCentreY());
        const auto end = start.withY (drawing.getY() + 1.0f);
        grid.mouseDown (gridEvent (grid, start, start, left));
        grid.mouseDrag (gridEvent (grid, end, start, left, true));
        grid.mouseUp (gridEvent (grid, end, start, 0, true));
        grid.finishVelocityDrawing();
        const auto changed = controller.cell (step);
        CHECK (splitValue (changed, 0, cc) == original.velocity);
        CHECK (splitValue (changed, 1, cc) > original.velocity);
        CHECK (splitValue (changed, 2, cc) == original.velocity);
    }
    const auto changed = controller.cell (step);
    CHECK (changed.velocity == original.velocity);
    if (cc)
        CHECK (changed.splitVelocities == original.splitVelocities);
    CHECK (changed.splitGates == original.splitGates);
    CHECK_FALSE (controller.cell ({ 0, step.step + 1 }).enabled);
    REQUIRE (controller.canUndo());
    controller.undo();
    CHECK (controller.cell (step) == original);
}

TEST_CASE ("Empty track edges keep normal cell clicking and painting", "[native-ui]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 2, 1, 1, 90 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();
    const int step = GENERATE (0, 3, 15);
    const bool rightEdge = GENERATE (false, true);
    const auto bounds = grid.layout.cell ({ 0, step });
    const float leftEdge = juce::jmax (bounds.getX(), grid.loopHandleBounds (0, false).getRight());
    const float rightEdgeX = juce::jmin (bounds.getRight(), grid.loopHandleBounds (0, true).getX());
    const juce::Point<float> start { rightEdge ? rightEdgeX - 1 : leftEdge + 1, bounds.getCentreY() };
    const int left = juce::ModifierKeys::leftButtonModifier;
    const auto down = gridEvent (grid, start, start, left);
    int endStep = step;
    grid.mouseMove (gridEvent (grid, start, start, 0));
    grid.mouseDown (down);

    SECTION ("Click toggles the cell under the pointer")
    {
        grid.mouseUp (down);
    }
    SECTION ("Drag paints the empty cells")
    {
        endStep = step == 15 ? 12 : step + 3;
        const auto end = grid.layout.cell ({ 0, endStep }).getCentre();
        grid.mouseDrag (gridEvent (grid, end, start, left, true));
        grid.mouseUp (gridEvent (grid, end, start, left, true));
    }
    for (int s = 0; s < grid.layout.steps; ++s)
        CHECK (controller.cell ({ 0, s }).enabled == (s >= juce::jmin (step, endStep) && s <= juce::jmax (step, endStep)));
    CHECK (controller.cell ({ 1, 0 }).enabled);
    REQUIRE (controller.canUndo());
    controller.undo();
    for (int s = 0; s < grid.layout.steps; ++s)
        CHECK_FALSE (controller.cell ({ 0, s }).enabled);
    CHECK_FALSE (controller.canUndo());
}

TEST_CASE ("Velocity edge lines still interpolate beside active cells", "[native-ui]")
{
    PluginProcessor processor;
    for (const int step : { 1, 3, 5 })
        REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, step, 1, 90 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();
    std::array<Cell, 16> before;
    for (int s = 0; s < grid.layout.steps; ++s)
        before[static_cast<size_t> (s)] = controller.cell ({ 0, s });
    const auto track = grid.layout.cell ({ 0, 1 });
    const juce::Point<float> start { track.getX(), track.getBottom() - 99.0f / 126.0f * track.getHeight() };
    const juce::Point<float> end { grid.layout.cell ({ 0, 5 }).getX(), track.getBottom() - 19.0f / 126.0f * track.getHeight() };
    const int left = juce::ModifierKeys::leftButtonModifier;
    grid.mouseDown (gridEvent (grid, start, start, left));
    grid.mouseDrag (gridEvent (grid, end, start, left, true));
    grid.mouseUp (gridEvent (grid, end, start, left, true));
    CHECK (controller.cell ({ 0, 2 }).velocity == 73);
    CHECK (controller.cell ({ 0, 4 }).velocity == 20);
    for (int s = 0; s < grid.layout.steps; ++s)
        CHECK (controller.cell ({ 0, s }).enabled == before[static_cast<size_t> (s)].enabled);
    controller.undo();
    for (int s = 0; s < grid.layout.steps; ++s)
        CHECK (controller.cell ({ 0, s }) == before[static_cast<size_t> (s)]);
}

TEST_CASE ("Velocity lines grab and snap at swung cell edges", "[native-ui][swing-display]")
{
    const bool useTrailingEdge = GENERATE (false, true);
    const float grabOffset = GENERATE (-8.0f, 8.0f);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 90 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 7, 1, 90 }));
    REQUIRE (processor.dispatchUiEngineCommand ("swing", { 80 }));
    REQUIRE (processor.dispatchUiEngineCommand ("swing_subdivision", { 1 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();
    const auto bounds = grid.cellBounds ({ 0, 2 });
    const int firstStep = useTrailingEdge ? 3 : 2;
    const float edgeX = useTrailingEdge ? bounds.getRight() : bounds.getX();
    const float straightX = grid.layout.cell ({ 0, firstStep }).getX();
    REQUIRE (edgeX - straightX > grid.layout.cellWidth() * 0.5f);
    const juce::Point<float> start { edgeX + grabOffset, bounds.getBottom() - 99.0f / 126.0f * bounds.getHeight() };
    const juce::Point<float> end { grid.cellBounds ({ 0, 6 }).getX(), bounds.getBottom() - 19.0f / 126.0f * bounds.getHeight() };
    const int left = juce::ModifierKeys::leftButtonModifier;
    const auto before = processor.editorDocument();
    // Reuse a single stack frame for the large document snapshot across sections.
    const auto unchanged = [&] { return processor.editorDocument() == before; };

    SECTION ("Drawing a line uses the step boundaries at both shifted edges")
    {
        grid.mouseDown (gridEvent (grid, start, start, left));
        grid.mouseDrag (gridEvent (grid, end, start, left, true));
        grid.mouseUp (gridEvent (grid, end, start, 0, true));
        CHECK (controller.cell ({ 0, firstStep }).velocity == 100);
        CHECK (controller.cell ({ 0, 5 }).velocity == 20);
        CHECK (controller.cell ({ 0, 6 }).velocity == 90);
        CHECK_FALSE (controller.cell ({ 0, 5 }).enabled);
        REQUIRE (controller.canUndo());
        controller.undo();
        CHECK (unchanged());
    }
    SECTION ("The old straight edge is available for ordinary cell clicks")
    {
        const juce::Point<float> point { straightX + 1.0f, start.y };
        grid.mouseDown (gridEvent (grid, point, point, left));
        grid.mouseUp (gridEvent (grid, point, point, 0));
        grid.focusLost (juce::Component::focusChangedByMouseClick);
        CHECK_FALSE (controller.cell ({ 0, 2 }).enabled);
        REQUIRE (controller.canUndo());
        controller.undo();
        CHECK (unchanged());
    }
    SECTION ("A click inside the wider drag target still toggles the step")
    {
        const auto point = juce::Point<float> (edgeX + (useTrailingEdge ? -8.0f : 8.0f), start.y);
        grid.mouseDown (gridEvent (grid, point, point, left));
        grid.mouseUp (gridEvent (grid, point, point, 0));
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + juce::MouseEvent::getDoubleClickTimeout() + 150.0;
        while (!controller.canUndo() && juce::Time::getMillisecondCounterHiRes() < deadline)
        {
            juce::Thread::sleep (10);
            juce::Timer::callPendingTimersSynchronously();
        }
        CHECK_FALSE (controller.cell ({ 0, 2 }).enabled);
        REQUIRE (controller.canUndo());
        controller.undo();
        CHECK (unchanged());
    }
}

TEST_CASE ("Cell velocity adjustments follow drag distance from the original value", "[native-ui]")
{
    PluginProcessor processor;
    const int initialVelocity = GENERATE (30, 90, 125);
    const float clickHeight = GENERATE (0.2f, 0.8f);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, initialVelocity }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();
    const auto bounds = grid.layout.cell ({ 0, 0 });
    const juce::Point<float> start { bounds.getCentreX(), bounds.getY() + bounds.getHeight() * clickHeight };
    const int left = juce::ModifierKeys::leftButtonModifier;
    const auto down = gridEvent (grid, start, start, left);
    grid.mouseDown (down);
    grid.mouseDrag (gridEvent (grid, start.translated (0, -20), start, left, true));
    CHECK (controller.cell ({ 0, 0 }).velocity == juce::jmin (127, initialVelocity + 13));
    grid.mouseDrag (gridEvent (grid, start.translated (0, 20), start, left, true));
    CHECK (controller.cell ({ 0, 0 }).velocity == initialVelocity - 13);
    grid.mouseDrag (gridEvent (grid, start, start, left, true));
    CHECK (controller.cell ({ 0, 0 }).velocity == initialVelocity);
    grid.cancelGesture();
    CHECK (controller.cell ({ 0, 0 }).velocity == initialVelocity);
}

TEST_CASE ("Selection preserves the cell display preference and mutes unselected active cells", "[native-ui][render][cell-display]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 70, 80, 3, 2, 4 }));
    EditorController controller (processor);
    controller.graphicalCellValues = GENERATE (false, true);
    controller.layer = GENERATE (Layer::velocity, Layer::chance);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();
    const auto before = grid.createComponentSnapshot (grid.getLocalBounds());
    controller.selectLatched = true;
    controller.selected.set (0);
    grid.sync();
    const auto after = grid.createComponentSnapshot (grid.getLocalBounds());
    for (int step : { 0, 2, 3 })
    {
        INFO ("Step " << step);
        const auto bounds = grid.cellBounds ({ 0, step }).reduced (8).getSmallestIntegerContainer();
        bool identical = true;
        for (int y = bounds.getY(); y < bounds.getBottom(); ++y)
            for (int x = bounds.getX(); x < bounds.getRight(); ++x)
                identical = identical && before.getPixelAt (x, y) == after.getPixelAt (x, y);
        CHECK (identical == (step != 2));
    }
}

TEST_CASE ("Muted steps fade toward the empty grid in every layer", "[native-ui][render]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 100, 80, 3, 2, 3 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    const Location step { 0, 2 };
    const auto crop = grid.layout.cell (step).getSmallestIntegerContainer();
    const auto capture = [&] { grid.sync(); return grid.createComponentSnapshot (crop); };
    const auto distance = [] (const juce::Image& a, const juce::Image& b)
    {
        int sum = 0;
        for (int y = 0; y < a.getHeight(); ++y)
            for (int x = 0; x < a.getWidth(); ++x)
            {
                const auto ca = a.getPixelAt (x, y), cb = b.getPixelAt (x, y);
                sum += std::abs (ca.getRed() - cb.getRed()) + std::abs (ca.getGreen() - cb.getGreen()) + std::abs (ca.getBlue() - cb.getBlue());
            }
        return sum;
    };
    controller.layer = GENERATE (Layer::velocity, Layer::chance, Layer::nudge, Layer::roll, Layer::cycle);
    const auto on = capture();
    REQUIRE (processor.dispatchUiEngineCommand ("source_channel_mute", { 1, 1, true }));
    controller.refresh();
    const auto muted = capture();
    CHECK (controller.cell (step).enabled);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 0 }));
    controller.refresh();
    const auto empty = capture();
    const int mutedContrast = distance (muted, empty);
    CHECK (mutedContrast > 0);
    CHECK (mutedContrast * 4 < distance (on, empty));
}

TEST_CASE ("Cells outside a channel loop are completely invisible in every layer", "[native-ui][render][loop-visibility]")
{
    PluginProcessor processor;
    for (const int step : { 1, 4, 8 })
        REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, step, 1, 90, 60, 4, 5, 3 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_loop_length", { 1, 4, 3 }));
    EditorController controller (processor);
    controller.layer = GENERATE (Layer::velocity, Layer::chance, Layer::nudge, Layer::roll, Layer::cycle);
    controller.selected.set (0);
    controller.selected.set (7);
    PatternGrid grid (controller);
    grid.layout.compact = GENERATE (false, true);
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();
    const auto before = processor.editorDocument();
    const auto rendered = grid.createComponentSnapshot (grid.getLocalBounds());
    const auto backdrop = Palette::shell.interpolatedWith (Palette::app, 0.28f);
    for (const int step : { 0, 7, 10 })
    {
        const auto area = grid.cellBounds ({ 0, step }).reduced (3).getSmallestIntegerContainer();
        bool invisible = true;
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                invisible = invisible && rendered.getPixelAt (x, y) == backdrop;
        INFO ("Step " << step + 1);
        CHECK (invisible);
    }
    const auto visible = grid.cellBounds ({ 0, 3 }).getCentre().toInt();
    CHECK (rendered.getPixelAt (visible.x, visible.y) != backdrop);
    CHECK (controller.cell ({ 0, 0 }).enabled);
    CHECK (controller.cell ({ 0, 7 }).enabled);
    CHECK (processor.editorDocument() == before);
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        auto stream = juce::File (directory).getChildFile ("loop-visibility-" + juce::String (grid.layout.compact ? "compact-" : "desktop-") + juce::String (static_cast<int> (controller.layer)) + ".png").createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (rendered, *stream));
    }
}

TEST_CASE ("Single velocity drags draw across the track in one gesture", "[native-ui]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 70, 80, 3, 2, 4 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();
    std::array<Cell, 5> before;
    for (int s = 0; s < 5; ++s)
        before[static_cast<size_t> (s)] = controller.cell ({ 0, s });
    const auto start = grid.layout.cell ({ 0, 0 }).getCentre();
    const int left = juce::ModifierKeys::leftButtonModifier;
    const auto down = gridEvent (grid, start, start, left);
    auto dragTo = [&] (int step, float dy)
    {
        grid.mouseDrag (gridEvent (grid, { grid.layout.cell ({ 0, step }).getCentreX(), start.y + dy }, start, left, true));
    };
    grid.mouseDown (down);
    dragTo (0, -20);
    REQUIRE (controller.cell ({ 0, 0 }).velocity == 113);
    dragTo (4, -40);
    for (int s = 0; s <= 4; ++s)
    {
        auto expected = before[static_cast<size_t> (s)];
        expected.enabled = true;
        if (expected.roll == 1)
            expected.velocity = jsRound (113.0 + s * 3.5);
        else
        {
            const auto body = grid.layout.cellArtwork (grid.cellBounds ({ 0, s }));
            const float endX = grid.layout.cell ({ 0, 4 }).getCentreX();
            for (int part = 0; part < expected.roll; ++part)
            {
                const float x = body.getX() + body.getWidth() * (static_cast<float> (part) + 0.5f) / static_cast<float> (expected.roll);
                expected.setSplitVelocity (part, jsRound (113.0f + 14.0f * (x - start.x) / (endX - start.x)));
            }
        }
        CHECK (controller.cell ({ 0, s }) == expected);
    }
    dragTo (1, -40);
    for (int s = 1; s <= 4; ++s)
    {
        const auto cell = controller.cell ({ 0, s });
        for (int part = 0; part < cell.roll; ++part)
            CHECK (cell.splitVelocity (part) == 127);
    }
    CHECK (controller.cell ({ 0, 0 }).velocity == 113);
    CHECK_FALSE (controller.cell ({ 1, 1 }).enabled);

    SECTION ("Release and undo restores every touched cell")
    {
        grid.mouseUp (down);
        controller.undo();
    }
    SECTION ("Cancellation restores every touched cell")
    {
        grid.cancelGesture();
    }
    for (int s = 0; s < 5; ++s)
        CHECK (controller.cell ({ 0, s }) == before[static_cast<size_t> (s)]);
    CHECK_FALSE (controller.canUndo());
}

TEST_CASE ("Velocity sweeps stay inside the starting track loop", "[native-ui]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("channel_loop_length", { 1, 3, 2 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();
    const auto start = grid.layout.cell ({ 0, 2 }).getCentre();
    const int left = juce::ModifierKeys::leftButtonModifier;
    const auto down = gridEvent (grid, start, start, left);
    grid.mouseDown (down);
    grid.mouseDrag (gridEvent (grid, start.translated (0, -20), start, left, true));
    grid.mouseDrag (gridEvent (grid, { grid.layout.cell ({ 0, 8 }).getCentreX(), start.y - 20 }, start, left, true));
    grid.mouseDrag (gridEvent (grid, { grid.layout.cell ({ 0, 0 }).getCentreX(), start.y - 20 }, start, left, true));
    grid.mouseUp (down);
    for (int s = 0; s < grid.layout.steps; ++s)
    {
        CHECK (controller.cell ({ 0, s }).enabled == (s >= 1 && s <= 3));
        if (s >= 1 && s <= 3)
            CHECK (controller.cell ({ 0, s }).velocity == 113);
    }
}

TEST_CASE ("Grid clicks switch or clear the selection without editing cells", "[native-ui][grid-selection]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 6, 1, 90 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();
    const Location selected { 0, 0 }, other { 0, 4 }, neighbor { 0, 5 };
    const auto point = grid.layout.cell (other).getCentre();
    const int left = juce::ModifierKeys::leftButtonModifier;
    auto click = [&] (juce::Point<float> position, int modifiers)
    {
        const auto event = gridEvent (grid, position, position, modifiers);
        grid.mouseDown (event);
        grid.mouseUp (event);
    };

    SECTION ("Enabled cells replace the selection and empty cells clear it")
    {
        const bool enabled = GENERATE (false, true);
        controller.layer = GENERATE (Layer::velocity, Layer::chance);
        if (enabled)
        {
            REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 5, 1, 85 }));
            controller.refresh();
        }
        const auto bounds = grid.cellBounds (other);
        const bool nearEdge = GENERATE (false, true);
        const juce::Point<float> position { nearEdge ? bounds.getRight() - 1.0f : bounds.getCentreX(), bounds.getCentreY() };
        const auto before = snapshotEditorDocument (processor);
        controller.selected.set (static_cast<size_t> (selected.key()));
        controller.selected.set (static_cast<size_t> (neighbor.key()));
        click (position, left);
        if (enabled)
            CHECK (controller.selection() == std::vector<Location> { other });
        else
            CHECK (controller.selected.none());
        CHECK (controller.cell (other).enabled == enabled);
        CHECK (*snapshotEditorDocument (processor) == *before);
        CHECK_FALSE (controller.canUndo());
    }
    SECTION ("Clearing the selection on an empty cell does not begin a paint or value drag")
    {
        const auto before = snapshotEditorDocument (processor);
        controller.selected.set (static_cast<size_t> (selected.key()));
        grid.mouseDown (gridEvent (grid, point, point, left));
        grid.mouseDrag (gridEvent (grid, grid.layout.cell ({ 0, 6 }).getCentre(), point, left, true));
        grid.mouseUp (gridEvent (grid, point, point, 0, true));
        CHECK (controller.selected.none());
        CHECK (*snapshotEditorDocument (processor) == *before);
        CHECK_FALSE (controller.canUndo());
    }
    SECTION ("Clicking the only selected hit removes the hit and its selection")
    {
        controller.selected.set (static_cast<size_t> (neighbor.key()));
        click (grid.cellBounds (neighbor).getCentre(), left);
        CHECK_FALSE (controller.cell (neighbor).enabled);
        CHECK (controller.selected.none());
        controller.undo();
        CHECK (controller.cell (neighbor).enabled);
    }
    SECTION ("Grid background clears the selection")
    {
        const auto before = snapshotEditorDocument (processor);
        controller.selected.set (static_cast<size_t> (selected.key()));
        click ({ point.x, grid.layout.cellsY() - 1.0f }, left);
        CHECK (controller.selected.none());
        CHECK (*snapshotEditorDocument (processor) == *before);
        CHECK_FALSE (controller.canUndo());
    }
    SECTION ("Shift-click toggles active cells and clears selection on empty cells")
    {
        const int shiftClick = left | juce::ModifierKeys::shiftModifier;
        controller.selected.set (static_cast<size_t> (selected.key()));
        click (grid.layout.cell (neighbor).getCentre(), shiftClick);
        CHECK (controller.selected.count() == 2);
        click (grid.layout.cell (neighbor).getCentre(), shiftClick);
        CHECK (controller.selection() == std::vector<Location> { selected });
        click (point, shiftClick);
        CHECK (controller.selected.none());
        CHECK_FALSE (controller.cell (other).enabled);
        CHECK_FALSE (controller.canUndo());
    }
}

TEST_CASE ("Dragging from a dense grid track gutter requires Shift or Select", "[native-ui][grid-selection]")
{
    PluginProcessor processor;
    const int steps = GENERATE (32, 64);
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, steps }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();
    const auto first = grid.layout.cell ({ 0, 2 });
    const juce::Point<float> start { first.getCentreX(), first.getY() - 4.0f };
    const auto end = grid.layout.cell ({ 2, 7 }).getCentre();
    REQUIRE_FALSE (grid.layout.at (start).valid());
    const auto before = processor.editorDocument();
    const auto drag = [&] (int modifiers)
    {
        const auto held = modifiers | juce::ModifierKeys::leftButtonModifier;
        grid.mouseDown (gridEvent (grid, start, start, held));
        grid.mouseDrag (gridEvent (grid, end, start, held, true));
        grid.mouseUp (gridEvent (grid, end, start, modifiers, true));
    };
    drag (0);
    CHECK (controller.selected.none());
    controller.selectLatched = GENERATE (false, true);
    drag (controller.selectLatched ? 0 : juce::ModifierKeys::shiftModifier);
    CHECK (controller.selected.test (static_cast<size_t> (Location { 1, 4 }.key())));
    CHECK (processor.editorDocument() == before);
    CHECK_FALSE (controller.canUndo());
}

TEST_CASE ("Clicking selected cells fills blanks then clears the selection in single undo steps", "[native-ui][selection-fill]")
{
    PluginProcessor processor;
    const bool mixed = GENERATE (false, true);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 5, mixed ? 1 : 0, 90, 60, 4, 5, 3 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 2, 5, 0, 70, 80, 3, 2, 4 }));
    EditorController controller (processor);
    controller.layer = GENERATE (Layer::velocity, Layer::chance);
    PatternGrid grid (controller);
    grid.layout.compact = GENERATE (false, true);
    grid.setSize (1338, 554);
    grid.sync();
    const std::array<Location, 3> cells { Location { 0, 4 }, Location { 1, 4 }, Location { 2, 4 } };
    std::array<Cell, 3> before;
    for (size_t i = 0; i < cells.size(); ++i)
    {
        before[i] = controller.cell (cells[i]);
        controller.selected.set (static_cast<size_t> (cells[i].key()));
    }
    const auto selection = controller.selected;
    const auto untouched = controller.cell ({ 3, 4 });
    const auto anchor = cells[GENERATE (size_t { 0 }, size_t { 1 })];
    const auto position = grid.layout.cell (anchor).getCentre();
    const auto click = [&]
    {
        grid.mouseDown (gridEvent (grid, position, position, juce::ModifierKeys::leftButtonModifier));
        grid.mouseUp (gridEvent (grid, position, position, 0));
    };
    const auto check = [&] (bool enabled, bool original)
    {
        for (size_t i = 0; i < cells.size(); ++i)
        {
            const auto expected = original || (enabled && before[i].enabled) ? before[i] : Cell { .enabled = enabled };
            CHECK (controller.cell (cells[i]) == expected);
        }
        CHECK (controller.selected == selection);
        CHECK (controller.cell ({ 3, 4 }) == untouched);
    };
    click();
    check (true, false);
    click();
    check (false, false);
    controller.undo();
    check (true, false);
    controller.undo();
    check (false, true);
    CHECK_FALSE (controller.canUndo());
    controller.redo();
    check (true, false);
    controller.redo();
    check (false, false);
}

TEST_CASE ("Bulk selection clears on a plain grid click without editing cells", "[native-ui][selection-fill]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, 48 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_loop_length", { 1, 48, 1 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 5, 1, 90 }));
    NativeEditor editor (processor);
    editor.controller.layer = Layer::chance;
    editor.setSize (Layout::fullWidth, juce::roundToInt (editor.layout.height()));
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid != nullptr);

    const bool marquee = GENERATE (false, true);
    const bool enabled = GENERATE (false, true);
    constexpr int left = juce::ModifierKeys::leftButtonModifier;
    const auto before = processor.editorDocument();
    if (marquee)
    {
        editor.controller.selectLatched = true;
        const auto from = grid->layout.cell ({ 0, 0 }).getCentre();
        const auto to = grid->layout.cell ({ 3, 9 }).getCentre();
        grid->mouseDown (gridEvent (*grid, from, from, left));
        grid->mouseDrag (gridEvent (*grid, to, from, left));
        grid->mouseUp (gridEvent (*grid, to, from, 0));
    }
    else
    {
        REQUIRE (editor.keyPressed (juce::KeyPress ('A', juce::ModifierKeys::commandModifier, 'a')));
        CHECK (editor.controller.selected.test (static_cast<size_t> (Location { 0, 47 }.key())));
    }
    REQUIRE (editor.controller.selected.count() >= 16);

    const auto point = grid->layout.cell ({ 0, enabled ? 4 : 2 }).getCentre();
    grid->mouseDown (gridEvent (*grid, point, point, left));
    grid->mouseUp (gridEvent (*grid, point, point, 0));
    CHECK (editor.controller.selected.none());
    CHECK_FALSE (editor.controller.selectLatched);
    CHECK (processor.editorDocument() == before);
    CHECK_FALSE (editor.controller.canUndo());
    REQUIRE (editor.keyPressed (juce::KeyPress ('A', juce::ModifierKeys::commandModifier, 'a')));
    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK (editor.controller.selected.none());
}

TEST_CASE ("Host replacement invalidates undo before the next timer tick", "[native-ui]")
{
    PluginProcessor processor;
    EditorController editor (processor);
    editor.begin ("Edit");
    Cell c;
    c.enabled = true;
    editor.editCell ({ 0, 0 }, c);
    editor.commit();
    processor.resetProject();
    editor.undo();
    CHECK_FALSE (editor.canUndo());
    CHECK_FALSE (editor.canRedo());
    CHECK_FALSE (editor.cell ({ 0, 0 }).enabled);
}

TEST_CASE ("Native dense layouts render selection cycles and scaling", "[native-ui][render]")
{
    PluginProcessor processor;
    const int steps = GENERATE (32, 64);
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, steps }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_playback_mode", { 1, "reverse_ping_pong" }));
    REQUIRE (processor.dispatchUiEngineCommand ("source_channel_mute", { 1, 2, true }));
    for (int ch = 0; ch < 8; ++ch)
        for (int step = 0; step < steps; ++step)
            REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, ch + 1, step + 1, step % 3 != 1 ? 1 : 0, 50 + step, 60 + step % 32, 4, 5, 1 << (step % 4) }));
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    for (int scale : { 50, 100, 120 })
    for (auto layer : { Layer::velocity, Layer::chance })
    {
        processor.setProjectUiScalePercent (scale);
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
        auto* view = dynamic_cast<NativeEditor*> (editor->getChildComponent (0));
        REQUIRE (view != nullptr);
        const auto cell = view->layout.cell ({ 0, steps - 1 });
        CHECK (cell.getHeight() == Catch::Approx (view->layout.trackHeight()));
        CHECK (view->layout.at (cell.getTopLeft().translated (2.0f, 2.0f)) == Location { 0, steps - 1 });
        view->controller.selected.set (0);
        view->controller.selected.set (2);
        view->controller.layer = layer;
        view->sync();
        auto image = editor->createComponentSnapshot (editor->getLocalBounds());
        REQUIRE (image.isValid());
        CHECK (editor->getWidth() == juce::roundToInt (view->layout.width() * UiScale::factor (scale)));
        if (directory.isNotEmpty())
        {
            auto stream = juce::File (directory).getChildFile ("native-" + juce::String (steps) + "-" + juce::String (scale) + "-"
                                                              + juce::String (static_cast<int> (layer)) + ".png").createOutputStream();
            REQUIRE (stream != nullptr);
            REQUIRE (juce::PNGImageFormat().writeImageToStream (image, *stream));
        }
    }
}

TEST_CASE ("Branding drag crosshairs move to each control's limits and disappear on release", "[native-ui][accent][render]")
{
    const juce::String title = GENERATE ("Background tone", "Text brightness", "Orange accent", "Blue accent");
    const bool verticalOnly = title == "Text brightness";
    const auto restoreBackground = Palette::backgroundTone();
    const int restoreText = Palette::textBrightness();
    const juce::ScopeGuard restore { [&]
    {
        Palette::setBackgroundTone (restoreBackground);
        Palette::setTextBrightness (restoreText);
    } };
    Palette::setBackgroundTone ({ 0, 0 });
    Palette::setTextBrightness (0);

    AccentWordmark wordmark;
    wordmark.setSize (240, 140);
    wordmark.setVisible (true);
    juce::Component* control = nullptr;
    for (auto* child : wordmark.getChildren())
        if (child->getTitle() == title)
            control = child;
    REQUIRE (control != nullptr);
    Palette::BackgroundTone tone {};
    int brightness = 0;
    std::optional<juce::Colour> accent;
    wordmark.onBackgroundToneEdited = [&tone] (auto value) { tone = value; };
    wordmark.onTextBrightnessEdited = [&brightness] (int value) { brightness = value; };
    wordmark.onAccentColourEdited = [&accent] (bool, auto value) { accent = value; };

    const auto origin = control->getLocalBounds().getCentre().toFloat();
    const auto image = [&] { return wordmark.createComponentSnapshot (wordmark.getLocalBounds()); };
    const auto idle = image();
    const auto colourAt = [] (const juce::Image& capture, juce::Point<int> point) { return capture.getPixelAt (point.x, point.y); };
    constexpr int down = juce::ModifierKeys::leftButtonModifier;
    control->mouseDown (gridEvent (*control, origin, origin, down));

    const auto upper = juce::Point<int> { verticalOnly ? 120 : 230, 10 };
    const auto lower = juce::Point<int> { verticalOnly ? 120 : 10, 130 };
    control->mouseDrag (gridEvent (*control, origin.translated (400, -400), origin, down, true));
    const auto atUpper = image();
    CHECK (colourAt (atUpper, upper) != colourAt (idle, upper));
    const auto maximumTone = tone;
    const auto maximumText = brightness;
    const auto maximumAccent = accent;
    control->mouseDrag (gridEvent (*control, origin.translated (700, -700), origin, down, true));
    CHECK (colourAt (image(), upper) == colourAt (atUpper, upper));
    CHECK (tone == maximumTone);
    CHECK (brightness == maximumText);
    CHECK (accent == maximumAccent);

    control->mouseDrag (gridEvent (*control, origin.translated (-400, 400), origin, down, true));
    const auto atLower = image();
    CHECK (colourAt (atLower, lower) != colourAt (idle, lower));
    CHECK (colourAt (atLower, upper) != colourAt (atUpper, upper));
    if (verticalOnly)
        CHECK (brightness == Palette::minimumTextBrightness);
    else if (title == "Background tone")
        CHECK (tone == Palette::BackgroundTone { -Palette::backgroundToneLimit, -Palette::backgroundToneLimit });
    else
    {
        REQUIRE (accent.has_value());
        CHECK (accent->getLightness() == Catch::Approx (0.20f).margin (0.004f));
    }
    control->mouseUp (gridEvent (*control, origin.translated (-400, 400), origin, 0, true));
    const auto released = image();
    CHECK (colourAt (released, lower) == colourAt (idle, lower));
    CHECK (colourAt (released, upper) == colourAt (idle, upper));
}

TEST_CASE ("Dragging S adjusts and persists text brightness without opening Generate", "[native-ui][text-brightness]")
{
    struct RestoreBrightness
    {
        int previous = Palette::textBrightness();
        ~RestoreBrightness() { Palette::setTextBrightness (previous); }
    } restore;
    juce::TemporaryFile settings (".settings");
    juce::PropertiesFile::Options options;
    options.millisecondsBeforeSaving = -1;
    const auto preferences = std::make_shared<juce::PropertiesFile> (settings.getFile(), options);
    PluginProcessor processor;
    NativeEditor editor (processor, preferences);
    editor.setSize (Layout::fullWidth, Layout::fullHeight);

    PreviewPanel* inspector = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* candidate = dynamic_cast<PreviewPanel*> (child))
            inspector = candidate;
    REQUIRE (inspector != nullptr);
    AccentWordmark* wordmark = nullptr;
    for (auto* child : inspector->getChildren())
        if (auto* candidate = dynamic_cast<AccentWordmark*> (child))
            wordmark = candidate;
    REQUIRE (wordmark != nullptr);
    auto* brightness = inspector->getComponentAt (wordmark->getBounds().getCentre());
    REQUIRE (brightness != nullptr);
    REQUIRE (brightness->getTitle() == "Text brightness");
    CHECK (Palette::textBrightness() == 0);
    CHECK (Palette::white == juce::Colour (0xffc7c7c7));
    CHECK (Palette::text.isOpaque());
    CHECK (Palette::muted.isOpaque());
    const auto renderS = []
    {
        juce::Image image (juce::Image::ARGB, 300, 140, true);
        juce::Graphics graphics (image);
        AccentWordmark::paintBranding (graphics, image.getBounds().toFloat());
        return image.getPixelAt (145, 110);
    };
    const auto defaultS = renderS();
    REQUIRE (defaultS.isOpaque());
    const std::array defaultColours { Palette::white, Palette::text, Palette::muted };

    const auto origin = brightness->getLocalBounds().toFloat().getCentre();
    const auto gesture = [brightness, origin] (float y, int modifiers)
    {
        return gridEvent (*brightness, origin.translated (0, y), origin, modifiers, y != 0.0f);
    };
    constexpr int down = juce::ModifierKeys::leftButtonModifier;
    brightness->mouseDown (gesture (0, down));
    brightness->mouseDrag (gesture (120, down));
    CHECK (Palette::textBrightness() == -40);
    const std::array darkestColours { Palette::white, Palette::text, Palette::muted };
    for (size_t i = 0; i < defaultColours.size(); ++i)
        CHECK (darkestColours[i].getRed() == Catch::Approx (static_cast<float> (defaultColours[i].getRed()) * 0.685f).margin (1));
    CHECK (renderS().getPerceivedBrightness() == Catch::Approx (defaultS.getPerceivedBrightness() * 0.685f).margin (0.01));
    brightness->mouseDrag (gesture (-120, down));
    CHECK (Palette::textBrightness() == 100);
    CHECK (Palette::white == juce::Colours::white);
    CHECK (renderS().getPerceivedBrightness() > defaultS.getPerceivedBrightness());
    brightness->mouseUp (gesture (-120, 0));
    CHECK_FALSE (editor.layout.randomVisible);
    CHECK (juce::PropertiesFile (settings.getFile(), options).getIntValue ("textBrightness") == 100);
    editor.controller.undo();
    CHECK (Palette::textBrightness() == 0);
    editor.controller.redo();
    CHECK (Palette::textBrightness() == 100);
    brightness->mouseDoubleClick (gesture (0, down));
    CHECK (Palette::textBrightness() == 0);
    CHECK_FALSE (processor.isDocumentModified());
}

TEST_CASE ("Selected value controls temporarily switch the editing layer", "[native-ui]")
{
    PluginProcessor processor;
    EditorController controller (processor);
    PreviewPanel panel (controller);
    for (auto* child : panel.getChildren())
    {
        auto* control = dynamic_cast<ValueControl*> (child);
        if (control == nullptr || (control->caption != "Velocity" && control->caption != "Prob" && control->caption != "Split"))
            continue;

        for (auto original : { Layer::velocity, Layer::chance })
        {
            controller.layer = original;
            control->onBegin();
            const auto expected = control->caption == "Velocity" ? Layer::velocity : control->caption == "Prob" ? Layer::chance : Layer::roll;
            CHECK (controller.layer == expected);
            control->onEnd();
            CHECK (controller.layer == original);
        }
    }
}

TEST_CASE ("Inspector offsets follow vertical mouse drags in both layouts", "[native-ui][inspector-drag]")
{
    const bool compact = GENERATE (false, true);
    const auto layer = GENERATE (Layer::velocity, Layer::chance);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 70, 60 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 2, 1, 90, 80 }));
    EditorController controller (processor);
    const Location splitStep { 0, 1 };
    auto split = controller.cell (splitStep);
    split.roll = 3;
    split.setSplitVelocity (0, 120);
    split.splitGates[0].setProbability (5);
    split.splitGates[1].setProbability (96);
    controller.begin ("Set up split hits");
    controller.editCell (splitStep, split);
    controller.commit();
    controller.clearHistory();
    controller.selected.set (0);
    controller.selected.set (1);
    PreviewPanel panel (controller);
    panel.setSize (1100, 100);
    panel.setInspectorBounds (panel.getLocalBounds());
    panel.setCompact (compact);
    panel.sync();
    const auto title = layer == Layer::velocity ? "Selected velocity offset" : "Selected probability offset";
    ValueControl* adjustment = nullptr;
    for (auto* child : panel.getChildren())
        if (child->getTitle() == title)
            adjustment = dynamic_cast<ValueControl*> (child);
    REQUIRE (adjustment != nullptr);
    REQUIRE (adjustment->isEnabled());
    CHECK (adjustment->showAdjustmentArrows);
    const auto first = controller.cell ({ 0, 0 });
    const auto second = controller.cell ({ 0, 1 });
    const auto start = adjustment->getLocalBounds().toFloat().getCentre();
    const int left = juce::ModifierKeys::leftButtonModifier;
    adjustment->mouseDown (gridEvent (*adjustment, start, start, left));
    const auto dragTo = [&] (juce::Point<float> point)
    {
        adjustment->mouseDrag (gridEvent (*adjustment, point, start, left, true));
    };
    const auto checkOffset = [&] (int offset)
    {
        CHECK (controller.cell ({ 0, 0 }) == withValue (first, layer, cellValue (first, layer) + offset));
        auto expected = withValue (second, layer, cellValue (second, layer) + offset);
        if (layer == Layer::velocity)
            expected.setSplitVelocity (0, std::clamp (120 + offset, 1, 127));
        else
        {
            expected.splitGates[0].setProbability (std::clamp (5 + offset, 0, 100));
            expected.splitGates[1].setProbability (std::clamp (96 + offset, 0, 100));
            expected.splitGates[2].setProbability (std::clamp (100 + offset, 0, 100));
        }
        CHECK (controller.cell (splitStep) == expected);
    };
    dragTo (start.translated (44, 0));
    checkOffset (0);
    dragTo (start.translated (0, -44));
    checkOffset (10);
    dragTo (start.translated (44, 0));
    checkOffset (0);
    const auto end = start.translated (0, 44);
    dragTo (end);
    checkOffset (-10);
    adjustment->mouseUp (gridEvent (*adjustment, end, start, 0, true));
    REQUIRE (controller.canUndo());
    controller.undo();
    checkOffset (0);
}

TEST_CASE ("Option temporarily shows Chance while the button preserves its latch", "[native-ui]")
{
    PluginProcessor processor;
    NativeEditor editor (processor);
    auto* grid = findPatternGrid (editor);
    GestureButton* toggle = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (auto* button = dynamic_cast<GestureButton*> (child); button && button->getProperties().contains ("layerSegment") && static_cast<int> (button->getProperties()["layerSegment"]) == 1)
            toggle = button;
    }
    REQUIRE (grid != nullptr);
    REQUIRE (toggle != nullptr);
    CHECK_FALSE (toggle->getToggleState());
    grid->modifierKeysChanged (juce::ModifierKeys (juce::ModifierKeys::altModifier));
    CHECK (grid->displayLayer() == Layer::chance);
    CHECK (toggle->getToggleState());
    CHECK (toggle->getTitle() == "Chance editing layer");
    CHECK (editor.controller.layer == Layer::velocity);
    editor.sync();
    CHECK (grid->displayLayer() == Layer::chance);
    CHECK (toggle->getToggleState());
    grid->modifierKeysChanged ({});
    CHECK (grid->displayLayer() == Layer::velocity);
    CHECK_FALSE (toggle->getToggleState());
    const auto position = grid->layout.cell ({ 0, 0 }).getCentre();
    grid->mouseMove (gridEvent (*grid, position, position, juce::ModifierKeys::altModifier));
    CHECK (toggle->getToggleState());
    grid->mouseMove (gridEvent (*grid, position, position, 0));
    CHECK_FALSE (toggle->getToggleState());
    CHECK (editor.controller.layer == Layer::velocity);
    const auto buttonPosition = toggle->getLocalBounds().toFloat().getCentre();
    const auto press = gridEvent (*toggle, buttonPosition, buttonPosition, juce::ModifierKeys::leftButtonModifier);
    toggle->mouseDown (press);
    CHECK (grid->displayLayer() == Layer::chance);
    const juce::MouseEvent release { press.source, buttonPosition, {}, 1, 0, 0, 0, 0,
        toggle, toggle, press.eventTime + juce::RelativeTime::milliseconds (400), buttonPosition, press.mouseDownTime, 1, false };
    toggle->mouseUp (release);
    CHECK (grid->displayLayer() == Layer::velocity);
    toggle->mouseDown (press);
    grid->mouseDown (gridEvent (*grid, position, position, juce::ModifierKeys::leftButtonModifier));
    grid->mouseUp (gridEvent (*grid, position, position, 0));
    toggle->mouseUp (gridEvent (*toggle, buttonPosition, buttonPosition, 0));
    CHECK (grid->displayLayer() == Layer::velocity);
    toggle->onClick();
    grid->modifierKeysChanged (juce::ModifierKeys (juce::ModifierKeys::altModifier));
    CHECK (grid->displayLayer() == Layer::chance);
    grid->modifierKeysChanged ({});
    CHECK (grid->displayLayer() == Layer::chance);
    CHECK (toggle->getToggleState());
}

TEST_CASE ("Option edits individual and selected Chance values and keeps the gesture layer until release", "[native-ui]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90, 60 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 2, 1, 70, 80 }));
    NativeEditor editor (processor);
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid != nullptr);
    const bool selected = GENERATE (false, true);
    if (selected)
    {
        editor.controller.selectLatched = true;
        editor.controller.selected.set (0);
        editor.controller.selected.set (1);
        editor.sync();
    }
    const auto before = editor.controller.cell ({ 0, 0 });
    const auto second = editor.controller.cell ({ 0, 1 });
    const auto start = grid->layout.cell ({ 0, 0 }).getCentre();
    const int left = juce::ModifierKeys::leftButtonModifier;
    const int option = juce::ModifierKeys::altModifier;
    editor.modifierKeysChanged (juce::ModifierKeys (option));
    grid->mouseDown (gridEvent (*grid, start, start, left | option));
    grid->mouseDrag (gridEvent (*grid, start.translated (0, -20), start, left | option, true));
    auto expected = before;
    expected.probability += 8;
    CHECK (editor.controller.cell ({ 0, 0 }) == expected);
    auto expectedSecond = second;
    if (selected) expectedSecond.probability += 8;
    CHECK (editor.controller.cell ({ 0, 1 }) == expectedSecond);
    editor.modifierKeysChanged (juce::ModifierKeys (left));
    CHECK (grid->displayLayer() == Layer::chance);
    grid->mouseUp (gridEvent (*grid, start.translated (0, -20), start, 0, true));
    CHECK (grid->displayLayer() == Layer::velocity);
    CHECK (editor.controller.layer == Layer::velocity);
    editor.controller.undo();
    CHECK (editor.controller.cell ({ 0, 0 }) == before);
    CHECK (editor.controller.cell ({ 0, 1 }) == second);
}

TEST_CASE ("Shift arms selection duplication on desktop and is ignored on touch", "[native-ui]")
{
    const auto layer = GENERATE (Layer::velocity, Layer::chance);
    const int viewport = GENERATE (0, 1, 2);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90, 60, 4, 5, 3 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 2, 1, 70, 80, 3, 2, 2 }));
    NativeEditor editor (processor);
    if (viewport != 0)
        editor.setCompactViewport (true, 814, 409, viewport == 2);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    auto* grid = findPatternGrid (editor);
    juce::TextButton* heading = nullptr;
    juce::TextButton* selectHeading = nullptr;
    juce::TextButton* copy = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (auto* button = dynamic_cast<juce::TextButton*> (child))
        {
            if (button->getProperties().contains ("layerSegment") && static_cast<int> (button->getProperties()["layerSegment"]) == 1)
                heading = button;
            if (button->getProperties().contains ("selectMode"))
                selectHeading = button;
            if (button->getTitle() == "Copy selected cells when dragging")
                copy = button;
        }
    }
    REQUIRE (grid != nullptr);
    REQUIRE (heading != nullptr);
    REQUIRE (selectHeading != nullptr);
    REQUIRE (copy != nullptr);
    auto& controller = editor.controller;
    controller.layer = layer;
    controller.selected.set (0);
    controller.selected.set (1);
    controller.selected.set (2);
    const auto first = controller.cell ({ 0, 0 });
    const auto second = controller.cell ({ 0, 1 });
    editor.sync();
    const int shift = juce::ModifierKeys::shiftModifier;
    const int left = juce::ModifierKeys::leftButtonModifier;
    editor.modifierKeysChanged (juce::ModifierKeys (shift));
    CHECK (grid->displayLayer() == layer);
    const bool touch = editor.layout.usesTouchInspector();
    CHECK_FALSE (heading->getToggleState());
    CHECK (selectHeading->getToggleState());
    if (touch)
    {
        CHECK_FALSE (grid->isCopyMode());
        CHECK_FALSE (copy->getToggleState());
        return;
    }
    CHECK (grid->isCopyMode());
    CHECK (copy->getToggleState());
    CHECK_FALSE (grid->copySelection);
    const auto start = grid->layout.cell ({ 0, 0 }).getCentre();
    const auto end = grid->layout.cell ({ 1, 4 }).getCentre();
    grid->mouseMove (gridEvent (*grid, start, start, shift));
    CHECK (grid->getMouseCursor() == juce::MouseCursor (juce::MouseCursor::CopyingCursor));
    grid->mouseDown (gridEvent (*grid, start, start, left | shift));

    SECTION ("Dragging copies the entire selection and supports undo redo")
    {
        grid->mouseDrag (gridEvent (*grid, end, start, left | shift, true));
        CHECK (grid->displayLayer() == layer);
        const auto preview = grid->createComponentSnapshot (grid->getLocalBounds());
        const auto blank = grid->layout.cell ({ 1, 6 }).getCentre();
        CHECK (preview.getPixelAt (juce::roundToInt (end.x), juce::roundToInt (end.y)).getPerceivedBrightness()
               > preview.getPixelAt (juce::roundToInt (blank.x), juce::roundToInt (blank.y)).getPerceivedBrightness() + 0.10f);
        if (layer == Layer::velocity)
        {
            const auto cell = grid->layout.cell ({ 1, 4 });
            const int x = juce::roundToInt (cell.getX() + cell.getWidth() * 0.22f);
            const auto top = preview.getPixelAt (x, juce::roundToInt (cell.getY() + cell.getHeight() * 0.15f));
            const auto bottom = preview.getPixelAt (x, juce::roundToInt (cell.getY() + cell.getHeight() * 0.85f));
            CHECK (bottom.getPerceivedBrightness() > top.getPerceivedBrightness() + 0.12f);
        }
        grid->mouseUp (gridEvent (*grid, end, start, shift, true));
        CHECK (controller.cell ({ 0, 0 }) == first);
        CHECK (controller.cell ({ 0, 1 }) == second);
        CHECK (controller.cell ({ 1, 4 }) == first);
        CHECK (controller.cell ({ 1, 5 }) == second);
        CHECK (controller.selected.count() == 3);
        CHECK (controller.selected.test (static_cast<size_t> (Location { 1, 4 }.key())));
        CHECK (controller.selected.test (static_cast<size_t> (Location { 1, 5 }.key())));
        CHECK (controller.selected.test (static_cast<size_t> (Location { 1, 6 }.key())));
        controller.undo();
        CHECK (controller.cell ({ 0, 0 }) == first);
        CHECK (controller.cell ({ 0, 1 }) == second);
        CHECK_FALSE (controller.cell ({ 1, 4 }).enabled);
        CHECK_FALSE (controller.cell ({ 1, 5 }).enabled);
        controller.redo();
        CHECK (controller.cell ({ 1, 4 }) == first);
        CHECK (controller.cell ({ 1, 5 }) == second);
    }
    SECTION ("Clicking without dragging leaves selected notes intact")
    {
        grid->mouseUp (gridEvent (*grid, start, start, shift));
        CHECK (controller.cell ({ 0, 0 }) == first);
        CHECK (controller.cell ({ 0, 1 }) == second);
        CHECK_FALSE (controller.canUndo());
    }
    SECTION ("Cancelling a duplicate drag leaves the pattern intact")
    {
        grid->mouseDrag (gridEvent (*grid, end, start, left | shift, true));
        grid->cancelGesture();
        CHECK (controller.cell ({ 0, 0 }) == first);
        CHECK (controller.cell ({ 0, 1 }) == second);
        CHECK_FALSE (controller.cell ({ 1, 4 }).enabled);
        CHECK_FALSE (controller.cell ({ 1, 5 }).enabled);
        CHECK_FALSE (controller.canUndo());
    }
    editor.modifierKeysChanged ({});
    CHECK (controller.layer == layer);
    CHECK (grid->displayLayer() == layer);
    CHECK_FALSE (grid->isCopyMode());
    CHECK_FALSE (copy->getToggleState());
    CHECK_FALSE (grid->copySelection);
}

TEST_CASE ("Shift can switch a selection drag between moving and copying", "[native-ui]")
{
    const bool shiftInitially = GENERATE (false, true);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90, 60, 4, 5, 3 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    controller.selected.set (0);
    grid.sync();
    const auto original = controller.cell ({ 0, 0 });
    const auto start = grid.layout.cell ({ 0, 0 }).getCentre();
    const auto end = grid.layout.cell ({ 1, 4 }).getCentre();
    const int left = juce::ModifierKeys::leftButtonModifier;
    const int shift = juce::ModifierKeys::shiftModifier;
    const int initial = shiftInitially ? shift : 0;
    const int final = shiftInitially ? 0 : shift;
    grid.mouseDown (gridEvent (grid, start, start, left | initial));
    grid.mouseDrag (gridEvent (grid, end, start, left | initial, true));
    grid.modifierKeysChanged (juce::ModifierKeys (left | final));
    CHECK (grid.isCopyMode() == !shiftInitially);
    CHECK (grid.displayLayer() == Layer::velocity);
    grid.mouseUp (gridEvent (grid, end, start, final, true));
    CHECK (controller.cell ({ 1, 4 }) == original);
    CHECK (controller.cell ({ 0, 0 }).enabled == !shiftInitially);
    controller.undo();
    CHECK (controller.cell ({ 0, 0 }) == original);
    CHECK_FALSE (controller.cell ({ 1, 4 }).enabled);
}

TEST_CASE ("Move and copy drags show selection outlines only at the destination", "[native-ui][grid-selection][render]")
{
    PluginProcessor processor;
    EditorController controller (processor);
    controller.keyboardModifiersEnabled = true;
    controller.graphicalCellValues = true;
    PatternGrid grid (controller);
    grid.layout.compact = GENERATE (false, true);
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();

    const Location source { 0, 2 }, empty { 0, 4 }, destination { 2, 10 };
    const auto bodyPoint = [&] (Location cell)
    {
        const auto bounds = grid.layout.cell (cell);
        return juce::Point<int> { juce::roundToInt (bounds.getCentreX()), juce::roundToInt (bounds.getY() + 0.75f * bounds.getHeight()) };
    };
    const auto readPixel = [&] (juce::Point<int> point)
    {
        return grid.createComponentSnapshot ({ point.x, point.y, 1, 1 }).getPixelAt (0, 0);
    };
    const auto contrast = [] (juce::Colour a, juce::Colour b)
    {
        return std::abs (a.getRed() - b.getRed()) + std::abs (a.getGreen() - b.getGreen()) + std::abs (a.getBlue() - b.getBlue());
    };
    const auto sourcePoint = bodyPoint (source);
    const auto destinationPoint = bodyPoint (destination);
    const auto outlineAt = [&] (Location location)
    {
        const auto body = grid.layout.cellArtwork (grid.layout.cell (location));
        return juce::Point<int> { static_cast<int> (std::floor (body.getX() - 0.65f)), juce::roundToInt (body.getCentreY()) };
    };
    const auto outlinePoint = outlineAt (empty);
    const auto destinationOutlinePoint = outlineAt ({ destination.channel, destination.step + empty.step - source.step });
    const auto destinationOutlineBackground = readPixel (destinationOutlinePoint);
    const auto sourceBackground = readPixel (sourcePoint);
    const auto destinationBackground = readPixel (destinationPoint);
    const auto outlineBackground = readPixel (outlinePoint);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 110 }));
    controller.refresh();
    controller.selected.set (static_cast<size_t> (source.key()));
    controller.selected.set (static_cast<size_t> (empty.key()));
    grid.sync();
    const auto sourceColour = readPixel (sourcePoint);
    const auto outlineColour = readPixel (outlinePoint);
    const int fullHit = contrast (sourceBackground, sourceColour);
    const int fullOutline = contrast (outlineBackground, outlineColour);
    REQUIRE (fullHit > 0);
    REQUIRE (fullOutline > 0);

    const auto start = grid.cellBounds (source).getCentre();
    const auto end = grid.layout.cell (destination).getCentre();
    constexpr int left = juce::ModifierKeys::leftButtonModifier;
    grid.mouseDown (gridEvent (grid, start, start, left));
    grid.mouseDrag (gridEvent (grid, end, start, left, true));
    const int ghostHit = contrast (sourceBackground, readPixel (sourcePoint));
    const int ghostOutline = contrast (outlineBackground, readPixel (outlinePoint));
    CHECK (ghostHit > 0);
    CHECK (ghostHit * 5 <= fullHit);
    CHECK (ghostOutline == 0);
    CHECK (readPixel (destinationOutlinePoint) != destinationOutlineBackground);
    const auto preview = readPixel (destinationPoint);
    CHECK (contrast (destinationBackground, preview) > ghostHit);

    grid.modifierKeysChanged (juce::ModifierKeys (left | juce::ModifierKeys::shiftModifier));
    CHECK (readPixel (sourcePoint) == sourceColour);
    CHECK (readPixel (outlinePoint) == outlineBackground);
    CHECK (readPixel (destinationPoint) == preview);
    grid.modifierKeysChanged (juce::ModifierKeys (left));
    grid.cancelGesture();
    CHECK (readPixel (sourcePoint) == sourceColour);
    CHECK (readPixel (destinationPoint) == destinationBackground);
    CHECK (readPixel (outlinePoint) == outlineColour);
}

TEST_CASE ("Releasing Shift preserves the selected steps and their grid layer", "[native-ui][grid-selection]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 90 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 4, 1, 70 }));
    EditorController controller (processor);
    controller.keyboardModifiersEnabled = true;
    controller.layer = GENERATE (Layer::velocity, Layer::chance);
    controller.selected.set (2);
    controller.selected.set (3);
    const auto selection = controller.selected;
    PatternGrid grid (controller);
    grid.setSize (Layout::fullWidth, juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();

    grid.modifierKeysChanged (juce::ModifierKeys (juce::ModifierKeys::shiftModifier));
    CHECK (grid.isCopyMode());
    CHECK (grid.displayLayer() == controller.layer);
    grid.modifierKeysChanged ({});
    CHECK_FALSE (grid.isCopyMode());
    CHECK (grid.displayLayer() == controller.layer);
    CHECK (controller.selected == selection);
}

TEST_CASE ("Select drags move or duplicate cells from either grid layer", "[native-ui][grid-selection]")
{
    const auto layer = GENERATE (Layer::chance, Layer::velocity);
    const bool latched = GENERATE (false, true);
    const bool fromCycleStrip = GENERATE (false, true);
    const bool copy = GENERATE (false, true);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 90, 60, 4, 5, 3 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    controller.layer = layer;
    if (latched)
    {
        controller.beginSelect();
        controller.endSelect (false, true);
    }
    const Location source { 0, 2 };
    const Location destination = latched ? Location { 2, 2 } : Location { 0, 5 };
    controller.selected.set (static_cast<size_t> (source.key()));
    grid.sync();
    const auto original = controller.cell (source);
    const auto bounds = grid.cellBounds (source);
    const juce::Point<float> start { bounds.getCentreX(), bounds.getY() + bounds.getHeight() * (fromCycleStrip ? 0.9f : 0.5f) };
    const auto end = grid.layout.cell (destination).getCentre();
    const int left = juce::ModifierKeys::leftButtonModifier;
    const int shift = copy ? juce::ModifierKeys::shiftModifier : 0;
    grid.mouseDown (gridEvent (grid, start, start, left));
    grid.mouseDrag (gridEvent (grid, end, start, left, true));
    grid.modifierKeysChanged (juce::ModifierKeys (left | shift));
    grid.mouseUp (gridEvent (grid, end, start, shift, true));
    CHECK (controller.cell (destination) == original);
    CHECK (controller.cell (source).enabled == copy);
    CHECK (controller.selection() == std::vector<Location> { destination });
    CHECK (controller.layer == layer);
    controller.undo();
    CHECK (controller.cell (source) == original);
    CHECK_FALSE (controller.cell (destination).enabled);
}

TEST_CASE ("Roll is edited in the inspector while permanent grid layers remain velocity and chance", "[native-ui]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100, 80, 4, 5, 1 }));
    NativeEditor editor (processor);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    for (char key : { '1', '2', '3', '4' })
        CHECK_FALSE (editor.keyPressed (juce::KeyPress (key, {}, static_cast<juce::juce_wchar> (key))));
    CHECK (editor.controller.layer == Layer::velocity);
    juce::TextButton* velocity = nullptr;
    juce::TextButton* chance = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*> (child); button && button->getProperties().contains ("layerSegment"))
        {
            if (button->getButtonText() == "Velocity") velocity = button;
            if (button->getButtonText() == "Chance") chance = button;
        }
    REQUIRE (velocity != nullptr);
    REQUIRE (chance != nullptr);
    CHECK (velocity->getToggleState());
    CHECK_FALSE (chance->getToggleState());
    chance->onClick();
    chance->onClick();
    CHECK (editor.controller.layer == Layer::chance);
    CHECK (chance->getToggleState());
    CHECK_FALSE (velocity->getToggleState());
    velocity->onClick();
    velocity->onClick();
    CHECK (editor.controller.layer == Layer::velocity);
    CHECK (velocity->getToggleState());
    CHECK_FALSE (chance->getToggleState());

    auto& controller = editor.controller;
    controller.selected.set (0);
    const auto before = controller.cell ({ 0, 0 });
    PreviewPanel inspector (controller);
    ValueControl* roll = nullptr;
    for (auto* child : inspector.getChildren())
        if (auto* control = dynamic_cast<ValueControl*> (child); control && control->caption == "Split")
            roll = control;
    REQUIRE (roll != nullptr);
    for (auto layer : { Layer::velocity, Layer::chance })
    {
        controller.layer = layer;
        roll->onBegin();
        const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
        if (directory.isNotEmpty())
        {
            auto stream = juce::File (directory).getChildFile ("layer-hint-" + juce::String (static_cast<int> (layer)) + ".png").createOutputStream();
            REQUIRE (stream != nullptr);
            REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds()), *stream));
        }
        roll->onChange (4);
        roll->onEnd();
        CHECK (controller.layer == layer);
        auto expected = before;
        expected.roll = 4;
        CHECK (controller.cell ({ 0, 0 }) == expected);
        controller.undo();
        CHECK (controller.cell ({ 0, 0 }) == before);
    }
}

TEST_CASE ("Chance grid clicks create fresh steps even in older projects", "[native-ui][chance-gestures]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 0, 90, 60, 4, 5, 3 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.layout.compact = GENERATE (false, true);
    grid.setSize (1338, 554);
    grid.sync();
    const bool temporary = GENERATE (false, true);
    controller.layer = temporary ? Layer::velocity : Layer::chance;
    const auto before = controller.cell ({ 0, 0 });
    REQUIRE_FALSE (before.enabled);
    const auto position = grid.layout.cell ({ 0, 0 }).getCentre();
    const int modifiers = temporary ? juce::ModifierKeys::altModifier : 0;
    const auto click = [&]
    {
        grid.mouseDown (gridEvent (grid, position, position, modifiers | juce::ModifierKeys::leftButtonModifier));
        grid.mouseUp (gridEvent (grid, position, position, modifiers));
    };
    click();
    const auto expected = Cell { .enabled = true };
    CHECK (controller.cell ({ 0, 0 }) == expected);
    click();
    CHECK (controller.cell ({ 0, 0 }) == Cell {});
    controller.undo();
    CHECK (controller.cell ({ 0, 0 }) == expected);
    controller.undo();
    CHECK (controller.cell ({ 0, 0 }) == before);
    controller.redo();
    CHECK (controller.cell ({ 0, 0 }) == expected);
    controller.redo();
    CHECK (controller.cell ({ 0, 0 }) == Cell {});
}

TEST_CASE ("Chance grid paints and erases like Velocity while preserving undo and cancellation", "[native-ui][chance-gestures]")
{
    PluginProcessor processor;
    const bool enabled = GENERATE (false, true);
    for (int step = 1; step <= 5; ++step)
        REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, step, enabled ? 1 : 0, 90, 60, 4, 5, 3 }));
    EditorController controller (processor);
    controller.layer = GENERATE (Layer::velocity, Layer::chance);
    PatternGrid grid (controller);
    grid.layout.compact = GENERATE (false, true);
    grid.setSize (1338, 554);
    grid.sync();
    const auto before = controller.cell ({ 0, 0 });
    const auto start = grid.layout.cell ({ 0, 0 }).getCentre();
    const auto end = grid.layout.cell ({ 0, 4 }).getCentre().translated (0, 2);
    const int left = juce::ModifierKeys::leftButtonModifier;
    grid.mouseDown (gridEvent (grid, start, start, left));
    grid.mouseDrag (gridEvent (grid, end, start, left, true));
    grid.sync();
    CHECK (grid.getMouseCursor() == juce::MouseCursor::NormalCursor);
    const auto expected = Cell { .enabled = !enabled };
    for (int step = 0; step < 5; ++step)
        CHECK (controller.cell ({ 0, step }) == expected);
    CHECK_FALSE (controller.cell ({ 0, 5 }).enabled);
    const bool cancel = GENERATE (false, true);
    if (cancel)
        grid.cancelGesture();
    else
    {
        grid.mouseUp (gridEvent (grid, end, start, 0, true));
        REQUIRE (controller.canUndo());
        controller.undo();
    }
    for (int step = 0; step < 5; ++step)
        CHECK (controller.cell ({ 0, step }) == before);
    CHECK_FALSE (controller.canUndo());
    if (!cancel)
    {
        controller.redo();
        for (int step = 0; step < 5; ++step)
            CHECK (controller.cell ({ 0, step }) == expected);
    }
}

TEST_CASE ("Chance grid vertical drags adjust probability and preserve cycle and roll", "[native-ui][chance-gestures]")
{
    PluginProcessor processor;
    const bool selected = GENERATE (false, true);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90, 60, 4, 5, selected ? 3 : 1 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 2, 1, 70, 80, 3, 2, 4 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();
    controller.layer = Layer::chance;
    const auto before = controller.cell ({ 0, 0 });
    const auto second = controller.cell ({ 0, 1 });
    if (selected)
    {
        controller.selected.set (0);
        controller.selected.set (1);
    }
    const auto bounds = grid.layout.cell ({ 0, 0 });
    const float editableLeft = grid.loopHandleBounds (0, false).getRight();
    const auto start = juce::Point<float> (juce::jmax (editableLeft + 1, bounds.getX() + GENERATE (2.0f, 27.0f, 52.0f)),
                                          bounds.getY() + GENERATE (2.0f, 27.0f, 33.0f));
    const int modifiers = juce::ModifierKeys::leftButtonModifier;
    const float horizontalDrag = GENERATE (0.0f, 12.0f);
    const auto down = gridEvent (grid, start, start, modifiers);
    grid.mouseDown (down);
    grid.mouseDrag (gridEvent (grid, start.translated (horizontalDrag, -20), start, modifiers, true));
    grid.mouseUp (down);
    auto expected = before;
    expected.probability += 8;
    CHECK (controller.cell ({ 0, 0 }) == expected);
    auto expectedSecond = second;
    if (selected)
        expectedSecond.probability += 8;
    CHECK (controller.cell ({ 0, 1 }) == expectedSecond);
    controller.undo();
    CHECK (controller.cell ({ 0, 0 }) == before);
    CHECK (controller.cell ({ 0, 1 }) == second);
}

TEST_CASE ("Inspector hover previews cell layers without changing the chosen layer", "[native-ui]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90, 60, 4, 5, 1 }));
    EditorController controller (processor);
    controller.selected.set (0);
    PatternGrid grid (controller);
    PreviewPanel inspector (controller);
    inspector.setSize (1200, 180);
    inspector.setInspectorBounds ({ 300, 10, 880, 160 });
    const bool compact = GENERATE (false, true);
    inspector.setCompact (compact);
    inspector.sync();
    controller.layer = GENERATE (Layer::velocity, Layer::chance);
    const auto chosen = controller.layer;
    const auto event = [&] (juce::Component& component, juce::Point<float> position)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), position,
            {}, 1, 0, 0, 0, 0, &component, &component, now, position, now, 0, false);
    };
    CycleEditor* cycle = nullptr;
    for (auto* child : inspector.getChildren())
    {
        auto expected = Layer::chance;
        if (auto* candidate = dynamic_cast<CycleEditor*> (child))
            cycle = candidate;
        else if (auto* control = dynamic_cast<ValueControl*> (child))
        {
            if (control->caption == "Velocity")
                expected = Layer::velocity;
            else if (control->caption == "Prob" || control->caption == "Chance") expected = Layer::chance;
            else if (control->caption == "Nudge") expected = Layer::nudge;
            else if (control->caption == "Split") expected = Layer::roll;
            else if (control->caption != "Length") continue;
        }
        else if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->getButtonText() == "Cycle")
            FAIL ("Cycle is a caption, not an inspector button");
        else
            continue;
        if (!child->isVisible())
            continue;
        inspector.mouseEnter (event (*child, child->getLocalBounds().toFloat().getCentre()));
        CHECK (grid.displayLayer() == expected);
        CHECK (controller.layer == chosen);
        CHECK_FALSE (controller.editing());
        inspector.mouseExit (event (inspector, { -1, -1 }));
        CHECK (grid.displayLayer() == chosen);
    }
    REQUIRE (cycle != nullptr);
    if (compact)
    {
        const auto caption = juce::Point<int> { cycle->getX() - 5, cycle->getBounds().getCentreY() };
        CHECK (inspector.getComponentAt (caption) == nullptr);
        inspector.mouseMove (event (inspector, caption.toFloat()));
        CHECK (grid.displayLayer() == chosen);
        return;
    }
    for (auto* child : cycle->getChildren())
    {
        if (!child->isVisible())
            continue;
        inspector.mouseEnter (event (*child, child->getLocalBounds().toFloat().getCentre()));
        CHECK (grid.displayLayer() == Layer::chance);
    }
    auto* bit = dynamic_cast<juce::TextButton*> (cycle->getChildComponent (1));
    REQUIRE (bit != nullptr);
    bit->onClick();
    CHECK (grid.displayLayer() == Layer::chance);
    CHECK (controller.layer == chosen);
    inspector.mouseExit (event (inspector, { -1, -1 }));
    CHECK (grid.displayLayer() == chosen);
    inspector.mouseEnter (event (*cycle, cycle->getLocalBounds().toFloat().getCentre()));
    controller.selected.reset();
    inspector.sync();
    CHECK (grid.displayLayer() == chosen);
    CHECK_FALSE (controller.inspectorHoverLayer.has_value());
    for (auto* child : inspector.getChildren())
    {
        if (!child->isVisible())
            continue;
        inspector.mouseEnter (event (*child, child->getLocalBounds().toFloat().getCentre()));
        inspector.mouseMove (event (*child, child->getLocalBounds().toFloat().getCentre()));
        CHECK (grid.displayLayer() == chosen);
        CHECK_FALSE (controller.inspectorHoverLayer.has_value());
    }
    for (auto* child : cycle->getChildren())
    {
        if (!child->isVisible())
            continue;
        inspector.mouseEnter (event (*child, child->getLocalBounds().toFloat().getCentre()));
        CHECK (grid.displayLayer() == chosen);
    }
    controller.selected.set (0);
    inspector.sync();
    inspector.mouseEnter (event (*cycle, cycle->getLocalBounds().toFloat().getCentre()));
    CHECK (grid.displayLayer() == Layer::chance);
    inspector.mouseExit (event (inspector, { -1, -1 }));
    CHECK (grid.displayLayer() == chosen);
}

namespace
{
    juce::TextButton* chooserButton (juce::Component& parent, const juce::String& title)
    {
        for (auto* child : parent.getChildren())
        {
            if (!child->isVisible())
                continue;
            if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->getTitle() == title)
                return button;
            if (auto* button = chooserButton (*child, title))
                return button;
        }
        return nullptr;
    }

    bool waitForChooserScroll (const auto& hasScrolled)
    {
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 1000.0;
        while (!hasScrolled() && juce::Time::getMillisecondCounterHiRes() < deadline)
        {
            juce::Thread::sleep (10);
            juce::Timer::callPendingTimersSynchronously();
        }
        return hasScrolled();
    }
}

TEST_CASE ("Piano note chooser browses without editing and assigns one undoable note", "[native-ui][note-chooser]")
{
    PluginProcessor processor;
    NativeEditor editor (processor);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    auto* grid = findPatternGrid (editor);
    NoteChooser* chooser = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (auto* candidate = dynamic_cast<NoteChooser*> (child)) chooser = candidate;
    }
    REQUIRE (grid != nullptr);
    REQUIRE (chooser != nullptr);
    NoteInput* input = nullptr;
    for (auto* child : grid->getChildren())
        if (child->getTitle() == "MIDI note channel 1") input = dynamic_cast<NoteInput*> (child);
    REQUIRE (input != nullptr);
    const int initial = editor.controller.state.playback.channels[0].note;
    processor.markDocumentClean();
    const auto start = input->getLocalBounds().toFloat().getCentre();
    input->mouseDown (gridEvent (*input, start, start, juce::ModifierKeys::leftButtonModifier));
    input->mouseDrag (gridEvent (*input, start.translated (0, -100), start, juce::ModifierKeys::leftButtonModifier, true));
    input->mouseUp (gridEvent (*input, start.translated (0, -100), start, 0, true));
    CHECK_FALSE (chooser->isVisible());
    CHECK_FALSE (input->keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
    CHECK (editor.controller.state.playback.channels[0].note == initial);
    const juce::Point<float> inset { start.x, 2.0f };
    CHECK_FALSE (input->valueFaceBounds().contains (inset));
    input->mouseDown (gridEvent (*input, inset, inset, juce::ModifierKeys::leftButtonModifier));
    input->mouseUp (gridEvent (*input, inset, inset, 0));
    REQUIRE (chooser->isVisible());
    const auto click = [&] (const juce::String& title)
    {
        auto* button = chooserButton (*chooser, title);
        REQUIRE (button != nullptr);
        button->onClick();
    };
    auto* middleC = chooserButton (*chooser, "C4");
    REQUIRE (middleC != nullptr);
    const auto beforeScroll = chooser->getLocalArea (middleC, middleC->getLocalBounds());
    click ("Scroll keyboard right");
    CHECK (chooser->getLocalArea (middleC, middleC->getLocalBounds()) == beforeScroll);
    REQUIRE (waitForChooserScroll ([&]
    {
        return chooserButton (*chooser, "C1") == nullptr && chooserButton (*chooser, "C5") != nullptr;
    }));
    CHECK (chooser->getLocalArea (middleC, middleC->getLocalBounds()).getX() < beforeScroll.getX());
    CHECK (editor.controller.state.playback.channels[0].note == initial);
    CHECK_FALSE (processor.isDocumentModified());
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        auto stream = juce::File (directory).getChildFile ("note-chooser.png").createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds()), *stream));
    }
    click ("G4");
    CHECK (chooser->isVisible());
    CHECK (editor.controller.state.playback.channels[0].note == 67);
    editor.controller.undo();
    CHECK (editor.controller.state.playback.channels[0].note == initial);
    editor.controller.redo();
    CHECK (editor.controller.state.playback.channels[0].note == 67);
    input->onChoose();
    CHECK (chooser->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK (editor.controller.state.playback.channels[0].note == 67);
    input->onChoose();
    REQUIRE (processor.dispatchUiEngineCommand ("channel_note", { 1, 60 }));
    editor.controller.refresh();
    CHECK_FALSE (chooser->isVisible());
    CHECK (editor.controller.state.playback.channels[0].note == 60);

    const auto trackFace = input->valueFaceBounds();
    input->onChoose();
    click ("CC mode");
    chooser->onControllerChange (true, 127, 1);
    CHECK (input->value == 127);
    CHECK (input->valueFaceBounds() == trackFace);
    for (const auto* title : { "CC number", "CC MIDI channel" })
    {
        auto* control = [&]() -> ValueControl*
        {
            for (auto* child : chooser->getChildren())
                if (child->getTitle() == title)
                    return dynamic_cast<ValueControl*> (child);
            return nullptr;
        }();
        REQUIRE (control != nullptr);
        auto* field = dynamic_cast<juce::TextEditor*> (control->getChildComponent (0));
        REQUIRE (field != nullptr);
        REQUIRE (field->isVisible());
        REQUIRE (field->isReadOnly());
        const auto font = field->getFont();
        const auto bounds = field->getBounds();
        const auto text = field->getText();
        const auto point = bounds.getCentre().toFloat();
        control->mouseDoubleClick (gridEvent (*control, point, point, juce::ModifierKeys::leftButtonModifier));
        CHECK_FALSE (field->isReadOnly());
        CHECK (field->getFont() == font);
        CHECK (field->getBounds() == bounds);
        CHECK (field->getText() == text);
        field->onEscapeKey();
        CHECK (field->isReadOnly());
    }
    if (directory.isNotEmpty())
    {
        auto chooserStream = juce::File (directory).getChildFile ("cc-chooser.png").createOutputStream();
        REQUIRE (chooserStream != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds()), *chooserStream));
        chooser->dismiss();
        auto trackStream = juce::File (directory).getChildFile ("cc-127-track.png").createOutputStream();
        REQUIRE (trackStream != nullptr);
        const auto trackBounds = grid->getLocalArea (input, input->getLocalBounds()).expanded (14, 3);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (grid->createComponentSnapshot (trackBounds, true, 3.0f), *trackStream));
    }
}

TEST_CASE ("The track chooser swaps the step inspector for Scale and transposes in one undo step", "[native-ui][scale]")
{
    const auto viewport = GENERATE (0, 1, 2);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 3, 1, 74, 9 }));
    NativeEditor editor (processor);
    if (viewport != 0)
        editor.setCompactViewport (true, 814, 409, viewport == 2);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.setVisible (true);

    auto* grid = findPatternGrid (editor);
    NoteChooser* chooser = nullptr;
    ScaleInspector* inspector = nullptr;
    AccentWordmark* branding = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (auto* candidate = dynamic_cast<NoteChooser*> (child))
            chooser = candidate;
        if (auto* candidate = dynamic_cast<ScaleInspector*> (child))
            inspector = candidate;
        if (auto* preview = dynamic_cast<PreviewPanel*> (child); preview != nullptr && preview->isVisible())
            for (auto* previewChild : preview->getChildren())
                if (auto* candidate = dynamic_cast<AccentWordmark*> (previewChild))
                    branding = candidate;
    }
    REQUIRE (grid != nullptr);
    REQUIRE (chooser != nullptr);
    REQUIRE (inspector != nullptr);
    CHECK_FALSE (inspector->isVisible());
    CHECK (chooserButton (editor, "Scale inspector") == nullptr);
    const auto openTrack = [&] (int track)
    {
        if (viewport == 0)
            grid->trackNoteInput (track).onChoose();
        else
            grid->trackSettingsButton (track).onClick();
    };
    openTrack (0);
    REQUIRE (chooser->isVisible());
    REQUIRE (inspector->isVisible());
    const int inspectorY = juce::roundToInt (editor.layout.previewY());
    if (viewport == 0)
    {
        REQUIRE (branding != nullptr);
        CHECK (branding->isVisible());
        CHECK (branding->getParentComponent()->isVisible());
        CHECK (editor.getLocalArea (branding, branding->getLocalBounds()).getRight() == inspector->getX());
        CHECK (inspector->getY() == inspectorY + 8);
        CHECK (inspector->getRight() == editor.getWidth() - Layout::outerGutter);
    }
    else
    {
        CHECK (inspector->getY() == inspectorY);
        CHECK (inspector->getWidth() == editor.getWidth());
    }
    for (auto* child : inspector->getChildren())
        if (child->isVisible() && dynamic_cast<juce::TextButton*> (child) != nullptr)
        {
            CHECK_FALSE (child->getBounds().isEmpty());
            CHECK (inspector->getLocalBounds().contains (child->getBounds()));
            CHECK (editor.getComponentAt (editor.getLocalPoint (child, child->getLocalBounds().getCentre())) == child);
        }
    const auto original = captureScale (editor.controller.state.playback.channels);
    REQUIRE (original[2].controller);
    auto* octaveUp = chooserButton (*inspector, "Transpose all tracks up an octave");
    REQUIRE (octaveUp != nullptr);
    auto* scalePreset = chooserButton (*inspector, "Scale preset");
    REQUIRE (scalePreset != nullptr);
    CHECK (scalePreset->getButtonText() == "Chromatic");
    const auto* openScale = chooserButton (*inspector, "Open user scale");
    const auto* saveScale = chooserButton (*inspector, "Save scale as");
    const auto inspectorControls = inspector->getChildren();
    const auto doneButton = std::ranges::find_if (inspectorControls, [] (const auto* child) { return child->getName() == "Done"; });
    CHECK (doneButton == inspectorControls.end());
    const auto* octaveDown = chooserButton (*inspector, "Transpose all tracks down an octave");
    const auto* stepDown = chooserButton (*inspector, "Transpose all tracks down a semitone");
    const auto* stepUp = chooserButton (*inspector, "Transpose all tracks up a semitone");
    REQUIRE (openScale != nullptr);
    REQUIRE (saveScale != nullptr);
    REQUIRE (octaveDown != nullptr);
    REQUIRE (stepDown != nullptr);
    REQUIRE (stepUp != nullptr);
    const int gap = viewport == 0 ? 8 : 4;
    CHECK (openScale->getX() == scalePreset->getRight() + gap);
    CHECK (saveScale->getX() == openScale->getRight() + gap);
    CHECK (saveScale->getRight() < octaveDown->getX());
    CHECK (stepDown->getX() - octaveDown->getRight() == gap);
    CHECK (octaveUp->getX() - stepUp->getRight() == gap);
    CHECK (stepUp->getX() - stepDown->getRight() > gap);
    if (viewport == 0)
    {
        const int gapAfterPresets = octaveDown->getX() - saveScale->getRight();
        const int gapAddedOnRight = inspector->getWidth() - 18 - octaveUp->getRight();
        CHECK (std::abs (gapAfterPresets - gapAddedOnRight) <= 1);
    }
    else
        CHECK (octaveUp->getRight() < inspector->getWidth() - 12);
    REQUIRE (octaveUp->isEnabled());
    CHECK (octaveUp->getWidth() == (viewport == 0 ? Layout::touchTarget : 42));
    CHECK (octaveUp->getHeight() == octaveUp->getWidth());
    CHECK (octaveUp->getProperties().contains ("controlButtonFontSize"));
    CHECK_FALSE (octaveUp->getMouseClickGrabsKeyboardFocus());
    CHECK (octaveUp->getWantsKeyboardFocus());
    CHECK (openScale->getButtonText() == "OPEN");
    CHECK (saveScale->getButtonText() == "SAVE AS");
    for (const auto* button : { openScale, saveScale })
        CHECK (static_cast<bool> (button->getProperties()["insetProjectArtwork"]) == (viewport != 0));
    for (const auto* button : std::array<const juce::Component*, 5> { scalePreset, openScale, saveScale, octaveDown, octaveUp })
        CHECK (static_cast<bool> (button->getProperties()["gridToolbarAction"]) == (viewport == 0));
    octaveUp->onClick();
    auto expected = original;
    for (auto& track : expected)
        if (!track.controller)
            track.note += 12;
    CHECK (captureScale (editor.controller.state.playback.channels) == expected);
    CHECK (chooser->isVisible());
    CHECK (inspector->isVisible());
    auto* selectedNote = chooserButton (*chooser, juce::MidiMessage::getMidiNoteName (expected[0].note, true, true, 4));
    REQUIRE (selectedNote != nullptr);
    CHECK (selectedNote->getToggleState());
    REQUIRE (editor.controller.canUndo());
    editor.controller.undo();
    CHECK (captureScale (editor.controller.state.playback.channels) == original);
    CHECK_FALSE (editor.controller.canUndo());
    chooser->dismiss();
    CHECK_FALSE (inspector->isVisible());

    openTrack (2);
    REQUIRE (chooser->isVisible());
    REQUIRE (inspector->isVisible());
    auto* ccMode = chooserButton (*chooser, "CC mode");
    REQUIRE (ccMode != nullptr);
    CHECK (ccMode->getToggleState());

    if (const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", ""); directory.isNotEmpty())
    {
        auto stream = juce::File (directory).getChildFile ("scale-inspector-" + juce::String (viewport) + ".png").createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds()), *stream));
    }

    CHECK (chooserButton (*inspector, "Lock Scale") == nullptr);
    REQUIRE (inspector->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (inspector->isVisible());
    CHECK_FALSE (chooser->isVisible());
}

TEST_CASE ("Piano note chooser switches tracks with one outside click", "[native-ui][note-chooser]")
{
    PluginProcessor processor;
    NativeEditor editor (processor);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.setVisible (true);
    auto* grid = findPatternGrid (editor);
    NoteChooser* chooser = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (auto* candidate = dynamic_cast<NoteChooser*> (child)) chooser = candidate;
    }
    REQUIRE (grid != nullptr);
    REQUIRE (chooser != nullptr);
    std::array<NoteInput*, 2> inputs {};
    for (auto* child : grid->getChildren())
        for (size_t i = 0; i < inputs.size(); ++i)
            if (child->getTitle() == "MIDI note channel " + juce::String (static_cast<int> (i + 1)))
                inputs[i] = dynamic_cast<NoteInput*> (child);
    REQUIRE (inputs[0] != nullptr);
    REQUIRE (inputs[1] != nullptr);
    const int firstNote = editor.controller.state.playback.channels[0].note;
    const int secondNote = editor.controller.state.playback.channels[1].note;
    processor.markDocumentClean();
    const int firstVisibleChannel = editor.layout.channelForTrack (editor.layout.firstTrack);
    const auto firstCell = editor.layout.cell ({ firstVisibleChannel, editor.layout.firstStep });
    const auto gridPoint = editor.getLocalPoint (grid, firstCell.getCentre().roundToInt());
    const auto trackControlsPoint = gridPoint.withX (inputs[0]->getRight() + 16);
    const auto beforeChooser = editor.createComponentSnapshot (editor.getLocalBounds());
    const auto outlinePoint = firstCell.getTopLeft().withX (firstCell.getCentreX()).roundToInt();
    const auto trackOutlineAtPoint = [&]
    {
        return grid->createComponentSnapshot (juce::Rectangle<int> (outlinePoint.x, outlinePoint.y, 1, 1)).getPixelAt (0, 0);
    };
    const auto trackOutline = trackOutlineAtPoint();
    inputs[0]->onChoose();
    REQUIRE (chooser->isVisible());
    inputs[0]->onChoose();
    REQUIRE_FALSE (chooser->isVisible());
    inputs[0]->onChoose();
    CHECK (trackOutlineAtPoint() != trackOutline);
    const auto withChooser = editor.createComponentSnapshot (editor.getLocalBounds());
    CHECK (withChooser.getPixelAt (gridPoint.x, gridPoint.y).getBrightness()
           < beforeChooser.getPixelAt (gridPoint.x, gridPoint.y).getBrightness());
    for (const bool end : { false, true })
    {
        const auto grip = editor.getLocalPoint (grid, grid->loopHandleBounds (firstVisibleChannel, end).getCentre().roundToInt());
        CHECK (withChooser.getPixelAt (grip.x, grip.y).getBrightness()
               < beforeChooser.getPixelAt (grip.x, grip.y).getBrightness());
    }
    CHECK (withChooser.getPixelAt (trackControlsPoint.x, trackControlsPoint.y)
           == beforeChooser.getPixelAt (trackControlsPoint.x, trackControlsPoint.y));
    chooser->dismiss();
    CHECK (trackOutlineAtPoint() == trackOutline);
    inputs[0]->onChoose();
    CHECK (chooserButton (*chooser, "Transpose all tracks up an octave") == nullptr);
    CHECK (chooserButton (*chooser, "Open user scale") == nullptr);
    for (const int track : { 1, 0, 1 })
    {
        const auto position = chooser->getLocalPoint (inputs[static_cast<size_t> (track)], inputs[static_cast<size_t> (track)]->getLocalBounds().getCentre()).toFloat();
        auto* target = inputs[static_cast<size_t> (track)];
        REQUIRE (editor.getComponentAt (editor.getLocalPoint (chooser, position.toInt())) == target);
        target->onChoose();
        REQUIRE (chooser->isVisible());
        const auto accent = Palette::channel (track, editor.controller.drumColors);
        CHECK (chooser->findColour (juce::TextButton::buttonOnColourId) == accent);
        const auto noteName = juce::MidiMessage::getMidiNoteName (track == 0 ? firstNote : secondNote, true, true, 4);
        const auto* selectedKey = chooserButton (*chooser, noteName);
        REQUIRE (selectedKey != nullptr);
        CHECK (selectedKey->getToggleState());
        CHECK (selectedKey->findColour (juce::TextButton::buttonOnColourId, true) == accent);
        CHECK_FALSE (processor.isDocumentModified());
    }
    auto* newKey = chooserButton (*chooser, "C#4");
    REQUIRE (newKey != nullptr);
    newKey->onClick();
    CHECK (chooser->isVisible());
    CHECK (editor.controller.state.playback.channels[0].note == firstNote);
    CHECK (editor.controller.state.playback.channels[1].note == 61);
    editor.controller.undo();
    CHECK (editor.controller.state.playback.channels[1].note == secondNote);
    const auto firstTrack = editor.layout.reverseTracks ? 1u : 0u;
    const auto secondTrack = 1u - firstTrack;
    inputs[firstTrack]->onChoose();
    CHECK (chooser->keyPressed (juce::KeyPress (juce::KeyPress::rightKey)));
    CHECK (chooser->keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    CHECK (chooser->isVisible());
    CHECK (editor.controller.state.playback.channels[firstTrack].note == (firstTrack == 0 ? firstNote : secondNote) + 1);
    CHECK (chooser->getDescription().contains ("track " + juce::String (static_cast<int> (secondTrack + 1))));
    CHECK (chooser->keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
    CHECK (chooser->getDescription().contains ("track " + juce::String (static_cast<int> (firstTrack + 1))));
    inputs[0]->onChoose();
    chooser->mouseDown (gridEvent (*chooser, { 1, 1 }, { 1, 1 }, juce::ModifierKeys::leftButtonModifier));
    CHECK_FALSE (chooser->isVisible());
}

TEST_CASE ("Piano note chooser covers MIDI endpoints without duplicate entry controls", "[native-ui][note-chooser]")
{
    NoteChooser chooser;
    chooser.setSize (900, 600);
    int assigned = -1;
    chooser.onChoose = [&] (int note) { assigned = note; };
    const auto open = [&] { chooser.open ("1", defaultChannel (0), nullptr); };
    const auto button = [&] (const juce::String& title) { return chooserButton (chooser, title); };
    open();
    REQUIRE (button ("C1") != nullptr);
    REQUIRE (button ("B4") != nullptr);
    REQUIRE (button ("Scroll keyboard left") != nullptr);
    for (int i = 0; i < 2; ++i)
        button ("Scroll keyboard left")->onClick();
    CHECK_FALSE (button ("Scroll keyboard left")->isEnabled());
    REQUIRE (waitForChooserScroll ([&] { return button ("C-1") != nullptr; }));
    button ("C-1")->onClick();
    CHECK (assigned == 0);
    open();
    for (int i = 0; i < 7; ++i)
        button ("Scroll keyboard right")->onClick();
    CHECK_FALSE (button ("Scroll keyboard right")->isEnabled());
    REQUIRE (waitForChooserScroll ([&] { return button ("G9") != nullptr; }));
    button ("G9")->onClick();
    CHECK (assigned == 127);
    open();
    for (auto* child : chooser.getChildren())
    {
        CHECK (dynamic_cast<juce::TextEditor*> (child) == nullptr);
        CHECK (child->getTitle() != "Assign MIDI note");
    }
    CHECK (chooser.isAlwaysOnTop());

}

TEST_CASE ("Piano keys assign on press and audition each scrubbed note once", "[native-ui][note-chooser]")
{
    const bool compact = GENERATE (false, true);
    PluginProcessor processor;
    processor.prepareToPlay (44100.0, 512);
    NativeEditor editor (processor);
    if (compact)
        editor.setCompactViewport (true, 814, 409);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    NoteChooser* chooser = nullptr;
    auto* grid = findPatternGrid (editor);
    for (auto* child : editor.getChildren())
    {
        if (auto* candidate = dynamic_cast<NoteChooser*> (child)) chooser = candidate;
    }
    REQUIRE (chooser != nullptr);
    REQUIRE (grid != nullptr);
    for (auto* child : grid->getChildren())
        if (child->getTitle() == "MIDI note channel 1")
            dynamic_cast<NoteInput*> (child)->onChoose();
    REQUIRE (chooser->isVisible());
    for (const auto* title : { "Scroll keyboard left", "Scroll keyboard right" })
    {
        auto* arrow = chooserButton (*chooser, title);
        REQUIRE (arrow != nullptr);
        CHECK (arrow->getWidth() == 42);
        CHECK (arrow->getHeight() == 42);
        CHECK (chooser->getComponentAt (arrow->getBounds().getTopLeft()) == arrow);
        CHECK (chooser->getComponentAt (arrow->getBounds().getBottomRight().translated (-1, -1)) == arrow);
    }
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        auto stream = juce::File (directory).getChildFile (compact ? "note-chooser-two-octaves-mobile.png" : "note-chooser-four-octaves.png").createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds()), *stream));
    }
    const auto key = [&] (const juce::String& name) -> juce::Component* { return chooserButton (*chooser, name); };
    auto* startKey = key ("C1");
    REQUIRE (startKey != nullptr);
    const auto start = startKey->getLocalBounds().toFloat().getCentre().withY (90);
    startKey->mouseDown (gridEvent (*startKey, start, start, juce::ModifierKeys::leftButtonModifier));
    CHECK (editor.controller.state.playback.channels[0].note == 24);
    REQUIRE (chooser->isVisible());
    const auto endNote = compact ? 47 : 71;
    for (const auto& name : { "F#2", "F#2", compact ? "B2" : "B4" })
    {
        auto* target = key (name);
        REQUIRE (target != nullptr);
        const auto point = startKey->getLocalPoint (target, target->getLocalBounds().getCentre()).toFloat();
        startKey->mouseDrag (gridEvent (*startKey, point, start, juce::ModifierKeys::leftButtonModifier, true));
        CHECK (chooser->isVisible());
    }
    CHECK (editor.controller.state.playback.channels[0].note == endNote);
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    processor.processBlock (audio, midi);
    std::vector<int> heard;
    for (const auto event : midi)
        if (event.getMessage().isNoteOn()) heard.push_back (event.getMessage().getNoteNumber());
    CHECK (heard == std::vector<int> { 24, 42, endNote });
    chooser->dismiss();
    CHECK (processor.engineStateSnapshot().channels[0].note == endNote);
}

TEST_CASE ("Inspector cycle edits show the complete Chance cell", "[native-ui]")
{
    PluginProcessor processor;
    const int roll = GENERATE (1, 3);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90, 60, 4, 5, roll }));
    EditorController controller (processor);
    controller.selected.set (0);
    PatternGrid grid (controller);
    grid.setSize (Layout::fullWidth, juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();
    const auto cellBounds = grid.cellBounds ({ 0, 0 }).toNearestInt();
    controller.layer = Layer::chance;
    const auto chanceCell = grid.createComponentSnapshot (cellBounds);
    controller.layer = Layer::velocity;
    PreviewPanel inspector (controller);
    CycleEditor* cycle = nullptr;
    for (auto* child : inspector.getChildren())
        if (auto* editor = dynamic_cast<CycleEditor*> (child))
            cycle = editor;
    REQUIRE (cycle != nullptr);
    cycle->sync();
    bool sawCycle = false;
    controller.changed = [&]
    {
        if (controller.layer != Layer::cycle || sawCycle)
            return;
        sawCycle = true;
        const auto cycleCell = grid.createComponentSnapshot (cellBounds);
        int changedPixels = 0;
        for (int y = 0; y < cycleCell.getHeight(); ++y)
            for (int x = 0; x < cycleCell.getWidth(); ++x)
                if (cycleCell.getPixelAt (x, y) != chanceCell.getPixelAt (x, y))
                    ++changedPixels;
        CHECK (changedPixels == 0);
    };
    juce::Component* handle = nullptr;
    for (auto* child : cycle->getChildren())
        if (child->getTitle() == "Cycle length")
            handle = child;
    REQUIRE (handle != nullptr);
    const auto length = [&]
    {
        const auto& cell = controller.cell ({ 0, 0 });
        return roll == 1 ? cell.cycle : cell.splitGates.front().cycle();
    };
    const int originalLength = length();
    CHECK (handle->keyPressed (juce::KeyPress (juce::KeyPress::rightKey)));
    CHECK (sawCycle);
    CHECK (controller.layer == Layer::velocity);
    CHECK (length() == originalLength + 1);
    CHECK (controller.cell ({ 0, 0 }).probability == 60);
    controller.undo();
    CHECK (length() == originalLength);
    controller.changed = {};
}

TEST_CASE ("Inspector overview layers stay visible through value gestures and reject grid painting", "[native-ui][inspector-overview]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90, 60, 4, 5, 3 }));
    EditorController controller (processor);
    controller.selected.set (0);
    PreviewPanel inspector (controller);
    PatternGrid grid (controller);
    inspector.sync();
    const auto layer = GENERATE (Layer::nudge, Layer::roll);
    const auto title = layer == Layer::nudge ? "Selected timing nudge" : "Selected split";
    ValueControl* control = nullptr;
    for (auto* child : inspector.getChildren())
        if (child->getTitle() == title) control = dynamic_cast<ValueControl*> (child);
    REQUIRE (control != nullptr);
    control->onBegin();
    CHECK (grid.displayLayer() == layer);
    const auto before = controller.cell ({ 0, 0 });
    control->onChange (layer == Layer::nudge ? 20 : 6);
    CHECK (grid.displayLayer() == layer);
    control->onEnd();
    CHECK (controller.layer == Layer::velocity);
    const auto after = controller.cell ({ 0, 0 });
    CHECK (after != before);
    controller.undo();
    CHECK (controller.cell ({ 0, 0 }) == before);
    controller.inspectorHoverLayer = layer;
    grid.layout.steps = controller.state.playback.stepCount;
    grid.layout.channels = controller.state.playback.channelCount;
    grid.setSize (1340, 600);
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        juce::File folder (directory);
        folder.createDirectory();
        juce::FileOutputStream output (folder.getChildFile ("overview-" + juce::String (static_cast<int> (layer)) + ".png"));
        juce::PNGImageFormat().writeImageToStream (grid.createComponentSnapshot (grid.getLocalBounds()), output);
    }
    const auto centre = grid.layout.cell ({ 0, 0 }).getCentre();
    grid.mouseDown (gridEvent (grid, centre, centre, juce::ModifierKeys::leftButtonModifier));
    grid.mouseUp (gridEvent (grid, centre, centre, 0));
    CHECK_FALSE (controller.editing());
    CHECK (controller.cell ({ 0, 0 }) == before);
    // Overview values are observational even if generic value helpers are called.
    CHECK (withValue (before, layer, 99) == before);
}

TEST_CASE ("Inspector double-click resets one field across the selection in one undo", "[native-ui][inspector-reset]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 86, 73, 4, 5, 3 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 2, 1, 71, 62, 3, 2, 2 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 95, 88, 2, 1, 4 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell_nudge", { 1, 1, 1, 15 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell_nudge", { 1, 1, 2, -8 }));
    EditorController controller (processor);
    controller.begin ("Set up split cycles");
    for (int step : { 0, 1 })
    {
        auto cell = controller.cell ({ 0, step });
        for (int part = 0; part < cell.roll; ++part)
            cell.splitGates[static_cast<size_t> (part)].setCycle (4, 5);
        controller.editCell ({ 0, step }, cell);
    }
    controller.commit();
    controller.clearHistory();
    controller.selected.set (0);
    controller.selected.set (1);
    PreviewPanel inspector (controller);
    inspector.setSize (1400, 174);
    inspector.setInspectorBounds ({ 288, 0, 1090, 174 });
    inspector.sync();
    const auto original = std::array { controller.cell ({ 0, 0 }), controller.cell ({ 0, 1 }), controller.cell ({ 0, 2 }) };
    auto expected = original;
    const auto field = GENERATE ("Velocity", "Prob", "Nudge", "Split", "Cycle");
    juce::Component* clickTarget = nullptr;
    juce::Component* handle = nullptr;
    CycleEditor* cycleEditor = nullptr;
    std::vector<std::pair<juce::Component*, juce::Rectangle<int>>> beatBounds;
    for (auto* child : inspector.getChildren())
    {
        if (auto* value = dynamic_cast<ValueControl*> (child); value != nullptr && value->caption == field)
            clickTarget = value;
        if (auto* cycle = dynamic_cast<CycleEditor*> (child); cycle != nullptr && juce::String (field) == "Cycle")
        {
            cycleEditor = cycle;
            for (auto* part : cycle->getChildren())
            {
                if (part->getTitle() == "Cycle length")
                    handle = part;
                if (auto* beat = dynamic_cast<juce::Button*> (part))
                {
                    beatBounds.emplace_back (beat, beat->getBounds());
                }
            }
        }
    }
    if (cycleEditor != nullptr)
    {
        const auto area = GENERATE (0, 1, 2, 3, 4);
        CAPTURE (area);
        REQUIRE (beatBounds.size() == 8);
        // Active, inactive and out-of-cycle beats, the handle, a gutter, and the caption.
        clickTarget = area < 3 ? beatBounds[std::array<size_t, 3> { 2, 1, 6 }[static_cast<size_t> (area)]].first
                              : area == 3 ? handle : cycleEditor;
    }
    REQUIRE (clickTarget != nullptr);
    const auto* cycleBeat = cycleEditor != nullptr ? dynamic_cast<juce::Button*> (clickTarget) : nullptr;
    const bool beatWasOn = cycleBeat != nullptr && cycleBeat->getToggleState();
    const int handleX = handle != nullptr ? handle->getX() : 0;
    auto point = clickTarget->getLocalBounds().toFloat().getCentre();
    if (clickTarget == cycleEditor)
    {
        const bool caption = GENERATE (false, true);
        point = caption ? cycleEditor->getLocalBounds().toFloat().getTopLeft().translated (2.0f, 5.0f)
                        : point.withX (1.0f);
        CHECK (cycleEditor->getComponentAt (point.toInt()) == cycleEditor);
    }
    for (int clicks : { 1, 2 })
    {
        const auto event = gridEvent (*clickTarget, point, point, juce::ModifierKeys::leftButtonModifier, false, clicks);
        clickTarget->mouseDown (event);
        clickTarget->mouseUp (event);
        if (clicks == 1)
        {
            CHECK_FALSE (controller.canUndo());
            if (cycleBeat != nullptr && cycleBeat->getButtonText().getIntValue() <= original.front().splitGates.front().cycle())
                CHECK (cycleBeat->getToggleState() != beatWasOn);
        }
        else
            clickTarget->mouseDoubleClick (event);
    }
    for (auto& cell : std::span (expected).first (2))
    {
        const juce::String name (field);
        if (name == "Velocity") cell.velocity = CellDefaults::velocity;
        else if (name == "Prob") cell.probability = CellDefaults::probability;
        else if (name == "Nudge") cell.nudge = CellDefaults::nudge;
        else if (name == "Split") cell.roll = CellDefaults::roll;
        else for (int part = 0; part < cell.roll; ++part)
            cell.splitGates[static_cast<size_t> (part)].setCycle (CellDefaults::cycle, CellDefaults::cycleMask);
    }
    for (int i = 0; i < 3; ++i)
        CHECK (controller.cell ({ 0, i }) == expected[static_cast<size_t> (i)]);
    for (const auto& [beat, bounds] : beatBounds)
        CHECK (beat->getBounds() == bounds);
    if (handle != nullptr)
        CHECK (handle->getX() < handleX);
    REQUIRE (controller.canUndo());
    controller.undo();
    for (int i = 0; i < 3; ++i)
        CHECK (controller.cell ({ 0, i }) == original[static_cast<size_t> (i)]);
    CHECK_FALSE (controller.canUndo());
}

TEST_CASE ("Inspector cycle edits support both whole steps and individual split hits", "[native-ui][split-edits]")
{
    PluginProcessor processor;
    EditorController controller (processor);
    const Location split { 0, 0 }, single { 0, 8 }, unselected { 0, 9 };
    const int span = GENERATE (1, 4);
    const bool individual = GENERATE (false, true);
    Cell roll { .enabled = true, .velocity = 84, .cycle = 2, .cycleMask = 1, .roll = 3, .span = span };
    roll.splitGates[0].setCycle (4, 5);
    roll.splitGates[1].setCycle (4, 4);
    roll.splitGates[1].setProbability (23);
    roll.splitGates[3].setCycle (7, 64);
    roll.setSplitVelocity (2, 43);
    const Cell plain { .enabled = true, .cycle = 4, .cycleMask = 5 };
    controller.begin ("Set up cycle selection");
    controller.editCell (split, roll);
    controller.editCell (single, plain);
    controller.editCell (unselected, roll);
    controller.commit();
    controller.clearHistory();
    controller.selected.set (static_cast<size_t> (split.key()));
    controller.selected.set (static_cast<size_t> (single.key()));

    PatternGrid grid (controller);
    if (individual)
    {
        controller.layer = Layer::chance;
        controller.selectLatched = true;
        grid.setSize (1338, 554);
        grid.sync();
        const auto body = grid.layout.cellArtwork (grid.cellBounds (split));
        const auto point = body.getCentre().withY (body.getY() + 0.82f * body.getHeight());
        grid.mouseDown (gridEvent (grid, point, point, juce::ModifierKeys::leftButtonModifier));
        grid.mouseUp (gridEvent (grid, point, point, 0));
        REQUIRE (controller.selection() == std::vector { split });
        REQUIRE (controller.selectedSplitCycle());
        CHECK (controller.selectedSplitCycle()->index == 1);
    }

    PreviewPanel inspector (controller);
    inspector.setSize (1400, 174);
    inspector.setInspectorBounds ({ 288, 0, 1090, 174 });
    inspector.sync();
    CycleEditor* cycle = nullptr;
    for (auto* child : inspector.getChildren())
        if (auto* candidate = dynamic_cast<CycleEditor*> (child))
            cycle = candidate;
    REQUIRE (cycle != nullptr);
    juce::Component* handle = nullptr;
    std::array<juce::TextButton*, 8> beats {};
    for (auto* child : cycle->getChildren())
    {
        if (child->getTitle() == "Cycle length") handle = child;
        if (auto* beat = dynamic_cast<juce::TextButton*> (child))
            beats[static_cast<size_t> (beat->getButtonText().getIntValue() - 1)] = beat;
    }
    REQUIRE (handle != nullptr);
    REQUIRE (beats[0] != nullptr);
    REQUIRE (beats[1] != nullptr);
    REQUIRE (beats[2] != nullptr);
    REQUIRE (beats[3] != nullptr);
    CHECK_FALSE (beats[1]->getToggleState());
    CHECK (beats[0]->getToggleState() != individual);
    CHECK (beats[2]->getToggleState());

    const int gesture = GENERATE (0, 1, 2);
    int length = 4, mask = individual ? 4 : 5;
    if (gesture == 0)
    {
        beats[1]->onClick();
        mask ^= 1 << 1;
    }
    else if (gesture == 1)
    {
        CHECK (handle->keyPressed (juce::KeyPress (juce::KeyPress::rightKey)));
        length = 5;
    }
    else
    {
        auto& beat = static_cast<juce::Component&> (*beats[2]);
        const auto start = beat.getLocalBounds().toFloat().getCentre();
        const auto end = beat.getLocalPoint (beats[3], beats[3]->getLocalBounds().toFloat().getCentre());
        beat.mouseDown (gridEvent (beat, start, start, juce::ModifierKeys::leftButtonModifier));
        beat.mouseDrag (gridEvent (beat, end, start, juce::ModifierKeys::leftButtonModifier, true));
        beat.mouseUp (gridEvent (beat, end, start, 0, true));
        mask = (mask & ~(1 << 2)) | (1 << 3);
    }

    auto expectedRoll = roll;
    for (int part = 0; part < roll.roll; ++part)
        if (!individual || part == 1)
            expectedRoll.splitGates[static_cast<size_t> (part)].setCycle (length, mask);
    auto expectedPlain = plain;
    if (!individual)
    {
        expectedPlain.cycle = length;
        expectedPlain.cycleMask = mask;
    }
    CHECK (controller.cell (split) == expectedRoll);
    CHECK (controller.cell (single) == expectedPlain);
    CHECK (controller.cell (unselected) == roll);
    REQUIRE (controller.canUndo());
    controller.undo();
    CHECK (controller.cell (split) == roll);
    CHECK (controller.cell (single) == plain);
    CHECK_FALSE (controller.canUndo());
    controller.redo();
    CHECK (controller.cell (split) == expectedRoll);
    CHECK (controller.cell (single) == expectedPlain);
}

TEST_CASE ("Cycle beat drags preview and commit only on a valid release", "[native-ui][cycle-drag]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90, 60, 4, 1, 2 }));
    EditorController controller (processor);
    CycleEditor cycle (controller);
    cycle.locations = [] { return std::vector<Location> { { 0, 0 } }; };
    cycle.setSize (400, 120);
    cycle.setVisible (true);
    cycle.sync();
    juce::Button* from = nullptr;
    juce::Button* to = nullptr;
    juce::Button* next = nullptr;
    juce::Component* handle = nullptr;
    for (auto* child : cycle.getChildren())
    {
        if (child->getTitle() == "Cycle length") handle = child;
        if (auto* button = dynamic_cast<juce::Button*> (child))
        {
            if (button->getButtonText() == "1") from = button;
            if (button->getButtonText() == "4") to = button;
            if (button->getButtonText() == "5") next = button;
        }
    }
    REQUIRE (from != nullptr);
    REQUIRE (to != nullptr);
    REQUIRE (next != nullptr);
    REQUIRE (handle != nullptr);
    CHECK (handle->getWidth() == Layout::trackHandleWidth);
    CHECK (handle->getX() < to->getRight());
    CHECK (to->getRight() + 4 == next->getX());
    CHECK (handle->getBounds().getCentreX() == to->getRight() + 2);
    CHECK (cycle.getComponentAt (handle->getBounds().getCentre()) == handle);
    CHECK (cycle.getComponentAt (to->getBounds().getCentre()) == to);
    const auto before = controller.cell ({ 0, 0 });
    const auto start = from->getLocalBounds().toFloat().getCentre();
    auto destination = from->getLocalPoint (to, to->getLocalBounds().toFloat().getCentre());
    const int mode = GENERATE (0, 1, 2, 3);
    if (mode == 2)
        destination.y = -20;
    auto& dragComponent = static_cast<juce::Component&> (*from);
    dragComponent.mouseDown (gridEvent (*from, start, start, juce::ModifierKeys::leftButtonModifier));
    dragComponent.mouseDrag (gridEvent (*from, destination, start, juce::ModifierKeys::leftButtonModifier, true));
    CHECK (controller.cell ({ 0, 0 }) == before);
    CHECK_FALSE (controller.canUndo());
    if (mode == 1)
        cycle.cancelGesture();
    if (mode == 3)
    {
        REQUIRE (processor.dispatchUiEngineCommand ("cell_probability", { 1, 1, 1, 30 }));
        controller.refresh();
    }
    dragComponent.mouseUp (gridEvent (*from, destination, start, 0, true));
    auto expected = before;
    if (mode == 0)
        expected.cycleMask = 8;
    if (mode == 3)
        expected.probability = 30;
    CHECK (controller.cell ({ 0, 0 }) == expected);
    if (mode == 0)
    {
        REQUIRE (controller.canUndo());
        controller.undo();
        CHECK (controller.cell ({ 0, 0 }) == before);
        CHECK_FALSE (controller.canUndo());
        controller.redo();
        CHECK (controller.cell ({ 0, 0 }) == expected);
    }
    else
        CHECK_FALSE (controller.canUndo());
}

TEST_CASE ("Disabled cycle handles reject input and cancel active drags", "[native-ui]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90, 60, 4, 5, 3 }));
    EditorController controller (processor);
    CycleEditor cycle (controller);
    cycle.locations = [&] { return controller.selection (true); };
    cycle.setSize (400, 120);
    cycle.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    cycle.setVisible (true);
    juce::Component* handle = nullptr;
    for (auto* child : cycle.getChildren())
        if (child->getTitle() == "Cycle length")
            handle = child;
    REQUIRE (handle != nullptr);
    const auto event = [&] (float x, bool dragged = false)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { x, 10.0f },
            juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 1, 0, 0, 0, 0,
            handle, handle, now, { 4.0f, 10.0f }, now, 1, dragged);
    };

    SECTION ("No selection")
    {
        cycle.sync();
    }
    SECTION ("Disabled with a selection")
    {
        controller.selected.set (0);
        cycle.sync();
        cycle.setEnabled (false);
    }
    SECTION ("Selection cleared during a drag")
    {
        controller.selected.set (0);
        cycle.sync();
        handle->mouseDown (event (4));
        REQUIRE (controller.editing());
        handle->mouseDrag (event (55, true));
        REQUIRE (controller.cell ({ 0, 0 }).cycle > 4);
        controller.selected.reset();
        cycle.sync();
    }

    CHECK_FALSE (handle->isEnabled());
    CHECK_FALSE (handle->getWantsKeyboardFocus());
    CHECK (handle->getMouseCursor() == juce::MouseCursor::NormalCursor);
    handle->mouseDown (event (4));
    handle->mouseDrag (event (100, true));
    handle->mouseUp (event (100, true));
    CHECK_FALSE (handle->keyPressed (juce::KeyPress (juce::KeyPress::rightKey)));
    CHECK_FALSE (controller.editing());
    CHECK_FALSE (controller.canUndo());
    CHECK (controller.layer == Layer::velocity);
    CHECK (controller.cell ({ 0, 0 }).cycle == 4);

    controller.selected.set (0);
    cycle.sync();
    CHECK (handle->isEnabled());
    CHECK (handle->getWantsKeyboardFocus());
    CHECK (handle->getMouseCursor() == horizontalResizeCursor());
    CHECK (handle->keyPressed (juce::KeyPress (juce::KeyPress::rightKey)));
    CHECK (controller.cell ({ 0, 0 }).cycle == 5);
}

TEST_CASE ("Standalone restores the saved UI scale before creating its editor", "[native-ui]")
{
    juce::TemporaryFile temporary (".settings");
    juce::PropertiesFile::Options options;
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    const int percent = GENERATE (50, 75, 100, 120, 200, 400);
    {
        PluginProcessor previousSession;
        previousSession.setProjectUiScalePercent (percent);
        juce::PropertiesFile settings (temporary.getFile(), options);
        ksh::saveStandaloneUiScale (previousSession, settings);
        REQUIRE (settings.saveIfNeeded());
    }
    PluginProcessor nextSession;
    juce::PropertiesFile settings (temporary.getFile(), options);
    ksh::restoreStandaloneUiScale (nextSession, settings);
    REQUIRE (nextSession.getProjectUiScalePercent() == percent);
    std::unique_ptr<juce::AudioProcessorEditor> editor (nextSession.createEditor());
    const auto* view = dynamic_cast<NativeEditor*> (editor->getChildComponent (0));
    REQUIRE (view != nullptr);
    CHECK (editor->getWidth() == juce::roundToInt (view->layout.width() * UiScale::factor (percent)));
    CHECK (editor->getHeight() == juce::roundToInt (view->layout.height() * UiScale::factor (percent)));
    CHECK (nextSession.getProjectUiScalePercent() == percent);
}

TEST_CASE ("Legacy standalone zoom migrates to the smaller 100 percent baseline once", "[native-ui]")
{
    PluginProcessor processor;
    juce::PropertySet settings;
    settings.setValue ("uiScalePercent", 85);
    ksh::restoreStandaloneUiScale (processor, settings);
    CHECK (processor.getProjectUiScalePercent() == 100);
    ksh::saveStandaloneUiScale (processor, settings);
    ksh::restoreStandaloneUiScale (processor, settings);
    CHECK (processor.getProjectUiScalePercent() == 100);
    std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
    CHECK (editor->getWidth() == juce::roundToInt (Layout {}.width() * UiScale::factor (100)));
}

TEST_CASE ("Standalone UI scale defaults and limits remain valid", "[native-ui]")
{
    PluginProcessor processor;
    juce::PropertySet settings;
    ksh::restoreStandaloneUiScale (processor, settings);
    CHECK (processor.getProjectUiScalePercent() == 100);
    settings.setValue ("uiScalePercent", -10);
    ksh::restoreStandaloneUiScale (processor, settings);
    CHECK (processor.getProjectUiScalePercent() == 50);
    settings.setValue ("uiScalePercent", 500);
    ksh::restoreStandaloneUiScale (processor, settings);
    CHECK (processor.getProjectUiScalePercent() == 400);
}

TEST_CASE ("The desktop plug-in default fits a laptop display and leaves room for the host frame", "[native-ui][editor-scale]")
{
    const float workHeight = GENERATE (845.0f, 920.0f, 1440.0f);
    const Layout layout;
    const auto scale = UiScale::pluginDefaultFactor (layout.width(), layout.height(), 1440.0f, workHeight);
    CHECK (scale <= UiScale::baseline);
    CHECK (layout.width() * scale <= 1408.0f);
    CHECK (layout.height() * scale <= workHeight - 111.0f);
    CHECK (UiScale::factor (UiScale::maximumPercent) > scale * 3.0f);

    PluginProcessor processor;
    std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
    CHECK (processor.getUserUiScalePercent() == 0);
    const auto* view = dynamic_cast<NativeEditor*> (editor->getChildComponent (0));
    REQUIRE (view != nullptr);
    editor->setSize (juce::roundToInt (view->layout.width() * UiScale::factor (180)),
                     juce::roundToInt (view->layout.height() * UiScale::factor (180)));
    CHECK (processor.getProjectUiScalePercent() == 180);
}

namespace
{
    struct GestureCounter final : juce::AudioProcessorListener
    {
        int parameterIndex = -1, begins = 0, ends = 0, depth = 0, maxDepth = 0;
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
        void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int index) override
        {
            if (index != parameterIndex)
                return;
            ++begins;
            maxDepth = juce::jmax (maxDepth, ++depth);
        }
        void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int index) override
        {
            if (index != parameterIndex)
                return;
            ++ends;
            --depth;
        }
    };

    ValueControl* findValueControl (juce::Component& parent, const juce::String& caption)
    {
        for (auto* child : parent.getChildren())
            if (auto* control = dynamic_cast<ValueControl*> (child); control && control->caption == caption)
                return control;
        return nullptr;
    }

    void scroll (ValueControl& control, int ticks)
    {
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent event (juce::Desktop::getInstance().getMainMouseSource(), { 4, 4 }, {}, 1, 0, 0, 0, 0, &control, &control, now, { 4, 4 }, now, 0, false);
        juce::MouseWheelDetails wheel {};
        wheel.deltaY = ticks > 0 ? 0.1f : -0.1f;
        for (int i = 0; i < std::abs (ticks); ++i)
            control.mouseWheelMove (event, wheel);
    }
}

TEST_CASE ("CC hold transitions are painted at step and split onsets", "[native-ui][cc][render]")
{
    const bool compact = GENERATE (false, true);
    const bool shifted = GENERATE (false, true);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 1, 1, 74, 1 }));
    if (shifted)
    {
        REQUIRE (processor.dispatchUiEngineCommand ("swing", { 37 }));
        REQUIRE (processor.dispatchUiEngineCommand ("swing_subdivision", { 1 }));
    }
    EditorController controller (processor);
    const Location split { 0, 3 };
    Cell values { .enabled = true, .roll = 2, .nudge = shifted ? 15 : 0, .ccValue = 112 };
    values.setSplitControllerValue (1, 16);
    controller.begin ("Set CC values");
    controller.editCell ({ 0, 1 }, Cell { .enabled = true, .ccValue = 16 });
    controller.editCell (split, values);
    controller.commit();

    PatternGrid grid (controller);
    grid.layout.compact = compact;
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();
    const auto image = grid.createComponentSnapshot (grid.getLocalBounds());
    const auto body = grid.layout.cellArtwork (grid.cellBounds (split));
    const auto accent = Palette::channel (split.channel, controller.drumColors);
    const int midValueY = juce::roundToInt (body.getCentreY());

    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    juce::MidiBuffer midi;
    runner.processBlock (controller.state.playback, 0.0, 120.0, true, 30000, midi);
    std::vector<int> onsets;
    for (const auto event : midi)
        if (const auto message = event.getMessage(); message.isController() && message.getControllerNumber() == 74)
            onsets.push_back (event.samplePosition);
    REQUIRE (onsets.size() == 3);
    for (const int part : { 0, 1 })
    {
        const auto visualX = grid.layout.gridLeft() + grid.layout.cellWidth() * static_cast<float> (onsets[static_cast<size_t> (part + 1)]) / 6000.0f;
        const int onsetX = static_cast<int> (std::floor (visualX));
        const int segmentCentreX = juce::roundToInt (body.getX() + (static_cast<float> (part) + 0.5f) * body.getWidth() / 2.0f);
        CHECK (image.getPixelAt (onsetX, midValueY) == accent);
        CHECK (image.getPixelAt (segmentCentreX, midValueY) != accent);
    }
}

TEST_CASE ("CC hold lines end flat at the loop boundaries", "[native-ui][cc][render]")
{
    const bool reverse = GENERATE (false, true);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 1, 1, 74, 1 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_loop_length", { 1, 7, 3 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_playback_mode", { 1, reverse ? "reverse" : "normal" }));
    EditorController controller (processor);
    controller.begin ("Set CC values");
    controller.editCell ({ 0, 2 }, Cell { .enabled = true, .ccValue = 16 });
    controller.editCell ({ 0, 8 }, Cell { .enabled = true, .ccValue = 112 });
    controller.commit();

    PatternGrid grid (controller);
    grid.layout.compact = true;
    grid.layout.compactWidth = 778.0f; // A 640 px grid puts loop edges on whole pixels.
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();
    const auto image = grid.createComponentSnapshot (grid.getLocalBounds());
    const auto first = grid.layout.cell ({ 0, 2 });
    const int left = juce::roundToInt (first.getX());
    const int right = juce::roundToInt (grid.layout.cell ({ 0, 8 }).getRight()) - 1;
    const int middleY = juce::roundToInt (first.getCentreY());
    const auto accent = Palette::channel (0, controller.drumColors);

    const auto body = grid.layout.cellArtwork (first).reduced (0.0f, 3.0f);
    const auto yFor = [&body] (int value)
    {
        return static_cast<int> (std::floor (body.getBottom() - body.getHeight() * static_cast<float> (value) / 127.0f));
    };
    CHECK (image.getPixelAt (left + 2, yFor (16)) == accent);
    CHECK (image.getPixelAt (right - 2, yFor (112)) == accent);

    // Compare the edge against a flat track to account for the border painted over it.
    controller.begin ("Match CC values");
    controller.editCell ({ 0, 8 }, Cell { .enabled = true, .ccValue = 16 });
    controller.commit();
    grid.sync();
    const auto flat = grid.createComponentSnapshot (grid.getLocalBounds());
    CHECK (image.getPixelAt (left, middleY) == flat.getPixelAt (left, middleY));
    CHECK (image.getPixelAt (right, middleY) == flat.getPixelAt (right, middleY));
}

TEST_CASE ("The CC glide line follows emitted MIDI values at their actual beat positions", "[native-ui][cc][render]")
{
    const auto* mode = GENERATE ("normal", "reverse", "ping_pong", "reverse_ping_pong");
    const bool reverse = juce::String (mode).startsWith ("reverse");
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 1, 1, 74, 4 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_loop_length", { 1, 7, 3 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_playback_mode", { 1, mode }));
    REQUIRE (processor.dispatchUiEngineCommand ("swing", { 43 }));
    REQUIRE (processor.dispatchUiEngineCommand ("swing_subdivision", { 1 }));
    EditorController controller (processor);
    Cell split { .enabled = true, .roll = 2, .nudge = 15, .ccValue = 109, .ccGlide = 1 };
    split.setSplitControllerValue (1, 81);
    split.splitGates[1].setCycle (2, 0b01);
    Cell span { .enabled = true, .roll = 3, .span = 2, .ccValue = 100, .ccGlide = 1 };
    span.setSplitControllerValue (1, 59);
    span.setSplitControllerValue (2, 34);
    controller.begin ("Set CC curve");
    controller.editCell ({ 0, 2 }, Cell { .enabled = true, .ccValue = 18, .ccGlide = 1 });
    controller.editCell ({ 0, 4 }, split);
    controller.editCell ({ 0, 5 }, Cell { .enabled = true, .cycle = 2, .cycleMask = 0b10, .ccValue = 115 });
    controller.editCell ({ 0, 6 }, span);
    controller.editCell ({ 0, 8 }, Cell { .enabled = true, .ccValue = 42, .ccGlide = 1 });
    controller.commit();

    PatternGrid grid (controller);
    // The compact layout removes desktop loop grips. A wider test viewport
    // gives the individual MIDI holds enough pixels to sample their middles.
    grid.layout.compact = true;
    grid.layout.compactWidth = 3.0f * Layout::fullWidth;
    grid.layout.compactHeight = Layout::fullHeight;
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();
    const auto image = grid.createComponentSnapshot (grid.getLocalBounds());
    const auto loop = controller.loop (0);
    const auto first = grid.layout.cell ({ 0, loop.loopStart });
    const auto body = grid.layout.cellArtwork (first).reduced (0.0f, 3.0f);
    const auto accent = Palette::channel (0, controller.drumColors);

    auto runner = std::make_unique<MidiPlaybackRunner>();
    runner->prepare (48000.0);
    juce::MidiBuffer midi;
    constexpr int samplesPerStep = 6000;
    const int end = loop.loopLength * samplesPerStep;
    runner->processBlock (controller.state.playback, 0.0, 120.0, true, end, midi);
    std::vector<std::pair<int, int>> events;
    for (const auto event : midi)
        if (const auto message = event.getMessage(); message.isController() && message.getControllerNumber() == 74)
            events.emplace_back (event.samplePosition, message.getControllerValue());
    REQUIRE (events.size() > 12);
    CHECK (std::ranges::none_of (events, [] (auto event) { return event.second == 115; }));

    int comparisons = 0;
    for (size_t i = 0; i < events.size(); ++i)
    {
        const auto [sample, value] = events[i];
        const int next = i + 1 < events.size() ? events[i + 1].first : end;
        const float heldWidth = static_cast<float> (next - sample) / samplesPerStep * grid.layout.cellWidth();
        if (heldWidth < 3.5f)
            continue;
        const float step = static_cast<float> (sample + (next - sample) / 2) / samplesPerStep;
        const int x = static_cast<int> (std::floor (first.getX() + (reverse ? static_cast<float> (loop.loopLength) - step : step) * grid.layout.cellWidth()));
        const int y = static_cast<int> (std::floor (body.getBottom() - body.getHeight() * static_cast<float> (value) / 127.0f));
        CAPTURE (mode, sample, next, value, x, y);
        CHECK (image.getPixelAt (x, y) == accent);
        ++comparisons;
    }
    CHECK (comparisons > 8);
}

TEST_CASE ("Grid swing and nudge positions match MIDI timing for each roll hit", "[native-ui][swing-display][render]")
{
    const int swing = GENERATE (0, 37, 100);
    const int subdivision = GENERATE (0, 1);
    const int nudge = GENERATE (-25, 25);
    const bool compact = GENERATE (false, true);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 6, 1, 90, 100, 1, 1, 4 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell_nudge", { 1, 1, 6, nudge }));
    REQUIRE (processor.dispatchUiEngineCommand ("swing", { swing }));
    REQUIRE (processor.dispatchUiEngineCommand ("swing_subdivision", { subdivision }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.layout.compact = compact;
    grid.layout.reverseTracks = true;
    grid.layout.firstTrack = grid.layout.maxFirstTrack();
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();
    MidiPlaybackRunner runner;
    runner.prepare (48000.0);
    juce::MidiBuffer midi;
    runner.processBlock (controller.state.playback, 0.0, 120.0, true, 60000, midi);
    int part = 0;
    for (const auto event : midi)
    {
        if (!event.getMessage().isNoteOn())
            continue;
        REQUIRE (part < 4);
        const float visualStep = (grid.hitPosition ({ 0, 5 }, part).x - grid.layout.gridLeft()) / grid.layout.cellWidth();
        CHECK (visualStep == Catch::Approx (static_cast<double> (event.samplePosition) / 6000.0).margin (0.0001));
        ++part;
    }
    CHECK (part == 4);
    CHECK (grid.cellBounds ({ 0, 5 }).getX() == Catch::Approx (grid.hitPosition ({ 0, 5 }).x));
    // Live swing edits must move accessible bounds as well as the paint position.
    REQUIRE (processor.dispatchUiEngineCommand ("swing", { swing == 0 ? 100 : 0 }));
    controller.refresh();
    grid.sync();
    auto* accessible = grid.getChildComponent (5);
    REQUIRE (accessible != nullptr);
    CHECK (accessible->getX() == grid.cellBounds ({ 0, 5 }).toNearestInt().getX());
    const auto position = grid.cellBounds ({ 0, 5 }).getCentre();
    grid.mouseDown (gridEvent (grid, position, position, juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier));
    grid.mouseUp (gridEvent (grid, position, position, juce::ModifierKeys::shiftModifier));
    CHECK (controller.selected.test (5));
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty() && swing == 0 && nudge == 25)
    {
        auto stream = juce::File (directory).getChildFile ("swing-grid-" + juce::String (compact ? "compact-" : "desktop-") + juce::String (subdivision) + ".png").createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (grid.createComponentSnapshot (grid.getLocalBounds()), *stream));
    }
}

TEST_CASE ("Hiding swing moves grid hits and editing targets while retaining nudge", "[native-ui][swing-display]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 4, 1, 90 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell_nudge", { 1, 1, 4, 15 }));
    REQUIRE (processor.dispatchUiEngineCommand ("swing", { 80 }));
    REQUIRE (processor.dispatchUiEngineCommand ("swing_subdivision", { 1 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (1338, 554);
    grid.sync();
    const Location location { 0, 3 };
    const float width = grid.layout.cellWidth();
    const auto swung = grid.cellBounds (location);
    const auto document = processor.editorDocument();

    grid.layout.showSwing = false;
    grid.sync();
    const auto straight = grid.cellBounds (location);
    CHECK (straight.getX() == Catch::Approx (grid.layout.cell (location).getX() + width * 0.15f));
    CHECK (swung.getX() - straight.getX() == Catch::Approx (width * 0.8f));
    REQUIRE (grid.getChildComponent (3) != nullptr);
    CHECK (grid.getChildComponent (3)->getBounds() == straight.toNearestInt());
    CHECK (processor.engineStateSnapshot().swing == 80);
    CHECK (processor.editorDocument() == document);

    const auto point = straight.getCentre();
    const int shift = juce::ModifierKeys::shiftModifier;
    grid.mouseDown (gridEvent (grid, point, point, shift | juce::ModifierKeys::leftButtonModifier));
    grid.mouseUp (gridEvent (grid, point, point, shift));
    CHECK (controller.selected.test (3));
}

TEST_CASE ("Selected empty steps follow visible swing in the grid", "[native-ui][swing-display]")
{
    const bool compact = GENERATE (false, true);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 2, 4, 1, 90 }));
    REQUIRE (processor.dispatchUiEngineCommand ("swing", { 80 }));
    REQUIRE (processor.dispatchUiEngineCommand ("swing_subdivision", { 1 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.layout.compact = compact;
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    const Location empty { 0, 3 };
    const auto slot = grid.layout.cell (empty);
    CHECK (grid.cellBounds (empty) == slot);

    controller.selected.set (static_cast<size_t> (empty.key()));
    grid.sync();
    const auto swung = grid.cellBounds (empty);
    CHECK (swung.getX() == Catch::Approx (slot.getX() + 0.8f * slot.getWidth()));
    CHECK (swung.getX() == Catch::Approx (grid.cellBounds ({ 1, 3 }).getX()));
    auto* accessible = grid.getChildComponent (empty.key());
    REQUIRE (accessible != nullptr);
    CHECK (accessible->getBounds() == swung.toNearestInt());

    grid.layout.showSwing = false;
    grid.sync();
    CHECK (grid.cellBounds (empty) == slot);
    CHECK (accessible->getBounds() == slot.toNearestInt());
    CHECK (controller.selected.test (static_cast<size_t> (empty.key())));

    grid.layout.showSwing = true;
    grid.sync();
    const auto point = swung.getCentre();
    REQUIRE (grid.layout.at (point) == Location { 0, 4 });
    grid.mouseDown (gridEvent (grid, point, point, juce::ModifierKeys::leftButtonModifier));
    grid.mouseUp (gridEvent (grid, point, point, 0));
    CHECK (controller.cell (empty).enabled);
    CHECK_FALSE (controller.cell ({ 0, 4 }).enabled);
}

TEST_CASE ("Swing display stays fixed through channel loops and directions", "[native-ui][swing-display]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 90 }));
    const int length = GENERATE (3, 4, 5);
    REQUIRE (processor.dispatchUiEngineCommand ("channel_loop_length", { 1, length, 2 }));
    REQUIRE (processor.dispatchUiEngineCommand ("swing", { 73 }));
    REQUIRE (processor.dispatchUiEngineCommand ("swing_subdivision", { 1 }));
    const int mode = GENERATE (0, 1, 2, 3);
    const std::array<const char*, 4> modes { "normal", "reverse", "ping_pong", "reverse_ping_pong" };
    REQUIRE (processor.dispatchUiEngineCommand ("channel_playback_mode", { 1, modes[static_cast<size_t> (mode)] }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.sync();
    const std::array<int, 6> reference { 0, 5, 8, 15, 32, 0 };
    const std::array<int, 4> expected { 1, length - 2, 1, length - 2 };
    const auto initialBounds = grid.getChildComponent (2)->getBounds();
    for (size_t visit = 0; visit < reference.size(); ++visit)
    {
        controller.playingStep = reference[visit] + 1;
        controller.playingGlobalStep = reference[visit];
        grid.sync();
        CHECK (grid.getChildComponent (2)->getBounds() == initialBounds);
        const double offset = swingDelayStepsForPosition (expected[static_cast<size_t> (mode)], 73, 1);
        CHECK (grid.hitPosition ({ 0, 2 }).x == Catch::Approx (grid.layout.cell ({ 0, 2 }).getX() + offset * grid.layout.cellWidth()));
    }
}

TEST_CASE ("Swung playback advances the editor playhead without syncing document controls", "[native-ui][swing-display]")
{
    struct Transport final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override { return position; }
        PositionInfo position;
    } transport;
    PluginProcessor processor;
    processor.prepareToPlay (48000.0, 512);
    processor.setPlayHead (&transport);
    REQUIRE (processor.dispatchUiEngineCommand ("swing", { 60 }));
    EditorController controller (processor);
    int changes = 0;
    controller.changed = [&] { ++changes; };
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    transport.position.setBpm (120.0);
    transport.position.setIsPlaying (true);
    for (int step = 0; step < 4; ++step)
    {
        transport.position.setPpqPosition (step * 0.25);
        midi.clear();
        processor.processBlock (audio, midi);
        CHECK_FALSE (controller.poll());
        CHECK (controller.playingStep == step + 1);
        CHECK (controller.playingGlobalStep == step);
    }
    CHECK (changes == 0);

    REQUIRE (processor.dispatchUiEngineCommand ("swing", { 35 }));
    CHECK (controller.poll());
    CHECK (changes == 1);
}

TEST_CASE ("Nudge adjusts a selection together, preserves differences, and supports undo and cancel", "[native-ui][nudge]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 90, 60, 4, 5, 3 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 6, 1, 70, 80, 3, 2, 4 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell_nudge", { 1, 1, 3, -20 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell_nudge", { 1, 1, 6, 30 }));
    NativeEditor editor (processor);
    const int viewport = GENERATE (0, 1, 2, 3);
    const bool compact = viewport >= 2;
    editor.layout.touchTracks = viewport != 0;
    editor.setCompactViewport (compact, 814, 409, viewport == 3);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    PreviewPanel* inspector = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* panel = dynamic_cast<PreviewPanel*> (child))
            inspector = panel;
    REQUIRE (inspector != nullptr);
    auto* nudge = findValueControl (*inspector, "Nudge");
    REQUIRE (nudge != nullptr);
    editor.controller.selected.set (2);
    editor.controller.selected.set (5);
    editor.sync();
    CHECK (nudge->isVisible());
    CHECK (nudge->isEnabled());
    CHECK (nudge->mixed);
    const auto first = editor.controller.cell ({ 0, 2 });
    const auto second = editor.controller.cell ({ 0, 5 });
    CHECK (nudge->horizontalAdjustment);
    CHECK_FALSE (nudge->dragAcrossFullRange);
    const auto start = nudge->getLocalBounds().toFloat().getCentre();
    const int left = juce::ModifierKeys::leftButtonModifier;
    const auto down = gridEvent (*nudge, start, start, left);
    nudge->mouseDown (down);
    nudge->mouseDrag (gridEvent (*nudge, start.translated (viewport == 0 ? 64.0f : 94.0f, 0), start, left, true));
    CHECK (editor.controller.cell ({ 0, 2 }).nudge == 10);
    CHECK (editor.controller.cell ({ 0, 5 }).nudge == 60);
    nudge->mouseDrag (gridEvent (*nudge, start.translated (viewport == 0 ? -24.0f : -34.0f, 0), start, left, true));
    CHECK (editor.controller.cell ({ 0, 2 }).nudge == -30);
    CHECK (editor.controller.cell ({ 0, 5 }).nudge == 20);
    nudge->mouseDrag (gridEvent (*nudge, start.translated (0, -40), start, left, true));
    CHECK (editor.controller.cell ({ 0, 2 }).nudge == first.nudge);
    CHECK (editor.controller.cell ({ 0, 5 }).nudge == second.nudge);
    nudge->cancelGesture();
    editor.sync();
    nudge->onBegin();
    nudge->onChange (10);
    nudge->onEnd();
    auto expectedFirst = first, expectedSecond = second;
    expectedFirst.nudge = 10;
    expectedSecond.nudge = 60;
    CHECK (editor.controller.cell ({ 0, 2 }) == expectedFirst);
    CHECK (editor.controller.cell ({ 0, 5 }) == expectedSecond);
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        auto stream = juce::File (directory).getChildFile (compact ? "nudge-editor-compact.png" : "nudge-editor-desktop.png").createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds()), *stream));
    }
    editor.controller.undo();
    CHECK (editor.controller.cell ({ 0, 2 }) == first);
    CHECK (editor.controller.cell ({ 0, 5 }) == second);
    editor.controller.redo();
    CHECK (editor.controller.cell ({ 0, 2 }) == expectedFirst);
    CHECK (editor.controller.cell ({ 0, 5 }) == expectedSecond);
    nudge->onBegin();
    nudge->onChange (-40);
    nudge->onCancel();
    CHECK (editor.controller.cell ({ 0, 2 }) == expectedFirst);
    CHECK (editor.controller.cell ({ 0, 5 }) == expectedSecond);
    nudge->onBegin();
    nudge->onChange (100);
    nudge->onEnd();
    CHECK (editor.controller.cell ({ 0, 2 }).nudge == 50);
    CHECK (editor.controller.cell ({ 0, 5 }).nudge == 100);
    // Undo only the nudge field; a later recording/command edit must survive.
    REQUIRE (processor.dispatchUiEngineCommand ("cell_velocity", { 1, 1, 3, 55 }));
    editor.controller.undo();
    CHECK (editor.controller.cell ({ 0, 2 }).nudge == 10);
    CHECK (editor.controller.cell ({ 0, 2 }).velocity == 55);
    editor.controller.selected.reset();
    editor.sync();
    CHECK_FALSE (nudge->isEnabled());
}

TEST_CASE ("Nudged cell shapes and hit tests move with their timing", "[native-ui][render][nudge]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 90, 60, 4, 5, 3 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    const bool compact = GENERATE (false, true);
    grid.layout.compact = compact;
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    controller.layer = GENERATE (Layer::velocity, Layer::chance, Layer::nudge, Layer::roll, Layer::cycle);
    const int nudge = GENERATE (-50, 50);
    REQUIRE (processor.dispatchUiEngineCommand ("cell_nudge", { 1, 1, 3, nudge }));
    controller.refresh();
    grid.sync();
    const auto original = grid.layout.cell ({ 0, 2 });
    const auto shifted = grid.cellBounds ({ 0, 2 });
    CHECK (shifted.getX() == Catch::Approx (original.getX() + static_cast<float> (nudge) * grid.layout.cellWidth() / 100.0f));
    const auto point = shifted.getCentre().translated (nudge < 0 ? -5.0f : 5.0f, 0.0f);
    const int modifiers = juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier;
    grid.mouseDown (gridEvent (grid, point, point, modifiers));
    grid.mouseUp (gridEvent (grid, point, point, juce::ModifierKeys::shiftModifier));
    if (overviewLayer (controller.layer))
    {
        CHECK (controller.selected.none());
        CHECK_FALSE (controller.editing());
    }
    else
    {
        CHECK (controller.selected.test (2));
        CHECK (controller.selected.count() == 1);
    }
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        auto stream = juce::File (directory).getChildFile ("nudge-grid-" + juce::String (compact ? "compact-" : "desktop-") + juce::String (nudge) + "-" + juce::String (static_cast<int> (controller.layer)) + ".png").createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (grid.createComponentSnapshot (grid.getLocalBounds()), *stream));
    }
}

TEST_CASE ("Wheel inversion and keyboard shortcuts ignore retired preferences", "[native-ui][wheel]")
{
    juce::TemporaryFile settings (".settings");
    PluginProcessor processor;
    const int tracks = GENERATE (8, 16);
    REQUIRE (processor.dispatchUiEngineCommand ("channels", { tracks }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 80 }));
    for (const bool reopened : { false, true })
    {
        auto preferences = std::make_shared<juce::PropertiesFile> (settings.getFile(), juce::PropertiesFile::Options {});
        if (reopened)
        {
            preferences->setValue ("flipScrollwheelDirection", false);
            preferences->setValue ("keyboardModifiersEnabled", false);
        }
        NativeEditor editor (processor, preferences);
        editor.setSize (Layout::fullWidth, Layout::fullHeight);
        CHECK (editor.controller.shiftDown (juce::ModifierKeys::shiftModifier));
        CHECK (editor.controller.optionDown (juce::ModifierKeys::altModifier));
        CHECK (chooserButton (editor, "Flip scrollwheel direction") == nullptr);
        CHECK (chooserButton (editor, "Shift/Option shortcuts") == nullptr);
        auto* grid = findPatternGrid (editor);
        REQUIRE (grid != nullptr);
        const Location hit { 0, 2 };
        const auto checkDirection = [&] (int sign)
        {
            CAPTURE (sign, reopened);
            juce::MouseWheelDetails wheel {};
            wheel.deltaY = 0.1f;
            const auto point = grid->cellBounds (hit).getCentre();
            const int before = editor.controller.cell (hit).velocity;
            // A scrollable grid reserves plain wheel input for track navigation.
            const bool scrollable = tracks > Layout::defaultVisibleTracks;
            const int modifier = scrollable ? juce::ModifierKeys::shiftModifier : 0;
            grid->mouseWheelMove (gridEvent (*grid, point, point, modifier), wheel);
            CHECK (editor.controller.cell (hit).velocity == before + (scrollable ? 1 : 4) * sign);
            editor.controller.finishWheelEdit();
            for (bool reversed : { false, true })
            {
                ValueSlider slider;
                editor.addChildComponent (slider);
                slider.setRange (0, 100, 1);
                slider.setValue (50, juce::dontSendNotification);
                wheel.isReversed = reversed;
                slider.mouseWheelMove (gridEvent (slider, {}, {}, 0), wheel);
                CHECK ((slider.getValue() - 50) * (reversed ? -sign : sign) > 0);
            }
            WheelSteps smooth;
            wheel.isSmooth = true;
            wheel.deltaY = 0.06f;
            const auto event = gridEvent (*grid, point, point, 0);
            CHECK (smooth.read (event, wheel) == 0);
            CHECK (smooth.read (event, wheel) == sign);
        };
        checkDirection (-1);
    }
}

TEST_CASE ("Scroll wheel ticks on a value control make one undo step and one host gesture", "[native-ui]")
{
    PluginProcessor processor;
    juce::TemporaryFile settings (".settings");
    NativeEditor editor (processor, std::make_shared<juce::PropertiesFile> (settings.getFile(), juce::PropertiesFile::Options {}));
    GestureCounter gestures;
    gestures.parameterIndex = processor.getValueTreeState().getParameter ("swing")->getParameterIndex();
    processor.addListener (&gestures);
    auto* swing = findValueControl (editor, "Amount");
    REQUIRE (swing != nullptr);

    scroll (*swing, -5);
    CHECK (swing->isWheelGestureActive());
    CHECK (processor.engineStateSnapshot().swing == 5);
    CHECK (gestures.begins == 1);
    CHECK (gestures.ends == 0);

    juce::MessageManager::getInstance()->runDispatchLoopUntil (700);
    CHECK_FALSE (swing->isWheelGestureActive());
    CHECK (gestures.begins == 1);
    CHECK (gestures.ends == 1);
    CHECK (gestures.maxDepth == 1);
    CHECK (processor.getValueTreeState().getRawParameterValue ("swing")->load() == 5.0f);

    REQUIRE (editor.controller.canUndo());
    editor.controller.undo();
    CHECK (processor.engineStateSnapshot().swing == 0);
    CHECK_FALSE (editor.controller.canUndo());
    processor.removeListener (&gestures);
}

TEST_CASE ("A new edit closes an idle scroll gesture instead of joining it", "[native-ui]")
{
    PluginProcessor processor;
    juce::TemporaryFile settings (".settings");
    NativeEditor editor (processor, std::make_shared<juce::PropertiesFile> (settings.getFile(), juce::PropertiesFile::Options {}));
    auto& controller = editor.controller;
    auto* swing = findValueControl (editor, "Amount");
    REQUIRE (swing != nullptr);

    scroll (*swing, -2);
    REQUIRE (swing->isWheelGestureActive());
    controller.begin ("Toggle cell");
    CHECK_FALSE (swing->isWheelGestureActive());
    auto cell = controller.cell ({ 0, 0 });
    cell.enabled = true;
    controller.editCell ({ 0, 0 }, cell);
    controller.commit();

    controller.undo();
    CHECK_FALSE (controller.cell ({ 0, 0 }).enabled);
    CHECK (processor.engineStateSnapshot().swing == 2);
    controller.undo();
    CHECK (processor.engineStateSnapshot().swing == 0);

    scroll (*swing, -3);
    controller.cancel();
    CHECK_FALSE (swing->isWheelGestureActive());
    CHECK (processor.engineStateSnapshot().swing == 3);
}

TEST_CASE ("Macro gestures reach the host once and settings undo stays conditional", "[native-ui]")
{
    PluginProcessor processor;
    EditorController controller (processor);
    GestureCounter gestures;
    gestures.parameterIndex = processor.getValueTreeState().getParameter ("swing")->getParameterIndex();
    processor.addListener (&gestures);

    controller.begin ("Change swing", "swing");
    for (const int value : { 10, 20, 30 })
        controller.command ("swing", { value });
    controller.commit();
    CHECK (gestures.begins == 1);
    CHECK (gestures.ends == 1);
    CHECK (gestures.maxDepth == 1);

    REQUIRE (processor.dispatchUiEngineCommand ("channel_note", { 1, 50 }));
    controller.undo();
    CHECK (processor.engineStateSnapshot().swing == 0);
    CHECK (controller.state.playback.channels[0].note == 50);
    controller.redo();
    CHECK (processor.engineStateSnapshot().swing == 30);

    REQUIRE (processor.dispatchUiEngineCommand ("swing", { 45 }));
    controller.undo();
    CHECK (processor.engineStateSnapshot().swing == 45);
    processor.removeListener (&gestures);
}

TEST_CASE ("Pattern buttons distinguish clicks from MIDI drags and suppress selection after a drag", "[native-ui][midi-export]")
{
    PatternButton button;
    button.setBounds (0, 0, 80, 40);
    button.setVisible (true);
    int clicks = 0, drags = 0;
    button.onClick = [&] { ++clicks; };
    button.onDrag = [&] { ++drags; };
    const auto start = juce::Point<float> (20, 20);
    const int modifiers = juce::ModifierKeys::leftButtonModifier | GENERATE (0, static_cast<int> (juce::ModifierKeys::shiftModifier));
    auto down = [&]
    {
        button.mouseDown (gridEvent (button, start, start, modifiers));
        CHECK (button.isDown());
    };
    down();
    button.mouseUp (gridEvent (button, start, start, 0));
    CHECK (clicks == 1);

    down();
    button.mouseDrag (gridEvent (button, start.translated (3, 0), start, modifiers, true));
    CHECK (drags == 0);
    button.mouseDrag (gridEvent (button, start.translated (8, 0), start, modifiers, true));
    button.mouseDrag (gridEvent (button, start.translated (20, 0), start, modifiers, true));
    CHECK (drags == 1);
    // Returning over the button after a cancelled native drag must not select or copy it.
    button.mouseUp (gridEvent (button, start, start, 0, true));
    CHECK (clicks == 1);
    CHECK_FALSE (button.isDown());

    down();
    button.mouseUp (gridEvent (button, start, start, 0));
    CHECK (clicks == 2);
}

TEST_CASE ("Header Mutes is independent of recording and compact timing stays in Settings", "[native-ui][record-ui][render]")
{
    const bool compact = GENERATE (false, true);
    PluginProcessor processor;
    auto editor = std::make_unique<NativeEditor> (processor);
    if (compact)
    {
        editor->setCompactViewport (true, 844, 390);
        editor->setSize (844, 390);
    }
    else
        editor->setSize (juce::roundToInt (editor->layout.width()), juce::roundToInt (editor->layout.height()));
    editor->sync();
    if (compact)
    {
        juce::TextButton* pattern = nullptr;
        for (auto* child : editor->getChildren())
            if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->getButtonText() == "Pattern")
                pattern = button;
        REQUIRE (pattern != nullptr);
        pattern->onClick();
    }
    auto* mutes = chooserButton (*editor, "Mute Mode");
    auto* record = chooserButton (*editor, "Arm Record");
    REQUIRE (record != nullptr);
    if (!compact)
    {
        REQUIRE (mutes != nullptr);
        auto* pads = chooserButton (*editor, "Show pads");
        REQUIRE (pads != nullptr);
        CHECK (pads->getRight() <= mutes->getX());
        CHECK (mutes->getRight() <= record->getX());
        CHECK (mutes->getHeight() == record->getHeight());
        auto* grid = findPatternGrid (*editor);
        REQUIRE (grid != nullptr);
        mutes->onClick();
        CHECK (grid->isMuteMode());
        CHECK (mutes->getToggleState());
        mutes->onClick();
        CHECK_FALSE (grid->isMuteMode());
        CHECK_FALSE (mutes->getToggleState());
    }
    else
    {
        REQUIRE (mutes != nullptr);
        CHECK (mutes->getRight() <= record->getX());
        CHECK (mutes->getAlpha() == Catch::Approx (0.10f).margin (0.002f));
        CHECK (record->isVisible());
        CHECK (record->getAlpha() == Catch::Approx (0.10f).margin (0.002f));
        const auto find = [&editor] (const juce::String& title)
        {
            for (auto* child : editor->getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->getTitle() == title)
                    return button;
            return static_cast<juce::TextButton*> (nullptr);
        };
        const auto* timing = find ("Recording timing options");
        REQUIRE (timing != nullptr);
        CHECK_FALSE (timing->isVisible());
        editor->returnToPhoneGrid();
        auto* menu = find ("Open menu");
        REQUIRE (menu != nullptr);
        menu->onClick();
        for (auto* child : editor->getChildren())
            if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->getButtonText() == "Settings" && button->isVisible())
                button->onClick();
        CHECK (timing->isVisible());
    }
    CHECK_FALSE (processor.isPatternRecordingEnabled());
    processor.setPatternRecordingQuantizeStrength (50);
    record->onClick();
    CHECK (processor.isPatternRecordingEnabled());
    CHECK (processor.getPatternRecordingQuantizeStrength() == 50);
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        auto stream = juce::File (directory).getChildFile (compact ? "record-mutes-compact.png" : "record-mutes-desktop.png").createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor->createComponentSnapshot (editor->getLocalBounds()), *stream));
    }
    editor.reset();
    NativeEditor reopened (processor);
    CHECK (processor.getPatternRecordingQuantizeStrength() == 50);
    CHECK (processor.isPatternRecordingEnabled());
}

TEST_CASE ("Inactive cycle turns flash without a grid note hit", "[native-ui]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 90, 100, 3, 5, 1 }));
    EditorController controller (processor);
    CycleEditor cycle (controller);
    cycle.locations = [] { return std::vector<Location> { { 0, 0 } }; };
    cycle.setSize (400, 120);
    controller.playingStep = 1;
    cycle.sync();
    juce::TextButton* inactive = nullptr;
    for (auto* child : cycle.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->getButtonText() == "2")
            inactive = button;
    REQUIRE (inactive != nullptr);
    REQUIRE_FALSE (inactive->getToggleState());
    const auto before = inactive->createComponentSnapshot (inactive->getLocalBounds());

    processor.getUiBridge().emitCycleVisit ({ 1, 1, 1, 2 });
    cycle.updatePlayback();
    const auto after = inactive->createComponentSnapshot (inactive->getLocalBounds());
    const int midY = inactive->getHeight() / 2;
    CHECK (after.getPixelAt (1, midY).getPerceivedBrightness() > before.getPixelAt (1, midY).getPerceivedBrightness());
    CHECK (after.getPixelAt (4, midY) == before.getPixelAt (4, midY));
    CHECK_FALSE (inactive->getToggleState());
    CHECK (controller.sourceFlashes[0][0] == 0.0);
    CHECK (controller.generatedFlashes[0][0] == 0.0);

    controller.playingStep = 0;
    cycle.updatePlayback();
    CHECK (inactive->createComponentSnapshot (inactive->getLocalBounds()).getPixelAt (1, midY) == before.getPixelAt (1, midY));
}

TEST_CASE ("Transport leaves cells unchanged without note hits", "[native-ui][render]")
{
    PluginProcessor processor;
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.layout.compact = GENERATE (false, true);
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();
    const auto before = grid.createComponentSnapshot (grid.getLocalBounds());
    controller.playingStep = 1;
    controller.playingGlobalStep = 0;
    grid.updatePlayback();
    const auto pulsing = grid.createComponentSnapshot (grid.getLocalBounds());
    for (int ch = 0; ch < grid.layout.channels; ++ch)
    {
        const auto active = grid.layout.cell ({ ch, 0 }).getSmallestIntegerContainer().getCentre();
        const auto neighbor = grid.layout.cell ({ ch, 1 }).getSmallestIntegerContainer().getCentre();
        CHECK (pulsing.getPixelAt (active.x, active.y) == before.getPixelAt (active.x, active.y));
        CHECK (pulsing.getPixelAt (neighbor.x, neighbor.y) == before.getPixelAt (neighbor.x, neighbor.y));
        CHECK (controller.sourceFlashes[static_cast<size_t> (ch)][0] == 0.0);
    }
    controller.playingStep = 0;
    grid.updatePlayback();
    const auto stopped = grid.createComponentSnapshot (grid.getLocalBounds());
    const auto active = grid.layout.cell ({ 0, 0 }).getSmallestIntegerContainer().getCentre();
    CHECK (stopped.getPixelAt (active.x, active.y) == before.getPixelAt (active.x, active.y));
}

TEST_CASE ("Grid hits brighten the whole cell with values shown or hidden", "[native-ui][render]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 40 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 2, 1, 40 }));
    EditorController controller (processor);
    controller.graphicalCellValues = GENERATE (false, true);
    PatternGrid grid (controller);
    grid.setSize (juce::roundToInt (grid.layout.width()), juce::roundToInt (grid.layout.gridHeight()));
    const auto cell = grid.layout.cell ({ 0, 0 }).getSmallestIntegerContainer();
    const auto neighbor = grid.layout.cell ({ 0, 1 }).getSmallestIntegerContainer();
    const auto before = grid.createComponentSnapshot (grid.getLocalBounds());
    NativeHit hit;
    hit.uiChannel = hit.uiSource = hit.uiSourceStep = hit.uiGeneratedStep = 1;
    processor.getUiBridge().emitNoteHit (hit);
    grid.updatePlayback();
    const auto after = grid.createComponentSnapshot (grid.getLocalBounds());
    for (int y : { cell.getY() + 6, cell.getBottom() - 6 })
        CHECK (after.getPixelAt (cell.getX() + 6, y).getPerceivedBrightness()
               > before.getPixelAt (cell.getX() + 6, y).getPerceivedBrightness());
    CHECK (after.getPixelAt (neighbor.getX() + 6, neighbor.getY() + 6)
           == before.getPixelAt (neighbor.getX() + 6, neighbor.getY() + 6));
    controller.sourceFlashes[0][0] = 0.0;
    grid.updatePlayback();
    const auto settled = grid.createComponentSnapshot (grid.getLocalBounds());
    CHECK (settled.getPixelAt (cell.getX() + 6, cell.getY() + 6)
           == before.getPixelAt (cell.getX() + 6, cell.getY() + 6));
    processor.getUiBridge().emitNoteHit (hit);
    CHECK (controller.sourceFlashes[0][0] > juce::Time::getMillisecondCounterHiRes());
}

TEST_CASE ("Logo letters and backdrop edit the shared theme without changing the project", "[native-ui][render][accent]")
{
    struct RestoreAccent
    {
        bool blue = Palette::blueAccentSelected();
        Palette::AccentColours colours { Palette::accentOverride (false), Palette::accentOverride (true) };
        Palette::BackgroundTone backdrop = Palette::backgroundTone();
        ~RestoreAccent()
        {
            Palette::setAccentPreferences (blue, colours);
            Palette::setBackgroundTone (backdrop);
        }
    } restore;
    juce::TemporaryFile settings (".settings");
    juce::PropertiesFile::Options options;
    options.millisecondsBeforeSaving = -1;
    const auto preferences = std::make_shared<juce::PropertiesFile> (settings.getFile(), options);
    PluginProcessor firstProcessor, secondProcessor;
    const auto firstEditor = std::make_unique<NativeEditor> (firstProcessor, preferences);
    const auto secondEditor = std::make_unique<NativeEditor> (secondProcessor, preferences);
    auto& first = *firstEditor;
    auto& second = *secondEditor;
    first.setSize (juce::roundToInt (first.layout.width()), juce::roundToInt (first.layout.height()));
    second.setSize (juce::roundToInt (second.layout.width()), juce::roundToInt (second.layout.height()));
    PreviewPanel* inspector = nullptr;
    for (auto* child : first.getChildren())
        if (auto* candidate = dynamic_cast<PreviewPanel*> (child))
            inspector = candidate;
    REQUIRE (inspector != nullptr);
    AccentWordmark* wordmark = nullptr;
    for (auto* child : inspector->getChildren())
        if (auto* candidate = dynamic_cast<AccentWordmark*> (child))
            wordmark = candidate;
    REQUIRE (wordmark != nullptr);
    juce::TextButton* orange = nullptr;
    juce::TextButton* blue = nullptr;
    juce::TextButton* backdrop = nullptr;
    for (auto* child : wordmark->getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*> (child))
        {
            if (button->getTitle() == "Orange accent") orange = button;
            if (button->getTitle() == "Blue accent") blue = button;
            if (button->getTitle() == "Background tone") backdrop = button;
        }
    REQUIRE (orange != nullptr);
    REQUIRE (blue != nullptr);
    REQUIRE (backdrop != nullptr);
    REQUIRE (orange->isVisible());
    REQUIRE (blue->isVisible());
    CHECK (orange->getRight() < blue->getX());
    const auto document = snapshotEditorDocument (firstProcessor);
    blue->onClick();
    CHECK_FALSE (first.controller.canUndo());
    for (auto* button : { blue, orange, blue })
    {
        button->onClick();
        const auto expected = button == blue ? Palette::blueAccent : Palette::orangeAccent;
        CHECK (Palette::accent == expected);
        CHECK (Palette::channel (1) == Palette::orangeAccent);
        CHECK (Palette::channel (0, false) == expected);
        for (auto* editor : { &first, &second })
        {
            CHECK (editor->getLookAndFeel().findColour (juce::PopupMenu::highlightedTextColourId) == expected);
            CHECK (editor->getLookAndFeel().findColour (juce::TextEditor::focusedOutlineColourId) == expected);
        }
        CHECK_FALSE (second.controller.canUndo());
        CHECK (*snapshotEditorDocument (firstProcessor) == *document);
    }
    const auto event = [] (juce::TextButton& button, int y, int modifiers = juce::ModifierKeys::leftButtonModifier, int clicks = 1)
    {
        const auto now = juce::Time::getCurrentTime();
        const auto center = button.getLocalBounds().toFloat().getCentre();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), center.translated (0, static_cast<float> (y)),
                                juce::ModifierKeys (modifiers), 1, 0, 0, 0, 0, &button, &button, now, center, now, clicks, y != 0);
    };
    const auto renderLogo = []
    {
        juce::Image image (juce::Image::ARGB, 300, 140, true);
        juce::Graphics graphics (image);
        AccentWordmark::paintBranding (graphics, image.getBounds().toFloat());
        return image;
    };
    const auto factoryLogo = renderLogo();
    const auto checkShadeLimit = [] (juce::Colour base, bool brighter)
    {
        CHECK (Palette::accent.getHue() == Catch::Approx (base.getHue()).margin (0.006f));
        CHECK (Palette::accent.getSaturationHSL() == Catch::Approx (base.getSaturationHSL()).margin (0.015f));
        CHECK (Palette::accent.getLightness() == Catch::Approx (brighter ? 0.88f : 0.20f).margin (0.004f));
    };
    auto& blueDragTarget = static_cast<juce::Component&> (*blue);
    auto& orangeDragTarget = static_cast<juce::Component&> (*orange);
    orange->onClick();
    blueDragTarget.mouseDown (event (*blue, 0));
    CHECK (Palette::blueAccentSelected());
    CHECK (Palette::accent == Palette::blueAccent);
    blueDragTarget.mouseDrag (event (*blue, 120));
    checkShadeLimit (Palette::blueAccent, false);
    blueDragTarget.mouseDrag (event (*blue, -120));
    checkShadeLimit (Palette::blueAccent, true);
    blueDragTarget.mouseDrag (event (*blue, -45));
    CHECK (Palette::accent.getPerceivedBrightness() > Palette::blueAccent.getPerceivedBrightness());
    CHECK (second.getLookAndFeel().findColour (juce::PopupMenu::highlightedTextColourId) == Palette::accent);
    blueDragTarget.mouseUp (event (*blue, -45, 0));
    const auto adjustedBlue = Palette::accent;
    orangeDragTarget.mouseDown (event (*orange, 0));
    CHECK_FALSE (Palette::blueAccentSelected());
    CHECK (Palette::accent == Palette::orangeAccent);
    orangeDragTarget.mouseDrag (event (*orange, 250));
    checkShadeLimit (Palette::orangeAccent, false);
    orangeDragTarget.mouseDrag (event (*orange, -120));
    checkShadeLimit (Palette::orangeAccent, true);
    orangeDragTarget.mouseDrag (event (*orange, 30));
    orangeDragTarget.mouseUp (event (*orange, 30, 0));
    const auto adjustedOrange = Palette::accent;
    CHECK (adjustedOrange.getPerceivedBrightness() < Palette::orangeAccent.getPerceivedBrightness());
    CHECK (Palette::accentColour (true) == adjustedBlue);
    CHECK_FALSE (Palette::blueAccentSelected());
    const auto shadedLogo = renderLogo();
    CHECK (shadedLogo.getPixelAt (41, 70).getPerceivedBrightness() < factoryLogo.getPixelAt (41, 70).getPerceivedBrightness());
    CHECK (shadedLogo.getPixelAt (193, 70).getPerceivedBrightness() > factoryLogo.getPixelAt (193, 70).getPerceivedBrightness());
    REQUIRE (first.controller.canUndo());
    first.controller.undo();
    CHECK (Palette::blueAccentSelected());
    CHECK_FALSE (Palette::accentOverride (false).has_value());
    CHECK (Palette::accent == adjustedBlue);
    first.controller.undo();
    CHECK_FALSE (Palette::blueAccentSelected());
    CHECK_FALSE (Palette::accentOverride (true).has_value());
    CHECK (Palette::accent == Palette::orangeAccent);
    juce::PropertiesFile undoneColour (settings.getFile(), options);
    CHECK_FALSE (undoneColour.getBoolValue ("blueAccent", true));
    CHECK_FALSE (undoneColour.containsKey ("blueAccentColour"));
    first.controller.redo();
    CHECK (Palette::accent == adjustedBlue);
    first.controller.redo();
    CHECK (Palette::accent == adjustedOrange);
    CHECK (*snapshotEditorDocument (firstProcessor) == *document);

    Palette::setAccentPreferences (true, {});
    const auto reopenedPreferences = std::make_shared<juce::PropertiesFile> (settings.getFile(), options);
    NativeEditor reopened (secondProcessor, reopenedPreferences);
    CHECK_FALSE (Palette::blueAccentSelected());
    CHECK (Palette::accentColour (true) == adjustedBlue);
    CHECK (Palette::accentColour (false) == adjustedOrange);
    CHECK (reopened.getLookAndFeel().findColour (juce::PopupMenu::highlightedTextColourId) == adjustedOrange);
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        juce::File folder (directory);
        REQUIRE (folder.createDirectory().wasOk());
        auto output = folder.getChildFile ("custom-accent.png").createOutputStream();
        REQUIRE (output != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (first.createComponentSnapshot (first.getLocalBounds()), *output));
    }
    blue->mouseDoubleClick (event (*blue, 0, 0, 2));
    CHECK_FALSE (Palette::accentOverride (true).has_value());
    CHECK (Palette::accentColour (true) == Palette::blueAccent);
    CHECK (Palette::accent == adjustedOrange);
    orangeDragTarget.mouseDown (event (*orange, 0));
    const auto centre = orange->getLocalBounds().toFloat().getCentre();
    const auto dragColour = [&] (float y)
    {
        orangeDragTarget.mouseDrag (gridEvent (*orange, centre.translated (80, y), centre, juce::ModifierKeys::leftButtonModifier, true));
    };
    dragColour (0);
    CHECK (std::abs (Palette::accent.getHue() - adjustedOrange.getHue()) > 0.25f);
    CHECK (Palette::accent.getLightness() == Catch::Approx (adjustedOrange.getLightness()).margin (0.004f));
    const float horizontalHue = Palette::accent.getHue();
    dragColour (-35);
    const auto custom = Palette::accent;
    CHECK (custom.getHue() == Catch::Approx (horizontalHue).margin (0.006f));
    CHECK (custom.getLightness() > adjustedOrange.getLightness());
    CHECK (Palette::accentColour (true) == Palette::blueAccent);
    CHECK (second.getLookAndFeel().findColour (juce::PopupMenu::highlightedTextColourId) == custom);
    orangeDragTarget.mouseUp (event (*orange, -35, 0));
    juce::PropertiesFile colourSettings (settings.getFile(), options);
    CHECK (colourSettings.getValue ("orangeAccentColour") == custom.toString());

    const auto originalBackground = Palette::app;
    const auto originalRaised = Palette::raised;
    juce::TextButton themeButton;
    themeButton.setLookAndFeel (&first.getLookAndFeel());
    themeButton.setSize (64, 44);
    const auto buttonFaceColour = [&]
    {
        return themeButton.createComponentSnapshot (themeButton.getLocalBounds()).getPixelAt (16, 12);
    };
    const auto originalButton = buttonFaceColour();
    const auto colourTemperature = [] (juce::Colour colour)
    {
        return static_cast<int> (colour.getRed()) - colour.getBlue();
    };
    auto& backdropTarget = static_cast<juce::Component&> (*backdrop);
    const auto backdropCentre = backdrop->getLocalBounds().toFloat().getCentre();
    const auto dragBackdrop = [&] (float x, float y)
    {
        backdropTarget.mouseDrag (gridEvent (*backdrop, backdropCentre.translated (x, y), backdropCentre,
                                             juce::ModifierKeys::leftButtonModifier, true));
    };
    backdropTarget.mouseDown (event (*backdrop, 0));
    dragBackdrop (160, 0);
    CHECK (Palette::backgroundTone() == Palette::BackgroundTone { 0, 100 });
    CHECK (Palette::raised.getRed() > Palette::raised.getBlue());
    const int buttonWarming = colourTemperature (buttonFaceColour()) - colourTemperature (originalButton);
    CHECK (buttonWarming > 0);
    CHECK (buttonWarming < colourTemperature (Palette::raised) - colourTemperature (originalRaised));
    dragBackdrop (-160, 0);
    CHECK (Palette::raised.getBlue() > Palette::raised.getRed());
    dragBackdrop (80, -80);
    CHECK (Palette::backgroundTone() == Palette::BackgroundTone { 56, 56 });
    CHECK (Palette::app.getPerceivedBrightness() > originalBackground.getPerceivedBrightness());
    CHECK (Palette::raised.getPerceivedBrightness() > originalRaised.getPerceivedBrightness());
    const float buttonBrightening = buttonFaceColour().getPerceivedBrightness() - originalButton.getPerceivedBrightness();
    CHECK (buttonBrightening > 0);
    CHECK (buttonBrightening < Palette::raised.getPerceivedBrightness() - originalRaised.getPerceivedBrightness());
    CHECK (second.getLookAndFeel().findColour (juce::TextEditor::backgroundColourId) == Palette::controls.app);
    CHECK (Palette::accent == custom);
    dragBackdrop (-80, 80);
    CHECK (Palette::app.getPerceivedBrightness() < originalBackground.getPerceivedBrightness());
    CHECK (Palette::raised.getPerceivedBrightness() < originalRaised.getPerceivedBrightness());
    const float buttonDarkening = originalButton.getPerceivedBrightness() - buttonFaceColour().getPerceivedBrightness();
    CHECK (buttonDarkening > 0);
    CHECK (buttonDarkening < originalRaised.getPerceivedBrightness() - Palette::raised.getPerceivedBrightness());
    backdropTarget.mouseUp (event (*backdrop, 80, 0));
    juce::PropertiesFile savedTone (settings.getFile(), options);
    CHECK (savedTone.getIntValue ("backgroundBrightness") == -56);
    CHECK (savedTone.getIntValue ("backgroundTint") == -56);
    first.controller.begin ("Enable step");
    auto step = first.controller.cell ({ 0, 0 });
    step.enabled = !step.enabled;
    first.controller.editCell ({ 0, 0 }, step);
    first.controller.commit();
    first.controller.undo();
    CHECK (*snapshotEditorDocument (firstProcessor) == *document);
    CHECK (Palette::backgroundTone() == Palette::BackgroundTone { -56, -56 });
    const juce::KeyPress undo ('Z', juce::ModifierKeys::commandModifier, 'z');
    CHECK (first.keyPressed (undo));
    CHECK (Palette::backgroundTone() == Palette::BackgroundTone { 0, 0 });
    CHECK (Palette::accent == custom);
    first.controller.redo();
    CHECK (Palette::backgroundTone() == Palette::BackgroundTone { -56, -56 });
    CHECK (*snapshotEditorDocument (firstProcessor) == *document);
    backdropTarget.mouseDoubleClick (event (*backdrop, 0, 0, 2));
    CHECK (Palette::backgroundTone() == Palette::BackgroundTone { 0, 0 });
    CHECK (Palette::app == originalBackground);
    CHECK (Palette::raised == originalRaised);
    CHECK (buttonFaceColour() == originalButton);
    CHECK (Palette::accent == custom);
    juce::PropertiesFile resetTone (settings.getFile(), options);
    CHECK (resetTone.getIntValue ("backgroundBrightness", 1) == 0);
    CHECK (resetTone.getIntValue ("backgroundTint", 1) == 0);
    orange->mouseDoubleClick (event (*orange, 0, 0, 2));
    CHECK_FALSE (Palette::accentOverride (false).has_value());
    CHECK (Palette::accent == Palette::orangeAccent);
    juce::PropertiesFile resetColour (settings.getFile(), options);
    CHECK_FALSE (resetColour.containsKey ("orangeAccentColour"));

    preferences->setValue ("orangeAccentShade", -30);
    preferences->setValue ("blueAccentColourMode", true);
    preferences->setValue ("blueAccentColour", adjustedBlue.toString());
    const auto legacy = std::make_unique<NativeEditor> (secondProcessor, preferences);
    const auto legacyOrange = Palette::orangeAccent.withLightness (Palette::orangeAccent.getLightness() * 0.85f);
    CHECK (Palette::accentColour (false) == legacyOrange);
    CHECK (Palette::accentColour (true) == adjustedBlue);
    CHECK (first.controller.canUndo());
    CHECK (*snapshotEditorDocument (firstProcessor) == *document);
}

TEST_CASE ("Track color popover stays above toolbar segments and follows the visible track order", "[native-ui]")
{
    PluginProcessor processor;
    NativeEditor editor (processor);
    editor.setSize (Layout::fullWidth, Layout::fullHeight);
    editor.setVisible (true);
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid != nullptr);
    const int firstTrack = editor.layout.channelForTrack (editor.layout.firstTrack);
    const int secondTrack = editor.layout.channelForTrack (editor.layout.firstTrack + 1);
    auto* anchor = grid->trackTitle (firstTrack);
    REQUIRE (anchor != nullptr);
    const auto point = anchor->getLocalBounds().toFloat().getCentre();
    REQUIRE (editor.getComponentAt (editor.getLocalPoint (anchor, point.toInt())) == anchor);
    anchor->mouseDown (gridEvent (*anchor, point, point, juce::ModifierKeys::rightButtonModifier));
    anchor->mouseUp (gridEvent (*anchor, point, point, 0));

    auto* popup = dynamic_cast<juce::CallOutBox*> (juce::Component::getCurrentlyModalComponent());
    REQUIRE (popup != nullptr);
    REQUIRE (popup->getParentComponent() == &editor);
    REQUIRE (popup->getNumChildComponents() == 1);
    auto* picker = popup->getChildComponent (0);
    CHECK (picker->getTitle() == "Track " + juce::String (firstTrack + 1) + " color");
    editor.sync();
    CHECK (popup->isAlwaysOnTop());
    CHECK (editor.getChildComponent (editor.getNumChildComponents() - 1) == popup);
    CHECK (picker->keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    CHECK (picker->getTitle() == "Track " + juce::String (secondTrack + 1) + " color");
    CHECK (picker->keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
    CHECK (picker->getTitle() == "Track " + juce::String (firstTrack + 1) + " color");
    auto* secondAnchor = grid->trackTitle (secondTrack);
    REQUIRE (secondAnchor != nullptr);
    const auto secondPoint = secondAnchor->getLocalBounds().toFloat().getCentre();
    secondAnchor->mouseDown (gridEvent (*secondAnchor, secondPoint, secondPoint, juce::ModifierKeys::rightButtonModifier));
    secondAnchor->mouseUp (gridEvent (*secondAnchor, secondPoint, secondPoint, 0));
    CHECK (juce::Component::getCurrentlyModalComponent() == popup);
    CHECK (picker->getTitle() == "Track " + juce::String (secondTrack + 1) + " color");
    auto* schemes = chooserButton (*picker, "Track colors");
    REQUIRE (schemes);
    schemes->onClick();
    auto* form = dynamic_cast<ColorSchemeControls*> (editor.findChildWithID ("colorSchemes"));
    REQUIRE (form);
    CHECK_FALSE (popup->isVisible());
    CHECK (form->isVisible());
    CHECK (form->getBounds() == editor.getLocalBounds());
    CHECK (editor.getComponentAt (editor.getLocalPoint (anchor, point.toInt())) == form);
    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (form->isVisible());
}

TEST_CASE ("Non-phone compact accent belongs to View and leaves both step pages available", "[native-ui][accent][compact]")
{
    PluginProcessor processor;
    const int steps = GENERATE (16, 32);
    REQUIRE (processor.dispatchUiEngineCommand ("steps", { steps }));
    NativeEditor editor (processor);
    editor.setCompactViewport (true, 814, 409, false);
    editor.setSize (814, 409);
    juce::TextButton* logo = nullptr;
    juce::Component* page = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (child->getTitle() == "Switch accent")
            logo = dynamic_cast<juce::TextButton*> (child);
        if (child->getTitle() == "Switch step page")
            page = child;
    }
    REQUIRE (logo != nullptr);
    REQUIRE (page != nullptr);
    CHECK_FALSE (logo->isVisible());
    if (steps == 32)
        CHECK (page->isVisible());
    for (const auto& caption : { juce::String ("Settings"), juce::String ("View") })
        for (auto* child : editor.getChildren())
            if (auto* button = dynamic_cast<juce::TextButton*> (child); button && button->isVisible() && button->getButtonText() == caption)
                button->onClick();
    REQUIRE (logo->isVisible());
    CHECK_FALSE (page->isVisible());
    const bool initialBlue = Palette::blueAccentSelected();
    const auto document = processor.editorDocument();
    logo->onClick();
    CHECK (Palette::blueAccentSelected() == !initialBlue);
    CHECK (Palette::channel (1) == Palette::orangeAccent);
    CHECK (processor.editorDocument() == document);
    logo->onClick();
    CHECK (Palette::blueAccentSelected() == initialBlue);
}

TEST_CASE ("Desktop settings expose MIDI destinations and independent Link switches", "[native-ui][settings][standalone-midi]")
{
    struct Link final : LinkControls
    {
        Status current {};
        Status status() const override { return current; }
        void enableLink (bool enabled) override { current.enabled = enabled; }
        void enableStartStop (bool enabled) override { current.startStop = enabled; }
    } link;
    using AP = juce::AudioProcessor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Standalone);
    PluginProcessor processor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Undefined);
    processor.linkControls = &link;
    processor.midiDestinations = { { "KSH Output", {}, true, true }, { "Network Session 1", "network", true, false } };
    processor.chooseMidiDestination = [&] (const juce::String& id)
    {
        for (auto& port : processor.midiDestinations)
            port.selected = port.identifier == id;
    };
    processor.changeMidiThru = [&] (bool enabled) { processor.setStandaloneMidiThru (enabled); };
    processor.showStandaloneAudioSettings = [] {};
    juce::TemporaryFile prefs (".settings");
    NativeEditor editor (processor, std::make_shared<juce::PropertiesFile> (prefs.getFile(), juce::PropertiesFile::Options {}));
    editor.zenModeChanged = [] (bool) {};
    editor.setSize (Layout::fullWidth, Layout::fullHeight);
    editor.setVisible (true);
    auto* gear = chooserButton (editor, "Settings");
    REQUIRE (gear);
    gear->onClick();
    auto* view = dynamic_cast<SettingsView*> (editor.findChildWithID ("settingsView"));
    REQUIRE (view);
    auto* local = chooserButton (*view, "MIDI Out KSH Output");
    auto* network = chooserButton (*view, "MIDI Out Network Session 1");
    REQUIRE (local);
    REQUIRE (network);
    CHECK_FALSE (view->midi.isVisible());
    CHECK_FALSE (view->link.isVisible());
    CHECK (view->tall.getParentComponent()->getBottom() <= view->offset.getParentComponent()->getY());
    CHECK (view->visiblePads.getParentComponent()->getX() == view->offset.getParentComponent()->getX());
    CHECK (view->tall.getParentComponent()->getX() == view->linkEnabled.getParentComponent()->getX());
    CHECK (view->tall.getParentComponent()->getX() > view->visiblePads.getParentComponent()->getRight());
    for (juce::Component* control : std::array<juce::Component*, 6> { local, network, &view->midiThru, &view->linkEnabled, &view->startStop, &view->audio })
    {
        INFO (control->getTitle());
        const auto bounds = view->getLocalArea (control, control->getLocalBounds());
        CHECK (view->getLocalBounds().contains (bounds));
        CHECK (view->getComponentAt (bounds.getCentre()) == control);
    }
    CHECK (view->audio.getParentComponent()->getTitle() == "System");
    CHECK (view->audio.getParentComponent()->getY() >= view->offset.getParentComponent()->getBottom());
    CHECK (view->quantize.getY() == view->offset.getY());
    CHECK (view->quantize.getRight() < view->earlier.getX());
    CHECK (view->audio.getWidth() < view->midiThru.getWidth());
    const auto capture = [&] (juce::String name)
    {
        if (const auto dir = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", ""); dir.isNotEmpty())
        {
            auto file = juce::File (dir).getChildFile (name).createOutputStream();
            REQUIRE (file != nullptr);
            REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds()), *file));
        }
    };
    capture ("routing.png");
    CHECK (local->getToggleState());
    network->onClick();
    CHECK (network->getToggleState());
    CHECK_FALSE (local->getToggleState());
    view->midiThru.onClick();
    CHECK (processor.isStandaloneMidiThruEnabled());
    CHECK_FALSE (view->startStop.isEnabled());
    view->linkEnabled.onClick();
    CHECK (link.current.enabled);
    CHECK (view->startStop.isEnabled());
    CHECK_FALSE (link.current.startStop);
    view->startStop.onClick();
    CHECK (link.current.startStop);
    link.current.peers = 1;
    link.current.localNetworkDenied = true;
    view->syncRouting (processor);
    capture ("routing-denied.png");
    CHECK (view->startStop.getToggleState());
    link.current.localNetworkDenied = false;
    link.current.peers = 2;
    view->syncRouting (processor);
    capture ("routing-connected.png");
    view->linkEnabled.onClick();
    CHECK_FALSE (view->startStop.isEnabled());
    view->linkEnabled.onClick();
    CHECK (view->startStop.getToggleState());
    processor.midiDestinations.push_back ({ "USB MIDI", "usb", true, false });
    processor.chooseMidiDestination ("usb");
    view->syncRouting (processor);
    auto* usb = chooserButton (*view, "MIDI Out USB MIDI");
    REQUIRE (usb);
    CHECK (usb->getToggleState());
    CHECK (view->getComponentAt (view->getLocalPoint (usb, usb->getLocalBounds().getCentre())) == usb);
    capture ("routing-usb.png");
    processor.midiDestinations.resize (1);
    processor.midiDestinations.front().selected = true;
    view->syncRouting (processor);
    CHECK (local->getToggleState());
    CHECK (chooserButton (*view, "MIDI Out Network Session 1") == nullptr);
}

TEST_CASE ("Standalone MIDI destination is reachable in full and compact layouts without changing the project", "[native-ui][standalone-midi]")
{
    const bool compact = GENERATE (false, true);
    const bool standalone = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (standalone ? juce::AudioProcessor::wrapperType_Standalone : juce::AudioProcessor::wrapperType_AudioUnitv3);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::Component* menuTarget = nullptr;
    juce::String destination = "Network Session 1";
    if (standalone)
    {
        processor.showStandaloneMidiOutputMenu = [&] (juce::Component& target) { menuTarget = &target; };
        processor.standaloneMidiOutputName = [&] { return destination; };
    }
    NativeEditor editor (processor);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    if (compact)
    {
        editor.setCompactViewport (true, 814, 409);
        editor.setSize (814, 409);
        for (const auto& caption : { juce::String ("Menu"), juce::String ("Settings") })
            for (auto* child : editor.getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (child); button && button->getButtonText() == caption)
                    button->onClick();
    }
    editor.sync();
    juce::TextButton* output = nullptr;
    for (auto* child : editor.getChildren())
        if (child->getTitle() == "MIDI settings")
            output = dynamic_cast<juce::TextButton*> (child);
    REQUIRE (output != nullptr);
    CHECK (output->isVisible() == (standalone && compact));
    if (standalone && !compact)
    {
        auto* gear = chooserButton (editor, "Settings");
        REQUIRE (gear != nullptr);
        CHECK (gear->isVisible());
        CHECK (gear->getTooltip().contains (destination));
        gear->onClick();
        auto* route = chooserButton (editor, "MIDI routing");
        REQUIRE (route != nullptr);
        CHECK (route->getButtonText() == destination);
        route->onClick();
        CHECK (menuTarget == route);
        destination = "USB MIDI";
        editor.sync();
        CHECK (gear->getTooltip().contains (destination));
        CHECK (route->getButtonText() == destination);
        gear->onClick();
    }
    if (standalone && compact)
    {
        CHECK (editor.getLocalBounds().contains (output->getBounds()));
        CHECK (output->getHeight() >= 32);
        CHECK (output->getTooltip().contains (destination));
        const auto document = processor.editorDocument();
        output->onClick();
        CHECK (menuTarget == output);
        destination = "USB MIDI";
        editor.sync();
        CHECK (output->getTooltip().contains (destination));
        CHECK (processor.editorDocument() == document);
    }
}

TEST_CASE ("Popup menu artwork separates the panel from the grid", "[native-ui][render][popup]")
{
    LookAndFeel look;
    constexpr int width = 224, height = 180;
    juce::Image image (juce::Image::ARGB, width, height, true);
    juce::Graphics graphics (image);
    look.drawPopupMenuBackground (graphics, width, height);
    CHECK (image.getPixelAt (width / 2, 20) != image.getPixelAt (width / 2, height - 20));
    CHECK (image.getPixelAt (0, 0).isTransparent());
    const auto glow = image.getPixelAt (4, height / 2);
    CHECK (glow.getAlpha() > 0);
    CHECK_FALSE (glow.isOpaque());
    CHECK (image.getPixelAt (6, height / 2) != image.getPixelAt (16, height / 2));
}

TEST_CASE ("Popup menu separators stay thin when hovered", "[native-ui][render][popup]")
{
    const bool hovered = GENERATE (false, true);
    LookAndFeel look;
    juce::PopupMenu::Item separator;
    separator.isSeparator = true;
    juce::Image image (juce::Image::ARGB, 224, 8, true);
    juce::Graphics graphics (image);
    look.drawPopupMenuItemWithOptions (graphics, image.getBounds(), hovered, separator, {});
    CHECK (image.getPixelAt (112, 4).getAlpha() > 0);
    CHECK (image.getPixelAt (112, 2).isTransparent());
    CHECK (image.getPixelAt (12, 4).isTransparent());
}

TEST_CASE ("Metronome settings open inside the scaled standalone editor", "[native-ui][metronome]")
{
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
        SKIP ("JUCE popup menus require a display.");

    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::Component windowContent;
    NativeEditor editor (processor);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.setTransform (juce::AffineTransform::scale (0.65f));
    const auto editorBounds = editor.getBoundsInParent();
    windowContent.setSize (editorBounds.getWidth(), editorBounds.getHeight());
    windowContent.addAndMakeVisible (editor);

    const auto children = editor.getChildren();
    const auto metronome = std::find_if (children.begin(), children.end(),
                                        [] (const auto* child) { return child->getTitle() == "Metronome"; });
    REQUIRE (metronome != children.end());
    REQUIRE ((*metronome)->keyPressed (juce::KeyPress (juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0)));
    if (const auto* popup = juce::Component::getCurrentlyModalComponent())
    {
        CHECK (popup->getParentComponent() == &windowContent);
        CHECK (windowContent.getLocalBounds().contains (popup->getBounds()));
        juce::PopupMenu::dismissAllActiveMenus();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (25);
    }
    else
        FAIL ("The metronome settings popup did not open.");
}

TEST_CASE ("Settings preserves the active view and edits recording in place", "[native-ui][settings]")
{
    const bool tablet = GENERATE (false, true);
    using AP = juce::AudioProcessor;
    AP::setTypeOfNextNewPlugin (tablet ? AP::wrapperType_AudioUnitv3 : AP::wrapperType_Standalone);
    PluginProcessor processor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Undefined);
    juce::TemporaryFile file (".settings");
    auto prefs = std::make_shared<juce::PropertiesFile> (file.getFile(), juce::PropertiesFile::Options {});
    NativeEditor editor (processor, prefs);
    editor.layout.touchTracks = tablet;
    editor.setCompactViewport (false, 0, 0, !tablet);
    editor.setSize (Layout::fullWidth, juce::roundToInt (editor.layout.height()));
    editor.setVisible (true);
    auto* gear = chooserButton (editor, "Settings");
    auto* view = dynamic_cast<SettingsView*> (editor.findChildWithID ("settingsView"));
    REQUIRE (gear != nullptr);
    REQUIRE (view != nullptr);
    if (!tablet) REQUIRE (editor.keyPressed (juce::KeyPress ('4')));
    processor.markDocumentClean();
    gear->onClick();
    REQUIRE (view->isVisible());
    auto& logo = view->wordmark;
    REQUIRE (logo.getViewportIgnoreDragFlag());
    for (const juce::String title : { "Orange accent", "Blue accent", "Text brightness", "Background tone" })
    {
        CAPTURE (title, tablet);
        auto* control = chooserButton (logo, title);
        REQUIRE (control);
        const auto origin = title == "Background tone" ? juce::Point<float> { 8, 8 } : control->getLocalBounds().toFloat().getCentre();
        REQUIRE (view->getComponentAt (view->getLocalPoint (control, origin).toInt()) == control);
        auto& target = static_cast<juce::Component&> (*control);
        const auto end = origin.translated (30, -20);
        constexpr int left = juce::ModifierKeys::leftButtonModifier;
        target.mouseDown (gridEvent (target, origin, origin, left));
        target.mouseDrag (gridEvent (target, end, origin, left, true));
        target.mouseUp (gridEvent (target, end, origin, 0, true));
        if (title == "Background tone")
            CHECK (Palette::backgroundTone() == Palette::BackgroundTone { 14, 21 });
        else if (title == "Text brightness")
            CHECK (Palette::textBrightness() == 20);
        else
        {
            CHECK (Palette::blueAccentSelected() == (title == "Blue accent"));
            CHECK (Palette::accentOverride (title == "Blue accent").has_value());
        }
        editor.controller.undo();
        CHECK (Palette::backgroundTone() == Palette::BackgroundTone {});
        CHECK (Palette::textBrightness() == 0);
        CHECK_FALSE (Palette::accentOverride (false));
        CHECK_FALSE (Palette::accentOverride (true));
    }
    CHECK (view->tips.isVisible() == !tablet);
    CHECK (view->visiblePads.getToggleState());
    view->visiblePads.onClick();
    CHECK_FALSE (view->visiblePads.getToggleState());
    CHECK_FALSE (prefs->getBoolValue ("visiblePadsOnly", true));
    view->visiblePads.onClick();
    CHECK (view->visiblePads.getToggleState());
    CHECK (prefs->getBoolValue ("visiblePadsOnly"));
    const auto checkPads = [&]
    {
        int count = 0;
        for (auto* strip : editor.getChildren())
            if (strip->getTitle() == "Performance pads")
                for (auto* pad : strip->getChildren())
                    if (pad->getTitle().startsWith ("Trigger channel "))
                    {
                        const int track = pad->getTitle().getTrailingIntValue() - 1;
                        CHECK (pad->isVisible() == editor.layout.channelVisible (track));
                        if (pad->isVisible()) ++count;
                    }
        CHECK (count == editor.layout.visibleTracks());
    };
    checkPads();
    editor.layout.firstTrack = editor.layout.maxFirstTrack();
    editor.sync();
    checkPads();
    if (!tablet)
    {
        const int scroll = editor.layout.firstTrack;
        editor.setTabletPortraitHeight (1867);
        CHECK (editor.layout.visibleTracks() == editor.layout.channels);
        checkPads();
        editor.setTabletPortraitHeight (0);
        CHECK (editor.layout.firstTrack == scroll);
    }
    view->visiblePads.onClick();
    CHECK (view->getBottom() == editor.getHeight() - Layout::footerHeight);
    CHECK (chooserButton (*view, "Show 16 Tracks") == nullptr);
    CHECK (view->isVisible());
    CHECK_FALSE (processor.isDocumentModified());
    for (int strength : { 0, 1, 37, 93, 100 })
    {
        view->quantize.onChange (strength);
        CHECK (processor.getPatternRecordingQuantizeStrength() == strength);
    }
    view->offset.onChange (-100);
    CHECK_FALSE (view->earlier.isEnabled());
    view->later.onClick();
    CHECK (processor.getPatternRecordingOffsetMs() == -99);
    view->offset.onChange (100);
    CHECK_FALSE (view->later.isEnabled());
    view->earlier.onClick();
    CHECK (processor.getPatternRecordingOffsetMs() == 99);
    CHECK (view->isVisible());
    auto* viewport = view->visiblePads.findParentComponentOfClass<juce::Viewport>();
    REQUIRE (viewport != nullptr);
    CHECK (viewport->getBounds() == view->getLocalBounds());
    CHECK (chooserButton (*view, "Close settings") == nullptr);
    gear->onClick();
    CHECK_FALSE (view->isVisible());
    gear->onClick();
    REQUIRE (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (view->isVisible());
    if (!tablet)
    {
        auto* song = chooserButton (editor, "Song");
        REQUIRE (song != nullptr);
        CHECK (song->getToggleState());
        gear->onClick();
        REQUIRE (editor.keyPressed (juce::KeyPress ('1')));
        CHECK_FALSE (view->isVisible());
        CHECK_FALSE (song->getToggleState());
    }
    gear->onClick();
    editor.setCompactViewport (true, 814, 409, false);
    CHECK_FALSE (view->isVisible());
}

TEST_CASE ("Shared desktop and iPad controls fit the full layout on a small tablet", "[native-ui][unified-layout][render]")
{
    const bool standalone = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (standalone ? juce::AudioProcessor::wrapperType_Standalone : juce::AudioProcessor::wrapperType_Undefined);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    int audioSettingsOpens = 0;
    if (standalone)
    {
        processor.showStandaloneMidiOutputMenu = [] (juce::Component&) {};
        processor.showStandaloneAudioSettings = [&] { ++audioSettingsOpens; };
        processor.standaloneMidiOutputName = [] { return "KSH Output"; };
    }
    REQUIRE (processor.dispatchUiEngineCommand ("channels", { 8 }));
    const std::array<const char*, 8> names { "Kick", "Snare", "Hat", "Open hat", "Clap", "Rim", "Tom", "Perc" };
    for (int channel = 0; channel < 8; ++channel)
    {
        REQUIRE (processor.dispatchUiEngineCommand ("channel_label", { channel + 1, names[static_cast<size_t> (channel)] }));
        for (int step = 0; step < 16; step += channel % 4 + 2)
            REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, channel + 1, step + 1, 1, 80 + step * 2, 100, 1, 1, 1 }));
    }
    juce::TemporaryFile settings (".settings");
    auto preferences = std::make_shared<juce::PropertiesFile> (settings.getFile(), juce::PropertiesFile::Options {});
    NativeEditor editor (processor, std::move (preferences));
    editor.setSize (Layout::fullWidth, Layout::fullHeight);
    editor.setVisible (true);
    if (standalone)
        editor.zenModeChanged = [&editor] (bool enabled) { editor.setZenMode (enabled); };
    editor.setZenMode (true);
    editor.controller.selected.set (0);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 1, 1, 100, 100, 1, 1, 1 }));
    editor.controller.refresh();
    editor.sync();
    constexpr float tabletScale = 744.0f / Layout::fullHeight;
    const auto touchSized = [] (juce::Rectangle<int> bounds) {
        CHECK (static_cast<float> (bounds.getWidth()) * tabletScale >= 44.0f);
        CHECK (static_cast<float> (bounds.getHeight()) * tabletScale >= 44.0f);
    };
    std::vector<juce::Component*> toolbar;
    std::vector<juce::Component*> footer;
    juce::Component* swingEye = nullptr;
    ValueControl* swingTarget = nullptr;
    juce::TextButton* settingsButton = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (child->getTitle() == "Settings")
            settingsButton = dynamic_cast<juce::TextButton*> (child);
        if (child->getTitle() == "Shift/Option shortcuts" || child->getTitle() == "Channel colors"
            || child->getTitle() == "Show values" || child->getTitle() == "Reverse track order")
            CHECK_FALSE (child->isVisible());
        if (!child->isVisible()) continue;
        if (child->getTitle() == "Show swing on grid")
            swingEye = child;
        if (child->getTitle() == "Swing target")
            swingTarget = dynamic_cast<ValueControl*> (child);
        CHECK (editor.getLocalBounds().contains (child->getBounds()));
        if (dynamic_cast<juce::TextButton*> (child) != nullptr || dynamic_cast<ValueControl*> (child) != nullptr)
        {
            if (static_cast<bool> (child->getProperties()["insetFooterArtwork"]))
            {
                footer.push_back (child);
                touchSized (child->getBounds());
                CHECK (child->getHeight() == Layout::touchTarget);
                CHECK (child->getY() == editor.getHeight() - Layout::footerHeight + Layout::footerPadding);
                CHECK (child->getBottom() == editor.getHeight() - Layout::footerPadding);
                CHECK (editor.getComponentAt (child->getBounds().getTopLeft() + juce::Point<int> (1, 1)) == child);
            }
            else
                touchSized (child->getBounds());
            if (child->getBottom() <= juce::roundToInt (editor.layout.gridY()))
                toolbar.push_back (child);
        }
    }
    REQUIRE (settingsButton != nullptr);
    CHECK (std::find (footer.begin(), footer.end(), settingsButton) != footer.end());
    const auto* zoomButton = editor.findChildWithID ("zoomToSelection");
    REQUIRE (zoomButton != nullptr);
    CHECK (std::find (footer.begin(), footer.end(), zoomButton) != footer.end());
    CHECK (zoomButton->getBounds().withX (settingsButton->getX()) == settingsButton->getBounds());
    auto* view = dynamic_cast<SettingsView*> (editor.findChildWithID ("settingsView"));
    REQUIRE (view != nullptr);
    settingsButton->onClick();
    REQUIRE (view->isVisible());
    CHECK (settingsButton->getToggleState());
    CHECK (juce::Component::getCurrentlyModalComponent() == nullptr);
    CHECK (view->getBounds() == editor.getLocalBounds().withTrimmedTop (Layout::headerHeight).withTrimmedBottom (Layout::footerHeight));
    CHECK (view->tips.isVisible());
    CHECK (view->reverse.isVisible());
    REQUIRE (view->tips.getParentComponent() != nullptr);
    CHECK (view->tips.getParentComponent()->getTitle() == "Help");
    auto* appearance = view->visiblePads.getParentComponent();
    REQUIRE (appearance != nullptr);
    CHECK (appearance->getTitle() == "Appearance");
    CHECK (view->visiblePads.getParentComponent() == appearance);
    CHECK (view->reverse.getParentComponent() == appearance);
    CHECK (view->values.getParentComponent() == appearance);
    CHECK (view->channelColors.getParentComponent() == appearance);
    CHECK (view->channelColors.getTitle() == "No track colors");
    CHECK (view->channelColors.getY() >= view->values.getBottom());
    CHECK (view->channelColors.getToggleState() != editor.controller.drumColors);
    view->channelColors.onClick();
    CHECK_FALSE (editor.controller.drumColors);
    CHECK (view->channelColors.getToggleState());
    view->channelColors.onClick();
    CHECK (editor.controller.drumColors);
    CHECK (view->zen.isVisible() == standalone);
    if (standalone) CHECK (view->zen.getToggleState());
    CHECK (view->audio.isVisible() == standalone);
    CHECK (view->midi.isVisible() == standalone);
    const auto checkControls = [&] (auto&& self, juce::Component& parent) -> void
    {
        for (auto* child : parent.getChildren())
        {
            if (!child->isVisible()) continue;
            if (dynamic_cast<juce::TextButton*> (child) || dynamic_cast<ValueControl*> (child))
            {
                INFO (child->getTitle());
                const auto bounds = editor.getLocalArea (child, child->getLocalBounds());
                CHECK (view->getBounds().contains (bounds));
                const auto checkTarget = [&] (juce::Rectangle<int> target)
                {
                    touchSized (target);
                    CHECK (editor.getComponentAt (target.getCentre()) == child);
                };
                if (&parent == &view->wordmark && child->getTitle() == "Background tone")
                {
                    // The S owns the centre. Check both exposed sides of the backdrop.
                    auto* k = chooserButton (parent, "Orange accent");
                    auto* h = chooserButton (parent, "Blue accent");
                    REQUIRE (k != nullptr);
                    REQUIRE (h != nullptr);
                    checkTarget (bounds.withRight (editor.getLocalArea (&parent, k->getBounds()).getX()));
                    checkTarget (bounds.withLeft (editor.getLocalArea (&parent, h->getBounds()).getRight()));
                }
                else
                    checkTarget (bounds);
            }
            else
                self (self, *child);
        }
    };
    checkControls (checkControls, *view);
    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", ""); dir.isNotEmpty())
    {
        auto file = juce::File (dir).getChildFile (standalone ? "settings.png" : "settings-plugin.png").createOutputStream();
        REQUIRE (file != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds()), *file));
    }

    // Accessibility actions require a native peer.
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() != nullptr)
    {
        juce::Component windowContent;
        editor.setTransform (juce::AffineTransform::scale (0.65f));
        windowContent.setBounds (editor.getBoundsInParent());
        windowContent.addAndMakeVisible (editor);
        windowContent.addToDesktop (juce::ComponentPeer::windowIsTemporary);
        windowContent.setVisible (true);
        const juce::ScopeGuard cleanup { [&]
        {
            windowContent.removeChildComponent (&editor);
            editor.setTransform ({});
        } };
        auto* numbers = view->values.getAccessibilityHandler();
        auto* colors = view->channelColors.getAccessibilityHandler();
        REQUIRE (numbers != nullptr);
        REQUIRE (colors != nullptr);
        const bool initialColors = editor.controller.drumColors;
        const bool initialNumbers = !editor.controller.graphicalCellValues;
        CHECK (colors->getCurrentState().isChecked() != initialColors);
        CHECK (numbers->getCurrentState().isChecked() == initialNumbers);
        const auto clickToggle = [view] (juce::AccessibilityHandler& track)
        {
            REQUIRE (track.getActions().invoke (juce::AccessibilityActionType::toggle));
            REQUIRE (view->isVisible());
        };
        clickToggle (*numbers);
        clickToggle (*colors);
        CHECK (editor.controller.graphicalCellValues == initialNumbers);
        CHECK (editor.controller.drumColors != initialColors);
        CHECK (numbers->getCurrentState().isChecked() != initialNumbers);
        CHECK (colors->getCurrentState().isChecked() == initialColors);
        clickToggle (*numbers);
        clickToggle (*colors);
    }
    if (standalone)
        view->audio.onClick();
    CHECK (audioSettingsOpens == (standalone ? 1 : 0));
    REQUIRE (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (view->isVisible());
    CHECK_FALSE (settingsButton->getToggleState());
    CHECK (std::ranges::any_of (footer, [] (auto* button) { return button->getTitle() == "Melodic"; }));
    REQUIRE (footer.size() == (standalone ? 7 : 5));
    CHECK (editor.keyPressed (juce::KeyPress ('2')) == standalone);
    if (standalone)
    {
        CHECK (std::ranges::any_of (footer, [] (auto* b) { return b->getTitle() == "Sound modules" && dynamic_cast<juce::Button*> (b)->getToggleState(); }));
        CHECK (editor.keyPressed (juce::KeyPress ('3')));
        CHECK (std::ranges::any_of (footer, [] (auto* b) { return b->getTitle() == "Melodic" && dynamic_cast<juce::Button*> (b)->getToggleState(); }));
        CHECK (editor.keyPressed (juce::KeyPress ('4')));
        CHECK (editor.keyPressed (juce::KeyPress ('1')));
    }
    std::sort (footer.begin(), footer.end(), [] (auto* a, auto* b) { return a->getX() < b->getX(); });
    CHECK (footerArtworkBounds (footer.back()->getBounds().toFloat()).toNearestInt().getRight() == editor.getWidth() - Layout::outerGutter);
    for (size_t i = 1; i < footer.size(); ++i)
        CHECK (footer[i]->getX() - footer[i - 1]->getRight() == Layout::footerGap);
    const auto image = editor.createComponentSnapshot (editor.getLocalBounds());
    for (auto* child : footer)
        child->setVisible (false);
    const auto backdrop = editor.createComponentSnapshot (editor.getLocalBounds());
    for (auto* child : footer)
    {
        child->setVisible (true);
        const auto bounds = child->getBounds();
        const auto x = bounds.getCentreX();
        CHECK (image.getPixelAt (x, bounds.getY() + 2) == backdrop.getPixelAt (x, bounds.getY() + 2));
        CHECK (image.getPixelAt (x, bounds.getY() + 10) != backdrop.getPixelAt (x, bounds.getY() + 10));
        CHECK (image.getPixelAt (x, bounds.getBottom() - 3) == backdrop.getPixelAt (x, bounds.getBottom() - 3));
        const auto* segment = dynamic_cast<juce::Button*> (child);
        CHECK ((image.getPixelAt (bounds.getX() + 4, bounds.getCentreY()) != backdrop.getPixelAt (bounds.getX() + 4, bounds.getCentreY())) == (segment && segment->isConnectedOnLeft()));
        CHECK (image.getPixelAt (bounds.getX() + 7, bounds.getCentreY()) != backdrop.getPixelAt (bounds.getX() + 7, bounds.getCentreY()));
        CHECK ((image.getPixelAt (bounds.getRight() - 5, bounds.getCentreY()) != backdrop.getPixelAt (bounds.getRight() - 5, bounds.getCentreY())) == (segment && segment->isConnectedOnRight()));
        CHECK (image.getPixelAt (bounds.getRight() - 8, bounds.getCentreY()) != backdrop.getPixelAt (bounds.getRight() - 8, bounds.getCentreY()));
    }
    REQUIRE (swingEye != nullptr);
    REQUIRE (swingTarget != nullptr);
    const auto swingValue = swingTarget->getBounds().withTrimmedTop (18 + swingTarget->captionGap);
    CHECK_FALSE (swingEye->getBounds().intersects (swingValue));
    CHECK (editor.getComponentAt (swingEye->getBounds().getBottomLeft().translated (1, -1)) == swingEye);
    CHECK (editor.getComponentAt (swingValue.getCentre()) == swingTarget);
    for (size_t i = 0; i < toolbar.size(); ++i)
        for (size_t j = i + 1; j < toolbar.size(); ++j)
        {
            INFO (toolbar[i]->getTitle() << " / " << toolbar[j]->getTitle());
            // Segmented controls share a one-point border.
            const auto overlap = toolbar[i]->getBounds().getIntersection (toolbar[j]->getBounds());
            if ((toolbar[i] == swingEye && toolbar[j] == swingTarget) || (toolbar[i] == swingTarget && toolbar[j] == swingEye))
                continue;
            CHECK ((overlap.isEmpty() || overlap.getWidth() <= 1));
        }
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid != nullptr);
    const auto cell = grid->layout.cell ({ 0, 0 });
    CHECK (cell.getWidth() * tabletScale >= 44.0f);
    CHECK (cell.getHeight() * tabletScale >= 44.0f);
    CHECK (grid->layout.cell ({ 7, 15 }).getBottom() <= grid->getHeight());
    for (auto* child : grid->getChildren())
        if (child->isVisible() && (dynamic_cast<juce::TextButton*> (child) != nullptr || dynamic_cast<ValueControl*> (child) != nullptr))
        {
            INFO (child->getTitle());
            CHECK (child->getWidth() >= 40);
            CHECK (static_cast<float> (child->getHeight()) * tabletScale >= 44.0f);
            CHECK (grid->getLocalBounds().contains (child->getBounds()));
        }
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        auto stream = juce::File (directory).getChildFile (standalone ? "unified-standalone.png" : "unified-plugin.png").createOutputStream();
        REQUIRE (stream != nullptr);
        REQUIRE (stream->setPosition (0));
        REQUIRE (stream->truncate().wasOk());
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds(), true, tabletScale), *stream));
    }
}

TEST_CASE ("Track controls stay inline and handle gestures retain undoable channel edits", "[native-ui][unified-layout]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 3, 1, 1, 100, 100, 1, 1, 1 }));
    EditorController controller (processor);
    PatternGrid grid (controller);
    grid.setSize (Layout::fullWidth, juce::roundToInt (grid.layout.gridHeight()));
    grid.sync();
    juce::TextButton* clear = nullptr;
    TrackPlaybackButton* direction = nullptr;
    TrackPlaybackButton* power = nullptr;
    for (auto* child : grid.getChildren())
    {
        if (child->getTitle() == "clear channel 3") clear = dynamic_cast<juce::TextButton*> (child);
        if (child->getTitle() == "Playback direction channel 3") direction = dynamic_cast<TrackPlaybackButton*> (child);
        if (child->getTitle() == "power channel 3") power = dynamic_cast<TrackPlaybackButton*> (child);
    }
    REQUIRE (clear != nullptr);
    CHECK (clear->getWidth() == 42);
    CHECK (clear->getRight() == grid.getWidth() - grid.layout.trackEndPadding());
    CHECK (grid.getWidth() - clear->getRight() >= clear->getWidth());
    CHECK (static_cast<float> (clear->getX()) >= grid.loopHandleBounds (2, true).getRight());
    clear->onClick();
    CHECK (controller.cell ({ 2, 0 }).enabled);
    CHECK (static_cast<bool> (clear->getProperties()["clearPrompt"]));
    clear->onClick();
    CHECK_FALSE (controller.cell ({ 2, 0 }).enabled);
    controller.undo();
    CHECK (controller.cell ({ 2, 0 }).enabled);
    const auto handle = grid.loopHandleBounds (2, true).getCentre();
    grid.mouseMove (gridEvent (grid, handle, handle, 0));
    CHECK (grid.getMouseCursor() == horizontalResizeCursor());
    grid.mouseMove (gridEvent (grid, grid.layout.cell ({ 2, 0 }).getCentre(), handle, 0));
    CHECK (grid.getMouseCursor() == juce::MouseCursor::NormalCursor);
    const auto destination = handle.translated (-8 * grid.layout.cellWidth(), 0);
    const auto event = [&] (juce::Point<float> position, int clicks = 1) {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent { juce::Desktop::getInstance().getMainMouseSource(), position,
            juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 1, 0, 0, 0, 0, &grid, &grid, now, handle, now, clicks, position != handle };
    };
    for (int click = 1; click <= 6; ++click)
    {
        grid.mouseDown (event (handle, click));
        grid.mouseUp (event (handle, click));
        CHECK (controller.cell ({ 2, click / 2 }).enabled);
    }
    for (int step = 2; step >= 0; --step)
    {
        controller.undo();
        CHECK (controller.cell ({ 2, step }).enabled);
    }
    grid.mouseDown (event (handle));
    grid.mouseDrag (event (destination));
    grid.mouseUp (event (destination));
    CHECK (controller.loop (2).loopLength == 8);
    CHECK (controller.loop (0).loopLength == 16);
    controller.undo();
    CHECK (controller.loop (2).loopLength == 16);
    constexpr float tabletScale = 744.0f / Layout::fullHeight;
    for (const bool end : { false, true })
    {
        const auto target = grid.loopHandleBounds (2, end);
        if (end)
        {
            CHECK (target.getRight() == Catch::Approx (clear->getX()));
            CHECK (target.getX() - grid.layout.cell ({ 2, 15 }).getRight() == Catch::Approx (Layout::trackVelocityGutter));
        }
        else
            CHECK (grid.layout.cell ({ 2, 0 }).getX() - target.getRight() == Catch::Approx (Layout::trackVelocityGutter));
        CHECK (target.getHeight() * tabletScale >= 44.0f);
        CHECK (grid.getLocalBounds().toFloat().contains (target));
        for (int step = 0; step < 16; ++step)
            CHECK_FALSE (target.contains (grid.layout.cell ({ 2, step }).getCentre()));
    }
    for (const bool touch : { false, true })
    {
        grid.layout.touchTracks = touch;
        grid.resized();
        const auto& note = grid.trackNoteInput (2);
        const auto noteFace = note.valueFaceBounds();
        CHECK (noteFace.getHeight() == Catch::Approx (42.0f));
        CHECK (noteFace.getHeight() < note.getHeight());
        for (auto* button : { direction, power })
        {
            REQUIRE (button != nullptr);
            CHECK (button->isVisible());
            const auto target = button->getLocalBounds();
            const auto face = trackControlFace (target.toFloat());
            CHECK_FALSE (button->getMouseClickGrabsKeyboardFocus());
            CHECK (button->getWantsKeyboardFocus());
            CHECK (face.getCentre() == target.toFloat().getCentre());
            CHECK (face.getWidth() < target.getWidth());
            CHECK (face.getHeight() == Catch::Approx (noteFace.getHeight()));
            CHECK (face.getCentreY() + button->getY() == Catch::Approx (noteFace.getCentreY() + note.getY()));
            CHECK (button->hitTest (1, target.getCentreY()));
        }
    }
    CHECK_FALSE (direction->getToggleState());
    CHECK (power->getToggleState());
    const auto mode = [&] (int channel) { return controller.state.playback.channels[static_cast<size_t> (channel)].playbackMode; };
    for (const auto& [expected, icon] : std::array {
             std::pair { PlaybackMode::reverse, "reverse" },
             std::pair { PlaybackMode::ping_pong, "ping" },
             std::pair { PlaybackMode::reverse_ping_pong, "reversePing" },
             std::pair { PlaybackMode::normal, "forward" } })
    {
        direction->onClick();
        grid.sync();
        CHECK (mode (2) == expected);
        CHECK (direction->getProperties()["icon"].toString() == icon);
        CHECK (direction->getToggleState() == (expected != PlaybackMode::normal));
    }
    power->onClick();
    grid.sync();
    CHECK_FALSE (power->getToggleState());
    controller.command ("channel_playback_mode", { 2, "reverse_ping_pong" });
    controller.command ("channel_playback_mode", { 1, "reverse" });
    controller.command ("channel_playback_mode", { 3, "reverse" });
    controller.command ("channel_playback_mode", { 5, "reverse_ping_pong" });
    const auto from = direction->getLocalBounds().getCentre().toFloat();
    const auto point = [&] (int channel)
    {
        return direction->getLocalPoint (&grid, grid.layout.cell ({ channel, 0 }).getCentre()).withX (from.x);
    };
    const int leftButton = juce::ModifierKeys::leftButtonModifier;
    direction->mouseDown (gridEvent (*direction, from, from, leftButton));
    direction->mouseDrag (gridEvent (*direction, point (0), from, leftButton, true));
    for (int ch : { 0, 1, 2 })
        CHECK (mode (ch) == PlaybackMode::ping_pong);
    direction->mouseDrag (gridEvent (*direction, from, from, leftButton));
    CHECK (mode (0) == PlaybackMode::reverse);
    CHECK (mode (1) == PlaybackMode::reverse_ping_pong);
    CHECK (mode (2) == PlaybackMode::ping_pong);
    direction->mouseDrag (gridEvent (*direction, point (4), from, leftButton, true));
    CHECK (mode (4) == PlaybackMode::ping_pong);
    direction->mouseUp (gridEvent (*direction, point (1), from, 0, true));
    CHECK (mode (0) == PlaybackMode::reverse);
    CHECK (mode (1) == PlaybackMode::ping_pong);
    CHECK (mode (2) == PlaybackMode::ping_pong);
    CHECK (mode (4) == PlaybackMode::reverse_ping_pong);
    controller.undo();
    CHECK (mode (1) == PlaybackMode::reverse_ping_pong);
    CHECK (mode (2) == PlaybackMode::reverse);
    const bool blue = Palette::blueAccentSelected();
    const Palette::AccentColours accents { Palette::accentOverride (false), Palette::accentOverride (true) };
    const juce::ScopeGuard restoreAccent { [&] { Palette::setAccentPreferences (blue, accents); } };
    Palette::setAccentPreferences (true, {});
    const auto bounds = power->getLocalBounds();
    const auto face = trackControlFace (bounds.toFloat());
    const auto renderPower = [&] (bool active)
    {
        power->setToggleState (active, juce::dontSendNotification);
        juce::Image image (juce::Image::ARGB, bounds.getWidth(), bounds.getHeight(), true);
        juce::Graphics graphics (image);
        power->paintButton (graphics, false, false);
        return image;
    };
    const auto off = renderPower (false);
    const auto on = renderPower (true);
    const int edgeX = juce::roundToInt (face.getX()) + 1;
    CHECK (on.getPixelAt (edgeX, bounds.getCentreY()) == off.getPixelAt (edgeX, bounds.getCentreY()));
    const auto nearStroke = bounds.getCentre() + juce::Point<int> (2, -5);
    CHECK (on.getPixelAt (nearStroke.x, nearStroke.y).getBrightness() > off.getPixelAt (nearStroke.x, nearStroke.y).getBrightness() + 0.03f);
}

TEST_CASE ("A through E have distinct drum foundations and reserve extra tracks for chaos", "[native-ui][super-randomizer]")
{
    constexpr std::array kicks { 0x1111ul, 0x0401ul, 0x0849ul, 0x4005ul, 0x0a05ul };
    constexpr std::array snares { 0x1010ul, 0x0100ul, 0x2010ul, 0x1010ul, 0x1110ul };
    for (size_t groove = 0; groove < drumGrooves.size(); ++groove)
    {
        CAPTURE (groove);
        const DrumGenerator basic { static_cast<int> (groove), 0.0f, 0.0f, 0.25 };
        const auto mask = [&basic] (int channel)
        {
            std::array<Cell, 16> track;
            basic.generateTrack (track, channel);
            std::bitset<16> enabled;
            for (size_t step = 0; step < track.size(); ++step)
                enabled.set (step, track[step].enabled);
            return enabled.to_ulong();
        };
        CHECK (mask (0) == kicks[groove]);
        CHECK (mask (1) == snares[groove]);

        for (const float variation : { 0.0f, 0.5f, 0.79f, 0.95f, 1.0f })
        {
            const DrumGenerator sparse { static_cast<int> (groove), 0.1f, variation, 0.25 };
            const DrumGenerator dense { static_cast<int> (groove), 0.95f, variation, 0.25 };
            for (int channel = 0; channel < Constants::maxChannels; ++channel)
            {
                CAPTURE (variation, channel);
                std::array<Cell, Constants::maxSteps> thin, busy, repeated;
                sparse.generateTrack (thin, channel);
                dense.generateTrack (busy, channel);
                dense.generateTrack (repeated, channel);
                CHECK (busy == repeated);
                const auto countHits = [] (const auto& track)
                {
                    return std::count_if (track.begin(), track.end(), [] (const Cell& cell) { return cell.enabled; });
                };
                if (variation <= 0.8f)
                {
                    CHECK (countHits (thin) <= countHits (busy));
                    if (channel >= generatorDrumTracks)
                        CHECK (countHits (busy) == 0);
                    for (const auto& cell : busy)
                    {
                        CHECK (cell.probability == 100);
                        CHECK (cell.cycle == 1);
                        CHECK (cell.nudge == 0);
                    }
                }
                if (variation == 1.0f)
                {
                    CHECK (countHits (busy) > 8);
                    CHECK (std::ranges::any_of (busy, [] (const Cell& cell) { return cell.enabled && cell.roll > 1; }));
                    for (const auto& cell : busy)
                        if (cell.enabled)
                        {
                            CHECK (cell.probability < 100);
                            CHECK (cell.cycle > 1);
                        }
                }
            }
        }
    }
}

TEST_CASE ("Rock and Funk retain distinct hit placement across Density settings", "[native-ui][super-randomizer]")
{
    for (float density : { 0.0f, 0.4f, 1.0f })
    {
        CAPTURE (density);
        std::array<std::bitset<48>, drumGrooves.size()> hits {};
        for (size_t groove = 0; groove < drumGrooves.size(); ++groove)
        {
            const DrumGenerator generator { static_cast<int> (groove), density, 0.0f, 0.25 };
            DrumGenerator::Steps open;
            for (int channel : { openHatTrack, closedHatTrack, 1, 0 })
            {
                std::array<Cell, 16> cells {};
                generator.generateTrack (cells, channel, channel == closedHatTrack ? open : DrumGenerator::Steps {});
                for (size_t i = 0; i < cells.size(); ++i)
                    if (channel == openHatTrack)
                        open.set (i, cells[i].enabled);
                    else
                        hits[groove].set (16 * static_cast<size_t> (channel) + i, cells[i].enabled);
                if (groove == 4 && channel == 1 && density >= 0.4f)
                    for (int step : { 6, 7 })
                    {
                        const auto& ghost = cells[static_cast<size_t> (step)];
                        CHECK (ghost.enabled);
                        CHECK (ghost.velocity < cells[4].velocity);
                    }
            }
            if (groove >= 3)
                for (size_t other = 0; other < groove; ++other)
                {
                    CAPTURE (groove, other);
                    CHECK ((hits[groove] ^ hits[other]).count() >= 5);
                }
        }
    }
}

TEST_CASE ("The generator edits one pattern with undo and cancels stale gestures", "[native-ui][super-randomizer]")
{
    PluginProcessor processor;
    EditorController controller (processor);
    controller.command ("source_steps", { 1, 64 });
    PatternGenerator generator (controller);
    const auto start = [&]
    {
        generator.beginGesture();
        generator.updateGesture (27.0f / 127.0f, 27.0f / 127.0f);
    };
    // Full documents and playback snapshots grow with grid capacity. Keep the
    // saved states off the stack so the test can run with the normal stack limit.
    const auto original = std::make_unique<DocumentState>();
    const auto generated = std::make_unique<DocumentState>();
    const auto current = std::make_unique<DocumentState>();
    const auto uiState = std::make_unique<PluginProcessor::UiState>();
    processor.copyEditorDocument (*original);
    int notifications = 0;
    controller.changed = [&] { ++notifications; };
    start();
    processor.copyNativeUiState (*uiState);
    const auto firstPosition = uiState->playback.sources[0];
    const int firstNotifications = notifications;
    REQUIRE (controller.editing());
    constexpr float dense = 100.0f / 127.0f;
    generator.updateGesture (dense, dense);
    // Both the engine and UI receive the new pattern before mouse-up commits undo.
    processor.copyNativeUiState (*uiState);
    const auto& live = uiState->playback;
    CHECK (live.sources[0] != firstPosition);
    CHECK (live.stepCount == 64);
    CHECK (live.sources[0][0][56].enabled);
    CHECK (live.sources[0][0][56] != firstPosition[0][56]);
    CHECK (live.sources[0] == controller.state.playback.sources[0]);
    CHECK (live.sources[0][0][56].roll == 1);
    CHECK (live.sources[0][5][62].roll == 4);
    CHECK (live.sources[1] == original->sources[1]);
    CHECK (live.generationMode == GenerationMode::staticSource);
    CHECK (notifications > firstNotifications);
    CHECK (controller.editing());
    generator.updateGesture (dense, 1.0f);
    processor.copyNativeUiState (*uiState);
    int gatedSteps = 0;
    for (const auto& track : uiState->playback.sources[0])
        for (const auto& cell : track)
            if (cell.enabled)
            {
                CHECK (cell.probability < 100);
                CHECK (cell.cycle > 1);
                ++gatedSteps;
            }
    CHECK (gatedSteps > 0);
    processor.copyEditorDocument (*current);
    generator.endGesture();
    processor.copyEditorDocument (*generated);
    CHECK (*generated == *current);
    CHECK (*generated != *original);
    CHECK (controller.canUndo());
    controller.undo();
    processor.copyEditorDocument (*current);
    CHECK (*current == *original);
    controller.redo();
    processor.copyEditorDocument (*current);
    CHECK (*current == *generated);
    start();
    generator.updateGesture (dense, 1.0f);
    generator.endGesture();
    processor.copyEditorDocument (*current);
    CHECK (*current == *generated);
    start();
    generator.cancelGesture();
    processor.copyEditorDocument (*current);
    CHECK (*current == *generated);
    start();
    controller.selectSource (1);
    const auto switched = std::make_unique<DocumentState>();
    processor.copyEditorDocument (*switched);
    generator.updateGesture (0.93f, 0.93f);
    generator.endGesture();
    processor.copyEditorDocument (*current);
    CHECK (*current == *switched);
}

TEST_CASE ("Groove fills fit the division and build toward the loop turnaround", "[native-ui][super-randomizer]")
{
    const int length = GENERATE (16, 24, 32, 48, 64);
    const double beatsPerStep = GENERATE (0.25, 0.125);
    CAPTURE (length, beatsPerStep);
    const int barSteps = gridSpanForBeats (4.0, beatsPerStep);
    const int halfBeat = gridSpanForBeats (0.5, beatsPerStep);
    const int answerAt = length < 3 * barSteps ? barSteps : 2 * barSteps;
    for (size_t groove = 0; groove < drumGrooves.size(); ++groove)
    {
        CAPTURE (groove);
        const DrumGenerator generator { static_cast<int> (groove), 0.5f, 0.5f, beatsPerStep };
        const auto& recipe = drumGrooves[groove];
        for (int channel = 0; channel < generatorDrumTracks; ++channel)
        {
            std::array<Cell, Constants::maxSteps> track;
            generator.generateTrack (std::span (track).first (static_cast<size_t> (length)), channel);
            const LoopRange loop { 0, length };
            for (int step = 0; step < length; ++step)
            {
                const auto& cell = track[static_cast<size_t> (step)];
                if (cell.enabled && cell.roll > 1)
                    CHECK (rollSpanFits (track, loop, step, cell.span));
            }

            const auto& recipeFill = recipe.turnaround.front();
            if (channel == recipeFill.track)
            {
                const int lead = gridSpanForBeats (recipeFill.beatsBeforeEnd, beatsPerStep);
                const int span = gridSpanForBeats (recipeFill.duration, beatsPerStep);
                const auto& fill = track[static_cast<size_t> (length - lead)];
                REQUIRE (fill.enabled);
                CHECK (fill.span == span);
                REQUIRE (fill.roll == recipeFill.splits);
                for (int i = 0; i < fill.roll; ++i)
                {
                    const int velocity = recipeFill.velocities[static_cast<size_t> (i)];
                    if (velocity > 0) CHECK (fill.splitVelocity (i) == velocity);
                    else CHECK (fill.splitGates[static_cast<size_t> (i)].probability() == 0);
                }
                CHECK (fill.splitGates[static_cast<size_t> (fill.roll - 1)].probability() == 100);
            }
            if (channel == recipe.answer.track && answerAt < length)
            {
                const int lead = gridSpanForBeats (recipe.answer.beatsBeforeEnd, beatsPerStep);
                const auto& answer = track[static_cast<size_t> (answerAt - lead)];
                CHECK (answer.span == gridSpanForBeats (recipe.answer.duration, beatsPerStep));
                CHECK (answer.roll == recipe.answer.splits);
            }
        }
    }

    const DrumGenerator halfTime { 1, 0.5f, 0.69f, beatsPerStep };
    std::array<Cell, 16> snare;
    halfTime.generateTrack (snare, 1);
    const auto& pickup = snare[static_cast<size_t> (16 - halfBeat)];
    REQUIRE (pickup.roll == 3);
    CHECK (pickup.splitGates[0].probability() == 0);
    CHECK (pickup.splitGates[1].probability() == 0);
    CHECK (pickup.splitGates[2].probability() == 100);
    CHECK (pickup.splitVelocity (2) == 85);

    for (const auto rate : { "32n", "32nt" })
    {
        const DrumGenerator shortGroove { 1, 0.0f, 0.0f, Constants::beatsForRate (rate) };
        std::array<Cell, 16> shortSnare;
        shortGroove.generateTrack (shortSnare, 1);
        CHECK (shortSnare[8].enabled);
    }

    // Coarse and triplet grids still fit their authored fills inside the track.
    for (const auto rate : Constants::rates)
    {
        const DrumGenerator generator { 2, 0.5f, 0.73f, Constants::beatsForRate (rate) };
        const LoopRange loop { 0, length - 3 };
        std::array<Cell, Constants::maxSteps> track;
        for (const int channel : { 1, 4, 5 })
        {
            track.fill ({});
            generator.generateTrack (std::span (track).first (static_cast<size_t> (loop.loopLength)), channel);
            for (int step = 0; step < loop.loopLength; ++step)
                if (track[static_cast<size_t> (step)].roll > 1)
                    CHECK (rollSpanFits (track, loop, step, track[static_cast<size_t> (step)].span));
        }
    }
}

TEST_CASE ("The groove generator preserves CC tracks and fits fills and hat chokes to track loops", "[native-ui][super-randomizer]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, 32 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_loop_length", { 3, 24, 3 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_loop_length", { 4, 16, 6 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { 5, 1, 74, 1 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 5, 1, 1, 88 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 3, 1, 1, 89 }));

    EditorController controller (processor);
    PatternGenerator generator (controller);
    const auto ccTrack = controller.state.playback.sources[0][4];
    const auto outsideLoop = controller.cell ({ 2, 0 });
    REQUIRE (controller.isControllerTrack (4));
    REQUIRE (outsideLoop.enabled);
    generator.beginGesture();
    generator.updateGesture (107.0f / 127.0f, 68.0f / 127.0f);
    generator.endGesture();
    generator.selectGroove (1);
    const auto& pattern = controller.state.playback.sources[0];
    CHECK (pattern[4] == ccTrack);
    CHECK (controller.cell ({ 2, 0 }) == outsideLoop);
    std::bitset<Constants::maxSteps> open;
    const auto openLoop = controller.loop (openHatTrack);
    for (int step = openLoop.loopStart; step < openLoop.loopStart + openLoop.loopLength; ++step)
    {
        const auto& cell = pattern[openHatTrack][static_cast<size_t> (step)];
        if (cell.enabled)
            for (int part = 0; part < cell.span; ++part)
                open.set (static_cast<size_t> (step + part));
    }
    REQUIRE (open.any());
    const auto closedLoop = controller.loop (closedHatTrack);
    for (int step = closedLoop.loopStart; step < closedLoop.loopStart + closedLoop.loopLength; ++step)
    {
        const auto& cell = pattern[closedHatTrack][static_cast<size_t> (step)];
        if (cell.enabled)
            for (int part = 0; part < cell.span; ++part)
                CHECK_FALSE (open[static_cast<size_t> (step + part)]);
    }
}

TEST_CASE ("Generate applies Density and Complexity while keeping the main grid visible", "[native-ui][generator][render]")
{
    juce::TemporaryFile settings (".settings");
    juce::PropertiesFile::Options options;
    options.millisecondsBeforeSaving = -1;
    auto preferences = std::make_shared<juce::PropertiesFile> (settings.getFile(), options);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 16, 1, 1, 100 }));
    auto editor = std::make_unique<PluginEditor> (processor, false, preferences);
    auto* view = dynamic_cast<NativeEditor*> (editor->getChildComponent (0));
    REQUIRE (view != nullptr);
    GeneratorInspector* inspector = nullptr;
    auto* grid = findPatternGrid (*view);
    juce::TextButton* generate = nullptr;
    juce::TextButton* pads = nullptr;
    juce::Component* padStrip = nullptr;
    for (auto* child : view->getChildren())
    {
        if (auto* candidate = dynamic_cast<GeneratorInspector*> (child)) inspector = candidate;
        if (auto* button = dynamic_cast<juce::TextButton*> (child); button && button->getButtonText() == "Generate")
            generate = button;
        if (child->getTitle() == "Show pads")
            pads = dynamic_cast<juce::TextButton*> (child);
        if (child->getTitle() == "Performance pads")
            padStrip = child;
    }
    REQUIRE (inspector != nullptr);
    REQUIRE (grid != nullptr);
    REQUIRE (generate != nullptr);
    REQUIRE (pads != nullptr);
    REQUIRE (padStrip != nullptr);
    CHECK (generate->isVisible());
    CHECK (generate->getRight() <= pads->getX());
    const auto gridBounds = gridBoundsInEditor (*grid);
    generate->onClick();
    REQUIRE (inspector->isVisible());
    CHECK (view->controller.cell ({ 0, 0 }).enabled);
    pads->setToggleState (true, juce::sendNotificationSync);
    CHECK_FALSE (generate->getToggleState());
    CHECK_FALSE (inspector->isVisible());
    REQUIRE (padStrip->isVisible());
    generate->onClick();
    CHECK_FALSE (pads->getToggleState());
    CHECK_FALSE (padStrip->isVisible());
    REQUIRE (inspector->isVisible());
    CHECK (grid->isVisible());
    CHECK (gridBoundsInEditor (*grid) == gridBounds);
    CHECK (generate->getToggleState());
    juce::Slider* density = nullptr;
    juce::Slider* chaos = nullptr;
    for (auto* child : inspector->getChildren())
    {
        if (child->getTitle() == "Density") density = dynamic_cast<juce::Slider*> (child);
        if (child->getTitle() == "Complexity") chaos = dynamic_cast<juce::Slider*> (child);
    }
    REQUIRE (density != nullptr);
    REQUIRE (chaos != nullptr);
    CHECK (density->isVisible());
    CHECK (chaos->isVisible());
    CHECK (density->getY() == chaos->getY());
    CHECK (density->getRight() < chaos->getX());
    CHECK (density->getWidth() < 200);
    CHECK (chaos->getWidth() < 200);
    auto* lastGroove = chooserButton (*inspector, "Groove E, Funk");
    REQUIRE (lastGroove != nullptr);
    CHECK (chooserButton (*inspector, "Reseed") == nullptr);
    CHECK (density->getX() - lastGroove->getRight() >= 36);
    CHECK (chaos->getX() - density->getRight() >= 36);
    CHECK (lastGroove->getHeight() == Layout::touchTarget);
    CHECK (lastGroove->getBounds().getVerticalRange() == density->getBounds().getVerticalRange());
    const auto extraTrack = view->controller.state.playback.sources[0][15];
    const auto adjust = [] (juce::Slider& slider, double value)
    {
        const juce::Point<float> position { slider.getPositionOfValue (value), static_cast<float> (slider.getHeight()) * 0.75f };
        slider.mouseDown (gridEvent (slider, position, position, juce::ModifierKeys::leftButtonModifier));
        slider.mouseUp (gridEvent (slider, position, position, 0));
    };
    adjust (*density, 0.65);
    adjust (*chaos, 0.95);
    CHECK (density->getValue() == Catch::Approx (83.0 / 127.0));
    CHECK (chaos->getValue() == Catch::Approx (121.0 / 127.0));
    CHECK (view->controller.state.playback.sources[0][15] != extraTrack);
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        juce::File folder (directory);
        REQUIRE (folder.createDirectory().wasOk());
        auto output = folder.getChildFile ("top-secret-randomizer.png").createOutputStream();
        REQUIRE (output != nullptr);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor->createComponentSnapshot (editor->getLocalBounds()), *output));
    }
    generate->onClick();
    CHECK_FALSE (inspector->isVisible());
    generate->onClick();
    adjust (*chaos, 0.0);
    adjust (*density, 1.0);
    const auto trackHasNotes = [&] (int track)
    {
        return std::ranges::any_of (view->controller.state.playback.sources[0][static_cast<size_t> (track)],
                                    [] (const Cell& cell) { return cell.enabled; });
    };
    CHECK_FALSE (trackHasNotes (8));
    CHECK_FALSE (trackHasNotes (15));
    adjust (*chaos, 1.0);
    CHECK (trackHasNotes (8));
    CHECK (trackHasNotes (15));

    auto* select = chooserButton (*view, "Select modifier");
    REQUIRE (select != nullptr);
    select->onClick();
    CHECK (generate->getToggleState());
    const Location firstCell { 0, 0 };
    const Location lastCell { 0, 3 };
    const auto first = grid->cellBounds (firstCell).getCentre();
    const auto last = grid->cellBounds (lastCell).getCentre();
    const int pressed = juce::ModifierKeys::leftButtonModifier;
    grid->mouseDown (gridEvent (*grid, first, first, pressed));
    CHECK_FALSE (generate->getToggleState());
    CHECK_FALSE (inspector->isVisible());
    CHECK (select->getToggleState());
    grid->mouseDrag (gridEvent (*grid, last, first, pressed, true));
    grid->mouseUp (gridEvent (*grid, last, first, 0, true));
    CHECK (view->controller.selected.test (static_cast<size_t> (firstCell.key())));
    CHECK (view->controller.selected.test (static_cast<size_t> (lastCell.key())));
}

TEST_CASE ("Feel inputs cap edits at 99 percent while preserving existing full values", "[native-ui][feel]")
{
    juce::TemporaryFile settings (".settings");
    juce::PropertiesFile::Options options;
    options.millisecondsBeforeSaving = -1;
    const auto preferences = std::make_shared<juce::PropertiesFile> (settings.getFile(), options);
    PluginProcessor processor;
    const std::array controls { std::pair { "Amount", "swing" }, std::pair { "Velocity", "velocity_humanize" }, std::pair { "Timing", "timing_humanize" } };
    for (const auto& [caption, parameter] : controls)
        REQUIRE (processor.dispatchUiEngineCommand (parameter, { 100 }));

    NativeEditor editor (processor, preferences);
    for (const auto& [caption, parameter] : controls)
    {
        auto* control = findValueControl (editor, caption);
        REQUIRE (control != nullptr);
        auto handler = control->createAccessibilityHandler();
        auto* value = handler->getValueInterface();
        REQUIRE (value != nullptr);
        CHECK (value->getCurrentValue() == Catch::Approx (99.0));
        auto* raw = processor.getValueTreeState().getRawParameterValue (parameter);
        REQUIRE (raw != nullptr);
        CHECK (raw->load() == Catch::Approx (100.0f));
        value->setValue (100.0);
        CHECK (value->getCurrentValue() == Catch::Approx (99.0));
        CHECK (raw->load() == Catch::Approx (99.0f));
    }
}

TEST_CASE ("MPC swing input converts decimal percentages and preserves undo", "[native-ui][swing-scale]")
{
    juce::TemporaryFile settings (".settings");
    juce::PropertiesFile::Options options;
    options.millisecondsBeforeSaving = -1;
    const auto preferences = std::make_shared<juce::PropertiesFile> (settings.getFile(), options);
    preferences->setValue ("mpcSwingScale", true);
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("swing", { 28 }));
    NativeEditor editor (processor, preferences);
    auto* amount = findValueControl (editor, "Amount");
    REQUIRE (amount != nullptr);
    CHECK (amount->valueText (amount->value) == "57");
    CHECK (amount->valueText (0) == "50");
    CHECK (amount->valueText (100) == "75");

    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent event (juce::Desktop::getInstance().getMainMouseSource(), { 4, 4 },
        juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 1, 0, 0, 0, 0,
        amount, amount, now, { 4, 4 }, now, 2, false);
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    editor.setVisible (true);
    amount->mouseDoubleClick (event);
    auto* input = dynamic_cast<juce::TextEditor*> (amount->getChildComponent (0));
    REQUIRE (input != nullptr);
    CHECK (input->getText() == "57");
    input->setText ("57.25");
    input->onReturnKey();
    CHECK (editor.controller.state.playback.swing == 29);
    CHECK (amount->valueText (amount->value) == "57.25");
    editor.controller.undo();
    CHECK (editor.controller.state.playback.swing == 28);

    auto handler = amount->createAccessibilityHandler();
    auto* accessible = handler->getValueInterface();
    REQUIRE (accessible != nullptr);
    CHECK (accessible->getCurrentValue() == Catch::Approx (57.0));
    accessible->setValue (60.0);
    CHECK (editor.controller.state.playback.swing == 40);
    editor.controller.undo();
    CHECK (editor.controller.state.playback.swing == 28);
}

TEST_CASE ("Single track controls fit two rows on phones and tablets", "[native-ui][sound]")
{
    SoundPanel panel (SoundPanel::Mode::singleTrack);
    const auto width = GENERATE (480, 640, 814, 1150);
    panel.setSize (width, width < 900 ? 146 : 336);
    CHECK (panel.dials[3].getX() == 0);
    CHECK (panel.dials[3].getY() == panel.dials[2].getBottom());
    CHECK (panel.delaySync.getRight() == width);
    for (const auto& dial : panel.dials)
    {
        CHECK (panel.getLocalBounds().contains (dial.getBounds()));
        CHECK (dial.getWidth() >= Layout::touchTarget);
        CHECK (dial.getHeight() >= Layout::touchTarget);
    }
}

TEST_CASE ("Sound chooser remembers patches and Sound modules follow assignments", "[native-ui][sound]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    processor.showStandaloneMidiOutputMenu = [] (juce::Component&) {};
    juce::TemporaryFile settings (".settings");
    juce::PropertiesFile::Options options;
    options.millisecondsBeforeSaving = -1;
    const auto preferences = std::make_shared<juce::PropertiesFile> (settings.getFile(), options);
    preferences->setValue ("reverseTracks", false);
    preferences->setValue ("verticalModules", true); // Obsolete preferences cannot restore the old rack.
    for (int track = 1; track <= 8; ++track)
        REQUIRE (processor.dispatchUiEngineCommand ("channel_cc", { track, 0, 1, 1 }));
    NativeEditor editor (processor, preferences);
    editor.setVisible (true);
    for (auto* child : editor.getChildren())
        CHECK (child->getTitle() != "500 Series (vertical modules)");
    CHECK (chooserButton (editor, "Sound modules") != nullptr);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid != nullptr);
    NoteInput* input = nullptr;
    for (auto* child : grid->getChildren())
        if (child->getTitle() == "MIDI note channel 1")
            input = dynamic_cast<NoteInput*> (child);
    REQUIRE (input != nullptr);
    input->onChoose();
    NoteChooser* chooser = nullptr;
    ModuleView* moduleView = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (auto* c = dynamic_cast<NoteChooser*> (child)) chooser = c;
        if (auto* m = dynamic_cast<ModuleView*> (child)) moduleView = m;
    }
    REQUIRE (chooser != nullptr);
    REQUIRE (moduleView != nullptr);
    const auto click = [&] (const juce::String& title)
    {
        auto* b = chooserButton (*chooser, title);
        REQUIRE (b != nullptr);
        b->onClick();
    };
    const auto capture = [&] (const juce::String& name)
    {
        if (const auto dir = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", ""); dir.isNotEmpty())
        {
            auto file = juce::File (dir).getChildFile (name + ".png").createOutputStream();
            REQUIRE (file != nullptr);
            REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds()), *file));
        }
    };
    const auto frame = chooser->soundPanel.getBounds();
    const auto tabs = chooserButton (*chooser, "Note mode")->getBounds();
    for (const auto* mode : { "CC mode", "Note mode", "Sound mode" })
    {
        click (mode);
        CHECK (chooser->soundPanel.getBounds() == frame);
        CHECK (chooserButton (*chooser, "Note mode")->getBounds() == tabs);
    }
    auto& panel = chooser->soundPanel;
    REQUIRE (panel.isVisible());
    CHECK (panel.dials[3].getY() >= panel.dials[2].getBottom());
    CHECK (panel.filterEG.getY() == panel.dials[3].getY());
    CHECK (panel.filterRes.getX() == panel.dials[3].getRight());
    CHECK (panel.filterEG.getX() == panel.filterRes.getRight());
    CHECK (panel.dials[3].getHeight() > 112);
    ControlPreview* singlePreview = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* candidate = dynamic_cast<ControlPreview*> (child)) singlePreview = candidate;
    REQUIRE (singlePreview);
    CHECK (singlePreview->isVisible());
    singlePreview->refresh();
    CHECK (singlePreview->isVisible());
    click ("Note mode");
    CHECK_FALSE (singlePreview->isVisible());
    click ("Sound mode");
    CHECK (singlePreview->isVisible());
    for (auto* dial : { &panel.dials[3], &panel.filterRes, &panel.filterEG })
    {
        REQUIRE (dial->preview);
        dial->preview();
        CHECK (singlePreview->isVisible());
        CHECK (singlePreview->getY() >= juce::roundToInt (editor.layout.previewY()));
        CHECK (singlePreview->getWidth() == 600);
        CHECK (singlePreview->createComponentSnapshot (singlePreview->getLocalBounds()).isValid());
        CHECK (editor.getIndexOfChildComponent (singlePreview) > editor.getIndexOfChildComponent (chooser));
        singlePreview->refresh();
        CHECK (singlePreview->isVisible());
    }
    panel.dials[0].setValue (3, juce::sendNotificationSync);
    panel.dials[1].setValue (-7, juce::sendNotificationSync);
    panel.dials[2].setValue (45, juce::sendNotificationSync);
    const auto useHistory = [&] (const char* title, int expectedDecay)
    {
        auto* button = chooserButton (editor, title);
        REQUIRE (button != nullptr);
        REQUIRE (button->isEnabled());
        REQUIRE (editor.getComponentAt (editor.getLocalPoint (button, button->getLocalBounds().getCentre())) == button);
        button->onClick();
        REQUIRE (chooser->isVisible());
        REQUIRE (panel.isVisible());
        CHECK (juce::roundToInt (panel.dials[2].getValue()) == expectedDecay);
    };
    useHistory ("undo", 100);
    useHistory ("redo", 45);
    auto& decay = panel.dials[2];
    REQUIRE (decay.getSliderStyle() == juce::Slider::RotaryVerticalDrag);
    const auto decayPress = decay.decayBounds().getCentre();
    const auto dragDecay = [&] (float x, float y)
    {
        const auto pos = decayPress.translated (x, y);
        decay.mouseDrag (gridEvent (decay, pos, decayPress, juce::ModifierKeys::leftButtonModifier, true));
    };
    decay.mouseDown (gridEvent (decay, decayPress, decayPress, juce::ModifierKeys::leftButtonModifier));
    dragDecay (35, 0);
    CHECK (juce::roundToInt (decay.getValue()) == 45);
    dragDecay (0, 45);
    CHECK (decay.getValue() < 45);
    dragDecay (0, -45);
    CHECK (decay.getValue() > 45);
    decay.mouseUp (gridEvent (decay, decayPress.translated (0, -45), decayPress, 0, true));
    useHistory ("undo", 45);
    auto* soundSolo = chooserButton (*chooser, "Solo sound track");
    REQUIRE (soundSolo != nullptr);
    CHECK (editor.getComponentAt (editor.getLocalPoint (soundSolo, soundSolo->getLocalBounds().getCentre())) == soundSolo);
    soundSolo->onClick();
    CHECK (editor.controller.soloedChannels().test (0));
    CHECK (soundSolo->getToggleState());
    REQUIRE (chooser->isVisible());
    soundSolo->onClick();
    CHECK (editor.controller.soloedChannels().none());
    panel.dials[2].chooseType (2);
    panel.filterRes.setValue (73.6, juce::sendNotificationSync);
    CHECK (editor.controller.state.playback.channels[0].sound.slope == 2);
    CHECK (editor.controller.state.playback.channels[0].sound.resonanceTenths == 736);
    CHECK (panel.moduleSelector.getButtonText() == "Kick");
    auto& selector = panel.moduleSelector;
    CHECK (selector.getTriggeredOnMouseDown());
    selector.onClick();
    auto* list = dynamic_cast<ChoiceList*> (editor.getComponentAt (editor.getLocalPoint (&selector, juce::Point<int> (12, selector.getHeight() + 15))));
    REQUIRE (list != nullptr);
    capture ("module-list");
    const auto pressModule = selector.getLocalBounds().toFloat().getCentre();
    const auto snare = juce::Point<float> (12, static_cast<float> (selector.getHeight() + 63));
    list->mouseDrag (gridEvent (selector, snare, pressModule, juce::ModifierKeys::leftButtonModifier, true));
    list->mouseUp (gridEvent (selector, snare, pressModule, 0, true));
    CHECK_FALSE (list->isVisible());
    CHECK (panel.moduleSelector.getButtonText() == "Snare");
    CHECK (juce::roundToInt (panel.dials[1].getValue()) == 0);
    CHECK (juce::roundToInt (panel.dials[2].getValue()) == 100);
    CHECK (juce::roundToInt (panel.dials[0].getValue()) == 0);
    panel.selectModule (0);
    CHECK (juce::roundToInt (panel.dials[1].getValue()) == -7);
    CHECK (juce::roundToInt (panel.dials[2].getValue()) == 45);
    CHECK (juce::roundToInt (panel.dials[0].getValue()) == 3);
    click ("Note mode");
    CHECK_FALSE (panel.isVisible());
    click ("Sound mode");
    CHECK (juce::roundToInt (panel.dials[0].getValue()) == 3);
    REQUIRE (panel.dials[3].chooseType);
    panel.dials[3].chooseType (2);
    CHECK (editor.controller.state.playback.channels[0].sound.filterMode == 2);
    REQUIRE (panel.dials[4].chooseType);
    REQUIRE (panel.dials[5].chooseType);
    REQUIRE (panel.dials[6].chooseType);
    CHECK (panel.dials[6].effectType == 2);
    panel.dials[6].chooseType (1);
    CHECK (editor.controller.state.playback.channels[0].sound.feedbackMode == 1);
    auto& sync = panel.delaySync;
    const auto syncPoint = sync.getLocalBounds().toFloat().getCentre();
    sync.mouseDown (gridEvent (sync, syncPoint, syncPoint, juce::ModifierKeys::leftButtonModifier));
    sync.mouseUp (gridEvent (sync, syncPoint, syncPoint, 0));
    auto* syncList = dynamic_cast<ChoiceList*> (editor.getComponentAt (editor.getLocalPoint (&sync, syncPoint.toInt())));
    REQUIRE (syncList);
    capture ("sync-list");
    CHECK (syncList->keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
    CHECK (syncList->keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
    CHECK_FALSE (syncList->isVisible());
    CHECK (editor.controller.state.playback.channels[0].sound.sync == 2);
    REQUIRE (panel.dials.size() == 9);
    CHECK (panel.dials[8].getSliderStyle() == juce::Slider::RotaryVerticalDrag);
    panel.dials[7].setValue (-35, juce::sendNotificationSync);
    panel.dials[8].setValue (65, juce::sendNotificationSync);
    CHECK (editor.controller.state.playback.channels[0].sound.balance == -35);
    CHECK (editor.controller.state.playback.channels[0].sound.level == 65);
    panel.dials[4].chooseType (3);
    panel.dials[5].chooseType (1);
    CHECK (editor.controller.state.playback.channels[0].sound.driveMode == 3);
    CHECK (editor.controller.state.playback.channels[0].sound.reverbMode == 1);
    capture ("sound");
    auto& drive = panel.dials[4];
    const auto dialImage = [&] { return drive.createComponentSnapshot (drive.getLocalBounds()); };
    const auto idleDial = dialImage();
    drive.setValue (75, juce::dontSendNotification);
    const auto colouredDial = dialImage();
    drive.setValue (0, juce::dontSendNotification);
    const int centreX = drive.getWidth() / 2;
    const int centreY = (drive.getHeight() + (drive.getHeight() < 100 ? 16 : 21)) / 2;
    for (int dx = -4; dx <= 4; ++dx)
        CHECK (idleDial.getPixelAt (centreX + dx, centreY) == colouredDial.getPixelAt (centreX + dx, centreY));
    const auto point = drive.getLocalBounds().toFloat().getCentre();
    drive.mouseDown (gridEvent (drive, point, point, juce::ModifierKeys::leftButtonModifier));
    const auto pressedDial = dialImage();
    drive.mouseUp (gridEvent (drive, point, point, 0));
    const auto releasedDial = dialImage();
    const int labelBottom = drive.artworkBounds().toNearestInt().getY() + (drive.getHeight() < 100 ? 16 : 21);
    int labelChanges = 0, faceChanges = 0, releaseChanges = 0;
    for (int y = 0; y < idleDial.getHeight(); ++y)
        for (int x = 0; x < idleDial.getWidth(); ++x)
        {
            if (idleDial.getPixelAt (x, y) != pressedDial.getPixelAt (x, y))
                ++(y < labelBottom ? labelChanges : faceChanges);
            if (idleDial.getPixelAt (x, y) != releasedDial.getPixelAt (x, y))
                ++releaseChanges;
        }
    CHECK (labelChanges > 0);
    CHECK (faceChanges == 0);
    CHECK (releaseChanges == 0);
    panel.dials[7].setValue (0, juce::sendNotificationSync);
    panel.dials[8].setValue (80, juce::sendNotificationSync);
    REQUIRE (editor.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)));
    CHECK (processor.isStandaloneTransportPlaying());
    REQUIRE (chooser->isVisible());
    auto* mixer = chooserButton (editor, "Sound modules");
    REQUIRE (mixer != nullptr);
    CHECK (editor.getComponentAt (mixer->getBounds().getCentre()) == mixer);
    CHECK (chooserButton (editor, "MIDI settings") == nullptr);
    mixer->onClick();
    REQUIRE (moduleView->isVisible());
    CHECK_FALSE (chooser->isVisible());
    REQUIRE (editor.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)));
    CHECK_FALSE (processor.isStandaloneTransportPlaying());
    mixer->onClick();
    CHECK (moduleView->isVisible());
    auto* gridButton = chooserButton (editor, "Grid");
    REQUIRE (gridButton);
    gridButton->onClick();
    CHECK (gridButton->getToggleState());
    CHECK_FALSE (moduleView->isVisible());
    CHECK_FALSE (mixer->getToggleState());
    editor.controller.command ("channel_sound", { 16, 0, 2 }, "Add hat");
    auto* toggle = chooserButton (editor, "Sound modules");
    REQUIRE (toggle != nullptr);
    REQUIRE (toggle->isVisible());
    toggle->onClick();
    REQUIRE (moduleView->isVisible());
    CHECK (moduleView->getY() == Layout::headerHeight);
    auto* pattern = chooserButton (editor, "Select pattern 1");
    REQUIRE (pattern);
    CHECK (editor.getComponentAt (pattern->getBounds().getCentre()) == pattern);
    auto* melodic = chooserButton (editor, "Melodic");
    REQUIRE (melodic);
    CHECK (toggle->getRight() == melodic->getX());
    melodic->onClick();
    CHECK (melodic->getToggleState());
    CHECK (editor.getComponentAt (melodic->getBounds().getCentre()) == melodic);
    melodic->onClick();
    CHECK (melodic->getToggleState());
    CHECK (editor.keyPressed (juce::KeyPress ('1')));
    CHECK (gridButton->getToggleState());
    CHECK_FALSE (moduleView->isVisible());
    CHECK (editor.keyPressed (juce::KeyPress ('3')));
    CHECK (melodic->getToggleState());
    CHECK (editor.keyPressed (juce::KeyPress ('2')));
    CHECK_FALSE (melodic->getToggleState());
    CHECK (moduleView->isVisible());
    CHECK (toggle->getToggleState());
    CHECK (editor.getComponentAt (toggle->getBounds().getCentre()) == toggle);
    juce::Viewport* viewport = nullptr;
    for (auto* child : moduleView->getChildren())
        if (auto* rack = dynamic_cast<juce::Viewport*> (child)) viewport = rack;
    REQUIRE (viewport != nullptr);
    CHECK (viewport->getX() == moduleView->getWidth() - viewport->getRight());
    const auto headerCentre = editor.getLocalPoint (input, input->getLocalBounds().getCentre());
    CHECK (moduleView->isParentOf (editor.getComponentAt (headerCentre)));
    auto* bank = viewport->getViewedComponent();
    REQUIRE (bank != nullptr);
    for (int i = 0; i < 16; ++i)
        CHECK (bank->getChildComponent (i)->isVisible() == (i == 0 || i == 15));
    auto* fader = dynamic_cast<SoundDial*> (bank->getChildComponent (15)->getChildComponent (1));
    REQUIRE (fader != nullptr);
    auto* rackUndo = chooserButton (*moduleView, "Undo");
    auto* rackRedo = chooserButton (*moduleView, "Redo");
    REQUIRE ((rackUndo && rackRedo));
    CHECK (rackUndo->isVisible());
    CHECK (moduleView->getComponentAt (rackUndo->getBounds().getCentre()) == rackUndo);
    CHECK (moduleView->getComponentAt (rackRedo->getBounds().getCentre()) == rackRedo);
    fader->setValue (25, juce::sendNotificationSync);
    const auto centre = fader->getLocalBounds().toFloat().getCentre();
    fader->mouseDoubleClick (gridEvent (*fader, centre, centre, juce::ModifierKeys::leftButtonModifier, false, 2));
    CHECK (editor.controller.state.playback.channels[15].sound.level == 80);
    rackUndo->onClick();
    CHECK (editor.controller.state.playback.channels[15].sound.level == 25);
    rackRedo->onClick();
    CHECK (editor.controller.state.playback.channels[15].sound.level == 80);
    rackUndo->onClick();
    CHECK (editor.controller.state.playback.channels[0].sound.level == 80);
    auto* pan = dynamic_cast<SoundDial*> (bank->getChildComponent (15)->getChildComponent (2));
    REQUIRE (pan != nullptr);
    pan->setValue (-40, juce::sendNotificationSync);
    CHECK (editor.controller.state.playback.channels[15].sound.balance == -40);
    CHECK (editor.controller.state.playback.channels[0].sound.balance == 0);

    for (int track = 2; track <= 7; ++track)
        editor.controller.command ("channel_sound", { track, 0, track % 4 }, "Add module");
    moduleView->sync();
    REQUIRE (bank->getWidth() == viewport->getViewArea().getWidth());
    CHECK_FALSE (viewport->getHorizontalScrollBar().isVisible());
    auto* last = bank->getChildComponent (15);
    CHECK (last->getRight() == viewport->getViewArea().getWidth());
    auto* module = dynamic_cast<SoundPanel*> (last->getChildComponent (0));
    REQUIRE (module != nullptr);
    REQUIRE (module->isVisible());
    CHECK (fader->isVisible());
    CHECK (pan->isVisible());
    CHECK (pan->getY() == fader->getY());
    CHECK (pan->getRight() <= fader->getX());
    for (size_t i = 0; i < module->dials.size(); ++i)
        CHECK (module->dials[i].getName() == panel.dials[i].getName());
    CHECK (chooserButton (*moduleView, "Done") == nullptr);
    CHECK (chooserButton (*moduleView, "Melodic synth") == nullptr);
    auto& sampleDial = module->dials[0];
    auto* previousSample = chooserButton (sampleDial, "Previous sample");
    auto* nextSample = chooserButton (sampleDial, "Next sample");
    REQUIRE (previousSample != nullptr);
    REQUIRE (nextSample != nullptr);
    CHECK_FALSE (previousSample->isEnabled());
    nextSample->onClick();
    CHECK (editor.controller.state.playback.channels[15].sound.current().sampleIndex == 1);
    CHECK (previousSample->isEnabled());
    previousSample->onClick();
    CHECK (editor.controller.state.playback.channels[15].sound.current().sampleIndex == 0);
    const auto sampleCentre = sampleDial.getLocalBounds().toFloat().getCentre();
    const auto dragUp = sampleCentre.translated (0, -40);
    sampleDial.mouseDown (gridEvent (sampleDial, sampleCentre, sampleCentre, juce::ModifierKeys::leftButtonModifier));
    sampleDial.mouseDrag (gridEvent (sampleDial, dragUp, sampleCentre, juce::ModifierKeys::leftButtonModifier, true));
    sampleDial.mouseUp (gridEvent (sampleDial, dragUp, sampleCentre, 0, true));
    CHECK (editor.controller.state.playback.channels[15].sound.current().sampleIndex > 0);
    editor.controller.undo();
    CHECK (editor.controller.state.playback.channels[15].sound.current().sampleIndex == 0);
    CHECK (sampleDial.getWantsKeyboardFocus());
    CHECK (sampleDial.keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
    CHECK (editor.controller.state.playback.channels[15].sound.current().sampleIndex == 1);
    CHECK (sampleDial.keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    CHECK (editor.controller.state.playback.channels[15].sound.current().sampleIndex == 0);
    module->dials[0].setValue (2, juce::sendNotificationSync);
    CHECK (module->moduleSelector.getButtonText() == "Hat");
    module->selectModule (1);
    CHECK (module->moduleSelector.getButtonText() == "Snare");
    CHECK (juce::roundToInt (module->dials[0].getValue()) == 0);
    module->selectModule (2);
    CHECK (juce::roundToInt (module->dials[0].getValue()) == 2);
    CHECK (editor.controller.state.playback.channels[0].sound.current().sampleIndex == 3);
    auto* mute = dynamic_cast<GestureButton*> (chooserButton (*last, "Mute module track 16"));
    auto* solo = dynamic_cast<GestureButton*> (chooserButton (*last, "Solo module track 16"));
    auto* firstSolo = chooserButton (*bank, "Solo module track 1");
    REQUIRE (mute != nullptr);
    REQUIRE (solo != nullptr);
    REQUIRE (firstSolo != nullptr);
    CHECK (solo->getRight() <= module->getX());
    CHECK (mute->findColour (juce::TextButton::buttonOnColourId) == pan->accent);
    CHECK (solo->findColour (juce::TextButton::buttonOnColourId) == pan->accent);
    CHECK (solo->getY() == mute->getY());
    CHECK (mute->getRight() <= solo->getX());
    CHECK (last->getLocalBounds().contains (solo->getBounds()));
    const auto press = mute->getLocalBounds().toFloat().getCentre();
    const auto across = press.translated (0, -static_cast<float> (last->getHeight()));
    mute->mouseDown (gridEvent (*mute, press, press, juce::ModifierKeys::leftButtonModifier));
    mute->mouseDrag (gridEvent (*mute, across, press, juce::ModifierKeys::leftButtonModifier, true));
    CHECK (editor.controller.state.playback.sourceChannelMutes[0][15]);
    CHECK (editor.controller.state.playback.sourceChannelMutes[0][6]);
    CHECK_FALSE (editor.controller.state.playback.sourceChannelMutes[0][5]);
    mute->mouseUp (gridEvent (*mute, across, press, 0, true));
    editor.controller.undo();
    CHECK_FALSE (editor.controller.state.playback.sourceChannelMutes[0][15]);
    CHECK_FALSE (editor.controller.state.playback.sourceChannelMutes[0][6]);
    for (const bool enabled : { true, false })
    {
        solo->mouseDown (gridEvent (*solo, press, press, juce::ModifierKeys::leftButtonModifier));
        solo->mouseDrag (gridEvent (*solo, across, press, juce::ModifierKeys::leftButtonModifier, true));
        solo->mouseUp (gridEvent (*solo, across, press, 0, true));
        CHECK (editor.controller.soloedChannels()[15] == enabled);
        CHECK (editor.controller.soloedChannels()[6] == enabled);
        CHECK_FALSE (editor.controller.soloedChannels()[5]);
    }
    mute->onClick();
    CHECK (mute->getToggleState());
    CHECK (editor.controller.state.playback.sourceChannelMutes[0][15]);
    firstSolo->onClick();
    CHECK (firstSolo->getToggleState());
    CHECK_FALSE (solo->getToggleState());
    CHECK (mute->getToggleState());
    capture ("modules");
    editor.layout.touchTracks = true;
    editor.sync();
    moduleView->resized();
    REQUIRE (bank->getWidth() == viewport->getViewArea().getWidth());
    CHECK (last->getRight() == viewport->getViewArea().getWidth());
    CHECK_FALSE (viewport->getHorizontalScrollBar().isVisible());
    REQUIRE (module->dials[0].getWidth() >= Layout::touchTarget);
    CHECK (module->moduleSelector.getHeight() >= Layout::touchTarget);
    CHECK (mute->getHeight() >= Layout::touchTarget);
    CHECK (solo->getWidth() >= Layout::touchTarget);
    const auto checkPopupColours = [&]
    {
        const auto accent = Palette::channel (15, editor.controller.drumColors);
        CHECK (popupAccent (&module->moduleSelector) == accent);
        CHECK (popupAccent (&module->delaySync) == accent);
        CHECK (module->filterEG.getName() == "Env");
        CHECK (popupAccent (&module->filterEG) == accent);
        for (auto& dial : module->dials)
            if (dial.chooseType)
            {
                CHECK (popupAccent (&dial) == accent);
                const auto menuOptions = dial.effectMenuOptions();
                CHECK (menuOptions.getParentComponent() == &editor);
                CHECK (menuOptions.getTargetComponent() == &dial);
                CHECK (menuOptions.getMaximumNumColumns() == 1);
            }
    };
    checkPopupColours();
    capture ("ipad-rack");
    auto* synthRow = bank->getChildComponent (16);
    REQUIRE (synthRow->isVisible());
    SoundPanel* synthPanel = nullptr;
    for (auto* child : synthRow->getChildren())
        if (auto* candidate = dynamic_cast<SoundPanel*> (child)) synthPanel = candidate;
    REQUIRE (synthPanel);
    CHECK_FALSE (synthPanel->moduleSelector.getProperties().contains ("dropdown"));
    CHECK (synthPanel->dials[0].getName() == "Tone");
    CHECK (synthPanel->dials[1].getName() == "Motion");
    for (size_t i = 0; i < 3; ++i)
        CHECK (synthPanel->dials[i].getBounds().getCentreX() == module->dials[i].getBounds().getCentreX());
    CHECK (synthRow->getY() == last->getBottom());
    CHECK (synthRow->getBottom() == bank->getHeight());
    CHECK (last->getY() == 7 * last->getHeight());
    editor.layout.reverseTracks = true;
    editor.sync();
    CHECK (last->getY() == last->getHeight());
    CHECK (synthRow->getY() == 0);
    auto* preview = dynamic_cast<TrackTriggerButton*> (chooserButton (*last, "Play module track 16"));
    REQUIRE (preview != nullptr);
    CHECK (last->getComponentAt (1, 1) == preview);
    CHECK (last->getComponentAt (mute->getX() - 1, last->getHeight() - 1) == preview);
    CHECK (last->getComponentAt (mute->getBounds().getCentre()) == mute);
    int played = -1;
    auto trigger = grid->trackTriggered;
    grid->trackTriggered = [&] (int track) { played = track; };
    preview->mouseDown (gridEvent (*preview, { 4, 4 }, { 4, 4 }, juce::ModifierKeys::leftButtonModifier));
    CHECK (played == 15);
    preview->mouseUp (gridEvent (*preview, { 4, 4 }, { 4, 4 }, 0));
    grid->trackTriggered = trigger;
    CHECK (bank->getChildComponent (0)->getBottom() == bank->getHeight());
    editor.layout.reverseTracks = false;
    editor.sync();
    CHECK (last->getWidth() == viewport->getViewArea().getWidth());
    int right = module->moduleSelector.getRight();
    for (const auto& dial : module->dials)
    {
        CHECK (dial.getX() >= right);
        CHECK (dial.getWidth() >= Layout::touchTarget);
        CHECK (dial.getHeight() >= Layout::touchTarget);
        CHECK (dial.getY() == module->dials.front().getY());
        right = dial.getRight();
    }
    CHECK (module->getRight() <= pan->getX());
    CHECK (module->dials.size() == 7);
    CHECK (module->dials[3].getName() == "Filter");
    auto& amount = module->dials[6];
    REQUIRE (amount.effectNames().size() == 4);
    amount.chooseType (3);
    CHECK (editor.controller.state.playback.channels[15].sound.feedbackMode == 3);
    REQUIRE (module->filterEG.chooseType);
    module->filterEG.setValue (-37, juce::sendNotificationSync);
    module->filterEG.chooseType (3);
    CHECK (editor.controller.state.playback.channels[15].sound.filterTimeIndex == 3);
    CHECK (editor.controller.state.playback.channels[15].sound.current().filterEnvelope == -37);
    module->filterEG.chooseType (2);
    CHECK (editor.controller.state.playback.channels[15].sound.filterTimeIndex == 2);
    module->delaySync.chooseType (5);
    CHECK (editor.controller.state.playback.channels[15].sound.sync == 5);
    juce::MouseWheelDetails scroll {};
    scroll.isSmooth = true;
    scroll.deltaY = -0.01f;
    const auto wheelEvent = gridEvent (amount, {}, {}, 0);
    amount.mouseWheelMove (wheelEvent, scroll);
    CHECK (editor.controller.state.playback.channels[15].sound.echo == 1);
    scroll.deltaY *= 4;
    amount.mouseWheelMove (wheelEvent, scroll);
    const auto fastAmount = editor.controller.state.playback.channels[15].sound.echo;
    CHECK (fastAmount > 5);
    scroll.isInertial = true;
    amount.mouseWheelMove (wheelEvent, scroll);
    CHECK (editor.controller.state.playback.channels[15].sound.echo == fastAmount);
    editor.controller.finishWheelEdit();
    editor.controller.undo();
    CHECK (editor.controller.state.playback.channels[15].sound.echo == 0);
    juce::MouseWheelDetails fine {};
    fine.deltaX = -0.15f;
    amount.mouseWheelMove (gridEvent (amount, {}, {}, juce::ModifierKeys::shiftModifier), fine);
    const auto& preciseSound = editor.controller.state.playback.channels[15].sound;
    CHECK (preciseSound.precise (TrackSound::delay, preciseSound.echo) == Catch::Approx (0.1));
    CHECK (amount.displayValue() == "0.1%");
    editor.controller.finishWheelEdit();
    editor.controller.undo();
    CHECK (pan->getRight() <= fader->getX());
    CHECK (fader->getSliderStyle() == juce::Slider::RotaryVerticalDrag);
    CHECK (solo->getRight() <= module->getX());
    CHECK (mute->getRight() <= solo->getX());
    CHECK (mute->getToggleState());
    checkPopupColours();
    capture ("horizontal-modules");
    auto* selectControls = dynamic_cast<GestureButton*> (chooserButton (*moduleView, "Select module controls"));
    REQUIRE (selectControls != nullptr);
    REQUIRE (selectControls);
    CHECK (editor.getComponentAt (editor.getLocalPoint (selectControls, selectControls->getLocalBounds().getCentre())) == selectControls);
    auto* firstPanel = dynamic_cast<SoundPanel*> (bank->getChildComponent (0)->getChildComponent (0));
    REQUIRE (firstPanel != nullptr);
    auto& driver = firstPanel->dials[4];
    auto& other = module->dials[4];
    auto centreInBank = [bank] (SoundDial& dial) { return bank->getLocalPoint (&dial, dial.getLocalBounds().getCentre()).toFloat(); };
    const auto selectGesture = [&] (SoundDial& from, SoundDial& to, int clicks = 1)
    {
        const auto start = centreInBank (from);
        const auto end = centreInBank (to);
        auto* layer = bank->getComponentAt (start.toInt());
        REQUIRE (layer != nullptr);
        REQUIRE (layer != &from);
        const int left = juce::ModifierKeys::leftButtonModifier;
        layer->mouseDown (gridEvent (*layer, start, start, left, false, clicks));
        if (start != end)
            layer->mouseDrag (gridEvent (*layer, end, start, left, true));
        layer->mouseUp (gridEvent (*layer, end, start, 0, start != end, clicks));
    };
    selectControls->onClick();
    selectGesture (driver, other);
    selectGesture (other, other);
    selectGesture (*pan, *pan);
    selectGesture (module->dials[1], module->dials[1]);
    selectControls->onClick();
    CHECK (bank->getComponentAt (centreInBank (driver).toInt()) == &driver);
    auto* deselect = chooserButton (*moduleView, "Deselect module controls");
    REQUIRE (deselect != nullptr);
    REQUIRE (deselect->isVisible());
    const auto releaseInRack = [&] (juce::Component& target, bool dragged = false)
    {
        const juce::Point<float> start { 5, 5 };
        moduleView->mouseUp (gridEvent (target, dragged ? start.translated (0, 40) : start, start, 0, dragged).getEventRelativeTo (moduleView));
    };
    releaseInRack (driver);
    releaseInRack (*bank, true);
    releaseInRack (viewport->getVerticalScrollBar());
    REQUIRE (deselect->isVisible());
    capture ("module-selection");
    driver.onDragStart();
    driver.setValue (90, juce::sendNotificationSync);
    CHECK (juce::roundToInt (pan->getValue()) == 100);
    driver.setValue (25, juce::sendNotificationSync);
    CHECK (juce::roundToInt (pan->getValue()) == 10);
    CHECK (juce::roundToInt (module->dials[1].getValue()) == 12);
    CHECK (juce::roundToInt (other.getValue()) == 0);
    CHECK (editor.controller.state.playback.channels[1].sound.current().saturation == 25);
    CHECK (editor.controller.state.playback.channels[1].sound.room == 0);
    driver.onDragEnd();
    editor.controller.undo();
    CHECK (juce::roundToInt (driver.getValue()) == 0);
    CHECK (juce::roundToInt (pan->getValue()) == -40);
    CHECK (juce::roundToInt (module->dials[1].getValue()) == 0);
    CHECK (editor.controller.state.playback.channels[1].sound.current().saturation == 0);
    CHECK (moduleView->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    REQUIRE (moduleView->isVisible());
    CHECK_FALSE (deselect->isVisible());
    for (auto* outside : { bank, static_cast<juce::Component*> (&other), static_cast<juce::Component*> (moduleView) })
    {
        selectControls->onClick();
        selectGesture (driver, other);
        selectGesture (other, other);
        selectControls->onClick();
        REQUIRE (deselect->isVisible());
        releaseInRack (*outside);
        CHECK_FALSE (deselect->isVisible());
    }
    selectControls->onClick();
    selectGesture (driver, other);
    deselect->onClick();
    CHECK_FALSE (selectControls->getToggleState());
    CHECK_FALSE (deselect->isVisible());

    editor.controller.command ("channel_sound", { 8, 0, 0 }, "Add ninth module");
    moduleView->sync();
    CHECK (viewport->getVerticalScrollBar().isVisible());
    CHECK_FALSE (viewport->getHorizontalScrollBar().isVisible());
    viewport->setViewPosition (0, bank->getHeight());
    CHECK (viewport->getViewArea().contains (last->getBounds()));
    CHECK (juce::roundToInt (fader->getValue()) == 25);
    viewport->setViewPosition (0, 0);
    const auto pressSelect = gridEvent (*selectControls, { 10, 10 }, { 10, 10 }, juce::ModifierKeys::leftButtonModifier);
    selectControls->mouseDown (pressSelect);
    selectGesture (driver, driver);
    selectGesture (driver, driver, 2);
    selectControls->mouseUp (pressSelect);
    CHECK_FALSE (selectControls->getToggleState());
    const auto driveBefore = editor.controller.state.playback.melodic.patch.values[MelodicPatch::drive];
    driver.setValue (35, juce::sendNotificationSync);
    CHECK (editor.controller.state.playback.melodic.patch.values[MelodicPatch::drive] == std::min (100, driveBefore + 35));
    CHECK (juce::roundToInt (other.getValue()) == 35);
    CHECK (juce::roundToInt (module->dials[5].getValue()) == 0);
    driver.chooseType (1);
    CHECK (editor.controller.state.playback.channels[15].sound.driveMode == 1);
    CHECK (moduleView->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK (viewport->getVerticalScrollBar().isVisible());
    editor.layout.touchTracks = false;
    editor.sync();
    mute->onClick();
    CHECK_FALSE (mute->getToggleState());
    CHECK (firstSolo->getToggleState());
    CHECK (editor.controller.state.playback.sourceChannelMutes[0][15]);
    firstSolo->onClick();
    CHECK_FALSE (editor.controller.state.playback.sourceChannelMutes[0][15]);
    solo->onClick();
    CHECK (solo->getToggleState());
    CHECK (editor.controller.state.playback.sourceChannelMutes[0][0]);
    solo->onClick();
    CHECK_FALSE (editor.controller.state.playback.sourceChannelMutes[0][0]);

    const auto saved = editor.controller.state.playback.sourceChannelMutes;
    grid->setMuteMode (true);
    mute->onClick();
    firstSolo->onClick();
    CHECK (grid->moduleMix().muted[15]);
    CHECK (grid->moduleMix().solo[0]);
    CHECK (editor.controller.state.playback.sourceChannelMutes == saved);
    grid->setMuteMode (false);
    CHECK_FALSE (mute->getToggleState());
    CHECK_FALSE (firstSolo->getToggleState());
    CHECK (editor.controller.state.playback.channels[15].sound.balance == -40);
    CHECK (editor.controller.state.playback.channels[15].sound.level == 25);
}


TEST_CASE ("All Tracks presets restore MIDI outputs even for identical pitches and retain patches", "[native-ui][sound][scale]")
{
    PluginProcessor processor;
    EditorController controller (processor);
    controller.command ("channel_sound", { 1, TrackSound::module, 1 }, "Assign snare");
    controller.command ("channel_sound", { 1, TrackSound::tune, -5 }, "Tune snare");
    controller.command ("channel_sound", { 2, TrackSound::module, 2 }, "Assign hat");
    controller.command ("channel_cc", { 3, 1, 71, 5 }, "Assign CC");
    auto mapping = captureScale (controller.state.playback.channels);
    ++mapping[0].note;
    controller.command ("scale_mapping", scaleTracksToJson (mapping), "Transpose");
    REQUIRE (controller.state.playback.channels[0].sound.enabled);
    controller.command ("scale_preset", scaleTracksToJson (mapping), "Apply scale");
    const auto& tracks = controller.state.playback.channels;
    CHECK_FALSE (tracks[0].sound.enabled);
    CHECK_FALSE (tracks[1].sound.enabled);
    CHECK (tracks[0].sound.current().semitones == -5);
    CHECK (captureScale (tracks) == mapping);
    controller.undo();
    CHECK (tracks[0].sound.enabled);
    CHECK (tracks[1].sound.enabled);
    mapping[1].controller = true;
    controller.command ("scale_preset", scaleTracksToJson (mapping), "Load CC scale");
    CHECK_FALSE (tracks[1].sound.enabled);
    CHECK (tracks[1].controller);
}

TEST_CASE ("Melodic factory presets are installed once and remain editable", "[melodic]")
{
    juce::TemporaryFile temp;
    const auto local = temp.getFile();
    const juce::ScopeGuard cleanup ([&] { local.deleteRecursively(); });
    const auto bank = local.getChildFile ("Factory");
    REQUIRE (MelodicPreset::installFactory (local).wasOk());
    const auto files = MelodicPreset::files (bank);
    REQUIRE (files.size() == 25);
    MelodicPreset preset;
    for (const auto& file : files)
    {
        INFO (file.getFileName().toStdString());
        REQUIRE (preset.read (file).wasOk());
        CHECK (preset.name == file.getFileNameWithoutExtension());
    }
    preset.description = "My own edit";
    REQUIRE (preset.write (files.getLast(), true).wasOk());
    REQUIRE (MelodicPreset::removeFromFactory (local, files[0]).wasOk());
    const auto removed = local.getChildFile ("Removed").getChildFile (files[0].getFileName());
    REQUIRE (removed.existsAsFile());
    CHECK_FALSE (MelodicPreset::removeFromFactory (local, removed).wasOk());
    REQUIRE (files[1].deleteFile());
    REQUIRE (MelodicPreset::installFactory (local).wasOk());
    CHECK (MelodicPreset::files (bank).size() == 23);
    REQUIRE (preset.read (files.getLast()).wasOk());
    CHECK (preset.description == "My own edit");
}

TEST_CASE ("Melodic presets keep metadata and reject duplicate or malformed files", "[melodic]")
{
    juce::TemporaryFile temp (".kshmelodic");
    const auto file = temp.getFile();
    MelodicPreset sound { {}, "Night", "KSH", "A soft pad", "2026-12-01", "2026-12-14" };
    sound.patch.filterTimeIndex = 1;
    sound.patch.set (MelodicPatch::glide, 22.5);
    sound.patch.set (MelodicPatch::portamento, MelodicPatch::always);
    sound.patch.set (MelodicPatch::voiceMode, MelodicPatch::legato);
    sound.patch.values[MelodicPatch::focus] = 94;
    sound.patch.values[MelodicPatch::attackSlope] = -81;
    sound.patch.values[MelodicPatch::decaySlope] = 43;
    sound.patch.values[MelodicPatch::releaseSlope] = -39;
    sound.patch.values[MelodicPatch::driveType] = 2;
    sound.patch.values[MelodicPatch::reverbType] = 1;
    sound.patch.values[MelodicPatch::filterResonance] = 4;
    sound.patch.values[MelodicPatch::division] = 5;
    const auto written = sound.write (file, false);
    INFO (written.getErrorMessage().toStdString());
    REQUIRE (written.wasOk());
    REQUIRE_FALSE (sound.write (file, false).wasOk());
    MelodicPreset loaded;
    REQUIRE (loaded.read (file).wasOk());
    CHECK (loaded.patch == sound.patch);
    CHECK (loaded.author == sound.author);
    CHECK (loaded.description == sound.description);
    CHECK (loaded.created == sound.created);
    sound.patch.values[MelodicPatch::focus] = 13;
    REQUIRE (sound.write (file, true).wasOk());
    REQUIRE (loaded.read (file).wasOk());
    CHECK (loaded.patch == sound.patch);
    REQUIRE (file.replaceWithText ("{}"));
    CHECK (loaded.read (file).failed());
    CHECK (loaded.patch == sound.patch);
}

TEST_CASE ("Melodic spectrum edits both axes as one undoable gesture", "[melodic][native-ui]")
{
    const bool phone = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    if (phone) editor.setCompactViewport (true, 814, 390, true);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.setVisible (true);
    MelodicView* view = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* synth = dynamic_cast<MelodicView*> (child)) view = synth;
    REQUIRE (view);
    view->open();
    auto* button = chooserButton (*view, "Melodic");
    REQUIRE (button);
    button->onClick();
    CHECK_FALSE (editor.controller.state.playback.melodic.enabled);
    button->onClick();
    CHECK (chooserButton (*view, "Done") == nullptr);
    SoundDial* filterEnv = nullptr;
    for (auto* child : view->getChildren())
        if (child->getTitle() == "Filter Env") filterEnv = dynamic_cast<SoundDial*> (child);
    REQUIRE (filterEnv);
    REQUIRE (filterEnv->chooseType);
    const auto centre = filterEnv->getLocalBounds().toFloat().getCentre();
    filterEnv->mouseDown (gridEvent (*filterEnv, centre, centre, juce::ModifierKeys::leftButtonModifier));
    ControlPreview* filterPreview = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* candidate = dynamic_cast<ControlPreview*> (child)) filterPreview = candidate;
    REQUIRE (filterPreview);
    CHECK (filterPreview->isVisible());
    CHECK (filterPreview->getBottom() <= editor.getLocalArea (filterEnv, filterEnv->getLocalBounds()).getY());
    CHECK (filterPreview->createComponentSnapshot (filterPreview->getLocalBounds()).isValid());
    filterEnv->mouseUp (gridEvent (*filterEnv, centre, centre, 0));
    const auto filterBounds = filterPreview->getBounds();
    for (auto* child : view->getChildren())
        if (auto* dial = dynamic_cast<SoundDial*> (child); dial && (dial->getTitle() == "Filter" || dial->getTitle() == "Filter Res"))
        {
            dial->preview();
            CHECK (filterPreview->isVisible());
            CHECK (filterPreview->getBounds() == filterBounds);
        }
    filterEnv->chooseType (1);
    CHECK (editor.controller.state.playback.melodic.patch.values[MelodicPatch::filterEnv] == 0);
    CHECK (editor.controller.state.playback.melodic.patch.filterTimeIndex == 1);
    editor.controller.undo();
    const auto before = editor.controller.state.playback.melodic;
    CHECK (before.patch.filterTimeIndex == 2);
    REQUIRE (before.enabled);
    CHECK (view->getY() == (phone ? editor.layout.compactHeaderBottom() : Layout::headerHeight));
    const auto xy = view->spectrumBounds();
    CHECK (xy.getHeight() == Catch::Approx (xy.getWidth()));
    std::vector<SoundDial*> timbre;
    for (auto* child : view->getChildren())
        if (auto* dial = dynamic_cast<SoundDial*> (child); dial && dial->getBounds().getCentreX() < xy.getRight())
            timbre.push_back (dial);
    REQUIRE (timbre.size() == 3);
    CHECK (timbre[0]->getTitle() == "Material");
    CHECK (timbre[1]->getTitle() == "Tone");
    CHECK (timbre[2]->getTitle() == "Motion");
    for (auto* dial : timbre)
    {
        CHECK_FALSE (dial->chooseType);
        CHECK (dial->getWidth() >= 42);
        CHECK (dial->getHeight() >= 42);
    }
    const auto waveform = view->waveformBounds();
    const auto env = view->envelopeBounds();
    REQUIRE_FALSE (waveform.isEmpty());
    CHECK (env.contains (waveform.toFloat()));
    CHECK (waveform.getX() > env.getCentreX());
    CHECK (waveform.getBottom() <= env.getCentreY() + 1);
    CHECK (view->getComponentAt (waveform.getCentre()) == view);
    SoundDial* level = nullptr;
    for (auto* child : view->getChildren())
        if (child->getTitle() == "Level") level = dynamic_cast<SoundDial*> (child);
    REQUIRE (level);
    if (!phone)
    {
        CHECK (xy.getY() == Catch::Approx (env.getY()));
        CHECK (env.getY() - button->getBottom() >= 36);
        CHECK (view->getHeight() - level->getBottom() >= 36);
        // Keep changing Level faster than the old debounce interval.
        const auto brightness = [&]
        {
            const auto image = view->createComponentSnapshot (waveform);
            int total = 0;
            for (int y = 0; y < image.getHeight(); ++y)
                for (int x = 0; x < image.getWidth(); ++x)
                    total += image.getPixelAt (x, y).getBlue();
            return total;
        };
        auto previous = brightness();
        int changes = 0;
        level->onDragStart();
        for (int i = 0; i < 150 && changes < 3; ++i)
        {
            level->setValue (20 + (i * 7) % 81, juce::sendNotificationSync);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (12);
            const auto current = brightness();
            if (current != previous) ++changes;
            previous = current;
        }
        CHECK (changes >= 3);
        level->onDragEnd();
        editor.controller.undo();
        CHECK (editor.controller.state.playback.melodic == before);
    }
    const auto start = xy.getRelativePoint (0.25f, 0.25f);
    const auto end = xy.getRelativePoint (0.85f, 0.75f);
    view->mouseDown (gridEvent (*view, start, start, juce::ModifierKeys::leftButtonModifier));
    view->mouseDrag (gridEvent (*view, end, start, juce::ModifierKeys::leftButtonModifier, true));
    view->mouseUp (gridEvent (*view, end, start, 0, true));
    const auto after = editor.controller.state.playback.melodic;
    CHECK (after.patch.values[0] != before.patch.values[0]);
    CHECK (after.patch.values[1] != before.patch.values[1]);
    editor.controller.undo();
    CHECK (editor.controller.state.playback.melodic == before);
    const auto box = view->envelopeBounds();
    CHECK (box.getHeight() >= xy.getHeight() * 0.5f);
    const auto plot = box.reduced (21, 14);
    const auto transientWidth = [] (MelodicPatch::Control stage, int value)
    {
        const float t = static_cast<float> (value) / static_cast<float> (100 + value);
        return stage == MelodicPatch::attack ? 0.66f * t : 0.05f + 0.56f * t;
    };
    const auto& initial = before.patch.values;
    const float attackX = transientWidth (MelodicPatch::attack, initial[MelodicPatch::attack]);
    const float decayX = attackX + transientWidth (MelodicPatch::decay, initial[MelodicPatch::decay]);
    const float sustainY = 1 - std::sqrt (0.01f * static_cast<float> (initial[MelodicPatch::sustain]));
    const float releaseStart = decayX + 0.24f;
    const float releaseX = releaseStart + 0.02f + 0.0023f * static_cast<float> (initial[MelodicPatch::release]);
    const auto drag = [&] (juce::Point<float> from, juce::Point<float> delta)
    {
        view->mouseDown (gridEvent (*view, from, from, juce::ModifierKeys::leftButtonModifier));
        view->mouseDrag (gridEvent (*view, from + delta, from, juce::ModifierKeys::leftButtonModifier, true));
        view->mouseUp (gridEvent (*view, from + delta, from, 0, true));
    };
    const auto& patch = editor.controller.state.playback.melodic.patch;
    for (const auto stage : { MelodicPatch::attack, MelodicPatch::decay })
    {
        const auto dragOrigin = stage == MelodicPatch::attack ? plot.getRelativePoint (attackX, 0.0f) : plot.getRelativePoint (decayX, sustainY);
        const float step = transientWidth (stage, initial[stage] + 1) - transientWidth (stage, initial[stage]);
        CHECK (step > 0.0023f);
        drag (dragOrigin, { step * plot.getWidth(), 0 });
        CHECK (patch.values[stage] == initial[stage] + 1);
        CHECK (patch.values[MelodicPatch::sustain] == initial[MelodicPatch::sustain]);
        editor.controller.undo();
    }
    drag (plot.getRelativePoint (attackX, 0.0f), { -plot.getWidth(), 0 });
    REQUIRE (patch.values[MelodicPatch::attack] == 0);
    drag (plot.getRelativePoint (0.0f, 0.5f), { 0, -15 });
    CHECK (patch.values[MelodicPatch::attackSlope] == initial[MelodicPatch::attackSlope]);
    drag (plot.getTopLeft(), { plot.getWidth() * transientWidth (MelodicPatch::attack, 1), 0 });
    CHECK (patch.values[MelodicPatch::attack] == 1);
    editor.controller.undo();
    editor.controller.undo();
    CHECK (patch == before.patch);
    drag (plot.getRelativePoint (attackX, 0.0f), { 19, 0 });
    CHECK (patch.values[MelodicPatch::attack] > before.patch.values[MelodicPatch::attack]);
    CHECK (patch.values[MelodicPatch::decay] == before.patch.values[MelodicPatch::decay]);
    editor.controller.undo();
    drag (plot.getRelativePoint (releaseX, 1.0f), { 18, -10 });
    CHECK (patch.values[MelodicPatch::release] > before.patch.values[MelodicPatch::release]);
    CHECK (patch.values[MelodicPatch::sustain] == before.patch.values[MelodicPatch::sustain]);
    editor.controller.undo();
    drag (plot.getRelativePoint ((decayX + releaseStart) / 2, sustainY), { 15, -10 });
    CHECK (patch.values[MelodicPatch::sustain] > before.patch.values[MelodicPatch::sustain]);
    CHECK (patch.values[MelodicPatch::release] == before.patch.values[MelodicPatch::release]);
    editor.controller.undo();
    drag (plot.getRelativePoint (decayX, sustainY), { 15, -14 });
    CHECK (patch.values[MelodicPatch::decay] > before.patch.values[MelodicPatch::decay]);
    CHECK (patch.values[MelodicPatch::sustain] > before.patch.values[MelodicPatch::sustain]);
    editor.controller.undo();
    CHECK (patch == before.patch);
    for (auto [slope, x, y] : { std::tuple { MelodicPatch::attackSlope, attackX / 2, 0.5f },
                                std::tuple { MelodicPatch::decaySlope, (attackX + decayX) / 2, sustainY / 2 },
                                std::tuple { MelodicPatch::releaseSlope, (releaseStart + releaseX) / 2, (1 + sustainY) / 2 } })
    {
        const auto point = plot.getRelativePoint (x, y);
        juce::MouseWheelDetails wheel {};
        wheel.deltaY = -1;
        view->mouseWheelMove (gridEvent (*view, point, point, 0), wheel);
        CHECK (patch.values[slope] == 6);
        view->mouseWheelMove (gridEvent (*view, point, point, juce::ModifierKeys::shiftModifier), wheel);
        CHECK (patch.values[slope] == 7);
        wheel.isInertial = true;
        view->mouseWheelMove (gridEvent (*view, point, point, 0), wheel);
        CHECK (patch.values[slope] == 7);
        editor.controller.finishWheelEdit();
        editor.controller.undo();
        CHECK (patch == before.patch);
        drag (point, { 0, -15 });
        CHECK (patch.values[slope] > 0);
        editor.controller.undo();
        CHECK (patch == before.patch);
    }
    const auto values = view->envelopeValueBounds();
    CHECK (values.getHeight() >= 42);
    constexpr std::array stages { MelodicPatch::attack, MelodicPatch::decay, MelodicPatch::sustain, MelodicPatch::release };
    for (size_t i = 0; i < stages.size(); ++i)
    {
        auto* stage = dynamic_cast<SoundDial*> (view->getComponentAt (values.getRelativePoint ((static_cast<float> (i) + 0.5f) / 4, 0.5f).toInt()));
        REQUIRE (stage);
        CHECK (stage->getHeight() >= 42);
        const auto key = stages[i];
        const int stageStart = before.patch.values[key];
        const auto scroll = [&] (int points, bool fine = false, bool inertia = false)
        {
            juce::MouseWheelDetails wheel {};
            wheel.isSmooth = true;
            wheel.isInertial = inertia;
            wheel.deltaY = static_cast<float> (points) / -512.0f;
            stage->mouseWheelMove (gridEvent (*stage, {}, {}, fine ? juce::ModifierKeys::shiftModifier : 0), wheel);
        };
        for (int n = 0; n < 32; ++n) scroll (1);
        CHECK (patch.values[key] == stageStart + 5);
        scroll (-32);
        CHECK (patch.values[key] == stageStart);
        scroll (16, true);
        scroll (32, false, true);
        CHECK (patch.values[key] == stageStart + 1);
        editor.controller.finishWheelEdit();
        editor.controller.undo();
        CHECK (patch == before.patch);
        stage->onDragStart();
        stage->setValue (before.patch.values[stages[i]] + 10, juce::sendNotificationSync);
        stage->onDragEnd();
        CHECK (patch.values[stages[i]] > before.patch.values[stages[i]]);
        editor.controller.undo();
        CHECK (patch == before.patch);
    }
    using P = MelodicPatch;
    for (auto [title, key, choice] : { std::tuple { "Filter", P::filterType, 1 }, std::tuple { "Drive", P::driveType, 3 },
                                      std::tuple { "Reverb", P::reverbType, 2 }, std::tuple { "Delay", P::delayFeedback, 3 } })
    {
        SoundDial* dial = nullptr;
        for (auto* child : view->getChildren())
            if (child->getTitle() == title) dial = dynamic_cast<SoundDial*> (child);
        REQUIRE ((dial && dial->chooseType));
        CHECK (static_cast<float> (dial->getX()) >= xy.getRight());
        dial->chooseType (choice);
        CHECK (patch.values[key] == choice);
        CHECK (dial->effectType == choice);
        editor.controller.undo();
        view->sync();
        CHECK (patch == before.patch);
        CHECK (dial->effectType == before.patch.values[key]);
        if (key == P::filterType)
        {
            SoundDial* resonance = nullptr;
            for (auto* child : view->getChildren())
                if (child->getTitle() == "Filter Res") resonance = dynamic_cast<SoundDial*> (child);
            REQUIRE (resonance);
            resonance->setValue (100, juce::sendNotificationSync);
            CHECK (patch.values[P::filterResonance] == 100);
            CHECK (patch.values[P::impact] == before.patch.values[P::impact]);
            editor.controller.undo();
            view->sync();
        }
    }
    auto* solo = chooserButton (*view, "Solo Melodic");
    auto* voice = chooserButton (*view, "Voice and portamento");
    REQUIRE (voice);
    CHECK (voice->getWidth() >= 80);
    CHECK (voice->getButtonText() == "Poly / Steps");
    SoundDial* glideDial = nullptr;
    for (auto* child : view->getChildren())
        if (child->getTitle() == "Glide") glideDial = dynamic_cast<SoundDial*> (child);
    REQUIRE (glideDial);
    CHECK (glideDial->getWidth() >= 42);
    CHECK (glideDial->getY() == voice->getY());
    CHECK (glideDial->getX() >= voice->getRight());
    glideDial->setValue (20, juce::sendNotificationSync);
    CHECK (glideDial->formatValue (50) == "80 ms");
    CHECK (patch.values[P::glide] == 20);
    editor.controller.undo();
    auto* octave = chooserButton (*view, "Octave down");
    auto* semitone = chooserButton (*view, "Semitone up");
    REQUIRE ((solo && octave && semitone));
    CHECK (octave->getButtonText() == juce::String::fromUTF8 ("−12"));
    CHECK (semitone->getButtonText() == "+1");
    auto* previousSound = chooserButton (*view, "Previous factory preset");
    auto* nextSound = chooserButton (*view, "Next factory preset");
    auto* soundName = chooserButton (*view, "Melodic preset name");
    REQUIRE ((previousSound && nextSound && soundName));
    CHECK (previousSound->getRight() <= soundName->getX());
    CHECK (soundName->getWidth() >= 120);
    CHECK (soundName->getRight() <= nextSound->getX());
    CHECK (previousSound->getWidth() >= 42);
    CHECK (nextSound->getWidth() >= 42);
    CHECK_FALSE (chooserButton (*view, "Factory presets"));
    REQUIRE (chooserButton (*view, "Load"));
    REQUIRE (chooserButton (*view, "Save"));
    CHECK (before.patch == MelodicPatch {});
    CHECK (button->getProperties()["icon"].toString() == "power");
    CHECK (solo->getButtonText() == "S");
    for (auto* control : { solo, octave, semitone })
    {
        CHECK (control->getY() == button->getY());
        CHECK (control->getWidth() >= (phone ? 42 : Layout::touchTarget));
        CHECK (control->getHeight() >= (phone ? 42 : Layout::touchTarget));
        if (phone) CHECK (buttonArtworkBounds (*control).getHeight() == Catch::Approx (Layout::compactHeaderHeight));
    }
    solo->onClick();
    CHECK (processor.isMelodicSolo());
    octave->onClick();
    semitone->onClick();
    CHECK (editor.controller.state.playback.melodic.patch.values[MelodicPatch::octaveShift] == -1);
    CHECK (editor.controller.state.playback.melodic.patch.values[MelodicPatch::semitones] == 1);
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
    if (directory.isNotEmpty())
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (500);
        auto stream = juce::File (directory).getChildFile (phone ? "melodic-phone.png" : "melodic.png").createOutputStream();
        REQUIRE (stream);
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds()), *stream));
    }
    view->setVisible (false);
    CHECK_FALSE (processor.isMelodicSolo());
}

namespace
{
    void captureMainView (NativeEditor& editor, const char* filename)
    {
        const auto dir = juce::SystemStats::getEnvironmentVariable ("KSH_NATIVE_CAPTURE_DIR", "");
        if (dir.isEmpty()) return;
        auto stream = juce::File (dir).getChildFile (filename).createOutputStream();
        REQUIRE (stream);
        REQUIRE (stream->setPosition (0));
        REQUIRE (stream->truncate().wasOk());
        REQUIRE (juce::PNGImageFormat().writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds(), true, 0.78f), *stream));
    }
}

TEST_CASE ("Song footer supports append, reorder, undo and switching back to Grid", "[native-ui][song]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    for (int step = 1; step <= 16; step += 2)
    {
        REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1 + step % 3, step, 1, 100 }));
        REQUIRE (processor.dispatchUiEngineCommand ("cell", { 16, 6, step, 1, 100 }));
    }
    NativeEditor editor (processor);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.setVisible (true);
    int position = 0;
    for (const auto& title : { "Grid", "Sound modules", "Melodic", "Song" })
    {
        auto* button = chooserButton (editor, title);
        if (juce::String (title) == "Melodic" && !button) continue;
        REQUIRE (button != nullptr);
        CHECK (button->getProperties()["shortcutHint"].toString() == juce::String (++position));
    }
    REQUIRE (editor.keyPressed (juce::KeyPress ('0' + position)));
    SongView* view = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* v = dynamic_cast<SongView*> (child)) view = v;
    REQUIRE (view);
    REQUIRE (view->isVisible());
    const auto& song = editor.controller.state.playback.song;
    const int left = juce::ModifierKeys::leftButtonModifier;
    for (const auto x : { 35.0f, static_cast<float> (view->getWidth() - 35) })
    {
        const juce::Point<float> pos { x, 98 };
        view->mouseDown (gridEvent (*view, pos, pos, left));
        view->mouseUp (gridEvent (*view, pos, pos, 0));
    }
    REQUIRE (song.count == 2);
    CHECK (song.enabled);
    CHECK (song.blocks[1].source == 15);
    captureMainView (editor, "arrangement.png");
    const juce::Point<float> start { 200, 185 }, end { 30, 185 };
    view->mouseDown (gridEvent (*view, start, start, juce::ModifierKeys::rightButtonModifier));
    auto* duplicate = chooserButton (editor, "Duplicate");
    REQUIRE (duplicate);
    captureMainView (editor, "song-options.png");
    duplicate->onClick();
    CHECK (song.count == 3);
    editor.controller.undo();
    REQUIRE (song.count == 2);
    view->mouseDown (gridEvent (*view, start, start, left));
    view->mouseDrag (gridEvent (*view, end, start, left, true));
    view->mouseUp (gridEvent (*view, end, start, 0, true));
    CHECK (song.blocks[0].source == 15);
    editor.controller.undo();
    CHECK (song.blocks[0].source == 0);
    CHECK (editor.keyPressed (juce::KeyPress ('1')));
    CHECK_FALSE (view->isVisible());
    CHECK (song.enabled);
}

TEST_CASE ("Changing drag precision only scales new movement", "[native-ui][touch]")
{
    DragDistance drag;
    CHECK (drag.update (30, false) == Catch::Approx (30));
    CHECK (drag.update (30, true) == Catch::Approx (30));
    CHECK (drag.update (50, true) == Catch::Approx (34));
    CHECK (drag.update (40, true) == Catch::Approx (32));
    CHECK (drag.update (40, false) == Catch::Approx (32));
    CHECK (drag.update (30, false) == Catch::Approx (22));
}

TEST_CASE ("Sound lanes draw over empty steps and open the pencil without touching hits", "[native-ui][locks]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.setVisible (true);
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid);
    auto& controller = editor.controller;
    grid->setMuteMode (true);
    captureMainView (editor, "mutes.png");
    grid->setMuteMode (false);
    auto* picker = chooserButton (*grid, "Mod track 1");
    REQUIRE (picker);
    auto& launcher = dynamic_cast<GestureButton&> (*picker);
    const auto press = picker->getLocalBounds().toFloat().getCentre();
    launcher.mouseDown (gridEvent (*picker, press, press, juce::ModifierKeys::leftButtonModifier));
    launcher.mouseUp (gridEvent (*picker, press, press, 0));
    REQUIRE (grid->choicePanel.isVisible());
    grid->choicePanel.dismiss();
    launcher.mouseDown (gridEvent (*picker, press, press, juce::ModifierKeys::leftButtonModifier));
    REQUIRE (grid->choicePanel.isVisible());
    CHECK_FALSE (picker->isCurrentlyBlockedByAnotherModalComponent());
    auto* filter = chooserButton (grid->choicePanel, "Filter");
    REQUIRE (filter);
    captureMainView (editor, "lock-options.png");
    const auto release = picker->getLocalPoint (filter, filter->getLocalBounds().getCentre()).toFloat();
    launcher.mouseDrag (gridEvent (*picker, release, press, juce::ModifierKeys::leftButtonModifier, true));
    CHECK (grid->choicePanel.isVisible());
    launcher.mouseUp (gridEvent (*picker, release, press, 0, true));
    CHECK_FALSE (grid->choicePanel.isVisible());
    REQUIRE_FALSE (grid->velocityDrawingBounds().isEmpty());
    const auto outside = grid->layout.cell ({ 1, 0 }).getCentre().withX (8.0f);
    grid->mouseDown (gridEvent (*grid, outside, outside, juce::ModifierKeys::leftButtonModifier));
    grid->mouseUp (gridEvent (*grid, outside, outside, 0));
    CHECK (grid->velocityDrawingBounds().isEmpty());
    CHECK (picker->getButtonText().isEmpty());
    CHECK_FALSE (controller.canUndo());
    grid->showSoundLane (0, 4);
    const auto start = grid->layout.cell ({ 0, 1 }).getCentre();
    const auto end = grid->layout.cell ({ 0, 5 }).getCentre();
    const int left = juce::ModifierKeys::leftButtonModifier;
    const auto before = controller.cell ({ 0, 1 });
    grid->mouseDown (gridEvent (*grid, start, start, left));
    grid->mouseDrag (gridEvent (*grid, end, start, left, true));
    grid->mouseUp (gridEvent (*grid, end, start, 0, true));
    for (int step = 1; step <= 5; ++step)
        CHECK (controller.cell ({ 0, step }).soundLocks[3] == 101);
    CHECK (controller.cell ({ 0, 1 }).enabled == before.enabled);
    auto* glide = chooserButton (editor, "Glide into Mod value");
    REQUIRE (glide);
    glide->onClick();
    for (int step = 1; step <= 5; ++step)
        CHECK (controller.cell ({ 0, step }).soundLocks.glides (3));
    captureMainView (editor, "locks.png");
    controller.undo();
    CHECK_FALSE (controller.cell ({ 0, 1 }).soundLocks.glides (3));
    controller.undo();
    CHECK (controller.cell ({ 0, 1 }) == before);
    grid->showSoundLane (0, 0);
    picker->onClick();
    auto* pencil = chooserButton (grid->choicePanel, "Filter");
    REQUIRE (pencil);
    pencil->onClick();
    const auto box = grid->velocityDrawingBounds();
    REQUIRE_FALSE (box.isEmpty());
    const juce::Point<float> point { start.x, box.getY() + 1 };
    grid->mouseDown (gridEvent (*grid, point, point, left));
    grid->mouseUp (gridEvent (*grid, point, point, 0));
    const auto solo = grid->modSoloBounds();
    REQUIRE_FALSE (solo.isEmpty());
    CHECK (juce::approximatelyEqual (solo.getRight(), box.getRight()));
    CHECK (solo.getBottom() < box.getY());
    for (bool active : { true, false })
    {
        grid->mouseDown (gridEvent (*grid, solo.getCentre(), solo.getCentre(), left));
        grid->mouseUp (gridEvent (*grid, solo.getCentre(), solo.getCentre(), 0));
        CHECK (controller.soloedChannels().test (0) == active);
        CHECK (grid->velocityDrawingBounds() == box);
        CHECK (controller.cell ({ 0, 1 }).soundLocks[3] == 201);
    }
    grid->mouseDown (gridEvent (*grid, outside, outside, left));
    grid->mouseUp (gridEvent (*grid, outside, outside, 0));
    CHECK (grid->velocityDrawingBounds().isEmpty());
    CHECK (picker->getButtonText().isEmpty());
    picker->onClick();
    REQUIRE (chooserButton (grid->choicePanel, "Clear all mod"));
    REQUIRE (chooserButton (grid->choicePanel, "Clear steps"));
    grid->choicePanel.dismiss();
    grid->openSoundDrawing (0, 4);
    const auto clearPoint = grid->modClearBounds().getCentre();
    grid->mouseDown (gridEvent (*grid, clearPoint, clearPoint, left));
    grid->mouseUp (gridEvent (*grid, clearPoint, clearPoint, 0));
    CHECK (controller.cell ({ 0, 1 }).soundLocks[3] == 0);
    CHECK (controller.cell ({ 0, 1 }).enabled == before.enabled);
    grid->finishVelocityDrawing();
    controller.undo();
    CHECK (controller.cell ({ 0, 1 }).soundLocks[3] == 201);
    grid->openSoundDrawing (0, 4);
    grid->cancelGesture();
    CHECK (picker->getButtonText().isEmpty());
    CHECK (controller.cell ({ 0, 1 }).soundLocks[3] == 201);
    CHECK (controller.cell ({ 0, 1 }).enabled == before.enabled);
}

TEST_CASE ("Compact parameter menu survives a refresh and cancels without edits", "[native-ui][locks]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    editor.setCompactViewport (true, 814, 390);
    editor.setSize (814, 390);
    if (editor.layout.compact)
    {
        editor.layout.firstTrack = editor.layout.firstTrackToReveal (0);
        editor.sync();
    }
    editor.setVisible (true);
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid);
    auto* picker = chooserButton (*grid, "Mod track 1");
    REQUIRE (picker);
    const auto before = processor.editorDocument();
    picker->onClick();
    editor.sync();
    REQUIRE (grid->choicePanel.isVisible());
    captureMainView (editor, "lock-options-phone.png");
    CHECK_FALSE (chooserButton (grid->choicePanel, "Steps"));
    REQUIRE (chooserButton (grid->choicePanel, "Loop / Play"));
    REQUIRE (chooserButton (grid->choicePanel, "Clear steps"));
    REQUIRE (chooserButton (grid->choicePanel, "Clear all mod"));
    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (grid->choicePanel.isVisible());
    CHECK (processor.editorDocument() == before);
}

TEST_CASE ("Rack Mod overwrites one dial independently of the base patch", "[native-ui][locks]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    processor.prepareToPlay (48000, 512);
    NativeEditor editor (processor);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.setVisible (true);
    editor.controller.command ("channel_cc", { 8, 0, 1, 1 }, "Note track");
    editor.controller.command ("melodic", MelodicSettings { true, {} }.json(), "Enable Melodic");
    auto* mixer = chooserButton (editor, "Sound modules");
    REQUIRE (mixer);
    mixer->onClick();
    auto* arm = chooserButton (editor, "Record Mod");
    REQUIRE (arm);
    arm->setToggleState (true, juce::sendNotificationSync);
    SoundDial* dial = nullptr;
    SoundDial* release = nullptr;
    SoundDial* motion = nullptr;
    const auto find = [&] (const auto& self, juce::Component& component) -> void
    {
        if (auto* d = dynamic_cast<SoundDial*> (&component); d && d->getTitle() == "Volume track 1") dial = d;
        if (auto* d = dynamic_cast<SoundDial*> (&component); d && d->getTitle() == "Melodic Release") release = d;
        if (auto* d = dynamic_cast<SoundDial*> (&component); d && d->getTitle() == "Melodic Motion") motion = d;
        for (auto* child : component.getChildren()) self (self, *child);
    };
    find (find, editor);
    REQUIRE (dial);
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    processor.setStandaloneTransportPlaying (true);
    processor.processBlock (audio, midi);
    REQUIRE (processor.getCurrentStepForUi() == 1);
    dial->onDragStart();
    dial->setValue (23, juce::sendNotificationSync);
    dial->setValue (54, juce::sendNotificationSync);
    ControlPreview* popup = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* preview = dynamic_cast<ControlPreview*> (child)) popup = preview;
    REQUIRE (popup);
    REQUIRE (popup->isVisible());
    CHECK (editor.getLocalBounds().contains (popup->getBounds()));
    CHECK_FALSE (popup->hitTest (10, 10));
    CHECK (popup->createComponentSnapshot (popup->getLocalBounds()).isValid());
    dial->onDragEnd();
    REQUIRE (dial->hasMod());
    dial->jumpToMod();
    CHECK_FALSE (mixer->getToggleState());
    mixer->onClick();
    arm->setToggleState (true, juce::sendNotificationSync);
    CHECK (editor.controller.cell ({ 0, 0 }).soundLocks[8] == 55);
    captureMainView (editor, "capture.png");
    CHECK (editor.controller.state.playback.channels[0].sound.level == 80);
    editor.controller.undo();
    CHECK (editor.controller.cell ({ 0, 0 }).soundLocks[8] == 0);
    REQUIRE (release);
    const auto base = editor.controller.state.playback.melodic.patch;
    REQUIRE (motion);
    motion->onDragStart();
    motion->setValue (-65, juce::sendNotificationSync);
    motion->onDragEnd();
    auto modulated = base;
    MelodicRack::apply (modulated, editor.controller.state.playback.sourceSettings[0].melodicLocks[0]);
    CHECK (modulated.values[MelodicPatch::motion] == -65);
    CHECK (modulated.values[MelodicPatch::material] == base.values[MelodicPatch::material]);
    editor.controller.undo();
    release->onDragStart();
    release->setValue (67, juce::sendNotificationSync);
    release->onDragEnd();
    CHECK (editor.controller.state.playback.sourceSettings[0].melodicLocks[0][2] == 68);
    CHECK (editor.controller.state.playback.melodic.patch == base);
    editor.controller.undo();
    CHECK (editor.controller.state.playback.sourceSettings[0].melodicLocks[0][2] == 0);
}

TEST_CASE ("Shift or held Select scopes the scale inspector to a track range", "[native-ui][scale-range]")
{
    const bool held = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    editor.layout.touchTracks = held;
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.setVisible (true);
    editor.sync();
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid);
    auto& input = grid->trackNoteInput (7);
    const auto start = input.getLocalBounds().toFloat().getCentre();
    const auto end = input.getLocalPoint (&grid->trackNoteInput (3), start);
    const auto mods = juce::ModifierKeys::leftButtonModifier | (held ? 0 : juce::ModifierKeys::shiftModifier);
    if (held) editor.controller.beginSelect();
    const auto down = gridEvent (input, start, start, mods);
    input.mouseDown (down);
    static_cast<juce::Component&> (editor).mouseDown (down.getEventRelativeTo (&editor));
    input.mouseDrag (gridEvent (input, end, start, mods, true));
    input.mouseUp (gridEvent (input, end, start, 0, true));
    if (held) editor.controller.endSelect (true, true);
    auto* preset = chooserButton (editor, "Scale preset");
    REQUIRE (preset);
    auto* inspector = preset->findParentComponentOfClass<ScaleInspector>();
    REQUIRE (inspector);
    REQUIRE (inspector->trackRange == juce::Range<int> (3, 8));
    captureMainView (editor, "scale-range.png");
    const auto before = editor.controller.state.playback.channels;
    auto mapping = captureScale (before);
    for (auto& track : mapping) track.note = 69;
    inspector->onApply (mapping, "Apply selected scale", true);
    const auto& tracks = editor.controller.state.playback.channels;
    for (size_t i = 0; i < tracks.size(); ++i)
        if (i >= 3 && i < 8)
        {
            CHECK_FALSE (tracks[i].sound.enabled);
            CHECK (tracks[i].note == 69);
        }
        else CHECK (tracks[i] == before[i]);
    editor.controller.undo();
    CHECK (tracks == before);
    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (input.inScaleRange);
}

TEST_CASE ("Record Mod works in individual editors and shared Mod appears on every Note track", "[native-ui][mod]")
{
    using AP = juce::AudioProcessor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Standalone);
    PluginProcessor processor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Undefined);
    processor.prepareToPlay (48000, 512);
    juce::TemporaryFile temp (".settings");
    NativeEditor editor (processor, std::make_shared<juce::PropertiesFile> (temp.getFile(), juce::PropertiesFile::Options {}));
    editor.setSize (Layout::fullWidth, Layout::fullHeight);
    editor.setVisible (true);
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid);
    NoteChooser* chooser = nullptr;
    MelodicView* synth = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (auto* c = dynamic_cast<NoteChooser*> (child)) chooser = c;
        if (auto* v = dynamic_cast<MelodicView*> (child)) synth = v;
    }
    REQUIRE (chooser);
    REQUIRE (synth);
    NoteInput* input = nullptr;
    for (auto* child : grid->getChildren())
        if (child->getTitle() == "Kick sound track 1") input = dynamic_cast<NoteInput*> (child);
    REQUIRE (input);
    input->onChoose();
    REQUIRE (chooser->isVisible());
    auto* mode = chooserButton (*chooser, "Sound mode");
    REQUIRE (mode);
    CHECK (chooser->soundSolo.getButtonText() == "S");
    CHECK (chooser->recordMod.getButtonText() == "Mod");
    CHECK (chooser->soundSolo.getX() > mode->getRight());
    CHECK (chooser->recordMod.getY() == mode->getY());
    CHECK (chooser->recordMod.getHeight() == mode->getHeight());
    CHECK (chooser->soundSolo.getRight() >= chooser->soundPanel.getRight());
    CHECK (chooser->recordMod.getY() == chooser->soundSolo.getY());
    CHECK (chooser->soundSolo.getX() > chooser->recordMod.getRight());
    CHECK (chooser->recordMod.getBottom() <= chooser->soundPanel.getY());
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    processor.setStandaloneTransportPlaying (true);
    processor.processBlock (audio, midi);
    REQUIRE (processor.getCurrentStepForUi() == 1);
    chooser->recordMod.setToggleState (true, juce::sendNotificationSync);
    auto& drive = chooser->soundPanel.dials[4];
    drive.onDragStart();
    drive.setValue (38, juce::sendNotificationSync);
    drive.onDragEnd();
    CHECK (editor.controller.cell ({ 0, 0 }).soundLocks[4] == 39);
    CHECK (editor.controller.state.playback.channels[0].sound.current().saturation == 0);
    editor.controller.undo();
    CHECK (editor.controller.cell ({ 0, 0 }).soundLocks[4] == 0);
    chooser->dismiss();
    synth->open();
    synth->recordMod.setToggleState (true, juce::sendNotificationSync);
    SoundDial* material = nullptr;
    for (auto* child : synth->getChildren())
        if (child->getTitle() == "Material") material = dynamic_cast<SoundDial*> (child);
    REQUIRE (material);
    const auto before = editor.controller.state.playback.melodic.patch;
    material->onDragStart();
    material->setValue (59, juce::sendNotificationSync);
    editor.sync();
    CHECK (juce::roundToInt (material->getValue()) == 59);
    for (int block = 0; block < 32 && processor.getCurrentStepForUi() == 1; ++block)
        processor.processBlock (audio, midi);
    REQUIRE (processor.getCurrentStepForUi() == 2);
    editor.sync();
    CHECK (juce::roundToInt (material->getValue()) == 59);
    material->setValue (72, juce::sendNotificationSync);
    material->onDragEnd();
    CHECK (juce::roundToInt (material->getValue()) == 72);
    CHECK (editor.controller.state.playback.sourceSettings[0].melodicLocks[1][1] == 73);
    CHECK (editor.controller.state.playback.sourceSettings[0].melodicLocks[0][1] == 60);
    CHECK (editor.controller.state.playback.melodic.patch == before);
    editor.controller.undo();
    CHECK (editor.controller.state.playback.sourceSettings[0].melodicLocks[0][1] == 0);
    CHECK (editor.controller.state.playback.sourceSettings[0].melodicLocks[1][1] == 0);
    CHECK (juce::roundToInt (material->getValue()) == before.values[MelodicPatch::material]);
    const auto& locks = editor.controller.state.playback.sourceSettings[0].melodicLocks[1];
    const int left = juce::ModifierKeys::leftButtonModifier;
    const auto xy = synth->spectrumBounds();
    const auto start = xy.getRelativePoint (0.3f, 0.1f);
    const auto end = xy.getRelativePoint (0.8f, 0.7f);
    synth->mouseDown (gridEvent (*synth, start, start, left));
    synth->mouseDrag (gridEvent (*synth, end, start, left, true));
    synth->mouseUp (gridEvent (*synth, end, start, 0, true));
    CHECK (locks[15] == 81);
    CHECK (locks[16] == 31);
    CHECK (editor.controller.state.playback.melodic.patch == before);
    editor.controller.undo();
    CHECK (locks[15] == 0);
    CHECK (locks[16] == 0);
    for (const auto& [name, lane] : { std::pair { "Attack", 12u }, { "Decay", 13u }, { "Sustain", 14u }, { "Release", 2u } })
    {
        SoundDial* dial = nullptr;
        for (auto* child : synth->getChildren())
            if (child->getTitle() == name) dial = dynamic_cast<SoundDial*> (child);
        REQUIRE (dial);
        dial->onDragStart();
        dial->setValue (57, juce::sendNotificationSync);
        dial->onDragEnd();
        CHECK (locks[lane] == 58);
        CHECK (editor.controller.state.playback.melodic.patch == before);
        editor.controller.undo();
        CHECK (locks[lane] == 0);
    }
    const auto plot = synth->envelopeBounds().reduced (21, 14);
    const auto width = [] (int v) { return static_cast<float> (v) / static_cast<float> (100 + v); };
    const auto node = plot.getRelativePoint (0.66f * width (before.values[MelodicPatch::attack]) + 0.05f + 0.56f * width (before.values[MelodicPatch::decay]), 0.6f);
    const auto moved = node.translated (12, -10);
    synth->mouseDown (gridEvent (*synth, node, node, left));
    synth->mouseDrag (gridEvent (*synth, moved, node, left, true));
    synth->mouseUp (gridEvent (*synth, moved, node, 0, true));
    CHECK (locks[13] > before.values[MelodicPatch::decay] + 1);
    CHECK (locks[14] > before.values[MelodicPatch::sustain] + 1);
    CHECK (editor.controller.state.playback.melodic.patch == before);
    editor.controller.undo();
    CHECK (locks == SoundLocks {});
    synth->setVisible (false);
    editor.layout.firstTrack = 0;
    editor.sync();
    auto hasMod = [&] (int ch)
    {
        for (auto* child : grid->getChildren())
            if (child->getTitle() == "Mod track " + juce::String (ch))
                return child->isVisible();
        return false;
    };
    REQUIRE (hasMod (9));
    REQUIRE (hasMod (10));
    auto* first = chooserButton (*grid, "Mod track 9");
    auto* second = chooserButton (*grid, "Mod track 10");
    REQUIRE ((first && second));
    first->onClick();
    for (const auto* label : { "Attack", "Decay", "Sustain", "Release", "X (Tilt)", "Y (Focus)" })
        REQUIRE (chooserButton (grid->choicePanel, label));
    captureMainView (editor, "shared-mod.png");
    chooserButton (grid->choicePanel, "Attack")->onClick();
    REQUIRE_FALSE (grid->velocityDrawingBounds().isEmpty());
    grid->finishVelocityDrawing();
    second->onClick();
    chooserButton (grid->choicePanel, "Y (Focus)")->onClick();
    REQUIRE_FALSE (grid->velocityDrawingBounds().isEmpty());
    grid->finishVelocityDrawing();
    CHECK (first->getButtonText().isEmpty());
    CHECK (second->getButtonText().isEmpty());
    editor.controller.command ("channel_cc", { 9, 1, 74, 1 }, "CC");
    CHECK_FALSE (hasMod (9));
    CHECK (hasMod (10));
    editor.controller.command ("melodic", MelodicSettings {}.json(), "Disable synth");
    CHECK_FALSE (hasMod (10));
}

TEST_CASE ("Mod boundary drags redraw straight lines without changing notes", "[native-ui][mod]")
{
    const bool melodic = GENERATE (false, true);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    editor.setSize (Layout::fullWidth, Layout::fullHeight);
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid);
    if (melodic)
    {
        editor.controller.command ("channel_cc", { 1, 0, 1, 1 }, "Note track");
        editor.controller.command ("melodic", MelodicSettings { true, {} }.json(), "Enable Melodic");
    }
    grid->showSoundLane (0, 4);
    const auto code = [&] (int step)
    {
        return melodic ? editor.controller.state.playback.sourceSettings[0].melodicLocks[static_cast<size_t> (step)][3]
                       : editor.controller.cell ({ 0, step }).soundLocks[3];
    };
    const auto start = grid->layout.cell ({ 0, 1 }).getBottomLeft().translated (0, -2);
    const auto end = grid->layout.cell ({ 0, 4 }).getTopLeft().translated (0, 2);
    constexpr int left = juce::ModifierKeys::leftButtonModifier;
    grid->mouseDown (gridEvent (*grid, start, start, left));
    grid->mouseDrag (gridEvent (*grid, end.translated (grid->layout.cellWidth(), 0), start, left, true));
    CHECK (code (4) == 201);
    grid->mouseDrag (gridEvent (*grid, end, start, left, true));
    grid->mouseUp (gridEvent (*grid, end, start, 0, true));
    CHECK (code (1) == 1);
    CHECK (code (2) == 101);
    CHECK (code (3) == 201);
    CHECK (code (4) == 0);
    CHECK_FALSE (editor.controller.cell ({ 0, 2 }).enabled);
    editor.controller.undo();
    CHECK (code (2) == 0);
}

TEST_CASE ("Only the rack folder opens the browser and sample drops target the correct track", "[native-ui][sample-browser]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::TemporaryFile settings (".settings");
    juce::PropertiesFile::Options options;
    options.millisecondsBeforeSaving = -1;
    auto prefs = std::make_shared<juce::PropertiesFile> (settings.getFile(), options);
    const auto library = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("sample-drop", {});
    const juce::ScopeGuard cleanup { [&] { library.deleteRecursively(); } };
    REQUIRE (library.createDirectory().wasOk());
    prefs->setValue ("sampleRoot", library.getFullPathName());
    const auto file = library.getChildFile ("User hit.aif");
    REQUIRE (file.replaceWithData (BinaryData::A_aif, BinaryData::A_aifSize));
    PluginEditor editor (processor, false, prefs);
    editor.setVisible (true);
    auto* view = dynamic_cast<NativeEditor*> (editor.getChildComponent (0));
    REQUIRE (view);
    auto* button = chooserButton (*view, "Sound modules");
    REQUIRE (button);
    button->onClick();
    SoundPanel* target = nullptr;
    const auto visit = [&] (auto& recurse, juce::Component& parent) -> void
    {
        for (auto* child : parent.getChildren())
        {
            if (!child->isVisible()) continue;
            if (auto* panel = dynamic_cast<SoundPanel*> (child); panel && !panel->melodic && panel->sampleTrack >= 0)
            {
                const auto point = editor.getLocalPoint (panel, panel->dials.front().getBounds().getCentre());
                if (panel->isParentOf (editor.getComponentAt (point))) target = panel;
            }
            recurse (recurse, *child);
        }
    };
    visit (visit, editor);
    REQUIRE (target);
    const auto index = static_cast<size_t> (target->sampleTrack);
    auto& dial = target->dials.front();
    const auto centre = dial.getLocalBounds().toFloat().getCentre();
    dial.mouseDown (gridEvent (dial, centre, centre, juce::ModifierKeys::leftButtonModifier));
    dial.mouseUp (gridEvent (dial, centre, centre, 0));
    auto* browser = editor.getChildComponent (1);
    REQUIRE (browser);
    CHECK_FALSE (browser->isVisible());
    juce::Button* folder = nullptr;
    for (auto* child : dial.getChildren())
        if (child->getTitle() == "Browse samples") folder = dynamic_cast<juce::Button*> (child);
    REQUIRE (folder);
    CHECK (dial.getComponentAt (folder->getBounds().getCentre()) == folder);
    folder->onClick();
    REQUIRE (browser->isVisible());
    CHECK (browser->getTitle() == "Sample browser");
    CHECK (browser->getBounds() == view->mainContentBounds());
    REQUIRE (browser->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    const auto drop = editor.getLocalPoint (&dial, centre.toInt());
    const auto epoch = processor.getUiBridge().getDocumentEpoch();
    editor.filesDropped ({ file.getFullPathName() }, drop.x, drop.y);
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 3000;
    while (!view->controller.state.playback.channels[index].userSample.audio && juce::Time::getMillisecondCounterHiRes() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    CHECK (processor.getUiBridge().getDocumentEpoch() == epoch);
    CHECK (view->controller.state.playback.channels[index].userSample.name == "User hit");
    CHECK (dial.sampleTitle == "User hit");
    CHECK (target->moduleSelector.getButtonText() == "User");
    CHECK (dial.displayValue() == "User hit");
    const int slot = juce::roundToInt (dial.getValue());
    dial.stepSample (slot == 0 ? 1 : -1);
    CHECK (juce::roundToInt (dial.getValue()) == slot);
    for (auto* child : dial.getChildren())
        if (child->getTitle() == "Next sample" || child->getTitle() == "Previous sample")
            CHECK_FALSE (child->isVisible());
    CHECK_FALSE (browser->isVisible());
    const auto originalModule = target->userSample.module;
    target->selectModule (originalModule);
    CHECK (dial.sampleTitle.isEmpty());
    target->selectModule (UserSample::moduleIndex);
    CHECK (dial.sampleTitle == "User hit");
    view->controller.undo();
    CHECK (dial.sampleTitle.isEmpty());
    view->controller.undo();
    CHECK (dial.sampleTitle == "User hit");
    view->controller.undo();
    CHECK (dial.sampleTitle.isEmpty());
}

TEST_CASE ("Plain wheel scrolls over active steps and Mod lanes", "[native-ui][wheel]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    juce::TemporaryFile file (".settings");
    auto prefs = std::make_shared<juce::PropertiesFile> (file.getFile(), juce::PropertiesFile::Options {});
    prefs->setValue ("reverseTracks", false);
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 80 }));
    NativeEditor editor (processor, prefs);
    editor.setSize (Layout::fullWidth, Layout::fullHeight);
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid);
    REQUIRE (grid->layout.maxFirstTrack() > 0);
    const auto tick = [&] (int track, float direction, bool smooth)
    {
        auto point = grid->cellBounds ({ track, 2 }).getCentre();
        juce::MouseWheelDetails wheel {};
        wheel.deltaY = direction;
        wheel.isSmooth = smooth;
        grid->mouseWheelMove (gridEvent (*grid, point, point, 0), wheel);
    };
    tick (0, -0.1f, false);
    CHECK (editor.controller.cell ({ 0, 2 }).velocity == 80);
    CHECK (editor.layout.firstTrack == 1);
    grid->showSoundLane (1, 2);
    tick (1, 0.1f, true);
    CHECK (editor.layout.firstTrack == 0);
}

TEST_CASE ("Sample folder favorites survive reopening in another library", "[native-ui][sample-browser]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    EditorController controller (processor);
    juce::TemporaryFile settings (".settings");
    juce::PropertiesFile prefs (settings.getFile(), juce::PropertiesFile::Options {});
    const auto library = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("sample-favorites", {});
    const auto snares = library.getChildFile ("Kit/Snares");
    const auto other = library.getChildFile ("Other");
    const juce::ScopeGuard cleanup { [&] { library.deleteRecursively(); } };
    REQUIRE (snares.createDirectory().wasOk());
    REQUIRE (other.createDirectory().wasOk());
    juce::ThreadPool pool (1);
    for (bool reopened : { false, true })
    {
        prefs.setValue ("sampleRoot", (reopened ? other : library).getFullPathName());
        prefs.setValue ("sampleFolder", (reopened ? other : snares).getFullPathName());
        SampleBrowser browser (controller, prefs, pool);
        browser.setSize (814, 360);
        browser.open (0);
        juce::Button *favorite = nullptr, *favorites = nullptr;
        juce::ListBox* folders = nullptr;
        for (auto* child : browser.getChildren())
        {
            if (child->getTitle() == "Favorite sample folder") favorite = dynamic_cast<juce::Button*> (child);
            if (child->getName() == "Favorites") favorites = dynamic_cast<juce::Button*> (child);
            if (child->getName() == "Sample folders") folders = dynamic_cast<juce::ListBox*> (child);
        }
        REQUIRE (favorite);
        REQUIRE (favorites);
        REQUIRE (folders);
        CHECK_FALSE (favorite->getToggleState());
        if (!reopened) favorite->onClick();
        favorites->onClick();
        REQUIRE (folders->getListBoxModel()->getNumRows() == 1);
        CHECK (folders->getListBoxModel()->getNameForRow (0) == "Snares");
       #if JUCE_MODAL_LOOPS_PERMITTED
        if (reopened)
        {
            folders->selectRow (0);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            CHECK (prefs.getValue ("sampleFolder") == snares.getFullPathName());
            CHECK (favorite->getToggleState());
            favorite->onClick();
            favorites->onClick();
            CHECK (folders->getListBoxModel()->getNumRows() == 0);
        }
       #endif
    }
}

TEST_CASE ("Tune scale menu opens drawing and snaps the written pitch", "[native-ui][mod][tune]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    editor.setSize (Layout::fullWidth, Layout::fullHeight);
    editor.setVisible (true);
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid);
    auto* picker = chooserButton (*grid, "Mod track 1");
    REQUIRE (picker);
    picker->onClick();
    CHECK_FALSE (chooserButton (grid->choicePanel, "Tune scale"));
    CHECK (chooserButton (grid->choicePanel, "Velocity"));
    CHECK (chooserButton (grid->choicePanel, "Volume"));
    auto* tune = chooserButton (grid->choicePanel, "Tune");
    REQUIRE (tune);
    tune->onClick();
    const auto scalePoint = grid->modButtonBounds (static_cast<int> (TrackSound::lanes.size()) + 1).getCentre();
    grid->mouseDown (gridEvent (*grid, scalePoint, scalePoint, juce::ModifierKeys::leftButtonModifier));
    grid->mouseUp (gridEvent (*grid, scalePoint, scalePoint, 0));
    auto* minor = chooserButton (grid->choicePanel, "Minor pentatonic");
    REQUIRE (minor);
    minor->onClick();
    auto area = grid->velocityDrawingBounds();
    REQUIRE_FALSE (area.isEmpty());
    auto point = grid->layout.cell ({ 0, 1 }).getCentre();
    point.y = area.getBottom() - 3 - (area.getHeight() - 6) * 26 / 48;
    grid->mouseDown (gridEvent (*grid, point, point, juce::ModifierKeys::leftButtonModifier));
    grid->mouseUp (gridEvent (*grid, point, point, 0));
    captureMainView (editor, "tune-draw.png");
    grid->finishVelocityDrawing();
    CHECK (editor.controller.cell ({ 0, 1 }).soundLocks[1] == TrackSound::lanes[1].encode (3));
}

TEST_CASE ("Shift drag and wheel move sound dials in tenths", "[native-ui][fine]")
{
    PluginProcessor processor;
    EditorController controller (processor);
    SoundDial dial;
    dial.configure (TrackSound::drive, "Drive");
    dial.wheelController = &controller;
    dial.setSize (120, 140);
    dial.setValue (50, juce::dontSendNotification);
    const auto start = dial.getLocalBounds().toFloat().getCentre();
    const auto end = start.translated (0, -4);
    constexpr int held = juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier;
    dial.mouseDown (gridEvent (dial, start, start, held));
    dial.mouseDrag (gridEvent (dial, end, start, held, true));
    dial.mouseUp (gridEvent (dial, end, start, 0, true));
    CHECK (dial.getValue() == Catch::Approx (50.5));
    CHECK (dial.displayValue() == "50.5%");
    juce::MouseWheelDetails wheel {};
    wheel.deltaY = -0.1f;
    dial.mouseWheelMove (gridEvent (dial, {}, {}, juce::ModifierKeys::shiftModifier), wheel);
    CHECK (dial.getValue() == Catch::Approx (50.6));
    controller.finishWheelEdit();
    SoundDial tune;
    tune.configure (TrackSound::tune, "Tune");
    tune.setSize (120, 140);
    const auto fineEnd = start.translated (0, -40);
    tune.mouseDown (gridEvent (tune, start, start, held));
    tune.mouseDrag (gridEvent (tune, fineEnd, start, held, true));
    tune.mouseUp (gridEvent (tune, fineEnd, start, 0, true));
    CHECK (tune.getValue() == Catch::Approx (0.3));
}

TEST_CASE ("Factory kits and rack solos share the Sound tracks without replacing Notes", "[native-ui][kits][rack-mix]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    editor.setSize (Layout::fullWidth, Layout::fullHeight);
    editor.setVisible (true);
    const auto& state = editor.controller.state.playback;
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid);
    SECTION ("A whole kit is a single undo step")
    {
        const bool rack = GENERATE (false, true);
        auto* view = chooserButton (editor, rack ? "Sound modules" : "Show pads");
        REQUIRE (view);
        if (rack) view->onClick();
        else view->setToggleState (true, juce::sendNotificationSync);
        auto* kits = chooserButton (editor, "Factory kits");
        REQUIRE (kits);
        REQUIRE_FALSE (kits->getBounds().isEmpty());
        editor.controller.command ("channel_sound", { 4, TrackSound::module, 1 }, "Swap FX for Snare");
        const auto before = state.channels;
        kits->onClick();
        CHECK_FALSE (chooserButton (grid->choicePanel, "Kit 5"));
        const int kit = GENERATE (1, 2, 3, 4);
        auto* choice = chooserButton (grid->choicePanel, "Kit " + juce::String (kit));
        REQUIRE (choice);
        choice->onClick();
        for (size_t i = 0; i < 8; ++i)
        {
            CHECK (state.channels[i].sound.current().sampleIndex == (i < 3 ? kit - 1 : (kit - 1) * 5 + static_cast<int> (i) - 3));
            const auto index = state.channels[i].sound.factorySampleIndex();
            CHECK (index == static_cast<size_t> (kit - 1) * 8 + i);
            CHECK_FALSE (SoundEngine::waveform (index).samples.empty());
            CHECK_FALSE (SoundEngine::waveform (i).samples.empty());
            CHECK (state.channels[i].sound.selected == std::min (static_cast<int> (i), 3));
            CHECK (state.channels[i + 8] == before[i + 8]);
        }
        editor.controller.undo();
        CHECK (state.channels == before);
    }
    SECTION ("Either solo can be added or removed first")
    {
        const bool drumFirst = GENERATE (false, true);
        auto* mixer = chooserButton (editor, "Sound modules");
        REQUIRE (mixer);
        mixer->onClick();
        auto* drum = chooserButton (editor, "Solo module track 1");
        auto* synth = chooserButton (editor, "Solo Melodic");
        REQUIRE ((drum && synth));
        auto* first = drumFirst ? drum : synth;
        auto* second = drumFirst ? synth : drum;
        first->onClick();
        second->onClick();
        CHECK_FALSE (processor.isMelodicSolo());
        CHECK_FALSE (state.sourceChannelMutes[0][0]);
        CHECK (state.sourceChannelMutes[0][1]);
        CHECK_FALSE (state.sourceChannelMutes[0][8]);
        first->onClick();
        CHECK (state.sourceChannelMutes[0][0] == drumFirst);
        CHECK (state.sourceChannelMutes[0][8] != drumFirst);
        second->onClick();
        CHECK_FALSE (state.sourceChannelMutes[0][1]);
        CHECK (grid->moduleMix().solo.none());
    }
}

TEST_CASE ("The Glide inspector marks selected Note destinations across tracks in one undo", "[native-ui][glide]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    auto& controller = editor.controller;
    const Location first { 14, 2 }, second { 15, 4 };
    controller.begin ("Notes");
    for (const auto pos : { first, second })
    {
        REQUIRE (controller.canSlide (pos.channel));
        controller.editCell (pos, Cell { .enabled = true });
        controller.selected.set (static_cast<size_t> (pos.key()));
    }
    controller.commit();
    controller.notify();
    auto* glide = chooserButton (editor, "Glide into note");
    REQUIRE (glide);
    REQUIRE (glide->isVisible());
    CycleEditor* cycle = nullptr;
    for (auto* child : glide->getParentComponent()->getChildren())
        if (auto* candidate = dynamic_cast<CycleEditor*> (child)) cycle = candidate;
    REQUIRE (cycle);
    CHECK (glide->getX() > cycle->getRight());
    glide->onClick();
    CHECK (controller.cell (first).noteGlide);
    CHECK (controller.cell (second).noteGlide);
    CHECK_FALSE (controller.cell (first).ccGlide);
    controller.undo();
    CHECK_FALSE (controller.cell (first).noteGlide);
    CHECK_FALSE (controller.cell (second).noteGlide);
    CHECK (controller.cell (second).enabled);
}

TEST_CASE ("Mod Line keeps Steps intact while converting, bending, adding and deleting nodes", "[native-ui][locks][mod-steps]")
{
    const bool synth = GENERATE (true, false);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    NativeEditor editor (processor);
    if (!synth) editor.setCompactViewport (true, 814, 390, true);
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    if (editor.layout.compact)
    {
        editor.layout.firstTrack = editor.layout.firstTrackToReveal (0);
        editor.sync();
    }
    editor.setVisible (true);
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid);
    const int ch = synth ? 15 : 0;
    const size_t lane = synth ? 18 : 3;
    grid->openSoundDrawing (ch, static_cast<int> (lane + 1));
    const auto graph = grid->velocityDrawingBounds();
    REQUIRE_FALSE (graph.isEmpty());
    auto& controller = editor.controller;
    const auto locks = [&] (int step) -> SoundLocks
    {
        return synth ? controller.state.playback.sourceSettings[0].melodicLocks[static_cast<size_t> (step)]
                     : controller.cell ({ ch, step }).soundLocks;
    };
    const auto point = [&] (int step, float y)
    {
        return graph.getRelativePoint (0.0f, y).withX (grid->layout.cell ({ ch, step }).getCentreX());
    };
    const auto left = juce::ModifierKeys::leftButtonModifier;
    const auto click = [&] (juce::Point<float> p, int clicks = 1, bool right = false)
    {
        grid->mouseDown (gridEvent (*grid, p, p, right ? juce::ModifierKeys::rightButtonModifier : left, false, clicks));
        grid->mouseUp (gridEvent (*grid, p, p, 0, false, clicks));
    };
    const auto lineButton = grid->modModeBounds (true);
    CHECK (lineButton.getRight() < grid->modSoloBounds().getX());
    CHECK (lineButton.getBottom() < graph.getY());
    click (point (1, 0.8f));
    const auto original = locks (1);
    REQUIRE (original[lane] > 0);
    const auto hover = [&] (juce::Point<float> position)
    {
        grid->mouseMove (gridEvent (*grid, position, position, 0));
        return grid->getMouseCursor();
    };
    CHECK (hover (lineButton.getCentre()) == juce::MouseCursor::PointingHandCursor);
    click (grid->modConvertBounds().getCentre());
    const auto read = [&] () -> ModLine
    {
        const auto* line = controller.state.playback.sourceSettings[0].line (synth ? Constants::maxChannels : 0, lane);
        REQUIRE (line != nullptr);
        return *line;
    };
    REQUIRE (read().nodes.size() == 3);
    CHECK (read().nodes[1].code == original[lane]);
    const auto b = point (5, 0.2f);
    click (b);
    REQUIRE (read().nodes.size() == 4);
    const auto node = read().nodes[2];
    CHECK (node.code > original[lane]);
    CHECK (locks (5)[lane] == 0);
    const auto lineGraph = graph.reduced (6, 10);
    const float fraction = (lineGraph.getBottom() - b.y) / lineGraph.getHeight();
    const auto mid = lineGraph.getRelativePoint ((static_cast<float> (node.x) / ModLine::extent + 1) * 0.5f,
                                                 1 - (fraction + static_cast<float> (read().nodes.back().code - 1) / (synth ? 100.0f : 200.0f)) * 0.5f);
    CHECK (hover (b) == juce::MouseCursor::UpDownLeftRightResizeCursor);
    CHECK (hover (mid) == juce::MouseCursor::UpDownResizeCursor);
    grid->mouseDown (gridEvent (*grid, mid, mid, left));
    grid->mouseDrag (gridEvent (*grid, mid.translated (0, 30), mid, left, true));
    grid->mouseUp (gridEvent (*grid, mid.translated (0, 30), mid, 0, true));
    CHECK (read().nodes[2].bend < 0);
    captureMainView (editor, synth ? "mod-line.png" : "mod-line-phone.png");
    click (grid->modModeBounds (false).getCentre());
    CHECK_FALSE (read().active);
    CHECK (locks (1) == original);
    click (lineButton.getCentre());
    CHECK (read().active);
    CHECK (read().nodes[2].bend < 0);
    click (b, 2);
    CHECK (read().nodes.size() == 3);
    grid->finishVelocityDrawing();
    controller.undo();
    CHECK_FALSE (controller.state.playback.sourceSettings[0].line (synth ? Constants::maxChannels : 0, lane));
    CHECK (locks (1)[lane] == 0);
}

TEST_CASE ("Mod picker draws hit velocity independently of sound volume", "[native-ui][mod]")
{
    using AP = juce::AudioProcessor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Standalone);
    PluginProcessor processor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Undefined);
    NativeEditor editor (processor);
    editor.setSize (Layout::fullWidth, Layout::fullHeight);
    editor.setVisible (true);
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid);
    editor.controller.command ("cell", { 1, 1, 1, 1, 120 });
    auto* picker = chooserButton (*grid, "Mod track 1");
    REQUIRE (picker);
    picker->onClick();
    auto* velocity = chooserButton (grid->choicePanel, "Velocity");
    REQUIRE (velocity);
    velocity->onClick();
    const auto press = [&] (juce::Point<float> point)
    {
        grid->mouseDown (gridEvent (*grid, point, point, juce::ModifierKeys::leftButtonModifier));
        grid->mouseUp (gridEvent (*grid, point, point, 0));
    };
    const auto point = grid->layout.cell ({ 0, 0 }).getCentre().withY (grid->velocityDrawingBounds().getCentreY());
    const auto sample = juce::Rectangle<int> (2, 2).withCentre (point.toInt());
    const auto idle = grid->createComponentSnapshot (sample).getPixelAt (0, 0);
    NativeHit flash;
    flash.uiChannel = flash.uiSource = flash.uiSourceStep = flash.uiGeneratedStep = 1;
    processor.getUiBridge().emitNoteHit (flash);
    grid->updatePlayback();
    CHECK (grid->createComponentSnapshot (sample).getPixelAt (0, 0).getPerceivedBrightness() > idle.getPerceivedBrightness());
    const auto end = point.translated (2, 6);
    grid->mouseDown (gridEvent (*grid, point, point, juce::ModifierKeys::leftButtonModifier));
    grid->mouseDrag (gridEvent (*grid, end, point, juce::ModifierKeys::leftButtonModifier, true));
    grid->mouseUp (gridEvent (*grid, end, point, 0, true));
    const auto hit = editor.controller.cell ({ 0, 0 });
    CHECK (hit.velocity < 100);
    CHECK (hit.soundLocks[8] == 0);
    press (grid->modButtonBounds (8).getCentre());
    press (point);
    CHECK (editor.controller.cell ({ 0, 0 }).soundLocks[8] != 0);
    CHECK (editor.controller.cell ({ 0, 0 }).velocity == hit.velocity);
    press (grid->modButtonBounds (static_cast<int> (TrackSound::lanes.size())).getCentre());
    CHECK_FALSE (grid->velocityDrawingBounds().isEmpty());
    grid->finishVelocityDrawing();
}

TEST_CASE ("Rack reset keeps samples, synth and Mod, and undoes all drum changes together", "[native-ui][rack-reset]")
{
    using AP = juce::AudioProcessor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Standalone);
    PluginProcessor processor;
    AP::setTypeOfNextNewPlugin (AP::wrapperType_Undefined);
    NativeEditor editor (processor);
    editor.setSize (Layout::fullWidth, Layout::fullHeight);
    editor.setVisible (true);
    auto& c = editor.controller;
    c.command ("channel_sound", { 1, TrackSound::sample, 2 });
    c.command ("channel_sound", { 1, TrackSound::tune, -4.2 });
    c.command ("channel_sound", { 2, TrackSound::volume, 17 });
    c.command ("melodic_locks", { { 0, 1, 3, 41 } });
    const auto& state = c.state.playback;
    const auto synth = state.melodic;
    const auto first = state.channels[0].sound, second = state.channels[1].sound;
    auto* rack = chooserButton (editor, "Sound modules");
    REQUIRE (rack);
    rack->onClick();
    auto* reset = chooserButton (editor, "Reset drums");
    REQUIRE (reset);
    reset->onClick();
    CHECK (state.channels[0].sound.current().sampleIndex == 2);
    CHECK (state.channels[0].sound.current().semitones == 0);
    CHECK (state.channels[1].sound.level == 80);
    CHECK (state.melodic == synth);
    CHECK (state.sourceSettings[0].melodicLocks[1][3] == 41);
    c.undo();
    CHECK (state.channels[0].sound == first);
    CHECK (state.channels[1].sound == second);
}

TEST_CASE ("Pattern duplication keeps the track header range through touch confirmation", "[native-ui][pattern-tracks]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 2, 4, 1, 91 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 2, 1, 4, 1, 71 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 2, 2, 5, 1, 61 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_loop_length", { 2, 6, 3 }));
    REQUIRE (processor.dispatchUiEngineCommand ("channel_playback_mode", { 2, "reverse" }));
    REQUIRE (processor.dispatchUiEngineCommand ("source_channel_mute", { 1, 2, true }));
    NativeEditor editor (processor);
    editor.layout.touchTracks = true;
    editor.setSize (juce::roundToInt (editor.layout.width()), juce::roundToInt (editor.layout.height()));
    editor.setVisible (true);
    editor.sync();
    auto* grid = findPatternGrid (editor);
    REQUIRE (grid);
    auto& input = grid->trackNoteInput (1);
    auto start = input.getLocalBounds().toFloat().getCentre();
    editor.controller.beginSelect();
    REQUIRE (input.beginRange (gridEvent (input, start, start, juce::ModifierKeys::leftButtonModifier)));
    input.extendRange (gridEvent (input, input.getLocalPoint (&grid->trackNoteInput (2), start), start, juce::ModifierKeys::leftButtonModifier, true));
    editor.controller.endSelect (true, true);
    REQUIRE (input.inScaleRange);
    const auto& p = editor.controller.state.playback;
    const auto press = [&] (int number, bool hold)
    {
        for (auto* child : editor.getChildren())
            if (auto* button = dynamic_cast<PatternButton*> (child); button && button->getButtonText() == juce::String (number))
            {
                const auto point = button->getLocalBounds().toFloat().getCentre();
                static_cast<juce::Component&> (editor).mouseDown (gridEvent (*button, point, point, juce::ModifierKeys::leftButtonModifier).getEventRelativeTo (&editor));
                if (hold) button->onHold();
                else button->onClick();
                return;
            }
        FAIL ("Missing pattern button");
    };
    press (1, true);
    REQUIRE (editor.controller.copyTrackMask == 6);
    press (2, false);
    REQUIRE (p.sources[1][1][4].enabled);
    press (2, false);
    CHECK_FALSE (input.inScaleRange);
    CHECK (p.sources[1][0][3].velocity == 71);
    CHECK (p.sources[1][1] == p.sources[0][1]);
    CHECK (p.sources[1][2] == p.sources[0][2]);
    CHECK (p.sourceSettings[1].loopRanges[1] == p.sourceSettings[0].loopRanges[1]);
    CHECK (p.sourceSettings[1].playbackModes[1] == p.sourceSettings[0].playbackModes[1]);
    CHECK (p.sourceChannelMutes[1][1]);
    editor.controller.undo();
    CHECK (p.sources[1][1][4].enabled);
    CHECK_FALSE (p.sourceChannelMutes[1][1]);
    editor.controller.redo();
    CHECK (p.sources[1][1] == p.sources[0][1]);
}

TEST_CASE ("Pattern copy scopes whole rows and preserves existing pattern timing", "[native-ui][pattern-tracks]")
{
    PluginProcessor processor;
    REQUIRE (processor.dispatchUiEngineCommand ("source_steps", { 1, 32 }));
    REQUIRE (processor.dispatchUiEngineCommand ("source_rate", { 1, "8n" }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 2, 28, 1, 91 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 1, 1, 3, 1, 81 }));
    REQUIRE (processor.dispatchUiEngineCommand ("cell", { 3, 1, 3, 1, 64 }));
    EditorController c (processor);
    const auto& p = c.state.playback;
    for (int step = 0; step < 32; ++step)
        c.selected.set (static_cast<size_t> (Location { 1, step }.key()));
    c.selectSource (0, true);
    c.selectSource (1);
    CHECK (p.sourceSettings[1].stepCount == 32);
    CHECK (p.sourceSettings[1].rate == p.sourceSettings[0].rate);
    CHECK (p.sources[1][1][27].enabled);
    CHECK_FALSE (p.sources[1][0][2].enabled);
    c.selectSource (0, true, { 1, 2 });
    c.selectSource (2);
    CHECK (p.sourceSettings[2].stepCount == 16);
    CHECK (p.sourceSettings[2].loopRanges[1].loopLength <= 16);
    CHECK (p.sources[2][0][2].velocity == 64);
    c.selected.set (0);
    c.selectSource (0, true);
    c.selectSource (2);
    CHECK (p.sourceSettings[2] == p.sourceSettings[0]);
    CHECK (p.sources[2] == p.sources[0]);
}

TEST_CASE ("Kit U only appears after sample edits and follows the latest mix in this project", "[native-ui][kits]")
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    EditorController c (processor);
    using T = TrackSound;
    const auto& p = c.state.playback;
    c.chooseKit (1);
    c.command ("channel_sound", { 1, T::tune, 3 }, "Tune");
    CHECK (c.kitCount() == T::kitCount);
    c.command ("channel_sound", { 4, T::sample, 7 }, "Sample");
    REQUIRE (c.kitCount() == T::kitCount + 1);
    REQUIRE (c.kitIndex() == T::kitCount);
    const auto first = PluginProcessor::kitSelection (p.channels, p.channelCount);
    c.chooseKit (2);
    c.chooseKit (3);
    c.command ("channel_sound", { 1, T::tune, 7 }, "Tune");
    c.chooseKit (T::kitCount);
    CHECK (PluginProcessor::kitSelection (p.channels, p.channelCount) == first);
    CHECK (p.channels[0].sound.current().semitones == 7);
    c.undo();
    CHECK (c.kitIndex() == 3);
    c.redo();
    CHECK (c.kitIndex() == T::kitCount);
    c.chooseKit (0);
    c.command ("channel_sound", { 2, T::sample, 2 }, "Sample");
    c.chooseKit (3);
    c.chooseKit (T::kitCount);
    CHECK (p.channels[1].sound.current().sampleIndex == 2);
    CHECK (p.channels[3].sound.current().sampleIndex == 0);
    processor.getUiBridge().documentReplaced();
    c.refresh();
    CHECK (c.kitCount() == T::kitCount);
}

TEST_CASE ("Readout digit advances stay fixed with units and decimals", "[native-ui][readout]")
{
    const auto bold = GENERATE (false, true);
    const auto width = [bold] (const juce::String& label)
    {
        juce::GlyphArrangement glyphs;
        return arrangeValue (glyphs, font (19, bold), label);
    };
    CHECK (width ("11") == Catch::Approx (width ("80")));
    CHECK (width ("19.1 ms") == Catch::Approx (width ("88.0 ms")));
    CHECK (width ("90%") == Catch::Approx (width ("99%")));
    CHECK (width ("-11 st") == Catch::Approx (width ("-88 st")));
}
