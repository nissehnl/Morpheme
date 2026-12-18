#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "dsp/Resampler.h"
#include "model/Presets.h"

using namespace juce;
using namespace morpheme;

namespace
{
    constexpr int kStateVersion = 1;
    constexpr double kMaxSeconds = 20.0 * 60.0;
    constexpr double kEmbedLimitSeconds = 10.0 * 60.0;

    String floatsToString (const std::vector<int>& v)
    {
        String s;
        for (size_t i = 0; i < v.size(); ++i) { if (i) s << ' '; s << v[i]; }
        return s;
    }
}

//==============================================================================
struct MorphemeProcessor::LoadResult
{
    std::shared_ptr<SampleData> sample;
    std::shared_ptr<Analysis> analysis;
    std::shared_ptr<PlaybackBuffer> playback;
};

//==============================================================================
AudioProcessorValueTreeState::ParameterLayout MorphemeProcessor::createLayout()
{
    AudioProcessorValueTreeState::ParameterLayout layout;
    using Range = NormalisableRange<float>;

    auto msRange = [] (float max, float centre)
    {
        Range r (0.0f, max, 0.1f);
        r.setSkewForCentre (centre);
        return r;
    };
    auto msText = [] (float v, int) { return v < 1000.0f ? String (v, v < 10.0f ? 1 : 0) + " ms" : String (v / 1000.0f, 2) + " s"; };
    auto semiText = [] (float v, int) { return (v > 0.005f ? "+" : "") + String (v, 1) + " st"; };

    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::pitch, 1 }, "Pitch", Range (-24.0f, 24.0f, 0.01f), 0.0f,
        AudioParameterFloatAttributes().withLabel ("st").withStringFromValueFunction (semiText)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::formant, 1 }, "Formant", Range (-12.0f, 12.0f, 0.01f), 0.0f,
        AudioParameterFloatAttributes().withLabel ("st").withStringFromValueFunction (semiText)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::glide, 1 }, "Glide", msRange (2000.0f, 150.0f), 0.0f,
        AudioParameterFloatAttributes().withLabel ("ms").withStringFromValueFunction (msText)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::velSens, 1 }, "Velocity", Range (0.0f, 1.0f, 0.01f), 0.7f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; })));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::attack, 1 }, "Attack", msRange (2000.0f, 80.0f), 1.0f,
        AudioParameterFloatAttributes().withLabel ("ms").withStringFromValueFunction (msText)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::decay, 1 }, "Decay", msRange (4000.0f, 300.0f), 300.0f,
        AudioParameterFloatAttributes().withLabel ("ms").withStringFromValueFunction (msText)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::sustain, 1 }, "Sustain", Range (0.0f, 1.0f, 0.01f), 1.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; })));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::release, 1 }, "Release", msRange (4000.0f, 250.0f), 60.0f,
        AudioParameterFloatAttributes().withLabel ("ms").withStringFromValueFunction (msText)));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::filterType, 1 }, "Filter", StringArray { "Off", "Low-pass", "High-pass", "Band-pass" }, 0));
    {
        Range r (20.0f, 20000.0f, 1.0f);
        r.setSkewForCentre (1000.0f);
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::cutoff, 1 }, "Cutoff", r, 20000.0f,
            AudioParameterFloatAttributes().withLabel ("Hz").withStringFromValueFunction ([] (float v, int)
            { return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : String (roundToInt (v)) + " Hz"; })));
    }
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::resonance, 1 }, "Resonance", Range (0.0f, 1.0f, 0.01f), 0.15f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; })));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::output, 1 }, "Output", Range (-36.0f, 12.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction ([] (float v, int) { return (v > 0.05f ? "+" : "") + String (v, 1) + " dB"; })));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { ParamID::polyphony, 1 }, "Voices", 1, 32, 16));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::playMode, 1 }, "Play Mode", StringArray { "One-Shot", "Gate" }, 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::keyMode, 1 }, "Key Mode", StringArray { "Slices", "Chromatic" }, 0));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { ParamID::rootNote, 1 }, "Root Key", 0, 108, 60,
        AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return MidiMessage::getMidiNoteName (v, true, true, 3); })));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::bendRange, 1 }, "Bend Range", Range (0.0f, 24.0f, 1.0f), 2.0f,
        AudioParameterFloatAttributes().withLabel ("st")));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamID::seqOn, 1 }, "Sequencer", kIsGenerator));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::seqTempo, 1 }, "Tempo", Range (40.0f, 240.0f, 0.1f), 120.0f,
        AudioParameterFloatAttributes().withLabel ("BPM")));
    return layout;
}

//==============================================================================
MorphemeProcessor::MorphemeProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "MorphemeParams", createLayout())
{
    formats.registerBasicFormats();
    auto k = std::make_shared<Kit>();
    k->pattern.numSteps = 16;
    publish (k, "Init", true);
    startTimerHz (2);
}

MorphemeProcessor::~MorphemeProcessor()
{
    stopTimer();
    *alive = false;
    progress.cancel = true;
    pool.removeAllJobs (true, 20000);
}

bool MorphemeProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == AudioChannelSet::stereo() || out == AudioChannelSet::mono();
}

//==============================================================================
// Kit management

void MorphemeProcessor::publish (KitPtr kit, const String& label, bool addToHistory)
{
    const ScopedLock sl (kitLock);
    liveKit.store (kit);
    graveyard.push_back (kit);
    if (addToHistory)
    {
        if (historyIndex + 1 < (int) history.size())
            history.erase (history.begin() + historyIndex + 1, history.end());
        history.push_back ({ kit, label });
        if (history.size() > 200) history.erase (history.begin());
        historyIndex = (int) history.size() - 1;
    }
    sendChangeMessage();
}

void MorphemeProcessor::updateKit (const std::function<void (Kit&)>& fn, const String& label, bool addToHistory)
{
    auto k = std::make_shared<Kit> (*getKit());
    fn (*k);
    publish (k, label, addToHistory);
}

void MorphemeProcessor::commitHistory (const String& label)
{
    const ScopedLock sl (kitLock);
    auto k = liveKit.load();
    if (historyIndex >= 0 && history[(size_t) historyIndex].kit == k) return;
    if (historyIndex + 1 < (int) history.size())
        history.erase (history.begin() + historyIndex + 1, history.end());
    history.push_back ({ k, label });
    if (history.size() > 200) history.erase (history.begin());
    historyIndex = (int) history.size() - 1;
    sendChangeMessage();
}

bool MorphemeProcessor::canUndo() const { const ScopedLock sl (kitLock); return historyIndex > 0; }
bool MorphemeProcessor::canRedo() const { const ScopedLock sl (kitLock); return historyIndex + 1 < (int) history.size(); }
void MorphemeProcessor::undo() { jumpToHistory (getHistoryIndex() - 1); }
void MorphemeProcessor::redo() { jumpToHistory (getHistoryIndex() + 1); }

void MorphemeProcessor::jumpToHistory (int index)
{
    const ScopedLock sl (kitLock);
    if (! isPositiveAndBelow (index, (int) history.size())) return;
    historyIndex = index;
    auto k = history[(size_t) index].kit;
    // keep the newest analysis/playback data of the same sample
    auto cur = liveKit.load();
    if (cur != nullptr && cur->sample == k->sample && (k->analysis != cur->analysis || k->playback != cur->playback))
    {
        auto copy = std::make_shared<Kit> (*k);
        if (copy->analysis == nullptr) copy->analysis = cur->analysis;
        copy->playback = cur->playback;
        k = copy;
        history[(size_t) index].kit = k;
    }
    liveKit.store (k);
    graveyard.push_back (k);
    sendChangeMessage();
}

