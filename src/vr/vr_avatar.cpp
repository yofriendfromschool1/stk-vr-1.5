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
#include "graphics/sp/sp_mesh_buffer.hpp"
#include "graphics/sp/sp_mesh_node.hpp"
#include "karts/abstract_kart.hpp"
#include "karts/kart_model.hpp"
#include "utils/log.hpp"
#include "vr/vr_camera.hpp"
#include "vr/vr_input.hpp"
#include "vr/vr_manager.hpp"

#include <ge_animation.hpp>

#include <algorithm>
#include <set>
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
const float LEAN_MAX = 0.04f;
/** An arm never folds below this fraction of its length (cartoon arms turn
 *  inside out when a controller is held close to the shoulder). */
const float MIN_REACH = 0.70f;
/** The hand may turn this far (radians) towards the controller direction. */
const float MAX_WRIST = 1.0f;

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

/** Aim rotation limited to `max_angle`. */
matrix4 aimLimited(const vector3df& pivot, vector3df a, vector3df b,
                   float max_angle)
{
    if (a.getLengthSQ() < 1e-10f || b.getLengthSQ() < 1e-10f)
        return matrix4();
    a.normalize();
    b.normalize();
    const vector3df axis = a.crossProduct(b);
    const float sin_a = axis.getLength();
    if (sin_a < 1e-6f)
        return matrix4();
    return rotationAbout(pivot, axis, std::min(max_angle,
                                    atan2f(sin_a, a.dotProduct(b))));
}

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
    m_scanned = m_driver = false;
    m_rig = Rig::Result();
    m_wheel_found = false;
    m_steer_joint = m_steer_armature = m_steer_local = -1;
    m_wheel_angle = 0.0f;
    m_anchor_latched = false;
    for (Target& t : m_targets)
        t = Target();
}   // detach

// ----------------------------------------------------------------------------
/** Constant transform from the driver mesh to kart-local space, which is the
 *  cockpit space used by the wheel, HUD and hands. */
bool VRAvatar::meshToKart(matrix4& out) const
{
    if (!m_node || !m_kart || !m_kart->getNode())
        return false;
    matrix4 inv_kart;
    if (!m_kart->getNode()->getAbsoluteTransformation().getInverse(inv_kart))
        return false;
    out = inv_kart * m_node->getAbsoluteTransformation();
    return true;
}   // meshToKart

// ----------------------------------------------------------------------------
void VRAvatar::scan()
{
    m_scanned = true;
    m_driver = false;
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
    m_hide_head = getenv("STK_VR_SHOW_HEAD") == NULL;

    // Classify every armature; the driver is the one with a head or arms.
    int best = -1, best_score = 0;
    for (unsigned a = 0; a < arms.size(); a++)
    {
        const GE::Armature& arm = arms[a];
        std::vector<Rig::Bone> bones(arm.m_joint_names.size());
        for (unsigned i = 0; i < bones.size(); i++)
        {
            bones[i].name = arm.m_joint_names[i];
            bones[i].parent = arm.m_parent_infos[i];
            matrix4 bind;      // the file stores the inverse bind matrices
            if (arm.m_joint_matrices[i].getInverse(bind))
            {
                const vector3df p = bind.getTranslation();
                bones[i].x = p.X;
                bones[i].y = p.Y;
                bones[i].z = p.Z;
            }
            if (dump)
                Log::info("VRAvatar", "[%s] armature %u joint %u '%s' parent %d",
                          m_ident.c_str(), a, i, bones[i].name.c_str(),
                          bones[i].parent);
        }
        const Rig::Result r = Rig::analyze(bones, (int)arm.m_joint_used);
        const int score = (r.head >= 0 ? 2 : 0) + (r.arm[0].valid() ? 1 : 0) +
                          (r.arm[1].valid() ? 1 : 0);
        if (score > best_score)
        {
            best = (int)a;
            best_score = score;
            m_rig = r;
        }
    }
    findWheel();
    if (m_wheel_found)
        m_node->setPoseModifier([this](GE::Armature& a) { onPose(a); });
    if (best < 0)
    {
        Log::info("VRAvatar", "Kart '%s' has no driver rig: using gloves",
                  m_ident.c_str());
        return;
    }
    m_armature_index = (unsigned)best;
    m_driver = true;
    const GE::Armature& arm = arms[best];
    auto name = [&](int i)
    { return i < 0 ? std::string("-") : arm.m_joint_names[i]; };
    Log::info("VRAvatar", "Kart '%s': head %s, left arm %s/%s/%s, right arm "
              "%s/%s/%s", m_ident.c_str(), name(m_rig.head).c_str(),
              name(m_rig.arm[0].shoulder).c_str(), name(m_rig.arm[0].elbow).c_str(),
              name(m_rig.arm[0].wrist).c_str(), name(m_rig.arm[1].shoulder).c_str(),
              name(m_rig.arm[1].elbow).c_str(), name(m_rig.arm[1].wrist).c_str());

    m_node->setPoseModifier([this](GE::Armature& a) { onPose(a); });
}   // scan

