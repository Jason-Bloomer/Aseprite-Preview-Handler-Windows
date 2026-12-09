#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <vector>

namespace TinyInflate {

struct BitReader {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t bytePos = 0;
    uint32_t bitBuf = 0;
    int bitCount = 0;

    void fill(int n) noexcept {
        while (bitCount < n && bytePos < size) {
            bitBuf |= static_cast<uint32_t>(data[bytePos++]) << bitCount;
            bitCount += 8;
        }
    }

    uint32_t readBits(int n) noexcept {
        if (n == 0) return 0;
        fill(n);
        uint32_t val = bitBuf & ((1u << n) - 1u);
        bitBuf >>= n;
        bitCount -= n;
        return val;
    }

    void alignToByte() noexcept {
        int drop = bitCount & 7;
        bitBuf >>= drop;
        bitCount -= drop;
    }

    bool readBytes(uint8_t* dst, size_t count) noexcept {
        alignToByte();
        while (bitCount >= 8 && count > 0) {
            *dst++ = static_cast<uint8_t>(bitBuf & 0xFFu);
            bitBuf >>= 8;
            bitCount -= 8;
            --count;
        }
        if (bytePos + count > size) return false;
        if (count > 0) {
            std::memcpy(dst, data + bytePos, count);
            bytePos += count;
        }
        return true;
    }
};

struct HuffmanTree {
    static constexpr int MAX_BITS = 15;
    static constexpr int MAX_SYMS = 288;

    uint16_t counts[MAX_BITS + 1]{};
    uint16_t symbols[MAX_SYMS]{};

    bool build(const uint8_t* lengths, int numSyms) noexcept {
        if (numSyms > MAX_SYMS) return false;
        std::memset(counts, 0, sizeof(counts));
        for (int i = 0; i < numSyms; ++i) {
            if (lengths[i] > MAX_BITS) return false;
            counts[lengths[i]]++;
        }
        counts[0] = 0;

        uint16_t offsets[MAX_BITS + 1]{};
        uint16_t sum = 0;
        for (int b = 1; b <= MAX_BITS; ++b) {
            offsets[b] = sum;
            sum = static_cast<uint16_t>(sum + counts[b]);
        }
        for (int i = 0; i < numSyms; ++i) {
            uint8_t len = lengths[i];
            if (len != 0) symbols[offsets[len]++] = static_cast<uint16_t>(i);
        }
        return true;
    }

    int decode(BitReader& br) const noexcept {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= MAX_BITS; ++len) {
            br.fill(1);
            if (br.bitCount < 1) return -1;
            code |= static_cast<int>(br.bitBuf & 1u);
            br.bitBuf >>= 1;
            br.bitCount -= 1;

            int count = counts[len];
            if (code - count < first) return symbols[index + (code - first)];
            index += count;
            first = (first + count) << 1;
            code <<= 1;
        }
        return -1;
    }
};

