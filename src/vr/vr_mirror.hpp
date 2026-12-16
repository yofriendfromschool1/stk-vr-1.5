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

class RenderTarget;

namespace VR
{
namespace Tuning
{
    /** Mirror centre relative to the eye anchor (right, up, forward) in
     *  metres, before the user's height/tilt offsets. */
    const float MIRROR_UP        = 0.24f;
    const float MIRROR_FWD       = 0.55f;
    /** Physical mirror size (metres); aspect matches the 512x160 targets. */
    const float MIRROR_WIDTH     = 0.36f;
    const float MIRROR_BORDER    = 0.012f;
    /** Horizontal field of view of the rear camera (degrees). */
    const float MIRROR_HFOV_DEG  = 130.0f;
    /** Rear camera pitch towards the road (degrees, positive = down). */
    const float MIRROR_PITCH_DEG = 6.0f;
}

/** Optional client-side cockpit rear-view mirror. One rear-facing camera
 *  pass renders into a small offscreen texture BEFORE the eye loop; the
 *  framed mirror quad is then drawn in cockpit space in both eye passes.
 *  Strictly visual: looking at it never sets look_back. When disabled no
 *  render pass happens and all resources are released (zero GPU cost). */
class VRMirror
{
private:
    std::unique_ptr<RenderTarget> m_target;
    irr::scene::ICameraSceneNode* m_camera = NULL;
    unsigned m_w = 0, m_h = 0;
    unsigned m_texture = 0;
    unsigned m_frame = 0;
    bool m_has_content = false;

    static VRMirror* s_instance;
    static void sizeFor(int quality, unsigned& w, unsigned& h);
    void createResources(unsigned w, unsigned h);

public:
    static VRMirror* get() { return s_instance; }
    static void create();
    static void destroy();
    ~VRMirror();

    static bool isEnabled();
    /** Renders the rear view (if enabled and due this frame). The caller
     *  (ShaderBasedRenderer::renderVR) saves and restores its own RTT
     *  pointer around this call. */
    void update(float dt);
    /** Frees the offscreen target and camera node. Same RTT caveat as
     *  update(). */
    void release();
    /** Draws the frame and the mirror surface in the current eye pass. */
    void draw(const GL::EyeMatrices& m);
    bool hasTexture() const { return m_has_content && m_texture != 0; }
};   // VRMirror

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
