// src/Hxv4Archive.h — Self-contained Hxv4 (CxdecV2) table decryptor, SipHash/BLAKE2s lookup & DripValue stream filter
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace krkr::hxv4 {

struct DripRecord {
    uint32_t param;
    uint32_t op_rva;
};

struct FilterBoundary {
    uint32_t pos0 = 0;
    uint32_t pos1 = 0;
    uint32_t key = 0;
    uint8_t byte0 = 0;
    uint8_t byte1 = 0;
};

class FilterRuntimeState {
public:
    FilterRuntimeState() = default;
    explicit FilterRuntimeState(const std::array<uint8_t, 48> &seed_state);

    void Apply(uint8_t *data, uint64_t offset, size_t size) const;
    [[nodiscard]] bool IsActive() const { return active_; }

private:
    static FilterBoundary InitBoundary(uint64_t value, bool null_mode);
    static void ApplyBoundary(uint8_t *data, const FilterBoundary &boundary,
                              uint64_t chunk_start, size_t buffer_start,
                              size_t size);

    FilterBoundary boundary0_{};
    FilterBoundary boundary1_{};
    uint64_t split_offset_ = 0;
    std::array<uint8_t, 16> bulk_key_{};
    bool has_bulk_ = false;
    bool active_ = false;
};

class DripProgram {
public:
    static DripProgram EmbeddedMaidKyouiku();

    [[nodiscard]] uint32_t EvalLane(uint32_t lane_index, uint32_t seed) const;
    [[nodiscard]] uint64_t Get64FromU32(uint32_t value) const;
    [[nodiscard]] std::array<uint8_t, 48> BuildFilterState(uint64_t key,
                                                           uint16_t open_flag) const;

    std::array<uint8_t, 32> hxv4_key{};
    std::array<uint8_t, 24> hxv4_nonce0{};
    std::array<uint8_t, 24> hxv4_nonce1{};
    std::array<uint32_t, 6> holder_words{};
    std::vector<uint32_t> context_u32;
    std::array<std::vector<DripRecord>, 128> lanes;

private:
    uint32_t EvalRecords(const std::vector<DripRecord> &records, size_t &pc,
                         uint32_t result, uint32_t seed, uint32_t &scratch) const;
};

struct Hxv4Record {
    uint64_t domain_hash = 0; // little-endian view of 8-byte SipHash-2-4 digest
    std::array<uint8_t, 32> file_hash{};
    uint32_t packed = 0;
    uint16_t archive_slot = 0;
    uint16_t filter_flag = 0;
    uint64_t key = 0;
};

struct Hxv4LookupKey {
    uint64_t domain_hash = 0;
    std::array<uint8_t, 32> file_hash{};

    bool operator==(const Hxv4LookupKey &rhs) const noexcept {
        return domain_hash == rhs.domain_hash && file_hash == rhs.file_hash;
    }
};

struct Hxv4LookupKeyHash {
    size_t operator()(const Hxv4LookupKey &k) const noexcept {
        uint64_t h = k.domain_hash ^ 0x9e3779b97f4a7c15ULL;
        uint64_t f0 = 0, f1 = 0;
        for(int i = 0; i < 8; ++i) {
            f0 |= static_cast<uint64_t>(k.file_hash[i]) << (i * 8);
            f1 |= static_cast<uint64_t>(k.file_hash[i + 8]) << (i * 8);
        }
        h ^= f0 + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
        h ^= f1 + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
        return static_cast<size_t>(h);
    }
};

struct Hxv4ItemKey {
    uint64_t key = 0;
    uint16_t open_flag = 0;
    bool valid = false;
};

// Pure crypto helpers exposed for isolated unit tests
bool XChaCha20Poly1305Decrypt(const uint8_t key[32], const uint8_t nonce[24],
                              const uint8_t tag[16], const uint8_t *ciphertext,
                              size_t len, std::vector<uint8_t> &plaintext_out);
uint64_t SipHash24U64(const uint8_t *data, size_t len, const uint8_t key[16]);
std::array<uint8_t, 32> Blake2s256(const uint8_t *data, size_t len);

// Compute Hxv4 path_hash / file_hash using UTF-16LE(input || "xp3hnp")
uint64_t ComputeHxv4PathHash(std::u16string_view dir_lower_with_slash,
                             std::u16string_view extra = u"xp3hnp");
std::array<uint8_t, 32> ComputeHxv4FileHash(std::u16string_view file_lower,
                                            std::u16string_view extra = u"xp3hnp");

// Parse decrypted Hxv4 payload (uint32 uncompressed_size + zlib TJS big-endian Variant)
bool DecryptAndParseHxv4Table(const uint8_t *encrypted_payload, size_t size,
                              uint16_t descriptor_flags,
                              const DripProgram &program,
                              std::vector<Hxv4Record> &records_out);

class Hxv4ArchiveIndex {
public:
    bool Build(const uint8_t *encrypted_payload, size_t payload_size,
               uint16_t descriptor_flags,
               const std::vector<std::u16string> &sorted_item_names);

    [[nodiscard]] bool IsReady() const { return ready_; }
    [[nodiscard]] size_t RecordCount() const { return lookup_.size(); }

    // Resolve normalized in-archive path (lowercase, '/' separators, no leading '/')
    bool TryResolvePath(std::u16string_view normalized_path,
                        uint32_t &out_item_index) const;

    // Build stream filter for a resolved item index
    bool BuildItemFilter(uint32_t item_index,
                         FilterRuntimeState &out_filter) const;

private:
    bool ready_ = false;
    DripProgram program_{};
    std::unordered_map<Hxv4LookupKey, uint32_t, Hxv4LookupKeyHash> lookup_;
    std::vector<Hxv4ItemKey> item_keys_;
};

} // namespace krkr::hxv4
