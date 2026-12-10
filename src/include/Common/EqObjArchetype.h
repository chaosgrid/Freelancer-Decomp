// The archetypes of objects that carry equipment: CEqObjArchetype, CSolarArchetype and
// CShipArchetype with LegalHPTypes.
//
// Retail: Common.dll, classes Archetype::EqObj, Archetype::Solar and Archetype::Ship.

#pragma once

#include "Common/Archetype.h"
#include "Common/Watchable.h"

namespace Archetype
{
    // Archetype of an object that carries equipment: the root archetype plus the collision
    // groups, shield links, fuses and docking spheres.
    struct COMMON_API CEqObjArchetype : public CRootArchetype  // retail: EqObj
    {
    public:
        explicit CEqObjArchetype(ICliObj* companion = nullptr);
        // Default-constructs the base and the containers, then runs operator=.
        CEqObjArchetype(CEqObjArchetype const& other);
        virtual ~CEqObjArchetype();

        // Backs the Ship/Solar "inherit=" copy (LoadShips / LoadSolar). CRootArchetype::operator=
        // for the base, then deep-clones the CollisionGroups chain node by node and assigns
        // DockingSpheres. ShieldIDNext, ShieldLinks, Fuses, Nomad and DockingCamera are not
        // copied, and a non-empty destination chain is not freed (both callers assign into
        // fresh objects). Returns CEqObjArchetype const&, as the original does.
        CEqObjArchetype const& operator=(CEqObjArchetype const& other);

        virtual bool Read(INIReader& reader);  // retail: read
        // Only calls CRootArchetype::Redefine.
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        // retail: get_group_by_id
        CollisionGroup const* GetGroupByID(unsigned short groupID) const;
        // retail: get_group_by_name
        CollisionGroup const* GetGroupByName(CacheString const& name) const;
        bool TraverseGroups(CollisionGroup const*& cursor) const;  // retail: traverse_groups
        bool DockTerminalValid(int index) const;  // retail: dock_terminal_valid
        // Archetype-level (not per-instance) group list: clears
        // outDescs then appends one CollisionGroupDesc per CollisionGroup in the
        // CollisionGroups chain, each with Health forced to 1.0f -- the archetype has no damage
        // state, so "undamaged" just means every group at full health. See
        // CEqObj::GetCollisionGroupDescription (EqObj.h) for the per-instance, real-health version.
        // retail: get_undamaged_collision_group_list
        bool GetUndamagedCollisionGroupList(std::list<CollisionGroupDesc>& outDescs) const;

        CollisionGroup* CollisionGroups;              // linked list
        unsigned short ShieldIDNext;              // ShieldIDMaker, starts at 0xfff0
        std::vector<ShieldLink> ShieldLinks;
        // The fuse list, filled by Read's "fuse" case. The original keeps a list here; the port
        // keeps a heap vector, which the client and the server iterate. The two words after it
        // stand for the rest of the original's list and are not used.
        // The client's EquippedObjScanFuseIgnitions (ClientEquipFX.cpp) compares hit points
        // against these thresholds and ignites the named fuse; the server's equipment sweep
        // (ServerEquip.cpp) does the same against the ServerFuseDB (ServerFuse.cpp).
        std::vector<GroupFuse>* Fuses;
        unsigned FusesHeadSlot;                  // the original list's head node; not used
        unsigned FusesSize;                      // the original list's size; not used
        bool Nomad;
        bool DockingCamera;                      // default true
        struct DockingSphere
        {
            // One "docking_sphere" entry. Type is value 0 looked up in the berth table
            // (berth=1, moor_small=3, moor_medium=4, moor_large=5, ring=6, pad=6, jump=7,
            // airlock=8; no match gives 0); HardpointName is value 1, lower-cased (e.g.
            // "dockmount01"); Radius is value 2; AnimName is the optional value 3, the dock
            // animation script (e.g. "Sc_open dock4"), empty when absent.
            // Readers: HardpointName -- CEqObj::LaunchPos and Server
            // pub::SpaceObj::GetDockingTarget; AnimName -- CEqObj::InitDockingPoints; Type --
            // Server.
            float Radius;
            std::string HardpointName;
            std::string AnimName;
            unsigned Type;
        };
        std::vector<DockingSphere> DockingSpheres;
    };

    // Archetype of a solar: the equipment-carrying archetype plus the solar fields of the INI
    // entry.
    struct COMMON_API CSolarArchetype : public CEqObjArchetype  // retail: Solar
    {
    public:
        explicit CSolarArchetype(ICliObj* companion = nullptr);
        virtual ~CSolarArchetype();

        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type


        bool Destructible;
        float SolarRadius;        // default 500
        int Toughness;
        CacheString OpenAnim;
        CacheString JumpOutHP;
        IDString Loadout;
    };

    // One "hp_type" entry of a ship archetype: a hardpoint type and the ship's hardpoints of
    // that type.
    struct LegalHPTypes
    {
        LegalHPTypes() : Type(HP_TYPE_NONE) {}

        HPAttachmentType Type;
        std::vector<CacheString> Hardpoints;
    };

    // Archetype of a ship: the equipment-carrying archetype, the CCommReferrable voice data and
    // the ship's handling values. Read hands the msg_id_prefix key to
    // CCommReferrable::ReadCommINIData, and Server.dll's pub::TranslateShipToMsgIDPrefix calls
    // GetMsgIDPrefix on the CCommReferrable base.
    // retail: Ship
    struct COMMON_API CShipArchetype : public CEqObjArchetype, public CCommReferrable
    {
    public:
        explicit CShipArchetype(ICliObj* companion = nullptr);
        virtual ~CShipArchetype();

        // 9.
        static int const MAX_EXHAUST_NOZZLES;

        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type


        // Linear scan of the hp_type table for type; null when the hull declares no hardpoint of
        // that class. Server.dll uses it for the "equipment exceeds ship specs" cheat check.
        // retail: get_legal_hps
        std::vector<CacheString> const* GetLegalHps(HPAttachmentType type) const;

        CacheString BayDoorAnim;
        CacheString HPBaySurface;
        CacheString HPBayExternal;
        CacheString HPTractorSource;
        int IDsInfo1;
        int IDsInfo2;
        int IDsInfo3;
        int ShipClass;
        int NumExhaustNozzles;
        float HoldSize;
        float LinearDrag;
        float AngularDragX;
        float AngularDragY;
        float AngularDragZ;
        float SteeringTorqueX;
        float SteeringTorqueY;
        float SteeringTorqueZ;
        float NudgeForce;
        float StrafeForce;
        float StrafePowerUsage;
        float MaxBankAngle;                     // radians

        // One LegalHPTypes record per "hp_type" INI entry.
        std::vector<LegalHPTypes> LegalHps;
        int NanobotLimit;
        int ShieldBatteryLimit;
    };
}
