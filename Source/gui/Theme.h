#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "BinaryData.h"

namespace morpheme::ui
{
    using namespace juce;

    namespace colours
    {
        inline const Colour bg       { 0xff121211 };
        inline const Colour panel    { 0xff191917 };
        inline const Colour raised   { 0xff21211e };
        inline const Colour raisedHi { 0xff2a2a26 };
        inline const Colour fg       { 0xffe9e7df };
        inline const Colour muted    { 0xff8e8d85 };
        inline const Colour dim      { 0xff5a5952 };
        inline const Colour accent   { 0xffe0735f };
        inline Colour line (float a = 0.10f) { return fg.withAlpha (a); }

        // slice classes: muted tones that sit with the paper/ink palette
        inline const Colour vowel     { 0xffd8c6a1 };
        inline const Colour fricative { 0xff8fb0c4 };
        inline const Colour plosive   { 0xffe0735f };
        inline const Colour breath    { 0xff9cb398 };
        inline const Colour silence   { 0xff5a5952 };

        inline Colour forClass (int cls)
        {
            switch (cls)
            {
                case 0: return vowel;
                case 1: return fricative;
                case 2: return plosive;
                case 3: return breath;
                default: return silence;
            }
        }
    }

    //==========================================================================
    namespace icons
    {
        inline Path lock (Rectangle<float> r, bool closed)
        {
            Path p;
            const float w = jmin (r.getWidth(), r.getHeight());
            auto b = r.withSizeKeepingCentre (w * 0.62f, w * 0.44f).translated (0.0f, w * 0.14f);
            p.addRoundedRectangle (b, w * 0.06f);
            const float sx = b.getX() + b.getWidth() * 0.22f, ex = b.getRight() - b.getWidth() * 0.22f;
            const float top = b.getY() - w * 0.24f;
            Path sh;
            sh.startNewSubPath (sx, b.getY());
            sh.lineTo (sx, top + w * 0.1f);
            sh.quadraticTo (sx, top, (sx + ex) * 0.5f, top);
            sh.quadraticTo (ex, top, ex, top + w * 0.1f);
            sh.lineTo (ex, closed ? b.getY() : top + w * 0.16f);
            PathStrokeType (w * 0.09f, PathStrokeType::curved, PathStrokeType::rounded).createStrokedPath (sh, sh);
            if (! closed) sh.applyTransform (AffineTransform::translation (w * 0.18f, -w * 0.02f));
            p.addPath (sh);
            return p;
        }

        inline void die (Graphics& g, Rectangle<float> r, Colour c, int face = 5)
        {
            const float w = jmin (r.getWidth(), r.getHeight());
            auto b = r.withSizeKeepingCentre (w, w);
            g.setColour (c);
            g.drawRoundedRectangle (b.reduced (w * 0.08f), w * 0.2f, jmax (1.0f, w * 0.08f));
            const float d = w * 0.18f;
            auto pip = [&] (float fx, float fy) { g.fillEllipse (b.getX() + b.getWidth() * fx - d * 0.5f, b.getY() + b.getHeight() * fy - d * 0.5f, d, d); };
            if (face % 2 == 1) pip (0.5f, 0.5f);
            if (face >= 2) { pip (0.3f, 0.3f); pip (0.7f, 0.7f); }
            if (face >= 4) { pip (0.7f, 0.3f); pip (0.3f, 0.7f); }
            if (face == 6) { pip (0.3f, 0.5f); pip (0.7f, 0.5f); }
        }

