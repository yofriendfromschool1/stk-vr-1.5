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

#include "vr/vr_input.hpp"

#include "config/user_config.hpp"
#include "graphics/irr_driver.hpp"
#include "input/device_manager.hpp"
#include "input/gamepad_device.hpp"
#include "input/gamepad_config.hpp"
#include "input/input.hpp"
#include "input/input_manager.hpp"
#include "karts/abstract_kart.hpp"
#include "karts/controller/kart_control.hpp"
#include "utils/log.hpp"
#include "vr/vr_camera.hpp"
#include "vr/vr_ui_quad.hpp"
#include "vr/vr_wheel.hpp"

#include <IrrlichtDevice.h>
#include <ICursorControl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using irr::core::vector3df;

namespace VR
{
VRInput* VRInput::s_instance = NULL;

#define XR_OK(call) ((XR_SUCCEEDED(call)) ? true : (Log::warn("VRInput", "%s failed", #call), false))

// ----------------------------------------------------------------------------
struct VRInput::XrState
{
    XrActionSet set = XR_NULL_HANDLE;
    XrAction grip_pose = XR_NULL_HANDLE, aim_pose = XR_NULL_HANDLE;
    XrAction trigger = XR_NULL_HANDLE, squeeze = XR_NULL_HANDLE;
    XrAction stick = XR_NULL_HANDLE, primary = XR_NULL_HANDLE;
    XrAction secondary = XR_NULL_HANDLE, stick_click = XR_NULL_HANDLE;
    XrAction menu = XR_NULL_HANDLE, haptic = XR_NULL_HANDLE;
    XrAction thumb_touch = XR_NULL_HANDLE, trigger_touch = XR_NULL_HANDLE;
    XrPath hand_path[NUM_HANDS] = { XR_NULL_PATH, XR_NULL_PATH };
    XrSpace grip_space[NUM_HANDS] = { XR_NULL_HANDLE, XR_NULL_HANDLE };
    XrSpace aim_space[NUM_HANDS] = { XR_NULL_HANDLE, XR_NULL_HANDLE };
    XrPosef aim_pose_xr[NUM_HANDS];
    bool aim_valid[NUM_HANDS] = { false, false };

