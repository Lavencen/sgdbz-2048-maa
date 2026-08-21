#pragma once

#include "board_state.h"

#include <array>
#include <filesystem>
#include <string>

namespace sgdbz2048 {

struct IntPoint {
    int x = 0;
    int y = 0;

    friend bool operator==(const IntPoint&, const IntPoint&) = default;
};

struct IntRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    [[nodiscard]] bool contains(const IntPoint& point) const;
    [[nodiscard]] bool contains(const IntRect& other) const;
};

struct SwipeDefinition {
    IntPoint start;
    IntPoint end;
};

struct RuntimeConfiguration {
    int base_width = 0;
    int base_height = 0;
    double aspect_ratio_tolerance = 0;

    IntRect board_roi;
    IntRect title_roi;
    IntPoint first_badge_center;
    IntPoint badge_step;
    int badge_size = 0;
    int badge_search_padding = 0;
    IntRect swipe_safe_area;
    std::array<SwipeDefinition, 4> swipes;

    double min_score = 0;
    double min_margin = 0;
    double title_min_score = 0;
    int swipe_duration_ms = 0;
    int min_settle_wait_ms = 0;
    int settle_poll_interval_ms = 0;
    int settle_timeout_ms = 0;
    int solver_timeout_ms = 0;

    std::filesystem::path title_template;
    std::filesystem::path level_template_dir;
    std::filesystem::path empty_template;
    std::filesystem::path log_directory;
    bool save_on_error = true;

    [[nodiscard]] bool validate(std::string* error = nullptr) const;
    [[nodiscard]] static bool load_from_file(
        const std::filesystem::path& path,
        RuntimeConfiguration& output,
        std::string* error = nullptr);
};

[[nodiscard]] bool scaled_point_is_inside(const IntPoint& point, const IntRect& area);
[[nodiscard]] bool scaled_segment_is_inside(const IntPoint& start, const IntPoint& end, const IntRect& area);

} // namespace sgdbz2048
