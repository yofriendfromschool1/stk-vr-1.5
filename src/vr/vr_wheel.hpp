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

#ifndef HEADER_VR_WHEEL_HPP
#define HEADER_VR_WHEEL_HPP

#ifdef ENABLE_OPENXR

#include "vr/vr_gl.hpp"
#include "vr/vr_input.hpp"
#include "vr/vr_wheel_track.hpp"

class AbstractKart;

namespace VR
{
namespace Tuning
{
    /** Steering wheel ring radius (m) and how far from the ring a hand may be
     *  to grab it. */
    const float WHEEL_RADIUS       = 0.15f;
    const float WHEEL_GRAB_RADIUS  = 0.11f;
    /** Default wheel position (kart space, relative to the eye anchor) for
     *  karts without a visual steering wheel. */
    const float WHEEL_DOWN         = 0.30f;
    const float WHEEL_FWD          = 0.42f;
    /** Grip squeeze thresholds for grabbing / releasing, and how long the
     *  grip has to stay released (s) before the hand counts as off. */
    const float GRAB_ON            = 0.72f;
    const float GRAB_OFF           = 0.42f;
    const float RELEASE_DELAY      = 0.08f;
    /** A hand closer to the hub than this (m) has no usable angle. */
    const float WHEEL_MIN_RADIUS   = 0.04f;
    /** Self centring speed of the released wheel (degrees / second). */
    const float WHEEL_RETURN_SPEED = 90.0f;
    /** A detent tick every this many degrees of wheel rotation. */
    const float WHEEL_TICK_DEG     = 30.0f;
    /** Horn pad in the middle of the wheel: radius and half depth (m), and
     *  the shortest time between two honks. */
    const float HORN_RADIUS        = 0.09f;
    const float HORN_DEPTH         = 0.08f;
    const float HORN_COOLDOWN      = 0.4f;
    /** Overall haptic gain on top of the user's intensity setting. */
    const float HAPTIC_GAIN        = 1.0f;
}

/** Virtual steering wheel and the haptic feedback generator. In "Physical
 *  Hand Steering" mode the wheel can be grabbed with one or both hands (grip)
 *  and turned; the angle becomes STK's normal analog steer value, so what
 *  reaches the network is identical to a gamepad stick. Client side only.
 *  All hand geometry is in the fixed wheel mount frame (kart-local), never in
 *  anything that rotates with the wheel or moves with the kart. */
class VRWheel
{
private:
    bool m_valid = false;
    // The mount, in cockpit (kart-local) space: right, up, forward.
    irr::core::vector3df m_center, m_normal, m_right, m_up, m_anchor;
    float m_radius = Tuning::WHEEL_RADIUS;
    float m_scale = 1.0f;                  // rig scale the mount was made with
    float m_horn_radius = Tuning::HORN_RADIUS;
    bool m_has_kart_wheel = false;
    WheelTrack m_track;
    bool m_in_horn[NUM_HANDS] = { true, true };   // no honk on first sight
    float m_horn_wait = 0.0f;
    float m_angle = 0.0f;          // degrees, clockwise = right turn
    float m_steer = 0.0f;          // output, -1..1, positive = right
    float m_last_tick_angle = 0.0f;
    float m_boost_prev = 0.0f;
    float m_haptic_clock = 0.0f;
    // what the current anchor depends on
    const void* m_for_kart = NULL;
    unsigned m_for_recenter = 0;
    int m_for_mode = -1;

    static VRWheel* s_instance;
    void updateHorn(float dt, const AbstractKart* kart);
    void updateHaptics(float dt, const AbstractKart* kart);

public:
    static VRWheel* get() { return s_instance; }
    static void create();
    static void destroy();

    /** Once per frame, after the cockpit and controllers were updated. */
    void update(float dt, const AbstractKart* kart);

    // ---- the solver, also driven by selfTest() ------------------------
    /** Places the wheel: `centre` and the driver's `eye` in kart-local
     *  space; the disc faces the eye. Returns true if it moved, which drops
     *  the hands' anchor. */
    bool setMount(const irr::core::vector3df& centre,
                  const irr::core::vector3df& eye, float radius, float scale);
    /** A kart-local hand position in the mount's disc plane. */
    WheelTrack::Hand projectHand(const irr::core::vector3df& local,
                                 bool tracked, float grip) const;
    /** One frame of grabbing and turning; updates angle and steer. Returns
     *  WheelTrack::Event flags. */
    int solve(const WheelTrack::Hand hand[NUM_HANDS], float dt, float lock,
              float sensitivity, float deadzone);
    /** Drops the anchor and centres the wheel. */
    void release(const char* why);
    /** Regression test of the return to centre; logs every case. */
    static bool selfTest();

    /** Steering in [-1, 1], positive turns right. */
    float getSteer() const { return m_steer; }
    bool isGrabbed(int hand) const { return m_track.isHeld(hand); }
    bool isAnyHandGrabbing() const { return m_track.hands() != WheelTrack::NONE; }
    /** The angle the visible wheel is to show (degrees, clockwise). */
    float getAngleDeg() const { return m_angle; }
    /** Wheel centre in cockpit (kart local) space. */
    const irr::core::vector3df& getCenter() const { return m_center; }
    bool isWheelMode() const;
    bool isValid() const { return m_valid; }
    /** Seat-space position (like a tracked hand) of a point on the rim,
     *  `deg` counter-clockwise from 3 o'clock, or of the horn pad. Used by
     *  the headset simulation. */
    irr::core::vector3df rimPoint(float deg) const;
    irr::core::vector3df hornPoint() const { return m_center - m_anchor; }
    /** Draws the wheel (only for karts that don't have their own). */
    void draw(const GL::EyeMatrices& m);
};   // VRWheel

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
