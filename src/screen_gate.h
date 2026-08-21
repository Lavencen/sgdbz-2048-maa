#pragma once

#include "runtime_configuration.h"
#include "template_catalog.h"

#include <opencv2/core/mat.hpp>

#include <string>

namespace sgdbz2048 {

struct ScreenGateResult {
    bool matched = false;
    float score = 0;
    std::string error;
};

class ScreenGate final {
public:
    ScreenGate(const RuntimeConfiguration& configuration, const TemplateCatalog& catalog);

    [[nodiscard]] ScreenGateResult match(const cv::Mat& image) const;

private:
    const RuntimeConfiguration& configuration_;
    const TemplateCatalog& catalog_;
};

} // namespace sgdbz2048
