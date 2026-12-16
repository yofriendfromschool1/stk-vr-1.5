# SuperTuxKart 1.5 VR port: build and test guide

This branch (`vr-1.5`) is the official SuperTuxKart **1.5** release plus an optional
OpenXR module (`src/vr/`). Gameplay, physics, items and networking are untouched, so
it stays compatible with standard 1.5 servers. Everything VR does is client side and
visual; VR input reaches the game through a virtual gamepad.

* `STK_VERSION` is pinned to `1.5` (`CMakeLists.txt`, `android/make.sh`). The `1.5`
  dependency bundle must be used (the `preview` bundle has a different astcenc API).
* libcurl, mbedTLS/OpenSSL, ENet and the Android `INTERNET` / `ACCESS_NETWORK_STATE`
  permissions are unchanged and enabled.
* With `-DUSE_OPENXR=OFF` (the default) `src/vr` is not compiled and the build is the
  vanilla game.

## 1. Build

### PCVR, Windows (Visual Studio 2022/2026 + Ninja)

```bat
git clone https://github.com/yofriendfromschool1/stk-vr-1.5.git stk-code
cd stk-code && git checkout vr-1.5
:: sibling checkout of the assets: ..\stk-assets   (or pass -DCHECK_ASSETS=off)
:: Windows dependencies for 1.5 (NOT "preview"):
::   https://github.com/supertuxkart/dependencies/releases/tag/1.5  (dependencies-win-x86_64.zip)
::   unzip into stk-code\ so that stk-code\dependencies-win-x86_64 exists
call "C:\Program Files\Microsoft Visual Studio\<ver>\Community\VC\Auxiliary\Build\vcvars64.bat"
mkdir cmake_build && cd cmake_build
cmake .. -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCHECK_ASSETS=off ^
      -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DUSE_OPENXR=ON
cmake --build . -j
```

Notes from the reference machine: if CMake's `try_compile` checks fail on your toolchain
(here: `LNK1104 kernel32.lib` inside try_compile) pre-seed
`-DNO_LIBATOMIC_NEEDED=ON -DASTCENC_DLL=ON`. The OpenXR SDK (Khronos, 1.1.49) is fetched
by CMake (`cmake/OpenXR.cmake`) or taken from an installed OpenXR package.

Run: `bin\supertuxkart.exe --vr` (starts OpenXR, falls back to the flat screen when no
runtime/headset is available). `--no-vr` never starts OpenXR. Without `--vr` the desktop
build runs flat unless `vr_enabled` is set in the config.

### PCVR, Linux

```bash
sudo apt install build-essential cmake libsdl2-dev libcurl4-openssl-dev libfreetype-dev \
     libharfbuzz-dev libopenal-dev libvorbis-dev libjpeg-dev libpng-dev libmbedtls-dev \
     libsqlite3-dev libx11-dev libgl-dev pkg-config
git clone https://github.com/yofriendfromschool1/stk-vr-1.5.git stk-code && cd stk-code
git checkout vr-1.5        # assets: ../stk-assets (svn/git) or -DCHECK_ASSETS=off
mkdir cmake_build && cd cmake_build
cmake .. -DCMAKE_BUILD_TYPE=RelWithDebInfo -DUSE_OPENXR=ON && make -j$(nproc)
SDL_VIDEODRIVER=x11 ./bin/supertuxkart --vr      # X11/GLX binding (Wayland not supported yet)
```

### Standalone Android: Meta Quest 2/3/3S and PICO 4 / 4 Ultra

One `arm64-v8a` APK covers both. It uses OpenGL ES 3 and the Khronos OpenXR loader from
the official AAR (`org.khronos.openxr:openxr_loader_for_android:1.1.49`, consumed through
Gradle `prefab`).

Prerequisites: Android SDK (platform 35, build-tools), NDK `28.1.13356709`, Java 17+,
`SDK_PATH` / `NDK_PATH` set, `stk-assets` next to the checkout, ImageMagick, the 1.5
dependency sources (`dependencies-android-src.tar.xz` from the 1.5 release of
`supertuxkart/dependencies`).

