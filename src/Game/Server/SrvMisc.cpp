// SpaceObj_BuildTransportLoadout, the loadout builder for transports that pub::SpaceObj::Create
// calls: it places cargo pods and cargo items on the ship's cargo hardpoints.
//
// Retail: Server.dll, Server\SrvMisc.cpp.

#include "Server/Pub.h"
#include "Common/GoodList.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Server/Exports.h"
#include "Server/SpaceObjInfo.h"
#include "Space/SrvGameObject.h"
#include "Server/StarSystem.h"
#include "RPC/IClient.h"
#include "ServerInternal.h"
#include <windows.h>
#include <new>
#include <vector>

namespace pub {
namespace SpaceObj {

// SpaceObj_BuildTransportLoadout -- retail FUN_06d5f990 (cdecl), sole caller
// pub::SpaceObj::Create (ship archetype, &EquipIdMaker, &ShipInfo+0x5c, &request+0x70).
// Named after its own FDUMP text ("Transport loadout aborted").
// With cargo-pod hardpoints only the first two cargo nodes are used: per node, each hp
// gets a mounted pod plus an unmounted cargo item of Count / hp-count, and the last
// element takes the remainder. A good without pod_appearance aborts the whole loadout.
// Without pod hardpoints every node becomes one internal cargo item.
// Each append is retail's insert(end, 1, EquipDesc()) followed by setters on the new
// last element; add_equipment_item(.., false) never folds.
static void SpaceObj_AppendDefaultEquip(EquipDescVector& out) {
    EquipDesc const blank;
    out.AddEquipmentItem(blank, false);
}

void SpaceObj_BuildTransportLoadout(Archetype::CShipArchetype const* arch,
                                           SubObjectID::EquipIDMaker* idMaker,
                                           COwnerList<CargoDesc> const* cargo,
                                           EquipDescVector* out) {
    // Reserve size + cargo node count.
    unsigned int need = (out->begin() == nullptr) ? 0
        : (unsigned int)(out->end() - out->begin());
    for (MetaNode<CargoDesc> const* node = cargo->GetHead(); node != nullptr; node = node->next)
        ++need;
    unsigned int const capacity = (out->begin() == nullptr) ? 0
        : (unsigned int)(out->GetCap() - out->begin());
    if (capacity < need) {                                          // unsigned compare
        int const allocCount = (int)need >= 0 ? (int)need : 0;
        EquipDesc* const newBuf = static_cast<EquipDesc*>(
            ::operator new((size_t)allocCount * sizeof(EquipDesc)));
        EquipDesc* dst = newBuf;
        for (EquipDesc* src = out->begin(); src != out->end(); ++src, ++dst)
            new (dst) EquipDesc(*src);
        // _Destroy is a no-op: EquipDesc's destructor is trivial.
        unsigned int const oldSize = (out->begin() == nullptr) ? 0
            : (unsigned int)(out->end() - out->begin());
        ::operator delete(out->begin());                              // FUN_06d5ffb0
        out->SetCap(newBuf + need);
        out->SetEnd(newBuf + oldSize);
        out->SetBegin(newBuf);
    }

    std::vector<CacheString> const* const hps = arch->GetLegalHps(HP_TYPE_CARGO_POD);
    if (hps != nullptr && !hps->empty()) {
        int const hpCount = (int)hps->size();
        int index = 0;
        for (MetaNode<CargoDesc> const* node = cargo->GetHead(); node != nullptr;
             node = node->next) {
            CargoDesc const* const desc = node->data;
            CGoodInfo const* const good = GoodList::FindByID(desc->goodID);
            unsigned int const archID = good->m_ArchID;
            Archetype::CEquipmentArchetype* const eq = Archetype::GetEquipment(archID);
            Archetype::CCargoPodArchetype* const pod = eq->GetPodAppearance();
            if (pod == nullptr) {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Equipment(%s) has no pod_appearance.  Transport loadout aborted.",
                      "E:\\FL\\Scratch\\Source\\Server\\SrvMisc.cpp", 0x3a,
                      eq->m_Nickname.GetString());
                return;
            }
            // Retail divides via FILD/FIDIV/ftol; both operands fit a double exactly and
            // ftol truncates, so this is the same integer.
            int const perHP = (int)(
                (double)desc->count / (double)hpCount);
            int left = (int)desc->count;
            for (std::vector<CacheString>::const_iterator hp = hps->begin();
                 hp != hps->end(); ++hp) {
                SpaceObj_AppendDefaultEquip(*out);
                EquipDesc* last = out->end() - 1;
                last->SetID(idMaker->CreateEquipID());
                last->SetArchID(pod->m_Nickname.m_ID);
                last->SetCount(1);
                last->SetStatus(1.0f);
                last->SetHardpoint(*hp);
                last->SetEquipped(true);

                SpaceObj_AppendDefaultEquip(*out);
                last = out->end() - 1;
                last->SetID(idMaker->CreateEquipID());
                last->SetArchID(archID);
                last->SetStatus(1.0f);
                last->SetHardpoint(*hp);
                last->SetEquipped(false);
                last->SetCount(perHP);
                left -= perHP;
            }
            (out->end() - 1)->SetCount(left + perHP);
            if (++index > 1)                                        // first two nodes only
                return;
        }
        return;
    }

    // No cargo-pod hardpoint: every node.
    for (MetaNode<CargoDesc> const* node = cargo->GetHead(); node != nullptr; node = node->next) {
        CargoDesc const* const desc = node->data;
        SpaceObj_AppendDefaultEquip(*out);
        EquipDesc* const last = out->end() - 1;
        last->SetID(idMaker->CreateEquipID());
        last->SetArchID(Good2Arch(desc->goodID));
        last->SetCount((int)desc->count);
        last->SetStatus(1.0f);
        last->MakeInternal();
        last->SetEquipped(false);
    }
}

} // namespace SpaceObj
} // namespace pub
