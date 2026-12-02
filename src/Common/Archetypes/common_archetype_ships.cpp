// The ship-side archetypes: DamageObjInfo(List), ShieldLink, CollisionGroup, EqObj, Solar and
// Ship, read from the ship and solar INI sections.
//
// Retail: Common.dll, Common\Archetype.cpp.

#include "common_archetype.h"
#include "Archetypes/common_archetype_internal.h"

#include "common_cobject.h" // CollisionGroupDesc (get_undamaged_collision_group_list)
#include "common_fuses.h"
#include "common_iface.h"  // TERMINAL_TYPE (the docking_sphere type table)
#include "common_ini.h"
#include "common_misc.h"
#include "common_phyarch.h"
#include "common_universe.h"
#include "DALib.h"
#include "dacom.h"
#include "readfile.h"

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
    namespace
    {
        // PTR_s_berth_063eca00, the 8-entry table EqObj::read's "docking_sphere" case consults.
        // A miss yields type 0 (EqObj::read masks the value with FUN_062fbb90's result).
        struct DockTypeEntry
        {
            char const* text;
            unsigned value;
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
                if (table[index].text == nullptr)
                    continue;
                if (CallDacomStricmp(name, table[index].text) == 0)
                {
                    *outValue = table[index].value;
                    return true;
                }
            }
            return false;
        }
    }

    namespace
    {
        struct NamedType
        {
            char const* name;
            unsigned type;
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
                if (table[index].name != nullptr && CallDacomStricmp(name, table[index].name) == 0)
                    return table[index].type;
            }
            return defaultValue;
        }

        // The per-entry test of DamageObjInfoList::IsValid and of FUN_062f9b10's two post-loop
        // walks: an empty hardpoint string (no null test) or zero low 30 id bits.
        bool DamageObjUnmatched(DamageObjInfo const& info)
        {
            if (info.hardpoint.m_Value[0] == '\0')
                return true;
            if ((info.arch.m_ID & 0x3fffffff) == 0)
                return true;
            return false;
        }

        // FUN_062f9700's two shapes: a last entry with an empty hardpoint (*_hp) or an empty id
        // (*_obj) is filled in, otherwise a new entry is appended. Retail reads the value after
        // the test; the order does not matter.
        void FillOrPushHP(std::vector<DamageObjInfo>& list, char const* hp)
        {
            if (!list.empty() && list.back().hardpoint.m_Value[0] == '\0')
            {
                list.back().hardpoint.m_Value = hp;
                return;
            }
            DamageObjInfo info;
            info.hardpoint.m_Value = hp;
            info.arch.Clear();
            list.push_back(info);
        }

        void FillOrPushObj(std::vector<DamageObjInfo>& list, unsigned archID)
        {
            if (!list.empty() && list.back().arch.IsEmpty())
            {
                list.back().arch.m_ID = archID;
                return;
            }
            DamageObjInfo info;
            info.hardpoint.Clear();
            info.arch.m_ID = archID;
            list.push_back(info);
        }

        // FUN_062f9700 (cdecl: reader, dmg list, group-dmg list). Every value is the whole
        // value string. The retail list keeps its own size at +0x08; the port mirrors it in
        // Count.
        bool ReadDamagePair(INIReader& reader, CollisionGroup* group)
        {
            if (reader.IsValue("dmg_hp"))
            {
                FillOrPushHP(*group->dmgObjs.m_Items, StringAlloc(reader.GetValueString(), false));
                group->dmgObjs.m_Count = (unsigned)group->dmgObjs.m_Items->size();
                return true;
            }
            if (reader.IsValue("dmg_obj"))
            {
                FillOrPushObj(*group->dmgObjs.m_Items, CreateID(reader.GetValueString()));
                group->dmgObjs.m_Count = (unsigned)group->dmgObjs.m_Items->size();
                return true;
            }
            if (reader.IsValue("group_dmg_hp"))
            {
                FillOrPushHP(*group->groupDmgObjs.m_Items, StringAlloc(reader.GetValueString(), false));
                group->groupDmgObjs.m_Count = (unsigned)group->groupDmgObjs.m_Items->size();
                return true;
            }
            if (reader.IsValue("group_dmg_obj"))
            {
                FillOrPushObj(*group->groupDmgObjs.m_Items, CreateID(reader.GetValueString()));
                group->groupDmgObjs.m_Count = (unsigned)group->groupDmgObjs.m_Items->size();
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
                g_Fdump(FDUMP_WARNING, fmt, g_ArchetypeSource, line, group->objName);
                list->clear();
                return;
            }
        }
    }

    // Retail 0xf8a0. Hardpoint.clear() stores the StringCache pool's shared empty string.
    DamageObjInfo::DamageObjInfo()
    {
        hardpoint.Clear();
        arch.Clear();
    }

    // Retail 0x20ee0 (the same bytes also serve operator=).
    DamageObjInfo::DamageObjInfo(DamageObjInfo const& other)
        : hardpoint(other.hardpoint)
        , arch(other.arch)
    {
    }

    // Retail 0xc6c0. Pad06 is not written by retail.
    ShieldLink::ShieldLink()
    {
        shieldArch.Clear();
        equipID = SUBOBJ_ID_NONE;
        hardpoint.Clear();
    }

    // The four comparisons (retail 0xf840 / 0xf820 / 0xf860 / 0xf880) look at Arch.Id only,
    // unsigned; Hardpoint is not considered.
    bool DamageObjInfo::operator<(DamageObjInfo const& other) const
    {
        return arch.m_ID < other.arch.m_ID;
    }

    bool DamageObjInfo::operator==(DamageObjInfo const& other) const
    {
        return arch.m_ID == other.arch.m_ID;
    }

    bool DamageObjInfo::operator!=(DamageObjInfo const& other) const
    {
        return arch.m_ID != other.arch.m_ID;
    }

    bool DamageObjInfo::operator>(DamageObjInfo const& other) const
    {
        return other.arch.m_ID < arch.m_ID;
    }

    // Retail 0xf8f0. Retail's std::list (head at +0x04, size at +0x08) is a vector here; the
    // allocator byte is an uninitialised stack byte in retail.
    DamageObjInfoList::DamageObjInfoList()
        : m_Items(new std::vector<DamageObjInfo>())
        , m_Count(0)
    {
    }

    // Retail 0xf920 (the same bytes as list<CollisionGroupDesc>'s copy ctor).
    DamageObjInfoList::DamageObjInfoList(DamageObjInfoList const& other)
        : m_Items(new std::vector<DamageObjInfo>(*other.m_Items))
        , m_Count((unsigned)other.m_Items->size())
    {
        Pad0[0] = other.Pad0[0];
    }

    // Retail 0x468e0.
    DamageObjInfoList::~DamageObjInfoList()
    {
        delete m_Items;
        m_Items = nullptr;
        m_Count = 0;
    }

    // Retail 0xf9b0; returns at once on self-assignment. The vector assignment gives the same
    // element-wise result as retail's node overwrite / erase / append.
    DamageObjInfoList& DamageObjInfoList::operator=(DamageObjInfoList const& other)
    {
        if (this != &other)
        {
            *m_Items = *other.m_Items;
            m_Count = (unsigned)m_Items->size();
        }
        return *this;
    }

    // Retail 0xf8c0: every entry needs a non-empty hardpoint and a nonzero low-30-bit id; an
    // empty list is valid.
    bool DamageObjInfoList::IsValid()
    {
        for (DamageObjInfo const& info : *m_Items)
        {
            if (DamageObjUnmatched(info))
                return false;
        }
        return true;
    }

    // FuseIgnitionList's four members are the same list code inlined in CollisionGroup's ctor,
    // copy ctor and operator= (see the class comment).
    FuseIgnitionList::FuseIgnitionList()
        : items(new std::vector<GroupFuse>())
        , count(0)
    {
    }

    FuseIgnitionList::FuseIgnitionList(FuseIgnitionList const& other)
        : items(new std::vector<GroupFuse>(*other.items))
        , count((unsigned)other.items->size())
    {
        Pad0[0] = other.Pad0[0];
    }

    FuseIgnitionList::~FuseIgnitionList()
    {
        delete items;
        items = nullptr;
        count = 0;
    }

    FuseIgnitionList& FuseIgnitionList::operator=(FuseIgnitionList const& other)
    {
        if (this != &other)
        {
            *items = *other.items;
            count = (unsigned)items->size();
        }
        return *this;
    }

    CollisionGroup::CollisionGroup()
        : next(nullptr)
        , id(0)
        , objName("")
        , type(1)
        , hitPts(0)
        , separable(false)
        , destroyParent(false)
        , rootHealthProxy(false)
        , parentImpulse(0.0f)
        , childImpulse(0.0f)
        , mass(1.0f)
        , hasRotationInertia(false)
        , rotationInertiaX(0.0f)
        , rotationInertiaY(0.0f)
        , rotationInertiaZ(0.0f)
        , explosionResistance(1.0f)
        , linkedEquipType(0)
        , linkedEquipHealth(0.0f)
    {
        // objName (+0x08) gets the StringCache pool's shared empty string, not a literal.
        id = SUBOBJ_ID_NONE;
        CacheString emptyName;
        emptyName.Clear();
        objName = emptyName.m_Value;
        separationExplosion.Clear();
        debrisType.Clear();
    }

    CollisionGroup::CollisionGroup(CollisionGroup const& other)
        // Retail 0xfa70. Retail's three std::list members are vectors here; same contents.
        : next(other.next)
        , id(other.id)
        , objName(other.objName)
        , type(other.type)
        , hitPts(other.hitPts)
        , separable(other.separable)
        , destroyParent(other.destroyParent)
        , rootHealthProxy(other.rootHealthProxy)
        , parentImpulse(other.parentImpulse)
        , childImpulse(other.childImpulse)
        , mass(other.mass)
        , hasRotationInertia(other.hasRotationInertia)
        , rotationInertiaX(other.rotationInertiaX)
        , rotationInertiaY(other.rotationInertiaY)
        , rotationInertiaZ(other.rotationInertiaZ)
        , separationExplosion(other.separationExplosion)
        , debrisType(other.debrisType)
        , explosionResistance(other.explosionResistance)
        // Each list's size is the number of elements copied, not Other's size field.
        , dmgObjs(other.dmgObjs)
        , groupDmgObjs(other.groupDmgObjs)
        , fuses(other.fuses)
        , linkedEquipType(other.linkedEquipType)
        , linkedEquipHealth(other.linkedEquipHealth)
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
        next = other.next;
        id = other.id;
        objName = other.objName;
        type = other.type;
        hitPts = other.hitPts;
        separable = other.separable;
        destroyParent = other.destroyParent;
        rootHealthProxy = other.rootHealthProxy;
        parentImpulse = other.parentImpulse;
        childImpulse = other.childImpulse;
        mass = other.mass;
        hasRotationInertia = other.hasRotationInertia;
        rotationInertiaX = other.rotationInertiaX;
        rotationInertiaY = other.rotationInertiaY;
        rotationInertiaZ = other.rotationInertiaZ;
        separationExplosion = other.separationExplosion;
        debrisType = other.debrisType;
        explosionResistance = other.explosionResistance;
        dmgObjs = other.dmgObjs;
        groupDmgObjs = other.groupDmgObjs;
        fuses = other.fuses;
        linkedEquipType = other.linkedEquipType;
        linkedEquipHealth = other.linkedEquipHealth;
        return *this;
    }

    // FUN_062f9b10, cdecl(reader, owner, id). Both callers (LoadShips, LoadSolar) pass a
    // non-null owner. "obj", "type", "separation_explosion" and "debris_type" read the whole
    // value string; "fuse" and "linked_equip" the indexed one.
    void ReadCollisionGroup(INIReader& reader, CEqObjArchetype* owner, unsigned short groupID)
    {
        CollisionGroup* group = new CollisionGroup();
        group->id = groupID;

        while (reader.ReadValue())
        {
            if (reader.IsValue("obj"))
            {
                group->objName = StringAlloc(reader.GetValueString(), false);
            }
            else if (reader.IsValue("type"))
            {
                group->type = LookupNamedType(reader.GetValueString(), g_CollisionGroupTypes,
                                              sizeof(g_CollisionGroupTypes) / sizeof(g_CollisionGroupTypes[0]),
                                              1);
            }
            else if (reader.IsValue("hit_pts"))
            {
                group->hitPts = reader.GetValueInt(0);
            }
            else if (reader.IsValue("separable"))
            {
                group->separable = true;
            }
            else if (reader.IsValue("destroy_parent"))
            {
                if (reader.IsValueEmpty(0))
                    group->destroyParent = true;
                else
                    group->destroyParent = reader.GetValueBool(0);
            }
            else if (reader.IsValue("root_health_proxy"))
            {
                group->rootHealthProxy = reader.GetValueBool(0);
            }
            else if (reader.IsValue("parent_impulse"))
            {
                group->parentImpulse = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("child_impulse"))
            {
                group->childImpulse = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("mass"))
            {
                group->mass = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("rotation_inertia"))
            {
                group->rotationInertiaX = reader.GetValueFloat(0);
                group->rotationInertiaY = reader.GetValueFloat(1);
                group->rotationInertiaZ = reader.GetValueFloat(2);
                group->hasRotationInertia = true;
            }
            else if (reader.IsValue("separation_explosion"))
            {
                group->separationExplosion.m_ID = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("debris_type"))
            {
                group->debrisType.m_ID = CreateID(reader.GetValueString());
            }
            else if (ReadDamagePair(reader, group))
            {
            }
            else if (reader.IsValue("explosion_resistance"))
            {
                group->explosionResistance = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("fuse"))
            {
                GroupFuse fuse;
                fuse.fuse.m_ID = CreateID(reader.GetValueString(0));
                fuse.value1 = reader.GetValueFloat(1);
                fuse.value2 = reader.GetValueFloat(2);
                group->fuses.items->push_back(fuse);
                group->fuses.count = (unsigned)group->fuses.items->size();
            }
            else if (reader.IsValue("linked_equip"))
            {
                group->linkedEquipType =
                    LookupNamedType(reader.GetValueString(0), g_LinkedEquipTypes,
                                    sizeof(g_LinkedEquipTypes) / sizeof(g_LinkedEquipTypes[0]), 0);
                group->linkedEquipHealth = reader.GetValueFloat(1);
            }
        }

        WarnUnmatchedDamage(group, group->dmgObjs.m_Items,
                            "%s(%d) : *** WARNING: Unmatched dmg_obj or dmg_hp values for Group[%s].  No damage objects will be attached.",
                            0x11de);
        group->dmgObjs.m_Count = (unsigned)group->dmgObjs.m_Items->size();
        WarnUnmatchedDamage(group, group->groupDmgObjs.m_Items,
                            "%s(%d) : *** WARNING: Unmatched group_dmg_obj or group_dmg_hp values for Group[%s].  No damage objects will be attached.",
                            0x11e3);
        group->groupDmgObjs.m_Count = (unsigned)group->groupDmgObjs.m_Items->size();

        if (owner->m_CollisionGroups == nullptr)
        {
            owner->m_CollisionGroups = group;
            return;
        }
        CollisionGroup* tail = owner->m_CollisionGroups;
        while (tail->next != nullptr)
            tail = tail->next;
        tail->next = group;
    }

    CEqObjArchetype::CEqObjArchetype(ICliObj* inCompanion)
        : CRootArchetype(inCompanion)
        , m_CollisionGroups(nullptr)
        , m_ShieldIDNext(0xfff0)
        , m_ShieldLinks(nullptr)
        , m_Fuses(nullptr)
        , m_Nomad(false)
        , m_DockingCamera(true)
    {
        memset(Pad62, 0, sizeof(Pad62));
        memset(Pad6c, 0, sizeof(Pad6c));
        memset(Pad78, 0, sizeof(Pad78));
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL == 0
        memset(DockingSpheresPad, 0, sizeof(DockingSpheresPad));
#endif

        m_ShieldLinks = new std::vector<ShieldLink>();
        m_Fuses = new std::vector<GroupFuse>();
    }

    // Retail 0x91460: Root(0), empty sub-objects, then EqObj::operator= inline. Deviation:
    // retail never writes m_Nomad (+0x80) and m_DockingCamera (+0x81), so they keep whatever the
    // allocation held; the port gives them the default ctor's values (false / true).
    CEqObjArchetype::CEqObjArchetype(CEqObjArchetype const& other)
        : CRootArchetype(nullptr)
        , m_CollisionGroups(nullptr)
        , m_ShieldIDNext(0xfff0)
        , m_ShieldLinks(new std::vector<ShieldLink>())
        , m_Fuses(new std::vector<GroupFuse>())
        , m_Nomad(false)
        , m_DockingCamera(true)
    {
        memset(Pad62, 0, sizeof(Pad62));
        memset(Pad6c, 0, sizeof(Pad6c));
        memset(Pad78, 0, sizeof(Pad78));
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL == 0
        memset(DockingSpheresPad, 0, sizeof(DockingSpheresPad));
#endif
        operator=(other);
    }

    CEqObjArchetype::~CEqObjArchetype()
    {
        CollisionGroup* group = m_CollisionGroups;
        while (group != nullptr)
        {
            CollisionGroup* next = group->next;
            delete group;
            group = next;
        }
        m_CollisionGroups = nullptr;
        delete m_ShieldLinks;
        m_ShieldLinks = nullptr;
        delete m_Fuses;
        m_Fuses = nullptr;
    }

    // Backs Ship/Solar "inherit=" (LoadShips 0x062f2d43 / LoadSolar 0x062f383d). Root part,
    // the docking-sphere vector (retail inlines vector::operator=), and a fresh copy of the
    // CollisionGroup chain (operator new(0x6c) + copy ctor per node). Like retail, an existing
    // destination chain is not freed first (both callers assign into a fresh EqObj).
    // m_ShieldIDNext, m_ShieldLinks, Fuses, m_Nomad and m_DockingCamera are not copied by retail
    // either. Returns EqObj const&, matching retail's mangled return type.
    CEqObjArchetype const& CEqObjArchetype::operator=(CEqObjArchetype const& other)
    {
        CRootArchetype::operator=(other);

        m_DockingSpheres = other.m_DockingSpheres;

        // The donor's head is read before *this is written, so self-assignment walks safely.
        CollisionGroup* srcHead = other.m_CollisionGroups;
        CollisionGroup* newHead = nullptr;
        CollisionGroup** tail = &newHead;
        for (CollisionGroup const* cur = srcHead; cur != nullptr; cur = cur->next)
        {
            CollisionGroup* newNode = new CollisionGroup(*cur);
            newNode->next = nullptr;
            *tail = newNode;
            tail = &newNode->next;
        }
        m_CollisionGroups = newHead;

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
            m_DockingCamera = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("docking_sphere"))
        {
            // Lookup FUN_062fbb90, push helper FUN_062fc710. The hardpoint name is lower-cased
            // in place.
            DockingSphere sphere;

            char const* typeName = reader.GetValueString(0);
            unsigned foundType = 0;
            sphere.type = TryLookupDockType(typeName, &foundType) ? foundType : 0;

            char* hardpointAlloc = StringAlloc(reader.GetValueString(1), false);
            _strlwr(hardpointAlloc);
            sphere.hardpointName = hardpointAlloc;

            sphere.radius = reader.GetValueFloat(2);

            if (!reader.IsValueEmpty(3))
                sphere.animName = StringAlloc(reader.GetValueString(3), false);

            m_DockingSpheres.push_back(sphere);
            return true;
        }

        if (reader.IsValue("fuse"))
        {
            // Parsed as ReadCollisionGroup's "fuse" case; stored in the Fuses vector (+0x74).
            GroupFuse fuse;
            fuse.fuse.m_ID = CreateID(reader.GetValueString(0));
            fuse.value1 = reader.GetValueFloat(1);
            fuse.value2 = reader.GetValueFloat(2);
            m_Fuses->push_back(fuse);
            return true;
        }

        if (reader.IsValue("shield_link"))
        {
            ShieldLink link;
            link.shieldArch.Clear();
            link.equipID = 0;
            link.Pad06 = 0;
            link.hardpoint.Clear();
            char const* archName = reader.GetValueString(0);
            link.shieldArch.m_ID = CreateID(archName);
            ++m_ShieldIDNext;
            link.equipID = m_ShieldIDNext;
            link.hardpoint.m_Value = StringAlloc(reader.GetValueString(1), false);
            unsigned valueIndex = 2;
            while (!reader.IsValueEmpty(valueIndex))
            {
                CacheString hpName;
                hpName.m_Value = StringAlloc(reader.GetValueString(valueIndex), false);
                link.generatorHps.push_back(hpName);
                valueIndex += 1;
            }
            m_ShieldLinks->push_back(link);
            return true;
        }

        if (reader.IsValue("nomad"))
        {
            m_Nomad = reader.GetValueBool(0);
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
        CollisionGroup* group = m_CollisionGroups;
        while (group != nullptr)
        {
            if (group->id == groupID)
                return group;
            group = group->next;
        }
        return nullptr;
    }

    CollisionGroup const* CEqObjArchetype::GetGroupByName(CacheString const& name) const
    {
        CollisionGroup* group = m_CollisionGroups;
        while (group != nullptr)
        {
            // Interned StringCache pointers are compared, not their text.
            if (group->objName == name.m_Value)
                return group;
            group = group->next;
        }
        return nullptr;
    }

    bool CEqObjArchetype::TraverseGroups(CollisionGroup const*& cursor) const
    {
        if (cursor == nullptr)
        {
            cursor = m_CollisionGroups;
            return cursor != nullptr;
        }
        cursor = cursor->next;
        return cursor != nullptr;
    }

    // Common.dll.c 0x91f00. See header comment: archetype-level list, every group
    // reported at full (1.0f) health since the archetype carries no per-instance damage.
    bool CEqObjArchetype::GetUndamagedCollisionGroupList(std::list<CollisionGroupDesc>& outDescs) const
    {
        outDescs.clear();
        for (CollisionGroup const* group = m_CollisionGroups; group != nullptr; group = group->next)
        {
            CollisionGroupDesc desc;
            desc.id = group->id;
            desc.Pad02 = 0;
            desc.health = 1.0f;
            outDescs.push_back(desc);
        }
        return true;
    }

    bool CEqObjArchetype::DockTerminalValid(int index) const
    {
        // Retail 0xc950: Index != -1, a non-null end, and Index below the element count.
        if (index == -1 || m_DockingSpheres.empty())
            return false;
        return (size_t)index < m_DockingSpheres.size();
    }

    CSolarArchetype::CSolarArchetype(ICliObj* inCompanion)
        : CEqObjArchetype(inCompanion)
        , m_Destructible(false)
        , m_SolarRadius(500.0f)
        , m_Toughness(0)
    {
        m_OpenAnim.Clear();
        m_JumpOutHP.Clear();
        m_Loadout.Clear();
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
            m_Toughness = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("destructible"))
        {
            m_Destructible = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("open_anim"))
        {
            m_OpenAnim.m_Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("loadout"))
        {
            m_Loadout.m_ID = CreateID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("jump_out_hp"))
        {
            m_JumpOutHP.m_Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("solar_radius"))
        {
            m_SolarRadius = reader.GetValueFloat(0);
            return true;
        }

        return false;
    }

    void CSolarArchetype::Redefine(CRootArchetype const& other)
    {
        CRootArchetype::Redefine(other);
        CSolarArchetype const* donor = static_cast<CSolarArchetype const*>(&other);
        if (donor->m_Toughness != m_Toughness)
            m_Toughness = donor->m_Toughness;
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
        , m_IDsInfo1(0)
        , m_IDsInfo2(0)
        , m_IDsInfo3(0)
        , m_ShipClass(0)
        , m_NumExhaustNozzles(9)
        , m_HoldSize(0.0f)
        , m_LinearDrag(100.0f)
        , m_AngularDragX(0.75f)
        , m_AngularDragY(0.75f)
        , m_AngularDragZ(0.75f)
        , m_SteeringTorqueX(2000.0f)
        , m_SteeringTorqueY(2000.0f)
        , m_SteeringTorqueZ(2000.0f)
        , m_NudgeForce(0.0f)
        , m_StrafeForce(0.0f)
        , m_StrafePowerUsage(0.0f)
        , m_MaxBankAngle(0.0f)
        , m_LegalHps()                        // retail zeroes the vector header at +0x130
        , m_NanobotLimit(-1)
        , m_ShieldBatteryLimit(-1)
    {
        m_BayDoorAnim.Clear();
        m_HPBaySurface.Clear();
        m_HPBayExternal.Clear();
        // Defaults to "HpHeadlight", not empty.
        m_HPTractorSource.m_Value = StringAlloc("HpHeadlight", false);
    }

    CShipArchetype::~CShipArchetype()
    {
        // Retail 0xd000: +0x130 is a vector of 0x14-byte elements each owning an inner
        // vector<CacheString>; ~vector frees the same buffers. The pool strings are not freed
        // by retail either. Retail's apparent `MetaList<>::operator=(element+4, elem)` call over
        // each inner range sits where VC6 inlines vector<CacheString>::_Destroy and has no
        // observable effect (inferred from the shape, not read byte by byte).
        m_LegalHps.clear();
    }

    bool CShipArchetype::Read(INIReader& reader)
    {
        // FUN_062f21b0. No "inherit" case: LoadShips handles that key before calling read(). The
        // four CacheString keys read the whole value string; hp_type uses the indexed one.
        if (CEqObjArchetype::Read(reader))
            return true;

        if (reader.IsValue("bay_door_anim"))
        {
            m_BayDoorAnim.m_Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("HP_bay_surface"))
        {
            m_HPBaySurface.m_Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("HP_bay_external"))
        {
            m_HPBayExternal.m_Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("HP_tractor_source"))
        {
            m_HPTractorSource.m_Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        if (reader.IsValue("num_exhaust_nozzles"))
        {
            m_NumExhaustNozzles = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("hold_size"))
        {
            m_HoldSize = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("linear_drag"))
        {
            m_LinearDrag = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("angular_drag"))
        {
            m_AngularDragX = reader.GetValueFloat(0);
            m_AngularDragY = reader.GetValueFloat(1);
            m_AngularDragZ = reader.GetValueFloat(2);
            return true;
        }

        if (reader.IsValue("steering_torque"))
        {
            m_SteeringTorqueX = reader.GetValueFloat(0);
            m_SteeringTorqueY = reader.GetValueFloat(1);
            m_SteeringTorqueZ = reader.GetValueFloat(2);
            return true;
        }

        if (reader.IsValue("nudge_force"))
        {
            m_NudgeForce = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("strafe_force"))
        {
            m_StrafeForce = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("strafe_power_usage"))
        {
            m_StrafePowerUsage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("ids_info1"))
        {
            m_IDsInfo1 = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("ids_info2"))
        {
            m_IDsInfo2 = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("ids_info3"))
        {
            m_IDsInfo3 = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("ship_class"))
        {
            m_ShipClass = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("nanobot_limit"))
        {
            m_NanobotLimit = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("shield_battery_limit"))
        {
            m_ShieldBatteryLimit = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("max_bank_angle"))
        {
            // The value stays unrounded; clamped to 180.0f (DAT_063a15b4, unordered kept), times
            // DAT_0639d210, rounded once to float.
            double degrees = reader.ValueNum(0);
            if (degrees > 180.0)
                degrees = 180.0;
            m_MaxBankAngle = (float)(degrees * (double)0.017453292f);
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

        m_LegalHps.push_back(LegalHPTypes());
        LegalHPTypes& entry = m_LegalHps.back();
        entry.type = type;

        for (int index = 1; !reader.IsValueEmpty(index); ++index)
        {
            CacheString hp;
            hp.m_Value = StringAlloc(reader.GetValueString(index), false);
            entry.hardpoints.push_back(hp);
        }
        return true;

    }

    // FUN_062f29a0. Returns the inner vector even when it is empty; only "no element of this
    // class" yields null. Server.dll's reason-3 cheat check depends on that distinction.
    std::vector<CacheString> const* CShipArchetype::GetLegalHps(HPAttachmentType type) const
    {
        for (unsigned int index = 0; index < m_LegalHps.size(); ++index)
        {
            if (m_LegalHps[index].type == type)
                return &m_LegalHps[index].hardpoints;
        }
        return nullptr;
    }

    // Common.dll.c 0x927f0. Only copies m_HPBaySurface/m_HPBayExternal/m_HPTractorSource and the
    // physics scalars (hold_size .. max_bank_angle); m_BayDoorAnim/m_IDsInfo1-3/ShipClass/
    // m_NumExhaustNozzles/m_StrafePowerUsage are NOT touched by retail's redefine either.
    void CShipArchetype::Redefine(CRootArchetype const& other)
    {
        CRootArchetype::Redefine(other);
        CShipArchetype const* donor = static_cast<CShipArchetype const*>(&other);
        if (donor->m_HPBaySurface.m_Value != m_HPBaySurface.m_Value)
            m_HPBaySurface.m_Value = donor->m_HPBaySurface.m_Value;
        if (donor->m_HPBayExternal.m_Value != m_HPBayExternal.m_Value)
            m_HPBayExternal.m_Value = donor->m_HPBayExternal.m_Value;
        if (donor->m_HPTractorSource.m_Value != m_HPTractorSource.m_Value)
            m_HPTractorSource.m_Value = donor->m_HPTractorSource.m_Value;
        if (donor->m_HoldSize != m_HoldSize)
            m_HoldSize = donor->m_HoldSize;
        if (donor->m_LinearDrag != m_LinearDrag)
            m_LinearDrag = donor->m_LinearDrag;
        if (donor->m_AngularDragX != m_AngularDragX || donor->m_AngularDragY != m_AngularDragY
            || donor->m_AngularDragZ != m_AngularDragZ)
        {
            m_AngularDragX = donor->m_AngularDragX;
            m_AngularDragY = donor->m_AngularDragY;
            m_AngularDragZ = donor->m_AngularDragZ;
        }
        if (donor->m_SteeringTorqueX != m_SteeringTorqueX || donor->m_SteeringTorqueY != m_SteeringTorqueY
            || donor->m_SteeringTorqueZ != m_SteeringTorqueZ)
        {
            m_SteeringTorqueX = donor->m_SteeringTorqueX;
            m_SteeringTorqueY = donor->m_SteeringTorqueY;
            m_SteeringTorqueZ = donor->m_SteeringTorqueZ;
        }
        if (donor->m_NudgeForce != m_NudgeForce)
            m_NudgeForce = donor->m_NudgeForce;
        if (donor->m_StrafeForce != m_StrafeForce)
            m_StrafeForce = donor->m_StrafeForce;
        if (donor->m_MaxBankAngle != m_MaxBankAngle)
            m_MaxBankAngle = donor->m_MaxBankAngle;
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
// importing declaration is in common_archetype.h.
// ===========================================================================
template class COMMON_API std::list<CollisionGroupDesc>;
