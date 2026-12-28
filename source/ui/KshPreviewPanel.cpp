#include "KshPreviewPanel.h"
#include "KshLayout.h"
namespace ksh::ui
{
    namespace
    {
        const juce::Rectangle<float> wordmarkBounds { 24, 34.68f, 242.88f, 95.04f };
        const juce::Rectangle<float> makerBounds { 24, 17, 170, 22 };
        juce::AffineTransform wordmarkTransform (juce::Rectangle<float> bounds, float artworkScale)
        {
            constexpr float margin = 16.0f;
            constexpr float wordmarkScale = 0.9f;
            const float scale = wordmarkScale * artworkScale * juce::jmax (0.0f, bounds.getWidth() - 2.0f * margin) / wordmarkBounds.getWidth();
            const auto brandingBounds = wordmarkBounds.getUnion (makerBounds);
            return juce::AffineTransform::scale (scale).translated (bounds.getCentreX() - brandingBounds.getCentreX() * scale,
                                                                    bounds.getCentreY() - brandingBounds.getCentreY() * scale);
        }
        juce::Rectangle<float> brandingBoundsForInspector (juce::Rectangle<int> inspector)
        {
            return inspector.toFloat().withX (0).withWidth (static_cast<float> (inspector.getX()));
        }

    }

    AccentWordmark::AccentWordmark (float scale, bool showVersion)
        : artworkScale (scale), displayVersion (showVersion)
    {
        setInterceptsMouseClicks (false, true);
        addAndMakeVisible (backdrop);
        backdrop.setTitle ("Background tone");
        backdrop.setTooltip ("Drag up or down for brightness, left or right for tint. Double-click to reset.");
        backdrop.setWantsKeyboardFocus (false);
        backdrop.setMouseClickGrabsKeyboardFocus (false);
        backdrop.setMouseCursor (juce::MouseCursor::UpDownLeftRightResizeCursor);
        backdrop.pressed = [this] (const juce::MouseEvent& event)
        {
            startingTone.reset();
            draggingBackdrop = false;
            if (event.mods.isLeftButtonDown() && !event.mods.isPopupMenu())
            {
                startingTone = Palette::backgroundTone();
                if (onThemeGesture)
                    onThemeGesture (true);
            }
        };
        backdrop.dragged = [this] (const juce::MouseEvent& event)
        {
            if (startingTone && (draggingBackdrop || event.getDistanceFromDragStart() >= 3) && onBackgroundToneEdited)
            {
                constexpr float sensitivity = 0.7f;
                constexpr int limit = Palette::backgroundToneLimit;
                const int brightness = juce::jlimit (-limit, limit, startingTone->brightness
                    - juce::roundToInt (static_cast<float> (event.getDistanceFromDragStartY()) * sensitivity));
                const int tint = juce::jlimit (-limit, limit, startingTone->tint
                    + juce::roundToInt (static_cast<float> (event.getDistanceFromDragStartX()) * sensitivity));
                draggingBackdrop = true;
                setDragPosition (juce::Point<float> { static_cast<float> (tint + limit) / (2.0f * limit),
                                                     static_cast<float> (limit - brightness) / (2.0f * limit) });
                onBackgroundToneEdited ({ brightness, tint });
            }
        };
        backdrop.released = [this] (const juce::MouseEvent&)
        {
            const bool pressed = std::exchange (startingTone, std::nullopt).has_value();
            draggingBackdrop = false;
            setDragPosition (std::nullopt);
            if (pressed && onThemeGesture)
                onThemeGesture (false);
        };
        backdrop.onDoubleClick = [this]
        {
            startingTone.reset();
            draggingBackdrop = false;
            setDragPosition (std::nullopt);
            if (onBackgroundToneEdited)
                onBackgroundToneEdited ({ 0, 0 });
        };
        for (auto* letter : { &orangeLogo, &blueLogo })
        {
            addAndMakeVisible (*letter);
            letter->setMouseCursor (juce::MouseCursor::UpDownLeftRightResizeCursor);
            letter->onThemeGesture = [this] (bool started) { if (onThemeGesture) onThemeGesture (started); };
        }
        orangeLogo.setTitle ("Orange accent");
        blueLogo.setTitle ("Blue accent");
        for (auto* letter : { &orangeLogo, &blueLogo })
            letter->setTooltip ("Drag left or right for hue, up or down for luminosity. Double-click to reset.");
        orangeLogo.onClick = [this] { if (onAccentSelected) onAccentSelected (false); };
        blueLogo.onClick = [this] { if (onAccentSelected) onAccentSelected (true); };
        orangeLogo.onColourEdited = [this] (std::optional<juce::Colour> colour) { if (onAccentColourEdited) onAccentColourEdited (false, colour); };
        blueLogo.onColourEdited = [this] (std::optional<juce::Colour> colour) { if (onAccentColourEdited) onAccentColourEdited (true, colour); };
        addAndMakeVisible (textBrightnessLogo);
        textBrightnessLogo.setTitle ("Text brightness");
        textBrightnessLogo.setTooltip ("Drag up to brighten text or down to dim it. Double-click to reset.");
        textBrightnessLogo.setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        textBrightnessLogo.pressed = [this] (const juce::MouseEvent& event)
        {
            if (!event.mods.isLeftButtonDown() || event.mods.isPopupMenu())
                return;
            startingTextBrightness = Palette::textBrightness();
            if (onThemeGesture)
                onThemeGesture (true);
        };
        textBrightnessLogo.dragged = [this] (const juce::MouseEvent& event)
        {
            if (startingTextBrightness && onTextBrightnessEdited)
            {
                constexpr int minimum = Palette::minimumTextBrightness, maximum = Palette::maximumTextBrightness;
                const int brightness = juce::jlimit (minimum, maximum, *startingTextBrightness - event.getDistanceFromDragStartY());
                setDragPosition (juce::Point<float> { 0.5f, static_cast<float> (maximum - brightness) / (maximum - minimum) });
                onTextBrightnessEdited (brightness);
            }
        };
        textBrightnessLogo.released = [this] (const juce::MouseEvent&)
        {
            setDragPosition (std::nullopt);
            if (std::exchange (startingTextBrightness, std::nullopt) && onThemeGesture)
                onThemeGesture (false);
        };
        textBrightnessLogo.onDoubleClick = [this]
        {
            setDragPosition (std::nullopt);
            if (onTextBrightnessEdited)
                onTextBrightnessEdited (0);
        };
    }

    void AccentWordmark::AccentLogoButton::mouseDown (const juce::MouseEvent& event)
    {
        if (!isEnabled() || !event.mods.isLeftButtonDown() || event.mods.isPopupMenu())
            return;
        startingColour = Palette::accentColour (blueAccent);
        draggingAccent = false;
        if (onThemeGesture)
            onThemeGesture (true);
        LogoButton::mouseDown (event);
    }

