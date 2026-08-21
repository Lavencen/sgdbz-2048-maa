#pragma once

#include "controller_port.h"

#include <MaaFramework/MaaAPI.h>

namespace sgdbz2048 {

class MaaControllerPort final : public ControllerPort {
public:
    explicit MaaControllerPort(MaaController* controller);

    [[nodiscard]] bool capture(cv::Mat& image, std::string& error) override;
    [[nodiscard]] bool swipe(
        const IntPoint& start,
        const IntPoint& end,
        int duration_ms,
        std::string& error) override;

private:
    MaaController* controller_ = nullptr;
};

} // namespace sgdbz2048
