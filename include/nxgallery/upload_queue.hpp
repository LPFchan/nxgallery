#pragma once

#include <nxgallery/gallery_controller.hpp>
#include <nxgallery/telegram_bot.hpp>

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace nxgallery {

enum class UploadState { Waiting, Sending, Cancelling, Failed };

struct UploadStatus {
    std::uint64_t id{};
    std::string destination;
    std::size_t captures{};
    UploadState state{UploadState::Waiting};
    bool merging{};
    std::uint64_t current{};
    std::uint64_t total{};
    std::string message;

    unsigned int percent() const noexcept {
        if (total == 0) return 0;
        return current >= total ? 100U :
            static_cast<unsigned int>(current * 100U / total);
    }
};

// Sends share requests one at a time on a background thread. Delivered requests
// leave the queue; failed ones stay until they are retried or removed.
class UploadQueue {
public:
    using Sender = std::function<BotResult(const ShareRequest &,
                                           TelegramBot::TransferProgress)>;

    UploadQueue() = default;
    ~UploadQueue();
    UploadQueue(const UploadQueue &) = delete;
    UploadQueue &operator=(const UploadQueue &) = delete;

    // Aborts the active upload and ends the worker.
    void stop();
    void enqueue(ShareRequest request, Sender sender);
    void retry(std::uint64_t id, Sender sender);
    // Cancels the request if it is already sending.
    void remove(std::uint64_t id);
    std::vector<UploadStatus> snapshot() const;
    // Outcome of the latest delivered or cancelled request, reported once. A failure
    // reports an empty notice so an earlier outcome does not cover it.
    std::optional<std::string> take_notice();

private:
    struct Job {
        std::uint64_t id{};
        ShareRequest request;
        Sender sender;
        UploadState state{UploadState::Waiting};
        std::uint64_t current{};
        std::uint64_t total{};
        std::string message;
    };

    void wake_worker();
    void run();

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::list<Job> jobs_;
    std::optional<std::string> notice_;
    std::uint64_t next_id_{1};
    bool stopping_{};
    std::thread worker_;
};

}  // namespace nxgallery
