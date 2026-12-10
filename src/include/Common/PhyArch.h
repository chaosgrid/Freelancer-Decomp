// PhyArch: the physics archetype data of Common.dll, the physical parts of an archetype and the
// loader of the .sur collision surfaces (PhyArch::LoadSurfaces).
//
// LoadSurfaces is called from Archetype::Root::Load after the mesh is bound, and skips .sph files.
//
// Retail: Common.dll, namespace PhyArch.

#pragma once

#include "Exports.h"

#include "INIReader.h"

#include <map>
#include <vector>

// The library's compact surface (the 'surf' chunk of a .sur file, read verbatim). Only the
// pointer is handled on the PhySys side.
class IVP_Compact_Surface;

namespace PhyArch
{
    // One physical part of an archetype: the mapped value of Archetype::Root::PhyParts, which
    // GetPhyPart returns. Every special member below is exported, as in the original.
    struct COMMON_API Part
    {
        // NotFixed = 1, no surface, empty hardpoint vector. The extents are not written, as in
        // the original.
        Part();
        // Member copy -- the surface POINTER is copied, not the surface (retail only
        // copy-constructs from parts without one).
        Part(Part const& other);
        // Frees the surface and the hardpoint vector.
        ~Part();
        // Frees the own surface, copies NotFixed / extents / hardpoints and deep-copies the
        // source surface.
        Part& operator=(Part const& other);
        // Inlined by LoadSurfaces for a duplicate part id.
        void Clear();  // retail: clear

        // 1 from the ctor and Clear(), 0 from a '!fxd' chunk.
        unsigned char NotFixed;
        // The 'surf' chunk -- an IVP compact surface read into a 16-byte aligned block; its byte
        // size is max_deviation_and_size shifted right by 8.
        IVP_Compact_Surface* Surface;
        Vector ExtentsMin;                  // 'exts'
        Vector ExtentsMax;                  // 'exts'
        std::vector<unsigned> HardpointIDs; // 'hpid'
    };

    // Fills the caller's map, which is Archetype::Root::PhyParts. Modern std::map, same shape.
    COMMON_API bool __cdecl LoadSurfaces(char const* surPath, std::map<unsigned int, Part>& parts);

    // Lazily initialized default Part with unit box extents (-0.5..+0.5).
    COMMON_API Part const* __cdecl GetDefaultPart();

}
