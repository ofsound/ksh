#include "PluginEditor.h"
#include "ui/KshPortraitEditor.h"
#include "ui/KshSampleBrowser.h"
#include "engine/KshMath.h"
#include "engine/KshPersistence.h"
#include "ui/KshDrumComputerImport.h"
#include "ui/KshUiScale.h"
#if JUCE_IOS
 #include "platform/KshIOSSafeArea.h"
#endif
#if JUCE_MAC || JUCE_LINUX || JUCE_BSD
 #include <unistd.h>
#endif
#if JUCE_MAC
 #include <cstdio>
#endif

namespace
{
    constexpr juce::int64 maximumProjectBytes = 16 * 1024 * 1024;
    const auto zenBackdrop = juce::Colours::black;

    juce::ThreadPool& fileImportPool()
    {
        // The worker outlives individual editors. Closing an editor only requests cancellation.
        static juce::ThreadPool pool (1);
        return pool;
    }

    std::optional<ksh::ui::ProjectBrowser::Details> projectBrowserDetails (const juce::File& file, const juce::MemoryBlock& data)
    {
        if (data.isEmpty())
            return {};
        const auto project = ksh::parsePersistencePayload (
            std::string_view (static_cast<const char*> (data.getData()), data.getSize()));
        if (!project)
            return {};
        const auto get = [&] (const char* key) -> juce::String
        {
            const auto value = project->find (key);
            return value != project->end() && value->is_string() ? juce::String (value->get_ref<const std::string&>()) : juce::String();
        };
        auto name = get ("projectName");
        if (name.isEmpty() || name == "Untitled Project")
            name = file.getFileNameWithoutExtension();
        return ksh::ui::ProjectBrowser::Details { name, get ("projectAuthor"), get ("projectDescription"),
                                                  get ("projectCreatedAt"), get ("projectModifiedAt") };
    }

    auto finishBrowserOperation (ksh::ui::ProjectBrowser::Completion done,
                                 std::function<void (juce::var)> complete, juce::String fallback)
    {
        return [notifyBrowser = std::move (done), notifyEditor = std::move (complete), defaultError = std::move (fallback)] (juce::var result)
        {
            if (static_cast<bool> (result["success"]))
            {
                notifyBrowser ({});
                notifyEditor (result);
            }
            else
            {
                const auto error = result["error"].toString();
                notifyBrowser (error.isNotEmpty() ? error : defaultError);
            }
        };
    }
}

PluginEditor::PluginEditor (PluginProcessor& p, bool fitStandaloneToViewport, std::shared_ptr<juce::PropertiesFile> preferences)
    : AudioProcessorEditor (&p), processorRef (p), fitViewport (fitStandaloneToViewport && p.hasStandaloneTransport())
{
   #if JUCE_IOS
    iosLibrary = p.getIOSProjectLibrary();
    startTimerHz (10);
   #endif
    nativeView = std::make_unique<ksh::ui::NativeEditor> (p, std::move (preferences), !fitViewport);
    addAndMakeVisible (*nativeView);
    sampleBrowser = std::make_unique<ksh::ui::SampleBrowser> (nativeView->controller, nativeView->samplePreferences(), fileImportPool());
    sampleBrowser->report = [this] (const juce::String& message) { showFileDropStatus (message); };
    sampleBrowser->onDismiss = [this] { if (nativeView->isShowing()) nativeView->grabKeyboardFocus(); };
    sampleBrowser->setLookAndFeel (&nativeView->getLookAndFeel());
    addChildComponent (*sampleBrowser);
    nativeView->addMouseListener (sampleBrowser.get(), true);
    nativeView->controller.browseSamples = [this] (int track) { sampleBrowser->open (track); };
   #if JUCE_IOS
    iosFileDrop = std::make_unique<ksh::IOSFileDrop> (*this, [this] (juce::Point<int> point)
    {
        const int track = sampleTarget (point.x, point.y);
        const bool rack = nativeView->isVisible() && nativeView->isRackOpen();
        const auto drop = beginFileDrop();
        const juce::Component::SafePointer<PluginEditor> safe (this);
        return [safe, drop, track, rack] (std::shared_ptr<juce::TemporaryFile> staged, juce::String originalName)
        {
            if (safe == nullptr || drop.request != safe->fileDropRequest)
                return;
            if (staged == nullptr)
            {
                safe->showFileDropStatus ("Couldn't open the dropped file.");
                return;
            }
            const auto file = staged->getFile();
            if (safe->sampleBrowser->isVisible())
            {
                safe->showFileDropStatus ({});
                return;
            }
            if ((rack || track >= 0) && (file.hasFileExtension ("audio") || ksh::ui::isDrumAudioFile (file)))
            {
                if (track < 0)
                {
                    safe->showFileDropStatus ("Drop the sample on a drum track.");
                    return;
                }
                safe->showFileDropStatus ({});
                if (drop.document == safe->processorRef.getUiBridge().getDocumentEpoch())
                    safe->sampleBrowser->open (track, file, std::move (staged), originalName);
                return;
            }
            safe->analyseFileDrop (drop, file, originalName, std::move (staged));
        };
    });
   #endif
    nativeView->compactPreferenceChanged = [this] { resized(); };
    nativeView->preferredSizeChanged = [this] { updateNativeSize(); };
    nativeView->zenModeChanged = [this] (bool enabled) { setZenMode (enabled); };
    nativeView->projectBrowserDismissed = [this] (const juce::File& folder) { projectBrowseFolder = folder; };
    nativeView->projectAction = [this] (int action) {
        constexpr int restoreAction = ksh::ui::NativeEditor::restorePreviousProjectAction;
        const juce::Component::SafePointer<PluginEditor> safe (this);
        auto completed = [safe, action] (juce::var result) {
            if (safe == nullptr)
                return;
            const auto error = result["error"].toString();
            if (error.isNotEmpty())
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "KSH project", error);
            safe->nativeView->controller.refresh();
            if ((action == 0 || action == restoreAction) && static_cast<bool> (result["success"]))
            {
                auto& layout = safe->nativeView->layout;
                if (action == 0 && layout.phoneTrackControls)
                    layout.firstTrack = layout.reverseTracks ? layout.maxFirstTrack() : 0;
                safe->nativeView->returnToPhoneGrid();
            }
            if ((action == 2 || action == 5) && static_cast<bool> (result["success"]))
            {
                if (safe->portraitView && safe->portraitView->active())
                    safe->showFileDropStatus ("Project saved");
                else
                    safe->nativeView->showProjectSaved();
            }
            safe->updateNativeSize();
        };
        if ((action == 2 || action == 5 || action == 6) && processorRef.hasRejectedHostState())
        {
            completed (projectOperationResult (false, "KSH could not restore this session. Choose New or Load before saving another project."));
            return;
        }
       #if JUCE_IOS
        if (action == 6)
        {
            iosProjectAction (6, completed);
            return;
        }
       #endif
        if (action == 1)
        {
            showLoadProjectDialog (completed);
            return;
        }
        if (action == 2 || action == 5)
        {
            if (action == 2)
                saveProject (completed);
            else
                showSaveProjectDialog ({ nativeView->projectTitle(), nativeView->projectDescription() }, completed);
            return;
        }
        confirmDiscardingChanges ([safe, action, completed] {
            if (safe == nullptr)
                return;
            if (action == 0)
                safe->createNewProject (completed);
            else if (action == restoreAction)
                safe->restorePreviousProject (completed);
            else
                safe->cycleProject (action == 3 ? -1 : 1, completed);
        });
    };
    const bool hostedTablet = usesHostedTabletViewport();
    setResizable (!fitViewport, !fitViewport && !hostedTablet);
    if (hostedTablet)
    {
        // JUCE reads this initial size as the preferred AUv3 window size.
        using ksh::ui::Layout;
        constexpr float scale = ksh::ui::UiScale::baseline;
        setSize (juce::roundToInt (Layout::fullWidth * scale),
                 juce::roundToInt (Layout::fullHeight * scale));
    }
    else
        updateNativeSize();
    ksh::ui::Palette::changes().addChangeListener (this);
}
PluginEditor::~PluginEditor()
{
    if (fileDropCancellation != nullptr)
        fileDropCancellation->store (true, std::memory_order_relaxed);
    ksh::ui::Palette::changes().removeChangeListener (this);
    stopTimer();
    fileDropStatusTimer.stopTimer();
   #if JUCE_IOS
    iosFileDrop.reset();
    iosLibrary->cancel (false);
   #endif
    nativeView->removeMouseListener (sampleBrowser.get());
    portraitView.reset();
    sampleBrowser.reset();
    nativeView.reset();
}
void PluginEditor::setZenMode (bool enabled)
{
    if (!processorRef.hasStandaloneTransport() || enabled == zenMode)
        return;
    if (fitViewport)
    {
        zenMode = enabled;
        nativeView->setZenMode (enabled);
        resized();
        repaint();
        return;
    }
   #if !JUCE_IOS && !JUCE_ANDROID
    if (enabled)
    {
        auto* window = findParentComponentOfClass<juce::DocumentWindow>();
        if (window == nullptr || !window->isOnDesktop() || zenWindow != nullptr)
            return;
        zenWindow = window;
        windowBoundsBeforeZen = window->getBounds();
        titleBarHeightBeforeZen = window->getTitleBarHeight();
        nativeTitleBarBeforeZen = window->isUsingNativeTitleBar();
        zenFullscreenSeen = zenExitRequested = false;
        zenMode = true;
        nativeView->setZenMode (true);
        updateNativeSize();
        window->setTitleBarHeight (0);
        window->setUsingNativeTitleBar (true);
        window->setFullScreen (true);
        startTimerHz (20);
    }
    else
    {
        zenMode = false;
        nativeView->setZenMode (false);
        if (zenWindow != nullptr && zenWindow->isFullScreen())
        {
            zenFullscreenSeen = zenExitRequested = true;
            zenWindow->setFullScreen (false);
        }
    }
    repaint();
   #endif
}
void PluginEditor::finishZenExit()
{
    const auto window = zenWindow;
    zenMode = false;
    stopTimer();
    nativeView->setZenMode (false);
    if (window != nullptr)
    {
        window->setUsingNativeTitleBar (nativeTitleBarBeforeZen);
        window->setTitleBarHeight (titleBarHeightBeforeZen);
    }
    // Restoring native chrome resizes the editor. Keep the centered viewport
    // active until that is finished so it cannot overwrite the chosen zoom.
    zenWindow = nullptr;
    updateNativeSize();
    if (window != nullptr)
        window->setTopLeftPosition (windowBoundsBeforeZen.getPosition());
    repaint();
}
void PluginEditor::timerCallback()
{
   #if JUCE_IOS
    if (iosLibrary->busy() && iosOperationEpoch != processorRef.getUiBridge().getDocumentEpoch())
        iosLibrary->cancel();
    // UIKit can change the insets without resizing JUCE's editor component.
    if (isShowing())
    {
        const auto safeArea = ksh::iosSafeArea (*this);
        if (safeArea != lastSafeArea)
            updateViewport (safeArea);

        auto* field = dynamic_cast<juce::TextEditor*> (getCurrentlyFocusedComponent());
        if (field && (!isParentOf (field) || field->isReadOnly() || !field->isShowing()))
            field = nullptr;
        // Keep touch targets stationary between press and release, e.g. Save
        // takes keyboard focus on press but runs its action on release.
        if ((field || shiftedView || typingBrowser) && !juce::ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown())
            layoutForKeyboard (field, safeArea, field ? ksh::iosKeyboardFrame (*this) : juce::Rectangle<float>());
        const int interval = field ? 33 : 100;
        if (getTimerInterval() != interval) startTimer (interval);
    }
   #else
    if (zenWindow == nullptr)
    {
        finishZenExit();
        return;
    }
    if (zenWindow->isFullScreen())
    {
        zenFullscreenSeen = true;
        if (!zenMode && !zenExitRequested)
        {
            zenExitRequested = true;
            zenWindow->setFullScreen (false);
        }
    }
    else if (zenFullscreenSeen || zenExitRequested)
        finishZenExit();
   #endif
}
bool PluginEditor::keyPressed (const juce::KeyPress& key)
{
    if (zenMode && key == juce::KeyPress::escapeKey)
    {
        setZenMode (false);
        return true;
    }
    return false;
}
bool PluginEditor::usesHostedTabletViewport() const
{
    return nativeView->layout.touchTracks && processorRef.wrapperType == juce::AudioProcessor::wrapperType_AudioUnitv3
   #if JUCE_IOS
        && !isIPhone;
   #else
        && !juce::SystemStats::getDeviceDescription().startsWithIgnoreCase ("iPhone");
   #endif
}

