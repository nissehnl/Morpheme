#pragma once

#include "PadView.h"

namespace morpheme::ui
{
    /** Parameters of the selected slice. */
    class SlicePanel final : public Component
    {
    public:
        explicit SlicePanel (MorphemeProcessor& p)
            : proc (p),
              pitch ("Pitch", -24, 24, 1, 0, semitoneText, true),
              fine ("Fine", -100, 100, 1, 0, [] (double v) { return (v > 0 ? "+" : "") + String (roundToInt (v)) + " ct"; }, true),
              formant ("Formant", -12, 12, 0.1, 0, [] (double v) { return (v > 0.05 ? "+" : "") + String (v, 1) + " st"; }, true),
              gain ("Gain", -24, 12, 0.1, 0, [] (double v) { return (v > 0.05 ? "+" : "") + String (v, 1) + " dB"; }, true),
              pan ("Pan", -1, 1, 0.01, 0, [] (double v) { const int i = roundToInt (v * 100); return i == 0 ? String ("C") : (i < 0 ? "L " + String (-i) : "R " + String (i)); }, true),
              stretch ("Stretch", 0.25, 4.0, 0.01, 1.0, [] (double v) { return String::charToString (0x00d7) + String (v, 2); }, false, 1.0),
              start ("Start", 0, 0.9, 0.005, 0, percentText),
              end ("End", 0, 0.9, 0.005, 0, percentText),
              attack ("Attack", 0, 500, 0.1, 2, msText, false, 30.0),
              release ("Release", 0, 1000, 0.1, 12, msText, false, 60.0),
              dragWav ("Drag WAV", [this] { return proc.exportSliceWav (proc.getSelectedSlice()); })
        {
            struct K { ValueKnob* k; uint32_t lock; const char* tip; };
            const K knobs[] = {
                { &pitch, lockPitch, "Transposition of this slice in semitones." },
                { &fine, lockPitch, "Fine tuning in cents." },
                { &formant, lockFormant, "Moves the vocal formants without changing the pitch (formant-preserving mode only). Negative = bigger, darker voice." },
                { &gain, lockGain, "Level of this slice." },
                { &pan, lockPan, "Stereo position of this slice." },
                { &stretch, lockStretch, "Plays the slice longer or shorter without changing its pitch (formant-preserving mode only)." },
                { &start, lockTrim, "Trims the start of the slice (percent of its length)." },
                { &end, lockTrim, "Trims the end of the slice (percent of its length)." },
                { &attack, 0, "Fade-in at the start of the slice." },
                { &release, 0, "Fade-out at the end of the slice." },
            };
            for (auto& k : knobs)
            {
                addAndMakeVisible (k.k);
                k.k->setTooltip (k.tip);
                if (k.lock != 0)
                {
                    k.k->setLockable (true);
                    const uint32_t bit = k.lock;
                    k.k->onLockToggle = [this, bit] { toggleLock (bit); };
                }
            }
            pitch.onChange = [this] (double v, bool d) { edit ([v] (SliceParams& p) { p.pitchSemis = (float) v; }, "Pitch", d); };
            fine.onChange = [this] (double v, bool d) { edit ([v] (SliceParams& p) { p.pitchCents = (float) v; }, "Fine", d); };
            formant.onChange = [this] (double v, bool d) { edit ([v] (SliceParams& p) { p.formant = (float) v; }, "Formant", d); };
            gain.onChange = [this] (double v, bool d) { edit ([v] (SliceParams& p) { p.gainDb = (float) v; }, "Gain", d); };
            pan.onChange = [this] (double v, bool d) { edit ([v] (SliceParams& p) { p.pan = (float) v; }, "Pan", d); };
            stretch.onChange = [this] (double v, bool d) { edit ([v] (SliceParams& p) { p.stretch = (float) v; }, "Stretch", d); };
            start.onChange = [this] (double v, bool d) { edit ([v] (SliceParams& p) { p.trimStart = (float) v; p.trimEnd = jmin (p.trimEnd, 0.95f - (float) v); }, "Start", d); };
            end.onChange = [this] (double v, bool d) { edit ([v] (SliceParams& p) { p.trimEnd = (float) v; p.trimStart = jmin (p.trimStart, 0.95f - (float) v); }, "End", d); };
            attack.onChange = [this] (double v, bool d) { edit ([v] (SliceParams& p) { p.attackMs = (float) v; }, "Attack", d); };
            release.onChange = [this] (double v, bool d) { edit ([v] (SliceParams& p) { p.releaseMs = (float) v; }, "Release", d); };

            for (auto* b : { &modeFormant, &modeResample })
            {
                b->setClickingTogglesState (false);
                addAndMakeVisible (b);
            }
            modeFormant.setTooltip ("Formant-preserving playback (PSOLA): pitch, formant and stretch work independently - the voice keeps its character.");
            modeResample.setTooltip ("Classic sampler playback: pitch changes speed and formants together (chipmunk / slowed-down sound).");
            modeFormant.onClick = [this] { edit ([] (SliceParams& p) { p.psola = true; }, "Formant mode", false); };
            modeResample.onClick = [this] { edit ([] (SliceParams& p) { p.psola = false; }, "Resample mode", false); };

            reverse.onClick = [this] { const bool r = ! reverse.on; edit ([r] (SliceParams& p) { p.reverse = r; }, "Reverse", false); };
            reverse.setTooltip ("Plays the slice backwards.");
            addAndMakeVisible (reverse);

            loopBox.addItemList ({ "Off", "Forward", "Ping-Pong" }, 1);
            loopBox.setTooltip ("Loops the (trimmed) slice while the note is held.");
            loopBox.onChange = [this] { const int i = loopBox.getSelectedItemIndex(); if (i >= 0) edit ([i] (SliceParams& p) { p.loop = (LoopMode) i; }, "Loop", false); };
            chokeBox.addItem ("None", 1);
            for (int i = 1; i <= 8; ++i) chokeBox.addItem ("Group " + String (i), i + 1);
            chokeBox.setTooltip ("Slices in the same choke group cut each other off (classic chop playing). None = slice rings out.");
            chokeBox.onChange = [this] { const int i = chokeBox.getSelectedItemIndex(); if (i >= 0) edit ([i] (SliceParams& p) { p.choke = i; }, "Choke", false); };
            for (int c = 0; c < kNumClasses; ++c) classBox.addItem (kClassNames[c], c + 1);
            classBox.setTooltip ("Detected sound class. Change it if the detection got it wrong: it drives filters, colours and the randomizer rules.");
            classBox.onChange = [this]
            {
                const int c = classBox.getSelectedItemIndex();
                const int sel = proc.getSelectedSlice();
                if (c < 0) return;
                auto k = proc.getKit();
                if (! isPositiveAndBelow (sel, (int) k->slices.size()) || (int) k->slices[(size_t) sel].cls == c) return;
                proc.updateKit ([sel, c] (Kit& kit) { kit.slices[(size_t) sel].cls = (SliceClass) c; }, "Class", true);
            };
            for (auto* b : { &loopBox, &chokeBox, &classBox }) addAndMakeVisible (b);

            lockAll.setTooltip ("Locks every parameter of this slice (and its pad position) against the randomizer.");
            lockAll.onClick = [this] { toggleLock (lockAll.getToggleState() ? 0u : lockAll_ ()); };
            lockAll.framed = true;
            addAndMakeVisible (lockAll);
            padLock.setTooltip ("Keeps this slice on its pad when the randomizer shuffles the order.");
            padLock.onClick = [this] { toggleLock (lockOrder); };
            addAndMakeVisible (padLock);

            resetButton.setTooltip ("Resets all parameters of this slice.");
            resetButton.onClick = [this] { proc.resetSliceParams (proc.getSelectedSlice()); };
            prevButton.onClick = [this] { step (-1); };
            nextButton.onClick = [this] { step (+1); };
            prevButton.setTooltip ("Previous slice");
            nextButton.setTooltip ("Next slice");
            dragWav.setTooltip ("Drag into your DAW: renders this slice with its settings to a WAV file.");
            for (Component* c : std::initializer_list<Component*> { &resetButton, &prevButton, &nextButton, &dragWav }) addAndMakeVisible (c);
        }

