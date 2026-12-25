#include <nxgallery/album_index.hpp>
#include <nxgallery/gallery_controller.hpp>
#include <nxgallery/i18n.hpp>
#include <nxgallery/mp4_duration.hpp>
#include <nxgallery/release_update.hpp>
#include <nxgallery/telegram_batches.hpp>
#include <nxgallery/telegram_config.hpp>
#include <nxgallery/token_setup.hpp>
#include <nxgallery/upload_queue.hpp>
#include <nxgallery/video_merge.hpp>

#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <utime.h>
#include <unistd.h>

namespace {

void controller_flow() {
    nxgallery::GalleryController controller;
    controller.set_media({
        {"a.jpg", "a.jpg", nxgallery::MediaKind::Photo, 2, 10},
        {"b.mp4", "b.mp4", nxgallery::MediaKind::Video, 1, 20},
    });
    controller.set_chats({{2, "Zeta", "group"}, {1, "Alpha", "private"}});
    controller.select_media(1);
    assert(controller.selected_media_index() == 1);
    controller.select_media(99);
    assert(controller.selected_media_index() == 1);
    controller.select_chat(1);
    assert(controller.selected_chat_index() == 1);
    controller.select_chat(99);
    assert(controller.selected_chat_index() == 1);
    controller.select_chat(0);
    assert(controller.screen() == nxgallery::Screen::Grid);
    controller.handle(nxgallery::Action::Confirm);
    assert(controller.screen() == nxgallery::Screen::Viewer);
    controller.handle(nxgallery::Action::Share);
    assert(controller.screen() == nxgallery::Screen::ChatPicker);
    assert(controller.chats().front().title == "Alpha");
    const auto request = controller.handle(nxgallery::Action::Confirm);
    assert(request.has_value());
    assert(request->media.size() == 1);
    assert(request->media.front().kind == nxgallery::MediaKind::Video);
    assert(request->media.front().filename == "b.mp4");
    assert(request->chat.id == 1);
    assert(controller.screen() == nxgallery::Screen::Viewer);
    controller.handle(nxgallery::Action::ShowUploads);
    assert(controller.screen() == nxgallery::Screen::Uploads);
    controller.handle(nxgallery::Action::Back);
    assert(controller.screen() == nxgallery::Screen::Viewer);
    controller.handle(nxgallery::Action::Back);
    controller.handle(nxgallery::Action::ShowUploads);
    controller.handle(nxgallery::Action::Back);
    assert(controller.screen() == nxgallery::Screen::Grid);
}

void grid_multi_select_flow() {
    nxgallery::GalleryController controller;
    std::vector<nxgallery::MediaItem> media;
    for (int index = 0; index < 25; ++index) {
        media.push_back({std::to_string(index) + ".jpg", std::to_string(index),
                         nxgallery::MediaKind::Photo, 25 - index, 1});
    }
    controller.set_media(std::move(media));
    controller.set_chats({{42, "Saved", "private"}});

    controller.handle(nxgallery::Action::Share);
    assert(controller.screen() == nxgallery::Screen::ChatPicker);
    auto request = controller.handle(nxgallery::Action::Confirm);
    assert(request && request->media.size() == 1);
    assert(request->media.front().filename == "0");
    assert(controller.screen() == nxgallery::Screen::Grid);

    controller.handle(nxgallery::Action::ToggleMultiSelect);
    assert(controller.multi_select_active());
    for (int index = 0; index < 25; ++index) {
        controller.select_media(static_cast<std::size_t>(index));
        controller.handle(nxgallery::Action::Confirm);
    }
    assert(controller.selected_media_count() == 25);
    assert(controller.is_media_selected(0));
    assert(controller.is_media_selected(24));
    controller.select_media(0);
    controller.handle(nxgallery::Action::Confirm);
    assert(!controller.is_media_selected(0));
    assert(controller.selected_media_count() == 24);

    controller.handle(nxgallery::Action::Share);
    assert(controller.screen() == nxgallery::Screen::ChatPicker);
    controller.handle(nxgallery::Action::Back);
    assert(controller.screen() == nxgallery::Screen::Grid);
    assert(controller.multi_select_active());
    assert(controller.selected_media_count() == 24);
    controller.handle(nxgallery::Action::Share);
    request = controller.handle(nxgallery::Action::Confirm);
    assert(request && request->media.size() == 24);
    for (std::size_t index = 0; index < request->media.size(); ++index) {
        assert(request->media[index].filename == std::to_string(24 - index));
    }
    assert(controller.screen() == nxgallery::Screen::Grid);
    assert(!controller.multi_select_active());
    assert(controller.selected_media_count() == 0);
}

void video_merge_selection_flow() {
    nxgallery::GalleryController controller;
    controller.set_media({
        {"new.mp4", "new.mp4", nxgallery::MediaKind::Video, 3,
         8U * 1024U * 1024U},
        {"middle.mp4", "middle.mp4", nxgallery::MediaKind::Video, 2,
         9U * 1024U * 1024U},
        {"old.mp4", "old.mp4", nxgallery::MediaKind::Video, 1,
         10U * 1024U * 1024U},
    });
    controller.set_chats({{42, "Saved", "private"}});
    controller.handle(nxgallery::Action::ToggleMultiSelect);
    for (std::size_t index = 0; index < 3; ++index) {
        controller.select_media(index);
        controller.handle(nxgallery::Action::Confirm);
    }
    controller.handle(nxgallery::Action::Share);
    assert(controller.screen() == nxgallery::Screen::ChatPicker);
    assert(controller.video_merge_available());
    assert(!controller.video_merge_enabled());
    controller.handle(nxgallery::Action::ToggleVideoMerge);
    assert(controller.video_merge_enabled());
    auto request = controller.handle(nxgallery::Action::Confirm);
    assert(request && request->merge_videos);
    assert(request->media.size() == 3);
    assert(request->media[0].filename == "old.mp4");
    assert(request->media[2].filename == "new.mp4");

    std::vector<nxgallery::MediaItem> mixed{
        {"a.mp4", "a.mp4", nxgallery::MediaKind::Video, 2, 1},
        {"b.jpg", "b.jpg", nxgallery::MediaKind::Photo, 1, 1},
    };
    assert(nxgallery::video_merge_selection_error(mixed) ==
           "Only videos can be merged");
    mixed[1].kind = nxgallery::MediaKind::Video;
    mixed[0].size = nxgallery::kMaximumMergedVideoBytes;
    assert(nxgallery::video_merge_selection_error(mixed) ==
           "Merged video would exceed the 48 MiB Telegram limit");
}

std::vector<nxgallery::MediaItem> batching_media(std::size_t count) {
    std::vector<nxgallery::MediaItem> media;
    media.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        media.push_back({std::to_string(index) + ".jpg", std::to_string(index),
                         nxgallery::MediaKind::Photo,
                         static_cast<std::int64_t>(index), index + 1});
    }
    return media;
}