    // optional hand tracking
    bool hand_tracking = false;
    XrHandTrackerEXT tracker[NUM_HANDS] = { XR_NULL_HANDLE, XR_NULL_HANDLE };
    PFN_xrCreateHandTrackerEXT xrCreateHandTrackerEXT_ = NULL;
    PFN_xrDestroyHandTrackerEXT xrDestroyHandTrackerEXT_ = NULL;
    PFN_xrLocateHandJointsEXT xrLocateHandJointsEXT_ = NULL;
};   // XrState

// ----------------------------------------------------------------------------
void VRInput::create()
{
    if (s_instance)
        return;
    s_instance = new VRInput();
    s_instance->registerGamePad();
    if (VRManager::get() && !VRManager::get()->isSim())
        s_instance->createXr();
}   // create

void VRInput::destroy() { delete s_instance; s_instance = NULL; }

VRInput::~VRInput() { destroyXr(); }

// ----------------------------------------------------------------------------
static XrPath pathOf(XrInstance i, const std::string& s)
{
    XrPath p = XR_NULL_PATH;
    xrStringToPath(i, s.c_str(), &p);
    return p;
}

void VRInput::createXr()
{
    VRManager* vr = VRManager::get();
    XrInstance inst = vr->getInstance();
    m_xr = new XrState();
    XrState& x = *m_xr;
    x.hand_path[HAND_LEFT] = pathOf(inst, "/user/hand/left");
    x.hand_path[HAND_RIGHT] = pathOf(inst, "/user/hand/right");

    XrActionSetCreateInfo asci = { XR_TYPE_ACTION_SET_CREATE_INFO };
    strcpy(asci.actionSetName, "stk_driving");
    strcpy(asci.localizedActionSetName, "SuperTuxKart");
    if (!XR_OK(xrCreateActionSet(inst, &asci, &x.set)))
        return;

    auto make = [&](XrAction& out, const char* name, XrActionType type)
    {
        XrActionCreateInfo ci = { XR_TYPE_ACTION_CREATE_INFO };
        ci.actionType = type;
        strcpy(ci.actionName, name);
        strcpy(ci.localizedActionName, name);
        ci.countSubactionPaths = NUM_HANDS;
        ci.subactionPaths = x.hand_path;
        XR_OK(xrCreateAction(x.set, &ci, &out));
    };
    make(x.grip_pose, "grip_pose", XR_ACTION_TYPE_POSE_INPUT);
    make(x.aim_pose, "aim_pose", XR_ACTION_TYPE_POSE_INPUT);
    make(x.trigger, "trigger", XR_ACTION_TYPE_FLOAT_INPUT);
    make(x.squeeze, "squeeze", XR_ACTION_TYPE_FLOAT_INPUT);
    make(x.stick, "thumbstick", XR_ACTION_TYPE_VECTOR2F_INPUT);
    make(x.primary, "primary", XR_ACTION_TYPE_BOOLEAN_INPUT);
    make(x.secondary, "secondary", XR_ACTION_TYPE_BOOLEAN_INPUT);
    make(x.stick_click, "thumbstick_click", XR_ACTION_TYPE_BOOLEAN_INPUT);
    make(x.menu, "menu", XR_ACTION_TYPE_BOOLEAN_INPUT);
    make(x.thumb_touch, "thumb_touch", XR_ACTION_TYPE_BOOLEAN_INPUT);
    make(x.trigger_touch, "trigger_touch", XR_ACTION_TYPE_BOOLEAN_INPUT);
    make(x.haptic, "haptic", XR_ACTION_TYPE_VIBRATION_OUTPUT);

    // ---- bindings for the controller families we support ---------------
    auto suggest = [&](const char* profile,
                       const std::vector<std::pair<XrAction, std::string> >& b)
    {
        std::vector<XrActionSuggestedBinding> sb;
        for (const auto& p : b)
        {
            XrActionSuggestedBinding s;
            s.action = p.first;
            s.binding = pathOf(inst, p.second);
            sb.push_back(s);
        }
        XrInteractionProfileSuggestedBinding spb =
            { XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING };
        spb.interactionProfile = pathOf(inst, profile);
        spb.suggestedBindings = sb.data();
        spb.countSuggestedBindings = (uint32_t)sb.size();
        if (XR_FAILED(xrSuggestInteractionProfileBindings(inst, &spb)))
            Log::info("VRInput", "Bindings for %s not accepted by this runtime",
                      profile);
    };
    auto touchLike = [&]()
    {
        std::vector<std::pair<XrAction, std::string> > b;
        for (const char* h : { "left", "right" })
        {
            const std::string base = std::string("/user/hand/") + h;
            b.push_back({ x.grip_pose, base + "/input/grip/pose" });
            b.push_back({ x.aim_pose, base + "/input/aim/pose" });
            b.push_back({ x.trigger, base + "/input/trigger/value" });
            b.push_back({ x.squeeze, base + "/input/squeeze/value" });
            b.push_back({ x.stick, base + "/input/thumbstick" });
            b.push_back({ x.stick_click, base + "/input/thumbstick/click" });
            b.push_back({ x.thumb_touch, base + "/input/thumbstick/touch" });
            b.push_back({ x.trigger_touch, base + "/input/trigger/touch" });
            b.push_back({ x.haptic, base + "/output/haptic" });
        }
        b.push_back({ x.primary, "/user/hand/left/input/x/click" });
        b.push_back({ x.secondary, "/user/hand/left/input/y/click" });
        b.push_back({ x.menu, "/user/hand/left/input/menu/click" });
        b.push_back({ x.primary, "/user/hand/right/input/a/click" });
        b.push_back({ x.secondary, "/user/hand/right/input/b/click" });
        return b;
    };
    suggest("/interaction_profiles/oculus/touch_controller", touchLike());
    if (vr->hasExtension("XR_BD_controller_interaction"))
        suggest("/interaction_profiles/bytedance/pico4_controller", touchLike());
    {
        std::vector<std::pair<XrAction, std::string> > b;
        for (const char* h : { "left", "right" })
        {
            const std::string base = std::string("/user/hand/") + h;
            b.push_back({ x.grip_pose, base + "/input/grip/pose" });
            b.push_back({ x.aim_pose, base + "/input/aim/pose" });
            b.push_back({ x.primary, base + "/input/select/click" });
            b.push_back({ x.menu, base + "/input/menu/click" });
            b.push_back({ x.haptic, base + "/output/haptic" });
        }
        suggest("/interaction_profiles/khr/simple_controller", b);
    }

    for (int h = 0; h < NUM_HANDS; h++)
    {
        XrActionSpaceCreateInfo si = { XR_TYPE_ACTION_SPACE_CREATE_INFO };
        si.poseInActionSpace.orientation.w = 1.0f;
        si.subactionPath = x.hand_path[h];
        si.action = x.grip_pose;
        XR_OK(xrCreateActionSpace(vr->getSession(), &si, &x.grip_space[h]));
        si.action = x.aim_pose;
        XR_OK(xrCreateActionSpace(vr->getSession(), &si, &x.aim_space[h]));
    }
    XrSessionActionSetsAttachInfo ai = { XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO };
    ai.countActionSets = 1;
    ai.actionSets = &x.set;
    XR_OK(xrAttachSessionActionSets(vr->getSession(), &ai));

    // ---- optional hand tracking (finger curl / controller free play) -----
    if (vr->hasExtension("XR_EXT_hand_tracking"))
    {
        xrGetInstanceProcAddr(inst, "xrCreateHandTrackerEXT",
            (PFN_xrVoidFunction*)&x.xrCreateHandTrackerEXT_);
        xrGetInstanceProcAddr(inst, "xrDestroyHandTrackerEXT",
            (PFN_xrVoidFunction*)&x.xrDestroyHandTrackerEXT_);
        xrGetInstanceProcAddr(inst, "xrLocateHandJointsEXT",
            (PFN_xrVoidFunction*)&x.xrLocateHandJointsEXT_);
        if (x.xrCreateHandTrackerEXT_ && x.xrLocateHandJointsEXT_)
        {
            x.hand_tracking = true;
            for (int h = 0; h < NUM_HANDS; h++)
            {
                XrHandTrackerCreateInfoEXT ci = { XR_TYPE_HAND_TRACKER_CREATE_INFO_EXT };
                ci.hand = h == HAND_LEFT ? XR_HAND_LEFT_EXT : XR_HAND_RIGHT_EXT;
                ci.handJointSet = XR_HAND_JOINT_SET_DEFAULT_EXT;
                if (XR_FAILED(x.xrCreateHandTrackerEXT_(vr->getSession(), &ci,
                                                        &x.tracker[h])))
                    x.hand_tracking = false;
            }
        }
    }
    Log::info("VRInput", "OpenXR input ready (hand tracking %s)",
              m_xr->hand_tracking ? "available" : "not available");
}   // createXr

// ----------------------------------------------------------------------------
void VRInput::destroyXr()
{
    if (!m_xr)
        return;
    for (int h = 0; h < NUM_HANDS; h++)
    {
        if (m_xr->tracker[h] && m_xr->xrDestroyHandTrackerEXT_)
            m_xr->xrDestroyHandTrackerEXT_(m_xr->tracker[h]);
        if (m_xr->grip_space[h]) xrDestroySpace(m_xr->grip_space[h]);
        if (m_xr->aim_space[h]) xrDestroySpace(m_xr->aim_space[h]);
    }
    if (m_xr->set) xrDestroyActionSet(m_xr->set);
    delete m_xr;
    m_xr = NULL;
}   // destroyXr

// ----------------------------------------------------------------------------
void VRInput::registerGamePad()
{
    if (!input_manager || !input_manager->getDeviceManager())
        return;
    DeviceManager* dm = input_manager->getDeviceManager();
    GamepadConfig* config = NULL;
    dm->getConfigForGamepad(m_gamepad_id, "OpenXR VR Controllers", &config);
    // A freshly created config has no axes; GamePadDevice would reject all
    // axis events otherwise.
    config->setNumberOfAxis(2);
    GamePadDevice* device = new GamePadDevice(m_gamepad_id,
        "OpenXR VR Controllers", 2 /* steer, throttle */, 8 /* buttons */, config);
    dm->addGamepad(device);
    // Solo play auto-joins the "latest used device": make it ours.
    dm->setLatestUsedDevice(device);
    // Quick starts (--no-start-screen / --race-now) assign "the default
    // gamepad" to player 1: make that our VR controllers unless the user
    // chose something explicitly.
    if (UserConfigParams::m_default_gamepad == -1 &&
        UserConfigParams::m_default_keyboard == -1)
        UserConfigParams::m_default_gamepad = (int)dm->getGamePadAmount() - 1;
    m_gamepad_ready = true;
}   // registerGamePad

// ----------------------------------------------------------------------------
void VRInput::dispatchAxis(int axis, int value)
{
    if (!m_gamepad_ready || m_last_axis[axis] == value)
        return;
    m_last_axis[axis] = value;
    input_manager->dispatchInput(Input::IT_STICKMOTION, m_gamepad_id, axis,
                                 Input::AD_NEUTRAL, value);
}   // dispatchAxis

void VRInput::dispatchButton(int button, bool down)
{
    if (!m_gamepad_ready || m_last_button[button] == down)
        return;
    m_last_button[button] = down;
    input_manager->dispatchInput(Input::IT_STICKBUTTON, m_gamepad_id, button,
                                 Input::AD_POSITIVE, down ? Input::MAX_VALUE : 0);
}   // dispatchButton

// ----------------------------------------------------------------------------
void VRInput::applyHaptic(int hand, float amplitude, float seconds,
                          float frequency)
{
    amplitude *= (float)UserConfigParams::m_vr_haptics * Tuning::HAPTIC_GAIN;
    if (amplitude <= 0.001f)
        return;
    amplitude = std::min(1.0f, amplitude);
    VRManager* vr = VRManager::get();
    if (!vr)
        return;
    if (!m_xr || !m_xr->haptic)
    {
        static int logged = 0;
        if (vr->isSim() && logged++ < 5)
            Log::info("VRInput", "haptic hand %d amp %.2f %.3fs", hand, amplitude, seconds);
        return;
    }
    XrHapticActionInfo hi = { XR_TYPE_HAPTIC_ACTION_INFO };
    hi.action = m_xr->haptic;
    hi.subactionPath = m_xr->hand_path[hand];
    XrHapticVibration v = { XR_TYPE_HAPTIC_VIBRATION };
    v.duration = (XrDuration)(seconds * 1e9);
    v.frequency = frequency > 0.0f ? frequency : XR_FREQUENCY_UNSPECIFIED;
    v.amplitude = amplitude;
    xrApplyHapticFeedback(vr->getSession(), &hi, (const XrHapticBaseHeader*)&v);
}   // applyHaptic

// ----------------------------------------------------------------------------
/** Joint angle based finger curl from OpenXR hand tracking. */
static float curlFrom(const XrHandJointLocationEXT* j, int a, int b, int c)
{
    auto v = [&](int i) { return vector3df(j[i].pose.position.x,
                                           j[i].pose.position.y,
                                           j[i].pose.position.z); };
    vector3df d1 = v(b) - v(a), d2 = v(c) - v(b);
    if (d1.getLengthSQ() < 1e-8f || d2.getLengthSQ() < 1e-8f)
        return 0.0f;
    d1.normalize();
    d2.normalize();
    const float ang = acosf(std::max(-1.0f, std::min(1.0f, d1.dotProduct(d2))));
    return std::max(0.0f, std::min(1.0f, ang / 1.6f));
}

void VRInput::syncXr(float dt)
{
    VRManager* vr = VRManager::get();
    if (!m_xr || !m_xr->set || !vr->isSessionFocused())
    {
        for (int h = 0; h < NUM_HANDS; h++)
        {
            m_hands[h].tracked = false;
            m_buttons[h] = Buttons();
        }
        return;
    }
    XrSession session = vr->getSession();
    XrActiveActionSet active = { m_xr->set, XR_NULL_PATH };
    XrActionsSyncInfo sync = { XR_TYPE_ACTIONS_SYNC_INFO };
    sync.countActiveActionSets = 1;
    sync.activeActionSets = &active;
    if (XR_FAILED(xrSyncActions(session, &sync)))
        return;

    auto getF = [&](XrAction a, int h) -> float
    {
        XrActionStateGetInfo gi = { XR_TYPE_ACTION_STATE_GET_INFO };
        gi.action = a;
        gi.subactionPath = m_xr->hand_path[h];
        XrActionStateFloat st = { XR_TYPE_ACTION_STATE_FLOAT };
        return XR_SUCCEEDED(xrGetActionStateFloat(session, &gi, &st)) && st.isActive
               ? st.currentState : 0.0f;
    };
    auto getB = [&](XrAction a, int h) -> bool
    {
        XrActionStateGetInfo gi = { XR_TYPE_ACTION_STATE_GET_INFO };
        gi.action = a;
        gi.subactionPath = m_xr->hand_path[h];
        XrActionStateBoolean st = { XR_TYPE_ACTION_STATE_BOOLEAN };
        return XR_SUCCEEDED(xrGetActionStateBoolean(session, &gi, &st)) &&
               st.isActive && st.currentState == XR_TRUE;
    };

    for (int h = 0; h < NUM_HANDS; h++)
    {
        Buttons& b = m_buttons[h];
        b.trigger = getF(m_xr->trigger, h);
        b.squeeze = getF(m_xr->squeeze, h);
        XrActionStateGetInfo gi = { XR_TYPE_ACTION_STATE_GET_INFO };
        gi.action = m_xr->stick;
        gi.subactionPath = m_xr->hand_path[h];
        XrActionStateVector2f sv = { XR_TYPE_ACTION_STATE_VECTOR2F };
        if (XR_SUCCEEDED(xrGetActionStateVector2f(session, &gi, &sv)) && sv.isActive)
        {
            b.stick_x = sv.currentState.x;
            b.stick_y = sv.currentState.y;
        }
        else
            b.stick_x = b.stick_y = 0.0f;
        b.primary = getB(m_xr->primary, h);
        b.secondary = getB(m_xr->secondary, h);
        b.stick_click = getB(m_xr->stick_click, h);
        b.menu = getB(m_xr->menu, h);

        HandState& hs = m_hands[h];
        hs.grip = b.squeeze;
        hs.trigger = b.trigger;
        hs.thumb_touch = getB(m_xr->thumb_touch, h) || b.primary || b.secondary;
        hs.index_touch = getB(m_xr->trigger_touch, h) || b.trigger > 0.05f;

        // poses
        hs.tracked = false;
        XrSpaceLocation loc = { XR_TYPE_SPACE_LOCATION };
        if (XR_SUCCEEDED(xrLocateSpace(m_xr->grip_space[h], vr->getLocalSpace(),
                vr->getDisplayTime(), &loc)) &&
            (loc.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) &&
            (loc.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT))
        {
            hs.seat = vr->toSeatSpace(Pose::fromXr(loc.pose));
            hs.tracked = true;
        }
        XrSpaceLocation aloc = { XR_TYPE_SPACE_LOCATION };
        m_xr->aim_valid[h] = XR_SUCCEEDED(xrLocateSpace(m_xr->aim_space[h],
            vr->getLocalSpace(), vr->getDisplayTime(), &aloc)) &&
            (aloc.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) &&
            (aloc.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT);
        if (m_xr->aim_valid[h])
            m_xr->aim_pose_xr[h] = aloc.pose;

        // finger curl: from capacitive controls (thumb / index) and grip
        const float grip = hs.grip;
        hs.curl[0] = hs.thumb_touch ? 0.55f : 0.0f;
        hs.curl[1] = std::max(hs.trigger, hs.index_touch ? 0.3f : 0.0f);
        hs.curl[2] = hs.curl[3] = hs.curl[4] = grip;

        // OpenXR hand tracking overrides the curl and, when no controller is
        // held, also provides the hand pose.
        if (m_xr->hand_tracking && m_xr->tracker[h])
        {
            XrHandJointLocationEXT joints[XR_HAND_JOINT_COUNT_EXT];
            XrHandJointsLocateInfoEXT li = { XR_TYPE_HAND_JOINTS_LOCATE_INFO_EXT };
            li.baseSpace = vr->getLocalSpace();
            li.time = vr->getDisplayTime();
            XrHandJointLocationsEXT out = { XR_TYPE_HAND_JOINT_LOCATIONS_EXT };
            out.jointCount = XR_HAND_JOINT_COUNT_EXT;
            out.jointLocations = joints;
            if (XR_SUCCEEDED(m_xr->xrLocateHandJointsEXT_(m_xr->tracker[h], &li, &out)) &&
                out.isActive)
            {
                hs.curl[0] = curlFrom(joints, XR_HAND_JOINT_THUMB_PROXIMAL_EXT,
                    XR_HAND_JOINT_THUMB_DISTAL_EXT, XR_HAND_JOINT_THUMB_TIP_EXT);
                hs.curl[1] = curlFrom(joints, XR_HAND_JOINT_INDEX_PROXIMAL_EXT,
                    XR_HAND_JOINT_INDEX_INTERMEDIATE_EXT, XR_HAND_JOINT_INDEX_TIP_EXT);
                hs.curl[2] = curlFrom(joints, XR_HAND_JOINT_MIDDLE_PROXIMAL_EXT,
                    XR_HAND_JOINT_MIDDLE_INTERMEDIATE_EXT, XR_HAND_JOINT_MIDDLE_TIP_EXT);
                hs.curl[3] = curlFrom(joints, XR_HAND_JOINT_RING_PROXIMAL_EXT,
                    XR_HAND_JOINT_RING_INTERMEDIATE_EXT, XR_HAND_JOINT_RING_TIP_EXT);
                hs.curl[4] = curlFrom(joints, XR_HAND_JOINT_LITTLE_PROXIMAL_EXT,
                    XR_HAND_JOINT_LITTLE_INTERMEDIATE_EXT, XR_HAND_JOINT_LITTLE_TIP_EXT);
                if (!hs.tracked &&
                    (joints[XR_HAND_JOINT_PALM_EXT].locationFlags &
                     XR_SPACE_LOCATION_POSITION_VALID_BIT))
                {
                    hs.seat = vr->toSeatSpace(
                        Pose::fromXr(joints[XR_HAND_JOINT_PALM_EXT].pose));
                    hs.tracked = true;
                    // a closed fist grabs the wheel when no controller is held
                    hs.grip = (hs.curl[2] + hs.curl[3] + hs.curl[4]) / 3.0f;
                    hs.trigger = hs.curl[1];
                }
            }
        }
    }
}   // syncXr

// ----------------------------------------------------------------------------
void VRInput::updateSim(float dt)
{
    VRManager* vr = VRManager::get();
    VRWheel* wheel = VRWheel::get();
    // Simulated hands holding the wheel. Scripts for tests:
    //   STK_VR_SIM_WHEEL=<deg>  grab, then turn that far clockwise
    //   STK_VR_SIM_WHEEL_BACK=<s>  bring the hands back to straight then
    //   STK_VR_SIM_DRIFT=1      hold drift (X) for half of every 3 s
    //   STK_VR_SIM_HORN=1       right hand taps the horn pad every 2 s
    //   STK_VR_SIM_DRIVE=1      accelerate
    //   STK_VR_SIM_STICK=<x>    left thumbstick X
    //   STK_VR_SIM_FIRE=1       tap fire every couple of seconds
    //   STK_VR_SIM_PAUSE=<s>    press pause after that many seconds
    static float race_time = 0.0f;
    const bool in_wheel = wheel && wheel->isValid();
    if (in_wheel && !UIQuad::isMenuVisible())
        race_time += dt;
    const float t = (float)vr->getFrameCounter() / 60.0f;
    const char* turn_env = getenv("STK_VR_SIM_WHEEL");
    float turn = turn_env ? (float)atof(turn_env) *
        std::max(0.0f, std::min(1.0f, race_time - 2.0f)) : 0.0f;
    if (const char* back = getenv("STK_VR_SIM_WHEEL_BACK"))
        turn *= 1.0f - std::max(0.0f, std::min(1.0f,
                            race_time - (float)atof(back)));
    for (int s = 0; s < NUM_HANDS; s++)
    {
        HandState& h = m_hands[s];
        h.tracked = true;
        const float side = s == HAND_LEFT ? -1.0f : 1.0f;
        h.seat = Pose();
        h.seat.pos = in_wheel ?
            wheel->rimPoint((s == HAND_LEFT ? 180.0f : 0.0f) - turn) :
            vector3df(side * 0.17f, -0.30f, 0.40f);
        h.seat.fwd = vector3df(side * -0.1f, -0.25f, 1.0f);
        h.seat.fwd.normalize();
        h.seat.right = vector3df(0, 1, 0).crossProduct(h.seat.fwd);
        h.seat.right.normalize();
        h.seat.up = h.seat.fwd.crossProduct(h.seat.right);
        h.grip = (turn_env && race_time < 1.0f) || getenv("STK_VR_SIM_STICK") ? 0.0f : 0.8f;
        h.trigger = s == HAND_RIGHT ? 0.5f + 0.5f * sinf(t) : 0.0f;
        if (getenv("STK_VR_SIM_HORN") && s == HAND_RIGHT && in_wheel &&
            fmodf(race_time, 2.0f) > 1.5f)
        {
            h.seat.pos = wheel->hornPoint();
            h.grip = 0.0f;
        }
        for (int f = 0; f < 5; f++)
            h.curl[f] = f == 1 ? h.trigger : h.grip;
        m_buttons[s] = Buttons();
        m_buttons[s].squeeze = h.grip;
    }
    // They go through the very same virtual gamepad as real controllers.
    if (getenv("STK_VR_SIM_DRIVE"))
        m_buttons[HAND_RIGHT].trigger = 1.0f;
    if (getenv("STK_VR_SIM_DRIFT"))
        m_buttons[HAND_LEFT].primary = fmodf(race_time, 3.0f) < 1.5f;
    if (const char* stick = getenv("STK_VR_SIM_STICK"))
        m_buttons[HAND_LEFT].stick_x = race_time > 2.0f ? (float)atof(stick) : 0.0f;
    if (getenv("STK_VR_SIM_FIRE"))
        m_buttons[HAND_RIGHT].primary = fmodf(t, 2.0f) < 0.3f;
    if (const char* pause = getenv("STK_VR_SIM_PAUSE"))
    {
        const float at = (float)atof(pause);
        static bool pressed = false;
        if (race_time > at && !pressed)
        {
            m_buttons[HAND_LEFT].menu = true;
            static int frames = 0;
            pressed = ++frames > 3;
        }
    }
}   // updateSim

// ----------------------------------------------------------------------------
void VRInput::inject(float dt)
{
    VRManager* vr = VRManager::get();
    VRCamera* cam = VRCamera::get();
    const bool menu = UIQuad::isMenuVisible();
    const Buttons& L = m_buttons[HAND_LEFT];
    const Buttons& R = m_buttons[HAND_RIGHT];
    const int recenter = UserConfigParams::m_vr_recenter_button;
    const bool wheel_mode = UserConfigParams::m_vr_steering_mode == 0;

    // ---- recentre: hold a stick click (or the menu button) -------------
    const bool recenter_down = recenter == 0 ? L.stick_click :
                               (recenter == 1 ? R.stick_click : L.menu);
    if (recenter_down)
    {
        m_recenter_hold += dt;
        if (m_recenter_hold > 0.8f && m_recenter_hold - dt <= 0.8f)
        {
            vr->requestRecenter();
            applyHaptic(HAND_LEFT, 0.5f, 0.1f);
            applyHaptic(HAND_RIGHT, 0.5f, 0.1f);
        }
    }
    else
        m_recenter_hold = 0.0f;

    if (menu)
    {
        // Menu navigation through the same virtual gamepad: stick = d-pad,
        // A / trigger = select, B = cancel. The laser pointer works too.
        const float nx = std::fabs(L.stick_x) > std::fabs(R.stick_x) ? L.stick_x : R.stick_x;
        const float ny = std::fabs(L.stick_y) > std::fabs(R.stick_y) ? L.stick_y : R.stick_y;
        dispatchAxis(0, (int)(nx * Input::MAX_VALUE * 0.9f));
        dispatchAxis(1, (int)(-ny * Input::MAX_VALUE * 0.9f));
        for (int i = 0; i < 6; i++)
            dispatchButton(i, false);
        dispatchButton(6, R.primary || R.trigger > 0.8f);
        dispatchButton(7, R.secondary || L.secondary);
        m_look_back_button = false;
        m_rear_fire_armed = false;
        return;
    }
    dispatchButton(6, false);
    dispatchButton(7, false);

    // ---- steering --------------------------------------------------------
    // Both sources use "positive = right"; the wheel wins while it is held
    // or still turned, the left thumbstick steers otherwise.
    float steer = std::fabs(L.stick_x) > 0.12f ? L.stick_x : 0.0f;
    VRWheel* wheel = VRWheel::get();
    if (wheel_mode && wheel &&
        (wheel->isAnyHandGrabbing() || std::fabs(wheel->getSteer()) > 0.02f))
        steer = wheel->getSteer();
    dispatchAxis(0, (int)(std::max(-1.0f, std::min(1.0f, steer)) * (Input::MAX_VALUE - 1)));

    // accelerate (right trigger) / brake (left trigger); one shared axis:
    // negative = accelerate, positive = brake
    float throttle = R.trigger - L.trigger;
    if (std::fabs(throttle) < 0.03f) throttle = 0.0f;
    dispatchAxis(1, (int)(-throttle * (Input::MAX_VALUE - 1)));

    // ---- buttons ---------------------------------------------------------
    const bool grips = L.squeeze > Tuning::GRAB_ON || R.squeeze > Tuning::GRAB_ON;
    dispatchButton(0, R.primary);                                  // fire
    dispatchButton(1, R.secondary);                                // nitro
    dispatchButton(2, L.primary || (!wheel_mode && grips));        // drift
    dispatchButton(3, L.secondary);                                // rescue
    dispatchButton(5, L.menu && recenter != 2);                    // pause

    // ---- look back --------------------------------------------------------
    // Dedicated button: the only thing that turns the rendered view around.
    const bool look_stick = recenter == 1 ? L.stick_click : R.stick_click;
    m_look_back_button = look_stick;
    // Physical look-back: with the head turned past the configured yaw, the
    // standard look_back control is asserted so the server and vanilla
    // clients fire the item backwards exactly as for a gamepad, while the
    // camera keeps following the real head (no 180 degree flip).
    m_rear_fire_armed = cam && cam->isHeadLookingBack();
    dispatchButton(4, m_look_back_button || m_rear_fire_armed);
}   // inject

// ----------------------------------------------------------------------------
static vector3df rotateByQuat(const XrQuaternionf& q, const vector3df& v)
{
    const float tx = 2.0f * (q.y * v.Z - q.z * v.Y);
    const float ty = 2.0f * (q.z * v.X - q.x * v.Z);
    const float tz = 2.0f * (q.x * v.Y - q.y * v.X);
    return vector3df(v.X + q.w * tx + (q.y * tz - q.z * ty),
                     v.Y + q.w * ty + (q.z * tx - q.x * tz),
                     v.Z + q.w * tz + (q.x * ty - q.y * tx));
}

/** Laser pointer: the right (else left) controller ray against the GUI quad
 *  becomes mouse motion/clicks for STK's unmodified menus. */
void VRInput::updatePointer(float dt)
{
    VRManager* vr = VRManager::get();
    if (!m_xr || !UIQuad::isMenuVisible())
    {
        m_pointer_down = false;
        return;
    }
    XrPosef quad;
    float qw = 0, qh = 0;
    if (!vr->getGUIQuad(quad, qw, qh))
        return;
    int hand = m_xr->aim_valid[HAND_RIGHT] ? HAND_RIGHT : HAND_LEFT;
    if (!m_xr->aim_valid[hand])
        return;
    const XrPosef& aim = m_xr->aim_pose_xr[hand];
    const vector3df o(aim.position.x, aim.position.y, aim.position.z);
    const vector3df d = rotateByQuat(aim.orientation, vector3df(0, 0, -1));
    const vector3df n = rotateByQuat(quad.orientation, vector3df(0, 0, 1));
    const vector3df p0(quad.position.x, quad.position.y, quad.position.z);
    const float denom = d.dotProduct(n);
    if (std::fabs(denom) < 1e-4f)
        return;
    const float t = (p0 - o).dotProduct(n) / denom;
    if (t < 0.0f)
        return;
    const vector3df hit = o + d * t - p0;
    const float u = hit.dotProduct(rotateByQuat(quad.orientation, vector3df(1, 0, 0))) / qw + 0.5f;
    const float v = hit.dotProduct(rotateByQuat(quad.orientation, vector3df(0, 1, 0))) / qh + 0.5f;
    if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f)
        return;
    const irr::core::dimension2du size = irr_driver->getActualScreenSize();
    const int px = (int)(u * size.Width), py = (int)((1.0f - v) * size.Height);

