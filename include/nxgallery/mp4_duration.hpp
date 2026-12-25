#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

namespace nxgallery {

// Fills the buffer with exactly `size` bytes from `offset`, or returns false.
using ByteReader = std::function<bool(std::uint64_t offset, unsigned char *buffer,
                                      std::size_t size)>;

// Reads the movie header's duration, or returns 0 when it is unavailable.
std::uint64_t mp4_duration_ms(const ByteReader &read, std::uint64_t file_size);

}  // namespace nxgallery
