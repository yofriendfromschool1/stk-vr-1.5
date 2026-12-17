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

#include "vr/vr_manager.hpp"
#include "utils/string_utils.hpp"
#include "vr/vr_pointer.hpp"
#include "graphics/irr_driver.hpp"

#include "config/user_config.hpp"
#include "graphics/gl_headers.hpp"
#include "utils/log.hpp"
#include "vr/vr_gl.hpp"
#include "vr/vr_gl_state.hpp"
#include "vr/vr_hud.hpp"
#include "vr/vr_keyboard.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace VR
{
VRManager* VRManager::s_instance = NULL;
bool VRManager::s_force_gl_layers = false;

static const float PI_F = 3.14159265358979f;
static const int64_t SRGB8_ALPHA8 = 0x8C43, RGBA8 = 0x8058;

/** The menu picture's size: the window's, shrunk to fit 1920x1080 and rounded
 *  down to even numbers. */
static void getMenuSize(unsigned w, unsigned h, unsigned& out_w,
                        unsigned& out_h)
{
    const float s = std::min(1.0f, std::min(1920.0f / w, 1080.0f / h));
    out_w = std::max(2u, (unsigned)(w * s + 0.5f) & ~1u);
    out_h = std::max(2u, (unsigned)(h * s + 0.5f) & ~1u);
}   // getMenuSize

#define XR_CHECK(call) check_xr((call), #call)
static bool check_xr(XrResult r, const char* what)
{
    if (XR_SUCCEEDED(r))
        return true;
    Log::warn("VR", "%s failed (XrResult %d)", what, (int)r);
    return false;
}   // check_xr

// ----------------------------------------------------------------------------
Pose Pose::fromXr(const XrPosef& p)
{
    // Rotate the basis vectors by the quaternion in OpenXR's right handed
    // space, then mirror Z to land in STK's left handed space.
    const float x = p.orientation.x, y = p.orientation.y,
                z = p.orientation.z, w = p.orientation.w;
    auto rot = [&](float vx, float vy, float vz) -> irr::core::vector3df
    {
        // v' = v + 2w(q x v) + 2 q x (q x v)
        float tx = 2.0f * (y * vz - z * vy);
        float ty = 2.0f * (z * vx - x * vz);
        float tz = 2.0f * (x * vy - y * vx);
        float rx = vx + w * tx + (y * tz - z * ty);
        float ry = vy + w * ty + (z * tx - x * tz);
        float rz = vz + w * tz + (x * ty - y * tx);
        return irr::core::vector3df(rx, ry, -rz);
    };
    Pose out;
    out.pos = irr::core::vector3df(p.position.x, p.position.y, -p.position.z);
    out.right = rot(1, 0, 0);
    out.up = rot(0, 1, 0);
    out.fwd = rot(0, 0, -1);
    return out;
}   // fromXr

// ----------------------------------------------------------------------------
VRManager::VRManager()
{
    memset(&m_ui_pose, 0, sizeof(m_ui_pose));
    m_ui_pose.orientation.w = 1.0f;
    m_hud_pose = m_ui_pose;
    m_gl_layers = s_force_gl_layers;
    if (m_gl_layers)
        Log::info("VR", "--vr-gl-layers: menus, HUD, keyboard and pointers "
                        "are drawn into the eye images");
}   // VRManager

// ----------------------------------------------------------------------------
VRManager::~VRManager()
{
    for (int i = 0; i < NUM_EYES; i++)
        destroySwapchain(m_eye[i]);
    destroySwapchain(m_ui);
    destroySwapchain(m_hud);
    destroySwapchain(m_kb);
    for (int i = 0; i < NUM_EYES; i++)
        destroySwapchain(m_overlay[i]);
    if (m_sim)
        return;
    if (m_view_space) xrDestroySpace(m_view_space);
    if (m_local_space) xrDestroySpace(m_local_space);
    if (m_session) xrDestroySession(m_session);
    if (m_instance) xrDestroyInstance(m_instance);
}   // ~VRManager

// ----------------------------------------------------------------------------
bool VRManager::create()
{
    if (s_instance)
        return true;
    VRManager* mgr = new VRManager();
    if (!mgr->initInstance() || !mgr->initSession())
    {
        delete mgr;
        Log::warn("VR", "OpenXR is not available, running on the flat screen");
        return false;
    }
    s_instance = mgr;
    Log::info("VR", "OpenXR session created (runtime: %s)",
              mgr->m_runtime_name.c_str());
    return true;
}   // create

// ----------------------------------------------------------------------------
bool VRManager::createSim()
{
    if (s_instance)
        return true;
    VRManager* mgr = new VRManager();
    if (!mgr->initSim())
    {
        delete mgr;
        return false;
    }
    s_instance = mgr;
    Log::info("VR", "Headset simulation active (--vr-sim)");
    return true;
}   // createSim

// ----------------------------------------------------------------------------
void VRManager::destroy()
{
    delete s_instance;
    s_instance = NULL;
}   // destroy

// ----------------------------------------------------------------------------
bool VRManager::initInstance()
{
    m_platform = Platform::create();
    if (!m_platform->initLoader())
        return false;

    std::vector<const char*> exts = m_platform->getRequiredExtensions();

    // Make sure the runtime supports what we need before asking for it.
    uint32_t count = 0;
    if (!XR_CHECK(xrEnumerateInstanceExtensionProperties(NULL, 0, &count, NULL)))
        return false;
    std::vector<XrExtensionProperties> props(count,
        { XR_TYPE_EXTENSION_PROPERTIES });
    xrEnumerateInstanceExtensionProperties(NULL, count, &count, props.data());
    for (const char* wanted : exts)
    {
        bool found = false;
        for (auto& p : props)
            found |= strcmp(p.extensionName, wanted) == 0;
        if (!found)
        {
            Log::warn("VR", "Runtime lacks extension %s", wanted);
            return false;
        }
    }

    // Optional extensions: hand tracking (finger curl) and the PICO 4
    // controller profile. Enabled only when the runtime offers them.
    for (const char* optional : { "XR_EXT_hand_tracking",
                                  "XR_BD_controller_interaction" })
    {
        for (auto& p : props)
            if (strcmp(p.extensionName, optional) == 0)
            {
                exts.push_back(optional);
                break;
            }
    }
    for (const char* e : exts)
        m_enabled_extensions.push_back(e);

    XrInstanceCreateInfo info = { XR_TYPE_INSTANCE_CREATE_INFO };
    info.next = m_platform->createInstanceNextChain();
    strncpy(info.applicationInfo.applicationName, "SuperTuxKart",
            XR_MAX_APPLICATION_NAME_SIZE - 1);
    info.applicationInfo.applicationVersion = 15;
    strncpy(info.applicationInfo.engineName, "STK-Antarctica",
            XR_MAX_ENGINE_NAME_SIZE - 1);
    info.applicationInfo.engineVersion = 15;
    info.applicationInfo.apiVersion = XR_API_VERSION_1_0;
    info.enabledExtensionCount = (uint32_t)exts.size();
    info.enabledExtensionNames = exts.data();
    if (!XR_CHECK(xrCreateInstance(&info, &m_instance)))
        return false;

    XrInstanceProperties ip = { XR_TYPE_INSTANCE_PROPERTIES };
    if (XR_SUCCEEDED(xrGetInstanceProperties(m_instance, &ip)))
        m_runtime_name = ip.runtimeName;

    XrSystemGetInfo sys = { XR_TYPE_SYSTEM_GET_INFO };
    sys.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    if (!XR_CHECK(xrGetSystem(m_instance, &sys, &m_system)))
        return false;   // typically: no headset connected
    return m_platform->checkGraphicsRequirements(m_instance, m_system);
}   // initInstance

// ----------------------------------------------------------------------------
bool VRManager::initSession()
{
    uint32_t vcount = 0;
    if (!XR_CHECK(xrEnumerateViewConfigurations(m_instance, m_system, 0,
                                                &vcount, NULL)))
        return false;
    uint32_t n = 0;
    xrEnumerateViewConfigurationViews(m_instance, m_system,
        XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &n, NULL);
    if (n != NUM_EYES)
        return false;
    std::vector<XrViewConfigurationView> views(n,
        { XR_TYPE_VIEW_CONFIGURATION_VIEW });
    xrEnumerateViewConfigurationViews(m_instance, m_system,
        XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, n, &n, views.data());

    const void* binding = m_platform->getGraphicsBinding();
    if (!binding)
        return false;
    XrSessionCreateInfo sci = { XR_TYPE_SESSION_CREATE_INFO };
    sci.next = binding;
    sci.systemId = m_system;
    if (!XR_CHECK(xrCreateSession(m_instance, &sci, &m_session)))
        return false;

    XrReferenceSpaceCreateInfo rs = { XR_TYPE_REFERENCE_SPACE_CREATE_INFO };
    rs.poseInReferenceSpace.orientation.w = 1.0f;
    rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    if (!XR_CHECK(xrCreateReferenceSpace(m_session, &rs, &m_local_space)))
        return false;
    rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    if (!XR_CHECK(xrCreateReferenceSpace(m_session, &rs, &m_view_space)))
        return false;

    uint32_t fcount = 0;
    xrEnumerateSwapchainFormats(m_session, 0, &fcount, NULL);
    std::vector<int64_t> formats(fcount);
    xrEnumerateSwapchainFormats(m_session, fcount, &fcount, formats.data());
    if (!m_platform->selectSwapchainFormat(formats, m_swapchain_format))
    {
        Log::warn("VR", "No usable swapchain format");
        return false;
    }

    // Resolution: runtime recommendation. Standalone gets a lower default so
    // frame times stay inside the mobile budget.
#ifdef ANDROID
    const float scale = 0.85f;
#else
    const float scale = 1.0f;
#endif
    for (int i = 0; i < NUM_EYES; i++)
    {
        uint32_t w = (uint32_t)(views[i].recommendedImageRectWidth * scale);
        uint32_t h = (uint32_t)(views[i].recommendedImageRectHeight * scale);
        w &= ~1u;
        h &= ~1u;
        if (!createSwapchain(m_eye[i], w, h, true, "eye"))
            return false;
    }
    createPanelSwapchains();
    return true;
}   // initSession

// ----------------------------------------------------------------------------
/** Menus, HUD, keyboard and pointers, made before the first frame so that a
 *  runtime which can't have them is found out before anything is shown. The
 *  first failure switches to single layer mode; a changed window size makes
 *  the menu's anew later. */
void VRManager::createPanelSwapchains()
{
    auto make = [this](Swapchain& sc, unsigned w, unsigned h, const char* name)
    {
        if (!m_gl_layers && w && h)
            createSwapchain(sc, w, h, false, name);
    };
    const irr::core::dimension2du win = irr_driver->getActualScreenSize();
    unsigned w = 0, h = 0;
    if (win.Width && win.Height)
        getMenuSize(win.Width, win.Height, w, h);
    make(m_ui, w, h, "gui");
    make(m_hud, Tuning::HUD_PANEL_W, Tuning::HUD_PANEL_H, "hud");
    make(m_kb, VRKeyboard::WIDTH, VRKeyboard::HEIGHT, "keyboard");
    for (int i = 0; i < NUM_EYES; i++)
    {
        getOverlaySize(i, w, h);
        make(m_overlay[i], w, h, "pointer");
    }
    if (m_gl_layers)
        dropNativePanels();
}   // createPanelSwapchains

// ----------------------------------------------------------------------------
/** Single layer mode: discards panel swapchains made before the switch. They
 *  come back as local textures when next drawn. */
void VRManager::dropNativePanels()
{
    for (Swapchain* sc : { &m_ui, &m_hud, &m_kb, &m_overlay[0], &m_overlay[1] })
        if (sc->handle)
            destroySwapchain(*sc);
}   // dropNativePanels

// ----------------------------------------------------------------------------
/** Thin lines and a dot: three quarters of the eye resolution is enough. */
void VRManager::getOverlaySize(int eye, unsigned& w, unsigned& h) const
{
    w = (m_eye[eye].width * 3 / 4) & ~1u;
    h = (m_eye[eye].height * 3 / 4) & ~1u;
}   // getOverlaySize

// ----------------------------------------------------------------------------
/** Attaches the depth buffer shared by a swapchain's framebuffers (creating it
 *  for the first) to the bound framebuffer: 24 bit, or 16 bit where the driver
 *  does not accept that. */
static void attachDepth(unsigned& rb, unsigned w, unsigned h)
{
    const bool create = rb == 0;
    if (create)
        glGenRenderbuffers(1, &rb);
    static const GLenum formats[2] = { GL_DEPTH_COMPONENT24,
                                       GL_DEPTH_COMPONENT16 };
    for (int i = 0; i < 2; i++)
    {
        if (create)
        {
            glBindRenderbuffer(GL_RENDERBUFFER, rb);
            glRenderbufferStorage(GL_RENDERBUFFER, formats[i], w, h);
            glBindRenderbuffer(GL_RENDERBUFFER, 0);
        }
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                  GL_RENDERBUFFER, rb);
        if (!create || glCheckFramebufferStatus(GL_FRAMEBUFFER) ==
                       GL_FRAMEBUFFER_COMPLETE)
            return;
    }
}   // attachDepth

