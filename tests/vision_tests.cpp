#include "board_recognizer.h"
#include "runtime_configuration.h"
#include "screen_gate.h"
#include "template_catalog.h"

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>

using namespace sgdbz2048;

namespace {

std::filesystem::path project_root()
{
    return std::filesystem::path(SGDBZ_SOURCE_DIR);
}

RuntimeConfiguration load_configuration()
{
    RuntimeConfiguration configuration;
    std::string error;
    assert(RuntimeConfiguration::load_from_file(project_root() / "resource/config/2048.json", configuration, &error));
    assert(error.empty());
    return configuration;
}

TemplateCatalog load_catalog(const RuntimeConfiguration& configuration)
{
    TemplateCatalog catalog;
    std::string error;
    assert(catalog.load(configuration, &error));
    assert(error.empty());
    assert(catalog.has_level(1));
    assert(catalog.max_loaded_level() == 11);
    return catalog;
}

void assert_clear_evidence(const CellEvidence& cell, const RuntimeConfiguration& configuration)
{
    if (cell.kind == CellEvidenceKind::Level) {
        assert(cell.level >= 1);
        assert(cell.level_score >= configuration.min_score);
        assert(cell.level_score - cell.second_level_score >= configuration.min_margin);
        assert(cell.level_score - cell.empty_score >= configuration.min_margin);
        return;
    }

    assert(cell.kind == CellEvidenceKind::Empty);
    assert(cell.matched_template == "empty_a.png");
    assert(cell.empty_score >= configuration.min_score);
    assert(cell.empty_score - cell.level_score >= configuration.min_margin);
}

std::filesystem::path unique_directory(const char* prefix)
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() / (std::string(prefix) + std::to_string(stamp));
}

void test_valid_configuration_and_safety_rejection()
{
    const auto configuration = load_configuration();
    assert(configuration.validate());

    auto invalid = configuration;
    invalid.swipe_safe_area.x = 0;
    assert(!invalid.validate());

    invalid = configuration;
    invalid.title_min_score = 0;
    assert(!invalid.validate());

    invalid = configuration;
    invalid.swipes[0].start = { 10, 10 };
    assert(!invalid.validate());
}

void test_title_gate()
{
    const auto configuration = load_configuration();
    const auto catalog = load_catalog(configuration);
    const ScreenGate gate(configuration, catalog);
    const auto image = cv::imread((project_root() / "resource/image/2048.jpg").string(), cv::IMREAD_COLOR);
    const auto matched = gate.match(image);
    assert(matched.matched);
    assert(matched.score >= 0.85F);

    auto wrong = image.clone();
    wrong.setTo(cv::Scalar(0, 0, 0));
    assert(!gate.match(wrong).matched);

    cv::Mat maa_target;
    cv::resize(image, maa_target, { 720, 1600 }, 0, 0, cv::INTER_AREA);
    const auto scaled_match = gate.match(maa_target);
    assert(scaled_match.matched);
    assert(scaled_match.score >= 0.85F);
}

void test_three_screenshot_replay()
{
    const auto configuration = load_configuration();
    const auto catalog = load_catalog(configuration);
    const BoardRecognizer recognizer(configuration, catalog);
    const std::array<BoardState, 3> expected {
        BoardState { { 0, 0, 0, 0, 0, 0, 1, 2, 1, 1, 4, 4, 1, 4, 1, 9 } },
        BoardState { { 5, 2, 2, 4, 1, 7, 5, 7, 4, 2, 8, 1, 3, 1, 3, 11 } },
        BoardState { { 10, 8, 6, 4, 7, 6, 2, 2, 5, 3, 0, 1, 4, 2, 1, 2 } },
    };
    const std::array<const char*, 3> names { "2048.jpg", "2048_1.jpg", "2048_2.jpg" };

    for (std::size_t index = 0; index < names.size(); ++index) {
        const auto image = cv::imread((project_root() / "resource/image" / names[index]).string(), cv::IMREAD_COLOR);
        const auto result = recognizer.recognize(image);
        assert(result.success);
        assert(result.board == expected[index]);
        assert(result.cells.size() == 16);
        for (std::size_t cell_index = 0; cell_index < result.cells.size(); ++cell_index) {
            const auto& cell = result.cells[cell_index];
            assert(cell.kind == CellEvidenceKind::Level || cell.kind == CellEvidenceKind::Empty);
            assert_clear_evidence(cell, configuration);
            if (expected[index].cells[cell_index] == 0) {
                assert(cell.kind == CellEvidenceKind::Empty);
            } else {
                assert(cell.kind == CellEvidenceKind::Level);
                assert(cell.level == expected[index].cells[cell_index]);
            }
        }
    }
}

