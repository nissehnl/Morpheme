#pragma once

#include "SlicePanel.h"

namespace morpheme::ui
{
    class RandomPanel final : public Component, private ListBoxModel
    {
    public:
        explicit RandomPanel (MorphemeProcessor& p) : proc (p)
        {
            static const char* tips[kNumRandomCategories] = {
                "Shuffles which slice sits on which pad (class weights and rules apply).",
                "Random transposition per slice; with Scale Lock only notes of the chosen key.",
                "Chance that a slice plays backwards.",
                "Random start/end trims: shorter, choppier slices.",
                "Random formant shift per slice (bigger / smaller voice).",
                "Random stereo position per slice.",
                "Random level per slice.",
                "Random time-stretch per slice (formant-preserving mode).",
                "Random rests in the step sequencer pattern.",
            };
            for (int c = 0; c < kNumRandomCategories; ++c)
            {
                auto* row = rows.add (new Row (c));
                row->die.onClick = [this, c] { proc.roll (1u << c); };
                row->die.setTooltip ("Roll " + String (kRandomCategoryNames[c]) + " only.");
                row->include.onClick = [this, c] { proc.randomSettings.enabled[(size_t) c] = ! proc.randomSettings.enabled[(size_t) c]; refresh(); };
                row->include.setTooltip ("Include " + String (kRandomCategoryNames[c]) + " in Roll All.");
                row->amount.onChange = [this, c] (double v, bool) { proc.randomSettings.amount[(size_t) c] = (float) v; };
                row->amount.setTooltip (tips[c]);
                row->lock.onClick = [this, c] { proc.randomSettings.locked[(size_t) c] = ! proc.randomSettings.locked[(size_t) c]; refresh(); };
                row->lock.setTooltip ("Lock: the randomizer never changes " + String (kRandomCategoryNames[c]) + ".");
                addAndMakeVisible (row);
            }

            rollAll.getProperties().set ("primary", true);
            rollAll.setTooltip ("Roll every included category (R). Each roll is an undo step.");
            rollAll.onClick = [this] { rollIncluded(); };
            addAndMakeVisible (rollAll);

            intensity.onChange = [this] (double v, bool) { proc.randomSettings.intensity = (float) v; };
            intensity.captionWidth = 74;
            intensity.valueWidth = 40;
            intensity.setTooltip ("Overall strength of every roll.");
            addAndMakeVisible (intensity);

            seedLabel.setJustificationType (Justification::centred);
            seedLabel.setEditable (true);
            seedLabel.setFont (Fonts::get().make (Weight::semibold, 14.0f));
            seedLabel.setColour (Label::textColourId, colours::fg);
            seedLabel.setColour (Label::backgroundColourId, colours::raised);
            seedLabel.setColour (Label::outlineColourId, colours::line (0.12f));
            seedLabel.setColour (TextEditor::backgroundColourId, colours::raised);
            seedLabel.setColour (TextEditor::textColourId, colours::fg);
            seedLabel.onTextChange = [this] { proc.randomSettings.seed = jlimit (1, 99999, seedLabel.getText().getIntValue()); refresh(); };
            seedLabel.setTooltip ("Seed of the next roll. The same seed, settings and slices always give the same result.");
            addAndMakeVisible (seedLabel);
            seedDown.onClick = [this] { proc.randomSettings.seed = jmax (1, proc.randomSettings.seed - 1); refresh(); };
            seedUp.onClick = [this] { proc.randomSettings.seed = jmin (99999, proc.randomSettings.seed + 1); refresh(); };
            addAndMakeVisible (seedDown);
            addAndMakeVisible (seedUp);
            autoSeed.onClick = [this] { proc.randomSettings.autoSeed = ! proc.randomSettings.autoSeed; refresh(); };
            autoSeed.setTooltip ("Advance the seed automatically on every roll. Turn off to re-roll the same seed (e.g. after changing amounts).");
            addAndMakeVisible (autoSeed);

            scaleLock.onClick = [this] { proc.randomSettings.scaleLock = ! proc.randomSettings.scaleLock; refresh(); };
            scaleLock.setTooltip ("Random pitches only land on notes of this key and scale (uses each slice's detected pitch).");
            addAndMakeVisible (scaleLock);
            for (int i = 0; i < 12; ++i) keyBox.addItem (kNoteNames[i], i + 1);
            for (int i = 0; i < (int) kScales.size(); ++i) scaleBox.addItem (kScales[(size_t) i].name, i + 1);
            keyBox.onChange = [this] { proc.randomSettings.key = jmax (0, keyBox.getSelectedItemIndex()); };
            scaleBox.onChange = [this] { proc.randomSettings.scale = jmax (0, scaleBox.getSelectedItemIndex()); };
            addAndMakeVisible (keyBox);
            addAndMakeVisible (scaleBox);

            noBreath.onClick = [this] { proc.randomSettings.noDoubleBreath = ! proc.randomSettings.noDoubleBreath; refresh(); };
            noBreath.setTooltip ("Never place two breaths next to each other.");
            preferVowels.onClick = [this] { proc.randomSettings.preferVowels = ! proc.randomSettings.preferVowels; refresh(); };
            preferVowels.setTooltip ("Vowel slices are picked twice as often.");
            wordLike.onClick = [this] { proc.randomSettings.wordLike = ! proc.randomSettings.wordLike; refresh(); };
            wordLike.setTooltip ("Builds word-like chains: consonant -> vowel -> consonant, using the detected onset/coda of each syllable.");
            for (auto* c : { &noBreath, &preferVowels, &wordLike }) addAndMakeVisible (c);

            for (int i = 0; i < 4; ++i)
            {
                auto* w = weights.add (new MiniSlider (kClassNames[i], 0.0, 1.0, 0.01, percentText));
                w->captionWidth = 62;
                w->valueWidth = 34;
                w->setTint (colours::forClass (i));
                w->onChange = [this, i] (double v, bool) { proc.randomSettings.classWeight[(size_t) i] = (float) v; };
                w->setTooltip ("How often " + String (kClassNames[i]).toLowerCase() + " slices are chosen by Order and the pattern generator.");
                addAndMakeVisible (w);
            }

            history.setModel (this);
            history.setRowHeight (22);
            history.setColour (ListBox::backgroundColourId, colours::bg);
            history.setColour (ListBox::outlineColourId, colours::line (0.08f));
            history.setOutlineThickness (1);
            history.setTooltip ("History of rolls and edits. Click an entry to jump back to it.");
            addAndMakeVisible (history);
            undo.onClick = [this] { proc.undo(); };
            redo.onClick = [this] { proc.redo(); };
            undo.setTooltip ("Undo (Ctrl+Z)");
            redo.setTooltip ("Redo (Ctrl+Shift+Z)");
            addAndMakeVisible (undo);
            addAndMakeVisible (redo);
        }

