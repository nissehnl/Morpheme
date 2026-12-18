#include "PluginEditor.h"

using namespace juce;
using namespace morpheme;
using namespace morpheme::ui;

//==============================================================================
class MorphemeEditor::Content final : public Component
{
public:
    explicit Content (MorphemeProcessor& p)
        : proc (p),
          wave (p),
          pads (p, wave.getCache()),
          slicePanel (p),
          randomPanel (p),
          seqPanel (p),
          tabs ({ "Slice", "Randomize", "Sequencer" }),
          sensitivity ("Sensitivity", 0.0, 1.0, 0.01, percentText),
          minLength ("Min Length", 10.0, 400.0, 1.0, [] (double v) { return String (roundToInt (v)) + " ms"; }),
          gPitch (p.apvts, ParamID::pitch, "Pitch", true),
          gFormant (p.apvts, ParamID::formant, "Formant", true),
          gGlide (p.apvts, ParamID::glide, "Glide"),
          gAttack (p.apvts, ParamID::attack, "Attack"),
          gDecay (p.apvts, ParamID::decay, "Decay"),
          gSustain (p.apvts, ParamID::sustain, "Sustain"),
          gRelease (p.apvts, ParamID::release, "Release"),
          gCutoff (p.apvts, ParamID::cutoff, "Cutoff"),
          gReso (p.apvts, ParamID::resonance, "Reso"),
          gVel (p.apvts, ParamID::velSens, "Velocity"),
          gVoices (p.apvts, ParamID::polyphony, "Voices"),
          gRoot (p.apvts, ParamID::rootNote, "Root Key"),
          gOutput (p.apvts, ParamID::output, "Output", true),
          filterType (p.apvts, ParamID::filterType, "Type"),
          playMode (p.apvts, ParamID::playMode, "Play Mode"),
          keyMode (p.apvts, ParamID::keyMode, "Key Mode")
    {
        for (Component* c : std::initializer_list<Component*> {
                 &wave, &pads, &slicePanel, &randomPanel, &seqPanel, &tabs, &modeBox, &gridBox, &sensitivity, &minLength,
                 &loadButton, &undoButton, &redoButton, &menuButton, &zoomOut, &zoomIn, &zoomFit,
                 &gPitch, &gFormant, &gGlide, &gAttack, &gDecay, &gSustain, &gRelease, &gCutoff, &gReso, &gVel, &gVoices,
                 &gRoot, &gOutput, &filterType, &playMode, &keyMode })
            addAndMakeVisible (c);

        // ---- header ----
        loadButton.onClick = [this] { browse(); };
        loadButton.setTooltip ("Load a vocal sample (or drop a file anywhere on the plugin).");
        undoButton.onClick = [this] { proc.undo(); };
        redoButton.onClick = [this] { proc.redo(); };
        undoButton.setTooltip ("Undo (Ctrl+Z)");
        redoButton.setTooltip ("Redo (Ctrl+Shift+Z)");
        menuButton.onClick = [this] { showMenu(); };
        menuButton.setTooltip ("More: audio embedding, exports, reset.");

        // ---- slicing toolbar ----
        for (int m = 0; m < kNumModes; ++m) modeBox.addItem (kModeNames[m], m + 1);
        modeBox.setTooltip ("How the sample is cut. Syllables: one slice per syllable (vowel nucleus, cut before the onset consonant). "
                            "Phonemes: finer, vowels and consonants apart. Words: cut at pauses. Transients: at attacks. "
                            "Grid: at the host tempo. Manual: one slice, add markers yourself.");
        modeBox.onChange = [this] { auto s = proc.getKit()->settings; s.mode = (SliceMode) jmax (0, modeBox.getSelectedItemIndex()); proc.setSliceSettings (s); };
        for (int g = 0; g < kNumGrid; ++g) gridBox.addItem (kGridNames[g], g + 1);
        gridBox.setTooltip ("Grid size (uses the host tempo).");
        gridBox.onChange = [this] { auto s = proc.getKit()->settings; s.gridDivision = jmax (0, gridBox.getSelectedItemIndex()); proc.setSliceSettings (s); };
        sensitivity.captionWidth = 78;
        sensitivity.valueWidth = 38;
        sensitivity.setTooltip ("More = more cuts (weaker syllables and smaller changes count).");
        sensitivity.onChange = [this] (double v, bool dragging)
        {
            auto s = proc.getKit()->settings;
            s.sensitivity = (float) v;
            proc.setSliceSettings (s, ! dragging);
            if (! dragging) proc.commitHistory ("Slice: sensitivity");
        };
        minLength.captionWidth = 74;
        minLength.valueWidth = 46;
        minLength.setTooltip ("Shortest slice the detection may create.");
        minLength.onChange = [this] (double v, bool dragging)
        {
            auto s = proc.getKit()->settings;
            s.minLengthMs = (float) v;
            proc.setSliceSettings (s, ! dragging);
            if (! dragging) proc.commitHistory ("Slice: min length");
        };

        for (int c = 0; c < kNumClasses; ++c)
        {
            auto* pill = classPills.add (new Pill (c == 0 ? "Vowel" : (c == 1 ? "Fric" : (c == 2 ? "Plosive" : (c == 3 ? "Breath" : "Silence"))),
                                                   colours::forClass (c)));
            pill->setTooltip (String ("Map ") + kClassNames[c] + " slices to pads. Turning a class off removes it from the pads (the slices stay).");
            pill->onClick = [this, c] { proc.setClassMask (proc.getKit()->classMask ^ (1u << c)); };
            addAndMakeVisible (pill);
        }
        zoomIn.onClick = [this] { wave.zoomBy (0.5); };
        zoomOut.onClick = [this] { wave.zoomBy (2.0); };
        zoomFit.onClick = [this] { wave.zoomToFit(); };
        zoomIn.setTooltip ("Zoom in (mouse wheel over the waveform)");
        zoomOut.setTooltip ("Zoom out");
        zoomFit.setTooltip ("Show the whole sample");
        wave.onLoadRequest = [this] { browse(); };

        tabs.onChange = [this] (int) { updateTabs(); };
        updateTabs();

        // ---- tooltips for the deck ----
        gPitch.setTooltip ("Transposes every slice.");
        gFormant.setTooltip ("Shifts the formants of every slice (formant-preserving mode).");
        gGlide.setTooltip ("Pitch glide between overlapping notes.");
        gAttack.setTooltip ("Amp envelope attack.");
        gDecay.setTooltip ("Amp envelope decay.");
        gSustain.setTooltip ("Amp envelope sustain level.");
        gRelease.setTooltip ("Amp envelope release (after note-off in Gate mode, and when a looping note is released).");
        gCutoff.setTooltip ("Filter cutoff.");
        gReso.setTooltip ("Filter resonance.");
        gVel.setTooltip ("How strongly velocity changes the level.");
        gVoices.setTooltip ("Maximum simultaneous voices; the oldest voice is faded out when exceeded.");
        gRoot.setTooltip ("Key of the first pad (and the unshifted key in Chromatic mode). Default C3 = MIDI 60 (shown as C5 in FL Studio).");
        gOutput.setTooltip ("Output level.");
        filterType.setTooltip ("Voice filter.");
        playMode.setTooltip ("One-Shot: a slice always plays to its end. Gate: the note-off releases it.");
        keyMode.setTooltip ("Slices: one slice per key (from the root key up). Chromatic: the selected slice plays across the keyboard.");
    }