inline bool InflateRaw(const uint8_t* src, size_t srcSize, std::vector<uint8_t>& out, size_t maxOutputBytes = 256ull * 1024 * 1024) {
    out.clear();
    BitReader br{ src, srcSize, 0, 0, 0 };

    static constexpr uint16_t kLenBase[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,
        35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    static constexpr uint8_t kLenExtra[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,
        3,3,3,3,4,4,4,4,5,5,5,5,0
    };
    static constexpr uint16_t kDistBase[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,
        257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
    };
    static constexpr uint8_t kDistExtra[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,
        7,7,8,8,9,9,10,10,11,11,12,12,13,13
    };
    static constexpr uint8_t kCodeLenOrder[19] = {
        16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
    };

    bool finalBlock = false;
    while (!finalBlock) {
        br.fill(3);
        if (br.bitCount < 3) return false;
        finalBlock = (br.readBits(1) != 0);
        uint32_t btype = br.readBits(2);

        if (btype == 0) {
            uint8_t hdr[4];
            if (!br.readBytes(hdr, 4)) return false;
            uint16_t len = static_cast<uint16_t>(hdr[0] | (hdr[1] << 8));
            uint16_t nlen = static_cast<uint16_t>(hdr[2] | (hdr[3] << 8));
            if (static_cast<uint16_t>(len ^ 0xFFFFu) != nlen) return false;
            if (out.size() + len > maxOutputBytes) return false;
            size_t oldSize = out.size();
            out.resize(oldSize + len);
            if (!br.readBytes(out.data() + oldSize, len)) return false;
        } else if (btype == 1 || btype == 2) {
            HuffmanTree litLenTree{}, distTree{};
            if (btype == 1) {
                uint8_t litLens[288];
                for (int i = 0; i <= 143; ++i) litLens[i] = 8;
                for (int i = 144; i <= 255; ++i) litLens[i] = 9;
                for (int i = 256; i <= 279; ++i) litLens[i] = 7;
                for (int i = 280; i <= 287; ++i) litLens[i] = 8;
                uint8_t distLens[32];
                std::memset(distLens, 5, sizeof(distLens));
                if (!litLenTree.build(litLens, 288) || !distTree.build(distLens, 32)) return false;
            } else {
                int hlit = static_cast<int>(br.readBits(5)) + 257;
                int hdist = static_cast<int>(br.readBits(5)) + 1;
                int hclen = static_cast<int>(br.readBits(4)) + 4;
                if (hlit > 286 || hdist > 30) return false;

                uint8_t codeLens[19]{};
                for (int i = 0; i < hclen; ++i) codeLens[kCodeLenOrder[i]] = static_cast<uint8_t>(br.readBits(3));
                HuffmanTree codeLenTree{};
                if (!codeLenTree.build(codeLens, 19)) return false;

                uint8_t lengths[320]{};
                int total = hlit + hdist, idx = 0;
                while (idx < total) {
                    int sym = codeLenTree.decode(br);
                    if (sym < 0) return false;
                    if (sym < 16) {
                        lengths[idx++] = static_cast<uint8_t>(sym);
                    } else if (sym == 16) {
                        if (idx == 0) return false;
                        int rep = static_cast<int>(br.readBits(2)) + 3;
                        uint8_t prev = lengths[idx - 1];
                        if (idx + rep > total) return false;
                        while (rep--) lengths[idx++] = prev;
                    } else if (sym == 17) {
                        int rep = static_cast<int>(br.readBits(3)) + 3;
                        if (idx + rep > total) return false;
                        while (rep--) lengths[idx++] = 0;
                    } else if (sym == 18) {
                        int rep = static_cast<int>(br.readBits(7)) + 11;
                        if (idx + rep > total) return false;
                        while (rep--) lengths[idx++] = 0;
                    } else {
                        return false;
                    }
                }
                if (!litLenTree.build(lengths, hlit) || !distTree.build(lengths + hlit, hdist)) return false;
            }

            for (;;) {
                int sym = litLenTree.decode(br);
                if (sym < 0) return false;
                if (sym < 256) {
                    if (out.size() + 1 > maxOutputBytes) return false;
                    out.push_back(static_cast<uint8_t>(sym));
                } else if (sym == 256) {
                    break;
                } else {
                    int lenIdx = sym - 257;
                    if (lenIdx < 0 || lenIdx >= 29) return false;
                    size_t length = kLenBase[lenIdx] + br.readBits(kLenExtra[lenIdx]);

                    int distSym = distTree.decode(br);
                    if (distSym < 0 || distSym >= 30) return false;
                    size_t dist = kDistBase[distSym] + br.readBits(kDistExtra[distSym]);
                    if (dist == 0 || dist > out.size()) return false;
                    if (out.size() + length > maxOutputBytes) return false;

                    size_t pos = out.size();
                    out.resize(pos + length);
                    for (size_t k = 0; k < length; ++k) out[pos + k] = out[pos + k - dist];
                }
            }
        } else {
            return false;
        }
    }
    return true;
}

inline bool InflateZlib(const uint8_t* src, size_t srcSize, std::vector<uint8_t>& out, size_t maxOutputBytes = 256ull * 1024 * 1024) {
    if (!src || srcSize < 6) return false;
    uint8_t cmf = src[0], flg = src[1];
    if ((cmf & 0x0Fu) != 8) return false;
    if (((static_cast<uint16_t>(cmf) << 8) | flg) % 31 != 0) return false;
    size_t offset = 2;
    if (flg & 0x20u) {
        if (srcSize < 10) return false;
        offset += 4;
    }
    return InflateRaw(src + offset, srcSize - offset - 4, out, maxOutputBytes);
}

} // namespace TinyInflate
