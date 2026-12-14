#include "UiMetrics.h"

#include "TestChecks.h"

int main() {
    using crystune::ui::scaleForDpi;
    using crystune::ui::scaleLogicalPixel;

    CHECK(scaleLogicalPixel(520, 96) == 520);
    CHECK(scaleLogicalPixel(360, 96) == 360);
    CHECK(scaleLogicalPixel(520, 120) == 650);
    CHECK(scaleLogicalPixel(360, 120) == 450);
    CHECK(scaleLogicalPixel(520, 144) == 780);
    CHECK(scaleLogicalPixel(360, 144) == 540);
    CHECK(scaleLogicalPixel(440, 192) == 880);
    CHECK(scaleLogicalPixel(386, 192) == 772);
    CHECK(scaleForDpi(144) == 1.5f);
    return 0;
}
