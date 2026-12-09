#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <algorithm>
#include "TinyInflate.h"

namespace Aseprite {

struct RGBA { uint8_t r = 0, g = 0, b = 0, a = 0; };

enum class LoopDirection : uint8_t {
    Forward = 0, Reverse = 1, PingPong = 2, PingPongReverse = 3
};

struct Tag {
    uint16_t fromFrame = 0;
    uint16_t toFrame = 0;
    LoopDirection direction = LoopDirection::Forward;
    uint16_t repeat = 0;
    std::string name;
};

struct Layer {
    uint16_t flags = 0;
    uint16_t type = 0;
    uint16_t childLevel = 0;
    uint16_t blendMode = 0;
    uint8_t  opacity = 255;
    uint32_t tilesetIndex = 0;
    bool     effectiveVisible = true;
    std::string name;

    bool isVisible()    const noexcept { return (flags & 0x01u) != 0; }
    bool isBackground() const noexcept { return (flags & 0x08u) != 0; }
};

struct Cel {
    uint16_t layerIndex = 0;
    int16_t  x = 0, y = 0;
    uint8_t  opacity = 255;
    uint16_t celType = 0;
    int16_t  zIndex = 0;
    uint16_t width = 0, height = 0;
    uint16_t linkedFrame = 0;
    uint16_t bitsPerTile = 32;
    uint32_t tileIdMask = 0x1FFFFFFFu;
    uint32_t xFlipMask = 0x20000000u;
    uint32_t yFlipMask = 0x40000000u;
    uint32_t dFlipMask = 0x80000000u;
    std::vector<uint8_t> data;
};

struct Tileset {
    uint32_t id = 0, flags = 0, numTiles = 0;
    uint16_t tileWidth = 0, tileHeight = 0;
    int16_t  baseIndex = 1;
    std::string name;
    std::vector<uint8_t> compressedPixels;
};

struct Frame {
    uint16_t durationMs = 100;
    std::vector<Cel> cels;
};

class Document {
public:
    uint16_t width = 0, height = 0, colorDepth = 32;
    uint32_t headerFlags = 0;
    uint8_t  transparentIndex = 0, pixelWidth = 1, pixelHeight = 1;
    int16_t  gridX = 0, gridY = 0;
    uint16_t gridWidth = 16, gridHeight = 16;

    std::vector<RGBA>    palette;
    std::vector<Layer>   layers;
    std::vector<Frame>   frames;
    std::vector<Tag>     tags;
    std::vector<Tileset> tilesets;

    bool isLoaded() const noexcept { return width > 0 && height > 0 && !frames.empty(); }

    void Clear() noexcept {
        for (auto& f : frames) {
            for (auto& c : f.cels) { c.data.clear(); c.data.shrink_to_fit(); }
            f.cels.clear(); f.cels.shrink_to_fit();
        }
        frames.clear();   frames.shrink_to_fit();
        layers.clear();   layers.shrink_to_fit();
        tags.clear();     tags.shrink_to_fit();
        palette.clear();  palette.shrink_to_fit();
        for (auto& ts : tilesets) { ts.compressedPixels.clear(); ts.compressedPixels.shrink_to_fit(); }
        tilesets.clear(); tilesets.shrink_to_fit();
        width = height = 0; colorDepth = 32; headerFlags = 0;
        transparentIndex = 0; pixelWidth = pixelHeight = 1;
    }

