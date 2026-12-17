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

#ifndef HEADER_VR_WHEEL_TRACK_HPP
#define HEADER_VR_WHEEL_TRACK_HPP

#include <cmath>

namespace VR
{
/** The steering wheel's grab state and angle. Standard library only, and the
 *  same code on every platform.
 *
 *  Hands are given in the wheel mount's fixed disc plane (x right, y up as the
 *  driver sees it, metres from the hub). Whenever the set of holding hands
 *  changes, the current wheel angle and hand angle become the anchor. After
 *  that the wheel is always computed from the anchor:
 *      wheel = anchor wheel - (hand angle + 2 pi turns - anchor hand angle)
 *  with `turns` an integer count of passes through +-180 degrees. Nothing is
 *  summed frame by frame, and the lock only limits what is read out, so hands
 *  brought back to where they were give back exactly the same angle. */
class WheelTrack
{
public:
    enum Hands { NONE = 0, LEFT = 1, RIGHT = 2, BOTH = 3 };
    struct Hand
    {
        bool tracked = false;
        float grip = 0.0f;
        float x = 0.0f, y = 0.0f;     // on the disc plane
        bool reachable = false;       // close enough to the rim to take hold
    };
    struct Config
    {
        float lock_deg = 115.0f, sensitivity = 1.0f;
        float grab_on = 0.72f, grab_off = 0.42f;
        float release_delay = 0.08f;  // seconds below grab_off
        float min_radius = 0.04f;     // no usable angle closer to the hub
        float return_speed = 90.0f;   // released wheel, degrees per second
    };
    /** What happened in the last step, for the debug log. */
    enum Event { NOTHING = 0, ANCHORED = 1, HANDS_CHANGED = 2 };

private:
    bool m_held[2] = { false, false };
    float m_releasing[2] = { 0.0f, 0.0f };
    Hands m_hands = NONE;
    bool m_anchored = false;
    float m_anchor_wheel = 0.0f;      // degrees
    float m_anchor_hand = 0.0f;       // radians
    float m_prev_raw = 0.0f;
    int m_turns = 0;
    float m_unclamped = 0.0f;         // degrees, clockwise positive
    float m_angle = 0.0f;             // what is shown and steered with

    static float pi() { return 3.14159265358979f; }

    bool rawAngle(const Hand hand[2], float min_radius, float& raw) const
    {
        float x, y;
        if (m_hands == BOTH)
        {
            // always right minus left: level hands read 0, never flipped
            x = hand[1].x - hand[0].x;
            y = hand[1].y - hand[0].y;
        }
        else
        {
            const Hand& h = hand[m_hands == LEFT ? 0 : 1];
            x = h.x;
            y = h.y;
        }
        if (x * x + y * y < min_radius * min_radius)
            return false;
        raw = std::atan2(y, x);
        return true;
    }

public:
    Hands hands() const { return m_hands; }
    bool isHeld(int h) const { return m_held[h]; }
    float angle() const { return m_angle; }
    float unclamped() const { return m_unclamped; }
    float anchorWheel() const { return m_anchor_wheel; }

    /** Lets go and centres: the reference the hands were measured against is
     *  gone (recentre, another kart, another wheel position). */
    void reset() { *this = WheelTrack(); }

    int step(const Hand hand[2], float dt, const Config& c)
    {
        int event = NOTHING;
        for (int i = 0; i < 2; i++)
        {
            const Hand& h = hand[i];
            if (m_held[i])
            {
                // a dip of the grip or of tracking has to last to count
                if (!h.tracked || h.grip <= c.grab_off)
                {
                    m_releasing[i] += dt;
                    if (m_releasing[i] >= c.release_delay)
                        m_held[i] = false;
                }
                else
                    m_releasing[i] = 0.0f;
            }
            else if (h.tracked && h.grip >= c.grab_on && h.reachable &&
                     h.x * h.x + h.y * h.y >= c.min_radius * c.min_radius)
            {
                m_held[i] = true;
                m_releasing[i] = 0.0f;
            }
        }

        const Hands now = (Hands)((m_held[0] ? LEFT : 0) |
                                  (m_held[1] ? RIGHT : 0));
        if (now != m_hands)
        {
            // While a hand stays on the wheel the unclamped angle carries
            // over: taking the clamped one here would move the centre by as
            // much as the wheel had been turned past the lock. From an empty
            // wheel it starts at the angle the wheel shows.
            if (m_hands == NONE)
                m_unclamped = m_angle;
            m_hands = now;
            m_anchored = false;
            event |= HANDS_CHANGED;
        }

        if (m_hands == NONE)
        {
            m_angle *= std::fmax(0.0f, 1.0f - 6.0f * dt);
            const float stepped = c.return_speed * dt;
            if (std::fabs(m_angle) <= stepped)
                m_angle = 0.0f;
            else
                m_angle -= m_angle > 0 ? stepped : -stepped;
            m_unclamped = m_angle;
            return event;
        }
        // a hand that may be letting go: keep the wheel still meanwhile
        for (int i = 0; i < 2; i++)
            if (m_held[i] && m_releasing[i] > 0.0f)
                return event;

        float raw;
        if (!rawAngle(hand, c.min_radius, raw))
            return event;
        if (!m_anchored)
        {
            m_anchor_wheel = m_unclamped;
            m_anchor_hand = m_prev_raw = raw;
            m_turns = 0;
            m_anchored = true;
            event |= ANCHORED;
        }
        else
        {
            if (raw - m_prev_raw < -pi())
                m_turns++;
            else if (raw - m_prev_raw > pi())
                m_turns--;
            m_prev_raw = raw;
        }
        // hand angles grow counter clockwise, the wheel is clockwise positive
        const float turned = raw + 2.0f * pi() * m_turns - m_anchor_hand;
        m_unclamped = m_anchor_wheel -
                      turned * (180.0f / pi()) * c.sensitivity;
        m_angle = m_unclamped > c.lock_deg ? c.lock_deg :
                  (m_unclamped < -c.lock_deg ? -c.lock_deg : m_unclamped);
        if (std::fabs(m_angle) < 0.005f)
            m_angle = 0.0f;
        return event;
    }
};   // WheelTrack

}   // namespace VR
#endif