```bash
cd stk-code/android
tar xf ../../dependencies-android-src.tar.xz   # see android/README.ANDROID
./make_deps.sh                                  # builds the native deps (arm64-v8a)
./generate_assets.sh                            # packs ../stk-assets (supertuxkart.1.5)
export PROJECT_VERSION=1.5 PROJECT_CODE=1
./make.sh -a arm64-v8a                          # debug APK; see make.sh for release signing
adb install -r  <apk>       # Quest: enable developer mode; PICO: developer mode + adb
```

Never commit keystores (`*.jks`, `*.keystore`): they are git-ignored.

## 2. VR controls

| Action | Wheel mode | Joystick mode |
|---|---|---|
| Steer | grab the wheel with grip, turn it (1 or 2 hands) | left stick |
| Accelerate / brake | right / left trigger | right / left trigger |
| Fire / Nitro | A / B | A / B |
| Skid (drift) / Rescue | X / Y | X (or a grip) / Y |
| Look back (flips the view) | right stick click | right stick click |
| Pause | left menu | left menu |
| Recenter | hold left stick click | same |
| Menus | laser pointer + trigger, or stick + A / B | same |

Options -> **VR Settings** (also persisted in the user config, `<VR>` group): steering
mode (hot swappable), wheel sensitivity / deadzone / full-lock angle, haptics, cockpit
motion (Off = horizon locked, Low, Medium, Full), look-back fire angle, seat height,
recenter binding, rear-view mirror (on/off, quality Low 256x80 / Medium 384x120 /
High 512x160, half or full rate, height, tilt), race HUD (3D Dashboard / Floating
stereo / Off, scale, height, distance, opacity).

## 3. Testing against a standard 1.5 server (side by side)

1. Run a vanilla 1.5 server, e.g.
   `supertuxkart --lan-server=vrtest --server-config=server.xml --network-console`
   (or join any public 1.5 server).
2. Start two clients: (a) this build with `--vr` and a headset, (b) an unmodified 1.5
   flat client. Both must use the same `1.5` version string.
3. Check:
   * **Login and lobby**: sign in / create an online account from the VR menu quad, join
     the server's lobby, chat, start the race. The flat client sees the VR player as a
     normal kart (no desync, no extra packets).
   * **Physical look-back firing**: pick up an item, turn your head past the configured
     angle (default 115 degrees), press A: the item goes out of the back of the kart on
     both clients. The HUD shows a small *REAR FIRE* badge while armed. The rendered view
     follows your head and is NOT flipped. Releasing the head turn disarms it.
     The dedicated look-back button does flip the view.
   * **3D cockpit HUD**: minimap with opponents, item and count, lap, position, timer,
     speed, nitro, drift charge, Ready/Set/Go and wrong-way messages appear on the dashboard
     panel; the edge-pinned flat HUD is not drawn to the headset in races. Pause,
     results, lobby and chat appear on the floating GUI quad.
   * **Rear-view mirror**: shows the road behind with correct left/right; with the mirror
     off there is no extra render pass (check GPU time); glancing at it never sets
     look-back or changes the firing direction.
   * **Karts**: try a rigged kart (Tux: head hidden, flippers follow the controllers) and a
     characterless add-on kart (e.g. *The Black Hole*: forearms and hands are drawn,
     eyes sit at a normal driver height, HUD and mirror placed from the kart size).
   * **Controls and comfort**: virtual wheel (grab ticks, detents, lock resistance),
     joystick steering, haptics for drift / off-road / boosts / collisions, and the
     cockpit motion setting (Off should give a stable horizon).
4. Flat-screen sanity: run the same binary without `--vr` (or with `--no-vr`) and play
   normally; run `--vr` with the headset disconnected: it logs
   `OpenXR is not available, running on the flat screen` and starts the game.

## 4. Tuning constants for live headset adjustment

All distances in metres, in kart space (right, up, forward) relative to the eye anchor
unless noted. They are `Tuning::` constants (rebuild) except the config values.