    void refresh()
    {
        auto k = proc.getKit();
        wave.refresh();
        pads.refresh();
        slicePanel.refresh();
        randomPanel.refresh();
        seqPanel.refresh();
        modeBox.setSelectedItemIndex ((int) k->settings.mode, dontSendNotification);
        gridBox.setSelectedItemIndex (k->settings.gridDivision, dontSendNotification);
        gridBox.setVisible (k->settings.mode == SliceMode::Grid);
        sensitivity.setValue (k->settings.sensitivity);
        minLength.setValue (k->settings.minLengthMs);
        const bool sensUsed = k->settings.mode != SliceMode::Grid && k->settings.mode != SliceMode::Manual;
        sensitivity.setVisible (sensUsed);
        minLength.setVisible (sensUsed);
        for (int c = 0; c < kNumClasses; ++c) classPills[c]->setOn (k->classVisible ((SliceClass) c));
        undoButton.setEnabled (proc.canUndo());
        redoButton.setEnabled (proc.canRedo());
        layoutToolbar();
        repaint (headerArea);
        repaint (toolbarArea);
    }

    void tick()
    {
        wave.tick();
        pads.tick();
        seqPanel.tick();
        if (proc.isBusy() || wasBusy) repaint (headerArea);
        wasBusy = proc.isBusy();
    }

    void showTab (int i) { tabs.setCurrent (i); updateTabs(); }

