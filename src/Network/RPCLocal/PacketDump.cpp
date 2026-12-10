// The per-type packet dumps: the ostream dumps of the twelve packet types that have one. The
// other 150 types share a no-op.
//
// Retail: rpclocal.dll, the dump slots of the packet classes.

#include "Containers.h"
#include "Payloads.h"
#include "PacketClasses.h"

#include <ostream>
#include <cstring>

// Twelve packet types have a dump body of their own; the other 150 share a no-op and dump
// nothing. Eleven bodies serve the twelve types: SELECTCHARACTER and DESTROYCHAR share one.
//
// Each field goes through the ostream overload that matches its type in the original
// (unsigned char, int, unsigned int, double, const void*). The three wide strings are
// streamed through operator<<(const void*): VC6's ostream has no wchar_t const* overload,
// so the dump prints the address of the account / character / pilot name, never its text.
// As in the original.
//
// The trailing newline is a one-character C string, not std::endl.
//
// Nothing in rpclocal.dll calls the dump; its callers are in the network transport.

// Constants local to this file.
namespace
{
    // Every body below streams this same string.
    const char* const g_RPCDumpEol = "\n";
} // namespace

// ---------------------------------------------------------------------------
// ch2 0x01 FLPACKET_SERVER_CONNECTRESPONSE
// ---------------------------------------------------------------------------
// Retail: 0x06da8240
void CServerConnectResponsePacket::Dump(std::ostream& out) const {
    out << "   Client ID: ";
    out << Wire.ClientID;
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch2 0x02 FLPACKET_SERVER_LOGINRESPONSE
// The field is read as ONE BYTE and streamed through the unsigned char overload, so it
// prints as a character, not as a number. Reproduced.
// ---------------------------------------------------------------------------
// Retail: 0x06da84a0
void CServerLoginResponsePacket::Dump(std::ostream& out) const {
    const unsigned char result = Wire.Field_0x00;
    out << "   Result   : ";
    out << result;
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch2 0x03 FLPACKET_SERVER_CHARACTERINFO. The only guarded dump: writes nothing at all
// when the count is zero.
// ---------------------------------------------------------------------------
// Retail: 0x06d93310
void CDAPCharacterInfo::Dump(std::ostream& out) const {
    const unsigned int count = Wire.Records.Size;
    if (count == 0) {
        return;
    }
    out << "   Num Characters : ";
    out << count;
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch2 0x07 FLPACKET_SERVER_LAUNCH. The three floats of the position, each on its own line.
// ---------------------------------------------------------------------------
// Retail: 0x06daaee0
void CServerLaunchPacket::Dump(std::ostream& out) const {
    out << "   X: ";
    out << Wire.Position.x;
    out << g_RPCDumpEol;
    out << "   Y: ";
    out << Wire.Position.y;
    out << g_RPCDumpEol;
    out << "   Z: ";
    out << Wire.Position.z;
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch2 0x08 FLPACKET_SERVER_CHARSELECTVERIFIED
//
// The second value is the double that ServerTimeLo and ServerTimeHi hold together. The
// payload struct keeps it as two dwords because sender and receiver move it that way; this
// is the only place that treats the pair as one scalar.
// ---------------------------------------------------------------------------
// Retail: 0x06dac020
void CServerCharSelectVerifiedPacket::Dump(std::ostream& out) const {
    double time = 0.0;
    ::memcpy(&time, &Wire.ServerTimeLo, sizeof(time));
    out << "   RepInstance: ";
    out << Wire.VibeHandle;
    out << " time: ";
    out << time;
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch2 0x29 FLPACKET_SERVER_SETREPUTATION
// ---------------------------------------------------------------------------
// Retail: 0x06d92860
void CServerSetReputationPacket::Dump(std::ostream& out) const {
    out << "   Target     : ";
    out << Wire.VibeHandle;
    out << g_RPCDumpEol;
    out << "   Affiliation: ";
    out << Wire.Affiliation;
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch2 0x3c FLPACKET_SERVER_REPAIROBJECT. The third field goes through operator<<(int), so
// it is SIGNED where the first two are unsigned. Reproduced.
// ---------------------------------------------------------------------------
// Retail: 0x06dac2b0
void CServerRepairObjectPacket::Dump(std::ostream& out) const {
    out << "   Object ID  : ";
    out << Wire.ObjectID;
    out << g_RPCDumpEol;
    out << "   Equip ID   : ";
    out << Wire.EquipID;
    out << g_RPCDumpEol;
    out << "   Points     : ";
    out << (int)Wire.Points;                                  // signed
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch3 0x01 FLPACKET_CLIENT_LOGIN. Streams the ADDRESS of the wide account name.
// ---------------------------------------------------------------------------
// Retail: 0x06daff50
void CClientLoginPacket::Dump(std::ostream& out) const {
    const void* account = static_cast<const void*>(Wire.AccountName);
    out << "   Account: ";
    out << account;
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch3 0x04 FLPACKET_CLIENT_REQUESTLAUNCH
// ---------------------------------------------------------------------------
// Retail: 0x06daf370
void CClientRequestLaunchPacket::Dump(std::ostream& out) const {
    out << "   Object ID: ";
    out << Wire.Field_0x00;
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch3 0x06 SELECTCHARACTER and ch3 0x3a DESTROYCHAR share this ONE body.
// ---------------------------------------------------------------------------
// Retail: 0x06dafab0
void CRPCCharacterIDPacket::Dump(std::ostream& out) const {
    const void* character = static_cast<const void*>(CharacterID);
    out << "   Character: ";
    out << character;                                         // the ADDRESS
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch3 0x39 FLPACKET_CLIENT_CREATENEWCHAR. Five values on ONE line and one newline at the
// very end, in the order Name, Fac, Base, Pkg, Pilot. The name goes through
// operator<<(void const*), the four dwords through operator<<(unsigned int).
// ---------------------------------------------------------------------------
// Retail: 0x06daf760
void CClientCreateNewCharacterPacket::Dump(std::ostream& out) const {
    out << "   Name: ";
    out << static_cast<const void*>(Wire.Name);               // the ADDRESS
    out << "   Fac: ";
    out << Wire.FactionID;
    out << "   Base: ";
    out << Wire.BaseID;
    out << "   Pkg: ";
    out << Wire.PackageID;
    out << "   Pilot: ";
    out << Wire.PilotID;
    out << g_RPCDumpEol;
}
