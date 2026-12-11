# PlasticGen

**Whole-Song Arrangement, Mixing, Mastering & Clip Composer VST3 Suite** built with **C++20** and **JUCE 8**.

PlasticGen uses a **Master / Slave distributed architecture** across your DAW project so it can analyze **every audio recording and MIDI track simultaneously**, suggest arrangement, mixing, and mastering improvements, **compose full song structures from captured DAW clips**, and apply real-time DSP corrections tailored to your genre and target platform.

---

## Architecture

```text
┌───────────────────────────┐        Shared Memory Bus         ┌───────────────────────────┐
│   PlasticGen Slave.vst3   │ ─── Audio, MIDI & Clips ──────▶  │  PlasticGen Master.vst3   │
│  (On every DAW channel)   │ ◀── Arrangement & DSP Commands   │  (On 1 empty DAW track)   │
└───────────────────────────┘                                  └───────────────────────────┘
```

Windows · VST3 · x64

## Features

**Analysis (Slave → Master telemetry)**

- RMS, true peak, stereo width and L/R correlation per channel.
- Four-band spectral balance (sub <100 Hz, 100–400 Hz, 400 Hz–3 kHz, >3 kHz)
  measured with a triple-TPT-filter split.
- MIDI note rate, average pitch, polyphony and velocity.
- A 4-bar-section energy / density / register timeline built from the DAW
  playhead, so the Master can reason about the *song*, not just the moment.

**Suggestions (Master)**

- **Arrangement** — arrangement energy contrast, low-register MIDI clashes,
  rhythmic overcrowding, weak sub weight for the selected genre.
- **Mixing** — clipping and headroom, per-role gain staging, multi-channel
  250 Hz masking, low-end phase and out-of-phase stereo risk, dark top-end.
- **Mastering** — loudness targeting against the selected use profile, crest
  factor / over-compression warning, and master-bus limiter deployment.

**Auto-Correct (Master → Slave commands)**

- Channel gain trim and stereo-width scaling, smoothed to avoid zipper noise.
- A 250 Hz peak-cut for de-masking and a 4 kHz high shelf for air.
- Optional true-peak limiter on the Slave that sits in `Master Bus Output` mode.
- Every Slave keeps a local **Allow Master Auto-Correct** switch, so a single
  channel can opt out regardless of the Master's global state.

**Clip Composer (Master)**

- **Capture Clips** arms every connected Slave and records a take of the chosen
  length from the playhead, following tempo.
- **Compose & Export** lays a section blueprint (Intro / Verse / Build /
  Drop-Chorus / Breakdown / Outro) across the captured clips and writes one file
  per track plus an arrangement-markers MIDI to `Desktop/PlasticGen_Export`.
- Three templates: Quick Sketch (32 bars), Standard Song (64), Club Extended (96).
- Per-role, per-section masks decide who plays when, with build HPF sweeps,
  an octave lift on later drops, and a pre-drop mute for transition impact.

**Track roles** — `Auto`, `Kick / Drums`, `Bass / Sub`, `Chords / Keys`,
`Lead / Synth`, `Vocals`, `FX / Ambience`, `Master Bus`. On `Auto` the Master
infers the role from band balance and MIDI register/polyphony. Slaves also pick
up their DAW track name automatically.

**Slave modes**

| Mode | What it does |
| --- | --- |
| `Audio + MIDI (Channel)` | Full telemetry; corrections are applied to the audio. |
| `MIDI Tap (Pre-FX)` | Analytics only — reads MIDI and returns without touching audio. |
| `Master Bus Output` | Mastering position; the only mode that can enable the limiter. |

## How the shared bus works

`Source/Common/SharedMemoryBus.h` defines a single fixed-layout
`SharedSongMemory` struct in a memory-mapped file at
`<temp>/PlasticGen_SongBus_v3.bin`. Every process maps the same page, so no
sockets, no ports, no server.

- Owners are strict: a Slave writes **only** its own telemetry and reads
  commands; the Master writes **only** commands and reads telemetry.
- All fields are `std::atomic` (`static_assert`s at the top of the header
  enforce lock-free access — nothing allocates or locks on the audio thread).
- Slot claiming uses `compare_exchange_strong` on `active`, so two instances
  starting at once cannot take the same slot.
- Liveness is heartbeat-based: Slaves stamp `lastHeartbeatMs`, and the Master
  prunes slots that go quiet for 5 s, so a crashed track frees its slot.
- A magic/version check re-zeroes the bus whenever the struct layout changes —
  bump `kBusVersion` when you change `SharedSongMemory`.

## Repository layout

