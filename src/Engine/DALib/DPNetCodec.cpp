// zlib deflate/inflate of single network messages for DPNetCodec; the class is declared in
// DPNetCodec.h.
//
// Retail: DALib.dll, class DPNetCodec.

#include "DPNetCodec.h"

// Deflate level 6, zlib 1.1.4.
// Retail: 0x065c1000
DPNetCodec::DPNetCodec()
{
    deflateInit(&m_DeflateStream, Z_DEFAULT_COMPRESSION);
    inflateInit(&m_InflateStream);
}

// Retail: 0x065c1090
DPNetCodec::~DPNetCodec()
{
    deflateEnd(&m_DeflateStream);
    inflateEnd(&m_InflateStream);
}

// Retail: 0x065c10b0
bool DPNetCodec::Compress(const void* input, unsigned int inputSize, void* output, unsigned int outputCapacity)
{
    if (inputSize < 0x20)
        return false;

    m_DeflateStream.next_in = static_cast<Bytef*>((void*)input);
    m_DeflateStream.avail_in = inputSize;
    m_DeflateStream.next_out = static_cast<Bytef*>(output);
    m_DeflateStream.avail_out = outputCapacity;
    const int result = deflate(&m_DeflateStream, Z_FINISH);
    m_LastCompressedSize = m_DeflateStream.total_out;
    deflateReset(&m_DeflateStream);
    return result == Z_STREAM_END;
}

// Retail: 0x065c1110
bool DPNetCodec::Decompress(const void* input, unsigned int inputSize, void* output, unsigned int outputCapacity)
{
    m_InflateStream.next_in = static_cast<Bytef*>((void*)input);
    m_InflateStream.avail_in = inputSize;
    m_InflateStream.next_out = static_cast<Bytef*>(output);
    m_InflateStream.avail_out = outputCapacity;
    const int result = inflate(&m_InflateStream, Z_FINISH);
    m_LastDecompressedSize = m_InflateStream.total_out;
    inflateReset(&m_InflateStream);
    return result == Z_STREAM_END;
}