    bool Parse(const uint8_t* data, size_t size) {
        Clear();
        if (!data || size < 128) return false;
        Cursor cur{ data, size, 0 };

        (void)cur.u32();
        if (cur.u16() != 0xA5E0u) return false;

        uint16_t numFrames = cur.u16();
        width = cur.u16(); height = cur.u16(); colorDepth = cur.u16();
        headerFlags = cur.u32();
        uint16_t deprecatedSpeed = cur.u16();
        cur.skip(8);
        transparentIndex = cur.u8();
        cur.skip(3);
        uint16_t numColors = cur.u16();
        pixelWidth = cur.u8(); pixelHeight = cur.u8();
        gridX = cur.i16(); gridY = cur.i16();
        gridWidth = cur.u16(); gridHeight = cur.u16();
        cur.skip(84);

        if (width == 0 || height == 0 || numFrames == 0) return false;
        if (colorDepth != 32 && colorDepth != 16 && colorDepth != 8) return false;
        if (pixelWidth == 0 || pixelHeight == 0) { pixelWidth = 1; pixelHeight = 1; }
        if (numColors == 0) numColors = 256;
        palette.assign(std::max<size_t>(256, numColors), RGBA{ 0, 0, 0, 255 });

        frames.reserve(numFrames);
        bool hasNewPalette = false;

        for (uint16_t fi = 0; fi < numFrames; ++fi) {
            if (cur.remaining() < 16) break;
            size_t frameStart = cur.pos;
            uint32_t bytesInFrame = cur.u32();
            if (cur.u16() != 0xF1FAu) { Clear(); return false; }
            uint16_t oldChunks = cur.u16();
            uint16_t durationMs = cur.u16();
            cur.skip(2);
            uint32_t newChunks = cur.u32();

            uint32_t numChunks = (newChunks != 0) ? newChunks : oldChunks;
            if (durationMs == 0) durationMs = (deprecatedSpeed > 0) ? deprecatedSpeed : 100;

            Frame frame;
            frame.durationMs = durationMs;
            size_t frameEnd = (frameStart + bytesInFrame <= size) ? (frameStart + bytesInFrame) : size;

            for (uint32_t ci = 0; ci < numChunks; ++ci) {
                if (cur.pos + 6 > frameEnd) break;
                size_t chunkStart = cur.pos;
                uint32_t chunkSize = cur.u32();
                uint16_t chunkType = cur.u16();
                if (chunkSize < 6 || chunkStart + chunkSize > frameEnd) { cur.pos = frameEnd; break; }
                Cursor ccur{ data + chunkStart + 6, chunkSize - 6, 0 };

                switch (chunkType) {
                    case 0x0004: if (!hasNewPalette) parseOldPalette(ccur, false); break;
                    case 0x0011: if (!hasNewPalette) parseOldPalette(ccur, true);  break;
                    case 0x2019: hasNewPalette = true; parseNewPalette(ccur);      break;
                    case 0x2004: parseLayer(ccur);                                 break;
                    case 0x2005: parseCel(ccur, frame);                            break;
                    case 0x2018: parseTags(ccur);                                  break;
                    case 0x2023: parseTileset(ccur);                               break;
                    default: break;
                }
                cur.pos = chunkStart + chunkSize;
            }
            cur.pos = frameEnd;
            frames.push_back(std::move(frame));
        }

        computeEffectiveLayerVisibility();
        return !frames.empty();
    }

