// The formations database: the [Formation] blocks of missions\formations.ini, a formation's
// slot positions and the lookup by nickname.
//
// Declared in Formations.h. The zone population block is in ZonePopulation.cpp, the loader of
// the static game tables in Core/GameTables.cpp.
//
// Retail: Content.dll, TU31 tail (06efc9b0-06efe100).

#include "Encounters/Formations.h"

#include "Core/ContentInternal.h"
#include "Core/ContentStaticIds.h"   // static-init thunks
#include "common_id.h"
#include "common_ini.h"

#include <cstdlib>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------------------
// TU31 tail -- formations
// ---------------------------------------------------------------------------------------

// LAB_06efc9b0 constructs the map, FUN_06efc9e0 (atexit) destroys it.
std::map<unsigned int, FFormation> GFormations;

namespace
{

    I3DMathEngine* GetFormationMath()
    {
        return ContentMathEngine();
    }
}

// FUN_06efc7a0.
void SetMatrixIdentity(Matrix* Mat)
{
    Mat->E[2][2] = 1.0f;
    Mat->E[1][1] = 1.0f;
    Mat->E[0][0] = 1.0f;
    Mat->E[2][1] = 0.0f;
    Mat->E[2][0] = 0.0f;
    Mat->E[1][2] = 0.0f;
    Mat->E[1][0] = 0.0f;
    Mat->E[0][2] = 0.0f;
    Mat->E[0][1] = 0.0f;
}

// FUN_06efcac0.
int FFormation::CountPlayerSlots() const
{
    int Count = 0;
    for (std::vector<FFormationSlot>::const_iterator It = Slots.begin(); It != Slots.end(); ++It)
    {
        if (It->bPlayerSlot)
            ++Count;
    }
    return Count;
}

// FUN_06efcaf0.
int FFormation::CountShipSlots() const
{
    int Count = 0;
    for (std::vector<FFormationSlot>::const_iterator It = Slots.begin(); It != Slots.end(); ++It)
    {
        if (!It->bPlayerSlot)
            ++Count;
    }
    return Count;
}

// FUN_06efcb20 (hidden return pointer).
Vector FFormation::GetSlotPosition(unsigned int Index) const
{
    Vector Result;
    if (Index < Slots.size())
    {
        Vector Rotated;
        GetFormationMath()->TransformMatrix(Rotated, Orientation, Slots[Index].Position);
        Result.x = Rotated.x + Position.x;
        Result.y = Rotated.y + Position.y;
        Result.z = Rotated.z + Position.z;
        return Result;
    }
    Result.x = 0.0f;
    Result.y = 0.0f;
    Result.z = 0.0f;
    return Result;
}

// FUN_06efcbe0.
bool FFormation::GetSlotTransform(unsigned int Index, Vector* OutPosition,
                                  Matrix* OutOrientation) const
{
    if (Index >= Slots.size())
        return false;

    FFormationSlot const& Slot = Slots[Index];
    Vector Rotated;
    GetFormationMath()->TransformMatrix(Rotated, Orientation, Slot.Position);
    Vector World;
    World.x = Rotated.x + Position.x;
    World.y = Rotated.y + Position.y;
    World.z = Rotated.z + Position.z;
    *OutPosition = World;

    Matrix Combined;
    GetFormationMath()->MulMatrix(Combined, Orientation, Slot.Orientation);
    *OutOrientation = Combined;
    return true;
}

// FUN_06efccd0 (Index unchecked).
bool FFormation::IsPlayerSlot(int Index) const
{
    return Slots.data()[Index].bPlayerSlot;
}

// FUN_06efccf0: one [Formation] block; the caller already matched
// the header. Values: nickname, pos (ship slot, .rdata:06fb7b50), pl_pos (player slot).
void __cdecl LoadFormation(INI_Reader* Reader)
{
    FFormation Formation;
    Formation.Nickname.clear();
    Formation.Position.x = 0.0f;                       // FUN_06eb7810(0, 0, 0)
    Formation.Position.y = 0.0f;
    Formation.Position.z = 0.0f;
    SetMatrixIdentity(&Formation.Orientation);

    ID_String Key;
    Key.clear();

    // The orientation copied into every slot.
    Matrix SlotOrientation;
    SetMatrixIdentity(&SlotOrientation);

    while (Reader->read_value())
    {
        if (Reader->is_value("nickname"))
        {
            unsigned int Id = CreateID(Reader->get_value_string());
            Key.Id = Id;
            Formation.Nickname.Id = Id;
        }
        else if (Reader->is_value("pos"))
        {
            FFormationSlot Slot;
            Slot.Position.x = Reader->get_value_float(0);
            Slot.Position.y = Reader->get_value_float(1);
            Slot.Position.z = Reader->get_value_float(2);
            Slot.Orientation = SlotOrientation;
            Slot.bPlayerSlot = false;
            Formation.Slots.insert(Formation.Slots.end(), Slot);          // FUN_06efd1f0
        }
        else if (Reader->is_value("pl_pos"))
        {
            FFormationSlot Slot;
            Slot.Position.x = Reader->get_value_float(0);
            Slot.Position.y = Reader->get_value_float(1);
            Slot.Position.z = Reader->get_value_float(2);
            Slot.Orientation = SlotOrientation;
            Slot.bPlayerSlot = true;
            Formation.Slots.insert(Formation.Slots.end(), 1, Slot);       // FUN_06efd610
        }
    }

    // An existing key keeps its formation.
    GFormations.insert(std::pair<unsigned int const, FFormation>(Key.Id, Formation));
}

// FUN_06efd070.
void __cdecl ClearFormations()
{
    for (std::map<unsigned int, FFormation>::iterator It = GFormations.begin();
         It != GFormations.end(); ++It)
    {
        It->second.Slots.clear();
    }
    GFormations.clear();
}

// FUN_06efd1a0.
FFormation* __cdecl FindFormation(unsigned int const* FormationId)
{
    std::map<unsigned int, FFormation>::iterator It = GFormations.find(*FormationId);
    if (It == GFormations.end())
        return nullptr;
    return &It->second;
}
