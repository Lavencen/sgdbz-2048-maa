#include "event_logger.h"

#include <chrono>
#include <iomanip>
#include <sstream>

namespace sgdbz2048 {

EventLogger::~EventLogger()
{
    close();
}

bool EventLogger::open(const std::filesystem::path& directory, std::string* error)
{
    std::lock_guard lock(mutex_);
    std::error_code filesystem_error;
    std::filesystem::create_directories(directory, filesystem_error);
    if (filesystem_error) {
        if (error) {
            *error = "could not create event log directory: " + filesystem_error.message();
        }
        return false;
    }

    path_ = directory / "agent-events.jsonl";
    stream_.open(path_, std::ios::out | std::ios::app);
    if (!stream_) {
        if (error) {
            *error = "could not open event log: " + path_.string();
        }
        return false;
    }
    return true;
}

void EventLogger::close()
{
    std::lock_guard lock(mutex_);
    if (stream_.is_open()) {
        stream_.flush();
        stream_.close();
    }
}

void EventLogger::write(
    const std::string& event,
    const std::string& run_id,
    std::uint64_t cycle,
    const std::string& fields,
    bool flush)
{
    std::lock_guard lock(mutex_);
    if (!stream_.is_open()) {
        return;
    }

    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    stream_ << "{\"event\":\"" << escape(event) << "\",\"run_id\":\"" << escape(run_id)
            << "\",\"cycle\":" << cycle << ",\"timestamp_ms\":" << now;
    if (fields.size() > 2) {
        stream_ << ',' << fields.substr(1, fields.size() - 2);
    }
    stream_ << "}\n";
    if (flush) {
        stream_.flush();
    }
}

const std::filesystem::path& EventLogger::path() const
{
    return path_;
}

std::string EventLogger::escape(const std::string& value)
{
    std::ostringstream escaped;
    for (const unsigned char character : value) {
        switch (character) {
        case '\\':
            escaped << "\\\\";
            break;
        case '"':
            escaped << "\\\"";
            break;
        case '\b':
            escaped << "\\b";
            break;
        case '\f':
            escaped << "\\f";
            break;
        case '\n':
            escaped << "\\n";
            break;
        case '\r':
            escaped << "\\r";
            break;
        case '\t':
            escaped << "\\t";
            break;
        default:
            if (character < 0x20) {
                escaped << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                        << static_cast<int>(character) << std::dec;
            } else {
                escaped << static_cast<char>(character);
            }
            break;
        }
    }
    return escaped.str();
}

} // namespace sgdbz2048
