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

#include "vr/vr_hud.hpp"

#include "config/user_config.hpp"
#include "graphics/2dutils.hpp"
#include "graphics/camera/camera.hpp"
#include "graphics/gl_headers.hpp"
#include "graphics/irr_driver.hpp"
#include "guiengine/engine.hpp"
#include "guiengine/scalable_font.hpp"
#include "states_screens/race_gui_base.hpp"
#include "vr/vr_camera.hpp"
#include "vr/vr_manager.hpp"
#include "utils/log.hpp"

#include <algorithm>
#include <cmath>

using irr::core::vector3df;

namespace VR
{
VRHud* VRHud::s_instance = NULL;

void VRHud::create() { if (!s_instance) s_instance = new VRHud(); }
void VRHud::destroy() { delete s_instance; s_instance = NULL; }

VRHud::~VRHud() { release(); }

// ----------------------------------------------------------------------------
void VRHud::release()
{
    if (m_fbo) glDeleteFramebuffers(1, &m_fbo);
    if (m_tex) glDeleteTextures(1, &m_tex);
    if (m_panel_fbo) glDeleteFramebuffers(1, &m_panel_fbo);
    if (m_panel_tex) glDeleteTextures(1, &m_panel_tex);
    m_fbo = m_tex = m_panel_fbo = m_panel_tex = 0;
    m_w = m_h = 0;
}   // release

// ----------------------------------------------------------------------------
int VRHud::mode()
{
    return std::max(0, std::min(2, (int)UserConfigParams::m_vr_hud_mode));
}   // mode

// ----------------------------------------------------------------------------
/** An RGBA8 colour target that is complete on GL 3.3 and GLES 3.0: linear
 *  filtering without mipmaps. */
static bool createTarget(unsigned w, unsigned h, unsigned& fbo, unsigned& tex)
{
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                           GL_TEXTURE_2D, tex, 0);
    const bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) ==
                    GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!ok)
        Log::error("VRHud", "Incomplete %ux%u HUD framebuffer", w, h);
    return ok;
}   // createTarget

// ----------------------------------------------------------------------------
bool VRHud::ensure(unsigned w, unsigned h)
{
    if (m_tex && w == m_w && h == m_h)
        return true;
    release();
    if (!createTarget(w, h, m_fbo, m_tex) ||
        !createTarget(Tuning::HUD_PANEL_W, Tuning::HUD_PANEL_H, m_panel_fbo,
                      m_panel_tex))
    {
        release();
        return false;
    }
    m_w = w;
    m_h = h;
    return true;
}   // ensure

// ----------------------------------------------------------------------------
/** STK pins its HUD to the window edges, which would be mostly empty space on
 *  a small panel: copy just the used areas, enlarged, into the dashboard.
 *  Source units are window heights, measured from the bottom left. */
void VRHud::compose()
{
    const float W = (float)m_w, H = (float)m_h, C = 0.5f * W;
    const int PW = (int)Tuning::HUD_PANEL_W, PH = (int)Tuning::HUD_PANEL_H;
    glBindFramebuffer(GL_FRAMEBUFFER, m_panel_fbo);
    glViewport(0, 0, PW, PH);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_panel_fbo);
    auto copy = [&](float x0, float y0, float x1, float y1,
                    int dx0, int dy0, int dx1, int dy1)
    {
        auto cx = [&](float v) { return (int)std::max(0.0f, std::min(W, v)); };
        glBlitFramebuffer(cx(x0), (int)y0, cx(x1), (int)y1, dx0, dy0, dx1, dy1,
                          GL_COLOR_BUFFER_BIT, GL_LINEAR);
    };
    // minimap (bottom left), kart list (left edge)
    copy(0, 0, 0.41f * H, 0.41f * H,                     0, 0, 268, 268);
    copy(0, 0.56f * H, 0.17f * H, H,                     0, 272, 93, PH);
    // speed, nitro, rank (bottom right)
    copy(W - 0.38f * H, 0.01f * H, W - 0.02f * H, 0.33f * H,
         700, 0, PW, 288);
    // held item (top centre), timer and lap (top right)
    copy(C - 0.20f * H, 0.80f * H, C + 0.20f * H, H,     362, 372, 642, PH);
    copy(W - 0.34f * H, 0.84f * H, W, H,                 644, 324, PW, PH);
    // countdown, wrong way and race messages (centre)
    copy(C - 0.45f * H, 0.33f * H, C + 0.45f * H, 0.75f * H,
         250, 130, 700, 340);
}   // compose

