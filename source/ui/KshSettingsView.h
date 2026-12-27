#pragma once

#include "KshLayout.h"
#include "KshStyle.h"
#include "KshPreviewPanel.h"

namespace ksh::ui
{
    class SettingsView final : public juce::Component
    {
        class Switch final : public juce::TextButton
        {
        public:
            bool destination = false;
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
                if (destination)
                {
                    const auto dot = area.removeFromRight (46).withSizeKeepingCentre (23, 23);
                    g.setColour (active ? Palette::accent : Palette::muted);
                    g.drawEllipse (dot, 2);
                    if (active) g.fillEllipse (dot.reduced (5));
                }
                else
                {
                    const auto rail = area.removeFromRight (46).withSizeKeepingCentre (46, 25);
                    g.setColour (active ? Palette::accent : Palette::controls.raised);
                    g.fillRoundedRectangle (rail, 13);
                    g.setColour (active ? Palette::accent : Palette::muted.withAlpha (0.55f));
                    g.drawRoundedRectangle (rail, 13, 1);
                    g.setColour (active ? Palette::accent.contrasting() : Palette::muted);
                    g.fillEllipse (rail.reduced (4).withWidth (17).translated (active ? 21.0f : 0.0f, 0));
                }
                area.removeFromRight (12);
                const auto detail = getTooltip();
                if (detail.isNotEmpty())
                {
                    area = area.withSizeKeepingCentre (area.getWidth(), 46);
                    ksh::ui::text (g, detail, area.removeFromBottom (21), 16, Palette::muted, false, juce::Justification::centredLeft);
                }
                const auto ink = destination && active ? Palette::accent : isEnabled() ? Palette::text : Palette::muted;
                ksh::ui::text (g, getButtonText(), area, 20, ink, true, juce::Justification::centredLeft);
            }
        };

        struct Section final : juce::Component
        {
            explicit Section (const juce::String& label) { setTitle (label); }

            void paint (juce::Graphics& g) override
            {
                const auto bounds = getLocalBounds().toFloat();
                if (getTitle().isEmpty())
                {
                    if (paintDetails) paintDetails (g);
                    return;
                }
                auto bar = bounds.reduced (20, 0).withHeight (54);
                text (g, getTitle(), bar, 23, Palette::text, true, juce::Justification::centredLeft);
                g.setColour (Palette::border.withAlpha (0.7f));
                g.drawHorizontalLine (53, 20, bounds.getRight() - 20);
                if (paintDetails) paintDetails (g);
            }

            juce::Rectangle<int> body() const { return getLocalBounds().reduced (22, 0).withTrimmedTop (60).withTrimmedBottom (12); }
            std::function<void (juce::Graphics&)> paintDetails;
        };

        juce::Viewport viewport;
        juce::Component content;
        Section about { "" }, recording { "Recording" }, colors { "Colors" },
                window { "Window" }, devices { "Audio & MIDI" }, appearance { "Appearance" }, linkPanel { "Ableton Link" };
        juce::Viewport ports;
        juce::Component portList;
        juce::OwnedArray<Switch> destinations;
        std::vector<PluginProcessor::MidiDestination> displayedPorts;
        std::optional<LinkControls::Status> displayedLink;
        juce::String linkStatus;
        juce::HyperlinkButton website { "ofsound.example", juce::URL ("https://ofsound.example") };

