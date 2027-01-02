#pragma once

#include "KshLayout.h"
#include "KshStyle.h"
#include "KshPreviewPanel.h"

namespace ksh::ui
{
    class ColorSchemeControls final : public juce::Component
    {
    public:
        juce::TextEditor name;
        juce::TextButton device { "Device" }, cloud { "iCloud" }, open { "Open" }, save { "Save" }, close { "Done" };
        juce::String status;
        bool saving = false;
        juce::Rectangle<int> card, swatches, statusBounds;

        ColorSchemeControls()
        {
            setComponentID ("colorSchemes");
            setTitle ("Track colors");
            setWantsKeyboardFocus (true);
            setFocusContainerType (FocusContainerType::keyboardFocusContainer);
            setAlwaysOnTop (true);
            addAndMakeVisible (name);
            name.setTitle ("Color scheme name");
            name.setInputRestrictions (48);
            name.setFont (font (17, true));
            name.setJustification (juce::Justification::centredLeft);
            name.setIndents (12, 0);
            name.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
            name.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
            name.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
            name.onTextChange = [this] { if (!saving) update ({}); };
            name.onReturnKey = [this] { if (save.isEnabled()) save.onClick(); };
            name.onEscapeKey = [this] { dismiss(); };
            close.onClick = [this] { dismiss(); };
            close.setTitle ("Close track colors");
            for (auto* b : { &device, &cloud, &open, &save, &close })
            {
                addAndMakeVisible (*b);
                b->getProperties().set ("gridToolbarAction", true);
            }
            open.setTitle ("Open color scheme");
            save.setTitle ("Save color scheme as");
            device.onClick = [this] { selectCloud (false); };
            cloud.onClick = [this] { selectCloud (true); };
            update ({});
        }

        void prepare (bool available)
        {
            name.setTextToShowWhenEmpty ("Color scheme name", Palette::muted);
            name.setColour (juce::TextEditor::textColourId, Palette::text);
            name.applyColourToAllText (Palette::text);
            if (available != cloud.isVisible() || (!device.getToggleState() && !cloud.getToggleState()))
            {
                device.setVisible (available);
                cloud.setVisible (available);
                selectCloud (available);
            }
            resized();
        }

        void selectCloud (bool useCloud)
        {
            device.setToggleState (!useCloud, juce::dontSendNotification);
            cloud.setToggleState (useCloud, juce::dontSendNotification);
            if (!saving) update ({});
        }

        void update (juce::String message)
        {
            status = message;
            name.setEnabled (!saving);
            for (auto* b : { &device, &cloud, &open }) b->setEnabled (!saving);
            save.setEnabled (!saving && name.getText().trim().isNotEmpty());
            save.setToggleState (save.isEnabled(), juce::dontSendNotification);
            repaint();
        }

