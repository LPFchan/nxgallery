#include <nxgallery/gallery_app.hpp>
#include <nxgallery/i18n.hpp>
#include <nxgallery/telegram_batches.hpp>
#include <nxgallery/video_merge.hpp>
#include <nxgallery/horizon_album.hpp>
#include <nxgallery/release_update.hpp>
#include <nxgallery/video_player.hpp>

#include "qrcodegen.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SDL2/SDL.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef NXGALLERY_VERSION
#define NXGALLERY_VERSION "0.0.0"
#endif

namespace nxgallery {
namespace {

constexpr std::int32_t kWidth = 1280;
constexpr std::int32_t kHeight = 720;

// Horizon light-theme palette, matched to the stock Album applet.
constexpr pu::ui::Color kBackground{235, 235, 235, 255};
constexpr pu::ui::Color kInk{45, 45, 45, 255};
constexpr pu::ui::Color kMuted{125, 125, 130, 255};
constexpr pu::ui::Color kRule{45, 45, 45, 255};
constexpr pu::ui::Color kDialogFace{240, 240, 240, 255};
constexpr pu::ui::Color kDialogRule{201, 201, 205, 255};
constexpr pu::ui::Color kDialogAction{50, 80, 240, 255};
constexpr pu::ui::Color kRowFace{252, 252, 252, 255};
constexpr pu::ui::Color kBlack{0, 0, 0, 255};
constexpr pu::ui::Color kWhite{255, 255, 255, 255};
constexpr pu::ui::Color kOverlayBar{13, 13, 15, 205};
constexpr pu::ui::Color kOverlayInk{225, 225, 230, 255};
constexpr pu::ui::Color kAccent{0, 195, 227, 255};
constexpr pu::ui::Color kSuccess{40, 155, 80, 255};
constexpr pu::ui::Color kFailure{200, 55, 65, 255};

// Album grid: four columns of 16:9 cells between the header and footer rules.
constexpr std::int32_t kHeaderRuleY = 88;
constexpr std::int32_t kFooterRuleY = 647;
constexpr std::int32_t kRuleInsetX = 30;
constexpr std::int32_t kGridX = 40;
constexpr std::int32_t kGridY = 104;
constexpr std::int32_t kCellWidth = 294;
constexpr std::int32_t kCellHeight = 165;
constexpr std::int32_t kCellStrideX = 302;
constexpr std::int32_t kCellStrideY = 173;
constexpr std::size_t kThumbnailPageSize =
    GalleryController::kGridColumns * GalleryController::kVisibleRows;
constexpr std::size_t kThumbnailCachePages = 4;
constexpr std::size_t kConstrainedThumbnailCachePages = 2;
constexpr std::size_t kMaximumImageTextures = 16;
constexpr std::size_t kConstrainedImageTextures = 4;
constexpr std::int32_t kGroupedHeaderHeight = 30;
constexpr std::int32_t kGroupedCellStrideY = 171;
constexpr std::int32_t kGroupedSectionGap = 12;
constexpr std::int32_t kGridViewportHeight = kFooterRuleY - kGridY;
constexpr std::int32_t kGridSelectionHalo = 9;
constexpr double kGridScrollResponse = 12.0;
constexpr double kGridScrollMaximumFrameDelta = 0.05;
constexpr double kGridScrollSnapThreshold = 0.25;
constexpr double kGridScrollVisibilityMargin = 20.0;
constexpr std::int32_t kGridDragThresholdPx = 12;
constexpr std::int64_t kGridTapMaximumDurationMs = 500;
constexpr double kGridTouchVelocityResponse = 18.0;
constexpr double kGridMaximumFlingVelocity = 3200.0;
constexpr double kGridMomentumFriction = 5.0;
constexpr double kGridMomentumStopVelocity = 20.0;
constexpr double kGridThumbnailProjectionSeconds = 0.15;

// Viewer bottom controls and video timeline.
constexpr std::int32_t kViewerBarHeight = 64;
constexpr std::int64_t kScrubBaseIncrementMs = 16;
constexpr std::int64_t kScrubMaxIncrementMs = 500;
constexpr std::uint64_t kScrubRampDivisor = 20;
constexpr std::uint32_t kScrubHoldFrameStep = 1;
constexpr std::int32_t kTimelineX = 40;
constexpr std::int32_t kTimelineY = 634;
constexpr std::int32_t kTimelineWidth = 980;

// Chat picker, sized like a Horizon system dialog.
constexpr std::int32_t kPickerX = 200;
constexpr std::int32_t kPickerY = 100;
constexpr std::int32_t kPickerWidth = 880;
constexpr std::int32_t kPickerHeight = 520;
constexpr std::int32_t kPickerRowX = 232;
constexpr std::int32_t kPickerRowY = 200;
constexpr std::int32_t kPickerRowWidth = 816;
constexpr std::int32_t kPickerRowHeight = 52;
constexpr std::int32_t kPickerRowStride = 56;
constexpr std::size_t kPickerVisibleRows = 6;
constexpr std::int32_t kPickerButtonY = 548;
constexpr std::int32_t kPickerButtonHeight = 72;

// Update progress and result dialogs share one footprint.
constexpr std::int32_t kDialogX = 280;
constexpr std::int32_t kDialogY = 220;
constexpr std::int32_t kDialogWidth = 720;
constexpr std::int32_t kDialogHeight = 280;
constexpr std::int32_t kDialogButtonY = 428;
constexpr std::int32_t kDialogButtonHeight = 72;
constexpr std::int32_t kDialogRadius = 6;

// Touch: a press that travels at least this far before release is a swipe.
constexpr std::int32_t kSwipeThreshold = 60;

constexpr std::int32_t kViewerUploadX = 170;
constexpr std::uint32_t kUploadNoticeFrames = 240;

// Upload panel: slides in from the right, sharing the grid's header and footer.
constexpr std::int32_t kPanelWidth = 480;
constexpr std::int32_t kPanelX = kWidth - kPanelWidth;
constexpr std::int32_t kPanelRowInset = 24;
constexpr std::int32_t kPanelRowWidth = kPanelWidth - 2 * kPanelRowInset;
constexpr std::int32_t kPanelRowY = 112;
constexpr std::int32_t kPanelRowHeight = 88;
constexpr std::int32_t kPanelRowStride = 104;
constexpr std::size_t kPanelVisibleRows = 5;
constexpr double kPanelSpringStiffness = 320.0;
constexpr double kPanelSpringDamping = 30.0;

// Screen transitions: ~200 ms at 60 FPS. Grid<->Viewer and viewer browsing
// dip through black; dialogs rise this many pixels while their dim fades in.
constexpr std::uint32_t kTransitionFrames = 12;
constexpr std::int32_t kDialogRiseHeight = 26;
constexpr std::int32_t kViewerNavigationOffset = kWidth / 5;

double ease_out_cubic(double t) {
    const double inverse = 1.0 - t;
    return 1.0 - inverse * inverse * inverse;
}

// Token setup overlay: reuses the chat-picker dialog footprint, QR panel on
// the left, instructions on the right.
constexpr char kTelegramConfigPath[] = "sdmc:/switch/nxgallery/telegram-bot.conf";
constexpr char kMergedVideoPath[] =
    "sdmc:/switch/nxgallery/merged-video.mp4";
constexpr char kRawAlbumPath[] = "sdmc:/Nintendo/Album";
constexpr std::uint16_t kSetupPort = 8135;
constexpr std::int32_t kSetupQrX = 240;
constexpr std::int32_t kSetupQrY = 176;
constexpr std::int32_t kSetupQrPanel = 320;
constexpr std::int32_t kSetupTextX = 600;

enum class HintTag {
    View, PlayPause, Prev, Next, Share, Back, MultiSelect, GroupDate, Update,
    Uploads
};

struct CaptureDate {
    std::int32_t key{};
    std::string label;
};

struct GridItemPosition {
    std::size_t media_index{};
    std::int32_t row{};
    std::int32_t column{};
    std::int32_t virtual_y{};
    std::int32_t visibility_top{};
};

struct GridHeaderPosition {
    std::string label;
    std::int32_t virtual_y{};
};

struct GridVisualLayout {
    std::vector<GridHeaderPosition> headers;
    std::vector<GridItemPosition> items;
    std::int32_t total_height{};
    std::int32_t row_stride{kCellStrideY};
};

CaptureDate capture_date(std::int64_t value) {
    std::tm date{};
    bool valid = false;
    if (value >= 100000000000000LL) {
        const std::int64_t year = value / 10000000000000LL;
        const std::int64_t month = (value / 100000000000LL) % 100;
        const std::int64_t day = (value / 1000000000LL) % 100;
        if (year >= 1970 && year <= 9999 && month >= 1 && month <= 12 &&
            day >= 1 && day <= 31) {
            date.tm_year = static_cast<int>(year) - 1900;
            date.tm_mon = static_cast<int>(month) - 1;
            date.tm_mday = static_cast<int>(day);
            date.tm_hour = 12;
            (void)std::mktime(&date);
            valid = true;
        }
    } else if (value > 0 &&
               value <= static_cast<std::int64_t>(std::numeric_limits<std::time_t>::max())) {
        const std::time_t timestamp = static_cast<std::time_t>(value);
        valid = localtime_r(&timestamp, &date) != nullptr;
    }
    if (!valid) return {0, std::string(tr(TextKey::DateUnknown))};

    const int year = date.tm_year + 1900;
    const int month = date.tm_mon + 1;
    const int day = date.tm_mday;
    return {year * 10000 + month * 100 + day,
            format_capture_date(year, month, day, date.tm_wday)};
}

GridVisualLayout grid_visual_layout(const std::vector<MediaItem> &media,
                                    bool group_by_date) {
    GridVisualLayout layout;
    layout.items.reserve(media.size());
    if (!group_by_date) {
        for (std::size_t index = 0; index < media.size(); ++index) {
            const std::int32_t row = static_cast<std::int32_t>(
                index / GalleryController::kGridColumns);
            const std::int32_t column = static_cast<std::int32_t>(
                index % GalleryController::kGridColumns);
            const std::int32_t virtual_y = row * kCellStrideY;
            layout.items.push_back(
                {index, row, column, virtual_y, virtual_y});
        }
        if (!layout.items.empty()) {
            layout.total_height = layout.items.back().virtual_y + kCellHeight;
        }
        return layout;
    }

    layout.row_stride = kGroupedCellStrideY;
    std::int32_t virtual_y = 0;
    std::size_t index = 0;
    while (index < media.size()) {
        const CaptureDate date = capture_date(media[index].modified_time);
        const std::int32_t header_y = virtual_y;
        layout.headers.push_back({date.label, header_y});
        virtual_y += kGroupedHeaderHeight;
        std::size_t group_offset = 0;
        while (index < media.size() &&
               capture_date(media[index].modified_time).key == date.key) {
            const std::int32_t row = static_cast<std::int32_t>(
                group_offset / GalleryController::kGridColumns);
            const std::int32_t column = static_cast<std::int32_t>(
                group_offset % GalleryController::kGridColumns);
            const std::int32_t item_y = virtual_y + row * kGroupedCellStrideY;
            layout.items.push_back({index, row, column, item_y,
                                    row == 0 ? header_y : item_y});
            ++group_offset;
            ++index;
        }
        const std::int32_t rows = static_cast<std::int32_t>(
            (group_offset + GalleryController::kGridColumns - 1) /
            GalleryController::kGridColumns);
        virtual_y += rows * kGroupedCellStrideY + kGroupedSectionGap;
    }
    layout.total_height = std::max<std::int32_t>(0, virtual_y - kGroupedSectionGap);
    return layout;
}

const GridItemPosition *grid_item(const GridVisualLayout &layout,
                                  std::size_t media_index) {
    const auto found = std::find_if(layout.items.begin(), layout.items.end(),
                                    [media_index](const GridItemPosition &item) {
                                        return item.media_index == media_index;
                                    });
    return found == layout.items.end() ? nullptr : &*found;
}

double grid_maximum_scroll(const GridVisualLayout &layout) {
    return static_cast<double>(
        std::max<std::int32_t>(0, layout.total_height - kGridViewportHeight));
}

std::int32_t rounded_grid_scroll(double scroll_y) {
    return static_cast<std::int32_t>(std::lround(scroll_y));
}

std::int32_t grid_screen_y(std::int32_t virtual_y, std::int32_t scroll_y) {
    return kGridY + virtual_y - scroll_y;
}

bool grid_item_intersects(const GridItemPosition &item, double top, double bottom) {
    return item.virtual_y + kCellHeight > top && item.virtual_y < bottom;
}

void target_grid_visible(const GridVisualLayout &layout, std::size_t media_index,
                         double &scroll_target_y) {
    const double maximum_scroll = grid_maximum_scroll(layout);
    scroll_target_y = std::clamp(scroll_target_y, 0.0, maximum_scroll);
    const GridItemPosition *item = grid_item(layout, media_index);
    if (item == nullptr) return;
    const double item_top = item->visibility_top;
    const double item_bottom = item->virtual_y + kCellHeight;
    if (item_top < scroll_target_y + kGridScrollVisibilityMargin) {
        scroll_target_y = item_top - kGridScrollVisibilityMargin;
    } else if (item_bottom > scroll_target_y + kGridViewportHeight -
                                      kGridScrollVisibilityMargin) {
        scroll_target_y = item_bottom - kGridViewportHeight +
                          kGridScrollVisibilityMargin;
    }
    scroll_target_y = std::clamp(scroll_target_y, 0.0, maximum_scroll);
}

class ScopedRendererClip final {
public:
    ScopedRendererClip(SDL_Renderer *renderer, std::int32_t x, std::int32_t y,
                       std::int32_t width, std::int32_t height)
        : renderer_(renderer) {
        if (renderer_ == nullptr) return;
        previous_enabled_ = SDL_RenderIsClipEnabled(renderer_);
        SDL_RenderGetClipRect(renderer_, &previous_clip_);
        const SDL_Rect clip{x, y, width, height};
        SDL_RenderSetClipRect(renderer_, &clip);
    }

    ~ScopedRendererClip() {
        if (renderer_ == nullptr) return;
        SDL_RenderSetClipRect(renderer_,
                              previous_enabled_ == SDL_TRUE ? &previous_clip_ : nullptr);
    }

