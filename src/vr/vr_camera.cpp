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
#include "utils/log.hpp"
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
        m_comfort.reset();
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

    // ---- the visual chassis -----------------------------------------------
    // Exactly the transform the kart model is drawn with this frame
    // (Kart::updateGraphics: smoothed physics, slope pitch and roll, lean,
    // drift yaw and the hop). The cockpit is rigidly attached to it: any
    // filtering here would move the head through the bodywork.
    irr::scene::ISceneNode* node = kart->getNode();
    if (!node)
        return;
    node->updateAbsolutePosition();
    const irr::core::matrix4& nm = node->getAbsoluteTransformation();
    const vector3df right = safeNormalized(vector3df(nm[0], nm[1], nm[2]),
                                           vector3df(1, 0, 0));
    const vector3df up = safeNormalized(vector3df(nm[4], nm[5], nm[6]),
                                        vector3df(0, 1, 0));
    const vector3df fwd = safeNormalized(vector3df(nm[8], nm[9], nm[10]),
                                         vector3df(0, 0, 1));
    m_right = right;
    m_up = up;
    m_fwd = fwd;
    m_origin = nm.getTranslation();

    // ---- kinematics in kart space ----------------------------------------
    const Vec3& vel = kart->getVelocity();
    vector3df vworld((float)vel.x(), (float)vel.y(), (float)vel.z());
    vector3df vlocal(vworld.dotProduct(right), vworld.dotProduct(up),
                     vworld.dotProduct(fwd));
    m_speed = vlocal.Z;
    const bool grounded = kart->isOnGround();
    float yaw_rate = 0.0f;
    if (kart->getBody())
        yaw_rate = (float)kart->getBody()->getAngularVelocity().y();
    m_yaw_rate = yaw_rate;
    if (m_have_prev)
    {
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
    // Optional extra jolt on top of the locked cockpit (off by default).
    m_bump_y_scaled = UserConfigParams::m_vr_shake_fx ? 0.0f :
        m_bump_y * rigScale() * comfortScale(UserConfigParams::m_vr_bumps);

    const vector3df anchor =
        cockpitToWorld(m_eye_local + vector3df(0, m_bump_y_scaled, 0));
    m_view = m_comfort.update(dt, vworld, kart->getKartAnimation() != NULL,
                              m_right, m_up, m_fwd, m_origin, anchor);
    m_view_anchor = anchor + m_view.offset;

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

    // Developer aid: how far the eye anchor is from where the chassis says it
    // should be, and the chassis attitude, once a second.
    static const bool debug = getenv("STK_VR_DEBUG_CAMERA") != NULL;
    if (debug)
    {
        static float wait = 0.0f, worst = 0.0f, hop = 0.0f;
        irr::core::matrix4 inverse;
        nm.getInverse(inverse);
        vector3df local = getEyeAnchorWorld();
        inverse.transformVect(local);
        const vector3df scale = node->getScale();
        local *= scale;
        worst = std::max(worst, (local - m_eye_local).getLength());
        hop = std::max(hop, m_origin.Y -
                       (float)kart->getSmoothedTrans().getOrigin().y());
        // how far the comfort options take the view off the chassis
        static float tilt = 0.0f, lift = 0.0f;
        tilt = std::max(tilt, std::acos(std::max(-1.0f, std::min(1.0f,
                        m_view.up.dotProduct(m_up)))) / DEG);
        lift = std::max(lift, std::fabs(m_view.offset.Y));
        wait += dt;
        if (wait >= 1.0f)
        {
            Log::info("VRCamera", "anchor error %.5f m, pitch %.1f deg, "
                      "node above physics %.3f m, speed %.1f", worst,
                      asinf(std::max(-1.0f, std::min(1.0f, fwd.Y))) / DEG,
                      hop, m_speed);
            Log::info("VRCamera", "view: roll %.1f pitch %.1f deg vs chassis "
                      "up %.1f deg, offset %.3f m, blink %.2f",
                      std::atan2(m_view.right.Y, m_view.up.Y) / DEG,
                      asinf(std::max(-1.0f, std::min(1.0f,
                            m_view.forward.Y))) / DEG,
                      tilt, lift, m_comfort.getBlink());
            tilt = lift = 0.0f;
            wait = worst = 0.0f;
            hop = -10.0f;
        }
    }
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
    auto view = [this](const vector3df& v)
    { return m_view.right * v.X + m_view.up * v.Y + m_view.forward * v.Z; };
    pos = m_view_anchor + view(e.pos);
    target = pos + view(e.fwd);
    up = view(e.up);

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
