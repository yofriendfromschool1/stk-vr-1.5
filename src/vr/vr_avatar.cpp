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

#include "vr/vr_avatar.hpp"

#include "graphics/sp/sp_mesh.hpp"
#include "graphics/sp/sp_mesh_node.hpp"
#include "karts/abstract_kart.hpp"
#include "karts/kart_model.hpp"
#include "utils/log.hpp"
#include "vr/vr_camera.hpp"
#include "vr/vr_input.hpp"
#include "vr/vr_manager.hpp"

#include <ge_animation.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

using irr::core::vector3df;
using irr::core::matrix4;

namespace VR
{
VRAvatar* VRAvatar::s_instance = NULL;

namespace
{
const float EPS_SCALE = 1e-4f;
/** Controller distance from the shoulder (m) at which the cartoon arm is
 *  fully extended; closer hands fold the arm a little (never below 70%). */
const float ARM_EXTEND_DIST = 0.30f;
const float LEAN_MAX = 0.04f;

std::string lower(const std::string& s)
{
    std::string o = s;
    for (char& c : o) c = (char)tolower((unsigned char)c);
    return o;
}

/** -1 = left, +1 = right, 0 = unknown: "Arm1.R", "Hand-L", "Bras-1R" ... */
int sideOf(const std::string& name)
{
    const std::string n = lower(name);
    if (n.find("left") != std::string::npos) return -1;
    if (n.find("right") != std::string::npos) return 1;
    if (n.size() < 2) return 0;
    const char last = n[n.size() - 1], prev = n[n.size() - 2];
    const bool sep = prev == '.' || prev == '-' || prev == '_' || isdigit((unsigned char)prev);
    if (!sep) return 0;
    return last == 'l' ? -1 : (last == 'r' ? 1 : 0);
}

bool armLike(const std::string& name)
{
    const std::string n = lower(name);
    for (const char* t : { "arm", "bras", "flipper", "wing", "shoulder", "elbow" })
        if (n.find(t) != std::string::npos && n.find("armature") == std::string::npos)
            return true;
    return false;
}

bool handLike(const std::string& name)
{
    const std::string n = lower(name);
    return n.find("hand") != std::string::npos || n.find("wrist") != std::string::npos;
}

/** World-space rotation by `angle` about `axis` through `pivot`. Irrlicht
 *  matrices are column-vector style: M(v) = R v + t, stored column-major. */
matrix4 rotationAbout(const vector3df& pivot, vector3df axis, float angle)
{
    axis.normalize();
    const float c = cosf(angle), s = sinf(angle), t = 1.0f - c;
    const float x = axis.X, y = axis.Y, z = axis.Z;
    float R[3][3] = {
        { t * x * x + c,     t * x * y - s * z, t * x * z + s * y },
        { t * x * y + s * z, t * y * y + c,     t * y * z - s * x },
        { t * x * z - s * y, t * y * z + s * x, t * z * z + c     } };
    matrix4 m;
    float* M = m.pointer();
    for (int col = 0; col < 3; col++)
        for (int row = 0; row < 3; row++)
            M[col * 4 + row] = R[row][col];
    M[3] = M[7] = M[11] = 0.0f;
    M[15] = 1.0f;
    const vector3df rp(R[0][0] * pivot.X + R[0][1] * pivot.Y + R[0][2] * pivot.Z,
                       R[1][0] * pivot.X + R[1][1] * pivot.Y + R[1][2] * pivot.Z,
                       R[2][0] * pivot.X + R[2][1] * pivot.Y + R[2][2] * pivot.Z);
    M[12] = pivot.X - rp.X;
    M[13] = pivot.Y - rp.Y;
    M[14] = pivot.Z - rp.Z;
    return m;
}

/** Minimal rotation taking direction a to direction b, about `pivot`. */
matrix4 aimRotation(const vector3df& pivot, vector3df a, vector3df b)
{
    if (a.getLengthSQ() < 1e-10f || b.getLengthSQ() < 1e-10f)
        return matrix4();
    a.normalize();
    b.normalize();
    vector3df axis = a.crossProduct(b);
    const float sin_a = axis.getLength();
    const float cos_a = a.dotProduct(b);
    if (sin_a < 1e-6f)
    {
        if (cos_a > 0.0f)
            return matrix4();
        // opposite directions: any perpendicular axis
        axis = fabsf(a.X) < 0.9f ? a.crossProduct(vector3df(1, 0, 0))
                                 : a.crossProduct(vector3df(0, 1, 0));
        return rotationAbout(pivot, axis, 3.14159265f);
    }
    return rotationAbout(pivot, axis, atan2f(sin_a, cos_a));
}

vector3df translationOf(const matrix4& m) { return m.getTranslation(); }

/** Analytic two bone solve. Returns the elbow position. */
vector3df solveElbow(const vector3df& S, const vector3df& T, float l1, float l2,
                     const vector3df& pole)
{
    vector3df d = T - S;
    float dist = d.getLength();
    const float max_reach = (l1 + l2) * 0.999f;
    const float min_reach = fabsf(l1 - l2) + 1e-3f;
    if (dist < 1e-5f)
        return S + vector3df(0, -l1, 0);
    vector3df dir = d / dist;
    dist = std::max(min_reach, std::min(max_reach, dist));
    const float a = (l1 * l1 - l2 * l2 + dist * dist) / (2.0f * dist);
    const float h = sqrtf(std::max(0.0f, l1 * l1 - a * a));
    vector3df perp = pole - dir * pole.dotProduct(dir);
    if (perp.getLengthSQ() < 1e-8f)
        perp = fabsf(dir.Y) < 0.9f ? vector3df(0, -1, 0) : vector3df(1, 0, 0);
    perp = perp - dir * perp.dotProduct(dir);
    perp.normalize();
    return S + dir * a + perp * h;
}
}   // anonymous namespace

// ----------------------------------------------------------------------------
void VRAvatar::create() { if (!s_instance) s_instance = new VRAvatar(); }
void VRAvatar::destroy()
{
    if (s_instance)
        s_instance->detach();
    delete s_instance;
    s_instance = NULL;
}

// ----------------------------------------------------------------------------
void VRAvatar::detach()
{
    if (m_node)
        m_node->setPoseModifier(nullptr);
    m_node = NULL;
    m_kart = NULL;
    m_scanned = false;
    m_rigged = m_has_arms = false;
    m_head = -1;
    m_head_subtree.clear();
    m_steer_name.clear();
    for (Limb& l : m_limbs)
        l = Limb();
    m_logged_anchor = false;
}   // detach

// ----------------------------------------------------------------------------
void VRAvatar::scan()
{
    m_scanned = true;
    m_rigged = m_has_arms = false;
    if (!m_kart)
        return;
    KartModel* model = const_cast<AbstractKart*>(m_kart)->getKartModel();
    scene::IAnimatedMeshSceneNode* anim = model ? model->getAnimatedNode() : NULL;
    m_node = anim ? dynamic_cast<SP::SPMeshNode*>(anim) : NULL;
    if (!m_node || !m_node->getSPM())
        return;
    m_ident = m_kart->getIdent();
    std::vector<GE::Armature>& arms = m_node->getSPM()->getArmatures();
    const bool dump = getenv("STK_VR_DUMP_BONES") != NULL;
    // visual steering wheel (any armature): anchor for the virtual wheel
    for (GE::Armature& a : arms)
        for (const std::string& n : a.m_joint_names)
        {
            const std::string l = lower(n);
            if (m_steer_name.empty() && (l.find("steer") != std::string::npos ||
                l.find("volant") != std::string::npos))
                m_steer_name = n;
        }
    m_hide_head = getenv("STK_VR_SHOW_HEAD") == NULL;

    // Use the armature that holds the driver (has a head or arm bones).
    int best = -1;
    for (unsigned a = 0; a < arms.size() && best < 0; a++)
    {
        for (unsigned i = 0; i < arms[a].m_joint_used; i++)
        {
            const std::string n = lower(arms[a].m_joint_names[i]);
            if (n == "head" || handLike(n))
            {
                best = (int)a;
                break;
            }
        }
    }
    if (best < 0)
        return;     // characterless kart: procedural hands, nothing to hide
    m_armature_index = (unsigned)best;
    GE::Armature& arm = arms[best];
    const int count = (int)arm.m_joint_used;

    if (dump)
        for (int i = 0; i < count; i++)
            Log::info("VRAvatar", "[%s] joint %d '%s' parent %d", m_ident.c_str(),
                      i, arm.m_joint_names[i].c_str(), arm.m_parent_infos[i]);

    auto isDescendant = [&](int j, int ancestor)
    {
        for (int p = arm.m_parent_infos[j], guard = 0; p >= 0 && guard < 64;
             p = arm.m_parent_infos[p], guard++)
            if (p == ancestor)
                return true;
        return false;
    };
    auto depthAmongArms = [&](int j, int side)
    {
        int depth = 0;
        for (int p = arm.m_parent_infos[j], guard = 0; p >= 0 && guard < 64;
             p = arm.m_parent_infos[p], guard++)
            if (armLike(arm.m_joint_names[p]) && sideOf(arm.m_joint_names[p]) == side)
                depth++;
        return depth;
    };

    // ---- head --------------------------------------------------------------
    for (int i = 0; i < count; i++)
    {
        const std::string n = lower(arm.m_joint_names[i]);
        if (n.find("head") != std::string::npos &&
            n.find("light") == std::string::npos)
        {
            m_head = i;
            break;
        }
    }
    if (m_head >= 0)
    {
        m_rigged = true;
        for (int i = 0; i < count; i++)
            if (i == m_head || isDescendant(i, m_head))
                m_head_subtree.push_back(i);
    }

    // ---- arms ----------------------------------------------------------------
    for (int sidx = 0; sidx < NUM_HANDS; sidx++)
    {
        const int side = sidx == HAND_LEFT ? -1 : 1;
        Limb& limb = m_limbs[sidx];
        for (int i = 0; i < count; i++)
        {
            const std::string& n = arm.m_joint_names[i];
            if (sideOf(n) != side)
                continue;
            if (handLike(n))
                limb.hand = i;
            else if (armLike(n))
            {
                (depthAmongArms(i, side) == 0 ? limb.upper : limb.lower).push_back(i);
            }
        }
    }
    m_has_arms = m_limbs[0].valid() && m_limbs[1].valid();
    Log::info("VRAvatar", "Kart '%s': head bone %s, arm bones %s",
                  m_ident.c_str(), m_rigged ? arm.m_joint_names[m_head].c_str() : "none",
                  m_has_arms ? "found" : "missing (procedural hands)");

    m_node->setPoseModifier([this](GE::Armature& a) { onPose(a); });
}   // scan

// ----------------------------------------------------------------------------
bool VRAvatar::getSteeringWheel(vector3df& center_world) const
{
    if (!m_node || m_steer_name.empty())
        return false;
    scene::IBoneSceneNode* bone = m_node->getJointNode(m_steer_name.c_str());
    if (!bone)
        return false;
    center_world = bone->getAbsoluteTransformation().getTranslation();
    return true;
}   // getSteeringWheel

// ----------------------------------------------------------------------------
void VRAvatar::update(float dt, const AbstractKart* kart)
{
    if (kart != m_kart)
    {
        detach();
        m_kart = kart;
    }
    if (!m_kart)
        return;
    if (!m_scanned)
        scan();

    VRCamera* cam = VRCamera::get();
    VRInput* in = VRInput::get();
    VRManager* vr = VRManager::get();
    if (!cam || !cam->isValid() || !vr)
        return;

    // Torso: shoulders drift a little with the head (seat relative).
    Pose head = vr->getSeatRelativeHead();
    vector3df lean(head.pos.X * 0.35f, 0.0f, head.pos.Z * 0.25f);
    lean.X = std::max(-LEAN_MAX, std::min(LEAN_MAX, lean.X));
    lean.Z = std::max(-LEAN_MAX, std::min(LEAN_MAX, lean.Z));
    m_lean_world = cam->cockpitDirToWorld(lean);

    for (int s = 0; s < NUM_HANDS; s++)
    {
        Target& t = m_targets[s];
        t.valid = false;
        if (!in || !in->hand(s).tracked)
            continue;
        const HandState& h = in->hand(s);
        Pose w = cam->seatToWorld(h.seat);
        t.valid = true;
        t.pos = w.pos;
        t.fwd = w.fwd;
        t.up = w.up;
        t.right = w.right;
        // roll of the controller about its pointing axis, vs. world up
        t.roll = atan2f(w.right.dotProduct(vector3df(0, 1, 0)),
                        w.up.dotProduct(vector3df(0, 1, 0)));
        const float side_sign = s == HAND_LEFT ? -1.0f : 1.0f;
        t.pole = cam->cockpitDirToWorld(vector3df(side_sign * 0.7f, -0.7f, 0.0f));
        for (int f = 0; f < 5; f++)
            t.curl[f] = h.curl[f];
    }
    updateEyeAnchor();
}   // update

// ----------------------------------------------------------------------------
/** With a rigged driver the eyes sit where the character's head is. */
void VRAvatar::updateEyeAnchor()
{
    VRCamera* cam = VRCamera::get();
    if (!m_node || m_head < 0 || !cam)
        return;
    GE::Armature& arm = m_node->getSPM()->getArmatures()[m_armature_index];
    scene::IBoneSceneNode* bone =
        m_node->getJointNode(arm.m_joint_names[m_head].c_str());
    if (!bone)
        return;
    const vector3df p = bone->getAbsoluteTransformation().getTranslation();
    const vector3df rel = p - cam->getOrigin();
    vector3df local(rel.dotProduct(cam->cockpitRight()),
                    rel.dotProduct(cam->cockpitUp()),
                    rel.dotProduct(cam->cockpitForward()));
    // The head bone starts at the neck: lift to eye level.
    local.Y += cam->getKartHeight() * 0.12f;
    const float h = cam->getKartHeight(), len = cam->getKartLength();
    const bool sane = local.Y > std::max(0.3f, h * 0.3f) && local.Y < std::max(1.2f, h * 1.6f) &&
                      fabsf(local.X) < 0.5f * cam->getKartWidth() + 0.2f &&
                      fabsf(local.Z) < len;
    if (!m_logged_anchor)
    {
        m_logged_anchor = true;
        Log::info("VRAvatar", "[%s] head bone at kart-local (%.2f, %.2f, %.2f), "
                  "kart %.2fx%.2fx%.2f -> eye anchor %s", m_ident.c_str(),
                  local.X, local.Y, local.Z, cam->getKartWidth(), h, len,
                  sane ? "taken from the head" : "default (head bone implausible)");
    }
    if (sane)
        cam->setEyeAnchor(local);
}   // updateEyeAnchor

// ----------------------------------------------------------------------------
void VRAvatar::onPose(GE::Armature& arm)
{
    if (!m_node || &arm != &m_node->getSPM()->getArmatures()[m_armature_index])
        return;
    matrix4 inv_node;
    m_node->getAbsoluteTransformation().getInverse(inv_node);

    // 1. Seated upper body: arms follow the controllers.
    static const bool no_ik = getenv("STK_VR_NO_IK") != NULL;
    if (m_has_arms && !no_ik)
        for (int s = 0; s < NUM_HANDS; s++)
            if (m_targets[s].valid)
                solveLimb(arm, s, inv_node);

    // 2. Hide the driver's head (and everything attached to it) in the
    //    first-person view: collapse it to its pivot.
    if (m_hide_head && m_head >= 0)
    {
        const vector3df pivot = translationOf(arm.m_world_matrices[m_head].first);
        matrix4 collapse;
        collapse.setScale(vector3df(EPS_SCALE, EPS_SCALE, EPS_SCALE));
        matrix4 to_pivot, from_pivot;
        to_pivot.setTranslation(pivot);
        from_pivot.setTranslation(-pivot);
        const matrix4 shrink = to_pivot * collapse * from_pivot;
        for (int j : m_head_subtree)
            arm.m_world_matrices[j].first = shrink * arm.m_world_matrices[j].first;
    }
}   // onPose

// ----------------------------------------------------------------------------
void VRAvatar::solveLimb(GE::Armature& arm, int side, const matrix4& inv_node)
{
    const Limb& limb = m_limbs[side];
    const Target& tgt = m_targets[side];
    auto W = [&](int j) -> matrix4& { return arm.m_world_matrices[j].first; };

    // shoulders follow the head lean
    matrix4 lean;
    {
        vector3df l = m_lean_world;
        inv_node.rotateVect(l);
        lean.setTranslation(l);
    }
    for (int j : limb.upper) W(j) = lean * W(j);
    for (int j : limb.lower) W(j) = lean * W(j);
    W(limb.hand) = lean * W(limb.hand);

    const vector3df S = translationOf(W(limb.upper[0]));
    const vector3df E = translationOf(W(limb.lower[0]));
    const vector3df H = translationOf(W(limb.hand));
    const float l1 = (E - S).getLength(), l2 = (H - E).getLength();
    if (l1 < 1e-4f || l2 < 1e-4f)
        return;

    // controller in mesh space; direction + proportional reach
    vector3df ctrl = tgt.pos;
    inv_node.transformVect(ctrl);
    vector3df pole = tgt.pole;
    inv_node.rotateVect(pole);
    vector3df to_ctrl = ctrl - S;
    const float real_dist = to_ctrl.getLength();
    if (real_dist < 1e-5f)
        return;
    // mesh space may be scaled relative to the world: use the node scale
    const float ratio = std::max(0.7f, std::min(1.0f, real_dist / ARM_EXTEND_DIST));
    const vector3df T = S + (to_ctrl / real_dist) * (ratio * (l1 + l2) * 0.98f);

    const vector3df E_new = solveElbow(S, T, l1, l2, pole);
    static int dbg = 0;
    if (getenv("STK_VR_DEBUG_IK") && dbg++ < 4)
        Log::info("VRAvatar", "side %d S(%.3f %.3f %.3f) E(%.3f %.3f %.3f) H(%.3f %.3f %.3f) "
            "l1 %.3f l2 %.3f ctrl(%.3f %.3f %.3f) T(%.3f %.3f %.3f) E'(%.3f %.3f %.3f)",
            side, S.X, S.Y, S.Z, E.X, E.Y, E.Z, H.X, H.Y, H.Z, l1, l2,
            ctrl.X, ctrl.Y, ctrl.Z, T.X, T.Y, T.Z, E_new.X, E_new.Y, E_new.Z);
    // upper segment: swing the elbow into place
    const matrix4 d1 = aimRotation(S, E - S, E_new - S);
    // forearm follows, then swings the hand to the target
    vector3df E1 = E, H1 = H;
    d1.transformVect(E1);
    d1.transformVect(H1);
    const matrix4 d2 = aimRotation(E1, H1 - E1, T - E1);
    vector3df H2 = H1;
    d2.transformVect(H2);
    // wrist roll from the controller roll about the forearm axis
    const matrix4 d3 = rotationAbout(H2, T - E1, tgt.roll * 0.6f);

    for (int j : limb.upper) W(j) = d1 * W(j);
    for (int j : limb.lower) W(j) = d2 * d1 * W(j);
    W(limb.hand) = d3 * d2 * d1 * W(limb.hand);
}   // solveLimb


// ----------------------------------------------------------------------------
namespace
{
typedef GL::MeshVertex MV;

/** Appends an oriented box given its centre and three half-extent vectors. */
void addBox(std::vector<MV>& v, std::vector<unsigned short>& idx,
            const vector3df& c, const vector3df& hx, const vector3df& hy,
            const vector3df& hz)
{
    static const int faces[6][4] = {
        { 0, 1, 2, 3 }, { 4, 5, 6, 7 }, { 0, 1, 5, 4 },
        { 2, 3, 7, 6 }, { 0, 3, 7, 4 }, { 1, 2, 6, 5 } };
    vector3df corner[8];
    for (int i = 0; i < 8; i++)
    {
        const float sx = (i & 1) ? 1.0f : -1.0f;
        const float sy = (i & 2) ? 1.0f : -1.0f;
        const float sz = (i & 4) ? 1.0f : -1.0f;
        corner[i] = c + hx * sx + hy * sy + hz * sz;
    }
    // corner index bits: x = bit0, y = bit1, z = bit2
    static const int quad[6][4] = {
        { 0, 1, 3, 2 }, { 4, 5, 7, 6 },       // -z, +z
        { 0, 1, 5, 4 }, { 2, 3, 7, 6 },       // -y, +y
        { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };     // -x, +x
    const vector3df normals[6] = { -hz, hz, -hy, hy, -hx, hx };
    (void)faces;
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
        const unsigned short q[6] = { 0, 1, 2, 0, 2, 3 };
        for (int k = 0; k < 6; k++)
            idx.push_back(base + q[k]);
    }
}   // addBox

/** A limb segment from a to b with the given thickness. */
void addSegment(std::vector<MV>& v, std::vector<unsigned short>& idx,
                const vector3df& a, const vector3df& b, float half_w,
                float half_t, const vector3df& side_hint)
{
    vector3df d = b - a;
    const float len = d.getLength();
    if (len < 1e-5f)
        return;
    d /= len;
    vector3df side = side_hint - d * side_hint.dotProduct(d);
    if (side.getLengthSQ() < 1e-8f)
        side = vector3df(1, 0, 0) - d * d.X;
    side.normalize();
    vector3df up = d.crossProduct(side);
    up.normalize();
    addBox(v, idx, (a + b) * 0.5f, side * half_w, up * half_t, d * (len * 0.5f));
}   // addSegment
}   // anonymous namespace

// ----------------------------------------------------------------------------
void VRAvatar::drawFallback(const GL::EyeMatrices& m)
{
    VRCamera* cam = VRCamera::get();
    VRInput* in = VRInput::get();
    if (!cam || !cam->isValid() || !in || m_has_arms)
        return;     // rigged arms are animated through the skeleton instead

    std::vector<MV> verts;
    std::vector<unsigned short> idx;
    for (int s = 0; s < NUM_HANDS; s++)
    {
        const HandState& hs = in->hand(s);
        if (!hs.tracked)
            continue;
        const float side = s == HAND_LEFT ? -1.0f : 1.0f;
        const Pose w = cam->seatToWorld(hs.seat);
        const vector3df& r = w.right;
        const vector3df& u = w.up;
        const vector3df& f = w.fwd;

        // palm
        addBox(verts, idx, w.pos + f * 0.045f, r * 0.040f, u * 0.013f, f * 0.045f);
        // four fingers, two phalanges each, curling toward the palm (-up)
        const float lens[2] = { 0.036f, 0.030f };
        for (int fi = 0; fi < 4; fi++)
        {
            const float c = std::max(0.0f, std::min(1.0f, hs.curl[fi + 1]));
            vector3df base = w.pos + f * 0.090f + r * (-0.027f + 0.018f * fi);
            float angle = 0.0f;
            for (int seg = 0; seg < 2; seg++)
            {
                angle += c * (seg == 0 ? 1.15f : 1.35f);
                const vector3df d = f * cosf(angle) - u * sinf(angle);
                const vector3df tip = base + d * lens[seg];
                addSegment(verts, idx, base, tip, 0.0085f, 0.0085f, r);
                base = tip;
            }
        }
        // thumb on the inner side
        {
            const float c = std::max(0.0f, std::min(1.0f, hs.curl[0]));
            vector3df base = w.pos + f * 0.025f + r * (-side * 0.040f) + u * 0.004f;
            const vector3df dir0 = (f * 0.8f + r * (-side * 0.6f) + u * 0.25f);
            vector3df d0 = dir0;
            d0.normalize();
            float angle = 0.0f;
            for (int seg = 0; seg < 2; seg++)
            {
                angle += c * 0.8f;
                vector3df d = d0 * cosf(angle) - u * sinf(angle);
                d.normalize();
                const vector3df tip = base + d * (seg == 0 ? 0.034f : 0.028f);
                addSegment(verts, idx, base, tip, 0.0095f, 0.0095f, u);
                base = tip;
            }
        }
        // wrist, forearm and upper arm from a seated shoulder (2 bone IK)
        const vector3df wrist = w.pos - f * 0.01f;
        const Pose sh_seat = [&]() { Pose p; p.pos = vector3df(side * 0.21f, -0.22f, -0.02f); return p; }();
        const vector3df shoulder = cam->seatToWorld(sh_seat).pos;
        const vector3df pole = cam->cockpitDirToWorld(vector3df(side * 0.6f, -0.8f, -0.3f));
        const vector3df elbow = solveElbow(shoulder, wrist, 0.30f, 0.27f, pole);
        addSegment(verts, idx, wrist, elbow, 0.026f, 0.024f, u);
        addSegment(verts, idx, elbow, shoulder, 0.031f, 0.029f, u);
    }
    if (verts.empty())
        return;
    static const float glove[3] = { 0.78f, 0.80f, 0.86f };
    GL::drawMesh(m, matrix4(), verts.data(), (unsigned)verts.size(),
                 idx.data(), (unsigned)idx.size(), glove);
}   // drawFallback

}   // namespace VR

#endif   // ENABLE_OPENXR
