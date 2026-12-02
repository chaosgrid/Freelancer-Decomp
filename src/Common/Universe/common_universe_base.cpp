// BASE: the Universe::IBase implementation, one base of the universe.
//
// Plain accessors for its nickname, system, file, ship and terrain ids and the visit state of its
// space object. Records are created by the loader in common_universe.cpp.
//
// Retail: Common.dll, Common\Systems.cpp.

#include "Common/Universe.h"
#include "Universe/common_universe_internal.h"

#include "Common/Archetype.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h" // Geometry::Sphere / Frustum, SphereCull
#include "Common/Net.h"  // CommReferrable (CSystem's second base)
#include "Common/Reputation.h" // Reputation::Vibe static store (FreeStatic / Begin / EndStaticLoad)
#include "Universe/common_zone.h"   // ZONE, the concrete IZone

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"

#include <list>
#include <map>
#include <math.h>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <vector>

// ============================================================================
// BASE -- Universe::IBase's implementation (vftable .rdata:063a4d5c)
// ============================================================================

namespace CmnUniverse
{
    // Inlined in FUN_06337250 (the stack BASE, .text:063386d0).
    CBase::CBase()
    {
        m_NicknameID = 0;
        reinterpret_cast<CacheString*>(&m_Nickname)->Clear();
        reinterpret_cast<CacheString*>(&m_File)->Clear();
        m_SystemID = 0;
        m_StridName = 0;
        m_ShipSml[0] = 0;
        m_ShipSml[1] = 0;
        m_ShipSml[2] = 0;
        m_ShipMdm[0] = 0;
        m_ShipMdm[1] = 0;
        m_ShipMdm[2] = 0;
        m_ShipLrg[0] = 0;
        m_ShipLrg[1] = 0;
        m_ShipLrg[2] = 0;
        m_TerrainTiny = 0;
        m_TerrainSml = 0;
        m_TerrainMdm = 0;
        m_TerrainLrg = 0;
        m_TerrainDyna01 = 0;
        m_TerrainDyna02 = 0;
        m_AutosaveForbidden = false;
        m_SpaceObjectID = 0;
        m_SpaceObjectVisit = 0;
    }

    unsigned CBase::GetID() const { return m_NicknameID; }             // 062d1ad0 [+0x04]
    char const* CBase::GetNickname() const { return m_Nickname; }      // 062a66a0 [+0x08]
    int CBase::GetStridName() const { return m_StridName; }            // 0629fb90 [+0x0c]
    char const* CBase::GetFile() const { return m_File; }              // 06263a70 [+0x10]
    unsigned CBase::GetSystem() const { return m_SystemID; }           // 06263bb0 [+0x14]

    // 0633ba50 [+0x1c]
    char const* CBase::GetBgcsBaseRunBy() const { return m_BgcsBaseRunBy.c_str(); }

    unsigned CBase::GetShipSml01() const { return m_ShipSml[0]; }      // 063275a0 [+0x30]
    unsigned CBase::GetShipSml02() const { return m_ShipSml[1]; }      // 063275c0 [+0x34]
    unsigned CBase::GetShipSml03() const { return m_ShipSml[2]; }      // 063275e0 [+0x38]
    unsigned CBase::GetShipMdm01() const { return m_ShipMdm[0]; }      // 0626c6b0 [+0x3c]
    unsigned CBase::GetShipMdm02() const { return m_ShipMdm[1]; }      // 062a6690 [+0x40]
    unsigned CBase::GetShipMdm03() const { return m_ShipMdm[2]; }      // 062a33b0 [+0x44]
    unsigned CBase::GetShipLrg01() const { return m_ShipLrg[0]; }      // 0633ba60 [+0x48]
    unsigned CBase::GetShipLrg02() const { return m_ShipLrg[1]; }      // 062969c0 [+0x4c]
    unsigned CBase::GetShipLrg03() const { return m_ShipLrg[2]; }      // 063390f0 [+0x50]
    unsigned CBase::GetTerrainTiny() const { return m_TerrainTiny; }   // 0633ba70 [+0x54]
    unsigned CBase::GetTerrainSml() const { return m_TerrainSml; }     // 0633ba80 [+0x58]
    unsigned CBase::GetTerrainMdm() const { return m_TerrainMdm; }     // 0633ba90 [+0x5c]
    unsigned CBase::GetTerrainLrg() const { return m_TerrainLrg; }     // 0633baa0 [+0x60]
    unsigned CBase::GetTerrainDyna01() const { return m_TerrainDyna01; } // 0633bab0 [+0x64]
    unsigned CBase::GetTerrainDyna02() const { return m_TerrainDyna02; } // 0633aff0 [+0x68]
    bool CBase::IsAutosaveForbidden() const { return m_AutosaveForbidden; } // 0633bac0 byte [+0x6c]
    void CBase::SetSystem(unsigned newSystemID) { m_SystemID = newSystemID; }     // 0633bad0
    unsigned CBase::GetSpaceObjectID() const { return m_SpaceObjectID; }          // 0633baf0 [+0x28]
    unsigned char CBase::GetSpaceObjectVisit() const { return m_SpaceObjectVisit; } // 0633bb10 byte [+0x2c]
    void CBase::SetSpaceObjectID(unsigned newSpaceObjectID) { m_SpaceObjectID = newSpaceObjectID; } // 0633bae0
    void CBase::SetSpaceObjectVisit(unsigned char newVisit) { m_SpaceObjectVisit = newVisit; }      // 0633bb00
}
