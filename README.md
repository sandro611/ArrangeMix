# ArrangeMix

**Whole-Song Arrangement, Mixing & Mastering VST3 Suite** built with **C++20** and **JUCE 8**.

ArrangeMix uses a **Master / Slave distributed architecture** across your DAW project so it can analyze **every audio recording and MIDI track simultaneously**, suggest arrangement, mixing, and mastering improvements, and apply real-time DSP corrections tailored to your genre and target platform.

---

## Architecture

```text
┌───────────────────────────┐        Shared Memory Bus         ┌───────────────────────────┐
│   ArrangeMix Slave.vst3   │ ─── Audio, MIDI & Clips ──────▶  │  ArrangeMix Master.vst3   │
│  (On every DAW channel)   │ ◀── Arrangement & DSP Commands   │  (On 1 empty DAW track)   │
└───────────────────────────┘                                  └───────────────────────────┘
```

Windows · VST3 · x64
