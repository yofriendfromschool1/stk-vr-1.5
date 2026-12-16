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

#ifndef HEADER_VR_INPUT_HPP
#define HEADER_VR_INPUT_HPP

#ifdef ENABLE_OPENXR

#include "vr/vr_manager.hpp"

namespace VR
{
enum Hand { HAND_LEFT = 0, HAND_RIGHT = 1, NUM_HANDS = 2 };

/** Per frame state of one controller / tracked hand. */
struct HandState
{
    bool tracked = false;
    /** Grip pose relative to the seat (recenter point), STK basis: forward
     *  points along the fingers. */
    Pose seat;
    float grip = 0.0f;          // 0..1 squeeze
    float trigger = 0.0f;       // 0..1
    bool thumb_touch = false;   // thumb resting on a face button / stick
    bool index_touch = false;   // finger resting on the trigger
    /** Finger curl 0 (open) .. 1 (closed): thumb, index, middle, ring, pinky.
     *  From OpenXR hand tracking when available, else from grip/trigger and
     *  capacitive touch. */
    float curl[5] = { 0, 0, 0, 0, 0 };
};   // HandState

/** Controller / hand state for the VR modules. The OpenXR actions and the
 *  injection into STK's input pipeline live here too (see vr_input.cpp). */
class VRInput
{
private:
    HandState m_hands[NUM_HANDS];
    static VRInput* s_instance;

public:
    static VRInput* get() { return s_instance; }
    static void create();
    static void destroy();

    /** Once per rendered frame (after VRManager::beginFrame): syncs the
     *  OpenXR actions and fills the hand states. */
    void update(float dt);
    const HandState& hand(int side) const { return m_hands[side]; }
};   // VRInput

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