    ScopedRendererClip(const ScopedRendererClip &) = delete;
    ScopedRendererClip &operator=(const ScopedRendererClip &) = delete;

private:
    SDL_Renderer *renderer_{};
    SDL_Rect previous_clip_{};
    SDL_bool previous_enabled_{SDL_FALSE};
};

void report_process_memory(const char *stage) {
    u64 total = 0;
    u64 used = 0;
    const AppletType applet_type = appletGetAppletType();
    const Result total_result = svcGetInfo(
        &total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    const Result used_result = svcGetInfo(
        &used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    std::printf("NXGALLERY_DIAGNOSTIC event=startup_memory stage=%s result=%s applet_type=%u total=%llu used=%llu\n",
                stage, R_SUCCEEDED(total_result) && R_SUCCEEDED(used_result) ? "pass" : "fail",
                static_cast<unsigned int>(applet_type),
                static_cast<unsigned long long>(total),
                static_cast<unsigned long long>(used));
}

void render_outline(pu::ui::render::Renderer::Ref &drawer, pu::ui::Color color,
                    std::int32_t x, std::int32_t y, std::int32_t width,
                    std::int32_t height, std::int32_t stroke) {
    drawer->RenderRectangleFill(color, x, y, width, stroke);
    drawer->RenderRectangleFill(color, x, y + height - stroke, width, stroke);
    drawer->RenderRectangleFill(color, x, y, stroke, height);
    drawer->RenderRectangleFill(color, x + width - stroke, y, stroke, height);
}

std::string clipped(std::string value, std::size_t maximum) {
    return clip_display_width(value, maximum);
}

std::string button_label(const char *glyph, TextKey key) {
    std::string label(glyph);
    label.push_back(' ');
    label.append(tr(key));
    return label;
}

std::string playback_time(std::uint64_t milliseconds) {
    const std::uint64_t seconds = milliseconds / 1000U;
    const std::uint64_t minutes = seconds / 60U;
    const std::uint64_t remainder = seconds % 60U;
    return std::to_string(minutes) + ":" +
        (remainder < 10 ? "0" : "") + std::to_string(remainder);
}

std::string capture_count(std::size_t count) {
    return format_capture_count(count);
}

// Lists that keep the selected row on screen scroll only once it passes the end.
std::size_t first_visible_row(std::size_t selected, std::size_t visible_rows) {
    return selected >= visible_rows ? selected - (visible_rows - 1) : 0;
}

BotResult send_share(TelegramBot &bot, const ShareRequest &request,
                     TelegramBot::TransferProgress progress) {
    if (!request.merge_videos) {
        return send_telegram_batches(
            request.media, std::move(progress),
            [&](const MediaItem &media, TelegramBot::TransferProgress batch_progress) {
                return bot.send_media(media, request.chat, std::move(batch_progress));
            },
            [&](const std::vector<MediaItem> &media,
                TelegramBot::TransferProgress batch_progress) {
                return bot.send_media_group(media, request.chat,
                                            std::move(batch_progress));
            });
    }
    (void)mkdir("sdmc:/switch", 0777);
    (void)mkdir("sdmc:/switch/nxgallery", 0777);
    std::uint64_t merge_total = 0;
    VideoMergeResult merged = merge_videos(
        request.media, kMergedVideoPath,
        [&](std::uint64_t current, std::uint64_t total) {
            merge_total = total;
            return progress(current, total * 2);
        });
    if (!merged.success) return {false, std::move(merged.message)};
    BotResult result = bot.send_media(
        merged.media, request.chat,
        [&](std::uint64_t current, std::uint64_t total) {
            // curl reports a zero total until it starts sending the body.
            if (total == 0) return progress(merge_total, merge_total * 2);
            // The body is slightly larger than the media, so scale it to the second half.
            return progress(merge_total + merge_total * current / total, merge_total * 2);
        });
    (void)std::remove(kMergedVideoPath);
    return result;
}

std::string playback_time_precise(std::uint64_t milliseconds) {
    const std::uint64_t seconds = milliseconds / 1000U;
    const std::uint64_t minutes = seconds / 60U;
    const std::uint64_t remainder = seconds % 60U;
    const std::uint64_t millis = milliseconds % 1000U;
    char value[32]{};
    std::snprintf(value, sizeof(value), "%llu:%02llu.%03llu",
                  static_cast<unsigned long long>(minutes),
                  static_cast<unsigned long long>(remainder),
                  static_cast<unsigned long long>(millis));
    return value;
}

std::string playback_delta(std::int64_t milliseconds) {
    const bool negative = milliseconds < 0;
    const std::uint64_t magnitude = negative ?
        static_cast<std::uint64_t>(-(milliseconds + 1)) + 1U :
        static_cast<std::uint64_t>(milliseconds);
    char value[32]{};
    std::snprintf(value, sizeof(value), "%c%llu.%03llus", negative ? '-' : '+',
                  static_cast<unsigned long long>(magnitude / 1000U),
                  static_cast<unsigned long long>(magnitude % 1000U));
    return value;
}

pu::ui::Color with_opacity(pu::ui::Color color, double opacity) {
    color.a = static_cast<std::uint8_t>(color.a * std::clamp(opacity, 0.0, 1.0));
    return color;
}

}  // namespace

class GalleryApplication::GalleryElement final : public pu::ui::elm::Element {
public:
    GalleryElement(GalleryController &controller, std::string &status,
                   VideoPlayer &video_player,
                   const std::vector<UploadStatus> &uploads,
                   const std::uint64_t &selected_upload_id,
                   const std::string &upload_notice,
                   bool &setup_active, std::string &setup_url,
                   std::string &setup_notice, bool &setup_fullscreen,
                   bool &album_loading, bool &update_notice_active,
                   std::string &update_notice, bool &update_available,
                   bool &update_installing,
                   std::atomic<std::uint64_t> &update_current,
                   std::atomic<std::uint64_t> &update_total,
                   bool &group_by_date, double &grid_scroll_y,
                   double &grid_scroll_target_y, double &grid_scroll_velocity_y,
                   double &grid_scroll_maximum_y,
                   GridScrollDriver &grid_scroll_driver,
                   std::int32_t &scrub_direction, std::int64_t &scrub_offset_ms,
                   bool constrained_applet)
        : controller_(controller), status_(status), video_player_(video_player),
          uploads_(uploads), selected_upload_id_(selected_upload_id),
          upload_notice_(upload_notice),
          setup_active_(setup_active), setup_url_(setup_url),
          setup_notice_(setup_notice), setup_fullscreen_(setup_fullscreen),
          album_loading_(album_loading),
          update_notice_active_(update_notice_active),
          update_notice_(update_notice), update_available_(update_available),
          update_installing_(update_installing),
          update_current_(update_current), update_total_(update_total),
          group_by_date_(group_by_date), grid_scroll_y_(grid_scroll_y),
          grid_scroll_target_y_(grid_scroll_target_y),
          grid_scroll_velocity_y_(grid_scroll_velocity_y),
          grid_scroll_maximum_y_(grid_scroll_maximum_y),
          grid_scroll_driver_(grid_scroll_driver),
          scrub_direction_(scrub_direction), scrub_offset_ms_(scrub_offset_ms),
          thumbnail_cache_pages_(constrained_applet ?
              kConstrainedThumbnailCachePages : kThumbnailCachePages),
          maximum_thumbnail_textures_(kThumbnailPageSize * thumbnail_cache_pages_),
          maximum_image_textures_(constrained_applet ?
              kConstrainedImageTextures : kMaximumImageTextures) {
        thumbnail_states_.resize(controller_.media().size(), ThumbnailState::Unloaded);
        thumbnail_slots_.reserve(std::min(controller_.media().size(),
                                          maximum_thumbnail_textures_));
        std::printf("NXGALLERY_DIAGNOSTIC event=texture_budget constrained=%s thumbnails=%zu images=%zu\n",
                    constrained_applet ? "true" : "false",
                    maximum_thumbnail_textures_, maximum_image_textures_);
    }

    ~GalleryElement() override { clear_textures(); }

    s32 GetX() override { return 0; }
    s32 GetY() override { return 0; }
    s32 GetWidth() override { return kWidth; }
    s32 GetHeight() override { return kHeight; }
    void OnInput(const u64, const u64, const u64, const pu::ui::TouchPoint) override {}

    // Which hint label (if any) sits under a touch point rendered last frame.
    std::optional<HintTag> hint_at(std::int32_t x, std::int32_t y) const {
        for (const HintZone &zone : hint_zones_) {
            if (x >= zone.x && x < zone.x + zone.width &&
                y >= zone.y && y < zone.y + zone.height) {
                return zone.tag;
            }
        }
        return std::nullopt;
    }

    void OnRender(pu::ui::render::Renderer::Ref &drawer, const s32, const s32) override {
        update_grid_scroll();
        if (thumbnail_loading_started_) update_thumbnail_cache();
        text_slot_ = 0;
        hint_zones_.clear();
        ++pulse_frame_;
        advance_transition();
        switch (controller_.screen()) {
            case Screen::Grid:
                render_grid(drawer);
                render_closing_dialog(drawer);
                break;
            case Screen::Viewer:
                render_viewer(drawer);
                render_closing_dialog(drawer);
                break;
            case Screen::ChatPicker: render_dialog_background(drawer); render_chat_picker(drawer); break;
            case Screen::Uploads: render_dialog_background(drawer); break;
        }
        advance_upload_panel();
        if (panel_position_ > 0.0) render_uploads(drawer);
        if (setup_active_) render_token_setup(drawer);
        else if (update_notice_active_) render_update_notice(drawer);
        render_screen_fade(drawer);
        for (std::size_t index = text_slot_; index < text_slots_.size(); ++index) {
            pu::ui::render::DeleteTexture(text_slots_[index].texture);
        }
        text_slots_.resize(text_slot_);
        thumbnail_loading_started_ = true;
    }

private:
    struct TextSlot { std::string key; pu::sdl2::Texture texture{nullptr}; };
    struct ImageSlot { std::string path; pu::sdl2::Texture texture{nullptr}; };
    enum class ThumbnailState : std::uint8_t { Unloaded, Cached, Failed };
    struct ThumbnailSlot {
        std::size_t media_index{};
        pu::sdl2::Texture texture{nullptr};
        std::uint32_t loaded_frame{};
    };
    struct HintZone {
        std::int32_t x;
        std::int32_t y;
        std::int32_t width;
        std::int32_t height;
        HintTag tag;
    };
    struct HintItem {
        std::string text;
        std::optional<HintTag> tag;
        std::int32_t gap_after;
    };

    void clear_textures() {
        for (auto &slot : text_slots_) pu::ui::render::DeleteTexture(slot.texture);
        for (auto &slot : image_slots_) pu::ui::render::DeleteTexture(slot.texture);
        for (auto &slot : thumbnail_slots_) {
            pu::ui::render::DeleteTexture(slot.texture);
        }
        text_slots_.clear();
        image_slots_.clear();
        thumbnail_slots_.clear();
        thumbnail_states_.clear();
    }

    bool load_thumbnail(std::size_t media_index) {
        const auto &media = controller_.media();
        if (media_index >= media.size() ||
            thumbnail_states_[media_index] != ThumbnailState::Unloaded) {
            return false;
        }

        std::string resolved_path;
        std::string error;
        pu::sdl2::Texture texture = nullptr;
        if (materialize_thumbnail_path(media[media_index], resolved_path, error)) {
            texture = pu::ui::render::LoadImageFromFile(resolved_path);
            if (texture == nullptr) error = std::string(tr(TextKey::ThumbnailDecodeFailed));
        }
        if (texture == nullptr) {
            thumbnail_states_[media_index] = ThumbnailState::Failed;
            if (status_.empty()) {
                status_ = error.empty() ? std::string(tr(TextKey::ThumbnailSomeFailed)) :
                                          std::move(error);
            }
            return true;
        }

        thumbnail_slots_.push_back({media_index, texture, pulse_frame_});
        thumbnail_states_[media_index] = ThumbnailState::Cached;
        return true;
    }

    void update_thumbnail_cache() {
        const auto &media = controller_.media();
        if (thumbnail_states_.size() != media.size()) {
            for (auto &slot : thumbnail_slots_) {
                pu::ui::render::DeleteTexture(slot.texture);
            }
            thumbnail_slots_.clear();
            thumbnail_states_.assign(media.size(), ThumbnailState::Unloaded);
            thumbnail_slots_.reserve(std::min(media.size(), maximum_thumbnail_textures_));
        }
        if (media.empty()) return;

        const GridVisualLayout &layout = current_grid_layout();
        const double viewport_top = grid_scroll_y_;
        const double viewport_bottom = viewport_top + kGridViewportHeight;
        const double projected_top = std::clamp(
            viewport_top +
                (grid_scroll_driver_ == GridScrollDriver::Momentum ?
                    grid_scroll_velocity_y_ * kGridThumbnailProjectionSeconds : 0.0),
            0.0, grid_scroll_maximum_y_);
        const double projected_bottom = projected_top + kGridViewportHeight;
        const double residency_top =
            std::min(viewport_top, projected_top) - layout.row_stride;
        const double residency_bottom =
            std::max(viewport_bottom, projected_bottom) + layout.row_stride;
        std::vector<std::size_t> visible_indices;
        std::vector<std::size_t> resident_indices;
        std::vector<std::pair<double, std::size_t>> prefetch_indices;
        visible_indices.reserve(kThumbnailPageSize * 2);
        resident_indices.reserve(maximum_thumbnail_textures_);

        const double projected_center =
            projected_top + kGridViewportHeight / 2.0;
        const double viewport_center =
            viewport_top + kGridViewportHeight / 2.0;
        for (const GridItemPosition &item : layout.items) {
            if (grid_item_intersects(item, viewport_top, viewport_bottom)) {
                visible_indices.push_back(item.media_index);
                resident_indices.push_back(item.media_index);
                continue;
            }
            if (!grid_item_intersects(item, residency_top, residency_bottom)) continue;
            const double item_center = item.virtual_y + kCellHeight / 2.0;
            const bool projected =
                grid_item_intersects(item, projected_top, projected_bottom);
            const double priority = projected ?
                std::abs(item_center - projected_center) :
                1000000.0 + std::abs(item_center - viewport_center);
            prefetch_indices.push_back({priority, item.media_index});
        }
        std::sort(prefetch_indices.begin(), prefetch_indices.end());
        for (const auto &[priority, media_index] : prefetch_indices) {
            (void)priority;
            if (resident_indices.size() >= maximum_thumbnail_textures_) break;
            resident_indices.push_back(media_index);
        }

        auto slot = thumbnail_slots_.begin();
        while (slot != thumbnail_slots_.end()) {
            if (std::find(resident_indices.begin(), resident_indices.end(),
                          slot->media_index) == resident_indices.end()) {
                pu::ui::render::DeleteTexture(slot->texture);
                thumbnail_states_[slot->media_index] = ThumbnailState::Unloaded;
                slot = thumbnail_slots_.erase(slot);
            } else {
                ++slot;
            }
        }

        const auto load_first_missing = [this](
                const std::vector<std::size_t> &indices) {
            for (const std::size_t index : indices) {
                if (thumbnail_states_[index] == ThumbnailState::Unloaded) {
                    load_thumbnail(index);
                    return true;
                }
            }
            return false;
        };

        // One decode per frame: visible cells first, then projected/adjacent rows.
        if (load_first_missing(visible_indices)) return;
        load_first_missing(resident_indices);
    }

    pu::sdl2::Texture thumbnail(std::size_t media_index) const {
        auto found = std::find_if(thumbnail_slots_.begin(), thumbnail_slots_.end(),
                                  [media_index](const ThumbnailSlot &slot) {
                                      return slot.media_index == media_index;
                                  });
        return found == thumbnail_slots_.end() ? nullptr : found->texture;
    }

    std::uint8_t thumbnail_alpha(std::size_t media_index) const {
        constexpr std::uint32_t kThumbnailFadeFrames = 12;
        auto found = std::find_if(thumbnail_slots_.begin(), thumbnail_slots_.end(),
                                  [media_index](const ThumbnailSlot &slot) {
                                      return slot.media_index == media_index;
                                  });
        if (found == thumbnail_slots_.end()) return 0;
        const std::uint32_t age = pulse_frame_ - found->loaded_frame;
        return static_cast<std::uint8_t>(
            std::min<std::uint32_t>(255, age * 255 / kThumbnailFadeFrames));
    }

    pu::sdl2::Texture text_texture(const std::string &value, std::int32_t size,
                                   pu::ui::Color color) {
        const std::string key = std::to_string(size) + ":" +
            std::to_string(color.r) + ":" + std::to_string(color.g) + ":" +
            std::to_string(color.b) + ":" + std::to_string(color.a) + ":" + value;
        if (text_slot_ == text_slots_.size()) text_slots_.push_back({});
        TextSlot &slot = text_slots_[text_slot_++];
        if (slot.key != key) {
            pu::ui::render::DeleteTexture(slot.texture);
            slot.key = key;
            slot.texture = pu::ui::render::RenderText(
                pu::ui::MakeDefaultFontName(static_cast<std::uint32_t>(size)),
                value, color, 0, 0);
        }
        return slot.texture;
    }

    void text(pu::ui::render::Renderer::Ref &drawer, const std::string &value,
              std::int32_t size, pu::ui::Color color, std::int32_t x,
              std::int32_t y) {
        pu::sdl2::Texture texture = text_texture(value, size, color);
        if (texture != nullptr) {
            drawer->RenderTexture(texture, x, y,
                                  pu::ui::render::TextureRenderOptions(
                                      render_alpha_, {}, {}, {}, {}, {}));
        }
    }

    void text_right(pu::ui::render::Renderer::Ref &drawer, const std::string &value,
                    std::int32_t size, pu::ui::Color color, std::int32_t right_x,
                    std::int32_t y) {
        pu::sdl2::Texture texture = text_texture(value, size, color);
        if (texture == nullptr) return;
        drawer->RenderTexture(texture,
                              right_x - pu::ui::render::GetTextureWidth(texture), y,
                              pu::ui::render::TextureRenderOptions(
                                  render_alpha_, {}, {}, {}, {}, {}));
    }

    void text_center(pu::ui::render::Renderer::Ref &drawer, const std::string &value,
                     std::int32_t size, pu::ui::Color color, std::int32_t center_x,
                     std::int32_t y) {
        pu::sdl2::Texture texture = text_texture(value, size, color);
        if (texture == nullptr) return;
        drawer->RenderTexture(texture,
                              center_x - pu::ui::render::GetTextureWidth(texture) / 2, y,
                              pu::ui::render::TextureRenderOptions(
                                  render_alpha_, {}, {}, {}, {}, {}));
    }

    // Picks the largest registered font size (<= preferred_size) whose rendered
    // width fits within max_width, falling back to min_size.
    pu::sdl2::Texture text_texture_fit(const std::string &value,
                                       std::int32_t preferred_size,
                                       std::int32_t min_size,
                                       std::int32_t max_width,
                                       pu::ui::Color color,
                                       std::int32_t &chosen_size) {
        static constexpr std::array<std::int32_t, 13> kFontSizes{
            48, 34, 32, 29, 25, 24, 23, 22, 20, 19, 18, 17, 16};
        pu::sdl2::Texture last = nullptr;
        chosen_size = preferred_size;
        for (const std::int32_t size : kFontSizes) {
            if (size > preferred_size || size < min_size) continue;
            pu::sdl2::Texture candidate = text_texture(value, size, color);
            if (candidate == nullptr) continue;
            last = candidate;
            chosen_size = size;
            if (pu::ui::render::GetTextureWidth(candidate) <= max_width) {
                return candidate;
            }
        }
        return last;
    }

    void text_fit(pu::ui::render::Renderer::Ref &drawer, const std::string &value,
                  std::int32_t preferred_size, std::int32_t min_size,
                  std::int32_t max_width, pu::ui::Color color,
                  std::int32_t x, std::int32_t y) {
        std::int32_t chosen = preferred_size;
        pu::sdl2::Texture texture =
            text_texture_fit(value, preferred_size, min_size, max_width, color, chosen);
        if (texture == nullptr) return;
        const std::int32_t y_offset = (preferred_size - chosen) / 2;
        drawer->RenderTexture(texture, x, y + y_offset,
                              pu::ui::render::TextureRenderOptions(
                                  render_alpha_, {}, {}, {}, {}, {}));
    }

    void text_center_fit(pu::ui::render::Renderer::Ref &drawer, const std::string &value,
                         std::int32_t preferred_size, std::int32_t min_size,
                         std::int32_t max_width, pu::ui::Color color,
                         std::int32_t center_x, std::int32_t y) {
        std::int32_t chosen = preferred_size;
        pu::sdl2::Texture texture =
            text_texture_fit(value, preferred_size, min_size, max_width, color, chosen);
        if (texture == nullptr) return;
        const std::int32_t y_offset = (preferred_size - chosen) / 2;
        drawer->RenderTexture(texture,
                              center_x - pu::ui::render::GetTextureWidth(texture) / 2,
                              y + y_offset,
                              pu::ui::render::TextureRenderOptions(
                                  render_alpha_, {}, {}, {}, {}, {}));
    }

    void hint_left(pu::ui::render::Renderer::Ref &drawer, const std::string &label,
                   HintTag tag, std::int32_t left_x, std::int32_t text_y,
                   std::int32_t size, pu::ui::Color color, std::int32_t zone_y,
                   std::int32_t zone_height) {
        pu::sdl2::Texture texture = text_texture(label, size, color);
        if (texture == nullptr) return;
        const std::int32_t width = pu::ui::render::GetTextureWidth(texture);
        drawer->RenderTexture(texture, left_x, text_y,
                              pu::ui::render::TextureRenderOptions(
                                  render_alpha_, {}, {}, {}, {}, {}));
        hint_zones_.push_back({left_x - 24, zone_y, width + 48, zone_height, tag});
    }

    // Renders hint labels right-aligned, recording a full-bar-height touch zone
    // for every tagged label.
    void hints(pu::ui::render::Renderer::Ref &drawer, const std::vector<HintItem> &items,
               std::int32_t right_x, std::int32_t text_y, std::int32_t size,
               pu::ui::Color color, std::int32_t zone_y, std::int32_t zone_height) {
        std::vector<pu::sdl2::Texture> textures;
        std::int32_t total = 0;
        for (std::size_t index = 0; index < items.size(); ++index) {
            textures.push_back(text_texture(items[index].text, size, color));
            if (textures.back() != nullptr) {
                total += pu::ui::render::GetTextureWidth(textures.back());
            }
            if (index + 1 < items.size()) total += items[index].gap_after;
        }
        std::int32_t x = right_x - total;
        for (std::size_t index = 0; index < items.size(); ++index) {
            const pu::sdl2::Texture texture = textures[index];
            if (texture == nullptr) continue;
            const std::int32_t width = pu::ui::render::GetTextureWidth(texture);
            drawer->RenderTexture(texture, x, text_y,
                                  pu::ui::render::TextureRenderOptions(
                                      render_alpha_, {}, {}, {}, {}, {}));
            if (items[index].tag) {
                hint_zones_.push_back({x - 24, zone_y, width + 48, zone_height,
                                       *items[index].tag});
            }
            x += width + items[index].gap_after;
        }
    }

    // Restarts the transition clock whenever the visible screen changes, or
    // the viewer moves to another capture, and eases progress toward 1.
    void advance_transition() {
        const Screen screen = controller_.screen();
        const std::size_t media_index = controller_.selected_media_index();
        const bool update_notice_opened =
            update_notice_active_ && !shown_update_notice_;
        shown_update_notice_ = update_notice_active_;
        if (update_notice_opened) {
            transition_from_ = shown_screen_;
            transition_frame_ = 0;
            viewer_navigation_transition_ = false;
        } else if (screen != shown_screen_) {
            transition_from_ = shown_screen_;
            shown_screen_ = screen;
            transition_frame_ = 0;
            viewer_navigation_transition_ = false;
        } else if (screen == Screen::Viewer && media_index != shown_media_index_) {
            transition_from_ = Screen::Viewer;
            transition_frame_ = 0;
            previous_media_index_ = shown_media_index_;
            navigation_direction_ = media_index > shown_media_index_ ? 1 : -1;
            const auto &media = controller_.media();
            viewer_navigation_transition_ = previous_media_index_ < media.size() &&
                media_index < media.size();
        }
        shown_media_index_ = media_index;
        transition_linear_t_ =
            static_cast<double>(transition_frame_) / kTransitionFrames;
        transition_t_ = ease_out_cubic(transition_linear_t_);
        if (transition_frame_ < kTransitionFrames) ++transition_frame_;
    }

    // Fullscreen dip-through-black for Grid<->Viewer. Capture browsing uses a
    // direct directional crossfade so the viewer chrome never dims or flickers.
    void render_screen_fade(pu::ui::render::Renderer::Ref &drawer) {
        if (transition_t_ >= 1.0) return;
        const bool fades =
            (shown_screen_ == Screen::Grid && transition_from_ == Screen::Viewer) ||
            (shown_screen_ == Screen::Viewer &&
             (transition_from_ == Screen::Grid ||
              (transition_from_ == Screen::Viewer && !viewer_navigation_transition_)));
        if (!fades) return;
        const std::uint8_t alpha =
            static_cast<std::uint8_t>((1.0 - transition_t_) * 255.0);
        drawer->RenderRectangleFill({0, 0, 0, alpha}, 0, 0, kWidth, kHeight);
    }

    // How far a dialog still sits below its resting position this frame.
    std::int32_t dialog_rise() const {
        return static_cast<std::int32_t>((1.0 - transition_t_) * kDialogRiseHeight);
    }

    // The dim layer fades in only when a dialog opens over Grid or Viewer;
    // between two dialog screens it stays opaque so the backdrop never flashes.
    double dim_progress() const {
        const bool from_dialog = transition_from_ == Screen::ChatPicker;
        return from_dialog ? 1.0 : transition_t_;
    }

    // Stock Horizon selections breathe between two cyans on a ~1.5 s cycle.
    pu::ui::Color pulse_color() const {
        const std::uint32_t phase = pulse_frame_ % 90U;
        const double t = phase < 45U ? phase / 45.0 : (90U - phase) / 45.0;
        auto mix = [t](std::uint8_t from, std::uint8_t to) {
            return static_cast<std::uint8_t>(from + (to - from) * t);
        };
        return {mix(0, 90), mix(195, 225), mix(227, 255), 255};
    }

    pu::sdl2::Texture image(const std::string &path) {
        MediaItem media{path, path, MediaKind::Photo, 0, 0};
        std::string resolved_path;
        std::string error;
        if (!materialize_media_path(media, resolved_path, error)) {
            status_ = std::move(error);
            return nullptr;
        }
        auto found = std::find_if(image_slots_.begin(), image_slots_.end(),
                                  [&resolved_path](const ImageSlot &slot) { return slot.path == resolved_path; });
        if (found != image_slots_.end()) return found->texture;
        if (image_slots_.size() >= maximum_image_textures_) {
            pu::ui::render::DeleteTexture(image_slots_.front().texture);
            image_slots_.erase(image_slots_.begin());
        }
        image_slots_.push_back({resolved_path, pu::ui::render::LoadImageFromFile(resolved_path)});
        return image_slots_.back().texture;
    }

    void fitted_image(pu::ui::render::Renderer::Ref &drawer, pu::sdl2::Texture texture,
                      std::int32_t x, std::int32_t y, std::int32_t width,
                      std::int32_t height, std::uint8_t alpha = 255) {
        if (texture == nullptr) return;
        const std::int32_t source_width = pu::ui::render::GetTextureWidth(texture);
        const std::int32_t source_height = pu::ui::render::GetTextureHeight(texture);
        if (source_width <= 0 || source_height <= 0) return;
        const double scale = std::min(static_cast<double>(width) / source_width,
                                      static_cast<double>(height) / source_height);
        const std::int32_t render_width = static_cast<std::int32_t>(source_width * scale);
        const std::int32_t render_height = static_cast<std::int32_t>(source_height * scale);
        drawer->RenderTexture(texture, x + (width - render_width) / 2,
                              y + (height - render_height) / 2,
                              pu::ui::render::TextureRenderOptions(alpha, render_width,
                                  render_height, {}, {}, {}));
    }

    void dialog_face(pu::ui::render::Renderer::Ref &drawer, std::uint8_t dim_alpha,
                     std::int32_t x, std::int32_t y, std::int32_t width,
                     std::int32_t height, std::int32_t button_row_y,
                     double opacity = 1.0) {
        drawer->RenderRectangleFill(
            {0, 0, 0, static_cast<std::uint8_t>(
                dim_alpha * dim_progress() * opacity)},
            0, 0, kWidth, kHeight);
        drawer->RenderRoundedRectangleFill(with_opacity(kDialogFace, opacity),
                                           x, y, width, height, kDialogRadius);
        drawer->RenderRectangleFill(with_opacity(kDialogRule, opacity),
                                    x, button_row_y, width, 1);
    }

    void render_grid_cell(pu::ui::render::Renderer::Ref &drawer,
                          std::size_t index, std::int32_t x, std::int32_t y) {
        const auto &media = controller_.media();
        drawer->RenderRectangleFill(kBlack, x, y, kCellWidth, kCellHeight);
        fitted_image(drawer, thumbnail(index), x, y, kCellWidth, kCellHeight,
                     thumbnail_alpha(index));
        if (media[index].kind == MediaKind::Video) {
            std::string label = "▶";
            if (media[index].duration_ms > 0) {
                // Captures run a few frames off whole seconds; round to the nearest.
                label += " " + playback_time(
                    std::max<std::uint64_t>(1000U, media[index].duration_ms + 500U));
            }
            const pu::sdl2::Texture texture = text_texture(label, 16, kWhite);
            if (texture != nullptr) {
                const std::int32_t width = pu::ui::render::GetTextureWidth(texture) + 20;
                const std::int32_t badge_x = x + kCellWidth - 8 - width;
                drawer->RenderRoundedRectangleFill({0, 0, 0, 170}, badge_x,
                                                   y + kCellHeight - 32, width, 24, 4);
                drawer->RenderTexture(texture, badge_x + 10, y + kCellHeight - 30);
            }
        }
        if (!controller_.multi_select_active()) return;
        const bool marked = controller_.is_media_selected(index);
        if (marked) {
            render_outline(drawer, kAccent, x + 2, y + 2,
                           kCellWidth - 4, kCellHeight - 4, 5);
        }
        drawer->RenderRoundedRectangleFill(
            marked ? kAccent : pu::ui::Color{0, 0, 0, 150},
            x + 12, y + 12, 32, 32, 16);
        render_outline(drawer, kWhite, x + 18, y + 18, 20, 20, 2);
        if (marked) drawer->RenderRectangleFill(kWhite, x + 22, y + 22, 12, 12);
    }

    void render_grid_selection(pu::ui::render::Renderer::Ref &drawer,
                               std::int32_t x, std::int32_t y) {
        render_outline(drawer, kWhite, x - 3, y - 3,
                       kCellWidth + 6, kCellHeight + 6, 3);
        render_outline(drawer, pulse_color(), x - 9, y - 9,
                       kCellWidth + 18, kCellHeight + 18, 6);
    }

    const GridVisualLayout &current_grid_layout() {
        const auto &media = controller_.media();
        const std::int64_t first_time = media.empty() ? 0 : media.front().modified_time;
        const std::int64_t last_time = media.empty() ? 0 : media.back().modified_time;
        if (grid_layout_media_size_ != media.size() ||
            grid_layout_first_time_ != first_time ||
            grid_layout_last_time_ != last_time ||
            grid_layout_group_by_date_ != group_by_date_) {
            grid_layout_ = grid_visual_layout(media, group_by_date_);
            grid_layout_media_size_ = media.size();
            grid_layout_first_time_ = first_time;
            grid_layout_last_time_ = last_time;
            grid_layout_group_by_date_ = group_by_date_;
        }
        return grid_layout_;
    }

    void update_grid_scroll() {
        const auto now = std::chrono::steady_clock::now();
        const GridVisualLayout &layout = current_grid_layout();
        grid_scroll_maximum_y_ = grid_maximum_scroll(layout);
        grid_scroll_y_ = std::clamp(
            grid_scroll_y_, 0.0, grid_scroll_maximum_y_);
        grid_scroll_target_y_ = std::clamp(
            grid_scroll_target_y_, 0.0, grid_scroll_maximum_y_);

        double elapsed = 0.0;
        if (grid_scroll_render_time_.time_since_epoch().count() != 0) {
            elapsed = std::chrono::duration<double>(
                now - grid_scroll_render_time_).count();
        }
        grid_scroll_render_time_ = now;
        const double frame_delta = std::clamp(
            elapsed, 0.0, kGridScrollMaximumFrameDelta);

        if (controller_.screen() != Screen::Grid &&
            (grid_scroll_driver_ == GridScrollDriver::TouchDrag ||
             grid_scroll_driver_ == GridScrollDriver::Momentum)) {
            grid_scroll_velocity_y_ = 0.0;
            grid_scroll_driver_ = GridScrollDriver::Free;
        }

        switch (grid_scroll_driver_) {
            case GridScrollDriver::Selection: {
                target_grid_visible(layout, controller_.selected_media_index(),
                                    grid_scroll_target_y_);
                const double alpha = 1.0 -
                    std::exp(-kGridScrollResponse * frame_delta);
                grid_scroll_y_ +=
                    (grid_scroll_target_y_ - grid_scroll_y_) * alpha;
                if (std::abs(grid_scroll_target_y_ - grid_scroll_y_) <=
                    kGridScrollSnapThreshold) {
                    grid_scroll_y_ = grid_scroll_target_y_;
                }
                break;
            }
            case GridScrollDriver::TouchDrag:
                grid_scroll_y_ = std::clamp(
                    grid_scroll_y_, 0.0, grid_scroll_maximum_y_);
                grid_scroll_target_y_ = grid_scroll_y_;
                break;
            case GridScrollDriver::Momentum: {
                const double next_scroll =
                    grid_scroll_y_ + grid_scroll_velocity_y_ * frame_delta;
                const double clamped_scroll = std::clamp(
                    next_scroll, 0.0, grid_scroll_maximum_y_);
                const bool hit_boundary = clamped_scroll != next_scroll;
                grid_scroll_y_ = clamped_scroll;
                grid_scroll_target_y_ = grid_scroll_y_;
                grid_scroll_velocity_y_ *=
                    std::exp(-kGridMomentumFriction * frame_delta);
                if (hit_boundary ||
                    std::abs(grid_scroll_velocity_y_) <=
                        kGridMomentumStopVelocity) {
                    grid_scroll_velocity_y_ = 0.0;
                    grid_scroll_driver_ = GridScrollDriver::Free;
                }
                break;
            }
            case GridScrollDriver::Free:
                grid_scroll_target_y_ = grid_scroll_y_;
                break;
        }
    }

    void render_continuous_grid(pu::ui::render::Renderer::Ref &drawer) {
        const GridVisualLayout &layout = current_grid_layout();
        const std::int32_t scroll_y = rounded_grid_scroll(grid_scroll_y_);
        const std::int32_t clip_left = kGridX - kGridSelectionHalo;
        const std::int32_t clip_right =
            kGridX + (GalleryController::kGridColumns - 1) * kCellStrideX +
            kCellWidth + kGridSelectionHalo;
        const ScopedRendererClip clip(
            pu::ui::render::GetMainRenderer(), clip_left, kGridY,
            clip_right - clip_left, kGridViewportHeight);
        for (const GridHeaderPosition &header : layout.headers) {
            const std::int32_t y = grid_screen_y(header.virtual_y, scroll_y);
            if (y + kGroupedHeaderHeight <= kGridY || y >= kFooterRuleY) continue;
            pu::sdl2::Texture label_texture = text_texture(header.label, 18, kMuted);
            std::int32_t rule_x = kGridX + 300;
            if (label_texture != nullptr) {
                drawer->RenderTexture(label_texture, kGridX, y + 5,
                                      pu::ui::render::TextureRenderOptions(
                                          render_alpha_, {}, {}, {}, {}, {}));
                rule_x = kGridX + pu::ui::render::GetTextureWidth(label_texture) + 16;
            }
            const std::int32_t rule_right = kWidth - kGridX;
            if (rule_x < rule_right) {
                drawer->RenderRectangleFill(kDialogRule, rule_x, y + 17,
                                            rule_right - rule_x, 1);
            }
        }
        for (const GridItemPosition &item : layout.items) {
            const std::int32_t y = grid_screen_y(item.virtual_y, scroll_y);
            if (y + kCellHeight <= kGridY || y >= kFooterRuleY) continue;
            render_grid_cell(drawer, item.media_index,
                             kGridX + item.column * kCellStrideX, y);
        }
        const GridItemPosition *selected = grid_item(
            layout, controller_.selected_media_index());
        if (selected == nullptr) return;
        const std::int32_t y = grid_screen_y(selected->virtual_y, scroll_y);
        if (y + kCellHeight + kGridSelectionHalo > kGridY &&
            y - kGridSelectionHalo < kFooterRuleY) {
            render_grid_selection(drawer,
                                  kGridX + selected->column * kCellStrideX, y);
        }
    }

    const UploadStatus *active_upload() const {
        const auto active = std::find_if(
            uploads_.begin(), uploads_.end(), [](const UploadStatus &upload) {
                return upload.state == UploadState::Sending ||
                    upload.state == UploadState::Cancelling;
            });
        return active == uploads_.end() ? nullptr : &*active;
    }

    bool showing_upload_notice() const {
        return uploads_.empty() ||
            (!upload_notice_.empty() && active_upload() == nullptr);
    }

    // One line on what the queue is doing, or how the last upload ended.
    std::string upload_summary() const {
        if (showing_upload_notice()) return clipped(upload_notice_, 48);
        std::string label;
        const auto append = [&label](const std::string &part) {
            label += (label.empty() ? " " : " · ") + part;
        };
        const auto count = [this](UploadState state) {
            return std::count_if(uploads_.begin(), uploads_.end(),
                                 [state](const UploadStatus &upload) {
                                     return upload.state == state;
                                 });
        };
        if (const UploadStatus *active = active_upload()) {
            append(upload_progress_label(*active));
        }
        if (const auto waiting = count(UploadState::Waiting)) {
            append(tr_fmt(TextKey::UploadWaitingCount, std::to_string(waiting)));
        }
        if (const auto failed = count(UploadState::Failed)) {
            append(tr_fmt(TextKey::UploadFailedCount, std::to_string(failed)));
        }
        return label;
    }

    void render_upload_summary(pu::ui::render::Renderer::Ref &drawer,
                               const std::string &summary, std::int32_t x,
                               std::int32_t text_y, pu::ui::Color color,
                               bool align_right, std::int32_t zone_y,
                               std::int32_t zone_height) {
        const bool stopped = !showing_upload_notice() && std::all_of(
            uploads_.begin(), uploads_.end(), [](const UploadStatus &upload) {
                return upload.state == UploadState::Failed;
            });
        const pu::sdl2::Texture texture =
            text_texture(summary, 18, stopped ? kFailure : color);
        if (texture == nullptr) return;
        const std::int32_t width = pu::ui::render::GetTextureWidth(texture);
        if (align_right) x -= width;
        drawer->RenderTexture(texture, x, text_y);
        if (!uploads_.empty()) {
            hint_zones_.push_back({x - 24, zone_y, width + 48, zone_height,
                                   HintTag::Uploads});
        }
    }

    static std::string upload_progress_label(const UploadStatus &upload) {
        if (upload.state == UploadState::Cancelling) {
            return std::string(tr(TextKey::UploadCancelling));
        }
        return tr_fmt(upload.merging ? TextKey::UploadMergingPercent
                                     : TextKey::UploadSendingPercent,
                      std::to_string(upload.percent()));
    }

    void render_bar(pu::ui::render::Renderer::Ref &drawer, std::int32_t x,
                    std::int32_t y, std::int32_t width, std::int32_t height,
                    unsigned int percent) {
        drawer->RenderRoundedRectangleFill({205, 205, 208, 255},
                                           x, y, width, height, height / 2);
        if (percent == 0) return;
        drawer->RenderRoundedRectangleFill(
            kAccent, x, y,
            std::max<std::int32_t>(height, static_cast<std::int32_t>(percent) * width / 100),
            height, height / 2);
    }

    void render_grid(pu::ui::render::Renderer::Ref &drawer) {
        drawer->RenderRectangleFill(kBackground, 0, 0, kWidth, kHeight);
        const auto &media = controller_.media();
        const std::size_t selected_count = controller_.selected_media_count();
        text(drawer, !controller_.multi_select_active()
                 ? std::string(tr(TextKey::GridTitle))
                 : selected_count == 0
                     ? std::string(tr(TextKey::GridSelectCaptures))
                     : tr_fmt(TextKey::GridSelectedCount, std::to_string(selected_count)),
             29, kInk, 60, 27);
        drawer->RenderRectangleFill(kRule, kRuleInsetX, kHeaderRuleY,
                                    kWidth - 2 * kRuleInsetX, 1);
        // The header rule doubles as the progress bar of the running upload.
        if (const UploadStatus *active = active_upload()) {
            drawer->RenderRectangleFill(
                kAccent, kRuleInsetX, kHeaderRuleY - 1,
                static_cast<std::int32_t>(active->percent()) *
                    (kWidth - 2 * kRuleInsetX) / 100, 3);
        }
        const std::string upload_text = upload_summary();
        if (!upload_text.empty()) {
            render_upload_summary(drawer, upload_text, kWidth - 60, 40, kMuted, true,
                                  0, kHeaderRuleY);
        } else if (!controller_.multi_select_active() && !media.empty()) {
            text_right(drawer, capture_count(media.size()), 18, kMuted,
                       kWidth - 60, 40);
        }
        if (media.empty() && album_loading_) {
            text_center(drawer, std::string(tr(TextKey::GridLoadingTitle)), 25, kInk,
                        kWidth / 2, 320);
            text_center(drawer, std::string(tr(TextKey::GridLoadingSubtitle)),
                        18, kMuted, kWidth / 2, 366);
        } else if (media.empty()) {
            text_center(drawer, std::string(tr(TextKey::GridEmptyTitle)), 25, kInk,
                        kWidth / 2, 320);
            text_center(drawer, std::string(tr(TextKey::GridEmptySubtitle)),
                        18, kMuted, kWidth / 2, 366);
        }
        render_continuous_grid(drawer);
        drawer->RenderRectangleFill(kBackground, 0, kFooterRuleY, kWidth,
                                    kHeight - kFooterRuleY);
        drawer->RenderRectangleFill(kRule, kRuleInsetX, kFooterRuleY,
                                    kWidth - 2 * kRuleInsetX, 1);
        std::vector<HintItem> grid_hints;
        if (update_available_) {
            hint_left(drawer, button_label("", TextKey::HintUpdate),
                      HintTag::Update, 60, 663, 22, kInk, kFooterRuleY + 1,
                      kHeight - kFooterRuleY - 1);
        }
        grid_hints.push_back({button_label("", controller_.multi_select_active()
                                  ? TextKey::HintSelect : TextKey::HintView),
                              HintTag::View, 32});
        grid_hints.push_back({button_label("", TextKey::HintShare), HintTag::Share, 32});
        grid_hints.push_back({button_label("", group_by_date_
                                  ? TextKey::HintUngroup : TextKey::HintGroup),
                              HintTag::GroupDate, 32});
        grid_hints.push_back({button_label("", controller_.multi_select_active()
                                  ? TextKey::HintDone : TextKey::HintSelect),
                              HintTag::MultiSelect, 0});
        hints(drawer, grid_hints,
              kWidth - 60, 663, 22, kInk, kFooterRuleY + 1, kHeight - kFooterRuleY - 1);
    }

    void render_closing_dialog(pu::ui::render::Renderer::Ref &drawer) {
        if (transition_t_ >= 1.0 || transition_from_ != Screen::ChatPicker) return;
        render_chat_picker(drawer, 1.0 - transition_linear_t_,
                           static_cast<std::int32_t>(transition_t_ * kDialogRiseHeight));
    }

    void render_dialog_background(pu::ui::render::Renderer::Ref &drawer) {
        if (controller_.dialog_origin() == Screen::Grid) render_grid(drawer);
        else render_viewer(drawer);
    }

    void render_qr(pu::ui::render::Renderer::Ref &drawer, const std::string &content,
                   std::int32_t x, std::int32_t y, std::int32_t panel) {
        drawer->RenderRoundedRectangleFill(kWhite, x, y, panel, panel, 8);
        if (content.empty()) {
            text_center(drawer, std::string(tr(TextKey::SetupQrUnavailable)), 18, kFailure,
                        x + panel / 2, y + panel / 2 - 10);
            return;
        }
        if (qr_key_ != content) {
            qr_key_ = content;
            qr_size_ = 0;
            std::vector<std::uint8_t> qrcode(qrcodegen_BUFFER_LEN_MAX);
            std::vector<std::uint8_t> scratch(qrcodegen_BUFFER_LEN_MAX);
            if (qrcodegen_encodeText(content.c_str(), scratch.data(), qrcode.data(),
                                     qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN,
                                     qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO,
                                     true)) {
                qr_size_ = qrcodegen_getSize(qrcode.data());
                qr_modules_.assign(static_cast<std::size_t>(qr_size_) * qr_size_, 0);
                for (int row = 0; row < qr_size_; ++row) {
                    for (int column = 0; column < qr_size_; ++column) {
                        qr_modules_[static_cast<std::size_t>(row) * qr_size_ + column] =
                            qrcodegen_getModule(qrcode.data(), column, row) ? 1 : 0;
                    }
                }
            }
        }
        if (qr_size_ <= 0) {
            text_center(drawer, std::string(tr(TextKey::SetupQrUnavailable)), 18, kFailure,
                        x + panel / 2, y + panel / 2 - 10);
            return;
        }
        const std::int32_t scale = std::max<std::int32_t>(1, (panel - 32) / qr_size_);
        const std::int32_t origin_x = x + (panel - scale * qr_size_) / 2;
        const std::int32_t origin_y = y + (panel - scale * qr_size_) / 2;
        for (int row = 0; row < qr_size_; ++row) {
            for (int column = 0; column < qr_size_; ++column) {
                if (qr_modules_[static_cast<std::size_t>(row) * qr_size_ + column] == 0) continue;
                drawer->RenderRectangleFill(kBlack, origin_x + column * scale,
                                            origin_y + row * scale, scale, scale);
            }
        }
    }

    void render_token_setup(pu::ui::render::Renderer::Ref &drawer) {
        if (setup_fullscreen_) {
            drawer->RenderRectangleFill(kBackground, 0, 0, kWidth, kHeight);
            text_center(drawer, std::string(tr(TextKey::SetupFullscreenTitle)), 34, kInk, kWidth / 2, 54);
            text_center_fit(drawer, std::string(tr(TextKey::SetupFullscreenSubtitle)),
                            19, 16, kWidth - 80, kMuted, kWidth / 2, 104);
            render_qr(drawer, setup_url_, 170, 150, 390);
            constexpr std::int32_t full_max_w = kWidth - 630 - 40;
            text_fit(drawer, std::string(tr(TextKey::SetupFullscreenStep1)),
                     20, 16, full_max_w, kInk, 630, 192);
            text_fit(drawer, std::string(tr(TextKey::SetupFullscreenStep2)),
                     20, 16, full_max_w, kInk, 630, 246);
            text_fit(drawer, std::string(tr(TextKey::SetupFullscreenStep3)),
                     20, 16, full_max_w, kInk, 630, 300);
            text(drawer, std::string(tr(TextKey::SetupBrowserAddress)), 17, kMuted, 630, 374);
            text(drawer, clipped(setup_url_, 48), 18, kInk, 630, 406);
            if (!setup_notice_.empty()) {
                text(drawer, clipped(setup_notice_, 54), 18, kMuted, 630, 466);
            }
            text_center(drawer, button_label("", TextKey::SetupContinueWithout), 22, kDialogAction,
                        kWidth / 2, 660);
            return;
        }
        dialog_face(drawer, 150, kPickerX, kPickerY, kPickerWidth, kPickerHeight,
                    kPickerButtonY);
        text_center(drawer, std::string(tr(TextKey::SetupDialogTitle)), 25, kInk, kWidth / 2, 124);
        render_qr(drawer, setup_url_, kSetupQrX, kSetupQrY, kSetupQrPanel);
        constexpr std::int32_t dialog_max_w = kPickerX + kPickerWidth - kSetupTextX - 24;
        text_fit(drawer, std::string(tr(TextKey::SetupDialogStep1)), 20, 16, dialog_max_w, kInk, kSetupTextX, 192);
        text_fit(drawer, std::string(tr(TextKey::SetupDialogStep2)), 20, 16, dialog_max_w, kInk, kSetupTextX, 240);
        text_fit(drawer, std::string(tr(TextKey::SetupDialogWifiHint)), 17, 16, dialog_max_w - 24, kMuted, kSetupTextX + 24, 272);
        text_fit(drawer, std::string(tr(TextKey::SetupDialogStep3)), 20, 16, dialog_max_w, kInk, kSetupTextX, 320);
        text_fit(drawer, std::string(tr(TextKey::SetupDialogOpenBrowser)), 17, 16, dialog_max_w, kMuted, kSetupTextX, 384);
        text(drawer, clipped(setup_url_, 42), 18, kInk, kSetupTextX, 412);
        if (!setup_notice_.empty()) {
            text_center(drawer, clipped(setup_notice_, 64), 18, kMuted,
                        kWidth / 2, 514);
        }
        text_center(drawer, button_label("", TextKey::HintCancel), 24, kDialogAction, kWidth / 2,
                    kPickerButtonY + 20);
    }

    void render_viewer(pu::ui::render::Renderer::Ref &drawer) {
        drawer->RenderRectangleFill(kBlack, 0, 0, kWidth, kHeight);
        const auto &media = controller_.media();
        const bool video_selected = !media.empty() &&
            media[controller_.selected_media_index()].kind == MediaKind::Video;
        if (!media.empty()) {
            const std::size_t selected_index = controller_.selected_media_index();
            const MediaItem &selected = media[selected_index];
            if (viewer_navigation_transition_ && transition_t_ < 1.0 &&
                previous_media_index_ < media.size()) {
                const double motion_progress = transition_t_;
                const double opacity_progress = transition_linear_t_;
                const std::int32_t previous_x = static_cast<std::int32_t>(
                    -navigation_direction_ * motion_progress * kViewerNavigationOffset);
                const std::int32_t selected_x = static_cast<std::int32_t>(
                    navigation_direction_ * (1.0 - motion_progress) *
                    kViewerNavigationOffset);
                const std::uint8_t previous_alpha = static_cast<std::uint8_t>(
                    (1.0 - opacity_progress) * 255.0);
                const std::uint8_t selected_alpha = static_cast<std::uint8_t>(
                    opacity_progress * 255.0);
                const pu::sdl2::Texture previous_texture =
                    media[previous_media_index_].kind == MediaKind::Photo ?
                    image(media[previous_media_index_].path) :
                    thumbnail(previous_media_index_);
                const pu::sdl2::Texture selected_texture =
                    selected.kind == MediaKind::Photo ? image(selected.path) :
                                                        thumbnail(selected_index);
                fitted_image(drawer, previous_texture,
                             previous_x, 0, kWidth, kHeight, previous_alpha);
                fitted_image(drawer, selected_texture, selected_x, 0,
                             kWidth, kHeight, selected_alpha);
            } else if (selected.kind == MediaKind::Photo) {
                fitted_image(drawer, image(selected.path), 0, 0, kWidth, kHeight);
            } else {
                pu::sdl2::Texture frame = video_player_.texture();
                fitted_image(drawer, frame != nullptr ? frame :
                             thumbnail(selected_index),
                             0, 0, kWidth, kHeight);
            }
        }

        drawer->RenderRectangleFill(kOverlayBar, 0, kHeight - kViewerBarHeight,
                                    kWidth, kViewerBarHeight);
        if (!media.empty()) {
            text(drawer, std::to_string(controller_.selected_media_index() + 1) +
                 " / " + std::to_string(media.size()), 18, kOverlayInk, 40, 678);
        }
        const std::string upload_text = upload_summary();
        if (!upload_text.empty()) {
            render_upload_summary(drawer, upload_text, kViewerUploadX, 678, kOverlayInk,
                                  false, kHeight - kViewerBarHeight, kViewerBarHeight);
        }
        std::vector<HintItem> viewer_hints;
        if (video_selected) {
            viewer_hints.push_back({button_label("", TextKey::HintPlayPause), HintTag::PlayPause, 32});
        }
        viewer_hints.push_back({"", HintTag::Prev, 8});
        viewer_hints.push_back({"", HintTag::Next, 10});
        viewer_hints.push_back({std::string(tr(TextKey::HintBrowse)), HintTag::Next, 32});
        viewer_hints.push_back({button_label("", TextKey::HintShare), HintTag::Share, 32});
        viewer_hints.push_back({button_label("", TextKey::HintBack), HintTag::Back, 0});
        hints(drawer, viewer_hints, kWidth - 40, 676, 20, kWhite,
              kHeight - kViewerBarHeight, kViewerBarHeight);

        if (video_selected && controller_.screen() == Screen::Viewer) {
            const std::uint64_t position = video_player_.position_ms();
            const std::uint64_t duration = video_player_.duration_ms();
            const bool scrub_preview = scrub_direction_ != 0;
            std::uint64_t timeline_position = std::min(position, duration);
            if (scrub_preview) {
                const std::int64_t bounded_duration = static_cast<std::int64_t>(
                    std::min<std::uint64_t>(duration,
                        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())));
                const std::int64_t bounded_position = static_cast<std::int64_t>(
                    std::min<std::uint64_t>(position,
                        static_cast<std::uint64_t>(bounded_duration)));
                timeline_position = static_cast<std::uint64_t>(std::clamp(
                    bounded_position + scrub_offset_ms_, std::int64_t{0},
                    bounded_duration));
            }
            drawer->RenderRoundedRectangleFill({255, 255, 255, 60}, kTimelineX,
                                               kTimelineY, kTimelineWidth, 8, 4);
            if (duration > 0 && timeline_position > 0) {
                const std::int32_t fill_width = std::max<std::int32_t>(
                    8, static_cast<std::int32_t>(
                        std::min<std::uint64_t>(duration, timeline_position) * kTimelineWidth /
                        duration));
                drawer->RenderRoundedRectangleFill(kAccent, kTimelineX, kTimelineY,
                                                   fill_width, 8, 4);
            }
            const std::string timeline_label = scrub_preview ?
                std::string(tr(TextKey::ViewerScrub)) + " " +
                    playback_time_precise(timeline_position) + " (" +
                    playback_delta(scrub_offset_ms_) + ") / " +
                    playback_time_precise(duration) :
                playback_time(position) + " / " + playback_time(duration);
            text_right(drawer, timeline_label, 18, kWhite, kWidth - 40, 626);
            const std::string playback_status = video_player_.status();
            if (!playback_status.empty()) {
                text(drawer, clipped(playback_status, 72), 17, kOverlayInk, 40, 600);
            }
        }
    }

    void render_selected_row(pu::ui::render::Renderer::Ref &drawer, std::int32_t x,
                             std::int32_t y, std::int32_t width, std::int32_t height,
                             double opacity = 1.0) {
        drawer->RenderRoundedRectangleFill(with_opacity(kRowFace, opacity),
                                           x, y, width, height, 6);
        const pu::ui::Color pulse = with_opacity(pulse_color(), opacity);
        for (std::int32_t inset = 0; inset < 3; ++inset) {
            drawer->RenderRoundedRectangle(pulse, x - inset, y - inset,
                                           width + 2 * inset, height + 2 * inset, 6);
        }
    }

    // Springs toward open or closed from wherever it is, so reversing mid-slide is smooth.
    void advance_upload_panel() {
        const auto now = std::chrono::steady_clock::now();
        const double elapsed = std::min(
            std::chrono::duration<double>(now - panel_time_).count(),
            kGridScrollMaximumFrameDelta);
        panel_time_ = now;
        const double target = controller_.screen() == Screen::Uploads ? 1.0 : 0.0;
        constexpr int kSteps = 8;
        for (int step = 0; step < kSteps; ++step) {
            panel_velocity_ += ((target - panel_position_) * kPanelSpringStiffness -
                                panel_velocity_ * kPanelSpringDamping) * elapsed / kSteps;
            panel_position_ += panel_velocity_ * elapsed / kSteps;
        }
        const bool settled = std::abs(target - panel_position_) < 0.001 &&
            std::abs(panel_velocity_) < 0.01;
        if (settled || (target == 0.0 && panel_position_ < 0.0)) {
            panel_position_ = target;
            panel_velocity_ = 0.0;
        }
    }

    void render_uploads(pu::ui::render::Renderer::Ref &drawer) {
        const std::int32_t x = kWidth - static_cast<std::int32_t>(
            std::lround(panel_position_ * kPanelWidth));
        drawer->RenderRectangleFill(with_opacity({0, 0, 0, 110}, panel_position_),
                                    0, 0, kWidth, kHeight);
        // Reaches the screen edge even while the spring overshoots.
        drawer->RenderRectangleFill(kDialogFace, x, 0,
                                    std::max(kWidth - x, kPanelWidth), kHeight);
        text(drawer, std::string(tr(TextKey::UploadsTitle)), 29, kInk, x + kPanelRowInset + 16, 27);
        drawer->RenderRectangleFill(kRule, x + kPanelRowInset, kHeaderRuleY,
                                    kPanelRowWidth, 1);
        if (uploads_.empty()) {
            text_center(drawer, std::string(tr(TextKey::UploadsEmpty)), 22, kMuted,
                        x + kPanelWidth / 2, 340);
        }
        const auto selected_upload = std::find_if(
            uploads_.begin(), uploads_.end(), [this](const UploadStatus &upload) {
                return upload.id == selected_upload_id_;
            });
        const bool any = selected_upload != uploads_.end();
        const std::size_t selected = static_cast<std::size_t>(
            selected_upload - uploads_.begin());
        const std::size_t start = any ?
            first_visible_row(selected, kPanelVisibleRows) : 0;
        const std::int32_t row_x = x + kPanelRowInset;
        for (std::size_t row = 0;
             row < kPanelVisibleRows && start + row < uploads_.size(); ++row) {
            const UploadStatus &upload = uploads_[start + row];
            const std::int32_t row_y = kPanelRowY +
                static_cast<std::int32_t>(row) * kPanelRowStride;
            if (start + row == selected) {
                render_selected_row(drawer, row_x, row_y, kPanelRowWidth, kPanelRowHeight);
            }
            text(drawer, clipped(capture_count(upload.captures) + " · " +
                                 upload.destination, 34),
                 22, kInk, row_x + 16, row_y + 10);
            const std::int32_t status_y = row_y + 43;
            if (upload.state == UploadState::Failed) {
                text(drawer, clipped(upload.message, 46), 17, kFailure,
                     row_x + 16, status_y);
            } else if (upload.state == UploadState::Waiting) {
                text(drawer, std::string(tr(TextKey::UploadWaiting)), 17, kMuted, row_x + 16, status_y);
            } else {
                text(drawer, upload_progress_label(upload), 17, kMuted,
                     row_x + 16, status_y);
                render_bar(drawer, row_x + 16, row_y + 73, kPanelRowWidth - 32, 6,
                           upload.percent());
            }
        }
        drawer->RenderRectangleFill(kRule, x + kPanelRowInset, kFooterRuleY,
                                    kPanelRowWidth, 1);
        const bool failed = any && selected_upload->state == UploadState::Failed;
        const bool removable = any && selected_upload->state != UploadState::Cancelling;
        const std::int32_t third = kPanelWidth / 3;
        text_center_fit(drawer, button_label("", TextKey::HintRetry), 22, 16,
                        third - 12, failed ? kInk : kMuted,
                        x + third / 2, 663);
        text_center_fit(drawer, button_label("", failed ? TextKey::HintRemove : TextKey::HintCancel),
                        22, 16, third - 12,
                        removable ? kInk : kMuted, x + third + third / 2, 663);
        text_center_fit(drawer, button_label("", TextKey::HintClose), 22, 16,
                        third - 12, kInk, x + 2 * third + third / 2, 663);
    }

    void render_chat_picker(pu::ui::render::Renderer::Ref &drawer,
                            double opacity = 1.0,
                            std::optional<std::int32_t> rise_override = std::nullopt) {
        const std::int32_t rise = rise_override.value_or(dialog_rise());
        const std::uint8_t previous_render_alpha = render_alpha_;
        render_alpha_ = static_cast<std::uint8_t>(255.0 * opacity);
        dialog_face(drawer, 140, kPickerX, kPickerY + rise, kPickerWidth,
                    kPickerHeight, kPickerButtonY + rise, opacity);
        text_center(drawer, std::string(tr(TextKey::PickerTitle)), 25, kInk, kWidth / 2, 128 + rise);
        text_right(drawer, button_label("", TextKey::PickerBotSetup), 18, kMuted,
                   kPickerX + kPickerWidth - 24, 130 + rise);
        if (!status_.empty()) {
            text_center(drawer, clipped(status_, 70), 18, kMuted, kWidth / 2, 166 + rise);
        }
        const auto &chats = controller_.chats();
        if (chats.empty()) {
            text_center(drawer, std::string(tr(TextKey::PickerNoDestinations)), 23, kInk, kWidth / 2, 300 + rise);
            text_center_fit(drawer, std::string(tr(TextKey::PickerNoDestinationsHint)),
                            18, 16, kPickerWidth - 64, kMuted, kWidth / 2, 344 + rise);
        }
        const std::size_t selected = controller_.selected_chat_index();
        const std::size_t start = first_visible_row(selected, kPickerVisibleRows);
        for (std::size_t row = 0; row < kPickerVisibleRows && start + row < chats.size(); ++row) {
            const std::size_t index = start + row;
            const std::int32_t row_y = kPickerRowY + rise +
                static_cast<std::int32_t>(row) * kPickerRowStride;
            if (index == selected) {
                render_selected_row(drawer, kPickerRowX, row_y, kPickerRowWidth,
                                    kPickerRowHeight, opacity);
            } else if (row + 1 < kPickerVisibleRows && index + 1 < chats.size()) {
                drawer->RenderRectangleFill(with_opacity({215, 215, 218, 255}, opacity),
                                            kPickerRowX, row_y + kPickerRowHeight + 1,
                                            kPickerRowWidth, 1);
            }
            text(drawer, clipped(chats[index].title, 44), 23, kInk,
                 kPickerRowX + 16, row_y + 11);
        }
        const std::int32_t quarter = kPickerWidth / 4;
        drawer->RenderRectangleFill(with_opacity(kDialogRule, opacity),
                                    kPickerX + quarter,
                                    kPickerButtonY + rise, 1, kPickerButtonHeight);
        drawer->RenderRectangleFill(with_opacity(kDialogRule, opacity),
                                    kPickerX + 2 * quarter,
                                    kPickerButtonY + rise, 1, kPickerButtonHeight);
        drawer->RenderRectangleFill(with_opacity(kDialogRule, opacity),
                                    kPickerX + 3 * quarter,
                                    kPickerButtonY + rise, 1, kPickerButtonHeight);
        const std::int32_t label_y = kPickerButtonY + 20 + rise;
        text_center_fit(drawer, button_label("", TextKey::HintCancel), 24, 16,
                        quarter - 16, kDialogAction,
                        kPickerX + quarter / 2, label_y);
        const bool merge_available = controller_.video_merge_available();
        const std::string merge_label = button_label("", controller_.video_merge_enabled()
            ? TextKey::PickerMergeOn : TextKey::PickerMerge);
        text_center_fit(drawer, merge_label, 24, 16, quarter - 16,
                        merge_available ? kDialogAction : kMuted,
                        kPickerX + quarter + quarter / 2, label_y);
        text_center_fit(drawer, button_label("", TextKey::PickerRefresh), 24, 16,
                        quarter - 16, kDialogAction,
                        kPickerX + 2 * quarter + quarter / 2, label_y);
        text_center_fit(drawer, button_label("", TextKey::PickerSend), 24, 16,
                        quarter - 16, kDialogAction,
                        kPickerX + 3 * quarter + quarter / 2, label_y);
        render_alpha_ = previous_render_alpha;
    }

    void render_progress_panel(pu::ui::render::Renderer::Ref &drawer,
                               const std::string &title,
                               const std::string &preparing,
                               const std::string &button,
                               std::uint64_t current, std::uint64_t total,
                               std::int32_t rise) {
        dialog_face(drawer, 170, kDialogX, kDialogY + rise, kDialogWidth,
                    kDialogHeight, kDialogButtonY + rise);
        text_center(drawer, title, 25, kInk, kWidth / 2, 258 + rise);
        const std::uint64_t percent = total > 0
            ? std::min<std::uint64_t>(100, current * 100 / total) : 0;
        constexpr std::int32_t bar_x = 360;
        constexpr std::int32_t bar_width = 560;
        drawer->RenderRoundedRectangleFill({205, 205, 208, 255}, bar_x, 330 + rise,
                                           bar_width, 12, 6);
        if (percent > 0) {
            const std::int32_t fill_width = std::max<std::int32_t>(
                12, static_cast<std::int32_t>(percent * bar_width / 100));
            drawer->RenderRoundedRectangleFill(kAccent, bar_x, 330 + rise,
                                               fill_width, 12, 6);
        }
        text_center(drawer, total > 0 ? std::to_string(percent) + "%" : preparing,
                    18, kMuted, kWidth / 2, 358 + rise);
        text_center(drawer, button, 24,
                    button.empty() ? kMuted : kDialogAction,
                    kWidth / 2, kDialogButtonY + 20 + rise);
    }

    void render_update_notice(pu::ui::render::Renderer::Ref &drawer) {
        const std::int32_t rise = dialog_rise();
        if (update_installing_) {
            render_progress_panel(drawer, std::string(tr(TextKey::UpdateProgressTitle)),
                                  std::string(tr(TextKey::UpdatePreparingDownload)),
                                  std::string(tr(TextKey::UpdatePleaseWait)),
                                  update_current_.load(),
                                  update_total_.load(), rise);
            return;
        }
        dialog_face(drawer, 170, kDialogX, kDialogY + rise, kDialogWidth,
                    kDialogHeight, kDialogButtonY + rise);
        text_center(drawer, std::string(tr(TextKey::UpdateNoticeTitle)), 29, kInk,
                    kWidth / 2, 252 + rise);
        text_center(drawer, clipped(update_notice_, 62), 20, kInk,
                    kWidth / 2, 322 + rise);
        text_center(drawer, std::string(tr(TextKey::ButtonOk)), 24, kDialogAction,
                    kWidth / 2, kDialogButtonY + 20 + rise);
    }

    GalleryController &controller_;
    std::string &status_;
    VideoPlayer &video_player_;
    const std::vector<UploadStatus> &uploads_;
    const std::uint64_t &selected_upload_id_;
    const std::string &upload_notice_;
    bool &setup_active_;
    std::string &setup_url_;
    std::string &setup_notice_;
    bool &setup_fullscreen_;
    bool &album_loading_;
    bool &update_notice_active_;
    std::string &update_notice_;
    bool &update_available_;
    bool &update_installing_;
    std::atomic<std::uint64_t> &update_current_;
    std::atomic<std::uint64_t> &update_total_;
    bool &group_by_date_;
    double &grid_scroll_y_;
    double &grid_scroll_target_y_;
    double &grid_scroll_velocity_y_;
    double &grid_scroll_maximum_y_;
    GridScrollDriver &grid_scroll_driver_;
    std::int32_t &scrub_direction_;
    std::int64_t &scrub_offset_ms_;
    std::size_t thumbnail_cache_pages_{};
    std::size_t maximum_thumbnail_textures_{};
    std::size_t maximum_image_textures_{};
    std::vector<TextSlot> text_slots_;
    std::vector<ImageSlot> image_slots_;
    std::vector<ThumbnailSlot> thumbnail_slots_;
    std::vector<ThumbnailState> thumbnail_states_;
    std::vector<HintZone> hint_zones_;
    GridVisualLayout grid_layout_;
    std::size_t grid_layout_media_size_{std::numeric_limits<std::size_t>::max()};
    std::int64_t grid_layout_first_time_{};
    std::int64_t grid_layout_last_time_{};
    bool grid_layout_group_by_date_{};
    std::string qr_key_;
    std::vector<std::uint8_t> qr_modules_;
    int qr_size_{};
    std::size_t text_slot_{};
    std::uint8_t render_alpha_{255};
    std::uint32_t pulse_frame_{};
    bool thumbnail_loading_started_{};
    Screen shown_screen_{Screen::Grid};
    Screen transition_from_{Screen::Grid};
    std::size_t shown_media_index_{};
    std::size_t previous_media_index_{};
    std::int32_t navigation_direction_{1};
    std::uint32_t transition_frame_{kTransitionFrames};
    double transition_linear_t_{1.0};
    double transition_t_{1.0};
    std::chrono::steady_clock::time_point grid_scroll_render_time_{};
    std::chrono::steady_clock::time_point panel_time_{};
    double panel_position_{};
    double panel_velocity_{};
    bool viewer_navigation_transition_{};
    bool shown_update_notice_{};
};

GalleryApplication::GalleryApplication(pu::ui::render::Renderer::Ref renderer,
                                       AlbumScanResult album,
                                       std::unique_ptr<TelegramBot> bot,
                                       std::string telegram_status,
                                       bool telegram_token_present,
                                       bool release_updates_enabled,
                                       bool constrained_applet,
                                       std::string installed_nro_path)
    : Application(std::move(renderer)), bot_(std::move(bot)),
      status_(std::move(telegram_status)),
      telegram_token_present_(telegram_token_present),
      release_updates_enabled_(release_updates_enabled),
      constrained_applet_(constrained_applet),
      installed_nro_path_(std::move(installed_nro_path)) {
    controller_.set_media(std::move(album.items));
    if (!album.error.empty()) status_ = album.error;
    else if (album.truncated) status_ = std::string(tr(TextKey::AlbumTruncated));
}

GalleryApplication::~GalleryApplication() {
    upload_queue_.stop();
    if (setup_server_) setup_server_->stop();
    update_cancel_requested_ = true;
    duration_cancel_requested_ = true;
    if (duration_worker_.joinable()) duration_worker_.join();
    if (chat_refresh_worker_.joinable()) chat_refresh_worker_.join();
    if (album_worker_.joinable()) album_worker_.join();
    if (update_worker_.joinable()) update_worker_.join();
}

void GalleryApplication::OnLoad() {
    video_player_ = std::make_unique<VideoPlayer>(
        pu::ui::render::GetMainRenderer(), constrained_applet_);
    layout_ = pu::ui::Layout::New();
    layout_->SetBackgroundColor(kBackground);
    element_ = std::make_shared<GalleryElement>(controller_, status_, *video_player_,
                                                uploads_, selected_upload_id_,
                                                upload_notice_,
                                                setup_active_, setup_url_,
                                                setup_notice_, setup_fullscreen_,
                                                album_loading_,
                                                update_notice_active_, update_notice_,
                                                update_available_, update_installing_,
                                                update_current_, update_total_,
                                                group_by_date_, grid_scroll_y_,
                                                grid_scroll_target_y_,
                                                grid_scroll_velocity_y_,
                                                grid_scroll_maximum_y_,
                                                grid_scroll_driver_,
                                                scrub_direction_, scrub_offset_ms_,
                                                constrained_applet_);
    layout_->Add(element_);
    LoadLayout(layout_);
    SetOnInput([this](const u64 down, const u64, const u64 held, const pu::ui::TouchPoint touch) {
        on_input(down, held, touch);
    });
    AddRenderCallback([this] {
        if (video_player_) {
            video_player_->update_texture();
            if (video_player_->active() || video_player_->status() == tr(TextKey::VideoPlaybackFinished)) {
                status_ = video_player_->status();
            }
        }
        poll_uploads();
        poll_chat_refresh();
        poll_token_setup();
        poll_album_scan();
        poll_duration_scan();
        poll_release_update();
        start_deferred_background_work();
        advance_automation();
    });
    if (bot_) {
        std::vector<TelegramChat> cached;
        bot_->cached_chats(cached);
        controller_.set_chats(std::move(cached));
    } else if (!telegram_token_present_) {
        open_token_setup(true);
    }
    start_album_scan();
    if (!constrained_applet_) start_deferred_background_work();
}

void GalleryApplication::start_deferred_background_work() {
    if (background_work_started_) return;
    if (constrained_applet_ &&
        (++startup_render_frames_ < 30 || album_loading_)) return;
    background_work_started_ = true;
    if (bot_) start_chat_refresh();
    start_release_check();
    report_process_memory("background_started");
}

void GalleryApplication::start_release_check() {
#if defined(NXGALLERY_AUTOMATION_BUILD) && !defined(NXGALLERY_UPDATE_E2E_BUILD)
    return;
#endif
    if (!release_updates_enabled_ || update_worker_.joinable()) return;
    try {
        update_worker_ = std::thread([this] {
            UpdateResult result = check_latest_release(
                NXGALLERY_VERSION, &update_cancel_requested_);
            std::lock_guard<std::mutex> lock(update_mutex_);
            update_result_ = std::move(result);
        });
    } catch (const std::exception &error) {
        std::printf("NXGALLERY_DIAGNOSTIC event=release_update outcome=start_failed message=%s\n",
                    error.what());
    }
}

void GalleryApplication::start_release_install() {
    if (!available_update_ || update_worker_.joinable() || update_installing_) return;
    update_installing_ = true;
    update_current_ = 0;
    update_total_ = available_update_->asset_size;
    update_notice_ = tr_fmt(TextKey::UpdateDownloadingVerifying, available_update_->version);
    update_notice_active_ = true;
    const UpdateResult release = *available_update_;
    update_worker_ = std::thread([this, release] {
        auto progress = [this](std::uint64_t current, std::uint64_t total) {
            update_current_ = current;
            if (total > 0) update_total_ = total;
            return !update_cancel_requested_.load();
        };
        UpdateResult result = install_release(
            release, installed_nro_path_, &update_cancel_requested_, progress);
        std::lock_guard<std::mutex> lock(update_mutex_);
        update_result_ = std::move(result);
    });
}

void GalleryApplication::poll_release_update() {
    std::optional<UpdateResult> result;
    {
        std::lock_guard<std::mutex> lock(update_mutex_);
        result.swap(update_result_);
    }
    if (!result) return;
    if (update_worker_.joinable()) update_worker_.join();
    const char *outcome = result->outcome == UpdateOutcome::Available ? "available" :
        result->outcome == UpdateOutcome::Installed ? "installed" :
        result->outcome == UpdateOutcome::Failed ? "failed" : "current";
    std::printf("NXGALLERY_DIAGNOSTIC event=release_update outcome=%s version=%s message=%s\n",
                outcome, result->version.c_str(), result->message.c_str());
    if (result->outcome == UpdateOutcome::Available) {
        available_update_ = std::move(*result);
        update_available_ = true;
        return;
    }
    if (update_installing_) {
        update_installing_ = false;
        if (result->outcome == UpdateOutcome::Installed) {
            update_available_ = false;
            available_update_.reset();
        }
        update_notice_ = std::move(result->message);
        update_notice_active_ = true;
    }
}

void GalleryApplication::start_album_scan() {
    if (album_worker_.joinable() || !controller_.media().empty()) return;
    album_loading_ = true;
    if (controller_.media().empty() && status_.empty()) status_ = std::string(tr(TextKey::GridLoadingTitle));
    try {
        album_worker_ = std::thread([this] {
#ifdef NXGALLERY_AUTOMATION_BUILD
            AlbumScanResult album = scan_album(kRawAlbumPath);
#else
            AlbumScanResult album = scan_horizon_album();
            if (!album || album.items.empty()) {
                AlbumScanResult raw_album = scan_album(kRawAlbumPath);
                if (raw_album && !raw_album.items.empty()) album = std::move(raw_album);
            }
#endif
            std::lock_guard<std::mutex> lock(album_mutex_);
            album_result_ = std::move(album);
        });
    } catch (const std::exception &error) {
        album_loading_ = false;
        status_ = std::string(tr(TextKey::AlbumScanStartFailed));
        std::printf("NXGALLERY_DIAGNOSTIC event=album_scan state=start_failed message=%s\n",
                    error.what());
    }
}

void GalleryApplication::poll_album_scan() {
    std::optional<AlbumScanResult> album;
    {
        std::lock_guard<std::mutex> lock(album_mutex_);
        album.swap(album_result_);
    }
    if (!album) return;
    if (album_worker_.joinable()) album_worker_.join();
    album_loading_ = false;
    controller_.set_media(std::move(album->items));
    if (!album->error.empty()) status_ = std::move(album->error);
    else if (album->truncated) status_ = std::string(tr(TextKey::AlbumTruncated));
    else if (status_ == tr(TextKey::GridLoadingTitle)) status_.clear();
    start_duration_scan();
}

void GalleryApplication::start_duration_scan() {
    std::vector<std::pair<std::size_t, MediaItem>> videos;
    const auto &media = controller_.media();
    for (std::size_t index = 0; index < media.size(); ++index) {
        if (media[index].kind == MediaKind::Video) videos.push_back({index, media[index]});
    }
    if (videos.empty() || duration_worker_.joinable()) return;
    try {
        duration_worker_ = std::thread([this, videos = std::move(videos)] {
            const auto started = std::chrono::steady_clock::now();
            std::size_t resolved = 0;
            for (const auto &[index, video] : videos) {
                if (duration_cancel_requested_) return;
                const std::uint64_t duration = read_video_duration_ms(video);
                if (duration == 0) continue;
                ++resolved;
                std::lock_guard<std::mutex> lock(duration_mutex_);
                durations_.push_back({index, duration});
            }
            std::printf("NXGALLERY_DIAGNOSTIC event=duration_scan videos=%zu resolved=%zu elapsed_ms=%lld\n",
                        videos.size(), resolved, static_cast<long long>(
                            std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - started).count()));
        });
    } catch (const std::exception &error) {
        std::printf("NXGALLERY_DIAGNOSTIC event=duration_scan state=start_failed message=%s\n",
                    error.what());
    }
}

void GalleryApplication::poll_duration_scan() {
    std::vector<std::pair<std::size_t, std::uint64_t>> durations;
    {
        std::lock_guard<std::mutex> lock(duration_mutex_);
        durations.swap(durations_);
    }
    for (const auto &[index, duration] : durations) {
        controller_.set_media_duration(index, duration);
    }
}

void GalleryApplication::advance_automation() {
#ifdef NXGALLERY_UPDATE_E2E_BUILD
    ++automation_frame_;
    if (automation_frame_ > 1800 && update_available_ &&
        !update_installing_) start_release_install();
#elif defined(NXGALLERY_AUTOMATION_BUILD)
    constexpr char kSendTrigger[] = "sdmc:/switch/nxgallery/automation-send";
    ++automation_frame_;
    if (automation_frame_ == 120 && controller_.screen() == Screen::Grid) {
        controller_.handle(Action::Confirm);
    } else if (automation_frame_ == 180 && controller_.screen() == Screen::Viewer &&
               !controller_.media().empty() &&
               controller_.media()[controller_.selected_media_index()].kind == MediaKind::Video) {
        video_player_->play(controller_.media()[controller_.selected_media_index()]);
    } else if (automation_frame_ == 240 && video_player_->active()) {
        video_player_->toggle_pause();
    } else if (automation_frame_ == 250 && video_player_->paused()) {
        automation_paused_frames_ = video_player_->frames_decoded();
    } else if (automation_frame_ == 300 && video_player_->paused()) {
        const bool frozen = video_player_->frames_decoded() == automation_paused_frames_;
        std::printf("NXGALLERY_AUTOMATION phase=video_pause result=%s frames=%llu\n",
                    frozen ? "pass" : "fail",
                    static_cast<unsigned long long>(video_player_->frames_decoded()));
        video_player_->toggle_pause();
    } else if ((automation_frame_ == 360 || automation_frame_ == 380 ||
                automation_frame_ == 400) &&
               controller_.screen() == Screen::Viewer) {
        cancel_video_scrub();
        video_player_->stop();
        controller_.handle(automation_frame_ == 400 ? Action::Right : Action::Left);
        const auto &media = controller_.media();
        if (!media.empty() &&
            media[controller_.selected_media_index()].kind == MediaKind::Video) {
            video_player_->play(media[controller_.selected_media_index()]);
        }
    } else if (automation_frame_ > 420 && controller_.screen() == Screen::Viewer) {
        std::FILE *trigger = std::fopen(kSendTrigger, "rb");
        if (trigger == nullptr) return;
        std::fclose(trigger);
        open_chat_picker();
    } else if (automation_frame_ > 420 && !automation_send_started_ &&
               controller_.screen() == Screen::ChatPicker) {
        std::FILE *trigger = std::fopen(kSendTrigger, "rb");
        if (trigger == nullptr) return;
        std::fclose(trigger);
        if (std::remove(kSendTrigger) != 0) {
            status_ = "Could not consume automation send trigger";
            return;
        }
        automation_send_started_ = true;
        auto request = controller_.handle(Action::Confirm);
        if (request) enqueue_share(std::move(*request));
    }
#endif
}

void GalleryApplication::open_chat_picker() {
    cancel_video_scrub();
    if (video_player_) video_player_->stop();
    if (!bot_) status_ = std::string(tr(TextKey::TelegramNotConfigured));
    controller_.handle(Action::Share);
}

UploadQueue::Sender GalleryApplication::share_sender() const {
    return [bot = bot_](const ShareRequest &share, TelegramBot::TransferProgress progress) {
        return send_share(*bot, share, std::move(progress));
    };
}

void GalleryApplication::enqueue_share(ShareRequest request) {
    if (!bot_) return;
    upload_queue_.enqueue(std::move(request), share_sender());
}

void GalleryApplication::retry_selected_upload() {
    if (bot_) upload_queue_.retry(selected_upload_id_, share_sender());
}

void GalleryApplication::open_uploads() {
    if (uploads_.empty()) return;
    cancel_video_scrub();
    if (video_player_) video_player_->stop();
    selected_upload_id_ = uploads_.front().id;
    controller_.handle(Action::ShowUploads);
}

std::size_t GalleryApplication::selected_upload_index() const {
    return static_cast<std::size_t>(std::find_if(
        uploads_.begin(), uploads_.end(), [this](const UploadStatus &upload) {
            return upload.id == selected_upload_id_;
        }) - uploads_.begin());
}

void GalleryApplication::move_upload_selection(std::int32_t step) {
    if (uploads_.empty()) return;
    const std::int64_t last = static_cast<std::int64_t>(uploads_.size()) - 1;
    const std::int64_t index = std::clamp<std::int64_t>(
        static_cast<std::int64_t>(selected_upload_index()) + step, 0, last);
    selected_upload_id_ = uploads_[static_cast<std::size_t>(index)].id;
}

void GalleryApplication::poll_uploads() {
    const std::size_t selected = selected_upload_index();
    uploads_ = upload_queue_.snapshot();
    // When the selected upload leaves the queue, its neighbour takes over.
    if (!uploads_.empty() && selected_upload_index() == uploads_.size()) {
        selected_upload_id_ = uploads_[std::min(selected, uploads_.size() - 1)].id;
    }
    if (auto notice = upload_queue_.take_notice()) {
        std::printf("NXGALLERY_DIAGNOSTIC event=upload_finished remaining=%zu\n",
                    uploads_.size());
        upload_notice_ = std::move(*notice);
        upload_notice_frames_ = kUploadNoticeFrames;
    } else if (upload_notice_frames_ > 0 && --upload_notice_frames_ == 0) {
        upload_notice_.clear();
    }
}

void GalleryApplication::start_chat_refresh() {
    if (!bot_ || chat_refresh_worker_.joinable()) return;
    try {
        chat_refresh_worker_ = std::thread([this] {
            std::vector<TelegramChat> chats;
            BotResult result = bot_->refresh_chats(chats);
            std::lock_guard<std::mutex> lock(chat_refresh_mutex_);
            refreshed_chats_ = std::move(chats);
            chat_refresh_result_ = std::move(result);
        });
    } catch (const std::exception &error) {
        status_ = std::string(tr(TextKey::ChatRefreshStartFailed));
        std::printf("NXGALLERY_DIAGNOSTIC event=chat_refresh state=start_failed message=%s\n",
                    error.what());
    }
}

void GalleryApplication::poll_chat_refresh() {
    std::optional<BotResult> result;
    std::vector<TelegramChat> chats;
    {
        std::lock_guard<std::mutex> lock(chat_refresh_mutex_);
        if (!chat_refresh_result_) return;
        result.swap(chat_refresh_result_);
        chats.swap(refreshed_chats_);
    }
    if (chat_refresh_worker_.joinable()) chat_refresh_worker_.join();
    controller_.set_chats(std::move(chats));
    status_ = std::move(result->message);
}

void GalleryApplication::toggle_video_playback() {
    const auto &media = controller_.media();
    if (media.empty() ||
        media[controller_.selected_media_index()].kind != MediaKind::Video) {
        return;
    }
    if (video_player_->active()) video_player_->toggle_pause();
    else video_player_->play(media[controller_.selected_media_index()]);
}

void GalleryApplication::update_video_scrub(std::int32_t direction) {
    if (direction == 0 || !video_player_ || !video_player_->active()) {
        cancel_video_scrub();
        return;
    }
    if (scrub_direction_ != 0 && scrub_direction_ != direction) {
        commit_video_scrub();
    }
    if (scrub_direction_ == 0) {
        scrub_direction_ = direction;
        scrub_hold_frames_ = 0;
        scrub_offset_ms_ = 0;
    }

    if (scrub_hold_frames_ <=
        std::numeric_limits<std::uint32_t>::max() - kScrubHoldFrameStep) {
        scrub_hold_frames_ += kScrubHoldFrameStep;
    }
    const std::uint64_t ramp_frames = scrub_hold_frames_;
    const std::int64_t increment_ms = std::min<std::int64_t>(
        kScrubMaxIncrementMs,
        kScrubBaseIncrementMs + static_cast<std::int64_t>(
            ramp_frames * ramp_frames / kScrubRampDivisor));

    const std::uint64_t raw_duration = video_player_->duration_ms();
    const std::int64_t duration = static_cast<std::int64_t>(
        std::min<std::uint64_t>(raw_duration,
            static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())));
    const std::int64_t position = static_cast<std::int64_t>(
        std::min<std::uint64_t>(video_player_->position_ms(),
            static_cast<std::uint64_t>(duration)));
    scrub_offset_ms_ = std::clamp(
        scrub_offset_ms_ + direction * increment_ms, -position, duration - position);
}

