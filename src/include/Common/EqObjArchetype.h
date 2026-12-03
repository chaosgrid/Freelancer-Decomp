// The archetypes of objects that carry equipment: CEqObjArchetype, CSolarArchetype and
// CShipArchetype with LegalHPTypes.
//
// Retail: Common.dll, classes Archetype::EqObj, Archetype::Solar and Archetype::Ship.

#pragma once

#include "Common/Archetype.h"
#include "Common/Watchable.h"

namespace Archetype
{
    // sizeof 0x94. fuse stays swallowed (init does not read). docking_sphere is parsed into
    // m_DockingSpheres (see that struct). CollisionGroup parsed.
    struct COMMON_API CEqObjArchetype : public CRootArchetype  // retail: EqObj
    {
    public:
        explicit CEqObjArchetype(ICliObj* companion = nullptr);
        // 0x06291460 (??0EqObj@Archetype@@QAE@ABU01@@Z): user-declared in retail --
        // default-constructs the base and the containers, then runs operator=.
        CEqObjArchetype(CEqObjArchetype const& other);
        virtual ~CEqObjArchetype();

        // ??4EqObj@Archetype@@QAEABU01@ABU01@@Z, backing Ship/Solar "inherit=" (LoadShips
        // 0x062f2d43 / LoadSolar 0x062f383d). Root::operator= for the base, deep-clones the
        // CollisionGroups chain node by node and assigns m_DockingSpheres. Retail never touches
        // m_ShieldIDNext/m_ShieldLinks/m_Fuses/m_Nomad/m_DockingCamera (+0x60/+0x64/+0x74/+0x80/+0x81),
        // and does not free a non-empty destination chain (both callers assign into fresh
        // objects). Returns EqObj const&, as retail's mangled name does.
        CEqObjArchetype const& operator=(CEqObjArchetype const& other);

        virtual bool Read(INIReader& reader);  // retail: read
        // 0x91c60: a single `JMP Archetype::Root::redefine`.
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        // retail: get_group_by_id
        CollisionGroup const* GetGroupByID(unsigned short groupID) const;
        // retail: get_group_by_name
        CollisionGroup const* GetGroupByName(CacheString const& name) const;
        bool TraverseGroups(CollisionGroup const*& cursor) const;  // retail: traverse_groups
        bool DockTerminalValid(int index) const;  // retail: dock_terminal_valid
        // 0x06291f00. Archetype-level (not per-instance) group list: clears
        // OutDescs then appends one CollisionGroupDesc per CollisionGroup in the +0x5C
        // chain, each with Health forced to 1.0f -- the archetype has no damage state, so
        // "undamaged" just means every group at full health. See CEqObj::get_collision_
        // group_description (EqObj.h) for the per-instance, real-health version.
        // retail: get_undamaged_collision_group_list
        bool GetUndamagedCollisionGroupList(std::list<CollisionGroupDesc>& outDescs) const;

