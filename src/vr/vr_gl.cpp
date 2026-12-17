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

#include "vr/vr_gl.hpp"

#include "graphics/gl_headers.hpp"
#include "graphics/irr_driver.hpp"
#include "utils/log.hpp"

#include <string>

namespace VR
{
namespace GL
{
#if defined(ANDROID) || defined(USE_GLES2)
static const char* HEADER = "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n";
#else
static const char* HEADER = "#version 330 core\n";
#endif

namespace
{
unsigned s_vao = 0;
unsigned s_vbo = 0, s_ibo = 0;

struct Prog { unsigned id = 0; };
Prog s_quad, s_depth, s_mesh, s_vignette, s_2d, s_xr, s_copy;

/** Our own samplers: what STK last bound to a texture unit would otherwise
 *  decide how our textures are read. In particular OpenGL ES can not sample a
 *  depth texture with a linear filter at all (it silently reads as garbage),
 *  which made every depth tested overlay disappear on Quest. */
unsigned s_linear = 0, s_nearest = 0;
GLint s_saved_sampler = 0;
unsigned s_target_w = 1, s_target_h = 1;

unsigned makeSampler(GLint filter)
{
    GLuint s = 0;
    glGenSamplers(1, &s);
    glSamplerParameteri(s, GL_TEXTURE_MIN_FILTER, filter);
    glSamplerParameteri(s, GL_TEXTURE_MAG_FILTER, filter);
    glSamplerParameteri(s, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(s, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(s, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    return s;
}

void bindTexture(unsigned texture, unsigned sampler)
{
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glBindSampler(0, sampler);
}

unsigned compile(const char* vs_src, const char* fs_src)
{
    auto build = [](GLenum type, const char* body) -> GLuint
    {
        GLuint s = glCreateShader(type);
        const std::string src = std::string(HEADER) + body;
        const char* c = src.c_str();
        glShaderSource(s, 1, &c, NULL);
        glCompileShader(s);
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok)
        {
            char log[1024];
            glGetShaderInfoLog(s, sizeof(log), NULL, log);
            Log::error("VR", "Shader compile error: %s", log);
        }
        return s;
    };
    GLuint vs = build(GL_VERTEX_SHADER, vs_src);
    GLuint fs = build(GL_FRAGMENT_SHADER, fs_src);
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok)
    {
        char log[1024] = { 0 };
        glGetProgramInfoLog(p, sizeof(log), NULL, log);
        Log::error("VR", "Shader link error: %s", log);
    }
    glDeleteShader(vs);
    glDeleteShader(fs);
    return p;
}

void ensureInit()
{
    if (s_vao)
        return;
    glGenVertexArrays(1, &s_vao);
    glGenBuffers(1, &s_vbo);
    glGenBuffers(1, &s_ibo);
    s_linear = makeSampler(GL_LINEAR);
    s_nearest = makeSampler(GL_NEAREST);

    s_2d.id = compile(R"(
uniform vec2 u_size;
layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_uv;
out vec2 v_uv;
void main()
{
    // target pixels with the origin at the top left
    gl_Position = vec4(a_pos.x / u_size.x * 2.0 - 1.0,
                       1.0 - a_pos.y / u_size.y * 2.0, 0.0, 1.0);
    v_uv = a_uv;
}
)", R"(
uniform sampler2D u_tex;
uniform vec4 u_color;
uniform int u_use_tex;
in vec2 v_uv;
out vec4 o_color;
void main()
{
    vec4 t = (u_use_tex != 0) ? texture(u_tex, v_uv) : vec4(1.0);
    if (u_use_tex == 2)
        t.rgb = vec3(1.0);    // only the image's shape, in our colour
    o_color = t * u_color;
}
)");

    s_copy.id = compile(R"(
out vec2 v_uv;
void main()
{
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    v_uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)", R"(
uniform sampler2D u_tex;
uniform int u_tonemap;
in vec2 v_uv;
out vec4 o_color;
void main()
{
    vec3 c = texture(u_tex, v_uv).rgb;
    if (u_tonemap != 0)
        c = (c * (6.9 * c + 0.5)) / (c * (5.2 * c + 1.7) + 0.06);
    o_color = vec4(c, 1.0);
}
)");

    s_xr.id = compile(R"(
uniform mat4 u_vp;
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec4 a_color;
layout(location = 2) in vec2 a_uv;
out vec4 v_color;
out vec2 v_uv;
void main()
{
    gl_Position = u_vp * vec4(a_pos, 1.0);
    v_color = a_color;
    v_uv = a_uv;
}
)", R"(
uniform sampler2D u_tex;
uniform int u_shape;
in vec4 v_color;
in vec2 v_uv;
out vec4 o_color;
void main()
{
    if (u_shape == 3)
    {
        o_color = vec4(texture(u_tex, v_uv).rgb, 1.0);
        return;
    }
    if (u_shape == 4)
    {
        o_color = texture(u_tex, v_uv);     // alpha is premultiplied already
        return;
    }
    float a = v_color.a;
    vec3 c = v_color.rgb;
    if (u_shape == 1)
        a *= 1.0 - smoothstep(0.25, 1.0, abs(v_uv.x));
    else if (u_shape == 2)
    {
        float d = length(v_uv);
        float core = 1.0 - smoothstep(0.50, 0.60, d);
        float ring = 1.0 - smoothstep(0.66, 0.74, d);
        float glow = 0.45 * (1.0 - smoothstep(0.60, 1.0, d));
        c = mix(vec3(0.05, 0.10, 0.18), c, core);   // dark rim, readable on white
        a *= max(ring, glow);
    }
    o_color = vec4(c * a, a);
}
)");

    s_quad.id = compile(R"(
uniform mat4 u_view;
uniform mat4 u_proj;
uniform vec3 u_center;
uniform vec3 u_ax;
uniform vec3 u_ay;
uniform vec3 u_normal;
uniform float u_curve;
const int SEGMENTS = 24;
out vec2 v_uv;
void main()
{
    int seg = gl_VertexID / 2;
    float t = float(seg) / float(SEGMENTS) * 2.0 - 1.0;
    float s = (gl_VertexID % 2 == 0) ? -1.0 : 1.0;
    vec3 p = u_center + u_ay * s;
    float halfw = length(u_ax);
    if (u_curve > 0.0)
    {
        float phi = t * halfw * u_curve;
        p += (u_ax / halfw) * (sin(phi) / u_curve) +
             u_normal * ((1.0 - cos(phi)) / u_curve);
    }
    else
        p += u_ax * t;
    gl_Position = u_proj * (u_view * vec4(p, 1.0));
    v_uv = vec2(t * 0.5 + 0.5, s * 0.5 + 0.5);
}
)", R"(
uniform sampler2D u_tex;
uniform vec4 u_color;
uniform float u_flip;
uniform int u_use_tex;
uniform int u_premultiplied;
in vec2 v_uv;
out vec4 o_color;
void main()
{
    vec2 uv = vec2(mix(v_uv.x, 1.0 - v_uv.x, u_flip), v_uv.y);
    vec4 c = (u_use_tex != 0) ? texture(u_tex, uv) * u_color : u_color;
    if (u_premultiplied != 0)
    {
        vec4 t = texture(u_tex, uv);
        c = vec4(t.rgb, sqrt(t.a)) * u_color.a;
    }
    o_color = c;
}
)");

    s_vignette.id = compile(R"(
out vec2 v_ndc;
void main()
{
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2) * 2.0 - 1.0;
    v_ndc = p;
    gl_Position = vec4(p, 0.0, 1.0);
}
)", R"(
uniform vec2 u_center;
uniform vec3 u_params;   // inner, outer, strength
in vec2 v_ndc;
out vec4 o_color;
void main()
{
    float d = length(v_ndc - u_center);
    o_color = vec4(0.0, 0.0, 0.0,
                   u_params.z * smoothstep(u_params.x, u_params.y, d));
}
)");

    s_depth.id = compile(R"(
void main()
{
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)", R"(
uniform sampler2D u_depth;
uniform vec2 u_scene_size;
uniform vec2 u_target_size;
out vec4 o_color;
void main()
{
    vec2 uv = gl_FragCoord.xy / u_target_size;
    float d = texelFetch(u_depth, ivec2(uv * u_scene_size), 0).r;
    gl_FragDepth = d;
    o_color = vec4(0.0);
}
)");

    s_mesh.id = compile(R"(
uniform mat4 u_view;
uniform mat4 u_proj;
uniform mat4 u_model;
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_nrm;
out vec3 v_nrm;
void main()
{
    vec4 w = u_model * vec4(a_pos, 1.0);
    v_nrm = mat3(u_model) * a_nrm;
    gl_Position = u_proj * (u_view * w);
}
)", R"(
uniform vec3 u_rgb;
in vec3 v_nrm;
out vec4 o_color;
void main()
{
    vec3 n = normalize(v_nrm);
    float l = 0.35 + 0.65 * max(dot(n, normalize(vec3(0.3, 0.9, -0.4))), 0.0);
    o_color = vec4(u_rgb * l, 1.0);
}
)");
}

void setMats(unsigned prog, const EyeMatrices& m)
{
    glUniformMatrix4fv(glGetUniformLocation(prog, "u_view"), 1, GL_FALSE,
                       m.view.pointer());
    glUniformMatrix4fv(glGetUniformLocation(prog, "u_proj"), 1, GL_FALSE,
                       m.proj.pointer());
}
}   // anonymous

// ----------------------------------------------------------------------------
void copySceneDepth(unsigned scene_depth_tex, unsigned scene_w,
                    unsigned scene_h, unsigned target_w, unsigned target_h)
{
    if (!scene_depth_tex)
        return;
    ensureInit();
    glUseProgram(s_depth.id);
    glBindVertexArray(s_vao);
    bindTexture(scene_depth_tex, s_nearest);
    glUniform1i(glGetUniformLocation(s_depth.id, "u_depth"), 0);
    glUniform2f(glGetUniformLocation(s_depth.id, "u_scene_size"),
                (float)scene_w, (float)scene_h);
    glUniform2f(glGetUniformLocation(s_depth.id, "u_target_size"),
                (float)target_w, (float)target_h);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glDepthMask(GL_TRUE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthFunc(GL_LEQUAL);
    glBindTexture(GL_TEXTURE_2D, 0);
}   // copySceneDepth

// ----------------------------------------------------------------------------
void drawQuad(const EyeMatrices& m, const QuadDesc& q)
{
    ensureInit();
    glUseProgram(s_quad.id);
    glBindVertexArray(s_vao);
    setMats(s_quad.id, m);
    glUniform3f(glGetUniformLocation(s_quad.id, "u_center"),
                q.center.X, q.center.Y, q.center.Z);
    glUniform3f(glGetUniformLocation(s_quad.id, "u_ax"),
                q.half_x.X, q.half_x.Y, q.half_x.Z);
    glUniform3f(glGetUniformLocation(s_quad.id, "u_ay"),
                q.half_y.X, q.half_y.Y, q.half_y.Z);
    glUniform3f(glGetUniformLocation(s_quad.id, "u_normal"),
                q.normal.X, q.normal.Y, q.normal.Z);
    glUniform1f(glGetUniformLocation(s_quad.id, "u_curve"), q.curve);
    glUniform4fv(glGetUniformLocation(s_quad.id, "u_color"), 1, q.color);
    glUniform1f(glGetUniformLocation(s_quad.id, "u_flip"), q.flip_u ? 1.0f : 0.0f);
    glUniform1i(glGetUniformLocation(s_quad.id, "u_use_tex"), q.texture ? 1 : 0);
    glUniform1i(glGetUniformLocation(s_quad.id, "u_premultiplied"),
                q.premultiplied ? 1 : 0);
    if (q.texture)
    {
        bindTexture(q.texture, s_linear);
        glUniform1i(glGetUniformLocation(s_quad.id, "u_tex"), 0);
    }
    if (q.depth_test)
        glEnable(GL_DEPTH_TEST);
    else
        glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(q.depth_write ? GL_TRUE : GL_FALSE);
    glDisable(GL_CULL_FACE);
    if (q.blend)
    {
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(q.premultiplied ? GL_ONE : GL_SRC_ALPHA,
                    GL_ONE_MINUS_SRC_ALPHA);
    }
    else
        glDisable(GL_BLEND);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 2 * 25);
    glBindTexture(GL_TEXTURE_2D, 0);
}   // drawQuad

// ----------------------------------------------------------------------------
void drawMesh(const EyeMatrices& m, const irr::core::matrix4& model,
              const MeshVertex* verts, unsigned num_verts,
              const unsigned short* indices, unsigned num_indices,
              const float rgb[3])
{
    ensureInit();
    glUseProgram(s_mesh.id);
    glBindVertexArray(s_vao);
    setMats(s_mesh.id, m);
    glUniformMatrix4fv(glGetUniformLocation(s_mesh.id, "u_model"), 1, GL_FALSE,
                       model.pointer());
    glUniform3fv(glGetUniformLocation(s_mesh.id, "u_rgb"), 1, rgb);

    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glBufferData(GL_ARRAY_BUFFER, num_verts * sizeof(MeshVertex), verts,
                 GL_STREAM_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, num_indices * sizeof(unsigned short),
                 indices, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex),
                          (void*)(3 * sizeof(float)));
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDrawElements(GL_TRIANGLES, num_indices, GL_UNSIGNED_SHORT, 0);
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}   // drawMesh

// ----------------------------------------------------------------------------
void resetViewport(unsigned w, unsigned h)
{
    irr::video::IVideoDriver* d = irr_driver->getVideoDriver();
    d->setViewPort(irr::core::recti(0, 0, 1, 1));      // defeat the cache
    d->setViewPort(irr::core::recti(0, 0, w, h));
    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST);
}   // resetViewport

// ----------------------------------------------------------------------------
void drawVignette(float cx, float cy, float inner, float outer, float strength)
{
    ensureInit();
    glUseProgram(s_vignette.id);
    glBindVertexArray(s_vao);
    glUniform2f(glGetUniformLocation(s_vignette.id, "u_center"), cx, cy);
    glUniform3f(glGetUniformLocation(s_vignette.id, "u_params"), inner, outer,
                strength);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_BLEND);
}   // drawVignette

// ----------------------------------------------------------------------------
void beginOverlays()
{
    ensureInit();
    glBindVertexArray(s_vao);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_SAMPLER_BINDING, &s_saved_sampler);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
}   // beginOverlays

