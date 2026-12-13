// SPDX-License-Identifier: Apache-2.0
// Exhaustive check of convertAlacConfig over every plausible sample rate, channel counts 0 to 10 and four bit depths.
#include "../interfaces/compat/codec2/qti_alac_config.h"

#include <array>
#include <cstdio>
#include <cstdlib>

using sheng::codec2::convertAlacConfig;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); std::abort(); } } while (0)

namespace {
void be32(uint8_t* p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
void le32(uint8_t* p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
uint32_t rd_le(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }
bool plausible(uint32_t r) { return r >= 8000 && r <= 384000; }
uint32_t swap32(uint32_t v) { return v >> 24 | (v >> 8 & 0xff00) | (v << 8 & 0xff0000) | v << 24; }
}  // namespace

int main() {
    uint64_t converted = 0, ambiguous = 0, checks = 0;
    for (uint32_t rate = 8000; rate <= 384000; ++rate) {
        // A rate is ambiguous only if its byte-swapped value is also a plausible rate.
        const bool expectConvert = !plausible(swap32(rate));
        for (uint8_t channels = 0; channels <= 10; ++channels)
        for (uint8_t depth : {16, 20, 24, 32})
        for (uint32_t frames : {1u, 4096u, 0xffffffffu})
        for (int hints = 0; hints < 2; ++hints) {
            std::array<uint8_t, 24> in{};
            be32(&in[0], frames); in[4] = 0; in[5] = depth; in[6] = 40; in[7] = 10; in[8] = 14; in[9] = channels;
            in[10] = 0x12; in[11] = 0x34;
            if (hints) { be32(&in[12], 0x00010000 + channels); be32(&in[16], 123456); }
            be32(&in[20], rate);
            const auto original = in;
            std::array<uint8_t, 24> out; out.fill(0xa5);
            const bool ok = convertAlacConfig(in.data(), 24, out.data());
            CHECK(in == original);                    // the source buffer is never written
            ++checks;
            const bool unrepresentable = !hints && uint64_t(frames) * channels * ((depth + 7) / 8) + uint64_t(channels) * 128 > 0xffffffffull;
            CHECK(ok == (expectConvert && !unrepresentable && channels >= 1 && channels <= 8));
            if (!ok) { for (uint8_t b : out) CHECK(b == 0xa5); ++ambiguous; continue; }  // target untouched
            ++converted;
            CHECK(rd_le(&out[0]) == frames && out[4] == 0 && out[5] == depth && out[6] == 40 && out[7] == 10 &&
                  out[8] == 14 && out[9] == channels);
            CHECK(out[10] == 0x34 && out[11] == 0x12 && rd_le(&out[20]) == rate);
            if (hints) CHECK(rd_le(&out[12]) == 0x00010000u + channels && rd_le(&out[16]) == 123456);
            else CHECK(rd_le(&out[12]) != 0 && rd_le(&out[16]) == uint64_t(rate) * channels * depth);
            // The converted output is native order and must not be converted a second time.
            std::array<uint8_t, 24> again; again.fill(0x5a);
            CHECK(!convertAlacConfig(out.data(), 24, again.data()));
            for (uint8_t b : again) CHECK(b == 0x5a);
            // In-place conversion matches out-of-place conversion.
            auto inplace = in;
            CHECK(convertAlacConfig(inplace.data(), 24, inplace.data()) && inplace == out);
        }
    }
    std::printf("ALAC exhaustive: %llu conversions checked, %llu converted, %llu declined\n",
                (unsigned long long)checks, (unsigned long long)converted, (unsigned long long)ambiguous);
    return 0;
}
