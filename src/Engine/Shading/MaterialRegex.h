// The regular expression compiler and matcher used for the material name and type patterns of
// [MaterialMap] and [BatchedMaterials], in the dialect of Henry Spencer's regexp: a program of
// opcode bytes with two-byte links.
//
// Retail: Shading.dll, the regular expression code.

#pragma once

#include <memory>
#include <vector>

// Opcodes of the compiled program, in the dialect of Henry Spencer's regexp: node = opcode byte
// plus a two-byte big-endian link.
enum RegexOpcode
{
    REGEX_END = 0,       // end of program; the match succeeded
    REGEX_BOL = 1,       // '^'
    REGEX_EOL = 2,       // '$'
    REGEX_ANY = 3,       // '.'
    REGEX_ANY_OF = 4,     // [...]
    REGEX_ANY_BUT = 5,    // [^...]
    REGEX_BRANCH = 6,    // one alternative of '|'
    REGEX_BACK = 7,      // link that points backwards (loops)
    REGEX_EXACTLY = 8,   // literal string
    REGEX_NOTHING = 9,   // empty match
    REGEX_STAR = 10,     // simple operand repeated zero or more times
    REGEX_PLUS = 11,     // simple operand repeated one or more times
    REGEX_WORD_START = 12, // \<
    REGEX_WORD_END = 13,   // \>
    REGEX_OPEN = 20,     // + group number 1..9: start of a capture group
    REGEX_CLOSE = 30,    // + group number 1..9: end of a capture group
};

// First byte of every compiled program.
enum { REGEX_MAGIC = 0x9c };

// Properties of a compiled piece (the Flags out-parameters of the compiler).
enum RegexPieceFlag
{
    REGEX_HAS_WIDTH = 0x1, // matches at least one character
    REGEX_SIMPLE = 0x2,   // a single-character operand, so STAR / PLUS can repeat it
    REGEX_STARTS_PROGRAM = 0x4, // starts with a fixed string or anchor (search hint)
};

// Private Shading regexp program; no retail CRT or container layout crosses a DLL.
class MaterialRegex
{
public:
    static std::unique_ptr<MaterialRegex> Compile(const char* pattern);
    static bool Search(const MaterialRegex* expression, const char* text);

private:
    std::vector<unsigned char> m_Program;
    unsigned char m_StartCharacter = 0;
    bool m_Anchored = false;
    int m_MustOffset = -1;
    int m_MustLength = 0;
};