        void rollIncluded()
        {
            uint32_t mask = 0;
            for (int c = 0; c < kNumRandomCategories; ++c)
                if (proc.randomSettings.enabled[(size_t) c]) mask |= 1u << c;
            if (mask != 0) proc.roll (mask);
        }

        void refresh()
        {
            const auto& rs = proc.randomSettings;
            for (int c = 0; c < kNumRandomCategories; ++c)
            {
                auto* r = rows[c];
                r->amount.setValue (rs.amount[(size_t) c]);
                r->include.setOn (rs.enabled[(size_t) c]);
                r->lock.setToggleState (rs.locked[(size_t) c], dontSendNotification);
                r->setAlpha (rs.locked[(size_t) c] ? 0.55f : 1.0f);
                r->lock.setAlpha (1.0f);
            }
            intensity.setValue (rs.intensity);
            seedLabel.setText (String (rs.seed), dontSendNotification);
            autoSeed.setOn (rs.autoSeed);
            scaleLock.setOn (rs.scaleLock);
            keyBox.setSelectedItemIndex (rs.key, dontSendNotification);
            scaleBox.setSelectedItemIndex (rs.scale, dontSendNotification);
            keyBox.setEnabled (rs.scaleLock);
            scaleBox.setEnabled (rs.scaleLock);
            noBreath.setOn (rs.noDoubleBreath);
            preferVowels.setOn (rs.preferVowels);
            wordLike.setOn (rs.wordLike);
            for (int i = 0; i < 4; ++i) weights[i]->setValue (rs.classWeight[(size_t) i]);

            labels = proc.getHistoryLabels();
            history.updateContent();
            const int idx = proc.getHistoryIndex();
            history.selectRow (idx, true, true);
            history.scrollToEnsureRowIsOnscreen (idx);
            undo.setEnabled (proc.canUndo());
            redo.setEnabled (proc.canRedo());
            repaint();
        }

