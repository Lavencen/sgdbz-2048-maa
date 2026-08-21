#include "runtime_configuration.h"

#include <opencv2/core.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace sgdbz2048 {
namespace {

bool fail(std::string* error, const std::string& message)
{
    if (error) {
        *error = message;
    }
    return false;
}

bool read_int(const cv::FileNode& node, const char* name, int& output, std::string* error)
{
    const auto value = node[name];
    if (value.empty() || (!value.isInt() && !value.isReal())) {
        return fail(error, std::string("missing or invalid integer field: ") + name);
    }
    const double real = value.real();
    if (!std::isfinite(real) || std::floor(real) != real
        || real < static_cast<double>(std::numeric_limits<int>::min())
        || real > static_cast<double>(std::numeric_limits<int>::max())) {
        return fail(error, std::string("integer field is outside the exact int range: ") + name);
    }
    output = static_cast<int>(real);
    return true;
}

bool read_double(const cv::FileNode& node, const char* name, double& output, std::string* error)
{
    const auto value = node[name];
    if (value.empty() || (!value.isInt() && !value.isReal())) {
        return fail(error, std::string("missing or invalid number field: ") + name);
    }
    output = static_cast<double>(value.real());
    return true;
}

bool read_bool(const cv::FileNode& node, const char* name, bool& output, std::string* error)
{
    const auto value = node[name];
    if (value.empty() || !value.isInt()) {
        return fail(error, std::string("missing or invalid boolean field: ") + name);
    }
    output = value.real() != 0;
    return true;
}

bool read_path(const cv::FileNode& node, const char* name, std::filesystem::path& output, std::string* error)
{
    const auto value = node[name];
    if (value.empty() || !value.isString()) {
        return fail(error, std::string("missing or invalid path field: ") + name);
    }
    output = value.string();
    return true;
}

bool read_point(const cv::FileNode& node, const char* name, IntPoint& output, std::string* error)
{
    const auto value = node[name];
    if (value.empty() || !value.isMap()) {
        return fail(error, std::string("missing or invalid point field: ") + name);
    }
    return read_int(value, "x", output.x, error) && read_int(value, "y", output.y, error);
}

bool read_rect(const cv::FileNode& node, const char* name, IntRect& output, std::string* error)
{
    const auto value = node[name];
    if (value.empty() || !value.isMap()) {
        return fail(error, std::string("missing or invalid rectangle field: ") + name);
    }
    return read_int(value, "x", output.x, error) && read_int(value, "y", output.y, error)
        && read_int(value, "width", output.width, error) && read_int(value, "height", output.height, error);
}

bool read_swipe(const cv::FileNode& node, const char* name, SwipeDefinition& output, std::string* error)
{
    const auto value = node[name];
    if (value.empty() || !value.isMap()) {
        return fail(error, std::string("missing or invalid swipe field: ") + name);
    }
    return read_point(value, "start", output.start, error) && read_point(value, "end", output.end, error);
}

bool point_is_inside(const IntPoint& point, const IntRect& area)
{
    return point.x >= area.x && point.y >= area.y && point.x <= area.x + area.width
        && point.y <= area.y + area.height;
}

} // namespace

bool IntRect::contains(const IntPoint& point) const
{
    return point_is_inside(point, *this);
}

bool IntRect::contains(const IntRect& other) const
{
    return other.width >= 0 && other.height >= 0
        && contains(IntPoint { other.x, other.y })
        && contains(IntPoint { other.x + other.width, other.y + other.height });
}

bool scaled_point_is_inside(const IntPoint& point, const IntRect& area)
{
    return area.contains(point);
}

bool scaled_segment_is_inside(const IntPoint& start, const IntPoint& end, const IntRect& area)
{
    if (!area.contains(start) || !area.contains(end)) {
        return false;
    }

    // A rectangle is convex, so a straight line between two contained points is
    // contained as well. Keep the explicit check here as the single safety seam.
    const auto min_x = std::min(start.x, end.x);
    const auto max_x = std::max(start.x, end.x);
    const auto min_y = std::min(start.y, end.y);
    const auto max_y = std::max(start.y, end.y);
    return min_x >= area.x && max_x <= area.x + area.width && min_y >= area.y
        && max_y <= area.y + area.height;
}