StringArray MorphemeProcessor::getHistoryLabels() const
{
    const ScopedLock sl (kitLock);
    StringArray a;
    for (auto& h : history) a.add (h.label);
    return a;
}

int MorphemeProcessor::getHistoryIndex() const { const ScopedLock sl (kitLock); return historyIndex; }

void MorphemeProcessor::timerCallback()
{
    // free kits nobody (history, live kit, voices) refers to any more
    const ScopedLock sl (kitLock);
    graveyard.erase (std::remove_if (graveyard.begin(), graveyard.end(), [] (const KitPtr& k) { return k.use_count() <= 1; }),
                     graveyard.end());
}

//==============================================================================
// Loading

bool MorphemeProcessor::isSupportedFile (const String& path)
{
    const auto ext = File (path).getFileExtension().toLowerCase();
    return ext == ".morpheme" || ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac" || ext == ".mp3" || ext == ".ogg";
}

String MorphemeProcessor::getSupportedWildcard() { return "*.morpheme;*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg"; }

String MorphemeProcessor::getStatus() const { const ScopedLock sl (statusLock); return status; }
void MorphemeProcessor::setStatus (const String& s)
{
    { const ScopedLock sl (statusLock); status = s; }
    sendChangeMessage();
}

std::shared_ptr<MorphemeProcessor::LoadResult> MorphemeProcessor::runLoad (const File& file, AnalysisProgress& prog, String& error)
{
    std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr) { error = "Unsupported or unreadable file"; return nullptr; }
    if (reader->lengthInSamples <= 0 || reader->sampleRate <= 0) { error = "File contains no audio"; return nullptr; }
    if ((double) reader->lengthInSamples / reader->sampleRate > kMaxSeconds) { error = "File is longer than 20 minutes"; return nullptr; }

    auto res = std::make_shared<LoadResult>();
    res->sample = std::make_shared<SampleData>();
    auto& sd = *res->sample;
    const int n = (int) reader->lengthInSamples;
    const int srcCh = (int) reader->numChannels;
    AudioBuffer<float> tmp (srcCh, n);
    reader->read (&tmp, 0, n, 0, true, true);
    // keep mono or stereo; fold down anything wider
    const int ch = srcCh >= 2 ? 2 : 1;
    sd.audio.setSize (ch, n);
    if (srcCh <= 2)
        for (int c = 0; c < ch; ++c) sd.audio.copyFrom (c, 0, tmp, c, 0, n);
    else
    {
        sd.audio.clear();
        for (int c = 0; c < srcCh; ++c) sd.audio.addFrom (c % 2, 0, tmp, c, 0, n, 2.0f / (float) srcCh);
    }
    sd.sampleRate = reader->sampleRate;
    sd.name = file.getFileNameWithoutExtension();
    sd.path = file.getFullPathName();
    sd.embed = embedAudio && (double) n / sd.sampleRate <= kEmbedLimitSeconds;
    prog.value = 0.05f;
    if (prog.cancel) return nullptr;

    res->analysis = analyseAudio (sd.audio, sd.sampleRate, &prog);
    if (res->analysis == nullptr) return nullptr;

    // lossless copy for the plugin state
    if (sd.embed)
    {
        FlacAudioFormat flac;
        auto* os = new MemoryOutputStream (sd.flac, false);
        std::unique_ptr<AudioFormatWriter> w (flac.createWriterFor (os, sd.sampleRate, (unsigned int) ch, 24, {}, 5));
        if (w != nullptr) w->writeFromAudioSampleBuffer (sd.audio, 0, n);
        else delete os;
    }
    return res;
}

void MorphemeProcessor::applyLoadResult (std::shared_ptr<LoadResult> res, const File& file)
{
    auto kit = std::make_shared<Kit>();
    auto old = getKit();
    kit->settings = old->settings;
    if (kit->settings.mode == SliceMode::Manual) kit->settings.mode = SliceMode::Syllables;
    kit->classMask = old->classMask;
    kit->pattern = old->pattern;
    kit->tempoHint = hostBpm.load();
    kit->sample = res->sample;
    kit->analysis = res->analysis;
    kit->slices = segment (*res->analysis, *res->sample, kit->settings, hostBpm.load());
    kit->rebuildKeyMap();
    selectedSlice = 0;
    publish (kit, "Load " + file.getFileName(), true);
    setStatus (String (kit->slices.size()) + " slices");
    if (currentRate > 0.0 && std::abs (currentRate - res->sample->sampleRate) > 0.5)
        startPlaybackResample (res->sample, currentRate);
}

bool MorphemeProcessor::loadFile (const File& file)
{
    if (! file.existsAsFile()) return false;
    if (file.hasFileExtension (".morpheme")) return loadKit (file);
    progress.cancel = true;
    pool.removeAllJobs (true, 5000);
    progress.cancel = false;
    progress.value = 0.0f;
    busy = true;
    setStatus ("Analysing " + file.getFileName());
    const int gen = ++generation;
    std::weak_ptr<bool> token = alive;

    pool.addJob ([this, file, gen, token]
    {
        String error;
        auto res = runLoad (file, progress, error);
        MessageManager::callAsync ([this, res, error, file, gen, token]
        {
            if (token.expired() || gen != generation.load()) return;
            busy = false;
            if (res == nullptr) { setStatus (error.isEmpty() ? "Cancelled" : error); return; }
            applyLoadResult (res, file);
        });
    });
    return true;
}

bool MorphemeProcessor::loadFileSync (const File& file)
{
    String error;
    progress.cancel = false;
    auto res = runLoad (file, progress, error);
    if (res == nullptr) { setStatus (error); return false; }
    applyLoadResult (res, file);
    return true;
}

void MorphemeProcessor::waitUntilIdle (int timeoutMs)
{
    const auto end = Time::getMillisecondCounter() + (uint32) timeoutMs;
    // waits for the worker; results are applied on the message thread afterwards
    const bool onMessageThread = MessageManager::getInstance()->isThisTheMessageThread();
    while ((pool.getNumJobs() > 0 || (busy.load() && ! onMessageThread)) && Time::getMillisecondCounter() < end)
        Thread::sleep (10);
}

void MorphemeProcessor::startBackgroundAnalysis (std::shared_ptr<const SampleData> sample)
{
    busy = true;
    progress.cancel = false;
    setStatus ("Analysing " + sample->name);
    const int gen = ++generation;
    std::weak_ptr<bool> token = alive;
    const double rate = currentRate;
    pool.addJob ([this, sample, gen, token, rate]
    {
        auto an = analyseAudio (sample->audio, sample->sampleRate, &progress);
        std::shared_ptr<PlaybackBuffer> pb;
        if (an != nullptr && rate > 0.0 && std::abs (rate - sample->sampleRate) > 0.5)
        {
            pb = std::make_shared<PlaybackBuffer>();
            const int len = SincResampler::outputLength (sample->audio.getNumSamples(), sample->sampleRate, rate);
            pb->audio.setSize (sample->audio.getNumChannels(), len);
            pb->sampleRate = rate;
            SincResampler rs;
            for (int c = 0; c < sample->audio.getNumChannels(); ++c)
                rs.process (sample->audio.getReadPointer (c), sample->audio.getNumSamples(), sample->sampleRate,
                            pb->audio.getWritePointer (c), len, rate, &progress.cancel);
        }
        MessageManager::callAsync ([this, sample, an, pb, gen, token]
        {
            if (token.expired() || gen != generation.load()) return;
            busy = false;
            if (an == nullptr) return;
            const ScopedLock sl (kitLock);
            // attach to every kit of this sample (live + history)
            auto patch = [&] (KitPtr k) -> KitPtr
            {
                if (k == nullptr || k->sample != sample) return k;
                auto c = std::make_shared<Kit> (*k);
                c->analysis = an;
                if (pb != nullptr) c->playback = pb;
                for (auto& s : c->slices) classifySlice (s, *an);
                graveyard.push_back (c);
                return c;
            };
            for (auto& h : history) h.kit = patch (h.kit);
            auto live = liveKit.load();
            liveKit.store (historyIndex >= 0 && history[(size_t) historyIndex].kit->sample == sample
                               ? history[(size_t) historyIndex].kit : patch (live));
            setStatus (String (liveKit.load()->slices.size()) + " slices");
        });
    });
}

