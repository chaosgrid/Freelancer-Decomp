// The dealer's item-stat and tip text builder: one branch per archetype kind, each appending its
// lines to the output list. Declared in DealerEquipStats.h, which names the branch table.
//
// Retail: freelancer.exe, FUN_00484090.

#include "DealerEquipStats.h"

#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "Interface/Controls/TextScratch.h"

#include "Common/Archetype.h"
#include "Common/Constants.h"
#include "Common/EquipmentArchetype.h"
#include "Common/Explosion.h"
#include "Resources/StringIDs.h"

#include <cstdio>
#include <cstring>

// Helpers local to this file.
namespace
{
    // The line and unit-suffix scratch are retail's shared DAT_0066fc60 / DAT_0066dc60
    // (TextScratch.h). FUN_00484090 itself only ever writes 0xff chars into them.
    wchar_t* const g_DealerStatLine = g_NNTextScratchB; // DAT_0066fc60
    wchar_t* const g_DealerStatUnit = g_NNTextScratchA; // DAT_0066dc60

    // .rdata:DAT_005d1d00 / DAT_005d1cfc — thruster speed estimate.
    const float THRUSTER_SPEED_BIAS = 48000.0f;
    const float THRUSTER_SPEED_SCALE = 0.0016666667f; // 1/600

    int FtolTrunc(float value)
    {
        // MSVCRT _ftol: convert toward zero.
        return (int)value;
    }

    void ClearLine()
    {
        g_DealerStatLine[0] = L'\0';
    }

    void FlushLine(RenderDisplayList& outRdl)
    {
        const size_t len = wcslen(g_DealerStatLine);
        AppendTextMaybeXMLRdl(g_DealerStatLine, (unsigned int)len, outRdl, false);
        ClearLine();
    }

    void EmitLabel(unsigned ids, bool emitLabels)
    {
        if (!emitLabels)
            return;
        GetIDsStringWWithRawFallback(ids, g_DealerStatLine, 0xff);
    }

    void EmitNewlineOnly(wchar_t* dest)
    {
        wcscpy(dest, L"\n");
    }

    void EmitIntNewline(wchar_t* dest, int value)
    {
        _snwprintf(dest, 255, L"%d\n", value);
        dest[255] = L'\0';
    }

    void EmitFloat2Newline(wchar_t* dest, float value)
    {
        _snwprintf(dest, 255, L"%0.2f\n", (double)value);
        dest[255] = L'\0';
    }

    void EmitIntNoNewline(wchar_t* dest, int value)
    {
        _snwprintf(dest, 255, L"%d", value);
        dest[255] = L'\0';
    }

    void EmitPercentNewline(wchar_t* dest, int value)
    {
        _snwprintf(dest, 255, L"%d%%\n", value);
        dest[255] = L'\0';
    }

    void AppendUnitSuffix(wchar_t* dest, unsigned unitIDs)
    {
        GetIDsStringWWithRawFallback(unitIDs, g_DealerStatUnit, 0xff);
        wcscat(dest, g_DealerStatUnit);
        wcscat(dest, L"\n");
    }

    // HpAttachmentType band → class IDS; returns 0 if outside the five special bands.
    unsigned ClassIDsForHPType(HPAttachmentType hp)
    {
        const int value = (int)hp;
        if (value >= 0x0f && value <= 0x18)
            return 0x395;
        if (value >= 0x19 && value <= 0x22)
            return 0x396;
        if (value >= 0x25 && value <= 0x2e)
            return 0x397;
        if (value >= 0x2f && value <= 0x38)
            return 0x398;
        if (value >= 0x39 && value <= 0x42)
            return 0x399;
        return 0;
    }

    // Tech level 1..10 inside a special band; 0 if unknown (matches jumptable case 10).
    int TechLevelForHPType(HPAttachmentType hp)
    {
        const int value = (int)hp;
        int bandStart = 0;
        if (value >= 0x0f && value <= 0x18)
            bandStart = 0x0f;
        else if (value >= 0x19 && value <= 0x22)
            bandStart = 0x19;
        else if (value >= 0x25 && value <= 0x2e)
            bandStart = 0x25;
        else if (value >= 0x2f && value <= 0x38)
            bandStart = 0x2f;
        else if (value >= 0x39 && value <= 0x42)
            bandStart = 0x39;
        else
            return 0;
        return (value - bandStart) + 1;
    }

    void EmitClassAndLevel(RenderDisplayList& outRdl, HPAttachmentType hp, bool emitLabels,
                           bool emitValues)
    {
        const unsigned classIDs = ClassIDsForHPType(hp);
        if (classIDs == 0)
            return;

        EmitLabel(classIDs, emitLabels);

        wchar_t valueBuf[256];
        if (!emitValues)
            EmitNewlineOnly(valueBuf);
        else
            EmitIntNewline(valueBuf, TechLevelForHPType(hp));

        wcscat(g_DealerStatLine, valueBuf);
        FlushLine(outRdl);
    }

