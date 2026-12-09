// Archetype::CliVc6Vector: the Visual C++ 6 std::vector header as the client archetype companions
// and the Gf::ObjectProp material list embed it, an allocator cookie byte and then begin, end and
// capacity.
//
// Retail: freelancer.exe, the VC6 std::vector layout inside the Archetype::Cli* classes.

#pragma once

namespace Archetype
{
    // VC6 std::vector empty-allocator shape: 1-byte cookie + 3 pad + begin/end/cap. The
    // companions' material-path list and the list Gf::ObjectProp builds from a PetalDB record
    // both have this shape and both reach ResolveMaterialEntryList.
    template <typename T>
    struct CliVc6Vector
    {
        unsigned char Cookie;
        T* Begin;
        T* End;
        T* Capacity;
    };

    static_assert(sizeof(CliVc6Vector<void*>) == 0x10, "VC6 vector header 0x10");
}
