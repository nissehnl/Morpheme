#pragma once

#include "Theme.h"
#include "../PluginProcessor.h"

namespace morpheme::ui
{
    using namespace juce;
    using APVTS = AudioProcessorValueTreeState;

    inline void drawCaps (Graphics& g, const String& text, Rectangle<int> r, Justification j = Justification::centredLeft,
                          Colour c = colours::muted, float size = 9.5f)
    {
        g.setFont (Fonts::get().caps (size));
        g.setColour (c);
        g.drawText (text.toUpperCase(), r, j, false);
    }

    /** Section heading with a hairline running to the right. */
    inline void drawSectionTitle (Graphics& g, const String& text, Rectangle<int> r)
    {
        g.setFont (Fonts::get().caps (9.5f));
        g.setColour (colours::dim);
        g.drawText (text.toUpperCase(), r.withHeight (14), Justification::centredLeft, false);
        const int tw = (int) GlyphArrangement::getStringWidth (g.getCurrentFont(), text.toUpperCase()) + 10;
        g.setColour (colours::line (0.07f));
        g.drawHorizontalLine (r.getY() + 7, (float) (r.getX() + tw), (float) r.getRight());
    }

    //==========================================================================
    /** Rotary control bound to an APVTS parameter, caption above, value below. */
    class Knob final : public Component, private AudioProcessorParameter::Listener, private AsyncUpdater
    {
    public:
        Knob (APVTS& state, const String& paramId, String caption, bool isBipolar = false)
            : param (*state.getParameter (paramId)), title (std::move (caption))
        {
            slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
            slider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
            slider.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
            slider.setMouseDragSensitivity (200);
            slider.getProperties().set ("bipolar", isBipolar);
            addAndMakeVisible (slider);
            attachment = std::make_unique<APVTS::SliderAttachment> (state, paramId, slider);
            slider.setDoubleClickReturnValue (true, (double) param.convertFrom0to1 (param.getDefaultValue()));
            param.addListener (this);
        }
        ~Knob() override { param.removeListener (this); }

        void setTooltip (const String& t) { slider.setTooltip (t); }

        void paint (Graphics& g) override
        {
            auto r = getLocalBounds();
            drawCaps (g, title, r.removeFromTop (16), Justification::centred);
            g.setFont (Fonts::get().make (Weight::medium, 12.5f));
            g.setColour (slider.isMouseOverOrDragging() ? colours::fg : colours::fg.withAlpha (0.8f));
            g.drawText (param.getCurrentValueAsText(), r.removeFromBottom (18), Justification::centred, false);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            r.removeFromTop (17);
            r.removeFromBottom (19);
            const int s = jmin (r.getWidth(), r.getHeight(), 46);
            slider.setBounds (r.withSizeKeepingCentre (s, s));
        }

    private:
        void parameterValueChanged (int, float) override { triggerAsyncUpdate(); }
        void parameterGestureChanged (int, bool) override {}
        void handleAsyncUpdate() override { repaint(); }

        RangedAudioParameter& param;
        Slider slider;
        std::unique_ptr<APVTS::SliderAttachment> attachment;
        String title;
    };

    //==========================================================================
    /** Caption + combo box bound to a choice parameter. */
    class ChoiceBox final : public Component
    {
    public:
        ChoiceBox (APVTS& state, const String& paramId, String caption) : title (std::move (caption))
        {
            if (auto* c = dynamic_cast<AudioParameterChoice*> (state.getParameter (paramId)))
                box.addItemList (c->choices, 1);
            addAndMakeVisible (box);
            attachment = std::make_unique<APVTS::ComboBoxAttachment> (state, paramId, box);
        }
        void setTooltip (const String& t) { box.setTooltip (t); }
        void paint (Graphics& g) override { drawCaps (g, title, getLocalBounds().removeFromTop (14)); }
        void resized() override { box.setBounds (getLocalBounds().withTrimmedTop (17)); }

    private:
        String title;
        ComboBox box;
        std::unique_ptr<APVTS::ComboBoxAttachment> attachment;
    };

