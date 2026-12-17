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

### Single layer mode (runtimes that refuse the panel swapchains)

Menus, floating HUD, keyboard and pointers are normally OpenXR quad / overlay layers. If
the runtime fails to create any of those swapchains (seen with WiVRn 26.11 on NVIDIA:
`XR_ERROR_RUNTIME_FAILURE`, `VK_ERROR_OUT_OF_DEVICE_MEMORY` in `wivrn-server`), the game
logs it once, stops asking, and draws all of them into the two eye images itself. All
panels switch together, because a native quad layer would cover anything drawn into the
eyes. `--vr-gl-layers` selects this mode from the start on any runtime. Text can be a
little softer than with quad layers, as it is resampled into the eye images. The eye
swapchains themselves are still required.

### Standalone Android: Meta Quest 2/3/3S and PICO 4 / 4 Ultra

One `arm64-v8a` APK covers both. It uses OpenGL ES 3 and the Khronos OpenXR loader from
the official AAR (`org.khronos.openxr:openxr_loader_for_android:1.1.49`, consumed through
Gradle `prefab`).

Prerequisites: Android SDK (platform 35, build-tools), NDK `28.1.13356709`, Java 17+,
ImageMagick, `stk-assets` next to the checkout, and the 1.5 dependency sources
(`dependencies-android-src.tar.xz` from the 1.5 release of `supertuxkart/dependencies`).
Linux or WSL. `minSdkVersion` is 24 (required by the OpenXR loader).

```bash
cd stk-code                                     # fresh clone, branch vr-1.5
tar xf ../dependencies-android-src.tar.xz       # see android/README.ANDROID
cd android
export SDK_PATH=$HOME/Android/Sdk
export NDK_PATH=$SDK_PATH/ndk                    # make.sh appends the version
./generate_assets.sh                            # packs ../../stk-assets
COMPILE_ARCH=aarch64 ./make_deps.sh             # builds the native dependencies
COMPILE_ARCH=aarch64 PROJECT_VERSION=1.5 ./make.sh
adb install -r build/outputs/apk/debug/android-debug.apk   # developer mode + adb
```

Never commit keystores (`*.jks`, `*.keystore`): they are git-ignored.

## 2. VR controls

| Action | Wheel mode | Joystick mode |
|---|---|---|
| Steer | grab the rim with grip, turn it (1 or 2 hands); the stick does not steer | left stick (15 % radial dead zone); the wheel is not grabbed |
| Horn | put a hand on the middle of the wheel (no grip needed) | same |
| Accelerate / brake | right / left trigger | right / left trigger |
| Fire / Nitro | A / B | A / B |
| Skid (drift) / Rescue | X / Y | X (or a grip) / Y |
| Look back (flips the view) | right stick click | right stick click |
| Pause | left menu | left menu |
| Recenter | hold left stick click | same |
| Menus | laser pointer (either hand) + trigger, or stick + A / B | same |
| Typing | click a text field: the VR keyboard opens; trigger on a key (either hand) | same |

Options -> **VR** tab (also a button on the Interface tab; reachable from the pause
menu). Stored in the user config, `<VR>` group:

* world scale 0.50x to 2.00x (above 1 the world looks bigger)
* steering mode, wheel sensitivity / deadzone / full-lock angle (default 125 degrees)
* haptics, look-back fire angle, seat height, recenter binding
* rear-view mirrors: **Center + side** (default) / Center only / Off; quality Low, Medium
  (default) or High (centre 256x128, 512x256, 768x384; sides 192x128, 320x192, 480x288);
  update rate Every frame (PC default) / Half rate / Alternating (standalone default:
  centre every frame, one side per frame); height and tilt
* race HUD: **3D dashboard** (default) / floating stereo / off, scale, height, distance,
  opacity
