// ICliObjFactory: the contract between freelancer.exe and Common.dll for the client companion
// objects of archetypes.
//
// Common.dll's data startup and the archetype loaders receive a factory pointer and call Create
// for every archetype that gets a client companion; the server passes null. The factory, its
// ICliObj companions and the MaterialLib cache are freelancer.exe code (Client\cmn\MaterialLib.cpp
// in the original) and live in src/Freelancer/Client/Common/CliArch.{h,cpp}; Common.dll exports
// none of them.
//
// Retail: Common.dll, Archetype::ICliObjFactory; implemented in freelancer.exe.

#pragma once

#include "Exports.h"

#include "Archetype.h"

namespace Archetype
{
    // Create makes the client companion of an archetype of type typeID.
    struct ICliObjFactory
    {
        virtual void Create(int typeID, ICliObj** out) = 0;
    };
}
