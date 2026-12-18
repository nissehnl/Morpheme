# Morpheme: Vocal Slicer

**A sampler built for voices. Drop in a vocal and Morpheme cuts it into syllables, phonemes or words, sorts every piece by sound (vowel, fricative, plosive, breath), puts it on pads and keys, and lets you pitch, flip, shuffle and sequence it into new phrases.**
VST3 instrument + standalone app for Windows. Works in FL Studio, Ableton Live, Reaper, Cubase, Studio One and any other VST3 host. Audacity gets a separate generator version.

[**⬇ Download the latest release**](https://github.com/nissehnl/Morpheme/releases/latest)

![Morpheme: a spoken phrase sliced into syllables, coloured by sound class, on 4×4 pads](docs/slicer.png)

---

## Contents

1. [Installation](#1-installation)
2. [Quick start](#2-quick-start)
3. [The interface](#3-the-interface)
4. [Slicing](#4-slicing)
5. [Playing slices](#5-playing-slices)
6. [The slice editor](#6-the-slice-editor)
7. [Randomize](#7-randomize)
8. [Sequencer and pattern generator](#8-sequencer-and-pattern-generator)
9. [Global controls](#9-global-controls)
10. [Presets, kits and saving](#10-presets-kits-and-saving)
11. [Using Morpheme in FL Studio](#11-using-morpheme-in-fl-studio)
12. [Using Morpheme in Audacity](#12-using-morpheme-in-audacity)
13. [Keyboard shortcuts](#13-keyboard-shortcuts)
14. [Tips and troubleshooting](#14-tips-and-troubleshooting)
15. [How it works](#15-how-it-works)
16. [Building from source](#16-building-from-source)
17. [License](#17-license)

---

## 1. Installation

1. Download `Morpheme-<version>-Windows-VST3.zip` from the [releases page](https://github.com/nissehnl/Morpheme/releases/latest).
2. Unzip it. You get two folders:
   * `Morpheme.vst3`: the instrument (for every DAW with MIDI instruments)
   * `Morpheme Generator.vst3`: the same plugin as a generator, for **Audacity** (see [section 12](#12-using-morpheme-in-audacity))
3. Copy them to `C:\Program Files\Common Files\VST3\` (Windows asks for administrator permission, which is normal for this folder).
4. Rescan plugins in your host.

Optional: `Morpheme-<version>-Windows-Standalone.zip` contains `Morpheme.exe`, a standalone app. Choose your audio
device and a MIDI keyboard under *Options*. Without a keyboard, use the pads, the computer keyboard or the
sequencer with its own tempo.

Requirements: Windows 10/11, 64-bit.

## 2. Quick start

1. Load Morpheme as an instrument on a channel.
2. **Drop a vocal** (WAV, AIFF, FLAC, MP3 or OGG) anywhere on the plugin, or click **Load**.
   Morpheme analyses it in the background (a few hundred milliseconds for a short phrase) and slices it into syllables.
3. Click a pad or a slice in the waveform to hear it. Play MIDI notes from **C3** upwards: one slice per key.
4. Open **Randomize** and hit **Roll All** (or press **R**): order, pitch, reverse and pan are rolled, all
   reproducible from the seed. **Undo** takes you back.
5. Open **Sequencer**, click **Generate**, switch **Sequencer** on and press play in your DAW. Morpheme plays a
   syllable pattern in time with your track. Drag it out as **MIDI** or **WAV** when you like it.

## 3. The interface

| Area | What it does |
|---|---|
| **Header** | Preset browser (‹ › steps through presets), **Load**, undo / redo, and the **⋯** menu (kits, audio embedding, exports, reset). The sample line shows length, rate, channels, slices and pads. |
| **Toolbar** | Slicing mode, sensitivity and minimum length, **pad filters** per sound class, zoom. |
| **Waveform** | The whole sample, coloured by sound class, with slice markers, slice numbers, trims and live playheads. |
| **Pads / Keys** | 4×4 pads in up to 8 banks, or a keyboard view. Click = play (higher on the pad = louder). |
| **Slice / Randomize / Sequencer** | The three working tabs: edit one slice, roll the dice, build patterns. |
| **Deck** | Global sound: pitch, formant, glide, amp envelope, filter, playing options, output. |

Hover any control for a short explanation. Drag knobs up/down, **double-click** a knob to reset it. The window can be
resized from the bottom-right corner (75–200 %).

### Sound classes

Every slice is classified from its spectrum, voicing and energy. The colours are used everywhere:

| Class | Colour | Typical sounds |
|---|---|---|
| **Vowel** (voiced) | sand | vowels, and syllables built around them, nasals, l, r |
| **Fricative** | blue | s, sh, f, h, z |
| **Plosive** | orange | t, k, p, d, clicks |
| **Breath** | green | in- and out-breaths |
| **Silence** | grey | pauses |

The **pad filters** in the toolbar decide which classes get pads. Switch Breath and Silence off (the default for
Silence) and only the useful pieces land on the keyboard. The class of a slice can be changed by hand in the slice editor.

## 4. Slicing

**Slicing mode** (toolbar):

| Mode | Cuts at |
|---|---|
| **Syllables** (default) | the energy valleys between syllable nuclei. Onset consonants stay with their vowel ("s-ta-tion", not "st-at-ion"), pauses and breaths become their own slices. |
| **Phonemes** | additionally at changes of sound class and of the spectrum, so consonants and vowels separate. |
| **Words** | pauses only. |
| **Transients** | attacks (spectral flux), like a drum slicer. |
| **Grid** | fixed note values at the host tempo (1 bar … 1/16). |
| **Manual** | nothing automatic. Every edit you make switches to Manual so a re-analysis never overwrites your work. |

* **Sensitivity**: more cuts to the right. In Syllables mode it decides how small an energy dip still counts as a
  syllable boundary.
* **Min Length**: shortest allowed slice; shorter pieces are merged into their neighbour.

Every cut is moved to the nearest **zero crossing** (±1.5 ms) and played with short fades, so slices start and stop
without clicks.

### Editing slices by hand

* **Drag a marker** to move it (hold **Alt** to place it freely without zero-crossing snap).
* **Double-click** in the waveform to add a marker.
* **Right-click** in the waveform: add or remove a marker, merge with the previous/next slice, reset the slice, zoom to fit.
* **Delete / Backspace** merges the selected slice into the previous one.
* Mouse wheel zooms, **Shift + wheel** scrolls; **Fit** shows everything.
* *⋯ → Re-slice* discards manual edits and slices again with the current mode.

## 5. Playing slices

* **MIDI**: pad 1 sits on the **Root Key** (default **C3**, FL Studio naming = MIDI note 60), pad 2 on C♯3 and so on,
  up to 128 pads. Velocity changes the level (amount set by **Velocity** in the deck).
* **Key Mode → Chromatic** plays the *selected* slice over the whole keyboard, pitched from the root key, like a
  classic sampler. Combine with **Voices = 1** and **Glide** for a monophonic lead.
* **Play Mode → One-Shot** plays a slice to its end. **Gate** stops it when the key is released (with the release time).
* **Pitch bend** works in both modes (range: *Bend Range* parameter, default ±2 semitones).
* **Pads**: click to play, the height of the click sets the velocity. **Drag a pad into your DAW** to drop that slice
  as a WAV file.

## 6. The slice editor

![Randomize tab: dice per category, seed, rules, class weights and the roll history](docs/randomize.png)

The **Slice** tab edits the selected slice (‹ › or the arrow keys step through slices). The header shows its class,
consonant/vowel shape (e.g. CVC), length, detected pitch and note, and its pad/key.

| Control | Range | What it does |
|---|---|---|
| **Pitch** / **Fine** | ±24 st / ±100 ct | Transposes the slice. |
| **Formant** | ±12 st | Moves the formants (voice size) independently of the pitch. |
| **Gain** / **Pan** | −24…+12 dB / L–R | Level and position. |
| **Stretch** | ×0.25 … ×4 | Plays the slice slower or faster **without changing the pitch**. |
| **Start** / **End** | 0–90 % | Trims the slice from either side (shown in the waveform). |
| **Attack** / **Release** | 0–500 / 0–1000 ms | Fade in and out of this slice. |
| **Formant / Resample** | | **Formant**: formant-preserving playback (TD-PSOLA), so pitch, formant and stretch are independent and the voice keeps its character. **Resample**: classic sampler, pitch and speed together (chipmunk / slowed-down sound). |
| **Reverse** | | Plays backwards. |
| **Loop** | Off / Forward / Ping-Pong | Loops the trimmed slice while the note is held. |
| **Choke** | None / Group 1–8 | Slices in the same group cut each other off (classic chop playing). |
| **Class** | | Override the detected sound class. |

The small **lock** next to a knob protects that parameter from the randomizer. **Pad Lock** keeps the slice on its
pad when the order is shuffled, the padlock button locks everything. **Reset** clears all edits of the slice.
**Drag WAV** renders the slice with all its settings and drops it into your DAW.

## 7. Randomize

Each **category** has its own die (roll just that category), an **amount**, an **All** switch (is it part of *Roll All*)
and a **lock** (never touched):

| Category | What gets rolled |
|---|---|
| **Order** | which slice sits on which pad (weighted by the rules below) |
| **Pitch** | per-slice transposition, optionally quantised to a **scale** |
| **Reverse** | probability that a slice plays backwards |
| **Length** | start/end trims |
| **Formant** | per-slice formant shift |
| **Pan** / **Gain** | stereo position and level |
| **Stretch** | per-slice time stretch |
| **Gaps** | rests in the generated pattern |

* **Intensity** scales all amounts at once.
* **Seed**: every roll is deterministic. The same seed with the same settings gives the same result, so a good
  result can always be found again. With **Auto Seed** every roll takes the next seed.
* **Scale Lock** keeps rolled pitches inside a key and scale (16 scales).
* **Rules**: *No 2 Breaths* never puts two breaths next to each other, *Vowels+* puts vowels on the first pads
  and strong beats, *Word-Like* arranges consonant → vowel → consonant so the result sounds like words.
* **Class weights** decide how often each class is picked for the order and the patterns.
* **History**: every roll and edit is an undo step. Click an entry to jump back to it; undo / redo below.

Locks on single slices (Slice tab) and on categories are always respected.

## 8. Sequencer and pattern generator

![Sequencer: a generated 16-step syllable pattern](docs/sequencer.png)

The sequencer plays slices **without MIDI**, in sync with the host tempo and transport.

* **Length** 8–64 steps, **Rate** 1/4, 1/8, 1/16, 1/32 or 1/16 triplets, **Swing**.
* **Sequencer** on/off starts playback with the host transport (in the standalone app and the generator it runs on
  its own clock with **Tempo**).
* **Editing steps**: click a step to place the selected slice's pad (click again to clear), drag up/down for
  velocity, **Ctrl + drag** for the gate length, mouse wheel for the step's pitch, right-click for more.
* **Generate** builds a pattern from the current pads: vowels on strong beats, short consonants in between, a
  motif that repeats and varies, breaths only before a phrase. **Density**, **Repeat** and **Variation** shape it,
  every press uses a new seed.
* **Drag MIDI**: drag the pattern into your DAW as a MIDI clip (notes = pads, so it plays the same slices).
* **Drag WAV**: drag the pattern into your DAW as audio, one seamless loop at the current tempo.

## 9. Global controls

| Group | Controls |
|---|---|
| **Pitch** | **Pitch** (±24 st) and **Formant** (±12 st) for all slices, **Glide** between notes. |
| **Amp Envelope** | Attack, Decay, Sustain, Release for every note. |
| **Filter** | Off / Low-pass / High-pass / Band-pass, **Cutoff**, **Reso**. |
| **Playing** | **Velocity** sensitivity, **Voices** (1–32, the oldest voice is faded out when more are needed), **Root Key**, **Play Mode**, **Key Mode**. |
| **Output** | Output level. |

All of these are automatable in your DAW.

## 10. Presets, kits and saving

* **Presets** (header) store the global sound *and* the randomizer and generator setup. They never touch the sample,
  slices or slice edits, so you can try every preset on your vocal. Ten factory presets: *Init, Syllable Chop,
  Gated Stutter, Formant Choir, Chipmunk Chatter, Deep Narrator, Robot Monotone, Lo-Fi Phone, Whisper Glitch,
  Scatter Melody*. **Save preset…** stores your own in `Documents\Morpheme\Presets`.
* **Kits** (*⋯ → Save kit as… / Open kit…*) are complete snapshots in one `.morpheme` file: sample, slices, edits,
  pattern, settings. You can also drop a `.morpheme` file onto the plugin.
* **Your DAW project** stores everything, including the sample itself (*⋯ → Embed audio in the project*, on by
  default, compressed losslessly as FLAC). Projects keep working when the original file is moved or deleted. For
  samples longer than 10 minutes, embedding is switched off and only the file path is saved.
* **Exports** (*⋯ menu*): selected slice, all slices (numbered by pad) or the pattern as WAV, the pattern as MIDI.

## 11. Using Morpheme in FL Studio

1. *Options → Manage plugins → Find installed plugins*. Morpheme appears as a generator (vendor "Morpheme Audio").
2. Add it to the Channel Rack (*Add → More plugins… → Morpheme*, or drag it from the plugin browser).
3. Drop a vocal onto the plugin window (from the FL browser or Explorer) and play the piano roll from C3 upwards.
4. **Patterns**: switch the sequencer on, the plugin follows FL's tempo and transport. Or drag **Drag MIDI** onto
   the channel's piano roll / the playlist, or **Drag WAV** into the playlist.
5. Pads and single slices can be dragged straight into the playlist as audio clips.

Tested with FL Studio 2026: plugin scan, sample loading, slicing, presets, host-synced sequencer, and saving and
reopening a project with the embedded sample.

## 12. Using Morpheme in Audacity

Audacity has no MIDI instrument tracks, so it hides instrument plugins. For Audacity there is **Morpheme
Generator**, the same plugin that plays its **sequencer** as the sound source:

1. Install `Morpheme Generator.vst3` (see [Installation](#1-installation)) and rescan under
   *Generate → Plugin Manager → Rescan*.
2. Select a range in a track (or click in an empty project), then *Generate → Morpheme Audio → Morpheme Generator*.
3. Load a vocal, shape it (randomize, edit slices), then build a pattern on the **Sequencer** tab (**Generate**)
   and set the **Tempo**.
4. Set the duration in Audacity's dialog and click **Apply**: the pattern is rendered into the track.

The pads, the waveform preview and the Drag WAV buttons work in the generator as well, so you can also just drag
single slices or the pattern into Audacity.

## 13. Keyboard shortcuts

| Key | Action |
|---|---|
| **Space** (hold) | Preview the selected slice |
| **← / →** | Previous / next slice |
| **R** | Roll All |
| **Delete / Backspace** | Merge the selected slice into the previous one |
| **Ctrl + Z** / **Ctrl + Shift + Z**, **Ctrl + Y** | Undo / redo |
| **Ctrl + O** | Load a sample |

Some hosts keep keystrokes for themselves. Click into the Morpheme window first.

## 14. Tips and troubleshooting

* **Too many / too few slices** → move **Sensitivity**, raise **Min Length**, or switch to Words / Phonemes.
* **Sung vocals with reverb** are sliced at the dips between sung syllables. Long reverb tails stay attached to the
  last syllable. A dry recording gives the cleanest cuts.
* **A cut is a little early or late** → drag the marker, or double-click to add one exactly where you want it.
* **Wrong class** (e.g. a soft "h" shown as breath) → set the class in the slice editor; filters, colours and the
  randomizer rules follow.
* **Pitching far down sounds rough** → that is the nature of formant-preserving shifting at large intervals. Try
  **Resample** mode for a classic slowed-down sound, or move **Formant** as well.
* **Clicks** → raise the slice's Attack/Release a little. Morpheme already cuts at zero crossings with short fades.
* **Big project files** → switch off *Embed audio* (the project then only stores the path).

## 15. How it works

* **Analysis** (offline, in the background): the sample is mixed to mono and resampled to 16 kHz. Every 5 ms
  Morpheme measures the energy in the vowel band (400–3000 Hz) and above 3.5 kHz, spectral centroid, flatness, flux
  and high-frequency content, zero-crossing rate, and pitch/voicing with YIN. Silence thresholds adapt to the
  recording's noise floor.
* **Syllables**: syllable nuclei are voiced energy peaks with enough topographic prominence. Between two nuclei the
  boundary is found by walking back from the next vowel over its onset consonants, stopping at a closure (silence or
  stop) so plosives start their syllable. Short voicing flickers in held or reverberant vowels are ignored.
  Breaths at phrase edges become their own slices.
* **Classification** uses voicing ratio, energy, high-band energy, centroid, flatness and the shape of the onset.
* **Playback**: TD-PSOLA with pitch marks from the analysis (voiced) and jittered grains (unvoiced) for
  formant-preserving pitch, formant and stretch. Classic mode uses cubic resampling. Samples are resampled once to
  the host rate with a Kaiser-windowed sinc filter.
* **Measured** (`MorphemeOfflineTest`):
  * syllable boundaries on synthetic speech: **F1 96 %** (±50 ms), breaths recognised 19/19
  * syllable boundaries on 16 labelled Windows-TTS sentences (2 voices): **F1 84 %** at ±50 ms, **92 %** at ±80 ms.
    Real recordings were checked by ear and eye (spoken and sung), not with a labelled corpus.
  * click test over 168 slice renders (reverse, trims, pitch, stretch): no edge discontinuities
  * pitch accuracy ±12 semitones in both modes: < 1 cent, formant shift and ×2 stretch keep the pitch
  * 16 voices at 48 kHz: about 9 % of one CPU core; analysis about 25× faster than real time
* The plugin passes [pluginval](https://github.com/Tracktion/pluginval) at strictness level 10 (instrument and generator).

## 16. Building from source

Requirements: Windows, Visual Studio 2022 (or Build Tools) with the *Desktop development with C++* workload.
CMake and Ninja from the Visual Studio installation are used by `build.ps1`.

```powershell
git clone --recursive https://github.com/nissehnl/Morpheme.git
cd Morpheme
.\build.ps1            # builds both VST3s, the standalone app and the test tools (Release)
.\install.ps1          # as administrator: copies both plugins to C:\Program Files\Common Files\VST3
```

`install-user.ps1` installs to the per-user VST3 folder instead (no admin rights; not every host scans it).

Output: `build\Morpheme_artefacts\Release\VST3\Morpheme.vst3`, `build\Morpheme_artefacts\Release\Standalone\Morpheme.exe`
and `build\MorphemeGenerator_artefacts\Release\VST3\Morpheme Generator.vst3`.

Tests:
* `Tests\make_tts.ps1` creates the labelled speech set (Windows TTS) in `Tests\data`.
* `build\MorphemeOfflineTest_artefacts\Release\MorphemeOfflineTest.exe` runs the test suite: slicing accuracy,
  click-free edges, pitch accuracy, CPU, randomizer determinism.
  `MorphemeOfflineTest.exe --slice file.wav [mode] [sensitivity]` prints the slices of any file.
* `build\MorphemeSnapshot_artefacts\Release\MorphemeSnapshot.exe out.png sample.wav [tab] [scale]` renders the GUI;
  `--state-test sample.wav` checks the save/restore round trip, presets and kit files.

## 17. License

Morpheme is released under the **GNU AGPL v3** (see [`LICENSE`](LICENSE)), as required by the open-source license
of the [JUCE](https://juce.com) framework it is built on. The Inter typeface is used under the SIL Open Font License
(`Resources/fonts/LICENSE.txt`).
