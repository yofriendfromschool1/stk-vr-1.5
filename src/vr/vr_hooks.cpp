//  SuperTuxKart - a fun racing game with go-kart
//  Copyright (C) 2026 SuperTuxKart-Team
//
//  This program is free software; you can redistribute it and/or
//  modify it under the terms of the GNU General Public License
//  as published by the Free Software Foundation; either version 3
//  of the License, or (at your option) any later version.
//
//  This program is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//  GNU General Public License for more details.

#ifdef ENABLE_OPENXR

#include "vr/vr_hooks.hpp"

#include "config/user_config.hpp"
#include "karts/abstract_kart.hpp"
#include "modes/world.hpp"
#include "vr/vr_audio.hpp"
#include "vr/vr_camera.hpp"
#include "vr/vr_gl_state.hpp"
#include "vr/vr_comfort.hpp"
#include "vr/vr_input.hpp"
#include "vr/vr_keyboard.hpp"
#include "vr/vr_pointer.hpp"
#include "vr/vr_wheel.hpp"
#include "vr/vr_manager.hpp"
#include "vr/vr_ui_quad.hpp"
#include "graphics/irr_driver.hpp"
#include "guiengine/engine.hpp"
#include "guiengine/widget.hpp"
#include "utils/string_utils.hpp"

