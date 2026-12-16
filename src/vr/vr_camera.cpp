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

#include "vr/vr_camera.hpp"

#include "config/user_config.hpp"
#include "graphics/material.hpp"
#include "karts/abstract_kart.hpp"
#include "physics/btKart.hpp"
#include "utils/vec3.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

using irr::core::vector3df;

namespace VR
{
VRCamera* VRCamera::s_instance = NULL;
static const float DEG = 3.14159265358979f / 180.0f;

// ----------------------------------------------------------------------------
void VRCamera::create() { if (!s_instance) s_instance = new VRCamera(); }
void VRCamera::destroy() { delete s_instance; s_instance = NULL; }

// ----------------------------------------------------------------------------
float VRCamera::comfortScale(int level)
{
    static const float scales[4] = { 0.0f, 0.35f, 0.7f, 1.0f };
    return scales[std::max(0, std::min(3, level))];
}   // comfortScale

// ----------------------------------------------------------------------------
static vector3df rotateAbout(const vector3df& v, vector3df axis, float rad)
{
    axis.normalize();
    const float c = cosf(rad), s = sinf(rad);
    return v * c + axis.crossProduct(v) * s + axis * (axis.dotProduct(v) * (1.0f - c));
}   // rotateAbout

// ----------------------------------------------------------------------------
static vector3df safeNormalized(vector3df v, const vector3df& fallback)
{
    if (v.getLengthSQ() < 1e-8f)
        return fallback;
    v.normalize();
    return v;
}   // safeNormalized

// ----------------------------------------------------------------------------
void VRCamera::resetEyeAnchorToDefault()
{
    // Characterless/add-on karts and rigged ones alike get a default seat
    // derived from the kart's bounding box; VRAvatar overrides it with the
    // real head bone when there is one.
    m_eye_local = vector3df(0.0f,
        std::max(Tuning::EYE_MIN_HEIGHT, m_height * Tuning::EYE_HEIGHT_FRAC) +
            UserConfigParams::m_vr_seat_height * rigScale(),
        m_len * Tuning::EYE_Z_FRAC);
}   // resetEyeAnchorToDefault

// ----------------------------------------------------------------------------
void VRCamera::update(float dt, const AbstractKart* kart)
{
    VRManager* vr = VRManager::get();
    m_valid = false;
    if (!kart || !vr || !vr->hasHeadPose())
        return;
    // A paused simulation (countdown, dialogs) can hand us dt == 0; keep the
    // cockpit alive anyway so the view never drops out for a frame.
    if (dt <= 1e-4f)
        dt = 1.0f / 90.0f;
    if (kart != m_kart)
    {
        m_kart = kart;
        m_have_prev = false;
        m_len = std::max(0.6f, kart->getKartLength());
        m_width = std::max(0.3f, kart->getKartWidth());
        m_height = std::max(0.4f, kart->getKartHeight());
        m_bump_y = m_bump_vy = 0.0f;
        m_anchor_overridden = false;
        resetEyeAnchorToDefault();
    }
    // keep the default anchor in sync with the live seat height setting
    if (m_anchor_overridden)
        m_eye_local = m_eye_override +
            vector3df(0, UserConfigParams::m_vr_seat_height * rigScale(), 0);
    else
        resetEyeAnchorToDefault();

    const int level = UserConfigParams::m_vr_bumps;
    const float scale = comfortScale(level);

    // ---- raw kart frame (smoothed transform: no physics step jitter) -----
    const btTransform& tr = kart->getSmoothedTrans();
    const btMatrix3x3& basis = tr.getBasis();
    vector3df kfwd((float)basis.getColumn(2).x(), (float)basis.getColumn(2).y(),
                   (float)basis.getColumn(2).z());
    vector3df kup((float)basis.getColumn(1).x(), (float)basis.getColumn(1).y(),
                  (float)basis.getColumn(1).z());
    kfwd = safeNormalized(kfwd, vector3df(0, 0, 1));
    kup = safeNormalized(kup, vector3df(0, 1, 0));
    vector3df kright = safeNormalized(kup.crossProduct(kfwd), vector3df(1, 0, 0));
    m_kart_fwd = kfwd;
    m_kart_up = kup;

    irr::scene::ISceneNode* node = kart->getNode();
    vector3df origin = node ? node->getAbsolutePosition() :
        vector3df((float)tr.getOrigin().x(), (float)tr.getOrigin().y(),
                  (float)tr.getOrigin().z());

    // ---- kinematics in kart space ----------------------------------------
    const Vec3& vel = kart->getVelocity();
    vector3df vworld((float)vel.x(), (float)vel.y(), (float)vel.z());
    vector3df vlocal(vworld.dotProduct(kright), vworld.dotProduct(kup),
                     vworld.dotProduct(kfwd));
    m_speed = vlocal.Z;
    const bool grounded = kart->isOnGround();
    float yaw_rate = 0.0f;
    if (kart->getBody())
        yaw_rate = (float)kart->getBody()->getAngularVelocity().y();
    m_yaw_rate = yaw_rate;
    if (m_have_prev)
    {
        float inv = 1.0f / dt;
        float a_long = (vlocal.Z - m_prev_vel_local.Z) * inv;
        // centripetal acceleration from yaw rate is smoother than dv/dt
        float a_lat = -yaw_rate * vlocal.Z;
        float dvy = (vworld.Y - m_prev_vy) * inv;
        // low-pass the accelerations so a single physics tick is not a jerk
        const float k = std::min(1.0f, dt * 8.0f);
        m_accel_long += (a_long - m_accel_long) * k;
        m_accel_lat += (a_lat - m_accel_lat) * k;

        // landing / collision: sudden vertical or longitudinal change
        float vy_change = vworld.Y - m_prev_vy;
        if (grounded && !m_prev_grounded && m_prev_vy < -2.0f)
        {
            m_bump_vy += m_prev_vy * 0.35f;                 // compress
            m_impact = std::max(m_impact, std::min(1.0f, -m_prev_vy / 12.0f));
        }
        else if (std::fabs(vy_change) > 1.2f && grounded)
        {
            m_bump_vy += vy_change * 0.25f;                 // curb / bump
        }
        float dlong = vlocal.Z - m_prev_vel_local.Z;
        if (dlong < -4.0f)   // a sudden loss of speed that brakes can't do
            m_impact = std::max(m_impact, std::min(1.0f, -dlong / 14.0f));
        (void)dvy;
    }
    m_prev_vel_local = vlocal;
    m_prev_vy = vworld.Y;
    m_prev_grounded = grounded;
    m_grounded = grounded;
    m_have_prev = true;

    // ---- terrain roughness (off-road, bumpy materials) --------------------
    float rough = 0.0f;
    const Material* mat = kart->getMaterial();
    if (mat && grounded)
        rough = std::max(0.0f, 1.0f - mat->getMaxSpeedFraction());
    rough *= std::min(1.0f, std::fabs(vlocal.Z) / 12.0f);
    m_roughness += (rough - m_roughness) * std::min(1.0f, dt * 6.0f);

    // ---- spring-damper vertical bump -------------------------------------
    m_noise_t += dt;
    const float w = Tuning::BUMP_OMEGA, z = Tuning::BUMP_ZETA;
    // off-road buzz: deterministic pseudo noise, amplitude ~ roughness
    float buzz = (sinf(m_noise_t * 71.0f) + 0.6f * sinf(m_noise_t * 113.0f + 1.7f))
                 * m_roughness * 0.35f;
    float acc = -w * w * m_bump_y - 2.0f * z * w * m_bump_vy + buzz * w * 2.0f;
    m_bump_vy += acc * dt;
    m_bump_y += m_bump_vy * dt;
    m_bump_y = std::max(-Tuning::BUMP_MAX_Y, std::min(Tuning::BUMP_MAX_Y, m_bump_y));
    m_bump_y_scaled = m_bump_y * rigScale();

    // ---- dynamic cabin tilt ------------------------------------------------
    float target_pitch = -m_accel_long * Tuning::PITCH_PER_ACCEL;
    float target_roll = m_accel_lat * Tuning::ROLL_PER_ACCEL;
    target_pitch = std::max(-Tuning::MAX_TILT_DEG, std::min(Tuning::MAX_TILT_DEG, target_pitch));
    target_roll = std::max(-Tuning::MAX_TILT_DEG, std::min(Tuning::MAX_TILT_DEG, target_roll));
    const float kt = std::min(1.0f, dt * 5.0f);
    m_pitch_dyn += (target_pitch - m_pitch_dyn) * kt;
    m_roll_dyn += (target_roll - m_roll_dyn) * kt;

    // ---- comfort frame: horizon locked ... full kart orientation ----------
    const float follow_pr = level == 0 ? 0.0f : (level == 1 ? 0.25f :
                            (level == 2 ? 0.5f : 1.0f));
    vector3df fwd_flat = safeNormalized(vector3df(kfwd.X, 0, kfwd.Z),
                                        vector3df(0, 0, 1));
    vector3df fwd = safeNormalized(fwd_flat * (1.0f - follow_pr) + kfwd * follow_pr,
                                   fwd_flat);
    vector3df up = safeNormalized(vector3df(0, 1, 0) * (1.0f - follow_pr) +
                                  kup * follow_pr, vector3df(0, 1, 0));
    vector3df right = safeNormalized(up.crossProduct(fwd), kright);
    up = safeNormalized(fwd.crossProduct(right), up);
    if (scale > 0.0f)
    {
        fwd = rotateAbout(fwd, right, -m_pitch_dyn * scale * DEG);
        up = rotateAbout(up, right, -m_pitch_dyn * scale * DEG);
        up = rotateAbout(up, fwd, m_roll_dyn * scale * DEG);
        right = safeNormalized(up.crossProduct(fwd), right);
    }
    m_right = right;
    m_up = up;
    m_fwd = fwd;

    // Vertical stabilisation of the origin: heavy smoothing when comfort is
    // set to Off/Low, so graphical jump offsets and jolts do not shake the
    // head. Full leaves the raw node position.
    if (!m_valid && m_origin_y_filtered == 0.0f)
        m_origin_y_filtered = origin.Y;
    static const float taus[4] = { 0.40f, 0.14f, 0.06f, 0.0f };
    const float tau = taus[std::max(0, std::min(3, level))];
    if (tau > 0.0f)
        m_origin_y_filtered += (origin.Y - m_origin_y_filtered) *
                               std::min(1.0f, dt / tau);
    else
        m_origin_y_filtered = origin.Y;
    // never let the filter run away on teleports/rescues
    if (std::fabs(m_origin_y_filtered - origin.Y) > 1.5f)
        m_origin_y_filtered = origin.Y;
    origin.Y = m_origin_y_filtered;
    m_origin = origin;

    // eye anchor follows the live seat height setting unless overridden
    m_valid = true;

    // ---- head yaw relative to kart heading (seat space is aligned) --------
    Pose head = vr->getSeatRelativeHead();
    m_head_yaw_deg = atan2f(head.fwd.X, head.fwd.Z) / DEG;
    const float thr = UserConfigParams::m_vr_lookback_yaw;
    const float ay = std::fabs(m_head_yaw_deg);
    if (ay > thr)
        m_looking_back = true;
    else if (ay < thr - Tuning::LOOKBACK_HYST)
        m_looking_back = false;
}   // update

// ----------------------------------------------------------------------------
Pose VRCamera::seatToWorld(const Pose& s) const
{
    Pose o;
    const vector3df anchor = m_eye_local + vector3df(0, m_bump_y_scaled, 0);
    o.pos = cockpitToWorld(anchor + s.pos);
    o.right = cockpitDirToWorld(s.right);
    o.up = cockpitDirToWorld(s.up);
    o.fwd = cockpitDirToWorld(s.fwd);
    return o;
}   // seatToWorld

// ----------------------------------------------------------------------------
void VRCamera::getEyeCamera(int eye, bool flip, vector3df& pos, vector3df& target,
                            vector3df& up) const
{
    Pose e = VRManager::get()->getSeatRelativeEye(eye);
    if (flip)
    {
        // 180 degrees about the vertical axis (dedicated look-back button)
        auto f = [](const vector3df& v) { return vector3df(-v.X, v.Y, -v.Z); };
        e.pos = f(e.pos);
        e.right = f(e.right);
        e.up = f(e.up);
        e.fwd = f(e.fwd);
    }
    Pose w = seatToWorld(e);
    pos = w.pos;
    target = w.pos + w.fwd;
    up = w.up;

    // Developer aid for --vr-sim: look at the cockpit from outside to inspect
    // the avatar (STK_VR_SIM_THIRD="side,height,back" in metres, default
    // a three-quarter view from behind).
    static const char* third = getenv("STK_VR_SIM_THIRD");
    if (third && VRManager::get() && VRManager::get()->isSim())
    {
        float sx = 0.9f, sy = 0.9f, sz = -1.1f;
        sscanf(third, "%f,%f,%f", &sx, &sy, &sz);
        const vector3df centre = cockpitToWorld(vector3df(0, m_height * 0.5f, 0));
        pos = centre + m_right * sx + m_up * sy + m_fwd * sz +
              m_right * (eye == 0 ? -0.032f : 0.032f);
        target = centre;
        up = vector3df(0, 1, 0);
    }
}   // getEyeCamera

}   // namespace VR

#endif   // ENABLE_OPENXR
