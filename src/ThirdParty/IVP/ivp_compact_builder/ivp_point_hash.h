// Point hashing shared by the IVP surface builders (the ledge-soup weld path and the pointsoup
// and polygon-convex chain): the key hash and compare functions for IVP_VHash point tables.
//
// The bodies live in ivp_surface_builder_ledge_soup.cpp.
//
// Retail: Common.dll (Ipion physics), the surface builders' point hash.

#pragma once

// CRC-32 of the first 12 bytes (x, y, z) of a point with the reflected table
// (polynomial 0xEDB88320), seed 0xffffffff, no final inversion, then OR
// 0x80000000 (the IVP_VHash "occupied" bit).
unsigned IVP_PointHashIndex(const void* Point);

// 1 when x, y and z match bit for bit, else 0. The compare function of every
// point hash table.
int IVP_PointHashCompare(const void* A, const void* B);