// ----------------------------------------------------------------------------
/** A GL texture and framebuffer standing in for a swapchain: the simulated
 *  headset's, and the panels of single layer mode. The size is remembered even
 *  if the framebuffer is incomplete, so that nothing retries every frame. */
bool VRManager::createLocalSurface(Swapchain& sc, uint32_t w, uint32_t h,
                                   bool with_depth, const char* name)
{
    GLint prev_fbo = 0, prev_tex = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_fbo);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    // the swapchains' own format, so that colours go through the same
    glTexImage2D(GL_TEXTURE_2D, 0, (GLint)m_swapchain_format, w, h, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
    sc.width = w;
    sc.height = h;
    sc.images.push_back(tex);
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                           GL_TEXTURE_2D, tex, 0);
    if (with_depth)
        attachDepth(sc.depth_rb, w, h);
    const bool complete = GL::checkFramebuffer(name, w, h);
    if (complete)
        sc.fbos.push_back(fbo);
    else
        glDeleteFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prev_fbo);
    return complete;
}   // createLocalSurface

// ----------------------------------------------------------------------------
bool VRManager::createSwapchain(Swapchain& sc, uint32_t w, uint32_t h,
                                bool with_depth, const char* name)
{
    const bool is_eye = &sc == &m_eye[0] || &sc == &m_eye[1];
    if (!is_eye && m_gl_layers)
        sc.use_gl_fallback = true;
    if (m_sim || sc.use_gl_fallback)
        return createLocalSurface(sc, w, h, with_depth, name);

    XrSwapchainCreateInfo ci = { XR_TYPE_SWAPCHAIN_CREATE_INFO };
    ci.usageFlags = XR_SWAPCHAIN_USAGE_SAMPLED_BIT |
                    XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
    ci.format = m_swapchain_format;
    ci.sampleCount = 1;
    ci.width = w;
    ci.height = h;
    ci.faceCount = 1;
    ci.arraySize = 1;
    ci.mipCount = 1;
    const XrResult result = xrCreateSwapchain(m_session, &ci, &sc.handle);
    if (XR_FAILED(result))
    {
        Log::warn("VR", "xrCreateSwapchain failed for '%s': %ux%u, format "
                  "%d, usageFlags 0x%x, XrResult %d", name, w, h,
                  (int)ci.format, (unsigned)ci.usageFlags, (int)result);
        sc.handle = XR_NULL_HANDLE;
        if (is_eye)
            return false;
        Log::warn("VR", "Drawing menus, HUD, keyboard and pointers into the "
                        "eye images from now on");
        m_gl_layers = true;
        sc.use_gl_fallback = true;
        return createLocalSurface(sc, w, h, with_depth, name);
    }
    sc.width = w;
    sc.height = h;
    sc.images = m_platform->enumerateImages(sc.handle);

    for (uint32_t tex : sc.images)
    {
        GLuint fbo = 0;
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_2D, tex, 0);
        if (with_depth)
            attachDepth(sc.depth_rb, w, h);
        GL::checkFramebuffer(name, w, h);
        sc.fbos.push_back(fbo);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    Log::info("VR", "Created %s swapchain %ux%u (%u images)", name, w, h,
              (unsigned)sc.images.size());
    return true;
}   // createSwapchain

