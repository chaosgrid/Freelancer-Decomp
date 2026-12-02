// CSolar, the station, planet, gate and trade-lane ring object.
//
// Retail: Common.dll, class CSolar.

#pragma once

struct COMMON_API CSolar : public CEqObj
{
public:
    explicit CSolar(Class objectClass = CLASS_SOLAR);
    // 0x0629a860. Exported (dllexport class) but has no caller in any module. CEqObj(Other),
    // then every CSolar field in declaration order.
    CSolar(CSolar const& other);
    virtual ~CSolar();

    CSolar& operator=(CSolar const&) = delete;

    // 0x06262d50 (ICF fold, `MOV EAX,[this+0x88]; RET`).
    Archetype::CSolarArchetype const* Solararch() const;  // retail: solararch

    // Retail's parameter type for CSolar::ReadObj and CSolar::init
    // (?init@CSolar@@QAEXABUCreateParms@1@@Z). Its one member past the CEqObj base is a
    // std::list<char const*> of continual-animation names at +0xe4 (VC6: allocator +0xe4,
    // head +0xe8, size +0xec). ReadObj appends one StringAlloc'd name per "anim" key
    // (.text:062b83a7 StringAlloc, 062b83ac..062b83e8 push_back through the head at +0xe8,
    // ++size at +0xec); CSolar::init walks it (.text:062b771a..062b7739). Server builds it
    // with the parms (FUN_06d1ad30 / FUN_06cfc340: a self-linked head) and destroys it in
    // ~CreateParms FUN_06d0a120 -- the destructor both LoadObject and CreateSolar run,
    // and the one their unwind funclets (Unwind@06d613f4, Unwind@06d614a9) jump to.
    struct CreateParms : public CEqObj::CreateParms
    {
        std::list<char const*> continualAnims; // retail +0xe4 anim-name list
    };

    // 0x062b7560, ?init@CSolar@@QAEXABUCreateParms@1@@Z: public and not virtual, on CSolar's
    // own CreateParms. It hides CEqObj::init rather than overriding
    // it -- CSolar's vtable keeps CEqObj::init in that slot (.rdata:0639d464) -- and calls it
    // directly (.text:062b756b `CALL CEqObj::init`).
    void Init(CreateParms const& parms);  // retail: init

    virtual void CachePhysicalProps() override;  // retail: cache_physical_props
    virtual float GetMass() const override;  // 0x0629ad00; retail: get_mass
    // 0x0629ac70 (Ghidra's decompile is corrupt; ported from the listing). Same
    // object-space-to-world rotation as CObject::get_angular_velocity, gated on m_TypeBits & 7.
    virtual Vector GetAngularVelocity() const override;  // retail: get_angular_velocity
    // .text:063623d0 (ICF-folded with CAsteroid::get_velocity): always the zero vector.
    virtual Vector GetVelocity() const override;  // retail: get_velocity
    virtual void FlushAnimations() override;  // 0x062b7fa0; retail: flush_animations

    // 0x062b7a70. Delegates to CEqObj::update, then drives the
    // system-gate open/close state machine when this solar is a gate (is_system_gate()).
    virtual int Update(float dt, unsigned flags) override;  // retail: update
    // 0x062b7cc0. System gates repurpose activate() as the
    // open/close command (bOn selects m_GateAnimDirection, DockIndex must be 0); lane rings
    // (is_lane_ring()) reject it outright; everything else falls back to CEqObj::activate.
    virtual ObjActivateResult Activate(bool on, unsigned dockIndex) override;  // retail: activate
    // 0x062b7d50. System-gate counterpart of activate() above:
    // reports m_GateAnimDirection as the single activation bit; lane rings report false;
    // everything else falls back to CEqObj::get_activate_state.
    // retail: get_activate_state
    virtual bool GetActivateState(std::vector<bool>& outStates) override;

