#pragma once

#include "KshEditorController.h"
#include "KshChoicePanel.h"
#include "KshLayout.h"

namespace ksh::ui
{
class SongView final : public juce::Component
{
    EditorController& controller;
    const Layout& gridLayout;
    ChoicePanel& choices;
    juce::TextButton mode, undo { "Undo" }, redo { "Redo" };
    std::array<juce::Rectangle<int>, Constants::sourceCount> pool;
    std::array<juce::Rectangle<int>, Song::capacity> tiles;
    juce::Rectangle<int> area;
    int offset = 0, limit = 0, selected = -1, playing = -1;
    int blockStep = -1;
    int pattern = -1, moving = -1, slot = -1, startOffset = 0;
    bool dragging = false;
    uint64_t epoch = 0;
    juce::Point<int> pointer;
    juce::TimedCallback hold { [this] { hold.stopTimer(); if (moving >= 0) options (moving); } };
    juce::TimedCallback scroll { [this]
    {
        const int delta = pointer.y < area.getY() + 20 ? -10 : pointer.y >= area.getBottom() - 20 ? 10 : 0;
        if (delta && dragging && area.contains (pointer))
        {
            setOffset (offset + delta);
            slot = insertion (pointer);
        }
    } };

    const Song& song() const { return controller.state.playback.song; }
    int length (int source) const { return controller.state.playback.sourceSettings[static_cast<size_t> (source)].stepCount; }
    static juce::String duration (int quarters) { return juce::String (quarters * 0.25, quarters % 4 == 0 ? 0 : quarters % 2 == 0 ? 1 : 2) + juce::String::fromUTF8 ("×"); }

    void drawPreview (juce::Graphics& g, juce::Rectangle<float> bounds, int source, int steps) const
    {
        const auto& playback = controller.state.playback;
        const auto& cells = playback.sources[static_cast<size_t> (source)];
        const auto& settings = playback.sourceSettings[static_cast<size_t> (source)];
        g.setColour (juce::Colours::black.withAlpha (0.48f));
        g.fillRoundedRectangle (bounds, 3);
        const auto mini = bounds.reduced (3, 2);
        const float dx = mini.getWidth() / static_cast<float> (steps);
        const float dy = mini.getHeight() / static_cast<float> (playback.channelCount);
        const float width = std::max (1.0f, dx - std::clamp (dx * 0.20f, 0.5f, 2.0f));
        const float height = std::max (1.0f, dy - std::min (1.0f, dy * 0.2f));
        g.setColour (Palette::accent.withAlpha (0.10f));
        for (int step = 0; step < steps; step += 4)
            g.fillRect (mini.getX() + dx * static_cast<float> (step), mini.getY(), dx, mini.getHeight());

        for (int ch = 0; ch < playback.channelCount; ++ch)
        {
            const auto channel = static_cast<size_t> (ch);
            g.setColour (Palette::channel (ch, controller.drumColors));
            const auto& loop = settings.loopRanges[channel];
            const float y = mini.getY() + dy * static_cast<float> (gridLayout.reverseTracks ? playback.channelCount - 1 - ch : ch);
            for (int step = 0; step < steps; ++step)
            {
                const int column = step % settings.stepCount;
                if (column >= loop.loopStart && column < loop.loopStart + loop.loopLength
                    && cells[channel][static_cast<size_t> (column)].enabled)
                    g.fillRect (mini.getX() + dx * static_cast<float> (step), y, width, height);
            }
        }
    }

    void change (Song next, const juce::String& label)
    {
        if (controller.processor.getUiBridge().getDocumentEpoch() != epoch || controller.editing()) return;
        if (!next.count) next.enabled = false;
        controller.command ("song", next.json(), label);
        sync();
    }

    void cancel()
    {
        hold.stopTimer();
        scroll.stopTimer();
        pattern = moving = slot = -1;
        dragging = false;
    }