    public:
        AccentWordmark wordmark;
        Switch visiblePads { "Show pads for visible tracks", "Follow the tracks on screen" },
               reverse { "Reverse track order", "Place Track 1 at the bottom" }, values { "Show values", "Display numbers on steps" },
               channelColors { "Track colors", "Use a separate color for each track" },
               tall { "Tall Mode", "Fit all 16 tracks vertically" }, wide { "Wide Mode", "Show 32 steps across the grid" },
               zen { "Zen Mode", "Use the full screen" },
               tips { "Show tooltips", "Show control hints in the footer" },
               midiThru { "MIDI Thru", "Forward incoming MIDI to this output" },
               linkEnabled { "Sync tempo and beat", "Play in time with other Link apps" },
               startStop { "Start/Stop Sync" };
        juce::TextButton openColors { "Open" }, saveColors { "Save As..." }, midi { "MIDI routing" },
                         link { "Ableton Link" }, audio { "Audio/MIDI Settings" }, melodic { "Melodic" }, earlier { juce::String::fromUTF8 ("−") }, later { "+" };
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
            for (auto* section : { &about, &appearance, &window, &colors, &recording, &devices })
                content.addAndMakeVisible (*section);
            content.addChildComponent (linkPanel);
            linkPanel.addAndMakeVisible (linkEnabled);
            linkPanel.addAndMakeVisible (startStop);
            linkPanel.paintDetails = [this] (juce::Graphics& g)
            {
                auto bar = linkPanel.getLocalBounds().reduced (22, 0).withHeight (54).toFloat();
                const auto ink = displayedLink && displayedLink->enabled ? Palette::accent : Palette::muted;
                text (g, linkStatus, bar.withTrimmedLeft (150), 17, ink, true, juce::Justification::centredRight);
            };
            devices.addChildComponent (ports);
            devices.addChildComponent (midiThru);
            ports.setViewedComponent (&portList, false);
            ports.setScrollBarsShown (true, false);
            ports.setTitle ("MIDI output destinations");

            about.addAndMakeVisible (wordmark);
            wordmark.setViewportIgnoreDragFlag (true);
            about.addAndMakeVisible (website);
            website.setFont (font (17, true), false);
            website.setTooltip ("Placeholder website");
            about.paintDetails = [this] (juce::Graphics& g)
            {
                auto credits = about.getLocalBounds().withTop (wordmark.getBottom()).withBottom (website.getY()).toFloat();
                text (g, juce::String::fromUTF8 ("© 2026 ofsound"), credits.removeFromTop (23), 16, Palette::text, true);
                text (g, "Built with JUCE and Ableton Link", credits, 15, Palette::muted);
            };
            for (auto* item : { &visiblePads, &reverse, &values, &tips }) appearance.addAndMakeVisible (*item);
            for (auto* item : { &tall, &wide, &zen }) window.addAndMakeVisible (*item);
            const auto action = [] (juce::Component& parent, juce::TextButton& button, const juce::String& title)
            {
                parent.addAndMakeVisible (button);
                button.setTitle (title);
                button.getProperties().set ("gridToolbarAction", true);
            };
            colors.addAndMakeVisible (channelColors);
            action (colors, openColors, "Open color scheme");
            action (colors, saveColors, "Save color scheme as");
            devices.addAndMakeVisible (midi);
            midi.setTitle ("MIDI routing");
            midi.getProperties().set ("dropdown", true);
            devices.paintDetails = [this] (juce::Graphics& g)
            {
                if (ports.isVisible() && destinations.size() > 2)
                {
                    auto bar = devices.getLocalBounds().reduced (22, 0).withHeight (54).toFloat();
                    text (g, juce::String (destinations.size()) + " destinations", bar, 16, Palette::muted, false, juce::Justification::centredRight);
                }
                if (midi.isVisible() && !melodic.isVisible() && !link.isVisible())
                {
                    auto header = devices.body().withBottom (midi.getY()).toFloat();
                    header = header.withSizeKeepingCentre (header.getWidth(), 46);
                    text (g, "MIDI routing", header.removeFromTop (25), 20, Palette::text, true, juce::Justification::centredLeft);
                    text (g, "Choose an output or configure MIDI Thru", header, 16, Palette::muted, false, juce::Justification::centredLeft);
                }
            };
            action (devices, link, "Ableton Link");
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

        void showRouting (bool showPorts, bool showLink)
        {
            ports.setVisible (showPorts);
            midiThru.setVisible (showPorts);
            linkPanel.setVisible (showLink);
        }

