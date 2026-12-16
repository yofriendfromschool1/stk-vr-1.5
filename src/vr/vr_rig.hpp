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

#ifndef HEADER_VR_RIG_HPP
#define HEADER_VR_RIG_HPP

/** \file vr_rig.hpp
 *  Finds the head and arm chains in a driver's skeleton from bone names,
 *  parents and rest positions. Depends on the standard library only, so it
 *  can be tested against every kart's armature outside the game.
 *
 *  STK 1.5 drivers use very different rigs: "Arm1.R/Arm2.R/Hand.R" (Tux),
 *  "Upper_Arm.L/Forearm.L/Hand.L/Index.L" (Sara, Kiki), flat "DEF-ARM.L"
 *  skeletons without any parent links (Beastie, Konqi), French "Bras-R.001"
 *  (Wilber, Nolok), "Paw.R" (Amanda), wing chains (Adiumy, Pidgin), front legs
 *  (Xue), single fins (Puffy) and mirrored left/right names (Suzanne). */

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace VR
{
namespace Rig
{
enum Finger { THUMB = 0, INDEX, MIDDLE, RING, LITTLE, NOT_A_FINGER = -1 };
enum Segment { SEG_NONE = 0, SEG_UPPER, SEG_LOWER, SEG_HAND };

struct Bone
{
    std::string name;
    int parent = -1;
    float x = 0, y = 0, z = 0;     // rest position, model space (+X = right)
};

struct Arm
{
    std::vector<int> upper, lower, hand;   // hand includes the finger bones
    int shoulder = -1;                     // joint the arm swings about
    int elbow = -1;                        // -1: one segment arm
    int wrist = -1;                        // -1: end of the arm is estimated
    bool valid() const { return shoulder >= 0; }
};

struct Result
{
    int head = -1;
    std::vector<int> head_parts;           // head and everything on it
    Arm arm[2];                            // 0 = left, 1 = right
    int steer = -1;                        // visual steering wheel bone
    bool hasArms() const { return arm[0].valid() || arm[1].valid(); }
};

// ----------------------------------------------------------------------------
inline std::string lower(const std::string& s)
{
    std::string o = s;
    for (char& c : o) c = (char)tolower((unsigned char)c);
    return o;
}

/** Lower case without trailing ".001" / "_02" / "01" numbering. */
inline std::string baseName(const std::string& s)
{
    std::string n = lower(s);
    for (;;)
    {
        size_t i = n.size();
        while (i > 0 && std::isdigit((unsigned char)n[i - 1])) i--;
        if (i == n.size() || i == 0)
            return n;
        if (n[i - 1] == '.' || n[i - 1] == '_' || n[i - 1] == '-')
            i--;
        if (i == 0)
            return n;
        n.resize(i);
    }
}

inline bool has(const std::string& s, const char* t)
{ return s.find(t) != std::string::npos; }

/** -1 left, +1 right, 0 unknown (by name only). */
inline int sideByName(const std::string& name)
{
    const std::string n = baseName(name);
    if (has(n, "left")) return -1;
    if (has(n, "right")) return 1;
    if (n.size() < 2) return 0;
    const char last = n[n.size() - 1], prev = n[n.size() - 2];
    const bool sep = prev == '.' || prev == '-' || prev == '_' ||
                     std::isdigit((unsigned char)prev);
    if (!sep) return 0;
    return last == 'l' ? -1 : (last == 'r' ? 1 : 0);
}

/** Alphabetic words of a name: "DEF-EYE.L" -> def, eye, l. */
inline std::vector<std::string> words(const std::string& name)
{
    std::vector<std::string> out;
    std::string w;
    for (char c : lower(name))
    {
        if (isalpha((unsigned char)c))
            w += c;
        else if (!w.empty()) { out.push_back(w); w.clear(); }
    }
    if (!w.empty()) out.push_back(w);
    return out;
}

/** Names that never belong to a driver's arm. */
inline bool excluded(const std::string& n)
{
    for (const char* t : { "kart", "armature", "handle", "steer", "volant",
                           "hindleg", "lamp", "ik" })
    {
        if (std::string(t) == "ik")
        {
            for (const std::string& w : words(n))
                if (w == "ik")
                    return true;
        }
        else if (has(n, t))
            return true;
    }
    return false;
}

inline Finger fingerOf(const std::string& name)
{
    const std::string n = baseName(name);
    if (has(n, "thumb") || has(n, "pouce")) return THUMB;
    if (has(n, "index")) return INDEX;
    if (has(n, "little") || has(n, "pinky")) return LITTLE;
    for (const std::string& w : words(n))
        if (w == "ring") return RING;
    if (has(n, "finger")) return MIDDLE;
    return NOT_A_FINGER;
}

inline bool isHandName(const std::string& n)
{ return has(n, "hand") || has(n, "wrist") || has(n, "paw"); }

inline bool isForearmName(const std::string& s)
{
    const std::string n = baseName(s), full = lower(s);
    return has(n, "forearm") || has(n, "fore_arm") || has(n, "lowerarm") ||
           has(n, "lower_arm") || has(n, "frontleg.lower") || has(n, "elbow") ||
           has(full, "bras-1") || has(full, "arm2") || has(full, "arm3");
}

inline bool isUpperArmName(const std::string& s)
{
    const std::string n = baseName(s), full = lower(s);
    if (isForearmName(s))
        return false;
    if (has(n, "upperarm") || has(n, "upper_arm") || has(n, "frontleg.upper") ||
        has(n, "bras") || has(full, "arm1"))
        return true;
    for (const std::string& w : words(n))
        if (w == "arm")
            return true;
    return false;
}

inline bool isWingName(const std::string& n)
{ return has(n, "wing") || has(n, "flipper") || has(n, "nageoire"); }

// ----------------------------------------------------------------------------
inline bool isAncestor(const std::vector<Bone>& b, int ancestor, int j)
{
    for (int p = b[j].parent, guard = 0; p >= 0 && guard < 64;
         p = b[p].parent, guard++)
        if (p == ancestor)
            return true;
    return false;
}

inline int depthOf(const std::vector<Bone>& b, int j)
{
    int d = 0;
    for (int p = b[j].parent; p >= 0 && d < 64; p = b[p].parent)
        d++;
    return d;
}

// ----------------------------------------------------------------------------
/** `count`: only bones [0, count) are considered (the ones that carry
 *  vertices and get up to date matrices). */
inline Result analyze(const std::vector<Bone>& b, int count)
{
    Result r;
    count = std::min(count, (int)b.size());

    // ---- steering wheel ----------------------------------------------------
    for (int i = 0; i < (int)b.size() && r.steer < 0; i++)
    {
        const std::string n = lower(b[i].name);
        if (has(n, "steer") || has(n, "volant"))
            r.steer = i;
    }

    // ---- head ----------------------------------------------------------------
    auto headName = [&](int i)
    {
        std::string n = baseName(b[i].name);
        if (n.compare(0, 4, "def-") == 0) n = n.substr(4);
        const size_t dot = n.rfind('.');
        if (dot != std::string::npos) n = n.substr(dot + 1);
        return n == "head";
    };
    for (int i = 0; i < count && r.head < 0; i++)
        if (headName(i))
            r.head = i;
    if (r.head >= 0)
    {
        bool has_children = false;
        for (int i = 0; i < count; i++)
            if (i == r.head || isAncestor(b, r.head, i))
            {
                r.head_parts.push_back(i);
                has_children |= i != r.head;
            }
        if (!has_children)
        {
            // flat skeleton: collect the face bones by name
            for (int i = 0; i < count; i++)
            {
                if (i == r.head || has(lower(b[i].name), "kart") ||
                    has(lower(b[i].name), "gd-"))
                    continue;
                for (const std::string& w : words(b[i].name))
                    if (w == "eye" || w == "eyes" || w == "eyeball" ||
                        w == "eyelid" || w == "lid" || w == "brow" ||
                        w == "jaw" || w == "mouth" || w == "beak" ||
                        w == "ear" || w == "hair" || w == "hat" ||
                        w == "tongue" || w == "nose" || w == "teeth" ||
                        w == "lip" || w == "lips")
                    {
                        r.head_parts.push_back(i);
                        break;
                    }
            }
        }
    }

    // ---- arm bones by name ----------------------------------------------------
    std::vector<int> seg(b.size(), SEG_NONE), side(b.size(), 0);
    for (int i = 0; i < count; i++)
    {
        const std::string n = baseName(b[i].name);
        if (excluded(n))
            continue;
        const int s = sideByName(b[i].name);
        if (s == 0)
            continue;
        if (fingerOf(b[i].name) != NOT_A_FINGER || isHandName(n))
            seg[i] = SEG_HAND;
        else if (isForearmName(b[i].name))
            seg[i] = SEG_LOWER;
        else if (isUpperArmName(b[i].name))
            seg[i] = SEG_UPPER;
        if (seg[i] != SEG_NONE)
            side[i] = s;
    }

    // A numbered child of an upper arm with the same name is the forearm
    // ("Bras-R" -> "Bras-R.001").
    for (int i = 0; i < count; i++)
    {
        const int p = b[i].parent;
        if (seg[i] == SEG_UPPER && p >= 0 && p < count && side[p] == side[i] &&
            (seg[p] == SEG_UPPER) && baseName(b[p].name) == baseName(b[i].name))
            seg[i] = SEG_LOWER;
    }

    // ---- wings / fins (no arm bones at all on that side) -------------------
    int tip[2] = { -1, -1 };
    for (int s = 0; s < 2; s++)
    {
        const int want = s == 0 ? -1 : 1;
        bool arms = false;
        for (int i = 0; i < count; i++)
            arms |= side[i] == want;
        if (arms)
            continue;
        for (int i = 0; i < count; i++)
        {
            const std::string n = baseName(b[i].name);
            if (!excluded(n) && isWingName(n) && sideByName(b[i].name) == want &&
                (tip[s] < 0 || depthOf(b, i) > depthOf(b, tip[s])))
                tip[s] = i;
        }
    }
    for (int s = 0; s < 2; s++)
    {
        if (tip[s] < 0)
            continue;
        const int want = s == 0 ? -1 : 1;
        // chain from the tip towards the body: named wing bones, or generic
        // bones that do not also carry the other wing
        std::vector<int> chain(1, tip[s]);
        for (int p = b[tip[s]].parent; p >= 0 && chain.size() < 3;
             p = b[p].parent)
        {
            const std::string n = baseName(b[p].name);
            const bool shared = tip[1 - s] >= 0 && isAncestor(b, p, tip[1 - s]);
            const bool generic = n.compare(0, 4, "bone") == 0;
            if (p >= count || shared || !(isWingName(n) || generic))
                break;
            chain.push_back(p);
        }
        std::reverse(chain.begin(), chain.end());
        for (size_t k = 0; k < chain.size(); k++)
        {
            seg[chain[k]] = k == 0 ? SEG_UPPER : (k == 1 ? SEG_LOWER : SEG_HAND);
            side[chain[k]] = want;
        }
    }

    // ---- unnamed bones hanging off an arm bone ------------------------------
    // (e.g. Suzanne's "Bone.005" hand below "LowerArm.L")
    for (int s = 0; s < 2; s++)
    {
        const int want = s == 0 ? -1 : 1;
        bool named_hand = false;
        for (int i = 0; i < count; i++)
            named_hand |= side[i] == want && seg[i] == SEG_HAND &&
                          isHandName(baseName(b[i].name));
        for (int i = 0; i < count; i++)
        {
            if (seg[i] != SEG_NONE || excluded(baseName(b[i].name)))
                continue;
            for (int p = b[i].parent, guard = 0; p >= 0 && guard < 64;
                 p = b[p].parent, guard++)
                if (side[p] == want && seg[p] != SEG_NONE)
                {
                    seg[i] = (seg[p] == SEG_LOWER && !named_hand) ? SEG_HAND
                                                                  : seg[p];
                    side[i] = want;
                    break;
                }
        }
    }

    // ---- assemble ---------------------------------------------------------------
    auto assemble = [&](int want, Arm& a)
    {
        a = Arm();
        for (int i = 0; i < count; i++)
        {
            if (side[i] != want) continue;
            if (seg[i] == SEG_UPPER) a.upper.push_back(i);
            if (seg[i] == SEG_LOWER) a.lower.push_back(i);
            if (seg[i] == SEG_HAND)  a.hand.push_back(i);
        }
        auto byDepth = [&](std::vector<int>& v)
        {
            std::stable_sort(v.begin(), v.end(), [&](int l, int rhs)
            {
                const int dl = depthOf(b, l), dr = depthOf(b, rhs);
                if (dl != dr) return dl < dr;
                return lower(b[l].name) < lower(b[rhs].name);
            });
        };
        byDepth(a.upper);
        byDepth(a.lower);
        byDepth(a.hand);
        if (a.upper.empty())
        {
            // only a forearm: let it be the single segment
            a.upper.swap(a.lower);
        }
        if (a.upper.empty())
            return;
        a.shoulder = a.upper[0];
        if (!a.lower.empty())
            a.elbow = a.lower[0];
        // the wrist is the bone called hand/paw, else the root of the hand set
        for (int i : a.hand)
            if (a.wrist < 0 && isHandName(baseName(b[i].name)) &&
                fingerOf(b[i].name) == NOT_A_FINGER)
                a.wrist = i;
        if (a.wrist < 0)
            for (int i : a.hand)
                if (a.wrist < 0 && fingerOf(b[i].name) == NOT_A_FINGER)
                    a.wrist = i;
    };
    assemble(-1, r.arm[0]);
    assemble(1, r.arm[1]);

    // Trust the geometry over the names when they disagree (Suzanne).
    if (r.arm[0].valid() && r.arm[1].valid() &&
        b[r.arm[0].shoulder].x > b[r.arm[1].shoulder].x + 0.02f)
        std::swap(r.arm[0], r.arm[1]);
    return r;
}   // analyze

}   // namespace Rig
}   // namespace VR

#endif
