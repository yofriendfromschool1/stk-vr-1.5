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

#include "vr/vr_ui_quad.hpp"

#include "graphics/irr_driver.hpp"
#include "guiengine/engine.hpp"
#include "guiengine/modaldialog.hpp"
#include "guiengine/screen_keyboard.hpp"
#include "modes/world.hpp"
#include "states_screens/state_manager.hpp"
#include "vr/vr_dash.hpp"
#include "vr/vr_manager.hpp"

namespace VR
{
// ----------------------------------------------------------------------------
bool UIQuad::isMenuVisible()
{
    if (!World::getWorld())
        return true;
    if (GUIEngine::ModalDialog::isADialogActive() ||
        GUIEngine::ScreenKeyboard::isActive())
        return true;
    return StateManager::get()->getGameState() != GUIEngine::GAME;
}   // isMenuVisible

// ----------------------------------------------------------------------------
void UIQuad::present()
{
    VRManager* vr = VRManager::get();
    if (!vr || !vr->isFrameActive())
        return;
    // While the stereo race view is available the flat GUI is only needed for
    // menus; otherwise (loading, no eye render yet) it is the whole picture.
    if (vr->areEyesRendered() && !isMenuVisible())
        return;
    const irr::core::dimension2du size = irr_driver->getActualScreenSize();
    vr->setUIDock(vr->areEyesRendered(), irr::core::vector3df(0.0f,
                  -Tuning::DOCK_DOWN, Tuning::DOCK_FWD), Tuning::DOCK_WIDTH);
    vr->presentFlatGUI(size.Width, size.Height);
}   // present

}   // namespace VR

#endif   // ENABLE_OPENXR
