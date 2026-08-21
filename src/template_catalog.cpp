#include "template_catalog.h"

#include <opencv2/imgcodecs.hpp>

#include <cctype>
#include <regex>

namespace sgdbz2048 {
namespace {

bool fail(std::string* error, const std::string& message)
{
    if (error) {
        *error = message;
    }
    return false;
}

} // namespace

bool TemplateCatalog::load(const RuntimeConfiguration& configuration, std::string* error)
{
    levels_.clear();
    empty_template_.release();
    empty_template_path_.clear();
    title_template_.release();

    try {
        if (!std::filesystem::is_directory(configuration.level_template_dir)) {
            return fail(error, "level template directory does not exist: " + configuration.level_template_dir.string());
        }

        const std::regex level_pattern(R"(^level_([0-9]+)_.+\.(png|jpg|jpeg)$)", std::regex::icase);
        for (const auto& entry : std::filesystem::directory_iterator(configuration.level_template_dir)) {
            if (!entry.is_regular_file()) {
                continue;
            }

            const auto filename = entry.path().filename().string();
            std::smatch match;
            bool has_level_prefix = filename.size() >= 6;
            for (std::size_t index = 0; has_level_prefix && index < 6; ++index) {
                has_level_prefix = std::tolower(static_cast<unsigned char>(filename[index]))
                    == std::tolower(static_cast<unsigned char>("level_"[index]));
            }
            if (!has_level_prefix) {
                continue;
            }
            if (!std::regex_match(filename, match, level_pattern)) {
                return fail(error, "invalid level template filename: " + filename);
            }

            int level = 0;
            try {
                level = std::stoi(match[1].str());
            } catch (const std::exception&) {
                return fail(error, "invalid level number in template filename: " + filename);
            }
            if (level < 1 || level > kMaxSolverRank) {
                return fail(error, "level template is outside supported range 1..15: " + filename);
            }

            cv::Mat image = cv::imread(entry.path().string(), cv::IMREAD_COLOR);
            if (image.empty() || image.cols <= 0 || image.rows <= 0) {
                return fail(error, "could not load level template: " + entry.path().string());
            }
            levels_[level].push_back(LevelTemplate { entry.path(), std::move(image) });
        }

        if (!std::filesystem::is_regular_file(configuration.empty_template)) {
            return fail(error, "empty template does not exist: " + configuration.empty_template.string());
        }
        empty_template_ = cv::imread(configuration.empty_template.string(), cv::IMREAD_COLOR);
        if (empty_template_.empty()) {
            return fail(error, "could not load empty template: " + configuration.empty_template.string());
        }
        empty_template_path_ = configuration.empty_template;

        if (!std::filesystem::is_regular_file(configuration.title_template)) {
            return fail(error, "title template does not exist: " + configuration.title_template.string());
        }
        title_template_ = cv::imread(configuration.title_template.string(), cv::IMREAD_COLOR);
        if (title_template_.empty()) {
            return fail(error, "could not load title template: " + configuration.title_template.string());
        }

        if (levels_.empty() || !has_level(1)) {
            return fail(error, "level template catalog must contain at least level 1");
        }
        for (int level = 1; level <= max_loaded_level(); ++level) {
            if (!has_level(level)) {
                return fail(error, "missing level template in catalog for level: " + std::to_string(level));
            }
        }
    } catch (const std::filesystem::filesystem_error& exception) {
        return fail(error, "could not scan template catalog: " + std::string(exception.what()));
    } catch (const cv::Exception& exception) {
        return fail(error, "could not load template catalog: " + std::string(exception.what()));
    }
    return true;
}

bool TemplateCatalog::empty() const
{
    return levels_.empty();
}

bool TemplateCatalog::has_level(int level) const
{
    return levels_.find(level) != levels_.end();
}

bool TemplateCatalog::require_level(int level, std::string* error) const
{
    if (level < 1 || level > kMaxSolverRank) {
        return fail(error, "requested level is outside supported range 1..15: " + std::to_string(level));
    }
    if (!has_level(level)) {
        return fail(error, "missing level template for supported level: " + std::to_string(level));
    }
    return true;
}

const std::vector<LevelTemplate>* TemplateCatalog::templates_for(int level) const
{
    const auto iterator = levels_.find(level);
    return iterator == levels_.end() ? nullptr : &iterator->second;
}

const cv::Mat& TemplateCatalog::empty_template() const
{
    return empty_template_;
}

const std::filesystem::path& TemplateCatalog::empty_template_path() const
{
    return empty_template_path_;
}

const cv::Mat& TemplateCatalog::title_template() const
{
    return title_template_;
}

int TemplateCatalog::max_loaded_level() const
{
    return levels_.empty() ? 0 : levels_.rbegin()->first;
}

} // namespace sgdbz2048
