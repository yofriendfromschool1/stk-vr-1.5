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

#include "vr/vr_mirror.hpp"

#include "config/user_config.hpp"
#include "graphics/gl_headers.hpp"
#include "graphics/irr_driver.hpp"
#include "graphics/render_target.hpp"
#include "vr/vr_camera.hpp"
#include "vr/vr_manager.hpp"

#include <cmath>

using irr::core::vector3df;

namespace VR
{
VRMirror* VRMirror::s_instance = NULL;
static const float DEG = 3.14159265358979f / 180.0f;

void VRMirror::create() { if (!s_instance) s_instance = new VRMirror(); }
void VRMirror::destroy() { delete s_instance; s_instance = NULL; }
VRMirror::~VRMirror() { release(); }

// ----------------------------------------------------------------------------
bool VRMirror::isEnabled() { return UserConfigParams::m_vr_mirror; }

// ----------------------------------------------------------------------------
void VRMirror::sizeFor(int quality, unsigned& w, unsigned& h)
{
    switch (quality)
    {
    case 0:  w = 256; h = 80;  break;     // Low
    case 2:  w = 512; h = 160; break;     // High
    default: w = 384; h = 120; break;     // Medium
    }
}   // sizeFor

// ----------------------------------------------------------------------------
void VRMirror::createResources(unsigned w, unsigned h)
{
    release();
    m_w = w;
    m_h = h;
    m_target = irr_driver->createRenderTarget(
        irr::core::dimension2du(w, h), "vr_mirror");
    m_camera = irr_driver->getSceneManager()->addCameraSceneNode();
    m_camera->setAspectRatio((float)w / (float)h);
    // vertical FOV from the horizontal one
    const float hf = Tuning::MIRROR_HFOV_DEG * DEG * 0.5f;
    m_camera->setFOV(2.0f * atanf(tanf(hf) * (float)h / (float)w));
    m_camera->setNearValue(0.1f);
    m_camera->setFarValue(400.0f);
    m_has_content = false;
}   // createResources

// ----------------------------------------------------------------------------
void VRMirror::release()
{
    // NB: ~GL3RenderTarget clears the renderer's RTT pointer; the renderer
    // restores its own around every call into this class.
    m_target.reset();
    if (m_camera)
    {
        m_camera->remove();
        m_camera = NULL;
    }
    m_texture = 0;
    m_has_content = false;
    m_w = m_h = 0;
}   // release

// ----------------------------------------------------------------------------
void VRMirror::update(float dt)
{
    VRCamera* cam = VRCamera::get();
    if (!isEnabled() || !cam || !cam->isValid())
    {
        if (m_target)
            release();      // disabled: zero cost from here on
        return;
    }
    unsigned w, h;
    sizeFor(UserConfigParams::m_vr_mirror_quality, w, h);
    if (!m_target || w != m_w || h != m_h)
        createResources(w, h);
    if (!m_target || !m_camera)
        return;

    m_frame++;
    if (UserConfigParams::m_vr_mirror_half_rate && (m_frame & 1) && m_has_content)
        return;     // half rate: reuse last frame's image

    // Rear camera sits at the back of the kart at head height, looking
    // backwards and slightly down.
    const vector3df eye = cam->getEyeAnchorLocal();
    const vector3df pos_local(0.0f, eye.Y, -cam->getKartLength() * 0.5f);
    const vector3df pos = cam->cockpitToWorld(pos_local);
    vector3df back = -cam->cockpitForward();
    const vector3df up = cam->cockpitUp();
    const float pitch = Tuning::MIRROR_PITCH_DEG * DEG;
    vector3df dir = back * cosf(pitch) - up * sinf(pitch);
    m_camera->setPosition(pos);
    m_camera->setTarget(pos + dir);
    m_camera->setUpVector(up);
    m_camera->updateAbsolutePosition();

    m_target->renderToTexture(m_camera, dt);
    GL3RenderTarget* gl3 = dynamic_cast<GL3RenderTarget*>(m_target.get());
    m_texture = gl3 ? gl3->getTextureID() : 0;
    m_has_content = m_texture != 0;
    if (m_has_content)
    {
        // STK's render targets may keep GL's default mipmapped minification,
        // which makes the texture incomplete (black) when sampled on GLES.
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, m_texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
}   // update

// ----------------------------------------------------------------------------
void VRMirror::draw(const GL::EyeMatrices& m)
{
    VRCamera* cam = VRCamera::get();
    if (!isEnabled() || !cam || !cam->isValid() || !hasTexture())
        return;
    const vector3df eye = cam->getEyeAnchorLocal();
    const float k = rigScale();
    vector3df center_local = eye + vector3df(0.0f,
        Tuning::MIRROR_UP + UserConfigParams::m_vr_mirror_height,
        Tuning::MIRROR_FWD) * k;
    // face the driver, plus the user's tilt offset about the cockpit X axis
    vector3df n = eye - center_local;
    n.normalize();
    const float tilt = UserConfigParams::m_vr_mirror_tilt * DEG;
    vector3df right_l(1, 0, 0);
    vector3df up_l = n.crossProduct(right_l);   // perpendicular to n and right
    up_l.normalize();
    if (tilt != 0.0f)
    {
        n = n * cosf(tilt) + up_l * sinf(tilt);
        n.normalize();
        up_l = n.crossProduct(right_l);
        up_l.normalize();
    }
    if (up_l.Y < 0) up_l = -up_l;
    const float half_w = Tuning::MIRROR_WIDTH * 0.5f * k;
    const float half_h = half_w * (float)m_h / (float)m_w;
    const vector3df center = cam->cockpitToWorld(center_local);
    const vector3df wx = cam->cockpitDirToWorld(right_l);
    const vector3df wy = cam->cockpitDirToWorld(up_l);
    const vector3df wn = cam->cockpitDirToWorld(n);

    GL::QuadDesc frame;
    frame.center = center - wn * 0.002f;
    frame.half_x = wx * (half_w + Tuning::MIRROR_BORDER * k);
    frame.half_y = wy * (half_h + Tuning::MIRROR_BORDER * k);
    frame.normal = wn;
    frame.color[0] = 0.05f; frame.color[1] = 0.05f;
    frame.color[2] = 0.06f; frame.color[3] = 1.0f;
    frame.blend = false;
    frame.depth_write = true;
    GL::drawQuad(m, frame);

    GL::QuadDesc glass;
    glass.center = center;
    glass.half_x = wx * half_w;
    glass.half_y = wy * half_h;
    glass.normal = wn;
    glass.texture = m_texture;
    glass.flip_u = true;        // rear camera image -> real mirror image
    glass.blend = false;
    glass.depth_write = true;
    GL::drawQuad(m, glass);
}   // draw

}   // namespace VR

#endif   // ENABLE_OPENXR
