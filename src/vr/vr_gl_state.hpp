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

#ifndef HEADER_VR_GL_STATE_HPP
#define HEADER_VR_GL_STATE_HPP

#ifdef ENABLE_OPENXR

#include "graphics/gl_headers.hpp"

namespace VR
{
namespace GL
{
    /** Remembers the GL state STK's renderer relies on and puts it back when
     *  it goes out of scope; put one around anything VR draws or blits.
     *  Inside its scope GL_FRAMEBUFFER_SRGB is off: VR writes pictures that
     *  are already encoded, and a stray toggle would brighten a whole layer. */
    class StateGuard
    {
    private:
        GLint m_draw_fbo, m_read_fbo, m_program, m_vao, m_array_buffer;
        GLint m_active_texture, m_viewport[4], m_scissor_box[4];
        GLint m_blend_src_rgb, m_blend_dst_rgb, m_blend_src_a, m_blend_dst_a;
        GLint m_blend_eq_rgb, m_blend_eq_a, m_depth_func, m_cull_face_mode;
        GLboolean m_scissor, m_blend, m_depth, m_cull, m_stencil, m_srgb;
        GLboolean m_depth_mask, m_color_mask[4];

    public:
        StateGuard();
        ~StateGuard();
    };   // StateGuard
}   // namespace GL

/** --vr-gl-debug: GL errors and driver messages, with the pass they came
 *  from. Call once the context exists. */
void initGLDebug();

}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