void telegram_batching_flow() {
    const auto media = batching_media(25);
    std::vector<std::vector<std::string>> calls;
    std::vector<std::uint64_t> progress_values;
    std::vector<std::uint64_t> progress_totals;

    const auto result = nxgallery::send_telegram_batches(
        media,
        [&](std::uint64_t current, std::uint64_t total) {
            progress_values.push_back(current);
            progress_totals.push_back(total);
            return true;
        },
        [&](const nxgallery::MediaItem &item,
            nxgallery::TelegramBot::TransferProgress progress) {
            calls.push_back({item.filename});
            assert(progress(item.size / 2, item.size));
            assert(progress(item.size, item.size));
            return nxgallery::BotResult{true, "sent"};
        },
        [&](const std::vector<nxgallery::MediaItem> &batch,
            nxgallery::TelegramBot::TransferProgress progress) {
            std::vector<std::string> names;
            std::uint64_t bytes = 0;
            for (const auto &item : batch) {
                names.push_back(item.filename);
                bytes += item.size;
            }
            calls.push_back(std::move(names));
            assert(progress(bytes / 2, bytes));
            assert(progress(bytes, bytes));
            return nxgallery::BotResult{true, "sent"};
        });

    assert(result.success);
    assert(calls.size() == 3);
    assert(calls[0].size() == 10);
    assert(calls[1].size() == 10);
    assert(calls[2].size() == 5);
    assert(calls[0].front() == "0" && calls[0].back() == "9");
    assert(calls[1].front() == "10" && calls[1].back() == "19");
    assert(calls[2].front() == "20" && calls[2].back() == "24");
    assert(progress_values.size() == progress_totals.size());
    assert(!progress_values.empty());
    for (std::size_t index = 1; index < progress_values.size(); ++index) {
        assert(progress_values[index] >= progress_values[index - 1]);
        assert(progress_totals[index] == progress_totals[0]);
    }
    assert(progress_values.back() == progress_totals.back());
}

