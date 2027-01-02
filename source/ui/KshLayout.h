#pragma once
#include "KshEditorController.h"
#include "../engine/KshMath.h"
namespace ksh::ui
{
    struct RhythmPreset
    {
        const char* label;
        double beats;
        int split;
        int span (double beatsPerStep) const { return beats > 0.0 ? gridSpanForBeats (beats, beatsPerStep) : 1; }
    };
    inline constexpr std::array rhythmPresets {
        RhythmPreset { "16th triplet", 0.5, 3 },
        RhythmPreset { "8th triplet", 1.0, 3 },
        RhythmPreset { "Quarter triplet", 2.0, 3 },
        RhythmPreset { "2-hit roll", 0.0, 2 },
        RhythmPreset { "3-hit roll", 0.0, 3 },
        RhythmPreset { "4-hit roll", 0.0, 4 }
    };

    struct Layout
    {
        static constexpr int outerGutter = 12;
        static constexpr int trackClearWidth = 42;
        static constexpr int trackHandleWidth = 28;
        static constexpr int trackHandleOffset = 8;
        static constexpr int trackEndHandleSpace = trackHandleWidth / 2 + trackHandleOffset;
        static constexpr int loopGripWidth = 24;
        static constexpr int trackVelocityGutter = 7;
        static constexpr int loopEdgeSpace = loopGripWidth + trackVelocityGutter;
        static constexpr int previewHeight = 148;
        static constexpr int transparentInspectorPadding = 6;
        // 64 design units remain >= 44 points at a 1024 x 744 iPad viewport.
        static constexpr int touchTarget = 64;
        static constexpr int footerPadding = 2;
        static constexpr int footerGap = 0;
        static constexpr int footerHeight = touchTarget + 2 * footerPadding;
        static constexpr int headerPadding = 10;
        static constexpr int headerLineGap = 4;
        static constexpr int headerHeight = 2 * touchTarget + headerLineGap + 2 * headerPadding;
        static constexpr int toolbarPadding = 8;
        static constexpr int toolbarCaptionSpace = 24;
        static constexpr int fullWidth = 1400;
        static constexpr int fullHeight = fullWidth * 3 / 4;
        static constexpr int wideInspectorWidth = 1200;
        static constexpr int fullGridStart = 288 - (loopEdgeSpace - trackEndHandleSpace);
        static constexpr int fullGridWidth = fullWidth - fullGridStart - loopEdgeSpace - trackClearWidth;
        static constexpr float cellInsetY = 0.8f;
        static constexpr float fullCellInsetX = 1.0f;
        static constexpr int compactHeaderHeight = 34;
        static constexpr int compactInspectorHeight = 48;
        static constexpr int compactInspectorGap = 7;
        static constexpr int compactStepsPerPage = 16;
        static constexpr int wideModePages = 2;
        static constexpr int maxStepPages = (Constants::maxSteps + compactStepsPerPage - 1) / compactStepsPerPage;
        static constexpr int compactTrackClearWidth = 28;
        static constexpr int compactTrackClearLeadingGap = 4;
        static constexpr int compactTrackClearTrailingGap = 2;
        static constexpr int defaultVisibleTracks = 8;
        static constexpr int trackScrollWidth = 24;
        int channels = Constants::defaultChannelCount, steps = 16;
        bool standalone = false, randomVisible = false;
        bool compact = false;
        bool touchTracks = false;
        bool showSwing = true;
        bool reverseTracks = false;
        float compactWidth = 814.0f, compactHeight = 409.0f;
        float compactViewportScale = 1.0f;
        int firstStep = 0;
        int stepPageSpan = 0; // Zero uses the default view for the current layout.
        int compactStepPageSpan = 1;
        bool phoneTrackControls = false, compactOnPhone = false, compactGridZen = false, wideCompactVelocity = false;
        bool usesTouchInspector() const { return touchTracks || phoneTrackControls; }
        bool hasVelocityLines() const { return !compact || wideCompactVelocity; }
        int compactHeaderTopInset = 0;
        bool tallMode = false, wideMode = false;
        int tabletPortraitHeight = 0;
        int compactVisibleTracks = defaultVisibleTracks, firstTrack = 0;
        // The zoom canvas may extend past the current page without changing the cell pitch.
        struct GridExtent
        {
            int columns, tracks;
            float stepWidth, trackHeight, left;
            JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wfloat-equal")
            bool operator== (const GridExtent&) const = default;
            JUCE_END_IGNORE_WARNINGS_GCC_LIKE
        };
        std::optional<GridExtent> gridExtent;
        JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wfloat-equal")
        bool operator== (const Layout&) const = default;
        JUCE_END_IGNORE_WARNINGS_GCC_LIKE
        int stepPageCount() const { return (steps + compactStepsPerPage - 1) / compactStepsPerPage; }
        int visibleStepPages() const
        {
            if (compact)
                return phoneTrackControls ? juce::jmin (compactStepPageSpan, stepPageCount()) : 1;
            const int defaultSpan = wideMode ? wideModePages : stepPageCount();
            return juce::jmin (stepPageSpan == 0 ? defaultSpan : stepPageSpan, stepPageCount());
        }
        static int firstPageContaining (int page, int span, int pageCount)
        {
            return juce::jmin ((page / span) * span, pageCount - span);
        }
        int visibleSteps() const { return juce::jmin (gridExtent ? gridExtent->columns : visibleStepPages() * compactStepsPerPage, steps - firstStep); }
        static int beatAccentStride (double beatsPerStep)
        {
            const int stepsPerBeat = gridSpanForBeats (1.0, beatsPerStep);
            return stepsPerBeat > 0 ? stepsPerBeat : juce::jmax (1, gridSpanForBeats (2.0, beatsPerStep));
        }
        bool stepVisible (int step) const { return step >= firstStep && step < firstStep + visibleSteps(); }
        float fullGridTop() const
        {
            return static_cast<float> (headerHeight + 2 * toolbarPadding + toolbarCaptionSpace + touchTarget + previewHeight - inspectorHeight());
        }
        float portraitGridBudget() const
        {
            return static_cast<float> (tabletPortraitHeight - inspectorHeight() - footerHeight) - fullGridTop();
        }
        // Share spare height between the four gaps around the toolbar, grid and inspector.
        float portraitGap() const
        {
            return !compact && tabletPortraitHeight > 0 ? std::max (0.0f, portraitGridBudget() - gridHeight()) * 0.25f : 0.0f;
        }
        float toolbarY() const { return compact ? 0.0f : headerHeight + portraitGap(); }
        int compactHeaderBottom() const { return railTopInset() + compactHeaderHeight + 2 * compactHeaderTopInset; }
        bool usesTransparentInspector() const { return !compact; }
        int inspectorHeight() const { return previewHeight - (usesTransparentInspector() ? transparentInspectorPadding : 0); }
        float gridY() const { return compact ? static_cast<float> (compactGridZen ? railTopInset() : compactHeaderBottom())
                                            : fullGridTop() + 2.0f * portraitGap(); }
        float cellWidth() const
        {
            if (gridExtent)
                return gridExtent->stepWidth;
            if (!compact && wideMode)
                return gridWidth() / static_cast<float> (juce::jmax (wideModePages, visibleStepPages()) * compactStepsPerPage);
            const int columns = !compact && visibleStepPages() == stepPageCount()
                ? juce::jmax (compactStepsPerPage, steps) : visibleStepPages() * compactStepsPerPage;
            return gridWidth() / static_cast<float> (columns);
        }
        float cellInsetX() const { return compact ? cellInsetY : fullCellInsetX; }
        juce::Rectangle<float> cellArtwork (juce::Rectangle<float> bounds) const
        {
            const auto face = bounds.reduced (cellInsetX(), cellInsetY);
            // Keep the gutter consistent for long rolls and triplets.
            constexpr float inset = 0.025f;
            const float stepFaceWidth = cellWidth() - 2.0f * cellInsetX();
            return face.reduced (stepFaceWidth * inset, face.getHeight() * inset);
        }
        float cellHeight() const { return trackHeight() - (compact ? 3.0f : 0.0f); }
        bool showsGridCycleStrip() const
        {
            constexpr float minimumFaceHeight = 40.0f;
            return !phoneTrackControls || cellArtwork (cell ({ 0, firstStep })).getHeight() * compactViewportScale >= minimumFaceHeight;
        }
        float trackHeight() const
        {
            if (gridExtent)
                return gridExtent->trackHeight;
            if (compact)
                return (gridHeight() - cellsY() - compactInspectorGap) / static_cast<float> (compactVisibleTracks);
            if (tabletPortraitHeight > 0)
            {
                const float available = (portraitGridBudget() - cellsY()) / static_cast<float> (juce::jmax (1, visibleTracks()));
                const float square = cellWidth() - 2.0f * (cellInsetX() - cellInsetY);
                return std::min (available, square);
            }
            return static_cast<float> (fullGridWidth) / compactStepsPerPage - 2.0f * (fullCellInsetX - cellInsetY);
        }
        bool clearInTrackSettings() const { return compact && phoneTrackControls; }
        // Keep 16 steps at 42 points on an 814-point phone with the draw button visible.
        bool narrowTrackControls() const
        {
            return phoneTrackControls && compactWidth - static_cast<float> (compactPatternRailWidth())
                < 104.0f + 42.0f * compactStepsPerPage + static_cast<float> (compactClearSpace() + trackScrollWidth);
        }
        int trackButtonSide() const { return narrowTrackControls() ? 28 : 32; }
        int compactClearSpace() const
        {
            return compactTrackClearLeadingGap + compactTrackClearTrailingGap + compactTrackClearWidth;
        }
        // Make room for the right gutter while keeping the full grid's cell width and track height.
        int trackEndPadding() const
        {
            return compact ? (phoneTrackControls && !narrowTrackControls() ? trackScrollWidth : 18) : 48;
        }
        int trackClearOffset() const
        {
            if (maxFirstTrack() > 0 || phoneTrackControls)
                return 0;
            return trackEndPadding() - (compact ? 0 : outerGutter);
        }
        int trackGridOffset() const { return trackClearOffset() / 2; }
        enum class RailSide { left, top, right, bottom, menu };
        RailSide railSide = RailSide::left;
        int railPatterns = 16;
        bool canChoosePatternLayout() const { return compact && phoneTrackControls && !compactOnPhone; }
        bool hasPatternRail() const { return canChoosePatternLayout() && railSide != RailSide::menu; }
        bool horizontalRail() const { return railSide == RailSide::top || railSide == RailSide::bottom; }
        int compactPatternRailWidth() const { return hasPatternRail() && !horizontalRail() ? 60 * (railPatterns / 8) : 0; }
        int railHeight() const { return hasPatternRail() && horizontalRail() ? 46 * (railPatterns / 8) : 0; }
        int railTopInset() const { return railSide == RailSide::top ? railHeight() : 0; }
        juce::Rectangle<int> compactContent (juce::Rectangle<int> area) const
        {
            return area.withTrimmedLeft (railSide == RailSide::left ? compactPatternRailWidth() : 0)
                       .withTrimmedRight (railSide == RailSide::right ? compactPatternRailWidth() : 0)
                       .withTrimmedTop (railTopInset()).withTrimmedBottom (railHeight() - railTopInset());
        }
        juce::Rectangle<int> patternRailBounds (juce::Rectangle<int> area) const
        {
            switch (railSide)
            {
                case RailSide::menu: return {};
                case RailSide::top: return area.removeFromTop (railHeight());
                case RailSide::bottom: return area.removeFromBottom (railHeight());
                case RailSide::right: return area.removeFromRight (compactPatternRailWidth());
                case RailSide::left: return area.removeFromLeft (compactPatternRailWidth());
            }
            return {};
        }
        float gridLeft() const
        {
            if (gridExtent)
                return gridExtent->left;
            const float left = compact ? 104.0f : static_cast<float> (fullGridStart);
            if (compact && phoneTrackControls)
                return (narrowTrackControls() ? 90.0f : left) + (canChoosePatternLayout() ? static_cast<float> (trackButtonSide() + 2) : 0.0f);
            return left - static_cast<float> (trackEndPadding() - trackGridOffset());
        }
        float gridWidth() const
        {
            if (gridExtent)
                return static_cast<float> (gridExtent->columns) * gridExtent->stepWidth;
            if (!compact)
                return static_cast<float> (fullGridWidth * (wideMode ? wideModePages : 1));
            return width() - gridLeft() - static_cast<float> (compactPatternRailWidth() + compactClearSpace() + trackEndPadding() - trackGridOffset());
        }
        float width() const { return compact ? compactWidth : static_cast<float> (fullWidth + (wideMode ? (wideModePages - 1) * fullGridWidth : 0)); }
        float cellsY() const { return compact ? 18.0f : 30.0f; }
        float gridHeight() const
        {
            if (compact)
                return compactHeight - (railHeight() - railTopInset()) - gridY() - (compactGridZen ? 0 : compactInspectorHeight);
            if (tabletPortraitHeight > 0)
                return cellsY() + trackHeight() * static_cast<float> (visibleTracks());
            return fullHeight - gridY() - inspectorHeight() - footerHeight - static_cast<float> (defaultVisibleTracks - visibleTracks()) * trackHeight();
        }
        float previewY() const { return gridY() + gridHeight() + portraitGap(); }
        bool hasFooter() const { return !compact; }
        float height() const
        {
            if (compact) return compactHeight;
            if (tabletPortraitHeight > 0) return static_cast<float> (tabletPortraitHeight);
            return previewY() + inspectorHeight() + (hasFooter() ? footerHeight : 0);
        }
        int displayTrack (int channel) const { return reverseTracks ? channels - 1 - channel : channel; }
        int channelForTrack (int track) const { return reverseTracks ? channels - 1 - track : track; }
        int visibleTracks() const { return juce::jmin (channels, gridExtent ? gridExtent->tracks : compact ? compactVisibleTracks : tallMode ? channels : defaultVisibleTracks); }
        int maxFirstTrack() const { return channels - visibleTracks(); }
        int lastVisibleTrack() const { return firstTrack + visibleTracks() - 1; }
        int firstTrackToReveal (int channel) const
        {
            const int track = displayTrack (channel);
            return juce::jlimit (track - visibleTracks() + 1, track, firstTrack);
        }
        bool channelVisible (int channel) const
        {
            const int track = displayTrack (channel);
            return channel >= 0 && channel < channels && track >= firstTrack && track <= lastVisibleTrack();
        }
        int channelAtY (float y) const
        {
            const int track = static_cast<int> (std::floor ((y - cellsY()) / trackHeight()));
            return track >= 0 && track < visibleTracks() ? channelForTrack (track + firstTrack) : -1;
        }
        juce::Rectangle<float> cell (Location p) const
        {
            const float y = cellsY() + static_cast<float> (displayTrack (p.channel) - firstTrack) * trackHeight();
            return { gridLeft() + static_cast<float> (p.step - firstStep) * cellWidth(), y, cellWidth(), cellHeight() };
        }
        static juce::Rectangle<float> padPreviewTracks (juce::Rectangle<float> bounds)
        {
            return bounds.reduced (12.0f, 8.0f).withTrimmedLeft (22.0f);
        }
        juce::Rectangle<float> padPreviewCellArtwork (juce::Rectangle<float> tracks, Location p) const
        {
            const float width = tracks.getWidth() / static_cast<float> (steps);
            const float height = tracks.getHeight() / static_cast<float> (channels);
            return juce::Rectangle<float> (tracks.getX() + static_cast<float> (p.step) * width,
                                           tracks.getY() + static_cast<float> (displayTrack (p.channel)) * height,
                                           width, height).reduced (1.0f);
        }
        Location at (juce::Point<float> point) const
        {
            const int ch = channelAtY (point.y);
            const int step = firstStep + static_cast<int> (std::floor ((point.x - gridLeft()) / cellWidth()));
            return ch >= 0 && ch < channels && stepVisible (step) && cell ({ ch, step }).contains (point) ? Location { ch, step } : Location {};
        }
    };
}
