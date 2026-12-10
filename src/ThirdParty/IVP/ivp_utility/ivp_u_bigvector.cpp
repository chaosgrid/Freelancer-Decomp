// Implementation of the IVP_U_BigVector growth helpers (ivp_u_bigvector.h).
//
// Retail: Common.dll (Ipion physics), IVP_U_BigVector.

#include "ivp_u_bigvector.h"

#include "../ivp_physics/ivp_surface_manager.h"

#include <cstdlib>

static_assert(sizeof(IVP_SurfaceManager_OutList) == 0xc, "the inline buffer starts right after the 12-byte header");

// The new buffer is OldCapacity*8+8 bytes; the old one is freed (and the field
// nulled) unless it is null or the inline buffer right after the header.
// Retail: 0x0635d3e0
void IVP_SurfaceManager_OutList::grow()
{
    void* newBuffer = malloc(static_cast<size_t>(Capacity) * 8 + 8);
    Capacity = Capacity * 2 + 1;
    int count = Count;
    IVP_Compact_Ledge** newElems = static_cast<IVP_Compact_Ledge**>(newBuffer);
    IVP_Compact_Ledge** oldElems = Elems;
    for (int i = 0; i < count; ++i)
    {
        newElems[i] = oldElems[i];
    }
    IVP_Compact_Ledge** oldBuffer = Elems;
    if (oldBuffer != reinterpret_cast<IVP_Compact_Ledge**>(this + 1) && oldBuffer != nullptr)
    {
        free(oldBuffer);
        Elems = nullptr;
    }
    Elems = newElems;
}

// Grow only when Count >= Capacity (signed).
// Retail: 0x06350590
void IVP_SurfaceManager_OutList::ensure_room()
{
    if (Count >= Capacity)
    {
        grow();
    }
}