// ----------------------------------------------------------------------------
/** The visible steering wheel: centroid and radius of the vertices skinned to
 *  the model's "Steer" / "steering" / "Volant" bone (in any armature). */
void VRAvatar::findWheel()
{
    m_wheel_found = false;
    m_steer_joint = -1;
    SP::SPMesh* mesh = m_node ? m_node->getSPM() : NULL;
    matrix4 to_kart;
    if (!mesh || !meshToKart(to_kart))
        return;
    int global = -1, offset = 0;
    for (const GE::Armature& a : mesh->getArmatures())
    {
        for (unsigned i = 0; i < a.m_joint_used && global < 0; i++)
        {
            const std::string n = Rig::lower(a.m_joint_names[i]);
            if (n.find("steer") != std::string::npos ||
                n.find("volant") != std::string::npos)
                global = offset + (int)i;
        }
        offset += (int)a.m_joint_used;
    }
    if (global < 0)
        return;
    m_steer_joint = global;
    std::vector<vector3df> pts;
    for (unsigned b = 0; b < mesh->getMeshBufferCount(); b++)
    {
        SP::SPMeshBuffer* mb = mesh->getSPMeshBuffer(b);
        const video::S3DVertexSkinnedMesh* v = mb->getSPMVertex();
        for (unsigned i = 0; i < mb->getVertexCount(); i++)
            if (v[i].m_joint_idx[0] == global)
                pts.push_back(v[i].m_position);
    }
    if (pts.size() < 8)
        return;
    vector3df lo = pts[0], hi = pts[0];
    for (const vector3df& p : pts)
    {
        lo.X = std::min(lo.X, p.X); hi.X = std::max(hi.X, p.X);
        lo.Y = std::min(lo.Y, p.Y); hi.Y = std::max(hi.Y, p.Y);
        lo.Z = std::min(lo.Z, p.Z); hi.Z = std::max(hi.Z, p.Z);
    }

    // which armature and joint turn the wheel
    offset = 0;
    std::vector<GE::Armature>& arms = mesh->getArmatures();
    unsigned joints = 0;
    for (unsigned a = 0; a < arms.size(); a++)
    {
        if (global >= offset && global < offset + (int)arms[a].m_joint_used)
        {
            m_steer_armature = (int)a;
            m_steer_local = global - offset;
        }
        offset += (int)arms[a].m_joint_used;
        joints += arms[a].m_joint_used;
    }
    if (m_steer_armature < 0)
        return;

    // The column: how the model's own animation moves the wheel between
    // straight ahead and full left is exactly a turn about it.
    KartModel* model = const_cast<AbstractKart*>(m_kart)->getKartModel();
    const int straight = model ? model->getFrame(KartModel::AF_STRAIGHT) : -1;
    const int left = model ? model->getFrame(KartModel::AF_LEFT) : -1;
    matrix4 posed;                  // bind pose -> straight ahead
    vector3df centre = (lo + hi) * 0.5f, hub, axis;
    bool from_animation = false;
    float left_turn = 0.0f;       // full left lock about `axis`, radians
    if (straight >= 0)
    {
        std::vector<matrix4> skin(joints);
        mesh->getSkinningMatrices((float)straight, skin, -1.0f, -1.0f);
        posed = skin[global];
        posed.transformVect(centre);
        matrix4 unposed;
        if (left >= 0 && left != straight && posed.getInverse(unposed))
        {
            mesh->getSkinningMatrices((float)left, skin, -1.0f, -1.0f);
            const matrix4 turn = skin[global] * unposed;
            const float* t = turn.pointer();
            vector3df n(t[6] - t[9], t[8] - t[2], t[1] - t[4]);
            const float sine = 0.5f * n.getLength();
            const float angle = atan2f(sine, 0.5f * (t[0] + t[5] + t[10] - 1));
            if (angle > 0.09f && sine > 0.02f)
            {
                n.normalize();
                // the point of the column nearest the middle of the wheel
                vector3df moved = centre;
                turn.transformVect(moved);
                vector3df d = moved - centre;
                d -= n * d.dotProduct(n);
                const vector3df r = d.crossProduct(n) *
                    (0.5f / tanf(angle * 0.5f)) - d * 0.5f;
                hub = centre - r;
                axis = n;
                left_turn = angle;
                from_animation = true;
            }
        }
    }
    else
        posed.makeIdentity();
    if (!from_animation)
    {
        // no steering animation: the disc is the direction in which its
        // vertices spread least (power iteration on trace*I - covariance)
        vector3df mean(0, 0, 0);
        for (const vector3df& p : pts)
            mean += p;
        mean /= (float)pts.size();
        float m[3][3] = { { 0 } };
        for (const vector3df& p : pts)
        {
            const vector3df d = p - mean;
            const float v[3] = { d.X, d.Y, d.Z };
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++)
                    m[i][j] += v[i] * v[j];
        }
        const float trace = m[0][0] + m[1][1] + m[2][2];
        axis = vector3df(0.1f, 0.6f, -0.8f);
        for (int it = 0; it < 64 && trace > 0.0f; it++)
        {
            const float v[3] = { axis.X, axis.Y, axis.Z };
            float out[3];
            for (int i = 0; i < 3; i++)
                out[i] = trace * v[i] -
                         (m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2]);
            axis = vector3df(out[0], out[1], out[2]);
            axis.normalize();
        }
        posed.rotateVect(axis);
        axis.normalize();
        hub = centre;
    }
    // towards the driver: backwards in kart space
    vector3df in_kart = axis;
    to_kart.rotateVect(in_kart);
    if (in_kart.Z > 0.0f)
    {
        axis = -axis;
        in_kart = -in_kart;
        left_turn = -left_turn;
    }
    in_kart.normalize();
    if (in_kart.Z < 0.35f && !from_animation && in_kart.Z > -0.35f)
    {
        // not a plausible column: assume a tilted one
        in_kart = vector3df(0.0f, 0.55f, -0.84f);
        matrix4 back;
        to_kart.getInverse(back);
        axis = in_kart;
        back.rotateVect(axis);
        axis.normalize();
    }

    // The rim: the vertices far from the column. Their middle is where the
    // hands go (the bone may carry a shaft that pulls the box off centre).
    float outer = 0.0f;
    std::vector<vector3df> rim = pts;
    for (vector3df& p : rim)
    {
        posed.transformVect(p);
        const vector3df d = p - hub;
        outer = std::max(outer, (d - axis * d.dotProduct(axis)).getLength());
    }
    vector3df sum(0, 0, 0);
    int count = 0;
    for (const vector3df& p : rim)
    {
        const vector3df d = p - hub;
        if ((d - axis * d.dotProduct(axis)).getLength() > 0.75f * outer)
        {
            sum += p;
            count++;
        }
    }
    if (count > 0)
    {
        const vector3df d = sum / (float)count - hub;
        centre = hub + axis * d.dotProduct(axis);
    }

    matrix4 unposed;
    if (!posed.getInverse(unposed))
        return;
    m_hub_bind = hub;
    unposed.transformVect(m_hub_bind);
    m_axis_bind = axis;
    unposed.rotateVect(m_axis_bind);
    m_axis_bind.normalize();

    vector3df kart_hub = hub, kart_edge = hub + axis.crossProduct(
        fabsf(axis.Y) < 0.9f ? vector3df(0, 1, 0) : vector3df(1, 0, 0))
        .normalize() * outer;
    to_kart.transformVect(kart_hub);
    to_kart.transformVect(kart_edge);
    to_kart.transformVect(centre);
    m_wheel_center = centre;
    m_wheel_radius = kart_edge.getDistanceFrom(kart_hub);
    m_wheel_found = true;
    // (left must come out negative: counter clockwise for the driver)
    Log::info("VRAvatar", "[%s] steering wheel at kart-local (%.2f, %.2f, %.2f) "
              "radius %.2f, column (%.2f, %.2f, %.2f) from the %s, left lock "
              "%.0f deg",
              m_ident.c_str(), centre.X, centre.Y, centre.Z, m_wheel_radius,
              in_kart.X, in_kart.Y, in_kart.Z,
              from_animation ? "steering animation" : "wheel's shape",
              left_turn * 180.0f / 3.14159265f);
}   // findWheel