// ----------------------------------------------------------------------------
bool createColorTarget(unsigned w, unsigned h, unsigned& fbo, unsigned& tex)
{
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                           GL_TEXTURE_2D, tex, 0);
    const bool ok = checkFramebuffer("overlay target", w, h);
    glBindFramebuffer(GL_FRAMEBUFFER, irr_driver->getDefaultFramebuffer());
    return ok;
}   // createColorTarget

// ----------------------------------------------------------------------------
bool checkFramebuffer(const char* what, unsigned w, unsigned h)
{
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status == GL_FRAMEBUFFER_COMPLETE)
        return true;
    Log::error("VR", "Incomplete %ux%u framebuffer (%s): status 0x%x", w, h,
               what, (unsigned)status);
    return false;
}   // checkFramebuffer

// ----------------------------------------------------------------------------
void logErrors(const char* where)
{
    // a few reports are enough to diagnose; never flood the log
    static int budget = 8;
    for (GLenum e = glGetError(); e != GL_NO_ERROR && budget > 0;
         e = glGetError(), budget--)
        Log::error("VR", "GL error 0x%x in %s", (unsigned)e, where);
}   // logErrors

// ----------------------------------------------------------------------------
void beginTarget(unsigned fbo, unsigned w, unsigned h, const float clear[4])
{
    s_target_w = w;
    s_target_h = h;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    if (clear)
    {
        glClearColor(clear[0], clear[1], clear[2], clear[3]);
        glClear(GL_COLOR_BUFFER_BIT);
    }
}   // beginTarget

