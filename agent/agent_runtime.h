#pragma once

#include "controller_port.h"
#include "event_logger.h"

#include "board_recognizer.h"
#include "runtime_configuration.h"
#include "screen_gate.h"
#include "solver_adapter.h"
#include "template_catalog.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace sgdbz2048 {

struct CycleResult {
    bool callback_success = false;
    bool game_over = false;
    bool busy = false;
    std::string reason;
};

struct ScreenGateTaskResult {
    bool callback_success = false;
    bool busy = false;
    float score = 0;
    std::string reason;
};

class AgentRuntime final {
public:
    AgentRuntime() = default;
    ~AgentRuntime();

    [[nodiscard]] bool initialize(
        const std::filesystem::path& resource_root,
        const std::filesystem::path& log_directory_override = {},
        std::string* error = nullptr);

    [[nodiscard]] bool initialize(
        RuntimeConfiguration configuration,
        const std::filesystem::path& log_directory_override = {},
        std::string* error = nullptr);

    void set_solver_for_testing(
        std::function<std::optional<SolveResult>(const BoardState&, std::string*)> solver);

    [[nodiscard]] bool ready() const;
    [[nodiscard]] ScreenGateTaskResult run_screen_gate(
        std::uint64_t task_id,
        const cv::Mat& image);
    [[nodiscard]] CycleResult run_cycle(std::uint64_t task_id, ControllerPort& controller);
    [[nodiscard]] ScreenGateResult check_screen_gate(const cv::Mat& image) const;
    [[nodiscard]] const RuntimeConfiguration& configuration() const;
    [[nodiscard]] const EventLogger& logger() const;

private:
    struct ActiveRun {
        bool active = false;
        bool gate_in_progress = false;
        bool cycle_in_progress = false;
        std::uint64_t task_id = 0;
        std::string run_id;
        std::uint64_t cycle = 0;
    };

    [[nodiscard]] std::string next_run_id();
    [[nodiscard]] CycleResult terminate(
        std::uint64_t task_id,
        const std::string& run_id,
        std::uint64_t cycle,
        const std::string& reason,
        bool game_over,
        const cv::Mat* failure_image = nullptr);
    void save_failure(
        const std::string& run_id,
        std::uint64_t cycle,
        const std::string& reason,
        const cv::Mat* image) const;

    RuntimeConfiguration configuration_;
    TemplateCatalog catalog_;
    std::unique_ptr<BoardRecognizer> recognizer_;
    std::unique_ptr<ScreenGate> gate_;
    SolverAdapter solver_;
    EventLogger logger_;
    std::filesystem::path resource_root_;
    std::filesystem::path log_directory_;
    bool ready_ = false;
    mutable std::mutex mutex_;
    ActiveRun active_run_;
    std::uint64_t run_sequence_ = 0;
    std::function<std::optional<SolveResult>(const BoardState&, std::string*)> solver_for_testing_;
};

} // namespace sgdbz2048