    void AccentWordmark::AccentLogoButton::mouseDrag (const juce::MouseEvent& event)
    {
        const int delta = -event.getDistanceFromDragStartY();
        if (startingColour && (draggingAccent || event.getDistanceFromDragStart() >= 3))
        {
            draggingAccent = true;
            setState (buttonNormal);
            const float hueOffset = juce::jlimit (-0.5f, 0.5f, static_cast<float> (event.getDistanceFromDragStartX()) / 200.0f);
            const float hue = startingColour->getHue() + hueOffset;
            const float amount = juce::jlimit (-1.0f, 1.0f, static_cast<float> (delta) / 110.0f);
            constexpr float darkest = 0.20f, lightest = 0.88f;
            const float initialLightness = startingColour->getLightness();
            const auto lightness = juce::jmap (std::abs (amount), initialLightness, amount > 0 ? lightest : darkest);
            owner.setDragPosition (juce::Point<float> { 0.5f + hueOffset,
                juce::jmap (lightness, std::min (initialLightness, darkest), std::max (initialLightness, lightest), 1.0f, 0.0f) });
            if (onColourEdited)
                onColourEdited (juce::Colour::fromHSL (hue - std::floor (hue), startingColour->getSaturationHSL(), lightness, 1.0f));
        }
        else
            LogoButton::mouseDrag (event);
    }

    void AccentWordmark::AccentLogoButton::mouseUp (const juce::MouseEvent& event)
    {
        const bool pressed = std::exchange (startingColour, std::nullopt).has_value();
        owner.setDragPosition (std::nullopt);
        if (!std::exchange (draggingAccent, false))
            LogoButton::mouseUp (event);
        if (pressed && onThemeGesture)
            onThemeGesture (false);
    }

    void AccentWordmark::AccentLogoButton::mouseDoubleClick (const juce::MouseEvent& event)
    {
        if (!isEnabled() || event.mods.isPopupMenu() || event.mouseWasDraggedSinceMouseDown() || !onColourEdited)
            return;
        startingColour.reset();
        draggingAccent = false;
        owner.setDragPosition (std::nullopt);
        onColourEdited (std::nullopt);
    }

    void AccentWordmark::setArtworkBounds (juce::Rectangle<float> bounds)
    {
        if (artworkBounds == bounds)
            return;
        artworkBounds = bounds;
        resized();
        repaint();
    }

    void AccentWordmark::resized()
    {
        backdrop.setBounds (getLocalBounds());
        const auto transform = wordmarkTransform (artworkBounds.value_or (getLocalBounds().toFloat()), artworkScale);
        const float unit = wordmarkBounds.getWidth() / 556.632813f;
        orangeLogo.setBounds (wordmarkBounds.withWidth (197.021484f * unit).transformedBy (transform).getSmallestIntegerContainer());
        blueLogo.setBounds (wordmarkBounds.withTrimmedLeft (358.0f * unit).transformedBy (transform).getSmallestIntegerContainer());
        textBrightnessLogo.setBounds (orangeLogo.getBounds().withX (orangeLogo.getRight()).withRight (blueLogo.getX()));
    }

    void AccentWordmark::setDragPosition (std::optional<juce::Point<float>> position)
    {
        if (std::exchange (dragPosition, position) != position)
            repaint();
    }

