# Vocals

Sonarium can sing, rap and speak lyrics with AI voices that run on your own computer. The engines are optional and installed
separately; without them lyrics can still be written, and finished takes play like any other audio.
How to use it from scripts: [AI_COMPOSITION.md](AI_COMPOSITION.md#vocals). In the program: the Vocals window (F3) and the [guide](GUIDE.md).

## Installing

Sonarium never uses the network. A script downloads the files, compares each one with a pinned SHA-256 checksum and continues
interrupted downloads:

```powershell
scripts\install_vocals.ps1                        # processor, Vulkan, Kokoro, SoulX-Singer: about 1.4 GB
scripts\install_vocals.ps1 cpu,cuda,kokoro,soulx  # for an NVIDIA graphics card: about 2.2 GB
scripts\install_vocals.ps1 -List                  # what there is, licences, what is installed
scripts\install_vocals.ps1 -From D:\Downloads     # without network, from files that were downloaded elsewhere
```

In the packaged program the script lies beside `Sonarium.exe`. Options > Vocal engines shows the same list and can import files too.
They go to `%APPDATA%\Sonarium\vocals`, or to the folder named by the environment variable `SONARIUM_VOCALS`.
Afterwards everything works offline.

| Pack | What | Size | Licence |
|---|---|---|---|
| `cpu` | [audio.cpp](https://github.com/0xShug0/audio.cpp) 0.9.9 for the processor | 20 MB | Apache-2.0 |
| `vulkan` | the same for most graphics cards | 38 MB | Apache-2.0 |
| `cuda` | the same for NVIDIA cards, CUDA 13.3 | 843 MB | Apache-2.0; NVIDIA's CUDA libraries are free but **not open source** |
| `kokoro` | [Kokoro 82M](https://huggingface.co/hexgrad/Kokoro-82M), speech | 190 MB | Apache-2.0 |
| `soulx` | [SoulX-Singer](https://github.com/Soul-AILab/SoulX-Singer), singing and rap, 8 bit | 1.2 GB | Apache-2.0, code and weights |
| `soulx-f16` | the same in 16 bit, for the high quality | 1.5 GB | Apache-2.0 |

Compiled into Sonarium: the CMU Pronouncing Dictionary (BSD, 126,000 words) and the header of audio.cpp's C interface (Apache-2.0).

## Engines and deliveries

| Engine | Rap | Sung | Spoken |
|---|---|---|---|
| **SoulX-Singer** | words on the beat, with the pitch of speech around the notes | the notes as written | |
| **Kokoro** | natural speech, each word moved and stretched to its place on the beat | | the same with less stretching |

The voices are the 20 English presets of Kokoro. SoulX-Singer imitates a short line that Kokoro speaks, so no real person is cloned.
For rap, Kokoro performs the line first; its melody of speech, moved to the beat and towards your notes, becomes the pitch that SoulX-Singer follows.
With the Michael voice, a recogniser understood more of this than of any other combination tried. Starting consonants early made it worse.

Words come from the dictionary. Unknown words are reported, never guessed: write their sounds in ARPAbet.

## Measured

On the development notebook: i5-1235U, Iris Xe, 16 GB. The times are seconds of work for one second of audio.

| Engine | Backend | Draft, one short line, loading included | Highest memory |
|---|---|---|---|
| SoulX-Singer | processor | 12.9 | 1.9 GB |
| SoulX-Singer | Vulkan (Iris Xe) | 5.3 | 2.0 GB |
| Kokoro | processor | 1.3 | 0.6 GB |
| Kokoro | Vulkan (Iris Xe) | 1.0 | 0.8 GB |

Memory is that of the second process; Iris Xe has none of its own. Longer jobs load once: SoulX-Singer on Vulkan then needs about 4 seconds in balanced quality.

| Check | Result |
|---|---|
| 20 phrases, 64 s of audio, Vulkan, balanced | 279 s, highest memory 2.2 GB |
| The example of AI_COMPOSITION.md: 2 phrases, 8 s, on the first use, which also tests the graphics card | 63 s |
| Same request on processor and Vulkan | spectra agree to 0.98 (unrelated lines: 0.52) |
| The song playing in the real program while vocals render on Vulkan, and on the processor | no dropouts in 28 s each |
| Words that two speech recognisers got wrong | Kokoro 14 %, SoulX-Singer rap 21 % (Michael) and 26 % (Puck), sung 24 % |

The recognisers were written for speech, not rap over single words such as "Ra". These numbers compare methods; **they do not say whether it sounds good**.

**Not verified:** anything on an NVIDIA card, the RTX 5060 included. CUDA support is built after the documentation of audio.cpp: version 13.3 because cards of the
RTX 50 series need at least 12.8. Not measured either: the high quality, and how far syllables are from their place.

### Fast rap

Running sixteenths at 145 BPM are 9.7 syllables per second. The engine takes them, but swallows words. Two things in `Delivery` help, without any setting:

- **Words between two beats follow speech**, by 45 ms at most: "king" gets more time than "the". Words on a beat stay on it.
- **Dense lines are performed slower**, at 5.5 syllables per second, and then tightened onto the beat at the same pitch, up to 1.8 times. Slower lines are not touched.

| Words that one recogniser got wrong, original test lines at 9.7 per second | Before | Words follow speech | And performed slower |
|---|---|---|---|
| SoulX-Singer, 6 difficult lines | 49 % | 45 % | not measured |
| SoulX-Singer, 4 of them | 44 % | 44 % | 19 % |
| Kokoro, 16 lines | 12 % | 8 % | does not apply |

Few lines and one recogniser: enough to choose a method, not to promise a result. Fast lines take up to 1.8 times as long to render.

### On the beat

Rises of the sound were compared with the starts of the notes:

- **Rap** sounded 45 ms behind the notes with SoulX-Singer and 20 ms with Kokoro, as a word starts with its consonants and the beat is heard at the vowel. All takes now come sooner by that much.
- **Sung takes** can be late as a whole, by up to 150 ms with some seeds. `Delivery::lateness` measures this for each take and moves it.
- **Long sung words** are given to the engine syllable by syllable. As whole words, "dynasties" was not recognised with any of 3 seeds; divided, in 5 of 6 takes. Over all sung lines
  the share of recognised words did not improve, so this helps some words and not singing in general.

### The whole song

A song with verses, sung hooks and a bridge, not part of this repository: 89 phrases, 304 s of audio with all doubles, balanced quality on Iris Xe.

| Check | Result |
|---|---|
| Rendering everything once | 28 minutes, highest memory 2.3 GB |
| Syllables against their notes, each voice as a whole | within 5 ms. Single fast lines cannot be measured like this, as their syllables are too alike |
| Words that one recogniser got wrong, verses, first takes | 20 % |
| The same with the best of up to 5 takes for weak lines | 11 %. The recogniser also chose the takes, so this number flatters |
| Sung hooks and bridge | roughly 25 to 30 %: "eternal", "carved in the stone" and "sand but the" are the weakest places |

## What a listener said

Feedback on the rendered song, 26 December 2026. It is one person's judgement and it outranks the measurements above.

- **Fast rap sounds like normal rap artificially sped up.**
- **The vocals lack expression, personality and natural flow.**
- The results are acceptable for what the current models can do.

So the milestone is closed as usable, not as good. The word and timing checks above did not show either fault: they measure which words are
understood and when they sound, not how a performance feels.

A likely reason for the first, not yet confirmed by ear: dense lines are performed at 5.5 syllables per second and then tightened up to
1.8 times ([Fast rap](#fast-rap)). That kept more words understandable, and it is literally slower rap sped up. For the second, SoulX-Singer
follows a pitch curve taken from Kokoro reading the line, which is speech and not a rap performance, in one voice, without breaths or ad-libs.

## Possible improvements

Ideas, none tried. Judge each by ear on the same few lines, not by the recogniser.

1. **Compare with less tightening.** The same fast lines at a lower maximum than 1.8, or performed at full speed: fewer words may be clear, but the flow may be better.
2. **Write for the models:** fewer syllables, triplets and rests instead of running sixteenths; punches and ad-libs on their own tracks.
3. **A better reference performance:** Qwen3-TTS (listed below) in place of Kokoro, for stress and phrasing.
4. **A person as the reference:** record a line, and take its timing and melody for the chosen voice.
5. **Delivery controls:** stress on single words, accents, breaths, variation between repeated lines.
6. **Newer models,** when a free one raps natively. `Generation` and the engine list take another engine without changes to projects.
7. **The high quality and CUDA** on a stronger computer. Do not expect more expression from this alone.

## Backend and quality

They belong to the computer and are never stored in a project: a song started on one computer goes on in another.

| Setting | Meaning |
|---|---|
| Automatic backend | CUDA, then Vulkan, then the processor, by what is installed and fits into memory. Before a graphics card is used for the first time, one line is made on it and on the processor; if they differ, the processor is used |
| Draft | 8 steps. For trying out words and rhythm, and for the processor |
| Balanced | 16 steps. Automatic on graphics units that share the computer's memory |
| High | 32 steps, 16 bit if installed. Automatic on graphics cards with memory of their own. In tests here 32 steps were not clearly better than 16 |

| Computer | Recommended |
|---|---|
| Notebook without a graphics card, 16 GB | Vulkan and balanced; Kokoro for previews |
| Less than 4 GB free | Kokoro. SoulX-Singer needs 3.2 GB free and is refused before loading if there is less |
| NVIDIA card with 8 GB | CUDA, high, `soulx-f16`; should be well above real time, but nobody has tried it |

## How it works

```
Vocals window, SonariumCli, scripts
   |  vocal.* commands              |  Session::renderVocals, SonariumCli vocals render
Project::vocals                  VocalJob (app/)      places each finished take with vocal.setTake
                                    |
                                 VocalRenderer (vocals/)   plan, cache, fallback, progress
                                    |  job file
                                 second process            loads audiocpp.dll and one model
```

- **A process of its own.** A crash or lack of memory costs one job, cancelling is immediate, and the memory is free afterwards. It runs below normal
  priority, ends when Sonarium ends, and has nothing to do with the audio thread.
- **Resumable.** Each phrase is a file as soon as it is done, and is placed in the project at once. The cache (2 GB, oldest first out) keeps results, so a job that was interrupted goes on where it stopped.
- **Takes are ordinary audio clips** on the playlist track of the voice. Its mixer track has the effects; automation, fades and gain work as always and
  survive a new take. A phrase remembers what its take was made from, so changed ones are shown as outdated.
- **`Generation` knows nothing about vocals:** it runs prepared requests (model, task, text, options, lists) and returns audio files. An engine for whole
  songs, such as ACE-Step, which audio.cpp can run, would be a new caller of it. None is included.
- **Another engine or voice** is an entry in `vocalEngines()` and in `assets/vocals/catalogue.json`, and its requests in `VocalRenderer`.
  **Another language** needs a dictionary in `Phonemes`; SoulX-Singer also knows Mandarin and Cantonese.
- **audio.cpp is young.** Version, interface and checksums are pinned, and only `AudioCpp.cpp` touches it. It cannot be cancelled from inside, so the process is ended.
  Only its "portable" packages are used: the others crashed on this processor.

## Limits

- English only, preset voices only. No breaths, ad-libs or shouting on demand; try another seed ("New take").
- The engines produce 24 kHz, so there is nothing above 12 kHz. A little saturation or an exciter helps.
- Some syllables are slurred or replaced, most often short words next to long ones. Ways out: another seed, a respelling in sounds, a slightly longer note.
- Progress within a phrase is estimated. Tempo automation is not followed inside a phrase.

## What was considered

| Candidate | Why not |
|---|---|
| SoulX-Singer in Python | needs dozens of packages and an old PyTorch without support for RTX 50 cards |
| Qwen3-TTS 1.7B (Apache-2.0) | expressive speech, runs in audio.cpp; 3.9 GB with its aligner. Kept for later in case speech needs more expression |
| DiffSinger, OpenUtau | free code, but each voicebank has its own terms and several models; made for singing, not rap |
| Piper | the usual English voices are trained on data for non-commercial use; no control of pitch |
| VoxCPM2 | Apache-2.0, but asks for about 8 GB of graphics memory |
| Vevo2, F5-TTS | weights for non-commercial use only |
| YingMusic-Singer-Plus, IndexTTS-2 | additional licence conditions |
| Chatterbox | MIT, but no control of phonemes, notes or timing |
