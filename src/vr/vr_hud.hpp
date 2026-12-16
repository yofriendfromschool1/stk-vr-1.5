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
    /** Dashboard panel centre relative to the eye anchor (m), before the
     *  user's height / distance offsets. Sits just above the steering
     *  column, in the lower field of view. */
    const float HUD_DOWN         = 0.34f;
    const float HUD_FWD          = 0.72f;
    /** Panel width (m) at HUD scale 1.0 and curvature radius (m). */
    const float HUD_WIDTH        = 0.58f;
    const float HUD_CURVE_RADIUS = 1.0f;
    /** Floating HUD (stereo layer) size/distance in metres. */
    const float HUD_FLOAT_WIDTH  = 1.5f;
    const float HUD_FLOAT_DIST   = 1.4f;
}

/** The cockpit HUD. STK's own race HUD (minimap, item + count, lap, rank,
 *  timer, speed, nitro, drift charge, countdown, wrong-way and race
 *  messages: everything RaceGUI already renders from live race state) is
 *  drawn once per frame into an offscreen RGBA texture with a transparent
 *  background, then shown on a curved 3D panel above the steering column in
 *  both eye passes (3D Dashboard), or on a floating stereo layer. Read only:
 *  no gameplay state is modified. */
class VRHud
{
private:
    unsigned m_fbo = 0, m_tex = 0;
    unsigned m_w = 0, m_h = 0;
    bool m_valid = false;
    bool m_floating_ready = false;
    static VRHud* s_instance;
    void ensure(unsigned w, unsigned h);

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
    /** Dashboard mode: draw the panel in the current eye pass. */
    void drawDashboard(const GL::EyeMatrices& m);
    bool isValid() const { return m_valid; }
};   // VRHud

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
