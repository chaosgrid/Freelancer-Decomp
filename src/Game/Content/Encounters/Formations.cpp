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
    for (std::vector<FormationSlot>::const_iterator it = Slots.begin(); it != Slots.end(); ++it)
    {
        if (it->PlayerSlot)
            ++count;
    }
    return count;
}

// FUN_06efcaf0.
int Formation::CountShipSlots() const
{
    int count = 0;
    for (std::vector<FormationSlot>::const_iterator it = Slots.begin(); it != Slots.end(); ++it)
    {
        if (!it->PlayerSlot)
            ++count;
    }
    return count;
}

// FUN_06efcb20 (hidden return pointer).
Vector Formation::GetSlotPosition(unsigned int index) const
{
    Vector result;
    if (index < Slots.size())
    {
        Vector rotated;
        GetFormationMath()->TransformMatrix(rotated, Orientation, Slots[index].Position);
        result.x = rotated.x + Position.x;
        result.y = rotated.y + Position.y;
        result.z = rotated.z + Position.z;
        return result;
    }
    result = {0.0f, 0.0f, 0.0f};
    return result;
}

// FUN_06efcbe0.
bool Formation::GetSlotTransform(unsigned int index, Vector* outPosition,
                                  Matrix* outOrientation) const
{
    if (index >= Slots.size())
        return false;

    FormationSlot const& slot = Slots[index];
    Vector rotated;
    GetFormationMath()->TransformMatrix(rotated, Orientation, slot.Position);
    Vector world;
    world.x = rotated.x + Position.x;
    world.y = rotated.y + Position.y;
    world.z = rotated.z + Position.z;
    *outPosition = world;

    Matrix combined;
    GetFormationMath()->MulMatrix(combined, Orientation, slot.Orientation);
    *outOrientation = combined;
    return true;
}

// FUN_06efccd0 (Index unchecked).
bool Formation::IsPlayerSlot(int index) const
{
    return Slots.data()[index].PlayerSlot;
}

// FUN_06efccf0: one [Formation] block; the caller already matched
// the header. Values: nickname, pos (ship slot, .rdata:06fb7b50), pl_pos (player slot).
void __cdecl LoadFormation(INIReader* reader)
{
    Formation formation;
    formation.Nickname.Clear();
    formation.Position = {0.0f, 0.0f, 0.0f};    // FUN_06eb7810(0, 0, 0)
    SetMatrixIdentity(&formation.Orientation);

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
            key.ID = id;
            formation.Nickname.ID = id;
        }
        else if (reader->IsValue("pos"))
        {
            FormationSlot slot;
            slot.Position.x = reader->GetValueFloat(0);
            slot.Position.y = reader->GetValueFloat(1);
            slot.Position.z = reader->GetValueFloat(2);
            slot.Orientation = slotOrientation;
            slot.PlayerSlot = false;
            formation.Slots.insert(formation.Slots.end(), slot);          // FUN_06efd1f0
        }
        else if (reader->IsValue("pl_pos"))
        {
            FormationSlot slot;
            slot.Position.x = reader->GetValueFloat(0);
            slot.Position.y = reader->GetValueFloat(1);
            slot.Position.z = reader->GetValueFloat(2);
            slot.Orientation = slotOrientation;
            slot.PlayerSlot = true;
            formation.Slots.insert(formation.Slots.end(), 1, slot);       // FUN_06efd610
        }
    }

    // An existing key keeps its formation.
    g_Formations.insert(std::pair<unsigned int const, Formation>(key.ID, formation));
}

// FUN_06efd070.
void __cdecl ClearFormations()
{
    for (std::map<unsigned int, Formation>::iterator it = g_Formations.begin();
         it != g_Formations.end(); ++it)
    {
        it->second.Slots.clear();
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