void PluginEditor::updateNativeSize()
{
    if (zenMode || zenWindow != nullptr)
    {
        setResizeLimits (1, 1, 100000, 100000);
        if (auto* limits = getConstrainer())
            limits->setFixedAspectRatio (0);
        resized();
        return;
    }
    if (usesHostedTabletViewport())
    {
        // Fit the content inside the host's viewport, including on project changes.
        resized();
        return;
    }
   #if JUCE_IOS
    if (!fitViewport && isIPhone)
    {
        setResizeLimits (640, 300, 2048, 1536);
        if (getWidth() == 0 || getHeight() == 0)
            setSize (814, 409);
        resized();
        return;
    }
   #endif
    if (fitViewport)
    {
        // The mobile wrapper owns the fullscreen bounds. Never grow its content
        // in response to a saved project scale or a change in pattern height.
        if (getWidth() == 0 || getHeight() == 0)
            if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
                setSize (juce::roundToInt (display->userBounds.getWidth()), juce::roundToInt (display->userBounds.getHeight()));
        resized();
        return;
    }
    const auto& layout = nativeView->layout;
    using ksh::ui::UiScale;
    float scale = UiScale::factor (processorRef.getProjectUiScalePercent());
   #if !JUCE_IOS
    const bool expanded = layout.wideMode || (layout.tallMode && layout.visibleTracks() > ksh::ui::Layout::defaultVisibleTracks);
    const bool usePluginDefault = !processorRef.hasStandaloneTransport() && processorRef.getUserUiScalePercent() == 0;
    const juce::Displays::Display* display = nullptr;
    if (expanded || usePluginDefault)
    {
        const auto& displays = juce::Desktop::getInstance().getDisplays();
        display = getPeer() != nullptr ? displays.getDisplayForRect (getScreenBounds()) : displays.getPrimaryDisplay();
        if (display != nullptr)
        {
            const auto work = display->userBounds;
            scale = expanded ? UiScale::fitToDesktop (scale, layout.width(), layout.height(), work.getWidth(), work.getHeight())
                             : UiScale::pluginDefaultFactor (layout.width(), layout.height(), work.getWidth(), work.getHeight());
        }
    }
   #endif
    const auto sizeAtScale = [&layout] (float factor)
    {
        return juce::Rectangle<int> (juce::jmax (1, juce::roundToInt (layout.width() * factor)),
                                     juce::jmax (1, juce::roundToInt (layout.height() * factor)));
    };
    const juce::ScopedValueSetter<bool> updating (updatingNativeSize, true);
    if (auto* limits = getConstrainer())
    {
        const auto minimum = sizeAtScale (juce::jmin (scale, UiScale::factor (UiScale::minimumPercent)));
        const auto maximum = sizeAtScale (UiScale::factor (UiScale::maximumPercent));
        // setResizeLimits would constrain the old bounds and could notify the host before the final size is ready.
        limits->setSizeLimits (minimum.getWidth(), minimum.getHeight(), maximum.getWidth(), maximum.getHeight());
        limits->setFixedAspectRatio (static_cast<double> (layout.width()) / layout.height());
    }
    const auto bounds = sizeAtScale (scale);
    if (bounds != getLocalBounds())
    {
        setSize (bounds.getWidth(), bounds.getHeight());
       #if JUCE_MAC
        if (layout.wideMode && display != nullptr && processorRef.hasStandaloneTransport())
            if (auto* window = findParentComponentOfClass<juce::DocumentWindow>(); window != nullptr && window->isOnDesktop())
                window->setTopLeftPosition (window->getBounds().constrainedWithin (display->userBounds.toNearestInt()).getPosition());
       #endif
    }
    else
        resized();
}
void PluginEditor::paint (juce::Graphics& g) { g.fillAll (zenMode || zenWindow != nullptr ? zenBackdrop : ksh::ui::Palette::app); }
void PluginEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // The scaled child editor only repaints inside its own bounds.
    repaint();
}
void PluginEditor::paintOverChildren (juce::Graphics& g)
{
    using namespace ksh::ui;
    if (zenMode)
    {
        const auto bounds = nativeView->getLocalBounds().toFloat();
        // The even-odd fill covers only the area outside the curved outline.
        juce::Path corners;
        corners.setUsingNonZeroWinding (false);
        corners.addRectangle (bounds);
        corners.addRoundedRectangle (bounds, 12.0f);
        const auto transform = juce::AffineTransform::translation (nativeView->getPosition().toFloat()).followedBy (nativeView->getTransform());
        g.setColour (zenBackdrop);
        g.fillPath (corners, transform);
    }
    if (fileDragOver)
    {
        g.setColour (Palette::accent.withAlpha (0.65f));
        const auto area = (sampleDropBounds.isEmpty() ? getLocalBounds() : sampleDropBounds).toFloat().reduced (3.0f);
        g.drawRoundedRectangle (area, 6.0f, 2.0f);
        if (!sampleDropBounds.isEmpty())
        {
            g.setColour (Palette::accent.withAlpha (0.15f));
            g.fillRoundedRectangle (area, 6.0f);
        }
    }
    if (fileDropStatus.isNotEmpty())
    {
       #if JUCE_IOS
        const auto bounds = lastSafeArea.getLargestIntegerWithin();
       #else
        const auto bounds = getLocalBounds();
       #endif
        if (bounds.getWidth() <= 24 || bounds.getHeight() < 44)
            return;
        const auto fontHeight = 15.0f;
        const auto width = juce::jmin (bounds.getWidth() - 24, 440);
        const auto area = juce::Rectangle<int> (width, 34).withCentre ({ bounds.getCentreX(), bounds.getY() + 27 });
        g.setColour (Palette::app.withAlpha (0.96f));
        g.fillRoundedRectangle (area.toFloat(), 6.0f);
        g.setColour (Palette::accent.withAlpha (0.65f));
        g.drawRoundedRectangle (area.toFloat(), 6.0f, 1.0f);
        g.setColour (juce::Colours::white);
        g.setFont (font (fontHeight));
        g.drawFittedText (fileDropStatus, area.reduced (10, 0), juce::Justification::centred, 1);
    }
}

