#pragma once

#include "KshLayout.h"
#include "KshStyle.h"

namespace ksh::ui
{
    class SettingsView final : public juce::Component
    {
        class Switch final : public juce::TextButton
        {
        public:
            Switch (const juce::String& label, const juce::String& detail = {})
                : juce::TextButton (label)
            {
                setTitle (label);
                setTooltip (detail);
                setClickingTogglesState (true);
            }

            void paintButton (juce::Graphics& g, bool hover, bool down) override
            {
                auto area = getLocalBounds().toFloat().reduced (9, 0);
                const bool active = getToggleState();
                if (hover || down || hasKeyboardFocus (false))
                {
                    g.setColour (Palette::text.withAlpha (down ? 0.10f : 0.05f));
                    g.fillRoundedRectangle (area.expanded (8, -2), 5);
                    if (hasKeyboardFocus (false))
                    {
                        g.setColour (Palette::muted);
                        g.drawRoundedRectangle (area.expanded (8, -2), 5, 1);
                    }
                }
                const auto rail = area.removeFromRight (46).withSizeKeepingCentre (46, 25);
                g.setColour (active ? Palette::accent : Palette::controls.raised);
                g.fillRoundedRectangle (rail, 13);
                g.setColour (active ? Palette::accent : Palette::muted.withAlpha (0.55f));
                g.drawRoundedRectangle (rail, 13, 1);
                g.setColour (active ? Palette::accent.contrasting() : Palette::muted);
                g.fillEllipse (rail.reduced (4).withWidth (17).translated (active ? 21.0f : 0.0f, 0));
                area.removeFromRight (12);
                const auto detail = getTooltip();
                if (detail.isNotEmpty())
                {
                    area = area.withSizeKeepingCentre (area.getWidth(), 46);
                    ksh::ui::text (g, detail, area.removeFromBottom (21), 16, Palette::muted, false, juce::Justification::centredLeft);
                }
                ksh::ui::text (g, getButtonText(), area, 20, Palette::text, true, juce::Justification::centredLeft);
            }
        };

        struct Section final : juce::Component
        {
            Section (const juce::String& label, phoneMenu::Icon glyph) : icon (glyph) { setTitle (label); }

            void paint (juce::Graphics& g) override
            {
                const auto bounds = getLocalBounds().toFloat();
                g.setColour (Palette::app);
                g.fillRoundedRectangle (bounds, 8);
                g.setColour (Palette::border.withAlpha (0.6f));
                g.drawRoundedRectangle (bounds.reduced (0.5f), 8, 1);
                auto bar = bounds.reduced (20, 0).withHeight (54);
                phoneMenu::drawIcon (g, icon, bar.removeFromLeft (26).withSizeKeepingCentre (26, 26), Palette::accent);
                text (g, getTitle(), bar.withTrimmedLeft (10), 23, Palette::text, true, juce::Justification::centredLeft);
                g.setColour (Palette::border.withAlpha (0.7f));
                g.drawHorizontalLine (53, 20, bounds.getRight() - 20);
                if (paintDetails) paintDetails (g);
            }

            juce::Rectangle<int> body() const { return getLocalBounds().reduced (22, 0).withTrimmedTop (60).withTrimmedBottom (12); }
            phoneMenu::Icon icon;
            std::function<void (juce::Graphics&)> paintDetails;
        };

        juce::Viewport viewport;
        juce::Component content;
        Section tracks { "Tracks & Grid", phoneMenu::tracks }, recording { "Recording", phoneMenu::clock },
                colors { "Colors", phoneMenu::palette }, window { "Window", phoneMenu::grid },
                devices { "Audio & MIDI", phoneMenu::midi }, controls { "Controls", phoneMenu::keyboard };

    public:
        Switch expanded { "Show 16 Tracks", "Include all tracks in Pads and Generate" },
               reverse { "Reverse track order", "Place Track 1 at the bottom" }, values { "Show values", "Display numbers on steps" },
               lock { "Lock Scale", "Keep track assignments across projects" },
               channelColors { "Track colors", "Use a separate color for each track" },
               tall { "Tall Mode", "Fit all 16 tracks vertically" }, wide { "Wide Mode", "Show 32 steps across the grid" },
               zen { "Zen Mode", "Use the full screen" },
               shortcuts { "Shift/Option shortcuts", "Hold Shift for Select or Option for Chance" },
               wheel { "Flip scrollwheel direction", "Reverse wheel adjustments" },
               tips { "Show tooltips", "Show control hints in the footer" };
        juce::TextButton close { "Done" }, openColors { "Open" }, saveColors { "Save As..." }, midi { "MIDI routing" },
                         audio { "Audio/MIDI Settings" }, melodic { "Melodic" }, earlier { juce::String::fromUTF8 ("−") }, later { "+" };
        std::array<juce::TextButton, 5> quantize;
        ValueControl offset;