    bool CompositeFrame(size_t frameIndex, bool includeHiddenLayers,
                        std::vector<uint8_t>& outRGBA, std::vector<uint8_t>& scratch) const {
        if (!isLoaded() || frameIndex >= frames.size()) return false;
        outRGBA.assign(static_cast<size_t>(width) * height * 4u, 0);
        const Frame& frame = frames[frameIndex];
        if (frame.cels.empty()) return true;

        struct DrawItem { const Cel* cel; int order, zIndex, layerIdx; };
        std::vector<DrawItem> drawList;
        drawList.reserve(frame.cels.size());

        for (const auto& cel : frame.cels) {
            if (cel.layerIndex >= layers.size()) continue;
            const Layer& layer = layers[cel.layerIndex];
            if (layer.type == 1) continue;
            if (!includeHiddenLayers && !layer.effectiveVisible) continue;
            drawList.push_back({ &cel, static_cast<int>(cel.layerIndex) + cel.zIndex, cel.zIndex, cel.layerIndex });
        }

        std::sort(drawList.begin(), drawList.end(), [](const DrawItem& a, const DrawItem& b) {
            if (a.order != b.order) return a.order < b.order;
            if (a.zIndex != b.zIndex) return a.zIndex < b.zIndex;
            return a.layerIdx < b.layerIdx;
        });

        const bool layerOpacityValid = (headerFlags & 1u) != 0;
        std::vector<uint8_t> tileSheetScratch;

        for (const auto& item : drawList) {
            const Cel* cel = item.cel;
            const Layer& layer = layers[cel->layerIndex];

            const Cel* srcCel = cel;
            int depth = 0;
            while (srcCel && srcCel->celType == 1 && depth < 16) {
                srcCel = findCel(srcCel->linkedFrame, srcCel->layerIndex);
                ++depth;
            }
            if (!srcCel || srcCel->celType == 1) continue;

            uint8_t combinedOpacity = mul255(cel->opacity, layerOpacityValid ? layer.opacity : 255);
            if (combinedOpacity == 0) continue;

            if (srcCel->celType == 0 || srcCel->celType == 2) {
                const uint8_t* pixels = nullptr;
                const size_t expected = static_cast<size_t>(srcCel->width) * srcCel->height * (colorDepth / 8u);
                if (srcCel->celType == 0) {
                    if (srcCel->data.size() < expected) continue;
                    pixels = srcCel->data.data();
                } else {
                    if (!TinyInflate::InflateZlib(srcCel->data.data(), srcCel->data.size(), scratch, expected + 4096)) continue;
                    if (scratch.size() < expected) continue;
                    pixels = scratch.data();
                }
                blitImageCel(outRGBA.data(), pixels, srcCel->width, srcCel->height,
                             cel->x, cel->y, combinedOpacity, layer.blendMode, layer.isBackground());
            } else if (srcCel->celType == 3 && layer.type == 2) {
                const Tileset* ts = findTileset(layer.tilesetIndex);
                if (!ts || ts->compressedPixels.empty() || ts->tileWidth == 0 || ts->tileHeight == 0) continue;
                const size_t entryBytes = srcCel->bitsPerTile / 8u;
                if (entryBytes != 1 && entryBytes != 2 && entryBytes != 4) continue;
                const size_t expectedMap = static_cast<size_t>(srcCel->width) * srcCel->height * entryBytes;
                if (!TinyInflate::InflateZlib(srcCel->data.data(), srcCel->data.size(), scratch, expectedMap + 4096)) continue;
                if (scratch.size() < expectedMap) continue;
                const size_t expectedSheet = static_cast<size_t>(ts->tileWidth) * ts->tileHeight * ts->numTiles * (colorDepth / 8u);
                if (!TinyInflate::InflateZlib(ts->compressedPixels.data(), ts->compressedPixels.size(), tileSheetScratch, expectedSheet + 4096)) continue;
                if (tileSheetScratch.size() < expectedSheet) continue;
                blitTilemapCel(outRGBA.data(), scratch.data(), *srcCel, *ts, tileSheetScratch.data(),
                               cel->x, cel->y, combinedOpacity, layer.blendMode, layer.isBackground());
            }
        }
        return true;
    }

private:
    struct Cursor {
        const uint8_t* data; size_t size; size_t pos;
        size_t remaining() const noexcept { return pos <= size ? size - pos : 0; }
        void skip(size_t n) noexcept { pos = (n <= remaining()) ? (pos + n) : size; }
        uint8_t u8() noexcept { return remaining() >= 1 ? data[pos++] : 0; }
        uint16_t u16() noexcept {
            if (remaining() < 2) { pos = size; return 0; }
            uint16_t v = static_cast<uint16_t>(data[pos] | (data[pos + 1] << 8));
            pos += 2; return v;
        }
        int16_t i16() noexcept { return static_cast<int16_t>(u16()); }
        uint32_t u32() noexcept {
            if (remaining() < 4) { pos = size; return 0; }
            uint32_t v = static_cast<uint32_t>(data[pos]) | (static_cast<uint32_t>(data[pos + 1]) << 8) |
                         (static_cast<uint32_t>(data[pos + 2]) << 16) | (static_cast<uint32_t>(data[pos + 3]) << 24);
            pos += 4; return v;
        }
        std::string str() {
            uint16_t len = u16();
            if (len > remaining()) len = static_cast<uint16_t>(remaining());
            std::string s(reinterpret_cast<const char*>(data + pos), len);
            pos += len; return s;
        }
    };

    void parseOldPalette(Cursor& c, bool scale6to8) {
        uint16_t packets = c.u16();
        size_t idx = 0;
        for (uint16_t p = 0; p < packets && c.remaining() >= 2; ++p) {
            idx += c.u8();
            uint8_t cc = c.u8();
            size_t count = (cc == 0) ? 256u : cc;
            if (idx + count > palette.size()) palette.resize(idx + count, RGBA{ 0, 0, 0, 255 });
            for (size_t i = 0; i < count && c.remaining() >= 3; ++i) {
                uint8_t r = c.u8(), g = c.u8(), b = c.u8();
                if (scale6to8) {
                    r = static_cast<uint8_t>((r << 2) | (r >> 4));
                    g = static_cast<uint8_t>((g << 2) | (g >> 4));
                    b = static_cast<uint8_t>((b << 2) | (b >> 4));
                }
                palette[idx++] = RGBA{ r, g, b, 255 };
            }
        }
    }

