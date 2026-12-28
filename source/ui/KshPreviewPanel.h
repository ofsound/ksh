#pragma once
#include "KshCycleEditor.h"
#include "KshPatternGenerator.h"
namespace ksh::ui
{
    class AccentWordmark : public juce::Component
    {
    public:
        explicit AccentWordmark (float artworkScale = 1.0f, bool showVersion = true);
        std::function<void (bool)> onAccentSelected;
        std::function<void (bool)> onThemeGesture;
        std::function<void (bool, std::optional<juce::Colour>)> onAccentColourEdited;
        std::function<void (Palette::BackgroundTone)> onBackgroundToneEdited;
        std::function<void (int)> onTextBrightnessEdited;
        void paint (juce::Graphics&) override;
        void resized() override;
        void setArtworkBounds (juce::Rectangle<float>);
        bool hideMaker = false;
        static void paintBranding (juce::Graphics&, juce::Rectangle<float>, float artworkScale = 1.0f, bool showVersion = true, bool hideMaker = false);

    private:
        class LogoButton : public GestureButton
        {
        public:
            std::function<void()> onDoubleClick;
            void mouseDoubleClick (const juce::MouseEvent& event) override
            {
                if (isEnabled() && !event.mods.isPopupMenu() && !event.mouseWasDraggedSinceMouseDown() && onDoubleClick)
                    onDoubleClick();
            }
            void paintButton (juce::Graphics&, bool, bool) override {}
        };
        class AccentLogoButton : public LogoButton
        {
        public:
            AccentLogoButton (AccentWordmark& wordmark, bool blue) : owner (wordmark), blueAccent (blue) { setTriggeredOnMouseDown (true); }
            std::function<void (bool)> onThemeGesture;
            std::function<void (std::optional<juce::Colour>)> onColourEdited;
            void mouseDown (const juce::MouseEvent&) override;
            void mouseDrag (const juce::MouseEvent&) override;
            void mouseUp (const juce::MouseEvent&) override;
            void mouseDoubleClick (const juce::MouseEvent&) override;

        private:
            AccentWordmark& owner;
            const bool blueAccent;
            std::optional<juce::Colour> startingColour;
            bool draggingAccent = false;
        };
        const float artworkScale;
        const bool displayVersion;
        std::optional<juce::Rectangle<float>> artworkBounds;
        void setDragPosition (std::optional<juce::Point<float>>);
        std::optional<juce::Point<float>> dragPosition;
        LogoButton backdrop;
        std::optional<Palette::BackgroundTone> startingTone;
        bool draggingBackdrop = false;
        AccentLogoButton orangeLogo { *this, false }, blueLogo { *this, true };
        LogoButton textBrightnessLogo;
        std::optional<int> startingTextBrightness;
    };

