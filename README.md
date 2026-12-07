# Octave

Octave is a C++17 proximity voice prototype for multiplayer games. Its router decides **who a listener hears**; its receiver turns those speakers’ Opus packets into a mixed block of audio every 10 ms. Both can be exercised on a desktop without microphones, a game client, or a running multiplayer server.

## Build and test

Install a C++17 compiler, CMake, pkg-config, and the libopus development headers and library. On macOS with Homebrew, the packages are `cmake`, `pkg-config`, and `opus`.

```sh
cmake -S . -B build/native -DCMAKE_BUILD_TYPE=Release
cmake --build build/native
ctest --test-dir build/native --output-on-failure
```

Run the receiver benchmark for clean playback and for jitter, burst loss, clock drift, and speaker switches. Run the router benchmark for 100 ticks with all 2,000 simulated players active in one grid cell and a 5 ms budget:

```sh
build/native/receiver_bench
build/native/router_bench 100 5 hotspot
```

## What the tests exercise

- **Receiver:** [voice.hpp](voice.hpp) mixes eight mono streams at 48 kHz. Each has its own playout delay, clock estimator, time-stretcher, and Opus decoder. Missing packets use libopus concealment. A separate macOS test monitors heap and lock calls inside the render path.
- **Router:** [grid_router.hpp](grid_router.hpp) selects up to eight speakers per listener by priority and distance, with a preference for retaining speakers and a stable ID tie-break. The benchmark compares each ordered result against a brute-force reference.
- **Listening field:** [index.html](index.html) lets you drag synthetic sources around the listener and inject impairments. It uses a WebAssembly receiver per source and Web Audio for positioning; it is not the eight-speaker timing benchmark.

## Recorded speech on macOS

The [Core Audio playback test](device_playback.cpp) mixed eight recorded voices through the MacBook Pro’s built-in output. In two 10-second runs, the worst callback took **0.499 ms** with clean packets and **0.506 ms** with burst loss and delayed packets. Neither exceeded the device’s 10.67 ms callback period. This verifies delivery to the output callback, not how the mix sounded. See the [device measurements](PROJECT_STATUS.md#core-audio-device-playback) for counts and limits.

To repeat the test after the native build, supply eight one-second speech clips named `0.raw` through `7.raw` in one directory (16 kHz, mono, signed 16-bit little-endian PCM without headers). The recordings are not included in the repository.

```sh
build/native/device_playback /path/to/clips clean
build/native/device_playback /path/to/clips impaired
```

For the two-minute `drift-switch` test, add a ninth speaker’s clip as `8.raw` in the same format. Eight voices remain active while the eighth slot alternates between two speakers every 10 seconds.

```sh
build/native/device_playback /path/to/clips drift-switch
```

The measured run completed **11 speaker switches** and **11,250 device callbacks** with no deadline misses. The worst callback took **0.523 ms**, and the receiver’s final estimates matched the simulated sender clocks at **+500 and −500 ppm**. The test did not assess whether the transitions sounded seamless.

### Packet reordering under CPU load

With eight LibriSpeech readers and eight background CPU workers, **1,200 packet inversions** produced the same mixed PCM checksum as ordered delivery over the first 29 seconds. Neither 30-second run missed a device callback deadline. The reordered packets arrived one position late, but still before playout; this was not a test of packet loss or audible quality.

To compare the two modes, use the same directory of eight clips (`0.raw` through `7.raw`, each at least 30 seconds in the PCM format above). Run both under the same external CPU load; the harness does not start load workers. Compare `checksum_29s` between runs and check `inversions` (0 ordered, 1,200 reordered).

```sh
build/native/device_playback /path/to/sentences sentence-ordered
build/native/device_playback /path/to/sentences sentence-reorder
```

## Run the browser tester

The native build generates the Opus packet fixture and copies the page to `build/native/tester`. To add the receiver module, activate Emscripten and supply a verified libopus **source tree**, not just the installed headers. From the repository root:

```sh
emcmake cmake -S . -B build/web -DOPUS_SOURCE=/absolute/path/to/opus -DCMAKE_BUILD_TYPE=Release
cmake --build build/web --target receiver
cp build/web/receiver.mjs build/web/receiver.wasm build/native/tester/
python3 -m http.server 8723 --bind 127.0.0.1 --directory build/native/tester
```

Open `http://localhost:8723`, enable audio, and drag a source to hear its direction and level change. Generated assets are not checked into Git.

See [project status](PROJECT_STATUS.md) for measured results and their limits. Live microphone capture, network transport, echo cancellation, and microphone voice isolation are not implemented.
