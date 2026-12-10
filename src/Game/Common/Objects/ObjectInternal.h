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
    // 3DMathEngine's TransformMatrix; used by the InitPhysics of CGuided, CMine,
    // CCounterMeasure, CLoot and CShip.
    Vector RotateWorldToObjectSpace(Matrix const& orient, Vector const& world);

    // IObjDB::GetZoneDB, then the system's GetID: the system id the InitPhysics family puts
    // in PhySys::CreateParms::SystemID.

    unsigned GetObjectDBSystemID(IObjDB* db);

    // Element-wise copy of the 3x3 rotation.
    void CopyMatrix9(Matrix& dst, Matrix const& src);
}
