#pragma once
#include <melatonin_blur/melatonin_blur.h>
#include "BinaryData.h"
#include "KshFooterMenu.h"
#include "../engine/KshTypes.h"
#include <juce_gui_extra/juce_gui_extra.h>

namespace ksh::ui
{
    inline constexpr auto transparentInspectorProperty = "transparentInspector";

    inline const juce::Path& clearGlyph()
    {
        static const auto glyph = []
        {
            juce::Path diagonals, outline;
            diagonals.startNewSubPath (6, 6);
            diagonals.lineTo (18, 18);
            diagonals.startNewSubPath (18, 6);
            diagonals.lineTo (6, 18);
            juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (outline, diagonals);
            return outline;
        }();
        return glyph;
    }

    struct Palette
    {
        struct SurfaceColours
        {
            juce::Colour app, shell, surface, raised, border;
        };

    private:
        static inline const SurfaceColours defaultSurfaces {
            juce::Colour (0xff0b0d0e), juce::Colour (0xff121719), juce::Colour (0xff192124),
            juce::Colour (0xff223036), juce::Colour (0xff38535c)
        };
        static constexpr float controlToneStrength = 0.30f;
        static constexpr float darkestTextMultiplier = 0.685f;
        static inline const juce::Colour defaultWhite { 0xffffffff }, defaultText { 0xfff4fafb }, defaultMuted { 0xff95b4bb };
        static inline const juce::Colour dimWhite { 0xffc7c7c7 },
            dimText = defaultText.interpolatedWith (juce::Colour (0xff000000), 0.22f),
            dimMuted = defaultMuted.interpolatedWith (juce::Colour (0xff000000), 0.10f);

    public:
        static constexpr int minimumTextBrightness = -40, maximumTextBrightness = 100;
        static constexpr int backgroundToneLimit = 100;
        struct BackgroundTone
        {
            int brightness;
            int tint;
            bool operator== (const BackgroundTone&) const = default;
        };
        static inline SurfaceColours backgrounds = defaultSurfaces, controls = defaultSurfaces;
        static inline const juce::Colour& app = backgrounds.app;
        static inline const juce::Colour& shell = backgrounds.shell;
        static inline const juce::Colour& surface = backgrounds.surface;
        static inline const juce::Colour& raised = backgrounds.raised;
        static inline const juce::Colour& border = backgrounds.border;
        static inline juce::Colour white { dimWhite }, text { dimText }, muted { dimMuted };
        static inline const juce::Colour faint { 0xff6f8f97 }, info { 0xff67e8f9 }, danger { 0xfffb7185 };
        static inline const juce::Colour orangeAccent { 0xfff1954a }, blueAccent { 0xff40add1 };
        static inline juce::Colour accent { blueAccent };
        static juce::ChangeBroadcaster& changes()
        {
            static juce::ChangeBroadcaster changes;
            return changes;
        }
        static int textBrightness() { return brightness; }
        static void setTextBrightness (int value)
        {
            value = juce::jlimit (minimumTextBrightness, maximumTextBrightness, value);
            if (brightness == value)
                return;
            brightness = value;
            const auto adjust = [value] (juce::Colour dim, juce::Colour bright)
            {
                if (value < 0)
                {
                    const float position = static_cast<float> (value) / static_cast<float> (minimumTextBrightness);
                    return dim.interpolatedWith (juce::Colours::black, position * (1.0f - darkestTextMultiplier));
                }
                return dim.interpolatedWith (bright, static_cast<float> (value) / static_cast<float> (maximumTextBrightness));
            };
            white = adjust (dimWhite, defaultWhite);
            text = adjust (dimText, defaultText);
            muted = adjust (dimMuted, defaultMuted);
            changes().sendSynchronousChangeMessage();
        }
        static BackgroundTone backgroundTone() { return backdropTone; }
        static juce::Colour shadeBackground (juce::Colour base, float strength = 1.0f)
        {
            if (backdropTone.brightness != 0)
            {
                const bool brighten = backdropTone.brightness > 0;
                const float amount = static_cast<float> (std::abs (backdropTone.brightness)) / 100.0f;
                const auto target = brighten ? juce::Colours::white : juce::Colours::black;
                base = base.interpolatedWith (target.withAlpha (base.getAlpha()), amount * strength * (brighten ? 0.14f : 0.72f));
            }
            if (backdropTone.tint != 0)
            {
                const bool warm = backdropTone.tint > 0;
                const auto gray = juce::Colour::fromHSL (warm ? 0.10f : 0.61f, warm ? 0.12f : 0.22f,
                                                       base.getLightness(), base.getFloatAlpha());
                base = base.interpolatedWith (gray, static_cast<float> (std::abs (backdropTone.tint)) / 100.0f * strength);
            }
            return base;
        }
        static juce::Colour shadeControl (juce::Colour base) { return shadeBackground (base, controlToneStrength); }
        static void setBackgroundTone (BackgroundTone tone)
        {
            tone.brightness = juce::jlimit (-backgroundToneLimit, backgroundToneLimit, tone.brightness);
            tone.tint = juce::jlimit (-backgroundToneLimit, backgroundToneLimit, tone.tint);
            if (backdropTone == tone)
                return;
            backdropTone = tone;
            const auto shadeSurfaces = [] (float strength)
            {
                return SurfaceColours { shadeBackground (defaultSurfaces.app, strength), shadeBackground (defaultSurfaces.shell, strength),
                                        shadeBackground (defaultSurfaces.surface, strength), shadeBackground (defaultSurfaces.raised, strength),
                                        shadeBackground (defaultSurfaces.border, strength) };
            };
            backgrounds = shadeSurfaces (1.0f);
            controls = shadeSurfaces (controlToneStrength);
            changes().sendSynchronousChangeMessage();
        }
        static bool blueAccentSelected() { return useBlueAccent; }
        using AccentColours = std::array<std::optional<juce::Colour>, 2>;
        static std::optional<juce::Colour> accentOverride (bool blue) { return accentColours[blue ? 1 : 0]; }
        static juce::Colour accentColour (bool blue)
        {
            return accentOverride (blue).value_or (blue ? blueAccent : orangeAccent);
        }
        static void setAccentPreferences (bool blue, const AccentColours& colours)
        {
            if (useBlueAccent == blue && accentColours == colours)
                return;
            useBlueAccent = blue;
            accentColours = colours;
            accent = accentColour (blue);
            changes().sendSynchronousChangeMessage();
        }
        static void setBlueAccent (bool blue)
        {
            setAccentPreferences (blue, accentColours);
        }
        static void setAccentColour (bool blue, std::optional<juce::Colour> colour)
        {
            auto colours = accentColours;
            colours[blue ? 1 : 0] = colour;
            setAccentPreferences (useBlueAccent, colours);
        }
        static inline const juce::Colour play { 0xff76d99b };
        static inline const juce::Colour recording { 0xffef4444 };
        using TrackColours = std::array<juce::Colour, Constants::maxChannels>;
        static const TrackColours& defaultTrackColours()
        {
            static const TrackColours colours { juce::Colour (0xffdb4047), orangeAccent, juce::Colour (0xffd1a866), blueAccent,
                                                juce::Colour (0xff52b89c), juce::Colour (0xff8cb852), juce::Colour (0xffebad24), juce::Colour (0xffa66e3b),
                                                juce::Colour (0xff659aeb), juce::Colour (0xff52b7ce), juce::Colour (0xff45c0a0), juce::Colour (0xff76c376),
                                                juce::Colour (0xffb2c65b), juce::Colour (0xffe2be53), juce::Colour (0xffef9658), juce::Colour (0xffeb6873) };
            return colours;
        }
        static const TrackColours& trackColours() { return editableTrackColours(); }
        static void setTrackColours (const TrackColours& colours)
        {
            if (editableTrackColours() == colours)
                return;
            editableTrackColours() = colours;
            changes().sendSynchronousChangeMessage();
        }
        static juce::Colour channel (int ch, bool colors = true)
        {
            return colors ? trackColours()[static_cast<size_t> (juce::jlimit (0, Constants::maxChannels - 1, ch))] : accent;
        }

    private:
        static inline BackgroundTone backdropTone { 0, 0 };
        static TrackColours& editableTrackColours()
        {
            static auto colours = defaultTrackColours();
            return colours;
        }
        static inline bool useBlueAccent = true;
        static inline int brightness = 0;
        static inline AccentColours accentColours {};
    };
    inline void paintLengthGrip (juce::Graphics& g, juce::Rectangle<float> grip, juce::Colour dots = Palette::text,
                                 float opacity = 1.0f, std::optional<juce::Colour> tint = {})
    {
        if (grip.isEmpty())
            return;

        grip = grip.withSizeKeepingCentre (juce::jmin (16.0f, grip.getWidth()), grip.getHeight());

        g.setColour (juce::Colours::black.withAlpha (0.18f * opacity));
        g.fillRoundedRectangle (grip.translated (0, 1.0f).expanded (0.5f), 4);
        const auto colourWithTint = [tint] (juce::Colour base)
        {
            return tint ? juce::Colour::fromHSL (tint->getHue(), 0.45f * tint->getSaturationHSL(), base.getLightness(), 1.0f) : base;
        };
        const auto shade = [&colourWithTint] (juce::uint32 argb)
        {
            return Palette::shadeBackground (colourWithTint (juce::Colour (argb)));
        };
        juce::ColourGradient finish (shade (0xff293034), grip.getTopLeft(), shade (0xff192024), grip.getTopRight(), false);
        finish.addColour (0.18, shade (0xff111719));
        finish.addColour (0.48, shade (0xff050708));
        finish.addColour (0.82, shade (0xff0a0e10));
        finish.multiplyOpacity (opacity);
        g.setGradientFill (finish);
        g.fillRoundedRectangle (grip, 4);
        g.setColour (colourWithTint (Palette::border).withAlpha (0.55f * opacity));
        g.drawRoundedRectangle (grip.reduced (0.5f), 3.5f, 1);
        g.setColour (Palette::text.withAlpha (0.16f * opacity));
        g.drawHorizontalLine (juce::roundToInt (grip.getY() + 1.5f), grip.getX() + 4, grip.getRight() - 4);

        const auto centre = grip.getCentre();
        const float spacing = juce::jmin (6.0f, grip.getHeight() / 5.0f);
        g.setColour (dots.withMultipliedAlpha (opacity));
        for (int dot = -2; dot <= 2; ++dot)
            g.fillEllipse (centre.x - 1.2f, centre.y + static_cast<float> (dot) * spacing - 1.2f, 2.4f, 2.4f);
    }
    inline constexpr float labelFontSize = 16.0f;
    inline constexpr float swingEyeArtworkHeight = 48.0f;

    inline juce::Font font (float height, bool bold = false)
    {
        static auto regular = juce::Typeface::createSystemTypefaceFor (BinaryData::GantariRegular_ttf, BinaryData::GantariRegular_ttfSize);
        static auto heavy = juce::Typeface::createSystemTypefaceFor (BinaryData::GantariSemibold_ttf, BinaryData::GantariSemibold_ttfSize);
        auto f = juce::Font (juce::FontOptions (bold ? heavy : regular).withHeight (height * 1.18f));
        return f;
    }
    inline constexpr int phoneDropdownInsetReduction = 7;
    inline int dropdownWidth (const juce::String& label, float fontSize = 13.0f)
    {
        return juce::jmax (juce::GlyphArrangement::getStringWidthInt (font (fontSize), label),
                          juce::GlyphArrangement::getStringWidthInt (font (fontSize, true), label)) + 40;
    }
    // Gantari has proportional figures and no tabular feature. Give digits a
    // fixed advance while leaving signs, decimal separators and units intact.
    inline float arrangeValue (juce::GlyphArrangement& glyphs, juce::Font type, const juce::String& value)
    {
        const float slot = type.getHeight() * 0.56f;
        // Decimal punctuation otherwise inherits pair kerning from its neighbouring digit.
        type.setFeatureSetting ({ "kern", juce::FontFeatureSetting::featureDisabled });
        glyphs.addLineOfText (type, value, 0, 0);
        float width = 0;
        for (int i = 0; i < glyphs.getNumGlyphs(); ++i)
        {
            auto& glyph = glyphs.getGlyph (i);
            const float advance = glyph.getBounds().getWidth();
            const float cell = juce::CharacterFunctions::isDigit (glyph.getCharacter()) ? slot : advance;
            glyph.moveBy (width + (cell - advance) * 0.5f - glyph.getLeft(), 0);
            width += cell;
        }
        return width;
    }

    inline void drawReadout (juce::Graphics& g, const juce::String& value, juce::Rectangle<float> bounds,
                             juce::Justification align = juce::Justification::centred, bool forceFit = false)
    {
        if (bounds.isEmpty() || value.isEmpty()) return;
        if (!forceFit && (value.length() > 24 || !value.containsAnyOf ("0123456789")))
            return g.drawText (value, bounds, align, true);
        const auto type = g.getCurrentFont();
        juce::GlyphArrangement glyphs;
        const float width = arrangeValue (glyphs, type, value);
        if (width <= 0) return;
        const auto scale = std::min (1.0f, bounds.getWidth() / width);
        if (!forceFit && scale < 0.75f && !value.containsOnly ("0123456789.,%+-/ "))
            return g.drawText (value, bounds, align, true);
        const auto box = align.appliedToRectangle (juce::Rectangle<float> (width * scale, type.getHeight()), bounds);
        glyphs.draw (g, juce::AffineTransform::scale (scale, 1.0f).translated (box.getX(), box.getY() + type.getAscent()));
    }

    inline void text (juce::Graphics& g, const juce::String& value, juce::Rectangle<float> bounds, float size = 12.0f, juce::Colour colour = Palette::text, bool bold = false, juce::Justification align = juce::Justification::centred)
    {
        g.setColour (colour);
        g.setFont (font (size, bold));
        drawReadout (g, value, bounds, align);
    }
    inline void drawButtonLabel (juce::Graphics& g, const juce::String& label, juce::Rectangle<float> bounds, float size, juce::Colour ink)
    {
        auto type = font (size, true);
        if (label.length() > 1 && label.containsOnly ("ABCDEFGHIJKLMNOPQRSTUVWXYZ "))
        {
            const auto tracked = type.withExtraKerningFactor (0.05f);
            if (juce::GlyphArrangement::getStringWidth (tracked, label) <= bounds.getWidth())
                type = tracked;
        }
        g.setColour (ink);
        g.setFont (type);
        drawReadout (g, label, bounds);
    }
    inline void drawCcNumber (juce::Graphics& g, const juce::String& number, juce::Rectangle<float> bounds,
                              juce::Colour labelInk, juce::Colour numberInk)
    {
        auto labels = bounds.withSizeKeepingCentre (bounds.getWidth(), juce::jmin (28.0f, bounds.getHeight()));
        const auto title = labels.removeFromTop (labels.getHeight() * 0.40f);
        text (g, "CC", title, 9.5f, labelInk, true);
        text (g, number, labels, 14.0f, numberInk, true);
    }
    inline void drawGridHeaderValue (juce::Graphics& g, const juce::Component& control, const juce::String& value,
                                     juce::Rectangle<float> bounds, float size, juce::Colour ink, bool centred)
    {
        const auto type = font (size, true);
        juce::GlyphArrangement glyphs;
        const auto width = arrangeValue (glyphs, type, value);
        const float scale = std::min (1.0f, bounds.getWidth() / std::max (1.0f, width));
        const float x = centred ? bounds.getCentreX() - width * scale * 0.5f : bounds.getX();
        const float baseline = bounds.getCentreY() + (type.getAscent() - type.getDescent()) * 0.5f;
        // Snap both labels to the same pixel grid even when the editor is scaled.
        const auto origin = control.getPosition().toFloat();
        const float pixelScale = g.getInternalContext().getPhysicalPixelScaleFactor();
        const auto pixelPosition = (origin + juce::Point<float> (x, baseline)) * pixelScale;
        const auto offset = pixelPosition.roundToInt().toFloat() / pixelScale - origin;
        g.setColour (ink);
        glyphs.draw (g, juce::AffineTransform::scale (scale, 1.0f).translated (offset));
    }
    inline void drawShortcutHint (juce::Graphics& g, const juce::String& hint, juce::Rectangle<float> bounds,
                                  int controlHeight, juce::Justification alignment, float opacity = 1.0f)
    {
        text (g, hint, bounds, controlHeight >= 60 ? 10.0f : 8.0f,
              Palette::text.withAlpha (0.62f * opacity), false, alignment);
    }

    template <typename Tone>
    juce::ColourGradient surfaceGradient (juce::Rectangle<float> bounds, const Palette::SurfaceColours& colours, bool hover, Tone&& tone)
    {
        const auto top = colours.raised.interpolatedWith (colours.surface, 0.4f);
        const auto bottom = colours.app.interpolatedWith (colours.surface, 0.3f);
        return { tone (hover ? top.brighter (0.08f) : top), bounds.getTopLeft(), tone (bottom), bounds.getBottomLeft(), false };
    }