// ----------------------------------------------------------------------------
void VRManager::destroySwapchain(Swapchain& sc)
{
    if (!sc.fbos.empty())
        glDeleteFramebuffers((GLsizei)sc.fbos.size(), sc.fbos.data());
    if (sc.depth_rb)
        glDeleteRenderbuffers(1, &sc.depth_rb);
    if (m_sim || sc.use_gl_fallback)
    {
        if (!sc.images.empty())
            glDeleteTextures((GLsizei)sc.images.size(),
                             (const GLuint*)sc.images.data());
        sc = Swapchain();
        return;
    }
    if (sc.handle)
        xrDestroySwapchain(sc.handle);
    sc = Swapchain();
}   // destroySwapchain

// ----------------------------------------------------------------------------
bool VRManager::acquire(Swapchain& sc, unsigned& fbo_out)
{
    if (m_sim || sc.use_gl_fallback)
    {
        if (sc.fbos.empty() || sc.is_acquired)
            return false;
        sc.acquired = 0;
        sc.is_acquired = true;
        fbo_out = sc.fbos[0];
        return true;
    }
    if (!sc.handle || sc.is_acquired)
        return false;
    XrSwapchainImageAcquireInfo ai = { XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO };
    if (!XR_CHECK(xrAcquireSwapchainImage(sc.handle, &ai, &sc.acquired)))
        return false;
    XrSwapchainImageWaitInfo wi = { XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO };
    wi.timeout = XR_INFINITE_DURATION;
    if (!XR_CHECK(xrWaitSwapchainImage(sc.handle, &wi)))
        return false;
    sc.is_acquired = true;
    fbo_out = sc.fbos[sc.acquired];
    return true;
}   // acquire

// ----------------------------------------------------------------------------
void VRManager::release(Swapchain& sc)
{
    if (!sc.is_acquired)
        return;
    if (m_sim || sc.use_gl_fallback)
    {
        sc.is_acquired = false;
        return;
    }
    glFlush();
    XrSwapchainImageReleaseInfo ri = { XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO };
    XR_CHECK(xrReleaseSwapchainImage(sc.handle, &ri));
    sc.is_acquired = false;
}   // release

// ----------------------------------------------------------------------------
bool VRManager::acquireEye(int eye, unsigned& fbo)
{
    if (!acquire(m_eye[eye], fbo))
        return false;
    m_eye_used[eye] = true;
    return true;
}   // acquireEye

// ----------------------------------------------------------------------------
void VRManager::releaseEye(int eye)
{
    // single layer mode: the panels are still to come, endFrame() releases
    if (!m_gl_layers)
        release(m_eye[eye]);
}   // releaseEye

// ----------------------------------------------------------------------------
void VRManager::handleStateChange(const XrEventDataSessionStateChanged& e)
{
    m_state = e.state;
    switch (e.state)
    {
    case XR_SESSION_STATE_READY:
    {
        XrSessionBeginInfo bi = { XR_TYPE_SESSION_BEGIN_INFO };
        bi.primaryViewConfigurationType =
            XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        if (XR_CHECK(xrBeginSession(m_session, &bi)))
        {
            m_session_running = true;
            m_recenter_pending = true;
            m_ui_placed = false;
        }
        break;
    }
    case XR_SESSION_STATE_STOPPING:
        xrEndSession(m_session);
        m_session_running = false;
        break;
    case XR_SESSION_STATE_EXITING:
    case XR_SESSION_STATE_LOSS_PENDING:
        m_session_running = false;
        m_exit_requested = true;
        break;
    default:
        break;
    }
}   // handleStateChange

