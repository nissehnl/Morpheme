#pragma once

#include "RandomPanel.h"

namespace morpheme::ui
{
    /** Step grid of the built-in sequencer. */
    class StepGrid final : public Component, public SettableTooltipClient
    {
    public:
        explicit StepGrid (MorphemeProcessor& p) : proc (p)
        {
            setTooltip ("Click a step to place the selected slice's pad (click again to clear). Drag up/down: velocity, "
                        "Ctrl+drag: length, mouse wheel: pitch. Right-click for the pad list.");
        }

        void refresh() { kit = proc.getKit(); repaint(); }

        void tick()
        {
            const int s = proc.getSequencerStep();
            if (s != shownStep) { shownStep = s; repaint(); }
        }

        void paint (Graphics& g) override
        {
            using namespace colours;
            const auto& pat = kit->pattern;
            const int selectedPad = kit->padForSlice (proc.getSelectedSlice());
            for (int i = 0; i < pat.numSteps; ++i)
            {
                auto r = cell (i).toFloat();
                const auto& st = pat.steps[(size_t) i];
                const bool beat = (i % 4) == 0;
                g.setColour (beat ? raisedHi : raised);
                g.fillRoundedRectangle (r, 3.0f);
                const int slice = kit->sliceForPad (st.pad);
                if (st.pad >= 0)
                {
                    const auto c = slice >= 0 ? forClass ((int) kit->slices[(size_t) slice].cls) : dim;
                    auto fill = r.reduced (1.0f);
                    g.setColour (c.withAlpha (0.22f));
                    g.fillRoundedRectangle (fill, 2.5f);
                    g.setColour (c.withAlpha (0.55f));
                    g.fillRoundedRectangle (fill.withTrimmedTop (fill.getHeight() * (1.0f - st.velocity)), 2.5f);
                    // gate bar
                    g.setColour (c);
                    g.fillRect (fill.getX(), fill.getBottom() - 2.0f, fill.getWidth() * jmin (1.0f, st.gate), 2.0f);
                    g.setFont (Fonts::get().make (Weight::semibold, 11.0f));
                    g.setColour (fg.withAlpha (st.pad == selectedPad ? 1.0f : 0.85f));
                    g.drawText (String (st.pad + 1), r.reduced (2.0f, 3.0f), Justification::centredTop, false);
                    if (st.pitch != 0)
                    {
                        g.setFont (Fonts::get().make (Weight::regular, 9.0f));
                        g.setColour (fg.withAlpha (0.7f));
                        g.drawText ((st.pitch > 0 ? "+" : "") + String (st.pitch), r.reduced (2.0f, 5.0f), Justification::centredBottom, false);
                    }
                }
                if (i == shownStep)
                {
                    g.setColour (accent);
                    g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.5f);
                }
                else
                {
                    g.setColour (line (0.08f));
                    g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
                }
            }
        }

        void mouseDown (const MouseEvent& e) override
        {
            downStep = stepAt (e.getPosition());
            dragged = false;
            if (downStep < 0) return;
            if (e.mods.isPopupMenu()) { showMenu (downStep); downStep = -1; return; }
            const auto& st = kit->pattern.steps[(size_t) downStep];
            startVel = st.velocity;
            startGate = st.gate;
        }

        void mouseDrag (const MouseEvent& e) override
        {
            if (downStep < 0 || kit->pattern.steps[(size_t) downStep].pad < 0) return;
            if (! dragged && e.getDistanceFromDragStart() < 4) return;
            dragged = true;
            const int i = downStep;
            if (e.mods.isCtrlDown() || e.mods.isCommandDown())
            {
                const float gate = jlimit (0.1f, 4.0f, startGate + (float) e.getDistanceFromDragStartX() / 40.0f);
                proc.updateKit ([i, gate] (Kit& k) { k.pattern.steps[(size_t) i].gate = gate; }, "Step length", false);
            }
            else
            {
                const float vel = jlimit (0.05f, 1.0f, startVel - (float) e.getDistanceFromDragStartY() / 80.0f);
                proc.updateKit ([i, vel] (Kit& k) { k.pattern.steps[(size_t) i].velocity = vel; }, "Step velocity", false);
            }
        }

