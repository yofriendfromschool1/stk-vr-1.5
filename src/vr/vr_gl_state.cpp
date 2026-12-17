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

#include "vr/vr_gl_state.hpp"

#include "utils/log.hpp"
#include "vr/vr_hooks.hpp"

#include <map>
#include <string>

#ifndef GL_FRAMEBUFFER_SRGB
#define GL_FRAMEBUFFER_SRGB 0x8DB9
#endif

namespace VR
{
namespace GL
{
StateGuard::StateGuard()
{
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &m_draw_fbo);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &m_read_fbo);
    glGetIntegerv(GL_CURRENT_PROGRAM, &m_program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &m_vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &m_array_buffer);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &m_active_texture);
    glGetIntegerv(GL_VIEWPORT, m_viewport);
    glGetIntegerv(GL_SCISSOR_BOX, m_scissor_box);
    glGetIntegerv(GL_BLEND_SRC_RGB, &m_blend_src_rgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &m_blend_dst_rgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &m_blend_src_a);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &m_blend_dst_a);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &m_blend_eq_rgb);
    glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &m_blend_eq_a);
    glGetIntegerv(GL_DEPTH_FUNC, &m_depth_func);
    glGetIntegerv(GL_CULL_FACE_MODE, &m_cull_face_mode);
    glGetBooleanv(GL_DEPTH_WRITEMASK, &m_depth_mask);
    glGetBooleanv(GL_COLOR_WRITEMASK, m_color_mask);
    m_scissor = glIsEnabled(GL_SCISSOR_TEST);
    m_blend = glIsEnabled(GL_BLEND);
    m_depth = glIsEnabled(GL_DEPTH_TEST);
    m_cull = glIsEnabled(GL_CULL_FACE);
    m_stencil = glIsEnabled(GL_STENCIL_TEST);
    m_srgb = GL_FALSE;
#ifndef USE_GLES2
    m_srgb = glIsEnabled(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_FRAMEBUFFER_SRGB);
#endif
    glActiveTexture(GL_TEXTURE0);
}   // StateGuard

// ----------------------------------------------------------------------------
static void set(GLenum cap, GLboolean on)
{
    if (on)
        glEnable(cap);
    else
        glDisable(cap);
}

StateGuard::~StateGuard()
{
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_draw_fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_read_fbo);
    glUseProgram(m_program);
    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_array_buffer);
    glViewport(m_viewport[0], m_viewport[1], m_viewport[2], m_viewport[3]);
    glScissor(m_scissor_box[0], m_scissor_box[1], m_scissor_box[2],
              m_scissor_box[3]);
    glBlendFuncSeparate(m_blend_src_rgb, m_blend_dst_rgb, m_blend_src_a,
                        m_blend_dst_a);
    glBlendEquationSeparate(m_blend_eq_rgb, m_blend_eq_a);
    glDepthFunc(m_depth_func);
    glCullFace(m_cull_face_mode);
    glDepthMask(m_depth_mask);
    glColorMask(m_color_mask[0], m_color_mask[1], m_color_mask[2],
                m_color_mask[3]);
    set(GL_SCISSOR_TEST, m_scissor);
    set(GL_BLEND, m_blend);
    set(GL_DEPTH_TEST, m_depth);
    set(GL_CULL_FACE, m_cull);
    set(GL_STENCIL_TEST, m_stencil);
#ifndef USE_GLES2
    set(GL_FRAMEBUFFER_SRGB, m_srgb);
#endif
    glActiveTexture(m_active_texture);
}   // ~StateGuard
}   // namespace GL

// ----------------------------------------------------------------------------
namespace
{
bool s_logging = false;
std::string s_pass = "start";
/** Each message is printed a few times only: it would repeat every frame. */
std::map<std::string, int> s_seen;

void report(const std::string& text)
{
    const std::string key = s_pass + ": " + text;
    if (s_seen[key]++ < 3)
        Log::warn("VRGLDebug", "[%s] %s", s_pass.c_str(), text.c_str());
}   // report

#ifndef USE_GLES2
void GLAPIENTRY debugMessage(GLenum source, GLenum type, GLuint id,
                             GLenum severity, GLsizei length,
                             const GLchar* message, const void* user)
{
    if (severity == GL_DEBUG_SEVERITY_NOTIFICATION ||
        type == GL_DEBUG_TYPE_PERFORMANCE || type == GL_DEBUG_TYPE_OTHER)
        return;
    report(message ? message : "(no text)");
}   // debugMessage
#endif
}   // anonymous

// ----------------------------------------------------------------------------
void initGLDebug()
{
    s_logging = true;
#ifndef USE_GLES2
    if (glDebugMessageCallback)
    {
        glEnable(GL_DEBUG_OUTPUT);
        glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
        glDebugMessageCallback(debugMessage, NULL);
        glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE, 0,
                              NULL, GL_TRUE);
        // one deliberate mistake, so that silence later means something
        s_pass = "self check";
        const size_t before = s_seen.size();
        glEnable(0);
        glGetError();
        Log::info("VRGLDebug", "Synchronous GL debug output on (self check %s)",
                  s_seen.size() > before ? "caught" : "NOT caught");
        s_pass = "start";
        return;
    }
#endif
    Log::info("VRGLDebug", "No debug output here: checking glGetError only");
}   // initGLDebug

// ----------------------------------------------------------------------------
/** Names what is drawn from here on; reports errors left by what came
 *  before. */
void debugPass(const char* name)
{
    if (!s_logging)
        return;
    for (int i = 0; i < 8; i++)
    {
        const GLenum error = glGetError();
        if (error == GL_NO_ERROR)
            break;
        char text[64];
        snprintf(text, sizeof(text), "GL error 0x%x", (unsigned)error);
        report(text);
    }
    s_pass = name;
}   // debugPass

}   // namespace VR

#endif   // ENABLE_OPENXR
