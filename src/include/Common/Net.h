// Umbrella over the networking and state-machine headers of Common.dll: Watchable.h,
// MarshalBuffer.h, StateMachine.h, PlayerAccount.h and
// ExclusionZoneMgr.h.
//
// Kept so that existing includes keep working; the declarations are in the narrow headers.
// IsMPServer and SetIsMPServer are declared here.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"

// Common.dll NET batch — MarshalBuffer, Exclusion, StateMachine*, CPlayerAccount,
// MPCritSec, MessageHandler, CommReferrable, Watchable, CMD5Hash (forward).
//
// CMD5Hash itself lives in src/include/DALib/MD5Hash.h (MD5HASH_API). We forward-declare only.
// FmtStr (FmtStr.h), EquipDescList (EquipDesc.h) and GoodDescList
// (GoodList.h) are forward-declared here.

#include <cstddef>
#include <cstring>
#include <list>
#include <string>
#include "Universe.h" // Universe::IZone
#include "Reputation.h" // TString<N> (used by CommReferrable::GetMsgIdPrefix)
#include <windows.h>           // CRITICAL_SECTION (MPCritSec); already reached via Common/Text.h

// ---------------------------------------------------------------------------
// Forward declarations for types used by MarshalBuffer
// ---------------------------------------------------------------------------

struct FmtStr;          // FmtStr.h
class EquipDescList;    // EquipDesc.h
struct CGoodDescList;    // GoodList.h

// Costume is already defined in Costume.h
#include "Reputation.h"

class INIReader;       // INIReader.h — full definition available at link time

COMMON_API bool __cdecl IsMPServer();
COMMON_API void __cdecl SetIsMPServer(bool isMPServer);

#include "Watchable.h"
#include "MarshalBuffer.h"
#include "StateMachine.h"
#include "PlayerAccount.h"
#include "ExclusionZoneMgr.h"