void telegram_batching_stops_on_failure() {
    const auto media = batching_media(25);
    int group_calls = 0;
    int single_calls = 0;
    const auto result = nxgallery::send_telegram_batches(
        media, {},
        [&](const nxgallery::MediaItem &,
            nxgallery::TelegramBot::TransferProgress) {
            ++single_calls;
            return nxgallery::BotResult{true, "sent"};
        },
        [&](const std::vector<nxgallery::MediaItem> &batch,
            nxgallery::TelegramBot::TransferProgress) {
            assert(batch.size() == 10);
            ++group_calls;
            return nxgallery::BotResult{group_calls == 1,
                                         group_calls == 1 ? "sent" : "failed"};
        });
    assert(!result.success);
    assert(result.message == "Some captures were sent; remaining transfer failed");
    assert(result.delivered == 10);
    assert(group_calls == 2);
    assert(single_calls == 0);
}

void telegram_batching_uses_singleton_remainder() {
    const auto media = batching_media(21);
    int group_calls = 0;
    int single_calls = 0;
    const auto result = nxgallery::send_telegram_batches(
        media, {},
        [&](const nxgallery::MediaItem &item,
            nxgallery::TelegramBot::TransferProgress) {
            assert(item.filename == "20");
            ++single_calls;
            return nxgallery::BotResult{true, "sent"};
        },
        [&](const std::vector<nxgallery::MediaItem> &batch,
            nxgallery::TelegramBot::TransferProgress) {
            assert(batch.size() == 10);
            ++group_calls;
            return nxgallery::BotResult{true, "sent"};
        });
    assert(result.success);
    assert(group_calls == 2);
    assert(single_calls == 1);
}

void telegram_batching_splits_by_request_size() {
    constexpr std::uint64_t mebibyte = 1024U * 1024U;
    std::vector<nxgallery::MediaItem> media{
        {"0.mp4", "0", nxgallery::MediaKind::Video, 0, 20U * mebibyte},
        {"1.mp4", "1", nxgallery::MediaKind::Video, 1, 20U * mebibyte},
        {"2.mp4", "2", nxgallery::MediaKind::Video, 2, 20U * mebibyte},
        {"3.mp4", "3", nxgallery::MediaKind::Video, 3, 50U * mebibyte},
        {"4.jpg", "4", nxgallery::MediaKind::Photo, 4, mebibyte},
        {"5.jpg", "5", nxgallery::MediaKind::Photo, 5, mebibyte},
    };
    std::vector<std::vector<std::string>> calls;
    std::vector<std::uint64_t> progress_values;
    std::vector<std::uint64_t> progress_totals;

    const auto result = nxgallery::send_telegram_batches(
        media,
        [&](std::uint64_t current, std::uint64_t total) {
            progress_values.push_back(current);
            progress_totals.push_back(total);
            return true;
        },
        [&](const nxgallery::MediaItem &item,
            nxgallery::TelegramBot::TransferProgress progress) {
            calls.push_back({item.filename});
            assert(progress(item.size, item.size));
            return nxgallery::BotResult{true, "sent"};
        },
        [&](const std::vector<nxgallery::MediaItem> &batch,
            nxgallery::TelegramBot::TransferProgress progress) {
            std::vector<std::string> names;
            std::uint64_t bytes = 0;
            for (const auto &item : batch) {
                names.push_back(item.filename);
                bytes += item.size;
            }
            calls.push_back(std::move(names));
            assert(bytes <= nxgallery::kMaximumTelegramRequestMediaBytes);
            assert(progress(bytes, bytes));
            return nxgallery::BotResult{true, "sent"};
        });

    assert(result.success);
    assert(calls.size() == 4);
    assert((calls[0] == std::vector<std::string>{"0", "1"}));
    assert((calls[1] == std::vector<std::string>{"2"}));
    assert((calls[2] == std::vector<std::string>{"3"}));
    assert((calls[3] == std::vector<std::string>{"4", "5"}));
    assert(progress_values.size() == progress_totals.size());
    assert(!progress_values.empty());
    for (std::size_t index = 1; index < progress_values.size(); ++index) {
        assert(progress_values[index] >= progress_values[index - 1]);
        assert(progress_totals[index] == progress_totals[0]);
    }
    assert(progress_values.back() == progress_totals.back());
}

void telegram_batching_stops_on_cancellation() {
    const auto media = batching_media(21);
    int group_calls = 0;
    int single_calls = 0;
    std::size_t progress_calls = 0;
    const auto result = nxgallery::send_telegram_batches(
        media,
        [&](std::uint64_t, std::uint64_t) {
            ++progress_calls;
            return progress_calls < 3;
        },
        [&](const nxgallery::MediaItem &,
            nxgallery::TelegramBot::TransferProgress) {
            ++single_calls;
            return nxgallery::BotResult{true, "sent"};
        },
        [&](const std::vector<nxgallery::MediaItem> &batch,
            nxgallery::TelegramBot::TransferProgress progress) {
            ++group_calls;
            std::uint64_t bytes = 0;
            for (const auto &item : batch) bytes += item.size;
            assert(progress(bytes, bytes));
            return nxgallery::BotResult{true, "sent"};
        });
    assert(!result.success);
    assert(result.message ==
           "Some captures were sent before transfer was cancelled");
    assert(group_calls == 1);
    assert(single_calls == 0);
}

