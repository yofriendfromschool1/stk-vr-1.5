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

#ifndef HEADER_VR_POINTER_HPP
#define HEADER_VR_POINTER_HPP

#ifdef ENABLE_OPENXR

#include "vr/vr_xrmath.hpp"

namespace VR
{
/** The controller laser pointers over menus and the keyboard: each
 *  controller's aim ray is tested against the panels (nearest wins), the
 *  active hand drives STK's mouse cursor, and a tapered beam with a dot on the
 *  surface is drawn over everything. Hidden while racing. */
class VRPointer
{
private:
    enum Surface { NOTHING, MENU, KEYS };
    struct Ray
    {
        bool aimed = false, down = false, pressed = false;
        Surface surface = NOTHING;
        float distance = 0.0f, u = 0.0f, v = 0.0f;
        Xr::V3 origin, direction, hit, normal, right, up;
    };
    Ray m_ray[2];
    int m_active = 1;             // hand that last pulled its trigger
    bool m_visible = false;
    bool m_mouse_down = false;
    const void* m_hovered = NULL;
    float m_pulse = 0.0f;

    static VRPointer* s_instance;
    void driveMouse(float dt);

public:
    static VRPointer* get() { return s_instance; }
    static void create();
    static void destroy();

    /** After the controllers were read. */
    void update(float dt);
    bool isOverPanel(int hand) const
    { return m_visible && m_ray[hand].surface != NOTHING; }
    bool isVisible() const
    { return m_visible && (m_ray[0].aimed || m_ray[1].aimed); }
    /** Draws beams and dots into the current target for one eye. */
    void draw(const float view_projection[16], const Xr::V3& eye) const;
    /** Renders them into the headset's overlay layer, on top of menus. */
    void render();
    /** Headset simulation: the right controller's aim and trigger, from
     *  STK_VR_SIM_AIM="u,v" or STK_VR_SIM_TYPE="text". */
    bool simInput(XrPosef& aim, float& trigger);
};   // VRPointer

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
