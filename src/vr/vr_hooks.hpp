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

#ifndef HEADER_VR_HOOKS_HPP
#define HEADER_VR_HOOKS_HPP

/** The only header the rest of STK needs to include. Every function is a
 *  no-op when STK is built without -DUSE_OPENXR=ON, so call sites need no
 *  #ifdef. Everything here is client side and visual only. */
namespace VR
{
#ifdef ENABLE_OPENXR
/** Bring up OpenXR (needs the GL context). `force` = --vr was given.
 *  Returns false when running flat (no runtime/headset/disabled). */
bool init(bool force, bool simulate = false);
/** --vr-debug: log wheel anchors and resets. */
void setDebug(bool debug);
bool isDebug();
/** --vr-gl-debug: GL errors and driver messages with the pass they came from;
 *  debugPass() names what is drawn next. */
void setGLDebug(bool debug);
void debugPass(const char* name);
/** --vr-gl-layers: draw menus, HUD, keyboard and pointers into the eye images
 *  instead of using OpenXR quad layers. Before init(). */
void forceGLLayers();
void shutdown();
/** Releases VR's sounds; must run before STK destroys the audio context. */
void releaseAudio();
/** True when an OpenXR session exists. */
bool isActive();
/** Once per IrrDriver::update, before anything is simulated/rendered. */
void beginFrame();
/** Once per IrrDriver::update, right before the window buffer swap. Copies
 *  the 2D GUI into the headset and submits the frame. */
void endFrame(bool gui_visible);
/** Right before the window buffer swap: put the flat 2D GUI on the floating
 *  VR quad (menus, pause, results, lobby, VR settings ...). */
void presentGUI();
#else
inline bool init(bool, bool = false) { return false; }
inline void setDebug(bool) {}
inline bool isDebug() { return false; }
inline void setGLDebug(bool) {}
inline void debugPass(const char*) {}
inline void forceGLLayers() {}
inline void shutdown() {}
inline void releaseAudio() {}
inline bool isActive() { return false; }
inline void beginFrame() {}
inline void endFrame(bool) {}
inline void presentGUI() {}
#endif
}   // namespace VR

#endif
