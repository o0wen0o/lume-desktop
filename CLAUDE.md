# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

Lume is a Windows-only x64 desktop shell: a C++17 Win32 host in `native-rebuild/` that renders its UI as plain ES-module pages (no bundler) in WebView2. Use this file to place each change in the right layer, complete every hidden coupling a change drags along (CMake source lists, page protocol validators, UI integrity hashes, generated bundles), and verify it with the narrowest build and test that covers it.

## Build and test

Run builds from an MSVC x64 environment (x64 Native Tools prompt, or after `vcvars64.bat`). In the same command, first run `Remove-Item Env:NoDefaultCurrentDirectoryInExePath`: Claude Code sets it, and with it set `VsDevCmd.bat` cannot find `vswhere.exe`. Run builds in the background with output logged to the scratchpad; they are long.

```bat
chcp 65001                                         :: without it Ninja misreads compiler output on Chinese-locale Windows
cd native-rebuild
cmake --preset windows-release                     :: or windows-debug; first run downloads the WebView2 SDK (offline fallback: BUILDING.md)
cmake --build --preset windows-release --target <target>
ctest --preset windows-release -R <test-name>      :: or -L <label>; labels are set in tests/unit/*.cmake
```

Output lands in `build-artifacts/native-rebuild/<config>/`, outside `native-rebuild/`.

UI tests run from `native-rebuild/ui/`: `node --test tests/<name>.test.js`. DOM tests skip silently unless `LUME_JSDOM_PATH` points at jsdom's `lib/api.js`; `..\tests\scripts\test-ui.ps1 [-Install] [-Filter <glob>]` sets it and installs jsdom into `build-artifacts/ui-test-deps`. `*-browser.test.js` run only with `LUME_UI_BROWSER_TESTS=1` and drive real Edge through Playwright.

Many ctest tests need a real desktop (windows, GPU, Edge) and fail or skip in a headless shell; `RUN_SERIAL` tests take over real windows.

To deploy to the local install (`D:\lume`), follow `LOCAL-DEPLOY.md` (machine-local, git-excluded). For installer packaging, follow `BUILDING.md` §4; it requires a clean git tree.

### Verifying a change

1. Build every target that compiles a touched source. For any change under `ui/`, include `LumeShell` (see UI staging below).
2. Run the ctest tests and UI test files for the touched feature, with jsdom set when the UI test has DOM cases.

Not done until each of those passes, or each failure is classified (environment, stale test, flaky, real bug) with its evidence, and every test that needs a desktop and could not run is reported as unverified.

## Architecture

### Layers

`tests/scripts/source-boundaries-test.mjs` (ctest `lume-source-boundaries-test`, registered only when `node` is on PATH) enforces:

- `core/`: platform-independent models, codecs, page protocols. Includes only `core/`.
- `platform/windows/`: Win32, WebView2, D3D, mpv, taskbar, material, music audio/HTTP/providers. Includes `core/` and `platform/`, never `apps/`.
- `apps/`: executables. `apps/shell/*_session.cpp` wires a core model to its platform implementation and its page; `apps/shell/desktop_application.cpp` composes all sessions.

Include-graph cycles fail the same test. Includes are rooted at `native-rebuild/` (`#include "core/music/music_model.h"`).

Add every new `.cpp` by hand to its `add_library`/`add_executable` in `cmake/LayerCore.cmake`, `LayerPlatform.cmake`, `LayerSessions.cmake` or `LayerApps.cmake`; nothing is globbed. A library belongs in the highest layer any of its sources belongs to.

### Native ↔ page protocol

Pages post `{version: 1, scope, action, ...fields}` through `chrome.webview.postMessage` (`ui/bridge.js`); native parses them in `core/ui/page_bridge.cpp` (`ParsePageJson` → `PageCommand`) or the feature's `core/ui/*_protocol.cpp`, and pushes state back as JSON. Both sides validate with exact-key checks (`valid*Command` / `valid*State` exported by each feature module and imported by `bridge.js`), so a field added on only one side gets the message rejected.

A protocol change is complete only when all four are updated: the native parser, the JS validator, the C++ protocol test, and the UI test.

### UI staging and integrity

`cmake/StageUi.cmake` copies `ui/` into `<build>/ui/` and skips `tests/`, `tools/`, `*.test.*`, music `source/`/`src/` dirs, and every extension outside its allowlist (html, css, js, mjs, images, fonts, specific license files). A new UI file of another type is silently left out until the allowlist is extended.

It also writes `generated/ui_integrity_manifest.h` with the SHA-256 of every staged file, compiled into `LumeShell.exe`. On a mismatch at runtime the shell falls back to `ui-recovery/`, so a `ui/` change ships only together with a rebuilt `LumeShell.exe`.

JS under `ui/music-visualizers/`, `ui/music-effects/`, `ui/music-background/` and similar is generated from the sibling `source/` by esbuild 0.25.12 through the scripts in `ui/tools/`; each output dir's `manifest.json` pins input and output hashes. Edit `source/` and regenerate; done when the script's `--check` passes, for scripts that have one.

### Music

Online providers (NetEase, QQ, Kugou and others) run in the separate Node runtime `music-runtime/` (Folia adapter under `vendor/folia`). Playback runs out of process in `apps/music-host/` (`LumeMusicHost.exe`), driven by `platform/windows/music_host_client.cpp`.

Hard guardrail: write no code that cracks accounts, unlocks membership, bypasses payment, or downloads or exports protected content. The project refuses such contributions; online music works only within the signed-in user's own account permissions.

### Tests

Register a new C++ test with `add_executable` + `add_test` (plus `TIMEOUT` and `LABELS`) in `tests/unit/CMakeLists.txt` or the matching `tests/unit/*_tests.cmake`. `lume_acceptance_probe_targets` in the top-level `CMakeLists.txt` lists test targets that packaging resolves by exact path; renaming or removing one of them requires updating that list.

## Third-party code

Keep each third-party component's license text next to its code (`licenses/`, `*NOTICE*`, `*SOURCES*`) and list the component in `THIRD-PARTY.md`.
