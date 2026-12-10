// CSolar, the station, planet, gate and trade-lane ring object.
//
// Retail: Common.dll, class CSolar.

#pragma once

#include "Common/EqObj.h"

struct COMMON_API CSolar : public CEqObj
{
public:
    explicit CSolar(Class objectClass = CLASS_SOLAR);
    // Exported but has no caller in any module. CEqObj(other), then every CSolar field in
    // declaration order.
    CSolar(CSolar const& other);
    virtual ~CSolar();

    CSolar& operator=(CSolar const&) = delete;

    Archetype::CSolarArchetype const* Solararch() const;  // retail: solararch

    // The parameters of CSolar::ReadObj and CSolar::Init. Its one member past the CEqObj base
    // is the list of continual-animation names: ReadObj appends one StringAlloc'd name per
    // "anim" key and Init starts each. The Server builds it with the parms and destroys it
    // with them.
    struct CreateParms : public CEqObj::CreateParms
    {
        std::list<char const*> ContinualAnims;
    };

    // Public and not virtual, on CSolar's own CreateParms. It hides CEqObj::Init instead of
    // overriding it, and calls it directly.
    void Init(CreateParms const& parms);  // retail: init

    virtual void CachePhysicalProps() override;  // retail: cache_physical_props
    virtual float GetMass() const override;  // retail: get_mass
    // Same object-space-to-world rotation as CObject::GetAngularVelocity, only for a planetary
    // solar (moon, planet, sun).
    virtual Vector GetAngularVelocity() const override;  // retail: get_angular_velocity
    // Always the zero vector.
    virtual Vector GetVelocity() const override;  // retail: get_velocity
    virtual void FlushAnimations() override;  // retail: flush_animations

    // Delegates to CEqObj::Update, then drives the system-gate open/close state machine when
    // this solar is a gate (IsSystemGate()).
    virtual int Update(float dt, unsigned flags) override;  // retail: update
    // System gates repurpose Activate() as the open/close command (on selects
    // m_GateAnimDirection, dockIndex must be 0); lane rings (IsLaneRing()) reject it outright;
    // everything else falls back to CEqObj::Activate.
    virtual ObjActivateResult Activate(bool on, unsigned dockIndex) override;  // retail: activate
    // System-gate counterpart of Activate() above: reports m_GateAnimDirection as the single
    // activation bit; lane rings report false; everything else falls back to
    // CEqObj::GetActivateState.
    // retail: get_activate_state
    virtual bool GetActivateState(std::vector<bool>& outStates) override;

    // Static per-object-class INI loader: parses one
    // Solar-section's worth of keys (archetype/nickname/pos/rotate/spin/visit/parent/goto/
    // base/dock_with/loadout/atmosphere_range/anim/prev_ring/next_ring/
    // tradelane_space_name/destructible/space_costume/voice/comm_appr) into outParms and
    // resolves outArch from the "archetype" key, then validates+finalizes (nickname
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
    IDString const& GetNickname() const { return m_Nickname; }

private:
    // The object-instance nickname: CSolar::Init copies CreateParms::NicknameSrc here after
    // CEqObj::Init, and uses it to name the object in its "dockable but no destination"
    // warning. The constructor clears it.
    IDString m_Nickname;
    bool m_Destructible;             // IsDestructible()
    bool m_Dynamic;
    float m_AtmosphereRange;
    // IsPlanetary / IsSystemGate / IsWaypoint / IsLaneRing read CSimple::m_TypeBits, not a
    // CSolar field.
    IDString m_Loadout;              // GetLoadout() returns it by reference
    unsigned m_DestSystem;
    IDString m_DestGate;

    // System-gate open/close animation state machine (ConfigureSystemGate /
    // UpdateSystemGate). With m_GateAnimDirection set m_GateAnimState runs 4 -> 0 -> 1, with
    // it cleared 1 -> 2 -> 3 -> 4; the constructor defaults it to 4 ("closed").
    unsigned char m_GateAnimDirection; // set by Activate; selects UpdateSystemGate's branch
    // The gate open/close animation script (-1 = none).
    AnimScriptRef m_GateAnim;
    int m_GateAnimState;                // 0/1/2/3 mid-cycle, 4 = closed (constructor default)
    float m_GateAnimTimer;             // seconds accumulator for the current m_GateAnimState
    // The continual animations; InitContinualAnim inserts at the front, ~CSolar removes each
    // from AnimDB.
    std::list<AnimScriptRef> m_ContinualAnims;

    unsigned m_PrevRing;
    unsigned m_NextRing;
    // GetTradelaneSpaceName() returns this field; it is not m_ParentNickname.ID (CSolar::Init
    // loads them from separate CreateParms fields).
    unsigned m_TradelaneSpaceNameID;
    unsigned char m_VisitValue;
    IDString m_ParentNickname;

protected:
    // Builds a PhySys::CreateParms (mass from the archetype, damping mode selected by whether
    // angularVelocity is ~zero) and calls BuildIVPSphere for a ".sph" mesh or BuildIVPReal
    // otherwise, then adds angularVelocity via PhySys::AddToAngularVelocityOS when it's
    // non-zero. velocity is never used, as in the original.
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity) override;
    // Starts animName as the gate animation (PlayScript into m_GateAnim, the same sequence
    // CSolar::Init runs for the archetype's open animation); a no-op when animName is empty.
    void ConfigureSystemGate(char const* animName);  // retail: configure_system_gate
    // System-gate open/close animation state machine, driven each Update() tick while
    // IsSystemGate() is true. See the .cpp for the full m_GateAnimState / m_GateAnimDirection
    // transition table.
    void UpdateSystemGate(float dt);  // retail: update_system_gate
    // Special-cases A_CLASS_TRADE_LANE archetypes (jump gates/holes) into a CETradeLaneEquip;
    // everything else falls back to CEqObj::AllocEquip.
    // retail: alloc_equip
    virtual CEquip* AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype* arch,
                                bool missionFlag) override;

    // Inserts a fresh AnimScriptRef at the front of m_ContinualAnims, starts animName into it
    // (EvalPlayback + AnimDB::Add on success) or pops it again and logs the miss. Called once
    // per CreateParms anim name from CSolar::Init.
    void InitContinualAnim(char const* animName);  // retail: init_continual_anim
};
