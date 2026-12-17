# SuperTuxKart 1.5 VR (`stk-vr-1.5`)
https://youtu.be/rjF6mTFygJE
Client-side OpenXR VR port of **SuperTuxKart 1.5** supporting **Windows PCVR**, **Linux PCVR (WiVRn / Monado / SteamVR)**, and **standalone Meta Quest 2** (`arm64-v8a` APK).

Because `STK_VERSION` stays pinned to `1.5` and all VR changes are client-side and read-only against gameplay/physics/netcode, you can join standard **SuperTuxKart 1.5 online servers** alongside flat-screen players.

## Highlights

- **Cockpit View & Zero-Lag Chassis Tracking:** Rigid post-`updateGraphics` camera lock keeps the cockpit aligned 1:1 with drift hops and steep track slopes.
- **VR Steering Wheel & Tracked Arms:** Grab-anchored unwrapped wheel rotation prevents center drift when turning past lock angle (1-hand and 2-hand modes, release debounce, thumbstick deadzone separation, horn on the hub, and controller-tracked driver arms).
- **3D Automotive Kart Dashboard:** Curved cockpit instrument cluster featuring the original STK circular speedometer gauge (no numeric speed digits), Place, Lap, Nitro gauge, held item display with stack count, live minimap/radar, and docked in-game pause/VR Settings UI.
- **Rear-View Mirror Suite:** Center cockpit mirror plus left and right side-view wing mirrors with horizontal mirroring, isolated rendering, and configurable quality/update rate (`Off`, `Center Only`, `Center + Side`).
- **In-VR 3D Keyboard & Laser Pointer:** Built-in OpenXR keyboard auto-opens for chat, kart/track search, login, and password fields, paired with an aim-pose tapered laser beam and glowing reticle dot.
- **Motion Sickness / Comfort Options (all `Off` by default):** Comfort vignette, horizon lock, slope pitch stabilization, vertical drift/bump damping, rescue/hit comfort fade, extreme spinout yaw reduction, camera shake & boost-FOV reduction, and static peripheral reference frame.
- **Single-Layer GL Compositing Fallback:** Automatically falls back from secondary OpenXR swapchains to in-eye GL texture compositing when a runtime rejects extra swapchains (fixes black menus on WiVRn / Monado with NVIDIA Linux drivers). Can also be forced with `--vr-gl-layers`.
- **In-Game Audio & Stereo Lighting Fixes:** Opening VR Settings mid-race no longer starts main-menu music, and desktop stereo rendering guards OpenGL state, shadows, exposure, and post-processing buffers to prevent max-graphics dark/light pulsing.

## Screenshots

<p align="center">
  <img src="docs/screenshots/cockpit.png" alt="SuperTuxKart 1.5 VR cockpit view" width="100%">
</p>

| Main Menu & Laser Pointer | Rear-View Mirrors |
| :---: | :---: |
| ![Main menu in VR](docs/screenshots/main-menu.png) | ![Center and side rear-view mirrors](docs/screenshots/mirrors.png) |
| **In-VR 3D Keyboard** | **3D Dashboard & Steering Wheel** |
| ![In-VR 3D keyboard](docs/screenshots/keyboard.png) | ![3D dashboard and steering wheel](docs/screenshots/dashboard.png) |

## Downloads & Installation