void GalleryApplication::commit_video_scrub() {
    if (scrub_direction_ == 0) return;
    const std::int64_t committed_offset_ms = scrub_offset_ms_;
    if (video_player_) video_player_->seek_relative(committed_offset_ms);
    scrub_direction_ = 0;
    scrub_hold_frames_ = 0;
    scrub_offset_ms_ = 0;
}

void GalleryApplication::cancel_video_scrub() {
    scrub_direction_ = 0;
    scrub_hold_frames_ = 0;
    scrub_offset_ms_ = 0;
}

bool GalleryApplication::move_grid(Action action) {
    if (controller_.screen() != Screen::Grid || controller_.media().empty()) {
        return false;
    }
    const GridVisualLayout layout =
        grid_visual_layout(controller_.media(), group_by_date_);
    const GridItemPosition *current = grid_item(
        layout, controller_.selected_media_index());
    if (current == nullptr) return true;

    if (grid_scroll_driver_ != GridScrollDriver::Selection) {
        grid_scroll_velocity_y_ = 0.0;
        const double viewport_top = grid_scroll_y_;
        const double viewport_bottom = viewport_top + kGridViewportHeight;
        if (!grid_item_intersects(*current, viewport_top, viewport_bottom)) {
            const double viewport_center =
                viewport_top + kGridViewportHeight / 2.0;
            const GridItemPosition *anchor = nullptr;
            std::int32_t best_column_distance =
                std::numeric_limits<std::int32_t>::max();
            double best_vertical_distance = std::numeric_limits<double>::max();
            for (const GridItemPosition &candidate : layout.items) {
                if (!grid_item_intersects(candidate, viewport_top, viewport_bottom)) {
                    continue;
                }
                const std::int32_t column_distance =
                    std::abs(candidate.column - current->column);
                const double vertical_distance = std::abs(
                    candidate.virtual_y + kCellHeight / 2.0 - viewport_center);
                if (column_distance < best_column_distance ||
                    (column_distance == best_column_distance &&
                     vertical_distance < best_vertical_distance)) {
                    anchor = &candidate;
                    best_column_distance = column_distance;
                    best_vertical_distance = vertical_distance;
                }
            }
            if (anchor != nullptr) {
                controller_.select_media(anchor->media_index);
                current = grid_item(layout, anchor->media_index);
            }
        }
        grid_scroll_driver_ = GridScrollDriver::Selection;
    }

    if (!group_by_date_) {
        controller_.handle(action);
        target_grid_visible(layout, controller_.selected_media_index(),
                            grid_scroll_target_y_);
        return true;
    }

    if (action == Action::Left || action == Action::Right) {
        const std::size_t index = current->media_index;
        if (action == Action::Left && index > 0) controller_.select_media(index - 1);
        if (action == Action::Right && index + 1 < controller_.media().size()) {
            controller_.select_media(index + 1);
        }
        target_grid_visible(layout, controller_.selected_media_index(),
                            grid_scroll_target_y_);
        return true;
    }
    if (action != Action::Up && action != Action::Down) return false;

    std::int32_t target_y = action == Action::Up ?
        std::numeric_limits<std::int32_t>::min() :
        std::numeric_limits<std::int32_t>::max();
    for (const GridItemPosition &candidate : layout.items) {
        if (action == Action::Up && candidate.virtual_y < current->virtual_y) {
            target_y = std::max(target_y, candidate.virtual_y);
        } else if (action == Action::Down && candidate.virtual_y > current->virtual_y) {
            target_y = std::min(target_y, candidate.virtual_y);
        }
    }
    if (target_y == std::numeric_limits<std::int32_t>::min() ||
        target_y == std::numeric_limits<std::int32_t>::max()) return true;
    const GridItemPosition *best = nullptr;
    for (const GridItemPosition &candidate : layout.items) {
        if (candidate.virtual_y != target_y) continue;
        if (best == nullptr || std::abs(candidate.column - current->column) <
                               std::abs(best->column - current->column)) {
            best = &candidate;
        }
    }
    if (best != nullptr) controller_.select_media(best->media_index);
    target_grid_visible(layout, controller_.selected_media_index(),
                        grid_scroll_target_y_);
    return true;
}