void grid_boundaries() {
    nxgallery::GalleryController controller;
    std::vector<nxgallery::MediaItem> media;
    for (int index = 0; index < 14; ++index) {
        media.push_back({std::to_string(index) + ".jpg", std::to_string(index), nxgallery::MediaKind::Photo, index, 1});
    }
    controller.set_media(std::move(media));
    controller.handle(nxgallery::Action::Left);
    assert(controller.selected_media_index() == 0);
    for (int index = 0; index < 3; ++index) controller.handle(nxgallery::Action::Down);
    assert(controller.selected_media_index() == 12);
    assert(controller.grid_page_start() == 12);
    controller.handle(nxgallery::Action::Right);
    assert(controller.selected_media_index() == 13);
    controller.handle(nxgallery::Action::Right);
    assert(controller.selected_media_index() == 13);
}

void config_contract() {
    auto parsed = nxgallery::parse_telegram_config(
        "bot_token=123456:abc_DEF-123\n"
        "chat=-1001234567890|Family room\n"
        "chat=42|Me\n");
    assert(parsed);
    assert(parsed.config->discover_chats);
    assert(parsed.config->chats.size() == 2);
    assert(parsed.config->bot_token == "123456:abc_DEF-123");

    parsed = nxgallery::parse_telegram_config(
        "bot_token=123456:abc\n"
        "discover_chats=false\n");
    assert(!parsed);
    assert(parsed.error.find("at least one chat") != std::string::npos);

    parsed = nxgallery::parse_telegram_config(
        "api_id=123\n"
        "bot_token=123456:abc\n");
    assert(!parsed);
    assert(parsed.line == 1);
}

void album_scan_contract() {
    char pattern[] = "/tmp/nxgallery-test.XXXXXX";
    char *root = mkdtemp(pattern);
    assert(root != nullptr);
    const std::string nested = std::string(root) + "/2026/07/17";
    assert(mkdir((std::string(root) + "/2026").c_str(), 0700) == 0);
    assert(mkdir((std::string(root) + "/2026/07").c_str(), 0700) == 0);
    assert(mkdir(nested.c_str(), 0700) == 0);
    { std::ofstream(nested + "/capture.JPG") << "photo"; }
    { std::ofstream(nested + "/clip.mp4") << "video"; }
    { std::ofstream(nested + "/ignore.txt") << "ignore"; }
    const auto result = nxgallery::scan_album(root);
    assert(result);
    assert(result.items.size() == 2);
    bool photo = false;
    bool video = false;
    for (const auto &item : result.items) {
        photo = photo || item.kind == nxgallery::MediaKind::Photo;
        video = video || item.kind == nxgallery::MediaKind::Video;
    }
    assert(photo && video);
    std::remove((nested + "/capture.JPG").c_str());
    std::remove((nested + "/clip.mp4").c_str());
    std::remove((nested + "/ignore.txt").c_str());
    rmdir(nested.c_str());
    rmdir((std::string(root) + "/2026/07").c_str());
    rmdir((std::string(root) + "/2026").c_str());
    rmdir(root);
}

void album_limit_keeps_newest() {
    char pattern[] = "/tmp/nxgallery-limit-test.XXXXXX";
    char *root = mkdtemp(pattern);
    assert(root != nullptr);
    const std::string oldest = std::string(root) + "/a.jpg";
    const std::string newest = std::string(root) + "/b.jpg";
    const std::string middle = std::string(root) + "/c.jpg";
    { std::ofstream(oldest) << "oldest"; }
    { std::ofstream(newest) << "newest"; }
    { std::ofstream(middle) << "middle"; }
    utimbuf timestamp{};
    timestamp.actime = 10;
    timestamp.modtime = 10;
    assert(utime(oldest.c_str(), &timestamp) == 0);
    timestamp.actime = 30;
    timestamp.modtime = 30;
    assert(utime(newest.c_str(), &timestamp) == 0);
    timestamp.actime = 20;
    timestamp.modtime = 20;
    assert(utime(middle.c_str(), &timestamp) == 0);

    const auto result = nxgallery::scan_album(root, 2);
    assert(result);
    assert(result.truncated);
    assert(result.items.size() == 2);
    assert(result.items[0].filename == "b.jpg");
    assert(result.items[1].filename == "c.jpg");

    std::remove(oldest.c_str());
    std::remove(newest.c_str());
    std::remove(middle.c_str());
    rmdir(root);
}

