// MineCraft-CPP: big-endian protocol byte buffer with VarInt/VarLong/String support
#pragma once
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace mcpp {

class ProtocolError : public std::runtime_error {
public:
    explicit ProtocolError(const std::string& msg) : std::runtime_error(msg) {}
};

class ByteBuffer {
public:
    std::vector<uint8_t> data;
    size_t readPos = 0;

    ByteBuffer() = default;
    explicit ByteBuffer(std::vector<uint8_t> bytes) : data(std::move(bytes)) {}

    // --- size / position ---
    size_t size() const { return data.size(); }
    size_t remaining() const { return readPos < data.size() ? data.size() - readPos : 0; }
    bool empty() const { return data.empty(); }
    void clear() { data.clear(); readPos = 0; }
    void seekRead(size_t pos) {
        if (pos > data.size()) throw ProtocolError("seek past end");
        readPos = pos;
    }

    inline void ensureWritable(size_t n) { data.resize(data.size() + n); }
    void writeRaw(const void* p, size_t n) {
        const uint8_t* b = static_cast<const uint8_t*>(p);
        data.insert(data.end(), b, b + n);
    }
    void readRaw(void* out, size_t n) {
        if (readPos + n > data.size()) throw ProtocolError("read past end");
        std::memcpy(out, data.data() + readPos, n);
        readPos += n;
    }

    std::vector<uint8_t> readBytes(size_t n) {
        if (readPos + n > data.size()) throw ProtocolError("read past end");
        std::vector<uint8_t> v(data.begin() + readPos, data.begin() + readPos + n);
        readPos += n;
        return v;
    }
    const uint8_t* peekRaw(size_t n) {
        if (readPos + n > data.size()) throw ProtocolError("peek past end");
        return data.data() + readPos;
    }

    // --- unsigned / signed fixed width, big endian ---
    uint8_t  readU8()  { uint8_t v;  readRaw(&v, 1); return v; }
    int8_t   readI8()  { return static_cast<int8_t>(readU8()); }
    uint16_t readU16() { uint8_t b[2]; readRaw(b, 2); return uint16_t(b[0] << 8 | b[1]); }
    int16_t  readI16() { return static_cast<int16_t>(readU16()); }
    uint32_t readU32() { uint8_t b[4]; readRaw(b, 4);
                         return uint32_t(b[0]) << 24 | uint32_t(b[1]) << 16 |
                                uint32_t(b[2]) << 8 | uint32_t(b[3]); }
    int32_t  readI32() { return static_cast<int32_t>(readU32()); }
    uint64_t readU64() { uint8_t b[8]; readRaw(b, 8);
                         uint64_t v = 0;
                         for (int i = 0; i < 8; i++) v = v << 8 | b[i];
                         return v; }
    int64_t  readI64() { return static_cast<int64_t>(readU64()); }

    float    readF32() { uint32_t v = readU32(); float f; std::memcpy(&f, &v, 4); return f; }
    double   readF64() { uint64_t v = readU64(); double d; std::memcpy(&d, &v, 8); return d; }

    void writeU8(uint8_t v)  { data.push_back(v); }
    void writeI8(int8_t v)   { writeU8(static_cast<uint8_t>(v)); }
    void writeU16(uint16_t v){ writeU8(uint8_t(v >> 8)); writeU8(uint8_t(v)); }
    void writeI16(int16_t v) { writeU16(static_cast<uint16_t>(v)); }
    void writeU32(uint32_t v){ writeU8(uint8_t(v >> 24)); writeU8(uint8_t(v >> 16));
                               writeU8(uint8_t(v >> 8));  writeU8(uint8_t(v)); }
    void writeI32(int32_t v) { writeU32(static_cast<uint32_t>(v)); }
    void writeU64(uint64_t v){ for (int i = 7; i >= 0; i--) writeU8(uint8_t(v >> (i * 8))); }
    void writeI64(int64_t v) { writeU64(static_cast<uint64_t>(v)); }
    void writeF32(float f)   { uint32_t v; std::memcpy(&v, &f, 4); writeU32(v); }
    void writeF64(double d)  { uint64_t v; std::memcpy(&v, &d, 8); writeU64(v); }

    // --- VarInt / VarLong ---
    int32_t readVarint() {
        uint32_t value = 0;
        int shift = 0;
        for (int i = 0; i < 5; i++) {
            uint8_t b = readU8();
            value |= uint32_t(b & 0x7F) << shift;
            if (!(b & 0x80)) return static_cast<int32_t>(value);
            shift += 7;
        }
        throw ProtocolError("varint too big");
    }
    void writeVarint(int32_t value) {
        uint32_t v = static_cast<uint32_t>(value);
        while (true) {
            if ((v & ~uint32_t(0x7F)) == 0) { writeU8(uint8_t(v)); return; }
            writeU8(uint8_t(v & 0x7F) | 0x80);
            v >>= 7;
        }
    }
    static size_t varintSize(int32_t value) {
        uint32_t v = static_cast<uint32_t>(value);
        size_t n = 1;
        while ((v & ~uint32_t(0x7F)) != 0) { v >>= 7; n++; }
        return n;
    }

    int64_t readVarlong() {
        uint64_t value = 0;
        int shift = 0;
        for (int i = 0; i < 10; i++) {
            uint8_t b = readU8();
            value |= uint64_t(b & 0x7F) << shift;
            if (!(b & 0x80)) return static_cast<int64_t>(value);
            shift += 7;
        }
        throw ProtocolError("varlong too big");
    }
    void writeVarlong(int64_t value) {
        uint64_t v = static_cast<uint64_t>(value);
        while (true) {
            if ((v & ~uint64_t(0x7F)) == 0) { writeU8(uint8_t(v)); return; }
            writeU8(uint8_t(v & 0x7F) | 0x80);
            v >>= 7;
        }
    }

    // --- String (VarInt length + UTF-8) ---
    std::string readString(size_t maxBytes = 32767 * 4) {
        int32_t len = readVarint();
        if (len < 0 || size_t(len) > maxBytes) throw ProtocolError("string too long");
        if (readPos + size_t(len) > data.size()) throw ProtocolError("string past end");
        std::string s(reinterpret_cast<const char*>(data.data() + readPos), size_t(len));
        readPos += size_t(len);
        return s;
    }
    void writeString(const std::string& s) {
        writeVarint(int32_t(s.size()));
        writeRaw(s.data(), s.size());
    }

    // --- Position (x 26 | y 12 | z 26 bits) ---
    struct BlockPos { int32_t x, y, z; };
    BlockPos readPosition() {
        uint64_t v = readU64();
        BlockPos p;
        p.x = int32_t((v >> 38) & 0x3FFFFFF);
        p.y = int32_t((v >> 26) & 0xFFF);
        p.z = int32_t(v & 0x3FFFFFF);
        if (p.x >= (1 << 25)) p.x -= (1 << 26); // sign-extend 26 bits
        if (p.y >= (1 << 11)) p.y -= (1 << 12); // sign-extend 12 bits
        if (p.z >= (1 << 25)) p.z -= (1 << 26);
        return p;
    }
    void writePosition(int32_t x, int32_t y, int32_t z) {
        uint64_t v = (uint64_t(uint32_t(x) & 0x3FFFFFF) << 38) |
                     (uint64_t(uint32_t(y) & 0xFFF) << 26) |
                     (uint64_t(uint32_t(z) & 0x3FFFFFF));
        writeU64(v);
    }

    // peek at current read pos without consuming
    uint8_t peekU8() {
        if (readPos >= data.size()) throw ProtocolError("peek past end");
        return data[readPos];
    }
};

} // namespace mcpp