        void dismiss()
        {
            setVisible (false);
            if (auto* parent = getParentComponent(); parent && parent->isShowing())
                parent->grabKeyboardFocus();
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress::escapeKey) dismiss();
            return true;
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            if (!card.contains (event.getPosition())) dismiss();
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colours::black.withAlpha (0.56f));
            const auto panel = card.toFloat();
            g.setColour (Palette::shell);
            g.fillRoundedRectangle (panel, 14);
            g.setColour (Palette::border);
            g.drawRoundedRectangle (panel.reduced (0.75f), 14, 1.5f);
            auto title = close.getBounds().withLeft (swatches.getX()).withRight (close.getX() - 8);
            text (g, "Track colors", title.toFloat(), 23, Palette::text, false, juce::Justification::centredLeft);
            const float width = swatches.getWidth() / static_cast<float> (Constants::maxChannels);
            auto strip = swatches.toFloat();
            for (int i = 0; i < Constants::maxChannels; ++i)
            {
                g.setColour (Palette::channel (i));
                g.fillRoundedRectangle (strip.removeFromLeft (width).reduced (1.5f, 0), 4);
            }
            const auto field = name.getBounds().toFloat();
            g.setColour (Palette::app);
            g.fillRoundedRectangle (field, 7);
            g.setColour (name.hasKeyboardFocus (true) ? Palette::accent : Palette::border);
            g.drawRoundedRectangle (field.reduced (0.75f), 7, 1.5f);
            text (g, status, statusBounds.toFloat(), 15, Palette::text, true);
        }

        void resized() override
        {
            if (getLocalBounds().isEmpty()) return;
            const int rows = cloud.isVisible() ? 3 : 2;
            const int stride = juce::jlimit (48, 72, (getHeight() - 112) / (1 + rows));
            card = getLocalBounds().withSizeKeepingCentre (std::min (520, getWidth() - 24), 88 + (1 + rows) * stride);
            auto area = card.reduced (20, 10);
            const auto line = [&] { return area.removeFromTop (stride).reduced (0, 4); };
            close.setBounds (line().removeFromRight (96));
            swatches = area.removeFromTop (42).reduced (0, 7);
            name.setBounds (line());
            const auto split = [&] (juce::Component& left, juce::Component& right)
            {
                auto row = line();
                left.setBounds (row.removeFromLeft (row.getWidth() / 2).withTrimmedRight (4));
                right.setBounds (row.withTrimmedLeft (4));
            };
            if (cloud.isVisible()) split (device, cloud);
            split (open, save);
            statusBounds = area;
        }
    };

    class SettingsView final : public juce::Component
    {
        class Switch final : public juce::TextButton
        {
        public:
            bool destination = false;
            juce::String subtitle;
            Switch (const juce::String& label, const juce::String& detail = {})
                : juce::TextButton (label), subtitle (detail)
            {
                setTitle (label);
                setMouseClickGrabsKeyboardFocus (false);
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
                    g.setColour (active ? Palette::controls.raised.interpolatedWith (Palette::accent, 0.22f) : Palette::controls.raised);
                    g.fillRoundedRectangle (rail, 13);
                    g.setColour (active ? Palette::accent.withAlpha (0.75f) : Palette::muted.withAlpha (0.55f));
                    g.drawRoundedRectangle (rail, 13, 1);
                    g.setColour (active ? Palette::accent.interpolatedWith (Palette::text, 0.22f) : Palette::muted);
                    g.fillEllipse (rail.reduced (4).withWidth (17).translated (active ? 21.0f : 0.0f, 0));
                }
                area.removeFromRight (12);
                const auto& detail = subtitle;
                if (detail.isNotEmpty())
                {
                    area = area.withSizeKeepingCentre (area.getWidth(), 46);
                    ksh::ui::text (g, detail, area.removeFromBottom (21), 16, Palette::muted, false, juce::Justification::centredLeft);
                }
                const auto ink = destination && active ? Palette::accent : isEnabled() ? Palette::text : Palette::muted;
                ksh::ui::text (g, getButtonText(), area, 20, ink, false, juce::Justification::centredLeft);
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
                g.setGradientFill (juce::ColourGradient (Palette::text.withAlpha (0.066f), 0, 0,
                                                        Palette::text.withAlpha (0.0132f), 0, 106, false));
                g.fillRoundedRectangle (bounds, 9);
                auto bar = bounds.reduced (20, 0).withHeight (54);
                text (g, getTitle(), bar, 23, Palette::text, false, juce::Justification::centredLeft);

                if (paintDetails) paintDetails (g);
            }

            static constexpr int header = 44, bottom = 6, padding = header + bottom;
            juce::Rectangle<int> body() const { return getLocalBounds().reduced (22, 0).withTrimmedTop (header).withTrimmedBottom (bottom); }
            std::function<void (juce::Graphics&)> paintDetails;
        };

        juce::Viewport viewport;
        juce::Component content;
        Section about { "" }, help { "Help" }, recording { "Recording" },
                systemPanel { "System" }, window { "Window" }, devices { "Audio & MIDI" }, appearance { "Appearance" }, linkPanel { "Ableton Link" };
        juce::Viewport ports;
        juce::Component portList;
        juce::OwnedArray<Switch> destinations;
        std::vector<PluginProcessor::MidiDestination> displayedPorts;
        std::optional<LinkControls::Status> displayedLink;
        juce::String linkStatus;
        juce::HyperlinkButton website { "ofsound.net", juce::URL ("https://ofsound.net") };

        juce::TextButton manual { "Manual" }, pdf { "PDF" };
        juce::Image reflection;
        std::array<juce::Colour, 3> reflectedColours {};
        void paintReflection (juce::Graphics& g);

    public:
        AccentWordmark wordmark;
        Switch pinCompact { "Always show plugin" }, tips { "Show tool tips" }, visiblePads { "Show pads for visible tracks" },
               reverse { "Reverse track order" }, values { "Show values on steps" },
               channelColors { "No track colors" },
               wide { "Show 32 steps" }, tall { "Show 16 tracks" }, zen { "Fullscreen mode" },
               midiThru { "MIDI Thru", "Forward incoming MIDI to this output" },
               linkEnabled { "Sync tempo and beat" },
               startStop { "Start/Stop Sync" };
        juce::TextButton midi { "MIDI routing" },
                         link { "Ableton Link" }, audio { "Audio/MIDI Settings" }, melodic { "Melodic" }, earlier { juce::String::fromUTF8 ("−") }, later { "+" };
        ValueControl quantize, offset;

        SettingsView()
        {
            setComponentID ("settingsView");
            setTitle ("Editor settings");
            setOpaque (true);
            setFocusContainerType (FocusContainerType::keyboardFocusContainer);
            addAndMakeVisible (viewport);
            viewport.setViewedComponent (&content, false);
            viewport.setScrollBarsShown (true, false);
            for (auto* section : { &about, &help, &appearance, &window, &recording, &devices, &systemPanel })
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
            wordmark.hideMaker = true;
            wordmark.setViewportIgnoreDragFlag (true);
            about.addAndMakeVisible (website);
            website.setFont (font (17, true), false);
            website.setMouseClickGrabsKeyboardFocus (false);
            website.setTooltip ("Open " + website.getButtonText() + " in your browser");
            about.paintDetails = [this] (juce::Graphics& g)
            {
                paintReflection (g);
                auto credits = about.getLocalBounds().withBottom (website.getY()).removeFromBottom (69).toFloat();
                const auto build = juce::String (KSH_BUILD_NUMBER);
                const auto version = "v" + juce::String (VERSION) + (build.isEmpty() ? "" : " (" + build + ")") + juce::String::fromUTF8 ("  ·  ") + __DATE__;
                text (g, version, credits.removeFromTop (23), 16, Palette::muted, true);
                text (g, juce::String::fromUTF8 ("© 2026 ofsound"), credits.removeFromTop (23), 16, Palette::text, true);
                text (g, "Built with JUCE", credits, 15, Palette::muted);
            };
            help.addAndMakeVisible (tips);
            for (auto* resource : { &manual, &pdf })
            {
                help.addAndMakeVisible (*resource);
                resource->setEnabled (false);
                resource->setTitle (resource->getButtonText() + " (coming soon)");
                resource->setTooltip ("Coming soon");
            }
            for (auto* item : { &visiblePads, &reverse, &values, &channelColors, &pinCompact }) appearance.addAndMakeVisible (*item);
            for (auto* item : { &wide, &tall, &zen }) window.addAndMakeVisible (*item);
            const auto action = [] (juce::Component& parent, juce::TextButton& button, const juce::String& title)
            {
                parent.addAndMakeVisible (button);
                button.setMouseClickGrabsKeyboardFocus (false);
                button.setTitle (title);
                button.getProperties().set ("gridToolbarAction", true);
            };
            devices.addAndMakeVisible (midi);
            midi.setMouseClickGrabsKeyboardFocus (false);
            midi.setTitle ("MIDI routing");
            pinCompact.setTooltip ("Keep the compact AUv3 interface when the host window grows.");
            tips.setTooltip ("Show hints in the footer when you hover over a control.");
            visiblePads.setTooltip ("Limit the pads to tracks currently visible in the grid.");
            reverse.setTooltip ("Flip the track order from top to bottom.");
            values.setTooltip ("Show numbers on steps for velocity and probability.");
            channelColors.setTooltip ("Use the accent color for all tracks.");
            wide.setTooltip ("Show 32 steps per page without changing pattern length.");
            tall.setTooltip ("Show all 16 tracks at once.");
            zen.setTooltip ("Toggle fullscreen for the standalone window.");
            midi.setTooltip ("Choose a MIDI output or change MIDI Thru.");
            link.setTooltip ("Open Ableton Link settings.");
            linkEnabled.setTooltip ("Share tempo and beat with other Ableton Link peers.");
            startStop.setTooltip ("Share play and stop commands with Link peers that enable Start/Stop Sync.");
            audio.setTooltip ("Choose audio and MIDI devices, sample rate and buffer size.");
            melodic.setTooltip ("Open the melodic synth controls.");
            earlier.setTooltip ("Move incoming recordings 1 ms earlier.");
            later.setTooltip ("Move incoming recordings 1 ms later.");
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
            action (systemPanel, audio, audio.getButtonText());
            action (devices, melodic, "Melodic");
            audio.getProperties().set ("controlButtonFontSize", 20.0f);
            recording.addAndMakeVisible (quantize);
            quantize.setTitle ("Recording Quantize");
            quantize.setViewportIgnoreDragFlag (true);
            quantize.minimum = 0;
            quantize.maximum = quantize.resetValue = 100;
            quantize.valueFontSize = 21;
            quantize.format = [] (int v) { return juce::String (v) + "%"; };
            quantize.setTooltip ("Set how closely recorded notes snap to the grid. Double-click to type.");
            action (recording, earlier, "Record earlier");
            action (recording, later, "Record later");
            recording.addAndMakeVisible (offset);
            offset.setTitle ("Recording Offset");
            offset.setViewportIgnoreDragFlag (true);
            offset.minimum = -100;
            offset.maximum = 100;
            offset.valueFontSize = 21;
            offset.format = [] (int v) { return (v > 0 ? "+" : "") + juce::String (v) + " ms"; };
            offset.setTooltip ("Shift incoming recordings earlier or later in milliseconds. Double-click to type.");
            recording.paintDetails = [this] (juce::Graphics& g)
            {
                const auto caption = [&g] (const char* label, const juce::Component& control)
                {
                    const auto bounds = control.getBounds().translated (0, -38).withHeight (32);
                    text (g, label, bounds.toFloat(), 19, Palette::text, false, juce::Justification::centredLeft);
                };
                caption ("Quantize", quantize);
                caption ("Offset", earlier);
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
                    startStop.setEnabled (state.enabled);
                    startStop.setToggleState (state.enabled && state.startStop, juce::dontSendNotification);
                    linkStatus = !state.enabled ? "Off" : state.localNetworkDenied ? "LAN access denied"
                        : state.peers == 0 ? "No peers"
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
                button.subtitle = !port.available ? "Unavailable" : port.identifier.isEmpty() ? "Virtual port for apps on this Mac" : "";
                button.setTooltip (!port.available ? port.name + " is unavailable." : "Send MIDI output to " + port.name + ".");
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
            devices.setTitle (routing ? "MIDI" : "Audio & MIDI");
            devices.setVisible (routing || link.isVisible() || midi.isVisible() || melodic.isVisible());
            const bool sidebar = window.isVisible() || devices.isVisible();
            const int columns = sidebar ? 3 : 2;
            constexpr int gap = 28, outer = 36, verticalInset = 36;
            const bool withLink = routing && linkPanel.isVisible();
            // Audio settings live in System. Only reserve an extra MIDI row for a visible action.
            const int rows = routing && !melodic.isVisible() ? 8 : 9;
            const int sections = withLink ? 3 : 2;
            const int overhead = sections * Section::padding + (sections - 1) * gap;
            const int unit = juce::jlimit (Layout::touchTarget, 74, (viewport.getHeight() - 2 * verticalInset - overhead) / rows);
            const int height = overhead + rows * unit;
            const int width = viewport.getWidth() - (height > viewport.getHeight() ? viewport.getScrollBarThickness() : 0);
            content.setSize (width, juce::jmax (height, viewport.getHeight()));
            const int top = (content.getHeight() - height) / 2;
            const int w = juce::jmin (500, (width - 2 * outer - gap * (columns - 1)) / columns);
            const int middleWidth = w - w / 14;
            const int leftEdge = (width - middleWidth - (columns - 1) * (w + gap)) / 2;
            const int appearanceHeight = Section::padding + (4 + pinCompact.isVisible()) * unit;
            const juce::Rectangle<int> left (leftEdge, top, w, height);
            auto branding = left;
            help.setBounds (branding.removeFromBottom (Section::padding + (tips.isVisible() ? 2 : 1) * unit + 8));
            auto resources = help.body();
            if (tips.isVisible()) tips.setBounds (resources.removeFromTop (unit).expanded (8, 0));
            resources = resources.withSizeKeepingCentre (resources.getWidth(), Layout::touchTarget);
            manual.setBounds (resources.removeFromLeft ((resources.getWidth() - 12) / 2));
            pdf.setBounds (resources.withTrimmedLeft (12));
            about.setBounds (branding.withTrimmedBottom (gap));
            auto middle = left.withX (left.getRight() + gap).withWidth (middleWidth);
            appearance.setBounds (middle.removeFromTop (appearanceHeight));
            middle.removeFromTop (gap);
            recording.setBounds (middle.removeFromTop (Section::padding + 38 + Layout::touchTarget));
            systemPanel.setVisible (audio.isVisible());
            middle.removeFromTop (std::min (gap, std::max (0, middle.getHeight() - Section::padding - Layout::touchTarget)));
            const int systemGap = juce::jlimit (0, 12, middle.getHeight() - Section::padding - Layout::touchTarget);
            systemPanel.setBounds (middle.removeFromTop (Section::padding + unit + systemGap));
            const auto systemBody = systemPanel.body().withTrimmedTop (systemGap);
            audio.setBounds (systemBody.withSizeKeepingCentre (systemBody.getWidth(), Layout::touchTarget));
            auto column = left.withX (middle.getRight() + gap);
            if (window.isVisible())
            {
                window.setBounds (column.removeFromTop (Section::padding + 3 * unit));
                column.removeFromTop (gap);
            }
            if (!routing)
                devices.setBounds (column);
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
                                   .withY (about.getHeight() - Layout::touchTarget));
            wordmark.setBounds (about.getLocalBounds().withHeight (177).withY (std::max (0, (about.getHeight() - 355) / 4)));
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
                if (linkPanel.isVisible())
                {
                    linkPanel.setBounds (column.removeFromBottom (Section::padding + 2 * unit));
                    column.removeFromBottom (gap);
                    auto rowsArea = linkPanel.body().expanded (8, 0);
                    linkEnabled.setBounds (rowsArea.removeFromTop (unit));
                    startStop.setBounds (rowsArea);
                }
                devices.setBounds (column);
                auto body = devices.body().expanded (8, 0);
                ports.setBounds (body.removeFromTop (2 * unit));
                midiThru.setBounds (body.removeFromTop (unit));
                auto actions = body.withSizeKeepingCentre (body.getWidth() - 16, Layout::touchTarget);
                const int listHeight = destinations.size() * unit;
                portList.setSize (body.getWidth() - (listHeight > ports.getHeight() ? ports.getScrollBarThickness() : 0), listHeight);
                for (int i = 0; i < destinations.size(); ++i)
                    destinations[i]->setBounds (0, i * unit, portList.getWidth(), unit);
                if (melodic.isVisible()) melodic.setBounds (actions);
            }
            auto body = recording.body();
            body.removeFromTop (38);
            body = body.withHeight (Layout::touchTarget);
            quantize.setBounds (body.removeFromLeft (body.getWidth() / 3));
            body.removeFromLeft (16);
            const int side = Layout::touchTarget;
            earlier.setBounds (body.removeFromLeft (side));
            later.setBounds (body.removeFromRight (side));
            offset.setBounds (body.reduced (6, 0));
        }
    };
}
