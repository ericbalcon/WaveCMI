# WaveCMI — rules for working on this repository

WaveCMI is Eric Tripper's recreation of an early-1980s computer musical
instrument (Series I/II character). The HTML in `ui/index.html` is both a standalone browser
instrument and the plugin UI. The plugin's sound comes from the native engine (`Source/Engine.h`),
never from Web Audio (Web Audio in a WebView bypasses the DAW track and bounces).

## Architecture
- `Source/Engine.h`: native DSP, a line-by-line port of the AudioWorklet engine in the HTML. Keep
  both engines identical when changing DSP (same formulas, same parameter ranges).
- `Source/Params.h`: every sound parameter is an APVTS parameter (automatable). Structural values
  (root, key range, channels, sample rate, loop points) live in the plugin state.
- `Source/PluginEditor.cpp`: JUCE WebBrowserComponent bridge. UI -> native events: hello, uiState,
  param, rp, pcm, note, panic, seq, transport, patch, preset*, exportFile, importFile, loadAudio,
  recArm, recStop, uiScale, uiError, libScan, libLoad, libImport, libOpen. Native -> UI: restore, params, st,
  presetList, presetData, importData, audioData (lib flag for library loads), recData, libList.
- The UI sends nothing until it has received `restore` (answer to `hello`), so a project's state is
  never overwritten by UI defaults. getStateInformation saves params, structural values, each
  register's PCM, the sequencer events and the UI JSON, so a project plays without opening the editor.
- `resources/`: factory register audio, so a fresh instance plays before the editor is opened.
- Presets: `Documents/TripperMusic/WaveCMI/Presets/<name>.cmi` (JSON). Sample library: `Documents/TripperMusic/WaveCMI/Library/<category>/*.wav`
  (Page 2 > LIBRARY; [ IMPORT FOLDER ] copies a folder in). Never commit third-party samples to this public repo.
  A built-in library is also read from `/Library/Application Support/Eric Tripper/WaveCMI/Library` (Windows:
  ProgramData). The private repo ericbalcon/wavecmi2 is the same code plus `library/` (installed by the pkg)
  and a manual-only workflow trigger; keep both repos' code identical. UI errors are appended to
  `Documents/TripperMusic/WaveCMI/ui-errors.txt`.

## macOS / AU checklist (Eric's Mac: Intel, macOS Catalina 10.15.7)
- `CMAKE_OSX_DEPLOYMENT_TARGET=10.13` (never 11), universal `arm64;x86_64`; CI checks `lipo` and the
  x86_64 `minos`.
- HTML must run in old Safari WebKit: no `color-mix()`, `:has()`, CSS nesting, `@container`,
  `Array.prototype.at`, `structuredClone`, `?.`/`??`, no flex `gap`, no `alert/confirm/prompt`.
  The page script is wrapped in `(function(){ ... })();` — never a bare `{ }` block.
- Keep the HTML pure ASCII (non-ASCII characters were shown as mojibake by the Linux WebView).
- Vendor name shown in DAWs: "Eric Tripper" (never TripperMusic). AU: `aumu`, PLUGIN_CODE `Wcmi`,
  MANUFACTURER `Trpm` — never change them after release.
- Editor is 16:9: 1600x900 base (scales 100/85/70 %); the UI rig is 1560 wide and fits 1600x900.
- Installer: `.pkg` only. postinstall kills AudioComponentRegistrar and removes old copies of
  WaveCMI only. **Never delete the Audio Unit caches** (AudioUnitCache, com.apple.audiounits.cache,
  com.apple.audio.InfoHelper.plist) anywhere. Bump `VERSION` in CMakeLists.txt at every release instead.
- CI must pass: universal + min OS, codesign, pkg install, auval native + Rosetta, pluginval
  strictness 5 (VST3 + AU, Windows VST3), EngineTest, HostTest. No Linux build or CI job (Eric's request).

## Tests
- `EngineTest`: every parameter must make an audible difference; sequencer timing; extremes finite.
- `HostTest` (`-DWAVECMI_HOST_TEST=ON`): loads the VST3 like a DAW: sound without editor, every
  automatable parameter audible, state round-trip.
- Before changing the UI, test it in a browser and with a mocked `window.__JUCE__`.

## Releases
Bump VERSION, push, then on GitHub: Releases > Draft a new release > tag `vX.Y.Z` > Publish.
The workflow attaches WaveCMI-macOS.zip (pkg) and WaveCMI-Windows.zip.

## Licensing
JUCE 8 closed-source commercial use needs the matching JUCE licence, otherwise AGPLv3. A public
repository exposes the source of a paid plugin.
