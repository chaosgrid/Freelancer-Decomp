// Private to NNNavMapDraw.cpp and NNNavMapZones.cpp: the constants and the drawing helpers
// both parts of the nav map's drawing use.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#pragma once

class CNNNavMap;
struct CI3DMathEngine;

float const NAV_MAP255 = 255.0f;
// The depth of the zone shading, terrain, trade lanes and group markers (one ulp above
// -0.55f).
float const NAV_MAP_ZONE_DEPTH = -0.5499999523162842f;
// A quarter turn as retail spells it (not the nearest double to pi/2).
double const NAV_MAP_QUARTER_TURN = 1.57079632675;
// The texture's centre line.
float const NAV_MAP_HALF = 0.5f;
// 1 in double.
double const NAV_MAP_ONE = 1.0;

// g_NavMapMath (NNNavMap.cpp), acquired on first use.
CI3DMathEngine* NavMapMath();

// The modelview every map drawer binds (DrawJumpLinks and the others): m_MapRotation
// with the offset (0, 0, depth), pushed through CI3DMathEngine::TransformXform of the zero
// vector, bound with Win3DBindModelview.
void BindMapModelview(CNNNavMap const* map, float depth);

// BindMapModelview, then lighting, depth test, culling and texturing off, blending on at
// SRCALPHA / INVSRCALPHA.
void BeginMapLines(CNNNavMap const* map, float depth);

// A band of two triangle pairs either side of from -> to, centerRGBA on the line, edgeRGBA at
// the edges (into the caller's triangle list).
void NavMapDrawBand(float const* from, float const* to, unsigned char const* centerRGBA,
                    unsigned char const* edgeRGBA, float width);
