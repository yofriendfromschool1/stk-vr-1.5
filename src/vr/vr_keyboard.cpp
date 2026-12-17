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

#include "vr/vr_keyboard.hpp"

#include "audio/sfx_manager.hpp"
#include "graphics/gl_headers.hpp"
#include "graphics/irr_driver.hpp"
#include "guiengine/engine.hpp"
#include "guiengine/scalable_font.hpp"
#include "guiengine/widget.hpp"
#include "guiengine/widgets/CGUIEditBox.hpp"
#include "utils/string_utils.hpp"
#include "vr/vr_gl.hpp"
#include "vr/vr_gl_state.hpp"
#include "vr/vr_input.hpp"
#include "vr/vr_manager.hpp"
#include "vr/vr_ui_quad.hpp"

#include <IrrlichtDevice.h>
#include <SDL_events.h>

#include <algorithm>
#include <cmath>
#include <cstring>


using irr::core::recti;
using irr::video::SColor;

namespace VR
{
namespace
{
const int KB_W = VRKeyboard::WIDTH, KB_H = VRKeyboard::HEIGHT;
const int PREVIEW_H = 104, GAP = 8;
}

VRKeyboard* VRKeyboard::s_instance = NULL;

void VRKeyboard::create() { if (!s_instance) s_instance = new VRKeyboard(); }
void VRKeyboard::destroy() { delete s_instance; s_instance = NULL; }

// ----------------------------------------------------------------------------
void VRKeyboard::layout()
{
    m_keys.clear();
    const int row_h = (KB_H - PREVIEW_H - 6 * GAP) / 5;
    // one row: keys with relative widths filling the line
    struct Spec { Action a; std::wstring label; wchar_t ch; float width; };
    auto row = [&](int index, const std::vector<Spec>& specs)
    {
        float total = 0.0f;
        for (const Spec& s : specs)
            total += s.width;
        const float unit = (KB_W - GAP * (specs.size() + 1)) / total;
        float x = (float)GAP;
        for (const Spec& s : specs)
        {
            Key k;
            k.action = s.a;
            k.ch = s.ch;
            k.label = s.label;
            k.x = (int)x;
            k.y = PREVIEW_H + GAP + index * (row_h + GAP);
            k.w = (int)(s.width * unit);
            k.h = row_h;
            m_keys.push_back(k);
            x += s.width * unit + GAP;
        }
    };
    auto chars = [&](const wchar_t* list)
    {
        std::vector<Spec> out;
        for (const wchar_t* c = list; *c; c++)
        {
            wchar_t ch = *c;
            if (m_shift && ch >= L'a' && ch <= L'z')
                ch = ch - L'a' + L'A';
            out.push_back({ CHAR, std::wstring(1, ch), ch, 1.0f });
        }
        return out;
    };

    std::vector<Spec> r0 = chars(L"1234567890");
    r0.push_back({ BACKSPACE, L"Back", 0, 1.8f });
    row(0, r0);
    row(1, chars(m_symbols ? L"!@#$%^&*()" : L"qwertyuiop"));
    std::vector<Spec> r2 = chars(m_symbols ? L"-_=+[]{};" : L"asdfghjkl");
    r2.push_back({ ENTER, L"Enter", 0, 1.8f });
    row(2, r2);
    std::vector<Spec> r3 = chars(m_symbols ? L":'\"<>/?\\|" : L"zxcvbnm,.");
    r3.insert(r3.begin(), { SHIFT, m_shift == 2 ? L"CAPS" : L"Shift", 0, 1.6f });
    row(3, r3);
    row(4, { { SYMBOLS, m_symbols ? L"ABC" : L"123/Sym", 0, 1.7f },
             { CLEAR, L"Clear", 0, 1.5f }, { SPACE, L"Space", L' ', 5.0f },
             { CHAR, L"-", L'-', 1.0f }, { CHAR, L"@", L'@', 1.0f },
             { CLOSE, L"Close", 0, 1.7f } });
}   // layout

// ----------------------------------------------------------------------------
/** The text field that has the focus and is really on screen, if any. */
CGUIEditBox* VRKeyboard::focusedBox()
{
    irr::gui::IGUIEnvironment* env = GUIEngine::getGUIEnv();
    if (!env || !UIQuad::isMenuVisible())
        return NULL;
    CGUIEditBox* box = dynamic_cast<CGUIEditBox*>(env->getFocus());
    if (!box || !box->isEnabled())
        return NULL;
    // a removed or hidden field can still be remembered as focused
    irr::gui::IGUIElement* e = box;
    while (e && e != env->getRootGUIElement())
    {
        if (!e->isVisible())
            return NULL;
        e = e->getParent();
    }
    return e ? box : NULL;
}   // focusedBox

// ----------------------------------------------------------------------------
/** Hangs the keyboard just below the menu panel, closer to the user. */
void VRKeyboard::place()
{
    VRManager* vr = VRManager::get();
    Xr::Panel ui;
    if (!vr || !vr->getGUIQuad(ui.pose, ui.width, ui.height))
        return;
    if (m_panel.width > 0.0f && m_placed_for.width == ui.width &&
        m_placed_for.centre().getDistanceFrom(ui.centre()) < 0.01f)
        return;
    m_placed_for = ui;
    const Xr::V3 eye = vr->getViewerPosition();
    Xr::V3 back = eye - ui.centre();
    back.Y = 0.0f;
    const float distance = std::max(0.3f, back.getLength());
    back.normalize();
    const float kb_distance = distance * 0.68f;
    m_panel.width = std::max(0.56f, distance * 0.56f);
    m_panel.height = m_panel.width * (float)KB_H / (float)KB_W;
    // the angle of the menu's lower edge, then the keyboard under it
    const float bottom = std::atan2(ui.centre().Y - ui.height * 0.5f - eye.Y,
                                    distance);
    const float angle = bottom -
        std::atan2(m_panel.height * 0.5f, kb_distance) - 0.02f;
    Xr::V3 centre = eye - back * kb_distance;
    centre.Y = eye.Y + std::tan(angle) * kb_distance;
    m_panel.pose = Xr::lookAt(centre, eye);
}   // place

// ----------------------------------------------------------------------------
void VRKeyboard::update(float dt)
{
    m_clock += dt;
    m_flash = std::max(0.0f, m_flash - dt);
    m_hover[0] = m_hover[1] = -1;
    CGUIEditBox* box = focusedBox();
    if (box != m_box)
    {
        m_box = box;
        m_dismissed = NULL;
        m_shift = 0;
        m_symbols = false;
        m_panel.width = 0.0f;
    }
    m_open = m_box != NULL && m_box != m_dismissed;
    if (!m_open)
        return;
    if (m_keys.empty())
        layout();
    place();
}   // update

// ----------------------------------------------------------------------------
void VRKeyboard::reopen()
{
    if (m_box && m_box == m_dismissed)
    {
        m_dismissed = NULL;
        m_panel.width = 0.0f;
    }
}   // reopen

// ----------------------------------------------------------------------------
void VRKeyboard::hover(int hand, float u, float v)
{
    m_hover[hand] = -1;
    if (u < 0.0f)
        return;
    const int x = (int)(u * KB_W), y = (int)((1.0f - v) * KB_H);
    for (size_t i = 0; i < m_keys.size(); i++)
    {
        const Key& k = m_keys[i];
        if (x >= k.x && x < k.x + k.w && y >= k.y && y < k.y + k.h)
            m_hover[hand] = (int)i;
    }
}   // hover

// ----------------------------------------------------------------------------
bool VRKeyboard::press(int hand)
{
    if (!m_open || m_hover[hand] < 0 || m_hover[hand] >= (int)m_keys.size())
        return false;
    const Key k = m_keys[m_hover[hand]];    // the layout may change below
    m_pressed = m_hover[hand];
    m_flash = 0.12f;
    VRInput::get()->applyHaptic(hand, 0.4f, 0.012f);
    SFXManager::get()->quickSound("plopp");
    activate(k);
    return true;
}   // press

// ----------------------------------------------------------------------------
/** Events go through the same door as those of a physical keyboard. */
static void post(const irr::SEvent& ev)
{
    irr_driver->getDevice()->postEventFromUser(ev);
}

static void tapKey(irr::EKEY_CODE key, wchar_t ch, bool control = false)
{
    irr::SEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.EventType = irr::EET_KEY_INPUT_EVENT;
    ev.KeyInput.Key = key;
    ev.KeyInput.Char = ch;
    ev.KeyInput.Control = control;
    ev.KeyInput.PressedDown = true;
    post(ev);
    ev.KeyInput.PressedDown = false;
    post(ev);
}

static void typeText(wchar_t c)
{
    const std::string utf8 = StringUtils::wideToUtf8(irr::core::stringw(&c, 1));
    irr::SEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.EventType = irr::EET_SDL_TEXT_EVENT;
    ev.SDLTextEvent.Type = SDL_TEXTINPUT;
    strncpy(ev.SDLTextEvent.Text, utf8.c_str(),
            sizeof(ev.SDLTextEvent.Text) - 1);
    post(ev);
}

// ----------------------------------------------------------------------------
void VRKeyboard::activate(const Key& k)
{
    GUIEngine::setWithinATextBox(true);   // letters must not trigger bindings
    switch (k.action)
    {
    case CHAR:
    case SPACE:
        typeText(k.ch);
        if (m_shift == 1)
        {
            m_shift = 0;
            layout();
        }
        break;
    case BACKSPACE:
        tapKey(irr::IRR_KEY_BACK, 8);
        break;
    case CLEAR:
        tapKey(irr::IRR_KEY_A, 0, true);
        tapKey(irr::IRR_KEY_BACK, 8);
        break;
    case ENTER:
    {
        // closes first: submitting may remove the field
        m_dismissed = m_box;
        m_open = false;
        tapKey(irr::IRR_KEY_RETURN, 13);
        break;
    }
    case CLOSE:
        m_dismissed = m_box;
        m_open = false;
        break;
    case SHIFT:
        m_shift = (m_shift + 1) % 3;
        layout();
        break;
    case SYMBOLS:
        m_symbols = !m_symbols;
        layout();
        break;
    }
}   // activate

// ----------------------------------------------------------------------------
bool VRKeyboard::keyPosition(wchar_t c, float& u, float& v) const
{
    const Action special = c == L'\n' ? ENTER : c == L'\b' ? BACKSPACE :
        c == 1 ? SHIFT : c == 2 ? SYMBOLS : c == 3 ? CLEAR : c == 4 ? CLOSE :
        CHAR;
    for (const Key& k : m_keys)
    {
        const bool match = special != CHAR ? k.action == special :
            ((k.action == CHAR || k.action == SPACE) && k.ch == c);
        if (match)
        {
            u = (k.x + k.w * 0.5f) / KB_W;
            v = 1.0f - (k.y + k.h * 0.5f) / KB_H;
            return true;
        }
    }
    return false;
}   // keyPosition

// ----------------------------------------------------------------------------
void VRKeyboard::draw(unsigned fbo)
{
    auto box = [](int x, int y, int w, int h, float r, float g, float b)
    {
        const float x0 = (float)x, y0 = (float)y, x1 = x0 + w, y1 = y0 + h;
        const GL::Vertex2D q[6] = { { x0, y0, 0, 0 }, { x1, y0, 1, 0 },
            { x1, y1, 1, 1 }, { x0, y0, 0, 0 }, { x1, y1, 1, 1 },
            { x0, y1, 0, 1 } };
        const float rgba[4] = { r, g, b, 1.0f };
        GL::draw2D(q, 6, 0, rgba);
    };
    const float clear[4] = { 0.035f, 0.045f, 0.065f, 1.0f };
    GL::beginOverlays();
    GL::beginTarget(fbo, KB_W, KB_H, clear);
    box(GAP, GAP, KB_W - 2 * GAP, PREVIEW_H - GAP, 0.90f, 0.92f, 0.95f);
    for (size_t i = 0; i < m_keys.size(); i++)
    {
        const Key& k = m_keys[i];
        const bool hot = (int)i == m_hover[0] || (int)i == m_hover[1];
        const bool down = m_flash > 0.0f && (int)i == m_pressed;
        const bool active = (k.action == SHIFT && m_shift) ||
                            (k.action == SYMBOLS && m_symbols);
        if (hot)
            box(k.x - 3, k.y - 3, k.w + 6, k.h + 6, 0.45f, 0.80f, 1.0f);
        if (down)
            box(k.x, k.y, k.w, k.h, 1.0f, 0.62f, 0.15f);
        else if (active)
            box(k.x, k.y, k.w, k.h, 0.80f, 0.45f, 0.10f);
        else if (hot)
            box(k.x, k.y, k.w, k.h, 0.24f, 0.33f, 0.50f);
        else if (k.action == CHAR || k.action == SPACE)
            box(k.x, k.y, k.w, k.h, 0.15f, 0.18f, 0.25f);
        else
            box(k.x, k.y, k.w, k.h, 0.10f, 0.12f, 0.17f);
    }

    // ---- labels and the field's text, with STK's font -----------------
    // STK draws in window pixels. A viewport hung from the top of this
    // texture maps them one to one; a window smaller than the keyboard is
    // handled by laying out smaller and magnifying the viewport.
    const irr::core::dimension2du screen = irr_driver->getActualScreenSize();
    if (screen.Width == 0 || screen.Height == 0)
        return;
    const float s = std::min(1.0f, std::min((float)screen.Width / KB_W,
                                            (float)screen.Height / KB_H));
    const int vw = (int)(screen.Width / s), vh = (int)(screen.Height / s);
    glViewport(0, KB_H - vh, vw, vh);
    irr::gui::ScalableFont* font = GUIEngine::getFont();
    const float old_scale = font->getScale();
    font->setScale(1.0f);
    const float line = std::max(1.0f,
                                (float)font->getDimension(L"Hg").Height);
    auto text = [&](const irr::core::stringw& t, int x, int y, int w, int h,
                    float px, const SColor& colour, bool centred)
    {
        font->setScale(px * s / line);
        const recti r((int)(x * s), (int)(y * s), (int)((x + w) * s),
                      (int)((y + h) * s));
        font->draw(t, r, colour, centred, true);
    };
    for (const Key& k : m_keys)
        text(k.label.c_str(), k.x, k.y, k.w, k.h,
             k.label.size() > 1 ? 40.0f : 56.0f,
             SColor(255, 240, 244, 250), true);

    if (m_box)
    {
        irr::core::stringw value = m_box->getText();
        const int cursor = std::max(0, std::min((int)value.size(),
                                    (int)m_box->getCursorPosInBox()));
        if (m_box->isPasswordBox())
            for (unsigned i = 0; i < value.size(); i++)
                value[i] = L'*';
        const bool blink = std::fmod(m_clock, 1.0f) < 0.6f;
        irr::core::stringw shown = value.subString(0, cursor);
        shown += blink ? L"|" : L" ";
        // keep the cursor in view: drop characters from the left
        font->setScale(54.0f * s / line);
        while (shown.size() > 1 &&
               font->getDimension(shown.c_str()).Width > (KB_W - 80) * s)
            shown = shown.subString(1, shown.size() - 1);
        shown += value.subString(cursor, value.size() - cursor);
        text(shown, 34, GAP, KB_W - 68, PREVIEW_H - GAP, 54.0f,
             SColor(255, 20, 24, 32), false);
    }
    font->setScale(old_scale);
}   // draw

// ----------------------------------------------------------------------------
void VRKeyboard::render()
{
    VRManager* vr = VRManager::get();
    unsigned fbo = 0;
    // a click since update() may have closed the screen with the field: it
    // must not be read any more then
    if (!m_open || !vr || m_panel.width <= 0.0f || focusedBox() != m_box ||
        !vr->beginKeyboard(KB_W, KB_H, fbo))
        return;
    GLint previous = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous);
    {
        GL::StateGuard guard;
        draw(fbo);
    }
    GL::logErrors("keyboard");
    GL::restoreState();
    glBindFramebuffer(GL_FRAMEBUFFER, irr_driver->getDefaultFramebuffer());
    const irr::core::dimension2du win = irr_driver->getActualScreenSize();
    GL::resetViewport(win.Width, win.Height);
    vr->endKeyboard(m_panel);
}   // render

}   // namespace VR

#endif   // ENABLE_OPENXR