void serialize_contract() {
    nxgallery::TelegramConfig config;
    config.bot_token = "123456:abc_DEF-123";
    config.discover_chats = true;
    config.chats = {{-1001234567890, "Family room", "configured"},
                    {42, "Me", "private"}};
    const std::string serialized = nxgallery::serialize_telegram_config(config);
    const auto parsed = nxgallery::parse_telegram_config(serialized);
    assert(parsed);
    assert(parsed.config->bot_token == config.bot_token);
    assert(parsed.config->discover_chats);
    // Discovered chats belong to the chat cache, not the config file.
    assert(parsed.config->chats.size() == 1);
    assert(parsed.config->chats.front().id == -1001234567890);
    assert(parsed.config->chats.front().title == "Family room");
}

void shared_token_contract() {
    char pattern[] = "/tmp/nxgallery-token-test.XXXXXX";
    const int descriptor = mkstemp(pattern);
    assert(descriptor >= 0);
    close(descriptor);
    {
        std::ofstream output(pattern);
        output << "# NX Torrent configuration\n"
               << "bot_token=123456:shared_DEF-123\n"
               << "allowed_chat_id=-1001234567890\n";
    }
    const auto token = nxgallery::load_telegram_bot_token(pattern);
    assert(token);
    assert(*token == "123456:shared_DEF-123");
    std::remove(pattern);
}

void http_request_contract() {
    nxgallery::HttpRequest request;
    bool malformed = true;
    assert(!nxgallery::parse_http_request("GET /s/ab HTTP/1.1\r\n", request, malformed));
    assert(!malformed);

    assert(nxgallery::parse_http_request(
        "GET /s/abcd1234 HTTP/1.1\r\nHost: 10.0.0.5:8135\r\n\r\n", request, malformed));
    assert(request.method == "GET");
    assert(request.target == "/s/abcd1234");
    assert(request.body.empty());

    const std::string post =
        "POST /s/abcd1234 HTTP/1.1\r\n"
        "Content-Type: application/x-www-form-urlencoded\r\n"
        "content-length: 23\r\n\r\n"
        "token=123456%3Aabc-DEF_";
    assert(!nxgallery::parse_http_request(post.substr(0, post.size() - 4),
                                          request, malformed));
    assert(!malformed);
    assert(nxgallery::parse_http_request(post, request, malformed));
    assert(request.method == "POST");
    assert(request.body == "token=123456%3Aabc-DEF_");

    assert(!nxgallery::parse_http_request("NOT-HTTP\r\n\r\n", request, malformed));
    assert(malformed);
    assert(!nxgallery::parse_http_request(
        "POST / HTTP/1.1\r\nContent-Length: 99999999\r\n\r\n", request, malformed));
    assert(malformed);
}

void form_decode_contract() {
    assert(nxgallery::url_decode_form_value("a+b%3Ac%2fd") == "a b:c/d");
    assert(nxgallery::url_decode_form_value("%zz") == "%zz");
    assert(nxgallery::form_field("token=123456%3AabcDEF&other=1", "token") ==
           "123456:abcDEF");
    assert(nxgallery::form_field("other=1&token=+x+", "token") == " x ");
    assert(nxgallery::form_field("other=1", "token").empty());
    assert(nxgallery::form_field("token", "token").empty());
}

// A sender whose result the test decides while the queue is blocked on it.
struct ManualSender {
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<std::size_t> started;
    std::optional<nxgallery::BotResult> result;

    nxgallery::UploadQueue::Sender sender() {
        return [this](const nxgallery::ShareRequest &request,
                      nxgallery::TelegramBot::TransferProgress progress) {
            std::unique_lock<std::mutex> lock(mutex);
            started.push_back(request.media.size());
            changed.notify_all();
            while (!result) {
                if (!progress(1, 4)) return nxgallery::BotResult{false, "Transfer cancelled"};
                changed.wait_for(lock, std::chrono::milliseconds(1));
            }
            const nxgallery::BotResult finished = *result;
            result.reset();
            return finished;
        };
    }
    void finish(nxgallery::BotResult value) {
        std::lock_guard<std::mutex> lock(mutex);
        result = std::move(value);
        changed.notify_all();
    }
};

