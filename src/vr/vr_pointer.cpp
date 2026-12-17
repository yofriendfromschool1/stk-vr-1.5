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

#include "vr/vr_pointer.hpp"

#include "graphics/irr_driver.hpp"
#include "guiengine/engine.hpp"
#include "guiengine/widget.hpp"
#include "vr/vr_gl.hpp"
#include "vr/vr_gl_state.hpp"
#include "vr/vr_input.hpp"
#include "vr/vr_keyboard.hpp"
#include "vr/vr_manager.hpp"
#include "vr/vr_ui_quad.hpp"

#include <ICursorControl.h>
#include <IrrlichtDevice.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace VR
{
namespace
{
const float BEAM_MISS_LENGTH = 3.5f;
const float TRIGGER_ON = 0.7f, TRIGGER_OFF = 0.3f;
}

VRPointer* VRPointer::s_instance = NULL;

void VRPointer::create() { if (!s_instance) s_instance = new VRPointer(); }
void VRPointer::destroy() { delete s_instance; s_instance = NULL; }

// ----------------------------------------------------------------------------
void VRPointer::update(float dt)
{
    VRManager* vr = VRManager::get();
    VRInput* in = VRInput::get();
    VRKeyboard* keyboard = VRKeyboard::get();
    if (!vr || !in || !keyboard)
        return;
    keyboard->update(dt);
    m_pulse = std::max(0.0f, m_pulse - dt);
    m_visible = UIQuad::isMenuVisible();

    Xr::Panel menu;
    const bool have_menu = vr->getGUIQuad(menu.pose, menu.width, menu.height);
    for (int h = 0; h < 2; h++)
    {
        Ray& r = m_ray[h];
        XrPosef aim;
        r.aimed = m_visible && in->aimPose(h, aim);
        r.surface = NOTHING;
        const float trigger = in->triggerValue(h);
        r.pressed = !r.down && trigger > TRIGGER_ON;
        r.down = r.down ? trigger > TRIGGER_OFF : trigger > TRIGGER_ON;
        if (!r.aimed)
            continue;
        r.origin = Xr::vec(aim.position);
        r.direction = Xr::rotate(aim.orientation, Xr::V3(0, 0, -1));
        // nearest panel wins
        float t, u, v;
        float best = 1e9f;
        const Xr::Panel* panel = NULL;
        if (have_menu &&
            Xr::intersect(r.origin, r.direction, menu, t, u, v))
        {
            best = t;
            r.surface = MENU;
            r.u = u;
            r.v = v;
            panel = &menu;
        }
        if (keyboard->isOpen() &&
            Xr::intersect(r.origin, r.direction, keyboard->panel(), t, u, v) &&
            t < best)
        {
            best = t;
            r.surface = KEYS;
            r.u = u;
            r.v = v;
            panel = &keyboard->panel();
        }
        if (panel)
        {
            r.distance = best;
            r.hit = r.origin + r.direction * best;
            r.normal = panel->normal();
            r.right = panel->right();
            r.up = panel->up();
        }
        if (r.pressed)
            m_active = h;
    }
    if (!m_visible)
    {
        m_mouse_down = false;
        return;
    }
    if (!m_ray[m_active].aimed && m_ray[1 - m_active].aimed)
        m_active = 1 - m_active;

    // both controllers can hover and press keys
    for (int h = 0; h < 2; h++)
    {
        const Ray& r = m_ray[h];
        const bool keys = r.aimed && r.surface == KEYS;
        keyboard->hover(h, keys ? r.u : -1.0f, keys ? r.v : -1.0f);
        if (keys && r.pressed && keyboard->press(h))
            m_pulse = 0.12f;
    }
    driveMouse(dt);
}   // update

// ----------------------------------------------------------------------------
/** The active hand on the menu panel is STK's mouse. */
void VRPointer::driveMouse(float dt)
{
    VRKeyboard* keyboard = VRKeyboard::get();
    VRInput* in = VRInput::get();
    irr::IrrlichtDevice* dev = irr_driver->getDevice();
    if (!dev)
        return;
    const Ray& r = m_ray[m_active];
    const bool on_menu = r.aimed && r.surface == MENU;
    const bool start = on_menu && r.pressed;
    const bool release = m_mouse_down && !r.down;
    if (!on_menu && !release)
        return;
    // While typing, merely sweeping across the menu must not move the focus
    // away from the text field: only clicks count then.
    if (keyboard->isOpen() && !start && !m_mouse_down)
        return;

    irr::SEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.EventType = irr::EET_MOUSE_INPUT_EVENT;
    if (on_menu)
    {
        const irr::core::dimension2du size = irr_driver->getActualScreenSize();
        ev.MouseInput.X = (int)(r.u * size.Width);
        ev.MouseInput.Y = (int)((1.0f - r.v) * size.Height);
        dev->getCursorControl()->setPosition(ev.MouseInput.X,
                                             ev.MouseInput.Y);
    }
    else
    {
        const irr::core::position2di at =
            dev->getCursorControl()->getPosition();
        ev.MouseInput.X = at.X;
        ev.MouseInput.Y = at.Y;
    }
    ev.MouseInput.ButtonStates = (start || (m_mouse_down && r.down)) ?
                                 irr::EMBSM_LEFT : 0;
    ev.MouseInput.Event = irr::EMIE_MOUSE_MOVED;
    dev->postEventFromUser(ev);
    if (start)
    {
        keyboard->reopen();
        ev.MouseInput.Event = irr::EMIE_LMOUSE_PRESSED_DOWN;
        dev->postEventFromUser(ev);
        m_mouse_down = true;
        m_pulse = 0.12f;
        in->applyHaptic(m_active, 0.3f, 0.025f);
    }
    else if (release)
    {
        ev.MouseInput.Event = irr::EMIE_LMOUSE_LEFT_UP;
        dev->postEventFromUser(ev);
        m_mouse_down = false;
    }

    // a light tick when the ray moves onto another control
    const GUIEngine::Widget* focus = GUIEngine::getFocusForPlayer(0);
    if (on_menu && focus != m_hovered)
    {
        if (m_hovered && !m_mouse_down)
            in->applyHaptic(m_active, 0.12f, 0.01f);
        m_hovered = focus;
    }
}   // driveMouse

// ----------------------------------------------------------------------------
void VRPointer::draw(const float view_projection[16], const Xr::V3& eye) const
{
    if (!m_visible)
        return;
    std::vector<GL::XrVertex> beam, dot;
    for (int h = 0; h < 2; h++)
    {
        const Ray& r = m_ray[h];
        if (!r.aimed)
            continue;
        const bool active = h == m_active;
        const bool hit = r.surface != NOTHING;
        const float length = hit ? r.distance : BEAM_MISS_LENGTH;
        const float strength = (active ? 1.0f : 0.35f) *
                               (r.down ? 1.25f : 1.0f);
        const float red = r.down ? 0.95f : 0.45f;
        const float green = r.down ? 0.95f : 0.78f;
        // a ribbon turned to the eye, thinner and brighter towards its end
        const int segments = 12;
        GL::XrVertex edge[segments + 1][2];
        for (int i = 0; i <= segments; i++)
        {
            const float s = (float)i / segments;
            const Xr::V3 p = r.origin + r.direction * (0.03f +
                             (length - 0.03f) * s);
            Xr::V3 side = r.direction.crossProduct(eye - p);
            if (side.getLengthSQ() < 1e-10f)
                side = Xr::V3(1, 0, 0);
            side.normalize();
            // half width: tapers on screen mostly through perspective
            side *= 0.0055f - 0.0015f * s;
            float alpha = hit ? 0.20f + 0.70f * s * s :
                                0.55f * (1.0f - s) * (1.0f - s);
            alpha = std::min(1.0f, alpha * strength);
            const Xr::V3 a = p - side, b = p + side;
            edge[i][0] = { a.X, a.Y, a.Z, red, green, 1.0f, alpha, -1.0f, 0 };
            edge[i][1] = { b.X, b.Y, b.Z, red, green, 1.0f, alpha, 1.0f, 0 };
        }
        for (int i = 0; i < segments; i++)
            beam.insert(beam.end(), { edge[i][0], edge[i][1], edge[i + 1][1],
                                      edge[i][0], edge[i + 1][1],
                                      edge[i + 1][0] });
        if (!hit)
            continue;
        // the dot lies on the panel, lifted off it against z fighting
        float radius = 0.013f * std::max(0.6f, std::min(1.8f, r.distance));
        radius *= r.down ? 0.75f : 1.0f + 2.5f * (active ? m_pulse : 0.0f);
        if (!active)
            radius *= 0.7f;
        const Xr::V3 c = r.hit + r.normal * 0.0025f;
        const float alpha = active ? 1.0f : 0.5f;
        auto corner = [&](float x, float y) -> GL::XrVertex
        {
            const Xr::V3 p = c + r.right * (x * radius) + r.up * (y * radius);
            return { p.X, p.Y, p.Z, r.down ? 1.0f : 0.92f,
                     r.down ? 0.72f : 0.97f, r.down ? 0.25f : 1.0f, alpha,
                     x, y };
        };
        dot.insert(dot.end(), { corner(-1, -1), corner(1, -1), corner(1, 1),
                                corner(-1, -1), corner(1, 1), corner(-1, 1) });
    }
    GL::drawXr(view_projection, beam.data(), (unsigned)beam.size(), 0,
               GL::XR_BEAM);
    GL::drawXr(view_projection, dot.data(), (unsigned)dot.size(), 0,
               GL::XR_DOT);
}   // draw

// ----------------------------------------------------------------------------
void VRPointer::render()
{
    VRManager* vr = VRManager::get();
    // the simulation composes the layers itself (VRManager::composeSim),
    // unless it is testing the single layer mode
    if (!vr || (vr->isSim() && !vr->usesGLLayers()) || !isVisible())
        return;
    GL::StateGuard guard;
    GL::beginOverlays();
    for (int eye = 0; eye < 2; eye++)
    {
        unsigned fbo = 0, w = 0, h = 0;
        XrPosef pose;
        XrFovf fov;
        if (!vr->beginOverlay(eye, fbo, w, h, pose, fov))
            continue;
        const float clear[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        GL::beginTarget(fbo, w, h, clear);
        float view_projection[16];
        Xr::viewProjection(pose, fov, view_projection);
        draw(view_projection, Xr::vec(pose.position));
        vr->endOverlay(eye);
    }
    GL::logErrors("pointer");
    GL::restoreState();
    glBindFramebuffer(GL_FRAMEBUFFER, irr_driver->getDefaultFramebuffer());
    const irr::core::dimension2du win = irr_driver->getActualScreenSize();
    GL::resetViewport(win.Width, win.Height);
}   // render

// ----------------------------------------------------------------------------
bool VRPointer::simInput(XrPosef& aim, float& trigger)
{
    VRManager* vr = VRManager::get();
    VRKeyboard* keyboard = VRKeyboard::get();
    static const char* point = getenv("STK_VR_SIM_AIM");
    static const char* type = getenv("STK_VR_SIM_TYPE");
    if (!vr || !keyboard || (!point && !type))
        return false;
    trigger = 0.0f;
    Xr::Panel menu;
    Xr::V3 target;
    bool have = false;
    // typing: aim at each key for a while, then pull the trigger
    static unsigned next = 0, frames = 0;
    if (type && keyboard->isOpen() && next < strlen(type))
    {
        wchar_t c = (wchar_t)type[next];
        if (c == L'|')
            c = L'\n';          // '|' stands for Enter
        float u, v;
        if (keyboard->keyPosition(c, u, v))
        {
            target = keyboard->panel().at(u, v);
            have = true;
            frames++;
            trigger = (frames > 14 && frames < 22) ? 1.0f : 0.0f;
        }
        if (!have || frames >= 30)
        {
            frames = 0;
            next++;
        }
    }
    if (!have && point &&
        vr->getGUIQuad(menu.pose, menu.width, menu.height))
    {
        float u = 0.5f, v = 0.5f;
        sscanf(point, "%f,%f", &u, &v);
        target = menu.at(u, v);
        have = true;
    }
    if (!have)
        return false;
    const Xr::V3 from = vr->getViewerPosition() + Xr::V3(0.22f, -0.35f, -0.25f);
    Xr::V3 z = from - target;          // the aim looks along -z
    z.normalize();
    Xr::V3 x = Xr::V3(0, 1, 0).crossProduct(z);
    x.normalize();
    aim.orientation = Xr::fromBasis(x, z.crossProduct(x), z);
    aim.position = { from.X, from.Y, from.Z };
    return true;
}   // simInput

}   // namespace VR

#endif   // ENABLE_OPENXR
