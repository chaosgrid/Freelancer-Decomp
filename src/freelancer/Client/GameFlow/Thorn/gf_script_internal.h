// Private to gf_script.cpp and gf_script_sequence.cpp: the identity frame both fill in.
//
// Retail: freelancer.exe, Client\Gf\Script.cpp and Client\Gf\ScriptSequence.cpp.

#pragma once

#include "common_csys.h"

namespace
{
    void SetIdentityCsys(Csys& Out)
    {
        Out.Pos.x = 0.0f;
        Out.Pos.y = 0.0f;
        Out.Pos.z = 0.0f;
        int Row = 0;
        for (Row = 0; Row < 3; ++Row)
        {
            int Col = 0;
            for (Col = 0; Col < 3; ++Col)
                Out.Orient.E[Row][Col] = Row == Col ? 1.0f : 0.0f;
        }
    }
}
