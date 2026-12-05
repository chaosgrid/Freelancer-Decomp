// The formations database: the [Formation] blocks of missions\formations.ini, a formation's
// slot positions and the lookup by nickname.
//
// Declared in Formations.h. The zone population block is in ZonePopulation.cpp, the loader of
// the static game tables in Core/GameTables.cpp.
//
// Retail: Content.dll, TU31 tail (06efc9b0-06efe100).

#include "Formations.h"

#include "Core/ContentInternal.h"
#include "Core/StaticIDs.h"   // static-init thunks
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"

#include <cstdlib>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------------------
// TU31 tail -- formations
// ---------------------------------------------------------------------------------------

// LAB_06efc9b0 constructs the map, FUN_06efc9e0 (atexit) destroys it.
std::map<unsigned int, Formation> g_Formations;

// Helpers local to this file.
namespace
{

    CI3DMathEngine* GetFormationMath()
    {
        return ContentMathEngine();
    }
} // namespace

// FUN_06efc7a0.
void SetMatrixIdentity(Matrix* mat)
{
    MatrixSetIdentity(*mat);
}

// FUN_06efcac0.
int Formation::CountPlayerSlots() const
{
    int count = 0;
    for (std::vector<FormationSlot>::const_iterator it = m_Slots.begin(); it != m_Slots.end(); ++it)
    {
        if (it->playerSlot)
            ++count;
    }
    return count;
}

// FUN_06efcaf0.
int Formation::CountShipSlots() const
{
    int count = 0;
    for (std::vector<FormationSlot>::const_iterator it = m_Slots.begin(); it != m_Slots.end(); ++it)
    {
        if (!it->playerSlot)
            ++count;
    }
    return count;
}

// FUN_06efcb20 (hidden return pointer).
Vector Formation::GetSlotPosition(unsigned int index) const
{
    Vector result;
    if (index < m_Slots.size())
    {
        Vector rotated;
        GetFormationMath()->TransformMatrix(rotated, m_Orientation, m_Slots[index].position);
        result.x = rotated.x + m_Position.x;
        result.y = rotated.y + m_Position.y;
        result.z = rotated.z + m_Position.z;
        return result;
    }
    result = {0.0f, 0.0f, 0.0f};
    return result;
}

// FUN_06efcbe0.
bool Formation::GetSlotTransform(unsigned int index, Vector* outPosition,
                                  Matrix* outOrientation) const
{
    if (index >= m_Slots.size())
        return false;

    FormationSlot const& slot = m_Slots[index];
    Vector rotated;
    GetFormationMath()->TransformMatrix(rotated, m_Orientation, slot.position);
    Vector world;
    world.x = rotated.x + m_Position.x;
    world.y = rotated.y + m_Position.y;
    world.z = rotated.z + m_Position.z;
    *outPosition = world;

    Matrix combined;
    GetFormationMath()->MulMatrix(combined, m_Orientation, slot.orientation);
    *outOrientation = combined;
    return true;
}

// FUN_06efccd0 (Index unchecked).
bool Formation::IsPlayerSlot(int index) const
{
    return m_Slots.data()[index].playerSlot;
}

// FUN_06efccf0: one [Formation] block; the caller already matched
// the header. Values: nickname, pos (ship slot, .rdata:06fb7b50), pl_pos (player slot).
void __cdecl LoadFormation(INIReader* reader)
{
    Formation formation;
    formation.m_Nickname.Clear();
    formation.m_Position = {0.0f, 0.0f, 0.0f};    // FUN_06eb7810(0, 0, 0)
    SetMatrixIdentity(&formation.m_Orientation);

    IDString key;
    key.Clear();

    // The orientation copied into every slot.
    Matrix slotOrientation;
    SetMatrixIdentity(&slotOrientation);

    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            unsigned int id = CreateID(reader->GetValueString());
            key.m_ID = id;
            formation.m_Nickname.m_ID = id;
        }
        else if (reader->IsValue("pos"))
        {
            FormationSlot slot;
            slot.position.x = reader->GetValueFloat(0);
            slot.position.y = reader->GetValueFloat(1);
            slot.position.z = reader->GetValueFloat(2);
            slot.orientation = slotOrientation;
            slot.playerSlot = false;
            formation.m_Slots.insert(formation.m_Slots.end(), slot);          // FUN_06efd1f0
        }
        else if (reader->IsValue("pl_pos"))
        {
            FormationSlot slot;
            slot.position.x = reader->GetValueFloat(0);
            slot.position.y = reader->GetValueFloat(1);
            slot.position.z = reader->GetValueFloat(2);
            slot.orientation = slotOrientation;
            slot.playerSlot = true;
            formation.m_Slots.insert(formation.m_Slots.end(), 1, slot);       // FUN_06efd610
        }
    }

    // An existing key keeps its formation.
    g_Formations.insert(std::pair<unsigned int const, Formation>(key.m_ID, formation));
}

// FUN_06efd070.
void __cdecl ClearFormations()
{
    for (std::map<unsigned int, Formation>::iterator it = g_Formations.begin();
         it != g_Formations.end(); ++it)
    {
        it->second.m_Slots.clear();
    }
    g_Formations.clear();
}

// FUN_06efd1a0.
Formation* __cdecl FindFormation(unsigned int const* formationID)
{
    std::map<unsigned int, Formation>::iterator it = g_Formations.find(*formationID);
    if (it == g_Formations.end())
        return nullptr;
    return &it->second;
}
