#pragma once

#include "KshLayout.h"
#include "KshStyle.h"

namespace ksh::ui
{
    class StepPager final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit StepPager (const EditorController&);

        std::function<void (int firstPage, int pageSpan)> onRangeChanged;
        std::function<void()> onFollowToggled;

        static int widthForPages (int pages) { return pages * pageWidth + 2 * outlinePadding + Layout::touchTarget; }
        void sync (const Layout&, bool follow);
        void updatePlayback (int stepOneBased);
        bool isInteracting() const { return press.has_value(); }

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
        };
        struct FollowButton final : juce::Button
        {
            FollowButton();
            void paintButton (juce::Graphics&, bool hovered, bool down) override;
        };

        static constexpr int pageWidth = Layout::touchTarget + 8;
        static constexpr int outlinePadding = 2;
        int targetAt (int x) const;
        void paintPage (juce::Graphics&, int pageIndex, bool inView);

        const EditorController& controller;
        std::array<Target, Layout::maxStepPages> pages;
        FollowButton follow;
        struct Row
        {
            std::bitset<Constants::maxSteps> hits;
            juce::Colour colour;
            bool operator== (const Row&) const = default;
        };
        std::array<Row, Constants::maxChannels> rows;
        std::optional<Press> press;
        int stepCount = 0, rowCount = 0, source = -1, firstPage = 0, visiblePages = 1;
        uint64_t epoch = 0;
        int playingStep = -1, hovered = -1;
        bool following = false;
    };
}