    void AccentWordmark::paint (juce::Graphics& g)
    {
        const auto bounds = artworkBounds.value_or (getLocalBounds().toFloat());
        paintBranding (g, bounds, artworkScale, displayVersion, hideMaker);
        const auto guide = bounds.reduced (10.0f);
        if (!dragPosition || guide.isEmpty())
            return;

        g.setColour (Palette::text.withAlpha (0.17f));
        g.drawRoundedRectangle (guide, 4.0f, 0.8f);
        const auto x = guide.getX() + dragPosition->x * guide.getWidth();
        const auto y = guide.getY() + dragPosition->y * guide.getHeight();
        juce::Path crosshair;
        crosshair.startNewSubPath (x - 4.0f, y);
        crosshair.lineTo (x + 4.0f, y);
        crosshair.startNewSubPath (x, y - 4.0f);
        crosshair.lineTo (x, y + 4.0f);
        g.setColour (juce::Colours::black.withAlpha (0.46f));
        g.strokePath (crosshair, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (Palette::text.withAlpha (0.82f));
        g.strokePath (crosshair, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void AccentWordmark::paintBranding (juce::Graphics& g, juce::Rectangle<float> bounds, float scale, bool showVersion, bool hideMaker)
    {
        const juce::Graphics::ScopedSaveState savedState (g);
        g.addTransform (wordmarkTransform (bounds, scale));
        // Outlined from the app icon so letter shapes and spacing never depend on UI fonts.
        static const auto artwork = juce::Drawable::createFromImageData (BinaryData::KshWordmark_svg, BinaryData::KshWordmark_svgSize);
        constexpr float makerFontHeight = 15.0f, versionFontHeight = 12.0f;
        if (!hideMaker) text (g, "OFSOUND", makerBounds, makerFontHeight, Palette::text, true, juce::Justification::centredLeft);
        if (showVersion && !hideMaker)
        {
            static const auto version = "v" + juce::String (VERSION);
            const auto makerWidth = juce::GlyphArrangement::getStringWidth (font (makerFontHeight, true), "OFSOUND");
            text (g, version, makerBounds.withTrimmedLeft (makerWidth + 4.0f).translated (0, 1.0f),
                  versionFontHeight, Palette::text.withMultipliedAlpha (0.90f), false, juce::Justification::centredLeft);
        }
        if (artwork == nullptr)
            return;

        static const auto letters = []
        {
            std::array<juce::DrawableShape*, 3> result {};
            for (auto* child : artwork->getChildren())
                if (auto* shape = dynamic_cast<juce::DrawableShape*> (child))
                {
                    if (shape->getFill().colour == Palette::orangeAccent)
                        result[0] = shape;
                    else if (shape->getFill().colour == Palette::blueAccent)
                        result[1] = shape;
                    else if (shape->getFill().colour == juce::Colour (0xffdbdee5))
                        result[2] = shape;
                }
            return result;
        }();
        const std::array colours { Palette::accentColour (false), Palette::accentColour (true), Palette::white };
        for (size_t index = 0; index < letters.size(); ++index)
            if (auto* letter = letters[index])
            {
                const auto colour = colours[index];
                if (letter->getFill().colour != colour)
                    letter->setFill (colour);
            }

        // Switch off to draw the original flat SVG with the same placement.
        constexpr bool useRaisedWordmark = true;
        if constexpr (useRaisedWordmark)
        {
            static const auto outline = []
            {
                auto path = artwork->getOutlineAsPath();
                path.applyTransform (juce::RectanglePlacement (juce::RectanglePlacement::centred)
                                         .getTransformToFit (artwork->getDrawableBounds(), wordmarkBounds));
                return path;
            }();
            constexpr float effectIntensity = 1.12f;
            g.setColour (juce::Colours::black.withAlpha (0.25f * effectIntensity));
            g.fillPath (outline, juce::AffineTransform::translation (0, 1.5f));
            artwork->drawWithin (g, wordmarkBounds, juce::RectanglePlacement::centred, 1.0f);

            juce::ColourGradient finish (juce::Colours::white.withAlpha (0.12f * effectIntensity), wordmarkBounds.getTopLeft(),
                                         juce::Colours::black.withAlpha (0.14f * effectIntensity), wordmarkBounds.getBottomLeft(), false);
            finish.addColour (0.42, juce::Colours::transparentBlack);
            g.reduceClipRegion (outline);
            g.setGradientFill (finish);
            g.fillRect (wordmarkBounds);
        }
        else
            artwork->drawWithin (g, wordmarkBounds, juce::RectanglePlacement::centred, 1.0f);
    }
    GeneratorInspector::GeneratorInspector (EditorController& c) : controller (c)
    {
        setTitle ("Generate inspector");
        density.setTitle ("Density");
        density.setTooltip ("Adjust how many hits the generator adds.");
        chaos.setTitle ("Complexity");
        chaos.setTooltip ("Adjust how much the generated pattern varies.");
        for (auto* fader : { &density, &chaos })
        {
            fader->getProperties().set ("generatorFader", true);
            fader->setRange (0.0, 1.0, 1.0 / 127.0);
            fader->setValue (fader == &density ? generator.getDensity() : generator.getChaos(), juce::dontSendNotification);
            fader->textFromValueFunction = [] (double value) { return juce::String (juce::roundToInt (value * 100.0)) + "%"; };
            fader->onDragStart = [this, fader]
            {
                if (activeFader == nullptr)
                {
                    activeFader = fader;
                    generator.beginGesture();
                }
            };
            fader->onValueChange = [this, fader]
            {
                const bool discreteEdit = activeFader == nullptr;
                if (discreteEdit)
                    generator.beginGesture();
                if (discreteEdit || activeFader == fader)
                {
                    const auto value = static_cast<float> (fader->getValue());
                    generator.updateGesture (fader == &density ? value : generator.getDensity(),
                                             fader == &chaos ? value : generator.getChaos());
                }
                if (discreteEdit)
                    generator.endGesture();
                fader->setValue (fader == &density ? generator.getDensity() : generator.getChaos(), juce::dontSendNotification);
            };
            fader->onDragEnd = [this, fader]
            {
                if (activeFader == fader)
                {
                    activeFader = nullptr;
                    generator.endGesture();
                }
            };
        }
        for (size_t i = 0; i < grooveButtons.size(); ++i)
        {
            auto& button = grooveButtons[i];
            addAndMakeVisible (button);
            button.getProperties().set ("gridToolbarAction", true);
            button.setButtonText (juce::String::charToString ('A' + static_cast<int> (i)));
            button.setTitle ("Groove " + button.getButtonText() + ", " + drumGrooves[i].name);
            button.setTooltip (drumGrooves[i].name);
            button.setToggleState (i == 0, juce::dontSendNotification);
            button.onClick = [this, i]
            {
                generator.selectGroove (static_cast<int> (i));
                for (size_t index = 0; index < grooveButtons.size(); ++index)
                    grooveButtons[index].setToggleState (index == i, juce::dontSendNotification);
                repaint();
            };
        }
        addAndMakeVisible (density);
        addAndMakeVisible (chaos);
    }

    PreviewPanel::PreviewPanel (EditorController& c) : controller (c), cycle (c)
    {
        addMouseListener (&childHoverListener, true);
        getProperties().set ("hideDisabledHelp", true);
        addAndMakeVisible (wordmark);
        wordmark.onAccentSelected = [this] (bool blue) { if (onAccentSelected) onAccentSelected (blue); };
        wordmark.onThemeGesture = [this] (bool started) { if (onThemeGesture) onThemeGesture (started); };
        wordmark.onAccentColourEdited = [this] (bool blue, std::optional<juce::Colour> colour) { if (onAccentColourEdited) onAccentColourEdited (blue, colour); };
        wordmark.onBackgroundToneEdited = [this] (Palette::BackgroundTone tone) { if (onBackgroundToneEdited) onBackgroundToneEdited (tone); };
        wordmark.onTextBrightnessEdited = [this] (int value) { if (onTextBrightnessEdited) onTextBrightnessEdited (value); };
        addAndMakeVisible (velocity);
        addChildComponent (glide);
        glide.setTitle ("Glide to next");
        glide.setToggleable (true);
        glide.setTooltip ("Glide from this CC step to the next");
        glide.onClick = [this]
        {
            controller.refresh();
            if (controller.lockGlideState().has_value())
                controller.toggleLockGlide();
            else
            {
                const auto targets = controller.selection (true);
                controller.toggleStepGlide (targets, std::ranges::any_of (targets, [this] (Location p) { return controller.isControllerTrack (p.channel); }));
            }
        };
        addAndMakeVisible (probability);
        addAndMakeVisible (nudge);
        addAndMakeVisible (span);
        addAndMakeVisible (roll);
        addChildComponent (rhythm);
        rhythm.setTitle ("Span / Split");
        rhythm.setTooltip ("Choose a step preset or edit Span and Split");
        rhythm.getProperties().set ("controlButtonFontSize", 15.0f);
        stepPopup.setWantsKeyboardFocus (true);
        stepPopup.setVisible (false);
        rhythm.onClick = [this]
        {
            if (stepPopup.isVisible())
                closeStepPopup();
            else
                showStepPopup();
        };
        for (size_t i = 0; i < rhythmPresets.size(); ++i)
        {
            auto& option = stepPopup.options[i];
            const auto preset = rhythmPresets[i];
            option.setButtonText (preset.label);
            option.setTitle (preset.label);
            option.getProperties().set ("controlButtonFontSize", 16.0f);
            stepPopup.addAndMakeVisible (option);
            option.onClick = [this, preset]
            {
                controller.refresh();
                if (!popupTargetsAreCurrent() || controller.editing())
                    return;
                const int length = preset.span (controller.state.playback.beatsPerStep);
                if (!controller.canFitSpans (popupTargets, length))
                    return;
                controller.begin (length == 1 ? "Set roll preset" : "Set triplet preset");
                if (popupTargetsAreCurrent())
                    for (const auto p : popupTargets)
                    {
                        auto cell = controller.cellForRhythmEdit (p);
                        cell.span = length;
                        cell.roll = preset.split;
                        controller.editCell (p, cell);
                    }
                closeStepPopup();
                controller.commit();
            };
        }
        addAndMakeVisible (remove);
        addChildComponent (copy);
        copy.setTitle ("Copy selected cells when dragging");
        copy.setTooltip ("Turn on Copy, then drag selected steps to duplicate them.");
        copy.getProperties().set ("controlButtonFontSize", 15.0f);
        copy.onClick = [this] { if (onCopySelection) onCopySelection(); };
        addAndMakeVisible (cycle);
        velocity.setTitle ("Selected velocity offset");
        probability.setTitle ("Selected probability offset");
        span.setTitle ("Selected span");
        span.setTooltip ("Adjust how many grid steps each selected hit spans");
        roll.setTitle ("Selected split");
        velocity.setTooltip ("Offsets selected step and split velocities together");
        probability.setTooltip ("Offsets selected step and split probabilities together");
        velocity.caption = "Velocity";
        probability.caption = "Prob";
        span.caption = "Span";
        roll.caption = "Split";
        nudge.caption = "Nudge";
        nudge.setTitle ("Selected timing nudge");
        nudge.setTooltip ("Drag left for earlier hits, right for later");
        nudge.minimum = -100;
        nudge.maximum = 100;
        nudge.resetValue = 0;
        nudge.sensitivity = 2;
        nudge.horizontalAdjustment = true;
        nudge.gestureOnly = true;
        nudge.onBegin = [this] { beginRelative ("Selected nudge"); };
        nudge.onChange = [this] (int v)
        {
            if (valueStarts.empty())
                return;
            int minimumDelta = -200, maximumDelta = 200;
            for (const auto& [p, initial] : valueStarts)
            {
                juce::ignoreUnused (p);
                minimumDelta = juce::jmax (minimumDelta, -100 - initial.nudge);
                maximumDelta = juce::jmin (maximumDelta, 100 - initial.nudge);
            }
            const int delta = juce::jlimit (minimumDelta, maximumDelta, v - valueStarts.front().second.nudge);
            for (const auto& [p, initial] : valueStarts)
            {
                auto next = controller.cell (p);
                next.nudge = initial.nudge + delta;
                controller.editCell (p, next);
            }
            controller.notify();
        };
        velocity.minimum = -127;
        velocity.maximum = 127;
        velocity.dragRangeOverride = 127;
        probability.minimum = -100;
        probability.maximum = 100;
        probability.dragRangeOverride = 100;
        for (auto* control : { &velocity, &probability })
        {
            control->showAdjustmentArrows = true;
            control->horizontalDragOnTouch = true;
        }
        span.minimum = span.resetValue = CellDefaults::span;
        span.horizontalDragOnTouch = true;
        roll.minimum = roll.resetValue = CellDefaults::roll;
        roll.maximum = Constants::maxRoll;
        velocity.onBegin = [this] { beginRelative (ccValueInspector ? "Selected CC value" : "Selected velocity"); };
        probability.onBegin = [this] { beginRelative ("Selected probability"); };
        span.onBegin = [this] { controller.begin ("Selected span"); };
        roll.onBegin = [this] { controller.begin ("Selected split"); };
        velocity.onChange = [this] (int v)
        {
            if (!ccValueInspector)
            {
                applyRelative (Layer::velocity, v);
                return;
            }
            for (const auto& [p, cell] : valueStarts)
                controller.editCell (p, withInspectorOffset (cell, Layer::velocity, v - cell.controllerValue(), true));
            controller.notify();
        };
        probability.onChange = [this] (int v) { applyRelative (Layer::chance, v); };
        span.onChange = [this] (int length)
        {
            const auto targets = stepPopup.isVisible() ? popupTargets : controller.selection (true);
            if (!controller.canFitSpans (targets, length))
                return;
            for (const auto location : targets)
            {
                auto cell = controller.cellForRhythmEdit (location);
                cell.span = length;
                controller.editCell (location, cell);
            }
            controller.notify();
        };
        roll.onChange = [this] (int v)
        {
            const auto targets = stepPopup.isVisible() ? popupTargets : controller.selection (true);
            if (!controller.canFitSpans (targets, 1))
                return;
            for (auto p : targets)
            {
                auto cell = controller.cellForRhythmEdit (p);
                cell.roll = juce::jlimit (1, Constants::maxRoll, v);
                controller.editCell (p, cell);
            }
            controller.notify();
        };
        velocity.onDoubleClick = [this] { resetSelectedValue (ccValueInspector ? "Reset CC value" : "Reset velocity", &Cell::velocity, CellDefaults::velocity); };
        probability.onDoubleClick = [this] { resetSelectedValue ("Reset probability", &Cell::probability, CellDefaults::probability); };
        nudge.onDoubleClick = [this] { resetSelectedValue ("Reset nudge", &Cell::nudge, CellDefaults::nudge); };
        span.onDoubleClick = [this] { resetSelectedValue ("Reset span", &Cell::span, CellDefaults::span); };
        roll.onDoubleClick = [this] { resetSelectedValue ("Reset split", &Cell::roll, CellDefaults::roll); };
        for (auto [control, layer] : { std::pair { &velocity, Layer::velocity }, std::pair { &probability, Layer::chance }, std::pair { &nudge, Layer::nudge }, std::pair { &roll, Layer::roll } })
        {
            const auto begin = control->onBegin;
            control->onBegin = [this, begin, layer]
            {
                begin();
                previousLayer = controller.layer;
                controller.layer = layer;
                controller.notify();
            };
        }
        for (auto* control : { &velocity, &probability, &nudge, &span, &roll })
        {
            control->onCancel = [this]
            {
                if (previousLayer.has_value())
                {
                    controller.layer = *previousLayer;
                    previousLayer.reset();
                }
                velocity.value = probability.value = 0;
                controller.cancel();
            };
            control->onEnd = [this]
            {
                if (previousLayer.has_value())
                {
                    controller.layer = *previousLayer;
                    previousLayer.reset();
                }
                controller.commit();
                velocity.value = probability.value = 0;
                controller.notify();
                sync();
            };
        }
        remove.getProperties().set ("icon", "clear");
        remove.setTooltip ("Delete key clears selected steps");
        remove.onClick = [this] { controller.deleteSelection(); };
        cycle.locations = [this] { return controller.selection (true); };
        cycle.editAllSplits = true;
        cycle.inlineLayout = true;
        for (auto* control : { &velocity, &probability, &nudge, &span, &roll })
        {
            control->valueFontSize = 22;
            control->captionFontSize = 16;
            control->captionGap = 6;
        }
        if (c.processor.wrapperType == juce::AudioProcessor::wrapperType_AudioUnitv3)
            setCompact (false);
    }
    PreviewPanel::~PreviewPanel()
    {
        removeMouseListener (&childHoverListener);
        controller.inspectorHoverLayer.reset();
    }
    void PreviewPanel::setHoverLayer (std::optional<Layer> layer)
    {
        if (controller.inspectorHoverLayer == layer)
            return;
        controller.inspectorHoverLayer = layer;
        controller.notify();
    }
    void PreviewPanel::updateHoverLayer (juce::Point<int> position)
    {
        if (controller.selection (true).empty())
        {
            setHoverLayer (std::nullopt);
            return;
        }
        for (auto [control, layer] : { std::pair<juce::Component*, Layer> { &velocity, Layer::velocity },
                 { &glide, Layer::velocity }, { &probability, Layer::chance }, { &nudge, Layer::nudge },
                 { touchRhythm ? static_cast<juce::Component*> (&rhythm) : &roll, Layer::roll },
                 { &cycle, Layer::chance } })
        {
            auto bounds = control->getBounds();
            if (control == &cycle && !compact)
                bounds = bounds.withTop (32);
            if (control->isVisible() && bounds.contains (position))
            {
                setHoverLayer (layer);
                return;
            }
        }
        setHoverLayer (std::nullopt);
    }
    void PreviewPanel::mouseMove (const juce::MouseEvent& event)
    {
        if (event.source.canHover())
            updateHoverLayer (event.getEventRelativeTo (this).getPosition());
    }
    void PreviewPanel::mouseEnter (const juce::MouseEvent& event) { mouseMove (event); }
    void PreviewPanel::mouseExit (const juce::MouseEvent& event) { mouseMove (event); }
    void PreviewPanel::visibilityChanged()
    {
        if (!isVisible())
        {
            closeStepPopup();
            setHoverLayer (std::nullopt);
        }
    }
    void PreviewPanel::setDisplayedLayer (Layer layer)
    {
        velocity.setLayerHighlighted (layer == Layer::velocity);
        probability.setLayerHighlighted (layer == Layer::chance);
        nudge.setLayerHighlighted (layer == Layer::nudge);
        roll.setLayerHighlighted (layer == Layer::roll);
    }
    void PreviewPanel::beginRelative (const juce::String& label)
    {
        controller.begin (label);
        valueStarts.clear();
        for (auto p : controller.selection (true))
            valueStarts.emplace_back (p, controller.cell (p));
    }
    void PreviewPanel::applyRelative (Layer layer, int offset)
    {
        for (const auto& [p, c] : valueStarts)
            controller.editCell (p, withInspectorOffset (c, layer, offset, controller.isControllerTrack (p.channel)));
        controller.notify();
    }
    void PreviewPanel::resetSelectedValue (const juce::String& label, int Cell::* field, int value)
    {
        controller.begin (label);
        const auto targets = stepPopup.isVisible() && (field == &Cell::span || field == &Cell::roll)
            ? popupTargets : controller.selection (true);
        for (auto location : targets)
        {
            const bool cc = controller.isControllerTrack (location.channel);
            auto cell = controller.cell (location);
            if (!cell.enabled)
                continue;
            if (field == &Cell::velocity || field == &Cell::probability)
            {
                const auto layer = field == &Cell::velocity ? Layer::velocity : Layer::chance;
                cell = withInspectorOffset (cell, layer, value - cellValue (cell, layer, cc), cc);
            }
            else
                cell.*field = value;
            controller.editCell (location, cell);
        }
        controller.commit();
        sync();
    }
    void PreviewPanel::setInspectorBounds (juce::Rectangle<int> bounds, bool wide)
    {
        if (inspectorBounds == bounds && wideMode == wide)
            return;
        inspectorBounds = bounds;
        wideMode = wide;
        resized();
        repaint();
    }
    void PreviewPanel::setStepInspectorVisible (bool visible)
    {
        if (std::exchange (stepInspectorVisible, visible) == visible)
            return;
        for (auto* control : { &velocity, &probability, &nudge })
            control->setVisible (visible);
        span.setVisible (touchRhythm || visible);
        roll.setVisible (touchRhythm || visible);
        rhythm.setVisible (touchRhythm && visible);
        remove.setVisible (visible);
        cycle.setVisible (visible);
        if (!visible)
        {
            closeStepPopup();
            glide.setVisible (false);
            copy.setVisible (false);
            setHoverLayer (std::nullopt);
        }
        repaint();
    }
    void PreviewPanel::setCompact (bool enabled, bool usePhoneLayout, bool onPhone)
    {
        compact = enabled;
        compactOnPhone = onPhone;
        rhythm.setButtonText (compact ? "Span/Split" : "Span / Split");
        rhythm.getProperties().set ("controlButtonFontSize", compact ? 11.0f : 15.0f);
        cycle.compact = enabled;
        cycle.setVisible (stepInspectorVisible);
        for (auto* control : { &velocity, &probability, &nudge, &span, &roll })
        {
            control->valueFontSize = compact ? 17.0f : 22.0f;
            control->captionFontSize = compact ? 10.0f : 16.0f;
            control->captionGap = compact ? 2 : 6;
        }
        probability.caption = compact && !usePhoneLayout ? "Chance" : "Prob";
        constexpr int phoneCaptionPadding = 7;
        for (auto [control, compactCaptionWidth] : { std::pair { &velocity, 44 }, { &probability, 44 }, { &nudge, 40 }, { &span, 28 }, { &roll, 28 } })
        {
            control->captionWidth = onPhone
                ? juce::GlyphArrangement::getStringWidthInt (font (control->captionFontSize, true), control->caption) + phoneCaptionPadding
                : compact ? compactCaptionWidth : 0;
        }
        resized();
        repaint();
    }
    void PreviewPanel::cancelGesture()
    {
        closeStepPopup();
        setHoverLayer (std::nullopt);
        for (auto* control : { &velocity, &probability, &nudge, &span, &roll })
            control->cancelGesture();
        cycle.cancelGesture();
    }

    void PreviewPanel::setTouchRhythm (bool usePopup)
    {
        if (std::exchange (touchRhythm, usePopup) == usePopup)
            return;
        closeStepPopup();
        for (auto* control : { &velocity, &probability, &span, &roll })
            control->dragAcrossFullRange = usePopup;
        nudge.sensitivity = usePopup ? 3.0f : 2.0f;
        velocity.horizontalDragOnTouch = probability.horizontalDragOnTouch = span.horizontalDragOnTouch = !usePopup;
        auto& parent = usePopup ? static_cast<juce::Component&> (stepPopup) : *this;
        parent.addChildComponent (span);
        parent.addChildComponent (roll);
        span.setVisible (usePopup || stepInspectorVisible);
        roll.setVisible (usePopup || stepInspectorVisible);
        rhythm.setVisible (usePopup && stepInspectorVisible);
        resized();
    }

    bool PreviewPanel::popupTargetsAreCurrent() const
    {
        return controller.source() == popupSource && controller.state.documentEpoch == popupEpoch
            && (popupFillSelection ? controller.selected == *popupFillSelection : controller.selection (true) == popupTargets);
    }

    void PreviewPanel::showStepPopup (bool fillEmptySelection)
    {
        if (stepPopup.isVisible() || !rhythm.isVisible() || !isVisible())
            return;
        controller.refresh();
        auto* editor = getParentComponent();
        popupTargets = fillEmptySelection ? controller.emptySelection() : controller.selection (true);
        if (editor == nullptr || popupTargets.empty())
            return;
        popupFillSelection = fillEmptySelection ? std::optional (controller.selected) : std::nullopt;
        popupSource = controller.source();
        popupEpoch = controller.state.documentEpoch;
        stepPopup.setTitle ("Span and split presets");
        editor->addAndMakeVisible (stepPopup);
        stepPopup.setBounds (editor->getLocalBounds());
        stepPopup.resized();
        rhythm.getProperties().set ("stepPopupOpen", true);
        rhythm.setToggleState (true, juce::dontSendNotification);
        sync();
        if (stepPopup.isShowing())
            stepPopup.grabKeyboardFocus();
    }

    void PreviewPanel::closeStepPopup()
    {
        if (!stepPopup.isVisible())
            return;
        stepPopup.setVisible (false);
        rhythm.getProperties().remove ("stepPopupOpen");
        rhythm.setToggleState (false, juce::dontSendNotification);
        span.cancelGesture();
        roll.cancelGesture();
        if (popupFillSelection && controller.selection (true).empty())
        {
            rhythm.setEnabled (false);
            rhythm.setAlpha (0.25f);
        }
        popupFillSelection.reset();
    }

    void PreviewPanel::StepPopup::paint (juce::Graphics& g)
    {
        paintPopupPanel (g, outline, popupAccent (&owner.rhythm), glow);
        g.setColour (Palette::controls.border.withMultipliedAlpha (0.8f));
        g.drawHorizontalLine (dividerY, static_cast<float> (options.front().getX()), static_cast<float> (options.back().getRight()));
    }

    void PreviewPanel::StepPopup::resized()
    {
        if (getParentComponent() == nullptr)
            return;
        trigger = getLocalArea (&owner.rhythm, owner.rhythm.getLocalBounds());
        constexpr int padding = 10, gap = 6, sectionGap = 14;
        constexpr int verticalSpacing = 2 * padding + gap + sectionGap;
        // Clear the captions above neighboring inputs in the full inspector.
        const int triggerGap = juce::jmax (16, owner.rhythm.getY() - owner.nudge.getY() + 3);
        const auto available = getLocalBounds().reduced (8);
        const auto scale = juce::jmax (0.01f, getApproximateScaleFactorForComponent (this));
        const int touchSize = static_cast<int> (std::ceil (42.0f / scale));
        const int maxOptionHeight = juce::jmax (0, (trigger.getY() - triggerGap - available.getY() - verticalSpacing) / 3);
        const int optionHeight = juce::jmin (maxOptionHeight, juce::jmax (50, touchSize));
        const int width = juce::jmin (available.getWidth(), juce::jmax (390, 3 * touchSize + 2 * (padding + gap)));
        const int height = 3 * optionHeight + verticalSpacing;
        card = juce::Rectangle<int> (trigger.getCentreX() - width / 2, trigger.getY() - height - triggerGap, width, height)
                   .constrainedWithin (available);
        outline = popupPanelOutline (card.toFloat().reduced (0.5f), 8.0f, trigger.toFloat());
        const auto body = card.reduced (padding);
        const int stride = optionHeight + gap;
        for (size_t i = 0; i < options.size(); ++i)
        {
            const int x = static_cast<int> (i % 3), y = static_cast<int> (i / 3);
            const int column = (body.getWidth() + gap) / 3;
            options[i].setBounds (body.getX() + x * column, body.getY() + y * stride, column - gap, optionHeight);
        }
        const int presetsBottom = body.getY() + stride + optionHeight;
        dividerY = presetsBottom + sectionGap / 2;
        auto manual = body.withTop (presetsBottom + sectionGap);
        for (auto* control : { &owner.span, &owner.roll })
        {
            control->captionWidth = 53;
            control->captionFontSize = 15;
            control->valueWidth = 64;
            control->setBounds (manual.removeFromLeft (manual.getWidth() / (control == &owner.span ? 2 : 1)).reduced (6, 0));
        }
        repaint();
    }

    void PreviewPanel::StepPopup::mouseDown (const juce::MouseEvent& event)
    {
        if (!card.contains (event.getPosition()) && !outline.contains (event.position))
            owner.closeStepPopup();
    }
    void PreviewPanel::GlideButton::paintButton (juce::Graphics& g, bool hover, bool down)
    {
        const auto face = getLocalBounds().toFloat().reduced (0.5f);
        const bool checked = getToggleState();
        controlSurface (g, face, down || checked, hover || hasKeyboardFocus (false));
        const auto box = face.withSizeKeepingCentre (19.0f, 19.0f);
        g.setColour (checked ? accent : Palette::muted);
        g.drawRoundedRectangle (box, 3.0f, 1.4f);
        if (checked)
        {
            juce::Path tick;
            const auto centre = box.getCentre();
            tick.startNewSubPath (centre.x - 5.0f, centre.y);
            tick.lineTo (centre.x - 1.5f, centre.y + 3.5f);
            tick.lineTo (centre.x + 5.5f, centre.y - 4.0f);
            g.strokePath (tick, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    void GeneratorInspector::setWideMode (bool wide)
    {
        if (std::exchange (wideMode, wide) != wide)
            resized();
    }

    void GeneratorInspector::resized()
    {
        const bool compact = getHeight() <= Layout::compactInspectorHeight;
        const auto content = getLocalBounds().reduced (compact ? 8 : 18, 0);
        const int maxWidth = compact ? 572 : wideMode ? 860 : 812;
        const int buttonHeight = juce::jmin (content.getHeight(), compact ? 42 : Layout::touchTarget);
        const int captionSpace = compact ? 0 : Layout::toolbarCaptionSpace;
        const int buttonGap = compact ? 7 : wideMode ? 14 : 11;
        const int groupGap = compact ? 24 : wideMode ? 42 : 36;
        auto controls = content.withSizeKeepingCentre (juce::jmin (content.getWidth(), maxWidth), buttonHeight + captionSpace);
        controls.removeFromTop (captionSpace);
        const float buttonFontSize = compact ? 14.0f : 18.0f;
        for (auto& button : grooveButtons)
        {
            button.getProperties().set ("controlButtonFontSize", buttonFontSize);
            button.setBounds (controls.removeFromLeft (buttonHeight));
            controls.removeFromLeft (buttonGap);
        }
        controls.removeFromLeft (groupGap - buttonGap);
        const int faderGap = groupGap;
        density.setBounds (controls.removeFromLeft (juce::jmax (0, (controls.getWidth() - faderGap) / 2)));
        controls.removeFromLeft (faderGap);
        chaos.setBounds (controls);
    }

    void GeneratorInspector::visibilityChanged()
    {
        if (!isVisible())
            cancelGesture();
    }

    void PreviewPanel::resized()
    {
        wordmark.setVisible (!compact);
        if (!compact)
            wordmark.setBounds (brandingBoundsForInspector (inspectorBounds).toNearestInt());
        if (compact)
        {
            constexpr int side = 42;
            constexpr int inputY = (Layout::compactInspectorHeight - side) / 2;
            const int controlGap = compactOnPhone ? 4 : touchRhythm ? 8 : 10;
            int inputX = 6;
            for (auto* control : { &velocity, &probability, &nudge, &span, &roll })
            {
                if (touchRhythm && (control == &span || control == &roll))
                    continue;
                control->valueWidth = side;
                const int width = control->captionWidth + side;
                control->setBounds (inputX, inputY, width, side);
                inputX += width + controlGap;
                if (!compactOnPhone && control == &velocity && glide.isVisible())
                {
                    const int captionWidth = juce::GlyphArrangement::getStringWidthInt (font (velocity.captionFontSize, true), "Glide") + 6;
                    glideCaptionBounds = { inputX, inputY, captionWidth, side };
                    glide.setBounds (glideCaptionBounds.getRight(), inputY, side, side);
                    inputX = glide.getRight() + controlGap;
                }
            }
            if (touchRhythm)
            {
                constexpr int rhythmWidth = 68;
                rhythm.setBounds (inputX, inputY, rhythmWidth, side);
                inputX += rhythmWidth + controlGap;
            }
            remove.setBounds (getWidth() - 6 - side, inputY, side, side);
            constexpr int copyWidth = 48;
            copy.setBounds (remove.getX() - 6 - copyWidth, inputY, copyWidth, side);
            const int cycleCaptionWidth = compactOnPhone || touchRhythm
                ? juce::GlyphArrangement::getStringWidthInt (font (nudge.captionFontSize, true), "Cycle") + 7 : nudge.captionWidth;
            cycleCaptionBounds = { inputX, inputY, cycleCaptionWidth, side };
            const int cycleX = cycleCaptionBounds.getRight();
            cycle.captionHeight = 0;
            int cycleRight = copy.isVisible() ? copy.getX() : remove.getX();
            if (compactOnPhone && glide.isVisible())
            {
                glide.setBounds (remove.getX() - 6 - side, inputY, side, side);
                const int captionWidth = juce::GlyphArrangement::getStringWidthInt (font (velocity.captionFontSize, true), "Glide") + 6;
                glideCaptionBounds = { glide.getX() - captionWidth, inputY, captionWidth, side };
                cycleRight = glideCaptionBounds.getX();
            }
            cycle.setBounds (cycleX, 0, juce::jlimit (0, cycle.preferredWidth (getHeight()), cycleRight - cycleX - (touchRhythm ? 4 : 8)), getHeight());
            cycle.resized();
            if (stepPopup.isVisible())
                stepPopup.resized();
            return;
        }
        if (inspectorBounds.isEmpty())
            return;
        constexpr int inputHeight = Layout::touchTarget;
        const bool transparent = static_cast<bool> (getProperties()[transparentInspectorProperty]);
        const int captionHeight = transparent ? 28 : 24;
        const int minimumGap = wideMode ? 12 : 10;
        const auto controls = wideMode
            ? inspectorBounds.withX ((getWidth() - Layout::wideInspectorWidth) / 2).withWidth (Layout::wideInspectorWidth)
            : inspectorBounds;
        const auto inputs = std::array { &velocity, &probability, &nudge, &span, &roll };
        constexpr int glideSide = 42;
        const bool showGlide = glide.isVisible();
        // Span and Split's two slots become one wider button in the touch inspector.
        const bool earlyGlide = showGlide && !glideAfterCycle;
        const int inputCount = static_cast<int> (inputs.size()) + (earlyGlide ? 1 : 0);
        const int gapCount = inputCount + 1 + (showGlide && glideAfterCycle ? 1 : 0); // Include the gaps before Cycle and Delete.
        const int captionY = inspectorBounds.getCentreY() - (captionHeight + inputHeight) / 2 - 2;
        const int inputY = captionY + captionHeight;
        const int left = controls.getX() + 16;
        remove.setBounds (controls.getRight() - 76, inputY, inputHeight, inputHeight);
        copy.setBounds (remove.getX() - minimumGap - inputHeight, inputY, inputHeight, inputHeight);
        int inputWidth = inputHeight;
        for (const auto* control : inputs)
            inputWidth = juce::jmax (inputWidth, juce::GlyphArrangement::getStringWidthInt (font (control->captionFontSize, true), control->caption));
        const int cycleRight = copy.isVisible() ? copy.getX() : remove.getX();
        const int cycleSpace = cycleRight - left - static_cast<int> (inputs.size()) * inputWidth - (showGlide ? glideSide : 0);
        const int cycleWidth = juce::jlimit (0, cycle.preferredWidth (inputHeight + 8), cycleSpace - gapCount * minimumGap);
        const int gapSpace = juce::jmax (0, cycleSpace - cycleWidth);
        const int rhythmSlot = earlyGlide ? 4 : 3;
        const int groupPadding = wideMode ? juce::jlimit (0, 6, (gapSpace - gapCount * minimumGap) / 2) : 0;
        const auto inputX = [&] (int index)
        {
            const int reserved = earlyGlide && index > 1 ? inputWidth - glideSide : 0;
            const int spacing = index * (gapSpace - 2 * groupPadding) / gapCount
                + (static_cast<int> (index >= rhythmSlot) + static_cast<int> (index >= inputCount)) * groupPadding;
            return left + index * inputWidth + spacing - reserved;
        };
        for (size_t index = 0; index < inputs.size(); ++index)
        {
            auto* control = inputs[index];
            const int slot = static_cast<int> (index) + (earlyGlide && index != 0 ? 1 : 0);
            if (touchRhythm && control == &span)
            {
                rhythm.setBounds (inputX (slot), inputY, inputX (slot + 1) - inputX (slot) + inputWidth, inputHeight);
                break;
            }
            control->valueWidth = inputHeight;
            control->captionGap = captionHeight - 18;
            control->setBounds (inputX (slot), captionY, inputWidth, captionHeight + inputHeight);
        }
        if (showGlide)
        {
            const int x = glideAfterCycle ? inputX (inputCount + 1) - inputWidth + cycleWidth : inputX (1);
            const juce::Rectangle<int> slot { x, inputY, glideSide, inputHeight };
            glide.setBounds (slot.withSizeKeepingCentre (glideSide, glideSide));
            glideCaptionBounds = slot.withY (captionY).withHeight (18);
        }
        cycle.captionHeight = captionHeight - 4;
        cycle.setBounds (inputX (inputCount), captionY, cycleWidth, inputHeight + 8 + cycle.captionHeight);
        if (stepPopup.isVisible())
            stepPopup.resized();
    }
    void GeneratorInspector::sync()
    {
        const bool enabled = controller.source() >= 0;
        density.setEnabled (enabled);
        chaos.setEnabled (enabled);
        for (auto& button : grooveButtons)
            button.setEnabled (enabled);
    }

    void PreviewPanel::sync()
    {
        const bool transparent = static_cast<bool> (getProperties()[transparentInspectorProperty]);
        if (std::exchange (cycle.outlinedOnBareInspector, transparent) != transparent)
            cycle.repaint();
        const auto selected = controller.selection (true);
        const bool active = !selected.empty();
        const bool showCopy = !controller.processor.hasStandaloneTransport() && !compactOnPhone && touchRhythm && stepInspectorVisible && active;
        if (copy.isVisible() != showCopy)
        {
            copy.setVisible (showCopy);
            resized();
        }
        if (stepPopup.isVisible())
        {
            if (!popupTargetsAreCurrent())
                closeStepPopup();
            else
                for (size_t i = 0; i < rhythmPresets.size(); ++i)
                {
                    const auto preset = rhythmPresets[i];
                    const int length = preset.span (controller.state.playback.beatsPerStep);
                    auto& option = stepPopup.options[i];
                    const bool fits = controller.canFitSpans (popupTargets, length);
                    option.setEnabled (fits);
                    option.setToggleState (fits && std::ranges::all_of (popupTargets, [this, length, preset] (Location p)
                    {
                        const auto& cell = controller.cell (p);
                        return cell.enabled && cell.span == length && cell.roll == preset.split;
                    }), juce::dontSendNotification);
                }
        }
        const bool rhythmAvailable = active || stepPopup.isVisible();
        rhythm.setEnabled (rhythmAvailable);
        rhythm.setAlpha (rhythmAvailable ? 1.0f : 0.25f);
        const auto ccCount = std::ranges::count_if (selected, [this] (Location location) { return controller.isControllerTrack (location.channel); });
        const bool ccOnly = active && ccCount == static_cast<ptrdiff_t> (selected.size());
        const bool mixedTypes = ccCount > 0 && !ccOnly;
        const auto lockGlide = controller.lockGlideState();
        const bool notes = !lockGlide && !ccCount && std::ranges::any_of (selected, [this] (Location p) { return controller.canSlide (p.channel); });
        glide.setTitle (notes ? "Glide into note" : lockGlide ? "Glide into Mod value" : "Glide to next");
        const bool showGlide = (notes || lockGlide.has_value() || ccCount > 0) && stepInspectorVisible;
        glide.setTooltip (notes ? "Slide into this note using the synth Glide time" : lockGlide ? "Glide from the previous Mod point into this value" : "Glide from this CC step to the next");
        if (glide.isVisible() != showGlide || glideAfterCycle != notes)
        {
            glideAfterCycle = notes;
            glide.setVisible (showGlide);
            resized();
            repaint();
        }
        if (lockGlide)
            glide.setToggleState (*lockGlide, juce::dontSendNotification);
        else if (showGlide)
            glide.setToggleState (std::ranges::all_of (selected, [this, notes] (Location location)
                { return notes ? !controller.canSlide (location.channel) || controller.stepGlides (location)
                               : !controller.isControllerTrack (location.channel) || controller.glidesToNext (location); }), juce::dontSendNotification);
        if (std::exchange (ccValueInspector, ccOnly) != ccOnly)
        {
            velocity.minimum = ccOnly ? 0 : -127;
            velocity.setTitle (ccOnly ? "Selected CC value" : "Selected velocity offset");
            velocity.setTooltip (ccOnly ? "Set the selected CC values from 0 to 127" : "Offsets selected step and split velocities together");
            velocity.setValue (0);
        }
        const juce::String valueCaption = ccOnly || mixedTypes ? "Value" : "Velocity";
        if (velocity.caption != valueCaption)
        {
            velocity.caption = valueCaption;
            if (compactOnPhone)
                velocity.captionWidth = juce::GlyphArrangement::getStringWidthInt (font (velocity.captionFontSize, true), valueCaption) + 7;
            resized();
            velocity.repaint();
        }
        if (ccOnly)
        {
            const int value = controller.cell (selected.front()).controllerValue();
            velocity.setValue (value);
            const bool mixed = std::ranges::any_of (selected, [this, value] (Location location) { return controller.cell (location).controllerValue() != value; });
            if (std::exchange (velocity.mixed, mixed) != mixed)
                velocity.repaint();
        }
        else if (std::exchange (velocity.mixed, false))
            velocity.repaint();
        if (!active)
            setHoverLayer (std::nullopt);
        std::optional<juce::Colour> accent;
        if (active)
        {
            const int track = selected.front().channel;
            if (std::all_of (selected.begin(), selected.end(), [track] (Location location) { return location.channel == track; }))
                accent = Palette::channel (track, controller.drumColors);
        }
        if (std::exchange (trackAccent, accent) != accent)
        {
            if (accent)
                rhythm.setColour (juce::PopupMenu::highlightedTextColourId, *accent);
            else
                rhythm.removeColour (juce::PopupMenu::highlightedTextColourId);
            stepPopup.repaint();
            repaint();
        }
        const auto glideAccent = lockGlide && !controller.lockSelection.melodic
            ? Palette::channel (controller.lockSelection.channel, controller.drumColors) : trackAccent.value_or (Palette::accent);
        if (std::exchange (glide.accent, glideAccent) != glideAccent)
            glide.repaint();
        cycle.setBeatAccent (trackAccent);
        const float inspectorAlpha = active ? 1.0f : 0.25f;
        for (auto* control : { &velocity, &probability, &nudge })
        {
            control->setEnabled (active);
            control->setAlpha (inspectorAlpha);
            control->setHighlightAccent (trackAccent);
        }
        remove.setEnabled (active);
        remove.setAlpha (inspectorAlpha);
        cycle.setAlpha (inspectorAlpha);
        const auto& rhythmTargets = stepPopup.isVisible() ? popupTargets : selected;
        const bool hasRhythmTargets = !rhythmTargets.empty();
        const auto& firstRhythmCell = controller.cell (hasRhythmTargets ? rhythmTargets.front() : Location {});
        int largestSpan = span.minimum;
        for (const auto location : rhythmTargets)
            largestSpan = juce::jmax (largestSpan, controller.cell (location).span);
        constexpr int manualSpanLimit = 8;
        span.maximum = hasRhythmTargets ? juce::jmax (manualSpanLimit, largestSpan) : span.minimum;
        while (span.maximum > span.minimum && !controller.canFitSpans (rhythmTargets, span.maximum))
            --span.maximum;
        const bool canEditSpan = hasRhythmTargets && (span.maximum > span.minimum || largestSpan > span.minimum);
        span.setEnabled (canEditSpan);
        span.setAlpha (canEditSpan ? 1.0f : 0.25f);
        span.setValue (firstRhythmCell.span);
        const bool mixedSpan = !hasRhythmTargets || std::ranges::any_of (rhythmTargets, [this, &firstRhythmCell] (Location location)
            { return controller.cell (location).span != firstRhythmCell.span; });
        if (std::exchange (span.mixed, mixedSpan) != mixedSpan)
            span.repaint();
        roll.setEnabled (hasRhythmTargets);
        roll.setAlpha (hasRhythmTargets ? 1.0f : 0.25f);
        roll.setHighlightAccent (trackAccent);
        if (hasRhythmTargets)
            roll.setValue (firstRhythmCell.roll);
        roll.mixed = !hasRhythmTargets || std::ranges::any_of (rhythmTargets, [this, &firstRhythmCell] (Location location)
            { return controller.cell (location).roll != firstRhythmCell.roll; });
        if (active)
        {
            nudge.setValue (controller.cell (selected.front()).nudge);
            nudge.mixed = std::any_of (selected.begin(), selected.end(), [&] (auto loc) { return controller.cell (loc).nudge != controller.cell (selected.front()).nudge; });
        }
        else
            nudge.mixed = true;
        cycle.sync();
        if (paintedSelectionCount != selected.size())
        {
            paintedSelectionCount = selected.size();
            repaint();
        }
    }
    void GeneratorInspector::paint (juce::Graphics& g)
    {
        if (!static_cast<bool> (getProperties()[transparentInspectorProperty]))
            surface (g, getLocalBounds().toFloat().reduced (1));
        if (getHeight() > Layout::compactInspectorHeight)
        {
            const int labelY = density.getY() - Layout::toolbarCaptionSpace;
            const auto drawCaption = [&g, labelY] (const juce::Component& control, const juce::String& label)
            {
                text (g, label, control.getBounds().withY (labelY).withHeight (18).toFloat(), labelFontSize,
                      Palette::muted, true, juce::Justification::centredLeft);
            };
            drawCaption (grooveButtons.front(), "Groove");
            drawCaption (density, density.getTitle());
            drawCaption (chaos, chaos.getTitle());
        }
    }

    void PreviewPanel::paint (juce::Graphics& g)
    {
        const bool transparent = static_cast<bool> (getProperties()[transparentInspectorProperty]);
        if (!transparent)
            g.fillAll (Palette::app);
        if (compact)
        {
            if (!transparent)
                surface (g, getLocalBounds().toFloat().reduced (1));
            if (glide.isVisible())
                text (g, "Glide", glideCaptionBounds.toFloat(), velocity.captionFontSize, Palette::text, true, juce::Justification::centredLeft);
            if (stepInspectorVisible)
                text (g, "Cycle", cycleCaptionBounds.toFloat(), nudge.captionFontSize, Palette::text.withAlpha (cycle.getAlpha()), true, juce::Justification::centredLeft);
            return;
        }
        if (!transparent)
        {
            g.setColour (Palette::raised);
            g.drawHorizontalLine (0, 0, static_cast<float> (getWidth()));
            g.setGradientFill (juce::ColourGradient (trackAccent.value_or (Palette::accent).withAlpha (0.09f), 0, 180,
                                                    trackAccent.value_or (Palette::info).withAlpha (0.04f), static_cast<float> (getWidth()), 0, false));
            g.fillAll();
        }
        if (!stepInspectorVisible)
            return;
        if (!transparent)
            surface (g, inspectorBounds.toFloat());
        const auto selectedCount = controller.selection (true).size();
        const auto labelColour = Palette::text.withAlpha (selectedCount == 0 ? 0.25f : 1.0f);
        if (glide.isVisible())
            text (g, "Glide", glideCaptionBounds.toFloat(), velocity.captionFontSize, labelColour, true);
        text (g, "Cycle", cycle.getBounds().withY (velocity.getY()).withHeight (18).toFloat(), velocity.captionFontSize, labelColour, true, juce::Justification::centredLeft);
        text (g, "Delete", remove.getBounds().withY (velocity.getY()).withHeight (18).withWidth (76).toFloat(), velocity.captionFontSize, labelColour, true, juce::Justification::centredLeft);
    }
    void PreviewPanel::updatePlayback()
    {
        cycle.updatePlayback();
    }
}
