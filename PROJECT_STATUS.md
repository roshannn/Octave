# Proximity voice project status

**As of 2026-12-08:** The C++ receiver delivered eight recorded speech streams to a real macOS output callback in clean and impaired runs. The browser listening field uses simulated Opus streams, and the native router matches the reference on 2,000-player traces. Live multiplayer transport and acoustic quality remain unverified.

## What works today

| Area | Implemented | Evidence and limits |
|---|---|---|
| Opus packet playback | Per-source 48 kHz mono encoding, 20 ms packets, ordered decoding at playout, and 10 ms output blocks. Missing frames use Opus decoder concealment. | A native test drops three consecutive packets (60 ms) from A, checks concealment and recovery, and compares B sample-for-sample with a clean run. Concealment uses libopus, not a custom PLC algorithm. |
| Adaptive jitter buffering | Each speaker has a bounded packet store and its own delay target. Delay starts at 40 ms, increases for late arrivals, and falls gradually after conditions stabilize. | In the browser jitter test, alternate A packets arrived 80 ms late. A reached 90 ms and returned to 40 ms; B and C stayed at 40 ms. These figures are **receiver delay**, not microphone-to-headphone latency. |
| Pitch-preserving time-stretch | A waveform-matching overlap-add stage changes playout duration as buffer delay moves, instead of shifting pitch by resampling the whole block. | Native tests cover 90, 173, and 330 Hz tones during expansion and compression. This is not yet a speech-quality listening test. |
| Clock-drift correction | Each speaker estimates sender clock skew from packet timestamps and local arrival times. Rate correction is separate from the jitter delay target. | Two-minute simulated runs cover fast, slow, and matched clocks with jitter and loss. The browser can switch A between matched and ±500 ppm. Independent physical devices have not been tested. |
| Receive-side mixer | The C++ receiver mixes up to eight selected speakers with bounded storage, precreated decoders, and a lock-free single-producer/single-consumer packet queue. | A macOS arm64 Release audit observed zero monitored heap operations or lock attempts across 24,000 eight-speaker renders (clean and impaired). The [probe](callback_probe.cpp) counts malloc-family, free, pthread mutex/rwlock and unfair-lock calls on the render thread; a positive control exercises libopus decoder creation/destruction and a mutex. This does not cover private/inlined locks, direct VM allocation, or the audio-device stack. |
| Desktop browser tester | Drag three tone sources around a listener or move them with the keyboard. Each stream runs through the WebAssembly build of the C++ receiver; Web Audio handles direction and distance. Controls inject loss, jitter, and clock skew. | The tester plays packets, not a WAV export. It uses synthetic tones and a main-thread look-ahead scheduler, not microphones, a network transport, or a real-time audio worklet. |
| Reference proximity router | Filters self, inactive, and out-of-range speakers; selects up to eight by priority and squared distance, favors incumbents to reduce switching, and breaks ties by speaker ID. | Native replay checks selection, switching, insertion-order independence, and repeatable routing and PCM. The reference scans candidates; dragging dots in the browser does **not** exercise a 2,000-player router. |

## Verification

The release build succeeded and **all 8 CTest tests passed**: `receiver_callback_audit`, `hotspot_equivalence`, `indexed_routing`, `clock_drift`, `pitch_preservation`, `adaptive_jitter`, `isolated_packet_loss`, and `voice_regression`. Browser controls were exercised during implementation; they are not part of the native suite.

Implementation entry points: [receiver and reference router](voice.hpp), [clock estimator](sender_clock.hpp), [time-stretcher](stretch.hpp), [offline replay](replay.cpp), and [browser packet scheduler](live-playback.js).

## Local receiver benchmark

The native Release [benchmark](receiver_bench.cpp) timed one `Receiver::render` mixing eight synthetic Opus tone streams. Each trace covered 120 simulated seconds (12,000 callbacks). Clean playback: p99 0.123 ms, worst 0.185 ms. With 80 ms jitter, burst loss, ±500 ppm drift and speaker switches: p99 0.121 ms, worst 0.239 ms. Neither trace exceeded 10 ms. Run `build/router-release/receiver_bench` to repeat. This offline timing excludes packet preparation and enqueue, audio-device scheduling, and concurrent producer contention; it does not validate speech quality or instrument allocations or locks.

## Core Audio device playback

The [macOS playback harness](device_playback.cpp) bound the HAL output unit to the default output device (MacBook Pro speakers). It looped Opus-encoded words from *Mini Speech Commands*, mixing eight recorded voices at a time. The receiver produced 480-frame blocks (10 ms); the device requested 512 frames at 48 kHz (10.67 ms). The table measures the **device callback**, not just `Receiver::render`.

