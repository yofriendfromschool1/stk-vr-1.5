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

#include "vr/vr_settings_screen.hpp"

#include "config/user_config.hpp"
#include "guiengine/widgets/spinner_widget.hpp"
#include "modes/world.hpp"
#include "states_screens/state_manager.hpp"
#include "utils/string_utils.hpp"

#include <cmath>
#include <functional>
#include <string>
#include <vector>

using namespace GUIEngine;

namespace
{
/** One row of the screen: a spinner with a fixed list of choices, bound to a
 *  config value. Numeric settings use a list of formatted numbers. */
struct Row
{
    const char* id;
    std::vector<core::stringw> labels;
    std::function<int()> get_index;
    std::function<void(int)> set_index;
};

core::stringw fmt(float v, const char* suffix, int decimals = 0)
{
    char buf[64];
    snprintf(buf, sizeof(buf), "%.*f%s", decimals, v, suffix);
    return core::stringw(buf);
}

/** Labels for a numeric range, start..end inclusive. */
std::vector<core::stringw> range(float start, float end, float step,
                                 const char* suffix, int decimals = 0)
{
    std::vector<core::stringw> out;
    for (float v = start; v <= end + step * 0.01f; v += step)
        out.push_back(fmt(v, suffix, decimals));
    return out;
}

int nearest(float value, float start, float step, int count)
{
    int i = (int)std::lround((value - start) / step);
    return i < 0 ? 0 : (i >= count ? count - 1 : i);
}

/** Row for a float config param exposed as start..end in `step`s. `scale`
 *  converts the displayed unit into the stored unit. */
Row floatRow(const char* id, FloatUserConfigParam& p, float start, float end,
             float step, const char* suffix, float scale = 1.0f,
             int decimals = 0)
{
    Row r;
    r.id = id;
    r.labels = range(start, end, step, suffix, decimals);
    const int count = (int)r.labels.size();
    r.get_index = [&p, start, step, count, scale]()
        { return nearest(p * (1.0f / scale), start, step, count); };
    r.set_index = [&p, start, step, scale](int i)
        { p = (start + step * i) * scale; };
    return r;
}

Row enumRow(const char* id, IntUserConfigParam& p,
            std::vector<core::stringw> labels)
{
    Row r;
    r.id = id;
    r.labels = labels;
    r.get_index = [&p]() { return (int)p; };
    r.set_index = [&p](int i) { p = i; };
    return r;
}

Row boolRow(const char* id, BoolUserConfigParam& p)
{
    Row r;
    r.id = id;
    r.labels = { L"Off", L"On" };
    r.get_index = [&p]() { return p ? 1 : 0; };
    r.set_index = [&p](int i) { p = (i != 0); };
    return r;
}

const std::vector<Row>& rows()
{
    static std::vector<Row> r;
    if (!r.empty())
        return r;
    r.push_back(enumRow("vr_steering_mode", UserConfigParams::m_vr_steering_mode,
        { L"Virtual wheel", L"Joystick" }));
    r.push_back(floatRow("vr_wheel_sens", UserConfigParams::m_vr_wheel_sensitivity,
        0.5f, 2.0f, 0.1f, "x", 1.0f, 1));
    r.push_back(floatRow("vr_wheel_dead", UserConfigParams::m_vr_wheel_deadzone,
        0.0f, 15.0f, 1.0f, " deg"));
    r.push_back(floatRow("vr_wheel_lock", UserConfigParams::m_vr_wheel_lock,
        45.0f, 270.0f, 5.0f, " deg"));
    r.push_back(floatRow("vr_world_scale", UserConfigParams::m_vr_world_scale,
        0.50f, 2.00f, 0.05f, "x", 1.0f, 2));
    r.push_back(floatRow("vr_wind", UserConfigParams::m_vr_wind_volume,
        0.0f, 100.0f, 5.0f, "%", 0.01f));
    r.push_back(enumRow("vr_vignette", UserConfigParams::m_vr_vignette,
        { L"Off", L"Low", L"Medium", L"High" }));
    r.push_back(enumRow("vr_horizon_lock", UserConfigParams::m_vr_horizon_lock,
        { L"Off", L"Half", L"Full" }));
    r.push_back(enumRow("vr_pitch_stab", UserConfigParams::m_vr_pitch_stab,
        { L"Off", L"50%", L"100%" }));
    r.push_back(enumRow("vr_damping", UserConfigParams::m_vr_damping,
        { L"Off", L"Low", L"Medium", L"High" }));
    r.push_back(boolRow("vr_fade", UserConfigParams::m_vr_fade));
    r.push_back(boolRow("vr_spin_limit", UserConfigParams::m_vr_spin_limit));
    r.push_back(boolRow("vr_shake_fx", UserConfigParams::m_vr_shake_fx));
    r.push_back(boolRow("vr_reference", UserConfigParams::m_vr_reference));
    r.push_back(floatRow("vr_haptics", UserConfigParams::m_vr_haptics,
        0.0f, 150.0f, 10.0f, "%", 0.01f));
    r.push_back(enumRow("vr_bumps", UserConfigParams::m_vr_bumps,
        { L"Off", L"Low", L"Medium", L"Full" }));
    r.push_back(floatRow("vr_lookback_yaw", UserConfigParams::m_vr_lookback_yaw,
        90.0f, 170.0f, 5.0f, " deg"));
    r.push_back(floatRow("vr_seat_height", UserConfigParams::m_vr_seat_height,
        -20.0f, 30.0f, 2.0f, " cm", 0.01f));
    r.push_back(enumRow("vr_recenter", UserConfigParams::m_vr_recenter_button,
        { L"Hold left stick", L"Hold right stick", L"Menu button only" }));

    r.push_back(boolRow("vr_mirror", UserConfigParams::m_vr_mirror));
    r.push_back(enumRow("vr_mirror_quality", UserConfigParams::m_vr_mirror_quality,
        { L"Low", L"Medium", L"High" }));
    {
        Row m;
        m.id = "vr_mirror_rate";
        m.labels = { L"Full rate", L"Half rate" };
        m.get_index = []() { return UserConfigParams::m_vr_mirror_half_rate ? 1 : 0; };
        m.set_index = [](int i) { UserConfigParams::m_vr_mirror_half_rate = (i != 0); };
        r.push_back(m);
    }
    r.push_back(floatRow("vr_mirror_height", UserConfigParams::m_vr_mirror_height,
        -10.0f, 10.0f, 1.0f, " cm", 0.01f));
    r.push_back(floatRow("vr_mirror_tilt", UserConfigParams::m_vr_mirror_tilt,
        -20.0f, 20.0f, 2.0f, " deg"));
    r.push_back(enumRow("vr_hud_mode", UserConfigParams::m_vr_hud_mode,
        { L"Dashboard", L"Floating", L"Off" }));
    r.push_back(floatRow("vr_hud_scale", UserConfigParams::m_vr_hud_scale,
        50.0f, 200.0f, 10.0f, "%", 0.01f));
    r.push_back(floatRow("vr_hud_height", UserConfigParams::m_vr_hud_height,
        -20.0f, 20.0f, 2.0f, " cm", 0.01f));
    r.push_back(floatRow("vr_hud_distance", UserConfigParams::m_vr_hud_distance,
        -30.0f, 30.0f, 3.0f, " cm", 0.01f));
    r.push_back(floatRow("vr_hud_opacity", UserConfigParams::m_vr_hud_opacity,
        0.0f, 100.0f, 10.0f, "%", 0.01f));
    return r;
}
}   // anonymous namespace