void GalleryApplication::toggle_grid_grouping() {
    group_by_date_ = !group_by_date_;
    grid_scroll_velocity_y_ = 0.0;
    grid_scroll_driver_ = GridScrollDriver::Selection;
    const GridVisualLayout layout =
        grid_visual_layout(controller_.media(), group_by_date_);
    grid_scroll_maximum_y_ = grid_maximum_scroll(layout);
    grid_scroll_target_y_ = 0.0;
    target_grid_visible(layout, controller_.selected_media_index(),
                        grid_scroll_target_y_);
    grid_scroll_y_ = grid_scroll_target_y_;
}

void GalleryApplication::on_swipe(std::int32_t dx, std::int32_t dy) {
    if (setup_active_) return;
    const bool vertical = std::abs(dy) >= std::abs(dx);
    if (controller_.screen() == Screen::Viewer && !vertical) {
        cancel_video_scrub();
        if (video_player_) video_player_->stop();
        controller_.handle(dx < 0 ? Action::Right : Action::Left);
        return;
    }
    if (controller_.screen() == Screen::Uploads) {
        const std::int32_t step = static_cast<std::int32_t>(kPanelVisibleRows);
        if (vertical) move_upload_selection(dy < 0 ? step : -step);
        else if (dx > 0) controller_.handle(Action::Back);
        return;
    }
    if (controller_.screen() == Screen::ChatPicker && vertical) {
        const auto &chats = controller_.chats();
        if (chats.empty()) return;
        const std::size_t step = 6;
        const std::size_t index = controller_.selected_chat_index();
        if (dy < 0) controller_.select_chat(std::min(index + step, chats.size() - 1));
        else controller_.select_chat(index >= step ? index - step : 0);
    }
}

