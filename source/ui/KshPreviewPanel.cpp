#include "KshPreviewPanel.h"
#include "KshLayout.h"
namespace ksh::ui
{
    namespace
    {
        Cell withInspectorOffset (const Cell& cell, Layer layer, int offset, bool cc)
        {
            auto next = withValue (cell, layer, cellValue (cell, layer, cc) + offset, cc);
            if (cell.roll < 2 || offset == 0)
                return next;

            for (int part = 0; part < cell.roll; ++part)
            {
                const auto index = static_cast<size_t> (part);
                if (layer == Layer::chance)
                    next.splitGates[index].setProbability (cell.splitGates[index].probability() + offset);
                else if (layer == Layer::velocity && cc && cell.splitCcValues[index] != 0)
                    next.setSplitControllerValue (part, juce::jlimit (0, 127, cell.splitControllerValue (part) + offset));
                else if (layer == Layer::velocity && !cc && cell.splitVelocities[index] != 0)
                    next.setSplitVelocity (part, juce::jlimit (1, 127, cell.splitVelocity (part) + offset));
            }
            return next;
        }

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

    AccentWordmark::AccentWordmark (float scale)
        : artworkScale (scale)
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
        paintBranding (g, bounds, artworkScale);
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

    void AccentWordmark::paintBranding (juce::Graphics& g, juce::Rectangle<float> bounds, float scale)
    {
        const juce::Graphics::ScopedSaveState savedState (g);
        g.addTransform (wordmarkTransform (bounds, scale));
        // Outlined from the app icon so letter shapes and spacing never depend on UI fonts.
        static const auto artwork = juce::Drawable::createFromImageData (BinaryData::KshWordmark_svg, BinaryData::KshWordmark_svgSize);
        constexpr float makerFontHeight = 15.0f, versionFontHeight = 12.0f;
        text (g, "OFSOUND", makerBounds, makerFontHeight, Palette::text, true, juce::Justification::centredLeft);
        static const auto version = "v" + juce::String (VERSION);
        const auto makerWidth = juce::GlyphArrangement::getStringWidth (font (makerFontHeight, true), "OFSOUND");
        text (g, version, makerBounds.withTrimmedLeft (makerWidth + 4.0f).translated (0, 1.0f),
              versionFontHeight, Palette::text.withMultipliedAlpha (0.90f), false, juce::Justification::centredLeft);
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
        xyPad.inlineLayout = true;
        addAndMakeVisible (xyPad);
        reseed.setTooltip ("Generate a new variation at the current density and variation settings.");
        reseed.onClick = [this] { xyPad.reseed(); };
        addAndMakeVisible (reseed);
        for (size_t i = 0; i < grooveButtons.size(); ++i)
        {
            auto& button = grooveButtons[i];
            addAndMakeVisible (button);
            button.setButtonText (juce::String::charToString ('A' + static_cast<int> (i)));
            button.setTitle ("Groove " + button.getButtonText() + ", " + drumGrooves[i].name);
            button.setTooltip (drumGrooves[i].name);
            button.setToggleState (i == 0, juce::dontSendNotification);
            button.onClick = [this, i]
            {
                xyPad.selectGroove (static_cast<int> (i));
                for (size_t index = 0; index < grooveButtons.size(); ++index)
                    grooveButtons[index].setToggleState (index == i, juce::dontSendNotification);
                repaint();
            };
        }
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
            controller.toggleCcGlide (controller.selection (true));
        };
        addAndMakeVisible (probability);
        addAndMakeVisible (nudge);
        addAndMakeVisible (span);
        addAndMakeVisible (roll);
        addAndMakeVisible (remove);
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
        probability.minimum = -100;
        probability.maximum = 100;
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
            const auto selected = controller.selection (true);
            if (length > 1 && !std::ranges::all_of (selected, [this, length] (Location location) { return controller.canFitSpan (location, length); }))
                return;
            for (const auto location : selected)
            {
                auto cell = controller.cell (location);
                cell.span = length;
                controller.editCell (location, cell);
            }
            controller.notify();
        };
        roll.onChange = [this] (int v)
        {
            for (auto p : controller.selection (true))
            {
                auto cell = controller.cell (p);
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
        cycle.resetOnDoubleClickAnywhere = true;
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
                 { &glide, Layer::velocity }, { &probability, Layer::chance }, { &nudge, Layer::nudge }, { &roll, Layer::roll }, { &cycle, Layer::chance } })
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
            setHoverLayer (std::nullopt);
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
            controller.editCell (p, withInspectorOffset (c, layer, offset, controller.isControllerRow (p.channel)));
        controller.notify();
    }
    void PreviewPanel::resetSelectedValue (const juce::String& label, int Cell::* field, int value)
    {
        controller.begin (label);
        for (auto location : controller.selection (true))
        {
            const bool cc = controller.isControllerRow (location.channel);
            auto cell = controller.cell (location);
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
    void PreviewPanel::setInspectorBounds (juce::Rectangle<int> bounds)
    {
        if (inspectorBounds == bounds)
            return;
        inspectorBounds = bounds;
        resized();
        repaint();
    }
    void PreviewPanel::setStepInspectorVisible (bool visible)
    {
        if (std::exchange (stepInspectorVisible, visible) == visible)
            return;
        for (auto* control : { &velocity, &probability, &nudge, &span, &roll })
            control->setVisible (visible);
        remove.setVisible (visible);
        cycle.setVisible (visible);
        if (!visible)
        {
            glide.setVisible (false);
            setHoverLayer (std::nullopt);
        }
        repaint();
    }
    void PreviewPanel::setCompact (bool enabled, bool usePhoneLayout, bool onPhone)
    {
        compact = enabled;
        cycle.compact = enabled;
        for (auto* control : { &velocity, &probability, &nudge, &span, &roll })
        {
            control->valueFontSize = compact ? 17.0f : 22.0f;
            control->captionFontSize = compact ? 10.0f : 16.0f;
            control->captionGap = compact ? 2 : 6;
        }
        probability.caption = compact && !usePhoneLayout ? "Chance" : "Prob";
        const bool auv3 = controller.processor.wrapperType == juce::AudioProcessor::wrapperType_AudioUnitv3;
        velocity.horizontalAdjustment = probability.horizontalAdjustment = auv3;
        velocity.horizontalDragMultiplier = probability.horizontalDragMultiplier = auv3 ? 2.0f : onPhone ? 1.5f : 1.0f;
        nudge.horizontalDragMultiplier = auv3 ? 2.0f : 1.0f;
        velocity.alwaysShowHorizontalArrows = probability.alwaysShowHorizontalArrows = roll.alwaysShowHorizontalArrows = onPhone;
        span.horizontalAdjustment = roll.horizontalAdjustment = onPhone || auv3;
        span.horizontalDragMultiplier = roll.horizontalDragMultiplier = auv3 ? 1.5f : 1.0f;
        span.sensitivity = roll.sensitivity = onPhone ? (auv3 ? 16.0f : 24.0f) : 4.0f;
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
        setHoverLayer (std::nullopt);
        for (auto* control : { &velocity, &probability, &nudge, &span, &roll })
            control->cancelGesture();
        cycle.cancelGesture();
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

    void GeneratorInspector::resized()
    {
        const bool compact = getHeight() <= Layout::compactInspectorHeight;
        auto content = getLocalBounds().reduced (compact ? 8 : 18, compact ? 1 : 8);
        const int buttonHeight = juce::jmin (content.getHeight(), compact ? 42 : 54);
        auto controls = content.removeFromRight (compact ? 235 : 302);
        controls = controls.withSizeKeepingCentre (controls.getWidth(), buttonHeight);
        reseed.setBounds (controls.removeFromRight (compact ? 82 : 100));
        controls.removeFromRight (12);
        for (auto& button : grooveButtons)
        {
            button.setBounds (controls.removeFromLeft (compact ? 42 : 54));
            controls.removeFromLeft (5);
        }
        content.removeFromRight (12);
        xyPad.setBounds (content);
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
            int inputX = 6;
            for (auto* control : { &velocity, &probability, &nudge, &span, &roll })
            {
                control->valueWidth = side;
                const int width = control->captionWidth + side;
                control->setBounds (inputX, inputY, width, side);
                inputX += width + 10;
                if (control == &velocity && glide.isVisible())
                {
                    const int captionWidth = juce::GlyphArrangement::getStringWidthInt (font (velocity.captionFontSize, true), "Glide") + 6;
                    glideCaptionBounds = { inputX, inputY, captionWidth, side };
                    glide.setBounds (glideCaptionBounds.getRight(), inputY, side, side);
                    inputX = glide.getRight() + 10;
                }
            }
            remove.setBounds (getWidth() - 6 - side, inputY, side, side);
            cycle.captionHeight = 0;
            cycle.setBounds (inputX - 4, 2, juce::jlimit (0, cycle.preferredWidth (44), remove.getX() - inputX), 44);
            return;
        }
        if (inspectorBounds.isEmpty())
            return;
        constexpr int inputHeight = Layout::touchTarget;
        constexpr int captionHeight = 24;
        constexpr int minimumGap = 10;
        const auto inputs = std::array { &velocity, &probability, &nudge, &span, &roll };
        constexpr int glideSide = 42;
        const bool showGlide = glide.isVisible();
        const int inputCount = static_cast<int> (inputs.size()) + (showGlide ? 1 : 0);
        const int gapCount = inputCount + 1; // Include the gaps before Cycle and Delete.
        const int captionY = inspectorBounds.getCentreY() - (captionHeight + inputHeight) / 2 - 2;
        const int inputY = captionY + captionHeight;
        const int left = inspectorBounds.getX() + 16;
        remove.setBounds (inspectorBounds.getRight() - 76, inputY, inputHeight, inputHeight);
        int inputWidth = inputHeight;
        for (const auto* control : inputs)
            inputWidth = juce::jmax (inputWidth, juce::GlyphArrangement::getStringWidthInt (font (control->captionFontSize, true), control->caption));
        const int cycleSpace = remove.getX() - left - static_cast<int> (inputs.size()) * inputWidth - (showGlide ? glideSide : 0);
        const int cycleWidth = juce::jlimit (0, cycle.preferredWidth (inputHeight + 8), cycleSpace - gapCount * minimumGap);
        const int gapSpace = juce::jmax (0, cycleSpace - cycleWidth);
        const auto inputX = [left, inputWidth, gapSpace, gapCount, showGlide] (int index)
        {
            const int reserved = showGlide && index > 1 ? inputWidth - glideSide : 0;
            return left + index * inputWidth + index * gapSpace / gapCount - reserved;
        };
        for (size_t index = 0; index < inputs.size(); ++index)
        {
            auto* control = inputs[index];
            const int slot = static_cast<int> (index) + (showGlide && index != 0 ? 1 : 0);
            control->valueWidth = inputHeight;
            control->setBounds (inputX (slot), captionY, inputWidth, captionHeight + inputHeight);
        }
        if (showGlide)
        {
            const juce::Rectangle<int> slot { inputX (1), inputY, glideSide, inputHeight };
            glide.setBounds (slot.withSizeKeepingCentre (glideSide, glideSide));
            glideCaptionBounds = slot.withY (captionY).withHeight (18);
        }
        cycle.captionHeight = captionHeight - 4;
        cycle.setBounds (inputX (inputCount), captionY, cycleWidth, inputHeight + 8 + cycle.captionHeight);
    }
    void GeneratorInspector::sync()
    {
        const bool enabled = controller.source() >= 0;
        xyPad.setEnabled (enabled);
        reseed.setEnabled (enabled);
        for (auto& button : grooveButtons)
            button.setEnabled (enabled);
    }

    void PreviewPanel::sync()
    {
        const auto selected = controller.selection (true);
        const bool active = !selected.empty();
        const auto ccCount = std::ranges::count_if (selected, [this] (Location location) { return controller.isControllerRow (location.channel); });
        const bool ccOnly = active && ccCount == static_cast<ptrdiff_t> (selected.size());
        const bool mixedTypes = ccCount > 0 && !ccOnly;
        const bool showGlide = ccCount > 0 && stepInspectorVisible;
        if (glide.isVisible() != showGlide)
        {
            glide.setVisible (showGlide);
            resized();
            repaint();
        }
        if (showGlide)
            glide.setToggleState (std::ranges::all_of (selected, [this] (Location location)
                { return !controller.isControllerRow (location.channel) || controller.glidesToNext (location); }), juce::dontSendNotification);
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
            if (velocity.alwaysShowHorizontalArrows)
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
            const int row = selected.front().channel;
            if (std::all_of (selected.begin(), selected.end(), [row] (Location location) { return location.channel == row; }))
                accent = Palette::channel (row, controller.drumColors);
        }
        if (std::exchange (rowAccent, accent) != accent)
            repaint();
        const auto glideAccent = rowAccent.value_or (Palette::accent);
        if (std::exchange (glide.accent, glideAccent) != glideAccent)
            glide.repaint();
        cycle.setBeatAccent (rowAccent);
        const float inspectorAlpha = active ? 1.0f : 0.25f;
        for (auto* control : { &velocity, &probability, &nudge, &roll })
        {
            control->setEnabled (active);
            control->setAlpha (inspectorAlpha);
            control->setHighlightAccent (rowAccent);
        }
        remove.setEnabled (active);
        remove.setAlpha (inspectorAlpha);
        cycle.setAlpha (inspectorAlpha);
        int largestSpan = span.minimum;
        for (const auto location : selected)
            largestSpan = juce::jmax (largestSpan, controller.cell (location).span);
        constexpr int manualSpanLimit = 8;
        span.maximum = active ? juce::jmax (manualSpanLimit, largestSpan) : span.minimum;
        while (span.maximum > span.minimum && !std::ranges::all_of (selected, [this] (Location location) { return controller.canFitSpan (location, span.maximum); }))
            --span.maximum;
        const bool canEditSpan = active && (span.maximum > span.minimum || largestSpan > span.minimum);
        span.setEnabled (canEditSpan);
        span.setAlpha (canEditSpan ? 1.0f : 0.25f);
        const int spanValue = active ? controller.cell (selected.front()).span : span.minimum;
        span.setValue (spanValue);
        const bool mixedSpan = !active || std::ranges::any_of (selected, [this, spanValue] (Location location) { return controller.cell (location).span != spanValue; });
        if (std::exchange (span.mixed, mixedSpan) != mixedSpan)
            span.repaint();
        if (active)
        {
            nudge.setValue (controller.cell (selected.front()).nudge);
            nudge.mixed = std::any_of (selected.begin(), selected.end(), [&] (auto loc) { return controller.cell (loc).nudge != controller.cell (selected.front()).nudge; });
            const int value = controller.cell (selected.front()).roll;
            roll.setValue (value);
            roll.mixed = std::ranges::any_of (selected, [&] (auto loc) { return controller.cell (loc).roll != value; });
        }
        else
        {
            roll.mixed = true;
            nudge.mixed = true;
        }
        cycle.sync();
        if (paintedSelectionCount != selected.size())
        {
            paintedSelectionCount = selected.size();
            repaint();
        }
    }
    void GeneratorInspector::paint (juce::Graphics& g)
    {
        surface (g, getLocalBounds().toFloat().reduced (1));
    }

    void PreviewPanel::paint (juce::Graphics& g)
    {
        g.fillAll (Palette::app);
        if (compact)
        {
            surface (g, getLocalBounds().toFloat().reduced (1));
            if (glide.isVisible())
                text (g, "Glide", glideCaptionBounds.toFloat(), velocity.captionFontSize, Palette::text, true, juce::Justification::centredLeft);
            return;
        }
        g.setColour (Palette::raised);
        g.drawHorizontalLine (0, 0, static_cast<float> (getWidth()));
        // The same warm/cool branding field as the original, rendered with cached font/vector primitives.
        g.setGradientFill (juce::ColourGradient (rowAccent.value_or (Palette::accent).withAlpha (0.09f), 0, 180,
                                                rowAccent.value_or (Palette::info).withAlpha (0.04f), static_cast<float> (getWidth()), 0, false));
        g.fillAll();
        if (!stepInspectorVisible)
            return;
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
