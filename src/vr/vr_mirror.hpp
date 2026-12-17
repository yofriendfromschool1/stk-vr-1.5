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

#ifndef HEADER_VR_MIRROR_HPP
#define HEADER_VR_MIRROR_HPP

#ifdef ENABLE_OPENXR

#include "vr/vr_gl.hpp"

#include <irrlicht.h>
#include <memory>
#include <vector>

class RTT;
class ShaderBasedRenderer;

namespace VR
{
namespace Tuning
{
    /** Centre mirror, relative to the driver's eye (metres at world scale 1,
     *  before the user's height and tilt). */
    const float MIRROR_UP        = 0.215f;
    const float MIRROR_FWD       = 0.55f;
    const float MIRROR_WIDTH     = 0.30f;
    const float MIRROR_HEIGHT    = 0.15f;
    /** Side mirrors: below the eyes, ahead of them, and out to the sides by
     *  half the kart's width, kept within these limits. */
    const float WING_DOWN        = 0.07f;
    const float WING_FWD         = 0.52f;
    const float WING_OUT_MIN     = 0.38f;
    const float WING_OUT_MAX     = 0.52f;
    const float WING_WIDTH       = 0.17f;
    const float WING_HEIGHT      = 0.105f;
    /** Horizontal fields of view and how the side cameras look outwards
     *  (degrees); all tipped down towards the road. */
    const float MIRROR_HFOV_DEG  = 75.0f;
    const float WING_HFOV_DEG    = 50.0f;
    const float WING_YAW_DEG     = 18.0f;
    const float MIRROR_PITCH_DEG = 4.0f;
}

/** The kart's rear view mirrors: a centre one and, optionally, one on each
 *  side, each a small lightweight view rendered before the eyes and shown on
 *  glass in a housing fixed to the cockpit. Strictly visual: looking into one
 *  never sets look_back. Switched off, they cost nothing. */
class VRMirror
{
public:
    enum { CENTRE = 0, LEFT = 1, RIGHT = 2, COUNT = 3 };

private:
    struct Glass
    {
        unsigned fbo = 0, texture = 0;
        unsigned w = 0, h = 0;
        bool valid = false;
    };
    Glass m_glass[COUNT];
    /** The renderer's buffers: one set for the centre, one the sides share. */
    std::unique_ptr<RTT> m_buffers[2];
    irr::scene::ICameraSceneNode* m_camera = NULL;
    unsigned m_frame = 0;

    static VRMirror* s_instance;
    static int count();
    bool createResources(int quality, int mirrors);
    void render(ShaderBasedRenderer* renderer, int which, float dt);
    /** Where a glass is: centre and its right, up and towards-the-driver
     *  unit vectors, all in cockpit space. */
    void place(int which, irr::core::vector3df& centre,
               irr::core::vector3df& right, irr::core::vector3df& up,
               irr::core::vector3df& normal) const;
    void drawHousing(const GL::EyeMatrices& m, int which) const;

public:
    static VRMirror* get() { return s_instance; }
    static void create();
    static void destroy();
    ~VRMirror();

    static bool isEnabled() { return count() > 0; }
    /** Renders the mirrors that are due this frame. */
    void update(ShaderBasedRenderer* renderer, float dt);
    /** Frees the buffers and the camera. */
    void release();
    /** Draws the mirrors in the current eye pass. */
    void draw(const GL::EyeMatrices& m);
};   // VRMirror

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
