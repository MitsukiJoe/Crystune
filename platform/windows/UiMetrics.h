#pragma once

#include <cstdint>

namespace crystune::ui {
constexpr std::uint32_t kBaseDpi = 96;

constexpr int scaleLogicalPixel(int logicalPixel, std::uint32_t dpi) {
    return static_cast<int>((static_cast<std::int64_t>(logicalPixel) * dpi +
                             kBaseDpi / 2) /
                            kBaseDpi);
}

constexpr float scaleForDpi(std::uint32_t dpi) {
    return static_cast<float>(dpi) / static_cast<float>(kBaseDpi);
}
}