// ----------------------------------------------------------------------------
VRSettingsScreen::VRSettingsScreen() : Screen("vr_settings.stkgui")
{
}   // VRSettingsScreen

// ----------------------------------------------------------------------------
void VRSettingsScreen::open()
{
    VRSettingsScreen* screen = getInstance();
    StateManager* sm = StateManager::get();
    if (sm->getGameState() == GUIEngine::INGAME_MENU)
    {
        screen->m_return_to = GUIEngine::getCurrentScreen();
        sm->replaceTopMostScreen(screen);
    }
    else
    {
        screen->m_return_to = NULL;
        sm->pushScreen(screen);
    }
}   // open

// ----------------------------------------------------------------------------
/** During a race the race music (or silence) stays as it is. */
MusicInformation* VRSettingsScreen::getMusic() const
{
    return World::getWorld() ? NULL : Screen::getMusic();
}   // getMusic

// ----------------------------------------------------------------------------
bool VRSettingsScreen::onEscapePressed()
{
    if (!m_return_to)
        return true;            // main menu: pop back to the options
    GUIEngine::Screen* back_to = m_return_to;
    m_return_to = NULL;
    StateManager::get()->replaceTopMostScreen(back_to);
    return false;
}   // onEscapePressed

// ----------------------------------------------------------------------------
void VRSettingsScreen::init()
{
    Screen::init();
    for (const Row& row : rows())
    {
        SpinnerWidget* sp = getWidget<SpinnerWidget>(row.id);
        if (!sp)
            continue;
        sp->clearLabels();
        for (const core::stringw& l : row.labels)
            sp->addLabel(l);
        sp->setMin(0);
        sp->setMax((int)row.labels.size() - 1);
        sp->setValue(row.get_index());
    }
}   // init

// ----------------------------------------------------------------------------
void VRSettingsScreen::tearDown()
{
    Screen::tearDown();
    user_config->saveConfig();
}   // tearDown

// ----------------------------------------------------------------------------
void VRSettingsScreen::eventCallback(Widget* widget, const std::string& name,
                                     const int playerID)
{
    if (name == "back")
    {
        StateManager::get()->escapePressed();
        return;
    }
    for (const Row& row : rows())
    {
        if (name == row.id)
        {
            SpinnerWidget* sp = dynamic_cast<SpinnerWidget*>(widget);
            if (sp)
                row.set_index(sp->getValue());
            return;
        }
    }
}   // eventCallback

#endif   // ENABLE_OPENXR
