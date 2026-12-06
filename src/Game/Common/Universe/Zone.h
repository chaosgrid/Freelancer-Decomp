// ZONE: the one implementation of Universe::IZone in Common.dll (a zone of a star system).
//
// Common-internal: nothing outside Common.dll constructs, destroys or names a ZONE. The universe
// loader builds one on its stack per [Zone] block and copies it by value into the zone map, as
// retail does. Retail keeps the zone's data on ZONE, the port keeps it on IZone, so ZONE adds no
// members. Bodies are in src/Game/Common/Universe/Zone.cpp.
//
// Retail: Common.dll, struct ZONE.

#pragma once

// Common.dll ZONE -- the one implementation of Universe::IZone (RTTI .?AUZONE@@ : IZone :
// IZoneImmersion, vftable .rdata:063a5094, 37 slots). Common-internal: nothing outside
// Common.dll constructs, destroys or names a ZONE; other modules see IZone only
// (Universe.h). The universe loader (Universe.cpp) builds one on its stack per
// [Zone] block and copies it by value into the zone map, as retail does.
//
// Retail keeps the zone's data on ZONE; the port keeps it on IZone (see the comment on
// IZone), so ZONE adds no members of its own. Bodies: src/Game/Common/Universe/Zone.cpp.

#include "Common/Universe.h"

class INIReader;

struct CZone : Universe::IZone  // retail: ZONE
{
    CZone();
    // FUN_0633e3f0: member-wise copy (Zone.cpp).
    CZone(CZone const& other);
    // FUN_06339010. Non-virtual, as in retail: the vftable has no destructor slot.
    // Releases the mesh handle through DALib::g_Engine (vt+0x3c) and frees
    // the owned loot record; the population buffer goes with IZone::Population.
    ~CZone();

    double GetImmersion(Vector const& point) const override;
    unsigned GetID() const override;
    unsigned GetSystem() const override;
    Transform const& GetTransform() const override;
    Vector const& GetPos() const override;
    Matrix const& GetOrientation() const override;
    unsigned GetShape() const override;
    unsigned long GetProperties() const override;
    bool Slot20() const override;
    Vector const& GetFogColor() const override;
    Vector GetSize() const override;
    long GetMeshHandle() const override;
    float GetRadius() const override;
    bool InZone(Vector const& point, float margin) const override;
    bool InZoneXZ(Vector const& point, float margin) const override;
    double GetDistance(Vector const& point) const override;
    double GetRadiusAlong(Vector const& direction) const override;
    Vector GetSurfacePoint(Vector const& point) const override;
    double ClassifyPoint(Vector const& point) const override;
    bool Intersect(Vector const& start, Vector const& end, Vector& outHit) const override;
    float GetEdgeFraction() const override;
    bool HasPhysicalEffect() const override;
    float GetDragModifier() const override;
    float GetDamage() const override;
    float GetInterference() const override;
    int GetPopulationCount() const override;
    bool GetPopulationEntry(int index, unsigned& outID, float& outWeight) const override;
    WeightedVector<unsigned int> const& GetPopulation() const override;
    bool HasPathLabel() const override;
    IDString GetMusic() const override;
    bool GetSpacedust(char const*& outSpacedust, int& outMaxParticles) const override;
    CmnAsteroid::LootableZoneEntry* GetLootableInfo() const override;
    unsigned char GetVisit() const override;
    int GetName() const override;
    int GetIDsInfo() const override;
    void SetLootableInfo(CmnAsteroid::LootableZoneEntry* lootEntry) override;
    void SetVisit(unsigned char newVisit) override;

    // The [Zone] block's values (Universe.cpp); the caller sets the system id.
    void ReadZoneValues(INIReader& reader);

private:
    // FUN_0633a917: slot +0x48's box case (a JZ tail), returned unrounded like the slot.
    double ClassifyBox(Vector const& point) const;
};
