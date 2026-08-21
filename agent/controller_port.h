#pragma once

#include "runtime_configuration.h"

#include <opencv2/core/mat.hpp>

#include <string>
#include <vector>

namespace sgdbz2048 {

class ControllerPort {
public:
    virtual ~ControllerPort() = default;

    [[nodiscard]] virtual bool capture(cv::Mat& image, std::string& error) = 0;
    [[nodiscard]] virtual bool swipe(
        const IntPoint& start,
        const IntPoint& end,
        int duration_ms,
        std::string& error) = 0;
};

struct ReplaySwipe {
    IntPoint start;
    IntPoint end;
    int duration_ms = 0;
};

class ReplayControllerPort final : public ControllerPort {
public:
    explicit ReplayControllerPort(std::vector<cv::Mat> frames);

    [[nodiscard]] bool capture(cv::Mat& image, std::string& error) override;
    [[nodiscard]] bool swipe(
        const IntPoint& start,
        const IntPoint& end,
        int duration_ms,
        std::string& error) override;

    [[nodiscard]] const std::vector<ReplaySwipe>& swipes() const;

private:
    std::vector<cv::Mat> frames_;
    std::size_t next_frame_ = 0;
    std::vector<ReplaySwipe> swipes_;
};

} // namespace sgdbz2048