void test_invalid_aspect_ratio_and_ambiguous_cells_stop()
{
    const auto configuration = load_configuration();
    const auto catalog = load_catalog(configuration);
    const BoardRecognizer recognizer(configuration, catalog);

    const auto wrong_size = cv::Mat::zeros(2000, 1080, CV_8UC3);
    const auto wrong_ratio = recognizer.recognize(wrong_size);
    assert(!wrong_ratio.success);
    assert(wrong_ratio.error.find("aspect ratio") != std::string::npos);

    const auto blank = cv::Mat::zeros(2400, 1080, CV_8UC3);
    const auto blank_result = recognizer.recognize(blank);
    assert(!blank_result.success);
    assert(blank_result.error.find("ambiguous") != std::string::npos);
}

void test_dynamic_level_range_and_missing_template_diagnostics()
{
    const auto configuration = load_configuration();
    auto temporary_directory = unique_directory("sgdbz-2048-level-catalog-");
    std::filesystem::create_directories(temporary_directory);

    for (const auto& entry : std::filesystem::directory_iterator(configuration.level_template_dir)) {
        if (entry.is_regular_file()) {
            std::filesystem::copy_file(
                entry.path(), temporary_directory / entry.path().filename(),
                std::filesystem::copy_options::overwrite_existing);
        }
    }
    const auto level_one = configuration.level_template_dir / "level_1_a.png";
    for (const int level : { 12, 13, 14, 15 }) {
        std::filesystem::copy_file(
            level_one, temporary_directory / ("level_" + std::to_string(level) + "_synthetic.png"),
            std::filesystem::copy_options::overwrite_existing);
    }

    auto extended_configuration = configuration;
    extended_configuration.level_template_dir = temporary_directory;
    TemplateCatalog extended_catalog;
    std::string error;
    assert(extended_catalog.load(extended_configuration, &error));
    assert(error.empty());
    for (const int level : { 1, 12, 13, 14, 15 }) {
        assert(extended_catalog.has_level(level));
        assert(extended_catalog.require_level(level, &error));
    }
    assert(extended_catalog.max_loaded_level() == 15);

    const auto invalid_template = temporary_directory / "level_16_invalid.png";
    std::filesystem::copy_file(
        level_one, invalid_template,
        std::filesystem::copy_options::overwrite_existing);
    TemplateCatalog out_of_range_catalog;
    error.clear();
    assert(!out_of_range_catalog.load(extended_configuration, &error));
    assert(error.find("outside supported range 1..15") != std::string::npos);
    std::filesystem::remove(invalid_template);

    TemplateCatalog current_catalog = load_catalog(configuration);
    error.clear();
    assert(!current_catalog.require_level(12, &error));
    assert(error.find("missing level template") != std::string::npos);
    error.clear();
    assert(!current_catalog.require_level(16, &error));
    assert(error.find("outside supported range 1..15") != std::string::npos);

    const auto sparse_directory = unique_directory("sgdbz-2048-sparse-level-catalog-");
    std::filesystem::create_directories(sparse_directory);
    for (const auto& entry : std::filesystem::directory_iterator(configuration.level_template_dir)) {
        if (entry.is_regular_file()) {
            std::filesystem::copy_file(
                entry.path(), sparse_directory / entry.path().filename(),
                std::filesystem::copy_options::overwrite_existing);
        }
    }
    std::filesystem::remove(sparse_directory / "level_2_a.png");
    std::filesystem::remove(sparse_directory / "level_2_b.png");
    auto sparse_configuration = configuration;
    sparse_configuration.level_template_dir = sparse_directory;
    TemplateCatalog sparse_catalog;
    error.clear();
    assert(!sparse_catalog.load(sparse_configuration, &error));
    assert(error.find("missing level template in catalog for level: 2") != std::string::npos);

    std::error_code filesystem_error;
    std::filesystem::remove_all(temporary_directory, filesystem_error);
    assert(!filesystem_error);
    std::filesystem::remove_all(sparse_directory, filesystem_error);
    assert(!filesystem_error);
}

} // namespace

int main()
{
    test_valid_configuration_and_safety_rejection();
    test_title_gate();
    test_three_screenshot_replay();
    test_invalid_aspect_ratio_and_ambiguous_cells_stop();
    test_dynamic_level_range_and_missing_template_diagnostics();
    std::cout << "vision_tests: passed\n";
}
