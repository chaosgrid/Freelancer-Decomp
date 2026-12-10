// The equipment wire record: one item of an equipment list as the packet layers hold it between
// an EquipDesc and the wire. Shared by rpclocal.dll and the two remote DLLs (RemoteCommon).
//
// Retail: rpclocal.dll, RemoteClient.dll and remoteserver.dll.

#pragma once

// One equipment wire record; every producer allocates it with operator new. The member order is
// the record's, not the wire's. The fields are applied back through EquipDesc's SetArchID,
// SetCount, SetStatus, SetID, SetEquipped and SetHardpoint or MakeInternal.
struct RPCEquipWireRecord {
    unsigned int ArchID;          // EquipDesc::ArchID
    int Count;                    // EquipDesc::Count
    float Health;                 // EquipDesc::Health (SetStatus / GetStatus)
    unsigned short ID;            // EquipDesc::ID
    unsigned char Equipped;       // EquipDesc::Equipped, raw byte
    // EquipDesc::Mission, set and read back raw only by the channel 2 CHARACTERINFO packet;
    // every other user zeroes or copies it.
    unsigned char Mission;
    unsigned short HardpointSize; // strlen + 1; 0 for internal equipment
    char* Hardpoint;              // owned by the record: operator new(HardpointSize)
};
