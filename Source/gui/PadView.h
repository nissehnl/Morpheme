#pragma once

#include "WaveformView.h"

namespace morpheme::ui
{
    inline String noteName (int note) { return MidiMessage::getMidiNoteName (jlimit (0, 127, note), true, true, 3); }

    //==========================================================================
    /** 4x4 pads (16 per bank) or a keyboard: shows the slices mapped to MIDI notes. */
    class PadPanel final : public Component, public TooltipClient
    {
    public:
        PadPanel (MorphemeProcessor& p, PeakCache& c) : proc (p), cache (c)
        {
            for (int b = 0; b < 8; ++b)
            {
                auto* btn = bankButtons.add (new TextButton (String (b + 1)));
                btn->setClickingTogglesState (false);
                btn->onClick = [this, b] { bank = b; layoutButtons(); repaint(); };
                btn->setTooltip ("Pad bank " + String (b + 1) + " (pads " + String (b * 16 + 1) + "-" + String (b * 16 + 16) + ")");
                addChildComponent (btn);
            }
            padsButton.onClick = [this] { keysView = false; layoutButtons(); repaint(); };
            keysButton.onClick = [this] { keysView = true; layoutButtons(); repaint(); };
            padsButton.setTooltip ("Show slices as pads (16 per bank).");
            keysButton.setTooltip ("Show slices on a keyboard.");
            addAndMakeVisible (padsButton);
            addAndMakeVisible (keysButton);
            playing.fill (0.0f);
        }

        void refresh()
        {
            kit = proc.getKit();
            const int banks = jmax (1, (kit->numPads() + 15) / 16);
            if (bank >= banks) bank = banks - 1;
            // follow the selection
            const int pad = kit->padForSlice (proc.getSelectedSlice());
            if (pad >= 0 && ! keysView) bank = pad / 16;
            layoutButtons();
            repaint();
        }

        void tick()
        {
            std::array<float, kMaxPads> lv {};
            const auto& info = proc.getVoiceInfo();
            for (auto& v : info)
            {
                const int s = v.slice.load();
                if (s < 0) continue;
                const int pad = kit->padForSlice (s);
                if (pad >= 0) lv[(size_t) pad] = jmax (lv[(size_t) pad], jmin (1.0f, 0.4f + v.level.load() * 2.0f));
            }
            bool changed = false;
            for (int i = 0; i < kMaxPads; ++i)
            {
                const float nv = jmax (lv[(size_t) i], playing[(size_t) i] * 0.8f);
                if (std::abs (nv - playing[(size_t) i]) > 0.02f) changed = true;
                playing[(size_t) i] = nv < 0.03f ? 0.0f : nv;
            }
            if (changed) repaint (gridArea());
        }

        void paint (Graphics& g) override
        {
            drawSectionTitle (g, keysView ? "Keys" : "Pads", getLocalBounds().removeFromTop (14).withTrimmedRight (110));
            if (keysView) paintKeys (g); else paintPads (g);
        }

        void resized() override { layoutButtons(); }

        void mouseDown (const MouseEvent& e) override
        {
            const int pad = keysView ? keyAt (e.getPosition()) : padAt (e.getPosition());
            if (pad < 0) return;
            downPad = pad;
            const int root = rootNote();
            if (keysView)
            {
                proc.previewNote (root + pad, true);
                const int s = kit->sliceForPad (pad);
                if (s >= 0) proc.setSelectedSlice (s);
            }
            else
            {
                const int s = kit->sliceForPad (pad);
                if (s < 0) { downPad = -1; return; }
                proc.setSelectedSlice (s);
                proc.previewNote (root + pad, true, 0.3f + 0.7f * velocityAt (e.getPosition(), pad));
            }
            dragStarted = false;
        }

        void mouseDrag (const MouseEvent& e) override
        {
            if (downPad < 0 || keysView || dragStarted || e.getDistanceFromDragStart() < 8) return;
            dragStarted = true;
            proc.previewNote (rootNote() + downPad, false);
            const int s = kit->sliceForPad (downPad);
            downPad = -1;
            if (s < 0) return;
            const File f = proc.exportSliceWav (s);
            if (f.existsAsFile())
                DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
        }

        void mouseUp (const MouseEvent&) override
        {
            if (downPad >= 0) proc.previewNote (rootNote() + downPad, false);
            downPad = -1;
        }

        String getTooltip() override
        {
            return keysView ? "Click a key to play it. Keys without a slice are empty."
                            : "Click a pad to play its slice (lower = softer). Drag a pad into your DAW to export the slice as WAV.";
        }