// ----------------------------------------------------------------------------
void VRAvatar::getBodyTriangles(std::vector<vector3df>& out) const
{
    out.clear();
    SP::SPMesh* mesh = m_node ? m_node->getSPM() : NULL;
    matrix4 to_kart;
    if (!mesh || !meshToKart(to_kart))
        return;
    std::set<int> skip;
    if (m_steer_joint >= 0)
        skip.insert(m_steer_joint);
    if (m_driver)
    {
        int offset = 0;
        const std::vector<GE::Armature>& arms = mesh->getArmatures();
        for (unsigned a = 0; a < m_armature_index && a < arms.size(); a++)
            offset += (int)arms[a].m_joint_used;
        for (int j : m_rig.head_parts)
            skip.insert(offset + j);
        for (const Rig::Arm& arm : m_rig.arm)
        {
            for (const std::vector<int>* part :
                 { &arm.upper, &arm.lower, &arm.hand })
                for (int j : *part)
                    skip.insert(offset + j);
        }
    }
    for (unsigned b = 0; b < mesh->getMeshBufferCount(); b++)
    {
        SP::SPMeshBuffer* mb = mesh->getSPMeshBuffer(b);
        const video::S3DVertexSkinnedMesh* v = mb->getSPMVertex();
        const u16* index = mb->getIndices();
        const unsigned vertices = mb->getVertexCount();
        for (unsigned i = 0; i + 2 < mb->getIndexCount(); i += 3)
        {
            vector3df p[3];
            bool solid = true;
            for (int k = 0; k < 3 && solid; k++)
            {
                const unsigned n = index[i + k];
                solid = n < vertices && !skip.count(v[n].m_joint_idx[0]);
                if (solid)
                {
                    p[k] = v[n].m_position;
                    to_kart.transformVect(p[k]);
                }
            }
            if (solid)
                out.insert(out.end(), p, p + 3);
        }
    }
}   // getBodyTriangles