// ----------------------------------------------------------------------------
void VRManager::pollEvents()
{
    if (m_sim)
        return;             // no OpenXR instance to poll
    XrEventDataBuffer ev = { XR_TYPE_EVENT_DATA_BUFFER };
    while (xrPollEvent(m_instance, &ev) == XR_SUCCESS)
    {
        if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED)
            handleStateChange(
                *(const XrEventDataSessionStateChanged*)&ev);
        else if (ev.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING)
            m_recenter_count++;     // the runtime moved the play space
        else if (ev.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING)
            m_exit_requested = true;
        ev = { XR_TYPE_EVENT_DATA_BUFFER };
    }
}   // pollEvents

// ----------------------------------------------------------------------------
bool VRManager::beginFrame()
{
    m_frame_begun = false;
    m_views_valid = false;
    m_head_valid = false;
    m_eyes_rendered = false;
    m_ui_ready = false;
    m_hud_ready = false;
    m_kb_ready = m_overlay_ready[0] = m_overlay_ready[1] = false;
    m_layers_composed = m_eyes_composed = false;
    for (int i = 0; i < NUM_EYES; i++)
    {
        release(m_eye[i]);
        m_eye_used[i] = false;
    }
    if (m_gl_layers)
        dropNativePanels();
    if (!m_session_running)
        return false;

    if (m_sim)
    {
        // A seated head 1.2 m above the origin, eyes 64 mm apart, symmetric
        // 50 degree half-FOV. Yaw can be set with --vr-sim-yaw=<deg>.
        m_frame_state = { XR_TYPE_FRAME_STATE };
        m_frame_state.shouldRender = XR_TRUE;
        m_frame_state.predictedDisplayTime = (XrTime)(m_frame_counter * 11111111);
        m_frame_state.predictedDisplayPeriod = 11111111;
        m_frame_begun = true;
        m_frame_counter++;
        const float yaw = m_sim_yaw_deg * PI_F / 180.0f;
        for (int i = 0; i < NUM_EYES; i++)
        {
            Pose p;
            p.right = irr::core::vector3df(cosf(yaw), 0, -sinf(yaw));
            p.fwd = irr::core::vector3df(sinf(yaw), 0, cosf(yaw));
            p.pos = irr::core::vector3df(0, 1.2f, 0) +
                p.right * (i == 0 ? -0.032f : 0.032f);
            m_views[i].pose = p;
            m_views[i].xr_pose.position = { p.pos.X, p.pos.Y, -p.pos.Z };
            m_views[i].xr_pose.orientation = { 0.0f, sinf(-yaw * 0.5f), 0.0f,
                                               cosf(yaw * 0.5f) };
            m_views[i].xr_fov = { -0.87f, 0.87f, 0.87f, -0.87f };
            // a real headset's eyes are lopsided: wider to the outside and
            // downwards
            static const bool lopsided = getenv("STK_VR_SIM_FOV") != NULL;
            if (lopsided)
                m_views[i].xr_fov = { i == 0 ? -0.94f : -0.70f,
                                      i == 0 ? 0.70f : 0.94f, 0.75f, -0.92f };
        }
        m_views_valid = true;
        m_head = m_views[0].pose;
        m_head.pos = irr::core::vector3df(0, 1.2f, 0);
        m_head_valid = true;
        if (m_recenter_pending)
        {
            m_recenter_pos = m_head.pos;
            m_recenter_yaw = 0.0f;
            m_recenter_pending = false;
            m_recenter_count++;
            m_ui_placed = false;
        }
        return true;
    }

    XrFrameWaitInfo wi = { XR_TYPE_FRAME_WAIT_INFO };
    m_frame_state = { XR_TYPE_FRAME_STATE };
    if (!XR_CHECK(xrWaitFrame(m_session, &wi, &m_frame_state)))
        return false;
    XrFrameBeginInfo bi = { XR_TYPE_FRAME_BEGIN_INFO };
    if (!XR_CHECK(xrBeginFrame(m_session, &bi)))
        return false;
    m_frame_begun = true;
    m_frame_counter++;

    XrViewLocateInfo li = { XR_TYPE_VIEW_LOCATE_INFO };
    li.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    li.displayTime = m_frame_state.predictedDisplayTime;
    li.space = m_local_space;
    XrViewState vs = { XR_TYPE_VIEW_STATE };
    XrView views[NUM_EYES] = { { XR_TYPE_VIEW }, { XR_TYPE_VIEW } };
    uint32_t out = 0;
    if (XR_SUCCEEDED(xrLocateViews(m_session, &li, &vs, NUM_EYES, &out, views))
        && (vs.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT) &&
        (vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT))
    {
        for (int i = 0; i < NUM_EYES; i++)
        {
            m_views[i].xr_pose = views[i].pose;
            m_views[i].xr_fov = views[i].fov;
            m_views[i].pose = Pose::fromXr(views[i].pose);
        }
        m_views_valid = true;
        // Head = midpoint of the eyes, orientation of the left eye.
        m_head = m_views[0].pose;
        m_head.pos = (m_views[0].pose.pos + m_views[1].pose.pos) * 0.5f;
        m_head_valid = true;
    }

    if (m_head_valid && m_recenter_pending)
    {
        m_recenter_pos = m_head.pos;
        m_recenter_yaw = atan2f(m_head.fwd.X, m_head.fwd.Z);
        m_recenter_pending = false;
        m_recenter_count++;
        m_ui_placed = false;
    }
    return m_frame_state.shouldRender != XR_FALSE;
}   // beginFrame

// ----------------------------------------------------------------------------
irr::core::matrix4 VRManager::getProjection(int eye, float zn, float zf) const
{
    const XrFovf& f = m_views[eye].xr_fov;
    return getProjection(tanf(f.angleLeft), tanf(f.angleRight),
                         tanf(f.angleUp), tanf(f.angleDown), zn, zf);
}   // getProjection

// ----------------------------------------------------------------------------
irr::core::matrix4 VRManager::getProjection(float tL, float tR, float tU,
                                            float tD, float zn, float zf)
{
    irr::core::matrix4 m;
    float* M = m.pointer();
    for (int i = 0; i < 16; i++) M[i] = 0.0f;
    M[0] = 2.0f / (tR - tL);
    M[5] = 2.0f / (tU - tD);
    M[8] = -(tR + tL) / (tR - tL);
    M[9] = -(tU + tD) / (tU - tD);
    M[10] = zf / (zf - zn);
    M[11] = 1.0f;
    M[14] = -zn * zf / (zf - zn);
    return m;
}   // getProjection

