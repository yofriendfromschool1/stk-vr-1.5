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

#ifndef HEADER_VR_AUDIO_HPP
#define HEADER_VR_AUDIO_HPP

#ifdef ENABLE_OPENXR

class AbstractKart;

namespace VR
{
/** Client side VR audio on top of STK's OpenAL context:
 *   - a soft wind loop, synthesised in memory, that follows the kart's speed,
 *   - a low-pass "inside the bubble" effect on every sound while the local
 *     kart carries a bubblegum shield.
 *  Only reads game state. */
namespace Audio
{
    /** Once per frame. `kart` is the local kart while actively racing, or
     *  NULL (menus, pause, no race): the wind then fades out and the muffle
     *  is lifted. */
    void update(float dt, const AbstractKart* kart);
    /** Releases the AL objects; call while the audio context still exists. */
    void shutdown();
}   // namespace Audio
}   // namespace VR

#endif   // ENABLE_OPENXR
#endif