    //==========================================================================
    /** Rotary control for values outside the APVTS (per-slice parameters). */
    class ValueKnob final : public Component, public SettableTooltipClient
    {
    public:
        ValueKnob (String caption, double min, double max, double interval, double def,
                   std::function<String (double)> formatter, bool isBipolar = false, double skewCentre = 0.0)
            : title (std::move (caption)), fmt (std::move (formatter)), defaultValue (def)
        {
            slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
            slider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
            slider.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
            slider.setMouseDragSensitivity (180);
            slider.setRange (min, max, interval);
            if (skewCentre > 0.0) slider.setSkewFactorFromMidPoint (skewCentre);
            slider.setValue (def, dontSendNotification);
            slider.setDoubleClickReturnValue (true, def);
            slider.getProperties().set ("bipolar", isBipolar);
            slider.onDragStart = [this] { dragging = true; };
            slider.onDragEnd = [this] { dragging = false; if (onChange) onChange (slider.getValue(), false); };
            slider.onValueChange = [this]
            {
                repaint();
                if (! silent && onChange) onChange (slider.getValue(), dragging);
            };
            addAndMakeVisible (slider);
        }

        /** (value, stillDragging). stillDragging = false marks the end of a gesture. */
        std::function<void (double, bool)> onChange;
        std::function<void()> onLockToggle;

        void setValue (double v)
        {
            if (dragging) return;
            const ScopedValueSetter<bool> s (silent, true);
            slider.setValue (v, sendNotificationSync);
            repaint();
        }
        double getValue() const { return slider.getValue(); }

        void setLockable (bool l) { lockable = l; repaint(); }
        void setLocked (bool l) { if (locked != l) { locked = l; repaint(); } }
        void setTooltip (const String& t) override { SettableTooltipClient::setTooltip (t); slider.setTooltip (t); }
        void setEnabledLook (bool e) { slider.setEnabled (e); slider.setAlpha (e ? 1.0f : 0.35f); repaint(); }

        void paint (Graphics& g) override
        {
            auto r = getLocalBounds();
            auto top = r.removeFromTop (16);
            drawCaps (g, title, top, Justification::centred, locked ? colours::accent : colours::muted);
            g.setFont (Fonts::get().make (Weight::medium, 12.5f));
            g.setColour (slider.isEnabled() ? (slider.isMouseOverOrDragging() ? colours::fg : colours::fg.withAlpha (0.8f)) : colours::dim);
            g.drawText (fmt ? fmt (slider.getValue()) : String (slider.getValue(), 2), r.removeFromBottom (18), Justification::centred, false);
            if (lockable && (locked || isMouseOver (true)))
            {
                g.setColour (locked ? colours::accent : colours::dim);
                g.fillPath (icons::lock (lockArea().toFloat(), locked));
            }
        }

        void resized() override
        {
            auto r = getLocalBounds();
            r.removeFromTop (17);
            r.removeFromBottom (19);
            const int s = jmin (r.getWidth(), r.getHeight(), 44);
            slider.setBounds (r.withSizeKeepingCentre (s, s));
        }

        void mouseEnter (const MouseEvent&) override { repaint(); }
        void mouseExit (const MouseEvent&) override { repaint(); }
        void mouseUp (const MouseEvent& e) override
        {
            if (lockable && lockArea().expanded (3).contains (e.getPosition()) && onLockToggle) onLockToggle();
        }

    private:
        Rectangle<int> lockArea() const { return { getWidth() - 14, getHeight() / 2 - 22, 12, 12 }; }

        Slider slider;
        String title;
        std::function<String (double)> fmt;
        double defaultValue;
        bool dragging = false, silent = false, lockable = false, locked = false;
    };

    //==========================================================================
    /** Small flat button that draws a path icon. */
    class IconButton final : public Button
    {
    public:
        using Painter = std::function<void (Graphics&, Rectangle<float>, Colour)>;
        IconButton (const String& name, Painter p) : Button (name), painter (std::move (p))
        {
            setMouseCursor (MouseCursor::PointingHandCursor);
        }
        bool framed = true;
        Colour onColour = colours::accent;

        void paintButton (Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            if (framed)
            {
                g.setColour (down ? colours::raisedHi.brighter (0.05f) : (over ? colours::raisedHi : colours::raised));
                g.fillRoundedRectangle (r, 4.0f);
                g.setColour (colours::line (over ? 0.2f : 0.12f));
                g.drawRoundedRectangle (r, 4.0f, 1.0f);
            }
            const Colour c = ! isEnabled() ? colours::dim : (getToggleState() ? onColour : (over ? colours::fg : colours::muted));
            painter (g, r.reduced (r.getHeight() * 0.2f), c);
        }

    private:
        Painter painter;
    };