// ----------------------------------------------------------------------------
float rigScale()
{
    return 1.0f / std::max(0.5f, std::min(2.0f,
                           (float)UserConfigParams::m_vr_world_scale));
}   // rigScale

// ----------------------------------------------------------------------------
Pose VRManager::toSeatSpace(const Pose& t) const
{
    const float c = cosf(m_recenter_yaw), s = sinf(m_recenter_yaw);
    auto rot = [&](const irr::core::vector3df& v)
    {
        // Rotate about Y by -yaw (see class comment).
        return irr::core::vector3df(v.X * c - v.Z * s, v.Y,
                                    v.X * s + v.Z * c);
    };
    Pose o;
    o.pos = rot(t.pos - m_recenter_pos) * rigScale();
    o.right = rot(t.right);
    o.up = rot(t.up);
    o.fwd = rot(t.fwd);
    return o;
}   // toSeatSpace

Pose VRManager::getSeatRelativeEye(int eye) const
{ return toSeatSpace(m_views[eye].pose); }

Pose VRManager::getSeatRelativeHead() const { return toSeatSpace(m_head); }

// ----------------------------------------------------------------------------
XrPosef VRManager::quadPoseInFront(const Pose& head, float dist, float dy)
{
    // Flatten the head direction, place the quad `dist` ahead of it, facing
    // the viewer. Back in OpenXR space: z flipped.
    irr::core::vector3df d(head.fwd.X, 0, head.fwd.Z);
    if (d.getLengthSQ() < 1e-4f)
        d = irr::core::vector3df(0, 0, 1);
    d.normalize();
    irr::core::vector3df p = head.pos + d * dist;
    p.Y = head.pos.Y + dy;
    XrPosef out;
    out.position = { p.X, p.Y, -p.Z };
    // Quad normal (+Z in quad space) must point at the viewer: -d. In XR
    // space d is (d.X, 0, -d.Z), so the normal is (-d.X, 0, d.Z).
    float theta = atan2f(-d.X, d.Z);
    out.orientation = { 0.0f, sinf(theta * 0.5f), 0.0f, cosf(theta * 0.5f) };
    return out;
}   // quadPoseInFront

// ----------------------------------------------------------------------------
/** Pose (OpenXR local space) of a quad fixed relative to the seat, facing the
 *  driver's eye: the inverse of toSeatSpace(). */
XrPosef VRManager::seatQuadPose(const irr::core::vector3df& offset) const
{
    const float c = cosf(m_recenter_yaw), s = sinf(m_recenter_yaw);
    auto unrotate = [&](const irr::core::vector3df& v)
    {
        return irr::core::vector3df(v.X * c + v.Z * s, v.Y,
                                    -v.X * s + v.Z * c);
    };
    const irr::core::vector3df p = m_recenter_pos + unrotate(offset);
    const irr::core::vector3df n = m_recenter_pos - p;    // towards the eye
    XrPosef out;
    out.position = { p.X, p.Y, -p.Z };
    // yaw about Y, then pitch about the quad's own X to look up at the eye
    const float yaw = atan2f(n.X, -n.Z);
    const float pitch = -atan2f(n.Y, sqrtf(n.X * n.X + n.Z * n.Z));
    const float cy = cosf(yaw * 0.5f), sy = sinf(yaw * 0.5f);
    const float cp = cosf(pitch * 0.5f), sp = sinf(pitch * 0.5f);
    out.orientation = { cy * sp, sy * cp, -sy * sp, cy * cp };
    return out;
}   // seatQuadPose

// ----------------------------------------------------------------------------
bool VRManager::presentFlatGUI(unsigned width, unsigned height)
{
    if (!m_frame_begun || !m_head_valid || !width || !height)
        return false;
    GL::StateGuard guard;
    unsigned tex_w = 0, tex_h = 0;
    getMenuSize(width, height, tex_w, tex_h);
    if (m_ui.width != tex_w || m_ui.height != tex_h)
    {
        destroySwapchain(m_ui);
        if (!createSwapchain(m_ui, tex_w, tex_h, false, "gui"))
            return false;
    }
    unsigned fbo = 0;
    if (!acquire(m_ui, fbo))
        return false;
    GLint prev_read = 0, prev_draw = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, prev_draw);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    glDisable(GL_SCISSOR_TEST);       // it would clip the blit
    glBlitFramebuffer(0, 0, width, height, 0, 0, tex_w, tex_h,
                      GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, prev_read);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prev_draw);
    release(m_ui);
    if (m_dock)
    {
        m_ui_pose = seatQuadPose(m_dock_offset);
        m_ui_width_m = m_dock_width;
        m_ui_placed = m_docked = true;
    }
    else if (!m_ui_placed || m_docked)
    {
        m_ui_pose = quadPoseInFront(m_head, 2.2f, 0.0f);
        m_ui_width_m = FLOATING_UI_WIDTH;
        m_ui_placed = true;
        m_docked = false;
    }
    m_ui_height_m = m_ui_width_m * (float)height / (float)width;
    m_ui_ready = true;
    return true;
}   // presentFlatGUI

// ----------------------------------------------------------------------------
bool VRManager::beginHUD(unsigned width, unsigned height, unsigned& fbo)
{
    if (!m_frame_begun)
        return false;
    if (m_hud.width != width || m_hud.height != height)
    {
        destroySwapchain(m_hud);
        if (!createSwapchain(m_hud, width, height, false, "hud"))
            return false;
    }
    if (!acquire(m_hud, fbo))
        return false;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, width, height);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    return true;
}   // beginHUD

void VRManager::endHUD(bool submit_as_layer)
{
    release(m_hud);
    m_hud_ready = submit_as_layer;
}   // endHUD

unsigned VRManager::getHUDTexture() const
{
    return m_hud.images.empty() ? 0 : m_hud.images[m_hud.acquired];
}   // getHUDTexture

void VRManager::placeHUDQuad(const XrPosef& pose, float w, float h,
                             float opacity)
{
    m_hud_pose = pose;
    m_hud_width_m = w;
    m_hud_height_m = h;
    m_hud_opacity = opacity;
}   // placeHUDQuad

// ----------------------------------------------------------------------------
bool VRManager::beginKeyboard(unsigned width, unsigned height, unsigned& fbo)
{
    if (!m_frame_begun)
        return false;
    if (m_kb.width != width || m_kb.height != height)
    {
        destroySwapchain(m_kb);
        if (!createSwapchain(m_kb, width, height, false, "keyboard"))
            return false;
    }
    return acquire(m_kb, fbo);
}   // beginKeyboard

void VRManager::endKeyboard(const Xr::Panel& panel)
{
    release(m_kb);
    m_kb_panel = panel;
    m_kb_ready = true;
}   // endKeyboard

