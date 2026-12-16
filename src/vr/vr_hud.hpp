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

#ifndef HEADER_VR_HUD_HPP
#define HEADER_VR_HUD_HPP

#ifdef ENABLE_OPENXR

#include "vr/vr_gl.hpp"

class Camera;
class RaceGUIBase;

namespace VR
{
namespace Tuning
{
    /** Head up message area relative to the eye anchor (m) and its width at
     *  HUD scale 1.0. The panel is HUD_PANEL_W x HUD_PANEL_H pixels. */
    const float HUD_DOWN         = 0.01f;
    const float HUD_FWD          = 0.90f;
    const float HUD_WIDTH        = 0.66f;
    const unsigned HUD_PANEL_W   = 1024;
    const unsigned HUD_PANEL_H   = 512;
    /** Floating HUD (stereo layer) size/distance in metres. */
    const float HUD_FLOAT_WIDTH  = 1.5f;
    const float HUD_FLOAT_DIST   = 1.4f;
}

/** The cockpit HUD. STK's own race HUD (minimap, item + count, lap, rank,
 *  timer, speed, nitro, drift charge, countdown, wrong-way and race
 *  messages: everything RaceGUI already renders from live race state) is
 *  drawn once per frame into an offscreen RGBA texture of the window's size.
 *  In 3D Dashboard mode the instruments are built into the cockpit by VRDash
 *  and only the centre messages of this texture are shown, head up. The
 *  floating mode packs its corners and centre into a compact panel on a
 *  stereo layer. Read only: no gameplay state is modified. */
class VRHud
{
private:
    unsigned m_fbo = 0, m_tex = 0;             // full STK HUD (window size)
    unsigned m_panel_fbo = 0, m_panel_tex = 0; // composed dashboard
    unsigned m_w = 0, m_h = 0;
    bool m_valid = false;
    bool m_floating_ready = false;
    static VRHud* s_instance;
    bool ensure(unsigned w, unsigned h);
    void compose(bool head_up);
    void release();

public:
    static VRHud* get() { return s_instance; }
    static void create();
    static void destroy();
    ~VRHud();

    /** 0 = 3D dashboard, 1 = floating stereo, 2 = off. */
    static int mode();

    /** Renders the HUD (and STK's global race GUI) into the offscreen
     *  target instead of the window. Returns false when the HUD is off. */
    bool capture(Camera* camera, RaceGUIBase* gui, float dt);
    /** Menus are up: don't keep showing the last race messages. */
    void invalidate() { m_valid = false; }
    /** Dashboard mode: STK's centre messages (countdown, wrong way ...) as a
     *  head up display above the dash. Floating mode: the fallback panel. */
    void drawDashboard(const GL::EyeMatrices& m);
    bool isValid() const { return m_valid; }
};   // VRHud

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
