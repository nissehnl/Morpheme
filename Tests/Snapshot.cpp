// Renders the Morpheme editor to a PNG for visual review, and checks the plugin state round trip.
//   MorphemeSnapshot <out.png> <sample.wav> [tab 0..2] [scale]
//   MorphemeSnapshot --state-test <sample.wav>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <iostream>

using namespace juce;

class SnapshotApp final : public JUCEApplication, private Timer
{
public:
    const String getApplicationName() override { return "MorphemeSnapshot"; }
    const String getApplicationVersion() override { return "1.0"; }

    void initialise (const String& cmd) override
    {
        auto args = StringArray::fromTokens (cmd, true);
        for (auto& a : args) a = a.unquoted();
        if (args[0] == "--state-test")
        {
            stateOk = stateTest (File (args[1]));
            stateMode = true;
            startTimer (50);
            return;
        }

        outPath = args.size() > 0 ? args[0] : String ("snapshot.png");
        const File sample (args[1]);
        tab = args.size() > 2 ? args[2].getIntValue() : 0;
        scale = args.size() > 3 ? args[3].getFloatValue() : 1.0f;

        proc = std::make_unique<MorphemeProcessor>();
        proc->setPlayConfigDetails (0, 2, 48000.0, 512);
        proc->prepareToPlay (48000.0, 512);
        if (sample.existsAsFile())
        {
            proc->loadFileSync (sample);
            proc->setSelectedSlice (3);
            if (tab >= 1) proc->roll (0x1ff & ~(1u << 8));
            if (tab >= 1) proc->roll (1u << 1);
            proc->generatePattern();
            proc->updateKit ([] (morpheme::Kit& k) { k.slices[3].p.pitchSemis = 3; k.slices[3].p.trimEnd = 0.1f; k.slices[3].locks = morpheme::lockPitch; }, "Edit slice 4", true);
        }

        editor.reset (dynamic_cast<MorphemeEditor*> (proc->createEditorIfNeeded()));
        editor->showTab (tab);
        editor->setSize ((int) (MorphemeEditor::baseWidth * scale), (int) (MorphemeEditor::baseHeight * scale));
        editor->setVisible (true);
        startTimer (30);
    }

    void shutdown() override { editor.reset(); proc.reset(); restored.reset(); }

private:
    void timerCallback() override
    {
        if (stateMode)
        {
            // the restored processor analyses in the background; wait for it
            if ((restored->getKit()->analysis == nullptr || restored->isBusy()) && ++ticks < 400) return;
            stopTimer();
            const bool ready = restored->getKit()->analysis != nullptr;
            std::cout << "analysis after restore: " << (ready ? "ready" : "missing") << std::endl;
            setApplicationReturnValue (stateOk && ready ? 0 : 1);
            restored.reset();
            quit();
            return;
        }
        // play a few pads so playheads and pad highlights show
        AudioBuffer<float> buf (2, 512);
        MidiBuffer midi;
        if (ticks == 2) { midi.addEvent (MidiMessage::noteOn (1, 63, (uint8) 100), 0); midi.addEvent (MidiMessage::noteOn (1, 66, (uint8) 90), 0); }
        for (int i = 0; i < 3; ++i) { proc->processBlock (buf, midi); midi.clear(); }
        if (++ticks < 12) return;
        stopTimer();
        auto img = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        File f (outPath); f.deleteFile();
        { FileOutputStream os (f); PNGImageFormat().writeImageToStream (img, os); }
        std::cout << "wrote " << f.getFullPathName() << " " << img.getWidth() << "x" << img.getHeight() << std::endl;
        quit();
    }

