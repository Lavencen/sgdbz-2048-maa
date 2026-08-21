#include "controller_port.h"

#include <algorithm>

namespace sgdbz2048 {

ReplayControllerPort::ReplayControllerPort(std::vector<cv::Mat> frames)
    : frames_(std::move(frames))
{
}

bool ReplayControllerPort::capture(cv::Mat& image, std::string& error)
{
    if (frames_.empty()) {
        error = "replay has no screenshot frames";
        return false;
    }
    const auto& frame = frames_[std::min(next_frame_, frames_.size() - 1)];
    if (frame.empty()) {
        error = "replay screenshot frame is empty";
        return false;
    }
    image = frame.clone();
    ++next_frame_;
    return true;
}

bool ReplayControllerPort::swipe(
    const IntPoint& start,
    const IntPoint& end,
    int duration_ms,
    std::string& error)
{
    if (start == end || duration_ms <= 0) {
        error = "replay received an invalid swipe";
        return false;
    }
    swipes_.push_back(ReplaySwipe { start, end, duration_ms });
    return true;
}

const std::vector<ReplaySwipe>& ReplayControllerPort::swipes() const
{
    return swipes_;
}

} // namespace sgdbz2048
