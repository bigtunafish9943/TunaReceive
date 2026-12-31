#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

/**
 * A QR code for a short text (up to 213 bytes: versions 1 to 10, medium error correction).
 */
class QrCode
{
public:
    /// The rows of the code, true for dark; empty when the text is too long.
    static std::vector<std::vector<bool>> make(const std::string& text)
    {
        // Per version at medium correction: correction bytes per block, blocks of the first kind,
        // data bytes in those, blocks of the second kind (one byte longer)
        static const int k_Blocks[11][4] = {
            {0, 0, 0, 0}, {10, 1, 16, 0}, {16, 1, 28, 0}, {26, 1, 44, 0}, {18, 2, 32, 0}, {24, 2, 43, 0},
            {16, 4, 27, 0}, {18, 4, 31, 0}, {22, 2, 38, 2}, {22, 3, 36, 2}, {26, 4, 43, 1}
        };
        for (int version = 1; version <= 10; version++) {
            const int* b = k_Blocks[version];
            const int capacity = b[1] * b[2] + b[3] * (b[2] + 1);
            const int countBits = version < 10 ? 8 : 16;
            if (4 + countBits + int(text.size()) * 8 <= capacity * 8) {
                QrCode code(version);
                code.fill(encode(text, countBits, capacity), b);
                return code.m_Dark;
            }
        }
        return {};
    }

private:
    explicit QrCode(int version) :
        m_Version(version),
        m_Size(17 + 4 * version),
        m_Dark(m_Size, std::vector<bool>(m_Size)),
        m_Fixed(m_Size, std::vector<bool>(m_Size))
    {
    }

    static std::vector<uint8_t> encode(const std::string& text, int countBits, int capacity)
    {
        std::vector<bool> bits;
        const auto put = [&bits](uint32_t value, int count) {
            for (int i = count - 1; i >= 0; i--) {
                bits.push_back((value >> i) & 1);
            }
        };
        put(4, 4);  // bytes
        put(uint32_t(text.size()), countBits);
        for (unsigned char c : text) {
            put(c, 8);
        }
        for (int i = 0; i < 4 && int(bits.size()) < capacity * 8; i++) {
            bits.push_back(false);
        }
        while (bits.size() % 8) {
            bits.push_back(false);
        }
        std::vector<uint8_t> bytes(bits.size() / 8);
        for (size_t i = 0; i < bits.size(); i++) {
            bytes[i / 8] |= uint8_t(bits[i] << (7 - i % 8));
        }
        for (uint8_t pad = 0xEC; int(bytes.size()) < capacity; pad ^= 0xEC ^ 0x11) {
            bytes.push_back(pad);
        }
        return bytes;
    }

    static uint8_t multiply(uint8_t a, uint8_t b)
    {
        int out = 0;
        for (int i = 7; i >= 0; i--) {
            out = (out << 1) ^ ((out >> 7) * 0x11D);
            out ^= ((b >> i) & 1) * a;
        }
        return uint8_t(out);
    }

    static std::vector<uint8_t> correction(const std::vector<uint8_t>& data, int length)
    {
        std::vector<uint8_t> divisor(length);
        divisor[length - 1] = 1;
        uint8_t root = 1;
        for (int i = 0; i < length; i++) {
            for (int j = 0; j < length; j++) {
                divisor[j] = multiply(divisor[j], root);
                if (j + 1 < length) {
                    divisor[j] ^= divisor[j + 1];
                }
            }
            root = multiply(root, 2);
        }
        std::vector<uint8_t> rest(length);
        for (uint8_t byte : data) {
            const uint8_t factor = byte ^ rest[0];
            rest.erase(rest.begin());
            rest.push_back(0);
            for (int i = 0; i < length; i++) {
                rest[i] ^= multiply(divisor[i], factor);
            }
        }
        return rest;
    }

    void fix(int x, int y, bool dark)
    {
        m_Dark[y][x] = dark;
        m_Fixed[y][x] = true;
    }

