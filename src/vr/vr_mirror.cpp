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
#include "graphics/central_settings.hpp"
#include "graphics/gl_headers.hpp"
#include "graphics/irr_driver.hpp"
#include "graphics/rtts.hpp"
#include "graphics/shader_based_renderer.hpp"
#include "utils/log.hpp"
#include "vr/vr_camera.hpp"
#include "vr/vr_gl_state.hpp"
#include "vr/vr_hooks.hpp"
#include "vr/vr_manager.hpp"

#include <ISceneManager.h>

#include <algorithm>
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
int VRMirror::count()
{
    const int mode = UserConfigParams::m_vr_mirror_mode;
    return mode <= 0 ? 0 : (mode == 1 ? 1 : COUNT);
}   // count

// ----------------------------------------------------------------------------
/** (Re)creates what the current settings need; true if it is all there. */
bool VRMirror::createResources(int quality, int mirrors)
{
    static const unsigned centre[3][2] =
        { { 256, 128 }, { 512, 256 }, { 768, 384 } };
    static const unsigned wing[3][2] =
        { { 192, 128 }, { 320, 192 }, { 480, 288 } };
    quality = std::max(0, std::min(2, quality));
    const unsigned w = centre[quality][0];
    const bool sides = mirrors > 1;
    if (m_camera && m_glass[CENTRE].w == w && sides == (bool)m_buffers[1])
        return true;
    release();

    bool ok = true;
    for (int i = 0; i < mirrors; i++)
    {
        Glass& g = m_glass[i];
        g.w = i == CENTRE ? centre[quality][0] : wing[quality][0];
        g.h = i == CENTRE ? centre[quality][1] : wing[quality][1];
        // RGBA8, linear, clamped, no mipmaps
        ok &= GL::createColorTarget(g.w, g.h, g.fbo, g.texture);
    }
    m_buffers[0].reset(new RTT(centre[quality][0], centre[quality][1]));
    if (sides)
        m_buffers[1].reset(new RTT(wing[quality][0], wing[quality][1]));
    // (not the active camera: the eyes' one stays that)
    m_camera = irr_driver->getSceneManager()->addCameraSceneNode(0,
        vector3df(0, 0, 0), vector3df(0, 0, 100), -1, false);
    if (!ok)
        Log::error("VR", "Mirror render targets could not be created");
    return ok;
}   // createResources

// ----------------------------------------------------------------------------
void VRMirror::release()
{
    for (Glass& g : m_glass)
    {
        if (g.fbo)
            glDeleteFramebuffers(1, &g.fbo);
        if (g.texture)
            glDeleteTextures(1, &g.texture);
        g = Glass();
    }
    m_buffers[0].reset();
    m_buffers[1].reset();
    if (m_camera)
    {
        m_camera->remove();
        m_camera = NULL;
    }
}   // release

// ----------------------------------------------------------------------------
void VRMirror::update(ShaderBasedRenderer* renderer, float dt)
{
    VRCamera* cam = VRCamera::get();
    const int mirrors = count();
    if (mirrors == 0 || !cam || !cam->isValid())
    {
        if (m_camera)
        {
            GL::StateGuard guard;
            release();      // switched off: zero cost from here on
        }
        return;
    }
    GL::StateGuard guard;
    if (!createResources(UserConfigParams::m_vr_mirror_quality, mirrors))
        return;

    m_frame++;
    const int rate = UserConfigParams::m_vr_mirror_rate;
    for (int i = 0; i < mirrors; i++)
    {
        bool due = true;
        if (rate == 1)          // all of them, every other frame
            due = (m_frame & 1) == 0;
        else if (rate == 2 && i != CENTRE)
            due = (int)(m_frame & 1) == i - LEFT;    // one side per frame
        if (due || !m_glass[i].valid)
            render(renderer, i, dt);
    }
}   // update

// ----------------------------------------------------------------------------
void VRMirror::place(int which, vector3df& centre, vector3df& right,
                     vector3df& up, vector3df& normal) const
{
    VRCamera* cam = VRCamera::get();
    const vector3df eye = cam->getEyeAnchorLocal();
    const float k = rigScale();
    const float raise = UserConfigParams::m_vr_mirror_height;
    if (which == CENTRE)
        centre = eye + vector3df(0.0f, Tuning::MIRROR_UP + raise,
                                 Tuning::MIRROR_FWD) * k;
    else
    {
        const float out = std::max(Tuning::WING_OUT_MIN, std::min(
            Tuning::WING_OUT_MAX, cam->getKartWidth() * 0.5f + 0.04f));
        centre = vector3df((which == LEFT ? -out : out) * k,
                           eye.Y + (raise - Tuning::WING_DOWN) * k,
                           eye.Z + Tuning::WING_FWD * k);
    }
    normal = eye - centre;
    normal.normalize();
    right = vector3df(1, 0, 0) - normal * normal.X;
    right.normalize();
    up = normal.crossProduct(right);
    up.normalize();
    if (up.Y < 0.0f)
        up = -up;
    const float tilt = which == CENTRE ?
        UserConfigParams::m_vr_mirror_tilt * DEG : 0.0f;
    if (tilt != 0.0f)
    {
        normal = normal * cosf(tilt) + up * sinf(tilt);
        normal.normalize();
        up -= normal * up.dotProduct(normal);
        up.normalize();
    }
    // `right` is the driver's right: +X in the cockpit
    if (right.X < 0.0f)
        right = -right;
}   // place

