# Schrammel OJD

A WCLAP port of [Schrammel OJD](https://github.com/JanosGit/Schrammel_OJD) by Janos Buttgereit (GPL-3.0, release 0.9.9). It is
not an official build.

Build: `scripts/build-port.sh ../schrammel-ojd` in `circuit-forge`. It needs the submodules `Ext/JBPluginBase` with its `Ext/json`
and `Ext/Resvg4JUCE` with its `Ext/resvg`, and Rust through rustup (`resvg/rust-toolchain.toml` has the version).

## What works

`check-port.sh` passes. Tried by script in the kit's test page, in Chromium, WebKit and Firefox:

- the three knobs and both switches, undo and redo
- saving presets, choosing them in the menu, the *** of a changed one, all of that after reopening the editor
- loading a state with the editor open, automation by the host, the pedal's back, resizing, and the size after reopening
- states, presets and switches while the host has stopped the audio, and an editor whose module answers late
- "Learn more" in the welcome text, which opens schrammel.io in a new tab. A native host's webview may ignore that

The welcome text appears only if the host gives the plugin a folder, which remembers that it was shown.

Presets saved in one instance are there in the others. Names lose the characters file systems don't take: `Echo, dark #2` becomes
`Echo dark 2` in the file, the menu and the state, and one of nothing else becomes `Preset`.

The editor was compared with pictures of the unchanged 0.9.9, drawn natively with its JUCE 9.0.7, and with
`Documentation/Images/OJD_Cubase.png`. All parts are there; the text is a little lighter.

The sound of the unchanged original with its JUCE 9.0.7 and of these sources with the kit's JUCE 8 is identical to the bit, in 32
settings, also automated and at other sample rates. `module.wasm` gives the same samples in 25 of 26 of them; in the last one the
original's first block was wrong, see below.

## What doesn't

- News and updates: the original asks schrammel.io for them. The request is left out.
- Without a folder from the host, saved presets last as long as the module is loaded. The current one is in the state.
- Undo steps are lost when the editor closes.
- The ports are stereo. The original also runs in mono.

As in the original:

- A flag in PluginBase (`lastBlockWasBypassed`) is never set at the start. If the memory held something else than zero, the first
  block fades in from the dry signal.
- Changing the drive or loading a preset marks the preset as changed, which allocates memory on the audio thread if the host
  automates it. Bypass is stored in presets, but changing it doesn't mark them.
- Loading a state with other values than the current ones also marks the current preset as changed, and its name stays.

Not tested: the page in a native host, long sessions.

## What was changed

In the original's sources only `OJDProcessor.cpp`: with `OJD_NO_NETWORK` it asks for no news, with `OJD_HEADLESS` it has no editor and
starts in stereo. `module.wasm` plays, `ui.wasm` holds a second processor that is only edited and shown. `sync.h` lists what they
exchange beside parameters.

`CMakeLists.txt` compiles a changed copy of PluginBase's preset manager: with legal names (`preset_name.h`), and for the module
without the calls into its menu. The original also loads the current preset again whenever its menu is filled, so opening the editor
undid a changed bypass. Here only choosing another preset loads one.

resvg, which draws most of the artwork, is the original's, built by `resvg/` without text and pictures inside of SVGs. Two of the SVGs
are drawn by JUCE. The original's JUCE 9 has a new SVG parser, so `assets/` has them written in a way that JUCE 8 draws alike.

## Licences in the source tree

- The README puts everything but the submodules and the Windows installer under GPL-3.0, the artwork included.
- PluginBase is MIT, Resvg4JUCE MPL-2.0, resvg Apache-2.0 or MIT. `licenses/rust` has those of the crates it needs and of what
  `ui.wasm` contains of Rust's standard library.
- Source Code Pro is under the OFL 1.1, the settings icon from grommet-icons under Apache 2.0.