void MorphemeProcessor::startPlaybackResample (std::shared_ptr<const SampleData> sample, double rate)
{
    std::weak_ptr<bool> token = alive;
    const int gen = generation.load();
    pool.addJob ([this, sample, rate, token, gen]
    {
        auto pb = std::make_shared<PlaybackBuffer>();
        const int len = SincResampler::outputLength (sample->audio.getNumSamples(), sample->sampleRate, rate);
        pb->audio.setSize (sample->audio.getNumChannels(), len);
        pb->sampleRate = rate;
        SincResampler rs;
        for (int c = 0; c < sample->audio.getNumChannels(); ++c)
            if (! rs.process (sample->audio.getReadPointer (c), sample->audio.getNumSamples(), sample->sampleRate,
                              pb->audio.getWritePointer (c), len, rate, &progress.cancel))
                return;
        MessageManager::callAsync ([this, sample, pb, token, gen]
        {
            if (token.expired() || gen != generation.load()) return;
            const ScopedLock sl (kitLock);
            for (auto& h : history)
            {
                if (h.kit->sample != sample) continue;
                auto c = std::make_shared<Kit> (*h.kit);
                c->playback = pb;
                h.kit = c;
                graveyard.push_back (c);
            }
            auto live = liveKit.load();
            if (live->sample == sample)
            {
                auto c = std::make_shared<Kit> (*live);
                c->playback = pb;
                liveKit.store (c);
                graveyard.push_back (c);
            }
        });
    });
}

//==============================================================================
// Slicing / editing

void MorphemeProcessor::setSliceSettings (const SliceSettings& s, bool addToHistory)
{
    auto cur = getKit();
    if (cur->settings == s) return;
    if (! cur->hasSample() || cur->analysis == nullptr)
    {
        updateKit ([s] (Kit& k) { k.settings = s; }, "Slice settings", false);
        return;
    }
    const double bpm = hostBpm.load();
    updateKit ([s, bpm] (Kit& k)
    {
        k.settings = s;
        k.tempoHint = bpm;
        k.slices = segment (*k.analysis, *k.sample, s, bpm);
        k.rebuildKeyMap();
    }, String ("Slice: ") + kModeNames[(int) s.mode], addToHistory);
    if (selectedSlice.load() >= (int) getKit()->slices.size()) selectedSlice = 0;
}

void MorphemeProcessor::setClassMask (uint32_t mask)
{
    updateKit ([mask] (Kit& k) { k.classMask = mask; k.rebuildKeyMap(); }, "Class filter", true);
}

void MorphemeProcessor::moveBoundary (int si, int64_t newStart, bool snap, bool addToHistory)
{
    auto cur = getKit();
    if (! isPositiveAndBelow (si, (int) cur->slices.size()) || si == 0) return;
    updateKit ([si, newStart, snap] (Kit& k)
    {
        auto& a = k.slices[(size_t) si - 1];
        auto& b = k.slices[(size_t) si];
        const int64_t minLen = (int64_t) (0.01 * k.sample->sampleRate);
        int64_t p = std::clamp<int64_t> (newStart, a.start + minLen, b.end - minLen);
        if (snap) p = std::clamp<int64_t> (snapToZeroCrossing (*k.sample, p), a.start + minLen, b.end - minLen);
        a.end = b.start = p;
        if (k.analysis) { classifySlice (a, *k.analysis); classifySlice (b, *k.analysis); }
    }, "Move marker", addToHistory);
}

void MorphemeProcessor::addBoundary (int64_t position)
{
    auto cur = getKit();
    if (! cur->hasSample()) return;
    int si = -1;
    for (int i = 0; i < (int) cur->slices.size(); ++i)
        if (position > cur->slices[(size_t) i].start && position < cur->slices[(size_t) i].end) si = i;
    if (si < 0) return;
    updateKit ([si, position] (Kit& k)
    {
        const int64_t minLen = (int64_t) (0.01 * k.sample->sampleRate);
        auto s = k.slices[(size_t) si];
        int64_t p = snapToZeroCrossing (*k.sample, position);
        if (p - s.start < minLen || s.end - p < minLen) return;
        Slice b = s;
        k.slices[(size_t) si].end = p;
        b.start = p;
        if (k.analysis) { classifySlice (k.slices[(size_t) si], *k.analysis); classifySlice (b, *k.analysis); }
        k.slices.insert (k.slices.begin() + si + 1, b);
        // keep the pad mapping of the other slices; the new slice goes after its parent
        const int parentPad = k.padForSlice (si);
        for (auto& m : k.keyMap) if (m > si) ++m;
        if (k.classVisible (b.cls) && (int) k.keyMap.size() < kMaxPads)
            k.keyMap.insert (k.keyMap.begin() + (parentPad >= 0 ? parentPad + 1 : (int) k.keyMap.size()), si + 1);
        k.settings.mode = SliceMode::Manual;
    }, "Add marker", true);
}

void MorphemeProcessor::removeBoundary (int si)
{
    auto cur = getKit();
    if (si <= 0 || si >= (int) cur->slices.size()) return;
    mergeSlices (si - 1, si);
}

void MorphemeProcessor::mergeSlices (int first, int last)
{
    auto cur = getKit();
    first = jmax (0, first);
    last = jmin ((int) cur->slices.size() - 1, last);
    if (last <= first) return;
    updateKit ([first, last] (Kit& k)
    {
        k.slices[(size_t) first].end = k.slices[(size_t) last].end;
        if (k.analysis) classifySlice (k.slices[(size_t) first], *k.analysis);
        k.slices.erase (k.slices.begin() + first + 1, k.slices.begin() + last + 1);
        const int removed = last - first;
        std::vector<int> map;
        for (int m : k.keyMap)
        {
            if (m > first && m <= last) continue;
            map.push_back (m > last ? m - removed : m);
        }
        k.keyMap = map;
        if (k.padForSlice (first) < 0 && k.classVisible (k.slices[(size_t) first].cls)) k.rebuildKeyMap();
        k.settings.mode = SliceMode::Manual;
    }, "Merge slices", true);
    if (selectedSlice.load() > first) selectedSlice = first;
}

void MorphemeProcessor::resetSliceParams (int si)
{
    updateKit ([si] (Kit& k)
    {
        for (int i = 0; i < (int) k.slices.size(); ++i)
            if (si < 0 || i == si) { k.slices[(size_t) i].p = SliceParams {}; k.slices[(size_t) i].locks = 0; }
        if (si < 0) k.rebuildKeyMap();
    }, si < 0 ? "Reset all slices" : "Reset slice", true);
}

void MorphemeProcessor::setSelectedSlice (int s)
{
    if (selectedSlice.exchange (s) != s) sendChangeMessage();
}

//==============================================================================
// Randomizer

void MorphemeProcessor::roll (uint32_t mask, int onlySlice)
{
    if (randomSettings.autoSeed)
        randomSettings.seed = (randomSettings.seed % 99999) + 1;
    const auto rs = randomSettings;
    StringArray names;
    for (int c = 0; c < kNumRandomCategories; ++c)
        if ((mask >> c) & 1u) names.add (kRandomCategoryNames[c]);
    const String what = names.size() >= kNumRandomCategories - 1 ? String ("All") : names.joinIntoString (", ");
    updateKit ([&] (Kit& k) { Randomizer::apply (k, rs, mask, onlySlice); },
               "Roll " + what + " #" + String (rs.seed), true);
}

