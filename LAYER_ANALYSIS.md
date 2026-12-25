# XR Layer & Metadata Research Notes

## Target environment
- Unity 6000.x, ARM64 IL2CPP, Quest/OpenXR with Vulkan.
- OpenXR loader discovers implicit API layers from
  `assets/openxr/1/api_layers/implicit.d/*.json`; `library_path` resolves against `lib/arm64-v8a/`.
- Layer artifact: `libwarrr_layer.so` + manifest `XR_APILAYER_WARRR`.

## Layer design

### Session and actions
- `xrCreateSession` captures the Vulkan binding (`XrGraphicsBindingVulkanKHR`), creates local/view
  reference spaces, and initializes the overlay renderer.
- Interaction bindings are merged into the app's existing suggested bindings for all supported touch
  profiles (`oculus/touch_controller`, `meta/touch_controller_plus`, `oculus/touch_controller_pro`),
  preserving every application binding.
- Our action set is appended to the app's attach and sync calls. Action spaces (`left_grip_pose`,
  `right_aim_pose`) are created only after attach succeeds.
- Pose inputs: left hand grip anchors the panel; right hand aim drives pointer ray/click.
- Configurable menu toggle buttons: left Y (default), left Menu, left X, right B. Any bound button
  reopens a closed panel; the selected button closes it.

### Rendering
- Atlas swapchain (3792×1280): control panel cell + one ESP/projection cell per eye.
- ImGui 1.93.2 Vulkan backend renders all cells into one render pass.
- `xrEndFrame` appends alpha-blended `XrCompositionLayerQuad` layers for the panel and per-eye
  overlays alongside the application's projection layer.
- Pointer intersection maps the right-hand aim ray into panel UV space; trigger press generates ImGui
  pointer events. Panel height auto-fits content and updates the world-space quad dimensions.

### IL2CPP metadata bridge
- Uses only exported `il2cpp_*` runtime APIs resolved at runtime:
  class/field lookup, field get/set, `runtime_invoke`, string creation.
- Classes are resolved from `Assembly-CSharp.dll` first, then other loaded images.
- Nested types are accessed by verified layout offsets when top-level name lookup would be ambiguous.
- Collections/arrays are traversed with version-checked layouts; all calls are exception-guarded.
- The bridge is one-way data + explicit action requests; UI state is a plain C++ struct shared between
  renderer and bridge.

## Build & patch tooling
- `warrr.py`: version check, optional upstream download, metadata dump, symbol resolution, layer
  build, APK packaging/signing, build-info publication, optional ADB install.
- `patch_targets.json`: symbolic `(class, method, argc, kind)` entries resolved against a fresh
  `dump.cs`. No hard-coded RVAs are required after a game update; missing symbols abort the build.
- `build_patch.py`: parses ELF64 `PT_LOAD` segments to map virtual addresses to file offsets,
  applies small instruction patches, repackages layer assets, zipaligns and signs v3.

## Tooling / reproducibility
- `warrr.py doctor` reports toolchain status (dotnet, NDK, build-tools, aapt, adb).
- `build_info.json` captures built version, patch count, APK hash and timestamp for the local
  dashboard and preview page.
- GitHub Actions runs the same pipeline on push/manual dispatch and uploads artifacts.
