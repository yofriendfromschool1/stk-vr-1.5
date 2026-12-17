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

/** Raw controller buttons, per hand. */
struct Buttons
{
    float trigger = 0, squeeze = 0;
    float stick_x = 0, stick_y = 0;
    bool primary = false;       // X (left) / A (right)
    bool secondary = false;     // Y (left) / B (right)
    bool stick_click = false;
    bool menu = false;
};   // Buttons

/** Controller / hand state for the VR modules, the OpenXR actions, and the
 *  injection of everything into STK's standard input pipeline: a virtual
 *  gamepad is registered with the device manager, so the game (and the
 *  network) see exactly the packets a normal gamepad would produce. */
class VRInput
{
private:
    HandState m_hands[NUM_HANDS];
    Buttons m_buttons[NUM_HANDS];
    static VRInput* s_instance;

    // OpenXR objects (all null in simulation mode)
    struct XrState;
    XrState* m_xr = NULL;

    // Virtual gamepad
    int m_gamepad_id = 0x58525652;   // 'XRVR': can't collide with SDL ids
    bool m_gamepad_ready = false;
    int m_last_axis[2] = { 0, 0 };
    bool m_last_button[8] = { false, false, false, false, false, false, false, false };

    // Derived
    bool m_look_back_button = false;    // dedicated button: flips the camera
    bool m_rear_fire_armed = false;     // head turned back: rear shots armed
    float m_recenter_hold = 0.0f;
    int m_resend = 0;             // frames to re-send the axes after a menu
    bool m_aim_valid[NUM_HANDS] = { false, false };
    XrPosef m_aim[NUM_HANDS];
    static constexpr float STICK_DEADZONE = 0.15f;

    void createXr();
    void destroyXr();
    void syncXr(float dt);
    void updateSim(float dt);
    void registerGamePad();
    void dispatchAxis(int axis, int value);
    void dispatchButton(int button, bool down);
    void inject(float dt);

public:
    static VRInput* get() { return s_instance; }
    static void create();
    static void destroy();
    ~VRInput();

    /** Once per rendered frame (after VRManager::beginFrame): syncs the
     *  OpenXR actions, fills the hand states and feeds STK's input. */
    void update(float dt);
    const HandState& hand(int side) const { return m_hands[side]; }
    /** The controller's aim pose (OpenXR local space, forward = -Z). */
    bool aimPose(int hand, XrPosef& out) const;
    float triggerValue(int hand) const { return m_buttons[hand].trigger; }
    /** Left thumbstick steering, -1..1 (radial dead zone). */
    float stickSteer() const;
    const Buttons& buttons(int side) const { return m_buttons[side]; }

    /** The dedicated Look-Back button is held (the only thing that turns
     *  the rendered view around). */
    bool isLookBackButtonHeld() const { return m_look_back_button; }
    /** Head turned past the configured yaw: rear shots are armed. */
    bool isRearFireArmed() const { return m_rear_fire_armed; }
    /** One-shot / continuous vibration. amplitude 0..1, seconds. */
    void applyHaptic(int hand, float amplitude, float seconds,
                     float frequency = 0.0f);
};   // VRInput

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