| Trace (duration) | Completed callbacks | Output samples | Worst callback | Deadline overruns | Timestamp gaps | Rejected packets |
|---|---:|---:|---:|---:|---:|---:|
| Clean (10 s) | 938 | 480,256 | 0.499 ms | 0 | 0 | 0 |
| Burst loss and delayed packets on separate speakers (10 s) | 938 | 480,256 | 0.506 ms | 0 | 0 | 0 |
| Clock drift and speaker switches (120 s) | 11,250 | 5,760,000 | 0.523 ms | 0 | 0 | 0 |

In the two-minute run, two simulated sender clocks ran at +500 and −500 ppm. The receiver’s final estimates were +500 and −500 ppm, respectively. Seven slots kept their speakers; the eighth alternated between two recorded speakers every 10 seconds, for 11 replacements. Of the 5,760,000 output samples, 5,576,612 were nonzero.

These were manual device tests, separate from CTest and the offline benchmark. They establish callback delivery and timing, not whether switches sounded seamless. Independent physical sender clocks, speech intelligibility, and microphone-to-speaker latency remain unverified.

### Continuous speech with packet reordering

Two 30-second runs used the same eight LibriSpeech readers and the same external CPU load: eight workers averaged 7.97 busy cores on an 18-logical-CPU Mac. In the reordered trace, each stream held one 20 ms packet out of every ten and delivered it immediately after its successor, still before its playout deadline.

| Delivery | Packet inversions | Device callbacks | Worst callback | Deadline overruns | Timestamp gaps | Rejected packets |
|---|---:|---:|---:|---:|---:|---:|
| Ordered control | 0 | 2,813 | 0.527 ms | 0 | 0 | 0 |
| Reordered | 1,200 | 2,813 | 0.503 ms | 0 | 0 | 0 |

Both runs delivered 1,440,256 samples. The mixed PCM checksum over the first 29 seconds was `8493972606098354529` in both runs. This checks the output under one deterministic reorder pattern; it does not cover packets arriving after playout or assess acoustic quality.

## Local routing benchmark

The [grid router](grid_router.hpp) indexes active speakers each tick and queries nine neighboring cells per listener. The [benchmark](router_bench.cpp) compared all eight ordered slots for 2,000 listeners, with 400 simultaneous speakers, for 100 ticks per layout. Zero mismatches. Tick times include index maintenance and all listener queries, not simulation or transport.

| Initial field | Grid p99 / worst | Reference p99 / worst | Grid ticks over 5 ms |
|---|---:|---:|---:|
| Sparse (4,000 × 4,000) | 0.256 / 0.273 ms | 1.230 / 1.268 ms | 0/100 |
| Crowded (200 × 200) | 1.711 / 1.714 ms | 6.450 / 6.512 ms | 0/100 |
| Single 50 × 50 cell (2,000 active) | 1.002 / 2.165 ms | 132.952 / 156.102 ms | 0/100 |

The hotspot kept all 2,000 players active and moving inside cell (0, 0). Dense cells now use priority tiers and 5 × 5 subcells. The search expands outward until no unseen speaker can outrank the eighth pick, including the incumbent bonus and ID tie-break. This reduced average visits from 4,000,000 to 103,319 per tick and p99 from 19.946 to 1.002 ms on the same trace. All 200,000 ordered listener results matched the reference. Reproduce in the local release build:

```bash
build/router-release/router_bench 100 5 hotspot
```

## What remains, in recommended order

1. **Confirm the deployment budget.** The 5 ms threshold is provisional. Repeat the release benchmark on target hardware, including an all-active, single-cell hotspot.
2. **Extend device and speech-quality testing.** Repeat the loaded speech test on deployment hardware with deeper reordering and packets arriving after playout; repeat the drift-and-switch trace with independent sender devices. Listen through loss and recovery, measure end-to-end latency and device-reported underruns, and check callback timing under contention. The existing allocation/lock audit covers monitored APIs in the receiver, not the full device stack.
3. **Integrate a live multiplayer path.** Connect microphone capture, Opus transport, server movement and activity updates, per-listener routing, and client playback. Map independent sender timestamp origins to each receiver’s timeline; test joins, leaves, stream restarts, and route changes on separate devices. Verify that reassigned slots never play a previous speaker’s buffered audio.
4. **Add acoustic echo cancellation before Opus encoding.** Use local playback as the reference; test loudspeaker echo and simultaneous local and remote speech.
5. **Add microphone voice isolation before Opus encoding.** Test intended-speaker intelligibility against background noise and competing voices; compare suppression, speech distortion, and added latency with isolation disabled.
