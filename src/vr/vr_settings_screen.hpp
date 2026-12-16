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

#ifndef HEADER_VR_SETTINGS_SCREEN_HPP
#define HEADER_VR_SETTINGS_SCREEN_HPP

#ifdef ENABLE_OPENXR

#include "guiengine/screen.hpp"

/** The VR options page (steering, comfort, mirror, HUD). It is a normal STK
 *  screen, so inside the headset it is shown on the floating GUI quad. All
 *  values live in UserConfigParams::m_vr_* and apply immediately. */
class VRSettingsScreen : public GUIEngine::Screen,
                         public GUIEngine::ScreenSingleton<VRSettingsScreen>
{
    VRSettingsScreen();
    /** The options page to go back to when opened during a race. */
    GUIEngine::Screen* m_return_to = NULL;
public:
    friend class GUIEngine::ScreenSingleton<VRSettingsScreen>;

    /** Opens the page without leaving the in-game menu state when a race
     *  is running (a plain push would switch STK to the main menu state). */
    static void open();

    virtual MusicInformation* getMusic() const OVERRIDE;
    virtual bool onEscapePressed() OVERRIDE;
    virtual void loadedFromFile() OVERRIDE {}
    virtual void init() OVERRIDE;
    virtual void tearDown() OVERRIDE;
    virtual void eventCallback(GUIEngine::Widget* widget,
                               const std::string& name,
                               const int playerID) OVERRIDE;
};   // VRSettingsScreen

#endif   // ENABLE_OPENXR
#endif