        void refresh()
        {
            kit = proc.getKit();
            const int sel = proc.getSelectedSlice();
            const bool valid = isPositiveAndBelow (sel, (int) kit->slices.size()) && kit->hasSample();
            setEnabledAll (valid);
            if (! valid) { repaint(); return; }
            const auto& s = kit->slices[(size_t) sel];
            const auto& p = s.p;
            pitch.setValue (p.pitchSemis);
            fine.setValue (p.pitchCents);
            formant.setValue (p.formant);
            gain.setValue (p.gainDb);
            pan.setValue (p.pan);
            stretch.setValue (p.stretch);
            start.setValue (p.trimStart);
            end.setValue (p.trimEnd);
            attack.setValue (p.attackMs);
            release.setValue (p.releaseMs);
            pitch.setLocked (s.locks & lockPitch);
            fine.setLocked (s.locks & lockPitch);
            formant.setLocked (s.locks & lockFormant);
            gain.setLocked (s.locks & lockGain);
            pan.setLocked (s.locks & lockPan);
            stretch.setLocked (s.locks & lockStretch);
            start.setLocked (s.locks & lockTrim);
            end.setLocked (s.locks & lockTrim);
            formant.setEnabledLook (p.psola);
            stretch.setEnabledLook (p.psola);
            modeFormant.setToggleState (p.psola, dontSendNotification);
            modeResample.setToggleState (! p.psola, dontSendNotification);
            reverse.setOn (p.reverse);
            loopBox.setSelectedItemIndex ((int) p.loop, dontSendNotification);
            chokeBox.setSelectedItemIndex (p.choke, dontSendNotification);
            classBox.setSelectedItemIndex ((int) s.cls, dontSendNotification);
            lockAll.setToggleState ((s.locks & lockAll_()) == lockAll_(), dontSendNotification);
            padLock.setToggleState ((s.locks & lockOrder) != 0, dontSendNotification);
            repaint();
        }

