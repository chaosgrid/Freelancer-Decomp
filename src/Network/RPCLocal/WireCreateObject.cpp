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
    // The hardpoint-name dictionary -- FUN_06da2820 (build), FUN_06da2980 (name -> code),
    // FUN_06da2a80 (code -> name).
    //
    // Only the original's CREATESHIP/CREATESOLAR equipment codec uses it, as a name
    // compressor: a known hardpoint ships as one byte instead of a length byte plus the
    // string. Here the dictionary is built and nothing reads it: local packets are never
    // encoded.
    //
    // The dictionary is a fixed, null-terminated array of char* in rpclocal's .data
    // (06dbb770..06dbb814, terminator 06dbb818); it is not read from a file and cannot grow.
    // FUN_06da2820 runs once from the packet factory's construction (06d95f07), filling the
    // std::map at .data:06dbbf64 and the count at .data:06dbbf78. Codes start at 1:
    // FUN_06da2a80 indexes DAT_06dbb76c[code], so code 0 means "not in the dictionary".
    //
    // The gap is retail's, not a transcription slip: there is no HpRunningLight08 or 09.
    // ===========================================================================
    const char* const g_RPCHardpointNames[] = {
        nullptr,               // code 0 -- DAT_06dbb76c itself, never a valid hardpoint
        "HpCM01",              // 06dbb770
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
        "HpWeapon04",          // 06dbb814
        nullptr                // 06dbb818, the terminator
    };

    // .data:06dbbf64, a CRT-initialised global as in retail. Its builder runs from the
    // packet factory's constructor (FUN_06d95e50 / RPCGetPacketFactory, reached only from
    // IServerImpl::Startup, IClient slot 10 or DumpPacketStats), long after static initialisation.
    std::map<std::string, int> g_RPCHardpointMap;

    // .data:06dbbf78, the count FUN_06da2820 leaves: 42.
    unsigned int g_RPCHardpointCount = 0;
} // namespace

// FUN_06da2820. Codes start at 1.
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
static_assert(offsetof(PayloadServerCreateShip, usingTradelane) == sizeof(RPCCreateObjectWire),
              "CREATESHIP's tail follows the shared header directly");
static_assert(offsetof(PayloadServerCreateSolar, destructible) == sizeof(RPCCreateObjectWire),
              "CREATESOLAR's tail follows the shared header directly");
static_assert(offsetof(PayloadServerCreateShip, velXBits) -
                  offsetof(PayloadServerCreateShip, usingTradelane) == 0x80 - 0x7c,
              "the twelve-byte run starts at CREATESHIP payload+0x80");
static_assert(offsetof(PayloadServerCreateShip, velY) -
                  offsetof(PayloadServerCreateShip, usingTradelane) == 0x84 - 0x7c,
              "FUN_06d8f510 moves packet+0xa0, +0xa4 and +0xa8 back to back");
static_assert(offsetof(PayloadServerCreateShip, velZ) -
                  offsetof(PayloadServerCreateShip, usingTradelane) == 0x88 - 0x7c,
              "FUN_06d8f510 moves packet+0xa0, +0xa4 and +0xa8 back to back");
static_assert(offsetof(PayloadServerCreateShip, throttle) -
                  offsetof(PayloadServerCreateShip, usingTradelane) == 0x98 - 0x7c,
              "the 127.0-quantized float is CREATESHIP payload+0x98");
static_assert(offsetof(PayloadServerCreateShip, displayNameLength) -
                  offsetof(PayloadServerCreateShip, usingTradelane) == 0xb8 - 0x7c,
              "the wide display name is length at payload+0xb8, buffer at +0xbc");
static_assert(sizeof(PayloadServerCreateShip) -
                  offsetof(PayloadServerCreateShip, usingTradelane) == 0xcc - 0x7c,
              "CREATESHIP's tail is 0x50 bytes (retail payload 0xcc)");
