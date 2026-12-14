#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <random>
#include <vector>

class PlaybackOrder final {
public:
    explicit PlaybackOrder(uint32_t seed = std::random_device{}()) : random_(seed) {}

    void reset(size_t count) {
        count_ = count;
        current_ = 0;
        position_ = 0;
        if (shuffle_) rebuildFromCurrent();
        else order_.clear();
    }

    bool empty() const noexcept { return count_ == 0; }
    size_t count() const noexcept { return count_; }
    size_t current() const noexcept { return current_; }
    bool shuffled() const noexcept { return shuffle_; }

    void setShuffled(bool enabled) {
        if (shuffle_ == enabled) return;
        shuffle_ = enabled;
        position_ = 0;
        if (shuffle_) rebuildFromCurrent();
        else order_.clear();
    }

    bool select(size_t index) {
        if (index >= count_) return false;
        current_ = index;
        if (shuffle_) {
            const auto found = std::find(order_.begin(), order_.end(), index);
            if (found == order_.end()) rebuildFromCurrent();
            else position_ = static_cast<size_t>(found - order_.begin());
        }
        return true;
    }

    bool move(int delta, bool wrap) {
        if (count_ == 0 || delta == 0) return count_ != 0;
        const size_t source = shuffle_ ? position_ : current_;
        const auto count = static_cast<int64_t>(count_);
        int64_t destination = static_cast<int64_t>(source) + delta;
        if (wrap) destination = (destination % count + count) % count;
        else if (destination < 0 || destination >= count) return false;

        if (shuffle_) {
            position_ = static_cast<size_t>(destination);
            current_ = order_[position_];
        } else {
            current_ = static_cast<size_t>(destination);
        }
        return true;
    }

    bool advance(bool wrap) {
        if (count_ == 0) return false;
        const size_t source = shuffle_ ? position_ : current_;
        if (source + 1 < count_) return move(1, false);
        if (!wrap) return false;
        if (!shuffle_) {
            current_ = 0;
            return true;
        }

        const size_t previous = current_;
        order_.resize(count_);
        std::iota(order_.begin(), order_.end(), size_t{0});
        std::shuffle(order_.begin(), order_.end(), random_);
        if (count_ > 1 && order_.front() == previous) {
            const auto replacement = std::find_if(order_.begin() + 1, order_.end(),
                [previous](size_t index) { return index != previous; });
            std::iter_swap(order_.begin(), replacement);
        }
        position_ = 0;
        current_ = order_.front();
        return true;
    }

    // Predict the next index without mutating shuffle order. Returns false when the next
    // track would require reshuffling (unknown) or when it would be the same item.
    bool peekNext(size_t& outIndex, bool wrap) const {
        if (count_ == 0) return false;
        if (shuffle_) {
            if (position_ + 1 >= count_) return false;
            outIndex = order_[position_ + 1];
        } else if (current_ + 1 < count_) {
            outIndex = current_ + 1;
        } else if (wrap) {
            outIndex = 0;
        } else {
            return false;
        }
        return outIndex != current_;
    }

private:
    void rebuildFromCurrent() {
        order_.clear();
        if (count_ == 0) return;
        order_.reserve(count_);
        order_.push_back(current_);
        for (size_t index = 0; index < count_; ++index) {
            if (index != current_) order_.push_back(index);
        }
        std::shuffle(order_.begin() + 1, order_.end(), random_);
        position_ = 0;
    }

    size_t count_ = 0;
    size_t current_ = 0;
    size_t position_ = 0;
    bool shuffle_ = false;
    std::vector<size_t> order_;
    std::mt19937 random_;
};