void MorphemeProcessor::generatePattern()
{
    const auto rs = randomSettings;
    const auto gs = generatorSettings;
    updateKit ([&] (Kit& k) { PatternGenerator::generate (k, rs, gs); }, "Generate #" + String (gs.seed), true);
}

//==============================================================================
// Preview

void MorphemeProcessor::previewSlice (int slice, bool on, float velocity)
{
    const auto scope = previewFifo.write (1);
    if (scope.blockSize1 > 0) previewEvents[(size_t) scope.startIndex1] = { slice, -1, on, velocity };
    else if (scope.blockSize2 > 0) previewEvents[(size_t) scope.startIndex2] = { slice, -1, on, velocity };
}

void MorphemeProcessor::previewNote (int note, bool on, float velocity)
{
    const auto scope = previewFifo.write (1);
    if (scope.blockSize1 > 0) previewEvents[(size_t) scope.startIndex1] = { -1, note, on, velocity };
    else if (scope.blockSize2 > 0) previewEvents[(size_t) scope.startIndex2] = { -1, note, on, velocity };
}

//==============================================================================
// Audio

GlobalParams MorphemeProcessor::readGlobalParams() const
{
    auto v = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    GlobalParams gp;
    gp.pitchSemis = v (ParamID::pitch);
    gp.formantSemis = v (ParamID::formant);
    gp.glideMs = v (ParamID::glide);
    gp.velSens = v (ParamID::velSens);
    gp.attack = v (ParamID::attack) * 0.001f;
    gp.decay = v (ParamID::decay) * 0.001f;
    gp.sustain = v (ParamID::sustain);
    gp.release = jmax (0.001f, v (ParamID::release) * 0.001f);
    gp.filterType = (int) v (ParamID::filterType);
    gp.cutoffHz = v (ParamID::cutoff);
    gp.resonance = v (ParamID::resonance);
    gp.outputGain = Decibels::decibelsToGain (v (ParamID::output), -36.0f);
    gp.polyphony = (int) v (ParamID::polyphony);
    gp.gateMode = v (ParamID::playMode) > 0.5f;
    gp.chromatic = v (ParamID::keyMode) > 0.5f;
    gp.rootNote = (int) v (ParamID::rootNote);
    gp.bendRange = v (ParamID::bendRange);
    gp.chromaticSlice = selectedSlice.load();
    return gp;
}

void MorphemeProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
    numPendingOffs = 0;
    seqLastStepIndex = std::numeric_limits<int64_t>::min();
    seqPpq = 0.0;   // a generator render starts on step 1
    const bool rateChanged = std::abs (currentRate - sampleRate) > 0.5;
    currentRate = sampleRate;
    if (rateChanged)
    {
        auto k = getKit();
        if (k->hasSample() && std::abs (k->sample->sampleRate - sampleRate) > 0.5
            && (k->playback == nullptr || std::abs (k->playback->sampleRate - sampleRate) > 0.5))
        {
            if (MessageManager::getInstanceWithoutCreating() != nullptr)
                startPlaybackResample (k->sample, sampleRate);
        }
    }
}

void MorphemeProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    buffer.clear();
    const auto gp = readGlobalParams();
    engine.setKit (liveKit.load());
    handleSequencer (midi, buffer.getNumSamples());
    runEngine (buffer, midi, gp);
    buffer.applyGain (gp.outputGain);
    outputPeak = jmax (outputPeak.load() * 0.9f, buffer.getMagnitude (0, buffer.getNumSamples()));
}

void MorphemeProcessor::runEngine (AudioBuffer<float>& buffer, MidiBuffer& midi, const GlobalParams& gp)
{
    // previews first
    {
        const auto scope = previewFifo.read (previewFifo.getNumReady());
        auto handle = [&] (int i)
        {
            const auto& e = previewEvents[(size_t) i];
            if (e.slice >= 0)
            {
                if (e.on) engine.previewSlice (e.slice, e.velocity, gp);
                else engine.noteOff (SamplerEngine::kPreviewNote, gp);
            }
            else if (e.on) engine.noteOn (e.note, e.velocity, gp);
            else engine.noteOff (e.note, gp);
        };
        for (int i = 0; i < scope.blockSize1; ++i) handle (scope.startIndex1 + i);
        for (int i = 0; i < scope.blockSize2; ++i) handle (scope.startIndex2 + i);
    }

    int pos = 0;
    const int n = buffer.getNumSamples();
    for (const auto meta : midi)
    {
        const int t = jlimit (0, n, meta.samplePosition);
        if (t > pos) { engine.render (buffer, pos, t - pos, gp); pos = t; }
        const auto m = meta.getMessage();
        if (m.isNoteOn())
        {
            // sequencer notes (channel 16) carry their step's pitch offset
            float semis = 0.0f;
            if (m.getChannel() == 16)
            {
                semis = pendingStepPitch[(size_t) (m.getNoteNumber() & 127)];
                pendingStepPitch[(size_t) (m.getNoteNumber() & 127)] = 0.0f;
            }
            engine.noteOn (m.getNoteNumber(), m.getFloatVelocity(), gp, semis);
        }
        else if (m.isNoteOff()) engine.noteOff (m.getNoteNumber(), gp);
        else if (m.isPitchWheel())
            engine.setPitchBend ((float) (m.getPitchWheelValue() - 8192) / 8192.0f * gp.bendRange);
        else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allNotesOff (m.isAllSoundOff());
    }
    if (pos < n) engine.render (buffer, pos, n - pos, gp);
}

