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

#ifndef HEADER_VR_KEYBOARD_HPP
#define HEADER_VR_KEYBOARD_HPP

#ifdef ENABLE_OPENXR

#include "vr/vr_xrmath.hpp"

#include <string>
#include <vector>

class CGUIEditBox;

namespace VR
{
/** The in-headset keyboard. It opens whenever a text field has the focus,
 *  shows the field's text above the keys and feeds what is pressed into the
 *  field as ordinary keyboard events, so live search, chat and dialogs behave
 *  as with a real keyboard. Shown as an OpenXR quad below the menu panel. */
class VRKeyboard
{
private:
    enum Action { CHAR, SHIFT, SYMBOLS, SPACE, BACKSPACE, CLEAR, ENTER, CLOSE };
    struct Key
    {
        Action action;
        wchar_t ch = 0;
        std::wstring label;
        int x = 0, y = 0, w = 0, h = 0;      // texture pixels, y down
    };
    std::vector<Key> m_keys;
    CGUIEditBox* m_box = NULL;               // the focused field while open
    CGUIEditBox* m_dismissed = NULL;         // closed by the user
    bool m_open = false;
    int m_shift = 0;                         // 0 off, 1 next letter, 2 lock
    bool m_symbols = false;
    int m_hover[2] = { -1, -1 };             // key under each controller
    int m_pressed = -1;                      // for the click flash
    float m_flash = 0.0f, m_clock = 0.0f;
    Xr::Panel m_panel;
    Xr::Panel m_placed_for;                  // the menu panel it hangs under
    unsigned m_fbo_w = 0, m_fbo_h = 0;

    static VRKeyboard* s_instance;
    void layout();
    void place();
    void activate(const Key& k);
    static CGUIEditBox* focusedBox();
    void draw(unsigned fbo);

public:
    static const int WIDTH = 1280, HEIGHT = 640;    // of its picture, pixels
    static VRKeyboard* get() { return s_instance; }
    static void create();
    static void destroy();

    /** Follows the focus; once per frame. */
    void update(float dt);
    bool isOpen() const { return m_open; }
    const Xr::Panel& panel() const { return m_panel; }
    /** A controller ray at (u, v), 0..1 from the lower left; -1: elsewhere. */
    void hover(int hand, float u, float v);
    /** Trigger pulled: presses the key under `hand`. */
    bool press(int hand);
    /** The user clicked a text field again: reopen if it had been closed. */
    void reopen();
    /** Draws into its swapchain and submits the quad for this frame. */
    void render();
    /** Where the key typing `c` is (headset simulation); '\n' Enter, '\b'
     *  Backspace, 1 Shift, 2 123/Sym, 3 Clear, 4 Close. */
    bool keyPosition(wchar_t c, float& u, float& v) const;
};   // VRKeyboard

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
