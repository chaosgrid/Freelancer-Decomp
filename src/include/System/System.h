// ISystemContainer: the aggregate that loads and initializes the components of the System section
// of freelancer.ini.
//
// The Shutdown slot is also ISystemComponent::Shutdown on the shared vtable.
//
// Retail: system.dll, ISystemContainer.

#pragma once

#include "DACOM/DACOM.h"

// Aggregate that loads and initializes the components in the System profile section.
struct ISystemContainer : IAggregateComponent
{
    // +0x10 is also ISystemComponent::Shutdown on the shared vtable (src/Engine/System/SystemContainer.cpp).
    virtual Genresult DACOM_API Shutdown() = 0;
    virtual Genresult DACOM_API LoadSystemComponents() = 0;
    virtual Genresult DACOM_API UnloadSystemComponents() = 0;
    virtual Genresult DACOM_API AddComponent(ComponentDesc* desc) = 0;
};