void wait_until(const std::function<bool()> &ready) {
    for (int attempt = 0; attempt < 5000; ++attempt) {
        if (ready()) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    assert(!"upload queue did not reach the expected state");
}

void upload_queue_flow() {
    using nxgallery::UploadState;
    ManualSender manual;
    nxgallery::UploadQueue queue;
    const auto states = [&queue] {
        std::vector<UploadState> values;
        for (const auto &upload : queue.snapshot()) values.push_back(upload.state);
        return values;
    };
    const auto becomes = [&](std::vector<UploadState> expected) {
        wait_until([&] { return states() == expected; });
    };

    queue.enqueue({batching_media(25), {1, "Family", "group"}, false}, manual.sender());
    queue.enqueue({batching_media(2), {2, "Friends", "group"}, false}, manual.sender());
    queue.enqueue({batching_media(3), {3, "Work", "group"}, false}, manual.sender());
    becomes({UploadState::Sending, UploadState::Waiting, UploadState::Waiting});
    wait_until([&] { return queue.snapshot()[0].percent() == 25; });
    const auto queued = queue.snapshot();
    assert(queued[1].destination == "Friends" && queued[1].captures == 2);

    // A failure keeps only what was not delivered and lets the next one start.
    nxgallery::BotResult partial{false, "Offline"};
    partial.delivered = 10;
    manual.finish(partial);
    becomes({UploadState::Failed, UploadState::Sending, UploadState::Waiting});
    assert(queue.snapshot()[0].message == "Offline");
    assert(queue.snapshot()[0].captures == 15);
    assert(queue.take_notice() == std::string());

    // Removing a waiting request drops it; removing the active one cancels it.
    queue.remove(queued[2].id);
    becomes({UploadState::Failed, UploadState::Sending});
    queue.remove(queued[1].id);
    becomes({UploadState::Failed});
    assert(queue.take_notice() == std::string("Transfer cancelled"));
    assert(!queue.take_notice());

    // A retry sends through the sender it is given, not the one that failed.
    bool replaced = false;
    queue.retry(queued[0].id, [&replaced, send = manual.sender()](
            const nxgallery::ShareRequest &request,
            nxgallery::TelegramBot::TransferProgress progress) {
        replaced = true;
        return send(request, std::move(progress));
    });
    becomes({UploadState::Sending});
    manual.finish({true, "Sent"});
    becomes({});
    assert(queue.take_notice() == std::string("Sent to Family"));
    assert(replaced);
    assert((manual.started == std::vector<std::size_t>{25, 2, 15}));

    // Destroying a busy queue must abort the transfer instead of waiting for it.
    queue.enqueue({batching_media(1), {1, "Family", "group"}, false}, manual.sender());
    becomes({UploadState::Sending});
}

std::string mp4_box(const std::string &type, const std::string &body) {
    const std::uint32_t size = static_cast<std::uint32_t>(body.size() + 8);
    std::string box;
    for (int shift = 24; shift >= 0; shift -= 8) {
        box.push_back(static_cast<char>((size >> shift) & 0xFFU));
    }
    return box + type + body;
}

std::uint64_t duration_of(const std::string &file) {
    return nxgallery::mp4_duration_ms(
        [&file](std::uint64_t offset, unsigned char *buffer, std::size_t size) {
            if (offset > file.size() || size > file.size() - offset) return false;
            for (std::size_t index = 0; index < size; ++index) {
                buffer[index] = static_cast<unsigned char>(file[offset + index]);
            }
            return true;
        }, file.size());
}

void mp4_duration_contract() {
    using std::string;
    // timescale 1000, duration 29970
    const string scale("\x00\x00\x03\xe8", 4);
    const string ticks("\x00\x00\x75\x12", 4);
    const string version0 = mp4_box("mvhd", string(12, '\0') + scale + ticks);
    const string version1 = mp4_box("mvhd", string(1, '\1') + string(19, '\0') +
                                    scale + string(4, '\0') + ticks);
    const string unknown = mp4_box("mvhd", string(12, '\0') + scale + string(4, '\xff'));
    const string start = mp4_box("ftyp", "isom");
    const string data = mp4_box("mdat", string(5000, 'x'));
    assert(duration_of(start + data + mp4_box("moov", version0)) == 29970);
    assert(duration_of(start + mp4_box("moov", mp4_box("free", "") + version1) + data) == 29970);
    assert(duration_of(start + mp4_box("moov", unknown) + data) == 0);
    assert(duration_of(start + data) == 0);
    assert(duration_of((start + data + mp4_box("moov", version0)).substr(0, 5040)) == 0);
    assert(duration_of("") == 0);
}

void release_version_contract() {
    assert(nxgallery::is_newer_release("0.1.0", "v0.1.1"));
    assert(nxgallery::is_newer_release("1.9.9", "2.0.0"));
    assert(!nxgallery::is_newer_release("0.1.0", "0.1.0"));
    assert(!nxgallery::is_newer_release("1.0.0", "0.99.99"));
    assert(!nxgallery::is_newer_release("1.0.0", "v1.1.0-beta.1"));
    assert(!nxgallery::is_newer_release("development", "1.0.0"));
}

bool valid_utf8(std::string_view text) {
    std::size_t i = 0;
    while (i < text.size()) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c < 0x80U) {
            ++i;
        } else if ((c & 0xE0U) == 0xC0U) {
            if (i + 1 >= text.size() || (static_cast<unsigned char>(text[i + 1]) & 0xC0U) != 0x80U) return false;
            i += 2;
        } else if ((c & 0xF0U) == 0xE0U) {
            if (i + 2 >= text.size() ||
                (static_cast<unsigned char>(text[i + 1]) & 0xC0U) != 0x80U ||
                (static_cast<unsigned char>(text[i + 2]) & 0xC0U) != 0x80U) return false;
            i += 3;
        } else if ((c & 0xF8U) == 0xF0U) {
            if (i + 3 >= text.size() ||
                (static_cast<unsigned char>(text[i + 1]) & 0xC0U) != 0x80U ||
                (static_cast<unsigned char>(text[i + 2]) & 0xC0U) != 0x80U ||
                (static_cast<unsigned char>(text[i + 3]) & 0xC0U) != 0x80U) return false;
            i += 4;
        } else {
            return false;
        }
    }
    return true;
}