bool PluginEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (files.size() != 1 || sampleBrowser->isVisible())
        return false;
    const juce::File file (files[0]);
    return file.isDirectory() || file.hasFileExtension ("kshproject;sbb") || ksh::ui::isDrumAudioFile (file)
        || ksh::ui::swingFileType (file) == ksh::ui::SwingFileType::midi;
}

int PluginEditor::sampleTarget (int x, int y, juce::Rectangle<int>* bounds)
{
    for (auto* target = getComponentAt (x, y); target && target != this; target = target->getParentComponent())
    {
        auto* panel = dynamic_cast<ksh::ui::SoundPanel*> (target);
        if (!panel) panel = ksh::ui::ModuleView::stripPanel (*target);
        if (panel && !panel->melodic && panel->isEnabled())
        {
            auto* row = panel->getParentComponent();
            if (!row || ksh::ui::ModuleView::stripPanel (*row) != panel) row = panel;
            if (bounds) *bounds = getLocalArea (row, row->getLocalBounds());
            return panel->sampleTrack;
        }
    }
    return -1;
}

void PluginEditor::fileDragEnter (const juce::StringArray& files, int x, int y)
{
    fileDragMove (files, x, y);
}

void PluginEditor::fileDragMove (const juce::StringArray& files, int x, int y)
{
    fileDragOver = true;
    sampleDropBounds = {};
    if (files.size() == 1 && (ksh::ui::isDrumAudioFile (juce::File (files[0])) || juce::File (files[0]).isDirectory()))
        sampleTarget (x, y, &sampleDropBounds);
    repaint();
}

void PluginEditor::fileDragExit (const juce::StringArray&)
{
    fileDragOver = false;
    sampleDropBounds = {};
    repaint();
}

void PluginEditor::filesDropped (const juce::StringArray& files, int x, int y)
{
    fileDragExit (files);
    if (isInterestedInFileDrag (files))
    {
        const juce::File file (files[0]);
        if (sampleBrowser->isVisible()) return;
        const int track = sampleTarget (x, y);
        if (track >= 0 && (file.isDirectory() || ksh::ui::isDrumAudioFile (file)))
        {
            sampleBrowser->open (track, file);
            return;
        }
        if (file.isDirectory() || (nativeView->isRackOpen() && ksh::ui::isDrumAudioFile (file)))
        {
            showFileDropStatus ("Drop the sample or folder on a drum track.");
            return;
        }
        if (file.hasFileExtension ("kshproject"))
            openDroppedProject (file);
        else
            analyseFileDrop (beginFileDrop(), file, file.getFileName());
    }
}

void PluginEditor::openDroppedProject (const juce::File& file)
{
    const auto projectBusy = [] (const PluginEditor& editor)
    {
        return editor.projectFileChooser != nullptr || editor.nativeView->isProjectDialogOpen() || editor.nativeView->controller.editing()
       #if JUCE_IOS
            || editor.iosLibrary->busy()
       #endif
            ;
    };
    if (projectBusy (*this))
    {
        showFileDropStatus ("Finish the current edit or project dialog, then drop the file again.");
        return;
    }

    const auto drop = beginFileDrop();
    showFileDropStatus ({});
    const juce::Component::SafePointer<PluginEditor> safe (this);
    confirmDiscardingChanges ([safe, file, drop, projectBusy]
    {
        if (safe == nullptr || drop.request != safe->fileDropRequest)
            return;
        if (drop.document != safe->processorRef.getUiBridge().getDocumentEpoch() || projectBusy (*safe))
        {
            safe->showFileDropStatus ("The project changed. Drop the file again to open it.");
            return;
        }
        const auto complete = [safe] (juce::var result)
        {
            if (safe == nullptr)
                return;
            if (static_cast<bool> (result["success"]))
            {
                safe->nativeView->controller.refresh();
                safe->updateNativeSize();
                safe->showFileDropStatus ("Opened " + safe->processorRef.getProjectName());
            }
            else
                safe->showFileDropStatus (result["error"].toString());
        };
       #if JUCE_IOS
        safe->iosProjectAction (1, complete, file);
       #else
        juce::String error;
        const bool loaded = safe->loadProjectFile (file, error);
        complete (safe->projectOperationResult (loaded, error));
       #endif
    });
}

PluginEditor::FileDrop PluginEditor::beginFileDrop()
{
    if (fileDropCancellation != nullptr)
        fileDropCancellation->store (true, std::memory_order_relaxed);
    fileDropCancellation = std::make_shared<std::atomic<bool>> (false);
    const auto state = std::make_unique<PluginProcessor::UiState>();
    processorRef.copyNativeUiState (*state);
    showFileDropStatus ("Reading file...", true);
    return { ++fileDropRequest, state->documentEpoch, state->playback.beatsPerStep,
             processorRef.hasStandaloneTransport() ? processorRef.getStandaloneTempoBpm() : state->playback.tempo,
             state->playback.swing, state->playback.swingSubdivisionIndex };
}

