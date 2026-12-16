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

#include "vr/vr_wheel.hpp"

#include "config/user_config.hpp"
#include "karts/abstract_kart.hpp"
#include "karts/controller/kart_control.hpp"
#include "karts/max_speed.hpp"
#include "karts/skidding.hpp"
#include "utils/log.hpp"
#include "vr/vr_avatar.hpp"
#include "vr/vr_camera.hpp"
#include "vr/vr_manager.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

using irr::core::vector3df;

namespace VR
{
VRWheel* VRWheel::s_instance = NULL;
static const float PI_F = 3.14159265358979f;
static const float RAD2DEG = 180.0f / PI_F;

void VRWheel::create() { if (!s_instance) s_instance = new VRWheel(); }
void VRWheel::destroy() { delete s_instance; s_instance = NULL; }

bool VRWheel::isWheelMode() const
{
    return UserConfigParams::m_vr_steering_mode == 0;
}

// ----------------------------------------------------------------------------
irr::core::vector3df VRWheel::rimPoint(float deg) const
{
    const float a = deg / RAD2DEG;
    return m_center + (m_right * cosf(a) + m_up * sinf(a)) * m_radius -
           m_anchor;
}   // rimPoint

// ----------------------------------------------------------------------------
void VRWheel::update(float dt, const AbstractKart* kart)
{
    VRCamera* cam = VRCamera::get();
    VRInput* in = VRInput::get();
    m_valid = false;
    if (!cam || !cam->isValid() || !in || !kart || dt <= 0.0f)
        return;

    // ---- wheel frame, in kart-local cockpit space --------------------------
    // Hands (seat space) and wheel are compared in this space only, so neither
    // slopes nor turns of the track can move one against the other.
    const float k = rigScale();
    m_anchor = cam->getEyeAnchorLocal();
    vector3df center;
    float radius = 0.0f;
    m_has_kart_wheel = VRAvatar::get() &&
                       VRAvatar::get()->getSteeringWheel(center, radius) &&
                       center.Z > m_anchor.Z &&
                       (center - m_anchor).getLength() < 0.8f;
    if (m_has_kart_wheel)
        radius = std::max(0.09f, std::min(0.18f, radius));
    else
    {
        center = m_anchor + vector3df(0, -Tuning::WHEEL_DOWN,
                                      Tuning::WHEEL_FWD) * k;
        radius = Tuning::WHEEL_RADIUS * k;
    }
    m_center = center;
    m_radius = radius;
    m_horn_radius = std::min(Tuning::HORN_RADIUS * k,
                             std::max(0.06f * k, 0.75f * radius));
    // the column is tilted so that the disc faces the driver
    vector3df n = m_anchor - center;
    if (n.getLengthSQ() < 1e-6f)
        n = vector3df(0, 0, -1);
    n.normalize();
    m_normal = n;
    m_right = vector3df(1, 0, 0) - n * n.X;
    m_right.normalize();
    // (right x normal) is "up the disc" in this left handed space
    m_up = m_right.crossProduct(n);
    m_up.normalize();
    if (m_up.Y < 0.0f)
        m_up = -m_up;
    m_valid = true;

    updateHorn(dt, kart);

    const float lock = std::max(30.0f, (float)UserConfigParams::m_vr_wheel_lock);
    const float dz = std::min(lock * 0.5f, (float)UserConfigParams::m_vr_wheel_deadzone);

    if (!isWheelMode())
    {
        // joystick steering: the wheel just centres, steer comes from the stick
        m_angle = 0.0f;
        m_steer = 0.0f;
        for (int h = 0; h < NUM_HANDS; h++)
            m_grabbed[h] = false;
        updateHaptics(dt, kart);
        return;
    }

    // ---- grabbing + rotating ---------------------------------------------
    float delta_sum = 0.0f;
    int grabbing = 0;
    for (int h = 0; h < NUM_HANDS; h++)
    {
        const HandState& hs = in->hand(h);
        if (!hs.tracked)
        {
            m_grabbed[h] = false;
            continue;
        }
        const vector3df d = m_anchor + hs.seat.pos - m_center;
        const float dn = d.dotProduct(m_normal);
        // position on the disc plane
        const float x = d.dotProduct(m_right), y = d.dotProduct(m_up);
        const float r = sqrtf(x * x + y * y);
        const float theta = atan2f(y, x);
        const bool near_ring = std::fabs(dn) < 0.14f * k &&
            std::fabs(r - m_radius) < Tuning::WHEEL_GRAB_RADIUS * k;

        if (!m_grabbed[h] && hs.grip > Tuning::GRAB_ON && near_ring)
        {
            m_grabbed[h] = true;
            m_prev_theta[h] = theta;
            in->applyHaptic(h, 0.45f, 0.05f);          // grab tick
        }
        else if (m_grabbed[h] && hs.grip < Tuning::GRAB_OFF)
        {
            m_grabbed[h] = false;
            in->applyHaptic(h, 0.2f, 0.035f);          // release tick
        }
        if (m_grabbed[h])
        {
            float dtheta = theta - m_prev_theta[h];
            while (dtheta > PI_F) dtheta -= 2.0f * PI_F;
            while (dtheta < -PI_F) dtheta += 2.0f * PI_F;
            m_prev_theta[h] = theta;
            // theta grows counter-clockwise (x right, y up as the driver sees
            // the wheel); turning it clockwise steers right. A hand passing
            // through the hub has no meaningful angle.
            if (r > m_radius * 0.3f)
            {
                delta_sum += -dtheta * RAD2DEG;
                grabbing++;
            }
        }
    }
    if (grabbing > 0)
    {
        m_angle += (delta_sum / (float)grabbing) *
                   std::max(0.1f, (float)UserConfigParams::m_vr_wheel_sensitivity);
        m_angle = std::max(-lock * 1.15f, std::min(lock * 1.15f, m_angle));
    }
    else if (!isAnyHandGrabbing())
    {
        // smooth spring back to centre
        m_angle *= std::max(0.0f, 1.0f - 6.0f * dt);
        const float step = Tuning::WHEEL_RETURN_SPEED * 0.25f * dt;
        if (std::fabs(m_angle) <= step) m_angle = 0.0f;
        else m_angle -= (m_angle > 0 ? step : -step);
    }

    // ---- wheel angle -> analog steer with deadzone ------------------------
    float target = 0.0f;
    const float a = std::fabs(m_angle);
    if (a > dz)
        target = (a - dz) / std::max(1.0f, lock - dz);
    target = std::min(1.0f, target) * (m_angle < 0 ? -1.0f : 1.0f);
    m_steer += (target - m_steer) * std::min(1.0f, dt * 30.0f);

    // detent ticks while turning
    if (grabbing > 0 &&
        std::fabs(m_angle - m_last_tick_angle) >= Tuning::WHEEL_TICK_DEG)
    {
        m_last_tick_angle = m_angle;
        for (int h = 0; h < NUM_HANDS; h++)
            if (m_grabbed[h])
                in->applyHaptic(h, 0.12f, 0.015f);
    }
    updateHaptics(dt, kart);
}   // update

// ----------------------------------------------------------------------------
/** A hand entering the pad in the middle of the wheel honks: haptic pulse and
 *  the kart's normal horn sound, locally only (no grip needed). */
void VRWheel::updateHorn(float dt, const AbstractKart* kart)
{
    VRInput* in = VRInput::get();
    const float depth = Tuning::HORN_DEPTH * rigScale();
    m_horn_wait = std::max(0.0f, m_horn_wait - dt);
    for (int h = 0; h < NUM_HANDS; h++)
    {
        const HandState& hs = in->hand(h);
        if (!hs.tracked)
        {
            m_in_horn[h] = true;    // don't honk when tracking comes back
            continue;
        }
        const vector3df d = m_anchor + hs.seat.pos - m_center;
        const float dn = std::fabs(d.dotProduct(m_normal));
        const float r = (d - m_normal * d.dotProduct(m_normal)).getLength();
        if (r < m_horn_radius && dn < depth)
        {
            if (m_grabbed[h])
                continue;       // still holding the wheel: decide later
            if (!m_in_horn[h] && m_horn_wait <= 0.0f)
            {
                m_horn_wait = Tuning::HORN_COOLDOWN;
                in->applyHaptic(h, 0.9f, 0.08f, 180.0f);
                // Plays the horn on this machine only; no packet is sent.
                const_cast<AbstractKart*>(kart)->beep();
                Log::info("VRWheel", "Honk (%s hand)", h == HAND_LEFT ?
                          "left" : "right");
            }
            m_in_horn[h] = true;
        }
        else if (r > m_horn_radius * 1.25f || dn > depth * 1.25f)
            m_in_horn[h] = false;
    }
}   // updateHorn

// ----------------------------------------------------------------------------
/** Terrain, drift, boost, collision and lock feedback. Everything is derived
 *  from read-only kart state; hands holding the wheel feel the wheel, others
 *  feel the cockpit. */
void VRWheel::updateHaptics(float dt, const AbstractKart* kart)
{
    VRInput* in = VRInput::get();
    VRCamera* cam = VRCamera::get();
    if (!in || !cam)
        return;
    const bool wheel_mode = isWheelMode();
    auto target = [&](int h) { return !wheel_mode || m_grabbed[h]; };
    m_haptic_clock += dt;

    // continuous layer, refreshed ~25 times per second
    if (m_haptic_clock >= 0.04f)
    {
        m_haptic_clock = 0.0f;
        float amp = 0.0f;

        // off-road / rough terrain
        amp = std::max(amp, 0.45f * cam->getRoughness());

        // drifting rumble while a skid is being built up
        const Skidding* skid = kart->getSkidding();
        if (skid && (skid->getSkidState() == Skidding::SKID_ACCUMULATE_LEFT ||
                     skid->getSkidState() == Skidding::SKID_ACCUMULATE_RIGHT) &&
            cam->getSpeed() > 4.0f)
            amp = std::max(amp, 0.18f + (skid->getSkidBonusReady() ? 0.15f : 0.0f));

        // boosts (zipper / nitro / skid bonus): strong at the start, then soft
        const bool boosting =
            kart->getSpeedIncreaseTicksLeft(MaxSpeed::MS_INCREASE_ZIPPER) > 0 ||
            kart->getSpeedIncreaseTicksLeft(MaxSpeed::MS_INCREASE_NITRO) > 0 ||
            kart->getSpeedIncreaseTicksLeft(MaxSpeed::MS_INCREASE_SKIDDING) > 0 ||
            kart->getSpeedIncreaseTicksLeft(MaxSpeed::MS_INCREASE_RED_SKIDDING) > 0;
        if (boosting)
            amp = std::max(amp, m_boost_prev > 0.5f ? 0.14f : 0.55f);
        m_boost_prev = boosting ? 1.0f : 0.0f;

        // steering resistance at full lock
        const float lock = std::max(30.0f, (float)UserConfigParams::m_vr_wheel_lock);
        float wheel_amp = 0.0f;
        if (wheel_mode && std::fabs(m_angle) >= lock - 2.0f)
            wheel_amp = 0.28f;

        for (int h = 0; h < NUM_HANDS; h++)
            if (target(h))
                in->applyHaptic(h, std::max(amp, wheel_amp), 0.05f);
    }

    // one-shot: collisions and hard landings
    const float impact = cam->consumeImpact();
    if (impact > 0.05f)
        for (int h = 0; h < NUM_HANDS; h++)
            in->applyHaptic(h, 0.35f + 0.65f * impact, 0.12f, 120.0f);
}   // updateHaptics

// ----------------------------------------------------------------------------
void VRWheel::draw(const GL::EyeMatrices& m)
{
    VRCamera* cam = VRCamera::get();
    if (!m_valid || m_has_kart_wheel || !cam || !cam->isValid())
        return;     // karts with their own steering wheel animate it already
    const vector3df center = cam->cockpitToWorld(m_center);
    const vector3df normal = cam->cockpitDirToWorld(m_normal);
    const vector3df right = cam->cockpitDirToWorld(m_right);
    const vector3df up = cam->cockpitDirToWorld(m_up);
    typedef GL::MeshVertex MV;
    std::vector<MV> v;
    std::vector<unsigned short> idx;
    auto box = [&](const vector3df& c, const vector3df& hx, const vector3df& hy,
                   const vector3df& hz)
    {
        static const int quad[6][4] = {
            { 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 },
            { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };
        vector3df corner[8];
        for (int i = 0; i < 8; i++)
            corner[i] = c + hx * ((i & 1) ? 1.f : -1.f) +
                        hy * ((i & 2) ? 1.f : -1.f) + hz * ((i & 4) ? 1.f : -1.f);
        const vector3df normals[6] = { -hz, hz, -hy, hy, -hx, hx };
        for (int f = 0; f < 6; f++)
        {
            vector3df nn = normals[f];
            nn.normalize();
            const unsigned short base = (unsigned short)v.size();
            for (int k = 0; k < 4; k++)
            {
                const vector3df& p = corner[quad[f][k]];
                v.push_back({ p.X, p.Y, p.Z, nn.X, nn.Y, nn.Z });
            }
            const unsigned short q[6] = { 0, 1, 2, 0, 2, 3 };
            for (int k = 0; k < 6; k++)
                idx.push_back(base + q[k]);
        }
    };
    // rotate the wheel by the current angle (clockwise positive)
    const float ang = -m_angle * PI_F / 180.0f;
    const float c = cosf(ang), s = sinf(ang);
    const vector3df ax = right * c + up * s;          // rotated right axis
    const vector3df ay = up * c - right * s;          // rotated up axis
    const int segs = 28;
    const float k = rigScale();
    const float R = m_radius, rim = 0.016f * k;
    for (int i = 0; i < segs; i++)
    {
        const float a0 = 2.0f * PI_F * i / segs, a1 = 2.0f * PI_F * (i + 1) / segs;
        const vector3df p0 = center + ax * (cosf(a0) * R) + ay * (sinf(a0) * R);
        const vector3df p1 = center + ax * (cosf(a1) * R) + ay * (sinf(a1) * R);
        const vector3df mid = (p0 + p1) * 0.5f;
        vector3df tangent = p1 - p0;
        const float len = tangent.getLength();
        tangent /= len;
        const vector3df radial = (mid - center).normalize();
        box(mid, tangent * (len * 0.55f), radial * rim, normal * rim);
    }
    for (int k = 0; k < 3; k++)           // three spokes
    {
        const float a = PI_F * (0.5f + 2.0f * k / 3.0f);
        const vector3df dir = ax * cosf(a) + ay * sinf(a);
        const vector3df side = normal.crossProduct(dir);
        box(center + dir * (R * 0.5f), dir * (R * 0.5f), side * (0.008f * k),
            normal * (0.008f * k));
    }
    const float pad = m_horn_radius * 0.6f;
    box(center, ax * pad, ay * (pad * 0.75f), normal * (0.022f * k));  // horn
    static const float col[3] = { 0.60f, 0.16f, 0.14f };
    GL::drawMesh(m, irr::core::matrix4(), v.data(), (unsigned)v.size(),
                 idx.data(), (unsigned)idx.size(), col);
}   // draw

}   // namespace VR

#endif   // ENABLE_OPENXR
