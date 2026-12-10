// The hardpoint-name dictionary of the channel-2 CREATESHIP and CREATESOLAR packets, and the
// layout checks of their payload tails.
//
// Retail: rpclocal.dll.

#include "Containers.h"
#include "Payloads.h"
#include "Common/CmnMisc.h"
#include "PacketClasses.h"

#include <cstddef>
#include <cstring>
#include <map>
#include <new>
#include <string>

// Helpers local to this file.
namespace
{
    // ===========================================================================
    // The hardpoint-name dictionary.
    //
    // Only the original's CREATESHIP/CREATESOLAR equipment codec uses it, as a name
    // compressor: a known hardpoint ships as one byte instead of a length byte plus the
    // string. Here the dictionary is built and nothing reads it: local packets are never
    // encoded.
    //
    // The dictionary is a fixed, null-terminated array of names; it is not read from a file
    // and cannot grow. RPCBuildHardpointDictionary runs once from the packet factory's
    // construction, filling g_RPCHardpointMap and g_RPCHardpointCount. Codes start at 1 (the
    // code is the index into this array), so code 0 means "not in the dictionary".
    //
    // The gap is the original's: there is no HpRunningLight08 or 09.
    // ===========================================================================
    const char* const g_RPCHardpointNames[] = {
        nullptr,               // code 0, never a valid hardpoint
        "HpCM01",
        "HpCargo01",
        "HpCargo02",
        "HpContrail01",
        "HpContrail02",
        "HpDockLight01",
        "HpDockLight02",
        "HpDockLight03",
        "HpHeadlight",
        "HpMine01",
        "HpRunningLight01",
        "HpRunningLight02",
        "HpRunningLight03",
        "HpRunningLight04",
        "HpRunningLight05",
        "HpRunningLight06",
        "HpRunningLight07",
        "HpRunningLight10",    // no 08 / 09 in retail
        "HpRunningLight11",
        "HpRunningLight12",
        "HpRunningLight13",
        "HpShield01",
        "HpThruster01",
        "HpTurret01",
        "HpTurret02",
        "HpTurret03",
        "HpTurret04",
        "HpTurret05",
        "HpTurret06",
        "HpTurret07",
        "HpTurret08",
        "HpTurret09",
        "HpTurret_U1_01",
        "HpTurret_U1_02",
        "HpTurret_U1_03",
        "HpTurret_U1_04",
        "HpTurret_U1_05",
        "HpTurret_U3_01",
        "HpWeapon01",
        "HpWeapon02",
        "HpWeapon03",
        "HpWeapon04",
        nullptr                // the terminator
    };

    // A CRT-initialised global, as in the original. Its builder runs from the packet
    // factory's constructor (RPCGetPacketFactory, reached only from IServerImpl::Startup, the
    // IClient proxy's Startup or DumpPacketStats), long after static initialisation.
    std::map<std::string, int> g_RPCHardpointMap;

    // The count RPCBuildHardpointDictionary leaves: 42.
    unsigned int g_RPCHardpointCount = 0;
} // namespace

// Codes start at 1.
// Retail: 0x06da2820
void RPCBuildHardpointDictionary() {
    g_RPCHardpointCount = 0;
    int code = 1;
    for (const char* const* entry = &g_RPCHardpointNames[1]; *entry != nullptr; ++entry) {
        g_RPCHardpointMap[std::string(*entry)] = code;
        ++code;
        ++g_RPCHardpointCount;
    }
}

// The original's two create-object codec slots move packet+0xa0..0xa8 as ONE twelve-byte run,
// so the three members are adjacent with no padding.
//
// The port's shared header is not retail's 0x7c bytes (its two containers are this
// toolchain's std::list and DamageList), so each tail is pinned RELATIVE to its first field:
// retail offset minus 0x7c on the right-hand side.
static_assert(offsetof(PayloadServerCreateShip, UsingTradelane) == sizeof(RPCCreateObjectWire),
              "CREATESHIP's tail follows the shared header directly");
static_assert(offsetof(PayloadServerCreateShip, VelXBits) -
                  offsetof(PayloadServerCreateShip, UsingTradelane) == 0x80 - 0x7c,
              "the twelve-byte run starts at CREATESHIP payload+0x80");
static_assert(offsetof(PayloadServerCreateShip, VelY) -
                  offsetof(PayloadServerCreateShip, UsingTradelane) == 0x84 - 0x7c,
              "FUN_06d8f510 moves packet+0xa0, +0xa4 and +0xa8 back to back");
static_assert(offsetof(PayloadServerCreateShip, VelZ) -
                  offsetof(PayloadServerCreateShip, UsingTradelane) == 0x88 - 0x7c,
              "FUN_06d8f510 moves packet+0xa0, +0xa4 and +0xa8 back to back");
static_assert(offsetof(PayloadServerCreateShip, Throttle) -
                  offsetof(PayloadServerCreateShip, UsingTradelane) == 0x98 - 0x7c,
              "the 127.0-quantized float is CREATESHIP payload+0x98");
static_assert(offsetof(PayloadServerCreateShip, DisplayNameLength) -
                  offsetof(PayloadServerCreateShip, UsingTradelane) == 0xb8 - 0x7c,
              "the wide display name is length at payload+0xb8, buffer at +0xbc");
static_assert(sizeof(PayloadServerCreateShip) -
                  offsetof(PayloadServerCreateShip, UsingTradelane) == 0xcc - 0x7c,
              "CREATESHIP's tail is 0x50 bytes (retail payload 0xcc)");
