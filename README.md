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
