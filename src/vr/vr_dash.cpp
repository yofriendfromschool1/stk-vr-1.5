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

#include "vr/vr_dash.hpp"

#include "config/user_config.hpp"
#include "graphics/gl_headers.hpp"
#include "graphics/irr_driver.hpp"
#include "graphics/material.hpp"
#include "io/file_manager.hpp"
#include "items/powerup.hpp"
#include "karts/abstract_kart.hpp"
#include "karts/kart_properties.hpp"
#include "modes/linear_world.hpp"
#include "modes/world.hpp"
#include "states_screens/race_gui_base.hpp"
#include "tracks/track.hpp"
#include "utils/log.hpp"
#include "vr/vr_avatar.hpp"
#include "vr/vr_camera.hpp"
#include "vr/vr_manager.hpp"
#include "vr/vr_ui_quad.hpp"
#include "vr/vr_wheel.hpp"

#include <ITexture.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using irr::core::vector3df;

namespace VR
{
VRDash* VRDash::s_instance = NULL;

void VRDash::create() { if (!s_instance) s_instance = new VRDash(); }
void VRDash::destroy() { delete s_instance; s_instance = NULL; }
VRDash::~VRDash() { release(); }

namespace
{
const float PI_F = 3.14159265358979f;
const unsigned CLUSTER_W = 1024, CLUSTER_H = 512;
const unsigned SCREEN_W = 384, SCREEN_H = 448;

// ============================================================================
// 2D drawing into the instrument textures (pixels, origin top left)
struct Colour
{
    float c[4];
    Colour(float r, float g, float b, float a = 1.0f) : c{ r, g, b, a } {}
};

typedef std::vector<GL::Vertex2D> Tris;

void flush(Tris& t, const Colour& col, unsigned texture = 0)
{
    GL::draw2D(t.data(), (unsigned)t.size(), texture, col.c);
    t.clear();
}

/** Two triangles; points clockwise or counter clockwise. */
void quad(Tris& t, float x0, float y0, float x1, float y1,
          float x2, float y2, float x3, float y3)
{
    const GL::Vertex2D a = { x0, y0, 0, 0 }, b = { x1, y1, 1, 0 },
                       c = { x2, y2, 1, 1 }, d = { x3, y3, 0, 1 };
    t.insert(t.end(), { a, b, c, a, c, d });
}

void rect(float x, float y, float w, float h, const Colour& col,
          unsigned texture = 0)
{
    Tris t;
    quad(t, x, y, x + w, y, x + w, y + h, x, y + h);
    flush(t, col, texture);
}

void roundedRect(float x, float y, float w, float h, float r, const Colour& col)
{
    Tris t;
    const float cx = x + w * 0.5f, cy = y + h * 0.5f;
    std::vector<std::pair<float, float> > edge;
    const float corner[4][3] = { { x + w - r, y + r, -90.0f },
        { x + w - r, y + h - r, 0.0f }, { x + r, y + h - r, 90.0f },
        { x + r, y + r, 180.0f } };
    for (int i = 0; i < 4; i++)
        for (int s = 0; s <= 6; s++)
        {
            const float a = (corner[i][2] + 15.0f * s) * PI_F / 180.0f;
            edge.push_back({ corner[i][0] + r * cosf(a),
                             corner[i][1] + r * sinf(a) });
        }
    for (size_t i = 0; i < edge.size(); i++)
    {
        const auto& p = edge[i];
        const auto& q = edge[(i + 1) % edge.size()];
        t.insert(t.end(), { { cx, cy, 0, 0 }, { p.first, p.second, 0, 0 },
                            { q.first, q.second, 0, 0 } });
    }
    flush(t, col);
}

void disc(float cx, float cy, float r, const Colour& col)
{
    roundedRect(cx - r, cy - r, 2 * r, 2 * r, r, col);
}

void line(Tris& t, float x0, float y0, float x1, float y1, float width)
{
    float dx = x1 - x0, dy = y1 - y0;
    const float len = sqrtf(dx * dx + dy * dy);
    if (len > 1e-4f) { dx /= len; dy /= len; }
    else { dx = 1; dy = 0; }
    const float h = width * 0.5f;
    x0 -= dx * h * 0.7f; y0 -= dy * h * 0.7f;
    x1 += dx * h * 0.7f; y1 += dy * h * 0.7f;
    quad(t, x0 - dy * h, y0 + dx * h, x1 - dy * h, y1 + dx * h,
         x1 + dy * h, y1 - dx * h, x0 + dy * h, y0 - dx * h);
}

// ----------------------------------------------------------------------------
/** A tiny stroke font, so the gauges look like an instrument cluster and do
 *  not depend on the window size. Points on a 4 x 6 grid, y down. */
const char* glyph(char c)
{
    switch (c)
    {
    case '0': return "00 40 46 06 00";
    case '1': return "11 20 26;06 46";
    case '2': return "01 10 30 41 42 06 46";
    case '3': return "01 10 30 41 42 33 13;33 44 45 36 16 05";
    case '4': return "30 03 04 44;30 36";
    case '5': return "40 00 03 33 44 45 36 06";
    case '6': return "40 10 01 05 16 36 45 44 33 03";
    case '7': return "00 40 16";
    case '8': return "10 30 41 42 33 13 02 01 10;13 04 05 16 36 45 44 33";
    case '9': return "43 13 02 01 10 30 41 45 36 06";
    case 'A': return "06 02 20 42 46;04 44";
    case 'D': return "00 30 41 45 36 06 00";
    case 'E': return "40 00 06 46;03 33";
    case 'F': return "40 00 06;03 33";
    case 'H': return "00 06;40 46;03 43";
    case 'I': return "10 30;20 26;16 36";
    case 'L': return "00 06 46";
    case 'M': return "06 00 23 40 46";
    case 'N': return "06 00 46 40";
    case 'O': return "10 30 41 45 36 16 05 01 10";
    case 'P': return "06 00 30 41 42 33 03";
    case 'R': return "06 00 30 41 42 33 03;23 46";
    case 'S': return "41 30 10 01 02 13 33 44 45 36 16 05";
    case 'T': return "00 40;20 26";
    case 'X': return "00 46;40 06";
    case ':': return "21 22;24 25";
    case '/': return "06 40";
    case '-': return "03 43";
    default:  return "";
    }
}

float textWidth(const std::string& s, float height)
{
    const float u = height / 6.0f;
    return s.empty() ? 0.0f : u * (4.0f * s.size() + 1.8f * (s.size() - 1));
}

/** `x`, `y`: top left corner of the text. */
void text(const std::string& s, float x, float y, float height,
          const Colour& col)
{
    const float u = height / 6.0f;
    Tris t;
    for (char c : s)
    {
        bool have_last = false;
        float lx = 0, ly = 0;
        for (const char* p = glyph(c); p[0]; )
        {
            if (p[0] == ';') { have_last = false; p++; continue; }
            if (p[0] == ' ') { p++; continue; }
            const float px = x + (p[0] - '0') * u, py = y + (p[1] - '0') * u;
            if (have_last)
                line(t, lx, ly, px, py, height * 0.13f);
            lx = px;
            ly = py;
            have_last = true;
            p += 2;
        }
        x += u * 5.8f;
    }
    flush(t, col);
}

void textCentred(const std::string& s, float cx, float y, float height,
                 const Colour& col)
{
    text(s, cx - textWidth(s, height) * 0.5f, y, height, col);
}

unsigned glName(irr::video::ITexture* t)
{
    return t ? (unsigned)t->getTextureHandler() : 0;
}

unsigned icon(const char* name)
{
    return glName(irr_driver->getTexture(FileManager::GUI_ICON, name));
}

// ----------------------------------------------------------------------------
/** STK's speedometer: the dial outline with the coloured arc filled up to the
 *  speed. The points (on speedback.png / speedfore.png, 0..1, y down) and the
 *  segment thresholds are the ones of RaceGUI::drawSpeedEnergyRank. */
void speedometer(float x, float y, float size, float ratio)
{
    static const float pivot[2] = { 0.546f, 0.566f };
    // arc points from the start of the scale to its end
    static const float arc[11][2] = { { 0.216f, 1.036f }, { 0.201f, 1.023f },
        { 0.036f, 0.831f }, { -0.029f, 0.589f }, { 0.018f, 0.337f },
        { 0.169f, 0.134f }, { 0.391f, 0.014f }, { 0.642f, 0.0f },
        { 0.878f, 0.098f }, { 1.046f, 0.285f }, { 1.052f, 0.297f } };
    static const float at[11] = { 0.0f, 0.0f, 0.125f, 0.25f, 0.375f, 0.50f,
        0.625f, 0.750f, 0.875f, 0.9999f, 1.0f };

    // speedback.png is a faint black shape: use it as a stencil for the
    // unlit segments, which would vanish on a dark panel otherwise
    Tris back;
    quad(back, x, y, x + size, y, x + size, y + size, x, y + size);
    const Colour unlit(0.45f, 0.49f, 0.60f, 1.9f);
    GL::draw2D(back.data(), (unsigned)back.size(), icon("speedback.png"),
               unlit.c, true);

    ratio = std::max(0.0f, std::min(1.0f, ratio));
    float tip[2] = { arc[1][0], arc[1][1] };
    Tris t;
    auto vertex = [&](float u, float v) -> GL::Vertex2D
        { return { x + u * size, y + v * size, u, v }; };
    float prev[2] = { arc[0][0], arc[0][1] };
    for (int i = 1; i < 11 && ratio > 0.0f; i++)
    {
        float p[2] = { arc[i][0], arc[i][1] };
        bool last = false;
        if (ratio <= at[i] && at[i] > at[i - 1])
        {
            const float f = (ratio - at[i - 1]) / (at[i] - at[i - 1]);
            p[0] = prev[0] + (p[0] - prev[0]) * f;
            p[1] = prev[1] + (p[1] - prev[1]) * f;
            last = true;
        }
        t.push_back(vertex(pivot[0], pivot[1]));
        t.push_back(vertex(prev[0], prev[1]));
        t.push_back(vertex(p[0], p[1]));
        prev[0] = p[0];
        prev[1] = p[1];
        tip[0] = p[0];
        tip[1] = p[1];
        if (last)
            break;
    }
    if (!t.empty())
        flush(t, Colour(1, 1, 1), icon("speedfore.png"));

    // needle sweeping with the fill
    const float px = x + pivot[0] * size, py = y + pivot[1] * size;
    const float ex = px + (tip[0] - pivot[0]) * size * 0.93f;
    const float ey = py + (tip[1] - pivot[1]) * size * 0.93f;
    float dx = ex - px, dy = ey - py;
    const float len = std::max(1.0f, sqrtf(dx * dx + dy * dy));
    dx /= len;
    dy /= len;
    const float w = size * 0.026f;
    const GL::Vertex2D a = { px - dy * w, py + dx * w, 0, 0 },
                       b = { ex, ey, 0, 0 },
                       c = { px + dy * w, py - dx * w, 0, 0 };
    t = { a, b, c };
    flush(t, Colour(0.95f, 0.97f, 1.0f));
    disc(px, py, size * 0.062f, Colour(0.55f, 0.57f, 0.62f));
    disc(px, py, size * 0.040f, Colour(0.07f, 0.08f, 0.10f));
}

// ============================================================================
// 3D: elements built in a local frame facing the driver, in cockpit space
struct Frame
{
    vector3df c, r, u, n;       // centre and axes (kart local)
    float s;                    // local metres -> cockpit units

