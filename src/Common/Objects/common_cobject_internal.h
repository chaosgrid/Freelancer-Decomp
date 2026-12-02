// Helpers shared by the CObject family translation units (common_cobject.cpp,
// common_engineobject.cpp, common_csimple.cpp, common_cprojectile.cpp, common_cship.cpp,
// common_csolar.cpp, common_cmine.cpp and common_cloot.cpp); internal to Common.dll, not exported.
//
// Defined in common_cobject.cpp.

#pragma once

#include "common_cobject.h"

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
