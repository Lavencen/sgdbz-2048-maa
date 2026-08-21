#include "board_recognizer.h"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace sgdbz2048 {
namespace {

struct LevelMatch {
    int level = 0;
    float score = -1;
    std::string template_name;
};

struct PreparedLevel {
    int level = 0;
    std::vector<LevelTemplate> templates;
};

float match_score(const cv::Mat& search, const cv::Mat& source_template, int method = cv::TM_CCOEFF_NORMED)
{
    if (search.empty() || source_template.empty() || search.cols < source_template.cols
        || search.rows < source_template.rows) {
        return -1;
    }

    cv::Mat result;
    cv::matchTemplate(search, source_template, result, method);
    double minimum = 0;
    double maximum = 0;
    cv::minMaxLoc(result, &minimum, &maximum);
    return static_cast<float>(maximum);
}

cv::Mat resize_template(const cv::Mat& source, int width, int height)
{
    if (source.empty() || width <= 0 || height <= 0) {
        return {};
    }
    if (source.cols == width && source.rows == height) {
        return source;
    }
    cv::Mat resized;
    cv::resize(source, resized, cv::Size(width, height), 0, 0, cv::INTER_AREA);
    return resized;
}

cv::Mat grayscale(const cv::Mat& source)
{
    if (source.empty() || source.channels() == 1) {
        return source;
    }

    cv::Mat output;
    const int conversion = source.channels() == 4 ? cv::COLOR_BGRA2GRAY : cv::COLOR_BGR2GRAY;
    cv::cvtColor(source, output, conversion);
    return output;
}

bool in_bounds(const cv::Mat& image, const IntRect& roi)
{
    return roi.x >= 0 && roi.y >= 0 && roi.width > 0 && roi.height > 0 && roi.x + roi.width <= image.cols
        && roi.y + roi.height <= image.rows;
}

} // namespace

BoardRecognizer::BoardRecognizer(const RuntimeConfiguration& configuration, const TemplateCatalog& catalog)
    : configuration_(configuration)
    , catalog_(catalog)
{
}

RecognitionResult BoardRecognizer::recognize(const cv::Mat& image) const
{
    RecognitionResult result;
    if (image.empty() || image.cols <= 0 || image.rows <= 0) {
        result.error = "screenshot is empty";
        return result;
    }

    const double expected_ratio = static_cast<double>(configuration_.base_width) / configuration_.base_height;
    const double actual_ratio = static_cast<double>(image.cols) / image.rows;
    if (std::abs(actual_ratio - expected_ratio) / expected_ratio > configuration_.aspect_ratio_tolerance) {
        result.error = "screenshot aspect ratio is outside configured tolerance";
        return result;
    }

    result.scale_x = static_cast<double>(image.cols) / configuration_.base_width;
    result.scale_y = static_cast<double>(image.rows) / configuration_.base_height;
    result.cells.reserve(kBoardCellCount);

    const int template_width = std::max(1, static_cast<int>(std::lround(configuration_.badge_size * result.scale_x)));
    const int template_height = std::max(1, static_cast<int>(std::lround(configuration_.badge_size * result.scale_y)));
    const int search_width = std::max(template_width,
        static_cast<int>(std::lround((configuration_.badge_size + 2 * configuration_.badge_search_padding) * result.scale_x)));
    const int search_height = std::max(template_height,
        static_cast<int>(std::lround((configuration_.badge_size + 2 * configuration_.badge_search_padding) * result.scale_y)));

    const cv::Mat gray_image = grayscale(image);
    const cv::Mat empty_template = resize_template(
        grayscale(catalog_.empty_template()), template_width, template_height);
    const auto empty_template_name = catalog_.empty_template_path().filename().string();
    std::vector<PreparedLevel> prepared_levels;
    prepared_levels.reserve(kMaxSolverRank);
    for (int level = 1; level <= kMaxSolverRank; ++level) {
        const auto* templates = catalog_.templates_for(level);
        if (!templates) {
            continue;
        }

        PreparedLevel prepared;
        prepared.level = level;
        prepared.templates.reserve(templates->size());
        for (const auto& item : *templates) {
            auto prepared_item = item;
            prepared_item.image = resize_template(
                grayscale(item.image), template_width, template_height);
            prepared.templates.push_back(std::move(prepared_item));
        }
        prepared_levels.push_back(std::move(prepared));
    }

    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            const int center_x = static_cast<int>(std::lround(
                (configuration_.first_badge_center.x + column * configuration_.badge_step.x) * result.scale_x));
            const int center_y = static_cast<int>(std::lround(
                (configuration_.first_badge_center.y + row * configuration_.badge_step.y) * result.scale_y));
            const IntRect search_roi { center_x - search_width / 2, center_y - search_height / 2, search_width, search_height };
            if (!in_bounds(image, search_roi)) {
                result.error = "badge search ROI falls outside screenshot";
                return result;
            }

            const cv::Mat search = gray_image(cv::Rect(search_roi.x, search_roi.y, search_roi.width, search_roi.height));
            CellEvidence evidence;
            evidence.row = row;
            evidence.column = column;
            // Empty cells vary in brightness across the board. Correlation by
            // magnitude is more stable for that independent evidence than
            // mean-centred correlation used for the numbered badges.
            evidence.empty_score = match_score(search, empty_template, cv::TM_CCORR_NORMED);

            LevelMatch best_level;
            LevelMatch second_level;
            for (const auto& prepared : prepared_levels) {
                LevelMatch level_match;
                level_match.level = prepared.level;
                for (const auto& item : prepared.templates) {
                    const float score = match_score(search, item.image);
                    if (score > level_match.score) {
                        level_match.score = score;
                        level_match.template_name = item.path.filename().string();
                    }
                }
                if (level_match.score > best_level.score) {
                    second_level = best_level;
                    best_level = level_match;
                } else if (level_match.score > second_level.score) {
                    second_level = level_match;
                }
            }

            evidence.level = best_level.level;
            evidence.level_score = std::max(0.0f, best_level.score);
            evidence.second_level_score = std::max(0.0f, second_level.score);
            evidence.matched_template = best_level.template_name;

            const bool level_is_clear = evidence.level_score >= configuration_.min_score
                && evidence.level_score - evidence.second_level_score >= configuration_.min_margin
                && evidence.level_score - evidence.empty_score >= configuration_.min_margin;
            const bool empty_is_clear = evidence.empty_score >= configuration_.min_score
                && evidence.empty_score - evidence.level_score >= configuration_.min_margin;

            if (level_is_clear) {
                evidence.kind = CellEvidenceKind::Level;
                result.board.cells[row * 4 + column] = static_cast<std::uint8_t>(evidence.level);
            } else if (empty_is_clear) {
                evidence.kind = CellEvidenceKind::Empty;
                evidence.matched_template = empty_template_name;
                result.board.cells[row * 4 + column] = 0;
            } else {
                result.cells.push_back(std::move(evidence));
                result.error = "cell recognition is ambiguous, missing a level template, or lacks independent "
                    "level/empty evidence at row "
                    + std::to_string(row) + ", column " + std::to_string(column);
                return result;
            }
            result.cells.push_back(std::move(evidence));
        }
    }

    result.success = true;
    return result;
}

} // namespace sgdbz2048