    class GeneratorInspector : public juce::Component
    {
    public:
        explicit GeneratorInspector (EditorController&);
        void sync();
        void cancelGesture() { generator.cancelGesture(); }
        void generatePattern() { generator.apply(); }
        void setWideMode (bool wide);
        void visibilityChanged() override;
        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        EditorController& controller;
        PatternGenerator generator { controller };
        ValueSlider density { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
        ValueSlider chaos { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
        juce::Slider* activeFader = nullptr;
        std::array<juce::TextButton, drumGrooves.size()> grooveButtons;
        bool wideMode = false;
    };

    class PreviewPanel : public juce::Component
    {
    public:
        explicit PreviewPanel (EditorController&);
        ~PreviewPanel() override;
        std::function<void (int)> onTextBrightnessEdited;
        std::function<void (bool)> onAccentSelected;
        std::function<void (bool)> onThemeGesture;
        std::function<void (bool, std::optional<juce::Colour>)> onAccentColourEdited;
        std::function<void (Palette::BackgroundTone)> onBackgroundToneEdited;
        std::function<void()> onCopySelection;
        void mouseEnter (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void visibilityChanged() override;
        void sync();
        void updatePlayback();
        void paint (juce::Graphics&) override;
        void resized() override;
        void setInspectorBounds (juce::Rectangle<int>, bool wide = false);
        void setStepInspectorVisible (bool);
        void setCompact (bool, bool usePhoneLayout = false, bool onPhone = false);
        void setTouchRhythm (bool);
        void setCopyMode (bool enabled) { copy.setToggleState (enabled, juce::dontSendNotification); }
        juce::Component* openStepPopup() { return stepPopup.isVisible() ? &stepPopup : nullptr; }
        void showStepPopup (bool fillEmptySelection = false);
        void closeStepPopup();
        void setDisplayedLayer (Layer);
        void cancelGesture();
        void setImmediateCycleTaps (bool enabled) { cycle.setImmediateBeatTaps (enabled); }
        void setCycleInteractionCallback (std::function<void (bool)> callback) { cycle.onPointerInteraction = std::move (callback); }
        void commitPendingCycleEdit() { cycle.commitPendingBeatClick(); }

    private:
        struct ChildHoverListener : juce::MouseListener
        {
            explicit ChildHoverListener (PreviewPanel& p) : owner (p) {}
            void mouseEnter (const juce::MouseEvent& event) override { owner.mouseEnter (event); }
            void mouseMove (const juce::MouseEvent& event) override { owner.mouseMove (event); }
            void mouseExit (const juce::MouseEvent& event) override { owner.mouseExit (event); }
            PreviewPanel& owner;
        };
        AccentWordmark wordmark { 0.92f, false };
        ChildHoverListener childHoverListener { *this };
        EditorController& controller;
        bool compact = false;
        bool stepInspectorVisible = true;
        bool wideMode = false;
        juce::Rectangle<int> inspectorBounds;
        juce::TextButton remove { juce::String::fromUTF8 ("×") };
        juce::TextButton copy { "Copy" };
        class GlideButton final : public juce::TextButton
        {
        public:
            void paintButton (juce::Graphics&, bool hover, bool down) override;
            juce::Colour accent;
        };
        GlideButton glide;
        juce::Rectangle<int> glideCaptionBounds;
        ValueControl velocity, probability, nudge, span, roll;
        juce::TextButton rhythm { "Span / Split" };
        juce::Rectangle<int> cycleCaptionBounds;
        bool compactOnPhone = false;
        class StepPopup final : public juce::Component
        {
        public:
            explicit StepPopup (PreviewPanel& panel) : owner (panel) {}
            void paint (juce::Graphics&) override;
            void resized() override;
            void mouseDown (const juce::MouseEvent&) override;
            bool hitTest (int x, int y) override { return !trigger.contains (x, y); }
            PreviewPanel& owner;
            std::array<juce::TextButton, rhythmPresets.size()> options;
            juce::Rectangle<int> card, trigger;
            int dividerY = 0;
            juce::Path outline;
            melatonin::DropShadow glow { juce::Colours::transparentBlack, 10, {}, 1 };
        } stepPopup { *this };
        bool touchRhythm = false;
        int popupSource = -1;
        uint64_t popupEpoch = 0;
        std::optional<Selection> popupFillSelection;
        std::vector<Location> popupTargets;
        bool popupTargetsAreCurrent() const;
        bool ccValueInspector = false;
        bool glideAfterCycle = false;
        CycleEditor cycle;
        std::optional<juce::Colour> trackAccent;
        std::vector<std::pair<Location, Cell>> valueStarts;
        std::optional<Layer> previousLayer;
        size_t paintedSelectionCount = 0;
        void beginRelative (const juce::String&);
        void applyRelative (Layer, int);
        void resetSelectedValue (const juce::String&, int Cell::*, int);
        void updateHoverLayer (juce::Point<int>);
        void setHoverLayer (std::optional<Layer>);
    };
}
