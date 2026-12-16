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

#include "vr/vr_input.hpp"

#include <cmath>

namespace VR
{
VRInput* VRInput::s_instance = NULL;

void VRInput::create() { if (!s_instance) s_instance = new VRInput(); }
void VRInput::destroy() { delete s_instance; s_instance = NULL; }

// ----------------------------------------------------------------------------
void VRInput::update(float dt)
{
    VRManager* vr = VRManager::get();
    if (!vr)
        return;
    if (vr->isSim())
    {
        // Simulated hands resting on a wheel in front of the seat; they move
        // gently so the arm/hand code can be seen working.
        const float t = (float)vr->getFrameCounter() / 60.0f;
        for (int s = 0; s < NUM_HANDS; s++)
        {
            HandState& h = m_hands[s];
            h.tracked = true;
            const float side = s == HAND_LEFT ? -1.0f : 1.0f;
            h.seat = Pose();
            h.seat.pos = irr::core::vector3df(side * 0.19f + 0.03f * sinf(t * 0.9f),
                                              -0.30f + 0.01f * sinf(t * 1.3f), 0.34f);
            // fingers point forward and slightly down, back of hand up
            h.seat.fwd = irr::core::vector3df(side * -0.1f, -0.25f, 1.0f);
            h.seat.fwd.normalize();
            h.seat.right = irr::core::vector3df(0, 1, 0).crossProduct(h.seat.fwd);
            h.seat.right.normalize();
            h.seat.up = h.seat.fwd.crossProduct(h.seat.right);
            h.grip = 0.8f;
            h.trigger = s == HAND_RIGHT ? 0.5f + 0.5f * sinf(t) : 0.0f;
            for (int f = 0; f < 5; f++)
                h.curl[f] = f == 1 ? h.trigger : h.grip;
        }
    }
}   // update

}   // namespace VR

#endif   // ENABLE_OPENXR
