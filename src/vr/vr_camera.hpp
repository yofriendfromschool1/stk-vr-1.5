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

#ifndef HEADER_VR_CAMERA_HPP
#define HEADER_VR_CAMERA_HPP

#ifdef ENABLE_OPENXR

#include "vr/vr_comfort.hpp"
#include "vr/vr_manager.hpp"

class AbstractKart;

namespace VR
{
/** Tuning constants for live adjustment in a headset (also listed in
 *  BUILD_AND_TEST.md). Distances are metres, relative to the kart size. */
namespace Tuning
{
    /** Driver eye anchor inside the kart, as fractions of the kart's
     *  bounding box (height / length) measured from the model origin. */
    const float EYE_HEIGHT_FRAC   = 0.80f;
    const float EYE_Z_FRAC        = -0.10f;
    /** Lowest plausible seated eye height (m) above the kart origin: flat
     *  characterless karts (e.g. a black hole disc) have a tiny bounding
     *  box, but the player still needs a normal driver's view. */
    const float EYE_MIN_HEIGHT    = 0.62f;
    const float EYE_MIN_FWD_OFFSET = -0.05f;
    /** Bump solver: spring frequency (rad/s) and damping ratio. */
    const float BUMP_OMEGA        = 16.0f;
    const float BUMP_ZETA         = 0.45f;
    /** Max vertical camera displacement from bumps (metres, at "Full"). */
    const float BUMP_MAX_Y        = 0.045f;
    /** Near clip plane for the eye cameras. STK's own camera uses 1 m, which
     *  (with its D3D style depth range) would clip anything closer than half
     *  a metre: hands, wheel and the dashboard all live inside that. */
    const float EYE_NEAR_PLANE    = 0.06f;
    /** Hysteresis (degrees) below the look-back threshold for disarming. */
    const float LOOKBACK_HYST     = 8.0f;
}

/** Everything about "where is the driver's head" in the kart: the seated
 *  first-person anchor locked to the visual chassis, an optional extra jolt
 *  and the head yaw look-back detector. Purely visual/client side: it only *reads* kart state
 *  and never feeds anything back into the simulation. */
class VRCamera
{
private:
    // Kart geometry (from KartModel bounding box / kart.xml data)
    float m_len = 1.4f, m_width = 0.8f, m_height = 0.9f;
    irr::core::vector3df m_eye_local;       // kart space (right, up, fwd)

    // World frame of the cockpit: the kart's visual chassis, unfiltered
    bool m_valid = false;
    irr::core::vector3df m_origin;          // kart origin (world)
    irr::core::vector3df m_right, m_up, m_fwd;

    // Jolt spring and haptics telemetry
    bool m_have_prev = false;
    irr::core::vector3df m_prev_vel_local;
    float m_prev_vy = 0.0f;
    bool m_prev_grounded = true;
    float m_bump_y = 0.0f, m_bump_vy = 0.0f;
    float m_bump_y_scaled = 0.0f, m_yaw_rate = 0.0f;
    float m_impact = 0.0f;                  // for haptics (0..1, consumed)
    float m_roughness = 0.0f;               // terrain roughness (0..1)
    float m_speed = 0.0f;
    bool m_grounded = true;
    float m_noise_t = 0.0f;
    const AbstractKart* m_kart = NULL;
    bool m_anchor_overridden = false;
    irr::core::vector3df m_eye_override;

    // Comfort options: the frame the eyes are placed in
    Comfort m_comfort;
    Comfort::View m_view;
    irr::core::vector3df m_view_anchor;     // world

    // Look back detector
    float m_head_yaw_deg = 0.0f;
    bool m_looking_back = false;

    static VRCamera* s_instance;
    static float comfortScale(int level);

public:
    static VRCamera* get() { return s_instance; }
    static void create();
    static void destroy();

    /** Advance the solver. `dt` is the real frame time. */
    void update(float dt, const AbstractKart* kart);
    bool isValid() const { return m_valid; }
    const AbstractKart* getKart() const { return m_kart; }
    /** The world (and its karts) is going away. */
    void forgetKart() { m_kart = NULL; m_valid = false; }

    /** Position/target/up for an eye camera node in STK world space.
     *  `flip` = dedicated look-back button held (view turned 180 degrees). */
    void getEyeCamera(int eye, bool flip, irr::core::vector3df& pos,
                      irr::core::vector3df& target,
                      irr::core::vector3df& up) const;

    // ---- cockpit space helpers (kart-local axes: right, up, forward) ------
    irr::core::vector3df cockpitToWorld(const irr::core::vector3df& l) const
    { return m_origin + m_right * l.X + m_up * l.Y + m_fwd * l.Z; }
    irr::core::vector3df cockpitDirToWorld(const irr::core::vector3df& l) const
    { return m_right * l.X + m_up * l.Y + m_fwd * l.Z; }
    /** A pose given relative to the seat (e.g. a controller) in world space,
     *  positioned relative to the driver's eye anchor. */
    Pose seatToWorld(const Pose& seat) const;
    const irr::core::vector3df& getEyeAnchorLocal() const { return m_eye_local; }
    irr::core::vector3df getEyeAnchorWorld() const
    { return cockpitToWorld(m_eye_local + irr::core::vector3df(0, m_bump_y_scaled, 0)); }
    const irr::core::vector3df& getOrigin() const { return m_origin; }
    const irr::core::vector3df& cockpitRight() const { return m_right; }
    const irr::core::vector3df& cockpitUp() const { return m_up; }
    const irr::core::vector3df& cockpitForward() const { return m_fwd; }
    /** The eyes' own frame and anchor: the chassis unless a comfort option
     *  is on. */
    const Comfort::View& view() const { return m_view; }
    const irr::core::vector3df& viewAnchor() const { return m_view_anchor; }
    const Comfort& comfort() const { return m_comfort; }
    float getKartLength() const { return m_len; }
    float getKartWidth() const { return m_width; }
    float getKartHeight() const { return m_height; }
    /** Override the eye anchor with the real driver head position (set by
     *  VRAvatar when the kart has a rigged driver). */
    void setEyeAnchor(const irr::core::vector3df& local)
    { m_eye_override = local; m_anchor_overridden = true; }
    void resetEyeAnchorToDefault();

    // ---- look back -----------------------------------------------------
    /** Head yaw relative to the kart's heading, degrees in (-180, 180]. */
    float getHeadYawDeg() const { return m_head_yaw_deg; }
    /** True while the head is turned further back than the configured angle
     *  (with hysteresis so it doesn't flicker at the threshold). */
    bool isHeadLookingBack() const { return m_looking_back; }

    // ---- telemetry for haptics / HUD (read only) -------------------------
    float getSpeed() const { return m_speed; }
    float getYawRate() const { return m_yaw_rate; }
    /** Vertical bump velocity of the cockpit spring (m/s). */
    float getBumpSpeed() const { return m_bump_vy; }
    float getRoughness() const { return m_roughness; }
    bool isGrounded() const { return m_grounded; }
    /** Collision/landing impact since the last call, 0..1. */
    float consumeImpact() { float i = m_impact; m_impact = 0; return i; }
};   // VRCamera

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
