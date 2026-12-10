// Declarations of IVP's aligned block allocator pair, ivp_malloc_aligned and ivp_free_aligned.
//
// Used for compact ledges and surfaces and by PhyArch and PhySys in src/Game/Common.
//
// Retail: Common.dll (Ipion physics), the IVP aligned allocator.

#pragma once

// ============================================================================
// IVP's aligned block allocator pair. The plain malloc / free / calloc
// wrappers next to them in the original are the CRT functions, called
// directly here.
//
// Users: compact ledges and surfaces (src/ThirdParty/IVP/ivp_compact_builder, the
// surface managers) and PhyArch / PhySys in src/Game/Common.
// ============================================================================

// Mallocs `size + align + 8` bytes, rounds up to `align` (a power
// of two at every call site), writes the 0x65981234 marker at the raw block
// start and keeps the raw pointer at result[-1]. The block is not zeroed.
void* __cdecl ivp_malloc_aligned(unsigned Size, unsigned Align);

// Frees the raw pointer kept at alignedPtr[-1]. No null check --
// every caller tests first.
void __cdecl ivp_free_aligned(void* AlignedPtr);