    void parseNewPalette(Cursor& c) {
        if (c.remaining() < 20) return;
        uint32_t newSize = std::min<uint32_t>(c.u32(), 65536u);
        uint32_t firstIdx = c.u32(), lastIdx = c.u32();
        c.skip(8);
        if (palette.size() < newSize) palette.resize(newSize, RGBA{ 0, 0, 0, 255 });
        for (uint32_t i = firstIdx; i <= lastIdx && c.remaining() >= 6; ++i) {
            uint16_t flags = c.u16();
            uint8_t r = c.u8(), g = c.u8(), b = c.u8(), a = c.u8();
            if (flags & 1u) (void)c.str();
            if (i >= palette.size()) palette.resize(i + 1, RGBA{ 0, 0, 0, 255 });
            palette[i] = RGBA{ r, g, b, a };
        }
    }

    void parseLayer(Cursor& c) {
        if (c.remaining() < 18) return;
        Layer l;
        l.flags = c.u16(); l.type = c.u16(); l.childLevel = c.u16();
        c.skip(4);
        l.blendMode = c.u16(); l.opacity = c.u8();
        c.skip(3);
        l.name = c.str();
        if (l.type == 2 && c.remaining() >= 4) l.tilesetIndex = c.u32();
        layers.push_back(std::move(l));
    }

    void parseCel(Cursor& c, Frame& frame) {
        if (c.remaining() < 16) return;
        Cel cel;
        cel.layerIndex = c.u16(); cel.x = c.i16(); cel.y = c.i16();
        cel.opacity = c.u8(); cel.celType = c.u16(); cel.zIndex = c.i16();
        c.skip(5);
        if (cel.celType == 0 || cel.celType == 2) {
            if (c.remaining() < 4) return;
            cel.width = c.u16(); cel.height = c.u16();
            size_t rem = c.remaining();
            cel.data.assign(c.data + c.pos, c.data + c.pos + rem);
            c.pos += rem;
        } else if (cel.celType == 1) {
            if (c.remaining() < 2) return;
            cel.linkedFrame = c.u16();
        } else if (cel.celType == 3) {
            if (c.remaining() < 32) return;
            cel.width = c.u16(); cel.height = c.u16(); cel.bitsPerTile = c.u16();
            cel.tileIdMask = c.u32(); cel.xFlipMask = c.u32(); cel.yFlipMask = c.u32(); cel.dFlipMask = c.u32();
            c.skip(10);
            size_t rem = c.remaining();
            cel.data.assign(c.data + c.pos, c.data + c.pos + rem);
            c.pos += rem;
        } else return;
        frame.cels.push_back(std::move(cel));
    }

    void parseTags(Cursor& c) {
        if (c.remaining() < 10) return;
        uint16_t count = c.u16();
        c.skip(8);
        for (uint16_t i = 0; i < count && c.remaining() >= 19; ++i) {
            Tag t;
            t.fromFrame = c.u16(); t.toFrame = c.u16();
            uint8_t dir = c.u8();
            t.direction = (dir <= 3) ? static_cast<LoopDirection>(dir) : LoopDirection::Forward;
            t.repeat = c.u16();
            c.skip(10);
            t.name = c.str();
            tags.push_back(std::move(t));
        }
    }

    void parseTileset(Cursor& c) {
        if (c.remaining() < 30) return;
        Tileset ts;
        ts.id = c.u32(); ts.flags = c.u32(); ts.numTiles = c.u32();
        ts.tileWidth = c.u16(); ts.tileHeight = c.u16(); ts.baseIndex = c.i16();
        c.skip(14);
        ts.name = c.str();
        if (ts.flags & 1u) c.skip(8);
        if ((ts.flags & 2u) && c.remaining() >= 4) {
            uint32_t compLen = c.u32();
            if (compLen <= c.remaining()) {
                ts.compressedPixels.assign(c.data + c.pos, c.data + c.pos + compLen);
                c.pos += compLen;
            }
        }
        tilesets.push_back(std::move(ts));
    }

    void computeEffectiveLayerVisibility() {
        std::vector<bool> levelVisible;
        for (auto& l : layers) {
            if (levelVisible.size() <= l.childLevel) levelVisible.resize(l.childLevel + 1, true);
            bool parentVis = (l.childLevel == 0) ? true : levelVisible[l.childLevel - 1];
            l.effectiveVisible = parentVis && l.isVisible();
            levelVisible[l.childLevel] = l.effectiveVisible;
        }
    }