        SettingsView()
        {
            setComponentID ("settingsView");
            setTitle ("Editor settings");
            setOpaque (true);
            setFocusContainerType (FocusContainerType::keyboardFocusContainer);
            addAndMakeVisible (viewport);
            viewport.setViewedComponent (&content, false);
            viewport.setScrollBarsShown (true, false);
            for (auto* section : { &tracks, &recording, &colors, &window, &devices, &controls })
                content.addAndMakeVisible (*section);

            for (auto* item : { &expanded, &reverse, &values, &lock }) tracks.addAndMakeVisible (*item);
            for (auto* item : { &tall, &wide, &zen }) window.addAndMakeVisible (*item);
            for (auto* item : { &shortcuts, &wheel, &tips }) controls.addAndMakeVisible (*item);
            const auto action = [] (juce::Component& parent, juce::TextButton& button, const juce::String& title)
            {
                parent.addAndMakeVisible (button);
                button.setTitle (title);
                button.getProperties().set ("gridToolbarAction", true);
            };
            action (*this, close, "Close settings");
            colors.addAndMakeVisible (channelColors);
            action (colors, openColors, "Open color scheme");
            action (colors, saveColors, "Save color scheme as");
            devices.addAndMakeVisible (midi);
            midi.setTitle ("MIDI routing");
            midi.getProperties().set ("dropdown", true);
            devices.paintDetails = [this] (juce::Graphics& g)
            {
                if (midi.isVisible() && !melodic.isVisible())
                {
                    auto header = devices.body().withBottom (midi.getY()).toFloat();
                    header = header.withSizeKeepingCentre (header.getWidth(), 46);
                    text (g, "MIDI routing", header.removeFromTop (25), 20, Palette::text, true, juce::Justification::centredLeft);
                    text (g, "Choose an output or configure MIDI Thru", header, 16, Palette::muted, false, juce::Justification::centredLeft);
                }
            };
            action (devices, audio, audio.getButtonText());
            action (devices, melodic, "Melodic");
            for (size_t i = 0; i < quantize.size(); ++i)
            {
                auto& b = quantize[i];
                const auto label = i == 0 ? juce::String ("Off") : juce::String (static_cast<int> (i) * 25) + "%";
                b.setButtonText (label);
                b.setToggleable (true);
                action (recording, b, "Record Quantize " + label);
            }
            action (recording, earlier, "Record earlier");
            action (recording, later, "Record later");
            recording.addAndMakeVisible (offset);
            offset.setTitle ("Recording Offset");
            offset.setViewportIgnoreDragFlag (true);
            offset.minimum = -100;
            offset.maximum = 100;
            offset.valueFontSize = 21;
            offset.format = [] (int v) { return (v > 0 ? "+" : "") + juce::String (v) + " ms"; };
            offset.setTooltip ("Drag to adjust or double-click to type");
            recording.paintDetails = [this] (juce::Graphics& g)
            {
                const auto label = [&] (juce::Rectangle<int> row, const juce::String& name, const juce::String& hint)
                {
                    auto line = row.toFloat().withSizeKeepingCentre (static_cast<float> (row.getWidth()), 46);
                    text (g, name, line.removeFromTop (25), 20, Palette::text, true, juce::Justification::centredLeft);
                    text (g, hint, line, 16, Palette::muted, false, juce::Justification::centredLeft);
                };
                auto body = recording.body();
                const int h = body.getHeight() / 4;
                label (body.removeFromTop (h), "Quantize", "Move recorded notes toward the grid");
                body.removeFromTop (h);
                label (body.removeFromTop (h), "Offset", "Negative moves notes earlier, positive later");
            };
            colors.paintDetails = [this] (juce::Graphics& g)
            {
                auto area = colors.body().toFloat().withTop (static_cast<float> (channelColors.getBottom()))
                                                      .withBottom (static_cast<float> (openColors.getY()));
                const float w = area.getWidth() / Constants::maxChannels;
                auto strip = area.removeFromTop (area.getHeight() * 0.6f);
                for (int i = 0; i < Constants::maxChannels; ++i)
                {
                    const auto swatch = strip.removeFromLeft (w).reduced (2, 0).withSizeKeepingCentre (w - 4, 32);
                    g.setColour (Palette::channel (i, channelColors.getToggleState()));
                    g.fillRoundedRectangle (swatch, 3);
                }
                text (g, "Color scheme", area, 20, Palette::text, true, juce::Justification::centredLeft);
            };
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Palette::shell);
            text (g, "Settings", getLocalBounds().withHeight (84).toFloat(), 26, Palette::text, true);
        }