    inline juce::Path popupPanelOutline (juce::Rectangle<float> body, float radius, juce::Rectangle<float> anchorBounds = {})
    {
        const auto target = anchorBounds.getCentre();
        const std::array distances { body.getY() - target.y, target.x - body.getRight(),
                                     target.y - body.getBottom(), body.getX() - target.x };
        const auto nearestEdge = std::ranges::max_element (distances);
        juce::Path outline;
        if (anchorBounds.isEmpty() || *nearestEdge <= 0.0f)
        {
            outline.addRoundedRectangle (body, radius);
            return outline;
        }

        const auto pointerEdge = static_cast<size_t> (nearestEdge - distances.begin());
        const std::array corners { body.getTopLeft(), body.getTopRight(), body.getBottomRight(), body.getBottomLeft() };
        constexpr float pointerHalfWidth = 8.0f, pointerHeight = 6.0f;
        radius = juce::jmin (radius, 0.5f * juce::jmin (body.getWidth(), body.getHeight()));
        outline.startNewSubPath (corners[0].translated (radius, 0.0f));
        for (size_t i = 0; i < corners.size(); ++i)
        {
            const auto end = (i + 1) % corners.size();
            const juce::Line<float> edge (corners[i], corners[end]);
            const float length = edge.getLength();
            const float clearance = radius + pointerHalfWidth;
            if (i == pointerEdge && length > 2.0f * clearance)
            {
                const float position = juce::jlimit (clearance, length - clearance, length * edge.findNearestProportionalPositionTo (target));
                outline.lineTo (edge.getPointAlongLine (position - pointerHalfWidth));
                outline.lineTo (edge.getPointAlongLine (position, -pointerHeight));
                outline.lineTo (edge.getPointAlongLine (position + pointerHalfWidth));
            }
            outline.lineTo (edge.getPointAlongLine (length - radius));
            const juce::Line<float> next (corners[end], corners[(end + 1) % corners.size()]);
            outline.quadraticTo (corners[end], next.getPointAlongLine (radius));
        }
        outline.closeSubPath();
        return outline;
    }

    inline juce::Colour popupAccent (const juce::Component* anchor)
    {
        return anchor != nullptr && anchor->isColourSpecified (juce::PopupMenu::highlightedTextColourId)
            ? anchor->findColour (juce::PopupMenu::highlightedTextColourId) : Palette::accent;
    }

    inline void paintPopupPanel (juce::Graphics& g, const juce::Path& outline, juce::Colour accent, melatonin::DropShadow& glow,
                                 float accentTint = 0.08f)
    {
        glow.setColor (accent.brighter (0.2f).withAlpha (0.82f * 0.8f));
        glow.render (g, outline);
        g.setGradientFill (surfaceGradient (outline.getBounds(), Palette::backgrounds, false, [accent, accentTint] (juce::Colour colour)
        {
            return colour.interpolatedWith (accent, accentTint);
        }));
        g.fillPath (outline);
        g.setColour (accent.interpolatedWith (Palette::text, 0.22f));
        g.strokePath (outline, juce::PathStrokeType (1.5f));
    }

    /** tone maps every colour drawn, e.g. to fade the surface toward a known backdrop. */
    template <typename Tone>
    void surface (juce::Graphics& g, juce::Rectangle<float> r, bool active, bool hover, Tone&& tone, float radius = 5.0f,
                  const Palette::SurfaceColours& colours = Palette::backgrounds)
    {
        g.setGradientFill (surfaceGradient (r, colours, hover, tone));
        g.fillRoundedRectangle (r, radius);
        g.setColour (tone (active ? Palette::accent : colours.border.withAlpha (0.42f)));
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
        g.setColour (tone (Palette::text.withAlpha (0.025f)));
        g.drawLine (r.getX() + radius, r.getY() + 1, r.getRight() - radius, r.getY() + 1);
    }
    inline void surface (juce::Graphics& g, juce::Rectangle<float> r, bool active = false, bool hover = false)
    {
        surface (g, r, active, hover, [] (juce::Colour colour) { return colour; });
    }
    inline void controlSurface (juce::Graphics& g, juce::Rectangle<float> r, bool active = false, bool hover = false, float opacity = 1.0f)
    {
        surface (g, r, active, hover, [opacity] (juce::Colour colour) { return colour.withMultipliedAlpha (opacity); }, 5.0f, Palette::controls);
    }
    inline juce::Colour gridBackdropColour()
    {
        return Palette::shell.interpolatedWith (Palette::app, 0.28f);
    }
    inline void paintGridSlot (juce::Graphics& g, juce::Rectangle<float> bounds, juce::Colour backdrop, bool beatStart, float radius = 5.0f)
    {
        const auto base = backdrop.interpolatedWith (Palette::app, 0.30f);
        g.setColour (beatStart ? base.darker (0.65f) : base);
        g.fillRoundedRectangle (bounds, radius);
        g.setColour (juce::Colours::white.withAlpha (0.055f));
        g.drawRoundedRectangle (bounds.reduced (0.5f), radius, 1.0f);
    }
    inline void paintGridHitFill (juce::Graphics& g, juce::Rectangle<float> bounds, juce::Colour colour, int velocity, float radius = 5.0f)
    {
        const auto light = colour.brighter (0.28f);
        const auto bottom = colour.brighter (0.08f);
        juce::ColourGradient fill (light, bounds.getTopLeft(), bottom, bounds.getBottomLeft(), false);
        if (velocity < 127)
        {
            // The unlit share of the cell becomes a hard-edged band above the velocity fill.
            const auto dark = colour.interpolatedWith (Palette::app, 0.32f);
            const double shade = 1.0 - velocity / 127.0;
            const double edge = juce::jmin (1.0, shade + 0.5 / juce::jmax (1.0, static_cast<double> (bounds.getHeight())));
            fill.clearColours();
            fill.addColour (0.0, dark);
            fill.addColour (shade, dark);
            fill.addColour (edge, light.interpolatedWith (bottom, static_cast<float> (edge)));
            fill.addColour (1.0, bottom);
        }
        g.setGradientFill (fill);
        g.fillRoundedRectangle (bounds, radius);
    }
    inline void paintGridHitEdge (juce::Graphics& g, juce::Rectangle<float> bounds, juce::Colour colour, float radius = 5.0f)
    {
        const auto light = colour.interpolatedWith (Palette::text, 0.34f);
        g.setGradientFill ({ light.withAlpha (0.74f), bounds.getTopLeft(),
                             light.withAlpha (0.32f), bounds.getBottomLeft(), false });
        g.drawRoundedRectangle (bounds.reduced (0.75f), radius, 1.5f);
    }
    inline juce::Colour footerInk (bool active, bool enabled)
    {
        return (active ? Palette::accent : Palette::text).withMultipliedAlpha (enabled ? 1.0f : 0.4f);
    }
    inline constexpr float footerArtworkScale = 0.85f;
    inline constexpr int footerArtworkInset = 5;

    // Keep the full hit area while matching the visible height of the phone navigation.
    inline juce::Rectangle<float> buttonArtworkBounds (const juce::Button& button)
    {
        const auto bounds = button.getLocalBounds().toFloat();
        if (button.getProperties().contains ("menuGlyphCentreX"))
        {
            // Keep the wide drag target, with the highlight centred under the menu.
            const auto centre = static_cast<float> (button.getProperties()["menuGlyphCentreX"]);
            return bounds.withLeft (2.0f * centre - bounds.getRight());
        }
        const auto height = static_cast<float> (button.getProperties()["toolbarArtworkHeight"]);
        if (height <= 0 || height >= bounds.getHeight()) return bounds;
        auto face = bounds.withSizeKeepingCentre (bounds.getWidth(), height);
        const float inset = std::min (4.0f, (bounds.getHeight() - height) * 0.5f);
        if (button.getProperties().contains ("historySegment"))
            return static_cast<int> (button.getProperties()["historySegment"]) == 0
                       ? face.withTrimmedLeft (inset) : face.withTrimmedRight (inset);
        return face.reduced (inset, 0);
    }