    //==========================================================================
    /** Pill-shaped toggle; state through callbacks (no parameter needed). */
    class Pill final : public Component, public SettableTooltipClient
    {
    public:
        explicit Pill (String text, Colour dotColour = colours::accent) : label (std::move (text)), dot (dotColour)
        {
            setMouseCursor (MouseCursor::PointingHandCursor);
        }
        std::function<void()> onClick;
        bool on = false;
        bool showDot = true;

        void setOn (bool v) { if (on != v) { on = v; repaint(); } }

        void paint (Graphics& g) override
        {
            using namespace colours;
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            const float rad = r.getHeight() * 0.5f;
            if (on)
            {
                g.setColour (fg);
                g.fillRoundedRectangle (r, rad);
            }
            else
            {
                g.setColour (isMouseOver() ? raisedHi : raised);
                g.fillRoundedRectangle (r, rad);
                g.setColour (line (0.14f));
                g.drawRoundedRectangle (r, rad, 1.0f);
            }
            float textLeft = 0.0f;
            if (showDot)
            {
                const float d = 6.0f;
                g.setColour (on ? dot : dot.withAlpha (0.45f));
                g.fillEllipse (r.getX() + 10.0f, r.getCentreY() - d * 0.5f, d, d);
                textLeft = 14.0f;
            }
            g.setColour (on ? bg : fg.withAlpha (0.8f));
            g.setFont (Fonts::get().caps (9.5f));
            g.drawText (label.toUpperCase(), r.withTrimmedLeft (textLeft), Justification::centred, false);
        }

        void mouseUp (const MouseEvent& e) override
        {
            if (getLocalBounds().contains (e.getPosition()) && onClick) onClick();
        }
        void mouseEnter (const MouseEvent&) override { repaint(); }
        void mouseExit (const MouseEvent&) override { repaint(); }

    private:
        String label;
        Colour dot;
    };

    //==========================================================================
    /** Pill toggle bound to a bool parameter. */
    class ParamPill final : public Component, public SettableTooltipClient, private AudioProcessorParameter::Listener, private AsyncUpdater
    {
    public:
        ParamPill (APVTS& state, const String& paramId, String text) : param (*state.getParameter (paramId)), pill (std::move (text))
        {
            param.addListener (this);
            addAndMakeVisible (pill);
            pill.setInterceptsMouseClicks (false, false);
            pill.setOn (param.getValue() > 0.5f);
            setMouseCursor (MouseCursor::PointingHandCursor);
        }
        ~ParamPill() override { param.removeListener (this); }
        void resized() override { pill.setBounds (getLocalBounds()); }
        void mouseUp (const MouseEvent& e) override
        {
            if (! getLocalBounds().contains (e.getPosition())) return;
            param.beginChangeGesture();
            param.setValueNotifyingHost (param.getValue() > 0.5f ? 0.0f : 1.0f);
            param.endChangeGesture();
        }

    private:
        void parameterValueChanged (int, float) override { triggerAsyncUpdate(); }
        void parameterGestureChanged (int, bool) override {}
        void handleAsyncUpdate() override { pill.setOn (param.getValue() > 0.5f); }
        RangedAudioParameter& param;
        Pill pill;
    };

    //==========================================================================
    /** Compact horizontal slider with caption on the left and value on the right. */
    class MiniSlider final : public Component, public SettableTooltipClient
    {
    public:
        MiniSlider (String caption, double min, double max, double interval, std::function<String (double)> formatter)
            : title (std::move (caption)), fmt (std::move (formatter))
        {
            slider.setSliderStyle (Slider::LinearHorizontal);
            slider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
            slider.setRange (min, max, interval);
            slider.onValueChange = [this] { repaint(); if (! silent && onChange) onChange (slider.getValue(), dragging); };
            slider.onDragStart = [this] { dragging = true; };
            slider.onDragEnd = [this] { dragging = false; if (onChange) onChange (slider.getValue(), false); };
            addAndMakeVisible (slider);
        }
        std::function<void (double, bool)> onChange;
        int captionWidth = 70, valueWidth = 44;

        void setValue (double v) { if (dragging) return; const ScopedValueSetter<bool> s (silent, true); slider.setValue (v, sendNotificationSync); }
        double getValue() const { return slider.getValue(); }
        void setTint (Colour c) { slider.setColour (Slider::trackColourId, c); }
        void setDoubleClickReturn (double v) { slider.setDoubleClickReturnValue (true, v); }
        void setTooltip (const String& t) override { SettableTooltipClient::setTooltip (t); slider.setTooltip (t); }