    void insert (int index, Song::Block block, int from)
    {
        auto next = song();
        if (from >= next.count || index < 0 || index > next.count) return;
        if (from >= 0)
        {
            std::move (next.blocks.begin() + from + 1, next.blocks.begin() + next.count, next.blocks.begin() + from);
            --next.count;
            if (index > from) --index;
        }
        if (next.count == Song::capacity) return;
        std::move_backward (next.blocks.begin() + index, next.blocks.begin() + next.count, next.blocks.begin() + next.count + 1);
        next.blocks[static_cast<size_t> (index)] = block;
        if (!next.count && from < 0) next.enabled = true;
        ++next.count;
        selected = index;
        change (next, from < 0 ? "Add song block" : "Move song block");
        const auto tile = tiles[static_cast<size_t> (index)];
        setOffset (std::min (tile.getY(), std::max (offset, tile.getBottom() - area.getHeight())));
    }

    void remove (Song& next, int index)
    {
        cancel();
        std::move (next.blocks.begin() + index + 1, next.blocks.begin() + next.count, next.blocks.begin() + index);
        next.blocks[static_cast<size_t> (--next.count)] = {};
        selected = -1;
    }

    void options (int index)
    {
        cancel();
        selected = index;
        repaint();
        const auto block = song().blocks[static_cast<size_t> (index)];
        choices.reset ("Pattern " + juce::String (block.source + 1) + "  /  Length", Palette::accent);
        for (int q : { 1, 2, 3, 4, 6, 8, 12, 16, 32, 64 })
            choices.add (q, duration (q), block.quarters == q);
        choices.add (100, "Duplicate", false, false, song().count < Song::capacity);
        choices.add (101, "Remove");
        choices.open (*this, tiles[static_cast<size_t> (index)].translated (0, area.getY() - offset), 5, 2,
            [this, index, original = song(), document = epoch](int id)
            {
                if (!id || !isVisible() || document != epoch || original != song()) return;
                auto next = original;
                auto& item = next.blocks[static_cast<size_t> (index)];
                if (id == 100) return insert (index + 1, item, -1);
                if (id == 101)
                    remove (next, index);
                else item.quarters = id;
                change (next, id == 101 ? "Remove song block" : "Change block length");
            });
    }

    void setOffset (int value)
    {
        offset = std::clamp (value, 0, limit);
        repaint();
    }

    int insertion (juce::Point<int> p) const
    {
        p.y += offset - area.getY();
        for (int i = 0; i < song().count; ++i)
        {
            const auto box = tiles[static_cast<size_t> (i)];
            if (p.y < box.getY() || (p.y < box.getBottom() && p.x < box.getCentreX())) return i;
        }
        return song().count;
    }

public:
    SongView (EditorController& owner, const Layout& grid, ChoicePanel& panel) : controller (owner), gridLayout (grid), choices (panel)
    {
        setTitle ("Song arrangement");
        for (auto* b : { &mode, &undo, &redo })
        {
            b->setTitle (b->getButtonText());
            addAndMakeVisible (*b);
        }
        mode.getProperties().set ("gridToolbarAction", true);
        mode.setTitle ("Loop arrangement");
        mode.getProperties().set ("icon", "song");
        undo.getProperties().set ("icon", "undo");
        redo.getProperties().set ("icon", "redo");
        undo.getProperties().set ("historySegment", 0);
        redo.getProperties().set ("historySegment", 1);
        mode.setToggleable (true);
        mode.setTooltip ("Loop the arrangement during playback. Turn off to play the selected pattern.");
        mode.onClick = [this]
        {
            auto next = song();
            next.enabled = !next.enabled;
            change (next, "Toggle song playback");
        };
        undo.onClick = [this] { controller.undo(); };
        redo.onClick = [this] { controller.redo(); };
    }

    std::function<void()> onVisibility;
    void visibilityChanged() override
    {
        cancel();
        if (isVisible()) sync();
        if (onVisibility) onVisibility();
    }

    void sync()
    {
        if (epoch != controller.state.documentEpoch)
        {
            cancel();
            selected = -1;
            offset = 0;
            epoch = controller.state.documentEpoch;
        }
        if (moving >= song().count) cancel();
        mode.setEnabled (song().count > 0);
        mode.setToggleState (song().enabled, juce::dontSendNotification);
        undo.setEnabled (controller.canUndo());
        redo.setEnabled (controller.canRedo());
        resized();
        updatePlayback();
        repaint();
    }