    void fill(const std::vector<uint8_t>& data, const int* b)
    {
        // Split into blocks, and take a byte from each in turn
        std::vector<std::vector<uint8_t>> blocks, corrections;
        size_t at = 0;
        for (int i = 0; i < b[1] + b[3]; i++) {
            const int length = b[2] + (i < b[1] ? 0 : 1);
            blocks.emplace_back(data.begin() + at, data.begin() + at + length);
            corrections.push_back(correction(blocks.back(), b[0]));
            at += length;
        }
        std::vector<uint8_t> all;
        for (int i = 0; i <= b[2]; i++) {
            for (const auto& block : blocks) {
                if (i < int(block.size())) {
                    all.push_back(block[i]);
                }
            }
        }
        for (int i = 0; i < b[0]; i++) {
            for (const auto& block : corrections) {
                all.push_back(block[i]);
            }
        }

        patterns();
        size_t bit = 0;
        for (int right = m_Size - 1; right >= 1; right -= 2) {
            if (right == 6) {
                right = 5;
            }
            for (int step = 0; step < m_Size; step++) {
                for (int j = 0; j < 2; j++) {
                    const int x = right - j;
                    const bool up = ((right + 1) & 2) == 0;
                    const int y = up ? m_Size - 1 - step : step;
                    if (!m_Fixed[y][x] && bit < all.size() * 8) {
                        m_Dark[y][x] = (all[bit / 8] >> (7 - bit % 8)) & 1;
                        bit++;
                    }
                }
            }
        }

        // The mask that leaves the fewest lookalikes of the code's own marks
        int best = 0;
        long lowest = -1;
        for (int mask = 0; mask < 8; mask++) {
            applyMask(mask);
            format(mask);
            const long now = penalty();
            if (lowest < 0 || now < lowest) {
                lowest = now;
                best = mask;
            }
            applyMask(mask);
        }
        applyMask(best);
        format(best);
    }

    void finder(int cx, int cy)
    {
        for (int dy = -4; dy <= 4; dy++) {
            for (int dx = -4; dx <= 4; dx++) {
                const int x = cx + dx, y = cy + dy;
                const int ring = std::max(std::abs(dx), std::abs(dy));
                if (x >= 0 && x < m_Size && y >= 0 && y < m_Size) {
                    fix(x, y, ring != 2 && ring != 4);
                }
            }
        }
    }

    void patterns()
    {
        for (int i = 0; i < m_Size; i++) {
            fix(6, i, i % 2 == 0);
            fix(i, 6, i % 2 == 0);
        }
        finder(3, 3);
        finder(m_Size - 4, 3);
        finder(3, m_Size - 4);

        static const int k_Middle[11] = {0, 0, 0, 0, 0, 0, 0, 22, 24, 26, 28};
        std::vector<int> places;
        if (m_Version >= 2) {
            places = {6, m_Size - 7};
            if (m_Version >= 7) {
                places.insert(places.begin() + 1, k_Middle[m_Version]);
            }
        }
        const int n = int(places.size());
        for (int i = 0; i < n; i++) {
            for (int j = 0; j < n; j++) {
                if ((i == 0 && j == 0) || (i == 0 && j == n - 1) || (i == n - 1 && j == 0)) {
                    continue;
                }
                for (int dy = -2; dy <= 2; dy++) {
                    for (int dx = -2; dx <= 2; dx++) {
                        fix(places[i] + dx, places[j] + dy, std::max(std::abs(dx), std::abs(dy)) != 1);
                    }
                }
            }
        }
        format(0);

        if (m_Version >= 7) {
            int rest = m_Version;
            for (int i = 0; i < 12; i++) {
                rest = (rest << 1) ^ ((rest >> 11) * 0x1F25);
            }
            const long bits = long(m_Version) << 12 | rest;
            for (int i = 0; i < 18; i++) {
                const bool dark = (bits >> i) & 1;
                fix(m_Size - 11 + i % 3, i / 3, dark);
                fix(i / 3, m_Size - 11 + i % 3, dark);
            }
        }
    }