#ifdef ANDROID
#include "io/file_manager.hpp"
#include <SDL_rwops.h>
#include <cstdio>
#endif
#include <ICursorControl.h>
#include <IrrlichtDevice.h>
#include "utils/log.hpp"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace VR
{
// ----------------------------------------------------------------------------
/** New defaults must also reach existing configs, once. */
static void migrateConfig()
{
    const int version = UserConfigParams::m_vr_config_version;
    if (version < 2)
    {
        UserConfigParams::m_vr_mirror = true;
        UserConfigParams::m_vr_hud_mode = 0;
        if (std::fabs((float)UserConfigParams::m_vr_wheel_lock - 120.0f) < 0.5f)
            UserConfigParams::m_vr_wheel_lock = 125.0f;
    }
    // the camera is now locked to the chassis; extra jolts are opt-in
    if (version < 3)
    {
        UserConfigParams::m_vr_bumps = 0;
        UserConfigParams::m_vr_config_version = 3;
    }
    // the mirror switch became a choice of which mirrors
    if (version < 4)
    {
        if (!UserConfigParams::m_vr_mirror)
            UserConfigParams::m_vr_mirror_mode = 0;
        UserConfigParams::m_vr_config_version = 4;
    }
}   // migrateConfig

#ifdef ANDROID
/** The APK's data is unpacked once per STK version, and the version stays 1.5:
 *  an updated install would keep the old VR settings layout (with none of the
 *  new rows) and the old lighting shaders, so those files are copied again. */
static void refreshUpdatedData()
{
    static const char* const files[] = { "gui/screens/vr_settings.stkgui",
        "shaders/utils/getPosFromUVDepth.frag", "shaders/ssao.frag",
        "shaders/sunlightshadow.frag", "shaders/pointlight.vert",
        "shaders/simple_particle.frag" };
    for (const char* name : files)
    {
        SDL_RWops* in = SDL_RWFromFile(
            (std::string("data/") + name).c_str(), "rb");
        if (!in)
            continue;
        std::string text;
        char buffer[4096];
        size_t n;
        while ((n = SDL_RWread(in, buffer, 1, sizeof(buffer))) > 0)
            text.append(buffer, n);
        SDL_RWclose(in);
        const std::string path = file_manager->getAsset(name);
        FILE* out = text.empty() ? NULL : fopen(path.c_str(), "wb");
        if (!out)
        {
            Log::warn("VR", "Could not update %s", path.c_str());
            continue;
        }
        fwrite(text.data(), 1, text.size(), out);
        fclose(out);
    }
}   // refreshUpdatedData
#endif

static bool s_debug = false;
void setDebug(bool debug) { s_debug = debug; }
bool isDebug() { return s_debug; }
static bool s_gl_debug = false;
void setGLDebug(bool debug) { s_gl_debug = debug; }
void forceGLLayers() { VRManager::forceGLLayers(); }

// ----------------------------------------------------------------------------
bool init(bool force, bool simulate)
{
    // developer check of the steering wheel's return to centre
    if (getenv("STK_VR_WHEEL_TEST"))
        VRWheel::selfTest();
    if (getenv("STK_VR_COMFORT_TEST"))
        Comfort::selfTest();
    bool ok = false;
    if (simulate)
        ok = VRManager::createSim();
    else if (!force && !UserConfigParams::m_vr_enabled)
        Log::info("VR", "VR disabled in the config (use --vr to enable)");
    else
        ok = VRManager::create();
    // The virtual VR gamepad must exist before STK assigns devices to the
    // first player (menus' solo auto-join and the quick-start options).
    if (ok)
    {
        migrateConfig();
        if (s_gl_debug)
            initGLDebug();
#ifdef ANDROID
        refreshUpdatedData();
#endif
        VRInput::create();
        VRKeyboard::create();
        VRPointer::create();
    }
    return ok;
}   // init

// ----------------------------------------------------------------------------
void releaseAudio()
{
    Audio::shutdown();
}

// ----------------------------------------------------------------------------
void shutdown()
{
    Audio::shutdown();
    VRPointer::destroy();
    VRKeyboard::destroy();
    VRInput::destroy();
    VRManager::destroy();
}

// ----------------------------------------------------------------------------
bool isActive() { return VRManager::isActive(); }

// ----------------------------------------------------------------------------
/** --vr-sim developer aid: STK_VR_SIM_CLICK="970:855,tab_vr" clicks those
 *  positions / widgets one after another (one every second and a half) with real mouse
 *  events, the same path the laser pointer uses. */
static void simClicks()
{
    static const char* env = getenv("STK_VR_SIM_CLICK");
    if (!env)
        return;
    static std::vector<std::string> ids = StringUtils::split(std::string(env), ',');
    static size_t next = 0;
    static int frames = 0;
    if (next >= ids.size() || ++frames < 90)
        return;
    // "x:y" clicks a window position, anything else a widget by id
    int x = 0, y = 0;
    const bool position = sscanf(ids[next].c_str(), "%d:%d", &x, &y) == 2;
    if (position && !UIQuad::isMenuVisible())
    {
        frames = 0;             // positions are only clicked in menus
        return;
    }
    if (!position)
    {
        GUIEngine::Widget* w = GUIEngine::getWidget(ids[next].c_str());
        if (!w || !w->isVisible() || w->m_w <= 0 || w->m_x < 0)
            return;
        x = w->m_x + w->m_w / 2;
        y = w->m_y + w->m_h / 2;
    }
    frames = 0;
    Log::info("VR", "sim click on '%s' at %d,%d", ids[next].c_str(), x, y);
    irr::SEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.EventType = irr::EET_MOUSE_INPUT_EVENT;
    ev.MouseInput.X = x;
    ev.MouseInput.Y = y;
    irr_driver->getDevice()->getCursorControl()->setPosition(ev.MouseInput.X,
                                                            ev.MouseInput.Y);
    const irr::EMOUSE_INPUT_EVENT steps[3] = { irr::EMIE_MOUSE_MOVED,
        irr::EMIE_LMOUSE_PRESSED_DOWN, irr::EMIE_LMOUSE_LEFT_UP };
    for (int i = 0; i < 3; i++)
    {
        ev.MouseInput.Event = steps[i];
        ev.MouseInput.ButtonStates = i == 1 ? irr::EMBSM_LEFT : 0;
        irr_driver->getDevice()->postEventFromUser(ev);
    }
    next++;
}   // simClicks

// ----------------------------------------------------------------------------
void beginFrame()
{
    VRManager* vr = VRManager::get();
    if (!vr)
        return;
    vr->pollEvents();
    vr->beginFrame();
    // Controllers every frame (menus too): feeds STK's input pipeline.
    static uint64_t last_ms = 0;
    const uint64_t now = (uint64_t)(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
    float dt = last_ms ? (float)(now - last_ms) / 1000.0f : 0.016f;
    last_ms = now;
    dt = std::max(0.001f, std::min(0.1f, dt));
    if (vr->isSim())
        simClicks();
    if (vr->isFrameActive())
    {
        VRInput::create();
        VRInput::get()->update(dt);
    }
    // Wind and bubble muffling: only while actually driving.
    const AbstractKart* kart = NULL;
    if (World::getWorld() && !UIQuad::isMenuVisible() && VRCamera::get())
        kart = VRCamera::get()->getKart();
    if (kart && kart->hasFinishedRace())
        kart = NULL;
    Audio::update(dt, kart);
}   // beginFrame

// ----------------------------------------------------------------------------
void endFrame(bool gui_visible)
{
    VRManager* vr = VRManager::get();
    if (!vr || !vr->isFrameActive())
        return;
    vr->endFrame();
}   // endFrame

// ----------------------------------------------------------------------------
void presentGUI()
{
    UIQuad::present();
    VRManager* vr = VRManager::get();
    if (vr && vr->isFrameActive())
    {
        if (VRKeyboard::get())
            VRKeyboard::get()->render();
        if (VRPointer::get())
            VRPointer::get()->render();
        vr->composeGLLayers();      // single layer mode: all panels are drawn
    }
    if (vr && vr->isSim())
    {
        const irr::core::dimension2du s = irr_driver->getActualScreenSize();
        // STK_VR_SIM_DOCK: show the eye views even while a menu is up, with
        // the menu drawn on the docked dashboard screen
        static const bool dock = getenv("STK_VR_SIM_DOCK") != NULL;
        vr->presentSim(s.Width, s.Height, dock || !UIQuad::isMenuVisible());
    }
}

}   // namespace VR

#endif   // ENABLE_OPENXR