void PluginEditor::analyseFileDrop (FileDrop drop, const juce::File& file, const juce::String& originalName,
                                   std::shared_ptr<juce::TemporaryFile> stagedFile)
{
    const juce::Component::SafePointer<PluginEditor> safe (this);
    const auto cancelled = fileDropCancellation;
    const bool isPreset = file.hasFileExtension ("sbb");
    if (isPreset || ksh::ui::isDrumAudioFile (file) || (stagedFile != nullptr && file.hasFileExtension ("audio")))
    {
        showFileDropStatus (isPreset ? "Reading DrumComputer preset..." : "Transcribing drums...", true);
        fileImportPool().addJob ([safe, drop, file, originalName, isPreset, cancelled, staged = std::move (stagedFile)]
        {
            if (cancelled->load (std::memory_order_relaxed))
                return;

            ProjectDrop converted;
            if (isPreset)
            {
                auto preset = ksh::ui::importDrumComputerPreset (file, originalName, drop.bpm);
                auto summary = juce::String ("Imported ") + juce::String (preset.populatedPatterns)
                             + (preset.populatedPatterns == 1 ? " pattern" : " patterns");
                if (preset.approximateTiming)
                    summary += " (timing approximated)";
                converted = { std::move (preset.projectData), preset.error, summary, preset.bpm };
            }
            else
            {
                auto drums = ksh::ui::importDrumAudio (file, originalName, drop.bpm, cancelled.get());
                auto summary = juce::String ("Transcribed ") + juce::String (drums.bars)
                             + (drums.bars == 1 ? " bar" : " bars") + ", " + juce::String (drums.hits) + " hits";
                if (!drums.estimatedTempo)
                    summary += " (current tempo)";
                converted = { std::move (drums.projectData), drums.error, summary, drums.estimatedTempo ? std::optional<double> (drums.bpm) : std::nullopt };
            }
            if (cancelled->load (std::memory_order_relaxed))
                return;

            juce::MessageManager::callAsync ([safe, drop, cancelled, result = std::move (converted)] () mutable
            {
                if (!cancelled->load (std::memory_order_relaxed) && safe != nullptr)
                    safe->completeProjectDrop (drop, std::move (result));
            });
        });
        return;
    }

    const auto type = ksh::ui::swingFileType (file);
    if (type != ksh::ui::SwingFileType::midi)
    {
        showFileDropStatus ("Drop a KSH project, DrumComputer preset, MIDI file, or drum recording.");
        return;
    }

    showFileDropStatus ("Reading groove...", true);
    const auto referenceBpm = processorRef.hasStandaloneTransport() ? drop.bpm : 120.0;
    fileImportPool().addJob ([safe, drop, file, fileType = *type, referenceBpm, cancelled, staged = std::move (stagedFile)]
    {
        if (cancelled->load (std::memory_order_relaxed))
            return;

        const auto result = ksh::ui::analyseSwingFile (file, fileType, drop.beatsPerStep, referenceBpm, cancelled.get());
        if (cancelled->load (std::memory_order_relaxed))
            return;

        juce::MessageManager::callAsync ([safe, drop, cancelled, result]
        {
            if (!cancelled->load (std::memory_order_relaxed) && safe != nullptr)
                safe->completeSwingDrop (drop, result);
        });
    });
}

void PluginEditor::completeProjectDrop (FileDrop drop, ProjectDrop converted)
{
    if (drop.request != fileDropRequest)
        return;
    if (converted.error.isNotEmpty())
    {
        showFileDropStatus (converted.error);
        return;
    }
    if (drop.document != processorRef.getUiBridge().getDocumentEpoch())
    {
        showFileDropStatus ("The project changed. Drop the file again to import it.");
        return;
    }

    showFileDropStatus ({});
    const juce::Component::SafePointer<PluginEditor> safe (this);
    confirmDiscardingChanges ([safe, drop, result = std::move (converted)]
    {
        if (safe == nullptr || drop.request != safe->fileDropRequest)
            return;
        auto& processor = safe->processorRef;
        const bool busy = safe->projectFileChooser != nullptr || safe->nativeView->isProjectBrowserOpen()
       #if JUCE_IOS
                       || safe->iosLibrary->busy()
       #endif
            ;
        if (drop.document != processor.getUiBridge().getDocumentEpoch() || safe->nativeView->controller.editing() || busy)
        {
            safe->showFileDropStatus ("Finish the current project operation and drop the file again.");
            return;
        }
        if (!processor.loadStateFromData (result.data.data(), static_cast<int> (result.data.size()), true))
        {
            safe->showFileDropStatus ("Couldn't open the converted KSH project.");
            return;
        }

        safe->nativeView->controller.refresh();
        safe->updateNativeSize();

        auto status = result.summary;
        if (result.bpm)
            status += juce::String::fromUTF8 ("  ·  ") + juce::String (*result.bpm, 1)
                    + (processor.hasStandaloneTransport() ? " BPM" : " BPM in preset");
        safe->showFileDropStatus (status);
    });
}

void PluginEditor::completeSwingDrop (FileDrop drop, const ksh::ui::SwingImportResult& result)
{
    if (drop.request != fileDropRequest)
        return;
    if (result.error.isNotEmpty() || (! result.bpm && ! result.swing))
    {
        showFileDropStatus (result.error.isNotEmpty() ? result.error : "Couldn't find a consistent swing pattern.");
        return;
    }

    auto& controller = nativeView->controller;
    const auto currentState = std::make_unique<PluginProcessor::UiState>();
    processorRef.copyNativeUiState (*currentState);
    const auto& current = *currentState;
    const bool applyTempo = result.bpm.has_value() && processorRef.hasStandaloneTransport();
    const auto tempoChange = applyTempo ? std::abs (processorRef.getStandaloneTempoBpm() - *result.bpm) : 0.0;
    if (drop.document != current.documentEpoch || controller.editing()
        || std::abs (drop.beatsPerStep - current.playback.beatsPerStep) > 0.00001
        || (result.swing && (drop.swing != current.playback.swing || drop.target != current.playback.swingSubdivisionIndex))
        || (applyTempo && std::abs (drop.bpm - processorRef.getStandaloneTempoBpm()) > 0.01))
    {
        showFileDropStatus ("Groove controls changed. Drop the file again to apply it.");
        return;
    }

    controller.begin ("Match file groove", result.swing ? juce::String ("swing") : juce::String());
    if (result.swing)
    {
        if (result.swing->amount != current.playback.swing)
            controller.command ("swing", { result.swing->amount });
        if (result.swing->amount > 0 && result.swing->target != current.playback.swingSubdivisionIndex)
            controller.command ("swing_subdivision", { result.swing->target });
    }
    if (tempoChange > 0.01)
        controller.command ("standalone_tempo", { *result.bpm });
    controller.commit();

    juce::String status = "Swing unclear";
    if (result.swing)
    {
        const int target = static_cast<int> (ksh::swingSubdivisionValueForIndex (result.swing->target));
        if (result.swing->amount == 0)
            status = current.playback.swing == 0 ? "No swing detected in dropped file" : "Dropped file set swing to 0%";
        else
            status = "Swing matched (" + juce::String (target) + "x)";
    }
    if (result.bpm)
        status += juce::String::fromUTF8 ("  ·  ") + juce::String (*result.bpm, 1) + (applyTempo ? " BPM" : " BPM in file");
    showFileDropStatus (status);
}

void PluginEditor::showFileDropStatus (const juce::String& message, bool pending)
{
    fileDropStatus = message;
    if (pending || message.isEmpty())
        fileDropStatusTimer.stopTimer();
    else
    {
        fileDropStatusTimer.startTimer (3600);
        juce::AccessibilityHandler::postAnnouncement (message, juce::AccessibilityHandler::AnnouncementPriority::low);
    }
    repaint();
}

void PluginEditor::mouseDown (const juce::MouseEvent& event)
{
    // Include the margins around the scaled editor in standalone/mobile layouts.
    if (nativeView != nullptr && nativeView->isVisible())
        nativeView->mouseDown (event);
}
void PluginEditor::resized()
{
   #if JUCE_IOS
    updateViewport (ksh::iosSafeArea (*this));
   #else
    auto available = getLocalBounds().toFloat();
   #if JUCE_MAC
    if (nativeView != nullptr && (nativeView->layout.tallMode || nativeView->layout.wideMode) && !processorRef.hasStandaloneTransport())
        if (auto* parent = getParentComponent(); parent != nullptr && !parent->getLocalBounds().isEmpty())
            available = available.getIntersection (getLocalArea (parent, parent->getLocalBounds().toFloat()));
   #endif
    updateViewport (available);
   #endif
}

