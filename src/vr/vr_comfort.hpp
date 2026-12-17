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

#ifndef HEADER_VR_COMFORT_HPP
#define HEADER_VR_COMFORT_HPP

#ifdef ENABLE_OPENXR

#include <vector3d.h>

namespace VR
{
/** The motion comfort options. They change only where the two eye cameras
 *  look from: the kart, the driver, the wheel, controls and everything the
 *  game simulates or sends stay exactly as they are. With every option off
 *  the view is the chassis frame itself, to the last bit. */
class Comfort
{
public:
    /** The frame the eyes are placed in. */
    struct View
    {
        irr::core::vector3df right, up, forward;
        irr::core::vector3df offset;     // added to the eye anchor (world)
    };

private:
    bool m_have_prev = false;
    irr::core::vector3df m_prev_origin, m_prev_velocity;
    bool m_prev_animation = false;
    // vertical damping
    bool m_height_valid = false;
    float m_height = 0.0f, m_height_speed = 0.0f;
    // spin limiter
    float m_prev_yaw = 0.0f, m_view_yaw_offset = 0.0f;
    float m_spin_hold = 0.0f;
    float m_spin_darkness = 0.0f;
    // blink
    float m_fade_time = 10.0f;

public:
    void reset() { *this = Comfort(); }
    /** `velocity` of the kart and whether a kart animation (rescue,
     *  explosion, cannon) has it; `right`, `up`, `forward`: the chassis;
     *  `anchor`: the eye anchor in world space. */
    View update(float dt, const irr::core::vector3df& velocity,
                bool animation,
                const irr::core::vector3df& right,
                const irr::core::vector3df& up,
                const irr::core::vector3df& forward,
                const irr::core::vector3df& origin,
                const irr::core::vector3df& anchor);
    /** How dark the whole view is to be right now (blink on rescues and
     *  hits), 0..1. */
    float getBlink() const;
    /** Extra vignette while the spin limiter holds the view, 0..1. */
    float getSpinDarkness() const { return m_spin_darkness; }
    /** Checks every option against synthetic motion; logs each case. */
    static bool selfTest();
};   // Comfort

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
