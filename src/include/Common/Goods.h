// Umbrella over the headers of the goods, equipment, base and room declarations of Common.dll:
// common_thornscript.h, common_hardpoint.h, common_roomdata.h, common_baseproperties.h,
// common_equipdesc.h, common_goodinfo.h, common_basedata.h, common_loadout.h and
// common_constants.h.
//
// Kept so that existing includes keep working; the declarations are in the narrow headers.
// Linked into freelancer.exe; not MSVCP60 STL. See docs/re/common.md (goods, loadouts, bases,
// rooms).
//
// Retail: Common.dll.

#pragma once

#include "EngBase/IEngineInstance.h" // InstanceIndex / ArchetypeIndex
#include "Exports.h"

// Common.dll goods / markets / bases / loadouts / constants.
// Linked into freelancer.exe. Not a Common.dll project. Not MSVCP60 STL.
// See docs/re/common.md (goods, loadouts, bases, rooms).

#include "Archetype.h"
#include "Csys.h"
#include "Text.h"      // FmtStr for MissionVendorProperties/NewsBroadcastProperties
#include "Reputation.h" // bodypart, accessory, Costume, CostumeDescriptions
#include "Net.h"        // Watchable
#include "MetaList.h"   // MetaList<T>, OwnerList<T> (GoodDescList)
#include "WeightedVector.h" // weighted_vector<T>
#include "Thorn/Thorn.h"       // ThornEntitySnap, ThornLightProps (thorn.dll's published layouts)

#include <cstdlib>
#include <list>
#include <map>
#include <utility>
#include <vector>

class INIReader;
struct CObject;
struct CGoodDescList;
class EquipDescList;

// weighted_vector<T> lives in common_weighted_vector.h (included above).

// thorn.dll IScriptEngine: declared in thorn_iface.h (included above).

#include "ThornScript.h"
#include "Hardpoint.h"
#include "RoomData.h"
#include "BaseProperties.h"
#include "EquipDesc.h"
#include "GoodList.h"
#include "BaseData.h"
#include "Loadout.h"
#include "Constants.h"