bool GalleryApplication::dispatch_hint(pu::ui::TouchPoint touch) {
    const auto tag = element_->hint_at(static_cast<std::int32_t>(touch.x),
                                       static_cast<std::int32_t>(touch.y));
    if (!tag) return false;
    std::printf("NXGALLERY_DIAGNOSTIC event=touch_hint tag=%d\n",
                static_cast<int>(*tag));
    switch (*tag) {
        case HintTag::View: controller_.handle(Action::Confirm); break;
        case HintTag::PlayPause: toggle_video_playback(); break;
        case HintTag::Prev:
        case HintTag::Next:
            cancel_video_scrub();
            if (video_player_) video_player_->stop();
            controller_.handle(*tag == HintTag::Prev ? Action::Left : Action::Right);
            break;
        case HintTag::Share: open_chat_picker(); break;
        case HintTag::MultiSelect:
            controller_.handle(Action::ToggleMultiSelect);
            break;
        case HintTag::GroupDate: toggle_grid_grouping(); break;
        case HintTag::Uploads: open_uploads(); break;
        case HintTag::Update: start_release_install(); break;
        case HintTag::Back:
            cancel_video_scrub();
            if (video_player_) video_player_->stop();
            controller_.handle(Action::Back);
            break;
    }
    return true;
}

