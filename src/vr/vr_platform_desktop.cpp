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

#if defined(ENABLE_OPENXR) && !defined(ANDROID)

#include "vr/vr_platform.hpp"
#include "utils/log.hpp"

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <unknwn.h>
#  define XR_USE_PLATFORM_WIN32
#elif defined(__linux__)
#  include <X11/Xlib.h>
#  include <GL/glx.h>
#  define XR_USE_PLATFORM_XLIB
#endif
#define XR_USE_GRAPHICS_API_OPENGL
#include <openxr/openxr_platform.h>

#include <cstring>

namespace VR
{
// ----------------------------------------------------------------------------
class PlatformDesktop : public Platform
{
private:
#if defined(_WIN32)
    XrGraphicsBindingOpenGLWin32KHR m_binding;
#elif defined(__linux__)
    XrGraphicsBindingOpenGLXlibKHR m_binding;
#endif
public:
    bool initLoader() override { return true; }
    // ------------------------------------------------------------------------
    std::vector<const char*> getRequiredExtensions() const override
    {
        return { XR_KHR_OPENGL_ENABLE_EXTENSION_NAME };
    }
    // ------------------------------------------------------------------------
    const void* createInstanceNextChain() override { return nullptr; }
    // ------------------------------------------------------------------------
    bool checkGraphicsRequirements(XrInstance instance,
                                   XrSystemId system) override
    {
        PFN_xrGetOpenGLGraphicsRequirementsKHR fn = nullptr;
        if (XR_FAILED(xrGetInstanceProcAddr(instance,
            "xrGetOpenGLGraphicsRequirementsKHR", (PFN_xrVoidFunction*)&fn)) ||
            !fn)
            return false;
        XrGraphicsRequirementsOpenGLKHR req =
            { XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR };
        if (XR_FAILED(fn(instance, system, &req)))
            return false;
        Log::info("VR", "Runtime wants OpenGL %u.%u .. %u.%u",
            XR_VERSION_MAJOR(req.minApiVersionSupported),
            XR_VERSION_MINOR(req.minApiVersionSupported),
            XR_VERSION_MAJOR(req.maxApiVersionSupported),
            XR_VERSION_MINOR(req.maxApiVersionSupported));
        return true;
    }
    // ------------------------------------------------------------------------
    const void* getGraphicsBinding() override
    {
        memset(&m_binding, 0, sizeof(m_binding));
#if defined(_WIN32)
        m_binding.type = XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR;
        m_binding.hDC = wglGetCurrentDC();
        m_binding.hGLRC = wglGetCurrentContext();
        if (!m_binding.hDC || !m_binding.hGLRC)
        {
            Log::warn("VR", "No current WGL context (is STK using OpenGL?)");
            return nullptr;
        }
#elif defined(__linux__)
        Display* dpy = glXGetCurrentDisplay();
        GLXContext ctx = glXGetCurrentContext();
        GLXDrawable drawable = glXGetCurrentDrawable();
        if (!dpy || !ctx)
        {
            Log::warn("VR", "No current GLX context (Wayland/EGL is not "
                "supported yet, run STK with SDL_VIDEODRIVER=x11)");
            return nullptr;
        }
        int fbid = 0, screen = 0;
        glXQueryContext(dpy, ctx, GLX_FBCONFIG_ID, &fbid);
        glXQueryContext(dpy, ctx, GLX_SCREEN, &screen);
        const int attribs[] = { GLX_FBCONFIG_ID, fbid, None };
        int count = 0;
        GLXFBConfig* configs = glXChooseFBConfig(dpy, screen, attribs, &count);
        if (!configs || count < 1)
            return nullptr;
        XVisualInfo* vi = glXGetVisualFromFBConfig(dpy, configs[0]);
        m_binding.type = XR_TYPE_GRAPHICS_BINDING_OPENGL_XLIB_KHR;
        m_binding.xDisplay = dpy;
        m_binding.visualid = vi ? (uint32_t)vi->visualid : 0;
        m_binding.glxFBConfig = configs[0];
        m_binding.glxDrawable = drawable;
        m_binding.glxContext = ctx;
        if (vi) XFree(vi);
        XFree(configs);
#endif
        return &m_binding;
    }
    // ------------------------------------------------------------------------
    std::vector<uint32_t> enumerateImages(XrSwapchain swapchain) override
    {
        uint32_t count = 0;
        xrEnumerateSwapchainImages(swapchain, 0, &count, nullptr);
        std::vector<XrSwapchainImageOpenGLKHR> images(count,
            { XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR });
        xrEnumerateSwapchainImages(swapchain, count, &count,
            (XrSwapchainImageBaseHeader*)images.data());
        std::vector<uint32_t> out;
        for (auto& i : images)
            out.push_back(i.image);
        return out;
    }
};   // PlatformDesktop

// ----------------------------------------------------------------------------
std::unique_ptr<Platform> Platform::create()
{
    return std::unique_ptr<Platform>(new PlatformDesktop());
}   // create

}   // namespace VR

#endif   // ENABLE_OPENXR && !ANDROID