| Constant (file) | Default | Meaning |
|---|---|---|
| `EYE_HEIGHT_FRAC`, `EYE_Z_FRAC`, `EYE_MIN_HEIGHT` (`vr_camera.hpp`) | 0.80, -0.10, 0.62 | driver eye anchor from the kart bounding box (rigged karts use the real head bone instead); config `vr_seat_height` adds an offset |
| `BUMP_OMEGA`, `BUMP_ZETA`, `BUMP_MAX_Y` | 16, 0.45, 0.045 | bump spring frequency, damping, max vertical travel |
| `PITCH_PER_ACCEL`, `ROLL_PER_ACCEL`, `MAX_TILT_DEG` | 0.30, 0.22, 4.5 | cabin tilt per m/s^2 and cap (degrees) |
| `EYE_NEAR_PLANE` | 0.06 | eye camera near plane |
| `LOOKBACK_HYST` | 8 | degrees of hysteresis; config `vr_lookback_yaw` (115) is the arm angle |
| `WHEEL_RADIUS`, `WHEEL_GRAB_RADIUS` (`vr_wheel.hpp`) | 0.15, 0.11 | wheel ring size and grab distance |
| `WHEEL_DOWN`, `WHEEL_FWD` | 0.30, 0.42 | default wheel position for karts without a wheel bone |
| `GRAB_ON`, `GRAB_OFF`, `WHEEL_RETURN_SPEED`, `WHEEL_TICK_DEG` | 0.65, 0.35, 360, 30 | grip thresholds, self-centring (deg/s), detent spacing |
| `HAPTIC_GAIN` | 1.0 | global haptic gain (config `vr_haptics` scales it) |
| `MIRROR_UP`, `MIRROR_FWD`, `MIRROR_WIDTH`, `MIRROR_HFOV_DEG`, `MIRROR_PITCH_DEG` (`vr_mirror.hpp`) | 0.24, 0.55, 0.36, 130, 6 | mirror position/size and rear camera; config `vr_mirror_height` / `vr_mirror_tilt` |
| `HUD_DOWN`, `HUD_FWD`, `HUD_WIDTH`, `HUD_CURVE_RADIUS` (`vr_hud.hpp`) | 0.34, 0.72, 0.58, 1.0 | dashboard panel; config `vr_hud_scale/height/distance/opacity` |
| `HUD_FLOAT_WIDTH`, `HUD_FLOAT_DIST` | 1.5, 1.4 | floating stereo HUD |
| `ARM_EXTEND_DIST`, `LEAN_MAX` (`vr_avatar.cpp`) | 0.30, 0.04 | arm IK reach mapping and shoulder lean |

## 5. Developer headset simulation (no hardware)

`supertuxkart --vr-sim -N --track=lighthouse --kart=tux` runs the whole stereo pipeline
with a fake headset and shows both eyes side by side in the window. Environment:
`STK_VR_SIM_YAW=<deg>` (head yaw), `STK_VR_SIM_THIRD="side,height,back"` (view the cockpit
from outside), `STK_VR_SIM_DRIVE=1` / `STK_VR_SIM_FIRE=1` (scripted input through the
virtual gamepad), `STK_VR_SIM_SHOT=<n>` + `STK_VR_SIM_SHOT_PATH=<file.tga>` (screenshot
after n stereo frames), `STK_VR_DEBUG_INPUT=1` (log what the game's `KartControl` sees),
`STK_VR_DUMP_BONES=1`, `STK_VR_NO_IK=1`, `STK_VR_SHOW_HEAD=1`.

## 6. What was and was not verified

Verified on a Windows PC without a headset: desktop builds with `USE_OPENXR=ON` and `OFF`
compile and link; flat fallback (`--vr` with no headset, default, `--no-vr`); the full stereo
pipeline, mirror, HUD, avatar (rigged and characterless karts), wheel, and the input path to
`KartControl` (accelerate, steer, fire, look-back asserted only past the head-yaw angle) in
`--vr-sim`; the VR sources compile under GCC (C++11) and, for the Android code paths, with
the NDK clang (see `PROGRESS.md`).

Not verified (needs hardware): real OpenXR sessions, controller bindings, haptics, hand
tracking, wheel feel, performance on Quest/PICO, the Linux GLX binding at runtime, and a
full Android APK build (SDK/dependency build not run here).
