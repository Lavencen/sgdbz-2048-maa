#pragma once

#include "board_state.h"
#include "runtime_configuration.h"
#include "template_catalog.h"

#include <opencv2/core/mat.hpp>

#include <array>
#include <string>
#include <vector>

namespace sgdbz2048 {

enum class CellEvidenceKind {
    Level,
    Empty,
};

struct CellEvidence {
    int row = 0;
    int column = 0;
    int level = 0;
    float level_score = 0;
    float second_level_score = 0;
    float empty_score = 0;
    std::string matched_template;
    CellEvidenceKind kind = CellEvidenceKind::Empty;
};

struct RecognitionResult {
    bool success = false;
    BoardState board;
    std::vector<CellEvidence> cells;
    double scale_x = 0;
    double scale_y = 0;
    std::string error;
};

class BoardRecognizer final {
public:
    BoardRecognizer(const RuntimeConfiguration& configuration, const TemplateCatalog& catalog);

    [[nodiscard]] RecognitionResult recognize(const cv::Mat& image) const;

private:
    const RuntimeConfiguration& configuration_;
    const TemplateCatalog& catalog_;
};

} // namespace sgdbz2048