void MorphemeProcessor::handleSequencer (MidiBuffer& midi, int numSamples)
{
    const auto kit = liveKit.load();
    const bool seqEnabled = apvts.getRawParameterValue (ParamID::seqOn)->load() > 0.5f;
    const double sr = getSampleRate() > 0 ? getSampleRate() : 44100.0;
    const int root = (int) apvts.getRawParameterValue (ParamID::rootNote)->load();

    bool playing = false;
    double ppq = 0.0, bpm = 120.0;
    bool hostTransport = false;
    if (auto* ph = getPlayHead())
    {
        if (auto p = ph->getPosition())
        {
            if (auto b = p->getBpm()) { bpm = *b; hostBpm = bpm; }
            if (p->getIsPlaying() && p->getPpqPosition().hasValue())
            {
                playing = true;
                hostTransport = true;
                ppq = *p->getPpqPosition();
            }
        }
    }
    if (! hostTransport && (wrapperType == wrapperType_Standalone || kIsGenerator) && seqEnabled)
    {
        bpm = apvts.getRawParameterValue (ParamID::seqTempo)->load();
        playing = true;
        ppq = seqPpq;
    }
    if (! hostTransport) seqPpq = playing ? seqPpq : 0.0;

    MidiBuffer seqEvents;
    // pending note-offs
    for (int i = 0; i < numPendingOffs;)
    {
        auto& po = pendingOffs[(size_t) i];
        if (po.samplesLeft < numSamples || ! playing)
        {
            seqEvents.addEvent (MidiMessage::noteOff (16, po.note), jlimit (0, numSamples - 1, playing ? po.samplesLeft : 0));
            pendingOffs[(size_t) i] = pendingOffs[(size_t) --numPendingOffs];
        }
        else { po.samplesLeft -= numSamples; ++i; }
    }

    if (playing && seqEnabled && kit != nullptr && kit->hasSample())
    {
        const auto& pat = kit->pattern;
        const double stepLen = rateInBeats (pat.rate);
        const double ppqPerSample = bpm / 60.0 / sr;
        const double ppqEnd = ppq + numSamples * ppqPerSample;
        const int N = jmax (1, pat.numSteps);
        const int64_t first = (int64_t) std::floor (ppq / stepLen) - 1;
        const int64_t last = (int64_t) std::floor (ppqEnd / stepLen);
        for (int64_t s = first; s <= last; ++s)
        {
            const double t = (double) s * stepLen + ((s & 1) ? pat.swing * stepLen * 0.5 : 0.0);
            if (t < ppq || t >= ppqEnd) continue;
            if (s == seqLastStepIndex) continue;
            seqLastStepIndex = s;
            const int idx = (int) (((s % N) + N) % N);
            seqStepShown = idx;
            const auto& st = pat.steps[(size_t) idx];
            if (st.pad < 0 || kit->sliceForPad (st.pad) < 0) continue;
            const int off = jlimit (0, numSamples - 1, (int) ((t - ppq) / ppqPerSample));
            const int note = jlimit (0, 127, root + st.pad);
            seqEvents.addEvent (MidiMessage::noteOn (16, note, (uint8) jlimit (1, 127, roundToInt (st.velocity * 127.0f))), off);
            pendingStepPitch[(size_t) (note & 127)] = (float) st.pitch;
            if (numPendingOffs < (int) pendingOffs.size())
                pendingOffs[(size_t) numPendingOffs++] = { note, off + jmax (1, (int) (st.gate * stepLen / ppqPerSample)) };
        }
        if (! hostTransport) seqPpq = ppqEnd;
    }
    else
    {
        seqStepShown = -1;
        seqLastStepIndex = std::numeric_limits<int64_t>::min();
    }
    seqWasPlaying = playing;
    if (! seqEvents.isEmpty()) midi.addEvents (seqEvents, 0, numSamples, 0);
}

//==============================================================================
// State

ValueTree MorphemeProcessor::kitToTree (const Kit& k) const
{
    ValueTree t ("KIT");
    t.setProperty ("mode", (int) k.settings.mode, nullptr);
    t.setProperty ("sensitivity", k.settings.sensitivity, nullptr);
    t.setProperty ("minLength", k.settings.minLengthMs, nullptr);
    t.setProperty ("grid", k.settings.gridDivision, nullptr);
    t.setProperty ("classMask", (int) k.classMask, nullptr);
    t.setProperty ("tempo", k.tempoHint, nullptr);
    t.setProperty ("selected", selectedSlice.load(), nullptr);

    if (k.hasSample())
    {
        ValueTree s ("SAMPLE");
        s.setProperty ("name", k.sample->name, nullptr);
        s.setProperty ("path", k.sample->path, nullptr);
        s.setProperty ("rate", k.sample->sampleRate, nullptr);
        s.setProperty ("length", k.sample->audio.getNumSamples(), nullptr);
        s.setProperty ("channels", k.sample->audio.getNumChannels(), nullptr);
        s.setProperty ("embed", k.sample->embed, nullptr);
        if (k.sample->embed && k.sample->flac.getSize() > 0)
            s.setProperty ("flac", var (k.sample->flac), nullptr);
        t.appendChild (s, nullptr);
    }

    ValueTree sl ("SLICES");
    for (auto& x : k.slices)
    {
        ValueTree c ("S");
        c.setProperty ("a", (int64) x.start, nullptr);
        c.setProperty ("b", (int64) x.end, nullptr);
        c.setProperty ("cls", (int) x.cls, nullptr);
        c.setProperty ("on", (int) x.onset, nullptr);
        c.setProperty ("co", (int) x.coda, nullptr);
        c.setProperty ("hz", x.pitchHz, nullptr);
        c.setProperty ("db", x.levelDb, nullptr);
        const auto& p = x.p;
        c.setProperty ("pitch", p.pitchSemis, nullptr);
        c.setProperty ("cents", p.pitchCents, nullptr);
        c.setProperty ("formant", p.formant, nullptr);
        c.setProperty ("gain", p.gainDb, nullptr);
        c.setProperty ("pan", p.pan, nullptr);
        c.setProperty ("stretch", p.stretch, nullptr);
        c.setProperty ("ts", p.trimStart, nullptr);
        c.setProperty ("te", p.trimEnd, nullptr);
        c.setProperty ("att", p.attackMs, nullptr);
        c.setProperty ("rel", p.releaseMs, nullptr);
        c.setProperty ("rev", p.reverse, nullptr);
        c.setProperty ("psola", p.psola, nullptr);
        c.setProperty ("loop", (int) p.loop, nullptr);
        c.setProperty ("choke", p.choke, nullptr);
        c.setProperty ("locks", (int) x.locks, nullptr);
        sl.appendChild (c, nullptr);
    }
    t.appendChild (sl, nullptr);

    ValueTree km ("KEYMAP");
    km.setProperty ("map", floatsToString (k.keyMap), nullptr);
    t.appendChild (km, nullptr);

    ValueTree pt ("PATTERN");
    pt.setProperty ("steps", k.pattern.numSteps, nullptr);
    pt.setProperty ("rate", k.pattern.rate, nullptr);
    pt.setProperty ("swing", k.pattern.swing, nullptr);
    String steps;
    for (int i = 0; i < Pattern::kMaxSteps; ++i)
    {
        const auto& s = k.pattern.steps[(size_t) i];
        steps << s.pad << ',' << String (s.velocity, 3) << ',' << String (s.gate, 3) << ',' << s.pitch << ';';
    }
    pt.setProperty ("data", steps, nullptr);
    t.appendChild (pt, nullptr);
    return t;
}