        void paint (Graphics& g) override
        {
            drawSectionTitle (g, "Categories", colA.withHeight (14));
            drawSectionTitle (g, "Roll", colB.withHeight (14));
            drawSectionTitle (g, "Rules", rulesTitle);
            drawSectionTitle (g, "History", colC.withHeight (14));
            drawCaps (g, "Seed", seedCaption);
            drawCaps (g, "Scale", scaleCaption);
            if (! rows.isEmpty())
            {
                auto hdr = colA.withTrimmedTop (18).withHeight (12);
                const auto inc = rows[0]->include.getBounds().translated (rows[0]->getX(), 0);
                drawCaps (g, "Amount", hdr.withX (rows[0]->getX() + 34 + 66).withWidth (80), Justification::centredLeft, colours::dim, 8.5f);
                drawCaps (g, "All", hdr.withX (inc.getCentreX() - 15).withWidth (30), Justification::centred, colours::dim, 8.5f);
            }
            g.setColour (colours::line (0.07f));
            g.drawVerticalLine (colB.getX() - 13, (float) colB.getY() + 20.0f, (float) colB.getBottom());
            g.drawVerticalLine (colC.getX() - 13, (float) colC.getY() + 20.0f, (float) colC.getBottom());
        }

        void resized() override
        {
            auto r = getLocalBounds();
            colA = r.removeFromLeft (300);
            r.removeFromLeft (26);
            colC = r.removeFromRight (176);
            r.removeFromRight (26);
            colB = r;

            // categories
            auto a = colA.withTrimmedTop (32);
            const int rowH = jmin (27, a.getHeight() / kNumRandomCategories);
            for (auto* row : rows) row->setBounds (a.removeFromTop (rowH));

            // roll column
            auto b = colB.withTrimmedTop (22);
            rollAll.setBounds (b.removeFromTop (34));
            b.removeFromTop (10);
            intensity.setBounds (b.removeFromTop (22));
            b.removeFromTop (8);
            auto seedRow = b.removeFromTop (26);
            seedCaption = seedRow.removeFromLeft (40);
            seedDown.setBounds (seedRow.removeFromLeft (26));
            seedRow.removeFromLeft (4);
            seedLabel.setBounds (seedRow.removeFromLeft (70));
            seedRow.removeFromLeft (4);
            seedUp.setBounds (seedRow.removeFromLeft (26));
            seedRow.removeFromLeft (10);
            autoSeed.setBounds (seedRow.removeFromLeft (jmin (seedRow.getWidth(), 92)).reduced (0, 1));

            b.removeFromTop (10);
            auto sc = b.removeFromTop (26);
            scaleLock.setBounds (sc.removeFromLeft (104));
            sc.removeFromLeft (8);
            scaleCaption = {};
            keyBox.setBounds (sc.removeFromLeft (62));
            sc.removeFromLeft (6);
            scaleBox.setBounds (sc);

            b.removeFromTop (14);
            rulesTitle = b.removeFromTop (14);
            b.removeFromTop (6);
            auto rr = b.removeFromTop (24);
            const int pw = (rr.getWidth() - 12) / 3;
            noBreath.setBounds (rr.removeFromLeft (pw + 14));
            rr.removeFromLeft (6);
            preferVowels.setBounds (rr.removeFromLeft (pw - 7));
            rr.removeFromLeft (6);
            wordLike.setBounds (rr);
            b.removeFromTop (8);
            const int halfW = (b.getWidth() - 16) / 2;
            for (int i = 0; i < 4; ++i)
            {
                auto cell = Rectangle<int> (b.getX() + (i % 2) * (halfW + 16), b.getY() + (i / 2) * 24, halfW, 22);
                weights[i]->setBounds (cell);
            }

            // history
            auto c = colC.withTrimmedTop (22);
            auto ur = c.removeFromBottom (26);
            undo.setBounds (ur.removeFromLeft (ur.getWidth() / 2 - 3));
            ur.removeFromLeft (6);
            redo.setBounds (ur);
            c.removeFromBottom (6);
            history.setBounds (c);
        }