        inline Path undo (Rectangle<float> r, bool redo)
        {
            const float w = jmin (r.getWidth(), r.getHeight());
            const auto c = r.getCentre();
            Path p;
            p.addCentredArc (c.x, c.y + w * 0.08f, w * 0.28f, w * 0.26f, 0.0f, -MathConstants<float>::pi * 0.62f, MathConstants<float>::pi * 0.55f, true);
            Path s;
            PathStrokeType (w * 0.085f, PathStrokeType::curved, PathStrokeType::rounded).createStrokedPath (s, p);
            const float ax = c.x - w * 0.25f, ay = c.y - w * 0.12f;
            Path head;
            head.addTriangle (ax - w * 0.14f, ay - w * 0.02f, ax + w * 0.1f, ay - w * 0.16f, ax + w * 0.06f, ay + w * 0.12f);
            s.addPath (head);
            if (redo) s.applyTransform (AffineTransform::scale (-1.0f, 1.0f, c.x, c.y));
            return s;
        }

        inline Path chevronDown (Rectangle<float> r)
        {
            const auto c = r.getCentre();
            Path p;
            p.startNewSubPath (c.x - 4.0f, c.y - 2.0f);
            p.lineTo (c.x, c.y + 2.0f);
            p.lineTo (c.x + 4.0f, c.y - 2.0f);
            return p;
        }

        inline Path dragGrip (Rectangle<float> r)
        {
            Path p;
            const auto c = r.getCentre();
            for (int i = -1; i <= 1; ++i)
                for (int j = 0; j < 2; ++j)
                    p.addEllipse (c.x - 3.5f + j * 5.0f, c.y + i * 4.5f - 1.1f, 2.2f, 2.2f);
            return p;
        }
    }

    enum class Weight { regular, medium, semibold, bold };

    class Fonts
    {
    public:
        static Fonts& get()
        {
            static Fonts f;
            return f;
        }

        Font make (Weight w, float height, float kerning = 0.0f) const
        {
            Typeface::Ptr tf = regular;
            switch (w)
            {
                case Weight::regular:  tf = regular; break;
                case Weight::medium:   tf = medium; break;
                case Weight::semibold: tf = semibold; break;
                case Weight::bold:     tf = bold; break;
            }
            return Font (FontOptions (tf).withHeight (height).withKerningFactor (kerning));
        }

        /** Small capitals style label: uppercase, tracked out. */
        Font caps (float height = 10.5f) const { return make (Weight::semibold, height, 0.12f); }

        Typeface::Ptr regular, medium, semibold, bold;

    private:
        Fonts()
        {
            regular  = Typeface::createSystemTypefaceFor (BinaryData::InterRegular_ttf,  BinaryData::InterRegular_ttfSize);
            medium   = Typeface::createSystemTypefaceFor (BinaryData::InterMedium_ttf,   BinaryData::InterMedium_ttfSize);
            semibold = Typeface::createSystemTypefaceFor (BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize);
            bold     = Typeface::createSystemTypefaceFor (BinaryData::InterBold_ttf,     BinaryData::InterBold_ttfSize);
        }
    };

    //==========================================================================
    class MorphemeLookAndFeel : public LookAndFeel_V4
    {
    public:
        MorphemeLookAndFeel()
        {
            using namespace colours;
            setDefaultSansSerifTypeface (Fonts::get().regular);

            setColour (ResizableWindow::backgroundColourId, bg);
            setColour (PopupMenu::backgroundColourId, raised);
            setColour (PopupMenu::textColourId, fg);
            setColour (PopupMenu::highlightedBackgroundColourId, raisedHi);
            setColour (PopupMenu::highlightedTextColourId, fg);
            setColour (PopupMenu::headerTextColourId, muted);
            setColour (ComboBox::textColourId, fg);
            setColour (ComboBox::backgroundColourId, raised);
            setColour (ComboBox::outlineColourId, line (0.12f));
            setColour (ComboBox::arrowColourId, muted);
            setColour (TooltipWindow::backgroundColourId, raised);
            setColour (TooltipWindow::textColourId, fg);
            setColour (TooltipWindow::outlineColourId, line (0.15f));
            setColour (Label::textColourId, fg);
        }

