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

#ifndef HEADER_VR_AVATAR_HPP
#define HEADER_VR_AVATAR_HPP

#ifdef ENABLE_OPENXR

#include "vr/vr_gl.hpp"
#include "vr/vr_input.hpp"
#include "vr/vr_rig.hpp"

#include <string>
#include <vector>

class AbstractKart;
namespace GE { struct Armature; }
namespace SP { class SPMeshNode; }

namespace VR
{
/** The local player's seated character body, driven by the headset and
 *  controllers. Everything is client side and visual:
 *   - the driver's head is hidden for the first-person view,
 *   - the character's own arms, hands and fingers follow the controllers
 *     (IK in the mesh's space); hips and legs stay as animated by STK,
 *   - only karts without a driver rig (e.g. a black hole add-on) get
 *     procedural gloves and sleeves instead.
 *  The kart's hitbox, physics and networked state are never touched. */
class VRAvatar
{
private:
    const AbstractKart* m_kart = NULL;
    SP::SPMeshNode* m_node = NULL;
    unsigned m_armature_index = 0;
    std::string m_ident;
    Rig::Result m_rig;
    bool m_scanned = false;
    bool m_driver = false;        // the kart has a rigged driver

    // Visual steering wheel of the model (cockpit / kart-local space)
    bool m_wheel_found = false;
    irr::core::vector3df m_wheel_center;
    float m_wheel_radius = 0.0f;
    int m_steer_joint = -1;       // mesh wide joint index of the wheel bone
    // The wheel bone in its armature, and the wheel's hub and axis in the
    // bind pose (axis towards the driver)
    int m_steer_armature = -1, m_steer_local = -1;
    irr::core::vector3df m_hub_bind, m_axis_bind;
    float m_wheel_angle = 0.0f;   // degrees to turn the model's wheel by

    // Per frame controller targets in mesh space
    struct Target
    {
        bool valid = false;
        irr::core::vector3df pos, fwd, up, pole;
        float roll = 0.0f;
        float curl[5] = { 0, 0, 0, 0, 0 };
    } m_targets[NUM_HANDS];
    irr::core::vector3df m_lean;          // shoulder shift following the head
    bool m_hide_head = true;
    bool m_anchor_latched = false;
    irr::core::vector3df m_anchor;

    static VRAvatar* s_instance;
    void scan();
    void findWheel();
    void turnWheel(GE::Armature& arm);
    void holdStraight();
    bool meshToKart(irr::core::matrix4& out) const;
    void onPose(GE::Armature& arm);
    void solveArm(GE::Armature& arm, int side);
    void curlFingers(GE::Armature& arm, int side);
    void updateEyeAnchor();

public:
    static VRAvatar* get() { return s_instance; }
    static void create();
    static void destroy();

    /** Once per frame, after STK animated the scene: (re)attaches to the
     *  local kart, computes the IK targets and re-skins the driver. */
    void update(float dt, const AbstractKart* kart);
    /** Once per frame, after the steering wheel was solved: turns the
     *  model's own wheel to `wheel_deg` (clockwise as the driver sees it) and
     *  skins the model. STK animates that wheel from its physics steering,
     *  which a drift turns by itself; in the cockpit it follows the hands. */
    void pose(float wheel_deg);
    /** Draws procedural gloves/sleeves for karts without a driver rig. */
    void drawFallback(const GL::EyeMatrices& m);
    bool hasRiggedDriver() const { return m_driver; }
    /** Centre (kart-local) and radius of the model's own steering wheel. */
    bool getSteeringWheel(irr::core::vector3df& center, float& radius) const;
    /** The kart's solid bodywork as a triangle list (kart-local), without
     *  what may rightly sit in front of an instrument: the driver's arms and
     *  head and the steering wheel. */
    void getBodyTriangles(std::vector<irr::core::vector3df>& out) const;
    /** Releases the scene node; call before the world is destroyed. */
    void detach();
};   // VRAvatar

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
