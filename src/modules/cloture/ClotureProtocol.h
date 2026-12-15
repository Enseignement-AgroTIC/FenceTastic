#pragma once
// Wire format of the virtual-fence messages carried on PRIVATE_APP. Pure C++, no Meshtastic dependency.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace cloture
{

constexpr uint8_t PROTO_MAGIC = 0xC1;
constexpr size_t MAX_MEMBERS = 200;
constexpr size_t MAX_POINTS = 250;
constexpr size_t MAX_CHUNKS = 32; // bounded by the 32-bit missing-chunk bitmap
constexpr size_t CHUNK_DATA = 176;
constexpr size_t MAX_BLOB = MAX_MEMBERS * 4 + MAX_POINTS * 8;
static_assert(MAX_BLOB <= MAX_CHUNKS * CHUNK_DATA, "blob must fit in the chunk bitmap");

enum class MsgType : uint8_t { HEADER = 1, CHUNK = 2, ACK = 3, STATUS = 4, DISCOVER = 5 };

enum class AckResult : uint8_t { APPLIED = 0, MISSING = 1, BAD_CRC = 2, INVALID = 3 };

enum class Zone : uint8_t { NO_POLYGON = 0, NO_FIX = 1, INSIDE = 2, BORDER = 3, OUTSIDE = 4 };

constexpr uint8_t FLAG_BUZZER = 0x01;

struct Header {
    uint32_t troupeauId = 0;
    uint32_t polyVersion = 0;
    uint16_t blobLen = 0;
    uint16_t nMembers = 0;
    uint16_t nPoints = 0;
    uint8_t chunkCount = 0;
    uint8_t chunkSize = CHUNK_DATA;
    uint16_t borderM = 0;
    uint16_t statusIntervalS = 0;
    uint8_t flags = 0;
    uint32_t blobCrc = 0;
};

struct ChunkRef {
    uint32_t troupeauId = 0;
    uint32_t polyVersion = 0;
    uint8_t index = 0;
    const uint8_t *data = nullptr;
    size_t len = 0;
};

struct Ack {
    uint32_t troupeauId = 0;
    uint32_t polyVersion = 0;
    AckResult result = AckResult::APPLIED;
    uint32_t missing = 0;
};

struct Status {
    uint32_t troupeauId = 0;
    uint32_t polyVersion = 0;
    uint16_t numberColar = 0;
    int32_t latI = 0;
    int32_t lonI = 0;
    uint32_t time = 0;
    Zone zone = Zone::NO_POLYGON;
    int16_t distM = 0; // signed distance to the fence: >0 inside, <0 outside
    uint8_t batteryPct = 0xFF;
    uint8_t sats = 0;
    uint8_t flags = 0; // bit0 config mode, bit1 alarm sounding
};

constexpr uint8_t STATUS_FLAG_CONFIG = 0x01;
constexpr uint8_t STATUS_FLAG_ALARM = 0x02;

inline uint32_t crc32(const uint8_t *data, size_t len, uint32_t crc = 0)
{
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

class Writer
{
  public:
    Writer(uint8_t *buf, size_t cap) : buf(buf), cap(cap) {}
    void u8(uint8_t v) { put(&v, 1); }
    void u16(uint16_t v)
    {
        uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)};
        put(b, 2);
    }
    void u32(uint32_t v)
    {
        uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
        put(b, 4);
    }
    void i32(int32_t v) { u32((uint32_t)v); }
    void i16(int16_t v) { u16((uint16_t)v); }
    void put(const uint8_t *p, size_t n)
    {
        if (pos + n > cap) {
            overflow = true;
            return;
        }
        memcpy(buf + pos, p, n);
        pos += n;
    }
    size_t size() const { return overflow ? 0 : pos; }

  private:
    uint8_t *buf;
    size_t cap;
    size_t pos = 0;
    bool overflow = false;
};

class Reader
{
  public:
    Reader(const uint8_t *buf, size_t len) : buf(buf), len(len) {}
    uint8_t u8() { return need(1) ? buf[pos++] : 0; }
    uint16_t u16()
    {
        if (!need(2))
            return 0;
        uint16_t v = buf[pos] | (buf[pos + 1] << 8);
        pos += 2;
        return v;
    }
    uint32_t u32()
    {
        if (!need(4))
            return 0;
        uint32_t v =
            (uint32_t)buf[pos] | ((uint32_t)buf[pos + 1] << 8) | ((uint32_t)buf[pos + 2] << 16) | ((uint32_t)buf[pos + 3] << 24);
        pos += 4;
        return v;
    }
    int32_t i32() { return (int32_t)u32(); }
    int16_t i16() { return (int16_t)u16(); }
    const uint8_t *rest(size_t &n) const
    {
        n = len - pos;
        return buf + pos;
    }
    bool ok() const { return !underflow; }

  private:
    bool need(size_t n)
    {
        if (pos + n > len) {
            underflow = true;
            return false;
        }
        return true;
    }
    const uint8_t *buf;
    size_t len;
    size_t pos = 0;
    bool underflow = false;
};

inline size_t beginMsg(Writer &w, MsgType t)
{
    w.u8(PROTO_MAGIC);
    w.u8((uint8_t)t);
    return w.size();
}

// Returns false unless the payload starts with our magic; sets type.
inline bool peekType(const uint8_t *p, size_t len, MsgType &type)
{
    if (len < 2 || p[0] != PROTO_MAGIC)
        return false;
    type = (MsgType)p[1];
    return true;
}

