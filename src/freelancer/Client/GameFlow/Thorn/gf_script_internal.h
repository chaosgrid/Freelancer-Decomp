// Private to gf_script.cpp and gf_script_sequence.cpp: the identity frame both fill in.
//
// Retail: freelancer.exe, Client\Gf\Script.cpp and Client\Gf\ScriptSequence.cpp.

#pragma once

#include "common_csys.h"

namespace
{
    void SetIdentityCsys(Csys& out)
    {
        out.m_Pos = {0.0f, 0.0f, 0.0f};
        int row = 0;
        for (row = 0; row < 3; ++row)
        {
            int col = 0;
            for (col = 0; col < 3; ++col)
                out.m_Orient.e[row][col] = row == col ? 1.0f : 0.0f;
        }
    }
}
