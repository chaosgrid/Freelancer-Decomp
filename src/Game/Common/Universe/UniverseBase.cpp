// BASE: the Universe::IBase implementation, one base of the universe.
//
// Plain accessors for its nickname, system, file, ship and terrain ids and the visit state of its
// space object. Records are created by the loader in Universe.cpp.
//
// Retail: Common.dll, Common\Systems.cpp.

#include "Common/Universe.h"
#include "UniverseInternal.h"

#include "Common/Archetype.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h" // Reputation::Vibe static store (FreeStatic / Begin / EndStaticLoad)
#include "Zone.h"   // ZONE, the concrete IZone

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
        NicknameID = 0;
        Nickname.Clear();
        File.Clear();
        SystemID = 0;
        StridName = 0;
        ShipSml[0] = 0;
        ShipSml[1] = 0;
        ShipSml[2] = 0;
        ShipMdm[0] = 0;
        ShipMdm[1] = 0;
        ShipMdm[2] = 0;
        ShipLrg[0] = 0;
        ShipLrg[1] = 0;
        ShipLrg[2] = 0;
        TerrainTiny = 0;
        TerrainSml = 0;
        TerrainMdm = 0;
        TerrainLrg = 0;
        TerrainDyna01 = 0;
        TerrainDyna02 = 0;
        AutosaveForbidden = false;
        SpaceObjectID = 0;
        SpaceObjectVisit = 0;
    }

    // Retail: 0x062d1ad0
    unsigned CBase::GetID() const { return NicknameID; }
    // Retail: 0x062a66a0
    char const* CBase::GetNickname() const { return Nickname.Value; }
    // Retail: 0x0629fb90
    int CBase::GetStridName() const { return StridName; }
    // Retail: 0x06263a70
    char const* CBase::GetFile() const { return File.Value; }
    // Retail: 0x06263bb0
    unsigned CBase::GetSystem() const { return SystemID; }

    // Retail: 0x0633ba50
    char const* CBase::GetBgcsBaseRunBy() const { return BgcsBaseRunBy.c_str(); }

    // Retail: 0x063275a0
    unsigned CBase::GetShipSml01() const { return ShipSml[0]; }
    // Retail: 0x063275c0
    unsigned CBase::GetShipSml02() const { return ShipSml[1]; }
    // Retail: 0x063275e0
    unsigned CBase::GetShipSml03() const { return ShipSml[2]; }
    // Retail: 0x0626c6b0
    unsigned CBase::GetShipMdm01() const { return ShipMdm[0]; }
    // Retail: 0x062a6690
    unsigned CBase::GetShipMdm02() const { return ShipMdm[1]; }
    // Retail: 0x062a33b0
    unsigned CBase::GetShipMdm03() const { return ShipMdm[2]; }
    // Retail: 0x0633ba60
    unsigned CBase::GetShipLrg01() const { return ShipLrg[0]; }
    // Retail: 0x062969c0
    unsigned CBase::GetShipLrg02() const { return ShipLrg[1]; }
    // Retail: 0x063390f0
    unsigned CBase::GetShipLrg03() const { return ShipLrg[2]; }
    // Retail: 0x0633ba70
    unsigned CBase::GetTerrainTiny() const { return TerrainTiny; }
    // Retail: 0x0633ba80
    unsigned CBase::GetTerrainSml() const { return TerrainSml; }
    // Retail: 0x0633ba90
    unsigned CBase::GetTerrainMdm() const { return TerrainMdm; }
    // Retail: 0x0633baa0
    unsigned CBase::GetTerrainLrg() const { return TerrainLrg; }
    // Retail: 0x0633bab0
    unsigned CBase::GetTerrainDyna01() const { return TerrainDyna01; }
    // Retail: 0x0633aff0
    unsigned CBase::GetTerrainDyna02() const { return TerrainDyna02; }
    bool CBase::IsAutosaveForbidden() const { return AutosaveForbidden; } // 0633bac0 byte [+0x6c]
    // Retail: 0x0633bad0
    void CBase::SetSystem(unsigned newSystemID) { SystemID = newSystemID; }
    // Retail: 0x0633baf0
    unsigned CBase::GetSpaceObjectID() const { return SpaceObjectID; }
    unsigned char CBase::GetSpaceObjectVisit() const { return SpaceObjectVisit; } // 0633bb10 byte [+0x2c]
    // Retail: 0x0633bae0
    void CBase::SetSpaceObjectID(unsigned newSpaceObjectID) { SpaceObjectID = newSpaceObjectID; }
    // Retail: 0x0633bb00
    void CBase::SetSpaceObjectVisit(unsigned char newVisit) { SpaceObjectVisit = newVisit; }
}
