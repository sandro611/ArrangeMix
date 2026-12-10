# Contributing to ArrangeMix

Contributions are welcome. Please follow these real-time audio engineering rules
when opening Pull Requests:

1. **Zero locks and zero allocations on the audio thread.**
   Never allocate memory (`new`, `std::vector::push_back`, `juce::String`),
   perform disk I/O, or acquire mutexes inside `processBlock()`. Pre-allocate
   clip and filter buffers in `prepareToPlay()` and defer file writes to the
   message thread (`timerCallback()`).

2. **Lock-free IPC layout.**
   `SharedSongMemory` in `Source/Common/SharedMemoryBus.h`
   (`ArrangeMix_SongBus_v3.bin`) is memory-mapped across separate VST3 binaries
   and host processes. Only use trivially copyable fixed arrays and lock-free
   `std::atomic` primitives (`is_always_lock_free == true`). Increment
   `kBusVersion` whenever the struct layout changes.

3. **Verify cross-platform builds.**
   Ensure your PR builds cleanly on Windows, macOS (Universal) and Linux via
   GitHub Actions.

## Scope notes for reviewers

- **Bus compatibility.** A change to `SharedSongMemory` is a breaking change for
  any already-loaded Master or Slave in the host: bump `kBusVersion` (and, if the
  filename changes, `ArrangeMix_SongBus_v*.bin` in `SharedMemoryBus.cpp`) in the
  same commit, and clear the stale bus file if you see a version mismatch at
  runtime.
- **Analysis model.** Extending the arrangement logic starts in
  `Source/Common/MixModels.h` (roles, modes, genre profiles, loudness targets).
  The thresholds there are heard-in-the-mix tuning values — include the reasoning
  in the PR description when you change them.
- **Master / Slave ownership.** A Slave writes only its own telemetry and reads
  commands; the Master writes only commands and reads telemetry. Keep that
  direction intact — it is what makes the bus safe without locks.
