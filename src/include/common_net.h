// Umbrella over the networking and state-machine headers of Common.dll: common_watchable.h,
// common_marshalbuffer.h, common_statemachine.h, common_playeraccount.h and
// common_exclusionzone.h.
//
// Kept so that existing includes keep working; the declarations are in the narrow headers.
// IsMPServer and SetIsMPServer are declared here.
//
// Retail: Common.dll.

#pragma once

#include "common_exports.h"

// Common.dll NET batch — MarshalBuffer, Exclusion, StateMachine*, CPlayerAccount,
// MPCritSec, MessageHandler, CommReferrable, Watchable, CMD5Hash (forward).
//
// CMD5Hash itself lives in src/include/md5hash.h (MD5HASH_API). We forward-declare only.
// FmtStr (common_text.h), EquipDescList (common_equipdesc.h) and GoodDescList
// (common_goodinfo.h) are forward-declared here.

#include <cstddef>
#include <cstring>
#include <list>
#include <string>
#include "common_universe.h" // Universe::IZone
#include "common_reputation.h" // TString<N> (used by CommReferrable::GetMsgIdPrefix)
#include <windows.h>           // CRITICAL_SECTION (MPCritSec); already reached via common_text.h

// ---------------------------------------------------------------------------
// Forward declarations for types used by MarshalBuffer
// ---------------------------------------------------------------------------

struct FmtStr;          // common_text.h
class EquipDescList;    // common_equipdesc.h
struct GoodDescList;    // common_goodinfo.h

// Costume is already defined in common_reputation.h
#include "common_reputation.h"

class INI_Reader;       // common_ini.h — full definition available at link time

COMMON_API bool __cdecl IsMPServer();
COMMON_API void __cdecl SetIsMPServer(bool bIsMPServer);

#include "common_watchable.h"
#include "common_marshalbuffer.h"
#include "common_statemachine.h"
#include "common_playeraccount.h"
#include "common_exclusionzone.h"