// ----------------------------------------------------------------------------
bool VRManager::beginOverlay(int eye, unsigned& fbo, unsigned& width,
                             unsigned& height, XrPosef& pose, XrFovf& fov)
{
    if (!m_frame_begun || !m_views_valid)
        return false;
    unsigned w = 0, h = 0;
    getOverlaySize(eye, w, h);
    Swapchain& sc = m_overlay[eye];
    if (sc.width != w || sc.height != h)
    {
        destroySwapchain(sc);
        if (!createSwapchain(sc, w, h, false, "pointer"))
            return false;
    }
    if (!acquire(sc, fbo))
        return false;
    width = w;
    height = h;
    pose = m_overlay_pose[eye] = m_views[eye].xr_pose;
    fov = m_overlay_fov[eye] = m_views[eye].xr_fov;
    return true;
}   // beginOverlay

void VRManager::endOverlay(int eye)
{
    release(m_overlay[eye]);
    m_overlay_ready[eye] = true;
}   // endOverlay

// ----------------------------------------------------------------------------
irr::core::vector3df VRManager::getViewerPosition() const
{
    return (Xr::vec(m_views[0].xr_pose.position) +
            Xr::vec(m_views[1].xr_pose.position)) * 0.5f;
}   // getViewerPosition

// ----------------------------------------------------------------------------
/** Where the head locked VIEW space is, in LOCAL space. */
XrPosef VRManager::locateViewSpace() const
{
    if (!m_sim)
    {
        XrSpaceLocation loc = { XR_TYPE_SPACE_LOCATION };
        const XrSpaceLocationFlags valid =
            XR_SPACE_LOCATION_POSITION_VALID_BIT |
            XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
        if (XR_SUCCEEDED(xrLocateSpace(m_view_space, m_local_space,
                m_frame_state.predictedDisplayTime, &loc)) &&
            (loc.locationFlags & valid) == valid)
            return loc.pose;
    }
    // between the eyes
    XrPosef pose = m_views[0].xr_pose;
    const irr::core::vector3df p = getViewerPosition();
    pose.position = { p.X, p.Y, p.Z };
    return pose;
}   // locateViewSpace

// ----------------------------------------------------------------------------
/** Does the compositor's job for the panels, in the order of the layers in
 *  endFrame(): menu, floating HUD, keyboard, pointers. An sRGB picture is
 *  decoded on sampling and encoded on writing, so blending happens in linear
 *  light and opaque pixels arrive unchanged, as with a native layer. */
void VRManager::composeGLLayers()
{
    if (!m_gl_layers || !m_frame_begun || m_layers_composed)
        return;
    m_layers_composed = true;
    if (!m_frame_state.shouldRender || !m_views_valid)
        return;

    // what still has a swapchain of its own goes out as a layer instead
    auto ours = [](const Swapchain& sc, bool ready)
    { return ready && !sc.handle && !sc.images.empty(); };
    const bool ui = ours(m_ui, m_ui_ready);
    const bool hud = ours(m_hud, m_hud_ready);
    const bool kb = ours(m_kb, m_kb_ready);
    const bool pointer[NUM_EYES] = { ours(m_overlay[0], m_overlay_ready[0]),
                                     ours(m_overlay[1], m_overlay_ready[1]) };
    if (!ui && !hud && !kb && !pointer[0] && !pointer[1])
        return;

    Xr::Panel menu_panel, hud_panel;
    menu_panel.pose = m_ui_pose;
    menu_panel.width = m_ui_width_m;
    menu_panel.height = m_ui_height_m;
    if (hud)
    {
        hud_panel.pose = Xr::compose(locateViewSpace(), m_hud_pose);
        hud_panel.width = m_hud_width_m;
        hud_panel.height = m_hud_height_m;
    }

    GL::StateGuard guard;
    GL::beginOverlays();
    const bool srgb = m_swapchain_format == SRGB8_ALPHA8;
#ifndef USE_GLES2
    // OpenGL ES always converts for an sRGB target
    if (srgb)
        glEnable(GL_FRAMEBUFFER_SRGB);
#endif
    int filled = 0;
    for (int i = 0; i < NUM_EYES; i++)
    {
        // an eye already handed back to the runtime this frame stays as it is
        Swapchain& eye = m_eye[i];
        unsigned fbo = 0;
        if (!m_eye_used[i])
        {
            if (!acquireEye(i, fbo))
                continue;
        }
        else if (!eye.is_acquired)
            continue;
        else
            fbo = eye.fbos[eye.acquired];
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, eye.width, eye.height);
        if (!m_eyes_rendered)
        {
            // no race view: an empty dark room behind the panels
            const float room[3] = { 0.10f, 0.11f, 0.13f };
            float c[3];
            for (int k = 0; k < 3; k++)     // to linear light for sRGB
                c[k] = srgb ? powf((room[k] + 0.055f) / 1.055f, 2.4f)
                            : room[k];
            glClearColor(c[0], c[1], c[2], 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            filled++;
        }

        float vp[16];
        Xr::viewProjection(m_views[i].xr_pose, m_views[i].xr_fov, vp);
        const irr::core::vector3df from =
            Xr::vec(m_views[i].xr_pose.position);
        auto panel = [&](const Xr::Panel& p, const Swapchain& sc,
                         GL::XrShape shape)
        {
            // like a quad layer, a panel is only seen from the front
            if (p.normal().dotProduct(from - p.centre()) <= 0.0f)
                return;
            auto v = [&](float u, float t) -> GL::XrVertex
            {
                const irr::core::vector3df c = p.at(u, t);
                return { c.X, c.Y, c.Z, 1, 1, 1, 1, u, t };
            };
            const GL::XrVertex q[6] = { v(0, 0), v(1, 0), v(1, 1),
                                        v(0, 0), v(1, 1), v(0, 1) };
            GL::drawXr(vp, q, 6, sc.images[sc.acquired], shape);
        };
        if (ui)
            panel(menu_panel, m_ui, GL::XR_IMAGE);
        if (hud)
            panel(hud_panel, m_hud, GL::XR_LAYER);
        if (kb)
            panel(m_kb_panel, m_kb, GL::XR_IMAGE);
        if (pointer[i])
        {
            // drawn for exactly this eye's pose and view: covers it 1:1
            static const float identity[16] = { 1, 0, 0, 0,  0, 1, 0, 0,
                                                0, 0, 1, 0,  0, 0, 0, 1 };
            auto v = [](float u, float t) -> GL::XrVertex
            { return { u * 2 - 1, t * 2 - 1, 0, 1, 1, 1, 1, u, t }; };
            const GL::XrVertex q[6] = { v(0, 0), v(1, 0), v(1, 1),
                                        v(0, 0), v(1, 1), v(0, 1) };
            GL::drawXr(identity, q, 6,
                       m_overlay[i].images[m_overlay[i].acquired],
                       GL::XR_LAYER);
        }
    }
    GL::logErrors("panels in the eyes");
    GL::restoreState();
    m_eyes_composed = filled == NUM_EYES;
}   // composeGLLayers

