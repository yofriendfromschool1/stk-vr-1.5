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

#ifndef HEADER_VR_UI_QUAD_HPP
#define HEADER_VR_UI_QUAD_HPP

#ifdef ENABLE_OPENXR

namespace VR
{
/** Decides when STK's flat 2D GUI (menus, pause, results, lobby, chat,
 *  add-on browser, VR settings ...) is shown on the floating
 *  XrCompositionLayerQuad, and copies it there. Everything is unmodified
 *  STK GUI; it just lands on a readable screen in front of the player. */
class UIQuad
{
public:
    /** True when a menu/dialog/screen keyboard is up, or no race is running. */
    static bool isMenuVisible();
    /** Call right before the window swap with the GUI in the back buffer. */
    static void present();
};   // UIQuad

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
