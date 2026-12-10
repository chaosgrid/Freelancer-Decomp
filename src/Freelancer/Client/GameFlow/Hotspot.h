// Hotspot: a screen rectangle a room object answers the mouse through. Every hotspot lives in
// one global list; FindHotspotAt tells the mouse tracking which enabled one the cursor is over.
//
// Retail: freelancer.exe, Client\supt\Hotspot.cpp.

#pragma once

// Every hotspot lives in one global list: the constructor appends it, the destructor takes it
// out again. The mouse tracking in GF.cpp asks FindHotspotAt which enabled hotspot the cursor is
// over and sends the owner HOTSPOT_EVENT_ENTER, HOTSPOT_EVENT_LEAVE and HOTSPOT_EVENT_CLICK.
//
// The only class derived from it is CCharacterHotspot in CharacterObject.h, whose screen
// rectangle follows the owning CCharacterObject's bounding sphere.

#include "Common/RichText.h"

#include <list>

struct CRoomObject;

// CHotspot::SendEvent's events.
enum HotspotEvent : int
{
    HOTSPOT_EVENT_ENTER = 1,  // CRoomObject::OnHotspotEnter
    HOTSPOT_EVENT_LEAVE = 2,  // CRoomObject::OnHotspotLeave
    HOTSPOT_EVENT_CLICK = 3,  // CRoomObject::OnHotspotClick
};

class CHotspot
{
public:
    // Zeroes the fields (Cookie -1) and appends this to the list.
    CHotspot();

    // Clears the tracker's hover when it points here, then unlinks the first list node holding
    // this.
    virtual ~CHotspot();

    // With an owner: HOTSPOT_EVENT_ENTER calls OnHotspotEnter, HOTSPOT_EVENT_LEAVE
    // OnHotspotLeave and HOTSPOT_EVENT_CLICK OnHotspotClick, each with (Cookie, point); any
    // other event does nothing.
    void SendEvent(int event, int const* point);

    CRoomObject* Owner;
    unsigned long Cookie;   // -1 from the ctor
    unsigned char Enabled; // FindHotspotAt skips a hotspot while it is clear
    unsigned char Hovered; // set / cleared by the mouse tracking
    Rect ScreenRect;        // left, top, width, height in pixels
};

// Among the enabled hotspots whose rectangle holds point (point[0] x,
// point[1] y), the one whose centre is nearest in rectangle-relative units
// ((dx / width)^2 + (dy / height)^2, or 1.0 when width or height is not positive); the first
// one wins a tie. Writes it (or null) to *outHotspot and returns whether there was one.
bool FindHotspotAt(int const* point, CHotspot** outHotspot);

// Writes a warning to the debug log for every hotspot still in the list, then returns whether
// the list is empty. The Gameflow shutdown calls it and drops the result.
bool ReportLeakedHotspots();