// ----------------------------------------------------------------------------
void draw2D(const Vertex2D* v, unsigned count, unsigned texture,
            const float rgba[4], bool silhouette)
{
    if (!count)
        return;
    ensureInit();
    glUseProgram(s_2d.id);
    glBindVertexArray(s_vao);
    glUniform2f(glGetUniformLocation(s_2d.id, "u_size"), (float)s_target_w,
                (float)s_target_h);
    glUniform4fv(glGetUniformLocation(s_2d.id, "u_color"), 1, rgba);
    glUniform1i(glGetUniformLocation(s_2d.id, "u_use_tex"),
                texture ? (silhouette ? 2 : 1) : 0);
    if (texture)
    {
        bindTexture(texture, s_linear);
        glUniform1i(glGetUniformLocation(s_2d.id, "u_tex"), 0);
    }
    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glBufferData(GL_ARRAY_BUFFER, count * sizeof(Vertex2D), v, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex2D), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex2D),
                          (void*)(2 * sizeof(float)));
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    // keeps the target's alpha meaningful for the later composite
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                        GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLES, 0, count);
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}   // draw2D

// ----------------------------------------------------------------------------
void drawCopy(unsigned texture, bool tonemap)
{
    ensureInit();
    glUseProgram(s_copy.id);
    glBindVertexArray(s_vao);
    bindTexture(texture, s_linear);
    glUniform1i(glGetUniformLocation(s_copy.id, "u_tex"), 0);
    glUniform1i(glGetUniformLocation(s_copy.id, "u_tonemap"), tonemap ? 1 : 0);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}   // drawCopy