// ----------------------------------------------------------------------------
void VRMirror::render(ShaderBasedRenderer* renderer, int which, float dt)
{
    VRCamera* cam = VRCamera::get();
    Glass& g = m_glass[which];
    RTT* rtt = m_buffers[which == CENTRE ? 0 : 1].get();
    if (!rtt || !m_camera || !g.fbo)
        return;

    // ---- the rear camera, fixed to the chassis ----------------------------
    const vector3df eye = cam->getEyeAnchorLocal();
    vector3df pos, out(0, 0, 0);
    float yaw = 0.0f;
    if (which == CENTRE)
        // behind the kart at head height, so the driver is not in the way
        pos = vector3df(0.0f, eye.Y, -cam->getKartLength() * 0.5f - 0.05f);
    else
    {
        const float side = which == LEFT ? -1.0f : 1.0f;
        pos = vector3df(side * (cam->getKartWidth() * 0.5f + 0.08f), eye.Y,
                        eye.Z);
        yaw = Tuning::WING_YAW_DEG * DEG * side;
    }
    const float pitch = Tuning::MIRROR_PITCH_DEG * DEG;
    // backwards, turned outwards by `yaw` (+ towards the kart's right)
    const vector3df dir(sinf(yaw) * cosf(pitch), -sinf(pitch),
                        -cosf(yaw) * cosf(pitch));
    const vector3df at = cam->cockpitToWorld(pos);
    m_camera->setPosition(at);
    m_camera->setTarget(at + cam->cockpitDirToWorld(dir));
    m_camera->setUpVector(cam->cockpitUp());
    m_camera->updateAbsolutePosition();

    // the glass, not the texture, sets the shape of the view
    const float aspect = which == CENTRE ?
        Tuning::MIRROR_WIDTH / Tuning::MIRROR_HEIGHT :
        Tuning::WING_WIDTH / Tuning::WING_HEIGHT;
    const float half = (which == CENTRE ? Tuning::MIRROR_HFOV_DEG :
                        Tuning::WING_HFOV_DEG) * DEG * 0.5f;
    m_camera->setAspectRatio(aspect);
    m_camera->setFOV(2.0f * atanf(tanf(half) / aspect));
    m_camera->setNearValue(0.1f);
    m_camera->setFarValue(400.0f);

    static const char* names[COUNT] =
        { "centre mirror", "left mirror", "right mirror" };
    debugPass(names[which]);
    renderer->renderMirrorView(m_camera, rtt, dt);

    // ---- into the glass' own 8 bit texture ---------------------------------
    // With deferred rendering the picture is still linear light: it gets the
    // same curve as the main view, without sharing anything with it.
    GL::beginOverlays();
    GL::beginTarget(g.fbo, g.w, g.h, NULL);
    GL::drawCopy(rtt->getRenderTarget(RTT_COLOR), CVS->isDeferredEnabled());
    GL::restoreState();
    g.valid = true;
}   // render

