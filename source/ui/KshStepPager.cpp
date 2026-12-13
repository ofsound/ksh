#include "KshStepPager.h"

namespace ksh::ui
{
    namespace
    {
        constexpr float pageArtworkHeight = 32.0f;
    }

    StepPager::FollowButton::FollowButton() : juce::Button ("Follow playback")
    {
        setTitle ("Follow playback");
        setComponentID ("followPlayback");
        setClickingTogglesState (true);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void StepPager::FollowButton::paintButton (juce::Graphics& g, bool highlight, bool down)
    {
        const auto face = popupStyle ? getLocalBounds().toFloat().withSizeKeepingCentre (42.0f, 42.0f)
            : getLocalBounds().toFloat().removeFromLeft (28.0f)
                  .withSizeKeepingCentre (28.0f, juce::jmin (pageArtworkHeight, getHeight() - 4.0f));
        if (popupStyle)
            controlSurface (g, face, getToggleState(), highlight || down);
        else if (hasKeyboardFocus (false))
        {
            g.setColour (Palette::accent);
            g.drawRoundedRectangle (face.reduced (0.5f), 4.0f, 1.0f);
        }
        juce::Path runner;
        runner.addEllipse (13.5f, 2.0f, 4.0f, 4.0f);
        runner.startNewSubPath (5.0f, 9.0f);
        runner.lineTo (9.5f, 6.0f);
        runner.lineTo (13.5f, 8.0f);
        runner.lineTo (17.5f, 11.5f);
        runner.lineTo (21.0f, 9.0f);
        runner.startNewSubPath (13.5f, 8.0f);
        runner.lineTo (10.0f, 14.0f);
        runner.lineTo (15.0f, 16.5f);
        runner.lineTo (17.0f, 22.0f);
        runner.startNewSubPath (10.0f, 14.0f);
        runner.lineTo (6.5f, 19.0f);
        runner.lineTo (2.5f, 19.0f);
        const auto centre = runner.getBounds().getCentre();
        const auto placement = juce::AffineTransform::translation (-centre.x, -centre.y)
                                   .scaled ((popupStyle ? 24.0f : 20.0f) / 24.0f)
                                   .translated (face.getCentreX(), face.getCentreY());
        g.setColour (getToggleState() ? Palette::accent : highlight || down ? Palette::text : Palette::muted);
        g.strokePath (runner, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                      placement);
    }

    StepPager::StepPager (const EditorController& c) : controller (c)
    {
        setTitle ("Step pages");
        setComponentID ("stepPager");
        setTooltip ("Click a page to show it. Drag across pages to zoom. Double-click a visible page to toggle looping.");
        setWantsKeyboardFocus (false);
        setMouseClickGrabsKeyboardFocus (false);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        for (int i = 0; i < Layout::maxStepPages; ++i)
        {
            auto& target = pages[static_cast<size_t> (i)];
            addChildComponent (target);
            target.onClick = [this, i] { selectPage (i); };
        }
        addAndMakeVisible (follow);
        follow.onClick = [this] { onFollowToggled(); };
    }

    void StepPager::sync (const Layout& layout, bool followPlayback, bool loopPlayback)
    {
        const auto nextSource = controller.source();
        const auto nextEpoch = controller.state.documentEpoch;
        const bool structureChanged = stepCount != layout.steps || source != nextSource || epoch != nextEpoch;
        const int clickSpan = !layout.compact && layout.wideMode ? Layout::wideModePages : 1;
        const bool clickSpanChanged = std::exchange (pagesPerClick, clickSpan) != clickSpan;
        if (structureChanged || clickSpanChanged)
        {
            press.reset();
            hovered = -1;
            pendingClick.reset();
            stopTimer();
        }

        const int totalPages = layout.stepPageCount();
        const bool singlePage = layout.compact && !layout.phoneTrackControls;
        if (std::exchange (singlePageOnly, singlePage) != singlePage || clickSpanChanged)
            setTooltip (singlePageOnly ? "Tap a page to show it. Double-tap the visible page to toggle looping."
                        : pagesPerClick > 1 ? "Click to show a 32-step range. Drag across pages to zoom. Double-click a visible page to toggle looping."
                                       : "Click a page to show it. Drag across pages to zoom. Double-click a visible page to toggle looping.");
        const int nextFirst = layout.firstStep / Layout::compactStepsPerPage;
        const int nextVisible = layout.visibleStepPages();
        if (pendingClick && (firstPage != nextFirst || visiblePages != nextVisible))
        {
            pendingClick.reset();
            stopTimer();
        }
        std::array<Track, Constants::maxChannels> nextTracks;
        for (int track = 0; track < layout.channels; ++track)
        {
            const int channel = layout.channelForTrack (track);
            const auto loop = controller.loop (channel);
            const int end = juce::jmin (layout.steps, loop.loopStart + loop.loopLength);
            auto& preview = nextTracks[static_cast<size_t> (track)];
            const bool muted = nextSource >= 0 && controller.state.playback.sourceChannelMutes[static_cast<size_t> (nextSource)][static_cast<size_t> (channel)];
            preview.colour = Palette::channel (channel, controller.drumColors).withAlpha (muted ? 0.28f : 0.84f);
            for (int step = loop.loopStart; nextSource >= 0 && step < end; ++step)
            {
                const auto& cell = controller.cell ({ channel, step });
                if (cell.enabled)
                    for (int part = step; part < juce::jmin (end, step + cell.span); ++part)
                        preview.hits.set (static_cast<size_t> (part));
            }
        }

        const bool changed = structureChanged || clickSpanChanged || firstPage != nextFirst || visiblePages != nextVisible
            || following != followPlayback || looping != loopPlayback || trackCount != layout.channels || tracks != nextTracks;
        stepCount = layout.steps;
        if (structureChanged)
            resized();
        trackCount = layout.channels;
        firstPage = nextFirst;
        visiblePages = nextVisible;
        source = nextSource;
        epoch = nextEpoch;
        following = followPlayback;
        looping = loopPlayback;
        if (!looping)
            loopPulse = 0.0f;
        tracks = nextTracks;

        if (!changed)
            return;
        follow.setToggleState (following, juce::dontSendNotification);
        follow.setDescription (following ? "Playback follow is on" : "Playback follow is off");
        follow.setTooltip (following ? "Stop following playback" : "Follow playback");
        for (int i = 0; i < Layout::maxStepPages; ++i)
        {
            auto& target = pages[static_cast<size_t> (i)];
            target.setVisible (i < totalPages);
            if (i >= totalPages)
                continue;
            const int span = juce::jmin (pagesPerClick, totalPages);
            const int startPage = Layout::firstPageContaining (i, span, totalPages);
            const int start = startPage * Layout::compactStepsPerPage + 1;
            const int end = juce::jmin (stepCount, (startPage + span) * Layout::compactStepsPerPage);
            target.setTitle ("Show steps " + juce::String (start) + " to " + juce::String (end));
            target.setToggleState (i >= firstPage && i < firstPage + visiblePages, juce::dontSendNotification);
        }
        setDescription ("Showing steps " + juce::String (firstPage * Layout::compactStepsPerPage + 1)
                        + " to " + juce::String (juce::jmin (stepCount, (firstPage + visiblePages) * Layout::compactStepsPerPage))
                        + (following ? ". Playback follow on." : ". Playback follow off.")
                        + (looping ? " Looping visible steps." : ""));
        resized();
        repaint();
    }

    void StepPager::updatePlayback (int stepOneBased)
    {
        const int step = stepOneBased > 0 && stepOneBased <= stepCount ? stepOneBased - 1 : -1;
        const float pulse = looping && step >= 0 ? controller.processor.getTransportBeatPulseForUi().value_or (0.0f) : 0.0f;
        const bool stepChanged = std::exchange (playingStep, step) != step;
        const bool pulseChanged = !juce::approximatelyEqual (std::exchange (loopPulse, pulse), pulse);
        if ((stepChanged || pulseChanged) && isVisible())
            repaint();
    }

    void StepPager::setHeaderStyle (bool value)
    {
        if (std::exchange (headerStyle, value) == value)
            return;
        resized();
        repaint();
    }

    void StepPager::setPopupStyle (bool value)
    {
        if (std::exchange (follow.popupStyle, value) == value)
            return;
        resized();
        repaint();
        follow.repaint();
    }

    int StepPager::tileWidth() const
    {
        const int totalPages = juce::jmax (1, (stepCount + Layout::compactStepsPerPage - 1) / Layout::compactStepsPerPage);
        return headerStyle || follow.popupStyle ? juce::jmax (1, (getWidth() - followWidth() - 2 * outlinePadding) / totalPages) : pageWidth;
    }

    void StepPager::resized()
    {
        const int width = tileWidth();
        for (int i = 0; i < Layout::maxStepPages; ++i)
            pages[static_cast<size_t> (i)].setBounds (outlinePadding + i * width, 0, width, getHeight());
        follow.setBounds (getLocalBounds().removeFromRight (followWidth()));
    }

    void StepPager::paintPage (juce::Graphics& g, int pageIndex, bool inView)
    {
        constexpr int stepsPerPage = Layout::compactStepsPerPage;
        const auto tile = pages[static_cast<size_t> (pageIndex)].getBounds().toFloat().reduced (3.0f, 0.0f);
        const auto face = tile.withSizeKeepingCentre (tile.getWidth(), follow.popupStyle ? 56.0f : headerStyle ? 23.0f : pageArtworkHeight);
        const bool highlight = hovered == pageIndex;
        const auto surface = highlight ? Palette::controls.raised : Palette::controls.surface;
        g.setColour (surface.interpolatedWith (Palette::accent, inView ? 0.10f : 0.0f));
        g.fillRoundedRectangle (face, 4.0f);
        g.setColour (Palette::controls.border.withAlpha (highlight ? 0.9f : 0.55f));
        g.drawRoundedRectangle (face, 4.0f, 1.0f);

        const int start = pageIndex * stepsPerPage;
        const int length = juce::jmin (stepsPerPage, stepCount - start);
        const bool playing = playingStep >= start && playingStep < start + length;
        auto body = face.reduced (headerStyle ? 2.5f : 4.0f);
        text (g, juce::String (pageIndex + 1), body.removeFromLeft (follow.popupStyle ? 18.0f : headerStyle ? 9.0f : 14.0f),
              follow.popupStyle ? 16.0f : headerStyle ? 10.0f : 13.0f,
              playing ? Palette::accent.brighter (0.22f) : inView ? Palette::text : Palette::muted, true);
        const auto map = body.withTrimmedLeft (2.0f);
        if (map.getWidth() < 6.0f)
            return;
        const float stepWidth = map.getWidth() / stepsPerPage;
        const float trackHeight = map.getHeight() / static_cast<float> (juce::jmax (1, trackCount));
        g.setColour (Palette::app.withAlpha (0.56f));
        g.fillRect (map);
        g.setColour (Palette::raised);
        g.fillRect (map.withWidth (stepWidth * static_cast<float> (length)));
        g.setColour (Palette::app.withAlpha (0.45f));
        for (int step = 4; step < length; step += 4)
            g.fillRect (map.withX (map.getX() + stepWidth * static_cast<float> (step)).withWidth (0.75f));
        for (int track = 0; track < trackCount; ++track)
        {
            const auto& preview = tracks[static_cast<size_t> (track)];
            g.setColour (preview.colour.withMultipliedAlpha (inView || follow.popupStyle ? 1.0f : 0.72f));
            const float y = map.getY() + trackHeight * static_cast<float> (track) + 0.35f;
            for (int step = 0; step < length; ++step)
                if (preview.hits.test (static_cast<size_t> (start + step)))
                    g.fillRect (map.getX() + stepWidth * static_cast<float> (step), y, juce::jmax (0.35f, stepWidth - 0.5f), juce::jmax (0.4f, trackHeight - 0.7f));
        }
        if (playing)
        {
            const float x = map.getX() + (static_cast<float> (playingStep - start) + 0.5f) * stepWidth;
            g.setColour (Palette::accent.withAlpha (0.87f));
            g.fillRect (x - 0.5f, map.getY() - 2.0f, 1.0f, map.getHeight() + 4.0f);
            g.fillEllipse (x - 2.0f, map.getY() - 4.0f, 4.0f, 4.0f);
        }
        if (pages[static_cast<size_t> (pageIndex)].hasKeyboardFocus (false))
        {
            g.setColour (Palette::text);
            g.drawRoundedRectangle (face.reduced (1.5f), 3.0f, 1.0f);
        }
    }

    void StepPager::paint (juce::Graphics& g)
    {
        int first = firstPage;
        int last = firstPage + visiblePages - 1;
        if (press && press->dragged && hovered >= 0 && !singlePageOnly)
        {
            first = juce::jmin (press->target, hovered);
            last = juce::jmax (press->target, hovered);
        }
        const auto groupBounds = pages[static_cast<size_t> (first)].getBounds()
            .getUnion (pages[static_cast<size_t> (last)].getBounds()).toFloat().reduced (1.0f, 0.0f);
        const auto pageGroup = groupBounds.withSizeKeepingCentre (groupBounds.getWidth(), follow.popupStyle ? 60.0f : headerStyle ? 27.0f : pageArtworkHeight + 4.0f);
        g.setColour (Palette::accent.withAlpha (0.16f));
        g.fillRoundedRectangle (pageGroup, 6.0f);
        for (int i = 0; i < Layout::maxStepPages && pages[static_cast<size_t> (i)].isVisible(); ++i)
            paintPage (g, i, i >= first && i <= last);
        const float pulse = first == firstPage && last == firstPage + visiblePages - 1 ? loopPulse : 0.0f;
        g.setColour (Palette::accent.brighter (0.35f * pulse).withAlpha (0.78f + 0.22f * pulse));
        g.drawRoundedRectangle (pageGroup, 6.0f, 1.25f + 0.85f * pulse);
    }

    int StepPager::targetAt (int x) const
    {
        return juce::jlimit (0, (stepCount - 1) / Layout::compactStepsPerPage, (x - outlinePadding) / tileWidth());
    }

    void StepPager::selectPage (int page)
    {
        const int pageCount = (stepCount + Layout::compactStepsPerPage - 1) / Layout::compactStepsPerPage;
        const int span = juce::jmin (pagesPerClick, pageCount);
        onRangeChanged (Layout::firstPageContaining (page, span, pageCount), span);
    }

    void StepPager::mouseDown (const juce::MouseEvent& event)
    {
        if (!event.mods.isLeftButtonDown() || press)
            return;
        hovered = targetAt (event.x);
        const bool toggleLoop = event.getNumberOfClicks() == 2 && pendingClick == hovered && inView (hovered);
        pendingClick.reset();
        stopTimer();
        press.emplace (Press { event.source, hovered, false, toggleLoop });
        repaint();
    }

    void StepPager::mouseDrag (const juce::MouseEvent& event)
    {
        if (!press || press->pointer != event.source)
            return;
        hovered = targetAt (event.x);
        press->dragged |= hovered != press->target;
        repaint();
    }

    void StepPager::mouseUp (const juce::MouseEvent& event)
    {
        if (!press || press->pointer != event.source)
            return;
        const auto gesture = *std::exchange (press, std::nullopt);
        const int target = targetAt (event.x);
        const bool inside = getLocalBounds().contains (event.getPosition()) && !follow.getBounds().contains (event.getPosition());
        hovered = inside && event.source.canHover() ? target : -1;
        if (gesture.dragged && (!singlePageOnly || inside))
            onRangeChanged (singlePageOnly ? target : juce::jmin (gesture.target, target), singlePageOnly ? 1 : std::abs (target - gesture.target) + 1);
        else if (inside && target == gesture.target)
        {
            if (gesture.toggleLoop)
                onLoopToggled();
            else if (inView (target))
            {
                // Keep the visible range intact until a possible second click has resolved.
                pendingClick = target;
                startTimer (juce::jmax (1, juce::MouseEvent::getDoubleClickTimeout() - event.getLengthOfMousePress()));
            }
            else
                selectPage (target);
        }
        repaint();
    }

    void StepPager::timerCallback()
    {
        stopTimer();
        if (const auto target = std::exchange (pendingClick, std::nullopt))
            selectPage (*target);
    }

    void StepPager::mouseMove (const juce::MouseEvent& event)
    {
        const int target = targetAt (event.x);
        if (!press && std::exchange (hovered, target) != target)
            repaint();
    }

    void StepPager::mouseExit (const juce::MouseEvent&)
    {
        if (!press)
        {
            hovered = -1;
            repaint();
        }
    }

    void StepPager::visibilityChanged()
    {
        if (!isVisible())
        {
            press.reset();
            pendingClick.reset();
            stopTimer();
            hovered = -1;
        }
    }
}
