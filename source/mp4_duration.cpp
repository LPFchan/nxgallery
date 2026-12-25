#include <nxgallery/mp4_duration.hpp>

#include <cstring>
#include <limits>

namespace nxgallery {
namespace {

std::uint64_t big_endian(const unsigned char *bytes, std::size_t count) {
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < count; ++index) {
        value = (value << 8U) | bytes[index];
    }
    return value;
}

// Narrows [begin, end) to the contents of the first box of the given type.
bool enter_box(const ByteReader &read, const char *type,
               std::uint64_t &begin, std::uint64_t &end) {
    constexpr int kMaximumBoxes = 256;
    std::uint64_t offset = begin;
    for (int count = 0; count < kMaximumBoxes && end - offset >= 8; ++count) {
        unsigned char header[16];
        if (!read(offset, header, 8)) return false;
        std::uint64_t header_size = 8;
        std::uint64_t box_size = big_endian(header, 4);
        if (box_size == 1) {
            if (end - offset < 16 || !read(offset + 8, header + 8, 8)) return false;
            header_size = 16;
            box_size = big_endian(header + 8, 8);
        } else if (box_size == 0) {
            box_size = end - offset;
        }
        if (box_size < header_size || box_size > end - offset) return false;
        if (std::memcmp(header + 4, type, 4) == 0) {
            begin = offset + header_size;
            end = offset + box_size;
            return true;
        }
        offset += box_size;
    }
    return false;
}

}  // namespace

std::uint64_t mp4_duration_ms(const ByteReader &read, std::uint64_t file_size) {
    std::uint64_t begin = 0;
    std::uint64_t end = file_size;
    if (!enter_box(read, "moov", begin, end) ||
        !enter_box(read, "mvhd", begin, end)) return 0;

    unsigned char header[32];
    if (end - begin < 20 || !read(begin, header, 20)) return 0;
    std::uint64_t timescale = 0;
    std::uint64_t duration = 0;
    if (header[0] == 1) {
        if (end - begin < 32 || !read(begin, header, 32)) return 0;
        timescale = big_endian(header + 20, 4);
        duration = big_endian(header + 24, 8);
        if (duration == std::numeric_limits<std::uint64_t>::max()) return 0;
    } else {
        timescale = big_endian(header + 12, 4);
        duration = big_endian(header + 16, 4);
        if (duration == std::numeric_limits<std::uint32_t>::max()) return 0;
    }
    if (timescale == 0) return 0;
    return duration / timescale * 1000U + duration % timescale * 1000U / timescale;
}

}  // namespace nxgallery
