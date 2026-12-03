// Helpers shared by the CObject family translation units (Object.cpp,
// EngineObject.cpp, Simple.cpp, Projectile.cpp, Ship.cpp,
// Solar.cpp, Mine.cpp and Loot.cpp); internal to Common.dll, not exported.
//
// Defined in Object.cpp.

#pragma once

#include "Common/Object.h"

struct IObjDB;

namespace CmnCobject
{
    // World-space vector -> object space through the transposed orientation and the cached
    // 3DMathEngine's TransformMatrix (slot +0x2c); used by the init_physics of CGuided, CMine,
    // CCounterMeasure, CLoot and CShip.
    Vector RotateWorldToObjectSpace(Matrix const& orient, Vector const& world);

    // IObjDB slot 2 (GetZoneDB) -> Universe::ISystem slot 0: the system id the init_physics
    // family puts in PhySys::CreateParms::SystemId.

    unsigned GetObjectDBSystemID(IObjDB* db);

    // Element-wise copy of the 3x3 rotation.
    void CopyMatrix9(Matrix& dst, Matrix const& src);
}
