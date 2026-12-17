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

#ifndef HEADER_VR_MANAGER_HPP
#define HEADER_VR_MANAGER_HPP

#ifdef ENABLE_OPENXR

#include "vr/vr_platform.hpp"

#include <irrlicht.h>

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "vr/vr_xrmath.hpp"

namespace VR
{
/** A rigid pose expressed in STK's (Irrlicht, left handed, +Z forward) basis.
 *  OpenXR is right handed with -Z forward; fromXr() performs the Z flip. */
struct Pose
{
    irr::core::vector3df pos;
    irr::core::vector3df right = irr::core::vector3df(1, 0, 0);
    irr::core::vector3df up    = irr::core::vector3df(0, 1, 0);
    irr::core::vector3df fwd   = irr::core::vector3df(0, 0, 1);

    static Pose fromXr(const XrPosef& p);
    /** Transforms a point given in this pose's local space. */
    irr::core::vector3df transformPoint(const irr::core::vector3df& l) const
    { return pos + right * l.X + up * l.Y + fwd * l.Z; }
    irr::core::vector3df transformDir(const irr::core::vector3df& l) const
    { return right * l.X + up * l.Y + fwd * l.Z; }
};   // Pose

/** One eye as located for the current frame, in LOCAL (seated) space. */
struct EyeView
{
    Pose pose;
    XrPosef xr_pose;
    XrFovf  xr_fov;
};   // EyeView

/** Owns the OpenXR instance/session and the per-frame lifecycle. All calls
 *  must come from the render thread that owns STK's OpenGL context. */
/** 1 / "VR World Scale": every tracked distance (eye separation, head and
 *  hand positions) and every cockpit prop offset is multiplied by this, so a
 *  world scale above 1 makes the world look bigger. Purely visual. */
float rigScale();

class VRManager
{
public:
    static const int NUM_EYES = 2;

private:
    struct Swapchain
    {
        XrSwapchain handle = XR_NULL_HANDLE;
        uint32_t width = 0, height = 0;
        std::vector<uint32_t> images;
        std::vector<unsigned> fbos;     // one framebuffer per image
        unsigned depth_rb = 0;
        uint32_t acquired = 0;
        bool is_acquired = false;
        bool has_alpha_content = false;
        /** A plain GL texture and framebuffer of ours instead of an OpenXR
         *  swapchain: composeGLLayers() draws it into the eye images. */
        bool use_gl_fallback = false;
    };

    std::unique_ptr<Platform> m_platform;
    XrInstance m_instance = XR_NULL_HANDLE;
    XrSystemId m_system = XR_NULL_SYSTEM_ID;
    XrSession m_session = XR_NULL_HANDLE;
    XrSpace m_local_space = XR_NULL_HANDLE;
    XrSpace m_view_space = XR_NULL_HANDLE;
    XrSessionState m_state = XR_SESSION_STATE_UNKNOWN;
    bool m_session_running = false;
    bool m_exit_requested = false;
    std::string m_runtime_name;
    int64_t m_swapchain_format = 0;
    std::vector<std::string> m_enabled_extensions;

    Swapchain m_eye[NUM_EYES];
    Swapchain m_ui;         // flat GUI (menus, pause, results ...)
    Swapchain m_hud;        // floating HUD (race, "Floating Stereo" mode)
    Swapchain m_kb;                  // the VR keyboard panel
    Swapchain m_overlay[NUM_EYES];   // laser pointers, above all panels
    bool m_kb_ready = false;
    bool m_overlay_ready[NUM_EYES] = { false, false };
    Xr::Panel m_kb_panel;
    XrPosef m_overlay_pose[NUM_EYES];
    XrFovf m_overlay_fov[NUM_EYES];
    void composeSim(unsigned win_w, unsigned win_h);

    // Single layer mode (--vr-gl-layers, or a runtime that refuses one of
    // the panel swapchains): the eye swapchains are the only ones used and we
    // composite every panel into them. All panels switch together, because a
    // native quad layer would always cover whatever is drawn into the eyes.
    static bool s_force_gl_layers;
    bool m_gl_layers = false;
    bool m_layers_composed = false;     // composeGLLayers() ran this frame
    bool m_eyes_composed = false;       // ... and filled eyes without a race
    bool m_eye_used[NUM_EYES] = { false, false };   // acquired this frame
    bool createLocalSurface(Swapchain& sc, uint32_t w, uint32_t h,
                            bool with_depth, const char* name);
    void createPanelSwapchains();
    void dropNativePanels();
    void getOverlaySize(int eye, unsigned& w, unsigned& h) const;
    XrPosef locateViewSpace() const;

