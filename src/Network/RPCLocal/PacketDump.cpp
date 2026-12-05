// The per-type packet dump, vtable slot +0x0c: the ostream dumps of the twelve packet types that
// have one. The other 150 types share a no-op.
//
// Retail: rpclocal.dll, the dump slots of the packet classes.

#include "Containers.h"
#include "Payloads.h"
#include "PacketClasses.h"

#include <ostream>
#include <cstring>

// Every one of the 162 packet vtables is four slots wide { scalar dtor, encode, decode,
// dump }. Twelve types have a dump body of their own; the other 150 share
// IServerImpl::GetServerStats (.rdata:06db4434), an ICF fold of two one-argument no-op
// bodies -- those types dump nothing.
//
// The twelve, with the vtable address the constructor publishes:
//
//   ch2 0x01 CONNECTRESPONSE      LAB_06da8240   vtable 06db4fec, slot .rdata:06db4ff8
//   ch2 0x02 LOGINRESPONSE        LAB_06da84a0   vtable 06db4ffc, slot .rdata:06db5008
//   ch2 0x03 CHARACTERINFO        LAB_06d93310   vtable 06db3dc4, slot .rdata:06db3dd0
//   ch2 0x07 LAUNCH               FUN_06daaee0   vtable 06db50ec, slot .rdata:06db50f8
//   ch2 0x08 CHARSELECTVERIFIED   LAB_06dac020   vtable 06db517c, slot .rdata:06db5188
//   ch2 0x29 SETREPUTATION        FUN_06d92860   vtable 06db3d50, slot .rdata:06db3d5c
//   ch2 0x3c REPAIROBJECT         FUN_06dac2b0   vtable 06db524c, slot .rdata:06db5258
//   ch3 0x01 LOGIN                LAB_06daff50   vtable 06db5ca4, slot .rdata:06db5cb0
//   ch3 0x04 REQUESTLAUNCH        LAB_06daf370   vtable 06db5c14, slot .rdata:06db5c20
//   ch3 0x06 SELECTCHARACTER      LAB_06dafab0   vtable 06db5c94, slot .rdata:06db5ca0
//   ch3 0x3a DESTROYCHAR          LAB_06dafab0   vtable 06db5c84, slot .rdata:06db5c90
//   ch3 0x39 CREATENEWCHAR        LAB_06daf760   vtable 06db5c74, slot .rdata:06db5c80
//
// Eleven bodies for twelve types: LAB_06dafab0 is one address in two vtables.
//
// The vtable column is the LAST store into packet+0x00, not the first: thirteen of the
// 162 constructors first store the intermediate base table .rdata:PTR_FUN_06db4fbc
// (CHARACTERINFO, CREATESHIP, DAMAGEOBJECT, CREATELOOT, SETREPUTATION, SETGROUPFEELINGS,
// CREATECOUNTER, SETMISSIONOBJECTIVES, BURNFUSE, CREATESOLAR, SETCOLLISIONGROUPS,
// MUNCOLLISION, REQCOLLISIONGROUPS). See WireGeneric.cpp.
//
// OSTREAM OVERLOADS. Retail picks a different MSVCP60 overload per field:
//
//   .rdata:06db317c  ordinal 462  std::operator<<(ostream&, unsigned char)
//   .rdata:06db3180  ordinal 432  operator<<(float)
//   .rdata:06db3184  ordinal 433  operator<<(double)
//   .rdata:06db3188  ordinal 428  operator<<(int)
//   .rdata:06db318c  ordinal 439  operator<<(void const*)
//   .rdata:06db3194  ordinal 464  std::operator<<(ostream&, char const*)
//   .rdata:06db319c  ordinal 429  operator<<(unsigned int)
//
// The three wide strings are streamed through operator<<(void const*): VC6's ostream has
// no wchar_t const* overload, so retail's dump prints the ADDRESS of the account /
// character / pilot name, never its text. Reproduced.
//
// The trailing newline is .rdata:DAT_06db3d88, a one-character C string, not std::endl.
//
// Nothing in rpclocal.dll calls slot +0x0c; retail's callers live in the network
// transport.

// Constants local to this file.
namespace
{
    // DAT_06db3d88; every body below pushes this same pointer.
    const char* const g_RPCDumpEol = "\n";
} // namespace