    void selectRelative (int d)
    {
        auto k = proc.getKit();
        if (k->slices.empty()) return;
        const int s = jlimit (0, (int) k->slices.size() - 1, proc.getSelectedSlice() + d);
        proc.setSelectedSlice (s);
        wave.showSlice (s);
    }

    void previewSelected (bool on) { proc.previewSlice (proc.getSelectedSlice(), on); }
    void rollAll() { randomPanel.rollIncluded(); }
    void browse()
    {
        chooser = std::make_unique<FileChooser> ("Load a vocal sample", lastDir, MorphemeProcessor::getSupportedWildcard());
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f.existsAsFile()) { lastDir = f.getParentDirectory(); proc.loadFile (f); }
        });
    }

    //--------------------------------------------------------------------------
    void paint (Graphics& g) override
    {
        using namespace colours;
        g.fillAll (bg);

        // header
        auto header = headerArea.reduced (24, 0);
        auto mark = header.removeFromLeft (280);
        g.setColour (fg);
        g.setFont (Fonts::get().make (Weight::bold, 21.0f, 0.28f));
        g.drawText ("MORPHEME", mark.removeFromLeft (176).withTrimmedTop (2), Justification::centredLeft, false);
        g.setColour (line (0.18f));
        g.drawVerticalLine (mark.getX() + 4, 20.0f, 38.0f);
        g.setFont (Fonts::get().make (Weight::medium, 12.5f));
        g.setColour (muted);
        g.drawText ("Vocal Slicer", mark.withTrimmedLeft (18), Justification::centredLeft, false);

        auto k = proc.getKit();
        auto info = sampleInfoArea;
        if (k->hasSample() || proc.isBusy())
        {
            g.setFont (Fonts::get().make (Weight::medium, 13.5f));
            g.setColour (fg.withAlpha (0.9f));
            const String name = k->hasSample() ? k->sample->name : String ("Loading...");
            g.drawText (name, info.removeFromTop (info.getHeight() / 2).withTrimmedTop (4), Justification::bottomLeft, true);
            g.setFont (Fonts::get().make (Weight::regular, 11.5f));
            g.setColour (muted);
            String sub;
            if (proc.isBusy()) sub = proc.getStatus() + "  " + String (roundToInt (proc.getProgress() * 100.0f)) + "%";
            else if (k->hasSample())
            {
                const double secs = k->sample->audio.getNumSamples() / k->sample->sampleRate;
                sub << String (secs, 1) << " s   " << String (k->sample->sampleRate / 1000.0, 1) << " kHz   "
                    << (k->sample->audio.getNumChannels() > 1 ? "stereo" : "mono") << "   " << (int) k->slices.size() << " slices, "
                    << k->numPads() << " pads" << (k->sample->embed ? "" : "   (not embedded)");
                const auto st = proc.getStatus();
                if (st.startsWith ("Sample not found")) sub = st;
            }
            g.drawText (sub, info.withTrimmedBottom (4), Justification::topLeft, true);
        }
        else
        {
            g.setFont (Fonts::get().make (Weight::regular, 12.5f));
            g.setColour (muted);
            const auto st = proc.getStatus();
            g.drawText (st.isNotEmpty() ? st : String ("No sample loaded"), info, Justification::centredLeft, true);
        }

        g.setColour (line (0.08f));
        g.drawHorizontalLine (headerArea.getBottom(), 0.0f, (float) getWidth());

        // toolbar captions
        drawCaps (g, "Slicing", modeCaption);
        drawCaps (g, "Pads", filterCaption);

        // main panel
        auto mainF = mainArea.toFloat();
        g.setColour (panel);
        g.fillRoundedRectangle (mainF, 6.0f);
        g.setColour (line (0.08f));
        g.drawRoundedRectangle (mainF.reduced (0.5f), 6.0f, 1.0f);
        g.setColour (line (0.07f));
        g.drawVerticalLine (mainSplitX, (float) mainArea.getY() + 18.0f, (float) mainArea.getBottom() - 18.0f);

        // deck
        auto deck = deckRect.toFloat();
        g.setColour (panel);
        g.fillRoundedRectangle (deck, 6.0f);
        g.setColour (line (0.08f));
        g.drawRoundedRectangle (deck.reduced (0.5f), 6.0f, 1.0f);
        for (auto& grp : groups) drawSectionTitle (g, grp.name, grp.area);
        for (int x : separators)
        {
            g.setColour (line (0.07f));
            g.drawVerticalLine (x, (float) deckRect.getY() + 18.0f, (float) deckRect.getBottom() - 18.0f);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        headerArea = r.removeFromTop (56);
        {
            auto h = headerArea.reduced (24, 12);
            h.removeFromLeft (280);
            menuButton.setBounds (h.removeFromRight (32));
            h.removeFromRight (6);
            redoButton.setBounds (h.removeFromRight (32));
            h.removeFromRight (4);
            undoButton.setBounds (h.removeFromRight (32));
            h.removeFromRight (12);
            loadButton.setBounds (h.removeFromRight (96));
            h.removeFromRight (20);
            sampleInfoArea = h;
        }
        r.removeFromTop (10);
        toolbarArea = r.removeFromTop (30).reduced (24, 0);
        layoutToolbar();
        r.removeFromTop (10);
        wave.setBounds (r.removeFromTop (214).reduced (24, 0));
        r.removeFromTop (14);
        mainArea = r.removeFromTop (360).reduced (24, 0);
        {
            auto m = mainArea.reduced (18, 16);
            pads.setBounds (m.removeFromLeft (284));
            m.removeFromLeft (18);
            mainSplitX = m.getX();
            m.removeFromLeft (18);
            tabs.setBounds (m.removeFromTop (24));
            m.removeFromTop (14);
            for (Component* c : std::initializer_list<Component*> { &slicePanel, &randomPanel, &seqPanel }) c->setBounds (m);
        }
        r.removeFromTop (14);
        deckRect = r.removeFromTop (136).reduced (24, 0);
        layoutDeck();
    }

private:
    struct Group { String name; Rectangle<int> area; };

    void updateTabs()
    {
        slicePanel.setVisible (tabs.current == 0);
        randomPanel.setVisible (tabs.current == 1);
        seqPanel.setVisible (tabs.current == 2);
    }

    void layoutToolbar()
    {
        auto t = toolbarArea;
        modeCaption = t.removeFromLeft (56);
        modeBox.setBounds (t.removeFromLeft (128));
        t.removeFromLeft (10);
        if (gridBox.isVisible()) { gridBox.setBounds (t.removeFromLeft (90)); t.removeFromLeft (10); }
        if (sensitivity.isVisible())
        {
            t.removeFromLeft (8);
            sensitivity.setBounds (t.removeFromLeft (196));
            t.removeFromLeft (14);
            minLength.setBounds (t.removeFromLeft (196));
        }
        auto right = toolbarArea;
        zoomFit.setBounds (right.removeFromRight (44));
        right.removeFromRight (4);
        zoomIn.setBounds (right.removeFromRight (30));
        right.removeFromRight (4);
        zoomOut.setBounds (right.removeFromRight (30));
        right.removeFromRight (20);
        const int widths[kNumClasses] = { 72, 62, 78, 72, 74 };
        for (int c = kNumClasses - 1; c >= 0; --c)
        {
            classPills[c]->setBounds (right.removeFromRight (widths[c]).reduced (0, 2));
            right.removeFromRight (6);
        }
        filterCaption = right.removeFromRight (36);
    }

    void layoutDeck()
    {
        groups.clear();
        separators.clear();
        auto d = deckRect.reduced (20, 14);
        constexpr int gapW = 24;
        const int u = (d.getWidth() - 4 * gapW) * 10 / 178;  // 13 knobs + 3 combos (1.6 units)
        const int cw = u * 16 / 10;
        auto place = [&] (Component& c, int w, int top = 22) { c.setBounds (d.removeFromLeft (w).withTrimmedTop (top).withTrimmedBottom (2)); };
        auto placeCombo = [&] (Component& c, int w) { auto a = d.removeFromLeft (w); c.setBounds (a.withTrimmedTop (30).withHeight (46).reduced (6, 0)); };
        auto gap = [&] { d.removeFromLeft (gapW / 2); separators.push_back (d.getX()); d.removeFromLeft (gapW / 2); };

        groups.push_back ({ "Pitch", d.withWidth (3 * u) });
        place (gPitch, u); place (gFormant, u); place (gGlide, u);
        gap();
        groups.push_back ({ "Amp Envelope", d.withWidth (4 * u) });
        place (gAttack, u); place (gDecay, u); place (gSustain, u); place (gRelease, u);
        gap();
        groups.push_back ({ "Filter", d.withWidth (cw + 2 * u) });
        placeCombo (filterType, cw); place (gCutoff, u); place (gReso, u);
        gap();
        groups.push_back ({ "Playing", d.withWidth (3 * u + 2 * cw) });
        place (gVel, u); place (gVoices, u); place (gRoot, u); placeCombo (playMode, cw); placeCombo (keyMode, cw);
        gap();
        groups.push_back ({ "Output", d });
        place (gOutput, d.getWidth());
    }

    void showMenu()
    {
        PopupMenu m;
        auto k = proc.getKit();
        m.addItem (1, "Embed audio in the project", true, proc.getEmbedAudio());
        m.addSeparator();
        m.addItem (2, "Export selected slice as WAV...", k->hasSample());
        m.addItem (3, "Export all slices as WAVs...", k->hasSample());
        m.addItem (4, "Export pattern as WAV...", k->hasSample());
        m.addItem (5, "Export pattern as MIDI...");
        m.addSeparator();
        m.addItem (6, "Reset all slice settings", k->hasSample());
        m.addItem (7, "Re-slice (discard manual edits)", k->hasSample() && k->analysis != nullptr);
        m.addSeparator();
        m.addItem (8, "Open export folder");
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&menuButton), [this] (int r)
        {
            auto kit = proc.getKit();
            switch (r)
            {
                case 1: proc.setEmbedAudio (! proc.getEmbedAudio()); break;
                case 2: saveAs (proc.exportSliceWav (proc.getSelectedSlice())); break;
                case 3: exportAllSlices(); break;
                case 4: saveAs (proc.exportPatternWav()); break;
                case 5: saveAs (proc.exportPatternMidi()); break;
                case 6: proc.resetSliceParams (-1); break;
                case 7:
                {
                    auto s = kit->settings;
                    if (s.mode == SliceMode::Manual) s.mode = SliceMode::Syllables;
                    proc.updateKit ([s] (Kit& k) { k.slices = segment (*k.analysis, *k.sample, s, k.tempoHint); k.settings = s; k.rebuildKeyMap(); }, "Re-slice", true);
                    break;
                }
                case 8: File::getSpecialLocation (File::tempDirectory).getChildFile ("Morpheme").startAsProcess(); break;
                default: break;
            }
        });
    }

    void saveAs (const File& rendered)
    {
        if (! rendered.existsAsFile()) return;
        chooser = std::make_unique<FileChooser> ("Save", lastDir.getChildFile (rendered.getFileName()), "*" + rendered.getFileExtension());
        chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting, [this, rendered] (const FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f != File()) { rendered.copyFileTo (f); lastDir = f.getParentDirectory(); }
        });
    }

    void exportAllSlices()
    {
        chooser = std::make_unique<FileChooser> ("Choose a folder for the slices", lastDir);
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, [this] (const FileChooser& fc)
        {
            const auto dir = fc.getResult();
            if (! dir.isDirectory()) return;
            auto kit = proc.getKit();
            for (int pad = 0; pad < kit->numPads(); ++pad)
            {
                const int s = kit->sliceForPad (pad);
                if (s < 0) continue;
                const auto f = proc.exportSliceWav (s);
                if (f.existsAsFile())
                    f.copyFileTo (dir.getChildFile (String (pad + 1).paddedLeft ('0', 3) + " " + f.getFileName()));
            }
            lastDir = dir;
        });
    }

    MorphemeProcessor& proc;
    WaveformView wave;
    PadPanel pads;
    SlicePanel slicePanel;
    RandomPanel randomPanel;
    SequencerPanel seqPanel;
    TabStrip tabs;
    ComboBox modeBox, gridBox;
    MiniSlider sensitivity, minLength;
    OwnedArray<Pill> classPills;
    TextButton loadButton { "Load" };
    IconButton undoButton { "undo", [] (Graphics& g, Rectangle<float> r, Colour c) { g.setColour (c); g.fillPath (icons::undo (r, false)); } };
    IconButton redoButton { "redo", [] (Graphics& g, Rectangle<float> r, Colour c) { g.setColour (c); g.fillPath (icons::undo (r, true)); } };
    IconButton menuButton { "menu", [] (Graphics& g, Rectangle<float> r, Colour c)
    {
        g.setColour (c);
        const auto m = r.getCentre();
        for (int i = -1; i <= 1; ++i) g.fillEllipse (m.x + (float) i * 5.0f - 1.6f, m.y - 1.6f, 3.2f, 3.2f);
    } };
    IconButton zoomOut { "zoomOut", [] (Graphics& g, Rectangle<float> r, Colour c) { g.setColour (c); g.fillRect (r.withSizeKeepingCentre (9.0f, 1.5f)); } };
    IconButton zoomIn { "zoomIn", [] (Graphics& g, Rectangle<float> r, Colour c)
    {
        g.setColour (c); g.fillRect (r.withSizeKeepingCentre (9.0f, 1.5f)); g.fillRect (r.withSizeKeepingCentre (1.5f, 9.0f));
    } };
    TextButton zoomFit { "Fit" };
    Knob gPitch, gFormant, gGlide, gAttack, gDecay, gSustain, gRelease, gCutoff, gReso, gVel, gVoices, gRoot, gOutput;
    ChoiceBox filterType, playMode, keyMode;

    std::unique_ptr<FileChooser> chooser;
    File lastDir { File::getSpecialLocation (File::userMusicDirectory) };
    Rectangle<int> headerArea, sampleInfoArea, toolbarArea, modeCaption, filterCaption, mainArea, deckRect;
    int mainSplitX = 0;
    std::vector<Group> groups;
    std::vector<int> separators;
    bool wasBusy = false;
};

