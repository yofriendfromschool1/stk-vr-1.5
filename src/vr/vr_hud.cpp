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

#include <algorithm>
#include <cmath>

using irr::core::vector3df;

namespace VR
{
VRHud* VRHud::s_instance = NULL;

void VRHud::create() { if (!s_instance) s_instance = new VRHud(); }
void VRHud::destroy() { delete s_instance; s_instance = NULL; }

VRHud::~VRHud()
{
    if (m_fbo) glDeleteFramebuffers(1, &m_fbo);
    if (m_tex) glDeleteTextures(1, &m_tex);
}

// ----------------------------------------------------------------------------
int VRHud::mode()
{
    return std::max(0, std::min(2, (int)UserConfigParams::m_vr_hud_mode));
}   // mode

// ----------------------------------------------------------------------------
void VRHud::ensure(unsigned w, unsigned h)
{
    if (m_tex && w == m_w && h == m_h)
        return;
    if (m_fbo) glDeleteFramebuffers(1, &m_fbo);
    if (m_tex) glDeleteTextures(1, &m_tex);
    m_w = w;
    m_h = h;
    glGenTextures(1, &m_tex);
    glBindTexture(GL_TEXTURE_2D, m_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &m_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                           GL_TEXTURE_2D, m_tex, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}   // ensure

// ----------------------------------------------------------------------------
bool VRHud::capture(Camera* camera, RaceGUIBase* gui, float dt)
{
    m_valid = false;
    if (mode() == 2)
        return false;

    // Same aspect as the window: STK lays the HUD out in window pixels.
    const irr::core::dimension2du win = irr_driver->getActualScreenSize();
#ifdef ANDROID
    const unsigned h = 432;
#else
    const unsigned h = 576;
#endif
    const unsigned w = (unsigned)(h * (float)win.Width / (float)win.Height) & ~1u;
    ensure(w, h);

    // Draw 2D with the viewport matching the offscreen target; STK's 2D
    // helpers normalise by the window size, so the layout simply scales.
    VRManager* vr = VRManager::get();
    bool floating = mode() == 1 && vr;
    unsigned fbo = m_fbo;
    if (floating && !vr->beginHUD(w, h, fbo))
        floating = false;   // no floating layer available: use the panel
    glBindFramebuffer(GL_FRAMEBUFFER, floating ? fbo : m_fbo);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    irr_driver->getVideoDriver()->setViewPort(irr::core::recti(0, 0, w, h));

    if (gui)
        gui->renderPlayerView(camera, dt);
    GUIEngine::render(dt, false);

    // Subtle badge when physical look-back firing is armed (head turned
    // past the configured angle): shots now go backwards.
    VRCamera* vc = VRCamera::get();
    if (vc && vc->isHeadLookingBack())
    {
        const int sw = (int)win.Width, sh = (int)win.Height;
        irr::core::recti r(sw * 42 / 100, sh * 80 / 100,
                           sw * 58 / 100, sh * 87 / 100);
        GL32_draw2DRectangle(irr::video::SColor(170, 230, 120, 0), r);
        GUIEngine::getFont()->draw(L"REAR FIRE", r,
            irr::video::SColor(255, 255, 255, 255), true, true);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, irr_driver->getDefaultFramebuffer());
    irr_driver->getVideoDriver()->setViewPort(
        irr::core::recti(0, 0, win.Width, win.Height));
    if (floating)
    {
        // Head-locked stereo layer in front of the player (view space,
        // OpenXR convention: -Z is forward).
        vr->endHUD(true);
        XrPosef pose;
        pose.orientation = { 0, 0, 0, 1 };
        pose.position = { 0.0f, -0.10f + (float)UserConfigParams::m_vr_hud_height,
            -(Tuning::HUD_FLOAT_DIST + (float)UserConfigParams::m_vr_hud_distance) };
        const float scale = std::max(0.3f, (float)UserConfigParams::m_vr_hud_scale);
        const float fw = Tuning::HUD_FLOAT_WIDTH * scale;
        vr->placeHUDQuad(pose, fw, fw * (float)h / (float)w,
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
    if (!m_valid || mode() != 0 || !cam || !cam->isValid())
        return;
    const float scale = std::max(0.3f, (float)UserConfigParams::m_vr_hud_scale);
    const vector3df eye = cam->getEyeAnchorLocal();
    const vector3df center_local = eye + vector3df(0.0f,
        -Tuning::HUD_DOWN + UserConfigParams::m_vr_hud_height,
        Tuning::HUD_FWD + UserConfigParams::m_vr_hud_distance);
    vector3df n = eye - center_local;       // faces the driver
    n.normalize();
    vector3df right_l(1, 0, 0);
    vector3df up_l = n.crossProduct(right_l);
    up_l.normalize();
    if (up_l.Y < 0) up_l = -up_l;

    const float half_w = Tuning::HUD_WIDTH * scale * 0.5f;
    const float half_h = half_w * (float)m_h / (float)m_w;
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
    hud.texture = m_tex;
    GL::drawQuad(m, hud);
}   // drawDashboard

}   // namespace VR

#endif   // ENABLE_OPENXR