// ----------------------------------------------------------------------------
void drawXr(const float view_projection[16], const XrVertex* v, unsigned count,
            unsigned texture, XrShape shape)
{
    if (!count)
        return;
    ensureInit();
    glUseProgram(s_xr.id);
    glBindVertexArray(s_vao);
    glUniformMatrix4fv(glGetUniformLocation(s_xr.id, "u_vp"), 1, GL_FALSE,
                       view_projection);
    glUniform1i(glGetUniformLocation(s_xr.id, "u_shape"), (int)shape);
    if (texture)
    {
        bindTexture(texture, s_linear);
        glUniform1i(glGetUniformLocation(s_xr.id, "u_tex"), 0);
    }
    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glBufferData(GL_ARRAY_BUFFER, count * sizeof(XrVertex), v, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(XrVertex), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(XrVertex),
                          (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(XrVertex),
                          (void*)(7 * sizeof(float)));
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLES, 0, count);
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(2);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}   // drawXr

// ----------------------------------------------------------------------------
void restoreState()
{
    glBindSampler(0, (GLuint)s_saved_sampler);
    glBindVertexArray(0);
    glUseProgram(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}   // restoreState

// ----------------------------------------------------------------------------
void shutdown()
{
    if (!s_vao)
        return;
    glDeleteVertexArrays(1, &s_vao);
    glDeleteBuffers(1, &s_vbo);
    glDeleteBuffers(1, &s_ibo);
    glDeleteProgram(s_quad.id);
    glDeleteProgram(s_depth.id);
    glDeleteProgram(s_mesh.id);
    glDeleteProgram(s_vignette.id);
    glDeleteProgram(s_2d.id);
    glDeleteProgram(s_xr.id);
    glDeleteProgram(s_copy.id);
    glDeleteSamplers(1, &s_linear);
    glDeleteSamplers(1, &s_nearest);
    s_vao = 0;
}   // shutdown

}   // namespace GL
}   // namespace VR

#endif   // ENABLE_OPENXR
