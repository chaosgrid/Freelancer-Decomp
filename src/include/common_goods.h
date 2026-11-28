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

#include "engine/engine_instance.h" // InstanceIndex / ArchetypeIndex
#include "common_exports.h"

// Common.dll goods / markets / bases / loadouts / constants.
// Linked into freelancer.exe. Not a Common.dll project. Not MSVCP60 STL.
// See docs/re/common.md (goods, loadouts, bases, rooms).

#include "common_archetype.h"
#include "common_csys.h"
#include "common_text.h"      // FmtStr for MissionVendorProperties/NewsBroadcastProperties
#include "common_reputation.h" // bodypart, accessory, Costume, CostumeDescriptions
#include "common_net.h"        // Watchable
#include "common_metalist.h"   // MetaList<T>, OwnerList<T> (GoodDescList)
#include "common_weighted_vector.h" // weighted_vector<T>
#include "thorn_iface.h"       // FThornEntitySnap, FThornLightProps (thorn.dll's published layouts)

#include <cstdlib>
#include <list>
#include <map>
#include <utility>
#include <vector>

class INI_Reader;
struct CObject;
struct GoodDescList;
class EquipDescList;

// weighted_vector<T> lives in common_weighted_vector.h (included above).

// thorn.dll IScriptEngine: declared in thorn_iface.h (included above).

#include "common_thornscript.h"
#include "common_hardpoint.h"
#include "common_roomdata.h"
#include "common_baseproperties.h"
#include "common_equipdesc.h"
#include "common_goodinfo.h"
#include "common_basedata.h"
#include "common_loadout.h"
#include "common_constants.h"