void GalleryApplication::on_touch(pu::ui::TouchPoint touch) {
    if (update_notice_active_) {
        if (update_installing_) return;
        update_notice_active_ = false;
        return;
    }
    if (setup_active_) {
        if (touch.HitsRegion(kPickerX, kPickerButtonY, kPickerWidth,
                             kPickerButtonHeight)) {
            close_token_setup();
            status_ = std::string(tr(TextKey::SetupCancelled));
        }
        return;
    }
    if ((controller_.screen() == Screen::Grid ||
         controller_.screen() == Screen::Viewer) && dispatch_hint(touch)) {
        return;
    }
    if (controller_.screen() == Screen::Grid) {
        const GridVisualLayout layout =
            grid_visual_layout(controller_.media(), group_by_date_);
        const std::int32_t touch_y = static_cast<std::int32_t>(touch.y);
        if (touch_y < kGridY || touch_y >= kFooterRuleY) return;
        const std::int32_t scroll_y = rounded_grid_scroll(grid_scroll_y_);
        for (const GridItemPosition &item : layout.items) {
            const std::int32_t y = grid_screen_y(item.virtual_y, scroll_y);
            const std::int32_t visible_top = std::max(y, kGridY);
            const std::int32_t visible_bottom =
                std::min(y + kCellHeight, kFooterRuleY);
            if (visible_bottom <= visible_top) continue;
            if (touch.HitsRegion(kGridX + item.column * kCellStrideX,
                                 visible_top, kCellWidth,
                                 visible_bottom - visible_top)) {
                controller_.select_media(item.media_index);
                controller_.handle(Action::Confirm);
                return;
            }
        }
        return;
    }
    if (controller_.screen() == Screen::Viewer) {
        if (touch.HitsRegion(0, 0, kWidth, kHeight - kViewerBarHeight)) {
            toggle_video_playback();
        }
        return;
    }
    if (controller_.screen() == Screen::ChatPicker) {
        const std::int32_t quarter = kPickerWidth / 4;
        if (touch.HitsRegion(kPickerX, kPickerButtonY, quarter,
                             kPickerButtonHeight)) {
            controller_.handle(Action::Back);
            return;
        }
        if (touch.HitsRegion(kPickerX + quarter, kPickerButtonY, quarter,
                             kPickerButtonHeight)) {
            controller_.handle(Action::ToggleVideoMerge);
            return;
        }
        if (touch.HitsRegion(kPickerX + 2 * quarter, kPickerButtonY, quarter,
                             kPickerButtonHeight)) {
            refresh_chats_from_ui();
            return;
        }
        if (touch.HitsRegion(kPickerX + 3 * quarter, kPickerButtonY, quarter,
                             kPickerButtonHeight)) {
            auto request = controller_.handle(Action::Confirm);
            if (request) enqueue_share(std::move(*request));
            return;
        }
        const std::size_t selected = controller_.selected_chat_index();
        const std::size_t start = first_visible_row(selected, kPickerVisibleRows);
        for (std::size_t row = 0; row < kPickerVisibleRows && start + row < controller_.chats().size(); ++row) {
            if (touch.HitsRegion(kPickerRowX, kPickerRowY +
                                 static_cast<std::int32_t>(row) * kPickerRowStride,
                                 kPickerRowWidth, kPickerRowHeight)) {
                controller_.select_chat(start + row);
                return;
            }
        }
        return;
    }
    if (controller_.screen() == Screen::Uploads) {
        const std::int32_t third = kPanelWidth / 3;
        const std::int32_t footer_height = kHeight - kFooterRuleY;
        if (touch.HitsRegion(0, 0, kPanelX, kHeight) ||
            touch.HitsRegion(kPanelX + 2 * third, kFooterRuleY, third, footer_height)) {
            controller_.handle(Action::Back);
        } else if (touch.HitsRegion(kPanelX + third, kFooterRuleY, third, footer_height)) {
            upload_queue_.remove(selected_upload_id_);
        } else if (touch.HitsRegion(kPanelX, kFooterRuleY, third, footer_height)) {
            retry_selected_upload();
        } else {
            const std::size_t start = first_visible_row(selected_upload_index(),
                                                        kPanelVisibleRows);
            for (std::size_t row = 0;
                 row < kPanelVisibleRows && start + row < uploads_.size(); ++row) {
                if (touch.HitsRegion(kPanelX + kPanelRowInset, kPanelRowY +
                                     static_cast<std::int32_t>(row) * kPanelRowStride,
                                     kPanelRowWidth, kPanelRowHeight)) {
                    selected_upload_id_ = uploads_[start + row].id;
                    return;
                }
            }
        }
    }
}

