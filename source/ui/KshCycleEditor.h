#pragma once
#include "KshEditorController.h"
#include "KshStyle.h"
#include "KshLayout.h"
namespace ksh::ui
{
    class CycleEditor : public juce::Component, private juce::Timer
    {
    public:
        explicit CycleEditor (EditorController& c) : controller (c)
        {
            setTitle ("Cycle pattern");
            handle.setMouseCursor (horizontalResizeCursor());
            handle.setTitle ("Cycle length");
            handle.setWantsKeyboardFocus (true);
            addAndMakeVisible (handle);
            for (int i = 0; i < 8; ++i)
            {
                auto& b = bits[static_cast<size_t> (i)];
                b.owner = this;
                b.index = i;
                addAndMakeVisible (b);
                b.setButtonText (juce::String (i + 1));
                b.setTooltip ("Drag active beats to move them. Double-click to reset the cycle.");
                b.onClick = [this, i] { toggleBeat (i, locations()); };
            }
        }
        ~CycleEditor() override { handle.cancel(); }
        std::function<std::vector<Location>()> locations = [] { return std::vector<Location>(); };
        std::function<void (bool pressed)> onPointerInteraction;
        bool inlineLayout = false;
        bool compact = false;
        bool editAllSplits = false;
        int captionHeight = 0;
        bool outlinedOnBareInspector = false;
        void setImmediateBeatTaps (bool enabled)
        {
            if (std::exchange (immediateBeatTaps, enabled) == enabled)
                return;
            for (auto& bit : bits)
                bit.setTooltip (enabled ? "Tap to change a beat. Double-tap to reset the cycle. Drag active beats to move them."
                                        : "Drag active beats to move them. Double-click to reset the cycle.");
        }
        void setBeatAccent (std::optional<juce::Colour> colour)
        {
            if (beatAccent == colour)
                return;
            beatAccent = colour;
            repaint();
            handle.repaint();
            for (auto& bit : bits)
                bit.repaint();
        }
        int preferredWidth (int height) const
        {
            const int side = juce::jmax (0, height - (inlineLayout ? 8 : 56));
            return 2 * beatPadding + 8 * side + 7 * beatGap + Layout::trackEndHandleSpace;
        }
        void cancelGesture()
        {
            handle.cancel();
            cancelBitDrag();
            cancelPendingClick();
        }
        void commitPendingBeatClick() { finishPendingClick (false); }
        void sync()
        {
            const auto list = locations();
            const auto split = selectedSplit();
            setTitle (split ? "Cycle for split " + juce::String (*split + 1) : juce::String ("Cycle pattern"));
            setEnabled (!list.empty());
            const auto cell = list.empty() ? Cell {} : controller.cell (list.front());
            auto c = cycleFor (cell);
            if (pendingClick && clickTargetMatches (*pendingClick, list))
                c = cycleAfterClick (cell, pendingClick->index);
            updatePlayback();
            const std::tuple shown { !list.empty(), c.cycle, c.cycleMask, compact };
            if (displayed == shown)
                return;
            displayed = shown;
            cycleLength = c.cycle;
            resized();
            for (int i = 0; i < 8; ++i)
            {
                auto& bit = bits[static_cast<size_t> (i)];
                bit.inCycle = i < c.cycle;
                bit.setToggleState (i < c.cycle && (c.cycleMask & (1 << i)) != 0, juce::dontSendNotification);
                bit.repaint();
            }
            repaint();
        }
        void updatePlayback()
        {
            const auto list = locations();
            const auto split = selectedSplit();
            const auto now = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < 8; ++i)
            {
                const bool flashing = controller.playingStep > 0 && std::any_of (list.begin(), list.end(), [&] (Location p)
                {
                    const auto track = static_cast<size_t> (p.channel);
                    const auto step = static_cast<size_t> (p.step);
                    if (controller.sourceCycleFlashes[track][step] <= now)
                        return false;
                    const auto& phases = controller.sourceSplitCycleSteps[track][step];
                    if (split)
                        return phases[static_cast<size_t> (*split)] == i + 1;
                    if (editAllSplits && controller.splitCount (p) > 1)
                    {
                        const auto end = phases.begin() + controller.splitCount (p);
                        return std::find (phases.begin(), end, i + 1) != end;
                    }
                    return controller.sourceCycleSteps[track][step] == i + 1;
                });
                auto& bit = bits[static_cast<size_t> (i)];
                if (bit.flashing != flashing)
                {
                    bit.flashing = flashing;
                    bit.repaint();
                }
            }
        }
        void resized() override
        {
            const int top = captionHeight + (inlineLayout ? 4 : 10);
            const int availableHeight = juce::jmax (0, getHeight() - captionHeight - (inlineLayout ? 8 : 56));
            const int padding = compact ? 4 : beatPadding;
            const int gap = compact ? 2 : beatGap;
            const int handleSpace = compact ? Layout::trackHandleWidth + gap : Layout::trackEndHandleSpace;
            const int availableWidth = juce::jmax (0, getWidth() - 2 * padding - 7 * gap - handleSpace);
            const int side = juce::jmin (availableWidth / 8, availableHeight);
            const int length = juce::jlimit (1, 8, cycleLength);
            const int beatHeight = inlineLayout ? availableHeight : side;
            cellStride = side + gap;
            for (int i = 0; i < 8; ++i)
            {
                auto& beat = bits[static_cast<size_t> (i)];
                beat.fontHeight = inlineLayout ? (compact ? 17.0f : 21.0f) : 12.0f;
                // Keep the full touch area of the final active beat clear of the grip.
                const int shift = compact && i >= length ? handleSpace : 0;
                beat.setBounds (padding + i * cellStride + shift, top, side, beatHeight);
            }
            const int lastBeatRight = bits[static_cast<size_t> (length - 1)].getRight();
            const int gripWidth = compact ? Layout::trackHandleWidth : juce::jmin (Layout::trackHandleWidth, cellStride - 2);
            const int gripX = lastBeatRight + (compact ? gap : gap / 2 - gripWidth / 2);
            handle.setBounds (gripX, top, gripWidth, beatHeight);
            handle.toFront (false);
        }
        void paint (juce::Graphics& g) override
        {
            const auto first = bits.front().getBounds().toFloat();
            const auto last = bits[static_cast<size_t> (juce::jlimit (1, 8, cycleLength) - 1)].getBounds().toFloat();
            const auto range = first.getUnion (last).expanded (3, 3);
            const float alpha = isEnabled() ? 1.0f : 0.35f;
            g.setColour (accent().withAlpha ((outlinedOnBareInspector ? 0.14f : 0.08f) * alpha));
            g.fillRoundedRectangle (range, 6);
            const auto edge = outlinedOnBareInspector ? accent().interpolatedWith (Palette::text, 0.35f) : accent();
            g.setColour (edge.withAlpha ((outlinedOnBareInspector ? 0.68f : 0.42f) * alpha));
            g.drawRoundedRectangle (range, 6, outlinedOnBareInspector ? 1.5f : 1.0f);
            if (!inlineLayout)
                text (g, "CYCLE", { 120.0f, static_cast<float> (getHeight() - 30), static_cast<float> (getWidth() - 132), 20.0f }, 10, Palette::muted, true, juce::Justification::centredRight);
        }
        void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
        {
            const int delta = wheelSteps.read (event, wheel, 1);
            if (!isEnabled() || delta == 0 || bitDragging || pendingClick)
                return;
            const auto list = locations();
            if (list.empty())
                return;
            controller.wheelEdit (*this, selectedSplit().value_or (-1), "Cycle length", [&]
            {
                for (const auto location : list)
                {
                    const auto cycle = cycleFor (controller.cell (location));
                    const auto length = juce::jlimit (1, std::max (8, cycle.cycle), cycle.cycle + delta);
                    if (length != cycle.cycle)
                        setCycle (length, cycle.cycleMask, { location });
                }
            });
        }
        void mouseDown (const juce::MouseEvent& event) override
        {
            if (isEnabled() && event.mods.isLeftButtonDown() && !event.mods.isPopupMenu())
                notifyPointerInteraction (true);
        }
        void mouseUp (const juce::MouseEvent&) override { notifyPointerInteraction (false); }
        void mouseDoubleClick (const juce::MouseEvent& event) override
        {
            if (!isEnabled() || !event.mods.isLeftButtonDown() || event.mods.isPopupMenu()
                || event.mouseWasDraggedSinceMouseDown() || !getLocalBounds().contains (event.getEventRelativeTo (this).getPosition())
                || controller.editing())
                return;
            if (pendingClick)
            {
                finishPendingClick (true);
                return;
            }
            controller.refresh();
            resetCycle (locations());
        }

