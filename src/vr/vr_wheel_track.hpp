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
/** Turns the positions of the grabbing hands into a wheel angle. Standard
 *  library only, so it can be tested on its own.
 *
 *  The angle is anchored at the grab: wheel = angle at grab + how far the
 *  hands have rotated since. That sum is never clamped, only what the caller
 *  reads from it, so turning past the lock and coming back returns to exactly
 *  the same centre. */
class WheelTrack
{
private:
    static const int HANDS = 2;
    bool m_held[HANDS] = { false, false };
    float m_grab_hand[HANDS] = { 0, 0 };   // hand angle at the anchor (rad)
    float m_prev[HANDS] = { 0, 0 };        // last valid hand angle (rad)
    float m_total[HANDS] = { 0, 0 };       // unwrapped hand angle (rad)
    float m_grab_wheel = 0.0f;             // wheel angle at the anchor (deg)

    static float wrapPi(float a)
    {
        const float pi = 3.14159265358979f;
        while (a > pi) a -= 2.0f * pi;
        while (a < -pi) a += 2.0f * pi;
        return a;
    }
    /** Re-anchors every held hand so that a change in which hands hold the
     *  wheel never makes it jump. */
    void anchor(float wheel_deg)
    {
        m_grab_wheel = wheel_deg;
        for (int h = 0; h < HANDS; h++)
            m_grab_hand[h] = m_total[h];
    }

public:
    bool isHeld(int h) const { return m_held[h]; }
    int heldCount() const { return (m_held[0] ? 1 : 0) + (m_held[1] ? 1 : 0); }

    /** `theta`: the hand's angle on the wheel disc, radians, counter clockwise
     *  as the driver sees it. `current_deg`: where the wheel is now. */
    void grab(int h, float theta, float current_deg, float sensitivity)
    {
        const float wheel = heldCount() ? unclamped(sensitivity) : current_deg;
        m_held[h] = true;
        m_prev[h] = m_total[h] = theta;
        anchor(wheel);
    }

    void release(int h, float sensitivity)
    {
        if (!m_held[h])
            return;
        const float wheel = unclamped(sensitivity);
        m_held[h] = false;
        anchor(wheel);
    }

    void reset()
    {
        m_held[0] = m_held[1] = false;
        m_grab_wheel = 0.0f;
    }

    /** New hand angle. Don't call it while the hand has no meaningful angle
     *  (at the hub): the next call bridges the gap. */
    void move(int h, float theta)
    {
        if (!m_held[h])
            return;
        m_total[h] += wrapPi(theta - m_prev[h]);
        m_prev[h] = theta;
    }

    /** Wheel angle in degrees, clockwise positive, without any lock. Only
     *  meaningful while a hand is held. */
    float unclamped(float sensitivity) const
    {
        float sum = 0.0f;
        int n = 0;
        for (int h = 0; h < HANDS; h++)
            if (m_held[h])
            {
                sum += m_total[h] - m_grab_hand[h];
                n++;
            }
        if (!n)
            return m_grab_wheel;
        const float rad2deg = 180.0f / 3.14159265358979f;
        return m_grab_wheel - sum / (float)n * rad2deg * sensitivity;
    }

    /** The angle the wheel shows: clamped to the lock, and tiny float
     *  remainders snapped to a true centre. */
    static float visible(float unclamped_deg, float lock_deg)
    {
        if (std::fabs(unclamped_deg) < 0.05f)
            return 0.0f;
        return unclamped_deg > lock_deg ? lock_deg :
               (unclamped_deg < -lock_deg ? -lock_deg : unclamped_deg);
    }
};   // WheelTrack

}   // namespace VR
#endif