    const Cel* findCel(uint16_t frameIdx, uint16_t layerIdx) const noexcept {
        if (frameIdx >= frames.size()) return nullptr;
        for (const auto& c : frames[frameIdx].cels) if (c.layerIndex == layerIdx) return &c;
        return nullptr;
    }

    const Tileset* findTileset(uint32_t id) const noexcept {
        for (const auto& ts : tilesets) if (ts.id == id) return &ts;
        return nullptr;
    }

    static inline uint8_t mul255(uint8_t a, uint8_t b) noexcept {
        uint32_t t = static_cast<uint32_t>(a) * b + 128u;
        return static_cast<uint8_t>((t + (t >> 8)) >> 8);
    }

    inline RGBA decodePixel(const uint8_t* src, size_t idx, bool isBg) const noexcept {
        if (colorDepth == 32) {
            const uint8_t* p = src + idx * 4u;
            return RGBA{ p[0], p[1], p[2], p[3] };
        } else if (colorDepth == 16) {
            const uint8_t* p = src + idx * 2u;
            return RGBA{ p[0], p[0], p[0], p[1] };
        } else {
            uint8_t pi = src[idx];
            if (!isBg && pi == transparentIndex) return RGBA{ 0, 0, 0, 0 };
            if (pi < palette.size()) { RGBA c = palette[pi]; if (isBg) c.a = 255; return c; }
            return RGBA{ 0, 0, 0, 0 };
        }
    }

    static inline uint8_t blendChannel(uint8_t b, uint8_t s, uint16_t mode) noexcept {
        switch (mode) {
            case 0: return s;
            case 1: return mul255(b, s);
            case 2: return static_cast<uint8_t>(255 - mul255(255 - b, 255 - s));
            case 3: return (b < 128) ? static_cast<uint8_t>(std::min<int>(255, (2 * b * s) / 255))
                                     : static_cast<uint8_t>(255 - std::min<int>(255, (2 * (255 - b) * (255 - s)) / 255));
            case 4: return std::min(b, s);
            case 5: return std::max(b, s);
            case 6: return (b == 0) ? 0 : (s == 255 ? 255 : static_cast<uint8_t>(std::min<int>(255, (b * 255) / (255 - s))));
            case 7: return (b == 255) ? 255 : (s == 0 ? 0 : static_cast<uint8_t>(255 - std::min<int>(255, ((255 - b) * 255) / s)));
            case 8: return (s < 128) ? static_cast<uint8_t>(std::min<int>(255, (2 * b * s) / 255))
                                     : static_cast<uint8_t>(255 - std::min<int>(255, (2 * (255 - b) * (255 - s)) / 255));
            case 9: {
                float bf = b / 255.0f, sf = s / 255.0f;
                float r = (sf <= 0.5f) ? (bf - (1.0f - 2.0f * sf) * bf * (1.0f - bf))
                                       : (bf + (2.0f * sf - 1.0f) * (std::sqrt(bf) - bf));
                return static_cast<uint8_t>(std::clamp(r * 255.0f + 0.5f, 0.0f, 255.0f));
            }
            case 10: return static_cast<uint8_t>(b > s ? b - s : s - b);
            case 11: return static_cast<uint8_t>(b + s - (2 * b * s) / 255);
            case 16: return static_cast<uint8_t>(std::min<int>(255, b + s));
            case 17: return static_cast<uint8_t>(std::max<int>(0, static_cast<int>(b) - s));
            case 18: return (b == 0) ? 0 : (s == 0 ? 255 : static_cast<uint8_t>(std::min<int>(255, (b * 255) / s)));
            default: return s;
        }
    }

