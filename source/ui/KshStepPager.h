#pragma once

#include "KshLayout.h"
#include "KshStyle.h"

namespace ksh::ui
{
    class StepPager final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
    {
    public:
        explicit StepPager (const EditorController&);

        std::function<void (int firstPage, int pageSpan)> onRangeChanged;
        std::function<void()> onFollowToggled;
        std::function<void()> onLoopToggled;

        static int widthForPages (int pages) { return pages * pageWidth + 2 * outlinePadding + Layout::touchTarget; }
        static int popupWidthForPages (int pages) { return pages * 108 + 2 * outlinePadding + Layout::touchTarget; }
        void sync (const Layout&, bool follow, bool loopPlayback);
        void setHeaderStyle (bool);
        void setPopupStyle (bool);
        void updatePlayback (int stepOneBased);
        bool isInteracting() const { return press.has_value() || pendingClick.has_value(); }

        void paint (juce::Graphics&) override;
        void resized() override;
        void visibilityChanged() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;

    private:
        // The parent handles drags across tiles. Each tile still has its own keyboard and accessibility action.
        struct Target final : juce::Button
        {
            Target() : juce::Button (juce::String())
            {
                setInterceptsMouseClicks (false, false);
                setToggleable (true);
            }
            void paintButton (juce::Graphics&, bool, bool) override {}
        };
        struct Press
        {
            juce::MouseInputSource pointer;
            int target;
            bool dragged = false;
            bool toggleLoop = false;
        };
        struct FollowButton final : juce::Button
        {
            FollowButton();
            void paintButton (juce::Graphics&, bool hovered, bool down) override;
            bool popupStyle = false;
        };

        static constexpr int pageWidth = Layout::touchTarget + 8;
        static constexpr int outlinePadding = 2;
        int tileWidth() const;
        int followWidth() const { return headerStyle ? 36 : Layout::touchTarget; }
        int targetAt (int x) const;
        void selectPage (int page);
        bool inView (int page) const { return page >= firstPage && page < firstPage + visiblePages; }
        void timerCallback() override;
        void paintPage (juce::Graphics&, int pageIndex, bool inView);

        const EditorController& controller;
        std::array<Target, Layout::maxStepPages> pages;
        FollowButton follow;
        struct Track
        {
            std::bitset<Constants::maxSteps> hits;
            juce::Colour colour;
            bool operator== (const Track&) const = default;
        };
        std::array<Track, Constants::maxChannels> tracks;
        std::optional<Press> press;
        std::optional<int> pendingClick;
        int stepCount = 0, trackCount = 0, source = -1, firstPage = 0, visiblePages = 1, pagesPerClick = 1;
        uint64_t epoch = 0;
        int playingStep = -1, hovered = -1;
        float loopPulse = 0.0f;
        bool following = false, looping = false, headerStyle = false, singlePageOnly = false;
    };
}