        void mouseUp (const MouseEvent& e) override
        {
            if (downStep < 0) return;
            if (dragged) { proc.commitHistory ("Step " + String (downStep + 1)); downStep = -1; return; }
            if (stepAt (e.getPosition()) != downStep) { downStep = -1; return; }
            const int pad = kit->padForSlice (proc.getSelectedSlice());
            const int i = downStep;
            const int cur = kit->pattern.steps[(size_t) i].pad;
            if (cur >= 0 && (cur == pad || pad < 0))
                proc.updateKit ([i] (Kit& k) { k.pattern.steps[(size_t) i].pad = -1; }, "Clear step " + String (i + 1), true);
            else if (pad >= 0)
                proc.updateKit ([i, pad] (Kit& k) { auto& s = k.pattern.steps[(size_t) i]; s.pad = pad; s.velocity = jmax (s.velocity, 0.6f); }, "Set step " + String (i + 1), true);
            downStep = -1;
        }

        void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
        {
            const int i = stepAt (e.getPosition());
            if (i < 0 || kit->pattern.steps[(size_t) i].pad < 0) return;
            const int d = w.deltaY > 0 ? 1 : -1;
            proc.updateKit ([i, d] (Kit& k) { auto& s = k.pattern.steps[(size_t) i]; s.pitch = jlimit (-24, 24, s.pitch + d); }, "Step pitch", true);
        }

    private:
        Rectangle<int> cell (int i) const
        {
            const int cols = 16;
            const int rowsUsed = jmax (1, (kit->pattern.numSteps + cols - 1) / cols);
            const int gap = 4;
            const int cw = (getWidth() - (cols - 1) * gap - 3 * 6) / cols;
            const int ch = jmin (rowsUsed <= 2 ? 96 : 46, (getHeight() - (rowsUsed - 1) * 8) / rowsUsed);
            const int col = i % cols, row = i / cols;
            const int x = col * (cw + gap) + (col / 4) * 6;
            return { x, row * (ch + 8), cw, ch };
        }
        int stepAt (Point<int> p) const
        {
            for (int i = 0; i < kit->pattern.numSteps; ++i) if (cell (i).contains (p)) return i;
            return -1;
        }

