// Compression codec for network messages: independent reusable zlib deflate and inflate
// streams, one single-shot call per message. Messages under 0x20 bytes are not compressed.
//
// Retail: DALib.dll, class CDPNetCodec.

#pragma once

#include <zlib.h>

// Independent reusable deflate/inflate streams; each operation resets its stream.
class CDPNetCodec
{
public:
    CDPNetCodec();
    ~CDPNetCodec();

    // Retail FUN_065c10b0: single-shot deflate. Returns false for inputSize < 0x20 (too small to
    // bother compressing).
    bool Compress(const void* input, unsigned int inputSize, void* output, unsigned int outputCapacity);
    // Retail FUN_065c1110: single-shot inflate.
    bool Decompress(const void* input, unsigned int inputSize, void* output, unsigned int outputCapacity);

    unsigned long GetLastCompressedSize() const { return m_LastCompressedSize; }
    unsigned long GetLastDecompressedSize() const { return m_LastDecompressedSize; }

private:
    z_stream m_DeflateStream{};
    z_stream m_InflateStream{};
    unsigned long m_LastCompressedSize = 0;
    unsigned long m_LastDecompressedSize = 0;
};