    static inline void blendPixel(uint8_t* dst, RGBA src, uint8_t opacity, uint16_t mode) noexcept {
        uint8_t sa = mul255(src.a, opacity);
        if (sa == 0) return;
        uint8_t da = dst[3];
        if (da == 0 && mode == 0) { dst[0] = src.r; dst[1] = src.g; dst[2] = src.b; dst[3] = sa; return; }
        uint8_t br = (mode == 0) ? src.r : blendChannel(dst[0], src.r, mode);
        uint8_t bg = (mode == 0) ? src.g : blendChannel(dst[1], src.g, mode);
        uint8_t bb = (mode == 0) ? src.b : blendChannel(dst[2], src.b, mode);
        uint8_t cr = static_cast<uint8_t>((br * da + src.r * (255 - da) + 127) / 255);
        uint8_t cg = static_cast<uint8_t>((bg * da + src.g * (255 - da) + 127) / 255);
        uint8_t cb = static_cast<uint8_t>((bb * da + src.b * (255 - da) + 127) / 255);
        uint32_t invSa = 255u - sa;
        uint32_t outA = sa + (da * invSa + 127u) / 255u;
        if (outA == 0) { dst[0] = dst[1] = dst[2] = dst[3] = 0; return; }
        dst[0] = static_cast<uint8_t>(std::min<uint32_t>(255u, (cr * sa * 255u + dst[0] * da * invSa + outA * 127u) / (outA * 255u)));
        dst[1] = static_cast<uint8_t>(std::min<uint32_t>(255u, (cg * sa * 255u + dst[1] * da * invSa + outA * 127u) / (outA * 255u)));
        dst[2] = static_cast<uint8_t>(std::min<uint32_t>(255u, (cb * sa * 255u + dst[2] * da * invSa + outA * 127u) / (outA * 255u)));
        dst[3] = static_cast<uint8_t>(std::min<uint32_t>(255u, outA));
    }

    void blitImageCel(uint8_t* dst, const uint8_t* src, uint16_t cw, uint16_t ch,
                      int16_t cx, int16_t cy, uint8_t op, uint16_t mode, bool isBg) const noexcept {
        int x0 = std::max<int>(0, cx), y0 = std::max<int>(0, cy);
        int x1 = std::min<int>(width, cx + cw), y1 = std::min<int>(height, cy + ch);
        for (int dy = y0; dy < y1; ++dy) {
            int sy = dy - cy;
            for (int dx = x0; dx < x1; ++dx) {
                int sx = dx - cx;
                blendPixel(dst + (static_cast<size_t>(dy) * width + dx) * 4u,
                           decodePixel(src, static_cast<size_t>(sy) * cw + sx, isBg), op, mode);
            }
        }
    }

    void blitTilemapCel(uint8_t* dst, const uint8_t* mapBytes, const Cel& cel, const Tileset& ts,
                        const uint8_t* sheet, int16_t cx, int16_t cy, uint8_t op, uint16_t mode, bool isBg) const noexcept {
        const size_t tilePix = static_cast<size_t>(ts.tileWidth) * ts.tileHeight;
        const size_t eb = cel.bitsPerTile / 8u;
        for (uint16_t ty = 0; ty < cel.height; ++ty) {
            for (uint16_t tx = 0; tx < cel.width; ++tx) {
                size_t idx = (static_cast<size_t>(ty) * cel.width + tx) * eb;
                uint32_t raw = (eb == 1) ? mapBytes[idx]
                             : (eb == 2) ? (mapBytes[idx] | (mapBytes[idx + 1] << 8))
                                         : (static_cast<uint32_t>(mapBytes[idx]) | (mapBytes[idx + 1] << 8) |
                                            (mapBytes[idx + 2] << 16) | (mapBytes[idx + 3] << 24));
                uint32_t tid = raw & cel.tileIdMask;
                if (tid == 0 || tid >= ts.numTiles) continue;
                bool fx = (cel.xFlipMask && (raw & cel.xFlipMask));
                bool fy = (cel.yFlipMask && (raw & cel.yFlipMask));
                bool fd = (cel.dFlipMask && (raw & cel.dFlipMask));
                int bx = cx + tx * ts.tileWidth, by = cy + ty * ts.tileHeight;
                size_t base = static_cast<size_t>(tid) * tilePix;
                for (uint16_t py = 0; py < ts.tileHeight; ++py) {
                    int dy = by + py; if (dy < 0 || dy >= height) continue;
                    for (uint16_t px = 0; px < ts.tileWidth; ++px) {
                        int dx = bx + px; if (dx < 0 || dx >= width) continue;
                        uint16_t sx = fx ? (ts.tileWidth - 1 - px) : px;
                        uint16_t sy = fy ? (ts.tileHeight - 1 - py) : py;
                        if (fd && ts.tileWidth == ts.tileHeight) std::swap(sx, sy);
                        blendPixel(dst + (static_cast<size_t>(dy) * width + dx) * 4u,
                                   decodePixel(sheet, base + static_cast<size_t>(sy) * ts.tileWidth + sx, isBg), op, mode);
                    }
                }
            }
        }
    }
};

} // namespace Aseprite
