#include "maa_controller_port.h"

#include <MaaFramework/Utility/MaaBuffer.h>

#include <opencv2/imgcodecs.hpp>

namespace sgdbz2048 {

MaaControllerPort::MaaControllerPort(MaaController* controller)
    : controller_(controller)
{
}

bool MaaControllerPort::capture(cv::Mat& image, std::string& error)
{
    if (controller_ == nullptr) {
        error = "Maa controller is null";
        return false;
    }

    const MaaCtrlId control_id = MaaControllerPostScreencap(controller_);
    if (control_id == MaaInvalidId || MaaControllerWait(controller_, control_id) != MaaStatus_Succeeded) {
        error = "Maa screenshot request failed";
        return false;
    }

    MaaImageBuffer* buffer = MaaImageBufferCreate();
    if (buffer == nullptr || !MaaControllerCachedImage(controller_, buffer)) {
        MaaImageBufferDestroy(buffer);
        error = "Maa screenshot cache is unavailable";
        return false;
    }

    const auto width = MaaImageBufferWidth(buffer);
    const auto height = MaaImageBufferHeight(buffer);
    const auto type = MaaImageBufferType(buffer);
    const auto raw_data = MaaImageBufferGetRawData(buffer);
    if (raw_data != nullptr && width > 0 && height > 0) {
        image = cv::Mat(height, width, type, raw_data).clone();
    } else {
        const auto encoded = MaaImageBufferGetEncoded(buffer);
        const auto encoded_size = MaaImageBufferGetEncodedSize(buffer);
        if (encoded == nullptr || encoded_size == 0) {
            MaaImageBufferDestroy(buffer);
            error = "Maa screenshot has no raw or encoded pixels";
            return false;
        }
        image = cv::imdecode(cv::Mat(1, static_cast<int>(encoded_size), CV_8UC1, encoded), cv::IMREAD_COLOR);
    }
    MaaImageBufferDestroy(buffer);

    if (image.empty()) {
        error = "Maa screenshot could not be decoded";
        return false;
    }
    return true;
}

bool MaaControllerPort::swipe(
    const IntPoint& start,
    const IntPoint& end,
    int duration_ms,
    std::string& error)
{
    if (controller_ == nullptr) {
        error = "Maa controller is null";
        return false;
    }

    const MaaCtrlId control_id = MaaControllerPostSwipe(
        controller_, start.x, start.y, end.x, end.y, duration_ms);
    if (control_id == MaaInvalidId || MaaControllerWait(controller_, control_id) != MaaStatus_Succeeded) {
        error = "Maa swipe request failed";
        return false;
    }
    return true;
}

} // namespace sgdbz2048