// ----------------------------------------------------------------------------
bool VRAvatar::getSteeringWheel(vector3df& center, float& radius) const
{
    if (!m_wheel_found)
        return false;
    center = m_wheel_center;
    radius = m_wheel_radius;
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
    if (!cam || !cam->isValid() || !vr || !m_node || !m_driver)
        return;
    updateEyeAnchor();

    matrix4 inv_node;
    if (!m_node->getAbsoluteTransformation().getInverse(inv_node))
        return;
    auto toMeshDir = [&](vector3df d)
    {
        inv_node.rotateVect(d);
        d.normalize();
        return d;
    };

    // Torso: shoulders drift a little with the head (seat relative).
    Pose head = vr->getSeatRelativeHead();
    vector3df lean(head.pos.X * 0.35f, 0.0f, head.pos.Z * 0.25f);
    lean.X = std::max(-LEAN_MAX, std::min(LEAN_MAX, lean.X));
    lean.Z = std::max(-LEAN_MAX, std::min(LEAN_MAX, lean.Z));
    lean = cam->cockpitDirToWorld(lean);
    inv_node.rotateVect(lean);
    m_lean = lean;

    for (int s = 0; s < NUM_HANDS; s++)
    {
        Target& t = m_targets[s];
        t.valid = false;
        if (!in || !in->hand(s).tracked)
            continue;
        const HandState& h = in->hand(s);
        const Pose w = cam->seatToWorld(h.seat);
        t.valid = true;
        t.pos = w.pos;
        inv_node.transformVect(t.pos);
        t.fwd = toMeshDir(w.fwd);
        t.up = toMeshDir(w.up);
        const float side = s == HAND_LEFT ? -1.0f : 1.0f;
        t.pole = toMeshDir(cam->cockpitDirToWorld(
                               vector3df(side * 0.7f, -0.7f, 0.0f)));
        // roll of the controller about its pointing axis, vs. world up
        t.roll = atan2f(w.right.dotProduct(vector3df(0, 1, 0)),
                        w.up.dotProduct(vector3df(0, 1, 0)));
        for (int f = 0; f < 5; f++)
            t.curl[f] = h.curl[f];
    }
}   // update

