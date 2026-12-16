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

#ifndef HEADER_VR_DASH_HPP
#define HEADER_VR_DASH_HPP

#ifdef ENABLE_OPENXR

#include "vr/vr_gl.hpp"

class AbstractKart;

namespace VR
{
namespace Tuning
{
    /** Instrument cluster centre relative to the eye anchor (m, physical).
     *  It moves further away when the kart's steering wheel is in the way. */
    const float DASH_DOWN      = 0.195f;
    const float DASH_FWD       = 0.52f;
    /** Half size of the cluster face (2:1, like its texture). */
    const float CLUSTER_HALF_W = 0.130f;
    const float CLUSTER_HALF_H = 0.065f;
    /** Centre of the console (item + map screens) right of the cluster. */
    const float CONSOLE_RIGHT  = 0.255f;
    const float CONSOLE_DOWN   = 0.010f;
    const float SCREEN_HALF_W  = 0.051f;
    const float SCREEN_HALF_H  = 0.0595f;
    /** The pause / settings screen docked into the dash: position relative to
     *  the eye anchor and width (m, physical). */
    const float DOCK_DOWN      = 0.09f;
    const float DOCK_FWD       = 0.80f;
    const float DOCK_WIDTH     = 0.80f;
}

/** The 3D dashboard built into the cockpit: a curved cowl with an instrument
 *  binnacle (STK's speedometer dial, place, lap, nitro) and a centre console
 *  (held item, track map). Everything is in kart-local cockpit space, so it is
 *  as solid as the kart. The instruments are rendered into small textures once
 *  per frame from live, read only race state. */
class VRDash
{
private:
    struct Screen { unsigned fbo = 0, tex = 0, w = 0, h = 0; };
    Screen m_cluster, m_item, m_map;
    bool m_ready = false;
    // Placement for the current kart: found once, so that its bodywork does
    // not stand in front of the gauges.
    const AbstractKart* m_fit_kart = NULL;
    irr::core::vector3df m_fit_eye;
    irr::core::vector3df m_fit_settings;   // the ones the fit was made with
    float m_fit_distance = 1.0f;   // of DASH_FWD (size shrinks with it)
    float m_fit_raise = 0.0f;      // metres at the full distance
    void fit(const AbstractKart* kart);
    static VRDash* s_instance;

    bool ensureTargets();
    void release();
    void drawCluster(const AbstractKart* kart);
    void drawItem(const AbstractKart* kart);
    void drawMap(const AbstractKart* kart);

public:
    static VRDash* get() { return s_instance; }
    static void create();
    static void destroy();
    ~VRDash();

    /** Redraws the instrument textures. Before the eye passes. */
    void update(const AbstractKart* kart);
    /** Nothing to show (HUD off, no kart). */
    void invalidate() { m_ready = false; }
    /** The world is going away. */
    void forgetKart() { m_ready = false; m_fit_kart = NULL; }
    /** Draws the dashboard into the current eye pass. */
    void draw(const GL::EyeMatrices& m);
    /** The frame of the docked menu screen (and, in the headset simulation,
     *  the menu picture itself). */
    void drawDock(const GL::EyeMatrices& m);
};   // VRDash

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