    // 0x062b7ff0. Static per-object-class INI loader: parses one
    // Solar-section's worth of keys (archetype/nickname/pos/rotate/spin/visit/parent/goto/
    // base/dock_with/loadout/atmosphere_range/anim/prev_ring/next_ring/
    // tradelane_space_name/destructible/space_costume/voice/comm_appr) into OutParms and
    // resolves OutArch from the "archetype" key, then validates+finalizes (nickname
    // required, reputation verified, loadout equipment copied in, destructible defaulted
    // from the archetype when not explicitly overridden).
    static bool __cdecl ReadObj(INIReader& reader, Archetype::CSolarArchetype*& outArch, CreateParms& outParms);

    float GetAtmosphereImmersion(Vector const& pos) const;  // retail: get_atmosphere_immersion

    bool IsPlanetary() const;  // retail: is_planetary
    bool IsSystemGate() const;  // retail: is_system_gate
    bool IsWaypoint() const;  // retail: is_waypoint
    bool IsLaneRing() const;  // retail: is_lane_ring
    bool IsDestructible() const;  // retail: is_destructible
    bool IsDynamic() const;  // retail: is_dynamic

    float GetAtmosphereRange() const;  // retail: get_atmosphere_range
    IDString const& GetLoadout() const;  // retail: get_loadout
    unsigned GetPrevTradeRing() const;  // retail: get_prev_trade_ring
    unsigned GetNextTradeRing() const;  // retail: get_next_trade_ring
    IDString const& GetParentNickname() const;
    unsigned GetDestSystem() const;  // retail: get_dest_system
    IDString const& GetDestGate() const;  // retail: get_dest_gate
    unsigned char GetVisitValue() const;
    void SetVisitValue(unsigned char newValue);
    unsigned int GetTradelaneSpaceName() const;  // retail: get_tradelane_space_name

    // The object-instance nickname: CSolar::init copies CreateParms::NicknameSrc (+0xb8) here
    // after CEqObj::init, and uses it to name the object in its "dockable but no destination"
    // warning. The ctor clears it.
    IDString m_Nickname;             // +0x1a4
    bool m_Destructible;             // +0x1a8  is_destructible() (0x0629a840)
    bool m_Dynamic;                  // +0x1a9
                                    // +0x1aa .. +0x1ab: alignment
    float m_AtmosphereRange;          // +0x1ac
    // is_planetary/is_system_gate/is_waypoint/is_lane_ring (0x0629a7f0-0x0629a830) read
    // CSimple::m_TypeBits (+0xe0), not a CSolar field.
    IDString m_Loadout;              // +0x1b0  (retail get_loadout() returns this+0x1b0 directly)
    unsigned m_DestSystem;            // +0x1b4
    IDString m_DestGate;             // +0x1b8

    // System-gate open/close animation state machine (configure_system_gate/update_system_gate,
    // 0x062b7a00/0x062b7ab0). m_GateAnimState cycles 0->2->3->4 as the gate opens then
    // closes again; the constructor defaults it to 4 ("closed").
    unsigned char m_GateAnimDirection; // +0x1bc  update_system_gate's this[0x1bc]==0 branch selector
                                     // +0x1bd .. +0x1bf: alignment
    // +0x1c0: the gate open/close animation script (-1 = none), a member with a destructor --
    // Unwind@063947d8 of the ctor frames jumps to FUN_0629abd0 with this+0x1c0.
    AnimScriptRef m_GateAnim;         // +0x1c0
    int m_GateAnimState;                // +0x1c4  0/1/2/3 mid-cycle, 4 = closed (ctor default)
    float m_GateAnimTimer;             // +0x1c8  seconds accumulator for the current m_GateAnimState
    // +0x1cc: std::list<AnimScriptRef> of continual animations (VC6: allocator byte +0x1cc,
    // head +0x1d0, size +0x1d4). The ctor's byte store at +0x1cc is that allocator copy, not a
    // class id; Unwind@063947e6 destroys the list (FUN_062b8e30), ~CSolar erases node by node
    // (FUN_062b94c0), init_continual_anim inserts at begin() (FUN_0627f280).
    std::list<AnimScriptRef> m_ContinualAnims; // +0x1cc .. +0x1d7