Grab the latest archive for your platform from the [Releases](https://github.com/yofriendfromschool1/stk-vr-1.5/releases) page.

### Standalone Meta Quest 2 (APK)
1. Enable Developer Mode on your Quest 2 and connect it via USB.
2. Install with `adb`:
   ```bash
   adb install -r -g stk-vr-1.5-quest-arm64.apk
   ```
   *(If upgrading from a differently signed build and `adb` reports `INSTALL_FAILED_UPDATE_INCOMPATIBLE`, run `adb uninstall org.supertuxkart.stk` first, then run `adb install -g stk-vr-1.5-quest-arm64.apk`.)*
3. Launch **SuperTuxKart** from **App Library → Unknown Sources**.

### Windows PCVR (`x86_64`)
1. Extract `stk-vr-1.5-win-x64.zip` into your SuperTuxKart 1.5 installation (or provide STK 1.5 `data/` files beside it or in `../stk-assets`).
2. Start your active OpenXR runtime (Meta Quest Link / Air Link, Virtual Desktop VDXR, or SteamVR).
3. Run `play-vr.bat` (or `supertuxkart.exe --vr`).

### Linux PCVR (`x86_64`)
Built and tested on CachyOS (Arch-based) with **WiVRn v26.11** (NVIDIA RTX 5080, OpenXR).

1. Ensure runtime libraries are installed (Arch/CachyOS):
   ```bash
   sudo pacman -S --needed openxr sdl2 shaderc freetype2 harfbuzz \
     libjpeg-turbo libpng libvorbis openssl bluez-libs sqlite mcpp
   ```
2. Extract `stk-vr-1.5-linux-x64.tar.gz` and place official **SuperTuxKart 1.5 `data/`** files in `../stk-assets`, `./data`, or pass `--root=/path/to/stk-assets`.
3. Connect your headset through WiVRn (or ALVR + SteamVR), select the **WiVRn** audio sink in PipeWire (`wpctl status` / `wpctl set-default <ID>`), and run:
   ```bash
   ./play-vr-linux.sh
   ```
   *(Under Wayland, `play-vr-linux.sh` sets `SDL_VIDEODRIVER=x11` so OpenXR GLX bindings initialize cleanly. If your WiVRn manifest uses relative library paths, point `XR_RUNTIME_JSON` to a manifest using absolute `/usr/lib/wivrn/...` paths.)*

## VR Command-Line Flags

| Flag | Purpose |
|---|---|
| `--vr` | Launch in OpenXR VR mode. |
| `--vr-gl-layers` | Composite UI, keyboard, HUD, and pointer layers directly into eye swapchains using local GL FBOs instead of secondary OpenXR swapchains. |
| `--vr-gl-debug` | Enable synchronous OpenGL debug output (`GL_DEBUG_OUTPUT`) for graphics troubleshooting. |
| `--vr-sim` | Run local desktop VR simulation mode without a headset connected. |
| `--root=/path/to/stk-assets` | Override the SuperTuxKart 1.5 assets directory path. |

## Building from Source

Fetch the official **SuperTuxKart 1.5** `data/` assets into `../stk-assets` (sibling directory to the repo) before configuring.

### Linux (CMake + Ninja)
```bash
git clone -b vr-1.5 [https://github.com/yofriendfromschool1/stk-vr-1.5.git](https://github.com/yofriendfromschool1/stk-vr-1.5.git)
cd stk-vr-1.5
mkdir -p cmake_build_xr && cd cmake_build_xr
cmake .. -G Ninja -DUSE_OPENXR=ON -DBUILD_RECORDER=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build . -j$(nproc)
```

### Windows (CMake + OpenXR)
Configure with `-DUSE_OPENXR=ON` in `cmake_build_xr` against the standard SuperTuxKart Windows dependencies and OpenXR loader, then build the Release configuration and launch with `supertuxkart.exe --vr`.

### Android / Meta Quest 2 (`arm64-v8a`)
With the Android SDK/NDK configured (e.g., on Linux or WSL2 Ubuntu):
```bash
cd android
export COMPILE_ARCH=aarch64 PROJECT_VERSION=1.5 BUILD_TYPE=debug STK_MIN_ANDROID_SDK=24
bash ./make.sh
```
*(Set `BUILD_TYPE=release` when signing with your own release keystore.)*

## Troubleshooting

- **Black menus on WiVRn / Monado (in-race works):** Add `--vr-gl-layers` to force single-layer GL compositing and check `nvidia-smi` to confirm VRAM is healthy.
- **No audio in Quest 2 on Linux:** Run `wpctl status`, find the `WiVRn` sink number under **Audio → Sinks**, and run `wpctl set-default <ID>`.
- **`Not all assets found` error:** Verify the extracted STK 1.5 `data/` subfolders (`karts`, `tracks`, `textures`, `models`, `library`, `music`, `sfx`) exist in `../stk-assets`, `./data`, or pass `--root=/path/to/stk-assets`.
- **WiVRn stays on "Waiting for an application on the server":** Run `./supertuxkart --vr` natively from your terminal—native OpenXR apps connect directly without `xrizer`—and pass `SDL_VIDEODRIVER=x11` on Wayland sessions.

## Online Compatibility & License

- **Version Pin:** `1.5` (no gameplay, physics, hitbox, or netcode modifications).
- **Source & License:** Licensed under the **GNU General Public License v3.0 or later (GPL-3.0-or-later)**—see `COPYING`. SuperTuxKart is created by the SuperTuxKart contributors; this fork adds client-side OpenXR VR support.
