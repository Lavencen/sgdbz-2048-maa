#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

namespace sgdbz2048 {

class EventLogger final {
public:
    EventLogger() = default;
    ~EventLogger();

    EventLogger(const EventLogger&) = delete;
    EventLogger& operator=(const EventLogger&) = delete;

    [[nodiscard]] bool open(const std::filesystem::path& directory, std::string* error = nullptr);
    void close();
    void write(
        const std::string& event,
        const std::string& run_id,
        std::uint64_t cycle,
        const std::string& fields = "{}",
        bool flush = false);

    [[nodiscard]] const std::filesystem::path& path() const;
    [[nodiscard]] static std::string escape(const std::string& value);

private:
    std::mutex mutex_;
    std::ofstream stream_;
    std::filesystem::path path_;
};

} // namespace sgdbz2048