bool RuntimeConfiguration::validate(std::string* error) const
{
    if (base_width <= 0 || base_height <= 0) {
        return fail(error, "base screen size must be positive");
    }
    if (!std::isfinite(aspect_ratio_tolerance) || aspect_ratio_tolerance < 0
        || aspect_ratio_tolerance >= 1) {
        return fail(error, "aspect_ratio_tolerance must be finite and in [0, 1)");
    }

    const IntRect screen { 0, 0, base_width, base_height };
    if (board_roi.width <= 0 || board_roi.height <= 0 || !screen.contains(board_roi)) {
        return fail(error, "board_roi must be a positive rectangle inside the base screen");
    }
    if (title_roi.width <= 0 || title_roi.height <= 0 || !screen.contains(title_roi)) {
        return fail(error, "title_roi must be a positive rectangle inside the base screen");
    }
    if (badge_size <= 0 || badge_search_padding < 0) {
        return fail(error, "badge size and search padding must be non-negative and badge size positive");
    }
    if (badge_step.x <= 0 || badge_step.y <= 0) {
        return fail(error, "badge_step must be positive in both axes");
    }
    if (swipe_safe_area.width <= 0 || swipe_safe_area.height <= 0 || !board_roi.contains(swipe_safe_area)) {
        return fail(error, "swipe_safe_area must be a positive rectangle inside board_roi");
    }

    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            const IntPoint center { first_badge_center.x + column * badge_step.x,
                first_badge_center.y + row * badge_step.y };
            const IntRect badge { center.x - badge_size / 2, center.y - badge_size / 2, badge_size, badge_size };
            if (!board_roi.contains(badge)) {
                return fail(error, "badge ROI falls outside board_roi");
            }
        }
    }

    if (!std::isfinite(min_score) || min_score <= 0 || min_score > 1 || !std::isfinite(min_margin)
        || min_margin <= 0 || min_margin > 1 || !std::isfinite(title_min_score)
        || title_min_score <= 0 || title_min_score > 1) {
        return fail(error, "matching thresholds must be finite and in (0, 1]");
    }
    if (swipe_duration_ms <= 0 || min_settle_wait_ms < 0 || settle_poll_interval_ms <= 0
        || settle_timeout_ms <= 0 || solver_timeout_ms <= 0) {
        return fail(error, "timing values are invalid");
    }
    if (level_template_dir.empty() || empty_template.empty() || title_template.empty() || log_directory.empty()) {
        return fail(error, "template paths must not be empty");
    }

    const std::array<const char*, 4> names { "up", "down", "left", "right" };
    for (std::size_t index = 0; index < swipes.size(); ++index) {
        const auto& swipe = swipes[index];
        if (swipe.start == swipe.end || !scaled_segment_is_inside(swipe.start, swipe.end, swipe_safe_area)) {
            return fail(error, std::string("swipe ") + names[index] + " leaves swipe_safe_area or has zero length");
        }
        if ((index == 0 && !(swipe.end.y < swipe.start.y)) || (index == 1 && !(swipe.end.y > swipe.start.y))
            || (index == 2 && !(swipe.end.x < swipe.start.x)) || (index == 3 && !(swipe.end.x > swipe.start.x))) {
            return fail(error, std::string("swipe ") + names[index] + " has the wrong direction");
        }
    }
    return true;
}

bool RuntimeConfiguration::load_from_file(
    const std::filesystem::path& path,
    RuntimeConfiguration& output,
    std::string* error)
{
    cv::FileStorage storage;
    try {
        if (!storage.open(path.string(), cv::FileStorage::READ | cv::FileStorage::FORMAT_JSON)) {
            return fail(error, "could not open runtime configuration: " + path.string());
        }

        const auto root = storage.root();
        if (!read_int(root, "base_width", output.base_width, error)
            || !read_int(root, "base_height", output.base_height, error)
            || !read_double(root, "aspect_ratio_tolerance", output.aspect_ratio_tolerance, error)
            || !read_rect(root, "board_roi", output.board_roi, error)
            || !read_rect(root, "title_roi", output.title_roi, error)
            || !read_point(root, "first_badge_center", output.first_badge_center, error)
            || !read_point(root, "badge_step", output.badge_step, error)
            || !read_int(root, "badge_size", output.badge_size, error)
            || !read_int(root, "badge_search_padding", output.badge_search_padding, error)
            || !read_rect(root, "swipe_safe_area", output.swipe_safe_area, error)
            || !read_double(root, "min_score", output.min_score, error)
            || !read_double(root, "min_margin", output.min_margin, error)
            || !read_double(root, "title_min_score", output.title_min_score, error)
            || !read_int(root, "swipe_duration_ms", output.swipe_duration_ms, error)
            || !read_int(root, "min_settle_wait_ms", output.min_settle_wait_ms, error)
            || !read_int(root, "settle_poll_interval_ms", output.settle_poll_interval_ms, error)
            || !read_int(root, "settle_timeout_ms", output.settle_timeout_ms, error)
            || !read_int(root, "solver_timeout_ms", output.solver_timeout_ms, error)
            || !read_path(root, "title_template", output.title_template, error)
            || !read_path(root, "level_template_dir", output.level_template_dir, error)
            || !read_path(root, "empty_template", output.empty_template, error)
            || !read_path(root, "log_directory", output.log_directory, error)
            || !read_bool(root, "save_on_error", output.save_on_error, error)) {
            return false;
        }

        for (std::size_t index = 0; index < output.swipes.size(); ++index) {
            const std::array<const char*, 4> names { "swipe_up", "swipe_down", "swipe_left", "swipe_right" };
            if (!read_swipe(root, names[index], output.swipes[index], error)) {
                return false;
            }
        }

        const auto base_directory = path.parent_path();
        auto resolve_relative = [&](std::filesystem::path& resource_path) {
            if (resource_path.is_relative()) {
                resource_path = base_directory / resource_path;
            }
        };
        resolve_relative(output.title_template);
        resolve_relative(output.level_template_dir);
        resolve_relative(output.empty_template);
        resolve_relative(output.log_directory);
    } catch (const cv::Exception& exception) {
        return fail(error, "could not parse runtime configuration: " + std::string(exception.what()));
    }

    return output.validate(error);
}

} // namespace sgdbz2048