    void EmitIntStat(RenderDisplayList& outRdl, unsigned labelIDs, float value, bool emitLabels,
                     bool emitValues)
    {
        EmitLabel(labelIDs, emitLabels);
        wchar_t valueBuf[256];
        if (!emitValues)
            EmitNewlineOnly(valueBuf);
        else
            EmitIntNewline(valueBuf, FtolTrunc(value));
        wcscat(g_DealerStatLine, valueBuf);
        FlushLine(outRdl);
    }

    void EmitIntStatWithUnit(RenderDisplayList& outRdl, unsigned labelIDs, float value,
                             unsigned unitIDs, bool emitLabels, bool emitValues)
    {
        EmitLabel(labelIDs, emitLabels);
        wchar_t valueBuf[256];
        if (!emitValues)
        {
            EmitNewlineOnly(valueBuf);
        }
        else
        {
            EmitIntNoNewline(valueBuf, FtolTrunc(value));
            AppendUnitSuffix(valueBuf, unitIDs);
        }
        wcscat(g_DealerStatLine, valueBuf);
        FlushLine(outRdl);
    }

    void EmitFloatStat(RenderDisplayList& outRdl, unsigned labelIDs, float value, bool emitLabels,
                       bool emitValues)
    {
        EmitLabel(labelIDs, emitLabels);
        wchar_t valueBuf[256];
        if (!emitValues)
            EmitNewlineOnly(valueBuf);
        else
            EmitFloat2Newline(valueBuf, value);
        wcscat(g_DealerStatLine, valueBuf);
        FlushLine(outRdl);
    }

    void EmitPercentStat(RenderDisplayList& outRdl, unsigned labelIDs, int value, bool emitLabels,
                         bool emitValues)
    {
        EmitLabel(labelIDs, emitLabels);
        wchar_t valueBuf[256];
        if (!emitValues)
            EmitNewlineOnly(valueBuf);
        else
            EmitPercentNewline(valueBuf, value);
        wcscat(g_DealerStatLine, valueBuf);
        FlushLine(outRdl);
    }

    void LoadExplosionDamage(const IDString& explosionName, float& outHull, float& outEnergy)
    {
        outHull = 0.0f;
        outEnergy = 0.0f;
        if (explosionName.IsEmpty())
            return;
        Archetype::Explosion* explosion = Archetype::GetExplosion(explosionName);
        if (explosion == nullptr)
            return;
        outHull = explosion->m_HullDamage;
        outEnergy = explosion->m_EnergyDamage;
    }

    float EnergyFromHullAndEnergy(float hull, float energy)
    {
        return hull * ShieldEquipConsts::g_HullDamageFactor + energy;
    }

    void BuildShieldGenerator(RenderDisplayList& outRdl, Archetype::CShieldGeneratorArchetype* gen,
                              bool emitLabels, bool emitValues)
    {
        const HPAttachmentType hp = gen->GetHPType();
        EmitClassAndLevel(outRdl, hp, emitLabels, emitValues);

        EmitIntStat(outRdl, IDS_SHIELD_CAPACITY, gen->m_MaxCapacity, emitLabels, emitValues);
        EmitIntStat(outRdl, IDS_REGENERATION_RATE, gen->m_RegenerationRate, emitLabels, emitValues);
        EmitIntStat(outRdl, IDS_REGEN_POWER_DRAIN, gen->m_RebuildPowerDraw, emitLabels, emitValues);
    }

    void BuildThruster(RenderDisplayList& outRdl, Archetype::CThrusterArchetype* thruster, bool emitLabels,
                       bool emitValues)
    {
        EmitIntStat(outRdl, IDS_THRUSTER_DRAIN, thruster->m_PowerUsage, emitLabels, emitValues);

        EmitLabel(IDS_THRUSTER_TOP_SPEED, emitLabels);
        wchar_t valueBuf[256];
        if (!emitValues)
        {
            EmitNewlineOnly(valueBuf);
        }
        else
        {
            const float speed =
                (thruster->m_MaxThrust + THRUSTER_SPEED_BIAS) * THRUSTER_SPEED_SCALE;
            EmitFloat2Newline(valueBuf, speed);
        }
        wcscat(g_DealerStatLine, valueBuf);
        FlushLine(outRdl);
    }

    HPAttachmentType MaxGunHPType(Archetype::CGunArchetype* gun)
    {
        HPAttachmentType best = (HPAttachmentType)0;
        const int count = gun->GetNumberOfHPTypes();
        for (int index = 0; index < count; ++index)
        {
            const HPAttachmentType hp = gun->GetHPTypeByIndex(index);
            if ((int)best < (int)hp)
                best = hp;
        }
        return best;
    }

