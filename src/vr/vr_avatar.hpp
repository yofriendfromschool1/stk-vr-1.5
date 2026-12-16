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
 *   - the upper body (arms/hands/fingers) follows the controllers with a
 *     lightweight two-bone IK from the seated shoulders; hips/legs stay
 *     exactly as in the vanilla animation,
 *   - karts without a rigged driver (abstract / add-on karts) get procedural
 *     hands and forearms instead.
 *  The kart's hitbox, physics and networked state are never touched. */
class VRAvatar
{
public:
    /** Arm bones of one side, grouped by role. Names differ per kart
     *  (Arm1.R, UpperArm.L, Bras-R ...), so they are classified by name
     *  and by their depth in the skeleton hierarchy. */
    struct Limb
    {
        std::vector<int> upper;        // shoulder segment(s)
        std::vector<int> lower;        // forearm segment(s)
        int hand = -1;
        bool valid() const
        { return !upper.empty() && !lower.empty() && hand >= 0; }
    };

private:
    const AbstractKart* m_kart = NULL;
    SP::SPMeshNode* m_node = NULL;
    unsigned m_armature_index = 0;
    std::string m_ident;
    int m_head = -1;
    std::vector<int> m_head_subtree;
    Limb m_limbs[NUM_HANDS];
    std::string m_steer_name;      // kart's visual steering wheel bone
    bool m_scanned = false;
    bool m_rigged = false;        // has a head bone
    bool m_has_arms = false;      // both limbs found

    // Per frame controller targets in STK world space
    struct Target
    {
        bool valid = false;
        irr::core::vector3df pos;
        irr::core::vector3df fwd, up, right;   // hand orientation
        irr::core::vector3df pole;             // elbow hint (world)
        float roll = 0.0f;
        float curl[5] = { 0, 0, 0, 0, 0 };
    } m_targets[NUM_HANDS];
    irr::core::vector3df m_lean_world;    // shoulder shift following the head
    bool m_hide_head = true;
    bool m_logged_anchor = false;

    static VRAvatar* s_instance;
    void scan();
    void onPose(GE::Armature& arm);
    void solveLimb(GE::Armature& arm, int side,
                   const irr::core::matrix4& inv_node);
    void updateEyeAnchor();

public:
    static VRAvatar* get() { return s_instance; }
    static void create();
    static void destroy();

    /** Once per frame: (re)attaches to the local kart, computes IK targets
     *  from the controllers and keeps the eye anchor on the driver's head. */
    void update(float dt, const AbstractKart* kart);
    /** Draws procedural hands/forearms for karts without arm bones. */
    void drawFallback(const GL::EyeMatrices& m);
    bool hasRiggedDriver() const { return m_rigged; }
    bool hasArmBones() const { return m_has_arms; }
    /** World position of the kart's own steering wheel, if its model has one
     *  (a "Steer"/"steering"/"Volant" bone). */
    bool getSteeringWheel(irr::core::vector3df& center_world) const;
    void detach();
};   // VRAvatar

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
