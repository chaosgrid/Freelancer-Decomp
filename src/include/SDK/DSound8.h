// Includes the Windows SDK DirectSound 8 header with DIRECTSOUND_VERSION set to 0x0800.
//
// CoCreateInstance uses IID_DIRECT_SOUND_RETAIL from SoundManagerInternal.h and
// SoundStreamerInternal.h, whose last word is E5 60, not the SDK's A7 70.
//
// Port-only: build shim for the Windows SDK in place of the DirectX 8 SDK headers.

#pragma once


#ifndef DIRECTSOUND_VERSION
#define DIRECTSOUND_VERSION 0x0800
#endif

#include <windows.h>

#include <dsound.h>
