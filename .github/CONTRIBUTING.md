# Contributing

## Setup

- macOS: Xcode command-line tools, `brew install cmake ninja libsodium`
- Debian/Ubuntu: `apt install g++ cmake ninja-build pkg-config libcurl4-openssl-dev libsqlite3-dev libsodium-dev`

```bash
cmake --preset release && cmake --build --preset release && ctest --preset release
cmake --preset debug   && cmake --build --preset debug   && ctest --preset debug    # ASan + UBSan
npm test                                                                               # web modules (Node >= 20)
scripts/build_wasm.sh                                                                  # offline engine (Emscripten or Docker)
```

## Conventions

- C++20, formatted with the repository's `.clang-format`; the build must stay free of warnings
  (`-Wall -Wextra -Wpedantic -Wshadow -Wold-style-cast …`). CI configures with
  `-DCMAKE_COMPILE_WARNING_AS_ERROR=ON` on GCC and Clang, so any warning fails the pull request;
  run the same locally with `cmake --preset release -DCMAKE_COMPILE_WARNING_AS_ERROR=ON`.
- The core library (`include/umbra`, `src/core`, `src/io`, `src/service`) does no network I/O:
  HTTP clients are injected so everything is testable offline. The query layer (`api_common`,
  `trip_queries`, `trip_endpoints`) must not include `httplib.h`: it is also compiled to WebAssembly.
- Every feature comes with tests (GoogleTest, fixtures in `tests/data`) and updates to `README.md`
  and `docs/`. Numbers quoted in the docs must be measured, not estimated.
- Map text is untrusted: in the UI use `textContent`, never `innerHTML`.
- Never commit secrets, `.env`, databases (`var/`) or screenshots showing a real person's location.

## Pull requests

Describe what changed and how you tested it (see the template). CI builds and tests on Linux with
GCC and Clang, with and without sanitizers, builds the WebAssembly engine and the Docker image and runs
CodeQL. A separate macOS build runs weekly and on demand (Actions → macOS build → Run workflow).
