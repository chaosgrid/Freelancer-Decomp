// The ship-side archetypes: DamageObjInfo(List), ShieldLink, CollisionGroup, EqObj, Solar and
// Ship, read from the ship and solar INI sections.
//
// Retail: Common.dll, Common\Archetype.cpp.

#include "Common/Archetype.h"
#include "ArchetypeInternal.h"

#include "Common/Object.h" // CollisionGroupDesc (get_undamaged_collision_group_list)
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"  // TERMINAL_TYPE (the docking_sphere type table)
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhyArch.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"

#include <cstddef>
#include <list>
#include <map>
#include <math.h>
#include <memory>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace Archetype
{
    // Types and helpers local to this file.
    namespace
    {
        // PTR_s_berth_063eca00, the 8-entry table EqObj::read's "docking_sphere" case consults.
        // A miss yields type 0 (EqObj::read masks the value with FUN_062fbb90's result).
        struct DockTypeEntry
        {
            char const* Text;
            unsigned Value;
        };

        DockTypeEntry const* DockTypeTable(unsigned* outCount)
        {
            static DockTypeEntry const TABLE[] = {
                {"berth", TERM_BERTH},
                {"moor_small", TERM_MOOR_SMALL},
                {"moor_medium", TERM_MOOR_MEDIUM},
                {"moor_large", TERM_MOOR_LARGE},
                {"ring", TERM_RING},
                {"pad", TERM_RING}, // the archetype table has no TERM_PAD
                {"jump", TERM_JUMP},
                {"airlock", TERM_AIRLOCK},
            };
            if (outCount != nullptr)
                *outCount = sizeof(TABLE) / sizeof(TABLE[0]);
            return TABLE;
        }

        // FUN_062fbb90 (thiscall on the table, RET 0xc: Name, &Out, Count): a null entry name is
        // skipped, otherwise DACOM.DLL stricmp(Name, entry) == 0 stores the value and returns
        // true; no match -> false with Out untouched. No guard on Name or Out.
        bool TryLookupDockType(char const* name, unsigned* outValue)
        {
            unsigned count = 0;
            DockTypeEntry const* table = DockTypeTable(&count);
            for (unsigned index = 0; index < count; ++index)
            {
                if (table[index].Text == nullptr)
                    continue;
                if (CallDacomStricmp(name, table[index].Text) == 0)
                {
                    *outValue = table[index].Value;
                    return true;
                }
            }
            return false;
        }
    } // namespace

    // Types and helpers local to this file.
    namespace
    {
        struct NamedType
        {
            char const* Name;
            unsigned Type;
        };

        // PTR_DAT_063ec968, 19 entries.
        const NamedType g_CollisionGroupTypes[] = {
            {"Fin", CollisionGroup::GROUP_TYPE_FIN},
            {"Top_Fin", CollisionGroup::GROUP_TYPE_TOP_FIN},
            {"Port_Fin", CollisionGroup::GROUP_TYPE_PORT_FIN},
            {"Starboard_Fin", CollisionGroup::GROUP_TYPE_STARBOARD_FIN},
            {"Port_Wing", CollisionGroup::GROUP_TYPE_PORT_WING},
            {"Starboard_Wing", CollisionGroup::GROUP_TYPE_STARBOARD_WING},
            {"Middle_Wing", CollisionGroup::GROUP_TYPE_MIDDLE_WING},
            {"Engine", CollisionGroup::GROUP_TYPE_ENGINE},
            {"Port_Engine", CollisionGroup::GROUP_TYPE_PORT_ENGINE},
            {"Middle_Engine", CollisionGroup::GROUP_TYPE_MIDDLE_ENGINE},
            {"Starboard_Engine", CollisionGroup::GROUP_TYPE_STARBOARD_ENGINE},
            {"Top_Engine", CollisionGroup::GROUP_TYPE_TOP_ENGINE},
            {"Bottom_Engine", CollisionGroup::GROUP_TYPE_BOTTOM_ENGINE},
            {"Spoiler", CollisionGroup::GROUP_TYPE_SPOILER},
            {"Tail", CollisionGroup::GROUP_TYPE_TAIL},
            {"Port_Side_Panel", CollisionGroup::GROUP_TYPE_PORT_SIDE_PANEL},
            {"Starboard_Side_Panel", CollisionGroup::GROUP_TYPE_STARBOARD_SIDE_PANEL},
            {"Port_Arm", CollisionGroup::GROUP_TYPE_PORT_ARM},
            {"Starboard_Arm", CollisionGroup::GROUP_TYPE_STARBOARD_ARM}
        };

        // PTR_s_scanner_063ec8f8, 14 entries. Values are EquipType bits.
        const NamedType g_LinkedEquipTypes[] = {
            {"scanner", EQUIP_TYPE_SCANNER},
            {"engine", EQUIP_TYPE_ENGINE},
            {"weapon", EQUIP_TYPE_GUN},
            {"shield", EQUIP_TYPE_SHIELD},
            {"thruster", EQUIP_TYPE_THRUSTER},
            {"power", EQUIP_TYPE_POWER},
            {"light", EQUIP_TYPE_LIGHT},
            {"tractor", EQUIP_TYPE_TRACTOR},
            {"attached_fx", EQUIP_TYPE_ATTACHED_FX},
            {"internal_fx", EQUIP_TYPE_INTERNAL_FX},
            {"tradelane", EQUIP_TYPE_TRADE_LANE},
            {"repairdroid", EQUIP_TYPE_REPAIR_DROID},
            {"cloaking_device", EQUIP_TYPE_CLOAK},
            {"armor", EQUIP_TYPE_ARMOR}
        };

        // FUN_062f9b10's two table walks ("type", "linked_equip"), DACOM stricmp.
        unsigned LookupNamedType(char const* name, NamedType const* table, unsigned count,
                                 unsigned defaultValue)
        {
            unsigned index = 0;
            for (; index < count; ++index)
            {
                if (table[index].Name != nullptr && CallDacomStricmp(name, table[index].Name) == 0)
                    return table[index].Type;
            }
            return defaultValue;
        }

        // The per-entry test of DamageObjInfoList::IsValid and of FUN_062f9b10's two post-loop
        // walks: an empty hardpoint string (no null test) or zero low 30 id bits.
        bool DamageObjUnmatched(DamageObjInfo const& info)
        {
            if (info.Hardpoint.Value[0] == '\0')
                return true;
            if ((info.Arch.ID & 0x3fffffff) == 0)
                return true;
            return false;
        }

        // FUN_062f9700's two shapes: a last entry with an empty hardpoint (*_hp) or an empty id
        // (*_obj) is filled in, otherwise a new entry is appended. Retail reads the value after
        // the test; the order does not matter.
        void FillOrPushHP(std::vector<DamageObjInfo>& list, char const* hp)
        {
            if (!list.empty() && list.back().Hardpoint.Value[0] == '\0')
            {
                list.back().Hardpoint.Value = hp;
                return;
            }
            DamageObjInfo info;
            info.Hardpoint.Value = hp;
            info.Arch.Clear();
            list.push_back(info);
        }

        void FillOrPushObj(std::vector<DamageObjInfo>& list, unsigned archID)
        {
            if (!list.empty() && list.back().Arch.IsEmpty())
            {
                list.back().Arch.ID = archID;
                return;
            }
            DamageObjInfo info;
            info.Hardpoint.Clear();
            info.Arch.ID = archID;
            list.push_back(info);
        }

        // FUN_062f9700 (cdecl: reader, dmg list, group-dmg list). Every value is the whole
        // value string. The retail list keeps its own size at +0x08; the port mirrors it in
        // Count.
        bool ReadDamagePair(INIReader& reader, CollisionGroup* group)
        {
            if (reader.IsValue("dmg_hp"))
            {
                FillOrPushHP(*group->DmgObjs.Items, StringAlloc(reader.GetValueString(), false));
                group->DmgObjs.Count = (unsigned)group->DmgObjs.Items->size();
                return true;
            }
            if (reader.IsValue("dmg_obj"))
            {
                FillOrPushObj(*group->DmgObjs.Items, CreateID(reader.GetValueString()));
                group->DmgObjs.Count = (unsigned)group->DmgObjs.Items->size();
                return true;
            }
            if (reader.IsValue("group_dmg_hp"))
            {
                FillOrPushHP(*group->GroupDmgObjs.Items, StringAlloc(reader.GetValueString(), false));
                group->GroupDmgObjs.Count = (unsigned)group->GroupDmgObjs.Items->size();
                return true;
            }
            if (reader.IsValue("group_dmg_obj"))
            {
                FillOrPushObj(*group->GroupDmgObjs.Items, CreateID(reader.GetValueString()));
                group->GroupDmgObjs.Count = (unsigned)group->GroupDmgObjs.Items->size();
                return true;
            }
            return false;
        }

        void WarnUnmatchedDamage(CollisionGroup* group, std::vector<DamageObjInfo>* list,
                                 char const* fmt, int line)
        {
            unsigned index = 0;
            for (; index < list->size(); ++index)
            {
                if (!DamageObjUnmatched((*list)[index]))
                    continue;
                g_Fdump(FDUMP_WARNING, fmt, g_ArchetypeSource, line, group->ObjName);
                list->clear();
                return;
            }
        }
    } // namespace

    // Retail 0xf8a0. Hardpoint.clear() stores the StringCache pool's shared empty string.
    DamageObjInfo::DamageObjInfo()
    {
        Hardpoint.Clear();
        Arch.Clear();
    }

    // Retail 0x20ee0 (the same bytes also serve operator=).
    DamageObjInfo::DamageObjInfo(DamageObjInfo const& other)
        : Hardpoint(other.Hardpoint)
        , Arch(other.Arch)
    {
    }

    // Retail 0xc6c0.
    ShieldLink::ShieldLink()
    {
        ShieldArch.Clear();
        EquipID = SUBOBJ_ID_NONE;
        Hardpoint.Clear();
    }

    // The four comparisons (retail 0xf840 / 0xf820 / 0xf860 / 0xf880) look at Arch.Id only,
    // unsigned; Hardpoint is not considered.
    bool DamageObjInfo::operator<(DamageObjInfo const& other) const
    {
        return Arch.ID < other.Arch.ID;
    }

    bool DamageObjInfo::operator==(DamageObjInfo const& other) const
    {
        return Arch.ID == other.Arch.ID;
    }

    bool DamageObjInfo::operator!=(DamageObjInfo const& other) const
    {
        return Arch.ID != other.Arch.ID;
    }

    bool DamageObjInfo::operator>(DamageObjInfo const& other) const
    {
        return other.Arch.ID < Arch.ID;
    }

    // Retail 0xf8f0. Retail's std::list (head at +0x04, size at +0x08) is a vector here; the
    // allocator byte is an uninitialised stack byte in retail.
    DamageObjInfoList::DamageObjInfoList()
        : Items(new std::vector<DamageObjInfo>())
        , Count(0)
    {
    }

    // Retail 0xf920 (the same bytes as list<CollisionGroupDesc>'s copy ctor).
    DamageObjInfoList::DamageObjInfoList(DamageObjInfoList const& other)
        : Items(new std::vector<DamageObjInfo>(*other.Items))
        , Count((unsigned)other.Items->size())
    {
        Allocator = other.Allocator;
    }

    // Retail 0x468e0.
    DamageObjInfoList::~DamageObjInfoList()
    {
        delete Items;
        Items = nullptr;
        Count = 0;
    }

    // Retail 0xf9b0; returns at once on self-assignment. The vector assignment gives the same
    // element-wise result as retail's node overwrite / erase / append.
    DamageObjInfoList& DamageObjInfoList::operator=(DamageObjInfoList const& other)
    {
        if (this != &other)
        {
            *Items = *other.Items;
            Count = (unsigned)Items->size();
        }
        return *this;
    }

    // Retail 0xf8c0: every entry needs a non-empty hardpoint and a nonzero low-30-bit id; an
    // empty list is valid.
    bool DamageObjInfoList::IsValid()
    {
        for (DamageObjInfo const& info : *Items)
        {
            if (DamageObjUnmatched(info))
                return false;
        }
        return true;
    }

    // FuseIgnitionList's four members are the same list code inlined in CollisionGroup's ctor,
    // copy ctor and operator= (see the class comment).
    FuseIgnitionList::FuseIgnitionList()
        : Items(new std::vector<GroupFuse>())
        , Count(0)
    {
    }

    FuseIgnitionList::FuseIgnitionList(FuseIgnitionList const& other)
        : Items(new std::vector<GroupFuse>(*other.Items))
        , Count((unsigned)other.Items->size())
    {
        Allocator = other.Allocator;
    }

    FuseIgnitionList::~FuseIgnitionList()
    {
        delete Items;
        Items = nullptr;
        Count = 0;
    }

    FuseIgnitionList& FuseIgnitionList::operator=(FuseIgnitionList const& other)
    {
        if (this != &other)
        {
            *Items = *other.Items;
            Count = (unsigned)Items->size();
        }
        return *this;
    }

    CollisionGroup::CollisionGroup()
        : Next(nullptr)
        , ID(0)
        , ObjName("")
        , Type(1)
        , HitPts(0)
        , Separable(false)
        , DestroyParent(false)
        , RootHealthProxy(false)
        , ParentImpulse(0.0f)
        , ChildImpulse(0.0f)
        , Mass(1.0f)
        , HasRotationInertia(false)
        , RotationInertiaX(0.0f)
        , RotationInertiaY(0.0f)
        , RotationInertiaZ(0.0f)
        , ExplosionResistance(1.0f)
        , LinkedEquipType(0)
        , LinkedEquipHealth(0.0f)
    {
        // objName (+0x08) gets the StringCache pool's shared empty string, not a literal.
        ID = SUBOBJ_ID_NONE;
        CacheString emptyName;
        emptyName.Clear();
        ObjName = emptyName.Value;
        SeparationExplosion.Clear();
        DebrisType.Clear();
    }

    CollisionGroup::CollisionGroup(CollisionGroup const& other)
        // Retail 0xfa70. Retail's three std::list members are vectors here; same contents.
        : Next(other.Next)
        , ID(other.ID)
        , ObjName(other.ObjName)
        , Type(other.Type)
        , HitPts(other.HitPts)
        , Separable(other.Separable)
        , DestroyParent(other.DestroyParent)
        , RootHealthProxy(other.RootHealthProxy)
        , ParentImpulse(other.ParentImpulse)
        , ChildImpulse(other.ChildImpulse)
        , Mass(other.Mass)
        , HasRotationInertia(other.HasRotationInertia)
        , RotationInertiaX(other.RotationInertiaX)
        , RotationInertiaY(other.RotationInertiaY)
        , RotationInertiaZ(other.RotationInertiaZ)
        , SeparationExplosion(other.SeparationExplosion)
        , DebrisType(other.DebrisType)
        , ExplosionResistance(other.ExplosionResistance)
        // Each list's size is the number of elements copied, not Other's size field.
        , DmgObjs(other.DmgObjs)
        , GroupDmgObjs(other.GroupDmgObjs)
        , Fuses(other.Fuses)
        , LinkedEquipType(other.LinkedEquipType)
        , LinkedEquipHealth(other.LinkedEquipHealth)
    {
    }

    CollisionGroup::~CollisionGroup()
    {
        // The three lists free themselves (DamageObjInfoList::~ 0x468e0 for the first two).
    }

    CollisionGroup& CollisionGroup::operator=(CollisionGroup const& other)
    {
        // Retail 0xfbc0. Retail reuses the list nodes in place; the vector assignment gives the
        // same contents. Retail also copies the intrusive Next pointer (reproduced; no call site
        // is known). No top-level self test; each list has its own.
        Next = other.Next;
        ID = other.ID;
        ObjName = other.ObjName;
        Type = other.Type;
        HitPts = other.HitPts;
        Separable = other.Separable;
        DestroyParent = other.DestroyParent;
        RootHealthProxy = other.RootHealthProxy;
        ParentImpulse = other.ParentImpulse;
        ChildImpulse = other.ChildImpulse;
        Mass = other.Mass;
        HasRotationInertia = other.HasRotationInertia;
        RotationInertiaX = other.RotationInertiaX;
        RotationInertiaY = other.RotationInertiaY;
        RotationInertiaZ = other.RotationInertiaZ;
        SeparationExplosion = other.SeparationExplosion;
        DebrisType = other.DebrisType;
        ExplosionResistance = other.ExplosionResistance;
        DmgObjs = other.DmgObjs;
        GroupDmgObjs = other.GroupDmgObjs;
        Fuses = other.Fuses;
        LinkedEquipType = other.LinkedEquipType;
        LinkedEquipHealth = other.LinkedEquipHealth;
        return *this;
    }

    // FUN_062f9b10, cdecl(reader, owner, id). Both callers (LoadShips, LoadSolar) pass a
    // non-null owner. "obj", "type", "separation_explosion" and "debris_type" read the whole
    // value string; "fuse" and "linked_equip" the indexed one.
    void ReadCollisionGroup(INIReader& reader, CEqObjArchetype* owner, unsigned short groupID)
    {
        CollisionGroup* group = new CollisionGroup();
        group->ID = groupID;

        while (reader.ReadValue())
        {
            if (reader.IsValue("obj"))
            {
                group->ObjName = StringAlloc(reader.GetValueString(), false);
            }
            else if (reader.IsValue("type"))
            {
                group->Type = LookupNamedType(reader.GetValueString(), g_CollisionGroupTypes,
                                              sizeof(g_CollisionGroupTypes) / sizeof(g_CollisionGroupTypes[0]),
                                              1);
            }
            else if (reader.IsValue("hit_pts"))
            {
                group->HitPts = reader.GetValueInt(0);
            }
            else if (reader.IsValue("separable"))
            {
                group->Separable = true;
            }
            else if (reader.IsValue("destroy_parent"))
            {
                if (reader.IsValueEmpty(0))
                    group->DestroyParent = true;
                else
                    group->DestroyParent = reader.GetValueBool(0);
            }
            else if (reader.IsValue("root_health_proxy"))
            {
                group->RootHealthProxy = reader.GetValueBool(0);
            }
            else if (reader.IsValue("parent_impulse"))
            {
                group->ParentImpulse = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("child_impulse"))
            {
                group->ChildImpulse = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("mass"))
            {
                group->Mass = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("rotation_inertia"))
            {
                group->RotationInertiaX = reader.GetValueFloat(0);
                group->RotationInertiaY = reader.GetValueFloat(1);
                group->RotationInertiaZ = reader.GetValueFloat(2);
                group->HasRotationInertia = true;
            }
            else if (reader.IsValue("separation_explosion"))
            {
                group->SeparationExplosion.ID = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("debris_type"))
            {
                group->DebrisType.ID = CreateID(reader.GetValueString());
            }
            else if (ReadDamagePair(reader, group))
            {
            }
            else if (reader.IsValue("explosion_resistance"))
            {
                group->ExplosionResistance = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("fuse"))
            {
                GroupFuse fuse;
                fuse.Fuse.ID = CreateID(reader.GetValueString(0));
                fuse.StartOffset = reader.GetValueFloat(1);
                fuse.HitPointThreshold = reader.GetValueFloat(2);
                group->Fuses.Items->push_back(fuse);
                group->Fuses.Count = (unsigned)group->Fuses.Items->size();
            }
            else if (reader.IsValue("linked_equip"))
            {
                group->LinkedEquipType =
                    LookupNamedType(reader.GetValueString(0), g_LinkedEquipTypes,
                                    sizeof(g_LinkedEquipTypes) / sizeof(g_LinkedEquipTypes[0]), 0);
                group->LinkedEquipHealth = reader.GetValueFloat(1);
            }
        }

        WarnUnmatchedDamage(group, group->DmgObjs.Items,
                            "%s(%d) : *** WARNING: Unmatched dmg_obj or dmg_hp values for Group[%s].  No damage objects will be attached.",
                            0x11de);
        group->DmgObjs.Count = (unsigned)group->DmgObjs.Items->size();
        WarnUnmatchedDamage(group, group->GroupDmgObjs.Items,
                            "%s(%d) : *** WARNING: Unmatched group_dmg_obj or group_dmg_hp values for Group[%s].  No damage objects will be attached.",
                            0x11e3);
        group->GroupDmgObjs.Count = (unsigned)group->GroupDmgObjs.Items->size();

        if (owner->CollisionGroups == nullptr)
        {
            owner->CollisionGroups = group;
            return;
        }
        CollisionGroup* tail = owner->CollisionGroups;
        while (tail->Next != nullptr)
            tail = tail->Next;
        tail->Next = group;
    }

    CEqObjArchetype::CEqObjArchetype(ICliObj* inCompanion)
        : CRootArchetype(inCompanion)
        , CollisionGroups(nullptr)
        , ShieldIDNext(0xfff0)
        , Fuses(nullptr)
        , FusesHeadSlot(0)
        , FusesSize(0)
        , Nomad(false)
        , DockingCamera(true)
    {
        Fuses = new std::vector<GroupFuse>();
    }

    // Retail 0x91460: Root(0), empty sub-objects, then EqObj::operator= inline. Deviation:
    // retail never writes nomad (+0x80) and dockingCamera (+0x81), so they keep whatever the
    // allocation held; the port gives them the default ctor's values (false / true).
    CEqObjArchetype::CEqObjArchetype(CEqObjArchetype const& other)
        : CRootArchetype(nullptr)
        , CollisionGroups(nullptr)
        , ShieldIDNext(0xfff0)
        , Fuses(new std::vector<GroupFuse>())
        , FusesHeadSlot(0)
        , FusesSize(0)
        , Nomad(false)
        , DockingCamera(true)
    {
        operator=(other);
    }

    CEqObjArchetype::~CEqObjArchetype()
    {
        CollisionGroup* group = CollisionGroups;
        while (group != nullptr)
        {
            CollisionGroup* next = group->Next;
            delete group;
            group = next;
        }
        CollisionGroups = nullptr;
        delete Fuses;
        Fuses = nullptr;
    }

    // Backs Ship/Solar "inherit=" (LoadShips 0x062f2d43 / LoadSolar 0x062f383d). Root part,
    // the docking-sphere vector (retail inlines vector::operator=), and a fresh copy of the
    // CollisionGroup chain (operator new(0x6c) + copy ctor per node). Like retail, an existing
    // destination chain is not freed first (both callers assign into a fresh EqObj).
    // shieldIDNext, shieldLinks, Fuses, nomad and dockingCamera are not copied by retail
    // either. Returns EqObj const&, matching retail's mangled return type.
    CEqObjArchetype const& CEqObjArchetype::operator=(CEqObjArchetype const& other)
    {
        CRootArchetype::operator=(other);

        DockingSpheres = other.DockingSpheres;

        // The donor's head is read before *this is written, so self-assignment walks safely.
        CollisionGroup* srcHead = other.CollisionGroups;
        CollisionGroup* newHead = nullptr;
        CollisionGroup** tail = &newHead;
        for (CollisionGroup const* cur = srcHead; cur != nullptr; cur = cur->Next)
        {
            CollisionGroup* newNode = new CollisionGroup(*cur);
            newNode->Next = nullptr;
            *tail = newNode;
            tail = &newNode->Next;
        }
        CollisionGroups = newHead;

        return *this;
    }

    // 0x062f1c60, a tail jump to Root::redefine.
    void CEqObjArchetype::Redefine(CRootArchetype const& other)
    {
        CRootArchetype::Redefine(other);
    }

    bool CEqObjArchetype::Read(INIReader& reader)
    {
        if (CRootArchetype::Read(reader))
            return true;

        if (reader.IsValue("docking_camera"))
        {
            DockingCamera = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("docking_sphere"))
        {
            // Lookup FUN_062fbb90, push helper FUN_062fc710. The hardpoint name is lower-cased
            // in place.
            DockingSphere sphere;

            char const* typeName = reader.GetValueString(0);
            unsigned foundType = 0;
            sphere.Type = TryLookupDockType(typeName, &foundType) ? foundType : 0;

            char* hardpointAlloc = StringAlloc(reader.GetValueString(1), false);
            _strlwr(hardpointAlloc);
            sphere.HardpointName = hardpointAlloc;

            sphere.Radius = reader.GetValueFloat(2);

            if (!reader.IsValueEmpty(3))
                sphere.AnimName = StringAlloc(reader.GetValueString(3), false);

            DockingSpheres.push_back(sphere);
            return true;
        }

        if (reader.IsValue("fuse"))
        {
            // Parsed as ReadCollisionGroup's "fuse" case; stored in the Fuses vector (+0x74).
            GroupFuse fuse;
            fuse.Fuse.ID = CreateID(reader.GetValueString(0));
            fuse.StartOffset = reader.GetValueFloat(1);
            fuse.HitPointThreshold = reader.GetValueFloat(2);
            Fuses->push_back(fuse);
            return true;
        }

        if (reader.IsValue("shield_link"))
        {
            ShieldLink link;
            link.ShieldArch.Clear();
            link.EquipID = 0;
            link.Hardpoint.Clear();
            char const* archName = reader.GetValueString(0);
            link.ShieldArch.ID = CreateID(archName);
            ++ShieldIDNext;
            link.EquipID = ShieldIDNext;
            link.Hardpoint.Value = StringAlloc(reader.GetValueString(1), false);
            unsigned valueIndex = 2;
            while (!reader.IsValueEmpty(valueIndex))
            {
                CacheString hpName;
                hpName.Value = StringAlloc(reader.GetValueString(valueIndex), false);
                link.GeneratorHps.push_back(hpName);
                valueIndex += 1;
            }
            ShieldLinks.push_back(link);
            return true;
        }

        if (reader.IsValue("nomad"))
        {
            Nomad = reader.GetValueBool(0);
            return true;
        }

        return false;
    }

    AClassType CEqObjArchetype::GetClassType() const
    {
        return A_CLASS_EQ_OBJ;
    }

    CollisionGroup const* CEqObjArchetype::GetGroupByID(unsigned short groupID) const
    {
        CollisionGroup* group = CollisionGroups;
        while (group != nullptr)
        {
            if (group->ID == groupID)
                return group;
            group = group->Next;
        }
        return nullptr;
    }

    CollisionGroup const* CEqObjArchetype::GetGroupByName(CacheString const& name) const
    {
        CollisionGroup* group = CollisionGroups;
        while (group != nullptr)
        {
            // Interned StringCache pointers are compared, not their text.
            if (group->ObjName == name.Value)
                return group;
            group = group->Next;
        }
        return nullptr;
    }

    bool CEqObjArchetype::TraverseGroups(CollisionGroup const*& cursor) const
    {
        if (cursor == nullptr)
        {
            cursor = CollisionGroups;
            return cursor != nullptr;
        }
        cursor = cursor->Next;
        return cursor != nullptr;
    }

    // Common.dll.c 0x91f00. See header comment: archetype-level list, every group
    // reported at full (1.0f) health since the archetype carries no per-instance damage.
    bool CEqObjArchetype::GetUndamagedCollisionGroupList(std::list<CollisionGroupDesc>& outDescs) const
    {
        outDescs.clear();
        for (CollisionGroup const* group = CollisionGroups; group != nullptr; group = group->Next)
        {
            CollisionGroupDesc desc;
            desc.ID = group->ID;
            desc.Pad02 = 0;
            desc.Health = 1.0f;
            outDescs.push_back(desc);
        }
        return true;
    }

    bool CEqObjArchetype::DockTerminalValid(int index) const
    {
        // Retail 0xc950: Index != -1, a non-null end, and Index below the element count.
        if (index == -1 || DockingSpheres.empty())
            return false;
        return (size_t)index < DockingSpheres.size();
    }

    CSolarArchetype::CSolarArchetype(ICliObj* inCompanion)
        : CEqObjArchetype(inCompanion)
        , Destructible(false)
        , SolarRadius(500.0f)
        , Toughness(0)
    {
        OpenAnim.Clear();
        JumpOutHP.Clear();
        Loadout.Clear();
    }

    CSolarArchetype::~CSolarArchetype()
    {
        // Retail 0626d230 is `JMP EqObj::~EqObj`: Solar's own members are all scalars.
    }

    bool CSolarArchetype::Read(INIReader& reader)
    {
        // FUN_062f3470. No "inherit" case: LoadSolar handles that key before calling read(). The
        // three string keys read the whole value string, not the indexed one.
        if (CEqObjArchetype::Read(reader))
            return true;

        if (reader.IsValue("toughness"))
        {
            Toughness = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("destructible"))
        {
            Destructible = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("open_anim"))
        {
            OpenAnim.Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("loadout"))
        {
            Loadout.ID = CreateID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("jump_out_hp"))
        {
            JumpOutHP.Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("solar_radius"))
        {
            SolarRadius = reader.GetValueFloat(0);
            return true;
        }

        return false;
    }

    void CSolarArchetype::Redefine(CRootArchetype const& other)
    {
        CRootArchetype::Redefine(other);
        CSolarArchetype const* donor = static_cast<CSolarArchetype const*>(&other);
        if (donor->Toughness != Toughness)
            Toughness = donor->Toughness;
    }

    AClassType CSolarArchetype::GetClassType() const
    {
        // Retail 0x71740.
        return A_CLASS_SOLAR;
    }

    // .rdata:063a08ac (exported ?MAX_EXHAUST_NOZZLES@Ship@Archetype@@2HB): int 9.
    int const CShipArchetype::MAX_EXHAUST_NOZZLES = 9;

    CShipArchetype::CShipArchetype(ICliObj* inCompanion)
        : CEqObjArchetype(inCompanion)
        , CCommReferrable()
        , IDsInfo1(0)
        , IDsInfo2(0)
        , IDsInfo3(0)
        , ShipClass(0)
        , NumExhaustNozzles(9)
        , HoldSize(0.0f)
        , LinearDrag(100.0f)
        , AngularDragX(0.75f)
        , AngularDragY(0.75f)
        , AngularDragZ(0.75f)
        , SteeringTorqueX(2000.0f)
        , SteeringTorqueY(2000.0f)
        , SteeringTorqueZ(2000.0f)
        , NudgeForce(0.0f)
        , StrafeForce(0.0f)
        , StrafePowerUsage(0.0f)
        , MaxBankAngle(0.0f)
        , LegalHps()                        // retail zeroes the vector header at +0x130
        , NanobotLimit(-1)
        , ShieldBatteryLimit(-1)
    {
        BayDoorAnim.Clear();
        HPBaySurface.Clear();
        HPBayExternal.Clear();
        // Defaults to "HpHeadlight", not empty.
        HPTractorSource.Value = StringAlloc("HpHeadlight", false);
    }

    CShipArchetype::~CShipArchetype()
    {
        // Retail 0xd000: +0x130 is a vector of 0x14-byte elements each owning an inner
        // vector<CacheString>; ~vector frees the same buffers. The pool strings are not freed
        // by retail either. Retail's apparent `MetaList<>::operator=(element+4, elem)` call over
        // each inner range sits where VC6 inlines vector<CacheString>::_Destroy and has no
        // observable effect (inferred from the shape, not read byte by byte).
        LegalHps.clear();
    }

    bool CShipArchetype::Read(INIReader& reader)
    {
        // FUN_062f21b0. No "inherit" case: LoadShips handles that key before calling read(). The
        // four CacheString keys read the whole value string; hp_type uses the indexed one.
        if (CEqObjArchetype::Read(reader))
            return true;

        if (reader.IsValue("bay_door_anim"))
        {
            BayDoorAnim.Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("HP_bay_surface"))
        {
            HPBaySurface.Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("HP_bay_external"))
        {
            HPBayExternal.Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("HP_tractor_source"))
        {
            HPTractorSource.Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("num_exhaust_nozzles"))
        {
            NumExhaustNozzles = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("hold_size"))
        {
            HoldSize = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("linear_drag"))
        {
            LinearDrag = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("angular_drag"))
        {
            AngularDragX = reader.GetValueFloat(0);
            AngularDragY = reader.GetValueFloat(1);
            AngularDragZ = reader.GetValueFloat(2);
            return true;
        }

        if (reader.IsValue("steering_torque"))
        {
            SteeringTorqueX = reader.GetValueFloat(0);
            SteeringTorqueY = reader.GetValueFloat(1);
            SteeringTorqueZ = reader.GetValueFloat(2);
            return true;
        }

        if (reader.IsValue("nudge_force"))
        {
            NudgeForce = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("strafe_force"))
        {
            StrafeForce = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("strafe_power_usage"))
        {
            StrafePowerUsage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("ids_info1"))
        {
            IDsInfo1 = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("ids_info2"))
        {
            IDsInfo2 = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("ids_info3"))
        {
            IDsInfo3 = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("ship_class"))
        {
            ShipClass = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("nanobot_limit"))
        {
            NanobotLimit = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("shield_battery_limit"))
        {
            ShieldBatteryLimit = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("max_bank_angle"))
        {
            // The value stays unrounded; clamped to 180.0f (DAT_063a15b4, unordered kept), times
            // DAT_0639d210, rounded once to float.
            double degrees = reader.ValueNum(0);
            if (degrees > 180.0)
                degrees = 180.0;
            MaxBankAngle = (float)(degrees * (double)0.017453292f);
            return true;
        }

        // A virtual call on the CommReferrable subobject (+0x94).
        if (ReadCommINIData(reader))
            return true;

        if (!reader.IsValue("hp_type"))
            return false;

        // hp_type = <class name>, <hardpoint>, ... An unknown class (or value 0) swallows the
        // line; otherwise one LegalHPTypes entry with its hardpoint names.
        unsigned value = 0;
        if (!TryLookupHPType(reader.GetValueString(0), &value) || value == 0)
            return true;
        HPAttachmentType const type = (HPAttachmentType)value;

        LegalHps.push_back(LegalHPTypes());
        LegalHPTypes& entry = LegalHps.back();
        entry.Type = type;

        for (int index = 1; !reader.IsValueEmpty(index); ++index)
        {
            CacheString hp;
            hp.Value = StringAlloc(reader.GetValueString(index), false);
            entry.Hardpoints.push_back(hp);
        }
        return true;

    }

    // FUN_062f29a0. Returns the inner vector even when it is empty; only "no element of this
    // class" yields null. Server.dll's reason-3 cheat check depends on that distinction.
    std::vector<CacheString> const* CShipArchetype::GetLegalHps(HPAttachmentType type) const
    {
        for (unsigned int index = 0; index < LegalHps.size(); ++index)
        {
            if (LegalHps[index].Type == type)
                return &LegalHps[index].Hardpoints;
        }
        return nullptr;
    }

    // Common.dll.c 0x927f0. Only copies hpBaySurface/hpBayExternal/hpTractorSource and the
    // physics scalars (hold_size .. max_bank_angle); bayDoorAnim/idsInfo1-3/ShipClass/
    // numExhaustNozzles/strafePowerUsage are NOT touched by retail's redefine either.
    void CShipArchetype::Redefine(CRootArchetype const& other)
    {
        CRootArchetype::Redefine(other);
        CShipArchetype const* donor = static_cast<CShipArchetype const*>(&other);
        if (donor->HPBaySurface.Value != HPBaySurface.Value)
            HPBaySurface.Value = donor->HPBaySurface.Value;
        if (donor->HPBayExternal.Value != HPBayExternal.Value)
            HPBayExternal.Value = donor->HPBayExternal.Value;
        if (donor->HPTractorSource.Value != HPTractorSource.Value)
            HPTractorSource.Value = donor->HPTractorSource.Value;
        if (donor->HoldSize != HoldSize)
            HoldSize = donor->HoldSize;
        if (donor->LinearDrag != LinearDrag)
            LinearDrag = donor->LinearDrag;
        if (donor->AngularDragX != AngularDragX || donor->AngularDragY != AngularDragY
            || donor->AngularDragZ != AngularDragZ)
        {
            AngularDragX = donor->AngularDragX;
            AngularDragY = donor->AngularDragY;
            AngularDragZ = donor->AngularDragZ;
        }
        if (donor->SteeringTorqueX != SteeringTorqueX || donor->SteeringTorqueY != SteeringTorqueY
            || donor->SteeringTorqueZ != SteeringTorqueZ)
        {
            SteeringTorqueX = donor->SteeringTorqueX;
            SteeringTorqueY = donor->SteeringTorqueY;
            SteeringTorqueZ = donor->SteeringTorqueZ;
        }
        if (donor->NudgeForce != NudgeForce)
            NudgeForce = donor->NudgeForce;
        if (donor->StrafeForce != StrafeForce)
            StrafeForce = donor->StrafeForce;
        if (donor->MaxBankAngle != MaxBankAngle)
            MaxBankAngle = donor->MaxBankAngle;
    }

    AClassType CShipArchetype::GetClassType() const
    {
        // Retail 0xc9a0.
        return A_CLASS_SHIP;
    }
}

// ===========================================================================
// Explicit STL instantiation exported like retail's. Retail Common.dll exports all 55
// members of its VC6 std::list<CollisionGroupDesc>; FreeLancer.exe, Server.dll and
// rpclocal.dll import them by name. The port exports the modern instantiation; the
// importing declaration is in Archetype.h.
// ===========================================================================
template class COMMON_API std::list<CollisionGroupDesc>;