* **Comfort** column, every entry **Off** by default. All of them change only what the
  local eyes see:
  * vignette (Low / Medium / High): darkens the edges with speed, turning, drifting,
    bumps and air time
  * horizon lock (Half / Full): removes that share of the kart's roll from the view
    (at most 60 degrees; not on walls or in loops)
  * slope leveling (50 / 100 %): the same for uphill and downhill tilt (at most 25 degrees)
  * bump damping (Low / Medium / High): smooths bumps and the drift hop; ramps are
    followed without lag
  * crash blink: a short dark blink across rescues, explosions, teleports and sudden
    reversals of direction
  * calm spinouts: while the kart spins, the view turns at most 60 degrees a second
    and the edges darken
  * no boost blur: no motion blur in the eyes during boosts, and no cabin jolt
  * horizon marks: two faint level ticks to the sides and a small mark low in the middle
  * cabin jolt (Low / Medium / Full): the opposite of comfort, extra shake on impacts
* wind sound 0 to 100 % (default 60 %, also scaled by STK's SFX volume)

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
   * **3D dashboard**: a cowl and binnacle behind the steering wheel holds STK's
     speedometer dial (no speed figures), place, lap and nitro; the centre console on
     its right shows the held item with its count and the track map with the race
     time. Countdown, wrong-way and race messages appear head up above it. The kart
     list of the flat HUD is not part of the dashboard. For each kart the dashboard is
     raised or pulled closer until the bodywork leaves the gauges visible. The driver's
     own arms can still pass in front: most on Pidgin and Beastie, whose arms are very
     large (HUD height raises the dashboard). Puffy's body blocks much of the view.
   * **Menus in a race** (pause, options, VR settings, results) sit on a screen in the
     dashboard. Outside a race they float in front of you. Opening VR Settings from the
     pause menu must not start the main menu music.
   * **Rear-view mirrors**: one above the sightline, one on each front shoulder. A kart
     passing on your left shows on the left. Your hands and the dashboard can hide them.
     Off: no extra render pass. Glancing at them never sets look-back. Mirrors are drawn
     without sun shadows, so they look brighter than the road in deep shade.
   * **Max graphics on PC** (dynamic lights, shadows 2048, PCSS, SSAO, glow, bloom,
     light shafts, SSR): no whole-view flicker on Black Forest, Volcano Island or Mines,
     and both eyes equally bright.
   * **Driver**: on every stock kart the character's own arms (wings, fins) follow your
     hands and no extra arms appear; finger rigs curl with grip/trigger. A characterless
     add-on kart (e.g. *The Black Hole*) shows gloves and sleeves.
   * **Wheel and horn**: clockwise turns right, counter-clockwise left, on hills and in
     corners too; touching the hub honks once (with a haptic pulse) and only you hear it.
     Turn far past the lock during a drift, bring your hands back: the wheel reads
     centre again. Drift with your hands straight: the kart's own wheel stays straight
     (other players still see STK's usual animation).
   * **Where centre is**: it is where your hands are when you take hold, so grab with the
     hands level. The dead zone (3 degrees by default) still applies around it.
   * **Keyboard**: chat, kart and track search, player name, login (passwords show as
     `*`). Enter and Close hide it; clicking the field again reopens it. While it is
     open, only clicks (not hovering) affect the menu behind it.
   * **Pointer**: a beam and dot in every menu and on the keyboard, none while driving.
   * **Camera**: up steep slopes at speed and through drift hops the view stays put in
     the kart, with no clipping into the bodywork or the road.
   * **Audio**: wind rises gently with speed and stops in the pause menu; with a
     bubblegum shield all sounds are muffled until it pops.
   * **Comfort**: everything is off until you enable it.
4. Flat-screen sanity: run the same binary without `--vr` (or with `--no-vr`) and play
   normally; run `--vr` with the headset disconnected: it logs
   `OpenXR is not available, running on the flat screen` and starts the game.

## 4. Tuning constants for live headset adjustment

All distances in metres, in kart space (right, up, forward) relative to the eye anchor
unless noted. They are `Tuning::` constants (rebuild) except the config values.

| Constant (file) | Default | Meaning |
|---|---|---|
| `EYE_HEIGHT_FRAC`, `EYE_Z_FRAC`, `EYE_MIN_HEIGHT` (`vr_camera.hpp`) | 0.80, -0.10, 0.62 | driver eye anchor from the kart bounding box (rigged karts use the real head bone instead); config `vr_seat_height` adds an offset |
| `BUMP_OMEGA`, `BUMP_ZETA`, `BUMP_MAX_Y` | 16, 0.45, 0.045 | optional jolt spring (config `vr_bumps`, off by default) |
| `EYE_NEAR_PLANE` | 0.06 | eye camera near plane |
| `LOOKBACK_HYST` | 8 | degrees of hysteresis; config `vr_lookback_yaw` (115) is the arm angle |
| `WHEEL_RADIUS`, `WHEEL_GRAB_RADIUS` (`vr_wheel.hpp`) | 0.15, 0.11 | wheel size for karts without their own (else the model's wheel is measured) and grab distance |
| `WHEEL_DOWN`, `WHEEL_FWD` | 0.30, 0.42 | wheel position for karts without a wheel bone |
| `HORN_RADIUS`, `HORN_DEPTH`, `HORN_COOLDOWN` | 0.09, 0.08, 0.4 s | horn pad volume and debounce |
| `GRAB_ON`, `GRAB_OFF`, `RELEASE_DELAY` | 0.72, 0.42, 0.08 s | grip thresholds and release debounce |
| `WHEEL_MIN_RADIUS`, `WHEEL_RETURN_SPEED`, `WHEEL_TICK_DEG` | 0.04, 90, 30 | dead hub, self-centring (deg/s, plus a proportional pull), detent spacing |
| `HAPTIC_GAIN` | 1.0 | global haptic gain (config `vr_haptics` scales it) |
| `MIRROR_UP`, `MIRROR_FWD`, `MIRROR_WIDTH`, `MIRROR_HEIGHT` (`vr_mirror.hpp`) | 0.215, 0.55, 0.30, 0.15 | centre mirror position and size |
| `WING_DOWN`, `WING_FWD`, `WING_OUT_MIN/MAX`, `WING_WIDTH/HEIGHT` | 0.07, 0.52, 0.38/0.52, 0.17/0.105 | side mirrors; how far out follows the kart's width |
| `MIRROR_HFOV_DEG`, `WING_HFOV_DEG`, `WING_YAW_DEG`, `MIRROR_PITCH_DEG` | 75, 50, 18, 4 | rear cameras (degrees) |
| `DASH_DOWN`, `DASH_FWD`, `CLUSTER_HALF_W/H` (`vr_dash.hpp`) | 0.195, 0.52, 0.130/0.065 | instrument cluster; it moves further out if the kart's wheel is in the way |
| `CONSOLE_RIGHT`, `CONSOLE_DOWN`, `SCREEN_HALF_W/H` | 0.255, 0.010, 0.051/0.0595 | item and map screens |
| `DOCK_DOWN`, `DOCK_FWD`, `DOCK_WIDTH` | 0.09, 0.80, 0.80 | menu screen during a race |
| `HUD_DOWN`, `HUD_FWD`, `HUD_WIDTH` (`vr_hud.hpp`) | 0.01, 0.90, 0.66 | head up messages; crop rectangles are in `VRHud::compose` |
| `HUD_FLOAT_WIDTH`, `HUD_FLOAT_DIST` | 1.5, 1.4 | floating stereo HUD |
| `MIN_REACH`, `MAX_WRIST`, `LEAN_MAX` (`vr_avatar.cpp`) | 0.70, 1.0 rad, 0.04 | least arm extension, wrist turn limit, shoulder lean |
| `WIND_MAX_GAIN`, `SHIELD_GAIN`, `SHIELD_GAINHF` (`vr_audio.cpp`) | 0.16, 0.85, 0.25 | wind loudness and the in-bubble low-pass |

## 5. Developer headset simulation (no hardware)

`supertuxkart --vr-sim -R --track=lighthouse --kart=tux` runs the whole stereo pipeline
with a fake headset and shows both eyes side by side in the window.

| Variable | Effect |
|---|---|
| `STK_VR_SIM_WHEEL=<deg>` | hands grab the wheel, then turn it that far clockwise |
| `STK_VR_SIM_WHEEL_BACK=<s>`, `STK_VR_SIM_DRIFT=1` | bring the hands back to straight; hop/drift every 3 s |
| `STK_VR_SIM_DOCK=1`, `STK_VR_DEBUG_CAMERA=1` | keep the eye views up with the docked menu; log eye anchor error and chassis pitch |
| `STK_VR_SIM_HORN=1` | right hand taps the horn pad every 2 s |
| `STK_VR_WHEEL_TEST=1`, `STK_VR_COMFORT_TEST=1` | run the steering wheel / comfort self-tests at startup (lines tagged `VRWheelTest`, `VRComfortTest`) |
| `STK_VR_SIM_COMPOSE=1` | show menu panel, keyboard and pointer as the headset layers them |
| `STK_VR_SIM_AIM="u,v"`, `STK_VR_SIM_TYPE="text"` | point at the menu panel (0..1 from the lower left); type on the VR keyboard (`\|` Enter, `\b` Backspace, bytes 1-4 Shift, Sym, Clear, Close) |
| `STK_VR_SIM_DRIVE=1`, `STK_VR_SIM_STICK=<x>`, `STK_VR_SIM_FIRE=1` | accelerate, thumbstick, fire (all through the virtual gamepad) |
| `STK_VR_SIM_PAUSE=<s>` | press pause |
| `STK_VR_SIM_CLICK="970:855,tab_vr"` | click window positions / widget ids |
| `STK_VR_SIM_YAW=<deg>`, `STK_VR_SIM_THIRD="side,height,back"` | head yaw, outside view |
| `STK_VR_SIM_SHIELD=1`, `STK_VR_SIM_VIGNETTE=1`, `STK_VR_NO_EFX=1` | pretend shield / motion, test the no-EFX fallback |
| `STK_VR_SIM_SHOT=<n>`, `STK_VR_SIM_SHOT_PATH=<tga>`, `STK_VR_SIM_SHOT_MENU=1` or `all` | screenshot after n frames |
| `--vr-debug` (command line) | log wheel anchors and resets |
| `--vr-gl-layers` (command line, also with a headset) | single layer mode (section 1); in the simulation the window shows the composited eye images |
| `STK_VR_SIM_SRGB=1` | sRGB eye and panel images, as on a headset |
| `--vr-gl-debug` (command line, also with a headset) | GL errors and driver messages, each with the render pass it came from; a self-check line at start shows the logging works |
| `STK_VR_SIM_FOV=1` | lopsided fields of view like a real headset's (the plain simulation is symmetric and hides projection bugs) |
| `STK_VR_SIM_LUMA=1` | log each eye's mean brightness every frame, to find flicker or eye mismatch |
| `STK_VR_SIM_SHOT_RANGE="first,last"` | screenshot every frame in that range |
| `STK_VR_DEBUG_INPUT/AUDIO/IK=1`, `STK_VR_DUMP_BONES=1`, `STK_VR_NO_IK=1`, `STK_VR_SHOW_HEAD=1` | traces |

## 6. What was and was not verified

Verified on a Windows PC without a headset: desktop builds with `USE_OPENXR=ON` compile
and link and the arm64 APK builds.

* Wheel self-test: 220 degrees past the lock and back reads exactly zero with one and two
  hands, on 9 cm and 15 cm wheels, through one-frame grip drops, tracking drops and
  hands joining or leaving past the lock.
* Comfort self-test: all off gives the chassis frame exactly; lock, leveling, damping,
  spin limiting and blink behave as described above on synthetic motion.
* In `--vr-sim`: the model's wheel turns in its own plane on Tux, Pidgin and Nolok;
  typing into the kart search filters live; Shift, symbols, Clear, Backspace and
  password masking work; the settings screen shows every comfort option Off.
* Max graphics, about 1000 driven frames each on Black Forest, Volcano Island and Mines,
  identical eye views: no one-frame brightness jumps, eyes within 3.5 levels of 255
  (about 1 on average), no GL errors. With lopsided views: one single-frame step
  in about 1000 frames on Black Forest and on Volcano Island, none on Mines.
* Mirrors: left and right checked against a view turned straight back; Center only,
  Center + side, Off, every update rate, and both the deferred and forward renderer.
* GLES 3.0: every VR shader compiles and links on ANGLE. It has not been confirmed on an
  Adreno GPU.

Needs a headset: that the flicker is gone for you, mirror placement and size, feel of the wheel, comfort of every option, keyboard size and height,
pointer aim, controller bindings, haptics, the overlay layer on each runtime, chat in a
real lobby, Quest/PICO performance, Linux runtime.
