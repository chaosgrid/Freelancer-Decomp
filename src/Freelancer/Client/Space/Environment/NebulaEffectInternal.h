// Private to NebulaEffect.cpp, NebulaClouds.cpp and TexturePanels.cpp: the helpers more than
// one of them uses.
//
// Retail: freelancer.exe, Client\Space\Nebula.cpp, SpaceTerrainRenderComp.cpp and
// PlanetRing.cpp.

#pragma once

class INIReader;

// Defined in NebulaEffect.cpp.
// The "color" keys of FUN_00504e60 and FUN_00550240: three values, each * 1/255 (float
// 0x005c7f68) and stored as float, into Out[0..2].
void ReadColor255(INIReader& reader, float* out);

// Defined in NebulaClouds.cpp.
// FUN_00552420 (thiscall on the format id) — ids 10..14 (the DXT formats) have alpha.
unsigned char TextureFormatHasAlpha(int formatID);

// FUN_00552440 — XYZ/XYZRHW size from FVF low byte.
int FvfPositionBytes(unsigned char fvfLow);

// FUN_00552480 — diffuse (+normal) size from FVF low byte.
int FvfDiffuseNormalBytes(unsigned char fvfLow);

// Defined in TexturePanels.cpp.
// The colour sum the original computes with Vector::operator+= (FUN_004d7270, thiscall,
// RET 4) on a colour it holds as a Vector; the port holds it as float[3]. Retail's operand
// order.
float* Vec3AddInPlace(float* color, float const* other);