// ----------------------------------------------------------------------------
namespace
{
/** A box from its centre and three half extent vectors. */
void addBox(std::vector<GL::MeshVertex>& v, std::vector<unsigned short>& idx,
            const vector3df& c, const vector3df& hx, const vector3df& hy,
            const vector3df& hz)
{
    static const int quad[6][4] = {
        { 0, 1, 3, 2 }, { 4, 5, 7, 6 },       // -z, +z
        { 0, 1, 5, 4 }, { 2, 3, 7, 6 },       // -y, +y
        { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };     // -x, +x
    vector3df corner[8];
    for (int i = 0; i < 8; i++)
        corner[i] = c + hx * ((i & 1) ? 1.0f : -1.0f) +
                    hy * ((i & 2) ? 1.0f : -1.0f) +
                    hz * ((i & 4) ? 1.0f : -1.0f);
    const vector3df normals[6] = { -hz, hz, -hy, hy, -hx, hx };
    for (int f = 0; f < 6; f++)
    {
        vector3df n = normals[f];
        n.normalize();
        const unsigned short base = (unsigned short)v.size();
        for (int k = 0; k < 4; k++)
        {
            const vector3df& p = corner[quad[f][k]];
            v.push_back({ p.X, p.Y, p.Z, n.X, n.Y, n.Z });
        }
        for (int k : { 0, 1, 2, 0, 2, 3 })
            idx.push_back((unsigned short)(base + k));
    }
}   // addBox

/** A square rod from a to b. */
void addRod(std::vector<GL::MeshVertex>& v, std::vector<unsigned short>& idx,
            const vector3df& a, const vector3df& b, float half)
{
    vector3df d = b - a;
    const float length = d.getLength();
    if (length < 1e-4f)
        return;
    d /= length;
    vector3df x = d.crossProduct(std::fabs(d.Z) < 0.9f ? vector3df(0, 0, 1)
                                                       : vector3df(1, 0, 0));
    x.normalize();
    vector3df y = d.crossProduct(x);
    y.normalize();
    addBox(v, idx, (a + b) * 0.5f, x * half, y * half, d * (length * 0.5f));
}   // addRod
}   // anonymous namespace

// ----------------------------------------------------------------------------
/** Matte shell behind the glass, a lip of darker metal round it, and the
 *  stalk that holds it to the kart. */
void VRMirror::drawHousing(const GL::EyeMatrices& m, int which) const
{
    VRCamera* cam = VRCamera::get();
    vector3df c, r, u, n;
    place(which, c, r, u, n);
    const float k = rigScale();
    const float hw = 0.5f * k * (which == CENTRE ? Tuning::MIRROR_WIDTH
                                                 : Tuning::WING_WIDTH);
    const float hh = 0.5f * k * (which == CENTRE ? Tuning::MIRROR_HEIGHT
                                                 : Tuning::WING_HEIGHT);
    const float lip = 0.009f * k;
    // cockpit space to world
    auto p = [&](const vector3df& l) { return cam->cockpitToWorld(l); };
    auto d = [&](const vector3df& l) { return cam->cockpitDirToWorld(l); };

    std::vector<GL::MeshVertex> shell, trim;
    std::vector<unsigned short> shell_idx, trim_idx;
    // the shell ends just behind the glass, so the two never fight over depth
    addBox(shell, shell_idx, p(c - n * (0.016f * k)), d(r * (hw + lip)),
           d(u * (hh + lip)), d(n * (0.013f * k)));
    for (int s = -1; s <= 1; s += 2)
    {
        addBox(trim, trim_idx, p(c + u * (s * (hh + lip * 0.5f))),
               d(r * (hw + lip)), d(u * (lip * 0.5f)), d(n * (0.004f * k)));
        addBox(trim, trim_idx, p(c + r * (s * (hw + lip * 0.5f))),
               d(r * (lip * 0.5f)), d(u * hh), d(n * (0.004f * k)));
    }
    const vector3df eye = cam->getEyeAnchorLocal();
    if (which == CENTRE)
    {
        // two slim struts down to the sides of the dashboard, like a
        // windscreen frame, clear of the middle of the road
        for (int s = -1; s <= 1; s += 2)
            addRod(shell, shell_idx,
                   p(c + r * (s * hw * 0.92f) - u * hh - n * (0.02f * k)),
                   p(eye + vector3df(s * 0.245f, -0.215f, 0.60f) * k),
                   0.0045f * k);
    }
    else
    {
        // a short arm down and inwards to the fender
        const float side = which == LEFT ? -1.0f : 1.0f;
        const vector3df foot = c + vector3df(-side * 0.055f, -0.13f, 0.01f) * k;
        const vector3df neck = c - u * hh - n * (0.018f * k);
        addRod(shell, shell_idx, p(neck), p(foot), 0.009f * k);
        addBox(trim, trim_idx, p(foot), d(vector3df(0.022f, 0, 0) * k),
               d(vector3df(0, 0.008f, 0) * k), d(vector3df(0, 0, 0.022f) * k));
    }
    static const float matte[3] = { 0.075f, 0.078f, 0.086f };
    static const float metal[3] = { 0.20f, 0.21f, 0.23f };
    GL::drawMesh(m, irr::core::matrix4(), shell.data(), (unsigned)shell.size(),
                 shell_idx.data(), (unsigned)shell_idx.size(), matte);
    GL::drawMesh(m, irr::core::matrix4(), trim.data(), (unsigned)trim.size(),
                 trim_idx.data(), (unsigned)trim_idx.size(), metal);
}   // drawHousing

// ----------------------------------------------------------------------------
/** Depth tested against the scene, so hands and bodywork in front of a mirror
 *  hide it. */
void VRMirror::draw(const GL::EyeMatrices& m)
{
    VRCamera* cam = VRCamera::get();
    const int mirrors = count();
    if (mirrors == 0 || !cam || !cam->isValid() || !m_camera)
        return;
    const float k = rigScale();
    for (int i = 0; i < mirrors; i++)
    {
        const Glass& g = m_glass[i];
        if (!g.valid)
            continue;
        drawHousing(m, i);
        vector3df c, r, u, n;
        place(i, c, r, u, n);
        GL::QuadDesc glass;
        glass.center = cam->cockpitToWorld(c);
        glass.half_x = cam->cockpitDirToWorld(r) * (0.5f * k *
            (i == CENTRE ? Tuning::MIRROR_WIDTH : Tuning::WING_WIDTH));
        glass.half_y = cam->cockpitDirToWorld(u) * (0.5f * k *
            (i == CENTRE ? Tuning::MIRROR_HEIGHT : Tuning::WING_HEIGHT));
        glass.normal = cam->cockpitDirToWorld(n);
        glass.texture = g.texture;
        glass.flip_u = true;        // rear camera image -> mirror image
        glass.blend = false;
        glass.depth_write = true;
        GL::drawQuad(m, glass);
    }
}   // draw

}   // namespace VR

#endif   // ENABLE_OPENXR