//==============================================================================
MorphemeEditor::MorphemeEditor (MorphemeProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&lnf);
    tooltips.setLookAndFeel (&lnf);
    content = std::make_unique<Content> (p);
    addAndMakeVisible (*content);

    setResizable (true, true);
    setResizeLimits (baseWidth * 3 / 4, baseHeight * 3 / 4, baseWidth * 2, baseHeight * 2);
    getConstrainer()->setFixedAspectRatio ((double) baseWidth / (double) baseHeight);
    setSize (baseWidth, baseHeight);
    setWantsKeyboardFocus (true);

    proc.addChangeListener (this);
    content->refresh();
    startTimerHz (30);
}

MorphemeEditor::~MorphemeEditor()
{
    proc.removeChangeListener (this);
    tooltips.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void MorphemeEditor::paint (Graphics& g)
{
    g.fillAll (colours::bg);
}

void MorphemeEditor::paintOverChildren (Graphics& g)
{
    if (! dragOver) return;
    g.setColour (colours::accent.withAlpha (0.08f));
    g.fillAll();
    g.setColour (colours::accent);
    g.drawRect (getLocalBounds(), 2);
}

void MorphemeEditor::resized()
{
    const float scale = (float) getWidth() / (float) baseWidth;
    content->setBounds (0, 0, baseWidth, baseHeight);
    content->setTransform (AffineTransform::scale (scale));
}

void MorphemeEditor::showTab (int i) { content->showTab (i); }

void MorphemeEditor::changeListenerCallback (ChangeBroadcaster*) { content->refresh(); }
void MorphemeEditor::timerCallback() { content->tick(); }

bool MorphemeEditor::keyPressed (const KeyPress& key)
{
    const auto mods = key.getModifiers();
    if (key == KeyPress ('z', ModifierKeys::commandModifier, 0)) { proc.undo(); return true; }
    if (key == KeyPress ('z', ModifierKeys::commandModifier | ModifierKeys::shiftModifier, 0)
        || key == KeyPress ('y', ModifierKeys::commandModifier, 0)) { proc.redo(); return true; }
    if (key.isKeyCode (KeyPress::leftKey)) { content->selectRelative (-1); return true; }
    if (key.isKeyCode (KeyPress::rightKey)) { content->selectRelative (+1); return true; }
    if (key.isKeyCode (KeyPress::spaceKey)) { content->previewSelected (true); previewHeld = true; return true; }
    if (key.isKeyCode (KeyPress::deleteKey) || key.isKeyCode (KeyPress::backspaceKey)) { proc.removeBoundary (proc.getSelectedSlice()); return true; }
    if (! mods.isAnyModifierKeyDown() && (key.getTextCharacter() == 'r' || key.getTextCharacter() == 'R')) { content->rollAll(); return true; }
    if (key == KeyPress ('o', ModifierKeys::commandModifier, 0)) { content->browse(); return true; }
    return false;
}

bool MorphemeEditor::keyStateChanged (bool isKeyDown)
{
    if (! isKeyDown && previewHeld && ! KeyPress::isKeyCurrentlyDown (KeyPress::spaceKey))
    {
        previewHeld = false;
        content->previewSelected (false);
        return true;
    }
    return false;
}

bool MorphemeEditor::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files) if (MorphemeProcessor::isSupportedFile (f)) return true;
    return false;
}

void MorphemeEditor::filesDropped (const StringArray& files, int, int)
{
    dragOver = false;
    repaint();
    for (auto& f : files)
        if (MorphemeProcessor::isSupportedFile (f)) { proc.loadFile (File (f)); break; }
}
