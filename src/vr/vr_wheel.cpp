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
#include "vr/vr_hooks.hpp"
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
bool VRWheel::setMount(const vector3df& centre, const vector3df& eye,
                       float radius, float scale)
{
    const bool moved = !m_valid ||
        centre.getDistanceFrom(m_center) > 0.01f ||
        eye.getDistanceFrom(m_anchor) > 0.01f ||
        std::fabs(radius - m_radius) > 0.005f ||
        std::fabs(scale - m_scale) > 0.001f;
    if (!moved)
        return false;       // keep the frame exactly as anchored
    m_anchor = eye;
    m_center = centre;
    m_radius = radius;
    m_scale = scale;
    m_horn_radius = std::min(Tuning::HORN_RADIUS * scale,
                             std::max(0.06f * scale, 0.75f * radius));
    // the column is tilted so that the disc faces the driver
    vector3df n = eye - centre;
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
    return true;
}   // setMount

// ----------------------------------------------------------------------------
WheelTrack::Hand VRWheel::projectHand(const vector3df& local, bool tracked,
                                      float grip) const
{
    WheelTrack::Hand h;
    h.tracked = tracked;
    h.grip = grip;
    const vector3df d = local - m_center;
    h.x = d.dotProduct(m_right);
    h.y = d.dotProduct(m_up);
    const float r = sqrtf(h.x * h.x + h.y * h.y);
    h.reachable = std::fabs(d.dotProduct(m_normal)) < 0.14f * m_scale &&
        std::fabs(r - m_radius) < Tuning::WHEEL_GRAB_RADIUS * m_scale;
    return h;
}   // projectHand

// ----------------------------------------------------------------------------
int VRWheel::solve(const WheelTrack::Hand hand[NUM_HANDS], float dt,
                   float lock, float sensitivity, float deadzone)
{
    WheelTrack::Config c;
    c.lock_deg = lock;
    c.sensitivity = sensitivity;
    c.grab_on = Tuning::GRAB_ON;
    c.grab_off = Tuning::GRAB_OFF;
    c.release_delay = Tuning::RELEASE_DELAY;
    c.min_radius = Tuning::WHEEL_MIN_RADIUS * m_scale;
    c.return_speed = Tuning::WHEEL_RETURN_SPEED;
    const int event = m_track.step(hand, dt, c);
    m_angle = m_track.angle();

    // wheel angle -> analog steer, with the user's deadzone
    float target = 0.0f;
    const float a = std::fabs(m_angle);
    if (a > deadzone)
        target = (a - deadzone) / std::max(1.0f, lock - deadzone);
    target = std::min(1.0f, target) * (m_angle < 0 ? -1.0f : 1.0f);
    m_steer += (target - m_steer) * std::min(1.0f, dt * 30.0f);
    if (std::fabs(target - m_steer) < 0.0005f)
        m_steer = target;
    return event;
}   // solve

// ----------------------------------------------------------------------------
void VRWheel::release(const char* why)
{
    if (isDebug() && (isAnyHandGrabbing() || m_angle != 0.0f))
        Log::info("VRWheel", "reset to centre (%s), was %.1f deg", why, m_angle);
    m_track.reset();
    m_angle = m_steer = 0.0f;
}   // release