#if JUCE_MAC
void PluginEditor::parentSizeChanged()
{
    if (nativeView != nullptr && (nativeView->layout.tallMode || nativeView->layout.wideMode) && !processorRef.hasStandaloneTransport())
    {
        const juce::ScopedValueSetter<bool> updating (updatingNativeSize, true);
        resized();
    }
}
#endif

void PluginEditor::layoutForKeyboard (juce::TextEditor* field, juce::Rectangle<float> safe, juce::Rectangle<float> keyboard)
{
    keyboard = safe.getIntersection (keyboard);
    if (keyboard.isEmpty()) field = nullptr;
    auto* browser = field ? field->findParentComponentOfClass<ksh::ui::ProjectBrowser>() : nullptr;
    if (typingBrowser != nullptr && typingBrowser != browser)
        typingBrowser->setKeyboardArea ({}, nullptr);
    typingBrowser = browser;

    // Keep each editor at its original scale. Moving its top-level content
    // keeps the field, its framing and all JUCE hit tests in the same space.
    juce::Component* view = browser ? nullptr : field;
    while (view && view->getParentComponent() != this)
        view = view->getParentComponent();
    if (shiftedView != view)
    {
        if (shiftedView != nullptr) shiftedView->setTransform (restingTransform);
        shiftedView = view;
        keyboardShift = 0;
        if (view) restingTransform = view->getTransform();
    }
    if (browser)
    {
        browser->setKeyboardArea (browser->getLocalArea (this, keyboard).getSmallestIntegerContainer(), field);
        return;
    }
    if (!view) return;

    const auto original = getLocalArea (field, field->getLocalBounds().toFloat()).translated (0, -keyboardShift);
    float shift = 0;
    if (original.expanded (0, 8).intersects (keyboard))
    {
        const float up = keyboard.getY() - 12 - original.getBottom();
        const float down = keyboard.getBottom() + 12 - original.getY();
        const bool fitsBelow = original.getBottom() + down <= safe.getBottom();
        shift = fitsBelow && (down < -up || original.getY() + up < safe.getY())
                  ? down : std::max (up, safe.getY() - original.getY());
    }
    if (std::abs (shift - keyboardShift) > 0.01f)
    {
        keyboardShift = shift;
        view->setTransform (restingTransform.translated (0, shift));
    }
}

void PluginEditor::updateViewport (juce::Rectangle<float> available)
{
    if (!nativeView)
        return;
   #if JUCE_IOS
    if (lastSafeArea != available && fileDropStatus.isNotEmpty())
        repaint();
    lastSafeArea = available;
    if (!available.isEmpty())
        layoutNativeView (available, isIPhone);
    nativeView->setVisible (!available.isEmpty() && !(portraitView && portraitView->isVisible()));
    if (available.isEmpty() && portraitView) portraitView->setVisible (false);
   #else
    if (!available.isEmpty())
        layoutNativeView (available, false);
   #endif
}

void PluginEditor::layoutNativeView (juce::Rectangle<float> available, bool onPhone)
{
   #if JUCE_IOS
    layoutForKeyboard (nullptr, {}, {});
   #endif
    if (onPhone && fitViewport && available.getHeight() > available.getWidth())
    {
        // Only an untouched starter bank may change on first layout.
        if (!nativeView->layout.compactOnPhone)
            nativeView->setCompactViewport (true, 814, 409, true, 0, 1, true);
        if (!portraitView)
        {
            portraitView = std::make_unique<ksh::ui::PortraitEditor> (*nativeView);
            addChildComponent (*portraitView);
        }
        const auto bounds = available.getSmallestIntegerContainer();
        portraitView->setBounds (bounds);
        portraitView->activate();
        nativeView->setVisible (false);
        sampleBrowser->portraitPhone = true;
        sampleBrowser->setTransform ({});
        sampleBrowser->setBounds (bounds);
        if (sampleBrowser->isVisible()) sampleBrowser->toFront (false);
        return;
    }
    if (portraitView && portraitView->active())
    {
        sampleBrowser->portraitPhone = false;
        portraitView->deactivate();
        nativeView->setVisible (true);
    }
    const bool hostedTablet = usesHostedTabletViewport();
   #if JUCE_IOS
    constexpr bool mobile = true;
   #else
    const bool mobile = fitViewport || hostedTablet;
   #endif
    constexpr int compactMinWidth = 814, compactMinHeight = 390, compactMaxHeight = 500;
    const bool shortLandscape = available.getWidth() >= available.getHeight()
        && available.getHeight() <= compactMaxHeight && (hostedTablet || available.getWidth() <= 1100.0f);
    // Below half the full layout width, compact keeps controls larger in tall AUv3 panes.
    const bool narrowTablet = hostedTablet && available.getWidth() < ksh::ui::Layout::fullWidth / 2.0f;
    const bool pinned = (hostedTablet || (onPhone && processorRef.wrapperType == juce::AudioProcessor::wrapperType_AudioUnitv3))
        && nativeView->samplePreferences().getBoolValue ("alwaysShowPlugin", false);
    const bool compact = mobile && (shortLandscape || narrowTablet || pinned);
    if (compact && hostedTablet && juce::jmin (available.getWidth(), available.getHeight()) > 12.0f)
        available = available.reduced (6.0f);
    if (compact && onPhone)
    {
        // Leave room for the system gesture strip on home-button phones.
        const float topInset = available.getHeight() <= 375.0f && available.getY() < 1.0f ? 20.0f : 10.0f;
        available.removeFromTop (topInset);
        // Centre within the full viewport without crossing either edge of the safe area.
        const float centreY = getLocalBounds().toFloat().getCentreY();
        const float halfHeight = juce::jmin (centreY - available.getY(), available.getBottom() - centreY);
        if (halfHeight > 0.0f)
            available = available.withY (centreY - halfHeight).withHeight (2.0f * halfHeight);
    }
    int compactWidth = juce::jmax (compactMinWidth, juce::roundToInt (available.getWidth()));
    int compactHeight = juce::jlimit (compactMinHeight, compactMaxHeight, juce::roundToInt (available.getHeight()));
    if (compact && hostedTablet)
    {
        if (pinned && !shortLandscape)
            compactHeight = std::max (compactMinHeight, juce::roundToInt (available.getHeight()));
        if (shortLandscape)
            compactHeight = juce::jmin (compactMaxHeight, juce::jmax (compactHeight,
                juce::roundToInt (available.getHeight() * static_cast<float> (compactWidth) / available.getWidth())));
        // Give the grid the full host width at the same scale as the controls.
        const float compactScale = juce::jmin (available.getWidth() / static_cast<float> (compactWidth),
                                               available.getHeight() / static_cast<float> (compactHeight));
        compactWidth = juce::roundToInt (available.getWidth() / compactScale);
    }
    const float compactScale = juce::jmin (available.getWidth() / static_cast<float> (compactWidth),
                                           available.getHeight() / static_cast<float> (compactHeight));
    nativeView->setCompactViewport (compact, compactWidth, compactHeight, onPhone, available.getWidth(), compactScale);
    const bool portrait = mobile && !compact && !onPhone && processorRef.hasStandaloneTransport()
        && available.getHeight() > available.getWidth()
        && (juce::Desktop::getInstance().getCurrentOrientation() & (juce::Desktop::upright | juce::Desktop::upsideDown)) != 0;
    // Keep the toolbar and inspector scale while the layout distributes extra portrait height.
    const int portraitHeight = portrait ? juce::roundToInt (ksh::ui::Layout::fullWidth
        * std::min (1.5f, available.getHeight() / available.getWidth())) : 0;
    nativeView->setTabletPortraitHeight (portraitHeight);
    const auto& layout = nativeView->layout;
    const int nativeWidth = juce::roundToInt (layout.width()), nativeHeight = juce::roundToInt (layout.height());
    const float width = static_cast<float> (nativeWidth), height = static_cast<float> (nativeHeight);
    const float fitScale = juce::jmin (available.getWidth() / width, available.getHeight() / height);
    const bool centered = zenMode || zenWindow != nullptr;
    const float scale = centered ? juce::jmin (fitScale, ksh::ui::UiScale::factor (processorRef.getProjectUiScalePercent())) : fitScale;
    if (zenMode)
        nativeView->setZenScaleLimit (static_cast<int> (std::floor (fitScale / ksh::ui::UiScale::baseline * 100.0f)));
    const int percent = juce::jlimit (ksh::ui::UiScale::minimumPercent, ksh::ui::UiScale::maximumPercent, juce::roundToInt (scale / ksh::ui::UiScale::baseline * 100));
    if (!centered && !mobile && !updatingNativeSize && available == getLocalBounds().toFloat()
        && percent != processorRef.getUserUiScalePercent())
        processorRef.setProjectUiScalePercent (percent);
    const auto offset = (centered || mobile) ? available.getCentre() - juce::Point<float> (width * scale, height * scale) * 0.5f : available.getPosition();
    nativeView->setTransform (juce::AffineTransform::scale (scale).translated (offset));
    nativeView->setBounds (0, 0, nativeWidth, nativeHeight);
    if (sampleBrowser)
    {
        sampleBrowser->setTransform (nativeView->getTransform());
        sampleBrowser->setBounds (nativeView->mainContentBounds());
    }
}

