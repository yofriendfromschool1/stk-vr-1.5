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

#ifndef HEADER_VR_GL_HPP
#define HEADER_VR_GL_HPP

#ifdef ENABLE_OPENXR

#include <irrlicht.h>

namespace VR
{
/** Small, self contained GL drawing helpers for the cockpit overlays. All
 *  shaders are written for both desktop GL 3.3 and OpenGL ES 3.0 (no
 *  desktop-only formats, no multisampled blits). */
namespace GL
{
    /** Per-eye camera matrices (Irrlicht row-vector convention, passed to the
     *  shaders unchanged, which GL reads as the transposed column matrix). */
    struct EyeMatrices
    {
        irr::core::matrix4 view;
        irr::core::matrix4 proj;
    };

    /** Writes the scene depth (STK's render target depth) into the currently
     *  bound framebuffer's depth buffer so overlays are depth tested against
     *  the real scene (kart body, wheel, track ...). Colour is untouched. */
    void copySceneDepth(unsigned scene_depth_tex, unsigned scene_w,
                        unsigned scene_h, unsigned target_w,
                        unsigned target_h);

    struct QuadDesc
    {
        irr::core::vector3df center;       // world space
        irr::core::vector3df half_x;       // right half extent vector
        irr::core::vector3df half_y;       // up half extent vector
        irr::core::vector3df normal;       // faces the viewer (for curving)
        float curve = 0.0f;                // 1 / radius, 0 = flat
        unsigned texture = 0;              // 0 = solid colour
        float color[4] = { 1, 1, 1, 1 };
        bool flip_u = false;               // mirror horizontally
        bool blend = true;
        bool depth_write = false;
        bool depth_test = true;
        /** Texture holds 2D UI blended over transparent black: colour is
         *  already premultiplied and alpha is squared. */
        bool premultiplied = false;
    };
    /** Draws one (optionally curved) textured/solid quad. */
    void drawQuad(const EyeMatrices& m, const QuadDesc& q);

    struct MeshVertex { float x, y, z, nx, ny, nz; };
    /** Draws a small lit solid mesh (wheel, hands). `model` maps mesh space
     *  to world space. */
    void drawMesh(const EyeMatrices& m, const irr::core::matrix4& model,
                  const MeshVertex* verts, unsigned num_verts,
                  const unsigned short* indices, unsigned num_indices,
                  const float rgb[3]);

    /** Sets the viewport to the whole window / target and keeps Irrlicht's
     *  cached viewport in step (it skips the GL call when unchanged, so raw
     *  glViewport() calls would otherwise leave the 2D GUI in a corner). */
    void resetViewport(unsigned w, unsigned h);

    /** Darkens the periphery around `cx, cy` (NDC). Fully clear inside
     *  `inner`, `strength` opaque from `outer` on (in NDC units). */
    void drawVignette(float cx, float cy, float inner, float outer,
                      float strength);

    /** Puts the state our overlays rely on in place (own vertex array, no
     *  scissor or culling, full colour mask) and remembers STK's sampler. */
    void beginOverlays();

    /** RGBA8 texture + framebuffer with linear filtering and no mipmaps,
     *  complete on GL 3.3 and GLES 3.0. */
    bool createColorTarget(unsigned w, unsigned h, unsigned& fbo,
                           unsigned& tex);
    /** Logs (also to logcat) when the bound framebuffer is incomplete. */
    bool checkFramebuffer(const char* what, unsigned w, unsigned h);
    void logErrors(const char* where);

    struct Vertex2D { float x, y, u, v; };
    /** Starts 2D drawing into an offscreen target; pixels, origin top left. */
    void beginTarget(unsigned fbo, unsigned w, unsigned h,
                     const float clear[4]);
    /** Triangle list into the current target. `texture` 0 = solid colour;
     *  `silhouette` keeps only the texture's alpha and takes the colour from
     *  `rgba` (whose alpha may exceed 1 to strengthen a faint image). */
    void draw2D(const Vertex2D* vertices, unsigned count, unsigned texture,
                const float rgba[4], bool silhouette = false);

    /** A vertex in OpenXR local space (pointer beams and panels). */
    struct XrVertex { float x, y, z, r, g, b, a, u, v; };
    /** XR_BEAM: soft edges towards |u| = 1. XR_DOT: a smooth disc with a glow
     *  in u,v -1..1. XR_IMAGE: `texture` as it is, opaque. XR_LAYER:
     *  `texture` over the target by its own premultiplied alpha. */
    enum XrShape
    { XR_FLAT = 0, XR_BEAM = 1, XR_DOT = 2, XR_IMAGE = 3, XR_LAYER = 4 };
    /** Fills the current target with `texture`; `tonemap` applies the main
     *  view's filmic curve to a picture that is still linear light. */
    void drawCopy(unsigned texture, bool tonemap);
    /** Blended with premultiplied alpha, without depth test. */
    void drawXr(const float view_projection[16], const XrVertex* vertices,
                unsigned count, unsigned texture, XrShape shape);

    /** Restores the GL state STK's renderer expects after our overlays. */
    void restoreState();
    void shutdown();
}   // namespace GL

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