        void syncRouting (PluginProcessor& processor)
        {
            if (auto* controls = processor.linkControls)
            {
                const auto state = controls->status();
                if (displayedLink != state)
                {
                    displayedLink = state;
                    linkEnabled.setToggleState (state.enabled, juce::dontSendNotification);
                    linkEnabled.setTooltip (state.enabled && state.peers == 0 ? "Enable Link in another app on this network" : "Play in time with other Link apps");
                    startStop.setEnabled (state.enabled);
                    startStop.setToggleState (state.enabled && state.startStop, juce::dontSendNotification);
                    startStop.setTooltip (!state.enabled ? "Turn on tempo sync first"
                        : state.startStop ? "Play and stop with other synced apps" : "Start and stop KSH independently");
                    linkStatus = !state.enabled ? "Off" : state.peers == 0 ? "Waiting for peers"
                        : juce::String (state.peers) + (state.peers == 1 ? " peer connected" : " peers connected");
                    linkPanel.repaint();
                }
            }
            midiThru.setToggleState (processor.isStandaloneMidiThruEnabled(), juce::dontSendNotification);
            if (displayedPorts == processor.midiDestinations) return;
            displayedPorts = processor.midiDestinations;
            while (destinations.size() > static_cast<int> (displayedPorts.size()))
                destinations.removeLast();
            int selected = -1;
            for (int i = 0; i < static_cast<int> (displayedPorts.size()); ++i)
            {
                const auto& port = displayedPorts[static_cast<size_t> (i)];
                if (i == destinations.size())
                {
                    auto* button = destinations.add (new Switch (port.name));
                    button->destination = true;
                    button->setClickingTogglesState (false);
                    button->setRadioGroupId (1);
                    button->onClick = [this, &processor, i]
                    {
                        const auto portIndex = static_cast<size_t> (i);
                        if (displayedPorts[portIndex].selected || !processor.chooseMidiDestination) return;
                        const auto id = displayedPorts[portIndex].identifier;
                        processor.chooseMidiDestination (id);
                        syncRouting (processor);
                    };
                    portList.addAndMakeVisible (button);
                }
                auto& button = *destinations[i];
                button.setButtonText (port.name);
                button.setTitle ("MIDI Out " + port.name);
                button.setTooltip (!port.available ? "Unavailable" : port.identifier.isEmpty() ? "Virtual port for apps on this Mac" : "");
                button.setEnabled (port.available);
                button.setToggleState (port.selected, juce::dontSendNotification);
                if (port.selected) selected = i;
            }
            layoutSections();
            if (selected >= 0)
            {
                const auto bounds = destinations[selected]->getBounds();
                if (!ports.getViewArea().contains (bounds))
                    ports.setViewPosition (0, bounds.getY());
            }
            devices.repaint();
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Palette::shell);
        }

        void resized() override
        {
            viewport.setBounds (getLocalBounds());
            layoutSections();
        }

        void layoutSections()
        {
            if (viewport.getWidth() < 1) return;
            window.setVisible (tall.isVisible() || wide.isVisible() || zen.isVisible());
            const bool routing = ports.isVisible();
            devices.setTitle (routing ? "MIDI Out" : "Audio & MIDI");
            devices.setVisible (routing || link.isVisible() || midi.isVisible() || audio.isVisible() || melodic.isVisible());
            // Four groups fit a 2 x 2 layout. With more groups, keep the three
            // primary sections together and centre the remaining ones below.
            const int extras = 1 + window.isVisible() + devices.isVisible();
            const int columns = extras == 1 ? 2 : 3;
            constexpr int rows = 2;
            constexpr int gap = 20;
            // The desktop column adds two Link switches above four MIDI rows.
            const bool withLink = routing && linkPanel.isVisible();
            const int lines = withLink ? 10 : 8;
            const int overhead = withLink ? 72 + 2 * 54 + 10 : rows * (72 + gap);
            const int unit = juce::jlimit (Layout::touchTarget, 84, (viewport.getHeight() - overhead) / lines);
            const int height = overhead + lines * unit;
            const int width = viewport.getWidth() - (height > viewport.getHeight() ? viewport.getScrollBarThickness() : 0);
            content.setSize (width, juce::jmax (height, viewport.getHeight()));
            const int top = (content.getHeight() - height) / 2;
            const int firstHeight = 72 + 4 * unit;
            int index = 0;
            auto* middle = window.isVisible() ? &appearance : &recording;
            auto* right = window.isVisible() ? &window : &appearance;
            auto* lower = window.isVisible() ? &recording : &window;
            for (auto* section : { &about, middle, right, &colors, lower, &devices })
            {
                if (!section->isVisible()) continue;
                const bool second = index >= columns;
                const int count = second ? 3 + extras - columns : columns;
                const int w = juce::jmin (500, (width - gap * (count + 1)) / count);
                const int x = (width - count * w - (count - 1) * gap) / 2 + (index % columns) * (w + gap);
                const int rowGap = withLink ? 0 : gap;
                section->setBounds (x, top + (second ? firstHeight + rowGap : 0), w, second ? height - firstHeight - 2 * gap : firstHeight);
                ++index;
            }
            const auto stack = [this, unit] (Section& section)
            {
                auto body = section.body();
                if (&section == &devices && midi.isVisible() && !melodic.isVisible() && !link.isVisible())
                    body.removeFromTop (unit);
                for (auto* child : section.getChildren())
                    if (child->isVisible())
                    {
                        auto line = body.removeFromTop (unit);
                        child->setBounds (dynamic_cast<Switch*> (child) ? line.expanded (8, 0)
                            : line.withSizeKeepingCentre (line.getWidth(), Layout::touchTarget));
                    }
            };
            website.setColour (juce::HyperlinkButton::textColourId, Palette::accent);
            website.setBounds (about.getLocalBounds().withSizeKeepingCentre (156, Layout::touchTarget)
                                   .withY (about.getHeight() / 2 + 80));
            wordmark.setBounds (about.getLocalBounds().withBottom (website.getY() - 46));
            const auto area = wordmark.getLocalBounds().toFloat();
            wordmark.setArtworkBounds (area.withSizeKeepingCentre (juce::jmin (area.getWidth(), 288.0f), area.getHeight()));
            stack (window);
            stack (appearance);
            if (!routing)
                stack (devices);
            else
            {
                // Keep the routing column independent of the two-row grid.
                // Extra destinations scroll inside the list, leaving Thru in reach.
                auto column = right->getBounds().withBottom (top + height).withTop (right->getBottom());
                if (linkPanel.isVisible())
                {
                    linkPanel.setBounds (column.removeFromTop (54 + 2 * unit));
                    auto rowsArea = linkPanel.getLocalBounds().reduced (14, 0).withTrimmedTop (54);
                    linkEnabled.setBounds (rowsArea.removeFromTop (unit));
                    startStop.setBounds (rowsArea);
                }
                devices.setBounds (column);
                auto body = devices.getLocalBounds().reduced (14, 0).withTrimmedTop (54);
                auto actions = body.removeFromBottom (unit).reduced (8, 0);
                midiThru.setBounds (body.removeFromBottom (unit));
                ports.setBounds (body.withHeight (2 * unit));
                const int listHeight = destinations.size() * unit;
                portList.setSize (body.getWidth() - (listHeight > ports.getHeight() ? ports.getScrollBarThickness() : 0), listHeight);
                for (int i = 0; i < destinations.size(); ++i)
                    destinations[i]->setBounds (0, i * unit, portList.getWidth(), unit);
                const auto audioWidth = juce::jmin (218, actions.getWidth());
                audio.setBounds (actions.removeFromRight (audioWidth).withSizeKeepingCentre (audioWidth, 46));
                melodic.setBounds (actions.withSizeKeepingCentre (actions.getWidth() - 8, 46));
            }
            auto body = recording.body();
            const int recordingLine = body.getHeight() / 4;
            body.removeFromTop (recordingLine);
            auto buttons = body.removeFromTop (recordingLine).withSizeKeepingCentre (body.getWidth(), Layout::touchTarget);
            for (int i = 0; i < 5; ++i)
            {
                const int x = buttons.getWidth() * i / 5;
                const int end = buttons.getWidth() * (i + 1) / 5;
                quantize[static_cast<size_t> (i)].setBounds (buttons.withTrimmedLeft (x).withWidth (end - x - (i == 4 ? 0 : 5)));
            }
            body.removeFromTop (recordingLine);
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