    irr::IrrlichtDevice* dev = irr_driver->getDevice();
    if (!dev)
        return;
    dev->getCursorControl()->setPosition(px, py);
    const bool down = m_buttons[hand].trigger > 0.7f;
    irr::SEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.EventType = irr::EET_MOUSE_INPUT_EVENT;
    ev.MouseInput.X = px;
    ev.MouseInput.Y = py;
    ev.MouseInput.ButtonStates = down ? irr::EMBSM_LEFT : 0;
    ev.MouseInput.Event = irr::EMIE_MOUSE_MOVED;
    dev->postEventFromUser(ev);
    if (down != m_pointer_down)
    {
        ev.MouseInput.Event = down ? irr::EMIE_LMOUSE_PRESSED_DOWN
                                   : irr::EMIE_LMOUSE_LEFT_UP;
        dev->postEventFromUser(ev);
        m_pointer_down = down;
        applyHaptic(hand, 0.25f, 0.03f);
    }
}   // updatePointer

// ----------------------------------------------------------------------------
void VRInput::update(float dt)
{
    VRManager* vr = VRManager::get();
    if (!vr)
        return;
    if (!m_gamepad_ready)
        registerGamePad();      // input manager may not have existed earlier
    if (vr->isSim())
        updateSim(dt);
    else
        syncXr(dt);
    inject(dt);
    updatePointer(dt);

    // Developer trace of what the *game* sees (read only), once a second.
    static const bool trace = getenv("STK_VR_DEBUG_INPUT") != NULL;
    static float acc = 0.0f;
    acc += dt;
    if (trace && acc > 1.0f && VRCamera::get() && VRCamera::get()->getKart())
    {
        acc = 0.0f;
        const KartControl& c = VRCamera::get()->getKart()->getControls();
        Log::info("VRInput", "kart controls: steer %.2f accel %.2f brake %d fire %d "
            "look_back %d | head yaw %.0f armed %d dedicated %d speed %.1f",
            c.getSteer(), c.getAccel(), (int)c.getBrake(), (int)c.getFire(),
            (int)c.getLookBack(), VRCamera::get()->getHeadYawDeg(),
            (int)m_rear_fire_armed, (int)m_look_back_button,
            VRCamera::get()->getSpeed());
        if (VRWheel::get())
            Log::info("VRInput", "wheel: angle %.0f out %.2f grab %d %d "
                "hand R (%.2f %.2f %.2f)", VRWheel::get()->getAngleDeg(),
                VRWheel::get()->getSteer(), (int)VRWheel::get()->isGrabbed(0),
                (int)VRWheel::get()->isGrabbed(1), m_hands[1].seat.pos.X,
                m_hands[1].seat.pos.Y, m_hands[1].seat.pos.Z);
    }
}   // update

}   // namespace VR

#endif   // ENABLE_OPENXR
