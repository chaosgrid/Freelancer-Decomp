// Private to NebulaEffect.cpp, NebulaClouds.cpp and TexturePanels.cpp: the helpers more than
// one of them uses.
//
// Retail: freelancer.exe, Client\Space\Nebula.cpp, SpaceTerrainRenderComp.cpp and
// PlanetRing.cpp.

#pragma once

class INIReader;

// Defined in NebulaEffect.cpp.
// The "color" keys of the nebula and terrain readers: three values, each * 1/255 and stored
// as float, into out[0..2].
void ReadColor255(INIReader& reader, float* out);

// Defined in NebulaClouds.cpp.
// Ids 10..14 (the DXT formats) have alpha.
unsigned char TextureFormatHasAlpha(int formatID);

// XYZ/XYZRHW size from FVF low byte.
int FvfPositionBytes(unsigned char fvfLow);

// Diffuse (+normal) size from FVF low byte.
int FvfDiffuseNormalBytes(unsigned char fvfLow);

// Defined in TexturePanels.cpp.
// The colour sum the original computes with Vector::operator+= on a colour it holds as a
// Vector; here the colour is a float[3]. The operand order is the original's.
float* Vec3AddInPlace(float* color, float const* other);
