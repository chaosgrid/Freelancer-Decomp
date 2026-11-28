// Includes the Windows SDK DirectSound 8 header with DIRECTSOUND_VERSION set to 0x0800.
//
// CoCreate still uses the retail IID, whose last word is E5 60, not the SDK's A7 70.
//
// Port-only: build shim for the modern Windows SDK; retail was built against the DirectX 8 SDK.

#pragma once


#ifndef DIRECTSOUND_VERSION
#define DIRECTSOUND_VERSION 0x0800
#endif

#include <windows.h>

#include <dsound.h>
