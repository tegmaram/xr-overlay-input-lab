# XR Input Overlay Lab

Research toolkit for studying **OpenXR implicit API layers**, **Vulkan/ImGui quad composition**, and
**Unity IL2CPP metadata introspection** on standalone Quest / Unity 6 builds.

This repository contains only source code and build tooling. It does **not** distribute any game APK,
game assets, or signing keys. To build an overlay for a Unity title you must supply your own legally
obtained APK.

> Research and interoperability experiment. Use only with content you are authorized to test.
> Not affiliated with or endorsed by any game developer or platform.

## What is in this repo

| Path | Purpose |
|---|---|
| `warrr.py` | One-command fetch → metadata dump → symbol resolution → build → sign → report pipeline |
| `setup.sh` | Wrapper around `warrr.py update` (with optional local launcher) |
| `build_patch.py` | ELF PT_LOAD-aware static patcher + OpenXR layer packager + zipalign/apksigner flow |
| `patch_targets.json` | Symbolic names resolved from a fresh `dump.cs` (no hard-coded RVAs required) |
| `layer/` | C++ OpenXR API layer, Vulkan ImGui quad compositor, IL2CPP reflection bridge |
| `launcher/` | Local status/version web dashboard (`127.0.0.1:8090`) |
| `docs/` | Static interactive preview website of the current mod menu (also GitHub Pages root) |
| `tools/il2cppdumper/` | Vendored IL2CPP metadata dumper (research / metadata inspection) |
| `.github/workflows/build.yml` | CI build + tagged release artifacts |

## Quick start (single-file installer)

Send or download **`install.sh`** (one file). It fetches the latest repo fresh into
`./xr-overlay-input-lab/`, then runs the full pipeline:

```bash
chmod +x install.sh
./install.sh                # fetch fresh repo -> grab latest game APK into war/ -> dump -> resolve patches -> build -> sign -> install if Quest connected
./install.sh --serve        # same + dashboard on http://127.0.0.1:8090/
./install.sh --no-install   # build only
./install.sh --dir /path/to/folder
```

Requires Linux (or WSL) with Python 3.10+ and `tar`; everything else (JDK, .NET, Android
build-tools, NDK, game APK) is downloaded automatically into `.tools/` and `war/`.

## Manual quick start

Requirements: Python 3.10+ on Linux and internet access. Everything else — JDK 21, Android
build-tools 34, Android NDK r27c, .NET 8 runtime and the upstream APK — is auto-detected or
downloaded once into `./.tools/` and `./war/`. No manual setup is required. `adb` is optional
(only used to install on a connected Quest).

```bash
cd mod
./latest.sh                # creates ./war, grabs latest upstream APK FRESH, checks if supported
./setup.sh                 # fetch/skip download, dump metadata, resolve symbols, build, sign, update site
./setup.sh --serve         # same + local dashboard at http://127.0.0.1:8090/
./setup.sh --check         # only compare upstream version with supported version
./setup.sh --no-install    # build only (do not call adb)
python3 warrr.py install   # adb install -r latest built APK
python3 warrr.py build     # rebuild locally from existing dump / source APK
```

`./setup.sh` performs the following:

1. Reads the upstream release page and extracts the current download filename/version/date.
2. Always grabs the latest upstream APK fresh into `./war/` (unless `--reuse`), then wipes stale work files.
3. Extracts `libil2cpp.so` and `global-metadata.dat` into `war/meta/` and runs the vendored metadata dumper (`war/meta/dump/dump.cs`).
4. Resolves patch symbols from `patch_targets.json` against the fresh dump (`resolved_patches.json`);
   any missing symbol aborts the build.
5. Rebuilds the arm64 OpenXR layer with the NDK.
6. Applies the configured instruction patches using ELF program-header mapping, packages the layer
   manifest + shared object, zipaligns and signs with APK Signature Scheme v3.
7. Writes `war/THE_WARRR_<ver>_stealth.apk`, `build_info.json` (also mirrored to `war/`) and updates the
   local dashboard/preview `/build_info.json`.
8. Installs over ADB when invoked via `setup.sh` and a device is connected.

## Architecture notes

### OpenXR implicit API layer
- Layer manifest: `layer/layer.json`, installed under
  `assets/openxr/1/api_layers/implicit.d/` inside the APK; no root or system-wide install needed.
- Hooks: session creation, interaction-profile binding merge for Oculus/Meta touch profiles,
  action-set attach/sync, frame begin/end, action state getters.
- Action spaces are created **after** `xrAttachSessionActionSets`; bindings are merged into
  `oculus/touch_controller`, `meta/touch_controller_plus`, and `oculus/touch_controller_pro`.
- Layer poses: left hand grip for panel anchoring, right hand aim for pointer/ray input.

### Vulkan + Dear ImGui compositor
- Additional XR swapchain atlas: 720×1280 control panel cell + per-eye projection overlay cells.
- `ImGui_ImplVulkan` renders into the atlas; `xrEndFrame` appends `XrCompositionLayerQuad` layers
  for both eyes and the hand-anchored panel.
- Control panel auto-fits content height and resizes the world-space quad to match.

### IL2CPP bridge
- Data-only reflection (`il2cpp_class_from_name`, `il2cpp_class_get_field_from_name`,
  `il2cpp_field_get/set_value`, `il2cpp_runtime_invoke`); no game code is linked into the layer.
- Field offsets are resolved from metadata where possible; nested-type layout is documented in code.
- Every UI action is routed through a small request/state bridge and reports a last-action status line.

## CI / releases

`.github/workflows/build.yml` installs Java 21, .NET 8, Android build-tools 34 and NDK r27c, runs
`warrr.py update`, uploads the built APK + metadata as artifacts, and publishes a release on `v*` tags.
APKs, keystores, metadata dumps and downloaded originals are excluded via `.gitignore`.

## Safety / scope

This project is intended for local interoperability research, UI/UX prototyping for XR overlays, and
learning about OpenXR layers. Do not use it to disrupt other users or services. No warranty; use at your
own risk.