        void paint (Graphics& g) override
        {
            auto r = getLocalBounds();
            if (captionWidth > 0) drawCaps (g, title, r.removeFromLeft (captionWidth));
            g.setFont (Fonts::get().make (Weight::medium, 12.0f));
            g.setColour (colours::fg.withAlpha (0.8f));
            if (valueWidth > 0) g.drawText (fmt ? fmt (slider.getValue()) : String (slider.getValue()), r.removeFromRight (valueWidth), Justification::centredRight, false);
        }
        void resized() override
        {
            auto r = getLocalBounds();
            r.removeFromLeft (captionWidth);
            r.removeFromRight (valueWidth + 4);
            slider.setBounds (r);
        }

    private:
        Slider slider;
        String title;
        std::function<String (double)> fmt;
        bool dragging = false, silent = false;
    };

    //==========================================================================
    /** Simple tab strip: caps labels with an accent underline. */
    class TabStrip final : public Component
    {
    public:
        explicit TabStrip (StringArray names) : tabs (std::move (names)) { setMouseCursor (MouseCursor::PointingHandCursor); }
        std::function<void (int)> onChange;
        int current = 0;

        void setCurrent (int i) { if (i != current) { current = i; repaint(); if (onChange) onChange (i); } }

        void paint (Graphics& g) override
        {
            int x = 0;
            for (int i = 0; i < tabs.size(); ++i)
            {
                const auto f = Fonts::get().caps (10.5f);
                const int w = (int) GlyphArrangement::getStringWidth (f, tabs[i].toUpperCase()) + 2;
                g.setFont (f);
                g.setColour (i == current ? colours::fg : (i == hover ? colours::fg.withAlpha (0.75f) : colours::muted));
                g.drawText (tabs[i].toUpperCase(), x, 0, w, getHeight() - 4, Justification::centredLeft, false);
                if (i == current)
                {
                    g.setColour (colours::accent);
                    g.fillRect (x, getHeight() - 2, w, 2);
                }
                bounds.set (i, Range<int> (x, x + w));
                x += w + 26;
            }
        }
        void mouseMove (const MouseEvent& e) override { const int h = indexAt (e.x); if (h != hover) { hover = h; repaint(); } }
        void mouseExit (const MouseEvent&) override { hover = -1; repaint(); }
        void mouseUp (const MouseEvent& e) override { const int i = indexAt (e.x); if (i >= 0) setCurrent (i); }

    private:
        int indexAt (int x) const
        {
            for (int i = 0; i < bounds.size(); ++i) if (bounds[i].contains (x)) return i;
            return -1;
        }
        StringArray tabs;
        Array<Range<int>> bounds;
        int hover = -1;
    };

    //==========================================================================
    /** A handle the user drags out of the plugin to drop a rendered file into the host. */
    class DragOutButton final : public Component, public SettableTooltipClient
    {
    public:
        DragOutButton (String text, std::function<File()> makeFile) : label (std::move (text)), make (std::move (makeFile))
        {
            setMouseCursor (MouseCursor::DraggingHandCursor);
        }

        void paint (Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (isMouseOver() ? colours::raisedHi : colours::raised);
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (colours::line (isMouseOver() ? 0.2f : 0.12f));
            g.drawRoundedRectangle (r, 4.0f, 1.0f);
            g.setColour (colours::muted);
            g.fillPath (icons::dragGrip (r.removeFromLeft (22.0f)));
            g.setFont (Fonts::get().caps (9.5f));
            g.setColour (colours::fg.withAlpha (0.85f));
            g.drawText (label.toUpperCase(), r.withTrimmedRight (6.0f), Justification::centred, false);
        }
        void mouseEnter (const MouseEvent&) override { repaint(); }
        void mouseExit (const MouseEvent&) override { repaint(); }
        void mouseDrag (const MouseEvent& e) override
        {
            if (started || e.getDistanceFromDragStart() < 6) return;
            started = true;
            const File f = make();
            if (f.existsAsFile())
                DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this, [this] { started = false; });
            else
                started = false;
        }
        void mouseUp (const MouseEvent&) override { started = false; }

    private:
        String label;
        std::function<File()> make;
        bool started = false;
    };

    //==========================================================================
    inline String semitoneText (double v)
    {
        const int i = (int) std::round (v);
        return (i > 0 ? "+" : "") + String (i) + " st";
    }
    inline String percentText (double v) { return String (roundToInt (v * 100.0)) + " %"; }
    inline String msText (double v) { return v < 10.0 ? String (v, 1) + " ms" : String (roundToInt (v)) + " ms"; }
}