        void paint (Graphics& g) override
        {
            using namespace colours;
            auto r = getLocalBounds();
            auto head = r.removeFromTop (28);
            const int sel = proc.getSelectedSlice();
            if (! kit->hasSample() || ! isPositiveAndBelow (sel, (int) kit->slices.size()))
            {
                g.setColour (muted);
                g.setFont (Fonts::get().make (Weight::regular, 13.0f));
                g.drawText ("Load a sample to edit its slices.", head, Justification::centredLeft, false);
                return;
            }
            const auto& s = kit->slices[(size_t) sel];
            head.removeFromLeft (64);   // prev/next
            g.setFont (Fonts::get().make (Weight::semibold, 15.0f));
            g.setColour (fg);
            const String title = "Slice " + String (sel + 1).paddedLeft ('0', 2);
            const int tw = (int) GlyphArrangement::getStringWidth (g.getCurrentFont(), title) + 14;
            g.drawText (title, head.removeFromLeft (tw), Justification::centredLeft, false);
            const auto c = forClass ((int) s.cls);
            g.setColour (c);
            g.fillEllipse ((float) head.getX(), (float) head.getCentreY() - 3.5f, 7.0f, 7.0f);
            head.removeFromLeft (13);
            String info = kClassNames[(int) s.cls];
            if (s.cls == SliceClass::Voiced && (s.onset != SliceClass::Voiced || s.coda != SliceClass::Voiced))
            {
                String shape;
                shape << (s.onset != SliceClass::Voiced ? "C" : "") << "V" << (s.coda != SliceClass::Voiced ? "C" : "");
                info << " (" << shape << ")";
            }
            const double ms = s.length() * 1000.0 / kit->sample->sampleRate;
            info << "   " << String (roundToInt (ms)) << " ms";
            if (s.pitchHz > 0.0f) info << "   " << String (roundToInt (s.pitchHz)) << " Hz (" << noteName ((int) std::lround (hzToMidi (s.pitchHz))) << ")";
            const int pad = kit->padForSlice (sel);
            const int root = (int) proc.apvts.getRawParameterValue (ParamID::rootNote)->load();
            info << "   " << (pad >= 0 ? "Pad " + String (pad + 1) + " / " + noteName (root + pad) : String ("not mapped"));
            g.setFont (Fonts::get().make (Weight::regular, 12.5f));
            g.setColour (muted);
            g.drawText (info, head, Justification::centredLeft, true);

            for (auto& grp : groups) drawSectionTitle (g, grp.name, grp.area);
            for (int x : separators)
            {
                g.setColour (line (0.07f));
                g.drawVerticalLine (x, (float) knobRow.getY() + 4.0f, (float) knobRow.getBottom() - 4.0f);
            }
            drawCaps (g, "Playback", playbackLabel);
            drawCaps (g, "Loop", loopLabel);
            drawCaps (g, "Choke", chokeLabel);
            drawCaps (g, "Class", classLabel);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            auto head = r.removeFromTop (28);
            prevButton.setBounds (head.removeFromLeft (28).withSizeKeepingCentre (28, 24));
            head.removeFromLeft (6);
            nextButton.setBounds (head.removeFromLeft (28).withSizeKeepingCentre (28, 24));
            resetButton.setBounds (head.removeFromRight (64).withSizeKeepingCentre (64, 24));
            head.removeFromRight (6);
            lockAll.setBounds (head.removeFromRight (28).withSizeKeepingCentre (28, 24));
            head.removeFromRight (6);
            padLock.setBounds (head.removeFromRight (86).withSizeKeepingCentre (86, 24));

            r.removeFromTop (16);
            groups.clear();
            separators.clear();
            auto titleRow = r.removeFromTop (16);
            knobRow = r.removeFromTop (84);
            const int gap = 22;
            const int u = (knobRow.getWidth() - 3 * gap) / 10;
            auto row = knobRow;
            auto group = [&] (const char* name, std::initializer_list<ValueKnob*> ks, bool last)
            {
                groups.push_back ({ name, titleRow.withX (row.getX()).withWidth (u * (int) ks.size()) });
                for (auto* k : ks) k->setBounds (row.removeFromLeft (u));
                if (! last)
                {
                    row.removeFromLeft (gap / 2);
                    separators.push_back (row.getX());
                    row.removeFromLeft (gap / 2);
                }
            };
            group ("Pitch", { &pitch, &fine, &formant }, false);
            group ("Level", { &gain, &pan }, false);
            group ("Time", { &stretch, &start, &end }, false);
            group ("Fades", { &attack, &release }, true);

            r.removeFromTop (18);
            auto labels = r.removeFromTop (16);
            auto ctrl = r.removeFromTop (30);
            auto place = [&] (Rectangle<int>& label, int w)
            {
                label = labels.removeFromLeft (w);
                labels.removeFromLeft (14);
                auto c = ctrl.removeFromLeft (w);
                ctrl.removeFromLeft (14);
                return c;
            };
            auto pb = place (playbackLabel, 190);
            modeFormant.setBounds (pb.removeFromLeft (94));
            pb.removeFromLeft (4);
            modeResample.setBounds (pb);
            Rectangle<int> dummy;
            reverse.setBounds (place (dummy, 92).reduced (0, 1));
            loopBox.setBounds (place (loopLabel, 116));
            chokeBox.setBounds (place (chokeLabel, 104));
            classBox.setBounds (place (classLabel, 112));
            dragWav.setBounds (ctrl.removeFromRight (112));
        }

