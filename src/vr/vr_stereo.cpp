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

#include "graphics/camera/camera.hpp"
#include "graphics/irr_driver.hpp"
#include "karts/abstract_kart.hpp"
#include "vr/vr_avatar.hpp"
#include "vr/vr_camera.hpp"
#include "vr/vr_gl.hpp"
#include "vr/vr_hud.hpp"
#include "vr/vr_input.hpp"
#include "vr/vr_manager.hpp"
#include "vr/vr_mirror.hpp"
#include "vr/vr_ui_quad.hpp"
#include "vr/vr_wheel.hpp"

namespace VR
{
namespace Stereo
{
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
bool begin(Camera* camera, float dt)
{
    VRCamera::create();
    VRMirror::create();
    VRHud::create();
    VRAvatar::create();
    VRInput::create();
    VRWheel::create();
    // new kart (race start): sit the player in the seat
    if (!VRCamera::get()->getKart() || VRCamera::get()->getKart() != camera->getKart())
        VRManager::get()->requestRecenter();
    VRCamera::get()->update(dt, camera->getKart());
    VRAvatar::get()->update(dt, camera->getKart());
    VRWheel::get()->update(dt, camera->getKart());
    return VRCamera::get()->isValid();
}   // begin

// ----------------------------------------------------------------------------
bool isMenuVisible() { return UIQuad::isMenuVisible(); }

// ----------------------------------------------------------------------------
bool captureHUD(Camera* camera, RaceGUIBase* gui, float dt)
{
    return VRHud::get()->capture(camera, gui, dt);
}   // captureHUD

// ----------------------------------------------------------------------------
void updateMirror(float dt)
{
    if (VRMirror::get())
        VRMirror::get()->update(dt);
}   // updateMirror

// ----------------------------------------------------------------------------
void releaseWorldResources()
{
    if (VRMirror::get())
        VRMirror::get()->release();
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
    node->setProjectionMatrix(
        vr->getProjection(eye, Tuning::EYE_NEAR_PLANE, node->getFarValue()),
        false);
}   // setupEyeCamera

// ----------------------------------------------------------------------------
void finishEye(int eye, unsigned scene_depth, unsigned scene_w,
               unsigned scene_h, unsigned eye_w, unsigned eye_h)
{
    // Overlays are drawn after the scene was blitted into the eye image:
    // first re-create the scene depth so they are occluded correctly.
    GL::EyeMatrices m;
    m.view = irr_driver->getViewMatrix();
    m.proj = irr_driver->getProjMatrix();
    GL::copySceneDepth(scene_depth, scene_w, scene_h, eye_w, eye_h);
    if (VRWheel::get())
        VRWheel::get()->draw(m);
    if (VRAvatar::get())
        VRAvatar::get()->drawFallback(m);
    if (VRMirror::get())
        VRMirror::get()->draw(m);
    if (VRHud::get())
        VRHud::get()->drawDashboard(m);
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