inline size_t encodeHeader(const Header &h, uint8_t *out, size_t cap)
{
    Writer w(out, cap);
    beginMsg(w, MsgType::HEADER);
    w.u32(h.troupeauId);
    w.u32(h.polyVersion);
    w.u16(h.blobLen);
    w.u16(h.nMembers);
    w.u16(h.nPoints);
    w.u8(h.chunkCount);
    w.u8(h.chunkSize);
    w.u16(h.borderM);
    w.u16(h.statusIntervalS);
    w.u8(h.flags);
    w.u32(h.blobCrc);
    return w.size();
}

inline bool decodeHeader(const uint8_t *p, size_t len, Header &h)
{
    Reader r(p + 2, len < 2 ? 0 : len - 2);
    h.troupeauId = r.u32();
    h.polyVersion = r.u32();
    h.blobLen = r.u16();
    h.nMembers = r.u16();
    h.nPoints = r.u16();
    h.chunkCount = r.u8();
    h.chunkSize = r.u8();
    h.borderM = r.u16();
    h.statusIntervalS = r.u16();
    h.flags = r.u8();
    h.blobCrc = r.u32();
    if (!r.ok() || h.chunkSize == 0 || h.chunkCount == 0 || h.chunkCount > MAX_CHUNKS)
        return false;
    if (h.nMembers == 0 || h.nMembers > MAX_MEMBERS || h.nPoints < 3 || h.nPoints > MAX_POINTS)
        return false;
    if (h.blobLen != h.nMembers * 4u + h.nPoints * 8u)
        return false;
    return (h.blobLen + h.chunkSize - 1) / h.chunkSize == h.chunkCount;
}

inline size_t encodeChunk(uint32_t troupeauId, uint32_t polyVersion, uint8_t index, const uint8_t *data, size_t n, uint8_t *out,
                          size_t cap)
{
    Writer w(out, cap);
    beginMsg(w, MsgType::CHUNK);
    w.u32(troupeauId);
    w.u32(polyVersion);
    w.u8(index);
    w.put(data, n);
    return w.size();
}

inline bool decodeChunk(const uint8_t *p, size_t len, ChunkRef &c)
{
    Reader r(p + 2, len < 2 ? 0 : len - 2);
    c.troupeauId = r.u32();
    c.polyVersion = r.u32();
    c.index = r.u8();
    c.data = r.rest(c.len);
    return r.ok() && c.len > 0;
}

inline size_t encodeAck(const Ack &a, uint8_t *out, size_t cap)
{
    Writer w(out, cap);
    beginMsg(w, MsgType::ACK);
    w.u32(a.troupeauId);
    w.u32(a.polyVersion);
    w.u8((uint8_t)a.result);
    w.u32(a.missing);
    return w.size();
}

inline bool decodeAck(const uint8_t *p, size_t len, Ack &a)
{
    Reader r(p + 2, len < 2 ? 0 : len - 2);
    a.troupeauId = r.u32();
    a.polyVersion = r.u32();
    a.result = (AckResult)r.u8();
    a.missing = r.u32();
    return r.ok();
}

inline size_t encodeStatus(const Status &s, uint8_t *out, size_t cap)
{
    Writer w(out, cap);
    beginMsg(w, MsgType::STATUS);
    w.u32(s.troupeauId);
    w.u32(s.polyVersion);
    w.u16(s.numberColar);
    w.i32(s.latI);
    w.i32(s.lonI);
    w.u32(s.time);
    w.u8((uint8_t)s.zone);
    w.i16(s.distM);
    w.u8(s.batteryPct);
    w.u8(s.sats);
    w.u8(s.flags);
    return w.size();
}

inline bool decodeStatus(const uint8_t *p, size_t len, Status &s)
{
    Reader r(p + 2, len < 2 ? 0 : len - 2);
    s.troupeauId = r.u32();
    s.polyVersion = r.u32();
    s.numberColar = r.u16();
    s.latI = r.i32();
    s.lonI = r.i32();
    s.time = r.u32();
    s.zone = (Zone)r.u8();
    s.distM = r.i16();
    s.batteryPct = r.u8();
    s.sats = r.u8();
    s.flags = r.u8();
    return r.ok();
}

inline size_t encodeDiscover(uint32_t nonce, uint8_t *out, size_t cap)
{
    Writer w(out, cap);
    beginMsg(w, MsgType::DISCOVER);
    w.u32(nonce);
    return w.size();
}

// Blob = members (u32 node numbers) followed by points (i32 lat, i32 lon, 1e-7 degrees).
inline size_t encodeBlob(const uint32_t *members, size_t nMembers, const int32_t *lat, const int32_t *lon, size_t nPoints,
                         uint8_t *out, size_t cap)
{
    Writer w(out, cap);
    for (size_t i = 0; i < nMembers; i++)
        w.u32(members[i]);
    for (size_t i = 0; i < nPoints; i++) {
        w.i32(lat[i]);
        w.i32(lon[i]);
    }
    return w.size();
}

inline bool decodeBlob(const uint8_t *blob, const Header &h, uint32_t *members, int32_t *lat, int32_t *lon)
{
    Reader r(blob, h.blobLen);
    for (size_t i = 0; i < h.nMembers; i++)
        members[i] = r.u32();
    for (size_t i = 0; i < h.nPoints; i++) {
        lat[i] = r.i32();
        lon[i] = r.i32();
    }
    return r.ok();
}

inline uint8_t chunkCountFor(size_t blobLen)
{
    return (uint8_t)((blobLen + CHUNK_DATA - 1) / CHUNK_DATA);
}

inline uint32_t allChunksMask(uint8_t chunkCount)
{
    return chunkCount >= 32 ? 0xFFFFFFFFu : ((1u << chunkCount) - 1u);
}

} // namespace cloture
