// Hotspot: a screen rectangle a room object answers the mouse through. Every hotspot lives in
// one global list; FindHotspotAt tells the mouse tracking which enabled one the cursor is over.
//
// Retail: freelancer.exe, Client\supt\Hotspot.cpp.

#pragma once

// Vftable 0x005e1218 has one slot, the deleting destructor FUN_00555e30.
//
// Every hotspot lives in one global list (DAT_00679998 allocator byte, DAT_0067999c head,
// DAT_006799a0 size): the constructor appends it, the destructor takes it out again. The mouse
// tracking in gameflow.cpp (FUN_00558e00 / FUN_00558ed0 / FUN_00558f80 / LAB_005590c0) asks
// FindHotspotAt which enabled hotspot the cursor is over and sends the owner enter (1),
// leave (2) and click (3).
//
// The only class derived from it is the Character's hotspot (vftable 0x005cb9ec, operator
// new(0x28) in FUN_00444290, +0x20 the owning Character, +0x24 a byte); its screen rectangle is
// refreshed by FUN_00555f60 from the Character's bounding sphere. Both are CCharacterObject /
// CCharacterHotspot in gf_character_object.h.

#include "common_text.h" // Rect

#include <list>

struct CRoomObject;

// CHotspot::SendEvent's events.
enum HotspotEvent : int
{
    HOTSPOT_EVENT_ENTER = 1,  // owner slot 10 (+0x28)
    HOTSPOT_EVENT_LEAVE = 2,  // owner slot 11 (+0x2c)
    HOTSPOT_EVENT_CLICK = 3,  // owner slot 12 (+0x30)
};

class CHotspot
{
public:
    // FUN_00555db0 (thiscall, no arguments): the fields zeroed (Cookie -1), then this appended
    // to the list and the size (DAT_006799a0) incremented.
    CHotspot();

    // FUN_00555ea0 (non-deleting) / FUN_00555e30 (deleting, slot 0): FUN_00558de0(this) -- drop
    // the tracker's hover when it points here -- then the first list node holding this is
    // unlinked and freed and the size decremented.
    virtual ~CHotspot();

    // FUN_00555f00 (thiscall, RET 8). With an owner: Event 1 -> owner slot 10 (+0x28),
    // 2 -> slot 11 (+0x2c), 3 -> slot 12 (+0x30), each with (Cookie, Point); any other event
    // does nothing.
    void SendEvent(int event, int const* point);

    CRoomObject* m_Owner;     // +0x04
    unsigned long m_Cookie;   // +0x08 -1 from the ctor
    unsigned char m_Enabled; // +0x0c FindHotspotAt skips a hotspot while it is clear
    unsigned char m_Hovered; // +0x0d set / cleared by the mouse tracking
    unsigned char Pad0E[2];
    Rect m_ScreenRect;        // +0x10 left, top, width, height in pixels
};

// FUN_00556090 (cdecl): among the enabled hotspots whose rectangle holds Point (Point[0] x,
// Point[1] y), the one whose centre is nearest in rectangle-relative units
// ((dx / width)^2 + (dy / height)^2, or 1.0 when width or height is not positive); the first
// one wins a tie. Writes it (or null) to *OutHotspot and returns whether there was one.
bool FindHotspotAt(int const* point, CHotspot** outHotspot);

// FUN_00556200 (cdecl): a WARNING FDUMP (Hotspot.cpp line 0x161) for every hotspot still in
// the list, then whether the list is empty. Caller: the Gameflow shutdown FUN_00558870 (a tail
// jump, so the result reaches GF slot 9's caller, which drops it).
bool ReportLeakedHotspots();
