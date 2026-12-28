// src/Hxv4Archive.cpp — Pure C++20 implementation of Hxv4 XChaCha20-Poly1305, SipHash-2-4, BLAKE2s-256, DripValue VM & 4-layer XOR filter
#include "Hxv4Archive.h"
#include "Hxv4EmbeddedMaidKyouiku.h"

#include <zlib.h>

#include <algorithm>
#include <cstring>

namespace krkr::hxv4 {

namespace {

// ---------------------------------------------------------------------------
// Little-endian & Big-endian readers
// ---------------------------------------------------------------------------
inline uint32_t LoadLE32(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
        (static_cast<uint32_t>(p[2]) << 16) |
        (static_cast<uint32_t>(p[3]) << 24);
}

inline uint64_t LoadLE64(const uint8_t *p) {
    return static_cast<uint64_t>(LoadLE32(p)) |
        (static_cast<uint64_t>(LoadLE32(p + 4)) << 32);
}

inline void StoreLE32(uint8_t *p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

inline void StoreLE64(uint8_t *p, uint64_t v) {
    StoreLE32(p, static_cast<uint32_t>(v & 0xFFFFFFFFu));
    StoreLE32(p + 4, static_cast<uint32_t>(v >> 32));
}

inline uint32_t RotL32(uint32_t v, int c) { return (v << c) | (v >> (32 - c)); }
inline uint32_t RotR32(uint32_t v, int c) { return (v >> c) | (v << (32 - c)); }
inline uint64_t RotL64(uint64_t v, int c) { return (v << c) | (v >> (64 - c)); }

// ---------------------------------------------------------------------------
// ChaCha20 + HChaCha20 (XChaCha20)
// ---------------------------------------------------------------------------
inline void QuarterRound(uint32_t &a, uint32_t &b, uint32_t &c, uint32_t &d) {
    a += b; d ^= a; d = RotL32(d, 16);
    c += d; b ^= c; b = RotL32(b, 12);
    a += b; d ^= a; d = RotL32(d, 8);
    c += d; b ^= c; b = RotL32(b, 7);
}

void HChaCha20(const uint8_t key[32], const uint8_t nonce16[16],
               uint8_t out_subkey[32]) {
    uint32_t st[16] = {
        0x61707865u, 0x3320646eu, 0x79622d32u, 0x6b206574u,
        LoadLE32(key + 0), LoadLE32(key + 4), LoadLE32(key + 8), LoadLE32(key + 12),
        LoadLE32(key + 16), LoadLE32(key + 20), LoadLE32(key + 24), LoadLE32(key + 28),
        LoadLE32(nonce16 + 0), LoadLE32(nonce16 + 4), LoadLE32(nonce16 + 8), LoadLE32(nonce16 + 12),
    };
    for(int i = 0; i < 10; ++i) {
        QuarterRound(st[0], st[4], st[8], st[12]);
        QuarterRound(st[1], st[5], st[9], st[13]);
        QuarterRound(st[2], st[6], st[10], st[14]);
        QuarterRound(st[3], st[7], st[11], st[15]);
        QuarterRound(st[0], st[5], st[10], st[15]);
        QuarterRound(st[1], st[6], st[11], st[12]);
        QuarterRound(st[2], st[7], st[8], st[13]);
        QuarterRound(st[3], st[4], st[9], st[14]);
    }
    StoreLE32(out_subkey + 0, st[0]);
    StoreLE32(out_subkey + 4, st[1]);
    StoreLE32(out_subkey + 8, st[2]);
    StoreLE32(out_subkey + 12, st[3]);
    StoreLE32(out_subkey + 16, st[12]);
    StoreLE32(out_subkey + 20, st[13]);
    StoreLE32(out_subkey + 24, st[14]);
    StoreLE32(out_subkey + 28, st[15]);
}

void ChaCha20Block(const uint8_t key[32], uint32_t counter,
                   const uint8_t nonce12[12], uint8_t out[64]) {
    uint32_t init[16] = {
        0x61707865u, 0x3320646eu, 0x79622d32u, 0x6b206574u,
        LoadLE32(key + 0), LoadLE32(key + 4), LoadLE32(key + 8), LoadLE32(key + 12),
        LoadLE32(key + 16), LoadLE32(key + 20), LoadLE32(key + 24), LoadLE32(key + 28),
        counter, LoadLE32(nonce12 + 0), LoadLE32(nonce12 + 4), LoadLE32(nonce12 + 8),
    };
    uint32_t st[16];
    std::memcpy(st, init, sizeof(st));
    for(int i = 0; i < 10; ++i) {
        QuarterRound(st[0], st[4], st[8], st[12]);
        QuarterRound(st[1], st[5], st[9], st[13]);
        QuarterRound(st[2], st[6], st[10], st[14]);
        QuarterRound(st[3], st[7], st[11], st[15]);
        QuarterRound(st[0], st[5], st[10], st[15]);
        QuarterRound(st[1], st[6], st[11], st[12]);
        QuarterRound(st[2], st[7], st[8], st[13]);
        QuarterRound(st[3], st[4], st[9], st[14]);
    }
    for(int i = 0; i < 16; ++i) {
        StoreLE32(out + i * 4, st[i] + init[i]);
    }
}

// ---------------------------------------------------------------------------
// Poly1305 (RFC 8439, Donna 26-bit limb arithmetic — portable 64-bit math)
// ---------------------------------------------------------------------------
class Poly1305 {
public:
    explicit Poly1305(const uint8_t key[32]) {
        r0_ = (LoadLE32(key + 0)) & 0x3ffffffu;
        r1_ = (LoadLE32(key + 3) >> 2) & 0x3ffff03u;
        r2_ = (LoadLE32(key + 6) >> 4) & 0x3ffc0ffu;
        r3_ = (LoadLE32(key + 9) >> 6) & 0x3f03fffu;
        r4_ = (LoadLE32(key + 12) >> 8) & 0x00fffffu;
        s1_ = r1_ * 5;
        s2_ = r2_ * 5;
        s3_ = r3_ * 5;
        s4_ = r4_ * 5;
        pad_[0] = LoadLE32(key + 16);
        pad_[1] = LoadLE32(key + 20);
        pad_[2] = LoadLE32(key + 24);
        pad_[3] = LoadLE32(key + 28);
    }

    void Update(const uint8_t *data, size_t len) {
        if(leftover_ > 0) {
            size_t want = std::min(len, size_t(16) - leftover_);
            std::memcpy(buf_ + leftover_, data, want);
            leftover_ += want;
            data += want;
            len -= want;
            if(leftover_ == 16) {
                ProcessBlock(buf_, false);
                leftover_ = 0;
            }
        }
        while(len >= 16) {
            ProcessBlock(data, false);
            data += 16;
            len -= 16;
        }
        if(len > 0) {
            std::memcpy(buf_, data, len);
            leftover_ = len;
        }
    }

    void Finish(uint8_t mac[16]) {
        if(leftover_ > 0) {
            buf_[leftover_] = 1;
            for(size_t i = leftover_ + 1; i < 16; ++i)
                buf_[i] = 0;
            ProcessBlock(buf_, true);
        }

        uint32_t h0 = h_[0], h1 = h_[1], h2 = h_[2], h3 = h_[3], h4 = h_[4];
        uint32_t c;
        c = h1 >> 26; h1 &= 0x3ffffffu;
        h2 += c; c = h2 >> 26; h2 &= 0x3ffffffu;
        h3 += c; c = h3 >> 26; h3 &= 0x3ffffffu;
        h4 += c; c = h4 >> 26; h4 &= 0x3ffffffu;
        h0 += c * 5; c = h0 >> 26; h0 &= 0x3ffffffu;
        h1 += c;

        uint32_t g0 = h0 + 5; c = g0 >> 26; g0 &= 0x3ffffffu;
        uint32_t g1 = h1 + c; c = g1 >> 26; g1 &= 0x3ffffffu;
        uint32_t g2 = h2 + c; c = g2 >> 26; g2 &= 0x3ffffffu;
        uint32_t g3 = h3 + c; c = g3 >> 26; g3 &= 0x3ffffffu;
        uint32_t g4 = h4 + c - (1u << 26);

        uint32_t mask = (g4 >> 31) - 1u;
        g0 &= mask; g1 &= mask; g2 &= mask; g3 &= mask; g4 &= mask;
        mask = ~mask;
        h0 = (h0 & mask) | g0;
        h1 = (h1 & mask) | g1;
        h2 = (h2 & mask) | g2;
        h3 = (h3 & mask) | g3;
        h4 = (h4 & mask) | g4;

        h0 = (h0) | (h1 << 26);
        h1 = (h1 >> 6) | (h2 << 20);
        h2 = (h2 >> 12) | (h3 << 14);
        h3 = (h3 >> 18) | (h4 << 8);

        uint64_t f;
        f = static_cast<uint64_t>(h0) + pad_[0]; h0 = static_cast<uint32_t>(f);
        f = static_cast<uint64_t>(h1) + pad_[1] + (f >> 32); h1 = static_cast<uint32_t>(f);
        f = static_cast<uint64_t>(h2) + pad_[2] + (f >> 32); h2 = static_cast<uint32_t>(f);
        f = static_cast<uint64_t>(h3) + pad_[3] + (f >> 32); h3 = static_cast<uint32_t>(f);

        StoreLE32(mac + 0, h0);
        StoreLE32(mac + 4, h1);
        StoreLE32(mac + 8, h2);
        StoreLE32(mac + 12, h3);
    }

private:
    void ProcessBlock(const uint8_t m[16], bool is_final) {
        const uint32_t hibit = is_final ? 0u : (1u << 24);
        uint32_t h0 = h_[0] + (LoadLE32(m + 0) & 0x3ffffffu);
        uint32_t h1 = h_[1] + ((LoadLE32(m + 3) >> 2) & 0x3ffffffu);
        uint32_t h2 = h_[2] + ((LoadLE32(m + 6) >> 4) & 0x3ffffffu);
        uint32_t h3 = h_[3] + ((LoadLE32(m + 9) >> 6) & 0x3ffffffu);
        uint32_t h4 = h_[4] + ((LoadLE32(m + 12) >> 8) | hibit);

        uint64_t d0 = uint64_t(h0) * r0_ + uint64_t(h1) * s4_ + uint64_t(h2) * s3_ + uint64_t(h3) * s2_ + uint64_t(h4) * s1_;
        uint64_t d1 = uint64_t(h0) * r1_ + uint64_t(h1) * r0_ + uint64_t(h2) * s4_ + uint64_t(h3) * s3_ + uint64_t(h4) * s2_;
        uint64_t d2 = uint64_t(h0) * r2_ + uint64_t(h1) * r1_ + uint64_t(h2) * r0_ + uint64_t(h3) * s4_ + uint64_t(h4) * s3_;
        uint64_t d3 = uint64_t(h0) * r3_ + uint64_t(h1) * r2_ + uint64_t(h2) * r1_ + uint64_t(h3) * r0_ + uint64_t(h4) * s4_;
        uint64_t d4 = uint64_t(h0) * r4_ + uint64_t(h1) * r3_ + uint64_t(h2) * r2_ + uint64_t(h3) * r1_ + uint64_t(h4) * r0_;

        uint32_t c;
        c = static_cast<uint32_t>(d0 >> 26); h0 = static_cast<uint32_t>(d0) & 0x3ffffffu;
        d1 += c; c = static_cast<uint32_t>(d1 >> 26); h1 = static_cast<uint32_t>(d1) & 0x3ffffffu;
        d2 += c; c = static_cast<uint32_t>(d2 >> 26); h2 = static_cast<uint32_t>(d2) & 0x3ffffffu;
        d3 += c; c = static_cast<uint32_t>(d3 >> 26); h3 = static_cast<uint32_t>(d3) & 0x3ffffffu;
        d4 += c; c = static_cast<uint32_t>(d4 >> 26); h4 = static_cast<uint32_t>(d4) & 0x3ffffffu;
        h0 += c * 5; c = h0 >> 26; h0 &= 0x3ffffffu;
        h1 += c;

        h_[0] = h0; h_[1] = h1; h_[2] = h2; h_[3] = h3; h_[4] = h4;
    }

    uint32_t r0_ = 0, r1_ = 0, r2_ = 0, r3_ = 0, r4_ = 0;
    uint32_t s1_ = 0, s2_ = 0, s3_ = 0, s4_ = 0;
    uint32_t h_[5] = {};
    uint32_t pad_[4] = {};
    uint8_t buf_[16] = {};
    size_t leftover_ = 0;
};

// ---------------------------------------------------------------------------
// SipHash-2-4 helper
// ---------------------------------------------------------------------------
inline void SipRound(uint64_t &v0, uint64_t &v1, uint64_t &v2, uint64_t &v3) {
    v0 += v1; v1 = RotL64(v1, 13); v1 ^= v0; v0 = RotL64(v0, 32);
    v2 += v3; v3 = RotL64(v3, 16); v3 ^= v2;
    v0 += v3; v3 = RotL64(v3, 21); v3 ^= v0;
    v2 += v1; v1 = RotL64(v1, 17); v1 ^= v2; v2 = RotL64(v2, 32);
}

// ---------------------------------------------------------------------------
// BLAKE2s-256 (RFC 7693)
// ---------------------------------------------------------------------------
constexpr uint32_t kBlake2sIV[8] = {
    0x6A09E667u, 0xBB67AE85u, 0x3C6EF372u, 0xA54FF53Au,
    0x510E527Fu, 0x9B05688Cu, 0x1F83D9ABu, 0x5BE0CD19u,
};

constexpr uint8_t kBlake2sSigma[10][16] = {
    { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 },
    { 14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3 },
    { 11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4 },
    { 7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8 },
    { 9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13 },
    { 2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9 },
    { 12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11 },
    { 13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10 },
    { 6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5 },
    { 10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0 },
};

inline void Blake2sG(uint32_t v[16], int a, int b, int c, int d,
                     uint32_t x, uint32_t y) {
    v[a] = v[a] + v[b] + x;
    v[d] = RotR32(v[d] ^ v[a], 16);
    v[c] = v[c] + v[d];
    v[b] = RotR32(v[b] ^ v[c], 12);
    v[a] = v[a] + v[b] + y;
    v[d] = RotR32(v[d] ^ v[a], 8);
    v[c] = v[c] + v[d];
    v[b] = RotR32(v[b] ^ v[c], 7);
}

void Blake2sCompress(uint32_t h[8], const uint8_t block[64], uint64_t t,
                     bool last) {
    uint32_t m[16];
    for(int i = 0; i < 16; ++i)
        m[i] = LoadLE32(block + i * 4);
    uint32_t v[16];
    for(int i = 0; i < 8; ++i) {
        v[i] = h[i];
        v[i + 8] = kBlake2sIV[i];
    }
    v[12] ^= static_cast<uint32_t>(t & 0xFFFFFFFFu);
    v[13] ^= static_cast<uint32_t>(t >> 32);
    if(last)
        v[14] = ~v[14];

    for(int r = 0; r < 10; ++r) {
        const uint8_t *s = kBlake2sSigma[r];
        Blake2sG(v, 0, 4, 8, 12, m[s[0]], m[s[1]]);
        Blake2sG(v, 1, 5, 9, 13, m[s[2]], m[s[3]]);
        Blake2sG(v, 2, 6, 10, 14, m[s[4]], m[s[5]]);
        Blake2sG(v, 3, 7, 11, 15, m[s[6]], m[s[7]]);
        Blake2sG(v, 0, 5, 10, 15, m[s[8]], m[s[9]]);
        Blake2sG(v, 1, 6, 11, 12, m[s[10]], m[s[11]]);
        Blake2sG(v, 2, 7, 8, 13, m[s[12]], m[s[13]]);
        Blake2sG(v, 3, 4, 9, 14, m[s[14]], m[s[15]]);
    }
    for(int i = 0; i < 8; ++i)
        h[i] ^= v[i] ^ v[i + 8];
}

// ---------------------------------------------------------------------------
// DripValue VM opcodes (RVA identifiers from bootstrap.dll)
// ---------------------------------------------------------------------------
constexpr uint32_t kDripOpStop = 0x51D90u;
constexpr uint32_t kDripOpAddImm = 0x17C50u;
constexpr uint32_t kDripOpRecurse = 0x17C60u;
constexpr uint32_t kDripOpAddScratch = 0x17CB0u;
constexpr uint32_t kDripOpMulScratch = 0x17CD0u;
constexpr uint32_t kDripOpScratchMinusResult = 0x17CF0u;
constexpr uint32_t kDripOpShlScratch = 0x17D10u;
constexpr uint32_t kDripOpShrScratch = 0x17D30u;
constexpr uint32_t kDripOpSubScratch = 0x17D50u;
constexpr uint32_t kDripOpBitShuffle = 0x17D70u;
constexpr uint32_t kDripOpSetImm = 0x17DA0u;
constexpr uint32_t kDripOpSetSeed = 0x17DB0u;
constexpr uint32_t kDripOpDec = 0x17DD0u;
constexpr uint32_t kDripOpInc = 0x17DE0u;
constexpr uint32_t kDripOpNeg = 0x17DF0u;
constexpr uint32_t kDripOpNot = 0x17E00u;
constexpr uint32_t kDripOpTableImm = 0x17E10u;
constexpr uint32_t kDripOpTableMasked = 0x17E30u;
constexpr uint32_t kDripOpSubImm = 0x17E50u;
constexpr uint32_t kDripOpStoreScratch = 0x17E60u;
constexpr uint32_t kDripOpXorImm = 0x17E80u;

// ---------------------------------------------------------------------------
// Big-endian TJS binary Variant reader for Hxv4 table
// ---------------------------------------------------------------------------
class TjsBinReader {
public:
    TjsBinReader(const uint8_t *data, size_t size) : data_(data), size_(size) {}

    bool ReadBytes(uint8_t *out, size_t n) {
        if(pos_ + n > size_)
            return false;
        std::memcpy(out, data_ + pos_, n);
        pos_ += n;
        return true;
    }

    bool ReadU8(uint8_t &v) { return ReadBytes(&v, 1); }

    bool ReadBE32(int32_t &v) {
        uint8_t b[4];
        if(!ReadBytes(b, 4))
            return false;
        uint32_t u = (uint32_t(b[0]) << 24) | (uint32_t(b[1]) << 16) |
            (uint32_t(b[2]) << 8) | uint32_t(b[3]);
        v = static_cast<int32_t>(u);
        return true;
    }

    bool ReadBE64(int64_t &v) {
        uint8_t b[8];
        if(!ReadBytes(b, 8))
            return false;
        uint64_t u = (uint64_t(b[0]) << 56) | (uint64_t(b[1]) << 48) |
            (uint64_t(b[2]) << 40) | (uint64_t(b[3]) << 32) |
            (uint64_t(b[4]) << 24) | (uint64_t(b[5]) << 16) |
            (uint64_t(b[6]) << 8) | uint64_t(b[7]);
        v = static_cast<int64_t>(u);
        return true;
    }

    bool ReadOctet(std::vector<uint8_t> &out) {
        uint8_t tag = 0;
        if(!ReadU8(tag) || static_cast<int8_t>(tag) != 3)
            return false;
        int32_t len = 0;
        if(!ReadBE32(len) || len < 0 || pos_ + static_cast<size_t>(len) > size_)
            return false;
        out.assign(data_ + pos_, data_ + pos_ + len);
        pos_ += static_cast<size_t>(len);
        return true;
    }

    bool ReadInt64Tag(int64_t &out) {
        uint8_t tag = 0;
        if(!ReadU8(tag) || static_cast<int8_t>(tag) != 4)
            return false;
        return ReadBE64(out);
    }

    bool ReadArrayHeader(int32_t &count) {
        uint8_t tag = 0;
        if(!ReadU8(tag) || static_cast<int8_t>(tag) != -127)
            return false;
        if(!ReadBE32(count) || count < 0)
            return false;
        return true;
    }

private:
    const uint8_t *data_;
    size_t size_;
    size_t pos_ = 0;
};

std::vector<uint8_t> EncodeUtf16LE(std::u16string_view a,
                                   std::u16string_view b) {
    std::vector<uint8_t> out;
    out.reserve((a.size() + b.size()) * 2);
    for(char16_t ch : a) {
        out.push_back(static_cast<uint8_t>(ch & 0xFFu));
        out.push_back(static_cast<uint8_t>((ch >> 8) & 0xFFu));
    }
    for(char16_t ch : b) {
        out.push_back(static_cast<uint8_t>(ch & 0xFFu));
        out.push_back(static_cast<uint8_t>((ch >> 8) & 0xFFu));
    }
    return out;
}

} // namespace

// ---------------------------------------------------------------------------
// Public Crypto API
// ---------------------------------------------------------------------------
bool XChaCha20Poly1305Decrypt(const uint8_t key[32], const uint8_t nonce[24],
                              const uint8_t tag[16], const uint8_t *ciphertext,
                              size_t len, std::vector<uint8_t> &plaintext_out) {
    uint8_t subkey[32];
    HChaCha20(key, nonce, subkey);

    uint8_t nonce12[12] = { 0, 0, 0, 0 };
    std::memcpy(nonce12 + 4, nonce + 16, 8);

    // Block 0 -> Poly1305 one-time key (first 32 bytes)
    uint8_t poly_block[64];
    ChaCha20Block(subkey, 0, nonce12, poly_block);

    Poly1305 poly(poly_block);
    // Empty AAD -> ciphertext -> zero-pad to 16-byte boundary -> lengths (0, len)
    if(len > 0) {
        poly.Update(ciphertext, len);
        size_t pad = (16 - (len % 16)) % 16;
        if(pad > 0) {
            static constexpr uint8_t kZeros[16] = {};
            poly.Update(kZeros, pad);
        }
    }
    uint8_t lens[16] = {};
    StoreLE64(lens + 0, 0);
    StoreLE64(lens + 8, static_cast<uint64_t>(len));
    poly.Update(lens, 16);

    uint8_t computed_tag[16];
    poly.Finish(computed_tag);

    uint8_t diff = 0;
    for(int i = 0; i < 16; ++i)
        diff |= static_cast<uint8_t>(computed_tag[i] ^ tag[i]);
    if(diff != 0)
        return false;

    plaintext_out.resize(len);
    uint32_t counter = 1;
    size_t offset = 0;
    uint8_t ks[64];
    while(offset < len) {
        ChaCha20Block(subkey, counter++, nonce12, ks);
        size_t chunk = std::min(size_t(64), len - offset);
        for(size_t i = 0; i < chunk; ++i)
            plaintext_out[offset + i] = ciphertext[offset + i] ^ ks[i];
        offset += chunk;
    }
    return true;
}

uint64_t SipHash24U64(const uint8_t *data, size_t len, const uint8_t key[16]) {
    uint64_t k0 = LoadLE64(key);
    uint64_t k1 = LoadLE64(key + 8);
    uint64_t v0 = k0 ^ 0x736f6d6570736575ULL;
    uint64_t v1 = k1 ^ 0x646f72616e646f6dULL;
    uint64_t v2 = k0 ^ 0x6c7967656e657261ULL;
    uint64_t v3 = k1 ^ 0x7465646279746573ULL;

    size_t end = len - (len % 8);
    for(size_t off = 0; off < end; off += 8) {
        uint64_t m = LoadLE64(data + off);
        v3 ^= m;
        SipRound(v0, v1, v2, v3);
        SipRound(v0, v1, v2, v3);
        v0 ^= m;
    }

    uint64_t b = static_cast<uint64_t>(len) << 56;
    for(size_t i = 0; i < len - end; ++i)
        b |= static_cast<uint64_t>(data[end + i]) << (8 * i);

    v3 ^= b;
    SipRound(v0, v1, v2, v3);
    SipRound(v0, v1, v2, v3);
    v0 ^= b;
    v2 ^= 0xFFULL;
    for(int i = 0; i < 4; ++i)
        SipRound(v0, v1, v2, v3);
    return v0 ^ v1 ^ v2 ^ v3;
}

std::array<uint8_t, 32> Blake2s256(const uint8_t *data, size_t len) {
    uint32_t h[8];
    for(int i = 0; i < 8; ++i)
        h[i] = kBlake2sIV[i];
    h[0] ^= 0x01010020u; // fanout=1, depth=1, digest_len=32, key_len=0

    uint64_t t = 0;
    size_t off = 0;
    while(len - off > 64) {
        t += 64;
        Blake2sCompress(h, data + off, t, false);
        off += 64;
    }
    uint8_t last_block[64] = {};
    size_t rem = len - off;
    if(rem > 0)
        std::memcpy(last_block, data + off, rem);
    t += rem;
    Blake2sCompress(h, last_block, t, true);

    std::array<uint8_t, 32> out{};
    for(int i = 0; i < 8; ++i)
        StoreLE32(out.data() + i * 4, h[i]);
    return out;
}

uint64_t ComputeHxv4PathHash(std::u16string_view dir_lower_with_slash,
                             std::u16string_view extra) {
    auto bytes = EncodeUtf16LE(dir_lower_with_slash, extra);
    static constexpr uint8_t kZeroKey[16] = {};
    return SipHash24U64(bytes.data(), bytes.size(), kZeroKey);
}

std::array<uint8_t, 32> ComputeHxv4FileHash(std::u16string_view file_lower,
                                            std::u16string_view extra) {
    auto bytes = EncodeUtf16LE(file_lower, extra);
    return Blake2s256(bytes.data(), bytes.size());
}

// ---------------------------------------------------------------------------
// FilterRuntimeState
// ---------------------------------------------------------------------------
FilterBoundary FilterRuntimeState::InitBoundary(uint64_t value, bool null_mode) {
    FilterBoundary b{};
    b.pos0 = static_cast<uint32_t>((value >> 48) & 0xFFFFu);
    b.pos1 = static_cast<uint32_t>((value >> 32) & 0xFFFFu);
    if(b.pos0 == b.pos1)
        b.pos1 += 1;

    uint8_t key_byte = static_cast<uint8_t>(value & 0xFFu);
    b.byte0 = static_cast<uint8_t>((value >> 8) & 0xFFu);
    b.byte1 = static_cast<uint8_t>((value >> 16) & 0xFFu);
    if(key_byte == 0)
        key_byte = null_mode ? 0u : 0xA5u;
    b.key = static_cast<uint32_t>(key_byte) * 0x01010101u;
    if(null_mode) {
        b.byte0 = 0;
        b.byte1 = 0;
    }
    return b;
}

FilterRuntimeState::FilterRuntimeState(const std::array<uint8_t, 48> &seed_state) {
    const bool null_mode = seed_state[45] != 0;
    boundary0_ = InitBoundary(LoadLE64(seed_state.data() + 0), null_mode);
    boundary1_ = InitBoundary(LoadLE64(seed_state.data() + 8), null_mode);
    split_offset_ = LoadLE64(seed_state.data() + 16);
    has_bulk_ = seed_state[44] != 0;
    if(has_bulk_)
        std::memcpy(bulk_key_.data(), seed_state.data() + 24, 16);
    active_ = true;
}

void FilterRuntimeState::ApplyBoundary(uint8_t *data,
                                       const FilterBoundary &boundary,
                                       uint64_t chunk_start,
                                       size_t buffer_start, size_t size) {
    if(size == 0)
        return;
    // Layer 3: rotated dword key XOR (note all 4 bytes of key are identical key_byte)
    const uint32_t key = boundary.key;
    for(size_t i = 0; i < size; ++i) {
        const uint32_t shift = static_cast<uint32_t>((chunk_start + i) & 3u) * 8u;
        data[buffer_start + i] ^= static_cast<uint8_t>((key >> shift) & 0xFFu);
    }
    // Layer 4: boundary byte XOR at pos0 and pos1
    if(boundary.byte0 != 0 && chunk_start <= boundary.pos0 &&
       boundary.pos0 < chunk_start + size) {
        data[buffer_start + (boundary.pos0 - chunk_start)] ^= boundary.byte0;
    }
    if(boundary.byte1 != 0 && chunk_start <= boundary.pos1 &&
       boundary.pos1 < chunk_start + size) {
        data[buffer_start + (boundary.pos1 - chunk_start)] ^= boundary.byte1;
    }
}

void FilterRuntimeState::Apply(uint8_t *data, uint64_t offset,
                               size_t size) const {
    if(!active_ || size == 0)
        return;
    const uint64_t end = offset + size;

    // Layer 1: bulk XOR on logical [0, 16)
    if(has_bulk_ && offset < 16) {
        const uint64_t overlap_end = std::min<uint64_t>(end, 16);
        for(uint64_t logical = offset; logical < overlap_end; ++logical) {
            data[logical - offset] ^= bulk_key_[logical];
        }
    }

    // Layer 2: split boundary at split_offset_
    if(split_offset_ <= offset) {
        ApplyBoundary(data, boundary1_, offset, 0, size);
    } else if(split_offset_ < end) {
        const size_t first_size = static_cast<size_t>(split_offset_ - offset);
        ApplyBoundary(data, boundary0_, offset, 0, first_size);
        ApplyBoundary(data, boundary1_, split_offset_, first_size,
                      size - first_size);
    } else {
        ApplyBoundary(data, boundary0_, offset, 0, size);
    }
}

// ---------------------------------------------------------------------------
// DripProgram
// ---------------------------------------------------------------------------
DripProgram DripProgram::EmbeddedMaidKyouiku() {
    using namespace embedded_maidkyouiku;
    DripProgram p;
    std::memcpy(p.hxv4_key.data(), kHxv4Key, 32);
    std::memcpy(p.hxv4_nonce0.data(), kHxv4Nonce0, 24);
    std::memcpy(p.hxv4_nonce1.data(), kHxv4Nonce1, 24);
    for(size_t i = 0; i < 6; ++i)
        p.holder_words[i] = kHolderWords[i];
    p.context_u32.assign(kContextU32, kContextU32 + kContextCount);
    for(size_t li = 0; li < 128; ++li) {
        const uint32_t start = kLaneOffsets[li];
        const uint32_t end = kLaneOffsets[li + 1];
        p.lanes[li].reserve(end - start);
        for(uint32_t r = start; r < end; ++r) {
            p.lanes[li].push_back({ kRecords[r].param, kRecords[r].op_rva });
        }
    }
    return p;
}

uint32_t DripProgram::EvalRecords(const std::vector<DripRecord> &records,
                                  size_t &pc, uint32_t result, uint32_t seed,
                                  uint32_t &scratch) const {
    while(pc < records.size()) {
        const uint32_t param = records[pc].param;
        const uint32_t op = records[pc].op_rva;
        ++pc;

        if(op == kDripOpStop)
            break;
        if(op == kDripOpRecurse) {
            uint32_t nested_scratch = scratch;
            result = EvalRecords(records, pc, result, seed, nested_scratch);
            continue;
        }
        switch(op) {
            case kDripOpAddImm:
                result = result + param;
                break;
            case kDripOpAddScratch:
                result = result + scratch;
                break;
            case kDripOpMulScratch:
                result = result * scratch;
                break;
            case kDripOpScratchMinusResult:
                result = scratch - result;
                break;
            case kDripOpShlScratch:
                result = result << (scratch & 0xFu);
                break;
            case kDripOpShrScratch:
                result = result >> (scratch & 0xFu);
                break;
            case kDripOpSubScratch:
                result = result - scratch;
                break;
            case kDripOpBitShuffle:
                result = (2u * (result & ~param)) |
                    ((param >> 1) & (result >> 1));
                break;
            case kDripOpSetImm:
                result = param;
                break;
            case kDripOpSetSeed:
                result = seed;
                break;
            case kDripOpDec:
                result = result - 1u;
                break;
            case kDripOpInc:
                result = result + 1u;
                break;
            case kDripOpNeg:
                result = 0u - result;
                break;
            case kDripOpNot:
                result = ~result;
                break;
            case kDripOpTableImm:
                result = (param < context_u32.size()) ? context_u32[param] : 0u;
                break;
            case kDripOpTableMasked: {
                const uint32_t idx = param & result;
                result = (idx < context_u32.size()) ? context_u32[idx] : 0u;
                break;
            }
            case kDripOpSubImm:
                result = result - param;
                break;
            case kDripOpStoreScratch:
                scratch = result;
                break;
            case kDripOpXorImm:
                result = result ^ param;
                break;
            default:
                break;
        }
    }
    return result;
}

uint32_t DripProgram::EvalLane(uint32_t lane_index, uint32_t seed) const {
    if(lane_index >= 128)
        return 0;
    size_t pc = 0;
    uint32_t scratch = 0;
    return EvalRecords(lanes[lane_index], pc, 0, seed, scratch);
}

uint64_t DripProgram::Get64FromU32(uint32_t value) const {
    const uint32_t lane_index = value & 0x7Fu;
    const uint32_t seed = value >> 7;
    const uint64_t lo = EvalLane(lane_index, seed);
    const uint64_t hi = EvalLane(lane_index, ~seed);
    return lo | (hi << 32);
}

std::array<uint8_t, 48> DripProgram::BuildFilterState(uint64_t key,
                                                      uint16_t open_flag) const {
    uint32_t key_lo = static_cast<uint32_t>(key & 0xFFFFFFFFu);
    uint32_t key_hi = static_cast<uint32_t>(key >> 32);
    if((open_flag & 1u) == 0) {
        key_lo ^= holder_words[2];
        key_hi ^= holder_words[3];
    }
    const uint64_t key64 = static_cast<uint64_t>(key_lo) |
        (static_cast<uint64_t>(key_hi) << 32);

    std::array<uint8_t, 48> state{};
    StoreLE64(state.data() + 0, Get64FromU32(key_lo));
    StoreLE64(state.data() + 8, Get64FromU32(key_hi));
    const uint32_t bulk_offset = static_cast<uint32_t>(
        holder_words[5] + (holder_words[4] & static_cast<uint32_t>(key64 >> 16)));
    StoreLE32(state.data() + 16, bulk_offset);
    StoreLE32(state.data() + 20, 0);

    uint64_t cur = ~key64;
    int bitpos = -1;
    size_t out = 24;
    while(out < 40) {
        if(bitpos < 0) {
            cur = ~Get64FromU32(static_cast<uint32_t>(cur & 0xFFFFFFFFu));
            bitpos = 64;
        } else {
            state[out++] = static_cast<uint8_t>((cur >> bitpos) & 0xFFu);
        }
        bitpos -= 8;
    }
    state[44] = 1;
    state[45] = 0;
    return state;
}

// ---------------------------------------------------------------------------
// Hxv4 Table Decryption + Parsing
// ---------------------------------------------------------------------------
bool DecryptAndParseHxv4Table(const uint8_t *encrypted_payload, size_t size,
                              uint16_t descriptor_flags,
                              const DripProgram &program,
                              std::vector<Hxv4Record> &records_out) {
    records_out.clear();
    if(!encrypted_payload || size < 21)
        return false;

    const uint8_t *nonce = (descriptor_flags & 1u) ? program.hxv4_nonce1.data()
                                                   : program.hxv4_nonce0.data();
    std::vector<uint8_t> decrypted;
    if(!XChaCha20Poly1305Decrypt(program.hxv4_key.data(), nonce,
                                 encrypted_payload, encrypted_payload + 16,
                                 size - 16, decrypted)) {
        return false;
    }
    if(decrypted.size() < 4)
        return false;

    const uint32_t uncompressed_size = LoadLE32(decrypted.data());
    if(uncompressed_size > 64u * 1024u * 1024u)
        return false;

    std::vector<uint8_t> table_blob(uncompressed_size);
    uLongf dest_len = uncompressed_size;
    if(uncompress(table_blob.data(), &dest_len, decrypted.data() + 4,
                  static_cast<uLong>(decrypted.size() - 4)) != Z_OK ||
       dest_len != uncompressed_size) {
        return false;
    }

    TjsBinReader rd(table_blob.data(), table_blob.size());
    int32_t top_count = 0;
    if(!rd.ReadArrayHeader(top_count) || (top_count % 2) != 0)
        return false;

    for(int32_t g = 0; g < top_count; g += 2) {
        std::vector<uint8_t> dom_bytes;
        if(!rd.ReadOctet(dom_bytes) || dom_bytes.size() != 8)
            return false;
        const uint64_t dom_hash = LoadLE64(dom_bytes.data());

        int32_t grp_count = 0;
        if(!rd.ReadArrayHeader(grp_count) || (grp_count % 2) != 0)
            return false;

        for(int32_t i = 0; i < grp_count; i += 2) {
            std::vector<uint8_t> file_bytes;
            if(!rd.ReadOctet(file_bytes) || file_bytes.size() != 32)
                return false;

            int32_t pair_count = 0;
            if(!rd.ReadArrayHeader(pair_count) || pair_count != 2)
                return false;

            int64_t packed_i64 = 0;
            int64_t key_i64 = 0;
            if(!rd.ReadInt64Tag(packed_i64) || !rd.ReadInt64Tag(key_i64))
                return false;

            Hxv4Record rec{};
            rec.domain_hash = dom_hash;
            std::memcpy(rec.file_hash.data(), file_bytes.data(), 32);
            rec.packed = static_cast<uint32_t>(packed_i64);
            rec.archive_slot = static_cast<uint16_t>((rec.packed >> 16) & 0xFFFFu);
            rec.filter_flag = static_cast<uint16_t>(rec.packed & 0xFFFFu);
            rec.key = static_cast<uint64_t>(key_i64);
            records_out.push_back(rec);
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Hxv4ArchiveIndex
// ---------------------------------------------------------------------------
bool Hxv4ArchiveIndex::Build(const uint8_t *encrypted_payload,
                             size_t payload_size, uint16_t descriptor_flags,
                             const std::vector<std::u16string> &sorted_item_names) {
    ready_ = false;
    lookup_.clear();
    item_keys_.clear();

    program_ = DripProgram::EmbeddedMaidKyouiku();
    std::vector<Hxv4Record> records;
    if(!DecryptAndParseHxv4Table(encrypted_payload, payload_size,
                                 descriptor_flags, program_, records)) {
        return false;
    }

    // Map obfuscated single-char name U+(0x5000 + filter_flag) -> sorted ItemVector index.
    // Works identically for original archives (with 0x5000 warning / decoy startup.tjs)
    // and repacked patch.xp3 (starting directly at 0x5001).
    std::unordered_map<char16_t, uint32_t> obf_name_to_idx;
    obf_name_to_idx.reserve(sorted_item_names.size());
    for(uint32_t i = 0; i < sorted_item_names.size(); ++i) {
        if(sorted_item_names[i].size() == 1) {
            obf_name_to_idx[sorted_item_names[i][0]] = i;
        }
    }

    item_keys_.resize(sorted_item_names.size());
    lookup_.reserve(records.size() * 2);
    const uint16_t open_flag = descriptor_flags & 1u;

    for(const auto &rec : records) {
        if(rec.archive_slot != 0)
            continue;
        if(rec.filter_flag == 0)
            continue; // entry 0 is either warning or unencrypted decoy

        const char16_t obf_ch = static_cast<char16_t>(0x5000u + rec.filter_flag);
        auto it = obf_name_to_idx.find(obf_ch);
        if(it == obf_name_to_idx.end())
            continue;

        const uint32_t item_idx = it->second;
        Hxv4LookupKey key{};
        key.domain_hash = rec.domain_hash;
        key.file_hash = rec.file_hash;
        lookup_[key] = item_idx;

        item_keys_[item_idx] = Hxv4ItemKey{ rec.key, open_flag, true };
    }

    ready_ = !lookup_.empty();
    return ready_;
}

bool Hxv4ArchiveIndex::TryResolvePath(std::u16string_view normalized_path,
                                      uint32_t &out_item_index) const {
    if(!ready_ || normalized_path.empty())
        return false;

    // Normalize ASCII uppercase -> lowercase and '\\' -> '/', strip leading '/'
    std::u16string norm;
    norm.reserve(normalized_path.size());
    for(char16_t ch : normalized_path) {
        if(ch >= u'A' && ch <= u'Z')
            ch = static_cast<char16_t>(ch + (u'a' - u'A'));
        else if(ch == u'\\')
            ch = u'/';
        if(ch == u'/' && norm.empty())
            continue;
        if(ch == u'/' && !norm.empty() && norm.back() == u'/')
            continue;
        norm.push_back(ch);
    }
    if(norm.empty() || norm.back() == u'/')
        return false;

    std::u16string_view dir_part;
    std::u16string_view file_part = norm;
    const size_t slash = norm.rfind(u'/');
    if(slash != std::u16string::npos) {
        dir_part = std::u16string_view(norm).substr(0, slash + 1);
        file_part = std::u16string_view(norm).substr(slash + 1);
    }

    Hxv4LookupKey key{};
    key.domain_hash = ComputeHxv4PathHash(dir_part);
    key.file_hash = ComputeHxv4FileHash(file_part);

    auto it = lookup_.find(key);
    if(it == lookup_.end())
        return false;
    out_item_index = it->second;
    return true;
}

bool Hxv4ArchiveIndex::BuildItemFilter(uint32_t item_index,
                                       FilterRuntimeState &out_filter) const {
    if(!ready_ || item_index >= item_keys_.size() || !item_keys_[item_index].valid)
        return false;
    const auto &meta = item_keys_[item_index];
    auto seed = program_.BuildFilterState(meta.key, meta.open_flag);
    out_filter = FilterRuntimeState(seed);
    return true;
}

} // namespace krkr::hxv4