        void showMenu (int i)
        {
            PopupMenu m;
            m.addItem (1, "Clear step");
            m.addSeparator();
            PopupMenu pads;
            for (int p = 0; p < kit->numPads(); ++p)
            {
                const int s = kit->sliceForPad (p);
                if (s < 0) continue;
                pads.addItem (100 + p, "Pad " + String (p + 1) + "  -  " + kClassNames[(int) kit->slices[(size_t) s].cls],
                              true, kit->pattern.steps[(size_t) i].pad == p);
            }
            m.addSubMenu ("Pad", pads);
            PopupMenu pitch;
            for (int d : { 12, 7, 5, 3, 0, -3, -5, -7, -12 })
                pitch.addItem (200 + d + 24, (d > 0 ? "+" : "") + String (d) + " st", true, kit->pattern.steps[(size_t) i].pitch == d);
            m.addSubMenu ("Pitch", pitch);
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition(), [this, i] (int r)
            {
                if (r == 1) proc.updateKit ([i] (Kit& k) { k.pattern.steps[(size_t) i].pad = -1; }, "Clear step", true);
                else if (r >= 100 && r < 200) proc.updateKit ([i, r] (Kit& k) { k.pattern.steps[(size_t) i].pad = r - 100; }, "Set step", true);
                else if (r >= 200) proc.updateKit ([i, r] (Kit& k) { k.pattern.steps[(size_t) i].pitch = r - 224; }, "Step pitch", true);
            });
        }

        MorphemeProcessor& proc;
        KitPtr kit = std::make_shared<Kit>();
        int shownStep = -1, downStep = -1;
        float startVel = 0.8f, startGate = 1.0f;
        bool dragged = false;
    };

    //==========================================================================
    class SequencerPanel final : public Component
    {
    public:
        explicit SequencerPanel (MorphemeProcessor& p)
            : proc (p), grid (p),
              runPill (p.apvts, ParamID::seqOn, "Sequencer"),
              swing ("Swing", 0.0, 1.0, 0.01, percentText),
              tempo ("Tempo", 40.0, 240.0, 0.1, [] (double v) { return String (v, 1); }),
              density ("Density", 0.0, 1.0, 0.01, percentText),
              repetition ("Repeat", 0.0, 1.0, 0.01, percentText),
              variation ("Variation", 0.0, 1.0, 0.01, percentText),
              dragMidi ("Drag MIDI", [this] { return proc.exportPatternMidi(); }),
              dragWav ("Drag WAV", [this] { return proc.exportPatternWav(); })
        {
            for (int n : { 8, 12, 16, 24, 32, 48, 64 }) stepsBox.addItem (String (n) + " steps", n);
            stepsBox.onChange = [this]
            {
                const int n = stepsBox.getSelectedId();
                if (n > 0 && n != proc.getKit()->pattern.numSteps)
                    proc.updateKit ([n] (Kit& k) { k.pattern.numSteps = n; }, "Pattern length", true);
                proc.generatorSettings.length = jmax (8, n);
            };
            for (int r = 0; r < kNumRates; ++r) rateBox.addItem (kRateNames[r], r + 1);
            rateBox.onChange = [this]
            {
                const int r = rateBox.getSelectedItemIndex();
                if (r >= 0 && r != proc.getKit()->pattern.rate)
                    proc.updateKit ([r] (Kit& k) { k.pattern.rate = r; }, "Step rate", true);
                proc.generatorSettings.rate = jmax (0, r);
            };
            stepsBox.setTooltip ("Pattern length.");
            rateBox.setTooltip ("Step length (note value).");
            swing.captionWidth = 46;
            swing.valueWidth = 36;
            swing.onChange = [this] (double v, bool d)
            {
                proc.generatorSettings.swing = (float) v;
                proc.updateKit ([v] (Kit& k) { k.pattern.swing = (float) v; }, "Swing", ! d);
            };
            swing.setTooltip ("Delays every second step (shuffle feel).");
            runPill.setTooltip ("Plays the pattern in sync with the host transport. In the standalone app it starts the internal clock.");
            tempo.captionWidth = 46;
            tempo.valueWidth = 40;
            tempo.onChange = [this] (double v, bool)
            {
                if (auto* prm = proc.apvts.getParameter (ParamID::seqTempo))
                    prm->setValueNotifyingHost (prm->convertTo0to1 ((float) v));
            };
            tempo.setTooltip ("Tempo for the standalone app and the generator (inside a DAW the host tempo is used).");

            generate.getProperties().set ("primary", true);
            generate.setTooltip ("Generates a rhythmic syllable pattern from the current pads: vowels on strong beats, short consonants in between, "
                                 "a motif that repeats with variations. Uses the randomizer's class weights and rules.");
            generate.onClick = [this]
            {
                proc.generatorSettings.seed = (proc.generatorSettings.seed % 99999) + 1;
                proc.generatePattern();
            };
            density.onChange = [this] (double v, bool) { proc.generatorSettings.density = (float) v; };
            repetition.onChange = [this] (double v, bool) { proc.generatorSettings.repetition = (float) v; };
            variation.onChange = [this] (double v, bool) { proc.generatorSettings.variation = (float) v; };
            density.setTooltip ("How many steps get a hit.");
            repetition.setTooltip ("How strongly a short motif repeats (high = loop-like hooks).");
            variation.setTooltip ("How much the repetitions vary.");
            for (auto* s : { &density, &repetition, &variation }) { s->captionWidth = 62; s->valueWidth = 34; }
            clearButton.onClick = [this] { proc.updateKit ([] (Kit& k) { for (auto& s : k.pattern.steps) s = Step {}; }, "Clear pattern", true); };
            clearButton.setTooltip ("Removes all steps.");
            dragMidi.setTooltip ("Drag the pattern into your DAW as a MIDI clip (notes = pads, root key = first pad).");
            dragWav.setTooltip ("Drag the pattern into your DAW as audio (one seamless loop, current tempo).");

            for (Component* c : std::initializer_list<Component*> { &grid, &stepsBox, &rateBox, &swing, &runPill, &tempo, &generate, &density,
                                                                    &repetition, &variation, &clearButton, &dragMidi, &dragWav })
                addAndMakeVisible (c);
            tempo.setVisible (proc.wrapperType == AudioProcessor::wrapperType_Standalone || kIsGenerator);
        }

        void refresh()
        {
            auto k = proc.getKit();
            stepsBox.setSelectedId (k->pattern.numSteps, dontSendNotification);
            rateBox.setSelectedItemIndex (k->pattern.rate, dontSendNotification);
            swing.setValue (k->pattern.swing);
            tempo.setValue (proc.apvts.getRawParameterValue (ParamID::seqTempo)->load());
            const auto& gs = proc.generatorSettings;
            density.setValue (gs.density);
            repetition.setValue (gs.repetition);
            variation.setValue (gs.variation);
            repaint();
            grid.refresh();
        }

        void tick() { grid.tick(); }

        void paint (Graphics& g) override
        {
            drawCaps (g, "Length", stepsLabel);
            drawCaps (g, "Rate", rateLabel);
            drawSectionTitle (g, "Generate   seed " + String (proc.generatorSettings.seed), genTitle);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            auto labels = r.removeFromTop (14);
            auto top = r.removeFromTop (28);
            stepsLabel = labels.removeFromLeft (104);
            stepsBox.setBounds (top.removeFromLeft (104));
            labels.removeFromLeft (10); top.removeFromLeft (10);
            rateLabel = labels.removeFromLeft (80);
            rateBox.setBounds (top.removeFromLeft (80));
            top.removeFromLeft (18);
            swing.setBounds (top.removeFromLeft (170));
            top.removeFromLeft (18);
            runPill.setBounds (top.removeFromLeft (112).reduced (0, 2));
            top.removeFromLeft (18);
            if (tempo.isVisible()) tempo.setBounds (top.removeFromLeft (170));
            clearButton.setBounds (top.removeFromRight (64));

            r.removeFromTop (14);
            auto bottom = r.removeFromBottom (30);
            genTitle = r.removeFromBottom (24).withTrimmedBottom (8);
            r.removeFromBottom (4);
            grid.setBounds (r);

            generate.setBounds (bottom.removeFromLeft (110));
            bottom.removeFromLeft (18);
            dragWav.setBounds (bottom.removeFromRight (100));
            bottom.removeFromRight (8);
            dragMidi.setBounds (bottom.removeFromRight (104));
            bottom.removeFromRight (18);
            const int w = (bottom.getWidth() - 2 * 14) / 3;
            density.setBounds (bottom.removeFromLeft (w));
            bottom.removeFromLeft (14);
            repetition.setBounds (bottom.removeFromLeft (w));
            bottom.removeFromLeft (14);
            variation.setBounds (bottom.removeFromLeft (w));
        }

    private:
        MorphemeProcessor& proc;
        StepGrid grid;
        ComboBox stepsBox, rateBox;
        ParamPill runPill;
        MiniSlider swing, tempo;
        TextButton generate { "Generate" };
        MiniSlider density, repetition, variation;
        TextButton clearButton { "Clear" };
        DragOutButton dragMidi, dragWav;
        Rectangle<int> stepsLabel, rateLabel, genTitle;
    };
}