// ----------------------------------------------------------------------------
/** Keeps the model on its straight-ahead frame: the frames in between turn
 *  the wheel (and lean the driver) by STK's physics steering, which during a
 *  drift is far from what the player's hands do. Other animations (jumps,
 *  winning, rescues) are left alone. */
void VRAvatar::holdStraight()
{
    KartModel* model = const_cast<AbstractKart*>(m_kart)->getKartModel();
    if (!model)
        return;
    const float frame = m_node->getFrameNr();
    const KartModel::AnimationFrameType sets[2][3] = {
        { KartModel::AF_LEFT, KartModel::AF_STRAIGHT, KartModel::AF_RIGHT },
        { KartModel::AF_BACK_LEFT, KartModel::AF_BACK_STRAIGHT,
          KartModel::AF_BACK_RIGHT } };
    for (const auto& set : sets)
    {
        const int left = model->getFrame(set[0]);
        const int straight = model->getFrame(set[1]);
        const int right = model->getFrame(set[2]);
        if (left < 0 || straight < 0 || right < 0)
            continue;
        if (frame >= (float)std::min(left, right) - 0.01f &&
            frame <= (float)std::max(left, right) + 0.01f)
        {
            m_node->setCurrentFrame((float)straight);
            return;
        }
    }
}   // holdStraight

// ----------------------------------------------------------------------------
void VRAvatar::pose(float wheel_deg)
{
    if (!m_node || !m_kart || (!m_driver && !m_wheel_found))
        return;
    m_wheel_angle = wheel_deg;
    if (m_wheel_found)
        holdStraight();
    // STK skinned the model during OnAnimate, before this frame's controller
    // targets and wheel angle existed: skin it again now.
    m_node->getMeshForCurrentFrame();
}   // pose

// ----------------------------------------------------------------------------
/** Rotates the wheel bone (and whatever hangs on it) about the column. */
void VRAvatar::turnWheel(GE::Armature& arm)
{
    const int root = m_steer_local;
    if (root < 0 || root >= (int)arm.m_world_matrices.size() ||
        std::fabs(m_wheel_angle) < 0.01f)
        return;
    const matrix4 skin =
        arm.m_world_matrices[root].first * arm.m_joint_matrices[root];
    vector3df hub = m_hub_bind, axis = m_axis_bind;
    skin.transformVect(hub);
    skin.rotateVect(axis);
    const matrix4 turn =
        rotationAbout(hub, axis, m_wheel_angle * 3.14159265f / 180.0f);
    // decide first, then move: parents may come after their children
    std::vector<int> moved;
    for (int j = 0; j < (int)arm.m_world_matrices.size(); j++)
    {
        int p = j;
        for (int depth = 0; p >= 0 && p != root && depth < 64; depth++)
            p = p < (int)arm.m_parent_infos.size() ? arm.m_parent_infos[p] : -1;
        if (p == root)
            moved.push_back(j);
    }
    for (int j : moved)
        arm.m_world_matrices[j].first = turn * arm.m_world_matrices[j].first;
}   // turnWheel

// ----------------------------------------------------------------------------
/** With a rigged driver the eyes sit where the character's head is. Latched
 *  once per kart so head animations never move the player's view. */
