#pragma once

#include "runtime_configuration.h"

#include <opencv2/core/mat.hpp>

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace sgdbz2048 {

struct LevelTemplate {
    std::filesystem::path path;
    cv::Mat image;
};

class TemplateCatalog final {
public:
    [[nodiscard]] bool load(const RuntimeConfiguration& configuration, std::string* error = nullptr);

    [[nodiscard]] bool empty() const;
    [[nodiscard]] bool has_level(int level) const;
    [[nodiscard]] bool require_level(int level, std::string* error = nullptr) const;
    [[nodiscard]] const std::vector<LevelTemplate>* templates_for(int level) const;
    [[nodiscard]] const cv::Mat& empty_template() const;
    [[nodiscard]] const std::filesystem::path& empty_template_path() const;
    [[nodiscard]] const cv::Mat& title_template() const;
    [[nodiscard]] int max_loaded_level() const;

private:
    std::map<int, std::vector<LevelTemplate>> levels_;
    cv::Mat empty_template_;
    std::filesystem::path empty_template_path_;
    cv::Mat title_template_;
};

} // namespace sgdbz2048