void MorphemeProcessor::treeToKit (const ValueTree& t)
{
    auto k = std::make_shared<Kit>();
    k->settings.mode = (SliceMode) jlimit (0, kNumModes - 1, (int) t.getProperty ("mode", 0));
    k->settings.sensitivity = (float) t.getProperty ("sensitivity", 0.5f);
    k->settings.minLengthMs = (float) t.getProperty ("minLength", 60.0f);
    k->settings.gridDivision = jlimit (0, kNumGrid - 1, (int) t.getProperty ("grid", 2));
    k->classMask = (uint32_t) (int) t.getProperty ("classMask", 0x0f);
    k->tempoHint = (double) t.getProperty ("tempo", 120.0);

    std::shared_ptr<SampleData> sd;
    String missing;
    auto s = t.getChildWithName ("SAMPLE");
    if (s.isValid())
    {
        sd = std::make_shared<SampleData>();
        sd->name = s["name"].toString();
        sd->path = s["path"].toString();
        sd->embed = (bool) s.getProperty ("embed", true);
        bool ok = false;
        if (auto* mb = s["flac"].getBinaryData(); mb != nullptr && mb->getSize() > 0)
        {
            sd->flac = *mb;
            std::unique_ptr<AudioFormatReader> r (FlacAudioFormat().createReaderFor (new MemoryInputStream (sd->flac, false), true));
            if (r != nullptr && r->lengthInSamples > 0)
            {
                sd->audio.setSize ((int) r->numChannels, (int) r->lengthInSamples);
                r->read (&sd->audio, 0, (int) r->lengthInSamples, 0, true, true);
                sd->sampleRate = r->sampleRate;
                ok = true;
            }
        }
        if (! ok && File::isAbsolutePath (sd->path) && File (sd->path).existsAsFile())
        {
            std::unique_ptr<AudioFormatReader> r (formats.createReaderFor (File (sd->path)));
            if (r != nullptr && r->lengthInSamples > 0)
            {
                const int ch = jmin (2, (int) r->numChannels);
                sd->audio.setSize (ch, (int) r->lengthInSamples);
                r->read (&sd->audio, 0, (int) r->lengthInSamples, 0, true, ch > 1);
                sd->sampleRate = r->sampleRate;
                ok = true;
            }
        }
        if (! ok) { missing = sd->name; sd.reset(); }
    }
    k->sample = sd;

    if (sd != nullptr)
    {
        const int64_t len = sd->audio.getNumSamples();
        for (auto c : t.getChildWithName ("SLICES"))
        {
            Slice x;
            x.start = jlimit<int64_t> (0, len, (int64) c["a"]);
            x.end = jlimit<int64_t> (x.start, len, (int64) c["b"]);
            if (x.end <= x.start) continue;
            x.cls = (SliceClass) jlimit (0, kNumClasses - 1, (int) c["cls"]);
            x.onset = (SliceClass) jlimit (0, kNumClasses - 1, (int) c["on"]);
            x.coda = (SliceClass) jlimit (0, kNumClasses - 1, (int) c["co"]);
            x.pitchHz = (float) c["hz"];
            x.levelDb = (float) c.getProperty ("db", -100.0f);
            auto& p = x.p;
            p.pitchSemis = jlimit (-24.0f, 24.0f, (float) c["pitch"]);
            p.pitchCents = jlimit (-100.0f, 100.0f, (float) c["cents"]);
            p.formant = jlimit (-12.0f, 12.0f, (float) c["formant"]);
            p.gainDb = jlimit (-48.0f, 12.0f, (float) c["gain"]);
            p.pan = jlimit (-1.0f, 1.0f, (float) c["pan"]);
            p.stretch = jlimit (0.25f, 4.0f, (float) c.getProperty ("stretch", 1.0f));
            p.trimStart = jlimit (0.0f, 0.95f, (float) c["ts"]);
            p.trimEnd = jlimit (0.0f, 0.95f, (float) c["te"]);
            p.attackMs = jlimit (0.0f, 1000.0f, (float) c.getProperty ("att", 2.0f));
            p.releaseMs = jlimit (0.0f, 2000.0f, (float) c.getProperty ("rel", 12.0f));
            p.reverse = (bool) c["rev"];
            p.psola = (bool) c.getProperty ("psola", true);
            p.loop = (LoopMode) jlimit (0, 2, (int) c["loop"]);
            p.choke = jlimit (0, 8, (int) c.getProperty ("choke", 1));
            x.locks = (uint32_t) (int) c["locks"];
            k->slices.push_back (x);
        }
        if (k->slices.empty()) k->slices.push_back (Slice { 0, len });
        // key map
        auto tokens = StringArray::fromTokens (t.getChildWithName ("KEYMAP")["map"].toString(), " ", "");
        for (auto& tok : tokens)
            if (tok.isNotEmpty() && (int) k->keyMap.size() < kMaxPads)
                k->keyMap.push_back (jlimit (-1, (int) k->slices.size() - 1, tok.getIntValue()));
        if (k->keyMap.empty()) k->rebuildKeyMap();
    }

    auto pt = t.getChildWithName ("PATTERN");
    if (pt.isValid())
    {
        k->pattern.numSteps = jlimit (8, Pattern::kMaxSteps, (int) pt.getProperty ("steps", 16));
        k->pattern.rate = jlimit (0, kNumRates - 1, (int) pt.getProperty ("rate", 2));
        k->pattern.swing = jlimit (0.0f, 1.0f, (float) pt.getProperty ("swing", 0.0f));
        auto steps = StringArray::fromTokens (pt["data"].toString(), ";", "");
        for (int i = 0; i < jmin (Pattern::kMaxSteps, steps.size()); ++i)
        {
            auto f = StringArray::fromTokens (steps[i], ",", "");
            if (f.size() < 4) continue;
            auto& st = k->pattern.steps[(size_t) i];
            st.pad = jlimit (-1, kMaxPads - 1, f[0].getIntValue());
            st.velocity = jlimit (0.0f, 1.0f, f[1].getFloatValue());
            st.gate = jlimit (0.1f, 4.0f, f[2].getFloatValue());
            st.pitch = jlimit (-24, 24, f[3].getIntValue());
        }
    }

    selectedSlice = jlimit (0, jmax (0, (int) k->slices.size() - 1), (int) t.getProperty ("selected", 0));
    {
        const ScopedLock sl (kitLock);
        history.clear();
        historyIndex = -1;
    }
    publish (k, "Restore", true);
    if (missing.isNotEmpty()) setStatus ("Sample not found: " + missing);

    if (sd != nullptr && MessageManager::getInstanceWithoutCreating() != nullptr)
        startBackgroundAnalysis (sd);
}

ValueTree MorphemeProcessor::randomToTree() const
{
    ValueTree r ("RANDOM");
    const auto& rs = randomSettings;
    String amounts, enabled, locked, weights;
    for (int i = 0; i < kNumRandomCategories; ++i)
    {
        amounts << String (rs.amount[(size_t) i], 3) << ' ';
        enabled << (rs.enabled[(size_t) i] ? '1' : '0');
        locked << (rs.locked[(size_t) i] ? '1' : '0');
    }
    for (float w : rs.classWeight) weights << String (w, 3) << ' ';
    r.setProperty ("amounts", amounts.trim(), nullptr);
    r.setProperty ("enabled", enabled, nullptr);
    r.setProperty ("locked", locked, nullptr);
    r.setProperty ("weights", weights.trim(), nullptr);
    r.setProperty ("intensity", rs.intensity, nullptr);
    r.setProperty ("seed", rs.seed, nullptr);
    r.setProperty ("autoSeed", rs.autoSeed, nullptr);
    r.setProperty ("scaleLock", rs.scaleLock, nullptr);
    r.setProperty ("key", rs.key, nullptr);
    r.setProperty ("scale", rs.scale, nullptr);
    r.setProperty ("noDoubleBreath", rs.noDoubleBreath, nullptr);
    r.setProperty ("preferVowels", rs.preferVowels, nullptr);
    r.setProperty ("wordLike", rs.wordLike, nullptr);
    const auto& gs = generatorSettings;
    r.setProperty ("gDensity", gs.density, nullptr);
    r.setProperty ("gRepetition", gs.repetition, nullptr);
    r.setProperty ("gVariation", gs.variation, nullptr);
    r.setProperty ("gSwing", gs.swing, nullptr);
    r.setProperty ("gSeed", gs.seed, nullptr);
    r.setProperty ("gLength", gs.length, nullptr);
    r.setProperty ("gRate", gs.rate, nullptr);
    r.setProperty ("embedAudio", embedAudio, nullptr);
    return r;
}