    void format(int mask)
    {
        const int data = mask;  // medium correction is 00
        int rest = data;
        for (int i = 0; i < 10; i++) {
            rest = (rest << 1) ^ ((rest >> 9) * 0x537);
        }
        const int bits = (data << 10 | rest) ^ 0x5412;
        const auto bit = [bits](int i) { return ((bits >> i) & 1) != 0; };
        for (int i = 0; i <= 5; i++) {
            fix(8, i, bit(i));
        }
        fix(8, 7, bit(6));
        fix(8, 8, bit(7));
        fix(7, 8, bit(8));
        for (int i = 9; i < 15; i++) {
            fix(14 - i, 8, bit(i));
        }
        for (int i = 0; i < 8; i++) {
            fix(m_Size - 1 - i, 8, bit(i));
        }
        for (int i = 8; i < 15; i++) {
            fix(8, m_Size - 15 + i, bit(i));
        }
        fix(8, m_Size - 8, true);
    }

    void applyMask(int mask)
    {
        for (int y = 0; y < m_Size; y++) {
            for (int x = 0; x < m_Size; x++) {
                bool turn = false;
                switch (mask) {
                case 0: turn = (x + y) % 2 == 0; break;
                case 1: turn = y % 2 == 0; break;
                case 2: turn = x % 3 == 0; break;
                case 3: turn = (x + y) % 3 == 0; break;
                case 4: turn = (x / 3 + y / 2) % 2 == 0; break;
                case 5: turn = x * y % 2 + x * y % 3 == 0; break;
                case 6: turn = (x * y % 2 + x * y % 3) % 2 == 0; break;
                case 7: turn = ((x + y) % 2 + x * y % 3) % 2 == 0; break;
                }
                if (turn && !m_Fixed[y][x]) {
                    m_Dark[y][x] = !m_Dark[y][x];
                }
            }
        }
    }

    long penalty() const
    {
        long out = 0;
        int dark = 0;
        for (int way = 0; way < 2; way++) {
            const auto at = [this, way](int line, int i) { return way ? m_Dark[i][line] : m_Dark[line][i]; };
            for (int line = 0; line < m_Size; line++) {
                int run = 1;
                for (int i = 1; i <= m_Size; i++) {
                    if (i < m_Size && at(line, i) == at(line, i - 1)) {
                        run++;
                    }
                    else {
                        if (run >= 5) {
                            out += run - 2;
                        }
                        run = 1;
                    }
                }
                static const bool k_Mark[11] = {true, false, true, true, true, false, true, false, false, false, false};
                for (int i = 0; i + 11 <= m_Size; i++) {
                    bool forward = true, backward = true;
                    for (int j = 0; j < 11; j++) {
                        forward = forward && at(line, i + j) == k_Mark[j];
                        backward = backward && at(line, i + j) == k_Mark[10 - j];
                    }
                    out += 40 * (int(forward) + int(backward));
                }
            }
        }
        for (int y = 0; y < m_Size; y++) {
            for (int x = 0; x < m_Size; x++) {
                dark += m_Dark[y][x];
                if (x + 1 < m_Size && y + 1 < m_Size && m_Dark[y][x] == m_Dark[y][x + 1] &&
                        m_Dark[y][x] == m_Dark[y + 1][x] && m_Dark[y][x] == m_Dark[y + 1][x + 1]) {
                    out += 3;
                }
            }
        }
        out += 10L * (std::abs(dark * 20 - m_Size * m_Size * 10) / (m_Size * m_Size));
        return out;
    }

    const int m_Version;
    const int m_Size;
    std::vector<std::vector<bool>> m_Dark;
    std::vector<std::vector<bool>> m_Fixed;
};