    static Frame facing(const vector3df& centre, const vector3df& eye,
                        float scale)
    {
        Frame f;
        f.c = centre;
        f.s = scale;
        f.n = eye - centre;
        f.n.normalize();
        f.r = vector3df(1, 0, 0) - f.n * f.n.X;
        f.r.normalize();
        f.u = f.r.crossProduct(f.n);
        f.u.normalize();
        if (f.u.Y < 0.0f)
            f.u = -f.u;
        return f;
    }
    vector3df local(float x, float y, float d) const
    { return c + (r * x + u * y + n * d) * s; }
    vector3df world(float x, float y, float d) const
    { return VRCamera::get()->cockpitToWorld(local(x, y, d)); }
    vector3df worldDir(const vector3df& v) const      // v in frame axes
    { return VRCamera::get()->cockpitDirToWorld(r * v.X + u * v.Y + n * v.Z); }
};

struct Mesh
{
    std::vector<GL::MeshVertex> v;
    std::vector<unsigned short> i;

    /** A box in frame coordinates: centre and three half axes. */
    void box(const Frame& f, const vector3df& c, const vector3df& hx,
             const vector3df& hy, const vector3df& hz)
    {
        static const int quad[6][4] = {
            { 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 },
            { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };
        vector3df corner[8];
        for (int k = 0; k < 8; k++)
        {
            const vector3df p = c + hx * ((k & 1) ? 1.f : -1.f) +
                hy * ((k & 2) ? 1.f : -1.f) + hz * ((k & 4) ? 1.f : -1.f);
            corner[k] = f.world(p.X, p.Y, p.Z);
        }
        const vector3df normals[6] = { -hz, hz, -hy, hy, -hx, hx };
        for (int face = 0; face < 6; face++)
        {
            vector3df nn = f.worldDir(normals[face]);
            nn.normalize();
            const unsigned short base = (unsigned short)v.size();
            for (int k = 0; k < 4; k++)
            {
                const vector3df& p = corner[quad[face][k]];
                v.push_back({ p.X, p.Y, p.Z, nn.X, nn.Y, nn.Z });
            }
            static const unsigned short q[6] = { 0, 1, 2, 0, 2, 3 };
            for (int k = 0; k < 6; k++)
                i.push_back(base + q[k]);
        }
    }
    /** Axis aligned in the frame: centre and half sizes. */
    void box(const Frame& f, float x, float y, float d, float hw, float hh,
             float hd)
    {
        box(f, vector3df(x, y, d), vector3df(hw, 0, 0), vector3df(0, hh, 0),
            vector3df(0, 0, hd));
    }
    void draw(const GL::EyeMatrices& m, float r, float g, float b)
    {
        const float rgb[3] = { r, g, b };
        if (!i.empty())
            GL::drawMesh(m, irr::core::matrix4(), v.data(), (unsigned)v.size(),
                         i.data(), (unsigned)i.size(), rgb);
        v.clear();
        i.clear();
    }
};

/** A frame of four bars around a screen of half size hw x hh. */
void bezel(Mesh& mesh, const Frame& f, float x, float y, float hw, float hh,
           float width)
{
    const float w = width * 0.5f;
    mesh.box(f, x, y + hh + w, 0.002f, hw + width, w, 0.008f);
    mesh.box(f, x, y - hh - w, 0.002f, hw + width, w, 0.008f);
    mesh.box(f, x - hw - w, y, 0.002f, w, hh, 0.008f);
    mesh.box(f, x + hw + w, y, 0.002f, w, hh, 0.008f);
}

void screenQuad(const GL::EyeMatrices& m, const Frame& f, float x, float y,
                float hw, float hh, unsigned texture)
{
    GL::QuadDesc q;
    q.center = f.world(x, y, 0.0f);
    q.half_x = f.worldDir(vector3df(hw * f.s, 0, 0));
    q.half_y = f.worldDir(vector3df(0, hh * f.s, 0));
    q.normal = f.worldDir(vector3df(0, 0, 1));
    q.texture = texture;
    q.blend = false;
    q.depth_write = true;
    GL::drawQuad(m, q);
}

/** Where the cluster and console sit: `distance` pulls the whole dash closer
 *  (and shrinks it, so it looks the same size), `raise` lifts it. */
void layout(Frame& cluster, Frame& console, float distance, float raise)
{
    VRCamera* cam = VRCamera::get();
    const float k = rigScale();
    const float user = std::max(0.5f, std::min(2.0f,
                           (float)UserConfigParams::m_vr_hud_scale));
    const vector3df eye = cam->getEyeAnchorLocal();
    vector3df centre = eye + vector3df(0.0f,
        (raise - Tuning::DASH_DOWN) * distance +
            (float)UserConfigParams::m_vr_hud_height,
        Tuning::DASH_FWD * distance +
            (float)UserConfigParams::m_vr_hud_distance) * k;
    // behind and above the steering column, never inside the wheel
    const VRWheel* wheel = VRWheel::get();
    if (wheel && wheel->isValid())
        centre.Z = std::max(centre.Z,
                            wheel->getCenter().Z + 0.10f * k * distance);
    const float size = k * user * distance;
    cluster = Frame::facing(centre, eye, size);
    const vector3df side = centre + vector3df(Tuning::CONSOLE_RIGHT,
        -Tuning::CONSOLE_DOWN, -0.01f) * size;
    console = Frame::facing(side, eye, size);
}

/** Does anything of the triangle list cross the sight line a -> b? */
bool blocked(const std::vector<vector3df>& tris, const vector3df& a,
             const vector3df& b)
{
    const vector3df d = b - a;
    for (size_t i = 0; i + 2 < tris.size(); i += 3)
    {
        const vector3df e1 = tris[i + 1] - tris[i], e2 = tris[i + 2] - tris[i];
        const vector3df p = d.crossProduct(e2);
        const float det = e1.dotProduct(p);
        if (std::fabs(det) < 1e-10f)
            continue;
        const vector3df s = a - tris[i];
        const float u = s.dotProduct(p) / det;
        if (u < 0.0f || u > 1.0f)
            continue;
        const vector3df q = s.crossProduct(e1);
        const float v = d.dotProduct(q) / det;
        if (v < 0.0f || u + v > 1.0f)
            continue;
        const float t = e2.dotProduct(q) / det;
        if (t > 0.02f && t < 1.0f)
            return true;
    }
    return false;
}

std::string ordinal(int n)
{
    const int t = n % 100;
    if (t >= 11 && t <= 13)
        return "TH";
    return n % 10 == 1 ? "ST" : (n % 10 == 2 ? "ND" :
           (n % 10 == 3 ? "RD" : "TH"));
}
}   // anonymous namespace

// ----------------------------------------------------------------------------
bool VRDash::ensureTargets()
{
    if (m_cluster.tex)
        return true;
    auto make = [](Screen& s, unsigned w, unsigned h)
    {
        s.w = w;
        s.h = h;
        return GL::createColorTarget(w, h, s.fbo, s.tex);
    };
    if (make(m_cluster, CLUSTER_W, CLUSTER_H) &&
        make(m_item, SCREEN_W, SCREEN_H) && make(m_map, SCREEN_W, SCREEN_H))
        return true;
    release();
    return false;
}   // ensureTargets

// ----------------------------------------------------------------------------
void VRDash::release()
{
    for (Screen* s : { &m_cluster, &m_item, &m_map })
    {
        if (s->fbo) glDeleteFramebuffers(1, &s->fbo);
        if (s->tex) glDeleteTextures(1, &s->tex);
        s->fbo = s->tex = 0;
    }
    m_ready = false;
}   // release

// ----------------------------------------------------------------------------
/** Tries the preferred place first, then raising and pulling the dashboard
 *  closer, until sight lines from the eye to the gauges are free of the
 *  kart's own bodywork. Where nothing is free the clearest place wins. */
void VRDash::fit(const AbstractKart* kart)
{
    const VRAvatar* avatar = VRAvatar::get();
    const vector3df eye = VRCamera::get()->getEyeAnchorLocal();
    const vector3df settings(rigScale() * UserConfigParams::m_vr_hud_scale,
        UserConfigParams::m_vr_hud_height, UserConfigParams::m_vr_hud_distance);
    if (kart == m_fit_kart && eye.getDistanceFrom(m_fit_eye) < 0.02f &&
        settings.equals(m_fit_settings, 0.001f))
        return;
    m_fit_kart = kart;
    m_fit_eye = eye;
    m_fit_settings = settings;
    m_fit_distance = 1.0f;
    m_fit_raise = 0.0f;
    std::vector<vector3df> body, near_eye;
    if (avatar)
        avatar->getBodyTriangles(body);
    // only what is around the dashboard can matter
    for (size_t i = 0; i + 2 < body.size(); i += 3)
    {
        const vector3df mid = (body[i] + body[i + 1] + body[i + 2]) / 3.0f;
        if (mid.getDistanceFrom(eye) < 1.0f && mid.Z > eye.Z - 0.15f)
            near_eye.insert(near_eye.end(), body.begin() + i,
                            body.begin() + i + 3);
    }
    static const float places[][2] = {       // distance, raise
        { 1.0f, 0.0f }, { 0.8f, 0.0f }, { 1.0f, 0.025f }, { 0.8f, 0.025f },
        { 0.65f, 0.0f }, { 1.0f, 0.05f }, { 0.8f, 0.05f }, { 0.65f, 0.025f },
        { 1.0f, 0.075f }, { 0.65f, 0.05f }, { 0.8f, 0.075f },
        { 0.65f, 0.075f }, { 0.5f, 0.05f }, { 0.5f, 0.09f } };
    int best = 1 << 20;
    for (const auto& place : places)
    {
        Frame cluster, console;
        layout(cluster, console, place[0], place[1]);
        int count = 0;
        // a grid of points over each gauge area; the lower edge may be
        // grazed, the figures sit above it
        for (int row = 0; row < 3; row++)
            for (int col = 0; col < 5; col++)
            {
                const float x = (col - 2) * 0.45f, y = (row - 1) * 0.6f + 0.1f;
                count += blocked(near_eye, eye, cluster.local(
                    x * Tuning::CLUSTER_HALF_W, y * Tuning::CLUSTER_HALF_H,
                    0.0f)) ? 2 : 0;
                count += blocked(near_eye, eye, console.local(
                    x * 2.0f * Tuning::SCREEN_HALF_W,
                    y * Tuning::SCREEN_HALF_H, 0.0f)) ? 1 : 0;
            }
        if (count < best)
        {
            best = count;
            m_fit_distance = place[0];
            m_fit_raise = place[1];
        }
        if (count == 0)
            break;
    }
    Log::info("VRDash", "[%s] dashboard at %.2f of the distance, raised %.3f m, "
              "%d of 45 sight points blocked", kart->getIdent().c_str(),
              m_fit_distance, m_fit_raise, best);
}   // fit

// ----------------------------------------------------------------------------
void VRDash::drawCluster(const AbstractKart* kart)
{
    World* world = World::getWorld();
    const float clear[4] = { 0.022f, 0.028f, 0.042f, 1.0f };
    GL::beginTarget(m_cluster.fbo, m_cluster.w, m_cluster.h, clear);
    roundedRect(10, 10, 1004, 492, 60, Colour(0.035f, 0.045f, 0.068f));

    disc(262, 258, 232, Colour(0.012f, 0.016f, 0.026f));
    speedometer(44, 34, 440, kart->getSpeed() / 40.0f);

    // place (or lives / score in battle modes, as STK shows there)
    if (world->shouldDrawSpeedometerDigit())
    {
        const std::pair<int, irr::video::SColor> digit =
            world->getSpeedometerDigit(kart);
        const Colour col(digit.second.getRed() / 255.0f,
                         digit.second.getGreen() / 255.0f,
                         digit.second.getBlue() / 255.0f);
        roundedRect(520, 36, 392, 266, 36, Colour(0.085f, 0.105f, 0.155f));
        const std::string number = std::to_string(digit.first);
        const bool is_place = dynamic_cast<LinearWorld*>(world) != NULL;
        const std::string suffix = is_place ? ordinal(digit.first) : "";
        const float big = 190.0f, small = 82.0f;
        const float width = textWidth(number, big) +
            (suffix.empty() ? 0.0f : 26.0f + textWidth(suffix, small));
        const float x = 716.0f - width * 0.5f;
        text(number, x, 74, big, col);
        if (!suffix.empty())
            text(suffix, x + textWidth(number, big) + 26.0f, 80, small, col);
    }

    if (world->raceHasLaps())
    {
        const int total = RaceManager::get()->getNumLaps();
        const int lap = std::max(0, std::min(total - 1,
            world->getFinishedLapsOfKart(kart->getWorldKartId())));
        const std::string s = kart->hasFinishedRace() ? "FIN" :
            std::to_string(lap + 1) + "/" + std::to_string(total);
        text("LAP", 524, 384, 48, Colour(0.55f, 0.65f, 0.82f));
        text(s, 908 - textWidth(s, 92), 362, 92, Colour(1, 1, 1));
    }

    // nitro: a segmented bar along the right edge
    const float nitro_max = kart->getKartProperties()->getNitroMax();
    const float fill = nitro_max > 0.0f ?
        std::max(0.0f, std::min(1.0f, kart->getEnergy() / nitro_max)) : 0.0f;
    const int segments = 16, lit = (int)std::ceil(fill * segments - 0.001f);
    for (int i = 0; i < segments; i++)
    {
        const float y = 420.0f - i * 24.0f;
        roundedRect(940, y, 52, 18, 5, i < lit ?
            Colour(0.20f, 0.85f, 1.0f) : Colour(0.075f, 0.115f, 0.155f));
    }
    textCentred("N", 966, 452, 34, Colour(0.20f, 0.85f, 1.0f));
}   // drawCluster

// ----------------------------------------------------------------------------
void VRDash::drawItem(const AbstractKart* kart)
{
    const float clear[4] = { 0.022f, 0.028f, 0.042f, 1.0f };
    GL::beginTarget(m_item.fbo, m_item.w, m_item.h, clear);
    roundedRect(8, 8, 368, 432, 34, Colour(0.045f, 0.060f, 0.095f));
    textCentred("ITEM", 192, 30, 44, Colour(0.55f, 0.65f, 0.82f));
    const Powerup* p = kart->getPowerup();
    if (p && p->getType() != PowerupManager::POWERUP_NOTHING &&
        p->getNum() > 0 && !kart->hasFinishedRace() && p->getIcon())
    {
        rect(42, 92, 300, 300, Colour(1, 1, 1),
             glName(p->getIcon()->getTexture()));
        if (p->getNum() > 1)
        {
            const std::string s = "X" + std::to_string(p->getNum());
            const float w = textWidth(s, 70);
            roundedRect(352 - w - 24, 340, w + 34, 92, 18,
                        Colour(0.0f, 0.0f, 0.0f, 0.75f));
            text(s, 352 - w - 7, 352, 70, Colour(1.0f, 0.85f, 0.25f));
        }
    }
    else
    {
        disc(192, 242, 96, Colour(0.075f, 0.095f, 0.140f));
        disc(192, 242, 82, Colour(0.045f, 0.060f, 0.095f));
    }
}   // drawItem

// ----------------------------------------------------------------------------
void VRDash::drawMap(const AbstractKart* kart)
{
    World* world = World::getWorld();
    Track* track = Track::getCurrentTrack();
    const float clear[4] = { 0.022f, 0.028f, 0.042f, 1.0f };
    GL::beginTarget(m_map.fbo, m_map.w, m_map.h, clear);
    roundedRect(8, 8, 368, 432, 34, Colour(0.045f, 0.060f, 0.095f));

    const int seconds = std::max(0, (int)world->getTime());
    char clock[16];
    snprintf(clock, sizeof(clock), "%d:%02d", seconds / 60, seconds % 60);
    textCentred(clock, 192, 30, 44, Colour(1, 1, 1));

    RaceGUIBase* gui = world->getRaceGUI();
    if (!track || !gui ||
        ((track->isArena() || track->isSoccer()) && !track->hasNavMesh()))
        return;
    const irr::core::dimension2du map = gui->getMiniMapSize();
    const irr::core::dimension2du screen = irr_driver->getActualScreenSize();
    if (map.Width == 0 || map.Height == 0 || screen.Width == 0)
        return;
    const float size = 344.0f, x = 20.0f, y = 84.0f;
    // STK draws the map in window pixels: a window sized viewport hung from
    // the top of this texture maps them one to one.
    glViewport(0, (int)m_map.h - (int)screen.Height, screen.Width,
               screen.Height);
    track->drawMiniMap(irr::core::rect<irr::s32>((int)x, (int)y,
                       (int)(x + size), (int)(y + size)));
    glViewport(0, 0, m_map.w, m_map.h);

    // the other karts first, ours on top
    for (int pass = 0; pass < 2; pass++)
        for (unsigned i = 0; i < world->getNumKarts(); i++)
        {
            const AbstractKart* other = world->getKart(i);
            const bool own = other == kart;
            if (own != (pass == 1) || other->isEliminated() ||
                !other->isVisible())
                continue;
            Vec3 at;
            track->mapPoint2MiniMap(
                other->getSmoothedTrans().getOrigin(), &at);
            const float cx = x + at.getX() / (float)map.Width * size;
            const float cy = y + size - at.getY() / (float)map.Height * size;
            const float half = own ? 24.0f : 17.0f;
            if (own)
                disc(cx, cy, half + 5, Colour(1, 1, 1));
            irr::video::ITexture* t =
                other->getKartProperties()->getMinimapIcon();
            if (t)
                rect(cx - half, cy - half, 2 * half, 2 * half,
                     Colour(1, 1, 1), glName(t));
        }
}   // drawMap

// ----------------------------------------------------------------------------
void VRDash::update(const AbstractKart* kart)
{
    m_ready = false;
    if (!kart || !World::getWorld() || !ensureTargets())
        return;
    const VRCamera* cam = VRCamera::get();
    if (cam && cam->isValid())
        fit(kart);
    GL::beginOverlays();
    drawCluster(kart);
    drawItem(kart);
    drawMap(kart);
    GL::logErrors("dashboard instruments");
    GL::restoreState();
    glBindFramebuffer(GL_FRAMEBUFFER, irr_driver->getDefaultFramebuffer());
    const irr::core::dimension2du win = irr_driver->getActualScreenSize();
    GL::resetViewport(win.Width, win.Height);
    m_ready = true;
}   // update

// ----------------------------------------------------------------------------
void VRDash::draw(const GL::EyeMatrices& m)
{
    VRCamera* cam = VRCamera::get();
    if (!m_ready || !cam || !cam->isValid())
        return;
    Frame cluster, console;
    layout(cluster, console, m_fit_distance, m_fit_raise);
    const float hw = Tuning::CLUSTER_HALF_W, hh = Tuning::CLUSTER_HALF_H;
    const float sw = Tuning::SCREEN_HALF_W, sh = Tuning::SCREEN_HALF_H;
    const float gap = sw + 0.007f;          // screen centres: -gap, +gap
    Mesh mesh;

    // binnacle and console bodies behind the screens
    mesh.box(cluster, 0, 0, -0.022f, hw + 0.016f, hh + 0.014f, 0.018f);
    mesh.box(console, 0, 0, -0.022f, gap + sw + 0.012f, sh + 0.012f, 0.018f);
    mesh.draw(m, 0.11f, 0.115f, 0.135f);

    bezel(mesh, cluster, 0, 0, hw, hh, 0.011f);
    bezel(mesh, console, -gap, 0, sw, sh, 0.007f);
    bezel(mesh, console, gap, 0, sw, sh, 0.007f);
    mesh.draw(m, 0.36f, 0.38f, 0.43f);

    // the hood curving over the cluster
    const float span = hw + 0.028f;
    const int steps = 14;
    auto hood = [&](float x)
        { return hh + 0.017f + 0.022f * (1.0f - (x / span) * (x / span)); };
    for (int i = 0; i < steps; i++)
    {
        const float x0 = -span + 2.0f * span * i / steps;
        const float x1 = -span + 2.0f * span * (i + 1) / steps;
        vector3df along(x1 - x0, hood(x1) - hood(x0), 0.0f);
        const float len = along.getLength();
        along /= len;
        const vector3df across(-along.Y, along.X, 0.0f);
        mesh.box(cluster,
                 vector3df((x0 + x1) * 0.5f, (hood(x0) + hood(x1)) * 0.5f, 0.0f),
                 along * (len * 0.56f), across * 0.0045f,
                 vector3df(0, 0, 0.042f));
    }
    mesh.draw(m, 0.075f, 0.078f, 0.092f);

    // the dash beam under both, bending towards the driver at its ends
    Mesh stripe;
    const float left = -0.30f, right = Tuning::CONSOLE_RIGHT + 0.16f;
    const int beams = 18;
    auto beam = [&](float x)
    {
        const float q = (x / 0.36f) * (x / 0.36f);
        return vector3df(x, -hh - 0.020f - 0.014f * q, -0.020f + 0.055f * q);
    };
    for (int i = 0; i < beams; i++)
    {
        const vector3df a = beam(left + (right - left) * i / beams);
        const vector3df b = beam(left + (right - left) * (i + 1) / beams);
        const vector3df mid = (a + b) * 0.5f;
        const vector3df half = (b - a) * 0.54f;
        mesh.box(cluster, mid, half, vector3df(0, 0.019f, 0),
                 vector3df(0, 0, 0.026f));
        stripe.box(cluster, mid + vector3df(0, -0.004f, 0.027f), half,
                   vector3df(0, 0.0024f, 0), vector3df(0, 0, 0.0015f));
    }
    mesh.draw(m, 0.14f, 0.145f, 0.165f);
    stripe.draw(m, 0.85f, 0.16f, 0.10f);

    screenQuad(m, cluster, 0, 0, hw, hh, m_cluster.tex);
    screenQuad(m, console, -gap, 0, sw, sh, m_item.tex);
    screenQuad(m, console, gap, 0, sw, sh, m_map.tex);
}   // draw

// ----------------------------------------------------------------------------
void VRDash::drawDock(const GL::EyeMatrices& m)
{
    VRCamera* cam = VRCamera::get();
    VRManager* vr = VRManager::get();
    if (!cam || !cam->isValid() || !vr || !UIQuad::isMenuVisible())
        return;
    const irr::core::dimension2du win = irr_driver->getActualScreenSize();
    if (win.Width == 0)
        return;
    const float k = rigScale();
    const vector3df eye = cam->getEyeAnchorLocal();
    const Frame f = Frame::facing(eye + vector3df(0.0f, -Tuning::DOCK_DOWN,
                                  Tuning::DOCK_FWD) * k, eye, k);
    const float hw = Tuning::DOCK_WIDTH * 0.5f;
    const float hh = hw * (float)win.Height / (float)win.Width;

    // The menu itself is a compositor layer drawn over everything, so its
    // frame must not be depth tested either.
    GL::QuadDesc q;
    q.center = f.world(0, 0, -0.004f);
    q.half_x = f.worldDir(vector3df((hw + 0.020f) * k, 0, 0));
    q.half_y = f.worldDir(vector3df(0, (hh + 0.020f) * k, 0));
    q.normal = f.worldDir(vector3df(0, 0, 1));
    q.color[0] = 0.30f; q.color[1] = 0.32f; q.color[2] = 0.37f;
    q.blend = false;
    q.depth_test = false;
    GL::drawQuad(m, q);
    q.half_x = f.worldDir(vector3df((hw + 0.008f) * k, 0, 0));
    q.half_y = f.worldDir(vector3df(0, (hh + 0.008f) * k, 0));
    q.color[0] = 0.02f; q.color[1] = 0.025f; q.color[2] = 0.035f;
    GL::drawQuad(m, q);

    // the headset simulation has no compositor: show the menu here
    if (vr->isSim() && vr->getUITexture())
    {
        q.half_x = f.worldDir(vector3df(hw * k, 0, 0));
        q.half_y = f.worldDir(vector3df(0, hh * k, 0));
        q.texture = vr->getUITexture();
        q.color[0] = q.color[1] = q.color[2] = 1.0f;
        GL::drawQuad(m, q);
    }
}   // drawDock

}   // namespace VR

#endif   // ENABLE_OPENXR
