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
        static constexpr int rowClearWidth = 42;
        static constexpr int rowHandleWidth = 28;
        static constexpr int rowHandleOffset = 8;
        static constexpr int rowEndHandleSpace = rowHandleWidth / 2 + rowHandleOffset;
        static constexpr int loopGripWidth = 24;
        static constexpr int rowVelocityGutter = 7;
        static constexpr int loopEdgeSpace = loopGripWidth + rowVelocityGutter;
        static constexpr int previewHeight = 148;
        static constexpr int transparentInspectorPadding = 6;
        // 64 design units remain >= 44 points at a 1024 x 744 iPad viewport.
        static constexpr int touchTarget = 64;
        static constexpr int footerPadding = 2;
        static constexpr int footerGap = 0;
        static constexpr int footerHeight = touchTarget + 2 * footerPadding;
        static constexpr int headerPadding = 10;
        static constexpr int headerRowGap = 4;
        static constexpr int headerHeight = 2 * touchTarget + headerRowGap + 2 * headerPadding;
        static constexpr int toolbarPadding = 8;
        static constexpr int toolbarCaptionSpace = 24;
        static constexpr int fullWidth = 1400;
        static constexpr int fullHeight = fullWidth * 3 / 4;
        static constexpr int wideInspectorWidth = 1200;
        static constexpr int fullGridStart = 288 - (loopEdgeSpace - rowEndHandleSpace);
        static constexpr int fullGridWidth = fullWidth - fullGridStart - loopEdgeSpace - rowClearWidth;
        static constexpr float cellInsetY = 0.8f;
        static constexpr float fullCellInsetX = 1.0f;
        static constexpr int compactHeaderHeight = 34;
        static constexpr int compactInspectorHeight = 48;
        static constexpr int compactInspectorGap = 7;
        static constexpr int compactStepsPerPage = 16;
        static constexpr int wideModePages = 2;
        static constexpr int maxStepPages = (Constants::maxSteps + compactStepsPerPage - 1) / compactStepsPerPage;
        static constexpr int compactRowClearWidth = 28;
        static constexpr int compactRowClearLeadingGap = 4;
        static constexpr int compactRowClearTrailingGap = 2;
        static constexpr int defaultVisibleRows = 8;
        static constexpr int rowScrollWidth = 24;
        int channels = Constants::defaultChannelCount, steps = 16;
        int rowLimit = Constants::maxChannels;
        bool standalone = false, randomVisible = false;
        bool compact = false;
        bool touchRows = false;
        bool showSwing = true;
        bool transparentInspector = false;
        bool reverseRows = false;
        float compactWidth = 814.0f, compactHeight = 409.0f;
        float compactViewportScale = 1.0f;
        int firstStep = 0;
        int stepPageSpan = 0; // Zero uses the default view for the current layout.
        int compactStepPageSpan = 1;
        bool phoneRowControls = false, compactOnPhone = false, compactGridZen = false, wideCompactVelocity = false;
        bool usesTouchInspector() const { return touchRows || phoneRowControls; }
        bool hasVelocityLines() const { return !compact || wideCompactVelocity; }
        int compactHeaderTopInset = 0;
        bool settingsInHeader = false;
        bool tallMode = false, wideMode = false;
        int compactVisibleRows = defaultVisibleRows, firstRow = 0;
        // The zoom canvas may extend past the current page without changing the cell pitch.
        struct GridExtent
        {
            int columns, rows;
            float stepWidth, rowHeight, left;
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
                return phoneRowControls ? juce::jmin (compactStepPageSpan, stepPageCount()) : 1;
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
        float toolbarY() const { return compact ? 0.0f : static_cast<float> (headerHeight); }
        int compactHeaderBottom() const { return compactHeaderHeight + compactHeaderTopInset; }
        int inspectorHeight() const { return previewHeight - (transparentInspector ? transparentInspectorPadding : 0); }
        float gridY() const { return compact ? static_cast<float> (compactGridZen ? 0 : compactHeaderBottom())
                                            : toolbarY() + 2 * toolbarPadding + toolbarCaptionSpace + touchTarget + (previewHeight - inspectorHeight()); }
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
        float cellHeight() const { return rowHeight() - (compact ? 3.0f : 0.0f); }
        bool showsGridCycleStrip() const
        {
            constexpr float minimumFaceHeight = 40.0f;
            return !phoneRowControls || cellArtwork (cell ({ 0, firstStep })).getHeight() * compactViewportScale >= minimumFaceHeight;
        }
        float rowHeight() const
        {
            if (gridExtent)
                return gridExtent->rowHeight;
            if (compact)
                return (gridHeight() - cellsY() - compactInspectorGap) / static_cast<float> (compactVisibleRows);
            return static_cast<float> (fullGridWidth) / compactStepsPerPage - 2.0f * (fullCellInsetX - cellInsetY);
        }
        bool clearInRowSettings() const { return compact && phoneRowControls && (compactOnPhone || maxFirstRow() > 0); }
        int compactClearSpace() const
        {
            return compactRowClearLeadingGap + compactRowClearTrailingGap + (clearInRowSettings() ? 0 : compactRowClearWidth);
        }
        // Make room for the right gutter while keeping the full grid's cell width and row height.
        int rowEndPadding() const
        {
            return compact ? (phoneRowControls ? rowScrollWidth : 18) : 48;
        }
        int rowClearOffset() const
        {
            if (maxFirstRow() > 0 || phoneRowControls)
                return 0;
            return rowEndPadding() - (compact ? 0 : outerGutter);
        }
        int rowGridOffset() const { return rowClearOffset() / 2; }
        int compactPatternRailWidth() const { return compact && phoneRowControls && !compactOnPhone ? 120 : 0; }
        float gridLeft() const
        {
            if (gridExtent)
                return gridExtent->left;
            const float left = compact ? 104.0f : static_cast<float> (fullGridStart);
            if (compact && phoneRowControls)
                return left;
            return left - static_cast<float> (rowEndPadding() - rowGridOffset());
        }
        float gridWidth() const
        {
            if (gridExtent)
                return static_cast<float> (gridExtent->columns) * gridExtent->stepWidth;
            if (!compact)
                return static_cast<float> (fullGridWidth * (wideMode ? wideModePages : 1));
            return width() - gridLeft() - static_cast<float> (compactPatternRailWidth() + compactClearSpace() + rowEndPadding() - rowGridOffset());
        }
        float width() const { return compact ? compactWidth : static_cast<float> (fullWidth + (wideMode ? (wideModePages - 1) * fullGridWidth : 0)); }
        float cellsY() const { return compact ? 18.0f : 30.0f; }
        float gridHeight() const
        {
            if (compact)
                return compactHeight - gridY() - (compactGridZen ? 0 : compactInspectorHeight);
            return fullHeight - gridY() - inspectorHeight() - footerHeight - static_cast<float> (defaultVisibleRows - visibleRows()) * rowHeight();
        }
        float previewY() const { return gridY() + gridHeight(); }
        bool hasFooter() const { return !compact && !settingsInHeader; }
        float height() const { return compact ? compactHeight : previewY() + inspectorHeight() + (hasFooter() ? footerHeight : 0); }
        int displayRow (int channel) const { return reverseRows ? channels - 1 - channel : channel; }
        int channelForRow (int row) const { return reverseRows ? channels - 1 - row : row; }
        int visibleRows() const { return juce::jmin (channels, gridExtent ? gridExtent->rows : compact ? compactVisibleRows : tallMode ? channels : defaultVisibleRows); }
        int maxFirstRow() const { return channels - visibleRows(); }
        int lastVisibleRow() const { return firstRow + visibleRows() - 1; }
        int firstRowToReveal (int channel) const
        {
            const int row = displayRow (channel);
            return juce::jlimit (row - visibleRows() + 1, row, firstRow);
        }
        bool channelVisible (int channel) const
        {
            const int row = displayRow (channel);
            return channel >= 0 && channel < channels && row >= firstRow && row <= lastVisibleRow();
        }
        int channelAtY (float y) const
        {
            const int row = static_cast<int> (std::floor ((y - cellsY()) / rowHeight()));
            return row >= 0 && row < visibleRows() ? channelForRow (row + firstRow) : -1;
        }
        juce::Rectangle<float> cell (Location p) const
        {
            const float y = cellsY() + static_cast<float> (displayRow (p.channel) - firstRow) * rowHeight();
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
                                           tracks.getY() + static_cast<float> (displayRow (p.channel)) * height,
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
