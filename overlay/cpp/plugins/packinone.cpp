// PackinOne.dll: the retail "packed-in-one" plugin bundle.
//
// Games link it expecting the plugins it carries
// ("Plugins.link(\"PackinOne.dll\")" in KAG's system/Initialize.tjs) and then
// use their classes; Sabbat of the Witch dies on UILoader.tjs:6 because the
// bundle is what registers CSVParser. This build compiles those plugins in, so
// the bundle module only has to load them by name. Names and membership come
// from the string table of the shipped PackinOne.dll.
#include "PluginStub.h"
#include "ncbind.hpp"
#include "GraphicsLoaderIntf.h"
#include "LayerIntf.h"
#include "tjsBinarySerializer.h"
#include "tjsArray.h"
#include "tjsDictionary.h"

#include <lz4.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#define NCB_MODULE_NAME TJS_W("PackinOne.dll")

namespace {
    const tjs_char *const BundledPlugins[] = {
        TJS_W("addFont.dll"),      TJS_W("csvParser.dll"),
        TJS_W("fstat.dll"),        TJS_W("layerExBTOA.dll"),
        TJS_W("layerExImage.dll"), TJS_W("layerExRaster.dll"),
        TJS_W("savestruct.dll"),   TJS_W("scriptsEx.dll"),
        TJS_W("shrinkCopy.dll"),   TJS_W("systemEx.dll"),
    };

    void InitPlugin_PackinOne() {
        for(const tjs_char *name : BundledPlugins) {
            // Names this build does not implement simply stay unregistered:
            // callers see the plugin as absent, as they did before the bundle.
            ncbAutoRegister::LoadModule(name);
        }
    }

    //----------------------------------------------------------------------
    // Save data support
    //
    // Retail PackinOne.dll serializes data packs using the "TJS/4s0\0" (LZ4)
    // and "TJS/ns0\0" (uncompressed) binary formats, optionally encrypted with
    // ChaCha8/12/20 + BLAKE2s-256 + XXH32 + xorshift32 and optionally embedded
    // in JPEG APP11 (0xFF 0xEB) segments with 0xFF->0xFF 0x00 byte stuffing.
    // We decode both retail TJS/4s0|ns0 (LE/BE) and engine KBAD100\0 packs.
    //----------------------------------------------------------------------
    constexpr std::size_t kMaxDataPackBytes = 256u * 1024u * 1024u;
    constexpr std::uint32_t kMaxTjsContainerCount = 4u * 1024u * 1024u;
    constexpr int kMaxTjsNestingDepth = 256;

    inline std::uint32_t Rotl32(std::uint32_t x, int r) {
        return (x << r) | (x >> (32 - r));
    }

    inline std::uint32_t Rotr32(std::uint32_t x, int r) {
        return (x >> r) | (x << (32 - r));
    }

    inline std::uint16_t LoadLE16(const std::uint8_t *p) {
        return static_cast<std::uint16_t>(p[0]) |
               (static_cast<std::uint16_t>(p[1]) << 8);
    }

    inline std::uint16_t LoadBE16(const std::uint8_t *p) {
        return (static_cast<std::uint16_t>(p[0]) << 8) |
               static_cast<std::uint16_t>(p[1]);
    }

    inline std::uint32_t LoadLE32(const std::uint8_t *p) {
        return static_cast<std::uint32_t>(p[0]) |
               (static_cast<std::uint32_t>(p[1]) << 8) |
               (static_cast<std::uint32_t>(p[2]) << 16) |
               (static_cast<std::uint32_t>(p[3]) << 24);
    }

    inline std::uint32_t LoadBE32(const std::uint8_t *p) {
        return (static_cast<std::uint32_t>(p[0]) << 24) |
               (static_cast<std::uint32_t>(p[1]) << 16) |
               (static_cast<std::uint32_t>(p[2]) << 8) |
               (static_cast<std::uint32_t>(p[3]));
    }