        // ---- rotary ---------------------------------------------------------
        void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                               float startAngle, float endAngle, Slider& s) override
        {
            using namespace colours;
            const bool hero    = (bool) s.getProperties().getWithDefault ("hero", false);
            const bool bipolar = (bool) s.getProperties().getWithDefault ("bipolar", false);
            const bool hot     = s.isMouseOverOrDragging();

            auto area = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.0f);
            const float size = jmin (area.getWidth(), area.getHeight());
            const auto c = area.getCentre();
            const float rArc = size * 0.5f - (hero ? 7.0f : 3.0f);
            const float arcW = hero ? 3.0f : 2.0f;

            // tick marks (hero only)
            if (hero)
            {
                for (int i = 0; i <= 10; ++i)
                {
                    const float a = startAngle + (endAngle - startAngle) * (float) i / 10.0f;
                    const float r0 = rArc + 4.0f, r1 = rArc + (i % 5 == 0 ? 8.0f : 6.0f);
                    g.setColour (line (i % 5 == 0 ? 0.35f : 0.18f));
                    g.drawLine (c.x + r0 * std::sin (a), c.y - r0 * std::cos (a),
                                c.x + r1 * std::sin (a), c.y - r1 * std::cos (a), 1.0f);
                }
            }

            // track
            Path track;
            track.addCentredArc (c.x, c.y, rArc, rArc, 0.0f, startAngle, endAngle, true);
            g.setColour (line (0.10f));
            g.strokePath (track, PathStrokeType (arcW, PathStrokeType::curved, PathStrokeType::rounded));

            // value arc
            const float valueAngle = startAngle + pos * (endAngle - startAngle);
            const float fromAngle = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
            if (std::abs (valueAngle - fromAngle) > 0.001f)
            {
                Path arc;
                arc.addCentredArc (c.x, c.y, rArc, rArc, 0.0f, jmin (fromAngle, valueAngle), jmax (fromAngle, valueAngle), true);
                g.setColour (hero ? accent : fg.withAlpha (hot ? 1.0f : 0.85f));
                g.strokePath (arc, PathStrokeType (arcW, PathStrokeType::curved, PathStrokeType::rounded));
            }

