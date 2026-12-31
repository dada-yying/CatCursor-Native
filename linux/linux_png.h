#pragma once

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace catlinux {

// Tiny dependency-free PNG writer (stored deflate blocks). Input: premultiplied ARGB32 as produced by Canvas2D.
inline bool savePremulArgbAsPng(const std::string& path, const uint32_t* px, int w, int h, bool whiteBg) {
    static const std::array<uint32_t, 256> crcTable = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t n = 0; n < 256; ++n) {
            uint32_t c = n;
            for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            t[n] = c;
        }
        return t;
    }();

    std::vector<uint8_t> raw;
    raw.reserve(static_cast<size_t>(h) * (static_cast<size_t>(w) * 4 + 1));
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        for (int x = 0; x < w; ++x) {
            uint32_t p = px[static_cast<size_t>(y) * w + x];
            uint32_t a = p >> 24, r = (p >> 16) & 255u, g = (p >> 8) & 255u, b = p & 255u;
            if (whiteBg) {
                r += 255u - a; g += 255u - a; b += 255u - a; a = 255u;
            } else if (a > 0) {
                r = r * 255u / a; g = g * 255u / a; b = b * 255u / a;
            }
            for (uint32_t v : {r, g, b, a}) raw.push_back(static_cast<uint8_t>(v > 255u ? 255u : v));
        }
    }

    auto be32 = [](std::vector<uint8_t>& o, uint32_t v) {
        for (int s = 24; s >= 0; s -= 8) o.push_back(static_cast<uint8_t>(v >> s));
    };

    std::vector<uint8_t> z{0x78, 0x01};
    uint32_t a1 = 1, a2 = 0;
    for (uint8_t v : raw) { a1 = (a1 + v) % 65521u; a2 = (a2 + a1) % 65521u; }
    for (size_t off = 0; off < raw.size();) {
        size_t n = raw.size() - off;
        if (n > 65535) n = 65535;
        z.push_back(off + n == raw.size() ? 1 : 0);
        z.push_back(static_cast<uint8_t>(n)); z.push_back(static_cast<uint8_t>(n >> 8));
        z.push_back(static_cast<uint8_t>(~n)); z.push_back(static_cast<uint8_t>(~n >> 8));
        z.insert(z.end(), raw.begin() + static_cast<long>(off), raw.begin() + static_cast<long>(off + n));
        off += n;
    }
    be32(z, (a2 << 16) | a1);

    std::vector<uint8_t> out{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    auto chunk = [&](const char* type, const std::vector<uint8_t>& data) {
        be32(out, static_cast<uint32_t>(data.size()));
        size_t start = out.size();
        out.insert(out.end(), type, type + 4);
        out.insert(out.end(), data.begin(), data.end());
        uint32_t c = 0xFFFFFFFFu;
        for (size_t i = start; i < out.size(); ++i) c = crcTable[(c ^ out[i]) & 255u] ^ (c >> 8);
        be32(out, ~c);
    };
    std::vector<uint8_t> ihdr;
    be32(ihdr, static_cast<uint32_t>(w));
    be32(ihdr, static_cast<uint32_t>(h));
    for (uint8_t v : {8, 6, 0, 0, 0}) ihdr.push_back(v);
    chunk("IHDR", ihdr);
    chunk("IDAT", z);
    chunk("IEND", {});

    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
    return (std::fclose(f) == 0) && ok;
}

} // namespace catlinux
