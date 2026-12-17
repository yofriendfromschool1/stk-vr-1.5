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

#ifndef HEADER_VR_XRMATH_HPP
#define HEADER_VR_XRMATH_HPP

#ifdef ENABLE_OPENXR

#include <openxr/openxr.h>
#include <vector3d.h>

#include <cmath>

namespace VR
{
/** Small helpers for things that live in OpenXR's own (right handed, -Z
 *  forward) local space: panels, pointer rays and the matrices to draw them.
 *  irr::core::vector3df is only used as a plain 3 vector here. */
namespace Xr
{
    typedef irr::core::vector3df V3;

    inline V3 vec(const XrVector3f& v) { return V3(v.x, v.y, v.z); }

    inline V3 rotate(const XrQuaternionf& q, const V3& v)
    {
        const V3 a(q.x, q.y, q.z);
        const V3 t = a.crossProduct(v) * 2.0f;
        return v + t * q.w + a.crossProduct(t);
    }

    /** `local`, given in `parent`'s space, expressed in the space `parent`
     *  is given in. */
    inline XrPosef compose(const XrPosef& parent, const XrPosef& local)
    {
        const XrQuaternionf& a = parent.orientation;
        const XrQuaternionf& b = local.orientation;
        const V3 p = vec(parent.position) + rotate(a, vec(local.position));
        XrPosef out;
        out.position = { p.X, p.Y, p.Z };
        out.orientation = {
            a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z };
        return out;
    }

    /** A flat rectangle: centre pose (+Z faces the viewer) and size (m). */
    struct Panel
    {
        XrPosef pose = { { 0, 0, 0, 1 }, { 0, 0, 0 } };
        float width = 0.0f, height = 0.0f;
        V3 centre() const { return vec(pose.position); }
        V3 right() const { return rotate(pose.orientation, V3(1, 0, 0)); }
        V3 up() const { return rotate(pose.orientation, V3(0, 1, 0)); }
        V3 normal() const { return rotate(pose.orientation, V3(0, 0, 1)); }
        /** World point of (u, v), 0..1 from the lower left corner. */
        V3 at(float u, float v) const
        { return centre() + right() * ((u - 0.5f) * width) +
                 up() * ((v - 0.5f) * height); }
    };

    /** Ray against a panel's front face. */
    inline bool intersect(const V3& o, const V3& d, const Panel& p,
                          float& t, float& u, float& v)
    {
        const V3 n = p.normal();
        const float denom = d.dotProduct(n);
        if (p.width <= 0.0f || denom > -1e-4f)
            return false;
        t = (p.centre() - o).dotProduct(n) / denom;
        if (t <= 0.0f)
            return false;
        const V3 hit = o + d * t - p.centre();
        u = hit.dotProduct(p.right()) / p.width + 0.5f;
        v = hit.dotProduct(p.up()) / p.height + 0.5f;
        return u >= 0.0f && u <= 1.0f && v >= 0.0f && v <= 1.0f;
    }

    /** Rotation taking x, y, z to the orthonormal right handed axes. */
    inline XrQuaternionf fromBasis(const V3& x, const V3& y, const V3& z)
    {
        XrQuaternionf q;
        const float trace = x.X + y.Y + z.Z;
        if (trace > 0.0f)
        {
            const float s = std::sqrt(trace + 1.0f) * 2.0f;
            q = { (y.Z - z.Y) / s, (z.X - x.Z) / s, (x.Y - y.X) / s, 0.25f * s };
        }
        else if (x.X > y.Y && x.X > z.Z)
        {
            const float s = std::sqrt(1.0f + x.X - y.Y - z.Z) * 2.0f;
            q = { 0.25f * s, (y.X + x.Y) / s, (z.X + x.Z) / s, (y.Z - z.Y) / s };
        }
        else if (y.Y > z.Z)
        {
            const float s = std::sqrt(1.0f + y.Y - x.X - z.Z) * 2.0f;
            q = { (y.X + x.Y) / s, 0.25f * s, (z.Y + y.Z) / s, (z.X - x.Z) / s };
        }
        else
        {
            const float s = std::sqrt(1.0f + z.Z - x.X - y.Y) * 2.0f;
            q = { (z.X + x.Z) / s, (z.Y + y.Z) / s, 0.25f * s, (x.Y - y.X) / s };
        }
        return q;
    }

    /** Pose at `centre` whose +Z looks at `eye`, kept level. */
    inline XrPosef lookAt(const V3& centre, const V3& eye)
    {
        V3 z = eye - centre;
        z.normalize();
        V3 x = V3(0, 1, 0).crossProduct(z);
        if (x.getLengthSQ() < 1e-6f)
            x = V3(1, 0, 0);
        x.normalize();
        const V3 y = z.crossProduct(x);
        XrPosef p;
        p.orientation = fromBasis(x, y, z);
        p.position = { centre.X, centre.Y, centre.Z };
        return p;
    }

    /** Column major OpenGL matrix: projection(fov) * inverse(pose). */
    inline void viewProjection(const XrPosef& pose, const XrFovf& fov,
                               float out[16])
    {
        const float zn = 0.02f, zf = 100.0f;
        const float l = std::tan(fov.angleLeft), r = std::tan(fov.angleRight);
        const float up = std::tan(fov.angleUp), dn = std::tan(fov.angleDown);
        const float proj[16] = {
            2.0f / (r - l), 0, 0, 0,
            0, 2.0f / (up - dn), 0, 0,
            (r + l) / (r - l), (up + dn) / (up - dn), -(zf + zn) / (zf - zn), -1,
            0, 0, -2.0f * zf * zn / (zf - zn), 0 };
        const V3 x = rotate(pose.orientation, V3(1, 0, 0));
        const V3 y = rotate(pose.orientation, V3(0, 1, 0));
        const V3 z = rotate(pose.orientation, V3(0, 0, 1));
        const V3 p = vec(pose.position);
        const float view[16] = {
            x.X, y.X, z.X, 0,
            x.Y, y.Y, z.Y, 0,
            x.Z, y.Z, z.Z, 0,
            -x.dotProduct(p), -y.dotProduct(p), -z.dotProduct(p), 1 };
        for (int c = 0; c < 4; c++)
            for (int row = 0; row < 4; row++)
            {
                float s = 0.0f;
                for (int k = 0; k < 4; k++)
                    s += proj[k * 4 + row] * view[c * 4 + k];
                out[c * 4 + row] = s;
            }
    }
}   // namespace Xr
}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