            // body
            const float rBody = rArc - (hero ? 9.0f : 6.0f);
            g.setColour (raised);
            g.fillEllipse (c.x - rBody, c.y - rBody, rBody * 2.0f, rBody * 2.0f);
            g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.05f), c.x, c.y - rBody,
                                               Colours::transparentWhite, c.x, c.y + rBody, false));
            g.fillEllipse (c.x - rBody, c.y - rBody, rBody * 2.0f, rBody * 2.0f);
            g.setColour (line (hot ? 0.22f : 0.12f));
            g.drawEllipse (c.x - rBody, c.y - rBody, rBody * 2.0f, rBody * 2.0f, 1.0f);

            // pointer
            const float p0 = rBody * 0.35f, p1 = rBody * 0.82f;
            g.setColour (fg);
            g.drawLine (c.x + p0 * std::sin (valueAngle), c.y - p0 * std::cos (valueAngle),
                        c.x + p1 * std::sin (valueAngle), c.y - p1 * std::cos (valueAngle), hero ? 2.5f : 2.0f);
        }

        // ---- combo box ----------------------------------------------------------
        void drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box) override
        {
            using namespace colours;
            auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
            g.setColour (box.isMouseOver (true) ? raisedHi : raised);
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (line (box.hasKeyboardFocus (true) ? 0.25f : 0.12f));
            g.drawRoundedRectangle (r, 4.0f, 1.0f);

            // chevron
            const float cx = (float) w - 14.0f, cy = (float) h * 0.5f;
            Path p;
            p.startNewSubPath (cx - 4.0f, cy - 2.0f);
            p.lineTo (cx, cy + 2.0f);
            p.lineTo (cx + 4.0f, cy - 2.0f);
            g.setColour (muted);
            g.strokePath (p, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
        }

        Font getComboBoxFont (ComboBox&) override { return Fonts::get().make (Weight::medium, 13.5f); }

        void positionComboBoxText (ComboBox& box, Label& label) override
        {
            label.setBounds (1, 1, box.getWidth() - 26, box.getHeight() - 2);
            label.setFont (getComboBoxFont (box));
            label.setJustificationType (Justification::centredLeft);
            label.setBorderSize (BorderSize<int> (0, 10, 0, 0));
        }

        // ---- popup menu --------------------------------------------------------
        Font getPopupMenuFont() override { return Fonts::get().make (Weight::regular, 14.0f); }

        void drawPopupMenuBackground (Graphics& g, int w, int h) override
        {
            g.fillAll (colours::raised);
            g.setColour (colours::line (0.14f));
            g.drawRect (0, 0, w, h, 1);
        }

        void drawPopupMenuItem (Graphics& g, const Rectangle<int>& area, bool isSeparator, bool isActive,
                                bool isHighlighted, bool isTicked, bool hasSubMenu, const String& text,
                                const String& shortcut, const Drawable* icon, const Colour* textColour) override
        {
            using namespace colours;
            if (isSeparator)
            {
                g.setColour (line (0.10f));
                g.fillRect (area.reduced (8, 0).withHeight (1).withY (area.getCentreY()));
                return;
            }
            auto r = area.reduced (4, 1);
            if (isHighlighted && isActive)
            {
                g.setColour (raisedHi);
                g.fillRoundedRectangle (r.toFloat(), 3.0f);
            }
            if (isTicked)
            {
                g.setColour (accent);
                g.fillEllipse ((float) r.getX() + 8.0f, (float) r.getCentreY() - 3.0f, 6.0f, 6.0f);
            }
            g.setColour (isActive ? (isTicked ? fg : fg.withAlpha (0.88f)) : dim);
            g.setFont (getPopupMenuFont());
            g.drawText (text, r.withTrimmedLeft (24), Justification::centredLeft, true);
            ignoreUnused (hasSubMenu, shortcut, icon, textColour);
        }

        void getIdealPopupMenuItemSize (const String& text, bool isSeparator, int standardHeight, int& w, int& h) override
        {
            LookAndFeel_V4::getIdealPopupMenuItemSize (text, isSeparator, standardHeight, w, h);
            if (! isSeparator) h = 26;
            w += 16;
        }

        int getPopupMenuBorderSize() override { return 4; }

        // ---- tooltip -------------------------------------------------------------
        void drawTooltip (Graphics& g, const String& text, int w, int h) override
        {
            g.fillAll (colours::raised);
            g.setColour (colours::line (0.16f));
            g.drawRect (0, 0, w, h, 1);
            g.setColour (colours::fg);
            g.setFont (Fonts::get().make (Weight::regular, 13.0f));
            g.drawFittedText (text, Rectangle<int> (w, h).reduced (10, 6), Justification::centredLeft, 4);
        }

        Rectangle<int> getTooltipBounds (const String& text, Point<int> pos, Rectangle<int> parent) override
        {
            const auto f = Fonts::get().make (Weight::regular, 13.0f);
            const int w = jmin (320, (int) GlyphArrangement::getStringWidth (f, text) + 24);
            AttributedString as; as.append (text, f);
            TextLayout tl; tl.createLayout (as, (float) w - 20.0f);
            const int h = (int) tl.getHeight() + 14;
            return Rectangle<int> (pos.x - w / 2, pos.y + 18, w, h).constrainedWithin (parent);
        }
        // ---- buttons ---------------------------------------------------------------
        Font getTextButtonFont (TextButton&, int) override { return Fonts::get().caps (10.5f); }

        void drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down) override
        {
            using namespace colours;
            auto r = b.getLocalBounds().toFloat().reduced (0.5f);
            const bool on = b.getToggleState();
            const bool primary = (bool) b.getProperties().getWithDefault ("primary", false);
            const float rad = jmin (5.0f, r.getHeight() * 0.5f);
            if (primary || on)
            {
                g.setColour (primary ? (down ? accent.darker (0.15f) : (over ? accent.brighter (0.08f) : accent)) : fg);
                g.fillRoundedRectangle (r, rad);
                return;
            }
            g.setColour (down ? raisedHi.brighter (0.05f) : (over ? raisedHi : raised));
            g.fillRoundedRectangle (r, rad);
            g.setColour (line (over ? 0.20f : 0.12f));
            g.drawRoundedRectangle (r, rad, 1.0f);
        }

        void drawButtonText (Graphics& g, TextButton& b, bool, bool) override
        {
            using namespace colours;
            const bool inverted = b.getToggleState() || (bool) b.getProperties().getWithDefault ("primary", false);
            g.setFont (getTextButtonFont (b, b.getHeight()));
            g.setColour (! b.isEnabled() ? dim : (inverted ? bg : fg.withAlpha (0.9f)));
            g.drawText (b.getButtonText().toUpperCase(), b.getLocalBounds(), Justification::centred, false);
        }

        // ---- linear sliders (compact, hairline) --------------------------------------
        void drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float,
                               Slider::SliderStyle style, Slider& s) override
        {
            using namespace colours;
            if (style != Slider::LinearHorizontal && style != Slider::LinearBar)
            {
                LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, 0, 0, style, s);
                return;
            }
            const bool hot = s.isMouseOverOrDragging();
            const Colour tint = s.findColour (Slider::trackColourId);
            const float cy = (float) y + (float) h * 0.5f;
            const float x0 = (float) x + 3.0f, x1 = (float) (x + w) - 3.0f;
            g.setColour (line (0.12f));
            g.fillRoundedRectangle (x0, cy - 1.5f, x1 - x0, 3.0f, 1.5f);
            const bool bipolar = (bool) s.getProperties().getWithDefault ("bipolar", false);
            const float from = bipolar ? (x0 + x1) * 0.5f : x0;
            g.setColour (tint.isTransparent() ? fg.withAlpha (hot ? 0.95f : 0.75f) : tint);
            g.fillRoundedRectangle (jmin (from, pos), cy - 1.5f, std::abs (pos - from), 3.0f, 1.5f);
            g.setColour (fg);
            g.fillEllipse (pos - 5.0f, cy - 5.0f, 10.0f, 10.0f);
            g.setColour (bg);
            g.fillEllipse (pos - 2.0f, cy - 2.0f, 4.0f, 4.0f);
        }

        int getSliderThumbRadius (Slider&) override { return 5; }

        Label* createSliderTextBox (Slider& s) override
        {
            auto* l = LookAndFeel_V4::createSliderTextBox (s);
            l->setFont (Fonts::get().make (Weight::medium, 12.5f));
            l->setColour (Label::textColourId, colours::fg.withAlpha (0.85f));
            l->setColour (Label::backgroundColourId, Colours::transparentBlack);
            l->setColour (Label::outlineColourId, Colours::transparentBlack);
            l->setColour (TextEditor::backgroundColourId, colours::raised);
            l->setColour (TextEditor::textColourId, colours::fg);
            l->setColour (TextEditor::highlightColourId, colours::accent.withAlpha (0.35f));
            l->setColour (TextEditor::outlineColourId, colours::line (0.2f));
            l->setColour (TextEditor::focusedOutlineColourId, colours::line (0.3f));
            return l;
        }

        // ---- scrollbars -----------------------------------------------------------------
        void drawScrollbar (Graphics& g, ScrollBar&, int x, int y, int w, int h, bool vertical, int thumbStart, int thumbSize, bool over, bool) override
        {
            auto t = vertical ? Rectangle<int> (x, thumbStart, w, thumbSize) : Rectangle<int> (thumbStart, y, thumbSize, h);
            g.setColour (colours::line (over ? 0.25f : 0.14f));
            g.fillRoundedRectangle (t.toFloat().reduced (2.0f), 3.0f);
        }
    };
}