    void updatePlayback()
    {
        const auto pos = controller.state.playback.timeline.at (song(), controller.playingGlobalStep);
        const int next = song().enabled && controller.playingStep > 0 ? pos.block : -1;
        if (playing != next || (next >= 0 && blockStep != pos.step))
        {
            playing = next;
            blockStep = pos.step;
            repaint (area);
        }
    }

    void resized() override
    {
        auto body = getLocalBounds().reduced (12, 6);
        const int side = gridLayout.compact ? 48 : Layout::touchTarget;
        auto top = body.removeFromTop (side);
        undo.setBounds (top.removeFromLeft (side));
        redo.setBounds (top.removeFromLeft (side - 1).withTrimmedLeft (-1));
        mode.setBounds (top.removeFromRight (side));
        body.removeFromTop (7);
        const int columns = body.getWidth() >= 16 * 44 ? 16 : 8;
        const int height = getHeight() >= 450 ? 78 : 44;
        for (int i = 0; i < 16; ++i)
        {
            const int x = body.getWidth() * (i % columns) / columns;
            const int end = body.getWidth() * (i % columns + 1) / columns;
            pool[static_cast<size_t> (i)] = { body.getX() + x, body.getY() + i / columns * height, end - x, height };
        }
        body.removeFromTop (height * (16 / columns) + 8);
        area = body.withTrimmedRight (8);
        int x = area.getX(), y = 0;
        const int row = getHeight() < 450 ? 56 : 80;
        for (int i = 0; i < song().count; ++i)
        {
            const auto& b = song().blocks[static_cast<size_t> (i)];
            const int width = std::min (area.getWidth(), std::max (70, b.steps (length (b.source)) * (row == 56 ? 6 : 9)));
            if (x + width > area.getRight()) { x = area.getX(); y += row; }
            tiles[static_cast<size_t> (i)] = { x, y, width, row };
            x += width;
        }
        limit = std::max (0, y + row - area.getHeight());
        setOffset (offset);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Palette::shell);
        const auto colour = Palette::accent;
        const auto title = mode.getBounds().withX (mode.getX() - 158).withWidth (148);
        text (g, song().enabled ? "Song mode on" : "Song mode off", title.toFloat(), 17,
              song().enabled ? Palette::accent : Palette::text, true, juce::Justification::centredRight);
        for (size_t i = 0; i < pool.size(); ++i)
        {
            auto box = pool[i].toFloat().reduced (2);
            const int source = static_cast<int> (i);
            g.setColour (colour.withAlpha (source == pattern ? 0.24f : 0.07f));
            g.fillRoundedRectangle (box, 6);
            g.setColour (colour.withAlpha (source == pattern ? 0.8f : 0.30f));
            g.drawRoundedRectangle (box, 6, 1);
            const bool compact = box.getHeight() <= 50;
            text (g, juce::String (source + 1), box.removeFromTop (compact ? 18 : 27), compact ? 15 : 20, Palette::text, true);
            drawPreview (g, box.reduced (4, 0).withTrimmedBottom (4), source, length (source));
        }
        g.setColour (Palette::app);
        g.fillRoundedRectangle (area.toFloat(), 7);
        if (!song().count)
            text (g, "Drop a pattern here", area.toFloat(), 20, Palette::muted, true);
        if (limit)
        {
            const float scale = static_cast<float> (area.getHeight()) / static_cast<float> (area.getHeight() + limit);
            g.setColour (Palette::muted);
            g.fillRoundedRectangle (static_cast<float> (area.getRight() + 3), static_cast<float> (area.getY()) + scale * static_cast<float> (offset),
                                    4, std::max (8.0f, scale * static_cast<float> (area.getHeight())), 2);
        }
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (area);
        for (int i = 0; i < song().count; ++i)
        {
            const auto box = tiles[static_cast<size_t> (i)].translated (0, area.getY() - offset).toFloat().reduced (3);
            if (!area.intersects (box.toNearestInt())) continue;
            const auto& b = song().blocks[static_cast<size_t> (i)];
            g.setColour (colour.withAlpha (moving == i && dragging ? 0.05f : i == playing ? 0.38f : i == selected ? 0.22f : 0.14f));
            g.fillRoundedRectangle (box, 6);
            g.setColour (i == selected ? Palette::text : colour.withAlpha (i == playing ? 1.0f : 0.45f));
            g.drawRoundedRectangle (box, 6, i == playing || i == selected ? 2.0f : 1.0f);
            auto content = box.reduced (5, 0);
            const bool compact = box.getHeight() <= 50 || box.getWidth() < 80;
            auto header = content.removeFromTop (box.getHeight() <= 50 ? 20 : 27);
            const auto number = header.removeFromLeft (compact ? 21 : 28);
            text (g, juce::String (b.source + 1), number, compact ? 16 : 20, Palette::text, true);
            text (g, duration (b.quarters), header.removeFromRight (std::min (header.getWidth(), 40.0f)), compact ? 12 : 14, Palette::text, true);
            drawPreview (g, content.withTrimmedBottom (7), b.source, b.steps (length (b.source)));
            if (playing == i)
            {
                const float progress = static_cast<float> (blockStep + 1) / static_cast<float> (b.steps (length (b.source)));
                g.setColour (Palette::text);
                g.fillRoundedRectangle (box.getX() + 4, box.getBottom() - 5, (box.getWidth() - 8) * progress, 3, 1.5f);
            }
            if (slot == i || (slot == song().count && i + 1 == slot))
            {
                g.setColour (Palette::accent);
                g.fillRect (slot == i ? box.getX() - 3 : box.getRight(), box.getY(), 3.0f, box.getHeight());
            }
        }
        if (dragging && pattern >= 0)
        {
            const auto ghost = juce::Rectangle<float> (58, 42).withCentre (pointer.toFloat().translated (0, -14));
            g.setColour (Palette::accent);
            g.fillRoundedRectangle (ghost, 6);
            text (g, juce::String (pattern + 1), ghost, 20, Palette::app, true);
        }
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            cancel();
            setVisible (false);
            return true;
        }
        if (key != juce::KeyPress::deleteKey && key != juce::KeyPress::backspaceKey) return false;
        if (juce::isPositiveAndBelow (selected, song().count))
        {
            auto next = song();
            remove (next, selected);
            change (next, "Remove song block");
        }
        return true;
    }

    int blockAt (juce::Point<int> point) const
    {
        if (area.contains (point))
            for (int i = 0; i < song().count; ++i)
                if (tiles[static_cast<size_t> (i)].contains (point.translated (0, offset - area.getY()))) return i;
        return -1;
    }

    void mouseEnter (const juce::MouseEvent& e) override { mouseMove (e); }
    void mouseMove (const juce::MouseEvent& e) override
    {
        if (dragging) return;
        const auto pos = e.getPosition();
        const bool add = std::ranges::any_of (pool, [pos] (const auto& r) { return r.contains (pos); });
        setMouseCursor (add || blockAt (pos) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        cancel();
        startOffset = offset;
        pointer = e.getPosition();
        for (size_t i = 0; i < pool.size(); ++i)
            if (pool[i].contains (pointer)) pattern = static_cast<int> (i);
        if (const int i = blockAt (pointer); i >= 0)
        {
            if (e.mods.isPopupMenu()) return options (i);
            moving = selected = i;
            pattern = song().blocks[static_cast<size_t> (i)].source;
            hold.startTimer (480);
        }
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 5 && !dragging) return;
        hold.stopTimer();
        if (pattern < 0) return setOffset (startOffset - e.getDistanceFromDragStartY());
        if (!dragging) scroll.startTimer (35);
        setMouseCursor (moving < 0 ? juce::MouseCursor::CopyingCursor : juce::MouseCursor::DraggingHandCursor);
        dragging = true;
        pointer = e.getPosition();
        slot = area.contains (pointer) ? insertion (pointer) : -1;
        repaint();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        const auto index = dragging ? slot : moving < 0 ? song().count : -1;
        const int from = moving;
        const int source = pattern;
        cancel();
        mouseMove (e);
        if (index >= 0 && source >= 0)
            insert (index, from < 0 ? Song::Block { source, 4 } : song().blocks[static_cast<size_t> (from)], from);
        repaint();
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        setOffset (offset - juce::roundToInt (wheel.deltaY * 200));
    }
};
}
