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

#include "vr/vr_stereo.hpp"

#include "config/user_config.hpp"
#include "graphics/camera/camera.hpp"
#include "graphics/irr_driver.hpp"
#include "karts/abstract_kart.hpp"
#include "karts/kart_properties.hpp"
#include "karts/skidding.hpp"
#include "vr/vr_avatar.hpp"
#include "vr/vr_camera.hpp"
#include "vr/vr_dash.hpp"
#include "vr/vr_gl.hpp"
#include "vr/vr_gl_state.hpp"
#include "vr/vr_hooks.hpp"
#include "vr/vr_hud.hpp"
#include "vr/vr_input.hpp"
#include "vr/vr_manager.hpp"
#include "vr/vr_mirror.hpp"
#include "vr/vr_ui_quad.hpp"
#include "vr/vr_wheel.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>

namespace VR
{
namespace Stereo
{
namespace
{
/** Comfort vignette amount 0..1, smoothed: how much the world is rushing. */
float s_motion = 0.0f;

void updateMotion(float dt, const AbstractKart* kart)
{
    VRCamera* cam = VRCamera::get();
    float target = 0.0f;
    if (kart && cam && cam->isValid())
    {
        const float top = std::max(5.0f,
            kart->getKartProperties()->getEngineMaxSpeed());
        const float speed = std::min(1.0f, std::fabs(cam->getSpeed()) / top);
        target = 0.75f * speed;
        // turning and drifting
        target = std::max(target, std::min(1.0f,
            std::fabs(cam->getYawRate()) / 1.4f) * std::min(1.0f, speed * 2.0f));
        const Skidding* skid = kart->getSkidding();
        if (skid && (skid->getSkidState() == Skidding::SKID_ACCUMULATE_LEFT ||
                     skid->getSkidState() == Skidding::SKID_ACCUMULATE_RIGHT))
            target = std::max(target, 0.7f);
        // airborne and bumps
        if (!cam->isGrounded())
            target = 1.0f;
        target = std::max(target,
                          std::min(1.0f, std::fabs(cam->getBumpSpeed()) * 3.0f));
    }
    if (dt <= 0.0f)
        return;
    const float rate = target > s_motion ? 6.0f : 2.0f;
    s_motion += (target - s_motion) * std::min(1.0f, dt * rate);
}   // updateMotion

void drawComfortVignette(const irr::core::matrix4& proj)
{
    const int level = std::max(0, std::min(3,
                          (int)UserConfigParams::m_vr_vignette));
    static const bool force = getenv("STK_VR_SIM_VIGNETTE") != NULL;
    const float motion = force ? 1.0f : s_motion;
    VRCamera* cam = VRCamera::get();
    const float spin = cam ? cam->comfort().getSpinDarkness() : 0.0f;
    // off by default: no cost
    if ((level == 0 || motion < 0.02f) && spin < 0.02f)
        return;
    static const float strength[4] = { 0.0f, 0.60f, 0.78f, 0.92f };
    static const float inner[4]    = { 0.75f, 1.00f, 0.83f, 0.68f };
    // centre on this eye's forward direction (the projection is asymmetric)
    float v[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
    proj.multiplyWith1x4Matrix(v);
    const float cx = std::fabs(v[3]) > 1e-4f ? v[0] / v[3] : 0.0f;
    const float cy = std::fabs(v[3]) > 1e-4f ? v[1] / v[3] : 0.0f;
    const float r = inner[level] - 0.10f * motion;
    GL::drawVignette(cx, cy, r, r + 0.45f,
                     std::max(strength[level] * motion, 0.8f * spin));
}   // drawComfortVignette

// ----------------------------------------------------------------------------
/** "Reference marks": two faint level ticks out to the sides and a small mark
 *  low in the middle. They hold still relative to the seat and the horizon,
 *  which gives the inner ear something to agree with. */
void drawReferenceMarks(const GL::EyeMatrices& m)
{
    VRCamera* cam = VRCamera::get();
    if (!UserConfigParams::m_vr_reference || !cam || !cam->isValid())
        return;
    irr::core::vector3df f = cam->view().forward;
    f.Y = 0.0f;
    if (f.getLengthSQ() < 0.01f)
        return;
    f.normalize();
    const irr::core::vector3df up(0, 1, 0);
    const irr::core::vector3df right = up.crossProduct(f);
    const float k = rigScale();
    auto mark = [&](float azimuth, float elevation, float distance,
                    float half_w, float half_h)
    {
        const float a = azimuth * 3.14159265f / 180.0f;
        const float e = elevation * 3.14159265f / 180.0f;
        const irr::core::vector3df flat = f * cosf(a) + right * sinf(a);
        const irr::core::vector3df d = flat * cosf(e) + up * sinf(e);
        GL::QuadDesc q;
        q.center = cam->viewAnchor() + d * (distance * k);
        q.half_x = up.crossProduct(flat) * (half_w * k);
        q.half_y = up * (half_h * k);
        q.normal = -d;
        q.color[3] = 0.4f;
        q.depth_test = false;
        GL::drawQuad(m, q);
    };
    mark(-30.0f, 0.0f, 2.0f, 0.075f, 0.005f);
    mark(30.0f, 0.0f, 2.0f, 0.075f, 0.005f);
    mark(0.0f, -32.0f, 1.2f, 0.008f, 0.008f);   // below the dashboard
}   // drawReferenceMarks
}   // anonymous namespace

// ----------------------------------------------------------------------------
void resetViewport(unsigned w, unsigned h) { GL::resetViewport(w, h); }

// ----------------------------------------------------------------------------
bool targetSize(unsigned& w, unsigned& h)
{
    VRManager* vr = VRManager::get();
    if (!vr || vr->getEyeWidth() == 0)
        return false;
    w = vr->getEyeWidth();
    h = vr->getEyeHeight();
    return true;
}   // targetSize

// ----------------------------------------------------------------------------
bool available(bool is_loading)
{
    VRManager* vr = VRManager::get();
    if (!vr || is_loading || !VRManager::isRendering() || !vr->shouldRender() ||
        !vr->hasViews() || !vr->hasHeadPose())
        return false;
    // One local player gets the cockpit; split screen stays flat.
    if (Camera::getNumCameras() != 1)
        return false;
    return Camera::getCamera(0)->getKart() != NULL;
}   // available

// ----------------------------------------------------------------------------
bool begin(Camera* camera, float)
{
    // Real frame time: STK's dt is quantised to physics ticks and is zero on
    // many frames at headset refresh rates.
    typedef std::chrono::steady_clock Clock;
    static Clock::time_point last = Clock::now();
    const Clock::time_point now = Clock::now();
    const float dt = std::max(0.001f, std::min(0.1f,
        std::chrono::duration<float>(now - last).count()));
    last = now;
    VRCamera::create();
    VRMirror::create();
    VRHud::create();
    VRDash::create();
    VRAvatar::create();
    VRInput::create();
    VRWheel::create();
    // new kart (race start): sit the player in the seat
    if (!VRCamera::get()->getKart() || VRCamera::get()->getKart() != camera->getKart())
        VRManager::get()->requestRecenter();
    VRCamera::get()->update(dt, camera->getKart());
    VRAvatar::get()->update(dt, camera->getKart());
    VRWheel::get()->update(dt, camera->getKart());
    VRAvatar::get()->pose(VRWheel::get()->getAngleDeg());
    updateMotion(dt, camera->getKart());
    return VRCamera::get()->isValid();
}   // begin

// ----------------------------------------------------------------------------
bool isMenuVisible() { return UIQuad::isMenuVisible(); }
bool reduceEffects() { return UserConfigParams::m_vr_shake_fx; }

// ----------------------------------------------------------------------------
bool captureHUD(Camera* camera, RaceGUIBase* gui, float dt)
{
    return VRHud::get()->capture(camera, gui, dt);
}   // captureHUD

// ----------------------------------------------------------------------------
void hideHUD()
{
    if (VRHud::get())
        VRHud::get()->invalidate();
}   // hideHUD

// ----------------------------------------------------------------------------
void updateDashboard(Camera* camera)
{
    // only the 3D Dashboard HUD mode has a dashboard
    if (VRHud::mode() == 0)
        VRDash::get()->update(camera->getKart());
    else
        VRDash::get()->invalidate();
}   // updateDashboard

// ----------------------------------------------------------------------------
void updateMirror(ShaderBasedRenderer* renderer, float dt)
{
    if (VRMirror::get())
        VRMirror::get()->update(renderer, dt);
}   // updateMirror

// ----------------------------------------------------------------------------
void releaseWorldResources()
{
    if (VRMirror::get())
        VRMirror::get()->release();
    if (VRDash::get())
        VRDash::get()->forgetKart();
    // the kart nodes are about to be deleted
    if (VRAvatar::get())
        VRAvatar::get()->detach();
    if (VRCamera::get())
        VRCamera::get()->forgetKart();
    s_motion = 0.0f;
}   // releaseWorldResources

// ----------------------------------------------------------------------------
bool acquireEye(int eye, unsigned& fbo, unsigned& w, unsigned& h)
{
    VRManager* vr = VRManager::get();
    if (!vr->acquireEye(eye, fbo))
        return false;
    w = vr->getEyeWidth();
    h = vr->getEyeHeight();
    return true;
}   // acquireEye

// ----------------------------------------------------------------------------
void setupEyeCamera(int eye, irr::scene::ICameraSceneNode* node)
{
    VRManager* vr = VRManager::get();
    irr::core::vector3df pos, target, up;
    // Only the dedicated Look-Back button turns the view around. Turning the
    // head (physical look-back) must never flip the camera.
    const bool flip = VRInput::get() && VRInput::get()->isLookBackButtonHeld();
    VRCamera::get()->getEyeCamera(eye, flip, pos, target, up);
    node->setPosition(pos);
    node->setTarget(target);
    node->setUpVector(up);
    // The camera node is parented to the scene root, but its absolute
    // transform is only refreshed in OnAnimate (already run this frame).
    node->updateAbsolutePosition();
    // the node's own near plane too: ambient occlusion and the first shadow
    // cascade are worked out from it (it rebuilds the projection, so first)
    node->setNearValue(Tuning::EYE_NEAR_PLANE);
    node->setProjectionMatrix(
        vr->getProjection(eye, Tuning::EYE_NEAR_PLANE, node->getFarValue()),
        false);
}   // setupEyeCamera

// ----------------------------------------------------------------------------
void setupShadowCamera(irr::scene::ICameraSceneNode* node)
{
    VRManager* vr = VRManager::get();
    const bool flip = VRInput::get() && VRInput::get()->isLookBackButtonHeld();
    irr::core::vector3df pos[2], target[2], up[2];
    for (int eye = 0; eye < 2; eye++)
        VRCamera::get()->getEyeCamera(eye, flip, pos[eye], target[eye],
                                      up[eye]);
    const irr::core::vector3df middle = (pos[0] + pos[1]) * 0.5f;
    node->setPosition(middle);
    node->setTarget(middle + (target[0] - pos[0]));
    node->setUpVector(up[0]);
    node->updateAbsolutePosition();
    // the union of both fields of view, with a little to spare
    const XrFovf& l = vr->getEyeView(0).xr_fov;
    const XrFovf& r = vr->getEyeView(1).xr_fov;
    node->setNearValue(Tuning::EYE_NEAR_PLANE);
    node->setProjectionMatrix(VRManager::getProjection(
        1.08f * tanf(std::min(l.angleLeft, r.angleLeft)),
        1.08f * tanf(std::max(l.angleRight, r.angleRight)),
        1.08f * tanf(std::max(l.angleUp, r.angleUp)),
        1.08f * tanf(std::min(l.angleDown, r.angleDown)),
        Tuning::EYE_NEAR_PLANE, node->getFarValue()), false);
}   // setupShadowCamera

// ----------------------------------------------------------------------------
void finishEye(int eye, unsigned scene_depth, unsigned scene_w,
               unsigned scene_h, unsigned eye_w, unsigned eye_h)
{
    // Overlays are drawn after the scene was blitted into the eye image:
    // first re-create the scene depth so they are occluded correctly.
    debugPass("cockpit overlays");
    GL::StateGuard guard;
    GL::EyeMatrices m;
    m.view = irr_driver->getViewMatrix();
    m.proj = irr_driver->getProjMatrix();
    GL::beginOverlays();
    GL::checkFramebuffer("eye", eye_w, eye_h);
    GL::copySceneDepth(scene_depth, scene_w, scene_h, eye_w, eye_h);
    // Under the cockpit props, so the dashboard and mirror stay readable.
    drawComfortVignette(m.proj);
    if (VRWheel::get())
        VRWheel::get()->draw(m);
    if (VRAvatar::get())
        VRAvatar::get()->drawFallback(m);
    if (VRMirror::get())
        VRMirror::get()->draw(m);
    if (VRDash::get())
        VRDash::get()->draw(m);
    if (VRHud::get())
        VRHud::get()->drawDashboard(m);
    if (VRDash::get())
        VRDash::get()->drawDock(m);      // frame of the docked menu screen
    drawReferenceMarks(m);
    if (VRCamera::get())
    {
        const float dark = VRCamera::get()->comfort().getBlink();
        if (dark > 0.0f)        // everything, the cockpit included
            GL::drawVignette(0.0f, 0.0f, -2.0f, -1.0f, dark);
    }
    GL::logErrors("eye overlays");
    GL::restoreState();
    VRManager::get()->releaseEye(eye);
}   // finishEye

// ----------------------------------------------------------------------------
void end()
{
    VRManager::get()->setEyesRendered();
}   // end

}   // namespace Stereo
}   // namespace VR

#endif   // ENABLE_OPENXR