void GalleryApplication::open_token_setup(bool fullscreen) {
    if (setup_active_) return;
    cancel_video_scrub();
    if (video_player_) video_player_->stop();
    setup_fullscreen_ = fullscreen;
    if (fullscreen) {
        setup_active_ = true;
        setup_notice_ = std::string(tr(TextKey::SetupPreparingConnection));
    }
    const std::uint32_t host = static_cast<std::uint32_t>(gethostid());
    if (host == 0 || host == INADDR_NONE || host == htonl(INADDR_LOOPBACK)) {
        status_ = std::string(tr(TextKey::SetupConnectWifiFirst));
        if (fullscreen) setup_notice_ = status_;
        return;
    }
    in_addr address{};
    address.s_addr = host;
    char ip_text[INET_ADDRSTRLEN] = {};
    if (inet_ntop(AF_INET, &address, ip_text, sizeof(ip_text)) == nullptr) {
        status_ = std::string(tr(TextKey::SetupReadAddressFailed));
        if (fullscreen) setup_notice_ = status_;
        return;
    }
    std::uint32_t raw = 0;
    randomGet(&raw, sizeof(raw));
    char secret[9] = {};
    std::snprintf(secret, sizeof(secret), "%08x", raw);
    auto server = std::make_unique<TokenSetupServer>();
    std::string error;
    if (!server->start(ip_text, kSetupPort, secret, error)) {
        status_ = error;
        if (fullscreen) setup_notice_ = status_;
        return;
    }
    setup_server_ = std::move(server);
    setup_url_ = setup_server_->url();
    setup_notice_ = std::string(tr(TextKey::SetupWaitingForPhone));
    setup_active_ = true;
    std::printf("NXGALLERY_DIAGNOSTIC event=token_setup state=open port=%u\n",
                static_cast<unsigned int>(kSetupPort));
}

