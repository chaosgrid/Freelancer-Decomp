// Declarations of the IVP_U_BigVector growth helpers: grow and ensure_room of the 32-bit-header
// pointer array, here IVP_SurfaceManager_OutList.
//
// The layout and the retail addresses are in the block below.
//
// Retail: Common.dll (Ipion physics), IVP_U_BigVector.

#pragma once

// ============================================================================
// IVP_U_BigVector growth helpers (retail 0x0635d3e0 / 0x06350590).
//
// The vector is the 32-bit-header growable pointer array
// {capacity@+0, count@+4, elems@+8[, inline buffer @+0xc]} -- in this port
// IVP_SurfaceManager_OutList (ivp_physics/ivp_surface_manager.h). Not
// IVP_U_Vector, whose header fields are 16-bit. The two helpers are its members
// grow / ensure_room (defined in ivp_u_bigvector.cpp).
// ============================================================================

struct IVP_SurfaceManager_OutList;

