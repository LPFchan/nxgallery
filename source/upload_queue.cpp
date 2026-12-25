#include <nxgallery/upload_queue.hpp>
#include <nxgallery/i18n.hpp>

#include <algorithm>
#include <exception>
#include <utility>

namespace nxgallery {

UploadQueue::~UploadQueue() { stop(); }

void UploadQueue::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    if (worker_.joinable()) worker_.join();
}

void UploadQueue::enqueue(ShareRequest request, Sender sender) {
    std::lock_guard<std::mutex> lock(mutex_);
    Job job;
    job.id = next_id_++;
    job.request = std::move(request);
    job.sender = std::move(sender);
    jobs_.push_back(std::move(job));
    wake_worker();
}

void UploadQueue::retry(std::uint64_t id, Sender sender) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (Job &job : jobs_) {
        if (job.id != id || job.state != UploadState::Failed) continue;
        job.sender = std::move(sender);
        job.state = UploadState::Waiting;
        job.message.clear();
        wake_worker();
        return;
    }
}

void UploadQueue::remove(std::uint64_t id) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto job = std::find_if(jobs_.begin(), jobs_.end(),
                                  [id](const Job &entry) { return entry.id == id; });
    if (job == jobs_.end()) return;
    if (job->state == UploadState::Sending) job->state = UploadState::Cancelling;
    else if (job->state != UploadState::Cancelling) jobs_.erase(job);
}

std::vector<UploadStatus> UploadQueue::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<UploadStatus> statuses;
    statuses.reserve(jobs_.size());
    for (const Job &job : jobs_) {
        UploadStatus status;
        status.id = job.id;
        status.destination = job.request.chat.title;
        status.captures = job.request.media.size();
        status.state = job.state;
        // A merged request reports the merge as the first half of its progress.
        status.merging = job.request.merge_videos &&
            (job.total == 0 || job.current < job.total / 2);
        status.current = job.current;
        status.total = job.total;
        status.message = job.message;
        statuses.push_back(std::move(status));
    }
    return statuses;
}

std::optional<std::string> UploadQueue::take_notice() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::optional<std::string> notice;
    notice.swap(notice_);
    return notice;
}

void UploadQueue::wake_worker() {
    if (!worker_.joinable()) {
        try {
            worker_ = std::thread([this] { run(); });
        } catch (const std::exception &) {
            for (Job &job : jobs_) {
                if (job.state != UploadState::Waiting) continue;
                job.state = UploadState::Failed;
                job.message = std::string(tr(TextKey::UploadStartFailed));
            }
            return;
        }
    }
    wake_.notify_all();
}

void UploadQueue::run() {
    std::unique_lock<std::mutex> lock(mutex_);
    while (true) {
        auto job = jobs_.end();
        wake_.wait(lock, [this, &job] {
            job = std::find_if(jobs_.begin(), jobs_.end(), [](const Job &entry) {
                return entry.state == UploadState::Waiting;
            });
            return stopping_ || job != jobs_.end();
        });
        if (stopping_) return;

        job->state = UploadState::Sending;
        job->current = 0;
        job->total = 0;
        // Only this thread edits a sending job's request or erases it, so the
        // request is safe to read while the lock is released.
        lock.unlock();
        BotResult result;
        try {
            result = job->sender(job->request,
                                 [this, job](std::uint64_t current, std::uint64_t total) {
                std::lock_guard<std::mutex> progress_lock(mutex_);
                job->current = current;
                if (total > 0) job->total = total;
                return !stopping_ && job->state != UploadState::Cancelling;
            });
        } catch (...) {
            result = {false, std::string(tr(TextKey::UploadFailed))};
        }
        lock.lock();

        if (result.success) {
            notice_ = tr_fmt(TextKey::UploadSentTo, job->request.chat.title);
            jobs_.erase(job);
        } else if (job->state == UploadState::Cancelling) {
            notice_ = std::move(result.message);
            jobs_.erase(job);
        } else {
            auto &media = job->request.media;
            media.erase(media.begin(), media.begin() + static_cast<std::ptrdiff_t>(
                std::min(result.delivered, media.size())));
            job->state = UploadState::Failed;
            job->message = std::move(result.message);
            notice_ = std::string{};
        }
    }
}

}  // namespace nxgallery
