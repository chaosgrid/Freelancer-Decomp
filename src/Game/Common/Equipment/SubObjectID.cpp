// SubObjectID: the id makers for collision groups, equipment and shields, and the range tests on
// sub-object ids.
//
// Retail: Common.dll.

#include "Common/Object.h"

// ============================================================================
// SubObjectID implementation
// ============================================================================

namespace SubObjectID
{
    // Collision-group ids start at 3 (0/1/2 are reserved).
    // Retail: 0x06334550
    CollGroupIDMaker::CollGroupIDMaker()
        : m_NextID(3)
    {
    }

    unsigned short CollGroupIDMaker::CreateGroupID()
    {
        // FUN_06334560, ICF-folded with CreateEquipID/CreateShieldID. Pre-increment.
        ++m_NextID;
        return m_NextID;
    }

    // Retail: 0x06334570
    void CollGroupIDMaker::Reset()
    {
        m_NextID = 3;
    }

    // Retail: 0x06334580
    EquipIDMaker::EquipIDMaker()
        : m_NextID(0x21)
    {
    }

    unsigned short EquipIDMaker::CreateEquipID()
    {
        // FUN_06334560 (ICF-folded, see CreateGroupID)
        ++m_NextID;
        return m_NextID;
    }

    // Retail: 0x06334590
    void EquipIDMaker::Reset()
    {
        m_NextID = 0x21;
    }

    // Retail: 0x063345a0
    ShieldIDMaker::ShieldIDMaker()
        : m_NextID(0xfff0)
    {
    }

    unsigned short ShieldIDMaker::CreateShieldID()
    {
        // FUN_06334560 (ICF-folded, see CreateGroupID)
        ++m_NextID;
        return m_NextID;
    }

    // Retail: 0x063345b0
    void ShieldIDMaker::Reset()
    {
        m_NextID = 0xfff0;
    }

    bool IsArchGroupID(unsigned short id)
    {
        // FUN_063344f0. Range checks, not bit tests.
        return id >= 3 && id < 0x21;
    }

    bool IsEquipID(unsigned short id)
    {
        // FUN_06334510. Also covers the shield sub-range; callers test IsShieldEquipID first
        // to tell shields apart.
        return id >= 0x21 && id < 0xffff;
    }

    // Retail: 0x06334530
    bool IsShieldEquipID(unsigned short id)
    {
        return id >= 0xfff0 && id < 0xffff;
    }
}
