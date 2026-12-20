#include "Updater.h"
#include "CrystuneVersion.h"

#include <windows.h>
#include <winrt/base.h>

#include <chrono>
#include <stdexcept>
#include <thread>

namespace crystune::update {
namespace {
using namespace std::chrono_literals;

std::optional<Release> checkGitHub(bool previews, std::stop_token stop) {
    struct Apartment {
        Apartment() { winrt::init_apartment(); }
        ~Apartment() { winrt::uninit_apartment(); }
    } apartment;
    return checkOnline(CRYSTUNE_VERSION_TEXT, previews, stop);
}

std::string fetchGitHub(const Release& release, std::stop_token stop) {
    const auto path = applicationPath();
    if (!canReplace(path)) return {};
    auto image = download(release, stop);
    if (image.empty()) throw std::runtime_error("Invalid release asset");
    return image;
}
} // namespace

Updater::Updater() : Updater(checkGitHub, fetchGitHub) {}

template<class Work>
void Updater::begin(Work work) {
    auto next = std::make_unique<Pending>();
    std::packaged_task<Result(std::stop_token)> task(std::move(work));
    next->result = task.get_future();
    std::thread(std::move(task), next->stop.get_token()).detach();
    pending_ = std::move(next);
}

void Updater::confirmWindowReady() {
    try {
        std::thread([] {
            try { confirmStartup(applicationPath()); } catch (...) {}
        }).detach();
    } catch (...) {}
}

void Updater::reset() {
    if (pending_) pending_->stop.request_stop();
    phase_ = Phase::Idle;
    manual_ = restart_ = false;
    release_.reset();
    ready_.reset();
    image_ = {};
}

void Updater::setAutoCheck(bool enabled, uint64_t now) {
    autoCheck = enabled;
    if (!enabled) {
        onExit = false;
        if (!manual_) reset();
    } else if (!busy() && !restart_) {
        check(false, now);
    }
}

void Updater::setOnExit(bool enabled, uint64_t now) {
    onExit = enabled;
    if (!enabled) {
        if (!manual_) {
            ready_.reset();
            image_ = {};
            if (phase_ == Phase::Downloading || phase_ == Phase::Ready) {
                if (pending_) pending_->stop.request_stop();
                phase_ = Phase::Available;
            }
        }
        return;
    }
    autoCheck = true;
    if (restart_ || busy()) return;
    if (release_ && !preview() && phase_ != Phase::Ready) fetch(false);
    else if (!release_ || preview()) check(false, now);
}

void Updater::check(bool manual, uint64_t now) {
    release_.reset();
    nextCheck_ = now + 24ull * 60 * 60 * 1000;
    phase_ = Phase::Checking;
    manual_ = manual;
    try {
        begin([check = check_, manual](std::stop_token stop) {
            auto release = check(manual, stop);
            return Result{release ? Phase::Available : Phase::Current, std::move(release)};
        });
    } catch (...) {
        release_ = ready_;
        phase_ = ready_ ? Phase::Ready : Phase::CheckFailed;
    }
}

void Updater::fetch(bool manual) {
    manual_ = restart_ = manual;
    phase_ = Phase::Downloading;
    try {
        begin([fetch = fetch_, release = *release_](std::stop_token stop) {
            const auto source = identify(applicationPath());
            auto image = fetch(release, stop);
            return Result{image.empty() ? Phase::Manual : Phase::Ready, {}, std::move(image), source};
        });
    } catch (...) {
        phase_ = Phase::DownloadFailed;
        restart_ = false;
    }
}

bool Updater::consume(uint64_t now) {
    if (!pending_ || pending_->result.wait_for(0ms) != std::future_status::ready) return false;
    auto completed = std::move(pending_);
    if (completed->stop.stop_requested()) {
        // Even if cancellation raced the final read, discard the entire result.
        // Honour only the most recent settings after the worker has stopped.
        if (autoCheck && phase_ == Phase::Idle) check(false, now);
        else if (onExit && release_ && !preview()) fetch(false);
        return true;
    }
    try {
        auto result = completed->result.get();
        phase_ = result.phase;
        if (phase_ == Phase::Current) {
            // The release has disappeared from a successful GitHub response.
            ready_.reset();
            image_ = {};
        } else if (phase_ == Phase::Available) {
            release_ = std::move(result.release);
            if (ready_ && release_->version == ready_->version &&
                release_->digest == ready_->digest && release_->preview == ready_->preview) {
                phase_ = Phase::Ready;
            } else {
                ready_.reset();
                image_ = {};
            }
        } else if (phase_ == Phase::Ready) {
            ready_ = release_;
            image_ = std::move(result.image);
            source_ = result.source;
        }
        if (phase_ == Phase::Available && onExit && !preview()) fetch(false);
    } catch (...) {
        if (ready_) {
            release_ = ready_;
            phase_ = Phase::Ready;
        } else {
            phase_ = release_ ? Phase::DownloadFailed : Phase::CheckFailed;
        }
    }
    if (phase_ != Phase::Ready && phase_ != Phase::Downloading) restart_ = false;
    return true;
}

bool Updater::tick(uint64_t now) {
    if (pending_) return consume(now);
    if (!autoCheck || now < nextCheck_ || restart_) return false;
    check(false, now);
    return true;
}

void Updater::activate(uint64_t now) {
    if (busy()) return;
    if (phase_ == Phase::Ready) restart_ = true;
    else if (phase_ == Phase::Available || phase_ == Phase::DownloadFailed) fetch(true);
    else if (phase_ != Phase::Manual) check(true, now);
}

std::wstring Updater::version() const {
    return release_ ? std::wstring(release_->version.begin(), release_->version.end()) : L"";
}

bool Updater::shouldInstall() const {
    return ready_ && (restartRequested() || (onExit && !ready_->preview));
}

InstallResult Updater::finish() {
    // Called only after a confirmed exit, never on minimize/tray or system shutdown.
    // Give an ongoing check or download a bounded grace period. A slow
    // network must not leave a hidden player behind indefinitely.
    if (onExit && !restart_ && !preview()) {
        const auto deadline = std::chrono::steady_clock::now() + 8s;
        while (pending_ && pending_->result.wait_until(deadline) == std::future_status::ready) {
            consume(GetTickCount64());
        }
    }
    if (pending_) pending_->stop.request_stop();
    if (!shouldInstall()) return {InstallStatus::Skipped};
    try {
        const auto app = applicationPath();
        if (!source_ || !newer(ready_->version, CRYSTUNE_VERSION_TEXT)) return {};
        auto result = install(app, image_, ready_->version, restart_, source_);
        if (!result && restart_ && result.status != InstallStatus::RecoveryNeeded)
            relaunchOriginal(app, *source_);
        return result;
    } catch (...) {}
    return {};
}
} // namespace crystune::update
