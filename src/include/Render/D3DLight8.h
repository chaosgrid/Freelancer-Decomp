// D3DLight8, the Direct3D 8 light record (D3DLIGHT8) as the engine lights, Thorn's light
// entities and the room lights hold it.
//
// Exists only in this project.

#pragma once

#include "Math/Math3D.h" // Vector

#include <cstddef>

// D3DLIGHT8: 0x68 bytes.
struct D3DLight8
{
    int Type;               // +0x00 1 point, 2 spot, 3 directional
    float Diffuse[4];       // +0x04
    float Specular[4];      // +0x14
    float Ambient[4];       // +0x24
    Vector Position;        // +0x34
    Vector Direction;       // +0x40
    float Range;            // +0x4C
    float Falloff;          // +0x50
    float Attenuation[3];   // +0x54 constant, linear and quadratic factor
    float Theta;            // +0x60
    float Phi;              // +0x64
};

static_assert(sizeof(D3DLight8) == 0x68, "D3DLIGHT8 is 0x68 bytes");
static_assert(offsetof(D3DLight8, Position) == 0x34, "D3DLIGHT8 Position at +0x34");
static_assert(offsetof(D3DLight8, Attenuation) == 0x54, "D3DLIGHT8 Attenuation at +0x54");
static_assert(offsetof(D3DLight8, Phi) == 0x64, "D3DLIGHT8 Phi at +0x64");
