// Writes single-colour RGBA images. The game stores the dirt of a vehicle as 2048 x 2048 PNG
// masks; a clean vehicle has uniform masks, so no image library is needed.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace png {
struct Bits {  // deflate bit writer
    std::string out;
    uint32_t acc = 0;
    int n = 0;

    void put(uint32_t v, int c) {
        acc |= v << n;
        n += c;
        while (n >= 8) {
            out += (char)acc;
            acc >>= 8;
            n -= 8;
        }
    }

    void huff(uint32_t v, int c) {
        uint32_t r = 0;
        for (int i = 0; i < c; i++)
            r |= (v >> i & 1) << (c - 1 - i);
        put(r, c);
    }

    void flush() {
        if (n) {
            out += (char)acc;
            acc = 0;
            n = 0;
        }
    }
};

static uint32_t Crc(const std::string& s) {
    static uint32_t t[256];
    if (!t[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++)
                c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
    uint32_t c = ~0u;
    for (unsigned char b : s)
        c = t[(c ^ b) & 255] ^ (c >> 8);
    return ~c;
}

static std::string Be(uint32_t v) {
    return {(char)(v >> 24), (char)(v >> 16), (char)(v >> 8), (char)v};
}

static void Chunk(std::string& f, const std::string& type, const std::string& data) {
    f += Be((uint32_t)data.size()) + type + data + Be(Crc(type + data));
}

static std::string Uniform(int size, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    // Row filters: the first row stores one pixel and zeros ("Sub"), all others repeat it ("Up"),
    // so the raw data consists almost entirely of zeros.
    std::vector<uint8_t> raw((size_t)(size * 4 + 1) * size, 0);
    raw[0] = 1;
    raw[1] = r;
    raw[2] = g;
    raw[3] = b;
    raw[4] = a;
    for (int y = 1; y < size; y++)
        raw[(size_t)y * (size * 4 + 1)] = 2;
    Bits z;
    z.out = "\x78\x01";
    z.put(1, 1);
    z.put(1, 2);  // one block, fixed Huffman codes
    auto lit = [&](int v) {
        if (v < 144)
            z.huff(0x30 + v, 8);
        else
            z.huff(0x190 + v - 144, 9);
    };
    static const int base[] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                               31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const int extra[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    for (size_t i = 0; i < raw.size();) {
        size_t run = 0;
        if (i)
            while (run < 258 && i + run < raw.size() && raw[i + run] == raw[i - 1])
                run++;
        if (run < 3) {
            lit(raw[i++]);
            continue;
        }
        int c = 28;
        while (base[c] > (int)run)
            c--;
        if (c < 23)
            z.huff(c + 1, 7);
        else
            z.huff(0xC0 + c - 23, 8);
        z.put((uint32_t)run - base[c], extra[c]);
        z.huff(0, 5);  // distance 1
        i += run;
    }
    z.huff(0, 7);
    z.flush();
    uint32_t s1 = 1, s2 = 0;
    for (uint8_t v : raw) {
        s1 = (s1 + v) % 65521;
        s2 = (s2 + s1) % 65521;
    }
    z.out += Be(s2 << 16 | s1);
    std::string f("\x89PNG\r\n\x1a\n", 8);
    Chunk(f, "IHDR", Be(size) + Be(size) + std::string("\x08\x06\x00\x00\x00", 5));
    Chunk(f, "IDAT", z.out);
    Chunk(f, "IEND", "");
    return f;
}
}  // namespace png
