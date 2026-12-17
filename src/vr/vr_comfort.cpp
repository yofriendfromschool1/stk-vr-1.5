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

#include "vr/vr_comfort.hpp"

#include "config/user_config.hpp"
#include "utils/log.hpp"

#include <algorithm>
#include <cmath>

using irr::core::vector3df;

namespace VR
{
namespace
{
const float PI = 3.14159265358979f;
const float DEG = PI / 180.0f;
/** View yaw rate while spinning (rad/s), and what counts as spinning. */
const float SPIN_VIEW_RATE = 60.0f * DEG;
const float SPIN_ON = 3.0f, SPIN_OFF = 1.5f;

float clampf(float v, float lo, float hi)
{ return std::max(lo, std::min(hi, v)); }
float wrap(float a)
{
    while (a > PI) a -= 2.0f * PI;
    while (a < -PI) a += 2.0f * PI;
    return a;
}
}   // anonymous

// ----------------------------------------------------------------------------
Comfort::View Comfort::update(float dt, const vector3df& velocity,
                              bool animation,
                              const vector3df& right, const vector3df& up,
                              const vector3df& forward,
                              const vector3df& origin,
                              const vector3df& anchor)
{
    View out;
    out.right = right;
    out.up = up;
    out.forward = forward;

    // ---- blink across teleports, rescues and violent hits ------------------
    bool jumped = false;
    if (m_have_prev)
    {
        const float moved = origin.getDistanceFrom(m_prev_origin);
        jumped = moved > std::max(3.0f, velocity.getLength() * dt * 3.0f);
        const vector3df a(m_prev_velocity.X, 0, m_prev_velocity.Z);
        const vector3df b(velocity.X, 0, velocity.Z);
        const bool reversed = a.getLength() > 7.0f && b.getLength() > 7.0f &&
            a.dotProduct(b) < -0.2f * a.getLength() * b.getLength();
        if (UserConfigParams::m_vr_fade &&
            (jumped || reversed || animation != m_prev_animation))
        {
            // stay dark if already dark
            m_fade_time = m_fade_time < 0.16f ? std::min(m_fade_time, 0.06f)
                                              : 0.0f;
        }
    }
    m_fade_time += dt;

    // ---- horizon lock and slope pitch --------------------------------------
    const float roll_keep = 0.5f *
        clampf((float)UserConfigParams::m_vr_horizon_lock, 0.0f, 2.0f);
    const float pitch_keep = 0.5f *
        clampf((float)UserConfigParams::m_vr_pitch_stab, 0.0f, 2.0f);
    const vector3df world_up(0, 1, 0);
    // on walls and loops "level" means nothing: fade the correction out
    const float level = clampf((up.Y - 0.35f) / 0.35f, 0.0f, 1.0f);
    vector3df side = world_up.crossProduct(forward);
    if ((roll_keep > 0.0f || pitch_keep > 0.0f) && level > 0.0f &&
        side.getLengthSQ() > 0.01f)
    {
        side.normalize();
        const vector3df over = forward.crossProduct(side);
        const float pitch = std::asin(clampf(forward.Y, -1.0f, 1.0f));
        const float roll = std::atan2(up.dotProduct(side),
                                      up.dotProduct(over));
        const float yaw = std::atan2(forward.X, forward.Z);
        const float p = pitch - clampf(pitch * pitch_keep * level,
                                       -25.0f * DEG, 25.0f * DEG);
        const float r = roll - clampf(roll * roll_keep * level,
                                      -60.0f * DEG, 60.0f * DEG);
        const vector3df f(std::sin(yaw) * std::cos(p), std::sin(p),
                          std::cos(yaw) * std::cos(p));
        vector3df s = world_up.crossProduct(f);
        s.normalize();
        const vector3df o = f.crossProduct(s);
        out.forward = f;
        out.up = o * std::cos(r) + s * std::sin(r);
        out.right = s * std::cos(r) - o * std::sin(r);
    }

    // ---- spin limiter ------------------------------------------------------
    const bool flat = std::fabs(forward.Y) < 0.9f;
    const float yaw = flat ? std::atan2(forward.X, forward.Z) : m_prev_yaw;
    const float turned = m_have_prev && !jumped ? wrap(yaw - m_prev_yaw) : 0.0f;
    m_prev_yaw = yaw;
    float darkness = 0.0f;
    if (UserConfigParams::m_vr_spin_limit && dt > 0.0f)
    {
        const float rate = std::fabs(turned) / dt;
        if (rate > SPIN_ON || (m_spin_hold > 0.0f && (animation ||
                                                      rate > SPIN_OFF)))
            m_spin_hold = 0.25f;
        else
            m_spin_hold = std::max(0.0f, m_spin_hold - dt);
        if (m_spin_hold > 0.0f)
        {
            // the view turns the same way as the kart, only slowly
            const float step = SPIN_VIEW_RATE * dt;
            m_view_yaw_offset = wrap(m_view_yaw_offset - turned +
                                     clampf(turned, -step, step));
            darkness = 1.0f;
        }
        else
            m_view_yaw_offset *= std::exp(-5.0f * dt);
    }
    else
        m_view_yaw_offset = m_spin_hold = 0.0f;
    if (std::fabs(m_view_yaw_offset) < 0.001f)
        m_view_yaw_offset = 0.0f;
    m_spin_darkness += (darkness - m_spin_darkness) * std::min(1.0f, dt * 6.0f);
    if (m_view_yaw_offset != 0.0f)
    {
        const float c = std::cos(m_view_yaw_offset);
        const float s = std::sin(m_view_yaw_offset);
        auto turn = [&](vector3df& a)
        { a = vector3df(a.X * c + a.Z * s, a.Y, -a.X * s + a.Z * c); };
        turn(out.right);
        turn(out.up);
        turn(out.forward);
    }

    // ---- vertical damping ---------------------------------------------------
    static const float stiffness[4] = { 0.0f, 14.0f, 9.0f, 6.0f };
    const int damping = std::max(0, std::min(3,
                                 (int)UserConfigParams::m_vr_damping));
    if (damping == 0 || jumped || animation || level < 1.0f || dt <= 0.0f)
        m_height_valid = false;
    else if (!m_height_valid || std::fabs(anchor.Y - m_height) > 0.6f)
    {
        m_height = anchor.Y;
        m_height_speed = velocity.Y;
        m_height_valid = true;
    }
    else
    {
        // follows the height and its rate, so ramps have no lag while
        // bumps and the drift hop are smoothed
        const float w = stiffness[damping] * dt;
        const float predicted = m_height + m_height_speed * dt;
        const float error = anchor.Y - predicted;
        m_height = predicted + std::min(1.0f, 2.0f * w) * error;
        m_height_speed += std::min(0.5f, w * w) * error / dt;
        out.offset.Y = clampf(m_height - anchor.Y, -0.12f, 0.12f);
    }

    m_prev_origin = origin;
    m_prev_velocity = velocity;
    m_prev_animation = animation;
    m_have_prev = true;
    return out;
}   // update

// ----------------------------------------------------------------------------
float Comfort::getBlink() const
{
    const float t = m_fade_time;
    if (!UserConfigParams::m_vr_fade || t >= 0.45f)
        return 0.0f;
    if (t < 0.06f)
        return 0.92f * t / 0.06f;
    return t < 0.16f ? 0.92f : 0.92f * (0.45f - t) / 0.29f;
}   // getBlink

// ----------------------------------------------------------------------------
bool Comfort::selfTest()
{
    const int lock = UserConfigParams::m_vr_horizon_lock;
    const int pitch = UserConfigParams::m_vr_pitch_stab;
    const int damping = UserConfigParams::m_vr_damping;
    const bool fade = UserConfigParams::m_vr_fade;
    const bool spin = UserConfigParams::m_vr_spin_limit;
    bool ok = true;
    const float dt = 1.0f / 90.0f;
    auto check = [&](const char* what, float got, float low, float high)
    {
        const bool good = got >= low && got <= high;
        Log::info("VRComfortTest", "%s %-46s got %9.4f (%.4f to %.4f)",
                  good ? "PASS" : "FAIL", what, got, low, high);
        ok &= good;
    };
    auto set = [](int a, int b, int c, bool d, bool e)
    {
        UserConfigParams::m_vr_horizon_lock = a;
        UserConfigParams::m_vr_pitch_stab = b;
        UserConfigParams::m_vr_damping = c;
        UserConfigParams::m_vr_fade = d;
        UserConfigParams::m_vr_spin_limit = e;
    };
    // a chassis rolled and pitched by the given angles, heading `yaw`
    struct Frame { vector3df r, u, f; };
    auto chassis = [](float yaw, float pitch_deg, float roll_deg)
    {
        const float p = pitch_deg * DEG, r = roll_deg * DEG;
        Frame k;
        k.f = vector3df(std::sin(yaw) * std::cos(p), std::sin(p),
                        std::cos(yaw) * std::cos(p));
        vector3df s = vector3df(0, 1, 0).crossProduct(k.f);
        s.normalize();
        const vector3df o = k.f.crossProduct(s);
        k.u = o * std::cos(r) + s * std::sin(r);
        k.r = s * std::cos(r) - o * std::sin(r);
        return k;
    };
    const vector3df still(0, 0, 0);
    auto run = [&](Comfort& c, const Frame& k, const vector3df& at,
                   const vector3df& vel, bool anim)
    { return c.update(dt, vel, anim, k.r, k.u, k.f, at, at); };

    {   // everything off: the chassis frame itself
        set(0, 0, 0, false, false);
        Comfort c;
        const Frame k = chassis(1.2f, 17.0f, 23.0f);
        View v;
        for (int i = 0; i < 30; i++)
            v = run(c, k, vector3df(0, std::sin(i * 0.7f) * 0.1f, 0), still,
                    i > 10);
        check("off: view differs from chassis by",
              (v.up - k.u).getLength() + (v.right - k.r).getLength() +
              (v.forward - k.f).getLength() + v.offset.getLength(), 0, 0);
        check("off: blink", c.getBlink(), 0, 0);
    }
    for (int level = 1; level <= 2; level++)
    {
        set(level, level, 0, false, false);
        Comfort c;
        const Frame k = chassis(0.6f, 16.0f, 30.0f);
        const View v = run(c, k, still, still, false);
        const vector3df side = vector3df(0, 1, 0).crossProduct(v.forward)
                                                 .normalize();
        const float roll = std::atan2(v.up.dotProduct(side),
            v.up.dotProduct(v.forward.crossProduct(side))) / DEG;
        const float want = level == 1 ? 0.5f : 0.0f;
        check(level == 1 ? "half: roll of 30 deg" : "full: roll of 30 deg",
              roll, 30 * want - 0.05f, 30 * want + 0.05f);
        check(level == 1 ? "half: pitch of 16 deg" : "full: pitch of 16 deg",
              std::asin(v.forward.Y) / DEG, 16 * want - 0.05f,
              16 * want + 0.05f);
        check("frame stays orthonormal",
              std::fabs(v.up.dotProduct(v.right)) +
              std::fabs(v.up.dotProduct(v.forward)) +
              std::fabs(v.right.getLength() - 1.0f), 0, 0.001f);
    }
    {   // upside down in a loop: left alone
        set(2, 2, 0, false, false);
        Comfort c;
        const Frame k = chassis(0.0f, 0.0f, 175.0f);
        const View v = run(c, k, still, still, false);
        check("loop: view differs from chassis by",
              (v.up - k.u).getLength(), 0, 0.001f);
    }
    {   // damping: a steady ramp has no lag, a fast bump is smoothed
        set(0, 0, 3, false, false);
        Comfort c;
        const Frame k = chassis(0, 0, 0);
        View v;
        for (int i = 0; i < 270; i++)
            v = run(c, k, vector3df(0, i * dt * 3.0f, 0),
                    vector3df(0, 3, 10), false);
        check("damping: offset after a 3 m/s climb", v.offset.Y, -0.002f,
              0.002f);
        Comfort d;
        float raw = 0, smooth = 0;
        for (int i = 0; i < 270; i++)
        {
            const float y = 0.05f * std::sin(i * dt * 2.0f * PI * 6.0f);
            v = run(d, k, vector3df(0, y, 0), still, false);
            if (i > 90)
            {
                raw = std::max(raw, std::fabs(y));
                smooth = std::max(smooth, std::fabs(y + v.offset.Y));
            }
        }
        check("damping: share of a 6 Hz bump left", smooth / raw, 0, 0.5f);
    }
    {   // spin limiter: two turns a second become 60 degrees a second
        set(0, 0, 0, false, true);
        Comfort c;
        float previous = 0, fastest = 0;
        View v;
        for (int i = 0; i < 180; i++)
        {
            const float yaw = i * dt * 4.0f * PI;
            v = run(c, chassis(wrap(yaw), 0, 0), still, still, false);
            const float seen = std::atan2(v.forward.X, v.forward.Z);
            if (i > 2)
                fastest = std::max(fastest,
                                   std::fabs(wrap(seen - previous)) / dt);
            previous = seen;
        }
        check("spin: fastest view yaw (deg/s)", fastest / DEG, 0, 61.0f);
        check("spin: extra vignette", c.getSpinDarkness(), 0.9f, 1.0f);
        const Frame end = chassis(0.4f, 0, 0);
        for (int i = 0; i < 180; i++)
            v = run(c, end, still, still, false);
        check("spin: view back on the chassis afterwards",
              (v.forward - end.f).getLength(), 0, 0.001f);
        check("spin: vignette gone", c.getSpinDarkness(), 0, 0.001f);
    }
    {   // ordinary hard cornering is not a spin
        set(0, 0, 0, false, true);
        Comfort c;
        float off = 0;
        for (int i = 0; i < 180; i++)
        {
            const Frame k = chassis(wrap(i * dt * 2.0f), 0, 0);
            const View v = run(c, k, still, still, false);
            off = std::max(off, (v.forward - k.f).getLength());
        }
        check("cornering at 115 deg/s: view differs by", off, 0, 0);
    }
    {   // blink on a teleport and on a rescue starting
        set(0, 0, 0, true, false);
        for (int what = 0; what < 2; what++)
        {
            Comfort c;
            const Frame k = chassis(0, 0, 0);
            for (int i = 0; i < 100; i++)
                run(c, k, still, still, false);
            check("blink: none while standing", c.getBlink(), 0, 0);
            const vector3df at(what == 0 ? 40.0f : 0.0f, 0, 0);
            float peak = 0;
            for (int i = 0; i < 60; i++)
            {
                run(c, k, at, still, what == 1);
                peak = std::max(peak, c.getBlink());
            }
            check(what == 0 ? "blink: teleport" : "blink: rescue begins",
                  peak, 0.85f, 0.95f);
            check("blink: over after 0.6 s", c.getBlink(), 0, 0);
        }
    }
    set(lock, pitch, damping, fade, spin);
    Log::info("VRComfortTest", ok ? "ALL PASSED" : "FAILED");
    return ok;
}   // selfTest

}   // namespace VR

#endif   // ENABLE_OPENXR