    // Per-frame state
    XrFrameState m_frame_state = { XR_TYPE_FRAME_STATE };
    bool m_frame_begun = false;
    bool m_views_valid = false;
    EyeView m_views[NUM_EYES];
    Pose m_head;
    bool m_head_valid = false;
    bool m_eyes_rendered = false;
    uint64_t m_frame_counter = 0;

    // Simulation mode (--vr-sim): no OpenXR at all. Fake head/eyes and
    // plain GL textures stand in for the headset so the whole stereo
    // pipeline (per-eye render, cockpit HUD, mirror, hands) can be developed
    // and tested on a machine without a headset: the two eyes are shown
    // side by side in the desktop window.
    bool m_sim = false;
    float m_sim_yaw_deg = 0.0f;
    int m_sim_shot_frame = 0;
    int m_sim_stereo_frames = 0;
    std::string m_sim_shot_path;
    bool initSim();
    void saveShot(unsigned w, unsigned h);

    // GUI quad layers
    bool m_ui_ready = false;
    bool m_hud_ready = false;
    bool m_ui_placed = false;
    bool m_dock = false, m_docked = false;
    unsigned m_recenter_count = 0;
    irr::core::vector3df m_dock_offset;
    float m_dock_width = 0.8f;
    XrPosef m_ui_pose;
    float m_ui_width_m = 2.4f, m_ui_height_m = 1.35f;
    float m_hud_opacity = 1.0f;
    XrPosef m_hud_pose;
    float m_hud_width_m = 1.2f, m_hud_height_m = 0.675f;

    // Recenter: tracking-space point/yaw that maps onto the kart seat anchor.
    irr::core::vector3df m_recenter_pos;
    float m_recenter_yaw = 0.0f;
    bool m_recenter_pending = true;

    VRManager();
    bool initInstance();
    bool initSession();
    bool createSwapchain(Swapchain& sc, uint32_t w, uint32_t h,
                         bool with_depth, const char* name);
    void destroySwapchain(Swapchain& sc);
    bool acquire(Swapchain& sc, unsigned& fbo_out);
    void release(Swapchain& sc);
    void handleStateChange(const XrEventDataSessionStateChanged& e);
    XrPosef seatQuadPose(const irr::core::vector3df& offset) const;
    static constexpr float FLOATING_UI_WIDTH = 2.4f;
    static XrPosef quadPoseInFront(const Pose& head, float dist,
                                   float height_offset);

    static VRManager* s_instance;

public:
    ~VRManager();

    /** Tries to bring up OpenXR (needs the GL context to be current).
     *  Returns false (and logs why) if no runtime/headset is available, in
     *  which case STK simply keeps running on the flat screen. */
    static bool create();
    /** Headset-less simulation (see m_sim). */
    static bool createSim();
    /** --vr-gl-layers: single layer mode from the start (before create()). */
    static void forceGLLayers() { s_force_gl_layers = true; }
    bool usesGLLayers() const { return m_gl_layers; }
    /** Single layer mode: draws this frame's panels into both eye images.
     *  Called once they are all drawn; does nothing with native layers. */
    void composeGLLayers();
    bool isSim() const { return m_sim; }
    /** Sim only: composes the eyes into the window just before the swap. */
    void presentSim(unsigned win_w, unsigned win_h, bool compose_eyes);
    static void destroy();
    static VRManager* get() { return s_instance; }
    /** True when a VR session exists (even if not currently visible). */
    static bool isActive() { return s_instance != NULL; }
    /** True when frames are being displayed in the headset right now. */
    static bool isRendering()
    { return s_instance && s_instance->m_session_running; }

    // ---- frame lifecycle (once per IrrDriver::update) --------------------
    void pollEvents();
    /** xrWaitFrame/xrBeginFrame and view location. Returns whether VR content
     *  should be rendered this frame. */
    bool beginFrame();
    /** Submits the layers that were produced this frame. */
    void endFrame();
    bool isFrameActive() const { return m_frame_begun; }
    bool shouldRender() const
    { return m_frame_begun && m_frame_state.shouldRender; }
    bool exitRequested() const { return m_exit_requested; }
    uint64_t getFrameCounter() const { return m_frame_counter; }

