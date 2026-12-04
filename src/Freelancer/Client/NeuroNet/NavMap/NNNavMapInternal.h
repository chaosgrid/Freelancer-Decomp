// Private to NNNavMapDraw.cpp and NNNavMapZones.cpp: the constants and the drawing helpers
// both parts of the nav map's drawing use.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#pragma once

class CNNNavMap;
struct CI3DMathEngine;

// DAT_005c75d8 -- 255.0f.
float const NAV_MAP255 = 255.0f;
// 0xbf0ccccc -- the depth of the zone shading, terrain, trade lanes and group markers (one
// ulp above -0.55f).
float const NAV_MAP_ZONE_DEPTH = -0.5499999523162842f;
// DAT_005d3e88 (double) -- a quarter turn as retail spells it (not the nearest double to
// pi/2: 0x3ff921fb54411744).
double const NAV_MAP_QUARTER_TURN = 1.57079632675;
// 0x3f000000 -- the texture's centre line.
float const NAV_MAP_HALF = 0.5f;
// DAT_005c89b8 (double).
double const NAV_MAP_ONE = 1.0;

// g_NavMapMath (NNNavMap.cpp), acquired on first use (FUN_005b73e0).
CI3DMathEngine* NavMapMath();

// The modelview every map drawer binds (inlined in FUN_00497360 and the others): the rotation +0x3d4 with the offset (0, 0, Depth), pushed through
// CI3DMathEngine::TransformXform (slot 10) of the zero vector, bound with FUN_00422690(0, ...).
void BindMapModelview(CNNNavMap const* map, float depth);

// BindMapModelview, then lighting, depth test, culling and texturing off, blending on at
// SRCALPHA / INVSRCALPHA.
void BeginMapLines(CNNNavMap const* map, float depth);

// FUN_00498470 (cdecl From, To by value, CenterRgba, EdgeRgba, Width) -- a band of two
// triangle pairs either side of From -> To, CenterRgba on the line, EdgeRgba at the edges
// (the caller's Win3DBegin(4) triangle list).
void NavMapDrawBand(float const* from, float const* to, unsigned char const* centerRGBA,
                    unsigned char const* edgeRGBA, float width);