void MorphemeProcessor::treeToRandom (const ValueTree& r)
{
    if (r.isValid())
    {
        auto& rs = randomSettings;
        auto am = StringArray::fromTokens (r["amounts"].toString(), " ", "");
        const String en = r["enabled"].toString(), lk = r["locked"].toString();
        for (int i = 0; i < kNumRandomCategories; ++i)
        {
            if (i < am.size()) rs.amount[(size_t) i] = jlimit (0.0f, 1.0f, am[i].getFloatValue());
            if (i < en.length()) rs.enabled[(size_t) i] = en[i] == '1';
            if (i < lk.length()) rs.locked[(size_t) i] = lk[i] == '1';
        }
        auto w = StringArray::fromTokens (r["weights"].toString(), " ", "");
        for (int i = 0; i < jmin (4, w.size()); ++i) rs.classWeight[(size_t) i] = jlimit (0.0f, 1.0f, w[i].getFloatValue());
        rs.intensity = jlimit (0.0f, 1.0f, (float) r.getProperty ("intensity", 0.7f));
        rs.seed = jlimit (1, 99999, (int) r.getProperty ("seed", 1));
        rs.autoSeed = (bool) r.getProperty ("autoSeed", true);
        rs.scaleLock = (bool) r.getProperty ("scaleLock", false);
        rs.key = jlimit (0, 11, (int) r.getProperty ("key", 0));
        rs.scale = jlimit (0, 15, (int) r.getProperty ("scale", 1));
        rs.noDoubleBreath = (bool) r.getProperty ("noDoubleBreath", true);
        rs.preferVowels = (bool) r.getProperty ("preferVowels", true);
        rs.wordLike = (bool) r.getProperty ("wordLike", false);
        auto& gs = generatorSettings;
        gs.density = jlimit (0.0f, 1.0f, (float) r.getProperty ("gDensity", 0.6f));
        gs.repetition = jlimit (0.0f, 1.0f, (float) r.getProperty ("gRepetition", 0.5f));
        gs.variation = jlimit (0.0f, 1.0f, (float) r.getProperty ("gVariation", 0.4f));
        gs.swing = jlimit (0.0f, 1.0f, (float) r.getProperty ("gSwing", 0.0f));
        gs.seed = jlimit (1, 99999, (int) r.getProperty ("gSeed", 1));
        gs.length = jlimit (8, 64, (int) r.getProperty ("gLength", 16));
        gs.rate = jlimit (0, kNumRates - 1, (int) r.getProperty ("gRate", 2));
        embedAudio = (bool) r.getProperty ("embedAudio", true);
    }
}

void MorphemeProcessor::getStateInformation (MemoryBlock& destData)
{
    ValueTree root ("MORPHEME");
    root.setProperty ("version", kStateVersion, nullptr);
    root.appendChild (apvts.copyState(), nullptr);
    root.appendChild (kitToTree (*getKit()), nullptr);

    root.setProperty ("preset", presetName, nullptr);
    root.appendChild (randomToTree(), nullptr);

    MemoryOutputStream os (destData, false);
    os.writeInt (0x4d6f7270); // 'Morp'
    root.writeToStream (os);
}

void MorphemeProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes < 8) return;
    MemoryInputStream is (data, (size_t) sizeInBytes, false);
    if (is.readInt() != 0x4d6f7270) return;
    auto root = ValueTree::readFromStream (is);
    if (! root.hasType ("MORPHEME")) return;

    auto params = root.getChildWithName (apvts.state.getType());
    if (params.isValid()) apvts.replaceState (params);

    presetName = root.getProperty ("preset", "Init").toString();
    treeToRandom (root.getChildWithName ("RANDOM"));

    auto k = root.getChildWithName ("KIT");
    if (k.isValid())
    {
        // skip the (expensive) restore if the host hands back exactly what we have
        treeToKit (k);
    }
}

void MorphemeProcessor::setEmbedAudio (bool e)
{
    embedAudio = e;
    auto k = getKit();
    if (! k->hasSample() || k->sample->embed == e) return;
    auto sd = std::make_shared<SampleData> (*k->sample);
    sd->embed = e;
    if (e && sd->flac.getSize() == 0)
    {
        FlacAudioFormat flac;
        auto* os = new MemoryOutputStream (sd->flac, false);
        std::unique_ptr<AudioFormatWriter> w (flac.createWriterFor (os, sd->sampleRate, (unsigned int) sd->audio.getNumChannels(), 24, {}, 5));
        if (w != nullptr) w->writeFromAudioSampleBuffer (sd->audio, 0, sd->audio.getNumSamples());
        else delete os;
    }
    // every kit of this sample now points at the new sample object
    const ScopedLock sl (kitLock);
    auto old = k->sample;
    for (auto& h : history)
        if (h.kit->sample == old) { auto c = std::make_shared<Kit> (*h.kit); c->sample = sd; h.kit = c; graveyard.push_back (c); }
    auto c = std::make_shared<Kit> (*k);
    c->sample = sd;
    liveKit.store (c);
    graveyard.push_back (c);
    sendChangeMessage();
}

bool MorphemeProcessor::getEmbedAudio() const { return embedAudio; }

//==============================================================================
// Export

bool MorphemeProcessor::renderSlice (int slice, AudioBuffer<float>& out, double& rate)
{
    auto kit = getKit();
    if (! kit->hasSample() || ! isPositiveAndBelow (slice, (int) kit->slices.size())) return false;
    rate = kit->playback != nullptr ? kit->playback->sampleRate : kit->sample->sampleRate;
    SamplerEngine eng;
    eng.prepare (rate, 512);
    eng.setKit (kit);
    auto gp = readGlobalParams();
    gp.polyphony = 4;
    gp.gateMode = false;
    gp.velSens = 0.0f;
    eng.previewSlice (slice, 1.0f, gp);
    const auto& s = kit->slices[(size_t) slice];
    const int maxLen = (int) (rate * (s.p.loop != LoopMode::Off ? 4.0 : 30.0));
    AudioBuffer<float> tmp (2, maxLen);
    tmp.clear();
    int pos = 0;
    while (pos < maxLen && eng.activeVoiceCount() > 0)
    {
        const int n = jmin (512, maxLen - pos);
        eng.render (tmp, pos, n, gp);
        pos += n;
    }
    out.setSize (2, jmax (1, pos));
    for (int c = 0; c < 2; ++c) out.copyFrom (c, 0, tmp, c, 0, jmax (1, pos));
    out.applyGain (gp.outputGain);
    return pos > 0;
}

bool MorphemeProcessor::renderPattern (AudioBuffer<float>& out, double& rate, double bpm)
{
    auto kit = getKit();
    if (! kit->hasSample()) return false;
    rate = kit->playback != nullptr ? kit->playback->sampleRate : kit->sample->sampleRate;
    SamplerEngine eng;
    eng.prepare (rate, 512);
    eng.setKit (kit);
    auto gp = readGlobalParams();
    const auto& pat = kit->pattern;
    const double stepSamples = rateInBeats (pat.rate) * 60.0 / bpm * rate;
    const int loopLen = (int) std::round (stepSamples * pat.numSteps);
    const int tail = (int) (rate * 2.0);
    AudioBuffer<float> tmp (2, loopLen + tail);
    tmp.clear();

    struct Ev { int t; bool on; int note; float vel; float pitch; };
    std::vector<Ev> ev;
    for (int i = 0; i < pat.numSteps; ++i)
    {
        const auto& st = pat.steps[(size_t) i];
        if (st.pad < 0 || kit->sliceForPad (st.pad) < 0) continue;
        const int t = (int) std::round (stepSamples * (i + ((i & 1) ? pat.swing * 0.5 : 0.0)));
        const int note = gp.rootNote + st.pad;
        ev.push_back ({ t, true, note, st.velocity, (float) st.pitch });
        ev.push_back ({ t + jmax (1, (int) (st.gate * stepSamples)), false, note, 0.0f, 0.0f });
    }
    std::stable_sort (ev.begin(), ev.end(), [] (const Ev& a, const Ev& b) { return a.t < b.t; });
    int pos = 0;
    size_t e = 0;
    const int total = loopLen + tail;
    while (pos < total)
    {
        int next = jmin (total, pos + 512);
        if (e < ev.size() && ev[e].t < next) next = jmax (pos, ev[e].t);
        if (next > pos) { eng.render (tmp, pos, next - pos, gp); pos = next; }
        while (e < ev.size() && ev[e].t <= pos)
        {
            if (ev[e].on) eng.noteOn (ev[e].note, ev[e].vel, gp, ev[e].pitch);
            else eng.noteOff (ev[e].note, gp);
            ++e;
        }
        if (e >= ev.size() && pos >= loopLen && eng.activeVoiceCount() == 0) break;
    }
    // fold the tail back onto the start so the loop is seamless
    out.setSize (2, jmax (1, loopLen));
    for (int c = 0; c < 2; ++c)
    {
        out.copyFrom (c, 0, tmp, c, 0, loopLen);
        for (int i = loopLen; i < pos; ++i)
            out.addSample (c, (i - loopLen) % loopLen, tmp.getSample (c, i));
    }
    out.applyGain (gp.outputGain);
    return true;
}