// ----------------------------------------------------------------------------
void VRManager::endFrame()
{
    if (!m_frame_begun)
        return;
    composeGLLayers();      // if nothing has asked for it yet
    for (int i = 0; i < NUM_EYES; i++)
        release(m_eye[i]);  // held back for the panels in single layer mode
    m_frame_begun = false;
    if (m_sim)
        return;

    XrCompositionLayerProjectionView pviews[NUM_EYES];
    XrCompositionLayerProjection proj = { XR_TYPE_COMPOSITION_LAYER_PROJECTION };
    XrCompositionLayerQuad ui = { XR_TYPE_COMPOSITION_LAYER_QUAD };
    XrCompositionLayerQuad hud = { XR_TYPE_COMPOSITION_LAYER_QUAD };
    std::vector<const XrCompositionLayerBaseHeader*> layers;

    if (m_frame_state.shouldRender && (m_eyes_rendered || m_eyes_composed) &&
        m_views_valid)
    {
        for (int i = 0; i < NUM_EYES; i++)
        {
            pviews[i] = { XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW };
            pviews[i].pose = m_views[i].xr_pose;
            pviews[i].fov = m_views[i].xr_fov;
            pviews[i].subImage.swapchain = m_eye[i].handle;
            pviews[i].subImage.imageRect.offset = { 0, 0 };
            pviews[i].subImage.imageRect.extent =
                { (int32_t)m_eye[i].width, (int32_t)m_eye[i].height };
        }
        proj.space = m_local_space;
        proj.viewCount = NUM_EYES;
        proj.views = pviews;
        layers.push_back((XrCompositionLayerBaseHeader*)&proj);
    }
    // panels without a swapchain are already part of the eye images
    if (m_frame_state.shouldRender && m_ui_ready && m_ui.handle)
    {
        ui.space = m_local_space;
        ui.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
        ui.subImage.swapchain = m_ui.handle;
        ui.subImage.imageRect.extent = { (int32_t)m_ui.width,
                                         (int32_t)m_ui.height };
        ui.pose = m_ui_pose;
        ui.size = { m_ui_width_m, m_ui_height_m };
        layers.push_back((XrCompositionLayerBaseHeader*)&ui);
    }
    if (m_frame_state.shouldRender && m_hud_ready && m_hud.handle)
    {
        hud.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
        hud.space = m_view_space;   // floating HUD stays in front of the head
        hud.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
        hud.subImage.swapchain = m_hud.handle;
        hud.subImage.imageRect.extent = { (int32_t)m_hud.width,
                                          (int32_t)m_hud.height };
        hud.pose = m_hud_pose;
        hud.size = { m_hud_width_m, m_hud_height_m };
        layers.push_back((XrCompositionLayerBaseHeader*)&hud);
    }

    // the keyboard hangs in front of the menu, the pointers over everything
    XrCompositionLayerQuad kb = { XR_TYPE_COMPOSITION_LAYER_QUAD };
    if (m_frame_state.shouldRender && m_kb_ready && m_kb.handle)
    {
        kb.space = m_local_space;
        kb.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
        kb.subImage.swapchain = m_kb.handle;
        kb.subImage.imageRect.extent = { (int32_t)m_kb.width,
                                         (int32_t)m_kb.height };
        kb.pose = m_kb_panel.pose;
        kb.size = { m_kb_panel.width, m_kb_panel.height };
        layers.push_back((XrCompositionLayerBaseHeader*)&kb);
    }
    XrCompositionLayerProjectionView oviews[NUM_EYES];
    XrCompositionLayerProjection over =
        { XR_TYPE_COMPOSITION_LAYER_PROJECTION };
    if (m_frame_state.shouldRender && m_overlay_ready[0] &&
        m_overlay_ready[1] && m_overlay[0].handle && m_overlay[1].handle)
    {
        for (int i = 0; i < NUM_EYES; i++)
        {
            oviews[i] = { XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW };
            oviews[i].pose = m_overlay_pose[i];
            oviews[i].fov = m_overlay_fov[i];
            oviews[i].subImage.swapchain = m_overlay[i].handle;
            oviews[i].subImage.imageRect.extent =
                { (int32_t)m_overlay[i].width, (int32_t)m_overlay[i].height };
        }
        over.layerFlags =
            XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
        over.space = m_local_space;
        over.viewCount = NUM_EYES;
        over.views = oviews;
        layers.push_back((XrCompositionLayerBaseHeader*)&over);
    }

    XrFrameEndInfo ei = { XR_TYPE_FRAME_END_INFO };
    ei.displayTime = m_frame_state.predictedDisplayTime;
    ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    ei.layerCount = (uint32_t)layers.size();
    ei.layers = layers.empty() ? NULL : layers.data();
    XR_CHECK(xrEndFrame(m_session, &ei));
}   // endFrame

// ----------------------------------------------------------------------------
bool VRManager::initSim()
{
    m_sim = true;
    m_session_running = true;
    m_state = XR_SESSION_STATE_FOCUSED;
    m_runtime_name = "simulation";
    // STK_VR_SIM_SRGB: eye and panel images as a headset has them
    m_swapchain_format = getenv("STK_VR_SIM_SRGB") ? SRGB8_ALPHA8 : RGBA8;
    const char* yaw = getenv("STK_VR_SIM_YAW");
    if (yaw) m_sim_yaw_deg = (float)atof(yaw);
    const char* shot = getenv("STK_VR_SIM_SHOT");
    if (shot) m_sim_shot_frame = atoi(shot);
    const char* path = getenv("STK_VR_SIM_SHOT_PATH");
    m_sim_shot_path = path ? path : "vr_sim_shot.png";
    return createSwapchain(m_eye[0], 960, 1080, true, "eye") &&
           createSwapchain(m_eye[1], 960, 1080, true, "eye");
}   // initSim

