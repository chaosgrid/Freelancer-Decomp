// The equipment wire record: one item of an equipment list as the packet layers hold it between
// an EquipDesc and the wire. Shared by rpclocal.dll and the two remote DLLs (RemoteCommon).
//
// Retail: rpclocal.dll, RemoteClient.dll and remoteserver.dll.

#pragma once

// One equipment wire record, operator new(0x18) in every producer (rpclocal 06d8c750, inlined in
// IServerImpl::ReqEquipment 06d8cf90 and ::ReqCargo 06d8d0e0; RC 06b38210, 06b3a510,
// 06b4fb10). Member order is the record's, not the wire's. The fields are applied back through
// Common.dll's set_arch_id, set_count, set_status, set_id, set_equipped and set_hardpoint or
// make_internal, which is what names them.
struct RPCEquipWireRecord {
    unsigned int archID;          // +0x00 EquipDesc +0x04 (m_ArchID)
    int count;                    // +0x04 EquipDesc +0x14
    float health;                 // +0x08 EquipDesc +0x10 (m_Health; set_status / get_status)
    unsigned short id;            // +0x0c EquipDesc +0x02
    unsigned char equipped;       // +0x0e EquipDesc +0x0c, raw byte
    // +0x0f: EquipDesc +0x18 (bMission), set and read back raw only by ch2 0x03 CHARACTERINFO
    // (rpclocal sender 06d89d72, receiver 06d848fa); every other user zeroes or copies it.
    unsigned char mission;        // +0x0f EquipDesc::bMission
    unsigned short hardpointSize; // +0x10 strlen + 1; 0 for internal equipment
    char* hardpoint;              // +0x14 owned by the record: operator new(hardpointSize)
};

static_assert(sizeof(RPCEquipWireRecord) == 0x18,
              "retail equipment wire record is operator new(0x18)");