namespace
{
    File exportFolder()
    {
        auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("Morpheme");
        dir.createDirectory();
        return dir;
    }

    bool writeWav (const File& f, const AudioBuffer<float>& b, double rate)
    {
        f.deleteFile();
        std::unique_ptr<FileOutputStream> os (f.createOutputStream());
        if (os == nullptr) return false;
        WavAudioFormat wav;
        std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (os.get(), rate, (unsigned int) b.getNumChannels(), 24, {}, 0));
        if (w == nullptr) return false;
        os.release();
        return w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    String safeName (const String& s) { return File::createLegalFileName (s.isEmpty() ? String ("Morpheme") : s); }
}

File MorphemeProcessor::exportSliceWav (int slice)
{
    AudioBuffer<float> b;
    double rate = 44100.0;
    if (! renderSlice (slice, b, rate)) return {};
    auto f = exportFolder().getChildFile (safeName (getKit()->sample->name) + " - slice " + String (slice + 1).paddedLeft ('0', 2) + ".wav");
    return writeWav (f, b, rate) ? f : File();
}

File MorphemeProcessor::exportPatternWav()
{
    AudioBuffer<float> b;
    double rate = 44100.0;
    const double bpm = wrapperType == wrapperType_Standalone ? (double) apvts.getRawParameterValue (ParamID::seqTempo)->load() : hostBpm.load();
    if (! renderPattern (b, rate, bpm)) return {};
    auto f = exportFolder().getChildFile (safeName (getKit()->sample->name) + " - pattern " + String (roundToInt (bpm)) + " bpm.wav");
    return writeWav (f, b, rate) ? f : File();
}

File MorphemeProcessor::exportPatternMidi()
{
    auto kit = getKit();
    const auto& pat = kit->pattern;
    const int root = (int) apvts.getRawParameterValue (ParamID::rootNote)->load();
    const int ppqRes = 960;
    const double stepTicks = rateInBeats (pat.rate) * ppqRes;
    MidiMessageSequence seq;
    const double bpm = wrapperType == wrapperType_Standalone ? (double) apvts.getRawParameterValue (ParamID::seqTempo)->load() : hostBpm.load();
    seq.addEvent (MidiMessage::tempoMetaEvent ((int) (60000000.0 / bpm)), 0.0);
    seq.addEvent (MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
    for (int i = 0; i < pat.numSteps; ++i)
    {
        const auto& st = pat.steps[(size_t) i];
        if (st.pad < 0) continue;
        const double t = stepTicks * (i + ((i & 1) ? pat.swing * 0.5 : 0.0));
        const int note = jlimit (0, 127, root + st.pad);
        seq.addEvent (MidiMessage::noteOn (1, note, (uint8) jlimit (1, 127, roundToInt (st.velocity * 127.0f))), t);
        seq.addEvent (MidiMessage::noteOff (1, note), t + jmax (1.0, st.gate * stepTicks));
    }
    seq.addEvent (MidiMessage::endOfTrack(), stepTicks * pat.numSteps);
    seq.updateMatchedPairs();
    MidiFile mf;
    mf.setTicksPerQuarterNote (ppqRes);
    mf.addTrack (seq);
    auto f = exportFolder().getChildFile (safeName (kit->hasSample() ? kit->sample->name : String()) + " - pattern.mid");
    f.deleteFile();
    FileOutputStream os (f);
    if (! os.openedOk() || ! mf.writeTo (os)) return {};
    return f;
}

//==============================================================================
AudioProcessorEditor* MorphemeProcessor::createEditor() { return new MorphemeEditor (*this); }

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MorphemeProcessor(); }

//==============================================================================
// Presets and kits

File MorphemeProcessor::getUserFolder (const String& sub)
{
    auto d = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Morpheme").getChildFile (sub);
    d.createDirectory();
    return d;
}

void MorphemeProcessor::applyParams (const std::map<String, float>& values)
{
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (p))
        {
            const auto id = rp->getParameterID();
            if (id == ParamID::seqOn || id == ParamID::seqTempo) continue;   // transport state stays
            auto it = values.find (id);
            const float norm = it != values.end() ? rp->convertTo0to1 (it->second) : rp->getDefaultValue();
            rp->beginChangeGesture();
            rp->setValueNotifyingHost (norm);
            rp->endChangeGesture();
        }
}

void MorphemeProcessor::loadFactoryPreset (int index)
{
    const auto& list = morpheme::factoryPresets();
    if (! isPositiveAndBelow (index, (int) list.size())) return;
    const auto& fp = list[(size_t) index];
    std::map<String, float> values;
    for (auto& [id, v] : fp.params) values[id] = v;
    applyParams (values);
    const int seed = randomSettings.seed, gseed = generatorSettings.seed;
    randomSettings = {};
    generatorSettings = {};
    randomSettings.seed = seed;
    generatorSettings.seed = gseed;
    fp.setup (randomSettings, generatorSettings);
    presetName = fp.name;
    sendChangeMessage();
}

bool MorphemeProcessor::saveUserPreset (const File& file)
{
    ValueTree t ("MORPHEME_PRESET");
    t.setProperty ("version", kStateVersion, nullptr);
    ValueTree params ("PARAMS");
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (p))
            if (rp->getParameterID() != ParamID::seqOn && rp->getParameterID() != ParamID::seqTempo)
                params.setProperty (rp->getParameterID(), rp->convertFrom0to1 (rp->getValue()), nullptr);
    t.appendChild (params, nullptr);
    auto r = randomToTree();
    r.removeProperty ("embedAudio", nullptr);
    t.appendChild (r, nullptr);
    auto xml = t.createXml();
    if (xml == nullptr || ! xml->writeTo (file)) return false;
    presetName = file.getFileNameWithoutExtension();
    sendChangeMessage();
    return true;
}

bool MorphemeProcessor::loadUserPreset (const File& file)
{
    auto xml = XmlDocument::parse (file);
    if (xml == nullptr) return false;
    auto t = ValueTree::fromXml (*xml);
    if (! t.hasType ("MORPHEME_PRESET")) return false;
    std::map<String, float> values;
    auto params = t.getChildWithName ("PARAMS");
    for (int i = 0; i < params.getNumProperties(); ++i)
        values[params.getPropertyName (i).toString()] = (float) params.getProperty (params.getPropertyName (i));
    applyParams (values);
    const bool embed = embedAudio;
    treeToRandom (t.getChildWithName ("RANDOM"));
    embedAudio = embed;
    presetName = file.getFileNameWithoutExtension();
    sendChangeMessage();
    return true;
}

bool MorphemeProcessor::saveKit (const File& file)
{
    MemoryBlock mb;
    getStateInformation (mb);
    return file.replaceWithData (mb.getData(), mb.getSize());
}

bool MorphemeProcessor::loadKit (const File& file)
{
    MemoryBlock mb;
    if (! file.loadFileAsData (mb) || mb.getSize() < 8) return false;
    MemoryInputStream is (mb, false);
    if (is.readInt() != 0x4d6f7270) { setStatus ("Not a Morpheme kit: " + file.getFileName()); return false; }
    setStateInformation (mb.getData(), (int) mb.getSize());
    sendChangeMessage();
    return true;
}