```
CMakeLists.txt                     top-level build
JUCE_VERSION.txt                   JUCE version CI builds against
CONTRIBUTING.md                    audio-thread rules for PRs
LICENSE
.github/workflows/
├── build-windows.yml              VST3 build (windows-latest) + release job
└── codeql.yml                     C++ security & quality scan (Windows)
Source/
├── ArrangeMixPlugin.h             shared identity + common includes
├── Common/
│   ├── MixModels.h                enums, genre profiles, loudness targets
│   ├── SharedMemoryBus.h          the bus struct + accessor API
│   ├── SharedMemoryBus.cpp        mapping, slot claim/release, cleanup
│   └── SongComposer.h/.cpp        section blueprint + MIDI/WAV export
├── Master/
│   ├── MasterProcessor.h/.cpp     analysis, suggestions, command writer
│   └── MasterEditor.h/.cpp        hub UI: slaves, timeline, suggestions
└── Slave/
    ├── SlaveProcessor.h/.cpp      telemetry, DSP corrections, limiter
    └── SlaveEditor.h/.cpp         per-channel UI + telemetry readout
```

## Building

Requires CMake 3.22+, a C++20 compiler and **JUCE 8** (`JUCE_VERSION.txt` pins
the version CI uses). Windows is the supported target — the plugin format built
is VST3. Either clone with the submodule:

```bash
git clone --recurse-submodules <your-repo-url> PlasticGen
cd PlasticGen
```

or point the build at an existing JUCE copy:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DJUCE_PATH=/path/to/JUCE
cmake --build build --config Release --parallel
```

Products land in `build/PlasticGenMaster_artefacts/` and
`build/PlasticGenSlave_artefacts/`. `FORMATS` is set to `VST3`; add `AU`
(macOS) or `AAX` in `CMakeLists.txt` if you need them. Turn on
`COPY_PLUGIN_AFTER_BUILD` (or pass `-DPLASTICGEN_COPY_PLUGIN=ON`) to have CMake
install the built plugins into your user plugin folders automatically.

### CI

Both workflows are **Windows-only**. `.github/workflows/build-windows.yml`
builds the VST3 pair on `windows-latest` for every push to `main`/`master` and
every PR, uploads the staged `PlasticGen Master.vst3` / `PlasticGen Slave.vst3`
bundles as `PlasticGen-VST3-Windows`, and — on a `v*` tag — packages a ZIP and
publishes a GitHub Release. `.github/workflows/codeql.yml` runs a C++
security-and-quality scan on a Windows runner weekly and on PRs; note that
CodeQL does not run on a private repository unless GitHub Advanced Security is
enabled. Both jobs fetch JUCE themselves when the submodule is absent.

### Using the plugins

1. Put **PlasticGen Master** on an empty channel (not on your master).
2. Put **PlasticGen Slave** on every channel you want analysed. Leave Role on
   `Auto` unless a channel is being misread.
3. Put one more Slave on the DAW master output and set its Mode to
   `Master Bus Output` to unlock analysing and mastering suggestions.
4. In the Master, pick the **Genre** and **Use Purpose**, play the song, then
   hit **Analyze Song Now** (or leave **Live Analysis** on).
5. When the suggestions read the way you want, enable **Auto-Correct All
   Slaves** — the Master starts sending corrections, and any Slave with
   Allow Master Auto-Correct switched off stays untouched.

To compose: play the section you want captured, hit **Capture Clips**, wait for
one take of the chosen length, then pick a template and hit **Compose &
Export**. Files land in `Desktop/PlasticGen_Export`.

The Master's slave list shows what is connected, its mode, live RMS, whether a
clip has been captured (`[CLIP]`) and the correction values currently being
sent — a quick way to confirm the bus is healthy before trusting the output.

## Status and limitations

- The analysis is **advisory**. It reasons about balance and arrangement from
  broadband measurements; it does not do source separation, pitch detection or
  key detection, so treat suggestions as a second opinion rather than a verdict.
- **Clip capture is experimental.** Captured MIDI is positioned with a within-block
  offset rather than the playhead clock, so note timing inside a bar will be
  approximate; and capture only advances while the transport is running, so
  stopping mid-take leaves the slot recording rather than finishing it.
- The bus is machine-local and single-DAW-instance by design. Two DAWs on the
  same machine will collide on the same bus file (and on the same slot range).
- Plugins already loaded in an open project keep the previous bus mapping, so
  reload them after an update that changes the bus layout.
- The genre order changed when the composer landed, so a project saved before
  that reads a different genre name than it did.
- Master heartbeat and slot pruning assume wall-clock time; a machine sleeping
  mid-session can briefly drop Slaves until they heartbeat again.

## License

MIT — see [LICENSE](LICENSE).
