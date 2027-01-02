#pragma once
#include "KshStyle.h"

namespace ksh::ui
{
    // The initiating press stays captured by the button. Listen there as well
    // as on the list, so a quick sweep and a second tap use the same hit test.
    class ChoiceList final : public juce::Component
    {
    public:
        explicit ChoiceList (juce::Component& source) : anchor (source), button (dynamic_cast<juce::TextButton*> (&source))
        {
            setVisible (false);
            setAlwaysOnTop (true);
            setWantsKeyboardFocus (true);
            if (button) button->setTriggeredOnMouseDown (true);
            anchor.setViewportIgnoreDragFlag (true);
            anchor.addMouseListener (this, false);
        }
        ~ChoiceList() override { anchor.removeMouseListener (this); }

        void open (juce::StringArray items, int current, std::function<void (int)> select,
                   juce::Rectangle<int> face = {}, int itemHeight = 42)
        {
            if (isVisible()) { close(); return; }
            auto* root = anchor.getTopLevelComponent();
            if (root == &anchor || items.isEmpty() || anchor.getHeight() == 0) return;
            choices = std::move (items);
            selected = current;
            highlighted = -1;
            onSelect = std::move (select);
            setBounds (root->getLocalBounds());
            if (face.isEmpty()) face = anchor.getLocalBounds();
            const auto source = root->getLocalArea (&anchor, face);
            const auto scale = static_cast<float> (source.getHeight()) / static_cast<float> (face.getHeight());
            const int target = juce::roundToInt (static_cast<float> (itemHeight) * scale);
            const int below = getHeight() - source.getBottom();
            const bool up = below < target * choices.size() && source.getY() > below;
            rowHeight = std::max (1, std::min (target, (up ? source.getY() : below) / choices.size()));
            const int height = rowHeight * choices.size();
            list = { source.getX(), up ? source.getY() - height : source.getBottom(), source.getWidth(), height };
            if (button) button->setToggleState (true, juce::dontSendNotification);
            root->addAndMakeVisible (*this);
            toFront (true);
        }

        void close()
        {
            setVisible (false);
            if (button) button->setToggleState (false, juce::dontSendNotification);
            if (auto* parent = getParentComponent()) parent->removeChildComponent (this);
        }

        void paint (juce::Graphics& g) override
        {
            const auto accent = popupAccent (&anchor);
            g.setColour (Palette::surface);
            g.fillRect (list);
            auto rows = list.toFloat();
            for (int i = 0; i < choices.size(); ++i)
            {
                const auto row = rows.removeFromTop (static_cast<float> (rowHeight));
                g.setColour (i == highlighted ? accent.withAlpha (0.28f) : i == selected ? accent.withAlpha (0.11f) : Palette::surface);
                g.fillRect (row);
                g.setColour (Palette::border);
                g.drawLine (row.getX(), row.getY(), row.getRight(), row.getY());
                if (i == selected)
                {
                    g.setColour (accent);
                    g.fillRect (row.withWidth (3));
                }
                const auto size = static_cast<float> (rowHeight) * 0.43f;
                text (g, choices[i], row.reduced (button ? 10.0f : 4.0f, 0), button ? size : std::min (size, row.getWidth() * 0.32f),
                      i == selected ? accent : Palette::text, true, button ? juce::Justification::centredLeft : juce::Justification::centred);
            }
            g.setColour (accent.withAlpha (0.65f));
            g.drawRect (list);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.eventComponent == this && index (e) < 0) close();
        }
        void mouseEnter (const juce::MouseEvent& e) override { mouseMove (e); }
        void mouseMove (const juce::MouseEvent& e) override { mouseDrag (e); }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (!isVisible()) return;
            highlighted = index (e);
            setMouseCursor (highlighted >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
            repaint (list);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (!isVisible()) return;
            if (!button && e.eventComponent == &anchor && e.getDistanceFromDragStart() <= 5) return;
            const int item = index (e);
            if (item >= 0) choose (item);
            else if (e.eventComponent == this || e.getDistanceFromDragStart() > 5) close();
        }
        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress::escapeKey) close();
            else if (key == juce::KeyPress::returnKey) choose (highlighted >= 0 ? highlighted : selected);
            else if (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey)
            {
                highlighted = std::clamp ((highlighted < 0 ? selected : highlighted) + (key == juce::KeyPress::upKey ? -1 : 1), 0, choices.size() - 1);
                repaint (list);
            }
            else return false;
            return true;
        }
    private:
        juce::Component& anchor;
        juce::TextButton* const button;
        juce::StringArray choices;
        std::function<void (int)> onSelect;
        juce::Rectangle<int> list;
        int selected = -1, highlighted = -1, rowHeight = 42;

        int index (const juce::MouseEvent& e) const
        {
            const auto point = getLocalPoint (e.eventComponent, e.getPosition());
            return list.contains (point) ? (point.y - list.getY()) / rowHeight : -1;
        }
        void choose (int item)
        {
            bool valid = anchor.getTopLevelComponent() == getParentComponent();
            for (auto* component = static_cast<juce::Component*> (&anchor); component != nullptr; component = component->getParentComponent())
                valid = valid && component->isVisible();
            close();
            if (item >= 0 && valid) onSelect (item);
        }
    };
}