    inline juce::Rectangle<float> patternButtonFace (const juce::Button& button)
    {
        return button.getLocalBounds().toFloat().reduced (0.5f);
    }
    inline float projectActionLabelSize (int height) { return (height >= 60 ? 18.0f : 16.0f) * footerArtworkScale; }
    inline juce::Rectangle<float> footerArtworkBounds (juce::Rectangle<float> bounds)
    {
        return bounds.reduced (static_cast<float> (footerArtworkInset));
    }
    inline juce::Rectangle<float> trackControlFace (juce::Rectangle<float> bounds)
    {
        const float room = juce::jmin (bounds.getWidth(), bounds.getHeight());
        const float side = juce::jlimit (0.0f, 42.0f, room - 2.0f);
        return bounds.withSizeKeepingCentre (side, side);
    }
    inline void footerSurface (juce::Graphics& g, juce::Rectangle<float> bounds, bool active, bool hover, bool down, bool enabled)
    {
        const float alpha = enabled ? 1.0f : 0.4f;
        const auto base = hover && enabled ? Palette::controls.raised : Palette::controls.surface;
        g.setColour (base.interpolatedWith (Palette::accent, active ? (down ? 0.18f : 0.08f) : down ? 0.06f : 0.0f).withAlpha (alpha));
        g.fillRoundedRectangle (bounds, 5);
        const auto border = active ? Palette::accent.withAlpha (0.65f) : hover && enabled ? Palette::muted.withAlpha (0.85f) : Palette::controls.border.withAlpha (0.7f);
        g.setColour (border.withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (bounds, 5, 1);
    }

    inline void paintPatternCopyOutline (juce::Graphics& g, juce::Rectangle<float> bounds)
    {
        bounds.reduce (1.5f, 1.5f);
        g.setColour (Palette::accent.withAlpha (0.28f));
        g.drawRoundedRectangle (bounds, 4, 4);
        g.setColour (Palette::accent.brighter (0.18f));
        g.drawRoundedRectangle (bounds, 4, 1.5f);
    }

    inline juce::Path historyGlyph (bool redo)
    {
        juce::Path path;
        path.startNewSubPath (6, 7);
        path.cubicTo (9, 3, 15, 3, 18, 7);
        path.cubicTo (22, 12, 18, 20, 12, 20);
        path.cubicTo (9, 20, 7, 19, 5.5f, 17);
        path.startNewSubPath (6, 2.5f);
        path.lineTo (6, 7);
        path.lineTo (10.5f, 7);
        const auto centre = path.getBounds().getCentre();
        path.applyTransform (juce::AffineTransform::translation (12 - centre.x, 12 - centre.y));
        if (redo)
            path.applyTransform (juce::AffineTransform::scale (-1, 1).translated (24, 0));
        return path;
    }

    inline juce::Path gearGlyph()
    {
        juce::Path shape;
        const juce::Point<float> centre { 12, 12 };
        constexpr float pitch = juce::MathConstants<float>::twoPi / 8.0f;
        for (int tooth = 0; tooth < 8; ++tooth)
        {
            const float angle = static_cast<float> (tooth) * pitch;
            const auto point = centre.getPointOnCircumference (7.5f, angle - 0.27f);
            if (tooth == 0)
                shape.startNewSubPath (point);
            else
                shape.lineTo (point);
            shape.lineTo (centre.getPointOnCircumference (10.0f, angle - 0.16f));
            shape.lineTo (centre.getPointOnCircumference (10.0f, angle + 0.16f));
            shape.lineTo (centre.getPointOnCircumference (7.5f, angle + 0.27f));
        }
        shape.closeSubPath();
        shape.addEllipse (8.5f, 8.5f, 7, 7);
        return shape;
    }

    inline constexpr float metronomeArtworkScale = 0.85f;

    namespace phoneMenu
    {
        enum Icon { none, folder, grid, timing, dice, gear, info, add, save, saveAs, previous, next,
                    trash, clock, lock, eye, palette, values, tracks, keyboard, metronome, midi, xy, twoNotes };

        inline void drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> bounds, juce::Colour ink)
        {
            juce::Path p;
            const auto line = [&p] (std::initializer_list<juce::Point<float>> points)
            {
                p.startNewSubPath (*points.begin());
                for (auto point = points.begin() + 1; point != points.end(); ++point)
                    p.lineTo (*point);
            };
            const auto dot = [&p] (float x, float y) { p.addEllipse (x - 0.6f, y - 0.6f, 1.2f, 1.2f); };

            switch (icon)
            {
                case folder: line ({ { 3, 19 }, { 3, 5 }, { 9, 5 }, { 12, 8 }, { 21, 8 }, { 21, 19 }, { 3, 19 } }); break;
                case grid:
                    for (float y : { 4.0f, 14.0f })
                        for (float x : { 4.0f, 14.0f })
                            p.addRoundedRectangle (x, y, 6, 6, 1);
                    break;
                case timing:
                case twoNotes:
                {
                    g.setColour (ink);
                    const bool pair = icon == twoNotes;
                    const float headWidth = pair ? 6.2f : 4.6f;
                    const float stemOffset = pair ? 2.15f : 1.65f;
                    const auto notes = pair ? std::initializer_list<float> { 7.75f, 16.25f }
                                            : std::initializer_list<float> { 4.0f, 14.0f, 20.0f };
                    for (float x : notes)
                    {
                        g.fillEllipse (bounds.getX() + (x - headWidth * 0.5f) * bounds.getWidth() / 24.0f,
                                       bounds.getY() + 14.5f * bounds.getHeight() / 24.0f,
                                       headWidth * bounds.getWidth() / 24.0f, 3.5f * bounds.getHeight() / 24.0f);
                        line ({ { x + stemOffset, 16 }, { x + stemOffset, 6 } });
                    }
                    break;
                }
                case dice: p.addRoundedRectangle (4, 4, 16, 16, 3); dot (8, 16); dot (12, 12); dot (16, 8); break;
                case gear: p = gearGlyph(); break;
                case info: p.addEllipse (3, 3, 18, 18); dot (12, 8); line ({ { 12, 12 }, { 12, 16 } }); break;
                case add: line ({ { 5, 12 }, { 19, 12 } }); line ({ { 12, 5 }, { 12, 19 } }); break;
                case save:
                case saveAs:
                    line ({ { 4, 4 }, { 17, 4 }, { 20, 7 }, { 20, 20 }, { 4, 20 }, { 4, 4 } });
                    line ({ { 8, 4 }, { 8, 9 }, { 15, 9 }, { 15, 4 } });
                    line ({ { 8, 20 }, { 8, 14 }, { 16, 14 }, { 16, 20 } });
                    if (icon == saveAs)
                        line ({ { 2, 8 }, { 2, 22 }, { 16, 22 } });
                    break;
                case previous: line ({ { 15, 5 }, { 8, 12 }, { 15, 19 } }); break;
                case next: line ({ { 9, 5 }, { 16, 12 }, { 9, 19 } }); break;
                case trash:
                    line ({ { 4, 7 }, { 20, 7 } }); line ({ { 9, 7 }, { 9, 4 }, { 15, 4 }, { 15, 7 } });
                    line ({ { 6, 7 }, { 7, 20 }, { 17, 20 }, { 18, 7 } });
                    line ({ { 10, 10 }, { 10, 17 } }); line ({ { 14, 10 }, { 14, 17 } }); break;
                case clock: p.addEllipse (3, 3, 18, 18); line ({ { 12, 7 }, { 12, 12 }, { 16, 14 } }); break;
                case lock:
                    p.addRoundedRectangle (5, 10, 14, 10, 2);
                    p.startNewSubPath (8, 10); p.lineTo (8, 7); p.cubicTo (8, 2, 16, 2, 16, 7); p.lineTo (16, 10);
                    dot (12, 15); break;
                case eye:
                    p.startNewSubPath (2, 12); p.quadraticTo (12, 0, 22, 12); p.quadraticTo (12, 24, 2, 12);
                    p.addEllipse (9, 9, 6, 6); break;
                case palette:
                    p.addEllipse (3, 3, 18, 18); dot (8, 9); dot (14, 7); dot (17, 12); dot (9, 16); break;
                case values:
                    line ({ { 5, 19 }, { 5, 14 } }); line ({ { 10, 19 }, { 10, 10 } });
                    line ({ { 15, 19 }, { 15, 12 } }); line ({ { 20, 19 }, { 20, 5 } }); break;
                case tracks:
                    line ({ { 3, 6 }, { 11, 6 } }); line ({ { 3, 12 }, { 11, 12 } }); line ({ { 3, 18 }, { 11, 18 } });
                    line ({ { 14, 15 }, { 17, 18 }, { 20, 15 } }); line ({ { 17, 6 }, { 17, 18 } }); break;
                case keyboard:
                    p.addRoundedRectangle (2, 5, 20, 14, 2);
                    for (float x : { 6.0f, 10.0f, 14.0f, 18.0f })
                        dot (x, 9);
                    line ({ { 7, 14 }, { 17, 14 } }); break;
                case metronome:
                    bounds = bounds.withSizeKeepingCentre (bounds.getWidth() * metronomeArtworkScale, bounds.getHeight() * metronomeArtworkScale);
                    line ({ { 3, 20 }, { 8, 4 }, { 15, 4 }, { 21, 20 }, { 3, 20 } });
                    line ({ { 11, 16 }, { 20, 5 } }); dot (18, 8); break;
                case midi:
                    p.addEllipse (3, 3, 18, 18); dot (6.5f, 11); dot (9, 7.5f); dot (12, 7); dot (15, 7.5f); dot (17.5f, 11);
                    line ({ { 10, 17 }, { 14, 17 } }); break;
                case xy:
                    p.addRoundedRectangle (3, 3, 18, 18, 2);
                    line ({ { 8, 6 }, { 8, 16 }, { 18, 16 } });
                    p.addEllipse (12.5f, 7.5f, 4, 4);
                    break;
                case none: return;
            }
            g.setColour (ink);
            g.strokePath (p, juce::PathStrokeType (1.65f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                          juce::AffineTransform::scale (bounds.getWidth() / 24.0f, bounds.getHeight() / 24.0f).translated (bounds.getX(), bounds.getY()));
        }

        inline void card (juce::Graphics& g, juce::Rectangle<float> bounds, const juce::String& title = {})
        {
            g.setColour (Palette::shell);
            g.fillRoundedRectangle (bounds, 8);
            g.setColour (Palette::border.withAlpha (0.52f));
            g.drawRoundedRectangle (bounds.reduced (0.5f), 8, 1);
            if (title.isNotEmpty())
                text (g, title, bounds.reduced (14, 0).withTrimmedTop (9).withHeight (26),
                      15, Palette::text, true, juce::Justification::centredLeft);
        }
    }

    inline void paintJamIcon (juce::Graphics& g, juce::Rectangle<float> bounds, float size, juce::Colour ink)
    {
        const juce::Graphics::ScopedSaveState saved (g);
        const auto centre = bounds.getCentre();
        g.addTransform (juce::AffineTransform::scale (size / 24.0f).translated (centre.x - size * 0.5f, centre.y - size * 0.5f));
        g.setColour (ink);
        // Cut the spindle holes out of the reels so the button surface shows through.
        juce::Path reels;
        reels.setUsingNonZeroWinding (false);
        for (float x : { 6.25f, 17.75f })
        {
            reels.addEllipse (x - 5, 3, 10, 10);
            for (float angle : { 0.0f, 2.0943951f, -2.0943951f })
            {
                const auto hole = juce::Point<float> (x, 8).getPointOnCircumference (2.55f, angle);
                reels.addEllipse (hole.x - 1.23f, hole.y - 1.23f, 2.46f, 2.46f);
            }
        }
        g.drawLine (6.25f, 8, 17.75f, 8, 1.5f);
        g.fillPath (reels);
        juce::Path tape;
        tape.startNewSubPath (2.2f, 11);
        tape.lineTo (5.5f, 17.7f);
        tape.quadraticTo (6, 19, 7.5f, 19);
        tape.lineTo (16.5f, 19);
        tape.quadraticTo (18, 19, 18.5f, 17.7f);
        tape.lineTo (21.8f, 11);
        g.strokePath (tape, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.fillRoundedRectangle (9, 14.5f, 6, 2.5f, 0.7f);
    }

    inline constexpr float popupMenuGlowInset = 10.5f;

    inline void drawDragArrow (juce::Graphics& g, float x, float y, bool pressed)
    {
        constexpr float halfHeight = 5.0f, head = 2.5f;
        juce::Path arrow;
        arrow.startNewSubPath (x, y - halfHeight);
        arrow.lineTo (x, y + halfHeight);
        for (const float direction : { -1.0f, 1.0f })
        {
            const float tip = y + halfHeight * direction;
            arrow.startNewSubPath (x - head, tip - head * direction);
            arrow.lineTo (x, tip);
            arrow.lineTo (x + head, tip - head * direction);
        }
        g.setColour ((pressed ? Palette::text : Palette::muted).withMultipliedAlpha (0.5f));
        g.strokePath (arrow, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    inline void drawNavigationGlyph (juce::Graphics& g, const juce::String& icon, juce::Colour ink, float stroke)
    {

        juce::Path path;
        if (icon == "pads")
        {
            for (int y = 0; y < 2; ++y)
                for (int x = 0; x < 2; ++x)
                    g.fillRoundedRectangle (3.0f + 10.0f * static_cast<float> (x), 3.0f + 10.0f * static_cast<float> (y), 8.0f, 8.0f, 2.0f);
        }
        else if (icon == "song")
        {
            g.fillRoundedRectangle (2, 3, 12, 5, 1);
            g.fillRoundedRectangle (16, 3, 6, 5, 1);
            g.fillRoundedRectangle (2, 10, 7, 5, 1);
            g.fillRoundedRectangle (11, 10, 11, 5, 1);
            g.fillRoundedRectangle (2, 17, 16, 5, 1);
        }
        else if (icon == "mainGrid")
        {
            constexpr std::array<int, 4> hits { 5, 2, 8, 5 };
            for (int row = 0; row < 4; ++row)
                for (int column = 0; column < 4; ++column)
                {
                    const bool hit = (hits[static_cast<size_t> (row)] & (1 << column)) != 0;
                    g.setColour (ink.withMultipliedAlpha (hit ? 1.0f : 0.42f));
                    g.fillRoundedRectangle (1 + 5.75f * static_cast<float> (column), 1 + 5.75f * static_cast<float> (row), 4.75f, 4.75f, 0.9f);
                }
        }
        else if (icon == "modules")
        {
            for (const float y : { 6.75f, 17.25f })
            {
                path.addRoundedRectangle (1.5f, y - 3.5f, 21.0f, 7.0f, 1.6f);
                g.fillRoundedRectangle (4.0f, y - 0.9f, 4.5f, 1.8f, 0.65f);
                for (const float x : { 12.0f, 15.75f, 19.5f })
                    g.fillEllipse (x - 1.1f, y - 1.1f, 2.2f, 2.2f);
            }
        }
        if (!path.isEmpty())
            g.strokePath (path, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    class LookAndFeel final : public juce::LookAndFeel_V4
    {
        static constexpr int popupBorderSize = 14;
        static constexpr int popupContentInset = popupBorderSize + popupMenuItemPadding;
        static constexpr float popupHeaderFontSize = 13.0f;
        melatonin::DropShadow popupGlow { juce::Colours::transparentBlack, 10, {}, 1 };
        melatonin::DropShadow popupButtonGlow { juce::Colours::transparentBlack, 5, {}, 1 };

        void paintMenuBackground (juce::Graphics& g, int width, int height, juce::Colour accent, juce::Rectangle<float> anchorBounds = {})
        {
            const auto bounds = juce::Rectangle<float> (static_cast<float> (width), static_cast<float> (height)).reduced (popupMenuGlowInset);
            paintPopupPanel (g, popupPanelOutline (bounds, 7.0f, anchorBounds), accent, popupGlow);
        }

        static bool isFooterMenu (const juce::PopupMenu::Options& options)
        {
            const auto* anchor = options.getTopLevelTargetComponent();
            return anchor != nullptr && static_cast<bool> (anchor->getProperties()["footerControl"]);
        }

        static bool usesMutedMenuHeader (const juce::PopupMenu::Options& options)
        {
            const auto* anchor = options.getTopLevelTargetComponent();
            return isFooterMenu (options) || (anchor != nullptr && anchor->getProperties().contains ("mutedMenuHeader"));
        }

        static juce::Font extraBoldFont (float height)
        {
            static const auto typeface = juce::Typeface::createSystemTypefaceFor (BinaryData::GantariExtrabold_ttf, BinaryData::GantariExtrabold_ttfSize);
            return juce::Font (juce::FontOptions (typeface).withHeight (height));
        }

        static juce::Font patternCellFont (int height)
        {
            return extraBoldFont (height >= 60 ? 23.0f : 15.0f * 1.18f);
        }

        static float tempoDigitWidth (const juce::Font& valueFont)
        {
            float digitWidth = 0;
            for (const auto digit : juce::String ("0123456789"))
                digitWidth = juce::jmax (digitWidth, juce::GlyphArrangement::getStringWidth (valueFont, juce::String::charToString (digit)));
            return digitWidth;
        }

    public:
        LookAndFeel() { refreshPalette(); }
        juce::MouseCursor getMouseCursorFor (juce::Component& component) override
        {
            using Cursor = juce::MouseCursor;
            if (!component.isEnabled())
                return Cursor::NormalCursor;

            const auto cursor = juce::LookAndFeel_V4::getMouseCursorFor (component);
            if (cursor != Cursor::NormalCursor && cursor != Cursor::ParentCursor)
                return cursor;

            if (dynamic_cast<juce::Button*> (&component) != nullptr || dynamic_cast<juce::ComboBox*> (&component) != nullptr)
                return Cursor::PointingHandCursor;

            if (const auto* slider = dynamic_cast<juce::Slider*> (&component))
                return slider->isHorizontal() ? Cursor::LeftRightResizeCursor : Cursor::UpDownResizeCursor;

            return cursor;
        }
        void refreshPalette()
        {
            setColour (juce::TextEditor::textColourId, Palette::text);
            setColour (juce::PopupMenu::textColourId, Palette::text);
            setColour (juce::TextEditor::backgroundColourId, Palette::controls.app);
            setColour (juce::TextEditor::outlineColourId, Palette::controls.border);
            setColour (juce::TextEditor::focusedOutlineColourId, Palette::accent);
            setColour (juce::TextEditor::highlightColourId, Palette::accent.withAlpha (0.3f));
            setColour (juce::PopupMenu::backgroundColourId, Palette::shell);
            setColour (juce::PopupMenu::highlightedBackgroundColourId, Palette::controls.raised);
            setColour (juce::PopupMenu::highlightedTextColourId, Palette::accent);
        }
        void fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor& editor) override
        {
            if (!editor.getProperties().contains ("projectMetadata"))
            {
                juce::LookAndFeel_V4::fillTextEditorBackground (g, width, height, editor);
                return;
            }
            g.setColour (Palette::controls.app);
            g.fillRoundedRectangle (editor.getLocalBounds().toFloat().reduced (1.0f), 4.0f);
        }
        void drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& editor) override
        {
            if (!editor.getProperties().contains ("projectMetadata"))
            {
                juce::LookAndFeel_V4::drawTextEditorOutline (g, width, height, editor);
                return;
            }
            g.setColour (editor.hasKeyboardFocus (true) ? Palette::accent : Palette::controls.border);
            g.drawRoundedRectangle (editor.getLocalBounds().toFloat().reduced (1.0f), 4.0f, 1.0f);
        }
        juce::Label* createSliderTextBox (juce::Slider& slider) override
        {
            auto* label = juce::LookAndFeel_V4::createSliderTextBox (slider);
            if (slider.getProperties().contains ("trackCountStepper"))
            {
                label->getProperties().set ("trackCountStepper", true);
                label->setInterceptsMouseClicks (false, false);
            }
            if (static_cast<bool> (slider.getProperties()["wideTempoFader"]))
            {
                label->setFont (font (28.0f, true));
                label->setBorderSize (juce::BorderSize<int> (4));
                label->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
                label->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
                label->setColour (juce::TextEditor::textColourId, Palette::text);
                label->setColour (juce::TextEditor::backgroundColourId, Palette::controls.app);
                label->setColour (juce::TextEditor::outlineColourId, Palette::controls.border);
                label->setColour (juce::TextEditor::highlightColourId, Palette::accent.withAlpha (0.30f));
            }
            return label;
        }
        juce::Button* createSliderButton (juce::Slider& slider, bool increment) override
        {
            auto* button = juce::LookAndFeel_V4::createSliderButton (slider, increment);
            button->getProperties().set ("stepper", increment ? 1 : -1);
            return button;
        }
        void drawLabel (juce::Graphics& g, juce::Label& label) override
        {
            if (label.getProperties().contains ("trackCountStepper"))
            {
                const auto bounds = label.getLocalBounds().toFloat().reduced (0.5f);
                const auto* slider = label.getParentComponent();
                const bool plain = slider != nullptr && static_cast<bool> (slider->getProperties()["phoneTrackStepper"]);
                if (!plain)
                    controlSurface (g, bounds);
                text (g, label.getText(), bounds, plain ? 14.0f : 13.0f, label.isEnabled() ? Palette::text : Palette::faint, true,
                      plain ? juce::Justification::centredLeft : juce::Justification::centred);
                return;
            }
            juce::LookAndFeel_V4::drawLabel (g, label);
        }
        void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                               float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle style, juce::Slider& slider) override
        {
            const bool generator = static_cast<bool> (slider.getProperties()["generatorFader"]);
            if (!generator && !static_cast<bool> (slider.getProperties()["wideTempoFader"]))
            {
                juce::LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
                return;
            }

            const bool enabled = !generator || slider.isEnabled();
            float centreY = static_cast<float> (y) + static_cast<float> (height) * 0.5f;
            if (generator && height <= 44)
            {
                const auto bounds = slider.getLocalBounds().toFloat();
                constexpr float captionHeight = 14.0f;
                text (g, slider.getTitle(), bounds.withHeight (captionHeight), 11.0f,
                      enabled ? Palette::muted : Palette::faint, true, juce::Justification::centredLeft);
                centreY = bounds.withTrimmedTop (captionHeight).getCentreY();
            }

            const auto track = juce::Rectangle<float> (static_cast<float> (x) - 6.0f, centreY - 5.0f, static_cast<float> (width) + 12.0f, 10.0f);
            g.setColour (Palette::controls.app);
            g.fillRoundedRectangle (track, 5.0f);
            g.setColour (Palette::controls.border);
            g.drawRoundedRectangle (track.reduced (0.5f), 5.0f, 1.0f);
            g.setColour (Palette::accent.withAlpha (enabled ? 0.78f : 0.22f));
            g.fillRoundedRectangle (track.reduced (2.0f).withRight (sliderPos), 3.0f);

            const auto thumb = juce::Rectangle<float> (16.0f, 28.0f).withCentre ({ sliderPos, centreY });
            const bool active = enabled && (slider.isMouseButtonDown() || slider.hasKeyboardFocus (false));
            g.setColour (active ? Palette::accent : Palette::controls.raised);
            g.fillRoundedRectangle (thumb, 5.0f);
            g.setColour (active ? Palette::text : Palette::muted);
            g.drawRoundedRectangle (thumb.reduced (0.5f), 5.0f, 1.0f);
            g.setColour (active ? Palette::controls.app : enabled ? Palette::text : Palette::faint);
            g.drawLine (sliderPos, centreY - 5.0f, sliderPos, centreY + 5.0f, 1.5f);
        }
        juce::Font getPopupMenuFont() override { return font (labelFontSize); }
        void preparePopupMenuWindow (juce::Component& window) override
        {
            // Rounded corners must expose the content underneath, rather than
            // the white backing JUCE paints for an opaque menu window.
            window.setOpaque (false);
        }
        static bool isDropdown (const juce::PopupMenu::Options& options)
        {
            const auto* anchor = options.getTargetComponent();
            return anchor != nullptr && static_cast<bool> (anchor->getProperties()["dropdown"]);
        }
        int getPopupMenuBorderSizeWithOptions (const juce::PopupMenu::Options& options) override { return isDropdown (options) ? 1 : popupBorderSize; }
        void drawResizableFrame (juce::Graphics& g, int width, int height, const juce::BorderSize<int>& border) override
        {
            // Embedded JUCE menus draw this extra frame around the glow padding.
            if (border != juce::BorderSize<int> (popupBorderSize))
                juce::LookAndFeel_V4::drawResizableFrame (g, width, height, border);
        }
        void getIdealPopupMenuSectionHeaderSizeWithOptions (const juce::String& label, int standardHeight, int& width, int& height,
                                                            const juce::PopupMenu::Options& options) override
        {
            if (!usesMutedMenuHeader (options))
            {
                juce::LookAndFeel_V4::getIdealPopupMenuSectionHeaderSizeWithOptions (label, standardHeight, width, height, options);
                return;
            }
            width = juce::GlyphArrangement::getStringWidthInt (font (popupHeaderFontSize, true), label) + 2 * popupContentInset;
            height = 38;
        }
        void drawPopupMenuSectionHeaderWithOptions (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& label,
                                                    const juce::PopupMenu::Options& options) override
        {
            if (!usesMutedMenuHeader (options))
            {
                juce::LookAndFeel_V4::drawPopupMenuSectionHeaderWithOptions (g, area, label, options);
                return;
            }
            // JUCE already applies the outer menu border to headers and custom items.
            text (g, label, area.toFloat().reduced (popupMenuItemPadding, 0.0f), popupHeaderFontSize, Palette::muted, true, juce::Justification::centredLeft);
        }
        void getIdealPopupMenuItemSizeWithOptions (const juce::String& label, bool separator, int standardHeight, int& width, int& height, const juce::PopupMenu::Options& options) override
        {
            width = juce::GlyphArrangement::getStringWidthInt (font (labelFontSize, !isFooterMenu (options)), label) + 2 * popupContentInset + 20;
            height = separator ? 8 : standardHeight > 0 ? standardHeight : 30;
        }
        void drawPopupMenuBackground (juce::Graphics& g, int width, int height) override
        {
            paintMenuBackground (g, width, height, Palette::accent);
        }
        void drawPopupMenuBackgroundWithOptions (juce::Graphics& g, int width, int height, const juce::PopupMenu::Options& options) override
        {
            const auto accent = popupAccent (options.getTopLevelTargetComponent());
            if (isDropdown (options))
            {
                g.fillAll (Palette::surface);
                g.setColour (accent.withAlpha (0.65f));
                g.drawRect (0, 0, width, height);
                return;
            }
            if (auto* anchor = options.getTargetComponent())
                if (const auto* popup = openAnchoredPopup (*anchor))
                {
                    paintMenuBackground (g, width, height, accent, popup->getLocalArea (anchor, anchor->getLocalBounds()).toFloat());
                    return;
                }
            paintMenuBackground (g, width, height, accent);
        }
        void drawPopupMenuItemWithOptions (juce::Graphics& g, const juce::Rectangle<int>& area, bool highlighted, const juce::PopupMenu::Item& item, const juce::PopupMenu::Options& options) override
        {
            const auto content = area.toFloat().reduced (isDropdown (options) ? 12.0f : popupContentInset, 0.0f);
            if (item.isSeparator)
            {
                g.setColour (Palette::controls.border.withMultipliedAlpha (0.8f));
                g.drawHorizontalLine (area.getCentreY(), content.getX(), content.getRight());
                return;
            }

            const auto bounds = isDropdown (options) ? area.toFloat().reduced (1, 0) : area.toFloat().reduced (popupContentInset - 8.0f, 1.0f);
            const auto accent = popupAccent (options.getTopLevelTargetComponent());
            if (highlighted && item.isEnabled)
            {
                g.setColour (Palette::controls.raised);
                g.fillRoundedRectangle (bounds, 4.0f);
            }
            else if (item.isTicked)
            {
                g.setColour (accent.withAlpha (0.08f));
                g.fillRoundedRectangle (bounds, 4.0f);
            }
            text (g, item.text, content.withTrimmedRight (20), labelFontSize,
                  !item.isEnabled ? Palette::faint : item.isTicked ? accent : Palette::text,
                  item.isTicked && !isFooterMenu (options), juce::Justification::centredLeft);
            if (item.isTicked)
            {
                const float x = content.getRight() - 9, y = content.getCentreY();
                juce::Path tick;
                tick.startNewSubPath (x, y);
                tick.lineTo (x + 3, y + 3);
                tick.lineTo (x + 9, y - 4);
                g.setColour (accent);
                g.strokePath (tick, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            else if (item.subMenu != nullptr)
            {
                const float x = content.getRight() - 3, y = content.getCentreY();
                juce::Path chevron;
                chevron.startNewSubPath (x - 3, y - 4);
                chevron.lineTo (x + 1, y);
                chevron.lineTo (x - 3, y + 4);
                g.setColour (Palette::muted);
                g.strokePath (chevron, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
        }
        juce::Font getTextButtonFont (juce::TextButton&, int height) override { return font (juce::jmin (height >= 60 ? 18.0f : 14.0f, static_cast<float> (height) * 0.45f), true); }
        static void paintToolbarButton (juce::Graphics& g, const juce::Path& outline, juce::Rectangle<float> bounds,
                                        bool highlighted, bool active, float opacity = 1.0f, juce::Colour accent = Palette::accent)
        {
            const auto top = highlighted ? Palette::controls.raised.brighter (0.12f) : Palette::controls.raised;
            g.setGradientFill (juce::ColourGradient (top.withAlpha (opacity), bounds.getTopLeft(),
                                                   Palette::controls.app.withAlpha (opacity), bounds.getBottomLeft(), false));
            g.fillPath (outline);
            if (active)
            {
                g.setColour (accent.withAlpha (0.24f * opacity));
                g.fillPath (outline);
            }
            g.setColour ((active ? accent : Palette::controls.border).withAlpha (opacity));
            g.strokePath (outline, juce::PathStrokeType (1));
        }
        static void paintToolbarSegment (juce::Graphics& g, juce::Rectangle<float> bounds, bool roundLeft, bool roundRight,
                                         bool highlighted, bool active, juce::Colour accent = Palette::accent)
        {
            juce::Path outline;
            outline.addRoundedRectangle (bounds.getX(), bounds.getY(), bounds.getWidth(), bounds.getHeight(), 7, 7,
                                         roundLeft, roundRight, roundLeft, roundRight);
            paintToolbarButton (g, outline, bounds, highlighted, active, 1.0f, accent);
        }
        void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool hover, bool down) override
        {
            hover = hover && b.isEnabled();
            down = down && b.isEnabled();
            auto r = buttonArtworkBounds (b).reduced (0.5f);
            if (static_cast<bool> (b.getProperties()["squareTrackClear"]))
                r = r.withSizeKeepingCentre (r.getWidth(), r.getWidth());
            if (openAnchoredPopup (b) != nullptr || static_cast<bool> (b.getProperties()["tempoPopupOpen"])
                || static_cast<bool> (b.getProperties()["stepPopupOpen"]))
            {
                const bool inset = static_cast<bool> (b.getProperties()["insetFooterArtwork"]) || static_cast<bool> (b.getProperties()["insetProjectArtwork"]);
                const auto face = inset ? footerArtworkBounds (r) : r.reduced (3.5f);
                const float activity = juce::jmax (static_cast<float> (b.getProperties()["midiActivity"]),
                                                   static_cast<float> (b.getProperties()["tempoPulse"]));
                juce::Path outline;
                outline.addRoundedRectangle (face, 5.0f);
                paintPopupPanel (g, outline, popupAccent (&b), popupButtonGlow, 0.08f + activity * 0.18f);
                return;
            }
            if (b.isEnabled() && static_cast<bool> (b.getProperties()["clearPrompt"]))
            {
                g.setColour (Palette::recording.withAlpha (0.18f));
                g.fillRoundedRectangle (r, 4);
                g.setColour (Palette::recording);
                g.drawRoundedRectangle (r, 4, 1);
                return;
            }
            const bool zoomButton = b.getProperties().contains ("stepper") && b.getParentComponent() != nullptr
                && static_cast<bool> (b.getParentComponent()->getProperties()["phoneTrackStepper"]);
            if (b.getProperties().contains ("phoneMenuIcon") || static_cast<bool> (b.getProperties()["phoneMenuSurface"]) || zoomButton)
            {
                const bool selected = b.getToggleState();
                const bool tab = static_cast<bool> (b.getProperties()["phoneMenuTab"]);
                const float activity = static_cast<float> (b.getProperties()["midiActivity"]);
                const auto base = hover || down ? Palette::controls.raised : Palette::controls.surface;
                g.setColour ((tab && !selected && !hover && !down ? Palette::controls.shell : base)
                                 .interpolatedWith (Palette::accent, selected ? 0.13f : activity * 0.18f)
                                 .withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.55f));
                g.fillRoundedRectangle (r, 6);
                g.setColour ((selected || down || b.hasKeyboardFocus (false) ? Palette::accent : Palette::controls.border)
                                 .withAlpha (selected ? 0.85f : 0.55f));
                g.drawRoundedRectangle (r, 6, 1);
                return;
            }
            if (b.getProperties()["icon"].toString() == "eye")
                return;
            if (static_cast<bool> (b.getProperties()["trackNumber"]))
            {
                if (b.isEnabled() && (hover || down || b.hasKeyboardFocus (false)))
                {
                    g.setColour (b.findColour (juce::TextButton::textColourOffId).withAlpha (down ? 0.24f : 0.10f));
                    g.fillRoundedRectangle (r.reduced (1.0f, r.getHeight() * 0.18f), 5);
                }
                return;
            }
            const auto icon = b.getProperties()["icon"].toString();
            if (static_cast<bool> (b.getProperties()["darkSettingsButton"]))
            {
                const auto fill = hover || down ? Palette::controls.surface : Palette::controls.shell;
                g.setColour (fill);
                g.fillRoundedRectangle (r, 4);
                g.setColour (down || b.getToggleState() ? Palette::accent : Palette::controls.border);
                g.drawRoundedRectangle (r, 4, 1);
                return;
            }
            // Capture changes state on press. Holding the button must not keep it lit after stopping.
            if (icon == "jam")
                down = false;
            if (static_cast<bool> (b.getProperties()["gridToolbarAction"]))
            {
                juce::Path outline;
                outline.addRoundedRectangle (r, 4);
                const bool toggleOpen = (icon.isEmpty() || icon == "pads" || icon == "mutes" || icon == "computer" || icon == "jam") && b.getToggleState();
                const auto tint = b.isColourSpecified (juce::TextButton::buttonOnColourId) ? b.findColour (juce::TextButton::buttonOnColourId) : Palette::accent;
                paintToolbarButton (g, outline, r, hover || down || b.hasKeyboardFocus (false), toggleOpen || down, b.isEnabled() ? 1.0f : 0.4f, tint);
                return;
            }
            const bool insetProjectArtwork = static_cast<bool> (b.getProperties()["insetProjectArtwork"]);
            if (insetProjectArtwork || static_cast<bool> (b.getProperties()["footerControl"]))
            {
                if (insetProjectArtwork || static_cast<bool> (b.getProperties()["insetFooterArtwork"]))
                    r = footerArtworkBounds (r);
                if (b.isConnectedOnLeft() || b.isConnectedOnRight() || icon == "mainGrid")
                {
                    if (b.isConnectedOnLeft()) r.setLeft (0.5f);
                    if (b.isConnectedOnRight()) r.setRight (static_cast<float> (b.getWidth()) - 0.5f);
                    paintToolbarSegment (g, r, !b.isConnectedOnLeft(), !b.isConnectedOnRight(), hover || down, b.getToggleState());
                    const auto hint = b.getProperties()["shortcutHint"].toString();
                    if (hint.isNotEmpty())
                        drawShortcutHint (g, hint, r.reduced (5, 3), b.getHeight(), juce::Justification::bottomRight);
                    return;
                }
                footerSurface (g, r, b.getToggleState(), hover || b.hasKeyboardFocus (true), down, b.isEnabled());
                const auto hint = b.getProperties()["shortcutHint"].toString();
                if (hint.isNotEmpty())
                    drawShortcutHint (g, hint, r.reduced (5, 3), b.getHeight(), juce::Justification::bottomRight);
                const auto activity = static_cast<float> (b.getProperties()["midiActivity"]);
                if (activity > 0.0f)
                {
                    g.setColour (Palette::accent.withAlpha (activity * 0.18f));
                    g.fillRoundedRectangle (r.reduced (1.0f), 4);
                }
                return;
            }
            if (b.getProperties().contains ("dropdown"))
            {
                if (static_cast<bool> (b.getProperties()["rackSelector"]))
                    r = r.reduced (1);
                if (!b.getProperties().contains ("moduleSelector") || static_cast<bool> (b.getProperties()["rackSelector"]))
                    controlSurface (g, r, down || b.getToggleState(), hover);
                if (b.getProperties().contains ("moduleSelector"))
                {
                    const auto accent = b.findColour (juce::TextButton::buttonOnColourId);
                    g.setColour (accent.withAlpha (hover || down ? 0.13f : 0.055f));
                    g.fillRoundedRectangle (r, 5);
                    g.setColour (accent.withAlpha (hover || down ? 0.56f : 0.28f));
                    g.drawRoundedRectangle (r.reduced (0.5f), 5, 1.0f);
                }
                return;
            }
            if (b.getProperties().contains ("stepper") || b.getProperties().contains ("controlButtonFontSize")
                || b.getProperties()["icon"].toString() == "menu")
            {
                controlSurface (g, r, down || b.getToggleState() || b.hasKeyboardFocus (false), hover, b.isEnabled() ? 1.0f : 0.45f);
                return;
            }
            if (b.getProperties().contains ("transport"))
            {
                controlSurface (g, r, down, b.isEnabled() && (hover || b.hasKeyboardFocus (false)));
                if (const float pulse = static_cast<float> (b.getProperties()["tempoPulse"]); pulse > 0.0f)
                {
                    g.setColour (Palette::accent.withAlpha (pulse * 0.20f));
                    g.fillRoundedRectangle (r, 5);
                }
                if (static_cast<bool> (b.getProperties()["launchPending"]))
                {
                    const auto phase = juce::Time::getMillisecondCounter() % 600u;
                    g.setColour (Palette::accent.withAlpha (phase < 300u ? 0.28f : 0.10f));
                    g.fillRoundedRectangle (r.reduced (1.0f), 5);
                }
                return;
            }
            const bool stepPage = b.getProperties().contains ("stepPage");
            if (stepPage || b.getProperties().contains ("selectMode") || b.getProperties().contains ("layerSegment") || b.getProperties().contains ("historySegment"))
            {
                const bool history = b.getProperties().contains ("historySegment");
                const bool first = history ? static_cast<int> (b.getProperties()["historySegment"]) == 0
                                           : b.getProperties().contains ("layerSegment") && static_cast<int> (b.getProperties()["layerSegment"]) == 0;
                const bool last = history ? static_cast<int> (b.getProperties()["historySegment"]) == 1
                                          : b.getProperties().contains ("selectMode");
                paintToolbarSegment (g, r, first || stepPage, last || stepPage, hover || down, b.getToggleState());
                return;
            }
            if (icon.isNotEmpty() && icon != "keyboardPrevious" && icon != "keyboardNext")
            {
                if (static_cast<bool> (b.getProperties()["outlinedIcon"]))
                {
                    const bool highlighted = b.isEnabled() && (hover || down);
                    const float alpha = b.isEnabled() ? 1.0f : 0.4f;
                    g.setGradientFill (juce::ColourGradient ((highlighted ? Palette::controls.raised.brighter (0.3f) : Palette::controls.raised).withAlpha (alpha), r.getTopLeft(),
                                                           (highlighted ? Palette::controls.surface.brighter (0.18f) : Palette::controls.app).withAlpha (alpha), r.getBottomLeft(), false));
                    g.fillRoundedRectangle (r, 4);
                    const bool activeToggle = b.getToggleState() && (icon == "pads" || icon == "mutes" || icon == "computer" || icon == "jam");
                    if (activeToggle)
                    {
                        g.setColour (Palette::accent.withAlpha (0.10f * alpha));
                        g.fillRoundedRectangle (r, 4);
                    }
                    g.setColour (((down && b.isEnabled()) || activeToggle ? Palette::accent : highlighted ? Palette::muted : Palette::controls.border).withAlpha (alpha));
                    g.drawRoundedRectangle (r, 4, 1);
                    return;
                }
                if (hover || down)
                {
                    g.setColour (Palette::controls.raised);
                    g.fillRoundedRectangle (r, 4);
                }
                return;
            }
            if (b.getToggleState() || down)
            {
                g.setColour (b.isColourSpecified (juce::TextButton::buttonOnColourId) ? b.findColour (juce::TextButton::buttonOnColourId) : Palette::accent);
                g.fillRoundedRectangle (r, 4);
            }
            else
            {
                g.setColour (hover ? Palette::controls.raised.brighter (0.13f) : Palette::controls.raised);
                g.fillRoundedRectangle (r, 4);
            }
        }
        void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down) override
        {
            if (b.getProperties().contains ("phoneMenuIcon"))
            {
                const auto icon = static_cast<phoneMenu::Icon> (static_cast<int> (b.getProperties()["phoneMenuIcon"]));
                const auto custom = b.getProperties()["phoneMenuLabel"].toString();
                const auto label = custom.isEmpty() ? b.getButtonText() : custom;
                const bool tab = static_cast<bool> (b.getProperties()["phoneMenuTab"]);
                const bool selected = b.getToggleState() || down;
                const auto ink = !b.isEnabled() ? Palette::faint : selected ? Palette::accent
                                          : icon == phoneMenu::trash ? Palette::danger : Palette::text;
                auto bounds = b.getLocalBounds().toFloat().reduced (12, 0);
                if (tab)
                    bounds = bounds.withSizeKeepingCentre (juce::GlyphArrangement::getStringWidth (font (14, true), label) + 26, bounds.getHeight());
                const auto iconBounds = bounds.removeFromLeft (18).withSizeKeepingCentre (18, 18);
                phoneMenu::drawIcon (g, icon, iconBounds, selected || !tab ? ink : Palette::muted);
                text (g, label, bounds.withTrimmedLeft (8), 14, ink, true, juce::Justification::centredLeft);
                return;
            }
            if (static_cast<bool> (b.getProperties()["trackNumber"]))
            {
                text (g, b.getButtonText(), b.getLocalBounds().toFloat(), b.getWidth() >= 40 ? 22.0f : 14.0f,
                      b.findColour (juce::TextButton::textColourOffId).withAlpha (b.isEnabled() ? 1.0f : 0.4f), true);
                return;
            }
            if (static_cast<bool> (b.getProperties()["patternNumber"]) || static_cast<bool> (b.getProperties()["patternNumberFont"]))
            {
                g.setColour (Palette::white);
                g.setFont (patternCellFont (b.getHeight()));
                g.drawText (b.getButtonText(), b.getLocalBounds().toFloat(), juce::Justification::centred, true);
                return;
            }
            if (b.getProperties().contains ("dropdown"))
            {
                const auto bounds = b.getLocalBounds().toFloat();
                const bool patternNumber = static_cast<bool> (b.getProperties()["patternBankNumber"]);
                const auto insetReduction = static_cast<float> (b.getProperties()["dropdownInsetReduction"]);
                const bool compactModule = b.getProperties().contains ("moduleSelector") && bounds.getWidth() < 90;
                const auto label = compactModule ? bounds.withTrimmedLeft (7).withTrimmedRight (22)
                                 : patternNumber ? bounds.withTrimmedLeft (4).withTrimmedRight (18)
                                                 : bounds.withTrimmedLeft (14 - insetReduction).withTrimmedRight (26 - insetReduction);
                const float defaultSize = b.getHeight() >= 60 ? 18.0f : 13.0f;
                const float fontSize = compactModule ? 14.0f : patternNumber ? 20.5f : static_cast<float> (b.getProperties().getWithDefault ("dropdownFontSize", defaultSize));
                const bool single = b.getProperties().contains ("moduleSelector") && !static_cast<bool> (b.getProperties()["rackSelector"]);
                const auto ink = !b.isEnabled() ? Palette::faint : single ? b.findColour (juce::TextButton::buttonOnColourId) : Palette::text;
                if (static_cast<bool> (b.getProperties()["gridHeaderValue"]))
                    drawGridHeaderValue (g, b, b.getButtonText(), label, fontSize, ink, false);
                else
                    text (g, b.getButtonText(), label, fontSize, ink, true, patternNumber ? juce::Justification::centred : juce::Justification::centredLeft);
                const float x = bounds.getRight() - 14 + insetReduction, y = bounds.getCentreY();
                const float direction = b.getToggleState() ? -1.0f : 1.0f;
                juce::Path chevron;
                chevron.startNewSubPath (x - 4, y - direction * 2);
                chevron.lineTo (x, y + direction * 2);
                chevron.lineTo (x + 4, y - direction * 2);
                g.setColour (ink);
                g.strokePath (chevron, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                return;
            }
            const auto icon = b.getProperties()["icon"].toString();
            const bool footerControl = static_cast<bool> (b.getProperties()["footerControl"]);
            const bool insetFooterArtwork = static_cast<bool> (b.getProperties()["insetFooterArtwork"]);
            const bool stepPage = b.getProperties().contains ("stepPage");
            if (stepPage || b.getProperties().contains ("backToGrid"))
            {
                const auto ink = b.isEnabled() ? Palette::text : Palette::faint;
                const bool phonePage = stepPage && static_cast<bool> (b.getProperties()["stepPagerTrigger"]);
                const float fontSize = phonePage ? 12.0f : stepPage ? 11.0f : 18.0f;
                const float width = juce::GlyphArrangement::getStringWidth (font (fontSize, true), b.getButtonText());
                const float iconWidth = phonePage ? 13.0f : stepPage ? 8.0f : 26.0f;
                auto content = b.getLocalBounds().toFloat().withSizeKeepingCentre (width + iconWidth, static_cast<float> (b.getHeight()));
                const auto centre = (stepPage ? content.removeFromRight (iconWidth) : content.removeFromLeft (iconWidth)).getCentre();
                const float direction = stepPage ? 1.0f : -1.0f;
                const float halfHeight = stepPage ? 3.0f : 5.0f;
                const float halfWidth = halfHeight * 0.5f;
                juce::Path chevron;
                if (static_cast<bool> (b.getProperties()["stepPagerTrigger"]))
                {
                    const float drop = static_cast<bool> (b.getProperties()["stepPopupOpen"]) ? -1.5f : 1.5f;
                    chevron.startNewSubPath (centre.x - 3.0f, centre.y - drop);
                    chevron.lineTo (centre.x, centre.y + drop);
                    chevron.lineTo (centre.x + 3.0f, centre.y - drop);
                }
                else
                {
                    chevron.startNewSubPath (centre.x - direction * halfWidth, centre.y - halfHeight);
                    chevron.lineTo (centre.x + direction * halfWidth, centre.y);
                    chevron.lineTo (centre.x - direction * halfWidth, centre.y + halfHeight);
                }
                g.setColour (ink);
                g.strokePath (chevron, juce::PathStrokeType (stepPage ? 1.5f : 2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                text (g, b.getButtonText(), content, fontSize, ink, true);
                return;
            }
            if (icon.isNotEmpty())
            {
                const bool highlighted = b.getToggleState() || down;
                g.setColour (!b.isEnabled() ? Palette::faint.withAlpha (0.4f) : highlighted ? Palette::accent
                                                                                                           : Palette::text);
                if (footerControl)
                    g.setColour (footerInk (b.getToggleState(), b.isEnabled()));
                auto r = buttonArtworkBounds (b);
                if (insetFooterArtwork)
                {
                    r = footerArtworkBounds (r);
                    if (b.isConnectedOnLeft()) r.setLeft (0);
                    if (b.isConnectedOnRight()) r.setRight (static_cast<float> (b.getWidth()));
                }
                if (icon == "menu")
                {
                    const auto centre = r.getCentre();
                    for (float offset : { -5.0f, 0.0f, 5.0f })
                        g.fillRoundedRectangle (centre.x - 8.0f, centre.y + offset - 1.0f, 16.0f, 2.0f, 1.0f);
                    return;
                }
                if (icon == "padsUp" || icon == "padsDown")
                {
                    const auto c = r.getCentre();
                    const float dy = icon == "padsUp" ? 4.0f : -4.0f;
                    juce::Path caret;
                    caret.startNewSubPath (c.x - 8, c.y + dy);
                    caret.lineTo (c.x, c.y - dy);
                    caret.lineTo (c.x + 8, c.y + dy);
                    g.strokePath (caret, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                    return;
                }
                if (icon == "jam")
                {
                    const auto waitPulse = static_cast<float> (b.getProperties()["jamWaitPulse"]);
                    const auto ink = !b.isEnabled() ? Palette::faint.withAlpha (0.4f)
                        : b.getToggleState() ? Palette::accent.withAlpha (waitPulse > 0.0f ? waitPulse : 1.0f)
                                             : Palette::text;
                    const bool compact = b.getHeight() < 60;
                    if (compact && !static_cast<bool> (b.getProperties()["hideJamLabel"]))
                        text (g, "Capture", r.removeFromBottom (11.0f), 9.0f, ink, true);
                    paintJamIcon (g, r, compact ? 22.0f : 38.0f, ink);
                    return;
                }
                if (icon == "computer")
                {
                    const bool compact = b.getHeight() < 60;
                    const bool labelled = compact && b.getWidth() >= 68 && b.getButtonText().isNotEmpty();
                    const float size = labelled ? 20.0f : compact ? 24.0f : 34.0f;
                    const auto iconBounds = labelled ? r.removeFromLeft (26) : r;
                    if (labelled)
                        text (g, b.getButtonText(), r.withTrimmedRight (3), 10.0f, highlighted ? Palette::accent : Palette::text, true,
                              juce::Justification::centredLeft);
                    const juce::Graphics::ScopedSaveState saved (g);
                    const auto centre = iconBounds.getCentre();
                    g.addTransform (juce::AffineTransform::scale (size / 24).translated (centre.x - size / 2, centre.y - size / 2));
                    const auto ink = !b.isEnabled() ? Palette::faint.withAlpha (0.4f) : highlighted ? Palette::accent : Palette::text;
                    g.setColour (ink);
                    g.drawRoundedRectangle (2, 3, 20, 15, 3, 1.65f);
                    g.fillEllipse (7, 7, 2, 2.5f);
                    g.fillEllipse (15, 7, 2, 2.5f);
                    juce::Path details;
                    details.startNewSubPath (8.5f, 12);
                    details.quadraticTo (12, 16.5f, 15.5f, 12);
                    details.startNewSubPath (12, 18);
                    details.lineTo (12, 21);
                    details.startNewSubPath (7.5f, 21);
                    details.lineTo (16.5f, 21);
                    g.strokePath (details, juce::PathStrokeType (1.65f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                    return;
                }
                if (icon == "eye")
                    r = r.withHeight (juce::jmin (r.getHeight(), swingEyeArtworkHeight));
                const bool historyIcon = icon == "undo" || icon == "redo";
                const bool outlinedIcon = static_cast<bool> (b.getProperties()["outlinedIcon"]);
                const bool patternEditIcon = outlinedIcon && (icon == "clear" || icon == "previous" || icon == "next");
                const bool trackClear = static_cast<bool> (b.getProperties()["trackClear"]);
                const bool keyboardArrow = icon == "keyboardPrevious" || icon == "keyboardNext";
                const float iconSize = insetFooterArtwork ? 30.0f
                                  : trackClear ? juce::jmin (20.0f, r.getHeight() * 0.65f)
                                  : keyboardArrow ? 28.0f
                                  : icon == "eye" ? 20.0f
                                  : icon == "gear" || icon == "zoomSelection" ? 24.0f
                                  : b.getHeight() >= 60 ? (historyIcon ? 32.0f : 34.0f)
                                  : footerControl ? 22.0f
                                  : patternEditIcon ? juce::jmin (18.0f, juce::jmin (r.getWidth(), r.getHeight()) * 0.6f)
                                  : outlinedIcon ? juce::jmin (24.0f, juce::jmin (r.getWidth(), r.getHeight()) * 0.8f)
                                  : historyIcon ? juce::jmin (24.0f, juce::jmin (r.getWidth(), r.getHeight()) * 0.65f)
                                                : juce::jmin (30.0f, r.getWidth() * 0.84f);
                const float editScale = !patternEditIcon ? 1.0f : icon == "clear" ? 0.96f : 0.91f;
                const float size = iconSize * editScale * (insetFooterArtwork ? footerArtworkScale : 1.0f);
                if (b.getProperties().contains ("menuGlyphCentreX"))
                {
                    const auto label = icon == "mainGrid" ? "Grid" : icon == "modules" ? "Rack" : icon == "melodic" ? "Synth" : "Song";
                    text (g, label, r.withY (r.getCentreY() + size / 2 + 2).withHeight (14), 11,
                          highlighted ? Palette::accent : Palette::text, true);
                }
                const float left = r.getCentreX() - size / 2;
                g.addTransform (juce::AffineTransform::scale (size / 24).translated (left, r.getCentreY() - size / 2));
                juce::Path path;
                if (icon == "eye")
                {
                    g.setColour (b.getToggleState() ? Palette::text : Palette::muted);
                    path.startNewSubPath (2, 12);
                    path.quadraticTo (12, 1, 22, 12);
                    path.quadraticTo (12, 23, 2, 12);
                    path.closeSubPath();
                    g.strokePath (path, juce::PathStrokeType (1.6f));
                    g.fillEllipse (9.5f, 9.5f, 5.0f, 5.0f);
                    if (!b.getToggleState())
                    {
                        g.setColour (Palette::controls.app);
                        g.drawLine (5, 20, 19, 4, 3.8f);
                        g.setColour (Palette::muted);
                        g.drawLine (5, 20, 19, 4, 1.6f);
                    }
                    return;
                }
                if (icon == "play")
                {
                    g.setColour (Palette::play);
                    path.addTriangle (7, 4.5f, 7, 19.5f, 20, 12);
                    g.fillPath (path);
                    return;
                }
                if (icon == "stop")
                {
                    g.setColour (Palette::text.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.4f));
                    g.fillRoundedRectangle (6, 6, 12, 12, 1.5f);
                    return;
                }
                if (icon == "clear")
                {
                    g.fillPath (clearGlyph());
                    return;
                }
                if (icon == "close")
                {
                    g.drawEllipse (2.5f, 2.5f, 19.0f, 19.0f, 1.5f);
                    g.fillPath (clearGlyph(), juce::AffineTransform::scale (0.52f, 0.52f, 12.0f, 12.0f));
                    return;
                }
                if (icon == "pads" || icon == "song" || icon == "mainGrid" || icon == "modules")
                {
                    drawNavigationGlyph (g, icon, footerInk (b.getToggleState(), b.isEnabled()),
                                         footerControl ? 1.8f : 2.0f);
                    return;
                }
                if (icon == "metronome")
                {
                    g.addTransform (juce::AffineTransform::scale (metronomeArtworkScale, metronomeArtworkScale, 12.0f, 12.0f));
                    path.startNewSubPath (8, 4);
                    path.lineTo (15, 4);
                    path.lineTo (20, 21);
                    path.lineTo (4, 21);
                    path.closeSubPath();
                    path.startNewSubPath (11, 17);
                    path.lineTo (19, 6);
                    g.strokePath (path, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                    g.fillEllipse (17.0f, 4.0f, 4.0f, 4.0f);
                    return;
                }
                else if (icon == "record")
                {
                    const float pulse = b.getToggleState() && b.getProperties().contains ("recordPulse")
                                            ? static_cast<float> (b.getProperties()["recordPulse"]) : 1.0f;
                    const auto colour = b.getToggleState() ? Palette::recording : Palette::text;
                    g.setColour (colour.withAlpha (b.isEnabled() ? pulse : 0.3f));
                    g.fillEllipse (4, 4, 16, 16);
                    return;
                }
                else if (icon == "mutes")
                {
                    if (b.getToggleState())
                        g.setColour (Palette::accent);
                    path.startNewSubPath (2, 9);
                    path.lineTo (7, 9);
                    path.lineTo (13, 4);
                    path.lineTo (13, 20);
                    path.lineTo (7, 15);
                    path.lineTo (2, 15);
                    path.closeSubPath();
                    g.fillPath (path);
                    g.drawLine (16, 9, 22, 15, 2);
                    g.drawLine (16, 15, 22, 9, 2);
                    return;
                }
                else if (icon == "projectPrevious" || icon == "projectNext" || keyboardArrow)
                {
                    const bool next = icon == "projectNext" || icon == "keyboardNext";
                    const float tail = next ? 9.0f : 15.0f;
                    path.startNewSubPath (tail, 6);
                    path.lineTo (next ? 15.0f : 9.0f, 12);
                    path.lineTo (tail, 18);
                    g.strokePath (path, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                    return;
                }
                else if (icon == "previous" || icon == "next")
                {
                    const bool next = icon == "next";
                    const float base = outlinedIcon ? (next ? 4.0f : 20.0f) : (next ? 6.0f : 18.0f);
                    path.addTriangle (base, 4, base, 20, next ? 20.0f : 4.0f, 12);
                    g.fillPath (path);
                    return;
                }
                else if (icon == "modifiers")
                {
                    path.addRoundedRectangle (3, 4, 18, 16, 3);
                    path.startNewSubPath (12, 7.5f);
                    path.lineTo (16, 12);
                    path.lineTo (14, 12);
                    path.lineTo (14, 16.5f);
                    path.lineTo (10, 16.5f);
                    path.lineTo (10, 12);
                    path.lineTo (8, 12);
                    path.closeSubPath();
                }
                else if (icon == "zoomSelection")
                {
                    const bool zoomed = b.getToggleState();
                    const float outer = insetFooterArtwork ? 9.5f : 8.5f;
                    const float corner = zoomed ? outer - 4.0f : outer;
                    const float arm = zoomed ? 4.0f : -4.5f;
                    for (float x : { -1.0f, 1.0f })
                        for (float y : { -1.0f, 1.0f })
                        {
                            path.startNewSubPath (12.0f + corner * x, 12.0f + (corner + arm) * y);
                            path.lineTo (12.0f + corner * x, 12.0f + corner * y);
                            path.lineTo (12.0f + (corner + arm) * x, 12.0f + corner * y);
                        }
                }
                else if (icon == "melodic")
                {
                    path.addRoundedRectangle (2, 2, 20, 20, 3);
                    path.startNewSubPath (5, 16);
                    path.cubicTo (9, 16, 7, 6, 11, 9);
                    path.cubicTo (14, 12, 13, 18, 17, 8);
                    g.fillEllipse (14.5f, 5.5f, 5, 5);
                }
                else if (icon == "gear")
                {
                    if (footerControl && !down && !b.isMouseOver()) g.setOpacity (0.68f);
                    path = gearGlyph();
                }
                else
                {
                    path = historyGlyph (icon == "redo");
                }
                g.strokePath (path, juce::PathStrokeType (footerControl ? 1.8f : historyIcon ? 2.4f : 2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                return;
            }
            const bool insetProjectArtwork = static_cast<bool> (b.getProperties()["insetProjectArtwork"]);
            if (footerControl || insetProjectArtwork)
            {
                const auto bounds = b.getLocalBounds().toFloat();
                const auto ink = footerInk (b.getToggleState(), b.isEnabled());
                const float fontSize = b.getHeight() >= 60 ? 18.0f : 12.0f;
                if (insetProjectArtwork)
                    drawButtonLabel (g, b.getButtonText(), footerArtworkBounds (bounds), projectActionLabelSize (b.getHeight()), ink);
                else if (insetFooterArtwork)
                    text (g, b.getButtonText(), footerArtworkBounds (bounds), fontSize * footerArtworkScale, ink, true);
                else
                    text (g, b.getButtonText(), bounds, fontSize, ink, true);
                return;
            }
            if (b.getProperties().contains ("selectMode") || b.getProperties().contains ("layerSegment"))
            {
                const auto bounds = b.getLocalBounds().toFloat();
                const bool compact = b.getHeight() < 60;
                g.setColour (Palette::text);
                g.setFont (font (compact ? 14.0f : 18.0f, true));
                g.drawFittedText (b.getButtonText(), bounds.reduced (compact ? 2.0f : 0.0f, 0).toNearestInt(),
                                  juce::Justification::centred, 1, 0.72f);
                const auto hint = b.getProperties()["shortcutHint"].toString();
                if (hint.isNotEmpty())
                    drawShortcutHint (g, hint, bounds.reduced (5, 3), b.getHeight(), juce::Justification::bottomRight);
                return;
            }

            if (b.getProperties().contains ("transport"))
            {
                const auto ink = b.isEnabled() ? (down ? Palette::accent : Palette::text) : Palette::faint;
                if (b.getProperties().contains ("tempoReadout"))
                {
                    const bool compact = b.getHeight() < 60;
                    const auto bounds = b.getLocalBounds().toFloat().reduced (6.0f, 5.0f);
                    const auto valueFont = compact ? extraBoldFont (juce::jmin (17.0f, bounds.getHeight() * 0.62f))
                                                   : patternCellFont (b.getHeight());
                    const float valueHeight = valueFont.getHeight();
                    const float unitSize = juce::jmin (compact ? 9.0f : 11.0f, bounds.getHeight() * 0.32f);
                    constexpr float labelGap = 1.0f;
                    auto readout = bounds.withSizeKeepingCentre (bounds.getWidth(), valueHeight + labelGap + unitSize);
                    const auto value = b.getButtonText().upToFirstOccurrenceOf (" ", false, false);
                    const auto number = readout.removeFromTop (valueHeight);
                    const float digitWidth = std::ceil (tempoDigitWidth (valueFont));
                    constexpr float tracking = -0.8f;
                    const float stride = digitWidth + tracking;
                    auto digitSlot = number.withSizeKeepingCentre (digitWidth + stride * static_cast<float> (value.length() - 1), valueHeight)
                                         .withWidth (digitWidth);
                    g.setFont (valueFont);
                    g.setColour (b.isEnabled() && !down ? Palette::white : ink);
                    for (const auto digit : value)
                    {
                        g.drawText (juce::String::charToString (digit), digitSlot, juce::Justification::centred, true);
                        digitSlot.translate (stride, 0.0f);
                    }
                    text (g, "BPM", readout.withTrimmedTop (labelGap), unitSize, Palette::muted, true);
                }
                else
                    text (g, b.getButtonText(), b.getLocalBounds().toFloat(), 12.0f, ink, true);
                return;
            }
            if (b.getProperties().contains ("stepper"))
            {
                const auto bounds = b.getLocalBounds().toFloat();
                const auto centre = bounds.getCentre();
                const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
                const float span = juce::jlimit (8.0f, 20.0f, size * 0.34f);
                const float thickness = juce::jlimit (2.0f, 6.0f, size * 0.115f);
                g.setColour (!b.isEnabled() ? Palette::faint : down ? Palette::accent : Palette::text);
                g.fillRoundedRectangle (juce::Rectangle<float> (span, thickness).withCentre (centre), thickness * 0.24f);
                if (static_cast<int> (b.getProperties()["stepper"]) > 0)
                    g.fillRoundedRectangle (juce::Rectangle<float> (thickness, span).withCentre (centre), thickness * 0.24f);
                return;
            }
            if (b.getProperties().contains ("controlButtonFontSize"))
            {
                drawButtonLabel (g, b.getButtonText(), b.getLocalBounds().toFloat(), static_cast<float> (b.getProperties()["controlButtonFontSize"]),
                                 !b.isEnabled() ? Palette::faint : down ? Palette::accent : Palette::text);
                return;
            }
            const auto bounds = b.getLocalBounds().toFloat();
            if (static_cast<bool> (b.getProperties()["gridToolbarAction"]))
            {
                auto ink = footerInk (down || b.getToggleState(), b.isEnabled());
                if (b.isEnabled() && b.isColourSpecified (juce::TextButton::buttonOnColourId))
                    ink = Palette::text.interpolatedWith (b.findColour (juce::TextButton::buttonOnColourId), b.getToggleState() ? 0.8f : 0.4f);
                auto labelBounds = bounds;
                if (static_cast<bool> (b.getProperties()["clearWithLabel"]))
                {
                    const auto centre = labelBounds.removeFromLeft (36).getCentre();
                    g.setColour (ink);
                    g.fillPath (clearGlyph(), juce::AffineTransform::scale (0.75f).translated (centre.x - 9, centre.y - 9));
                    labelBounds.removeFromRight (8);
                }
                drawButtonLabel (g, b.getButtonText(), labelBounds, b.getHeight() < 50 ? 14.0f : 16.0f, ink);
                return;
            }
            const bool active = b.getToggleState() || down;
            const bool customAccent = b.isColourSpecified (juce::TextButton::buttonOnColourId);
            const auto accent = customAccent ? b.findColour (juce::TextButton::buttonOnColourId) : Palette::accent;
            const auto ink = !b.isEnabled() ? Palette::faint
                : active ? (customAccent ? accent.contrasting() : Palette::controls.app)
                         : (customAccent ? Palette::text.interpolatedWith (accent, 0.45f) : Palette::text);
            if (static_cast<bool> (b.getProperties()["trackCcNumber"]))
            {
                drawCcNumber (g, b.getButtonText().fromFirstOccurrenceOf (" ", false, false), bounds,
                              b.isEnabled() && !active ? Palette::muted : ink, ink);
                return;
            }
            const float fontSize = b.getButtonText() == "M" ? 30.0f : b.getHeight() >= 60 ? 18.0f : b.getWidth() < 32 ? 10.0f : 12.0f;
            drawButtonLabel (g, b.getButtonText(), bounds, fontSize, ink);
        }
    };

    /** One hover-help destination for every TooltipClient in an editor's tree. */
    class FooterHelp : public juce::Label
    {
    public:
        explicit FooterHelp (juce::Component& editor) : owner (editor)
        {
            setTitle ("Control help");
            setFont (ksh::ui::font (18));
            refreshInk();
            setJustificationType (juce::Justification::centredLeft);
            setBorderSize (juce::BorderSize<int> (0));
            setMinimumHorizontalScale (1.0f);
            setInterceptsMouseClicks (false, false);
            owner.addMouseListener (this, true);
        }
        ~FooterHelp() override { owner.removeMouseListener (this); }
        void refreshInk() { setColour (juce::Label::textColourId, Palette::white); }
        void setHelpEnabled (bool enabled)
        {
            helpEnabled = enabled;
            if (!enabled)
                setText ({}, juce::dontSendNotification);
        }
        bool isHelpEnabled() const { return helpEnabled; }
        void showHelpFor (juce::Component* component)
        {
            juce::String help;
            if (helpEnabled && component != nullptr && owner.isParentOf (component))
            {
                const bool disabled = !component->isEnabled();
                for (auto* target = component; target != &owner; target = target->getParentComponent())
                {
                    if (disabled && static_cast<bool> (target->getProperties()["hideDisabledHelp"]))
                    {
                        help.clear();
                        break;
                    }
                    if (help.isEmpty())
                        if (auto* client = dynamic_cast<juce::TooltipClient*> (target))
                            help = client->getTooltip();
                    if (!disabled && help.isNotEmpty())
                        break;
                }
            }
            setText (help, juce::dontSendNotification);
        }
        void refresh()
        {
            const auto pointer = juce::Desktop::getInstance().getMainMouseSource();
            showHelpFor (pointer.isMouse() ? pointer.getComponentUnderMouse() : nullptr);
        }
        void mouseEnter (const juce::MouseEvent& e) override { mouseMove (e); }
        void mouseMove (const juce::MouseEvent& e) override { showHelpFor (e.source.isMouse() ? e.eventComponent : nullptr); }
        void mouseDown (const juce::MouseEvent& e) override { mouseMove (e); }
        void mouseExit (const juce::MouseEvent& e) override { showHelpFor (e.source.isMouse() ? e.source.getComponentUnderMouse() : nullptr); }

    private:
        juce::Component& owner;
        bool helpEnabled = true;
    };

    class SettingsButton : public juce::TextButton, private juce::Timer
    {
    public:
        std::function<void()> showSettings;
        bool openSettingsOnHold = false;
        void mouseDown (const juce::MouseEvent& event) override
        {
            stopTimer();
            settingsOpened = false;
            if (!isEnabled())
                return;
            if (event.mods.isPopupMenu() && showSettings)
            {
                openSettings();
                return;
            }
            juce::TextButton::mouseDown (event);
            if (openSettingsOnHold && showSettings && event.mods.isLeftButtonDown())
                startTimer (450);
        }
        void mouseDrag (const juce::MouseEvent& event) override
        {
            if (event.getDistanceFromDragStart() > 6 || !getLocalBounds().toFloat().contains (event.position))
                stopTimer();
            if (!settingsOpened)
                juce::TextButton::mouseDrag (event);
        }
        void mouseUp (const juce::MouseEvent& event) override
        {
            stopTimer();
            if (settingsOpened)
                setState (buttonNormal);
            juce::TextButton::mouseUp (event);
            settingsOpened = false;
        }
        void visibilityChanged() override
        {
            if (!isVisible())
                stopTimer();
            juce::TextButton::visibilityChanged();
        }
        bool keyPressed (const juce::KeyPress& key) override
        {
            if (isEnabled() && key.getKeyCode() == juce::KeyPress::F10Key && key.getModifiers().isShiftDown() && showSettings)
            {
                showSettings();
                return true;
            }
            return juce::TextButton::keyPressed (key);
        }
    private:
        bool settingsOpened = false;
        void openSettings()
        {
            settingsOpened = true;
            setState (buttonNormal);
            showSettings();
        }
        void timerCallback() override
        {
            stopTimer();
            if (isEnabled() && isShowing() && isDown() && showSettings)
                openSettings();
        }
    };

    inline const juce::MouseCursor& horizontalResizeCursor()
    {
        static const auto cursor = []
        {
            juce::Image image (juce::Image::ARGB, 36, 24, true);
            juce::Graphics g (image);
            juce::Path arrows;
            arrows.startNewSubPath (6, 12);
            arrows.lineTo (30, 12);
            arrows.startNewSubPath (12, 6);
            arrows.lineTo (6, 12);
            arrows.lineTo (12, 18);
            arrows.startNewSubPath (24, 6);
            arrows.lineTo (30, 12);
            arrows.lineTo (24, 18);
            g.setColour (juce::Colours::black);
            g.strokePath (arrows, juce::PathStrokeType (6, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (juce::Colours::white);
            g.strokePath (arrows, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            return juce::MouseCursor (image, 9, 6, 2.0f);
        }();
        return cursor;
    }

    class ClearFlash final : private juce::Timer
    {
    public:
        explicit ClearFlash (juce::TextButton& target) : button (target) {}

        bool confirm()
        {
            if (isTimerRunning() && juce::Time::getMillisecondCounterHiRes() - startedAt < durationMs)
            {
                cancel();
                return true;
            }
            start();
            return false;
        }

        void start()
        {
            startedAt = juce::Time::getMillisecondCounterHiRes();
            setHighlight (true);
            startTimer (85);
        }

        void cancel()
        {
            stopTimer();
            setHighlight (false);
        }

    private:
        void timerCallback() override
        {
            const double elapsed = juce::Time::getMillisecondCounterHiRes() - startedAt;
            if (elapsed >= durationMs)
                cancel();
            else
                setHighlight (static_cast<int> (elapsed / 85.0) % 2 == 0);
        }

        void setHighlight (bool active)
        {
            if (button.getProperties().set ("clearPrompt", active))
                button.repaint();
        }

        static constexpr double durationMs = 350.0;
        juce::TextButton& button;
        double startedAt = 0.0;
    };

    /** Buttons with continuous gestures still use the native button accessibility handler. */
    // Discrete wheels report a platform-dependent distance per notch. Smooth
    // devices send many small deltas, so accumulate them and ignore momentum.
    struct WheelSteps
    {
        static bool vertical (const juce::MouseWheelDetails& wheel)
        {
            return std::abs (wheel.deltaY) > std::max (0.00001f, std::abs (wheel.deltaX));
        }

        static bool adjustment (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
        {
            return vertical (wheel) || (event.mods.isShiftDown() && std::abs (wheel.deltaX) > 0.00001f);
        }

        // JUCE delivers precise macOS scroll distances in units of 512 points.
        // Accumulate sub-steps for fine motion and accelerate longer swipes.
        int readContinuous (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel, int range, int target = 0, bool linear = false, int resolution = 1)
        {
            if (wheel.isInertial || !adjustment (event, wheel) || event.mods.isAnyMouseButtonDown())
                return 0;
            const bool fine = event.mods.isShiftDown();
            const float axis = vertical (wheel) ? wheel.deltaY : wheel.deltaX;
            const float delta = -axis;
            const bool coarse = !fine && event.mods.isCommandDown();
            if (fine != lastFine) remainder = 0;
            lastFine = fine;
            if (!wheel.isSmooth)
            {
                remainder = 0;
                const int tick = fine || (linear && !coarse) ? 1 : std::max (1, juce::roundToInt (range * (coarse ? 0.05f : 0.03f)));
                return delta > 0 ? tick : -tick;
            }
            const auto now = juce::Time::getMillisecondCounterHiRes();
            if (target != lastTarget || now - lastTime > 250.0 || remainder * delta < 0)
                remainder = 0;
            lastTarget = target;
            lastTime = now;
            const float speed = 1.25f + std::min (1.75f, std::abs (delta) * 42.0f);
            // The envelope already maps values to time cubically. Use distance alone
            // here so batching the same trackpad motion into fewer events adds no gain.
            const float step = linear ? delta * (fine ? 32.0f : coarse ? 256.0f : 80.0f)
                             : fine ? delta * 26.0f : delta * speed * static_cast<float> (range) * (coarse ? 2.0f : 1.0f);
            const float limit = fine ? 1.0f : std::max (1.0f, range * 0.18f);
            remainder += static_cast<float> (resolution) * (linear ? step : std::clamp (step, -limit, limit));
            const int whole = static_cast<int> (remainder);
            remainder -= static_cast<float> (whole);
            return whole;
        }

        int read (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel, int coarse = 5, int target = 0)
        {
            if (wheel.isInertial || !vertical (wheel) || event.mods.isAnyMouseButtonDown())
                return 0;
            const float delta = -wheel.deltaY;
            const int increment = event.mods.isCommandDown() ? coarse : 1;
            if (!wheel.isSmooth)
                return delta > 0 ? increment : -increment;
            const auto now = juce::Time::getMillisecondCounterHiRes();
            if (target != lastTarget || now - lastTime > 250.0 || remainder * delta < 0)
                remainder = 0;
            lastTarget = target;
            lastTime = now;
            remainder += delta * 10.0f;
            const auto steps = static_cast<int> (remainder);
            remainder -= static_cast<float> (steps);
            return juce::jlimit (-5, 5, steps) * increment;
        }
    private:
        bool lastFine = false;
        double lastTime = 0;
        float remainder = 0;
        int lastTarget = 0;
    };

    // JUCE keeps the primary drag captured. Catch a finger planted during that
    // drag before it can click another control or dismiss the current editor.
    class FineTouchSurface final : public juce::Component
    {
    public:
        std::optional<juce::MouseInputSource> owner;
        bool active() const { return owner && owner->isDragging(); }
        bool hitTest (int, int) override { return active(); }
    };

    inline bool hasSecondTouch (const juce::MouseEvent& e)
    {
        if (e.source.isMouse()) return false;
        for (const auto& other : juce::Desktop::getInstance().getMouseSources())
            if (other.isTouch() && other.isDragging() && other != e.source)
                if (auto* surface = dynamic_cast<FineTouchSurface*> (other.getComponentUnderMouse());
                    surface && surface->owner == e.source)
                    return true;
        return false;
    }

    struct DragDistance
    {
        float previous = 0, total = 0;
        float update (float position, bool fine, float fineScale = 0.2f)
        {
            // Scale only new travel so entering or leaving fine mode never jumps.
            total += (position - previous) * (fine ? fineScale : 1.0f);
            previous = position;
            return total;
        }
        float update (float position, const juce::MouseEvent& e)
        {
            return update (position, e.source.isMouse() ? e.mods.isShiftDown() : hasSecondTouch (e));
        }
    };

    struct TouchDrag
    {
        std::optional<juce::MouseInputSource> pointer;
        DragDistance x, y;
        bool accepts (const juce::MouseEvent& e) const { return !pointer || *pointer == e.source; }
        void start (const juce::MouseEvent& e)
        {
            pointer = e.source;
            x = { e.position.x, e.position.x };
            y = { e.position.y, e.position.y };
        }
        juce::Point<float> position (const juce::MouseEvent& e)
        {
            if (e.source.isMouse()) return e.position;
            const bool fine = hasSecondTouch (e);
            return { x.update (e.position.x, fine), y.update (e.position.y, fine) };
        }
    };

    class ValueSlider : public juce::Slider
    {
    public:
        using juce::Slider::Slider;

        void resized() override
        {
            juce::Slider::resized();
            if (!static_cast<bool> (getProperties()["phoneTrackStepper"])) return;
            // Match the two columns below, with separate touch targets for − and +.
            auto bounds = getLocalBounds();
            const auto label = bounds.removeFromLeft ((getWidth() - 8) / 2);
            bounds.removeFromLeft (8);
            const auto minus = bounds.removeFromLeft ((bounds.getWidth() - 8) / 2);
            bounds.removeFromLeft (8);
            for (auto* child : getChildren())
                if (child->getProperties().contains ("stepper"))
                    child->setBounds (static_cast<int> (child->getProperties()["stepper"]) < 0 ? minus : bounds);
                else if (dynamic_cast<juce::Label*> (child))
                    child->setBounds (label);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (!touchDrag.accepts (e)) return;
            if (!e.source.isMouse()) touchDrag.start (e);
            fineDrag = isHorizontal() && e.source.isMouse() && e.mods.isShiftDown() && !e.mods.isPopupMenu();
            if (!fineDrag) return juce::Slider::mouseDown (e);
            fineStart = valueToProportionOfLength (getValue());
            fineGesture.emplace (*this);
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (!touchDrag.accepts (e)) return;
            if (!fineDrag) return juce::Slider::mouseDrag (e.withNewPosition (touchDrag.position (e)));
            const double delta = (e.position.x - e.mouseDownPosition.x) / (5.0 * std::max (1, getWidth()));
            setValue (proportionOfLengthToValue (std::clamp (fineStart + delta, 0.0, 1.0)), juce::sendNotificationSync);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (!touchDrag.accepts (e)) return;
            touchDrag.pointer.reset();
            if (!std::exchange (fineDrag, false)) return juce::Slider::mouseUp (e);
            fineGesture.reset();
        }
    private:
        TouchDrag touchDrag;
        bool fineDrag = false;
        double fineStart = 0;
        std::optional<ScopedDragNotification> fineGesture;
    public:

        void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
        {
            // Slider already accounts for the system's natural scrolling flag.
            auto adjusted = wheel;
            adjusted.isReversed = !wheel.isReversed;
            juce::Slider::mouseWheelMove (event, adjusted);
        }
    };

    class GestureButton : public juce::TextButton
    {
    public:
        using juce::TextButton::TextButton;
        std::function<void (const juce::MouseEvent&)> pressed, dragged, released;
        std::function<bool (const juce::MouseEvent&)> interceptPress;
        std::function<void (int)> onWheel;
        void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
        {
            if (!onWheel || !WheelSteps::vertical (wheel))
                return juce::TextButton::mouseWheelMove (event, wheel);
            if (const int delta = wheelSteps.read (event, wheel); delta != 0 && isEnabled())
                onWheel (delta);
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            useButtonGesture = interceptPress && !interceptPress (e);
            if (pressed && !useButtonGesture)
                pressed (e);
            else
                juce::TextButton::mouseDown (e);
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragged && !useButtonGesture)
                dragged (e);
            else
                juce::TextButton::mouseDrag (e);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (released && !useButtonGesture)
                released (e);
            else
                juce::TextButton::mouseUp (e);
        }
    private:
        WheelSteps wheelSteps;
        bool useButtonGesture = false;
    };
    inline const char* playbackDirectionLabel (PlaybackMode mode)
    {
        switch (mode)
        {
            case PlaybackMode::normal: return "Forward";
            case PlaybackMode::reverse: return "Reverse";
            case PlaybackMode::ping_pong: return "Forward ping-pong";
            case PlaybackMode::reverse_ping_pong: return "Reverse ping-pong";
        }
        return "Forward";
    }

    class TrackPlaybackButton : public GestureButton
    {
    public:
        explicit TrackPlaybackButton (const juce::String& label) : GestureButton (label)
        {
            setMouseClickGrabsKeyboardFocus (false);
        }

        void showDirection (PlaybackMode mode)
        {
            const bool backwards = mode == PlaybackMode::reverse || mode == PlaybackMode::reverse_ping_pong;
            const auto* icon = playbackModeIsPingPong (mode) ? (backwards ? "reversePing" : "ping") : (backwards ? "reverse" : "forward");
            if (getProperties().set ("icon", icon))
            {
                const juce::String label = playbackDirectionLabel (mode);
                setDescription (label);
                setTooltip (label + ". Click to advance to the next direction. Drag across tracks to apply it.");
                repaint();
            }
            setToggleState (mode != PlaybackMode::normal, juce::dontSendNotification);
        }

        void paintButton (juce::Graphics& g, bool hover, bool down) override
        {
            const auto face = static_cast<bool> (getProperties()["rackSwitch"]) ? buttonArtworkBounds (*this).reduced (1)
                                                                                 : trackControlFace (getLocalBounds().toFloat());
            if (face.isEmpty())
                return;
            const bool enabled = isEnabled();
            const bool solo = enabled && static_cast<bool> (getProperties()["soloActive"]);
            const bool lit = enabled && (getToggleState() || solo);
            controlSurface (g, face.reduced (0.5f), false, enabled && (hover || down), enabled ? 1.0f : 0.4f);
            if (enabled && hasKeyboardFocus (false))
            {
                g.setColour (Palette::muted.withAlpha (0.75f));
                g.drawRoundedRectangle (face.reduced (1.0f), 5, 1);
            }
            if (getButtonText() == "M" || getButtonText() == "S")
            {
                if (lit)
                {
                    g.setColour (isColourSpecified (buttonOnColourId) ? findColour (buttonOnColourId)
                                  : getButtonText() == "M" ? juce::Colour (0xffff826e) : juce::Colour (0xffffce58));
                    g.fillRoundedRectangle (face.reduced (2.0f), 4.0f);
                }
                ksh::ui::text (g, getButtonText(), face, juce::jmin (20.0f, face.getHeight() * 0.6f),
                      lit ? juce::Colours::black : enabled ? Palette::text : Palette::faint, true);
                return;
            }
            juce::Path lineArt;
            if (solo)
            {
                juce::GlyphArrangement glyph;
                glyph.addFittedText (font (juce::jmin (20.0f, face.getHeight() * 0.6f), true), "S", face.getX(), face.getY(),
                                     face.getWidth(), face.getHeight(), juce::Justification::centred, 1);
                glyph.createPath (lineArt);
            }
            else
            {
                const auto path = iconPath (getProperties()["icon"].toString());
                juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (lineArt, path);
                const float size = face.getWidth() * (getProperties()["icon"].toString() == "power" ? 0.48f : 0.62f);
                lineArt.applyTransform (juce::AffineTransform::scale (size / 24.0f).translated (face.getCentreX() - size / 2.0f,
                                                                                                face.getCentreY() - size / 2.0f));
            }
            if (lit)
            {
                glyphGlow.setColor (Palette::accent.withAlpha (0.72f));
                glyphGlow.render (g, lineArt);
            }
            g.setColour (!enabled ? Palette::faint.withAlpha (0.4f) : lit ? Palette::accent : Palette::text);
            g.fillPath (lineArt);
        }

    private:
        static juce::Path iconPath (const juce::String& icon)
        {
            juce::Path path;
            if (icon == "power")
            {
                path.addCentredArc (12, 12, 8, 8, 0, 0.7f, juce::MathConstants<float>::twoPi - 0.7f, true);
                path.startNewSubPath (12, 2);
                path.lineTo (12, 11);
            }
            else if (icon == "ping" || icon == "reversePing")
            {
                path.startNewSubPath (4, 11);
                path.lineTo (4, 10);
                path.quadraticTo (4, 7, 7, 7);
                path.lineTo (20, 7);
                path.startNewSubPath (17, 4);
                path.lineTo (20, 7);
                path.lineTo (17, 10);
                path.startNewSubPath (20, 13);
                path.lineTo (20, 14);
                path.quadraticTo (20, 17, 17, 17);
                path.lineTo (4, 17);
                path.startNewSubPath (7, 14);
                path.lineTo (4, 17);
                path.lineTo (7, 20);
                if (icon == "reversePing")
                    path.applyTransform (juce::AffineTransform::scale (-1, 1).translated (24, 0));
            }
            else
            {
                path.startNewSubPath (4, 12);
                path.lineTo (20, 12);
                path.startNewSubPath (15.5f, 7.5f);
                path.lineTo (20, 12);
                path.lineTo (15.5f, 16.5f);
                if (icon == "reverse")
                    path.applyTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::pi, 12, 12));
            }
            // Scale the arrow centreline before stroking so the stroke stays full weight.
            if (icon != "power")
                path.applyTransform (juce::AffineTransform::scale (0.87f, 0.87f, 12.0f, 12.0f));
            return path;
        }

        melatonin::DropShadow glyphGlow { juce::Colours::transparentBlack, 3 };
    };

    inline juce::Rectangle<float> phonePadArtworkBounds (juce::Rectangle<float> bounds)
    {
        return bounds.withSizeKeepingCentre (juce::jmin (bounds.getWidth(), bounds.getHeight()), bounds.getHeight()).reduced (2.0f);
    }

    class PadVelocitySwitch : public juce::TextButton
    {
    public:
        bool phonePadStyle = false;

        PadVelocitySwitch() : juce::TextButton ("VEL")
        {
            setClickingTogglesState (true);
            setMouseClickGrabsKeyboardFocus (false);
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            if (event.mods.isLeftButtonDown() && !event.mods.isPopupMenu())
                juce::TextButton::mouseDown (event);
        }

        void paintButton (juce::Graphics& g, bool hover, bool down) override
        {
            const auto area = getLocalBounds().toFloat();
            const auto bounds = phonePadStyle ? phonePadArtworkBounds (area).reduced (0.5f) : area.reduced (4.0f);
            if (bounds.isEmpty())
                return;

            const float scale = juce::jmin (phonePadStyle ? 1.6f : 1.0f, bounds.getWidth() / 38.0f, bounds.getHeight() / 62.0f);
            const auto bezel = phonePadStyle ? bounds : bounds.withSizeKeepingCentre (38.0f * scale, 62.0f * scale);
            const auto face = bezel.reduced (3.0f * scale);
            const bool enabled = isEnabled();
            const bool lit = enabled && getToggleState();
            const float alpha = enabled ? 1.0f : 0.4f;
            g.setColour (Palette::controls.app.withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (bezel, 6.0f * scale);
            g.setColour ((hasKeyboardFocus (false) ? Palette::muted : Palette::controls.border).withMultipliedAlpha (0.75f * alpha));
            g.drawRoundedRectangle (bezel.reduced (0.5f), 6.0f * scale, 1.0f);
            g.setColour (Palette::controls.shell.interpolatedWith (Palette::controls.raised, enabled && (hover || down) ? 0.55f : 0.22f).withAlpha (alpha));
            g.fillRoundedRectangle (face, 4.0f * scale);

            const auto lamp = face.withSizeKeepingCentre (11.0f * scale, 11.0f * scale).translated (0, -10.0f * scale);
            g.setColour (Palette::shadeControl (juce::Colours::black).withAlpha (0.85f * alpha));
            g.fillEllipse (lamp.expanded (2.5f * scale));
            if (lit)
            {
                juce::Path lens;
                lens.addEllipse (lamp);
                lampGlow.setColor (Palette::accent.withAlpha (0.85f));
                lampGlow.render (g, lens);
            }
            const auto lensColour = lit ? Palette::accent : Palette::controls.border.darker (0.55f);
            g.setGradientFill (juce::ColourGradient (lensColour.brighter (lit ? 0.45f : 0.15f).withAlpha (alpha), lamp.getTopLeft(),
                                                     lensColour.withAlpha (alpha), lamp.getBottomRight(), false));
            g.fillEllipse (lamp);
            const auto label = face.withSizeKeepingCentre (face.getWidth(), 56.0f * scale)
                                   .withTop (face.getCentreY() + 2.0f * scale).withTrimmedBottom (3.0f * scale);
            const float labelSize = juce::jmax (8.0f, (phonePadStyle ? 9.0f : 12.0f) * scale);
            ksh::ui::text (g, getButtonText(), label, labelSize, Palette::muted.withAlpha (alpha), true);
        }

    private:
        melatonin::DropShadow lampGlow { juce::Colours::transparentBlack, 7 };
    };
    /** A one-shot performance pad, also used for track number buttons. */
    class TrackTriggerButton : public juce::TextButton
    {
    public:
        TrackTriggerButton()
        {
            setTriggeredOnMouseDown (true);
            setMouseClickGrabsKeyboardFocus (false);
        }
        bool positionSensitive = false;
        bool allowColourPickerHold = false;
        std::function<void()> showColourPicker;
        int pressedVelocity() const { return velocity; }
        std::optional<juce::Time> pressedTouchTime() const { return touchTime; }
        void mouseEnter (const juce::MouseEvent& event) override
        {
            touchFeedback = !event.source.isMouse();
            juce::TextButton::mouseEnter (event);
        }
        void mouseDown (const juce::MouseEvent& event) override
        {
            cancelColourHold();
            if (!isEnabled())
                return;
            if (event.mods.isPopupMenu())
            {
                if (showColourPicker)
                    showColourPicker();
                return;
            }
            if (!event.mods.isLeftButtonDown())
                return;
            if (allowColourPickerHold && showColourPicker && !event.source.isMouse())
            {
                colourHoldPending = true;
                colourHoldTimer.startTimer (500);
                return;
            }
            const float height = static_cast<float> (juce::jmax (1, getHeight() - 1));
            const int hitVelocity = positionSensitive ? 1 + juce::roundToInt (126.0f * juce::jlimit (0.0f, 1.0f, 1.0f - event.position.y / height)) : CellDefaults::velocity;
            const juce::ScopedValueSetter<int> pressed (velocity, hitVelocity);
            touchFeedback = !event.source.isMouse();
            const juce::ScopedValueSetter<std::optional<juce::Time>> touched (touchTime, touchFeedback ? std::optional { event.eventTime } : std::nullopt);
            juce::TextButton::mouseDown (event);
        }
        void mouseDrag (const juce::MouseEvent& event) override
        {
            if (colourHoldPending && event.getDistanceFromDragStart() > 10)
                cancelColourHold();
            juce::TextButton::mouseDrag (event);
        }
        void mouseUp (const juce::MouseEvent& event) override
        {
            const bool tap = colourHoldPending && isEnabled() && getLocalBounds().contains (event.getPosition());
            cancelColourHold();
            juce::TextButton::mouseUp (event);
            if (tap && onClick)
                onClick();
        }
        void visibilityChanged() override
        {
            if (!isShowing())
                cancelColourHold();
            juce::TextButton::visibilityChanged();
        }
        bool keyPressed (const juce::KeyPress& key) override
        {
            if (isEnabled() && key.isKeyCode (juce::KeyPress::F10Key) && key.getModifiers().isShiftDown() && showColourPicker)
            {
                showColourPicker();
                return true;
            }
            return juce::TextButton::keyPressed (key);
        }
        void setAppearance (juce::Colour nextColour, const juce::String& keyboard, const juce::String& note)
        {
            if (colour == nextColour && keyLabel == keyboard && noteLabel == note)
                return;
            colour = nextColour;
            keyLabel = keyboard;
            noteLabel = note;
            repaint();
        }
        void flash (int hitVelocity, double timestampMs = juce::Time::getMillisecondCounterHiRes())
        {
            intensity = static_cast<float> (hitVelocity) / 127.0f;
            flashUntilMs = timestampMs + 100.0;
            flashing = true;
            repaint();
        }
        void updateFlash (double now)
        {
            if (flashing && now >= flashUntilMs)
            {
                flashing = false;
                repaint();
            }
        }
        void paintButton (juce::Graphics& g, bool hover, bool down) override
        {
            if (static_cast<bool> (getProperties()["trackNumber"]))
            {
                juce::TextButton::paintButton (g, hover, down);
                return;
            }
            const bool stopJam = static_cast<bool> (getProperties()["jamStopPad"]);
            const auto area = getLocalBounds().toFloat();
            const auto bounds = stopJam ? phonePadArtworkBounds (area) : area.reduced (2.0f);
            if (bounds.isEmpty())
                return;
            const bool hit = isEnabled() && flashing;
            const float light = hit ? intensity : 0.0f;
            const float alpha = isEnabled() ? 1.0f : 0.34f;
            const float radius = juce::jmin (10.0f, bounds.getWidth() * 0.13f);
            const bool pressed = hit || (down && !touchFeedback);
            const auto face = bounds.reduced (2).withTrimmedBottom (3).translated (0, pressed ? 2.0f : 0.0f);
            juce::Path silhouette;
            silhouette.addRoundedRectangle (face, radius);
            g.setColour (Palette::shadeControl (juce::Colours::black).withAlpha (alpha * 0.85f));
            g.fillRoundedRectangle (bounds, radius);
            if (hit)
            {
                glow.setColor (colour.withAlpha (0.9f * light), 0);
                glow.setColor (colour.withAlpha (0.65f * light), 1);
                glow.render (g, silhouette);
            }
            const auto tint = [tintColour = colour, alpha] (float shade, float saturation)
            {
                return Palette::shadeControl (juce::Colour::greyLevel (shade)).interpolatedWith (tintColour, saturation).withAlpha (alpha);
            };
            juce::ColourGradient finish (tint (0.32f, 0.25f + 0.61f * light), face.getTopLeft(),
                                         tint (0.06f, 0.16f + 0.60f * light), face.getBottomLeft(), false);
            finish.addColour (0.17, tint ((hover && !touchFeedback) || hit ? 0.26f : 0.20f, 0.18f + 0.78f * light));
            finish.addColour (0.85, tint (0.11f, 0.12f + 0.73f * light));
            g.setGradientFill (finish);
            g.fillPath (silhouette);
            g.setColour (colour.withAlpha (alpha * (hasKeyboardFocus (true) ? 1.0f : 0.46f + 0.54f * light)));
            g.strokePath (silhouette, juce::PathStrokeType (1));
            g.setColour (juce::Colours::white.withAlpha (alpha * (0.12f + 0.2f * light)));
            g.drawHorizontalLine (juce::roundToInt (face.getY() + 2), face.getX() + radius, face.getRight() - radius);
            if (stopJam)
                paintJamIcon (g, face, juce::jmin (64.0f, juce::jmin (face.getWidth(), face.getHeight()) * 0.70f), colour.withMultipliedAlpha (alpha));
            else if (getButtonText().isNotEmpty())
            {
                ksh::ui::text (g, getButtonText(), face, 18.0f, Palette::text.withMultipliedAlpha (alpha), true);
                const auto hint = getProperties()["shortcutHint"].toString();
                if (hint.isNotEmpty())
                    drawShortcutHint (g, hint, face.reduced (8, 5), getHeight(), juce::Justification::bottomRight, alpha);
            }
            else
                drawShortcutHint (g, keyLabel.isEmpty() ? noteLabel : keyLabel + "  " + noteLabel, face.withTrimmedBottom (7),
                                  getHeight(), juce::Justification::centredBottom, alpha);
        }

    private:
        void cancelColourHold()
        {
            colourHoldPending = false;
            colourHoldTimer.stopTimer();
        }
        bool colourHoldPending = false;
        juce::TimedCallback colourHoldTimer { [this]
        {
            cancelColourHold();
            if (isShowing() && isEnabled() && showColourPicker)
                showColourPicker();
        } };
        int velocity = CellDefaults::velocity;
        std::optional<juce::Time> touchTime;
        bool touchFeedback = false;
        float intensity = 0.0f;
        juce::Colour colour { Palette::accent };
        juce::String keyLabel, noteLabel;
        melatonin::DropShadow glow { { Palette::accent.withAlpha (0.9f), 14 }, { Palette::accent.withAlpha (0.65f), 4 } };
        double flashUntilMs = 0.0;
        bool flashing = false;
    };

    /** Native numeric control: drag, arrows, wheel, double-click to type, context reset. */
    class ValueControl : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
    {
    public:
        ValueControl()
        {
            setWantsKeyboardFocus (true);
            input.setJustification (juce::Justification::centred);
            input.setInputRestrictions (12, "-0123456789");
            input.onReturnKey = [this] { acceptInput(); };
            input.onEscapeKey = [this]
            {
                setTextEditing (false);
                if (isShowing())
                    grabKeyboardFocus();
            };
            input.onFocusLost = [this] { if (isTextEditing()) acceptInput(); };
            addChildComponent (input);
        }
        void useInlineTextDisplay()
        {
            // Use the same text layout and bounds for idle, selection and typing.
            inlineTextDisplay = true;
            input.setBorder ({});
            input.setIndents (0, 0);
            input.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
            input.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
            input.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
            setTextEditing (false);
        }
        int value = 0, minimum = 0, maximum = 100, resetValue = 0;
        float sensitivity = 4;
        bool dragAcrossFullRange = false;
        int dragRangeOverride = 0;
        float valueFontSize = 14, captionFontSize = 10;
        float suffixFontScale = 1.0f;
        std::optional<juce::Colour> captionColour;
        int captionGap = 0, captionInset = 0;
        int captionWidth = 0;
        int valueWidth = 0;
        juce::String suffix, caption;
        bool reserveDigitSlots = true;
        bool mixed = false, showAdjustmentArrows = false, horizontalAdjustment = false, gestureOnly = false;
        bool horizontalDragOnTouch = false, insetTrackArtwork = false;
        std::function<juce::String (int)> format;
        double displayScale = 1.0, displayOffset = 0.0;
        int displayDecimalPlaces = 0;
        bool limitDisplayedValue = false;
        double displayedValue (int v) const
        {
            const int display = limitDisplayedValue ? juce::jlimit (minimum, maximum, v) : v;
            return static_cast<double> (display) * displayScale + displayOffset;
        }
        int valueFromDisplay (double v) const { return juce::roundToInt ((v - displayOffset) / displayScale); }
        juce::String valueText (int v) const
        {
            auto result = juce::String (displayedValue (v), displayDecimalPlaces);
            return displayDecimalPlaces > 0 ? result.trimCharactersAtEnd ("0").trimCharactersAtEnd (".") : result;
        }
        std::function<void()> onBegin, onEnd, onClick, onDoubleClick;
        std::function<void()> onCancel;
        std::function<void()> onContextMenu;
        void cancelGesture()
        {
            const bool wasActive = dragging || wheeling || isTextEditing();
            dragging = wheeling = false;
            stopTimer();
            if (pendingWheel == this)
                pendingWheel = nullptr;
            setTextEditing (false);
            if (wasActive && onCancel)
                onCancel();
            repaint();
        }
        std::function<void (int)> onChange;
        void setLayerHighlighted (bool highlighted)
        {
            if (std::exchange (layerHighlighted, highlighted) != highlighted)
                repaint();
        }
        void setHighlightAccent (std::optional<juce::Colour> colour)
        {
            if (std::exchange (highlightAccent, colour) != colour)
                repaint();
        }
        void setValue (int v)
        {
            if (!dragging && !wheeling && !isTextEditing() && value != v)
            {
                value = v;
                if (inlineTextDisplay)
                    input.setText (valueText (value), false);
                repaint();
            }
        }
        juce::MouseCursor getMouseCursor() override
        {
            using Cursor = juce::MouseCursor;
            if (!isEnabled())
                return Cursor::NormalCursor;
            return horizontalAdjustment ? Cursor::LeftRightResizeCursor : Cursor::UpDownResizeCursor;
        }
        juce::Rectangle<float> valueFaceBounds() const
        {
            auto r = getLocalBounds().toFloat();
            if (caption.isNotEmpty())
                r = captionWidth > 0 ? r.withTrimmedLeft (static_cast<float> (captionWidth))
                                     : r.withTrimmedTop (static_cast<float> (18 + captionGap));
            if (valueWidth > 0)
                r.setWidth (static_cast<float> (juce::jmin (valueWidth, getWidth())));
            if (static_cast<bool> (getProperties()["insetFooterArtwork"]))
                return footerArtworkBounds (r);
            return insetTrackArtwork ? trackControlFace (r) : r;
        }
        void paint (juce::Graphics& g) override
        {
            if (caption.isNotEmpty())
            {
                const auto bounds = getLocalBounds().toFloat();
                const auto label = captionWidth > 0 ? bounds.withWidth (static_cast<float> (captionWidth))
                                                    : bounds.withHeight (18).withTrimmedLeft (static_cast<float> (captionInset));
                text (g, caption, label, captionFontSize, captionColour.value_or (Palette::text), true, juce::Justification::centredLeft);
            }
            const auto r = valueFaceBounds();
            const bool footerControl = static_cast<bool> (getProperties()["footerControl"]);
            const bool insetFooterArtwork = static_cast<bool> (getProperties()["insetFooterArtwork"]);
            if (footerControl)
                footerSurface (g, r.reduced (0.5f), false, isMouseOver() || hasKeyboardFocus (true), dragging || isTextEditing(), isEnabled());
            else if (layerHighlighted && isEnabled())
            {
                const auto bounds = r.reduced (0.5f);
                const auto accent = highlightAccent.value_or (Palette::accent);
                const auto top = Palette::controls.raised.interpolatedWith (accent, 0.27f);
                const auto bottom = Palette::controls.surface.interpolatedWith (accent, 0.12f);
                g.setGradientFill (juce::ColourGradient (top, bounds.getTopLeft(), bottom, bounds.getBottomLeft(), false));
                g.fillRoundedRectangle (bounds, 5.0f);
                g.setColour (accent.withAlpha (0.85f));
                g.drawRoundedRectangle (bounds.reduced (0.5f), 5.0f, 1.0f);
            }
            else
                controlSurface (g, r.reduced (0.5f), dragging || isTextEditing(), isEnabled() && (isMouseOver() || hasKeyboardFocus (false)));
            if (inlineTextDisplay)
                return;
            if (gestureOnly || showAdjustmentArrows)
            {
                const auto centre = r.getCentre();
                const float halfHeight = juce::jmin (9.0f, r.getHeight() * 0.25f);
                const float wing = halfHeight * 0.45f;
                juce::Path arrows;
                arrows.startNewSubPath (centre.x, centre.y - halfHeight);
                arrows.lineTo (centre.x, centre.y + halfHeight);
                for (const float direction : { -1.0f, 1.0f })
                {
                    const float tip = centre.y + direction * halfHeight;
                    const float base = tip - direction * wing;
                    arrows.startNewSubPath (centre.x - wing, base);
                    arrows.lineTo (centre.x, tip);
                    arrows.lineTo (centre.x + wing, base);
                }
                if (horizontalAdjustment || (horizontalDragOnTouch && draggingHorizontally))
                    arrows.applyTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::halfPi, centre.x, centre.y));
                g.setColour (isEnabled() ? Palette::text : Palette::faint);
                g.strokePath (arrows, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                return;
            }
            const auto label = mixed ? juce::String::fromUTF8 ("—") : format ? format (value) : valueText (value) + suffix;
            const float displayFontSize = insetFooterArtwork ? valueFontSize * footerArtworkScale : valueFontSize;
            const auto ink = footerControl ? footerInk (false, isEnabled()) : isEnabled() ? Palette::text : Palette::faint;
            if (static_cast<bool> (getProperties()["gridHeaderValue"]))
            {
                drawGridHeaderValue (g, *this, label, r, displayFontSize, ink, true);
                return;
            }
            // Reserve the whole numeric range for plain values, so suffixes stay
            // anchored even across 9/10 and 99/100. Formatted labels also use
            // equal-width digits without changing their nonnumeric text.
            const int slots = reserveDigitSlots && !mixed && !format && displayDecimalPlaces == 0
                ? juce::jmax (2, juce::String (minimum).length(), juce::String (maximum).length()) : 0;
            const float displaySuffixScale = slots > 0 && suffix.isNotEmpty() ? suffixFontScale : 1.0f;
            if (numericText != label || numericSlots != slots || std::abs (numericSuffixScale - displaySuffixScale) > 0.001f
                || std::abs (numericFontSize - displayFontSize) > 0.001f)
            {
                numericText = label;
                numericSlots = slots;
                numericFontSize = displayFontSize;
                numericSuffixScale = displaySuffixScale;
                const auto labelFont = font (displayFontSize, true);
                const auto suffixFont = font (displayFontSize * displaySuffixScale, true);
                float digitWidth = 0;
                for (const auto digit : juce::String ("0123456789"))
                    digitWidth = juce::jmax (digitWidth, juce::GlyphArrangement::getStringWidth (labelFont, juce::String::charToString (digit)));
                numericBaseline = (labelFont.getAscent() - labelFont.getDescent()) * 0.5f;
                numericGlyphs.clear();
                numericWidth = slots > 0 ? static_cast<float> (juce::jmax (0, slots - juce::String (value).length())) * digitWidth : 0.0f;
                for (int i = 0; i < label.length();)
                {
                    const auto character = label[i];
                    if ((character >= '0' && character <= '9') || (slots > 0 && character == '-'))
                    {
                        juce::GlyphArrangement digit;
                        digit.addLineOfText (labelFont, juce::String::charToString (character), 0, 0);
                        const auto bounds = digit.getBoundingBox (0, -1, true);
                        digit.moveRangeOfGlyphs (0, -1, numericWidth + (digitWidth - bounds.getWidth()) * 0.5f - bounds.getX(), 0);
                        numericGlyphs.addGlyphArrangement (digit);
                        numericWidth += digitWidth;
                        ++i;
                    }
                    else
                    {
                        const int runStart = i++;
                        while (i < label.length() && !(label[i] >= '0' && label[i] <= '9'))
                            ++i;
                        const auto run = label.substring (runStart, i);
                        const auto& runFont = runStart >= label.length() - suffix.length() ? suffixFont : labelFont;
                        numericGlyphs.addLineOfText (runFont, run, numericWidth, 0);
                        numericWidth += juce::GlyphArrangement::getStringWidth (runFont, run);
                    }
                }
            }
            g.setColour (ink);
            const float labelScale = insetFooterArtwork && numericWidth > 0
                ? juce::jlimit (0.0f, 1.0f, (r.getWidth() - 4.0f) / numericWidth) : 1.0f;
            numericGlyphs.draw (g, juce::AffineTransform::scale (labelScale)
                .translated (r.getCentreX() - numericWidth * labelScale * 0.5f, r.getCentreY() + numericBaseline * labelScale));
        }
        void resized() override
        {
            const bool insetFooterArtwork = static_cast<bool> (getProperties()["insetFooterArtwork"]);
            input.setBounds (valueFaceBounds().toNearestInt());
            input.applyFontToAllText (font (insetFooterArtwork ? valueFontSize * footerArtworkScale : valueFontSize, inlineTextDisplay));
        }
        void focusGained (FocusChangeType) override { repaint(); }
        void focusLost (FocusChangeType) override { repaint(); }
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { repaint(); }
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (dragging && dragPointer != e.source.getIndex()) return;
            dragPointer = e.source.getIndex();
            endWheelGesture();
            if (!isEnabled())
                return;
            if (e.mods.isPopupMenu())
            {
                if (onContextMenu)
                {
                    onContextMenu();
                    return;
                }
                if (onBegin)
                    onBegin();
                update (resetValue);
                if (onEnd)
                    onEnd();
                return;
            }
            if (isShowing())
                grabKeyboardFocus();
            const bool touchOrPen = e.source.isTouch() || e.source.isPen();
            distanceDragged = {};
            start = value;
            draggingHorizontally = horizontalAdjustment || (horizontalDragOnTouch && touchOrPen);
            const int dragRange = dragRangeOverride > 0 ? dragRangeOverride : maximum - minimum;
            if (dragAcrossFullRange)
            {
                const auto face = valueFaceBounds();
                const float extent = draggingHorizontally ? face.getWidth() : face.getHeight();
                unitsPerDragPoint = static_cast<float> (dragRange) / juce::jmax (1.0f, extent);
            }
            dragging = true;
            if (onBegin)
                onBegin();
            if (onContextMenu && touchOrPen)
                startTimer (450);
            repaint();
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragging && dragPointer == e.source.getIndex())
            {
                if (e.getDistanceFromDragStart() > 4)
                    stopTimer();
                const auto movement = e.position - e.mouseDownPosition;
                const float distance = distanceDragged.update (draggingHorizontally ? movement.x : -movement.y, e);
                if (dragAcrossFullRange)
                {
                    update (start + juce::roundToInt (distance * unitsPerDragPoint));
                    return;
                }
                const auto delta = juce::roundToInt (distance);
                if (std::abs (delta) > 4)
                {
                    const float beyondThreshold = static_cast<float> (std::abs (delta)) - 4.0f;
                    const int offset = static_cast<int> (std::floor (beyondThreshold / sensitivity + 0.5f));
                    update (start + (delta < 0 ? -offset : offset));
                }
                else if (draggingHorizontally || horizontalDragOnTouch)
                    update (start);
            }
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (!dragging || dragPointer != e.source.getIndex())
                return;
            stopTimer();
            dragging = false;
            if (onEnd)
                onEnd();
            if (e.getDistanceFromDragStart() < 3 && onClick)
                onClick();
            repaint();
        }
        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (onContextMenu && e.mods.isPopupMenu())
                return;
            if (onDoubleClick)
            {
                if (isEnabled() && e.mods.isLeftButtonDown() && !e.mods.isPopupMenu())
                {
                    endWheelGesture();
                    onDoubleClick();
                }
                return;
            }
            if (gestureOnly || !isEnabled())
                return;
            endWheelGesture();
            dragging = false;
            if (onEnd)
                onEnd();
            input.setInputRestrictions (12, displayDecimalPlaces > 0 ? "-0123456789." : "-0123456789");
            input.setText (valueText (value), false);
            setTextEditing (true);
            if (input.isShowing())
                input.grabKeyboardFocus();
            input.selectAll();
        }
        void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& w) override
        {
            const int delta = wheelSteps.read (event, w, maximum - minimum > 16 ? 5 : 1);
            if (!isEnabled() || dragging || isTextEditing() || delta == 0)
                return;
            // A trackpad scroll arrives as many ticks: keep them in one undo step and host gesture.
            if (!wheeling)
            {
                if (onBegin)
                    onBegin();
                wheeling = true;
                pendingWheel = this;
            }
            update (value + delta);
            startTimer (wheelGestureIdleMs);
        }
        /** Closes a pending scroll-wheel gesture now instead of after the idle timeout. */
        void endWheelGesture()
        {
            stopTimer();
            if (!wheeling)
                return;
            wheeling = false;
            if (pendingWheel == this)
                pendingWheel = nullptr;
            if (onEnd)
                onEnd();
        }
        /** Any new edit gesture must close an idle scroll first, or the two would share one undo step. */
        static void endPendingWheelGesture()
        {
            if (auto* control = pendingWheel.getComponent())
                control->endWheelGesture();
        }
        bool isWheelGestureActive() const { return wheeling; }
        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
        {
            class Value : public juce::AccessibilityRangedNumericValueInterface
            {
            public:
                explicit Value (ValueControl& c) : control (c) {}
                bool isReadOnly() const override { return !control.isEnabled(); }
                double getCurrentValue() const override { return control.displayedValue (control.value); }
                void setValue (double v) override
                {
                    if (control.isEnabled())
                    {
                        control.endWheelGesture();
                        if (control.onBegin)
                            control.onBegin();
                        control.update (control.valueFromDisplay (v), true);
                        if (control.onEnd)
                            control.onEnd();
                    }
                }
                AccessibleValueRange getRange() const override { return { { control.displayedValue (control.minimum), control.displayedValue (control.maximum) }, control.displayScale }; }

            private:
                ValueControl& control;
            };
            return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider, juce::AccessibilityActions {}, juce::AccessibilityHandler::Interfaces { std::make_unique<Value> (*this) });
        }
        bool keyPressed (const juce::KeyPress& k) override
        {
            if (isEnabled() && onContextMenu && k.getKeyCode() == juce::KeyPress::F10Key && k.getModifiers().isShiftDown())
            {
                endWheelGesture();
                onContextMenu();
                return true;
            }
            const int increaseKey = horizontalAdjustment ? juce::KeyPress::rightKey : juce::KeyPress::upKey;
            const int decreaseKey = horizontalAdjustment ? juce::KeyPress::leftKey : juce::KeyPress::downKey;
            const bool increase = k == increaseKey || (horizontalDragOnTouch && k == juce::KeyPress::rightKey);
            const bool decrease = k == decreaseKey || (horizontalDragOnTouch && k == juce::KeyPress::leftKey);
            if (increase || decrease)
            {
                endWheelGesture();
                if (onBegin)
                    onBegin();
                update (value + (increase ? 1 : -1));
                if (onEnd)
                    onEnd();
                return true;
            }
            return false;
        }

    private:
        WheelSteps wheelSteps;
        static constexpr int wheelGestureIdleMs = 350;
        juce::TextEditor input;
        static inline juce::Component::SafePointer<ValueControl> pendingWheel;
        juce::GlyphArrangement numericGlyphs;
        juce::String numericText;
        int numericSlots = -1;
        float numericFontSize = 0, numericWidth = 0, numericBaseline = 0;
        float numericSuffixScale = 1.0f;
        bool layerHighlighted = false;
        bool inlineTextDisplay = false;
        std::optional<juce::Colour> highlightAccent;
        bool dragging = false, wheeling = false;
        int dragPointer = -1;
        DragDistance distanceDragged;
       #if JUCE_IOS
        bool draggingHorizontally = true;
       #else
        bool draggingHorizontally = false;
       #endif
        int start = 0;
        float unitsPerDragPoint = 0.0f;
        bool isTextEditing() const { return input.isVisible() && !input.isReadOnly(); }
        void setTextEditing (bool editing)
        {
            if (inlineTextDisplay)
            {
                input.setReadOnly (!editing);
                input.setInterceptsMouseClicks (editing, editing);
                input.setWantsKeyboardFocus (editing);
                input.setAccessible (editing);
                if (!editing)
                {
                    input.setText (valueText (value), false);
                    input.setHighlightedRegion ({});
                    if (input.hasKeyboardFocus (false))
                        grabKeyboardFocus();
                }
            }
            input.setVisible (editing || inlineTextDisplay);
            repaint();
        }
        void timerCallback() override
        {
            if (!dragging)
            {
                endWheelGesture();
                return;
            }
            stopTimer();
            if (!isShowing() || !isEnabled() || !onContextMenu)
                return;
            dragging = false;
            if (onEnd)
                onEnd();
            repaint();
            onContextMenu();
        }
        void update (int next, bool explicitEntry = false)
        {
            next = juce::jlimit (minimum, maximum, next);
            if (value != next || (explicitEntry && mixed))
            {
                value = next;
                mixed = false;
                if (inlineTextDisplay)
                    input.setText (valueText (value), false);
                if (onChange)
                    onChange (next);
                repaint();
            }
        }
        void acceptInput()
        {
            const int next = valueFromDisplay (input.getText().getDoubleValue());
            setTextEditing (false);
            endWheelGesture();
            if (onBegin)
                onBegin();
            update (next, true);
            if (onEnd)
                onEnd();
        }
    };
}