    private:
        static constexpr int beatPadding = 10;
        static constexpr int beatGap = 4;
        EditorController& controller;
        void notifyPointerInteraction (bool pressed)
        {
            if (onPointerInteraction)
                onPointerInteraction (pressed);
        }
        bool immediateBeatTaps = false;
        std::optional<juce::Colour> beatAccent;
        juce::Colour accent() const { return beatAccent.value_or (Palette::accent); }
        int dragFrom = -1, dragTo = -1, dragSource = -1;
        std::optional<int> dragSplit;
        bool bitDragging = false;
        uint64_t dragEpoch = 0;
        std::vector<Location> dragLocations;
        std::vector<Cell> dragCells;
        struct PendingClick
        {
            int index, source;
            uint64_t epoch;
            std::optional<int> split;
            std::vector<Location> locations;
            std::vector<Cell> cells;
        };
        std::optional<PendingClick> pendingClick;
        struct Cycle
        {
            int cycle, cycleMask;
        };
        bool usesSplitCycle (const Cell& cell) const
        {
            return editAllSplits && cell.roll > 1;
        }
        std::optional<int> selectedSplit() const
        {
            if (const auto split = controller.selectedSplitCycle(); editAllSplits && split)
                return split->index;
            return {};
        }
        Cycle cycleFor (const Cell& cell) const
        {
            if (!usesSplitCycle (cell))
                return { cell.cycle, cell.cycleMask };
            const auto& gate = cell.splitGates[static_cast<size_t> (selectedSplit().value_or (0))];
            return { gate.cycle(), gate.cycleMask() };
        }
        void setCycle (int length, int mask, const std::vector<Location>& list)
        {
            controller.setCycle (length, mask, list, editAllSplits);
        }
        Cycle cycleAfterClick (const Cell& cell, int index) const
        {
            const auto first = cycleFor (cell);
            const int length = juce::jmax (first.cycle, index + 1);
            const int mask = index >= first.cycle ? first.cycleMask : first.cycleMask ^ (1 << index);
            return { length, usesSplitCycle (cell) ? mask : normalizeCycleMask (mask, length) };
        }
        void toggleBeat (int index, const std::vector<Location>& list)
        {
            if (list.empty())
                return;
            const auto next = cycleAfterClick (controller.cell (list.front()), index);
            beginEdit ("Cycle pattern");
            setCycle (next.cycle, next.cycleMask, list);
            endEdit();
            sync();
        }
        void queueBeatClick (int index, const juce::MouseEvent& event)
        {
            pendingClick = PendingClick { index, dragSource, dragEpoch, dragSplit, dragLocations, dragCells };
            startTimer (juce::jmax (1, juce::MouseEvent::getDoubleClickTimeout() - event.getLengthOfMousePress()));
            // Show the toggle immediately while the double-click can still replace the edit with a reset.
            sync();
        }
        void cancelPendingClick()
        {
            stopTimer();
            if (std::exchange (pendingClick, std::nullopt))
                sync();
        }
        bool clickTargetMatches (const PendingClick& click, const std::vector<Location>& list) const
        {
            if (controller.editing() || controller.processor.getUiBridge().getDocumentEpoch() != click.epoch
                || controller.source() != click.source || list != click.locations || selectedSplit() != click.split)
                return false;
            for (size_t i = 0; i < list.size(); ++i)
                if (controller.cell (list[i]) != click.cells[i])
                    return false;
            return true;
        }
        void finishPendingClick (bool reset)
        {
            stopTimer();
            const auto click = std::exchange (pendingClick, std::nullopt);
            if (!click)
                return;
            controller.refresh();
            if (!isEnabled() || !clickTargetMatches (*click, locations()))
            {
                sync();
                return;
            }
            if (reset)
                resetCycle (click->locations);
            else
                toggleBeat (click->index, click->locations);
        }
        void resetCycle (const std::vector<Location>& list)
        {
            if (list.empty())
                return;
            beginEdit ("Reset cycle");
            setCycle (CellDefaults::cycle, CellDefaults::cycleMask, list);
            endEdit();
            sync();
        }
        void timerCallback() override { finishPendingClick (false); }
        void cancelBitDrag()
        {
            dragFrom = dragTo = -1;
            bitDragging = false;
            dragLocations.clear();
            dragCells.clear();
            for (auto& bit : bits)
                bit.repaint();
        }
        void startBitDrag (int index)
        {
            cancelBitDrag();
            const auto list = locations();
            if (!isEnabled() || list.empty())
                return;
            const auto first = cycleFor (controller.cell (list.front()));
            const bool canMove = index < first.cycle && (first.cycleMask & (1 << index)) != 0;
            if (!canMove && immediateBeatTaps)
                return;
            if (canMove)
                dragFrom = dragTo = index;
            dragSource = controller.source();
            dragEpoch = controller.state.documentEpoch;
            dragSplit = selectedSplit();
            dragLocations = list;
            for (auto p : list)
                dragCells.push_back (controller.cell (p));
        }
        void updateBitDrag (const juce::MouseEvent& e)
        {
            if (dragFrom < 0 || e.getDistanceFromDragStart() < 4)
                return;
            const auto point = e.getEventRelativeTo (this).position;
            // Pencil drift within the pressed beat is still a tap.
            if (!bitDragging && e.source.isPen() && bits[static_cast<size_t> (dragFrom)].getBounds().toFloat().contains (point))
                return;
            bitDragging = true;
            dragTo = -1;
            for (int i = 0; i < juce::jmin (8, cycleLength); ++i)
                if (bits[static_cast<size_t> (i)].getBounds().toFloat().contains (point))
                    dragTo = i;
            for (auto& bit : bits)
                bit.repaint();
        }
        void finishBitDrag()
        {
            bool valid = isEnabled() && dragFrom >= 0 && dragTo >= 0 && dragFrom != dragTo
                         && controller.source() == dragSource && controller.state.documentEpoch == dragEpoch
                         && locations() == dragLocations && selectedSplit() == dragSplit;
            for (size_t i = 0; valid && i < dragLocations.size(); ++i)
                valid = controller.cell (dragLocations[i]) == dragCells[i];
            if (valid)
            {
                beginEdit ("Move cycle beat");
                for (size_t i = 0; i < dragLocations.size(); ++i)
                {
                    const auto cell = cycleFor (dragCells[i]);
                    if (dragTo < cell.cycle && (cell.cycleMask & (1 << dragFrom)) != 0)
                        setCycle (cell.cycle, (cell.cycleMask & ~(1 << dragFrom)) | (1 << dragTo), { dragLocations[i] });
                }
                endEdit();
            }
            cancelBitDrag();
            sync();
        }
        std::optional<Layer> previousLayer;
        void beginEdit (const juce::String& label)
        {
            previousLayer = controller.layer;
            controller.layer = Layer::cycle;
            controller.begin (label);
            controller.notify();
        }
        void restoreLayer()
        {
            if (previousLayer.has_value())
            {
                controller.layer = *previousLayer;
                previousLayer.reset();
            }
        }
        void endEdit()
        {
            restoreLayer();
            controller.commit();
            controller.notify();
        }
        WheelSteps wheelSteps;
        int cycleLength = 1;
        int cellStride = 4;
        std::optional<std::tuple<bool, int, int, bool>> displayed;
        class LengthHandle : public juce::Component, public juce::TooltipClient
        {
        public:
            explicit LengthHandle (CycleEditor& editor) : owner (editor) {}
            juce::String getTooltip() override
            {
                return owner.immediateBeatTaps ? "Drag to change cycle length. Double-tap to reset the cycle."
                                               : "Scroll, drag or use arrow keys to set cycle length. Double-click to reset the cycle.";
            }
            void enablementChanged() override
            {
                const bool active = isEnabled();
                setMouseCursor (active ? horizontalResizeCursor() : juce::MouseCursor (juce::MouseCursor::NormalCursor));
                setWantsKeyboardFocus (active);
                setInterceptsMouseClicks (active, false);
                if (!active)
                    cancel();
                repaint();
            }
            void paint (juce::Graphics& g) override
            {
                paintLengthGrip (g, getLocalBounds().toFloat().reduced (0, 2),
                                 isEnabled() && (dragging || isMouseOver() || hasKeyboardFocus (false)) ? owner.accent() : Palette::text, isEnabled() ? 1.0f : 0.35f);
            }
            void focusGained (FocusChangeType) override { repaint(); }
            void focusLost (FocusChangeType) override { repaint(); }
            void mouseEnter (const juce::MouseEvent&) override { repaint(); }
            void mouseExit (const juce::MouseEvent&) override { repaint(); }
            void mouseDown (const juce::MouseEvent& e) override
            {
                if (!isEnabled() || !e.mods.isLeftButtonDown())
                    return;
                owner.finishPendingClick (false);
                targets = owner.locations();
                if (targets.empty())
                    return;
                owner.notifyPointerInteraction (true);
                split = owner.selectedSplit();
                if (isShowing())
                    grabKeyboardFocus();
                dragStartX = e.getEventRelativeTo (&owner).position.x;
                dragStartLength = owner.cycleLength;
                dragging = true;
                repaint();
                owner.beginEdit ("Cycle length");
            }
            void mouseDrag (const juce::MouseEvent& e) override
            {
                if (!dragging)
                    return;
                if (!isEnabled() || owner.locations() != targets || owner.selectedSplit() != split)
                {
                    cancel();
                    return;
                }
                const float x = e.getEventRelativeTo (&owner).position.x;
                const float width = static_cast<float> (owner.cellStride);
                apply (juce::jlimit (1, 8, dragStartLength + juce::roundToInt ((x - dragStartX) / width)));
            }
            void mouseUp (const juce::MouseEvent&) override
            {
                owner.notifyPointerInteraction (false);
                if (!isEnabled() || owner.locations() != targets || owner.selectedSplit() != split)
                {
                    cancel();
                    return;
                }
                if (dragging)
                {
                    dragging = false;
                    repaint();
                    owner.endEdit();
                }
            }
            void mouseDoubleClick (const juce::MouseEvent& event) override { owner.mouseDoubleClick (event); }
            bool keyPressed (const juce::KeyPress& key) override
            {
                if (!isEnabled())
                    return false;
                if (key == juce::KeyPress::escapeKey && dragging)
                {
                    cancel();
                    return true;
                }
                const int delta = key == juce::KeyPress::leftKey ? -1 : key == juce::KeyPress::rightKey ? 1 : 0;
                if (delta == 0 || dragging)
                    return false;
                owner.finishPendingClick (false);
                targets = owner.locations();
                if (targets.empty())
                    return false;
                owner.beginEdit ("Cycle length");
                apply (juce::jlimit (1, 8, owner.cycleLength + delta));
                owner.endEdit();
                return true;
            }
        private:
            void apply (int n)
            {
                for (auto target : targets)
                {
                    const auto cell = owner.cycleFor (owner.controller.cell (target));
                    if (cell.cycle != n)
                        owner.setCycle (n, cell.cycleMask, { target });
                }
                owner.sync();
            }
        public:
            void cancel()
            {
                if (dragging)
                {
                    dragging = false;
                    owner.notifyPointerInteraction (false);
                    repaint();
                    owner.restoreLayer();
                    owner.controller.cancel();
                }
            }
        private:
            CycleEditor& owner;
            std::optional<int> split;
            float dragStartX = 0.0f;
            int dragStartLength = 1;
            bool dragging = false;
            std::vector<Location> targets;
        } handle { *this };
        class CycleBit : public juce::TextButton
        {
        public:
            CycleEditor* owner = nullptr;
            int index = 0;
            bool inCycle = false, flashing = false;
            float fontHeight = 14;
            void mouseDown (const juce::MouseEvent& e) override
            {
                suppressClick = false;
                armedMove = false;
                juce::TextButton::mouseDown (e);
                if (isEnabled() && e.mods.isLeftButtonDown())
                {
                    owner->notifyPointerInteraction (true);
                    if (owner->pendingClick && owner->pendingClick->index == index && e.getNumberOfClicks() >= 2)
                        owner->stopTimer();
                    else
                        owner->finishPendingClick (false);
                    owner->startBitDrag (index);
                    armedMove = owner->dragFrom >= 0;
                }
            }
            void mouseDrag (const juce::MouseEvent& e) override
            {
                juce::TextButton::mouseDrag (e);
                owner->updateBitDrag (e);
                suppressClick = suppressClick || owner->bitDragging;
            }
            void mouseExit (const juce::MouseEvent& e) override
            {
                juce::TextButton::mouseExit (e);
                if (e.source.canHover() && !e.mods.isAnyMouseButtonDown()
                    && owner->pendingClick && owner->pendingClick->index == index)
                    owner->commitPendingBeatClick();
            }
            void mouseUp (const juce::MouseEvent& e) override
            {
                owner->notifyPointerInteraction (false);
                if (suppressClick || (armedMove && owner->dragFrom < 0))
                {
                    owner->cancelPendingClick();
                    if (owner->bitDragging)
                        owner->updateBitDrag (e);
                    setState (juce::Button::buttonNormal);
                    owner->finishBitDrag();
                }
                else if (owner->immediateBeatTaps)
                {
                    owner->cancelBitDrag();
                    if (e.getNumberOfClicks() >= 2 && !e.mouseWasDraggedSinceMouseDown())
                        setState (juce::Button::buttonNormal);
                    juce::TextButton::mouseUp (e);
                }
                else
                {
                    const bool clicked = isDown() && e.mods.isLeftButtonDown() && !e.mods.isPopupMenu()
                        && !e.mouseWasDraggedSinceMouseDown() && getLocalBounds().contains (e.getPosition());
                    if (clicked && e.getNumberOfClicks() >= 2)
                    {
                        // JUCE delivers mouseDoubleClick after this release.
                        setState (juce::Button::buttonNormal);
                    }
                    else if (owner->pendingClick && owner->pendingClick->index == index)
                    {
                        setState (juce::Button::buttonNormal);
                        owner->finishPendingClick (clicked && e.getNumberOfClicks() >= 2);
                    }
                    else if (clicked && !owner->dragLocations.empty() && e.getNumberOfClicks() == 1)
                    {
                        // Let a double-click replace this toggle with one undoable reset.
                        setState (juce::Button::buttonNormal);
                        owner->queueBeatClick (index, e);
                    }
                    owner->cancelBitDrag();
                    juce::TextButton::mouseUp (e);
                }
            }
            void mouseDoubleClick (const juce::MouseEvent& event) override { owner->mouseDoubleClick (event); }
            bool keyPressed (const juce::KeyPress& key) override
            {
                if (key == juce::KeyPress::escapeKey && (owner->dragFrom >= 0 || owner->pendingClick))
                {
                    owner->notifyPointerInteraction (false);
                    suppressClick = true;
                    owner->cancelPendingClick();
                    owner->cancelBitDrag();
                    setState (juce::Button::buttonNormal);
                    return true;
                }
                return juce::TextButton::keyPressed (key);
            }
        private:
            bool suppressClick = false, armedMove = false;
        public:
            void paintButton (juce::Graphics& g, bool, bool down) override
            {
                const auto r = getLocalBounds().toFloat().reduced (0.5f);
                const bool preview = owner != nullptr && owner->bitDragging && owner->dragTo >= 0;
                const bool on = preview && index == owner->dragTo ? true : preview && index == owner->dragFrom ? false : getToggleState();
                auto background = on ? owner->accent() : inCycle ? Palette::controls.surface : Palette::controls.app;
                if (isEnabled() && down)
                    background = background.brighter (0.12f);
                const float faceOpacity = inCycle ? 1.0f : 0.60f;
                g.setColour (background.withMultipliedAlpha (faceOpacity * (isEnabled() ? 1.0f : 0.4f)));
                g.fillRoundedRectangle (r, 3);
                if (flashing)
                {
                    g.setColour (Palette::text.withMultipliedAlpha (faceOpacity * (isEnabled() ? 0.85f : 0.35f)));
                    g.drawRoundedRectangle (r.reduced (1.0f), 2.5f, 1.5f);
                }
                const float size = juce::jmin (fontHeight, r.getWidth() * 0.56f, r.getHeight() * 0.52f);
                const float alpha = (inCycle ? 1.0f : 0.45f) * (isEnabled() ? 1.0f : 0.52f);
                ksh::ui::text (g, getButtonText(), r, size, (on || inCycle ? Palette::white : Palette::muted).withMultipliedAlpha (alpha), true);
            }
        };
        std::array<CycleBit, 8> bits;
    };
}