// ----------------------------------------------------------------------------
void VRWheel::update(float dt, const AbstractKart* kart)
{
    VRCamera* cam = VRCamera::get();
    VRInput* in = VRInput::get();
    VRManager* vr = VRManager::get();
    if (!cam || !cam->isValid() || !in || !vr || !kart || dt <= 0.0f)
        return;

    // ---- the mount, in kart-local cockpit space ---------------------------
    // Hands (seat space) and wheel are compared in this space only, so neither
    // slopes nor turns of the track can move one against the other.
    const float k = rigScale();
    const vector3df eye = cam->getEyeAnchorLocal();
    vector3df center;
    float radius = 0.0f;
    m_has_kart_wheel = VRAvatar::get() &&
                       VRAvatar::get()->getSteeringWheel(center, radius) &&
                       center.Z > eye.Z && (center - eye).getLength() < 0.8f;
    if (m_has_kart_wheel)
        radius = std::max(0.09f, std::min(0.18f, radius));
    else
    {
        center = eye + vector3df(0, -Tuning::WHEEL_DOWN, Tuning::WHEEL_FWD) * k;
        radius = Tuning::WHEEL_RADIUS * k;
    }
    // anything that moves the hands against the mount ends the grab
    const int mode = UserConfigParams::m_vr_steering_mode;
    const char* why = NULL;
    if (setMount(center, eye, radius, k))
        why = "wheel or seat moved";
    if (vr->getRecenterCount() != m_for_recenter)
        why = "recentred";
    if (kart != m_for_kart)
        why = "new kart";
    if (mode != m_for_mode)
        why = "steering mode changed";
    m_for_recenter = vr->getRecenterCount();
    m_for_kart = kart;
    m_for_mode = mode;
    if (why)
        release(why);

    updateHorn(dt, kart);

    const float lock = std::max(30.0f, (float)UserConfigParams::m_vr_wheel_lock);
    const float dz = std::min(lock * 0.5f,
                              (float)UserConfigParams::m_vr_wheel_deadzone);
    if (!isWheelMode())
    {
        // stick steering: the hands play no part, the wheel shows the stick
        m_track.reset();
        m_steer = 0.0f;
        m_angle = in->stickSteer() * lock;
        updateHaptics(dt, kart);
        return;
    }

    // ---- grabbing + rotating ----------------------------------------------
    WheelTrack::Hand hand[NUM_HANDS];
    bool held[NUM_HANDS];
    for (int h = 0; h < NUM_HANDS; h++)
    {
        const HandState& hs = in->hand(h);
        hand[h] = projectHand(m_anchor + hs.seat.pos, hs.tracked, hs.grip);
        held[h] = m_track.isHeld(h);
    }
    const float sens = std::max(0.1f,
                           (float)UserConfigParams::m_vr_wheel_sensitivity);
    const int event = solve(hand, dt, lock, sens, dz);
    for (int h = 0; h < NUM_HANDS; h++)
        if (held[h] != m_track.isHeld(h))
            in->applyHaptic(h, held[h] ? 0.2f : 0.45f, held[h] ? 0.035f : 0.05f);
    if (isDebug() && event != WheelTrack::NOTHING)
    {
        static const char* names[4] = { "none", "left", "right", "both" };
        Log::info("VRWheel", "%s: hands %s, wheel %.1f deg (unclamped %.1f)%s",
                  (event & WheelTrack::ANCHORED) ? "anchor" : "hands changed",
                  names[m_track.hands()], m_angle, m_track.unclamped(),
                  (event & WheelTrack::ANCHORED) ? "" : ", waiting");
    }

    // detent ticks while turning
    if (isAnyHandGrabbing() &&
        std::fabs(m_angle - m_last_tick_angle) >= Tuning::WHEEL_TICK_DEG)
    {
        m_last_tick_angle = m_angle;
        for (int h = 0; h < NUM_HANDS; h++)
            if (isGrabbed(h))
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
            if (isGrabbed(h))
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
    auto target = [&](int h) { return !wheel_mode || isGrabbed(h); };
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

// ----------------------------------------------------------------------------
namespace
{
/** Feeds synthetic hand paths through a VRWheel, as the game would. */
struct WheelDriver
{
    VRWheel wheel;
    vector3df eye, centre, right, up;
    float radius, angle[NUM_HANDS] = { 180.0f, 0.0f };   // counter clockwise
    float radial[NUM_HANDS];
    float grip[NUM_HANDS] = { 0.0f, 0.0f };
    bool tracked[NUM_HANDS] = { true, true };
    float lock = 115.0f, sensitivity = 1.0f, clock = 0.0f;

    WheelDriver(float r, float sens) : radius(r), sensitivity(sens)
    {
        eye = vector3df(0.0f, 0.55f, 0.0f);
        centre = vector3df(0.0f, 0.29f, 0.18f);
        wheel.setMount(centre, eye, radius, 1.0f);
        radial[0] = radial[1] = radius;
        vector3df n = eye - centre;
        n.normalize();
        right = vector3df(1, 0, 0);
        up = right.crossProduct(n);
        up.normalize();
        if (up.Y < 0) up = -up;
    }
    void frame()
    {
        clock += 1.0f / 90.0f;
        WheelTrack::Hand hand[NUM_HANDS];
        for (int h = 0; h < NUM_HANDS; h++)
        {
            const float a = angle[h] * PI_F / 180.0f;
            vector3df p = centre + right * (cosf(a) * radial[h]) +
                          up * (sinf(a) * radial[h]);
            // the kart yaws, pitches and rolls wildly: turn the hand into its
            // frame and back, as a solver depending on it would see it. (No
            // translation: far from the origin float rounding alone moves a
            // hand by a few hundredths of a degree, and the real solver never
            // sees world coordinates.)
            irr::core::matrix4 kart;
            kart.setRotationDegrees(vector3df(40.0f * sinf(clock * 7.0f),
                clock * 400.0f, 30.0f * sinf(clock * 11.0f)));
            irr::core::matrix4 back;
            kart.getInverse(back);
            kart.transformVect(p);
            back.transformVect(p);
            hand[h] = wheel.projectHand(p, tracked[h], grip[h]);
        }
        wheel.solve(hand, 1.0f / 90.0f, lock, sensitivity, 3.0f);
    }
    void hold(int frames) { for (int i = 0; i < frames; i++) frame(); }
    /** Turns the hands in `mask` clockwise by `deg` over `frames`. */
    void turn(int mask, float deg, int frames = 90)
    {
        for (int i = 0; i < frames; i++)
        {
            for (int h = 0; h < NUM_HANDS; h++)
                if (mask & (1 << h))
                    angle[h] -= deg / frames;
            frame();
        }
    }
    void take(int mask) { for (int h = 0; h < NUM_HANDS; h++)
                              if (mask & (1 << h)) grip[h] = 0.9f; frame(); }
};

bool centred(const char* what, const VRWheel& w)
{
    const bool ok = std::fabs(w.getAngleDeg()) < 0.01f &&
                    std::fabs(w.getSteer()) < 0.001f;
    Log::info("VRWheelTest", "%s %-52s angle %8.4f steer %8.5f",
              ok ? "PASS" : "FAIL", what, w.getAngleDeg(), w.getSteer());
    return ok;
}
bool expect(const char* what, float got, float want, float tolerance)
{
    const bool ok = std::fabs(got - want) <= tolerance;
    Log::info("VRWheelTest", "%s %-52s got %8.2f want %8.2f",
              ok ? "PASS" : "FAIL", what, got, want);
    return ok;
}
}   // anonymous

bool VRWheel::selfTest()
{
    bool ok = true;
    static const float radii[2] = { 0.09f, 0.15f };
    for (float radius : radii)
    {
        for (int mask = 1; mask <= 3; mask++)
            for (int dir = 1; dir >= -1; dir -= 2)
            {
                char name[80];
                WheelDriver d(radius, 1.0f);
                d.take(mask);
                d.turn(mask, 220.0f * dir);
                d.hold(200);
                snprintf(name, sizeof(name), "r%.2f hands %d: at the lock after %+d",
                         radius, mask, 220 * dir);
                ok &= expect(name, d.wheel.getAngleDeg(), 115.0f * dir, 0.01f);
                d.turn(mask, -220.0f * dir);
                d.hold(100);
                snprintf(name, sizeof(name), "r%.2f hands %d: back from %+d",
                         radius, mask, 220 * dir);
                ok &= centred(name, d.wheel);
                d.turn(mask, -220.0f * dir);
                d.turn(mask, 440.0f * dir);
                d.turn(mask, -220.0f * dir);
                d.hold(100);
                snprintf(name, sizeof(name), "r%.2f hands %d: lock to lock and home",
                         radius, mask);
                ok &= centred(name, d.wheel);
            }
    }
    {   // thousands of frames of sawing at the wheel
        WheelDriver d(0.09f, 1.5f);
        d.take(3);
        for (int i = 0; i < 100; i++) { d.turn(3, 173.0f, 37); d.turn(3, -173.0f, 53); }
        d.hold(60);
        ok &= centred("sensitivity 1.5, 9000 frames of sawing", d.wheel);
    }
    for (int mask = 1; mask <= 3; mask++)
    {   // a single frame without grip, past the lock, then mid turn
        WheelDriver d(0.09f, 1.0f);
        d.take(mask);
        d.turn(mask, 170.0f);
        d.grip[mask == 1 ? 0 : 1] = 0.0f; d.frame();
        d.grip[mask == 1 ? 0 : 1] = 0.9f;
        d.turn(mask, -100.0f);
        d.tracked[mask == 1 ? 0 : 1] = false; d.hold(3);
        d.tracked[mask == 1 ? 0 : 1] = true;
        d.turn(mask, -70.0f);
        d.hold(100);
        char name[64];
        snprintf(name, sizeof(name), "hands %d: grip and tracking glitches", mask);
        ok &= centred(name, d.wheel);
    }
    for (int let_go = 0; let_go < 2; let_go++)
    {   // really letting go of one hand while past the lock, and rejoining
        WheelDriver d(0.09f, 1.0f);
        const int keep = 1 - let_go;
        d.take(3);
        d.turn(3, 220.0f);
        d.grip[let_go] = 0.0f; d.hold(30);
        d.turn(1 << keep, -220.0f);
        d.angle[let_go] = let_go == 0 ? 180.0f : 0.0f;
        d.hold(30);
        ok &= centred(let_go ? "right let go past the lock, left comes home"
                             : "left let go past the lock, right comes home",
                      d.wheel);
        d.take(3);
        d.hold(30);
        ok &= centred("the other hand joins again", d.wheel);
        d.turn(3, 60.0f); d.turn(3, -60.0f);
        d.hold(30);
        ok &= centred("and both turn and return", d.wheel);
    }
    {   // joining with a second hand while past the lock
        WheelDriver d(0.15f, 1.0f);
        d.take(2);
        d.turn(2, 200.0f);
        d.take(1);
        d.hold(30);
        d.turn(3, -200.0f);
        d.angle[0] = 180.0f;    // (the joining hand's own start)
        d.grip[0] = 0.0f; d.hold(30);
        ok &= centred("second hand joins past the lock, then home", d.wheel);
    }
    {   // hands off: the wheel springs back; a hub grab is refused
        WheelDriver d(0.09f, 1.0f);
        d.take(3);
        d.turn(3, 90.0f);
        d.grip[0] = d.grip[1] = 0.0f;
        d.hold(200);
        ok &= centred("let go: springs back to centre", d.wheel);
        d.radial[1] = 0.02f;
        d.take(2);
        ok &= expect("no grab 2 cm from the hub", d.wheel.isGrabbed(1), 0, 0);
    }
    Log::info("VRWheelTest", ok ? "ALL PASSED" : "FAILED");
    return ok;
}   // selfTest

}   // namespace VR

#endif   // ENABLE_OPENXR