void VRAvatar::updateEyeAnchor()
{
    VRCamera* cam = VRCamera::get();
    if (!m_node || m_rig.head < 0 || !cam)
        return;
    if (!m_anchor_latched)
    {
        GE::Armature& arm = m_node->getSPM()->getArmatures()[m_armature_index];
        scene::IBoneSceneNode* bone =
            m_node->getJointNode(arm.m_joint_names[m_rig.head].c_str());
        matrix4 inv_kart;
        if (!bone || !m_kart->getNode() ||
            !m_kart->getNode()->getAbsoluteTransformation().getInverse(inv_kart))
            return;
        vector3df local = bone->getAbsoluteTransformation().getTranslation();
        inv_kart.transformVect(local);
        // The head bone starts at the neck: lift to eye level.
        local.Y += cam->getKartHeight() * 0.12f;
        const float h = cam->getKartHeight(), len = cam->getKartLength();
        const bool sane = local.Y > std::max(0.3f, h * 0.3f) &&
                          local.Y < std::max(1.2f, h * 1.6f) &&
                          fabsf(local.X) < 0.5f * cam->getKartWidth() + 0.2f &&
                          fabsf(local.Z) < len;
        m_anchor_latched = true;
        m_anchor = sane ? local : cam->getEyeAnchorLocal();
        Log::info("VRAvatar", "[%s] head bone at kart-local (%.2f, %.2f, %.2f)"
                  " -> eye anchor %s", m_ident.c_str(), local.X, local.Y,
                  local.Z, sane ? "taken from the head" : "default");
    }
    cam->setEyeAnchor(m_anchor);
}   // updateEyeAnchor

// ----------------------------------------------------------------------------
void VRAvatar::onPose(GE::Armature& arm)
{
    if (!m_node)
        return;
    std::vector<GE::Armature>& arms = m_node->getSPM()->getArmatures();
    if (m_steer_armature >= 0 && m_steer_armature < (int)arms.size() &&
        &arm == &arms[m_steer_armature])
        turnWheel(arm);
    if (!m_driver || &arm != &arms[m_armature_index])
        return;

    // 1. Seated upper body: the character's arms follow the controllers.
    static const bool no_ik = getenv("STK_VR_NO_IK") != NULL;
    if (!no_ik)
        for (int s = 0; s < NUM_HANDS; s++)
            if (m_targets[s].valid && m_rig.arm[s].valid())
            {
                solveArm(arm, s);
                curlFingers(arm, s);
            }

    // 2. Hide the driver's head (and everything on it) in the first-person
    //    view: collapse it to its pivot.
    if (m_hide_head && m_rig.head >= 0)
    {
        const vector3df pivot =
            translationOf(arm.m_world_matrices[m_rig.head].first);
        matrix4 collapse;
        collapse.setScale(vector3df(EPS_SCALE, EPS_SCALE, EPS_SCALE));
        matrix4 to_pivot, from_pivot;
        to_pivot.setTranslation(pivot);
        from_pivot.setTranslation(-pivot);
        const matrix4 shrink = to_pivot * collapse * from_pivot;
        for (int j : m_rig.head_parts)
            arm.m_world_matrices[j].first =
                shrink * arm.m_world_matrices[j].first;
    }
}   // onPose

