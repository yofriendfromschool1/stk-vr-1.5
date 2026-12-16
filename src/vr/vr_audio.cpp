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

#include "vr/vr_audio.hpp"

#ifdef ENABLE_SOUND

#include "audio/sfx_manager.hpp"
#include "config/user_config.hpp"
#include "items/attachment.hpp"
#include "karts/abstract_kart.hpp"
#include "karts/kart_properties.hpp"
#include "utils/log.hpp"

#ifdef __APPLE__
#  include <OpenAL/al.h>
#  include <OpenAL/alc.h>
#else
#  include <AL/al.h>
#  include <AL/alc.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace VR
{
namespace Audio
{
namespace
{
// ALC_EXT_EFX values and entry points (declared here so no efx.h is needed)
const ALenum EFX_FILTER_TYPE     = 0x8001;
const ALenum EFX_FILTER_LOWPASS  = 0x0001;
const ALenum EFX_LOWPASS_GAIN    = 0x0001;
const ALenum EFX_LOWPASS_GAINHF  = 0x0002;
const ALenum EFX_DIRECT_FILTER   = 0x20005;
const ALint  EFX_FILTER_NULL     = 0;
typedef void (AL_APIENTRY *GenFilters)(ALsizei, ALuint*);
typedef void (AL_APIENTRY *DeleteFilters)(ALsizei, const ALuint*);
typedef void (AL_APIENTRY *Filteri)(ALuint, ALenum, ALint);
typedef void (AL_APIENTRY *Filterf)(ALuint, ALenum, ALfloat);

const float WIND_MAX_GAIN = 0.16f;
/** Muffled values inside the bubble. */
const float SHIELD_GAIN = 0.85f, SHIELD_GAINHF = 0.25f;
/** Highest OpenAL source name examined. OpenAL Soft (all platforms we ship)
 *  numbers sources 1..n, so this covers every SFX and music source. */
const ALuint MAX_SOURCE_NAME = 1024;

bool s_ready = false, s_failed = false;
ALuint s_buffer = 0, s_wind = 0, s_filter = 0;
bool s_efx = false;
Filterf s_filterf = NULL;
DeleteFilters s_delete_filters = NULL;
float s_wind_level = 0.0f;     // smoothed speed factor 0..1
float s_muffle = 0.0f;         // 0 = clear, 1 = inside the bubble
bool s_was_muffled = false;

// ----------------------------------------------------------------------------
/** Two seconds of warm noise: pink noise through a low-pass, with the end
 *  cross faded into the start so the loop has no seam. */
std::vector<short> synthesizeWind(int rate)
{
    const int len = rate * 3, fade = rate / 2;
    std::vector<float> raw(len + fade);
    unsigned seed = 0x5eed1234u;
    float b0 = 0, b1 = 0, b2 = 0, lp1 = 0, lp2 = 0;
    const float a = 1.0f - expf(-2.0f * 3.14159265f * 750.0f / rate);
    for (float& out : raw)
    {
        seed = seed * 1664525u + 1013904223u;
        const float white = (float)(seed >> 8) / 8388608.0f - 1.0f;
        // Paul Kellet's economy pink filter
        b0 = 0.99765f * b0 + white * 0.0990460f;
        b1 = 0.96300f * b1 + white * 0.2965164f;
        b2 = 0.57000f * b2 + white * 1.0526913f;
        const float pink = b0 + b1 + b2 + white * 0.1848f;
        lp1 += (pink - lp1) * a;
        lp2 += (lp1 - lp2) * a;
        out = lp2;
    }
    for (int i = 0; i < fade; i++)
    {
        const float t = (float)i / fade;
        raw[i] = raw[i] * sqrtf(t) + raw[len + i] * sqrtf(1.0f - t);
    }
    float peak = 1e-3f;
    for (int i = 0; i < len; i++)
        peak = std::max(peak, std::fabs(raw[i]));
    std::vector<short> pcm(len);
    for (int i = 0; i < len; i++)
        pcm[i] = (short)(raw[i] / peak * 0.9f * 32767.0f);
    return pcm;
}   // synthesizeWind

// ----------------------------------------------------------------------------
bool init()
{
    if (s_ready)
        return true;
    if (s_failed || !SFXManager::get() || !SFXManager::get()->sfxAllowed())
        return false;
    ALCcontext* ctx = alcGetCurrentContext();
    if (!ctx)
        return false;
    alGetError();
    const int rate = 22050;
    const std::vector<short> pcm = synthesizeWind(rate);
    alGenBuffers(1, &s_buffer);
    alBufferData(s_buffer, AL_FORMAT_MONO16, pcm.data(),
                 (ALsizei)(pcm.size() * sizeof(short)), rate);
    alGenSources(1, &s_wind);
    alSourcei(s_wind, AL_BUFFER, (ALint)s_buffer);
    alSourcei(s_wind, AL_LOOPING, AL_TRUE);
    alSourcei(s_wind, AL_SOURCE_RELATIVE, AL_TRUE);     // always "at the ears"
    alSource3f(s_wind, AL_POSITION, 0.0f, 0.0f, 0.0f);
    alSourcef(s_wind, AL_ROLLOFF_FACTOR, 0.0f);
    alSourcef(s_wind, AL_GAIN, 0.0f);
    if (alGetError() != AL_NO_ERROR)
    {
        Log::warn("VRAudio", "Could not create the wind loop");
        s_failed = true;
        return false;
    }

    s_efx = alcIsExtensionPresent(alcGetContextsDevice(ctx), "ALC_EXT_EFX") &&
            getenv("STK_VR_NO_EFX") == NULL;
    if (s_efx)
    {
        GenFilters gen = (GenFilters)alGetProcAddress("alGenFilters");
        Filteri filteri = (Filteri)alGetProcAddress("alFilteri");
        s_filterf = (Filterf)alGetProcAddress("alFilterf");
        s_delete_filters = (DeleteFilters)alGetProcAddress("alDeleteFilters");
        s_efx = gen && filteri && s_filterf && s_delete_filters;
        if (s_efx)
        {
            gen(1, &s_filter);
            filteri(s_filter, EFX_FILTER_TYPE, EFX_FILTER_LOWPASS);
            s_efx = alGetError() == AL_NO_ERROR;
        }
    }
    Log::info("VRAudio", "Wind loop ready, shield muffling via %s",
              s_efx ? "EFX low-pass" : "gain damping (no EFX)");
    s_ready = true;
    return true;
}   // init

// ----------------------------------------------------------------------------
void setFilterOnAllSources(ALint filter)
{
    for (ALuint s = 1; s <= MAX_SOURCE_NAME; s++)
        if (alIsSource(s))
            alSourcei(s, EFX_DIRECT_FILTER, filter);
}   // setFilterOnAllSources

// ----------------------------------------------------------------------------
void applyMuffle()
{
    if (s_muffle <= 0.0f)
    {
        if (s_was_muffled)
        {
            s_was_muffled = false;
            if (s_efx)
                setFilterOnAllSources(EFX_FILTER_NULL);
            else
                alListenerf(AL_GAIN, 1.0f);
        }
        return;
    }
    s_was_muffled = true;
    if (s_efx)
    {
        s_filterf(s_filter, EFX_LOWPASS_GAIN,
                  1.0f + (SHIELD_GAIN - 1.0f) * s_muffle);
        s_filterf(s_filter, EFX_LOWPASS_GAINHF,
                  1.0f + (SHIELD_GAINHF - 1.0f) * s_muffle);
        // (re-)attached every frame: filters are copied on assignment, and
        // sounds that start while shielded must be muffled too
        setFilterOnAllSources((ALint)s_filter);
    }
    else
        alListenerf(AL_GAIN, 1.0f - 0.4f * s_muffle);
}   // applyMuffle
}   // anonymous namespace

// ----------------------------------------------------------------------------
void update(float dt, const AbstractKart* kart)
{
    if (!init())
        return;
    AbstractKart* k = const_cast<AbstractKart*>(kart);

    // ---- wind -------------------------------------------------------------
    float target = 0.0f;
    if (k)
    {
        const float top = std::max(5.0f,
                                   k->getKartProperties()->getEngineMaxSpeed());
        target = std::max(0.0f, std::min(1.0f, std::fabs(k->getSpeed()) / top));
    }
    // fade out quickly when pausing, follow the speed smoothly otherwise
    s_wind_level += (target - s_wind_level) *
                    std::min(1.0f, dt * (k ? 3.0f : 10.0f));
    const float setting = std::max(0.0f, std::min(1.0f,
                              (float)UserConfigParams::m_vr_wind_volume));
    const float sfx = SFXManager::get()->sfxAllowed() ?
        std::max(0.0f, std::min(1.0f, (float)UserConfigParams::m_sfx_volume))
        : 0.0f;
    const float gain = WIND_MAX_GAIN * powf(s_wind_level, 1.6f) * setting * sfx;

    ALint state = 0;
    alGetSourcei(s_wind, AL_SOURCE_STATE, &state);
    if (gain > 0.001f)
    {
        alSourcef(s_wind, AL_GAIN, gain);
        alSourcef(s_wind, AL_PITCH, 0.85f + 0.3f * s_wind_level);
        if (state != AL_PLAYING)
            alSourcePlay(s_wind);
    }
    else if (state == AL_PLAYING)
        alSourcePause(s_wind);

    static const bool trace = getenv("STK_VR_DEBUG_AUDIO") != NULL;
    static float since = 0.0f;
    since += dt;

    // ---- bubblegum shield -------------------------------------------------
    bool shielded = false;
    if (k && k->getAttachment())
    {
        const Attachment::AttachmentType a = k->getAttachment()->getType();
        shielded = a == Attachment::ATTACH_BUBBLEGUM_SHIELD ||
                   a == Attachment::ATTACH_NOLOK_BUBBLEGUM_SHIELD;
    }
    // developer switch for --vr-sim: pretend a shield is up
    static const bool fake = getenv("STK_VR_SIM_SHIELD") != NULL;
    if (fake && k)
        shielded = true;
    // muffles quickly, clears the moment the bubble bursts
    s_muffle = shielded ? std::min(1.0f, s_muffle + dt * 8.0f)
                        : std::max(0.0f, s_muffle - dt * 10.0f);
    applyMuffle();

    if (trace && since > 1.0f)
    {
        since = 0.0f;
        Log::info("VRAudio", "speed factor %.2f wind gain %.3f muffle %.2f",
                  s_wind_level, gain, s_muffle);
    }
    alGetError();   // never leave an error behind for STK's own checks
}   // update

// ----------------------------------------------------------------------------
void shutdown()
{
    if (!s_ready || !alcGetCurrentContext())
    {
        s_ready = false;
        return;
    }
    s_muffle = 0.0f;
    applyMuffle();
    alSourceStop(s_wind);
    alDeleteSources(1, &s_wind);
    alDeleteBuffers(1, &s_buffer);
    if (s_efx && s_delete_filters)
        s_delete_filters(1, &s_filter);
    alGetError();
    s_ready = false;
}   // shutdown

}   // namespace Audio
}   // namespace VR

#else   // !ENABLE_SOUND

namespace VR
{
namespace Audio
{
    void update(float, const AbstractKart*) {}
    void shutdown() {}
}
}

#endif   // ENABLE_SOUND
#endif   // ENABLE_OPENXR
