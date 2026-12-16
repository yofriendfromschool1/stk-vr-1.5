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
#include "vr/vr_manager.hpp"
#include "vr/vr_ui_quad.hpp"
#include "graphics/irr_driver.hpp"
#include "utils/log.hpp"

namespace VR
{
// ----------------------------------------------------------------------------
bool init(bool force, bool simulate)
{
    if (simulate)
        return VRManager::createSim();
    if (!force && !UserConfigParams::m_vr_enabled)
    {
        Log::info("VR", "VR disabled in the config (use --vr to enable)");
        return false;
    }
    return VRManager::create();
}   // init

// ----------------------------------------------------------------------------
void shutdown() { VRManager::destroy(); }

// ----------------------------------------------------------------------------
bool isActive() { return VRManager::isActive(); }

// ----------------------------------------------------------------------------
void beginFrame()
{
    VRManager* vr = VRManager::get();
    if (!vr)
        return;
    vr->pollEvents();
    vr->beginFrame();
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
    if (vr && vr->isSim())
    {
        const irr::core::dimension2du s = irr_driver->getActualScreenSize();
        vr->presentSim(s.Width, s.Height, !UIQuad::isMenuVisible());
    }
}

}   // namespace VR

#endif   // ENABLE_OPENXR
