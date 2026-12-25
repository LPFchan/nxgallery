#pragma once

#include <nxgallery/album_index.hpp>

#include <cstddef>
#include <cstdint>
#include <string>

namespace nxgallery {

AlbumScanResult scan_horizon_album(std::size_t maximum_items = 5000) noexcept;
bool materialize_media_path(const MediaItem &media, std::string &path,
                            std::string &error) noexcept;
bool materialize_thumbnail_path(const MediaItem &media, std::string &path,
                                std::string &error) noexcept;
// Returns 0 when the duration cannot be read.
std::uint64_t read_video_duration_ms(const MediaItem &media) noexcept;
void shutdown_horizon_album() noexcept;

}  // namespace nxgallery