    private:
        int rootNote() const { return (int) proc.apvts.getRawParameterValue (ParamID::rootNote)->load(); }

        Rectangle<int> gridArea() const { return getLocalBounds().withTrimmedTop (22).withTrimmedBottom (keysView ? 0 : 30); }

        Rectangle<int> padBounds (int i) const
        {
            auto a = gridArea();
            const int gap = 6;
            const int cw = (a.getWidth() - 3 * gap) / 4, ch = (a.getHeight() - 3 * gap) / 4;
            const int row = 3 - i / 4, col = i % 4;   // pad 1 bottom-left, like hardware
            return { a.getX() + col * (cw + gap), a.getY() + row * (ch + gap), cw, ch };
        }

        int padAt (Point<int> p) const
        {
            for (int i = 0; i < 16; ++i)
                if (padBounds (i).contains (p)) return bank * 16 + i;
            return -1;
        }

        float velocityAt (Point<int> p, int pad) const
        {
            const auto b = padBounds (pad % 16);
            return jlimit (0.0f, 1.0f, 1.0f - (float) (p.y - b.getY()) / (float) jmax (1, b.getHeight()));
        }

        void paintPads (Graphics& g)
        {
            using namespace colours;
            const int selected = proc.getSelectedSlice();
            const int root = rootNote();
            for (int i = 0; i < 16; ++i)
            {
                const int pad = bank * 16 + i;
                const int s = kit->sliceForPad (pad);
                auto r = padBounds (i).toFloat();
                const bool has = s >= 0;
                const float pl = playing[(size_t) pad];
                g.setColour (has ? raised : panel);
                g.fillRoundedRectangle (r, 5.0f);
                if (pl > 0.0f)
                {
                    g.setColour (accent.withAlpha (0.10f + 0.22f * pl));
                    g.fillRoundedRectangle (r, 5.0f);
                }
                g.setColour (has && s == selected ? fg.withAlpha (0.85f) : line (has ? 0.10f : 0.05f));
                g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, has && s == selected ? 1.5f : 1.0f);
                auto inner = r.reduced (8.0f, 6.0f);
                auto top = inner.removeFromTop (14.0f);
                g.setFont (Fonts::get().make (Weight::semibold, 11.5f));
                g.setColour (has ? fg.withAlpha (0.9f) : dim);
                g.drawText (String (pad + 1).paddedLeft ('0', 2), top, Justification::centredLeft, false);
                g.setFont (Fonts::get().make (Weight::regular, 10.0f));
                g.setColour (muted);
                g.drawText (noteName (root + pad), top, Justification::centredRight, false);
                if (! has) continue;

                const auto& sl = kit->slices[(size_t) s];
                const auto c = forClass ((int) sl.cls);
                // class strip
                g.setColour (c);
                g.fillRoundedRectangle (r.getX() + 1.0f, r.getBottom() - 4.0f, r.getWidth() - 2.0f, 3.0f, 1.5f);
                // mini waveform
                auto w = inner.withTrimmedBottom (4.0f);
                const float mid = w.getCentreY(), h = w.getHeight() * 0.5f;
                const double a = (double) sl.start, len = (double) sl.length();
                float peak = 0.0f;
                for (int x = 0; x < (int) w.getWidth(); ++x)
                    peak = jmax (peak, cache.range (a + len * x / w.getWidth(), a + len * (x + 1) / w.getWidth()).second);
                const float norm = peak > 1.0e-4f ? 0.95f / peak : 1.0f;
                g.setColour (c.withAlpha (0.75f));
                for (int x = 0; x < (int) w.getWidth(); ++x)
                {
                    const int sx = sl.p.reverse ? (int) w.getWidth() - 1 - x : x;
                    auto [mn, mx] = cache.range (a + len * sx / w.getWidth(), a + len * (sx + 1) / w.getWidth());
                    mn *= norm; mx *= norm;
                    g.fillRect (w.getX() + (float) x, mid - mx * h, 1.0f, jmax (1.0f, (mx - mn) * h));
                }
                // modifiers
                String mods;
                if (sl.p.pitchSemis != 0.0f) mods << (sl.p.pitchSemis > 0 ? "+" : "") << (int) sl.p.pitchSemis << " ";
                if (sl.p.reverse) mods << "REV ";
                if (sl.p.loop != LoopMode::Off) mods << "LOOP ";
                if (sl.locks != 0) mods << "L";
                if (mods.isNotEmpty())
                {
                    g.setFont (Fonts::get().caps (8.5f));
                    g.setColour (fg.withAlpha (0.7f));
                    g.drawText (mods.trim(), inner.removeFromBottom (12.0f).translated (0.0f, 2.0f), Justification::centredRight, false);
                }
            }
        }