    bool stateTest (const File& sample)
    {
        MorphemeProcessor a;
        a.prepareToPlay (44100.0, 256);
        if (! a.loadFileSync (sample)) { std::cout << "load failed" << std::endl; return false; }
        a.roll (0x1ff);
        a.generatePattern();
        a.setSelectedSlice (2);
        MemoryBlock mb;
        a.getStateInformation (mb);
        restored = std::make_unique<MorphemeProcessor>();
        auto& b = *restored;
        b.prepareToPlay (48000.0, 256);
        b.setStateInformation (mb.getData(), (int) mb.getSize());
        auto ka = a.getKit(), kb = b.getKit();
        bool ok = kb->hasSample() && ka->slices.size() == kb->slices.size() && ka->keyMap == kb->keyMap
                  && ka->sample->audio.getNumSamples() == kb->sample->audio.getNumSamples();
        float maxDiff = 0.0f;
        if (ok)
        {
            for (size_t i = 0; i < ka->slices.size(); ++i)
                ok = ok && ka->slices[i].start == kb->slices[i].start && ka->slices[i].p == kb->slices[i].p;
            for (int c = 0; c < ka->sample->audio.getNumChannels(); ++c)
                for (int i = 0; i < ka->sample->audio.getNumSamples(); ++i)
                    maxDiff = jmax (maxDiff, std::abs (ka->sample->audio.getSample (c, i) - kb->sample->audio.getSample (c, i)));
            for (int i = 0; i < morpheme::Pattern::kMaxSteps; ++i)
                ok = ok && ka->pattern.steps[(size_t) i].pad == kb->pattern.steps[(size_t) i].pad;
        }
        ok = ok && maxDiff < 1.0e-6f;
        std::cout << "state: " << mb.getSize() / 1024 << " KiB, " << ka->slices.size() << " slices, max sample diff " << maxDiff
                  << (ok ? "  -> round trip OK" : "  -> MISMATCH") << std::endl;
        // a second save must give the same bytes as long as nothing changed
        MemoryBlock mb2;
        b.getStateInformation (mb2);
        std::cout << "re-saved state: " << mb2.getSize() / 1024 << " KiB" << std::endl;

        // presets: factory -> user file -> init -> user file restores params and dice setup
        auto paramValues = [] (MorphemeProcessor& p)
        {
            String s;
            for (auto* x : p.getParameters()) s << String (x->getValue(), 4) << ' ';
            return s;
        };
        a.loadFactoryPreset (3);
        const auto presetParams = paramValues (a);
        const auto presetScale = a.randomSettings.scaleLock;
        const File tmp = File::getSpecialLocation (File::tempDirectory).getChildFile ("morpheme-preset-test.mphpreset");
        bool pOk = a.saveUserPreset (tmp);
        a.loadFactoryPreset (0);
        pOk = pOk && paramValues (a) != presetParams && ! a.randomSettings.scaleLock;
        pOk = pOk && a.loadUserPreset (tmp) && paramValues (a) == presetParams && a.randomSettings.scaleLock == presetScale
              && a.getKit()->slices.size() == ka->slices.size();
        tmp.deleteFile();
        std::cout << "preset round trip: " << (pOk ? "OK" : "FAILED") << std::endl;

        // kit file: everything incl. the sample
        const File kitFile = File::getSpecialLocation (File::tempDirectory).getChildFile ("morpheme-kit-test.morpheme");
        bool kOk = a.saveKit (kitFile);
        MorphemeProcessor c;
        c.prepareToPlay (44100.0, 256);
        kOk = kOk && c.loadFile (kitFile) && c.getKit()->slices.size() == ka->slices.size() && c.getPresetName() == a.getPresetName();
        kitFile.deleteFile();
        std::cout << "kit file round trip: " << (kOk ? "OK" : "FAILED") << std::endl;
        return ok && pOk && kOk;
    }

    std::unique_ptr<MorphemeProcessor> proc, restored;
    bool stateMode = false, stateOk = false;
    std::unique_ptr<MorphemeEditor> editor;
    String outPath;
    float scale = 1.0f;
    int tab = 0, ticks = 0;
};

START_JUCE_APPLICATION (SnapshotApp)
JUCE_MAIN_FUNCTION_DEFINITION
