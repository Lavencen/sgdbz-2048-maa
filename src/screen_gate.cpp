#include "screen_gate.h"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>

namespace sgdbz2048 {
namespace {

bool contains(const cv::Mat& image, const IntRect& roi)
{
    return roi.x >= 0 && roi.y >= 0 && roi.width > 0 && roi.height > 0 && roi.x + roi.width <= image.cols
        && roi.y + roi.height <= image.rows;
}

} // namespace

ScreenGate::ScreenGate(const RuntimeConfiguration& configuration, const TemplateCatalog& catalog)
    : configuration_(configuration)
    , catalog_(catalog)
{
}

ScreenGateResult ScreenGate::match(const cv::Mat& image) const
{
    ScreenGateResult result;
    if (image.empty()) {
        result.error = "screenshot is empty";
        return result;
    }
    if (catalog_.title_template().empty()) {
        result.error = "title template is empty";
        return result;
    }

    const double expected_ratio = static_cast<double>(configuration_.base_width) / configuration_.base_height;
    const double actual_ratio = static_cast<double>(image.cols) / image.rows;
    if (std::abs(actual_ratio - expected_ratio) / expected_ratio > configuration_.aspect_ratio_tolerance) {
        result.error = "screenshot aspect ratio is outside configured tolerance";
        return result;
    }

    const double scale_x = static_cast<double>(image.cols) / configuration_.base_width;
    const double scale_y = static_cast<double>(image.rows) / configuration_.base_height;
    const IntRect roi {
        static_cast<int>(std::lround(configuration_.title_roi.x * scale_x)),
        static_cast<int>(std::lround(configuration_.title_roi.y * scale_y)),
        std::max(1, static_cast<int>(std::lround(configuration_.title_roi.width * scale_x))),
        std::max(1, static_cast<int>(std::lround(configuration_.title_roi.height * scale_y))),
    };
    if (!contains(image, roi)) {
        result.error = "title template ROI falls outside screenshot";
        return result;
    }

    cv::Mat resized_template;
    cv::resize(catalog_.title_template(), resized_template, cv::Size(roi.width, roi.height), 0, 0, cv::INTER_AREA);
    const cv::Mat search = image(cv::Rect(roi.x, roi.y, roi.width, roi.height));
    cv::Mat match_result;
    cv::matchTemplate(search, resized_template, match_result, cv::TM_CCOEFF_NORMED);
    double minimum = 0;
    double maximum = 0;
    cv::minMaxLoc(match_result, &minimum, &maximum);
    result.score = static_cast<float>(maximum);
    result.matched = result.score >= configuration_.title_min_score;
    if (!result.matched) {
        result.error = "2048 title template did not meet the gate threshold";
    }
    return result;
}

} // namespace sgdbz2048