void PluginEditor::confirmDiscardingChanges (std::function<void()> proceed)
{
    if (!processorRef.isDocumentModified())
    {
        proceed();
        return;
    }

    nativeView->confirmDiscardingChanges (std::move (proceed));
}

juce::File PluginEditor::getDefaultProjectsDirectory() const
{
   #if JUCE_IOS
    return iosLibrary->directory();
   #else
    return getLocalProjectsDirectory();
   #endif
}

juce::File PluginEditor::getLocalProjectsDirectory() const
{
   #if JUCE_IOS
    return iosLibrary->localDirectory();
   #elif JUCE_MAC
    return ksh::MacProjectFiles::documentsDirectory().getChildFile ("ofsound").getChildFile ("KSH");
   #else
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile ("ofsound")
        .getChildFile ("KSH");
   #endif
}

ksh::ui::ProjectBrowser::StorageLocations PluginEditor::projectStorageLocations()
{
    ksh::ui::ProjectBrowser::StorageLocations storage;
   #if JUCE_IOS
    storage.projectsName = iosLibrary->localLabel (processorRef.hasStandaloneTransport());
    storage.separateLibraryFolders = true;
    if (const auto folder = iosLibrary->directory(); folder != iosLibrary->localDirectory())
        storage.cloudFolder = folder;
   #elif JUCE_MAC
    storage.projectsName = "Documents / ofsound / KSH";
    storage.cloudFolder = ksh::MacProjectFiles::iCloudDriveDirectory();
    const juce::Component::SafePointer<PluginEditor> safe (this);
    storage.chooseCloudFolder = [safe, cloud = storage.cloudFolder] (auto done)
    {
        if (safe == nullptr || safe->projectFileChooser != nullptr)
        {
            done ({});
            return;
        }
        auto start = cloud.isDirectory() ? cloud : ksh::MacProjectFiles::documentsDirectory();
        if (const auto library = ksh::MacProjectFiles::iCloudLibraryDirectory(); library != juce::File())
        {
            const auto projects = library.getChildFile ("Projects");
            start = projects.isDirectory() ? projects : library;
        }
        safe->projectFileChooser = std::make_unique<juce::FileChooser> ("Choose a project folder in iCloud Drive", start, juce::String(), true);
        safe->projectFileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [safe, complete = std::move (done)] (const juce::FileChooser& chooser)
            {
                if (safe == nullptr) return;
                const auto selected = chooser.getResult();
                safe->projectFileChooser.reset();
                complete (selected);
            });
    };
   #endif
    return storage;
}

juce::Array<juce::File> PluginEditor::getSiblingProjectFiles (const juce::File& currentProjectFile) const
{
    const auto directory = currentProjectFile != juce::File() ? currentProjectFile.getParentDirectory()
        : projectBrowseFolder != juce::File() ? projectBrowseFolder : getDefaultProjectsDirectory();
    auto files = getProjectFiles (directory);
    std::sort (files.begin(), files.end(), [] (const juce::File& left, const juce::File& right)
    {
        const auto order = left.getFileName().compareNatural (right.getFileName(), true);
        return order == 0 ? left.getFullPathName() < right.getFullPathName() : order < 0;
    });
    return files;
}

juce::Array<juce::File> PluginEditor::getProjectFiles (const juce::File& directory) const
{
   #if JUCE_IOS
    return iosLibrary->files (directory);
   #else
    return directory.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false, "*.kshproject");
   #endif
}

juce::String PluginEditor::getCurrentProjectFileName() const
{
    return processorRef.getProjectFile().getFileName();
}

juce::var PluginEditor::projectOperationResult (const bool success,
    const juce::String& errorMessage) const
{
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("success", success ? 1 : 0);
    object->setProperty ("error", errorMessage);

    if (success)
    {
        object->setProperty ("projectName", processorRef.getProjectName());
        object->setProperty ("projectDescription", processorRef.getProjectDescription());
        object->setProperty ("projectAuthor", processorRef.getProjectAuthor());
        object->setProperty ("projectCreatedAt", processorRef.getProjectCreatedAt());
        object->setProperty ("projectModifiedAt", processorRef.getProjectModifiedAt());
        object->setProperty ("projectFileName", getCurrentProjectFileName());
        object->setProperty ("projectUiScalePercent", processorRef.getProjectUiScalePercent());
    }

    return juce::var (object.release());
}

bool PluginEditor::loadProjectFile (const juce::File& file, juce::String& errorMessage)
{
    if (!file.existsAsFile())
    {
        errorMessage = "That project file no longer exists.";
        return false;
    }

    const auto size = file.getSize();
    if (size <= 0 || size > maximumProjectBytes)
    {
        errorMessage = "The selected file is empty or too large to be a KSH project.";
        return false;
    }

    juce::MemoryBlock data;
    if (!file.loadFileAsData (data))
    {
        errorMessage = "The project file could not be read.";
        return false;
    }

    return loadProjectData (file, data, errorMessage);
}

static juce::String projectFingerprint (const juce::MemoryBlock& data)
{
   #if JUCE_MAC
    return ksh::MacProjectFiles::digest (data);
   #elif JUCE_IOS
    juce::ignoreUnused (data); // IOSProjectLibrary tracks the coordinated read.
    return {};
   #else
    return data.toBase64Encoding();
   #endif
}

bool PluginEditor::loadProjectData (const juce::File& file, const juce::MemoryBlock& data, juce::String& errorMessage)
{
    bool unsupportedVersion = false;
    const auto parsed = ksh::parsePersistencePayload (
        std::string_view (static_cast<const char*> (data.getData()), data.getSize()), &unsupportedVersion);
    if (!parsed.has_value())
    {
        errorMessage = unsupportedVersion ? "This project needs a compatible version of KSH. The project file was kept intact."
                                          : "The selected file is not a KSH project.";
        return false;
    }

    if (!processorRef.loadStateFromData (data.getData(), static_cast<int> (data.getSize())))
    {
        errorMessage = "The project file is damaged or was saved by an incompatible version of KSH.";
        return false;
    }

    processorRef.setProjectFile (file, projectFingerprint (data));

    if (!parsed->contains ("projectName"))
    {
        processorRef.setProjectMetadata (file.getFileNameWithoutExtension(),
            {},
            {},
            {});
    }
    else if (processorRef.getProjectName() == "Untitled Project"
             && file.getFileNameWithoutExtension().isNotEmpty()
             && file.getFileNameWithoutExtension() != "Untitled Project")
    {
        processorRef.setProjectMetadata (file.getFileNameWithoutExtension(),
            processorRef.getProjectDescription(),
            processorRef.getProjectCreatedAt(),
            processorRef.getProjectModifiedAt());
    }

    processorRef.markDocumentClean();
    return true;
}