    unsigned m_PrevRing;              // +0x1d8
    unsigned m_NextRing;              // +0x1dc
    // get_tradelane_space_name() (0x062b8a70) returns this field; it is not m_ParentNickname.Id
    // (CSolar::init loads them from CreateParms +0xd8 and +0xc0).
    unsigned m_TradelaneSpaceNameID;  // +0x1e0
    unsigned char m_VisitValue;       // +0x1e4
                                    // +0x1e5 .. +0x1e7: alignment
    IDString m_ParentNickname;       // +0x1e8  GetParentNickname() (0x062b4f00)

protected:
    // 0x062b7780. Builds a PhySys::CreateParms (mass from the
    // archetype, damping mode selected by whether AngularVelocity is ~zero) and calls
    // BuildIVP_Sphere for a ".sph" mesh or BuildIVP_Real otherwise, then adds
    // AngularVelocity via PhySys::AddToAngularVelocityOS when it's non-zero. Retail never
    // uses Velocity.
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity) override;
    // Listing 0x57a00. Starts AnimName as the gate animation (PlayScript into m_GateAnim, the
    // same sequence CSolar::init inlines for the archetype's open_anim); a no-op when
    // AnimName is empty.
    void ConfigureSystemGate(char const* animName);  // retail: configure_system_gate
    // 0x062b7ab0. System-gate open/close animation state machine,
    // driven each update() tick while is_system_gate() is true. See the .cpp for the full
    // m_GateAnimState/m_GateAnimDirection transition table.
    void UpdateSystemGate(float dt);  // retail: update_system_gate
    // 0x062b7f00. Special-cases A_CLASS_TRADE_LANE archetypes (jump
    // gates/holes) into a CETradeLaneEquip; everything else falls back to CEqObj::alloc_equip.
    // retail: alloc_equip
    virtual CEquip* AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype* arch,
                                bool missionFlag) override;

    // Listing 0x57d90. Inserts a fresh AnimScriptRef at the front of ContinualAnims, starts
    // AnimName into it (EvalPlayback + AnimDB::Add on success) or pops it again and logs the
    // miss. Called once per CreateParms anim name from CSolar::init.
    void InitContinualAnim(char const* animName);  // retail: init_continual_anim
};

static_assert(offsetof(CSolar, m_Nickname) == 0x1a4, "CSolar+0x1a4 Nickname");
static_assert(offsetof(CSolar, m_Destructible) == 0x1a8, "CSolar+0x1a8 bDestructible");
static_assert(offsetof(CSolar, m_Dynamic) == 0x1a9, "CSolar+0x1a9 bDynamic");
static_assert(offsetof(CSolar, m_AtmosphereRange) == 0x1ac, "CSolar+0x1ac AtmosphereRange");
static_assert(offsetof(CSolar, m_Loadout) == 0x1b0, "CSolar+0x1b0 Loadout");
static_assert(offsetof(CSolar, m_DestSystem) == 0x1b4, "CSolar+0x1b4 DestSystem");
static_assert(offsetof(CSolar, m_DestGate) == 0x1b8, "CSolar+0x1b8 DestGate");
static_assert(offsetof(CSolar, m_GateAnim) == 0x1c0, "CSolar+0x1c0 GateAnim");
static_assert(offsetof(CSolar, m_GateAnimState) == 0x1c4, "CSolar+0x1c4 GateAnimState");
static_assert(offsetof(CSolar, m_GateAnimTimer) == 0x1c8, "CSolar+0x1c8 GateAnimTimer");
static_assert(offsetof(CSolar, m_ContinualAnims) == 0x1cc, "CSolar+0x1cc ContinualAnims list");
static_assert(offsetof(CSolar, m_PrevRing) == 0x1d8, "CSolar+0x1d8 PrevRing");
static_assert(offsetof(CSolar, m_NextRing) == 0x1dc, "CSolar+0x1dc NextRing");
static_assert(offsetof(CSolar, m_TradelaneSpaceNameID) == 0x1e0, "CSolar+0x1e0 TradelaneSpaceNameId");
static_assert(offsetof(CSolar, m_VisitValue) == 0x1e4, "CSolar+0x1e4 VisitValue");
static_assert(offsetof(CSolar, m_ParentNickname) == 0x1e8, "CSolar+0x1e8 ParentNickname");
static_assert(sizeof(CSolar) == 0x1ec, "CSolar sizeof 0x1ec (CObject::Alloc takes it from Heap 063fc3c0)");