void GalleryApplication::close_token_setup() {
    setup_active_ = false;
    setup_fullscreen_ = false;
    if (setup_server_) {
        setup_server_->stop();
        setup_server_.reset();
    }
    setup_url_.clear();
    setup_notice_.clear();
}

void GalleryApplication::poll_token_setup() {
    if (setup_server_) {
        const TokenSetupServer::State state = setup_server_->state();
        if (state == TokenSetupServer::State::Received &&
            pending_setup_token_.empty()) {
            pending_setup_token_ = setup_server_->take_token();
            setup_notice_ = std::string(tr(TextKey::SetupTokenReceived));
        } else if (state == TokenSetupServer::State::Failed) {
            status_ = setup_server_->failure_reason();
            close_token_setup();
        }
    }
    // Swapping the bot must wait until the chat refresh can no longer touch it.
    if (!pending_setup_token_.empty() && !chat_refresh_worker_.joinable()) {
        apply_setup_token();
    }
}

void GalleryApplication::apply_setup_token() {
    TelegramConfig config;
    config.bot_token = pending_setup_token_;
    auto existing = load_telegram_config(kTelegramConfigPath);
    if (existing) {
        config.chats = std::move(existing.config->chats);
        config.discover_chats = existing.config->discover_chats;
    }
    const std::string serialized = serialize_telegram_config(config);
    (void)mkdir("sdmc:/switch", 0777);
    (void)mkdir("sdmc:/switch/nxgallery", 0777);
    std::FILE *out = std::fopen(kTelegramConfigPath, "wb");
    const bool persisted = out != nullptr &&
        std::fwrite(serialized.data(), 1, serialized.size(), out) == serialized.size();
    if (out != nullptr) std::fclose(out);
    std::printf("NXGALLERY_DIAGNOSTIC event=telegram_config_persist path=%s result=%s\n",
                kTelegramConfigPath, persisted ? "pass" : "fail");
    bot_ = std::make_shared<TelegramBot>(std::move(config));
    telegram_token_present_ = true;
    std::vector<TelegramChat> cached;
    bot_->cached_chats(cached);
    controller_.set_chats(std::move(cached));
    status_ = std::string(tr(persisted ? TextKey::SetupConnectedLooking
                                       : TextKey::SetupTokenSaveFailed));
    std::fill(pending_setup_token_.begin(), pending_setup_token_.end(), '\0');
    pending_setup_token_.clear();
    close_token_setup();
    start_chat_refresh();
}

void GalleryApplication::refresh_chats_from_ui() {
    if (!bot_) status_ = std::string(tr(TextKey::TelegramNotConfigured));
    else if (chat_refresh_worker_.joinable()) status_ = std::string(tr(TextKey::ChatRefreshAlreadyRunning));
    else {
        status_ = std::string(tr(TextKey::ChatRefreshingBackground));
        start_chat_refresh();
    }
}

void GalleryApplication::on_input(std::uint64_t down, std::uint64_t held,
                                  pu::ui::TouchPoint touch) {
    if (!touch.IsEmpty()) {
        // Plutonium scales hid touch coordinates by its constexpr ScreenFactor
        // (1920/1280 = 1.5); our canvas is 1280x720, so undo that here.
        const std::int32_t tx = static_cast<std::int32_t>(touch.x / pu::ui::render::ScreenFactor);
        const std::int32_t ty = static_cast<std::int32_t>(touch.y / pu::ui::render::ScreenFactor);
        const auto now = std::chrono::steady_clock::now();
        if (!touch_down_) {
            touch_down_ = true;
            touch_start_x_ = touch_last_x_ = tx;
            touch_start_y_ = touch_last_y_ = ty;
            touch_press_time_ = touch_sample_time_ = now;
            grid_touch_candidate_ = controller_.screen() == Screen::Grid &&
                ty >= kGridY && ty < kFooterRuleY;
            grid_touch_dragging_ = false;
            if (grid_touch_candidate_) {
                grid_touch_start_scroll_y_ = grid_scroll_y_;
                grid_scroll_velocity_y_ = 0.0;
                grid_scroll_target_y_ = grid_scroll_y_;
                grid_scroll_driver_ = GridScrollDriver::TouchDrag;
            }
        } else {
            if (grid_touch_candidate_) {
                const double distance = std::hypot(
                    static_cast<double>(tx - touch_start_x_),
                    static_cast<double>(ty - touch_start_y_));
                if (!grid_touch_dragging_ && distance >= kGridDragThresholdPx) {
                    grid_touch_dragging_ = true;
                }
                const double sample_delta = std::chrono::duration<double>(
                    now - touch_sample_time_).count();
                if (grid_touch_dragging_) {
                    grid_scroll_y_ = std::clamp(
                        grid_touch_start_scroll_y_ - (ty - touch_start_y_),
                        0.0, grid_scroll_maximum_y_);
                    grid_scroll_target_y_ = grid_scroll_y_;
                    if (sample_delta > 0.0) {
                        const double instant_velocity = std::clamp(
                            -(ty - touch_last_y_) / sample_delta,
                            -kGridMaximumFlingVelocity,
                            kGridMaximumFlingVelocity);
                        const double alpha = 1.0 - std::exp(
                            -kGridTouchVelocityResponse * std::min(
                                sample_delta, kGridScrollMaximumFrameDelta));
                        grid_scroll_velocity_y_ +=
                            (instant_velocity - grid_scroll_velocity_y_) * alpha;
                    }
                }
            }
            touch_last_x_ = tx;
            touch_last_y_ = ty;
            touch_sample_time_ = now;
        }
    } else if (touch_down_) {
        touch_down_ = false;
        const std::int32_t dx = touch_last_x_ - touch_start_x_;
        const std::int32_t dy = touch_last_y_ - touch_start_y_;
        const auto now = std::chrono::steady_clock::now();
        const auto touch_duration = std::chrono::duration_cast<
            std::chrono::milliseconds>(now - touch_press_time_).count();
        if (grid_touch_candidate_) {
            if (grid_touch_dragging_) {
                if (std::abs(grid_scroll_velocity_y_) >
                    kGridMomentumStopVelocity) {
                    grid_scroll_driver_ = GridScrollDriver::Momentum;
                } else {
                    grid_scroll_velocity_y_ = 0.0;
                    grid_scroll_driver_ = GridScrollDriver::Free;
                }
            } else {
                grid_scroll_velocity_y_ = 0.0;
                grid_scroll_driver_ = GridScrollDriver::Selection;
                if (touch_duration <= kGridTapMaximumDurationMs) {
                    on_touch(pu::ui::TouchPoint{
                        static_cast<u32>(touch_last_x_),
                        static_cast<u32>(touch_last_y_)});
                }
            }
            const char *touch_result = grid_touch_dragging_ ? "drag" :
                (touch_duration <= kGridTapMaximumDurationMs ? "tap" : "cancel");
            std::printf("NXGALLERY_DIAGNOSTIC event=grid_touch result=%s delta=%d,%d velocity=%.2f duration_ms=%lld\n",
                        touch_result, dx, dy,
                        grid_scroll_velocity_y_,
                        static_cast<long long>(touch_duration));
            grid_touch_candidate_ = false;
            grid_touch_dragging_ = false;
        } else {
            // A press that starts on a hint bar is always a tap: the bars are
            // button rows, and drift along them must not turn into a swipe.
            bool on_hint_bar = false;
            if (controller_.screen() == Screen::Grid ||
                controller_.screen() == Screen::Uploads) {
                on_hint_bar = touch_start_y_ >= kFooterRuleY;
            } else if (controller_.screen() == Screen::Viewer) {
                on_hint_bar = touch_start_y_ >= kHeight - kViewerBarHeight;
            }
            const bool swipe = !on_hint_bar &&
                (std::abs(dx) >= kSwipeThreshold ||
                 std::abs(dy) >= kSwipeThreshold);
            std::printf("NXGALLERY_DIAGNOSTIC event=touch result=%s start=%d,%d delta=%d,%d screen=%d\n",
                        swipe ? "swipe" : "tap", touch_start_x_, touch_start_y_,
                        dx, dy, static_cast<int>(controller_.screen()));
            if (swipe) {
                on_swipe(dx, dy);
            } else {
                on_touch(pu::ui::TouchPoint{static_cast<u32>(touch_start_x_),
                                            static_cast<u32>(touch_start_y_)});
            }
        }
    }

    // Held d-pad or stick directions repeat after a short delay.
    static constexpr std::array<std::uint64_t, 8> kDirectionMasks{
        HidNpadButton_AnyUp, HidNpadButton_AnyDown,
        HidNpadButton_Left, HidNpadButton_Right,
        HidNpadButton_StickLLeft, HidNpadButton_StickLRight,
        HidNpadButton_StickRLeft, HidNpadButton_StickRRight};
    constexpr std::uint32_t kRepeatDelayFrames = 18;
    constexpr std::uint32_t kRepeatIntervalFrames = 5;
    std::uint64_t direction_fire = 0;
    for (std::size_t index = 0; index < kDirectionMasks.size(); ++index) {
        const std::uint64_t mask = kDirectionMasks[index];
        if ((down & mask) != 0) {
            dir_hold_frames_[index] = 0;
            direction_fire |= mask;
        } else if ((held & mask) != 0) {
            ++dir_hold_frames_[index];
            if (dir_hold_frames_[index] >= kRepeatDelayFrames &&
                (dir_hold_frames_[index] - kRepeatDelayFrames) % kRepeatIntervalFrames == 0) {
                direction_fire |= mask;
            }
        } else {
            dir_hold_frames_[index] = 0;
        }
    }
    const std::uint64_t viewer_browse_fire = direction_fire &
        (HidNpadButton_Left | HidNpadButton_Right |
         HidNpadButton_StickLLeft | HidNpadButton_StickLRight);
    const std::uint64_t raw_right_stick_horizontal = (down | held) &
        (HidNpadButton_StickRLeft | HidNpadButton_StickRRight);
    std::uint64_t horizontal_navigation_fire = direction_fire &
        (HidNpadButton_Left | HidNpadButton_Right |
         HidNpadButton_StickLLeft | HidNpadButton_StickLRight |
         HidNpadButton_StickRLeft | HidNpadButton_StickRRight);

    if (setup_active_) {
        if ((down & HidNpadButton_B) != 0) {
            close_token_setup();
            status_ = std::string(tr(TextKey::SetupCancelled));
        }
        return;
    }
    if (update_notice_active_) {
        if (update_installing_) return;
        if ((down & (HidNpadButton_A | HidNpadButton_B)) != 0) {
            update_notice_active_ = false;
        }
        return;
    }
    if ((down & HidNpadButton_Minus) != 0 &&
        controller_.screen() == Screen::Grid && update_available_) {
        start_release_install();
        return;
    }
    if ((down & HidNpadButton_Plus) != 0 &&
        controller_.screen() == Screen::ChatPicker) {
        open_token_setup();
        return;
    }
    if ((down & HidNpadButton_Plus) != 0 &&
        controller_.screen() == Screen::Grid) {
        controller_.handle(Action::ToggleMultiSelect);
        return;
    }
    if (controller_.screen() == Screen::Uploads) {
        if ((down & (HidNpadButton_B | HidNpadButton_R)) != 0) {
            controller_.handle(Action::Back);
        } else if ((down & HidNpadButton_X) != 0) {
            upload_queue_.remove(selected_upload_id_);
        } else if ((down & HidNpadButton_A) != 0) {
            retry_selected_upload();
        } else if ((direction_fire & HidNpadButton_AnyUp) != 0) {
            move_upload_selection(-1);
        } else if ((direction_fire & HidNpadButton_AnyDown) != 0) {
            move_upload_selection(1);
        }
        return;
    }
    if ((down & HidNpadButton_R) != 0 &&
        (controller_.screen() == Screen::Grid ||
         controller_.screen() == Screen::Viewer)) {
        open_uploads();
        return;
    }
    if (controller_.screen() == Screen::Viewer &&
        !controller_.media().empty() &&
        controller_.media()[controller_.selected_media_index()].kind == MediaKind::Video) {
        const bool scrub_left =
            (raw_right_stick_horizontal & HidNpadButton_StickRLeft) != 0;
        const bool scrub_right =
            (raw_right_stick_horizontal & HidNpadButton_StickRRight) != 0;
        const std::int32_t scrub_direction = scrub_left == scrub_right ? 0 :
            (scrub_left ? -1 : 1);
        if ((down & HidNpadButton_A) != 0) {
            if ((down & HidNpadButton_B) == 0 && viewer_browse_fire == 0 &&
                scrub_direction_ != 0 && scrub_direction != scrub_direction_) {
                commit_video_scrub();
            }
            toggle_video_playback();
            return;
        }
        if ((down & HidNpadButton_B) != 0 ||
            viewer_browse_fire != 0) {
            cancel_video_scrub();
            video_player_->stop();
        } else {
            if (scrub_direction_ != 0 && scrub_direction != scrub_direction_) {
                commit_video_scrub();
            }
            if (scrub_direction != 0) {
                update_video_scrub(scrub_direction);
                return;
            }
            if (raw_right_stick_horizontal != 0) return;
        }
        if (viewer_browse_fire != 0) {
            horizontal_navigation_fire = viewer_browse_fire;
        }
    }
    if ((down & HidNpadButton_X) != 0 &&
        (controller_.screen() == Screen::Grid ||
         controller_.screen() == Screen::Viewer)) {
        open_chat_picker();
        return;
    }
    if ((down & HidNpadButton_X) != 0 &&
        controller_.screen() == Screen::ChatPicker) {
        controller_.handle(Action::ToggleVideoMerge);
        return;
    }
    if ((down & HidNpadButton_Y) != 0 && controller_.screen() == Screen::Grid) {
        toggle_grid_grouping();
        return;
    }
    if ((down & HidNpadButton_Y) != 0 && controller_.screen() == Screen::ChatPicker) {
        refresh_chats_from_ui();
        return;
    }
    std::optional<ShareRequest> request;
    if ((down & HidNpadButton_A) != 0) request = controller_.handle(Action::Confirm);
    else if ((down & HidNpadButton_B) != 0) controller_.handle(Action::Back);
    else if ((horizontal_navigation_fire &
              (HidNpadButton_Left | HidNpadButton_StickLLeft |
               HidNpadButton_StickRLeft)) != 0) {
        if (!move_grid(Action::Left)) controller_.handle(Action::Left);
    }
    else if ((horizontal_navigation_fire &
              (HidNpadButton_Right | HidNpadButton_StickLRight |
               HidNpadButton_StickRRight)) != 0) {
        if (!move_grid(Action::Right)) controller_.handle(Action::Right);
    }
    else if ((direction_fire & HidNpadButton_AnyUp) != 0) {
        if (!move_grid(Action::Up)) controller_.handle(Action::Up);
    }
    else if ((direction_fire & HidNpadButton_AnyDown) != 0) {
        if (!move_grid(Action::Down)) controller_.handle(Action::Down);
    }
    if (request) enqueue_share(std::move(*request));
}

}  // namespace nxgallery