// Packet vtable slot +0x0c: eleven bodies serving twelve types. See PacketDump.cpp.
// ---------------------------------------------------------------------------
// ch2 0x01 FLPACKET_SERVER_CONNECTRESPONSE -- LAB_06da8240.
// ---------------------------------------------------------------------------
void CServerConnectResponsePacket::Dump(std::ostream& out) const {
    out << "   Client ID: ";
    out << m_Wire.clientID;                                     // packet+0x20
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch2 0x02 FLPACKET_SERVER_LOGINRESPONSE -- LAB_06da84a0.
// The field is read as ONE BYTE and streamed through the unsigned char overload, so it
// prints as a character, not as a number. Reproduced.
// ---------------------------------------------------------------------------
void CServerLoginResponsePacket::Dump(std::ostream& out) const {
    const unsigned char result = m_Wire.Field_0x00;      // packet+0x20
    out << "   Result   : ";
    out << result;
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch2 0x03 FLPACKET_SERVER_CHARACTERINFO -- LAB_06d93310. The only guarded dump: writes
// nothing at all when the count is zero.
// ---------------------------------------------------------------------------
void CDAPCharacterInfo::Dump(std::ostream& out) const {
    const unsigned int count = m_Wire.records.m_Size;      // packet+0x2c
    if (count == 0) {
        return;
    }
    out << "   Num Characters : ";
    out << count;
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch2 0x07 FLPACKET_SERVER_LAUNCH -- FUN_06daaee0. Three floats, each on its own line;
// packet+0x2c..+0x37 is PayloadServerLaunch::position.
// ---------------------------------------------------------------------------
void CServerLaunchPacket::Dump(std::ostream& out) const {
    out << "   X: ";
    out << m_Wire.position.x;
    out << g_RPCDumpEol;
    out << "   Y: ";
    out << m_Wire.position.y;
    out << g_RPCDumpEol;
    out << "   Z: ";
    out << m_Wire.position.z;
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch2 0x08 FLPACKET_SERVER_CHARSELECTVERIFIED -- LAB_06dac020.
//
// The second value is a DOUBLE at packet+0x28..+0x2f (two pushes consumed by the
// operator<<(double) overload). The payload struct keeps the range as two dwords because
// sender and receiver move it that way; this is the only place that treats the pair as
// one scalar.
// ---------------------------------------------------------------------------
void CServerCharSelectVerifiedPacket::Dump(std::ostream& out) const {
    double time = 0.0;
    ::memcpy(&time, &m_Wire.serverTimeLo, sizeof(time));
    out << "   RepInstance: ";
    out << m_Wire.vibeHandle;                                   // packet+0x20
    out << " time: ";
    out << time;
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch2 0x29 FLPACKET_SERVER_SETREPUTATION -- FUN_06d92860.
// packet+0x58 / +0x5c are payload+0x38 / +0x3c of PayloadServerSetReputation.
// ---------------------------------------------------------------------------
void CServerSetReputationPacket::Dump(std::ostream& out) const {
    out << "   Target     : ";
    out << m_Wire.vibeHandle;                                   // packet+0x58
    out << g_RPCDumpEol;
    out << "   Affiliation: ";
    out << m_Wire.affiliation;                                   // packet+0x5c
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch2 0x3c FLPACKET_SERVER_REPAIROBJECT -- FUN_06dac2b0. The third field goes through
// operator<<(int), so it is SIGNED where the first two are unsigned. Reproduced.
// ---------------------------------------------------------------------------
void CServerRepairObjectPacket::Dump(std::ostream& out) const {
    out << "   Object ID  : ";
    out << m_Wire.objectID;                                     // packet+0x20
    out << g_RPCDumpEol;
    out << "   Equip ID   : ";
    out << m_Wire.equipID;                                      // packet+0x24
    out << g_RPCDumpEol;
    out << "   Points     : ";
    out << (int)m_Wire.points;                                  // packet+0x28, signed
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch3 0x01 FLPACKET_CLIENT_LOGIN -- LAB_06daff50. Streams the ADDRESS of the wide
// account name at payload+0x000.
// ---------------------------------------------------------------------------
void CClientLoginPacket::Dump(std::ostream& out) const {
    const void* account = static_cast<const void*>(m_Wire.accountName);
    out << "   Account: ";
    out << account;
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch3 0x04 FLPACKET_CLIENT_REQUESTLAUNCH -- LAB_06daf370.
// ---------------------------------------------------------------------------
void CClientRequestLaunchPacket::Dump(std::ostream& out) const {
    out << "   Object ID: ";
    out << m_Wire.Field_0x00;                                   // packet+0x20
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch3 0x06 SELECTCHARACTER and ch3 0x3a DESTROYCHAR -- LAB_06dafab0, ONE body in two
// vtables (.rdata:06db5c98 and .rdata:06db5c88).
// ---------------------------------------------------------------------------
void CRPCCharacterIDPacket::Dump(std::ostream& out) const {
    const void* character = static_cast<const void*>(m_CharacterID);
    out << "   Character: ";
    out << character;                                         // the ADDRESS
    out << g_RPCDumpEol;
}

// ---------------------------------------------------------------------------
// ch3 0x39 FLPACKET_CLIENT_CREATENEWCHAR -- LAB_06daf760. Five values on ONE line and
// one newline at the very end, in the order Name, Fac, Base, Pkg, Pilot. The name goes
// through operator<<(void const*), the four dwords through operator<<(unsigned int).
// ---------------------------------------------------------------------------
void CClientCreateNewCharacterPacket::Dump(std::ostream& out) const {
    out << "   Name: ";
    out << static_cast<const void*>(m_Wire.name);               // the ADDRESS
    out << "   Fac: ";
    out << m_Wire.factionID;                                   // packet+0xa0
    out << "   Base: ";
    out << m_Wire.baseID;                                   // packet+0xa4
    out << "   Pkg: ";
    out << m_Wire.packageID;                                   // packet+0xa8
    out << "   Pilot: ";
    out << m_Wire.pilotID;                                   // packet+0xac
    out << g_RPCDumpEol;
}
