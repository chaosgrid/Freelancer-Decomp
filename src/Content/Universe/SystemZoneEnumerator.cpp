// The zone enumerator that fills m_SystemInfo's zones.
//
// The rest of the retail unit is shared STL instantiations (ported as std containers at their
// use site) and import thunks (CommReferrable slots of the m_SystemInfo vtable).
//
// Retail: Content.dll, TU64.

#include "SystemInfo.h"
#include "SystemZoneEnumerator.h"

#include "Core/ContentInternal.h"
#include "Core/StaticIDs.h"   // TU64 static-init thunks
#include "Common/INIReader.h"
#include "Server/Pub.h"

#include <cstring>

namespace
{

    CI3DMathEngine* GetZoneMath()
    {
        return ContentMathEngine();
    }
}

// FUN_06fa7ff0.
bool SystemZone::GetPathEnds(Vector* outFirst, Vector* outSecond)
{
    Vector size;
    pub::Zone::GetSize(m_ZoneID, size);
    Vector const position = pub::Zone::GetPos(m_ZoneID);
    Matrix orientation;
    pub::Zone::GetOrientation(m_ZoneID, orientation);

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
    m_Path = inPath;
}

// FUN_06fa8130.
PatrolPath* SystemZone::GetPath()
{
    return m_Path;
}

// FUN_06fa7fb0: the result code of GetPopulation is not read.
WeightedVector<unsigned int> const* SystemZone::GetPopulationFactions()
{
    WeightedVector<unsigned int> const* factions;
    pub::Zone::GetPopulation(m_ZoneID, factions);
    return factions;
}

// FUN_06fa7fd0.
float SystemZone::GetTradelaneAttack() const
{
    if (m_Unpopulated)
        return 0.0f;
    return m_Population.m_TradelaneAttack;
}

// FUN_06fa7e40. m_VignetteType (+0x14) is not copied, as retail.
SystemZone& SystemZone::operator=(SystemZone const& other)
{
    m_ZoneID = other.m_ZoneID;
    m_Nickname = other.m_Nickname;
    m_System = other.m_System;
    m_Path = other.m_Path;
    m_Tradelane = other.m_Tradelane;
    m_Unpopulated = other.m_Unpopulated;
    m_Lawful = other.m_Lawful;
    m_Unlawful = other.m_Unlawful;
    m_Population = other.m_Population;
    return *this;
}

// FUN_06fa77c0.
void CSystemZoneEnumerator::OnZone(unsigned int const* zoneID, INIReader* reader)
{
    SystemZone zone;
    zone.m_ZoneID = *zoneID;
    zone.m_Nickname.Clear();
    zone.m_System = m_System;

    ZonePathLabel pathLabel;
    pathLabel.label.Clear();

    if (zone.Parse(reader, &pathLabel, m_LoadEncounters))
    {
        m_Zones->insert(m_Zones->end(), 1, zone);
        if (m_PathLabels != nullptr && pathLabel.zoneID != 0)
            m_PathLabels->insert(m_PathLabels->end(), 1, pathLabel);
    }
}

namespace
{
    // Append Value unless Indices already holds it.
    void AddUniqueIndex(std::vector<int>* indices, int value)
    {
        for (std::vector<int>::iterator it = indices->begin(); it != indices->end(); ++it)
        {
            if (*it == value)
                return;
        }
        indices->insert(indices->end(), value);
    }
}

// FUN_06fa7980.
bool SystemZone::Parse(INIReader* reader, ZonePathLabel* pathLabel, bool loadEncounters)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            m_Nickname.m_ID = CreateID(reader->GetValueString());
            if (strstr(reader->GetValueString(), "Tradelane") != nullptr)
            {
                ZoneShape shape;
                pub::Zone::GetShape(m_ZoneID, shape);
                if (shape == ZONE_SHAPE_BOX)
                {
                    Vector size;
                    pub::Zone::GetSize(m_ZoneID, size);
                    // DAT_06fb4438 = 10.0f; unordered skips. The product stays on the x87
                    // stack (not rounded to float).
                    if ((double)size.x * 10.0 < (double)size.z &&
                        (double)size.y * 10.0 < (double)size.z)
                        m_Tradelane = true;
                }
            }
            else if (strstr(reader->GetValueString(), "vignette") != nullptr)
            {
                m_Lawful = true;
            }
        }
        else if (reader->IsValue("path_label"))
        {
            // Label, then unique path indices from value 1 on.
            pathLabel->zoneID = m_ZoneID;
            pathLabel->label.m_ID = CreateID(reader->GetValueString(0));
            AddUniqueIndex(&pathLabel->indices, reader->GetValueInt(1));
            unsigned int index = 2;
            while (!reader->IsValueEmpty(index))
            {
                AddUniqueIndex(&pathLabel->indices, reader->GetValueInt(index));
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
                    pathLabel->usage |= PATH_USAGE_TRADE;
                else if (_stricmp(usage, "patrol") == 0)
                    pathLabel->usage |= PATH_USAGE_PATROL;
                ++index;
            }
        }
        else if (reader->IsValue("mission_eligible"))
        {
            pathLabel->missionEligible = reader->GetValueBool(0);
        }
        else if (reader->IsValue("faction"))
        {
            // Recognised and ignored.
        }
        else if (reader->IsValue("density"))
        {
            m_Population.m_Density = reader->GetValueInt(0);
        }
        else if (reader->IsValue("repop_time"))
        {
            // A value <= 0 becomes 1.0 (NaN stays).
            m_Population.m_RepopTime = reader->GetValueFloat(0);
            if (m_Population.m_RepopTime <= 0.0f)
                m_Population.m_RepopTime = 1.0f;
        }
        else if (reader->IsValue("mission_type"))
        {
            // m_Unlawful is not reset first.
            m_Lawful = false;
            unsigned int index = 0;
            while (!reader->IsValueEmpty(index))
            {
                if (_stricmp(reader->GetValueString(index), "unlawful") == 0)
                    m_Unlawful = true;
                else if (_stricmp(reader->GetValueString(index), "lawful") == 0)
                    m_Lawful = true;
                ++index;
            }
            if (!m_Unlawful && !m_Lawful)
                m_Lawful = true;
        }
        else if (reader->IsValue("vignette_type"))
        {
            if (_stricmp(reader->GetValueString(0), "field") == 0)
                m_VignetteType = VIGNETTE_ZONE_FIELD;
            else if (_stricmp(reader->GetValueString(0), "exclusion") == 0)
                m_VignetteType = VIGNETTE_ZONE_EXCLUSION;
            else
                m_VignetteType = VIGNETTE_ZONE_OPEN;
        }
        else if (loadEncounters)
        {
            // The return value is not used.
            m_Population.ParseValue(reader, m_System, this);
        }
    }

    if (loadEncounters)
        m_Unpopulated = !m_Population.m_HasPopulationKeys && pathLabel->zoneID == 0;

    if (m_Unpopulated && pathLabel->zoneID == 0 && !m_Lawful && !m_Unlawful)
        return false;
    return true;
}