    // ---- eyes -----------------------------------------------------------
    uint32_t getEyeWidth() const { return m_eye[0].width; }
    uint32_t getEyeHeight() const { return m_eye[0].height; }
    bool hasViews() const { return m_views_valid; }
    const EyeView& getEyeView(int eye) const { return m_views[eye]; }
    const Pose& getHeadPose() const { return m_head; }
    bool hasHeadPose() const { return m_head_valid; }
    /** Acquires the swapchain image; fbo gets the framebuffer to render to.
     *  The framebuffer has a depth/stencil renderbuffer attached. */
    bool acquireEye(int eye, unsigned& fbo);
    void releaseEye(int eye);
    void setEyesRendered() { m_eyes_rendered = true; }
    bool areEyesRendered() const { return m_eyes_rendered; }
    /** Builds an Irrlicht (left handed, D3D style depth) asymmetric
     *  projection matrix from the eye's field of view. */
    irr::core::matrix4 getProjection(int eye, float znear, float zfar) const;
    /** The same from the tangents of the four half angles. */
    static irr::core::matrix4 getProjection(float left, float right, float up,
                                            float down, float znear,
                                            float zfar);

    // ---- GUI quads ------------------------------------------------------
    /** Copies the current default framebuffer (the 2D GUI STK just drew)
     *  into the floating GUI quad. */
    bool presentFlatGUI(unsigned width, unsigned height);
    /** Binds the floating HUD framebuffer (cleared transparent). The caller
     *  draws the 2D HUD, then calls endHUD(). */
    bool beginHUD(unsigned width, unsigned height, unsigned& fbo);
    void endHUD(bool submit_as_layer);
    unsigned getHUDTexture() const;
    void placeHUDQuad(const XrPosef& relative_to_head_space, float w, float h,
                      float opacity);
    void hideGUI() { m_ui_ready = false; }
    // ---- keyboard panel and pointer overlay ------------------------------
    bool beginKeyboard(unsigned width, unsigned height, unsigned& fbo);
    /** Releases the image and shows it at `panel` this frame. */
    void endKeyboard(const Xr::Panel& panel);
    /** A transparent full view per eye, composited over every other layer. */
    bool beginOverlay(int eye, unsigned& fbo, unsigned& width,
                      unsigned& height, XrPosef& pose, XrFovf& fov);
    void endOverlay(int eye);
    /** Between the eyes, in OpenXR local space. */
    irr::core::vector3df getViewerPosition() const;
    /** While a race is in view, menus sit on a screen in the dashboard
     *  instead of floating: `offset` from the driver's eye (m, seat space:
     *  right, up, forward). */
    void setUIDock(bool docked, const irr::core::vector3df& offset,
                   float width)
    { m_dock = docked; m_dock_offset = offset; m_dock_width = width; }
    /** Counts applied recentres (ours or the runtime's): positions measured
     *  before one can't be compared with positions after it. */
    unsigned getRecenterCount() const { return m_recenter_count; }
    /** The last menu picture (used by the headset simulation). */
    unsigned getUITexture() const
    { return m_ui.images.empty() ? 0 : m_ui.images[m_ui.acquired]; }
    void invalidatePlacement() { m_ui_placed = false; }

    // ---- recentre / seat ------------------------------------------------
    void requestRecenter() { m_recenter_pending = true; }
    /** Head position relative to the recenter point, rotated into the seat
     *  frame (so that "straight ahead" is the kart's forward). */
    Pose getSeatRelativeEye(int eye) const;
    Pose getSeatRelativeHead() const;
    Pose toSeatSpace(const Pose& tracking) const;

    // ---- access for vr_input -------------------------------------------
    XrInstance getInstance() const { return m_instance; }
    XrSession getSession() const { return m_session; }
    XrSpace getLocalSpace() const { return m_local_space; }
    XrTime getDisplayTime() const { return m_frame_state.predictedDisplayTime; }
    XrTime getDisplayPeriod() const
    { return m_frame_state.predictedDisplayPeriod; }
    bool isSessionFocused() const { return m_state == XR_SESSION_STATE_FOCUSED; }
    const std::string& getRuntimeName() const { return m_runtime_name; }
    /** Whether an (optional) instance extension was enabled. */
    bool hasExtension(const char* name) const
    {
        for (const std::string& e : m_enabled_extensions)
            if (e == name)
                return true;
        return false;
    }
    /** Where the floating GUI quad is (world locked in LOCAL space), for
     *  the controller laser pointer. */
    bool getGUIQuad(XrPosef& pose, float& width, float& height) const
    {
        pose = m_ui_pose;
        width = m_ui_width_m;
        height = m_ui_height_m;
        return m_ui_placed;
    }
};   // VRManager

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
