#pragma once

#include "UpdateInternal.h"

#include <cstdint>
#include <future>
#include <memory>

namespace crystune::update {
enum class Phase {
    Idle, Checking, Current, Available, Downloading, Ready, CheckFailed, DownloadFailed, Manual
};

// Owned by the UI thread. Workers never capture the controller, App or an HWND.
// Hold the cancelled job until it returns. A rapid off/on cycle must not
// start another request while the old download still owns a network handle.
class Updater {
public:
    using Check = std::optional<Release> (*)(bool previews, std::stop_token);
    using Fetch = std::string (*)(const Release&, std::stop_token);
    Updater();
    Updater(Check check, Fetch fetch) : check_(check), fetch_(fetch) {}

    bool autoCheck = true;
    bool onExit = false;
    void setAutoCheck(bool enabled, uint64_t now);
    void setOnExit(bool enabled, uint64_t now);
    bool tick(uint64_t now);
    void activate(uint64_t now);
    void cancelRestart() { restart_ = false; }

    Phase phase() const { return phase_; }
    bool busy() const { return pending_ != nullptr; }
    bool cancelling() const { return pending_ && pending_->stop.stop_requested(); }
    bool preview() const { return release_ && release_->preview; }
    std::wstring version() const;
    bool restartRequested() const { return restart_ && phase_ == Phase::Ready; }
    bool shouldInstall() const;
    void confirmWindowReady();
    InstallResult finish();

private:
    struct Result {
        Phase phase = Phase::CheckFailed;
        std::optional<Release> release;
        std::string image;
        std::optional<FileIdentity> source;
    };
    struct Pending {
        std::stop_source stop;
        std::future<Result> result;
        ~Pending() { stop.request_stop(); }
    };
    template<class Work> void begin(Work work);
    void check(bool manual, uint64_t now);
    void fetch(bool manual);
    bool consume(uint64_t now);
    void reset();
    Check check_;
    Fetch fetch_;
    uint64_t nextCheck_ = 0;
    Phase phase_ = Phase::Idle;
    bool restart_ = false;
    bool manual_ = false;
    std::optional<Release> release_;
    std::optional<Release> ready_;
    std::string image_;
    std::optional<FileIdentity> source_;
    std::unique_ptr<Pending> pending_;
};
} // namespace crystune::update
