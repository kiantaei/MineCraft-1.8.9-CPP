#include "zlib.h"

extern "C" {
#include "../../third_party/puff.h"
}

namespace mcpp {

bool zlibInflate(const uint8_t* src, size_t srcLen, std::vector<uint8_t>& out) {
    if (!src || srcLen < 3) return false;
    // puff() inflates a raw DEFLATE stream: verify and skip the 2-byte zlib header
    uint8_t cmf = src[0], flg = src[1];
    if ((cmf & 0x0F) != 8 || ((cmf << 8) + flg) % 31 != 0) return false;
    if (flg & 0x20) return false; // FDICT not used by Minecraft
    src += 2;
    srcLen -= 2;

    unsigned long destCap = srcLen * 8;
    if (destCap < 65536) destCap = 65536;
    for (int attempt = 0; attempt < 20; attempt++) {
        out.resize(destCap);
        unsigned long destLen = destCap;
        unsigned long sourceLen = srcLen;
        int rc = puff(out.data(), &destLen, src, &sourceLen);
        if (rc == 0) {
            out.resize(destLen);
            return true;
        }
        if (rc == -5) { // output space exhausted: retry with a bigger buffer
            destCap *= 2;
            continue;
        }
        return false;
    }
    return false;
}

} // namespace mcpp