bool PluginEditor::writeProjectFile (const juce::File& file, const juce::MemoryBlock& data,
                                     bool createOnly, juce::String& errorMessage)
{
    if (!createOnly)
    {
        const auto baseline = processorRef.projectBaselineFor (file);
       #if JUCE_MAC
        const auto result = ksh::MacProjectFiles::replace (file, data, baseline);
        errorMessage = result.getErrorMessage();
        return result.wasOk();
       #else
        juce::MemoryBlock previous;
        if (baseline.isEmpty() || file.getSize() > maximumProjectBytes || !file.loadFileAsData (previous)
            || projectFingerprint (previous) != baseline)
        {
            errorMessage = "This project changed elsewhere or could not be verified. Use Save As to keep your edits.";
            return false;
        }
       #endif
    }
    if (file.getParentDirectory().createDirectory().failed())
    {
        errorMessage = "The project folder could not be created.";
        return false;
    }

    juce::TemporaryFile temporaryFile (file);
    if (!temporaryFile.getFile().replaceWithData (data.getData(), data.getSize()))
    {
        errorMessage = "The project file could not be written.";
        return false;
    }
    if (createOnly)
    {
       #if JUCE_MAC
        if (::renamex_np (temporaryFile.getFile().getFullPathName().toRawUTF8(), file.getFullPathName().toRawUTF8(), RENAME_EXCL) == 0)
            return true;
       #elif JUCE_LINUX || JUCE_BSD
        // Publish the completed file only if the destination is still unoccupied.
        if (::link (temporaryFile.getFile().getFullPathName().toRawUTF8(), file.getFullPathName().toRawUTF8()) == 0)
            return true;
       #else
        if (!file.exists() && temporaryFile.getFile().moveFileTo (file))
            return true;
       #endif
        errorMessage = file.exists() ? "That project name is already in use." : "The project file could not be created.";
        return false;
    }
    if (temporaryFile.overwriteTargetFileWithTemporary())
        return true;
    errorMessage = "The project file could not be written.";
    return false;
}

void PluginEditor::saveCurrentProject (bool saveAs)
{
    if (nativeView->isProjectBrowserOpen())
        return;
    nativeView->controller.commit();
    nativeView->projectAction (saveAs ? 5 : 2);
}

void PluginEditor::saveProject (std::function<void (juce::var)> complete)
{
    if (projectFileChooser != nullptr || nativeView->isProjectBrowserOpen())
        return;
    const auto file = processorRef.getProjectFile();
   #if JUCE_IOS
    const bool hasDestination = file != juce::File();
   #else
    const bool hasDestination = file.existsAsFile();
   #endif
    if (hasDestination)
        saveProjectTo (file, { processorRef.getProjectName(), processorRef.getProjectAuthor(), processorRef.getProjectDescription() },
                       false, std::move (complete));
    else
        showSaveProjectDialog ({ processorRef.getProjectName(), processorRef.getProjectDescription() }, std::move (complete));
}

void PluginEditor::saveProjectTo (const juce::File& file, const ksh::ui::ProjectBrowser::Details& details,
                                  bool createOnly, std::function<void (juce::var)> complete)
{
    if (processorRef.hasRejectedHostState())
    {
        complete (projectOperationResult (false, "KSH could not restore this session. Choose New or Load before saving another project."));
        return;
    }
   #if JUCE_IOS
    if (iosLibrary->busy())
    {
        complete (projectOperationResult (false, "A project operation is already open."));
        return;
    }
    iosOperationEpoch = processorRef.getUiBridge().getDocumentEpoch();
    const auto epoch = iosOperationEpoch;
    const auto revision = processorRef.getUiBridge().getRevision();
   #endif
    const auto now = juce::Time::getCurrentTime().toISO8601 (true);
    const auto created = processorRef.getProjectCreatedAt().isEmpty() ? now : processorRef.getProjectCreatedAt();
    auto snapshot = processorRef.enginePersistenceState();
    snapshot["projectName"] = details.name.toStdString();
    snapshot["projectAuthor"] = details.author.toStdString();
    snapshot["projectDescription"] = details.description.toStdString();
    snapshot["projectCreatedAt"] = created.toStdString();
    snapshot["projectModifiedAt"] = now.toStdString();
    const auto text = snapshot.dump();
    juce::MemoryBlock data (text.data(), text.size());
   #if JUCE_IOS
    const juce::Component::SafePointer<PluginEditor> safe (this);
    iosLibrary->save (file, std::move (data), createOnly,
        [safe, epoch, revision, details, created, now, completion = std::move (complete)] (ksh::IOSProjectLibrary::Result result)
    {
        if (safe == nullptr) return;
        auto& processor = safe->processorRef;
        bool success = !result.cancelled && result.error.isEmpty();
        if (success && epoch != processor.getUiBridge().getDocumentEpoch())
        {
            result.error = "The project changed while saving.";
            success = false;
        }
        if (success)
        {
            safe->iosLibrary->acceptFile (result.file);
            processor.setProjectFile (result.file);
            if (revision == processor.getUiBridge().getRevision())
            {
                processor.setProjectMetadata (details.name, details.description, created, now, details.author);
                processor.markDocumentClean();
            }
        }
        completion (safe->projectOperationResult (success, result.error));
    });
   #else
    juce::String error;
    const bool saved = writeProjectFile (file, data, createOnly, error);
    if (saved)
    {
        processorRef.setProjectMetadata (details.name, details.description, created, now, details.author);
        processorRef.setProjectFile (file, projectFingerprint (data));
        processorRef.markDocumentClean();
    }
    complete (projectOperationResult (saved, error));
   #endif
}

void PluginEditor::showSaveProjectDialog (const juce::Array<juce::var>& args,
                                          std::function<void (juce::var)> complete)
{
    if (projectFileChooser != nullptr || nativeView->isProjectBrowserOpen()) return;
    const juce::Component::SafePointer<PluginEditor> safe (this);
    const auto epoch = processorRef.getUiBridge().getDocumentEpoch();
    const auto current = processorRef.getProjectFile();
    auto name = args.size() > 0 ? args[0].toString().trim() : processorRef.getProjectName();
    if (name.isEmpty()) name = "Untitled Project";
    const auto description = args.size() > 1 ? args[1].toString() : processorRef.getProjectDescription();
    nativeView->showProjectBrowser (getLocalProjectsDirectory(), current,
        ksh::ui::ProjectBrowser::Details { name, processorRef.getProjectAuthor(), description },
        [this] (const juce::File& folder) { return getProjectFiles (folder); },
        [safe, epoch, current, projectComplete = std::move (complete)] (const juce::File& file, const ksh::ui::ProjectBrowser::Details& details,
                                                                       ksh::ui::ProjectBrowser::Completion done)
        {
            if (safe == nullptr) return;
            if (epoch != safe->processorRef.getUiBridge().getDocumentEpoch())
            {
                done ("The project changed. Close this window and try again.");
                return;
            }
            safe->saveProjectTo (file, details, file != current,
                                 finishBrowserOperation (std::move (done), projectComplete, "The project could not be saved."));
        }, {}, false, {}, projectBrowseFolder, projectStorageLocations());
}

