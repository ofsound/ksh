#pragma once
#include "KshStyle.h"

namespace ksh::ui
{
    // Editor-local so touch events, scaling and popup artwork stay in KSH.
    class ChoicePanel final : public juce::Component
    {
        struct Choice final : juce::TextButton
        {
            bool marked = false;
            juce::Colour accent;

            void paintButton (juce::Graphics& g, bool hover, bool down) override
            {
                const auto face = getLocalBounds().toFloat().reduced (2);
                const bool active = getToggleState();
                const bool lit = hover || down || hasKeyboardFocus (false);
                g.setColour (active ? accent : lit ? Palette::controls.raised : Palette::controls.surface);
                g.fillRoundedRectangle (face, 5);
                g.setColour (lit ? accent : Palette::controls.border.withAlpha (0.5f));
                g.drawRoundedRectangle (face.reduced (0.5f), 5, 1);
                const auto ink = active ? Palette::app : isEnabled() ? Palette::text : Palette::faint;
                ksh::ui::text (g, getButtonText(), face.reduced (4, 0), 15, ink, true);
                if (marked)
                {
                    g.setColour (active ? ink : accent);
                    g.fillEllipse (face.getRight() - 10, face.getY() + 5, 5, 5);
                }
            }
        };

        juce::OwnedArray<Choice> choices;
        juce::Rectangle<int> body, anchor;
        juce::Colour accent;
        int divider = 0;
        melatonin::DropShadow glow { juce::Colours::transparentBlack, 10, {}, 1 };
        std::function<void (int)> select;

    public:
        ChoicePanel()
        {
            setAlwaysOnTop (true);
            setWantsKeyboardFocus (true);
            setFocusContainerType (FocusContainerType::keyboardFocusContainer);
        }

        void reset (const juce::String& title, juce::Colour colour)
        {
            dismiss();
            setTitle (title);
            accent = colour;
            choices.clear();
        }

        void add (int id, const juce::String& label, bool active = false, bool marked = false, bool enabled = true)
        {
            auto* button = choices.add (new Choice());
            button->setButtonText (label);
            button->setTitle (label);
            button->setEnabled (enabled);
            button->setToggleState (active, juce::dontSendNotification);
            button->setMouseCursor (juce::MouseCursor::PointingHandCursor);
            button->accent = accent;
            button->marked = marked;
            button->onClick = [this, id]
            {
                auto action = std::move (select);
                dismiss();
                if (action) action (id);
            };
            addAndMakeVisible (button);
        }

        void open (juce::Component& owner, juce::Rectangle<int> target, int columns, int rows, std::function<void (int)> action, int gridCount = 0)
        {
            auto* parent = getParentComponent();
            if (!parent) return;
            select = std::move (action);
            setBounds (parent->getLocalBounds());
            anchor = getLocalArea (&owner, target);
            const auto available = getLocalBounds().reduced (12);
            const int width = std::min (388, available.getWidth());
            const int height = std::min (62 + 46 * (rows + 1), available.getHeight());
            body = anchor.withSizeKeepingCentre (width, height);
            if (anchor.getBottom() + 10 + height <= available.getBottom())
                body.setY (anchor.getBottom() + 10);
            else if (anchor.getY() - 10 - height >= available.getY())
                body.setY (anchor.getY() - 10 - height);
            else
                body.setX (anchor.getCentreX() > available.getCentreX() ? anchor.getX() - width - 10 : anchor.getRight() + 10);
            body = body.constrainedWithin (available);
            auto content = body.reduced (10).withTrimmedTop (30);
            const int rowHeight = (content.getHeight() - 12) / (rows + 1);
            if (!gridCount) gridCount = rows * columns;
            for (int row = 0; row <= rows; ++row)
            {
                if (row == rows)
                    divider = content.removeFromTop (12).getCentreY();
                auto line = content.removeFromTop (rowHeight);
                const int first = row == rows ? gridCount : row * columns;
                const int count = row == rows ? choices.size() - first : std::min (columns, gridCount - first);
                for (int i = 0; i < count; ++i)
                    choices[first + i]->setBounds (line.removeFromLeft (line.getWidth() / (count - i)));
            }
            setVisible (true);
            toFront (false);
            enterModalState (false);
            if (isShowing()) grabKeyboardFocus();
            repaint();
        }

        void dismiss()
        {
            select = {};
            if (isCurrentlyModal()) exitModalState (0);
            setVisible (false);
        }

        void parentSizeChanged() override { dismiss(); }
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (!body.contains (e.getPosition())) dismiss();
        }
        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress::escapeKey) dismiss();
            return true;
        }
        void paint (juce::Graphics& g) override
        {
            paintPopupPanel (g, popupPanelOutline (body.toFloat(), 7, anchor.toFloat()), accent, glow);
            text (g, getTitle(), body.toFloat().reduced (16, 0).withHeight (40), 17, Palette::text, true, juce::Justification::centredLeft);
            g.setColour (Palette::controls.border);
            g.drawHorizontalLine (divider, static_cast<float> (body.getX() + 12), static_cast<float> (body.getRight() - 12));
        }
    };
}