    inline void StoreLE32(std::uint8_t *p, std::uint32_t v) {
        p[0] = static_cast<std::uint8_t>(v & 0xFFu);
        p[1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
        p[2] = static_cast<std::uint8_t>((v >> 16) & 0xFFu);
        p[3] = static_cast<std::uint8_t>((v >> 24) & 0xFFu);
    }

    inline std::uint16_t LoadU16(const std::uint8_t *p, bool be) {
        return be ? LoadBE16(p) : LoadLE16(p);
    }

    inline std::uint32_t LoadU32(const std::uint8_t *p, bool be) {
        return be ? LoadBE32(p) : LoadLE32(p);
    }

    inline std::uint64_t LoadU64(const std::uint8_t *p, bool be) {
        if(be) {
            return (static_cast<std::uint64_t>(LoadBE32(p)) << 32) |
                   static_cast<std::uint64_t>(LoadBE32(p + 4));
        }
        return static_cast<std::uint64_t>(LoadLE32(p)) |
               (static_cast<std::uint64_t>(LoadLE32(p + 4)) << 32);
    }

    std::uint32_t XXH32Compute(const std::uint8_t *data, std::size_t len,
                               std::uint32_t seed) {
        constexpr std::uint32_t P1 = 0x9E3779B1u;
        constexpr std::uint32_t P2 = 0x85EBCA77u;
        constexpr std::uint32_t P3 = 0xC2B2AE3Du;
        constexpr std::uint32_t P4 = 0x27D4EB2Fu;
        constexpr std::uint32_t P5 = 0x165667B1u;
        std::size_t p = 0;
        std::uint32_t h = 0;
        if(len >= 16) {
            std::uint32_t v1 = seed + P1 + P2;
            std::uint32_t v2 = seed + P2;
            std::uint32_t v3 = seed;
            std::uint32_t v4 = seed - P1;
            while(p + 16 <= len) {
                v1 = Rotl32(v1 + LoadLE32(data + p) * P2, 13) * P1;
                v2 = Rotl32(v2 + LoadLE32(data + p + 4) * P2, 13) * P1;
                v3 = Rotl32(v3 + LoadLE32(data + p + 8) * P2, 13) * P1;
                v4 = Rotl32(v4 + LoadLE32(data + p + 12) * P2, 13) * P1;
                p += 16;
            }
            h = Rotl32(v1, 1) + Rotl32(v2, 7) + Rotl32(v3, 12) +
                Rotl32(v4, 18);
        } else {
            h = seed + P5;
        }
        h += static_cast<std::uint32_t>(len);
        while(p + 4 <= len) {
            h = Rotl32(h + LoadLE32(data + p) * P3, 17) * P4;
            p += 4;
        }
        while(p < len) {
            h = Rotl32(h + static_cast<std::uint32_t>(data[p]) * P5, 11) * P1;
            ++p;
        }
        h ^= h >> 15;
        h *= P2;
        h ^= h >> 13;
        h *= P3;
        h ^= h >> 16;
        return h;
    }

    void Blake2s256Keyed(const std::uint8_t *key, std::size_t keyLen,
                         const std::uint8_t *data, std::size_t dataLen,
                         std::uint8_t out[32]) {
        static constexpr std::uint32_t IV[8] = {
            0x6A09E667u, 0xBB67AE85u, 0x3C6EF372u, 0xA54FF53Au,
            0x510E527Fu, 0x9B05688Cu, 0x1F83D9ABu, 0x5BE0CD19u,
        };
        static constexpr std::uint8_t SIGMA[10][16] = {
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

        std::uint32_t h[8];
        for(int i = 0; i < 8; ++i)
            h[i] = IV[i];
        h[0] ^= 0x01010020u ^ (static_cast<std::uint32_t>(keyLen) << 8);

        auto compress = [&](const std::uint8_t block[64], std::uint64_t t,
                            bool last) {
            std::uint32_t m[16];
            for(int i = 0; i < 16; ++i)
                m[i] = LoadLE32(block + i * 4);
            std::uint32_t v[16];
            for(int i = 0; i < 8; ++i) {
                v[i] = h[i];
                v[i + 8] = IV[i];
            }
            v[12] ^= static_cast<std::uint32_t>(t & 0xFFFFFFFFu);
            v[13] ^= static_cast<std::uint32_t>(t >> 32);
            if(last)
                v[14] = ~v[14];
            auto G = [&](int a, int b, int c, int d, std::uint32_t x,
                         std::uint32_t y) {
                v[a] = v[a] + v[b] + x;
                v[d] = Rotr32(v[d] ^ v[a], 16);
                v[c] = v[c] + v[d];
                v[b] = Rotr32(v[b] ^ v[c], 12);
                v[a] = v[a] + v[b] + y;
                v[d] = Rotr32(v[d] ^ v[a], 8);
                v[c] = v[c] + v[d];
                v[b] = Rotr32(v[b] ^ v[c], 7);
            };
            for(int r = 0; r < 10; ++r) {
                const auto *s = SIGMA[r];
                G(0, 4, 8, 12, m[s[0]], m[s[1]]);
                G(1, 5, 9, 13, m[s[2]], m[s[3]]);
                G(2, 6, 10, 14, m[s[4]], m[s[5]]);
                G(3, 7, 11, 15, m[s[6]], m[s[7]]);
                G(0, 5, 10, 15, m[s[8]], m[s[9]]);
                G(1, 6, 11, 12, m[s[10]], m[s[11]]);
                G(2, 7, 8, 13, m[s[12]], m[s[13]]);
                G(3, 4, 9, 14, m[s[14]], m[s[15]]);
            }
            for(int i = 0; i < 8; ++i)
                h[i] ^= v[i] ^ v[i + 8];
        };

        std::uint8_t buf[64]{};
        std::size_t bufLen = 0;
        std::uint64_t total = 0;

        if(keyLen > 0) {
            std::memcpy(buf, key, std::min<std::size_t>(keyLen, 32));
            bufLen = 64;
        }
        std::size_t pos = 0;
        while(pos < dataLen) {
            if(bufLen == 64) {
                total += 64;
                compress(buf, total, false);
                bufLen = 0;
            }
            std::size_t take = std::min<std::size_t>(64 - bufLen, dataLen - pos);
            std::memcpy(buf + bufLen, data + pos, take);
            bufLen += take;
            pos += take;
        }
        total += bufLen;
        if(bufLen < 64)
            std::memset(buf + bufLen, 0, 64 - bufLen);
        compress(buf, total, true);

        for(int i = 0; i < 8; ++i)
            StoreLE32(out + i * 4, h[i]);
    }

    void ChaChaBlock(const std::uint32_t in[16], int rounds,
                     std::uint32_t out[16]) {
        std::uint32_t x[16];
        std::memcpy(x, in, sizeof(x));
        auto QR = [&](int a, int b, int c, int d) {
            x[a] += x[b]; x[d] = Rotl32(x[d] ^ x[a], 16);
            x[c] += x[d]; x[b] = Rotl32(x[b] ^ x[c], 12);
            x[a] += x[b]; x[d] = Rotl32(x[d] ^ x[a], 8);
            x[c] += x[d]; x[b] = Rotl32(x[b] ^ x[c], 7);
        };
        for(int i = 0; i < rounds / 2; ++i) {
            QR(0, 4, 8, 12); QR(1, 5, 9, 13);
            QR(2, 6, 10, 14); QR(3, 7, 11, 15);
            QR(0, 5, 10, 15); QR(1, 6, 11, 12);
            QR(2, 7, 8, 13); QR(3, 4, 9, 14);
        }
        for(int i = 0; i < 16; ++i)
            out[i] = x[i] + in[i];
    }

    bool DecryptPackinOneStream(std::vector<std::uint8_t> &buf,
                                std::uint16_t cryptMode, std::uint32_t seed,
                                const std::uint8_t *iv, std::size_t ivLen) {
        if(cryptMode == 0)
            return true;
        int rounds = 0;
        std::size_t blocks = 0;
        switch(cryptMode) {
            case 1: rounds = 8; blocks = 16; break;
            case 2: rounds = 12; blocks = 8; break;
            case 3: rounds = 20; blocks = 4; break;
            case 4: rounds = 8; blocks = 1; break;
            case 5: rounds = 12; blocks = 1; break;
            case 6: rounds = 20; blocks = 1; break;
            default: return false;
        }
        std::uint8_t seedKey[4];
        StoreLE32(seedKey, seed);
        std::uint8_t key[32];
        Blake2s256Keyed(seedKey, 4, iv, ivLen, key);
        const std::uint32_t nonce0 = XXH32Compute(iv, ivLen, seed);
        const std::uint32_t nonce1 = seed;
        std::uint32_t fallback = nonce0 ^ seed;
        if(fallback == 0)
            fallback = seed ? seed : 0xFFFFFFFFu;

        std::uint32_t baseState[16];
        baseState[0] = 0x61707865u;
        baseState[1] = 0x3320646Eu;
        baseState[2] = 0x79622D32u;
        baseState[3] = 0x6B206574u;
        for(int i = 0; i < 8; ++i)
            baseState[4 + i] = LoadLE32(key + i * 4);
        baseState[14] = nonce0;
        baseState[15] = nonce1;

        std::vector<std::uint32_t> words(blocks * 16);
        std::vector<std::uint8_t> ks(blocks * 64);
        std::uint64_t ctr = 0;
        std::size_t pos = 0;
        while(pos < buf.size()) {
            baseState[12] = static_cast<std::uint32_t>(ctr & 0xFFFFFFFFu);
            baseState[13] = static_cast<std::uint32_t>(ctr >> 32);
            ++ctr;
            ChaChaBlock(baseState, rounds, words.data());
            for(std::size_t i = 16; i < words.size(); ++i) {
                std::uint32_t v = words[i - 16];
                v ^= v << 13;
                v ^= v >> 17;
                v ^= v << 5;
                if(v == 0)
                    v = fallback;
                words[i] = v;
            }
            for(std::size_t i = 0; i < words.size(); ++i)
                StoreLE32(ks.data() + i * 4, words[i]);
            const std::size_t chunk =
                std::min<std::size_t>(ks.size(), buf.size() - pos);
            for(std::size_t i = 0; i < chunk; ++i)
                buf[pos + i] ^= ks[i];
            pos += chunk;
        }
        return true;
    }

    bool ExtractJpegApp11Payload(const std::vector<std::uint8_t> &raw,
                                 std::vector<std::uint8_t> &out) {
        if(raw.size() < 4 || raw[0] != 0xFF || raw[1] != 0xD8)
            return false;
        out.clear();
        std::size_t i = 2;
        while(i + 2 <= raw.size()) {
            if(raw[i] != 0xFF)
                break;
            while(i < raw.size() && raw[i] == 0xFF)
                ++i;
            if(i >= raw.size())
                break;
            const std::uint8_t marker = raw[i++];
            if(marker == 0xD9)
                break;
            if(marker == 0x00 || (marker >= 0xD0 && marker <= 0xD7) ||
               marker == 0x01)
                continue;
            if(i + 2 > raw.size())
                break;
            const std::uint16_t segLen = LoadBE16(raw.data() + i);
            if(segLen < 2 || i + segLen > raw.size())
                break;
            if(marker == 0xEB) {
                const std::size_t end = i + segLen;
                for(std::size_t k = i + 2; k < end; ++k) {
                    if(raw[k] == 0xFF && k + 1 < end && raw[k + 1] == 0x00) {
                        out.push_back(0xFF);
                        ++k;
                    } else {
                        out.push_back(raw[k]);
                    }
                }
            }
            i += segLen;
            if(marker == 0xDA) {
                while(i + 1 < raw.size()) {
                    if(raw[i] == 0xFF && raw[i + 1] != 0x00 &&
                       !(raw[i + 1] >= 0xD0 && raw[i + 1] <= 0xD7))
                        break;
                    ++i;
                }
            }
        }
        return !out.empty();
    }

    void ExtractPureImagePrefix(const std::vector<std::uint8_t> &raw,
                                std::vector<std::uint8_t> &out) {
        out.clear();
        if(raw.size() >= 4 && raw[0] == 0xFF && raw[1] == 0xD8) {
            out.push_back(0xFF);
            out.push_back(0xD8);
            std::size_t i = 2;
            while(i + 2 <= raw.size()) {
                if(raw[i] != 0xFF)
                    break;
                const std::size_t mStart = i;
                while(i < raw.size() && raw[i] == 0xFF)
                    ++i;
                if(i >= raw.size())
                    break;
                const std::uint8_t marker = raw[i++];
                if(marker == 0xD9) {
                    out.push_back(0xFF);
                    out.push_back(0xD9);
                    return;
                }
                if(marker == 0x00 || (marker >= 0xD0 && marker <= 0xD7) ||
                   marker == 0x01) {
                    out.insert(out.end(), raw.begin() + mStart,
                               raw.begin() + i);
                    continue;
                }
                if(i + 2 > raw.size())
                    break;
                const std::uint16_t segLen = LoadBE16(raw.data() + i);
                if(segLen < 2 || i + segLen > raw.size())
                    break;
                const std::size_t segEnd = i + segLen;
                if(marker != 0xEB) {
                    out.insert(out.end(), raw.begin() + mStart,
                               raw.begin() + segEnd);
                }
                i = segEnd;
                if(marker == 0xDA) {
                    const std::size_t scanStart = i;
                    while(i + 1 < raw.size()) {
                        if(raw[i] == 0xFF && raw[i + 1] != 0x00 &&
                           !(raw[i + 1] >= 0xD0 && raw[i + 1] <= 0xD7))
                            break;
                        ++i;
                    }
                    out.insert(out.end(), raw.begin() + scanStart,
                               raw.begin() + i);
                }
            }
            return;
        }
        static constexpr std::uint8_t kKbad[8] = { 'K', 'B', 'A', 'D',
                                                   '1', '0', '0', 0 };
        auto found = std::search(raw.begin(), raw.end(), std::begin(kKbad),
                                 std::end(kKbad));
        out.assign(raw.begin(), found);
    }

    bool DecompressPackinOneLz4(const std::uint8_t *src, std::size_t srcSize,
                                std::vector<std::uint8_t> &out) {
        out.clear();
        constexpr int kBlockCap = 65536;
        std::vector<char> ring0(kBlockCap);
        std::vector<char> ring1(kBlockCap);
        LZ4_streamDecode_t dec;
        LZ4_setStreamDecode(&dec, nullptr, 0);
        int slot = 0;
        std::size_t pos = 0;
        while(pos + 2 <= srcSize) {
            const std::uint16_t compLen = LoadLE16(src + pos);
            pos += 2;
            if(compLen == 0)
                break;
            if(pos + compLen > srcSize)
                return false;
            slot = 1 - slot;
            char *dst = slot ? ring1.data() : ring0.data();
            const int decLen = LZ4_decompress_safe_continue(
                &dec, reinterpret_cast<const char *>(src + pos), dst,
                static_cast<int>(compLen), kBlockCap);
            if(decLen < 0)
                return false;
            if(out.size() + static_cast<std::size_t>(decLen) >
               kMaxDataPackBytes)
                return false;
            out.insert(out.end(), reinterpret_cast<const std::uint8_t *>(dst),
                       reinterpret_cast<const std::uint8_t *>(dst) + decLen);
            pos += compLen;
        }
        return !out.empty();
    }

    struct TjsNs0Parser {
        const std::uint8_t *buf;
        std::size_t size;
        std::size_t pos = 0;
        bool bigEndian = false;

        bool ReadRawString(ttstr &out) {
            if(pos + 4 > size)
                return false;
            const std::uint32_t chars = LoadU32(buf + pos, bigEndian);
            pos += 4;
            const std::size_t bytes = static_cast<std::size_t>(chars) * 2u;
            if(chars > kMaxTjsContainerCount || pos + bytes > size)
                return false;
            if(chars == 0) {
                out.Clear();
                return true;
            }
            std::vector<tjs_char> tmp(chars);
            if(!bigEndian) {
                std::memcpy(tmp.data(), buf + pos, bytes);
            } else {
                for(std::uint32_t i = 0; i < chars; ++i)
                    tmp[i] = static_cast<tjs_char>(
                        LoadBE16(buf + pos + static_cast<std::size_t>(i) * 2u));
            }
            pos += bytes;
            out = ttstr(tmp.data(), static_cast<tjs_int>(chars));
            return true;
        }

        bool ParseVariant(tTJSVariant &out, int depth) {
            if(depth > kMaxTjsNestingDepth || pos + 2 > size)
                return false;
            const std::uint8_t tag = buf[pos];
            pos += 2; // tag + running check byte
            switch(tag) {
                case 0x00: // Void
                    out.Clear();
                    return true;
                case 0x01: // Null object
                    out = tTJSVariant(static_cast<iTJSDispatch2 *>(nullptr));
                    return true;
                case 0x02: { // String
                    ttstr s;
                    if(!ReadRawString(s))
                        return false;
                    out = s;
                    return true;
                }
                case 0x03: { // Octet
                    if(pos + 4 > size)
                        return false;
                    const std::uint32_t len = LoadU32(buf + pos, bigEndian);
                    pos += 4;
                    if(len > kMaxDataPackBytes || pos + len > size)
                        return false;
                    tTJSVariantOctet *oct = TJSAllocVariantOctet(
                        buf + pos, static_cast<tjs_uint>(len));
                    pos += len;
                    if(!oct)
                        return false;
                    out = oct;
                    oct->Release();
                    return true;
                }
                case 0x04: { // Int64
                    if(pos + 8 > size)
                        return false;
                    const std::uint64_t u = LoadU64(buf + pos, bigEndian);
                    pos += 8;
                    out = static_cast<tjs_int64>(u);
                    return true;
                }
                case 0x05: { // Real (IEEE-754 double)
                    if(pos + 8 > size)
                        return false;
                    const std::uint64_t u = LoadU64(buf + pos, bigEndian);
                    pos += 8;
                    double d = 0.0;
                    static_assert(sizeof(d) == sizeof(u));
                    std::memcpy(&d, &u, sizeof(d));
                    out = static_cast<tjs_real>(d);
                    return true;
                }
                case 0x81: { // Array
                    if(pos + 4 > size)
                        return false;
                    const std::uint32_t count = LoadU32(buf + pos, bigEndian);
                    pos += 4;
                    if(count > kMaxTjsContainerCount)
                        return false;
                    iTJSDispatch2 *arr = TJSCreateArrayObject();
                    if(!arr)
                        return false;
                    for(std::uint32_t i = 0; i < count; ++i) {
                        tTJSVariant elem;
                        if(!ParseVariant(elem, depth + 1)) {
                            arr->Release();
                            return false;
                        }
                        arr->PropSetByNum(TJS_MEMBERENSURE,
                                          static_cast<tjs_int>(i), &elem, arr);
                    }
                    out = tTJSVariant(arr, arr);
                    arr->Release();
                    return true;
                }
                case 0xC1: { // Dictionary
                    if(pos + 4 > size)
                        return false;
                    const std::uint32_t count = LoadU32(buf + pos, bigEndian);
                    pos += 4;
                    if(count > kMaxTjsContainerCount)
                        return false;
                    iTJSDispatch2 *dic = TJSCreateDictionaryObject();
                    if(!dic)
                        return false;
                    for(std::uint32_t i = 0; i < count; ++i) {
                        ttstr key;
                        tTJSVariant val;
                        if(!ReadRawString(key) ||
                           !ParseVariant(val, depth + 1)) {
                            dic->Release();
                            return false;
                        }
                        dic->PropSet(TJS_MEMBERENSURE, key.c_str(), nullptr,
                                     &val, dic);
                    }
                    out = tTJSVariant(dic, dic);
                    dic->Release();
                    return true;
                }
                default:
                    return false;
            }
        }
    };

    tTJSVariant *LoadTjsDataPack(const std::vector<std::uint8_t> &raw,
                                 const std::vector<std::uint8_t> &outerIv) {
        std::vector<std::uint8_t> extracted;
        const std::vector<std::uint8_t> *srcVec = &raw;
        if(raw.size() >= 4 && raw[0] == 0xFF && raw[1] == 0xD8 &&
           ExtractJpegApp11Payload(raw, extracted)) {
            srcVec = &extracted;
        }
        const auto &src = *srcVec;
        std::size_t hdrOff = std::string::npos;
        bool bigEndian = false;
        char compMethod = 0;
        for(std::size_t i = 0; i + 16 <= src.size(); ++i) {
            if(src[i] == 'T' && src[i + 1] == 'J' && src[i + 2] == 'S' &&
               (src[i + 3] == '/' || src[i + 3] == '\\') &&
               (src[i + 4] == 'n' || src[i + 4] == '4') &&
               src[i + 5] == 's' && src[i + 6] == '0' && src[i + 7] == 0) {
                hdrOff = i;
                bigEndian = (src[i + 3] == '\\');
                compMethod = static_cast<char>(src[i + 4]);
                break;
            }
        }
        if(hdrOff == std::string::npos)
            return nullptr;
        const std::uint32_t seed = LoadU32(src.data() + hdrOff + 8, bigEndian);
        const std::uint16_t cryptMode =
            LoadU16(src.data() + hdrOff + 12, bigEndian);
        const std::uint16_t commentLen =
            LoadU16(src.data() + hdrOff + 14, bigEndian);
        const std::size_t commentOff = hdrOff + 16;
        if(commentOff + commentLen > src.size())
            return nullptr;
        const std::size_t bodyOff = commentOff + commentLen;
        std::vector<std::uint8_t> body(src.begin() + bodyOff, src.end());

        const std::uint8_t *ivPtr =
            outerIv.empty() ? (src.data() + commentOff) : outerIv.data();
        const std::size_t ivLen = outerIv.empty() ? commentLen : outerIv.size();

        if(!DecryptPackinOneStream(body, cryptMode, seed, ivPtr, ivLen))
            return nullptr;

        std::vector<std::uint8_t> plain;
        const std::uint8_t *parseBuf = nullptr;
        std::size_t parseSize = 0;
        if(compMethod == '4') {
            if(!DecompressPackinOneLz4(body.data(), body.size(), plain))
                return nullptr;
            parseBuf = plain.data();
            parseSize = plain.size();
        } else {
            parseBuf = body.data();
            parseSize = body.size();
        }

        TjsNs0Parser parser{ parseBuf, parseSize, 0, bigEndian };
        auto result = std::make_unique<tTJSVariant>();
        if(!parser.ParseVariant(*result, 0))
            return nullptr;
        return result.release();
    }

    bool ReadStorageFile(const ttstr &name, std::vector<std::uint8_t> &out) {
        std::unique_ptr<tTJSBinaryStream> stream(
            TVPCreateStream(name, TJS_BS_READ));
        if(!stream)
            return false;
        const auto size = stream->GetSize();
        if(size > kMaxDataPackBytes)
            return false;
        out.resize(static_cast<std::size_t>(size));
        if(size &&
           stream->Read(out.data(), static_cast<tjs_uint>(size)) !=
               static_cast<tjs_uint>(size))
            return false;
        return true;
    }

    bool WriteStorageFile(const ttstr &name, const std::uint8_t *data,
                          std::size_t size) {
        std::unique_ptr<tTJSBinaryStream> stream(
            TVPCreateStream(name, TJS_BS_WRITE));
        if(!stream)
            return false;
        if(size)
            stream->WriteBuffer(data, static_cast<tjs_uint>(size));
        return true;
    }

    // Serializes a dictionary or array exactly like Dictionary.saveStruct
    // with the binary mode flag ("KBAD100\0" followed by structured binary).
    bool StoreStructuredBinary(tTJSVariant &data, tTJSBinaryStream &stream) {
        if(data.Type() != tvtObject) {
            TJS::tTJSBinarySerializer::PutVariant(&stream, data);
            return true;
        }
        iTJSDispatch2 *object = data.AsObjectNoAddRef();
        if(!object) {
            TJS::tTJSBinarySerializer::PutNull(&stream);
            return true;
        }
        tTJSDictionaryNI *dictionary = nullptr;
        if(TJS_SUCCEEDED(object->NativeInstanceSupport(
               TJS_NIS_GETINSTANCE, TJSGetDictionaryClassID(),
               reinterpret_cast<iTJSNativeInstance **>(&dictionary))) &&
           dictionary) {
            std::vector<iTJSDispatch2 *> stack{ object };
            dictionary->SaveStructuredBinary(stack, stream);
            return true;
        }
        tTJSArrayNI *array = nullptr;
        if(TJS_SUCCEEDED(object->NativeInstanceSupport(
               TJS_NIS_GETINSTANCE, TJSGetArrayClassID(),
               reinterpret_cast<iTJSNativeInstance **>(&array))) &&
           array) {
            std::vector<iTJSDispatch2 *> stack{ object };
            array->SaveStructuredBinary(stack, stream);
            return true;
        }
        return false;
    }

    // Locates and parses the structured binary in a data pack.  An image
    // thumbnail (BMP/PNG/JPEG) may precede the payload.
    tTJSVariant *LoadStructuredBinary(const std::vector<std::uint8_t> &raw) {
        static constexpr std::uint8_t kHeader[8] = { 'K', 'B', 'A', 'D',
                                                     '1', '0', '0', 0 };
        auto found = std::search(raw.begin(), raw.end(), std::begin(kHeader),
                                 std::end(kHeader));
        if(found == raw.end())
            return nullptr;
        const auto offset =
            static_cast<std::size_t>(std::distance(raw.begin(), found)) +
            std::size(kHeader);
        if(offset >= raw.size())
            return nullptr;
        tTVPMemoryStream memory(raw.data() + offset,
                                static_cast<tjs_uint>(raw.size() - offset));
        TJS::tTJSBinarySerializer serializer;
        return serializer.Read(&memory);
    }

    tjs_error SaveDataPack(tTJSVariant *result, tjs_int numparams,
                           tTJSVariant **param, iTJSDispatch2 * /*objthis*/) {
        if(result)
            result->Clear();
        try {
            if(numparams >= 2 && param[0] && param[1]) {
                tTVPMemoryStream payload;
                payload.WriteBuffer(TJS::tTJSBinarySerializer::HEADER,
                                    TJS::tTJSBinarySerializer::HEADER_LENGTH);
                if(StoreStructuredBinary(*param[1], payload)) {
                    std::vector<std::uint8_t> bytes;
                    // Optional thumbnail (Octet or existing image path), kept
                    // in front of the structured payload so image loaders still
                    // read the thumbnail cleanly.
                    if(numparams >= 4 && param[3]) {
                        if(param[3]->Type() == tvtOctet) {
                            if(tTJSVariantOctet *thumbnail =
                                   param[3]->AsOctetNoAddRef()) {
                                const std::uint8_t *data = thumbnail->GetData();
                                bytes.insert(bytes.end(), data,
                                             data + thumbnail->GetLength());
                            }
                        } else if(param[3]->Type() == tvtString) {
                            const ttstr thumbPath = param[3]->GetString();
                            std::vector<std::uint8_t> existing;
                            if(!thumbPath.IsEmpty() &&
                               ReadStorageFile(thumbPath, existing) &&
                               !existing.empty()) {
                                ExtractPureImagePrefix(existing, bytes);
                            }
                        }
                    }
                    const auto *data = static_cast<const std::uint8_t *>(
                        payload.GetInternalBuffer());
                    bytes.insert(bytes.end(), data, data + payload.GetSize());

                    if(param[0]->Type() == tvtString) {
                        const ttstr name = param[0]->GetString();
                        if(!name.IsEmpty())
                            WriteStorageFile(name, bytes.data(), bytes.size());
                    }
                    if(result && !bytes.empty()) {
                        tTJSVariantOctet *oct = TJSAllocVariantOctet(
                            bytes.data(), static_cast<tjs_uint>(bytes.size()));
                        if(oct) {
                            *result = oct;
                            oct->Release();
                        }
                    }
                }
            }
        } catch(...) {
            if(result)
                result->Clear();
        }
        return TJS_S_OK;
    }

    tjs_error LoadDataPack(tTJSVariant *result, tjs_int numparams,
                           tTJSVariant **param, iTJSDispatch2 * /*objthis*/) {
        if(result)
            result->Clear();
        if(numparams < 1 || !param[0])
            return TJS_E_BADPARAMCOUNT;
        std::vector<std::uint8_t> raw;
        if(param[0]->Type() == tvtString) {
            if(!ReadStorageFile(param[0]->GetString(), raw))
                return TJS_E_INVALIDPARAM;
        } else if(param[0]->Type() == tvtOctet) {
            tTJSVariantOctet *oct = param[0]->AsOctetNoAddRef();
            if(!oct || oct->GetLength() == 0)
                return TJS_E_INVALIDPARAM;
            raw.assign(oct->GetData(), oct->GetData() + oct->GetLength());
        } else {
            return TJS_E_BADPARAMCOUNT;
        }

        std::vector<std::uint8_t> outerIv;
        if(numparams >= 2 && param[1] && param[1]->Type() == tvtObject) {
            if(iTJSDispatch2 *opt = param[1]->AsObjectNoAddRef()) {
                tTJSVariant v;
                if(TJS_SUCCEEDED(opt->PropGet(0, TJS_W("outeriv"), nullptr, &v,
                                              opt))) {
                    if(v.Type() == tvtOctet) {
                        if(auto *o = v.AsOctetNoAddRef()) {
                            outerIv.assign(o->GetData(),
                                           o->GetData() + o->GetLength());
                        }
                    } else if(v.Type() == tvtString) {
                        const ttstr s = v.GetString();
                        const std::size_t n =
                            static_cast<std::size_t>(s.GetLen()) * 2u;
                        outerIv.resize(n);
                        if(n)
                            std::memcpy(outerIv.data(), s.c_str(), n);
                    }
                }
            }
        }

        try {
            std::unique_ptr<tTJSVariant> value(LoadTjsDataPack(raw, outerIv));
            if(!value)
                value.reset(LoadStructuredBinary(raw));
            if(!value)
                return TJS_E_INVALIDPARAM;
            if(result)
                *result = *value;
            return TJS_S_OK;
        } catch(...) {
            return TJS_E_INVALIDPARAM;
        }
    }

    tjs_error MakeDataPackDigest(tTJSVariant *result, tjs_int numparams,
                                 tTJSVariant **param,
                                 iTJSDispatch2 * /*objthis*/) {
        std::uint64_t hash = 1469598103934665603ull;
        const auto addByte = [&hash](std::uint8_t byte) {
            hash ^= byte;
            hash *= 1099511628211ull;
        };
        try {
            for(tjs_int i = 0; i < numparams; ++i) {
                if(!param[i])
                    continue;
                switch(param[i]->Type()) {
                    case tvtString: {
                        const ttstr text = param[i]->GetString();
                        const std::string utf8 = text.AsU8String();
                        for(unsigned char byte : utf8)
                            addByte(byte);
                        break;
                    }
                    case tvtOctet: {
                        if(auto *octet = param[i]->AsOctetNoAddRef()) {
                            const auto *data = octet->GetData();
                            for(tjs_uint k = 0; k < octet->GetLength(); ++k)
                                addByte(data[k]);
                        }
                        break;
                    }
                    case tvtReal: {
                        double value = param[i]->AsReal();
                        std::uint64_t bits = 0;
                        std::memcpy(&bits, &value, sizeof(bits));
                        for(int k = 0; k < 8; ++k)
                            addByte(static_cast<std::uint8_t>(bits >> (k * 8)));
                        break;
                    }
                    case tvtVoid:
                        break;
                    default: {
                        const auto value =
                            static_cast<std::uint64_t>(param[i]->AsInteger());
                        for(int k = 0; k < 8; ++k)
                            addByte(
                                static_cast<std::uint8_t>(value >> (k * 8)));
                        break;
                    }
                }
                addByte(0x7c);
            }
        } catch(...) {
            for(int k = 0; k < 8; ++k)
                addByte(static_cast<std::uint8_t>(hash >> (k * 8)));
        }
        const std::uint32_t digest32 =
            static_cast<std::uint32_t>(hash ^ (hash >> 32));
        if(result)
            *result = static_cast<tjs_int64>(digest32);
        return TJS_S_OK;
    }

    // Scripts.makeDataPackThumb(layer, ext, quality, component) returns an
    // encoded image as an Octet.  BookMarkIO_DataPack places it in front of
    // the structured save data; the image loader discovers the format from
    // the magic bytes, while loadDataPack skips to the structured payload.
    tjs_error MakeDataPackThumb(tTJSVariant *result, tjs_int numparams,
                                tTJSVariant **param,
                                iTJSDispatch2 * /*objthis*/) {
        if(result)
            result->Clear();
        if(numparams < 1 || !param[0] || param[0]->Type() != tvtObject)
            return TJS_S_OK;
        try {
            iTJSDispatch2 *object = param[0]->AsObjectNoAddRef();
            tTJSNI_Layer *layer = nullptr;
            if(!object ||
               TJS_FAILED(object->NativeInstanceSupport(
                   TJS_NIS_GETINSTANCE, tTJSNC_Layer::ClassID,
                   reinterpret_cast<iTJSNativeInstance **>(&layer))) ||
               !layer)
                return TJS_S_OK;
            iTVPBaseBitmap *image = layer->GetMainImage();
            if(!image)
                return TJS_S_OK;

            ttstr ext(TJS_W("jpg"));
            if(numparams >= 2 && param[1] && param[1]->Type() == tvtString) {
                ttstr requested = param[1]->GetString();
                requested.ToLowerCase();
                if(requested.StartsWith(TJS_W(".")))
                    requested = requested.SubString(1, requested.GetLen() - 1);
                if(requested == TJS_W("png") || requested == TJS_W("jpg") ||
                   requested == TJS_W("jpeg"))
                    ext = requested == TJS_W("jpeg") ? ttstr(TJS_W("jpg"))
                                                     : requested;
            }
            iTJSDispatch2 *meta = TJSCreateDictionaryObject();
            try {
                if(numparams >= 3 && param[2] && param[2]->Type() != tvtVoid) {
                    tTJSVariant quality((tjs_int)param[2]->AsInteger());
                    meta->PropSet(TJS_MEMBERENSURE, TJS_W("quality"), nullptr,
                                  &quality, meta);
                }
                ttstr temp = TVPGetTemporaryName();
                try {
                    TVPSaveImage(temp, ext, image, meta);
                } catch(...) {
                    TVPRemoveFile(temp);
                    throw;
                }
                std::vector<std::uint8_t> raw;
                const bool ok = ReadStorageFile(temp, raw);
                TVPRemoveFile(temp);
                if(ok && !raw.empty()) {
                    tTJSVariantOctet *octet = TJSAllocVariantOctet(
                        raw.data(), static_cast<tjs_uint>(raw.size()));
                    if(octet) {
                        if(result)
                            *result = octet;
                        octet->Release();
                    }
                }
            } catch(...) {
                meta->Release();
                throw;
            }
            meta->Release();
        } catch(...) {
            if(result)
                result->Clear();
        }
        return TJS_S_OK;
    }

    bool SaveOctetData(const ttstr &name, const tTJSVariant &data) {
        const std::uint8_t *bytes = nullptr;
        std::size_t size = 0;
        if(data.Type() == tvtOctet) {
            if(auto *octet = data.AsOctetNoAddRef()) {
                bytes = octet->GetData();
                size = octet->GetLength();
            }
        } else if(data.Type() == tvtString) {
            const ttstr text = data.GetString();
            const std::string utf8 = text.AsU8String();
            return WriteStorageFile(
                name, reinterpret_cast<const std::uint8_t *>(utf8.data()),
                utf8.size());
        }
        if(!bytes)
            return false;
        return WriteStorageFile(name, bytes, size);
    }

    tjs_error SaveOctet(tTJSVariant *result, tjs_int numparams,
                        tTJSVariant **param, iTJSDispatch2 * /*objthis*/) {
        bool ok = false;
        try {
            if(numparams >= 2 && param[0] && param[1] &&
               param[0]->Type() == tvtString)
                ok = SaveOctetData(param[0]->GetString(), *param[1]);
        } catch(...) {
            ok = false;
        }
        if(result)
            *result = static_cast<tjs_int>(ok ? 1 : 0);
        return TJS_S_OK;
    }

    tjs_error LoadOctet(tTJSVariant *result, tjs_int numparams,
                        tTJSVariant **param, iTJSDispatch2 * /*objthis*/) {
        if(result)
            result->Clear();
        if(numparams < 1 || !param[0] || param[0]->Type() != tvtString)
            return TJS_E_BADPARAMCOUNT;
        try {
            std::vector<std::uint8_t> raw;
            if(!ReadStorageFile(param[0]->GetString(), raw) || raw.empty())
                return TJS_S_OK;
            tTJSVariantOctet *octet = TJSAllocVariantOctet(
                raw.data(), static_cast<tjs_uint>(raw.size()));
            if(octet) {
                if(result)
                    *result = octet;
                octet->Release();
            }
        } catch(...) {
            if(result)
                result->Clear();
        }
        return TJS_S_OK;
    }

    // Scripts.loadDataPack is assigned by the game's bootstrap script when
    // the native member is missing.  Expose a member that keeps working with
    // thumbnail-prefixed files and cannot be replaced by that fallback.
    class NonOverridableMember : public tTJSDispatch {
        using inherited = tTJSDispatch;

    public:
        using Callback = tjs_error (*)(tTJSVariant *, tjs_int, tTJSVariant **,
                                       iTJSDispatch2 *);
        Callback callback;

        explicit NonOverridableMember(Callback fn) : callback(fn) {}
        tjs_error FuncCall(tjs_uint32 flag, const tjs_char *membername,
                           tjs_uint32 *hint, tTJSVariant *result,
                           tjs_int numparams, tTJSVariant **param,
                           iTJSDispatch2 *objthis) override {
            if(membername)
                return inherited::FuncCall(flag, membername, hint, result,
                                           numparams, param, objthis);
            return callback(result, numparams, param, objthis);
        }
        tjs_error PropGet(tjs_uint32 flag, const tjs_char *membername,
                          tjs_uint32 *hint, tTJSVariant *result,
                          iTJSDispatch2 *objthis) override {
            if(membername)
                return inherited::PropGet(flag, membername, hint, result,
                                          objthis);
            if(result)
                *result = static_cast<iTJSDispatch2 *>(this);
            return TJS_S_OK;
        }
        tjs_error PropSet(tjs_uint32 flag, const tjs_char *membername,
                          tjs_uint32 *hint, const tTJSVariant *param,
                          iTJSDispatch2 *objthis) override {
            if(membername)
                return inherited::PropSet(flag, membername, hint, param,
                                          objthis);
            return TJS_S_OK;
        }
        tjs_error IsInstanceOf(tjs_uint32 flag, const tjs_char *membername,
                               tjs_uint32 *hint, const tjs_char *classname,
                               iTJSDispatch2 *objthis) override {
            if(membername)
                return inherited::IsInstanceOf(flag, membername, hint,
                                               classname, objthis);
            return TJS_S_FALSE;
        }
    };

    void InstallNonOverridableMember(const tjs_char *name,
                                     NonOverridableMember::Callback callback) {
        iTJSDispatch2 *global = TVPGetScriptDispatch();
        if(!global)
            return;
        tTJSVariant scripts;
        if(TJS_FAILED(
               global->PropGet(0, TJS_W("Scripts"), nullptr, &scripts, global)))
            return;
        iTJSDispatch2 *object = scripts.AsObjectNoAddRef();
        if(!object)
            return;
        NonOverridableMember *member = new NonOverridableMember(callback);
        tTJSVariant value(static_cast<iTJSDispatch2 *>(member));
        object->PropSet(TJS_MEMBERENSURE, name, nullptr, &value, object);
        member->Release();
    }

    void InstallDataPackMembers() {
        InstallNonOverridableMember(TJS_W("loadDataPack"), &LoadDataPack);
        InstallNonOverridableMember(TJS_W("makeDataPackThumb"),
                                    &MakeDataPackThumb);
    }
} // namespace

NCB_PRE_REGIST_CALLBACK(InitPlugin_PackinOne);

class PbdDataPack {
public:
    static tjs_error saveDataPack(tTJSVariant *result, tjs_int numparams,
                                  tTJSVariant **param, iTJSDispatch2 *objthis) {
        return SaveDataPack(result, numparams, param, objthis);
    }
    static tjs_error makeDataPackDigest(tTJSVariant *result, tjs_int numparams,
                                        tTJSVariant **param,
                                        iTJSDispatch2 *objthis) {
        return MakeDataPackDigest(result, numparams, param, objthis);
    }
};

NCB_ATTACH_CLASS(PbdDataPack, Scripts) {
    RawCallback(TJS_W("saveDataPack"), &PbdDataPack::saveDataPack,
                TJS_STATICMEMBER);
    RawCallback(TJS_W("makeDataPackDigest"), &PbdDataPack::makeDataPackDigest,
                TJS_STATICMEMBER);
};

NCB_POST_REGIST_CALLBACK(InstallDataPackMembers);

class StorageOctet {
public:
    static tjs_error saveOctet(tTJSVariant *result, tjs_int numparams,
                               tTJSVariant **param, iTJSDispatch2 *objthis) {
        return SaveOctet(result, numparams, param, objthis);
    }
    static tjs_error loadOctet(tTJSVariant *result, tjs_int numparams,
                               tTJSVariant **param, iTJSDispatch2 *objthis) {
        return LoadOctet(result, numparams, param, objthis);
    }
};

NCB_ATTACH_CLASS(StorageOctet, Storages) {
    RawCallback(TJS_W("saveOctet"), &StorageOctet::saveOctet, TJS_STATICMEMBER);
    RawCallback(TJS_W("loadOctet"), &StorageOctet::loadOctet, TJS_STATICMEMBER);
};