        void resized() override
        {
            close.setBounds (getWidth() - 128, 10, 108, Layout::touchTarget);
            viewport.setBounds (getLocalBounds().withTrimmedTop (84));
            layoutSections();
        }

        void layoutSections()
        {
            if (viewport.getWidth() < 1) return;
            window.setVisible (tall.isVisible() || wide.isVisible() || zen.isVisible());
            controls.setVisible (shortcuts.isVisible() || wheel.isVisible() || tips.isVisible());
            devices.setVisible (midi.isVisible() || audio.isVisible() || melodic.isVisible());
            // Four groups fit a 2 x 2 layout. With more groups, keep the three
            // primary sections together and centre the remaining ones below.
            const int extras = window.isVisible() + devices.isVisible() + controls.isVisible();
            const int columns = extras == 1 ? 2 : 3;
            const int rows = extras == 0 ? 1 : 2;
            constexpr int gap = 20;
            const int lines = rows == 1 ? 4 : columns == 2 ? 8 : 7;
            const int unit = juce::jlimit (Layout::touchTarget, 84, (viewport.getHeight() - rows * (72 + gap)) / lines);
            const int height = rows * (72 + gap) + lines * unit;
            const int width = viewport.getWidth() - (height > viewport.getHeight() ? viewport.getScrollBarThickness() : 0);
            content.setSize (width, juce::jmax (height, viewport.getHeight()));
            const int top = (content.getHeight() - height) / 2;
            const int firstHeight = 72 + 4 * unit;
            int index = 0;
            for (auto* section : { &tracks, &recording, &colors, &window, &devices, &controls })
            {
                if (!section->isVisible()) continue;
                const bool second = index >= columns;
                const int count = second ? 3 + extras - columns : columns;
                const int w = juce::jmin (500, (width - gap * (count + 1)) / count);
                const int x = (width - count * w - (count - 1) * gap) / 2 + (index % columns) * (w + gap);
                section->setBounds (x, top + (second ? firstHeight + gap : 0), w, second ? height - firstHeight - 2 * gap : firstHeight);
                ++index;
            }
            const auto stack = [this, unit] (Section& section)
            {
                auto body = section.body();
                if (&section == &devices && midi.isVisible() && !melodic.isVisible())
                    body.removeFromTop (unit);
                for (auto* child : section.getChildren())
                    if (child->isVisible())
                    {
                        auto line = body.removeFromTop (unit);
                        child->setBounds (dynamic_cast<Switch*> (child) ? line.expanded (8, 0)
                            : line.withSizeKeepingCentre (line.getWidth(), Layout::touchTarget));
                    }
            };
            stack (tracks);
            stack (window);
            stack (controls);
            stack (devices);
            auto body = recording.body();
            body.removeFromTop (unit);
            auto buttons = body.removeFromTop (unit).withSizeKeepingCentre (body.getWidth(), Layout::touchTarget);
            for (int i = 0; i < 5; ++i)
            {
                const int x = buttons.getWidth() * i / 5;
                const int end = buttons.getWidth() * (i + 1) / 5;
                quantize[static_cast<size_t> (i)].setBounds (buttons.withTrimmedLeft (x).withWidth (end - x - (i == 4 ? 0 : 5)));
            }
            body.removeFromTop (unit);
            body = body.withSizeKeepingCentre (body.getWidth(), Layout::touchTarget);
            earlier.setBounds (body.removeFromLeft (Layout::touchTarget));
            later.setBounds (body.removeFromRight (Layout::touchTarget));
            offset.setBounds (body.reduced (6, 0));
            body = colors.body();
            channelColors.setBounds (body.removeFromTop (unit).expanded (8, 0));
            auto files = body.removeFromBottom (unit).withSizeKeepingCentre (body.getWidth(), Layout::touchTarget);
            openColors.setBounds (files.removeFromLeft (files.getWidth() / 2).withTrimmedRight (5));
            saveColors.setBounds (files.withTrimmedLeft (5));
        }
    };
}
