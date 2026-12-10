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

    // Retail: 0x06334560
    unsigned short CollGroupIDMaker::CreateGroupID()
    {
        // Pre-increment.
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

    // Retail: 0x06334560
    unsigned short EquipIDMaker::CreateEquipID()
    {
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

    // Retail: 0x06334560
    unsigned short ShieldIDMaker::CreateShieldID()
    {
        ++m_NextID;
        return m_NextID;
    }

    // Retail: 0x063345b0
    void ShieldIDMaker::Reset()
    {
        m_NextID = 0xfff0;
    }

    // Retail: 0x063344f0
    bool IsArchGroupID(unsigned short id)
    {
        // Range checks, not bit tests.
        return id >= 3 && id < 0x21;
    }

    // Retail: 0x06334510
    bool IsEquipID(unsigned short id)
    {
        // Also covers the shield sub-range; callers test IsShieldEquipID first
        // to tell shields apart.
        return id >= 0x21 && id < 0xffff;
    }

    // Retail: 0x06334530
    bool IsShieldEquipID(unsigned short id)
    {
        return id >= 0xfff0 && id < 0xffff;
    }
}