// ----------------------------------------------------------------------------
void VRAvatar::solveArm(GE::Armature& arm, int side)
{
    const Rig::Arm& a = m_rig.arm[side];
    const Target& tgt = m_targets[side];
    auto W = [&](int j) -> matrix4& { return arm.m_world_matrices[j].first; };

    matrix4 lean;
    lean.setTranslation(m_lean);
    for (const std::vector<int>* part : { &a.upper, &a.lower, &a.hand })
        for (int j : *part)
            W(j) = lean * W(j);

    const vector3df S = translationOf(W(a.shoulder));
    const bool has_elbow = a.elbow >= 0;
    const vector3df E = has_elbow ? translationOf(W(a.elbow)) : S;
    vector3df H;
    if (a.wrist >= 0)
        H = translationOf(W(a.wrist));
    else if (has_elbow)
        H = E + (E - S) * 0.9f;                       // e.g. a front leg
    else
        H = S + vector3df(side == HAND_LEFT ? -0.08f : 0.08f, -0.02f, 0.06f);

    // wrist target: just behind the centre of the palm
    const vector3df goal = tgt.pos - tgt.fwd * 0.03f;
    vector3df to_goal = goal - S;
    const float goal_dist = to_goal.getLength();
    if (goal_dist < 1e-5f)
        return;
    to_goal /= goal_dist;

    matrix4 d1, d2;
    const float l1 = (E - S).getLength(), l2 = (H - E).getLength();
    if (!has_elbow || l1 < 1e-4f || l2 < 1e-4f)
    {
        d1 = aimRotation(S, H - S, goal - S);         // one segment: just aim
        for (const std::vector<int>* part : { &a.upper, &a.lower, &a.hand })
            for (int j : *part)
                W(j) = d1 * W(j);
        return;
    }
    const float reach = l1 + l2;
    const float dist = std::max(MIN_REACH * reach,
                                std::min(0.999f * reach, goal_dist));
    const vector3df T = S + to_goal * dist;
    const vector3df E_new = solveElbow(S, T, l1, l2, tgt.pole);

    d1 = aimRotation(S, E - S, E_new - S);            // swing the elbow
    vector3df E1 = E, H1 = H;
    d1.transformVect(E1);
    d1.transformVect(H1);
    d2 = aimRotation(E1, H1 - E1, T - E1);            // then the forearm
    vector3df H2 = H1;
    d2.transformVect(H2);

    static int dbg = 0;
    if (getenv("STK_VR_DEBUG_IK") && (dbg++ % 200) < 2 && dbg < 3000)
        Log::info("VRAvatar", "side %d S(%.3f %.3f %.3f) l1 %.3f l2 %.3f goal %.3f "
                  "reached(%.3f %.3f %.3f) target(%.3f %.3f %.3f)", side, S.X, S.Y, S.Z, l1, l2,
                  goal_dist, H2.X, H2.Y, H2.Z, goal.X, goal.Y, goal.Z);

    // hand: turn towards the controller (only known for rigs with fingers),
    // and roll with it about the forearm
    matrix4 d3 = rotationAbout(H2, T - E1, tgt.roll * 0.6f);
    const matrix4 to_here = d2 * d1;
    vector3df fingers(0, 0, 0);
    int count = 0;
    for (int j : a.hand)
        if (j != a.wrist)
        {
            vector3df p = translationOf(W(j));
            to_here.transformVect(p);
            fingers += p;
            count++;
        }
    if (count > 0)
        d3 = aimLimited(H2, fingers / (float)count - H2, tgt.fwd, MAX_WRIST) * d3;

    for (int j : a.upper) W(j) = d1 * W(j);
    for (int j : a.lower) W(j) = to_here * W(j);
    for (int j : a.hand)  W(j) = d3 * to_here * W(j);
}   // solveArm

// ----------------------------------------------------------------------------
/** Grip and trigger curl the character's finger bones (rigs that have them).
 *  The animated pose already holds a wheel, so half travel means "as is". */