void i18n_contract() {
    using nxgallery::Locale;
    using nxgallery::TextKey;

    struct ScopedLocale {
        Locale previous{nxgallery::active_locale()};
        explicit ScopedLocale(Locale next) { nxgallery::set_active_locale(next); }
        ~ScopedLocale() { nxgallery::set_active_locale(previous); }
    };

    // Horizon SetLanguage 0..17 mapping + out-of-range fallback.
    assert(nxgallery::locale_from_horizon_language(0) == Locale::Ja);
    assert(nxgallery::locale_from_horizon_language(1) == Locale::En);
    assert(nxgallery::locale_from_horizon_language(2) == Locale::Fr);
    assert(nxgallery::locale_from_horizon_language(3) == Locale::De);
    assert(nxgallery::locale_from_horizon_language(4) == Locale::It);
    assert(nxgallery::locale_from_horizon_language(5) == Locale::Es);
    assert(nxgallery::locale_from_horizon_language(6) == Locale::ZhHans);
    assert(nxgallery::locale_from_horizon_language(7) == Locale::Ko);
    assert(nxgallery::locale_from_horizon_language(8) == Locale::Nl);
    assert(nxgallery::locale_from_horizon_language(9) == Locale::PtPt);
    assert(nxgallery::locale_from_horizon_language(10) == Locale::Ru);
    assert(nxgallery::locale_from_horizon_language(11) == Locale::ZhHant);
    assert(nxgallery::locale_from_horizon_language(12) == Locale::En);
    assert(nxgallery::locale_from_horizon_language(13) == Locale::Fr);
    assert(nxgallery::locale_from_horizon_language(14) == Locale::Es);
    assert(nxgallery::locale_from_horizon_language(15) == Locale::ZhHans);
    assert(nxgallery::locale_from_horizon_language(16) == Locale::ZhHant);
    assert(nxgallery::locale_from_horizon_language(17) == Locale::PtBr);
    assert(nxgallery::locale_from_horizon_language(-1) == Locale::En);
    assert(nxgallery::locale_from_horizon_language(99) == Locale::En);

    // Every (TextKey, Locale) entry must be non-empty, valid UTF-8, and match English placeholders.
    for (std::size_t key_i = 0; key_i < nxgallery::kTextKeyCount; ++key_i) {
        const auto key = static_cast<TextKey>(key_i);
        const std::string_view en = nxgallery::tr(key, Locale::En);
        assert(!en.empty() && valid_utf8(en));
        const bool has0 = en.find("{0}") != std::string_view::npos;
        const bool has1 = en.find("{1}") != std::string_view::npos;
        for (std::size_t loc_i = 0; loc_i < nxgallery::kLocaleCount; ++loc_i) {
            const auto loc = static_cast<Locale>(loc_i);
            const std::string_view text = nxgallery::tr(key, loc);
            assert(!text.empty());
            assert(valid_utf8(text));
            assert((text.find("{0}") != std::string_view::npos) == has0);
            assert((text.find("{1}") != std::string_view::npos) == has1);
        }
    }

    // Reordered argument formatting (e.g. Japanese puts destination {1} before count {0}).
    assert(nxgallery::tr_fmt(TextKey::TelegramAlbumSentCountTo, "4", "Family", Locale::En) ==
           "Sent 4 captures to Family");
    assert(nxgallery::tr_fmt(TextKey::TelegramAlbumSentCountTo, "4", "家族", Locale::Ja) ==
           "家族に4件のキャプチャーを送信しました");
    assert(nxgallery::tr_fmt(TextKey::TelegramAlbumSentCountTo, "4", "가족", Locale::Ko) ==
           "가족(으)로 캡처 4개 전송됨");

    // Plural rules including Russian 1 / 2-4 / 5+ / 11-14.
    assert(nxgallery::format_capture_count(1, Locale::En) == "1 capture");
    assert(nxgallery::format_capture_count(2, Locale::En) == "2 captures");
    assert(nxgallery::format_capture_count(3, Locale::Ko) == "3개");
    assert(nxgallery::format_capture_count(3, Locale::Ja) == "3件");
    assert(nxgallery::format_capture_count(1, Locale::Ru) == "1 снимок");
    assert(nxgallery::format_capture_count(2, Locale::Ru) == "2 снимка");
    assert(nxgallery::format_capture_count(5, Locale::Ru) == "5 снимков");
    assert(nxgallery::format_capture_count(11, Locale::Ru) == "11 снимков");
    assert(nxgallery::format_capture_count(21, Locale::Ru) == "21 снимок");
    assert(nxgallery::format_capture_count(22, Locale::Ru) == "22 снимка");

    // Date headers across all locales and invalid-date fallback.
    for (std::size_t loc_i = 0; loc_i < nxgallery::kLocaleCount; ++loc_i) {
        const auto loc = static_cast<Locale>(loc_i);
        const std::string formatted = nxgallery::format_capture_date(2026, 12, 26, 6, loc);
        assert(!formatted.empty() && valid_utf8(formatted));
        assert(formatted.find("2026") != std::string::npos);
        assert(nxgallery::format_capture_date(2026, 0, 26, 6, loc) ==
               nxgallery::tr(TextKey::DateUnknown, loc));
    }
    assert(nxgallery::format_capture_date(2026, 12, 26, 6, Locale::En) ==
           "Saturday, December 26, 2026");
    assert(nxgallery::format_capture_date(2026, 12, 26, 6, Locale::Ko) ==
           "2026년 12월 26일 토요일");
    assert(nxgallery::format_capture_date(2026, 12, 26, 6, Locale::Ja) ==
           "2026年12月26日 (土)");
    assert(nxgallery::format_capture_date(2026, 12, 26, 6, Locale::Ru) ==
           "суббота, 26 декабря 2026 г.");

    // Visual-width clipping must not split UTF-8 sequences and must count CJK as 2 cols.
    assert(nxgallery::clip_display_width("hello", 5) == "hello");
    assert(nxgallery::clip_display_width("abcdefghij", 8) == "abcde...");
    const std::string ko_clipped = nxgallery::clip_display_width("가나다라마바사", 10);
    assert(valid_utf8(ko_clipped));
    assert(ko_clipped == "가나다...");
    assert(nxgallery::clip_display_width("가나다", 6) == "가나다");

    // Active locale flows into backend helpers.
    {
        ScopedLocale korean(Locale::Ko);
        assert(nxgallery::video_merge_selection_error({}) ==
               nxgallery::tr(TextKey::MergeNeedTwoVideos, Locale::Ko));
        const auto parsed = nxgallery::parse_telegram_config("discover_chats=maybe\n");
        assert(!parsed);
        assert(parsed.error == nxgallery::tr(TextKey::ConfigInvalidDiscover, Locale::Ko));
    }
}

}  // namespace

int main() {
    controller_flow();
    grid_multi_select_flow();
    video_merge_selection_flow();
    telegram_batching_flow();
    telegram_batching_stops_on_failure();
    telegram_batching_uses_singleton_remainder();
    telegram_batching_splits_by_request_size();
    telegram_batching_stops_on_cancellation();
    upload_queue_flow();
    mp4_duration_contract();
    grid_boundaries();
    config_contract();
    serialize_contract();
    shared_token_contract();
    http_request_contract();
    form_decode_contract();
    release_version_contract();
    i18n_contract();
    album_scan_contract();
    album_limit_keeps_newest();
    return 0;
}
