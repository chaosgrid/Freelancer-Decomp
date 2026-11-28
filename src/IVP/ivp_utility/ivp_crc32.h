// Declaration of the CRC-32 table shared by the IVP hash containers (IVP_VHash_Store, IVP_Hash,
// the active-value hash and the object volume tree keys).
//
// Retail keeps the table as initialised data; the port fills it at load time. Details and the
// list of users are in the block below.
//
// Retail: Common.dll (Ipion physics), the IVP CRC-32 table.

#pragma once

// ============================================================================
// The IVP hash containers' CRC-32 table (retail .data:DAT_063edcdc, the
// reflected IEEE 802.3 table, polynomial 0xEDB88320). Retail keeps it as
// initialised data; the port fills it at load time from a dynamic initializer
// in ivp_vhash.cpp (g_IVP_Crc32TableInit). Nothing reads it during
// static initialisation, so the order does not matter.
//
// Users: IVP_VHash_Store and IVP_VHash_HashPointer (ivp_vhash.cpp), IVP_Hash
// (ivp_hash.cpp), IVP_U_Active_Value_Hash::GetHashIndex (ivp_active_value.cpp),
// IVP_OV_HashNodeKey (ivp_ov_element.cpp).
// ============================================================================

extern unsigned g_IVP_Crc32Table[256];

// The byte-at-a-time CRC-32 over the four bytes of a 32-bit key, with the
// 0xffffffff start value and no final inversion. Retail inlines this loop at
// 0x63526d0 / 0x63527e0 / 0x6352930 / 0x63529e0 and keeps a called copy at
// 0x635d4d0 (IVP_VHash_HashPointer); the callers OR in 0x80000000 themselves.
inline unsigned IVP_Crc32HashKey(unsigned key)
{
    unsigned char* bytes = reinterpret_cast<unsigned char*>(&key);
    unsigned crc = 0xffffffff;
    for (int i = 0; i < 4; ++i)
    {
        crc = (crc >> 8) ^ g_IVP_Crc32Table[(bytes[i] ^ crc) & 0xff];
    }
    return crc;
}