// ----------------------------------------------------------------------------
bool VRHud::capture(Camera* camera, RaceGUIBase* gui, float dt)
{
    m_valid = false;
    if (mode() == 2)
        return false;

    // The HUD is drawn at the window's size on purpose: STK lays it out in
    // window pixels and Irrlicht flips viewports against the window height,
    // so a smaller target would receive nothing.
    const irr::core::dimension2du win = irr_driver->getActualScreenSize();
    if (win.Width < 16 || win.Height < 16 || !ensure(win.Width, win.Height))
        return false;

    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    GL::resetViewport(win.Width, win.Height);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    if (gui)
        gui->renderPlayerView(camera, dt);
    GUIEngine::render(dt, false);

    // Subtle badge when physical look-back firing is armed (head turned
    // past the configured angle): shots now go backwards.
    VRCamera* vc = VRCamera::get();
    if (vc && vc->isHeadLookingBack())
    {
        const int w = (int)win.Width, h = (int)win.Height;
        irr::core::recti r(w / 2 - h * 16 / 100, h * 58 / 100,
                           w / 2 + h * 16 / 100, h * 65 / 100);
        GL32_draw2DRectangle(irr::video::SColor(170, 230, 120, 0), r);
        GUIEngine::getFont()->draw(L"REAR FIRE", r,
            irr::video::SColor(255, 255, 255, 255), true, true);
    }

    glDisable(GL_SCISSOR_TEST);
    compose();
    glBindFramebuffer(GL_FRAMEBUFFER, irr_driver->getDefaultFramebuffer());
    GL::resetViewport(win.Width, win.Height);

    VRManager* vr = VRManager::get();
    const unsigned PW = Tuning::HUD_PANEL_W, PH = Tuning::HUD_PANEL_H;
    unsigned fbo = 0;
    if (mode() == 1 && vr && vr->beginHUD(PW, PH, fbo))
    {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, m_panel_fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
        glBlitFramebuffer(0, 0, PW, PH, 0, 0, PW, PH, GL_COLOR_BUFFER_BIT,
                          GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, irr_driver->getDefaultFramebuffer());
        GL::resetViewport(win.Width, win.Height);
        // Head-locked stereo layer in front of the player (view space,
        // OpenXR convention: -Z is forward).
        vr->endHUD(true);
        XrPosef pose;
        pose.orientation = { 0, 0, 0, 1 };
        pose.position = { 0.0f, -0.10f + (float)UserConfigParams::m_vr_hud_height,
            -(Tuning::HUD_FLOAT_DIST + (float)UserConfigParams::m_vr_hud_distance) };
        const float scale = std::max(0.3f, (float)UserConfigParams::m_vr_hud_scale);
        const float fw = Tuning::HUD_FLOAT_WIDTH * scale;
        vr->placeHUDQuad(pose, fw, fw * (float)PH / (float)PW,
                         (float)UserConfigParams::m_vr_hud_opacity);
        m_floating_ready = true;
    }
    else
        m_floating_ready = false;
    m_valid = true;
    return true;
}   // capture

// ----------------------------------------------------------------------------
void VRHud::drawDashboard(const GL::EyeMatrices& m)
{
    VRCamera* cam = VRCamera::get();
    // floating mode normally uses its own layer; fall back to the panel
    if (!m_valid || mode() == 2 || m_floating_ready || !cam || !cam->isValid())
        return;
    const float scale = std::max(0.3f, (float)UserConfigParams::m_vr_hud_scale);
    const vector3df eye = cam->getEyeAnchorLocal();
    const float k = rigScale();
    const vector3df center_local = eye + vector3df(0.0f,
        -Tuning::HUD_DOWN + UserConfigParams::m_vr_hud_height,
        Tuning::HUD_FWD + UserConfigParams::m_vr_hud_distance) * k;
    vector3df n = eye - center_local;       // faces the driver
    n.normalize();
    vector3df right_l(1, 0, 0);
    vector3df up_l = n.crossProduct(right_l);
    up_l.normalize();
    if (up_l.Y < 0) up_l = -up_l;

    const float half_w = Tuning::HUD_WIDTH * scale * 0.5f * k;
    const float half_h = half_w * (float)Tuning::HUD_PANEL_H /
                         (float)Tuning::HUD_PANEL_W;
    const vector3df center = cam->cockpitToWorld(center_local);
    const vector3df wx = cam->cockpitDirToWorld(right_l);
    const vector3df wy = cam->cockpitDirToWorld(up_l);
    const vector3df wn = cam->cockpitDirToWorld(n);
    const float curve = 1.0f / Tuning::HUD_CURVE_RADIUS;

    // dark backing so text stays readable over bright tracks
    GL::QuadDesc back;
    back.center = center - wn * 0.003f;
    back.half_x = wx * half_w;
    back.half_y = wy * half_h;
    back.normal = wn;
    back.curve = curve;
    back.color[0] = 0.02f; back.color[1] = 0.03f; back.color[2] = 0.05f;
    back.color[3] = std::max(0.0f, std::min(1.0f,
                              (float)UserConfigParams::m_vr_hud_opacity));
    GL::drawQuad(m, back);

    GL::QuadDesc hud;
    hud.center = center;
    hud.half_x = wx * half_w;
    hud.half_y = wy * half_h;
    hud.normal = wn;
    hud.curve = curve;
    hud.texture = m_panel_tex;
    hud.premultiplied = true;
    GL::drawQuad(m, hud);
}   // drawDashboard

}   // namespace VR

#endif   // ENABLE_OPENXR