// ----------------------------------------------------------------------------
/** Composes both eyes side by side into the window's back buffer. */
void VRManager::presentSim(unsigned win_w, unsigned win_h,
                           bool compose_eyes)
{
    if (!m_sim || !m_frame_begun)
        return;
    // in single layer mode the eyes already hold what the headset shows
    if (m_eyes_composed ||
        (m_eyes_rendered && (compose_eyes || m_gl_layers)))
    {
        GL::StateGuard guard;
        glDisable(GL_SCISSOR_TEST);
        GLint prev_draw = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prev_draw);
        for (int i = 0; i < NUM_EYES; i++)
        {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, m_eye[i].fbos[0]);
            glBlitFramebuffer(0, 0, m_eye[i].width, m_eye[i].height,
                              i * (win_w / 2), 0, (i + 1) * (win_w / 2), win_h,
                              GL_COLOR_BUFFER_BIT, GL_LINEAR);
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    }
    composeSim(win_w, win_h);
    // Developer check for brightness pulsing: the mean of each eye, every frame.
    static const bool luma = getenv("STK_VR_SIM_LUMA") != NULL;
    if (luma && compose_eyes && m_eyes_rendered)
    {
        float mean[NUM_EYES];
        std::vector<unsigned char> px;
        GL::StateGuard guard;
        for (int i = 0; i < NUM_EYES; i++)
        {
            const unsigned w = m_eye[i].width, h = m_eye[i].height;
            px.resize((size_t)w * h * 4);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, m_eye[i].fbos[0]);
            glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            double sum = 0.0;
            for (size_t p = 0; p < px.size(); p += 4)
                sum += px[p] * 0.21 + px[p + 1] * 0.72 + px[p + 2] * 0.07;
            mean[i] = (float)(sum / (w * h));
        }
        Log::info("VRLuma", "%.2f %.2f", mean[0], mean[1]);
    }
    // The shot counts frames that actually showed the stereo race view, so
    // it does not depend on how long the track took to load. With
    // STK_VR_SIM_SHOT_MENU set it also counts menu frames (the window then
    // holds exactly what the floating GUI quad shows).
    // STK_VR_SIM_SHOT_MENU=all counts every frame, race or not.
    static const char* menu_shot = getenv("STK_VR_SIM_SHOT_MENU");
    static const bool all = menu_shot && strcmp(menu_shot, "all") == 0;
    if (all || (m_eyes_rendered && (compose_eyes || menu_shot != NULL)))
        m_sim_stereo_frames++;
    if (m_sim_shot_frame > 0 && m_sim_stereo_frames == m_sim_shot_frame)
        saveShot(win_w, win_h);
    // STK_VR_SIM_SHOT_RANGE="first,last": every one of those frames, numbered
    static const char* range = getenv("STK_VR_SIM_SHOT_RANGE");
    int first = 0, last = -1;
    if (range && sscanf(range, "%d,%d", &first, &last) == 2 &&
        m_sim_stereo_frames >= first && m_sim_stereo_frames <= last)
    {
        const std::string base = m_sim_shot_path;
        m_sim_shot_path = base + "." +
            StringUtils::toString(m_sim_stereo_frames) + ".tga";
        saveShot(win_w, win_h);
        m_sim_shot_path = base;
    }
}   // presentSim

// ----------------------------------------------------------------------------
/** With STK_VR_SIM_COMPOSE set, the window shows the layers as a headset
 *  would: menu panel, keyboard and pointers over the eye views (or, in menus,
 *  over an empty room, as one wide view from between the eyes). */
void VRManager::composeSim(unsigned win_w, unsigned win_h)
{
    static const bool compose = getenv("STK_VR_SIM_COMPOSE") != NULL;
    const bool panels = m_ui_ready || m_kb_ready;
    if (!compose || m_gl_layers || !panels || !m_views_valid)
        return;
    const GLuint window = irr_driver->getDefaultFramebuffer();
    GL::StateGuard guard;
    GL::beginOverlays();
    const int views = m_eyes_rendered ? 2 : 1;
    for (int i = 0; i < views; i++)
    {
        XrPosef pose = m_views[i].xr_pose;
        XrFovf fov = m_views[i].xr_fov;
        const int w = win_w / views;
        glBindFramebuffer(GL_FRAMEBUFFER, window);
        glViewport(i * w, 0, w, win_h);
        if (views == 1)
        {
            const irr::core::vector3df p = getViewerPosition();
            pose.position = { p.X, p.Y, p.Z };
            fov.angleUp = 0.45f;            // close enough to read the panels
            fov.angleDown = -0.78f;
            const float half = atanf(0.5f * (tanf(fov.angleUp) -
                             tanf(fov.angleDown)) * w / (float)win_h);
            fov.angleLeft = -half;
            fov.angleRight = half;
            glDisable(GL_SCISSOR_TEST);
            glClearColor(0.10f, 0.11f, 0.13f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        float vp[16];
        Xr::viewProjection(pose, fov, vp);
        auto panel = [&](const Xr::Panel& p, unsigned texture)
        {
            auto v = [&](float u, float t) -> GL::XrVertex
            {
                const irr::core::vector3df c = p.at(u, t);
                return { c.X, c.Y, c.Z, 1, 1, 1, 1, u, t };
            };
            const GL::XrVertex q[6] = { v(0, 0), v(1, 0), v(1, 1),
                                        v(0, 0), v(1, 1), v(0, 1) };
            GL::drawXr(vp, q, 6, texture, GL::XR_IMAGE);
        };
        Xr::Panel ui;
        ui.pose = m_ui_pose;
        ui.width = m_ui_width_m;
        ui.height = m_ui_height_m;
        if (m_ui_ready)
            panel(ui, getUITexture());
        if (m_kb_ready)
            panel(m_kb_panel, m_kb.images[0]);
        if (VRPointer::get())
            VRPointer::get()->draw(vp, Xr::vec(pose.position));
    }
    GL::restoreState();
    glBindFramebuffer(GL_FRAMEBUFFER, window);
    GL::resetViewport(win_w, win_h);
}   // composeSim

// ----------------------------------------------------------------------------
void VRManager::saveShot(unsigned w, unsigned h)
{
    std::vector<unsigned char> px((size_t)w * h * 4);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    // flip vertically and write a minimal uncompressed TGA (no deps)
    FILE* f = fopen(m_sim_shot_path.c_str(), "wb");
    if (!f)
        return;
    unsigned char hdr[18] = { 0, 0, 2, 0,0,0,0,0, 0,0,0,0,
        (unsigned char)(w & 255), (unsigned char)(w >> 8),
        (unsigned char)(h & 255), (unsigned char)(h >> 8), 32, 8 };
    fwrite(hdr, 1, 18, f);
    for (size_t i = 0; i < px.size(); i += 4)
    {
        unsigned char bgra[4] = { px[i + 2], px[i + 1], px[i], 255 };
        fwrite(bgra, 1, 4, f);
    }
    fclose(f);
    Log::info("VR", "Saved simulation screenshot %s", m_sim_shot_path.c_str());
}   // saveShot

}   // namespace VR

#endif   // ENABLE_OPENXR