    void BuildGun(RenderDisplayList& outRdl, Archetype::CGunArchetype* gun, bool emitLabels,
                  bool emitValues)
    {
        EmitClassAndLevel(outRdl, MaxGunHPType(gun), emitLabels, emitValues);

        if (gun->m_ProjectileArchetype.IsEmpty())
            return;
        Archetype::CEquipmentArchetype* projEquip = Archetype::GetEquipmentByName(gun->m_ProjectileArchetype);
        if (projEquip == nullptr)
            return;
        if (projEquip->GetClassType() != Archetype::A_CLASS_MUNITION)
            return;

        Archetype::CMunitionArchetype* mun = static_cast<Archetype::CMunitionArchetype*>(projEquip);

        float explHull = 0.0f;
        float explEnergy = 0.0f;
        LoadExplosionDamage(mun->m_ExplosionArch, explHull, explEnergy);

        // Retail adds munition hull into the explosion-hull scratch before energy uses it.
        const float hullTotal = explHull + mun->m_HullDamage;
        const float energyTotal =
            EnergyFromHullAndEnergy(hullTotal, explEnergy + mun->m_EnergyDamage);

        EmitIntStat(outRdl, IDS_HULL_DAMAGE_PER_SHOT, hullTotal, emitLabels, emitValues);
        EmitIntStat(outRdl, IDS_SHIELD_DAMAGE_PER_SHOT, energyTotal, emitLabels, emitValues);

        // Range lines. MuzzleVelocity kept separately; guided path leaves m_SeekerRange on the
        // FPU for the first displayed value.
        const float muzzleVelocity = gun->m_MuzzleVelocity;
        const float simpleRange = mun->m_Lifetime * muzzleVelocity;

        float firstRange = simpleRange;
        float secondRange = muzzleVelocity;

        if (emitValues && !mun->m_Motor.IsEmpty())
        {
            Archetype::MotorData const* motor = Archetype::GetMotor(mun->m_Motor.m_ID);
            if (motor != nullptr && motor->m_Lifetime > 0.0f)
            {
                const float guided = mun->m_SeekerRange
                                     + (motor->m_Lifetime - motor->m_Delay) * motor->m_Accel
                                     + muzzleVelocity;
                firstRange = mun->m_SeekerRange;
                secondRange = guided;
            }
        }

        EmitIntStatWithUnit(outRdl, IDS_STAT_RANGE, firstRange, IDS_UNIT_METERS, emitLabels, emitValues);
        EmitIntStatWithUnit(outRdl, IDS_PROJECTILE_SPEED, secondRange, IDS_UNIT_METERS_PER_SECOND, emitLabels, emitValues);

        float refire = 0.0f;
        if (gun->m_RefireDelay > 0.0f)
            refire = 1.0f / gun->m_RefireDelay;
        EmitFloatStat(outRdl, IDS_REFIRE_RATE, refire, emitLabels, emitValues);

        if (mun->m_Seeker == 0)
        {
            EmitIntStat(outRdl, IDS_ENERGY_USAGE, gun->m_PowerUsage, emitLabels, emitValues);
        }
        else
        {
            EmitFloatStat(outRdl, IDS_TURN_RATE, mun->m_MaxAngularVelocity, emitLabels, emitValues);
        }
    }

    void BuildMineDropper(RenderDisplayList& outRdl, Archetype::CMineDropperArchetype* dropper,
                          bool emitLabels, bool emitValues)
    {
        if (dropper->m_ProjectileArchetype.IsEmpty())
            return;
        Archetype::CEquipmentArchetype* projEquip = Archetype::GetEquipmentByName(dropper->m_ProjectileArchetype);
        if (projEquip == nullptr)
            return;
        if (projEquip->GetClassType() != Archetype::A_CLASS_MINE)
            return;

        Archetype::CMineArchetype* mine = static_cast<Archetype::CMineArchetype*>(projEquip);

        float explHull = 0.0f;
        float explEnergy = 0.0f;
        LoadExplosionDamage(mine->m_ExplosionArch, explHull, explEnergy);

        EmitIntStat(outRdl, IDS_HULL_DAMAGE_PER_SHOT, explHull, emitLabels, emitValues);
        EmitIntStat(outRdl, IDS_SHIELD_DAMAGE_PER_SHOT, EnergyFromHullAndEnergy(explHull, explEnergy), emitLabels,
                    emitValues);
        EmitIntStatWithUnit(outRdl, IDS_TOP_SPEED, mine->m_TopSpeed, IDS_UNIT_METERS_PER_SECOND, emitLabels, emitValues);
    }

