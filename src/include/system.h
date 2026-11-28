// ISystemContainer: the aggregate that loads and initializes the components of the System section
// of freelancer.ini.
//
// The Shutdown slot is also ISystemComponent::Shutdown on the shared vtable.
//
// Retail: system.dll, ISystemContainer.

#pragma once

#include "dacom.h"

// Aggregate that loads and initializes the components in the System profile section.
struct ISystemContainer : IAggregateComponent
{
    // +0x10 is also ISystemComponent::Shutdown on the shared vtable (src/system/system.cpp).
    virtual GENRESULT DACOM_API Shutdown() = 0;                  // +0x10
    virtual GENRESULT DACOM_API LoadSystemComponents() = 0;      // +0x14
    virtual GENRESULT DACOM_API UnloadSystemComponents() = 0;    // +0x18
    virtual GENRESULT DACOM_API AddComponent(AGGDESC* Desc) = 0; // +0x1C
};
