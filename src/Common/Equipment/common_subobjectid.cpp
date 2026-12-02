// SubObjectID: the id makers for collision groups, equipment and shields, and the range tests on
// sub-object ids.
//
// Retail: Common.dll.

#include "common_cobject.h"

// ============================================================================
// SubObjectID implementation
// ============================================================================

namespace SubObjectID
{
    // FUN_06334550. Collision-group ids start at 3 (0/1/2 are reserved).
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

    void CollGroupIDMaker::Reset()
    {
        // FUN_06334570
        m_NextID = 3;
    }

    // FUN_06334580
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

    void EquipIDMaker::Reset()
    {
        // FUN_06334590
        m_NextID = 0x21;
    }

    // FUN_063345a0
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

    void ShieldIDMaker::Reset()
    {
        // FUN_063345b0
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

    bool IsShieldEquipID(unsigned short id)
    {
        // FUN_06334530
        return id >= 0xfff0 && id < 0xffff;
    }
}