    void BuildCounterMeasureStats(RenderDisplayList& outRdl, Archetype::CCounterMeasureArchetype* cm,
                                  bool emitLabels, bool emitValues)
    {
        EmitIntStatWithUnit(outRdl, IDS_DECOY_RANGE, cm->m_Range, IDS_UNIT_METERS, emitLabels, emitValues);
        EmitPercentStat(outRdl, IDS_DECOY_EFFECTIVENESS, cm->m_DiversionPctg, emitLabels, emitValues);
    }

    void BuildCmDropper(RenderDisplayList& outRdl, Archetype::CCounterMeasureDropperArchetype* dropper,
                        bool emitLabels, bool emitValues)
    {
        Archetype::CEquipmentArchetype* projEquip = Archetype::GetEquipmentByName(dropper->m_ProjectileArchetype);
        if (projEquip == nullptr)
            return;
        if (projEquip->GetClassType() != Archetype::A_CLASS_COUNTER_MEASURE)
            return;
        BuildCounterMeasureStats(outRdl, static_cast<Archetype::CCounterMeasureArchetype*>(projEquip),
                                 emitLabels, emitValues);
    }

    void BuildHitPtsConsumable(RenderDisplayList& outRdl, Archetype::CEquipmentArchetype* equip,
                               unsigned labelIDs, bool emitLabels, bool emitValues)
    {
        EmitIntStat(outRdl, labelIDs, equip->m_HitPts, emitLabels, emitValues);
    }

    void BuildExplosionProjectile(RenderDisplayList& outRdl, Archetype::CEquipmentArchetype* equip,
                                  bool emitLabels, bool emitValues)
    {
        if (equip->m_ExplosionArch.IsEmpty())
            return;
        Archetype::Explosion* explosion = Archetype::GetExplosion(equip->m_ExplosionArch);
        if (explosion == nullptr)
            return;

        EmitIntStat(outRdl, IDS_HULL_DAMAGE_PER_SHOT, explosion->m_HullDamage, emitLabels, emitValues);
        EmitIntStat(outRdl, IDS_SHIELD_DAMAGE_PER_SHOT,
                    EnergyFromHullAndEnergy(explosion->m_HullDamage, explosion->m_EnergyDamage),
                    emitLabels, emitValues);
        EmitIntStatWithUnit(outRdl, IDS_EXPLOSION_RANGE, explosion->m_Radius, IDS_UNIT_METERS, emitLabels, emitValues);
    }

    void BuildDefaultNewline(RenderDisplayList& outRdl)
    {
        wcscpy(g_DealerStatLine, L"\n");
        FlushLine(outRdl);
    }
} // namespace

void BuildDealerEquipmentStatText(RenderDisplayList& outRdl, unsigned archID, bool emitLabels,
                                  bool emitValues)
{
    Archetype::CEquipmentArchetype* equip = Archetype::GetEquipment(archID);
    if (equip == nullptr)
        return;

    ClearLine();

    const Archetype::AClassType classType = equip->GetClassType();
    switch (classType)
    {
    case Archetype::A_CLASS_SHIELD_GENERATOR:
        BuildShieldGenerator(outRdl, static_cast<Archetype::CShieldGeneratorArchetype*>(equip), emitLabels,
                             emitValues);
        break;
    case Archetype::A_CLASS_THRUSTER:
        BuildThruster(outRdl, static_cast<Archetype::CThrusterArchetype*>(equip), emitLabels, emitValues);
        break;
    case Archetype::A_CLASS_GUN:
        BuildGun(outRdl, static_cast<Archetype::CGunArchetype*>(equip), emitLabels, emitValues);
        break;
    case Archetype::A_CLASS_MINE_DROPPER:
        BuildMineDropper(outRdl, static_cast<Archetype::CMineDropperArchetype*>(equip), emitLabels,
                         emitValues);
        break;
    case Archetype::A_CLASS_COUNTER_MEASURE_DROPPER:
        BuildCmDropper(outRdl, static_cast<Archetype::CCounterMeasureDropperArchetype*>(equip), emitLabels,
                       emitValues);
        break;
    case Archetype::A_CLASS_REPAIR_KIT:
        BuildHitPtsConsumable(outRdl, equip, IDS_REPAIR_CAPACITY, emitLabels, emitValues);
        break;
    case Archetype::A_CLASS_SHIELD_BATTERY:
        BuildHitPtsConsumable(outRdl, equip, IDS_ENERGY_CAPACITY, emitLabels, emitValues);
        break;
    case Archetype::A_CLASS_MUNITION:
    case Archetype::A_CLASS_MINE:
        BuildExplosionProjectile(outRdl, equip, emitLabels, emitValues);
        break;
    case Archetype::A_CLASS_COUNTER_MEASURE:
        BuildCounterMeasureStats(outRdl, static_cast<Archetype::CCounterMeasureArchetype*>(equip),
                                 emitLabels, emitValues);
        break;
    default:
        BuildDefaultNewline(outRdl);
        break;
    }
}
