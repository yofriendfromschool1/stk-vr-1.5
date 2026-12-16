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

// Standalone Android (Meta Quest / PICO) backend: OpenXR over OpenGL ES 3 and
// the EGL context SDL2 created for STK.

#if defined(ENABLE_OPENXR) && defined(ANDROID)

#include "vr/vr_platform.hpp"
#include "utils/log.hpp"

#include <EGL/egl.h>
#include <jni.h>
#include <SDL.h>

#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_OPENGL_ES
#include <openxr/openxr_platform.h>

#include <cstring>

namespace VR
{
class PlatformAndroid : public Platform
{
private:
    JavaVM* m_vm = nullptr;
    jobject m_activity = nullptr;
    XrInstanceCreateInfoAndroidKHR m_instance_android;
    XrGraphicsBindingOpenGLESAndroidKHR m_binding;

    bool fetchJava()
    {
        if (m_vm && m_activity)
            return true;
        JNIEnv* env = (JNIEnv*)SDL_AndroidGetJNIEnv();
        jobject activity = (jobject)SDL_AndroidGetActivity();
        if (!env || !activity)
            return false;
        env->GetJavaVM(&m_vm);
        m_activity = env->NewGlobalRef(activity);
        return m_vm && m_activity;
    }

public:
    bool initLoader() override
    {
        if (!fetchJava())
        {
            Log::warn("VR", "Cannot get the Java VM / activity from SDL");
            return false;
        }
        PFN_xrInitializeLoaderKHR init_loader = nullptr;
        if (XR_FAILED(xrGetInstanceProcAddr(XR_NULL_HANDLE,
            "xrInitializeLoaderKHR", (PFN_xrVoidFunction*)&init_loader)) ||
            !init_loader)
            return false;
        XrLoaderInitInfoAndroidKHR info = { XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR };
        info.applicationVM = m_vm;
        info.applicationContext = m_activity;
        return XR_SUCCEEDED(init_loader((XrLoaderInitInfoBaseHeaderKHR*)&info));
    }
    // ------------------------------------------------------------------------
    std::vector<const char*> getRequiredExtensions() const override
    {
        return { XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME,
                 XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME };
    }
    // ------------------------------------------------------------------------
    const void* createInstanceNextChain() override
    {
        if (!fetchJava())
            return nullptr;
        memset(&m_instance_android, 0, sizeof(m_instance_android));
        m_instance_android.type = XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR;
        m_instance_android.applicationVM = m_vm;
        m_instance_android.applicationActivity = m_activity;
        return &m_instance_android;
    }
    // ------------------------------------------------------------------------
    bool checkGraphicsRequirements(XrInstance instance,
                                   XrSystemId system) override
    {
        PFN_xrGetOpenGLESGraphicsRequirementsKHR fn = nullptr;
        if (XR_FAILED(xrGetInstanceProcAddr(instance,
            "xrGetOpenGLESGraphicsRequirementsKHR", (PFN_xrVoidFunction*)&fn)) ||
            !fn)
            return false;
        XrGraphicsRequirementsOpenGLESKHR req =
            { XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR };
        return XR_SUCCEEDED(fn(instance, system, &req));
    }
    // ------------------------------------------------------------------------
    const void* getGraphicsBinding() override
    {
        EGLDisplay dpy = eglGetCurrentDisplay();
        EGLContext ctx = eglGetCurrentContext();
        if (dpy == EGL_NO_DISPLAY || ctx == EGL_NO_CONTEXT)
            return nullptr;
        EGLint config_id = 0;
        eglQueryContext(dpy, ctx, EGL_CONFIG_ID, &config_id);
        const EGLint attribs[] = { EGL_CONFIG_ID, config_id, EGL_NONE };
        EGLConfig config = nullptr;
        EGLint num = 0;
        if (!eglChooseConfig(dpy, attribs, &config, 1, &num) || num < 1)
            return nullptr;
        memset(&m_binding, 0, sizeof(m_binding));
        m_binding.type = XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR;
        m_binding.display = dpy;
        m_binding.config = config;
        m_binding.context = ctx;
        return &m_binding;
    }
    // ------------------------------------------------------------------------
    std::vector<uint32_t> enumerateImages(XrSwapchain swapchain) override
    {
        uint32_t count = 0;
        xrEnumerateSwapchainImages(swapchain, 0, &count, nullptr);
        std::vector<XrSwapchainImageOpenGLESKHR> images(count,
            { XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR });
        xrEnumerateSwapchainImages(swapchain, count, &count,
            (XrSwapchainImageBaseHeader*)images.data());
        std::vector<uint32_t> out;
        for (auto& i : images)
            out.push_back(i.image);
        return out;
    }
};   // PlatformAndroid

// ----------------------------------------------------------------------------
std::unique_ptr<Platform> Platform::create()
{
    return std::unique_ptr<Platform>(new PlatformAndroid());
}   // create

}   // namespace VR

#endif   // ENABLE_OPENXR && ANDROID
