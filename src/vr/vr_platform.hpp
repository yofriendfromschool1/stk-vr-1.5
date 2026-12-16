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

#ifndef HEADER_VR_PLATFORM_HPP
#define HEADER_VR_PLATFORM_HPP

#ifdef ENABLE_OPENXR

#include <openxr/openxr.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace VR
{
/** Thin platform abstraction for everything in OpenXR session bring-up that
 *  differs between PCVR (OpenGL + Win32/Xlib) and standalone Android
 *  (OpenGL ES + EGL, loader init through JNI). */
class Platform
{
public:
    /** Creates the implementation for the platform STK is built for. */
    static std::unique_ptr<Platform> create();

    virtual ~Platform() {}

    /** Android: xrInitializeLoaderKHR (must precede any other XR call).
     *  Desktop: nothing to do. */
    virtual bool initLoader() = 0;

    /** Instance extensions that must be enabled (graphics + platform). */
    virtual std::vector<const char*> getRequiredExtensions() const = 0;

    /** Optional pNext chain for XrInstanceCreateInfo (Android: the
     *  XrInstanceCreateInfoAndroidKHR). nullptr when not needed. */
    virtual const void* createInstanceNextChain() = 0;

    /** Mandatory OpenGL(ES) version check; must run before session creation. */
    virtual bool checkGraphicsRequirements(XrInstance instance,
                                           XrSystemId system) = 0;

    /** Binding for the GL(ES) context that is current on this thread. Call
     *  only after the window / context exists. */
    virtual const void* getGraphicsBinding() = 0;

    /** Chooses the swapchain format (a GL internal format) out of the ones
     *  the runtime supports. Prefers GL_SRGB8_ALPHA8, which is correct for
     *  STK's final gamma-corrected output on both GL and GLES 3. */
    virtual bool selectSwapchainFormat(const std::vector<int64_t>& supported,
                                       int64_t& out_format)
    {
        // GL_SRGB8_ALPHA8, GL_RGBA8 (identical enums on GL and GLES 3)
        const int64_t preferred[] = { 0x8C43, 0x8058 };
        for (int64_t want : preferred)
            for (int64_t have : supported)
                if (have == want)
                {
                    out_format = want;
                    return true;
                }
        return false;
    }

    /** The GL texture names of a swapchain's images. */
    virtual std::vector<uint32_t> enumerateImages(XrSwapchain swapchain) = 0;
};   // Platform

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
