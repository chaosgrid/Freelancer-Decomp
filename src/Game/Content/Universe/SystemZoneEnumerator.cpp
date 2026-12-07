// The zone enumerator that fills m_SystemInfo's zones.
//
// The rest of the retail unit is shared STL instantiations (ported as std containers at their
// use site) and import thunks (CommReferrable slots of the m_SystemInfo vtable).
//
// Retail: Content.dll, TU64.

#include "SystemInfo.h"
#include "SystemZoneEnumerator.h"

#include "Core/ContentInternal.h"
#include "Core/IDLists.h"   // AppendUnique
#include "Core/StaticIDs.h"   // TU64 static-init thunks
#include "Common/INIReader.h"
#include "Server/Pub.h"

#include <cstring>

// Helpers local to this file.
namespace
{

    CI3DMathEngine* GetZoneMath()
    {
        return ContentMathEngine();
    }
} // namespace

// FUN_06fa7ff0.
bool SystemZone::GetPathEnds(Vector* outFirst, Vector* outSecond)
{
    Vector size;
    pub::Zone::GetSize(ZoneID, size);
    Vector const position = pub::Zone::GetPos(ZoneID);
    Matrix orientation;
    pub::Zone::GetOrientation(ZoneID, orientation);

    // The zone transform and (0, y/2, 0); 0.5f = DAT_06fb605c.
    Transform placement;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            placement.rotation.e[row][column] = orientation.e[row][column];
    }
    placement.translation = position;

    Vector offset;
    offset.x = 0.0f;
    offset.y = size.y * 0.5f;
    offset.z = 0.0f;
    Vector transformed;
    GetZoneMath()->TransformXform(transformed, placement, offset);     // slot +0x28
    *outFirst = transformed;

    // (0, y * -0.5f, 0), DAT_06fbd6c4.
    offset.x = 0.0f;
    offset.y = size.y * -0.5f;
    offset.z = 0.0f;
    GetZoneMath()->TransformXform(transformed, placement, offset);
    *outSecond = transformed;
    return true;
}

// FUN_06fa8120.
void SystemZone::SetPath(PatrolPath* inPath)
{
    Path = inPath;
}

// FUN_06fa8130.
PatrolPath* SystemZone::GetPath()
{
    return Path;
}

// FUN_06fa7fb0: the result code of GetPopulation is not read.
WeightedVector<unsigned int> const* SystemZone::GetPopulationFactions()
{
    WeightedVector<unsigned int> const* factions;
    pub::Zone::GetPopulation(ZoneID, factions);
    return factions;
}

// FUN_06fa7fd0.
float SystemZone::GetTradelaneAttack() const
{
    if (Unpopulated)
        return 0.0f;
    return Population.GetTradelaneAttack();
}

// FUN_06fa7e40. vignetteType (+0x14) is not copied, as retail.
SystemZone& SystemZone::operator=(SystemZone const& other)
{
    ZoneID = other.ZoneID;
    Nickname = other.Nickname;
    System = other.System;
    Path = other.Path;
    Tradelane = other.Tradelane;
    Unpopulated = other.Unpopulated;
    Lawful = other.Lawful;
    Unlawful = other.Unlawful;
    Population = other.Population;
    return *this;
}

// FUN_06fa77c0.
void CSystemZoneEnumerator::OnZone(unsigned int const* zoneID, INIReader* reader)
{
    SystemZone zone;
    zone.ZoneID = *zoneID;
    zone.Nickname.Clear();
    zone.System = m_System;

    ZonePathLabel pathLabel;
    pathLabel.Label.Clear();

    if (zone.Parse(reader, &pathLabel, m_LoadEncounters))
    {
        m_Zones->insert(m_Zones->end(), 1, zone);
        if (m_PathLabels != nullptr && pathLabel.ZoneID != 0)
            m_PathLabels->insert(m_PathLabels->end(), 1, pathLabel);
    }
}

// FUN_06fa7980.
bool SystemZone::Parse(INIReader* reader, ZonePathLabel* pathLabel, bool loadEncounters)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            Nickname.ID = CreateID(reader->GetValueString());
            if (strstr(reader->GetValueString(), "Tradelane") != nullptr)
            {
                ZoneShape shape;
                pub::Zone::GetShape(ZoneID, shape);
                if (shape == ZONE_SHAPE_BOX)
                {
                    Vector size;
                    pub::Zone::GetSize(ZoneID, size);
                    // DAT_06fb4438 = 10.0f; unordered skips. The product stays on the x87
                    // stack (not rounded to float).
                    if ((double)size.x * 10.0 < (double)size.z &&
                        (double)size.y * 10.0 < (double)size.z)
                        Tradelane = true;
                }
            }
            else if (strstr(reader->GetValueString(), "vignette") != nullptr)
            {
                Lawful = true;
            }
        }
        else if (reader->IsValue("path_label"))
        {
            // Label, then unique path indices from value 1 on.
            pathLabel->ZoneID = ZoneID;
            pathLabel->Label.ID = CreateID(reader->GetValueString(0));
            AppendUnique(&pathLabel->Indices, reader->GetValueInt(1));
            unsigned int index = 2;
            while (!reader->IsValueEmpty(index))
            {
                AppendUnique(&pathLabel->Indices, reader->GetValueInt(index));
                ++index;
            }
        }
        else if (reader->IsValue("usage"))
        {
            unsigned int index = 0;
            while (!reader->IsValueEmpty(index))
            {
                char const* usage = reader->GetValueString(index);
                if (_stricmp(usage, "trade") == 0)
                    pathLabel->Usage |= PATH_USAGE_TRADE;
                else if (_stricmp(usage, "patrol") == 0)
                    pathLabel->Usage |= PATH_USAGE_PATROL;
                ++index;
            }
        }
        else if (reader->IsValue("mission_eligible"))
        {
            pathLabel->MissionEligible = reader->GetValueBool(0);
        }
        else if (reader->IsValue("faction"))
        {
            // Recognised and ignored.
        }
        else if (reader->IsValue("density"))
        {
            Population.SetDensity(reader->GetValueInt(0));
        }
        else if (reader->IsValue("repop_time"))
        {
            // A value <= 0 becomes 1.0 (NaN stays).
            Population.SetRepopTime(reader->GetValueFloat(0));
            if (Population.GetRepopTime() <= 0.0f)
                Population.SetRepopTime(1.0f);
        }
        else if (reader->IsValue("mission_type"))
        {
            // unlawful is not reset first.
            Lawful = false;
            unsigned int index = 0;
            while (!reader->IsValueEmpty(index))
            {
                if (_stricmp(reader->GetValueString(index), "unlawful") == 0)
                    Unlawful = true;
                else if (_stricmp(reader->GetValueString(index), "lawful") == 0)
                    Lawful = true;
                ++index;
            }
            if (!Unlawful && !Lawful)
                Lawful = true;
        }
        else if (reader->IsValue("vignette_type"))
        {
            if (_stricmp(reader->GetValueString(0), "field") == 0)
                VignetteType = VIGNETTE_ZONE_FIELD;
            else if (_stricmp(reader->GetValueString(0), "exclusion") == 0)
                VignetteType = VIGNETTE_ZONE_EXCLUSION;
            else
                VignetteType = VIGNETTE_ZONE_OPEN;
        }
        else if (loadEncounters)
        {
            // The return value is not used.
            Population.ParseValue(reader, System, this);
        }
    }

    if (loadEncounters)
        Unpopulated = !Population.HasPopulationKeys() && pathLabel->ZoneID == 0;

    if (Unpopulated && pathLabel->ZoneID == 0 && !Lawful && !Unlawful)
        return false;
    return true;
}