void PluginEditor::showLoadProjectDialog (std::function<void (juce::var)> complete)
{
    if (projectFileChooser != nullptr || nativeView->isProjectBrowserOpen()) return;
    const juce::Component::SafePointer<PluginEditor> safe (this);
    const auto epoch = processorRef.getUiBridge().getDocumentEpoch();
    const auto revision = processorRef.getUiBridge().getRevision();
   #if JUCE_IOS
    auto readDetails = [this] (const juce::File& file, auto done)
    {
        iosLibrary->readPreview (file, [completePreview = std::move (done)] (ksh::IOSProjectLibrary::Result result)
        {
            completePreview (result.error.isEmpty() ? projectBrowserDetails (result.file, result.data) : std::nullopt);
        });
    };
   #else
    auto readDetails = [] (const juce::File& file, auto done)
    {
        const auto size = file.getSize();
        juce::MemoryBlock data;
        done (size > 0 && size <= maximumProjectBytes && file.loadFileAsData (data)
                  ? projectBrowserDetails (file, data) : std::nullopt);
    };
   #endif
    nativeView->showProjectBrowser (getLocalProjectsDirectory(), processorRef.getProjectFile(), std::nullopt,
        [this] (const juce::File& folder) { return getProjectFiles (folder); },
        [safe, epoch, revision, complete] (const juce::File& file, const ksh::ui::ProjectBrowser::Details&,
                                           ksh::ui::ProjectBrowser::Completion done)
        {
            if (safe == nullptr) return;
            if (epoch != safe->processorRef.getUiBridge().getDocumentEpoch() || revision != safe->processorRef.getUiBridge().getRevision())
            {
                done ("The project changed while browsing. Close this window and try again.");
                return;
            }
            auto finish = finishBrowserOperation (std::move (done), complete, "The project could not be opened.");
           #if JUCE_IOS
            safe->iosProjectAction (1, std::move (finish), file);
           #else
            juce::String error;
            const bool loaded = safe->loadProjectFile (file, error);
            finish (safe->projectOperationResult (loaded, error));
           #endif
        },
        [safe, complete] { if (safe != nullptr) safe->confirmDiscardingChanges ([safe, complete]
            { if (safe != nullptr) safe->showExternalProjectDialog (complete); }); }, processorRef.isDocumentModified(),
        std::move (readDetails), projectBrowseFolder, projectStorageLocations());
}

void PluginEditor::showExternalProjectDialog (
    std::function<void (juce::var)> complete)
{
   #if JUCE_IOS
    iosProjectAction (1, std::move (complete));
   #else
    const auto currentProjectFile = processorRef.getProjectFile();
    if (projectFileChooser != nullptr || nativeView->isProjectBrowserOpen())
    {
        complete (projectOperationResult (false, "A project dialog is already open."));
        return;
    }

    auto start = currentProjectFile;
    if (!start.existsAsFile())
    {
        start = getDefaultProjectsDirectory();
        start.createDirectory();
    }
    projectFileChooser = std::make_unique<juce::FileChooser> (
        "Load KSH Project", start, "*.kshproject", true);
    const juce::Component::SafePointer<PluginEditor> safeThis (this);
    projectFileChooser->launchAsync (
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safeThis, completion = std::move (complete)] (const juce::FileChooser& chooser) mutable {
            if (safeThis == nullptr)
                return;

            const auto file = chooser.getResult();
            safeThis->projectFileChooser.reset();
            if (file == juce::File())
            {
                completion (safeThis->projectOperationResult (false));
                return;
            }

            juce::String error;
            const auto loaded = safeThis->loadProjectFile (file, error);
            completion (safeThis->projectOperationResult (loaded, error));
        });
   #endif
}

void PluginEditor::createNewProject (
    std::function<void (juce::var)> complete)
{
   #if JUCE_IOS
    if (iosLibrary->busy())
    {
        complete (projectOperationResult (false, "Close the open project operation first."));
        return;
    }
   #endif
    if (projectFileChooser != nullptr || nativeView->isProjectBrowserOpen())
    {
        complete (projectOperationResult (false, "Close the open project dialog first."));
        return;
    }

    if (const auto currentProjectFile = processorRef.getProjectFile(); currentProjectFile != juce::File())
        projectBrowseFolder = currentProjectFile.getParentDirectory();
    const auto defaultFile = ksh::ui::ProjectBrowser::defaultFile (nativeView->samplePreferences());
    if (defaultFile.existsAsFile())
    {
        juce::MemoryBlock data;
        if (defaultFile.getSize() > maximumProjectBytes || !defaultFile.loadFileAsData (data) || !processorRef.newFromTemplate (data))
        {
            complete (projectOperationResult (false, "The default template could not be loaded. Use Save As to replace it or restore the factory default."));
            return;
        }
    }
    else
    {
        if (nativeView->layout.compactOnPhone)
            processorRef.setStarterLayout (true, false, portraitView && portraitView->active());
        processorRef.resetProject();
    }
    nativeView->resetPhoneTrackLayout();
    processorRef.setProjectFile ({});
    complete (projectOperationResult (true));
}

void PluginEditor::restorePreviousProject (std::function<void (juce::var)> complete)
{
    if (projectFileChooser != nullptr || nativeView->isProjectBrowserOpen()
       #if JUCE_IOS
        || iosLibrary->busy()
       #endif
    )
    {
        complete (projectOperationResult (false, "Close the open project operation first."));
        return;
    }

    const bool restored = processorRef.restorePreviousProject();
    if (restored)
        processorRef.setProjectFile ({});
    complete (projectOperationResult (restored, restored ? juce::String() : "There is no previous project to restore."));
}

void PluginEditor::cycleProject (
    const int direction,
    std::function<void (juce::var)> complete)
{
    const auto currentProjectFile = processorRef.getProjectFile();
    const auto files = getSiblingProjectFiles (currentProjectFile);

    if (files.isEmpty())
    {
        complete (projectOperationResult (false, "No saved projects were found in this folder."));
        return;
    }

    const auto currentIndex = files.indexOf (currentProjectFile);
    int nextIndex = 0;

    if (currentIndex < 0)
    {
        nextIndex = direction < 0 ? files.size() - 1 : 0;
    }
    else
    {
        nextIndex = currentIndex + (direction < 0 ? -1 : 1);

        if (nextIndex < 0)
            nextIndex = files.size() - 1;
        else if (nextIndex >= files.size())
            nextIndex = 0;
    }

    if (currentIndex >= 0 && nextIndex == currentIndex)
    {
        complete (projectOperationResult (false));
        return;
    }

   #if JUCE_IOS
    iosProjectAction (1, std::move (complete), files[nextIndex]);
   #else
    juce::String error;
    const auto loaded = loadProjectFile (files[nextIndex], error);
    complete (projectOperationResult (loaded, error));
   #endif
}

#if JUCE_IOS
void PluginEditor::iosProjectAction (int action, std::function<void (juce::var)> done, juce::File target)
{
    if (iosLibrary->busy())
    {
        done (projectOperationResult (false, "A project operation is already open."));
        return;
    }
    iosOperationEpoch = processorRef.getUiBridge().getDocumentEpoch();
    const auto epoch = iosOperationEpoch;
    const auto revision = processorRef.getUiBridge().getRevision();
    const juce::Component::SafePointer<PluginEditor> safe (this);
    if (action == 1)
    {
        auto loaded = [safe, epoch, revision, complete = std::move (done)] (ksh::IOSProjectLibrary::Result result) {
            if (safe == nullptr) return;
            juce::String error = result.error;
            bool success = false;
            if (!result.cancelled && error.isEmpty())
            {
                if (epoch != safe->processorRef.getUiBridge().getDocumentEpoch()
                    || revision != safe->processorRef.getUiBridge().getRevision())
                    error = "The project changed while opening the file. Please open it again.";
                else
                    success = safe->loadProjectData (result.file, result.data, error);
                if (success) safe->iosLibrary->acceptFile (result.file);
            }
            complete (safe->projectOperationResult (success, error));
        };
        if (target == juce::File()) iosLibrary->chooseOpen (*this, std::move (loaded));
        else iosLibrary->read (target, std::move (loaded));
        return;
    }
    auto snapshot = processorRef.enginePersistenceState();
    const auto now = juce::Time::getCurrentTime().toISO8601 (true);
    if (processorRef.getProjectCreatedAt().isEmpty()) snapshot["projectCreatedAt"] = now.toStdString();
    snapshot["projectModifiedAt"] = now.toStdString();
    const auto text = snapshot.dump();
    iosLibrary->share (*this, processorRef.getProjectName(), juce::MemoryBlock (text.data(), text.size()),
        [safe, epoch, complete = std::move (done)] (ksh::IOSProjectLibrary::Result result)
    {
        if (safe == nullptr) return;
        if (epoch != safe->processorRef.getUiBridge().getDocumentEpoch() && !result.cancelled && result.error.isEmpty())
            result.error = "The project changed while sharing.";
        complete (safe->projectOperationResult (!result.cancelled && result.error.isEmpty(), result.error));
    });
}
#endif