        // ---- keyboard ------------------------------------------------------------------
        static bool isBlack (int n) { const int pc = ((n % 12) + 12) % 12; return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }
        int keyCount() const { return 36; }
        int keyStart() const { return 0; }

        Rectangle<float> keyBounds (int k) const
        {
            auto a = gridArea().toFloat();
            const int root = rootNote();
            int whites = 0;
            for (int i = 0; i < keyCount(); ++i) if (! isBlack (root + i)) ++whites;
            const float ww = a.getWidth() / (float) jmax (1, whites);
            int wi = 0;
            for (int i = 0; i < k; ++i) if (! isBlack (root + i)) ++wi;
            if (! isBlack (root + k)) return { a.getX() + wi * ww, a.getY(), ww, a.getHeight() };
            return { a.getX() + wi * ww - ww * 0.32f, a.getY(), ww * 0.64f, a.getHeight() * 0.6f };
        }

        int keyAt (Point<int> p) const
        {
            for (int pass = 0; pass < 2; ++pass)
                for (int k = 0; k < keyCount(); ++k)
                {
                    const bool black = isBlack (rootNote() + k);
                    if ((pass == 0) != black) continue;
                    if (keyBounds (k).contains (p.toFloat())) return k;
                }
            return -1;
        }

        void paintKeys (Graphics& g)
        {
            using namespace colours;
            const int root = rootNote();
            const int selected = proc.getSelectedSlice();
            for (int pass = 0; pass < 2; ++pass)
            {
                for (int k = 0; k < keyCount(); ++k)
                {
                    const bool black = isBlack (root + k);
                    if ((pass == 1) != black) continue;
                    auto r = keyBounds (k).reduced (1.0f, 0.0f);
                    const int s = kit->sliceForPad (k);
                    const float pl = playing[(size_t) k];
                    g.setColour (black ? bg : raisedHi);
                    g.fillRoundedRectangle (r, 3.0f);
                    if (s >= 0)
                    {
                        const auto c = forClass ((int) kit->slices[(size_t) s].cls);
                        g.setColour (c.withAlpha (black ? 0.85f : 0.9f));
                        g.fillRoundedRectangle (r.removeFromBottom (black ? 6.0f : 8.0f).reduced (3.0f, 1.5f), 2.0f);
                    }
                    if (pl > 0.0f)
                    {
                        g.setColour (accent.withAlpha (0.3f + 0.5f * pl));
                        g.fillRoundedRectangle (keyBounds (k).reduced (1.0f, 0.0f), 3.0f);
                    }
                    if (s >= 0 && s == selected)
                    {
                        g.setColour (fg);
                        g.drawRoundedRectangle (keyBounds (k).reduced (1.5f, 0.5f), 3.0f, 1.5f);
                    }
                    g.setColour (line (0.12f));
                    g.drawRoundedRectangle (keyBounds (k).reduced (1.0f, 0.0f), 3.0f, 1.0f);
                    if (! black && ((root + k) % 12 == 0))
                    {
                        g.setFont (Fonts::get().make (Weight::medium, 9.5f));
                        g.setColour (muted);
                        g.drawText (noteName (root + k), keyBounds (k).withTrimmedBottom (14.0f).removeFromBottom (12.0f), Justification::centred, false);
                    }
                }
            }
        }

        void layoutButtons()
        {
            auto top = getLocalBounds().removeFromTop (18);
            keysButton.setBounds (top.removeFromRight (46));
            top.removeFromRight (4);
            padsButton.setBounds (top.removeFromRight (46));
            padsButton.setToggleState (! keysView, dontSendNotification);
            keysButton.setToggleState (keysView, dontSendNotification);

            const int banks = jmax (1, (kit->numPads() + 15) / 16);
            auto bottom = getLocalBounds().removeFromBottom (22);
            for (int b = 0; b < bankButtons.size(); ++b)
            {
                auto* btn = bankButtons[b];
                btn->setVisible (! keysView && banks > 1 && b < banks);
                btn->setToggleState (b == bank, dontSendNotification);
                btn->setBounds (bottom.removeFromLeft (26));
                bottom.removeFromLeft (4);
            }
        }

        MorphemeProcessor& proc;
        PeakCache& cache;
        KitPtr kit = std::make_shared<Kit>();
        int bank = 0, downPad = -1;
        bool keysView = false, dragStarted = false;
        TextButton padsButton { "Pads" }, keysButton { "Keys" };
        OwnedArray<TextButton> bankButtons;
        std::array<float, kMaxPads> playing {};
    };
}