        CollisionGroup* m_CollisionGroups;              // +0x5C linked CollisionGroup*
        unsigned short m_ShieldIDNext;              // +0x60 ShieldIdMaker, ctor 0xfff0
        // +0x64 the shield links, a VC6 std::vector<ShieldLink> in retail (allocator byte +0x64,
        // first/last/end +0x68/+0x6c/+0x70; the ctors 062f1350 / 062f1460 store the allocator
        // byte and zero the three pointers, the dtor frees the elements). Same treatment as
        // m_DockingSpheres below: the vector object stands in place, its first word where
        // retail's allocator word is.
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL == 0
        unsigned char ShieldLinksPad[4];            // +0x62 (iterator debug level 0 only)
#endif
        std::vector<ShieldLink> m_ShieldLinks;      // +0x64 (+0x68 at iterator debug level 0)
        // +0x74 fuse list. Retail is a VC6 std::list<GroupFuse> (allocator byte +0x74, head
        // +0x78 holding a 0x14-byte sentinel, size +0x7c; the ctors store the byte, allocate the
        // sentinel and zero the size, the dtor erases through +0x74), filled by EqObj::read's
        // "fuse" case. The port keeps a heap std::vector<GroupFuse>* in the allocator slot,
        // which the client and the server iterate as a vector; the two words after it are the
        // rest of retail's list and are not used.
        // Consumers: freelancer.exe FUN_00533e10 (EquippedObjScanFuseIgnitions,
        // ClientEquipFX.cpp) compares HitPts against these thresholds and ignites the named
        // fuse; Server.dll's EqObj sweep (ServerEquip.cpp) does the same against
        // ServerFuseDB (FUN_06cfd4b0, ServerFuse.cpp).
        std::vector<GroupFuse>* m_Fuses;           // +0x74 heap
        unsigned m_FusesHeadSlot;                  // +0x78 retail: the list's head node*
        unsigned m_FusesSize;                      // +0x7c retail: the list's size
        bool m_Nomad;                              // +0x80
        bool m_DockingCamera;                      // +0x81 default true
        struct DockingSphere
        {
            // Retail layout (0x10-byte element pushed by FUN_062fc710 from the stack record
            // EqObj::read builds at .text:062f1898..062f1938): float Radius (+0x00) = value(2);
            // char* HardpointName (+0x04) = value(1), StringAlloc'd then _strlwr'd (e.g.
            // "dockmount01"); char* animName (+0x08) = optional value(3), StringAlloc'd (the
            // dock animation script, e.g. "Sc_open dock4"; cleared when absent); unsigned
            // Type (+0x0C) = value(0) looked up in the PTR_s_berth_063eca00 8-entry table
            // (berth=1, moor_small=3, moor_medium=4, moor_large=5, ring=6, pad=6, jump=7,
            // airlock=8; no match -> 0).
            // Readers: +0x04 -- CEqObj::launch_pos (HardpointPosition, .text:062aa9d5) and
            // Server pub::SpaceObj::GetDockingTarget (.text:06cf9978); +0x08 --
            // CEqObj::init_docking_points (PlayScript, .text:062aaeb4); +0x0C -- Server.
            float radius;
            std::string hardpointName;
            std::string animName;
            unsigned type;
        };
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL == 0
        // Release: a modern std::vector is three pointers (0xC), so this dword stands where
        // retail's VC6 allocator word is (+0x84) and the vector's first/last/end land on
        // retail's +0x88/+0x8c/+0x90. With iterator debugging the vector carries its own
        // proxy pointer in that dword and is 0x10 itself. Either way EqObj ends at 0x94 and
        // the Solar / Ship offsets below hold in every configuration.
        unsigned char DockingSpheresPad[4];         // +0x84 (Release only)
#endif
        std::vector<DockingSphere> m_DockingSpheres; // +0x84 (Debug) / +0x88 (Release)
    };

    static_assert(sizeof(CEqObjArchetype) == 0x94, "EqObj sizeof 0x94");
    static_assert(offsetof(CEqObjArchetype, m_CollisionGroups) == 0x5C, "EqObj+0x5C CollisionGroup*");
    static_assert(offsetof(CEqObjArchetype, m_ShieldIDNext) == 0x60, "EqObj+0x60 ShieldIDMaker");
    static_assert(offsetof(CEqObjArchetype, m_ShieldLinks) == 0x64 + 4 * (_ITERATOR_DEBUG_LEVEL == 0),
                  "EqObj+0x64 shield_link (the vector's first/last/end at +0x68)");
    static_assert(offsetof(CEqObjArchetype, m_Fuses) == 0x74, "EqObj+0x74 fuse list");
    static_assert(offsetof(CEqObjArchetype, m_Nomad) == 0x80, "EqObj+0x80 nomad");
    static_assert(offsetof(CEqObjArchetype, m_DockingCamera) == 0x81, "EqObj+0x81 docking_camera");

    // Thin: extra fields from Solar ctor 0x93380 / read 0x93470. sizeof 0xAC.
    struct COMMON_API CSolarArchetype : public CEqObjArchetype  // retail: Solar
    {
    public:
        explicit CSolarArchetype(ICliObj* companion = nullptr);
        virtual ~CSolarArchetype();

        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type


        bool m_Destructible;       // +0x94
        float m_SolarRadius;        // +0x98 default 500
        int m_Toughness;            // +0x9C
        CacheString m_OpenAnim;     // +0xA0
        CacheString m_JumpOutHP;    // +0xA4
        IDString m_Loadout;        // +0xA8
    };

    static_assert(sizeof(CSolarArchetype) == 0xAC, "Solar sizeof 0xAC");
    static_assert(offsetof(CSolarArchetype, m_Destructible) == 0x94, "Solar+0x94 destructible");
    static_assert(offsetof(CSolarArchetype, m_SolarRadius) == 0x98, "Solar+0x98 solar_radius");
    static_assert(offsetof(CSolarArchetype, m_Loadout) == 0xA8, "Solar+0xA8 loadout");