    private:
        static constexpr uint32_t lockAll_() { return lockPitch | lockFormant | lockGain | lockPan | lockReverse | lockTrim | lockStretch | lockOrder; }

        void edit (std::function<void (SliceParams&)> fn, const String& what, bool dragging)
        {
            const int sel = proc.getSelectedSlice();
            auto k = proc.getKit();
            if (! isPositiveAndBelow (sel, (int) k->slices.size())) return;
            proc.updateKit ([sel, fn] (Kit& kit) { fn (kit.slices[(size_t) sel].p); },
                            "Slice " + String (sel + 1) + ": " + what, ! dragging);
        }

        void toggleLock (uint32_t bits)
        {
            const int sel = proc.getSelectedSlice();
            auto k = proc.getKit();
            if (! isPositiveAndBelow (sel, (int) k->slices.size())) return;
            proc.updateKit ([sel, bits] (Kit& kit)
            {
                auto& l = kit.slices[(size_t) sel].locks;
                if (bits == 0) l = 0;                       // unlock all
                else if (bits == lockAll_()) l = lockAll_();
                else l ^= bits;
            }, "Slice " + String (sel + 1) + ": lock", true);
        }

        void step (int d)
        {
            auto k = proc.getKit();
            if (k->slices.empty()) return;
            proc.setSelectedSlice (jlimit (0, (int) k->slices.size() - 1, proc.getSelectedSlice() + d));
        }

        void setEnabledAll (bool e)
        {
            for (Component* c : std::initializer_list<Component*> { &pitch, &fine, &formant, &gain, &pan, &stretch, &start, &end, &attack, &release,
                                                                    &modeFormant, &modeResample, &reverse, &loopBox, &chokeBox, &classBox, &lockAll,
                                                                    &padLock, &resetButton, &prevButton, &nextButton, &dragWav })
                c->setEnabled (e);
        }

        struct Group { String name; Rectangle<int> area; };

        MorphemeProcessor& proc;
        KitPtr kit = std::make_shared<Kit>();
        ValueKnob pitch, fine, formant, gain, pan, stretch, start, end, attack, release;
        TextButton modeFormant { "Formant" }, modeResample { "Resample" };
        Pill reverse { "Reverse" };
        ComboBox loopBox, chokeBox, classBox;
        IconButton lockAll { "lockAll", [] (Graphics& g, Rectangle<float> r, Colour c) { g.setColour (c); g.fillPath (icons::lock (r, true)); } };
        TextButton padLock { "Pad lock" };
        TextButton resetButton { "Reset" };
        IconButton prevButton { "prev", [] (Graphics& g, Rectangle<float> r, Colour c)
        {
            Path p; const auto m = r.getCentre();
            p.startNewSubPath (m.x + 2.0f, m.y - 4.5f); p.lineTo (m.x - 2.5f, m.y); p.lineTo (m.x + 2.0f, m.y + 4.5f);
            g.setColour (c); g.strokePath (p, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded));
        } };
        IconButton nextButton { "next", [] (Graphics& g, Rectangle<float> r, Colour c)
        {
            Path p; const auto m = r.getCentre();
            p.startNewSubPath (m.x - 2.0f, m.y - 4.5f); p.lineTo (m.x + 2.5f, m.y); p.lineTo (m.x - 2.0f, m.y + 4.5f);
            g.setColour (c); g.strokePath (p, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded));
        } };
        DragOutButton dragWav;
        std::vector<Group> groups;
        std::vector<int> separators;
        Rectangle<int> knobRow, playbackLabel, loopLabel, chokeLabel, classLabel;
    };
}