void VRAvatar::curlFingers(GE::Armature& arm, int side)
{
    const Rig::Arm& a = m_rig.arm[side];
    const Target& tgt = m_targets[side];
    if (a.wrist < 0)
        return;
    auto W = [&](int j) -> matrix4& { return arm.m_world_matrices[j].first; };

    bool has_middle = false;
    for (int j : a.hand)
        has_middle |= Rig::fingerOf(arm.m_joint_names[j]) == Rig::MIDDLE;

    for (int f = 0; f < 5; f++)
    {
        std::vector<int> chain;          // already ordered root first
        for (int j : a.hand)
            if (j != a.wrist && Rig::fingerOf(arm.m_joint_names[j]) == f)
                chain.push_back(j);
        if (chain.empty())
            continue;
        float curl = tgt.curl[f];
        if (f == Rig::INDEX && !has_middle)
            curl = std::max(curl, tgt.curl[Rig::MIDDLE]);    // mitten hands
        const float angle = (curl - 0.5f) * 1.0f;
        const vector3df wrist = translationOf(W(a.wrist));
        for (size_t k = 0; k < chain.size(); k++)
        {
            const vector3df joint = translationOf(W(chain[k]));
            vector3df dir = k + 1 < chain.size() ?
                translationOf(W(chain[k + 1])) - joint : joint - wrist;
            const vector3df axis = dir.crossProduct(-tgt.up);
            if (axis.getLengthSQ() < 1e-10f)
                continue;
            const matrix4 r = rotationAbout(joint, axis, angle);
            for (size_t n = k; n < chain.size(); n++)
                W(chain[n]) = r * W(chain[n]);
        }
    }
}   // curlFingers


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
    if (!cam || !cam->isValid() || !in || m_driver)
        return;     // a driver's own arms are animated through the skeleton

    std::vector<MV> verts, sleeves, cuffs;
    std::vector<unsigned short> idx, sleeve_idx, cuff_idx;
    const float k = rigScale();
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
        addBox(verts, idx, w.pos + f * 0.047f * k, r * 0.045f * k, u * 0.019f * k, f * 0.047f * k);
        // four fingers, two phalanges each, curling toward the palm (-up)
        const float lens[2] = { 0.036f * k, 0.030f * k };
        for (int fi = 0; fi < 4; fi++)
        {
            const float c = std::max(0.0f, std::min(1.0f, hs.curl[fi + 1]));
            vector3df base = w.pos + (f * 0.090f + r * (-0.027f + 0.018f * fi)) * k;
            float angle = 0.0f;
            for (int seg = 0; seg < 2; seg++)
            {
                angle += c * (seg == 0 ? 1.15f : 1.35f);
                const vector3df d = f * cosf(angle) - u * sinf(angle);
                const vector3df tip = base + d * lens[seg];
                addSegment(verts, idx, base, tip, 0.0095f * k, 0.0095f * k, r);
                base = tip;
            }
        }
        // thumb on the inner side
        {
            const float c = std::max(0.0f, std::min(1.0f, hs.curl[0]));
            vector3df base = w.pos + (f * 0.025f + r * (-side * 0.040f) + u * 0.004f) * k;
            const vector3df dir0 = (f * 0.8f + r * (-side * 0.6f) + u * 0.25f);
            vector3df d0 = dir0;
            d0.normalize();
            float angle = 0.0f;
            for (int seg = 0; seg < 2; seg++)
            {
                angle += c * 0.8f;
                vector3df d = d0 * cosf(angle) - u * sinf(angle);
                d.normalize();
                const vector3df tip = base + d * ((seg == 0 ? 0.034f : 0.028f) * k);
                addSegment(verts, idx, base, tip, 0.0105f * k, 0.0105f * k, u);
                base = tip;
            }
        }
        // leather cuff, then the racing suit sleeve up to a seated shoulder
        const vector3df wrist = w.pos - f * (0.01f * k);
        addSegment(cuffs, cuff_idx, wrist + f * (0.002f * k),
                   wrist - f * (0.030f * k), 0.028f * k, 0.022f * k, r);
        Pose sh_seat;
        sh_seat.pos = vector3df(side * 0.21f, -0.22f, -0.02f) * k;
        const vector3df shoulder = cam->seatToWorld(sh_seat).pos;
        const vector3df pole = cam->cockpitDirToWorld(vector3df(side * 0.6f, -0.8f, -0.3f));
        const vector3df elbow = solveElbow(shoulder, wrist, 0.30f * k, 0.27f * k, pole);
        addSegment(sleeves, sleeve_idx, wrist - f * (0.03f * k), elbow,
                   0.033f * k, 0.031f * k, u);
        addSegment(sleeves, sleeve_idx, elbow, shoulder, 0.042f * k, 0.040f * k, u);
    }
    static const float leather[3] = { 0.34f, 0.34f, 0.38f };
    static const float trim[3]    = { 0.82f, 0.64f, 0.12f };
    static const float suit[3]    = { 0.62f, 0.09f, 0.08f };
    auto submit = [&](const std::vector<MV>& v,
                      const std::vector<unsigned short>& i, const float* rgb)
    {
        if (!v.empty())
            GL::drawMesh(m, matrix4(), v.data(), (unsigned)v.size(), i.data(),
                         (unsigned)i.size(), rgb);
    };
    submit(verts, idx, leather);
    submit(cuffs, cuff_idx, trim);
    submit(sleeves, sleeve_idx, suit);
}   // drawFallback

}   // namespace VR

#endif   // ENABLE_OPENXR
