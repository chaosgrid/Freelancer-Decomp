// Archetype::CliVc6Vector: the Visual C++ 6 std::vector header as the client archetype companions
// and the Gf::ObjectProp material list embed it, an allocator cookie byte and then begin, end and
// capacity.
//
// Retail: freelancer.exe, the VC6 std::vector layout inside the Archetype::Cli* classes.

#pragma once

namespace Archetype
{
    // VC6 std::vector empty-allocator shape: 1-byte cookie + 3 pad + begin/end/cap. The
    // companions' material-path list (ICliObj +0x20) and the list Gf::ObjectProp builds from a
    // PetalDB record (FUN_00446160) both have this shape and both reach FUN_0041af40.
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