    // One element of retail's Ship+0x130 vector -- 0x14 bytes: the HpAttachmentType at +0x00 and a
    // VC6 std::vector<CacheString> at +0x04 (Common.dll .text:062f29b8 strides by 0x14, .text:062f29c4
    // returns element+0x04). The port keeps the same two members with a modern vector.
    struct LegalHPTypes
    {
        LegalHPTypes() : type(HP_TYPE_NONE) {}

        HPAttachmentType type;              // +0x00
        std::vector<CacheString> hardpoints; // +0x04 (retail: 0x10-byte VC6 vector)
    };

    // EqObj + CommReferrable (at +0x94) + named scalars. Retail exports both tables:
    // ??_7Ship@Archetype@@6BEqObj@1@@ and ??_7Ship@Archetype@@6BCommReferrable@@@ (.rdata:06399828,
    // HasVoiceInfo/GetMsgIdPrefix/read_comm_ini_data). Ship::read reaches msg_id_prefix through the
    // CommReferrable subobject's slot 2 (.text:062f2531), and Server.dll
    // pub::TranslateShipToMsgIdPrefix calls its slot 1 at +0x94 (.text:06d5e0e8).
    // retail: Ship
    struct COMMON_API CShipArchetype : public CEqObjArchetype, public CCommReferrable
    {
    public:
        explicit CShipArchetype(ICliObj* companion = nullptr);
        virtual ~CShipArchetype();

        // .rdata:063a08ac, ?MAX_EXHAUST_NOZZLES@Ship@Archetype@@2HB = 9.
        static int const MAX_EXHAUST_NOZZLES;

        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type


        // 0x929a0 ?get_legal_hps@Ship@Archetype@@QBEPBV?$vector@UCacheString@@V?$allocator@UCacheString@@@std@@@std@@W4HpAttachmentType@@@Z
        // (.text:062f29a0): linear scan of the hp_type table for Type, null when the hull declares
        // no hardpoint of that class. Server.dll imports it (IAT .rdata:06d64954) for the
        // "equipment exceeds ship specs" cheat check and for .text:06d5fa41.
        // retail: get_legal_hps
        std::vector<CacheString> const* GetLegalHps(HPAttachmentType type) const;

        CacheString m_BayDoorAnim;                // +0xDC
        CacheString m_HPBaySurface;               // +0xE0
        CacheString m_HPBayExternal;              // +0xE4
        CacheString m_HPTractorSource;            // +0xE8
        int m_IDsInfo1;                           // +0xEC
        int m_IDsInfo2;                           // +0xF0
        int m_IDsInfo3;                           // +0xF4
        int m_ShipClass;                          // +0xF8
        int m_NumExhaustNozzles;                  // +0xFC
        float m_HoldSize;                         // +0x100
        float m_LinearDrag;                       // +0x104
        float m_AngularDragX;                     // +0x108
        float m_AngularDragY;                     // +0x10C
        float m_AngularDragZ;                     // +0x110
        float m_SteeringTorqueX;                  // +0x114
        float m_SteeringTorqueY;                  // +0x118
        float m_SteeringTorqueZ;                  // +0x11C
        float m_NudgeForce;                       // +0x120
        float m_StrafeForce;                      // +0x124
        float m_StrafePowerUsage;                 // +0x128
        float m_MaxBankAngle;                     // +0x12C radians

        // Retail +0x130: a VC6 std::vector of 0x14-byte LegalHPTypes records, filled by the
        // "hp_type" INI directive (.text:062f2549). No retail ABI: a modern std::vector, whose size
        // differs from VC6's 0x10 and between Debug and Release, so the two members after it
        // are not at retail's +0x140/+0x144 and neither they nor sizeof(Ship) are asserted.
        // Every access is by name.
        std::vector<LegalHPTypes> m_LegalHps;     // retail +0x130
        int m_NanobotLimit;                       // retail +0x140
        int m_ShieldBatteryLimit;                 // retail +0x144
    };

    static_assert(offsetof(CShipArchetype, m_BayDoorAnim) == 0xDC, "Ship+0xDC bay_door_anim");
    static_assert(offsetof(CShipArchetype, m_HoldSize) == 0x100, "Ship+0x100 hold_size");
    static_assert(offsetof(CShipArchetype, m_MaxBankAngle) == 0x12C, "Ship+0x12C max_bank_angle");
}
