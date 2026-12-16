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

#ifndef HEADER_VR_STEREO_HPP
#define HEADER_VR_STEREO_HPP

#ifdef ENABLE_OPENXR

#include <irrlicht.h>

class Camera;

namespace VR
{
/** The bridge between STK's renderer (ShaderBasedRenderer::renderVR) and the
 *  VR module: eye selection, camera placement, cockpit overlays. Keeps the
 *  renderer hook small. */
namespace Stereo
{
    /** Eye resolution; used to size STK's render targets at world load. */
    bool targetSize(unsigned& w, unsigned& h);
    /** True when this frame can be rendered in stereo: the headset is
     *  displaying, one local player, a kart to sit in, not loading. */
    bool available(bool is_loading);
    /** Per frame: advances the cockpit (bump solver, look-back detector). */
    bool begin(Camera* camera, float dt);
    bool acquireEye(int eye, unsigned& fbo, unsigned& w, unsigned& h);
    /** Positions the camera node for the eye and sets its projection. */
    void setupEyeCamera(int eye, irr::scene::ICameraSceneNode* node);
    /** Draws the in-cockpit overlays (3D HUD, mirror quad, wheel, hands)
     *  into the currently bound eye framebuffer, then releases the eye.
     *  `scene_depth` is STK's scene depth (may be 0 when unavailable). */
    void finishEye(int eye, unsigned scene_depth, unsigned scene_w,
                   unsigned scene_h, unsigned eye_w, unsigned eye_h);
    void end();
}   // namespace Stereo

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