    private:
        struct Row final : public Component
        {
            explicit Row (int c)
                : category (c),
                  die ("die", [c] (Graphics& g, Rectangle<float> r, Colour col) { icons::die (g, r, col, (c % 6) + 1); }),
                  include (""),
                  amount (kRandomCategoryNames[c], 0.0, 1.0, 0.01, percentText),
                  lock ("lock", [] (Graphics& g, Rectangle<float> r, Colour col) { g.setColour (col); g.fillPath (icons::lock (r, true)); })
            {
                die.framed = true;
                lock.framed = false;
                include.showDot = false;
                amount.captionWidth = 66;
                amount.valueWidth = 36;
                addAndMakeVisible (die);
                addAndMakeVisible (include);
                addAndMakeVisible (amount);
                addAndMakeVisible (lock);
            }
            void resized() override
            {
                auto r = getLocalBounds().reduced (0, 2);
                die.setBounds (r.removeFromLeft (24));
                r.removeFromLeft (10);
                lock.setBounds (r.removeFromRight (20));
                r.removeFromRight (4);
                include.setBounds (r.removeFromRight (18).withSizeKeepingCentre (14, 14));
                r.removeFromRight (8);
                amount.setBounds (r);
            }
            int category;
            IconButton die;
            Pill include;
            MiniSlider amount;
            IconButton lock;
        };

        int getNumRows() override { return labels.size(); }
        void paintListBoxItem (int row, Graphics& g, int w, int h, bool selected) override
        {
            if (selected)
            {
                g.setColour (colours::raisedHi);
                g.fillRect (0, 0, w, h);
                g.setColour (colours::accent);
                g.fillRect (0, 0, 2, h);
            }
            g.setFont (Fonts::get().make (Weight::regular, 12.0f));
            g.setColour (row > proc.getHistoryIndex() ? colours::dim : (selected ? colours::fg : colours::fg.withAlpha (0.75f)));
            g.drawText (labels[row], 10, 0, w - 14, h, Justification::centredLeft, true);
        }
        void listBoxItemClicked (int row, const MouseEvent&) override { proc.jumpToHistory (row); }

        MorphemeProcessor& proc;
        OwnedArray<Row> rows;
        TextButton rollAll { "Roll All" };
        MiniSlider intensity { "Intensity", 0.0, 1.0, 0.01, percentText };
        Label seedLabel;
        TextButton seedDown { "-" }, seedUp { "+" };
        Pill autoSeed { "Auto Seed" };
        Pill scaleLock { "Scale Lock" };
        ComboBox keyBox, scaleBox;
        Pill noBreath { "No 2 Breaths" }, preferVowels { "Vowels+" }, wordLike { "Word-like" };
        OwnedArray<MiniSlider> weights;
        ListBox history;
        StringArray labels;
        IconButton undo { "undo", [] (Graphics& g, Rectangle<float> r, Colour c) { g.setColour (c); g.fillPath (icons::undo (r, false)); } };
        IconButton redo { "redo", [] (Graphics& g, Rectangle<float> r, Colour c) { g.setColour (c); g.fillPath (icons::undo (r, true)); } };
        Rectangle<int> colA, colB, colC, rulesTitle, seedCaption, scaleCaption;
    };
}
