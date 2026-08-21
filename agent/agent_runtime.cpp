#include "agent_runtime.h"

#include <opencv2/imgcodecs.hpp>

#include <chrono>
#include <cmath>
#include <iomanip>
#include <optional>
#include <sstream>
#include <thread>

namespace sgdbz2048 {
namespace {

bool fail(std::string* error, const std::string& message)
{
    if (error) {
        *error = message;
    }
    return false;
}

std::string number(double value)
{
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(3) << value;
    return stream.str();
}

std::string point_json(const IntPoint& point)
{
    return "[" + std::to_string(point.x) + "," + std::to_string(point.y) + "]";
}

std::string cells_json(const std::vector<CellEvidence>& cells)
{
    std::string output = "[";
    for (std::size_t index = 0; index < cells.size(); ++index) {
        if (index != 0) {
            output += ',';
        }
        const auto& cell = cells[index];
        output += "{\"row\":" + std::to_string(cell.row) + ",\"column\":" + std::to_string(cell.column)
            + ",\"level\":" + std::to_string(cell.level) + ",\"level_score\":" + number(cell.level_score)
            + ",\"second_level_score\":" + number(cell.second_level_score)
            + ",\"empty_score\":" + number(cell.empty_score) + ",\"evidence\":\""
            + (cell.kind == CellEvidenceKind::Level ? "level" : "empty") + "\",\"template\":\""
            + EventLogger::escape(cell.matched_template) + "\"}";
    }
    output += ']';
    return output;
}

std::string solver_diagnostics_json(const SolverDiagnostics& diagnostics)
{
    std::string output = "{\"elapsed_ms\":" + number(diagnostics.elapsed_ms) + ",\"move_scores\":[";
    for (std::size_t index = 0; index < diagnostics.move_scores.size(); ++index) {
        if (index != 0) {
            output += ',';
        }
        output += number(diagnostics.move_scores[index]);
    }
    output += "],\"moves_evaluated\":[";
    for (std::size_t index = 0; index < diagnostics.moves_evaluated.size(); ++index) {
        if (index != 0) {
            output += ',';
        }
        output += std::to_string(diagnostics.moves_evaluated[index]);
    }
    output += "],\"cache_hits\":[";
    for (std::size_t index = 0; index < diagnostics.cache_hits.size(); ++index) {
        if (index != 0) {
            output += ',';
        }
        output += std::to_string(diagnostics.cache_hits[index]);
    }
    output += "],\"max_depth\":[";
    for (std::size_t index = 0; index < diagnostics.max_depth.size(); ++index) {
        if (index != 0) {
            output += ',';
        }
        output += std::to_string(diagnostics.max_depth[index]);
    }
    output += "]}";
    return output;
}

IntPoint scale_point(const IntPoint& point, double scale_x, double scale_y)
{
    return { static_cast<int>(std::lround(point.x * scale_x)), static_cast<int>(std::lround(point.y * scale_y)) };
}

IntRect scale_rect(const IntRect& rectangle, double scale_x, double scale_y)
{
    const int left = static_cast<int>(std::floor(rectangle.x * scale_x));
    const int top = static_cast<int>(std::floor(rectangle.y * scale_y));
    const int right = static_cast<int>(std::ceil((rectangle.x + rectangle.width) * scale_x));
    const int bottom = static_cast<int>(std::ceil((rectangle.y + rectangle.height) * scale_y));
    return { left, top, right - left, bottom - top };
}

std::optional<std::size_t> direction_index(Direction direction)
{
    switch (direction) {
    case Direction::Up:
        return 0;
    case Direction::Down:
        return 1;
    case Direction::Left:
        return 2;
    case Direction::Right:
        return 3;
    }
    return std::nullopt;
}

} // namespace

AgentRuntime::~AgentRuntime() = default;

bool AgentRuntime::initialize(
    const std::filesystem::path& resource_root,
    const std::filesystem::path& log_directory_override,
    std::string* error)
{
    resource_root_ = resource_root;
    const auto config_path = resource_root / "config/2048.json";
    RuntimeConfiguration configuration;
    if (!RuntimeConfiguration::load_from_file(config_path, configuration, error)) {
        return false;
    }
    return initialize(std::move(configuration), log_directory_override, error);
}

bool AgentRuntime::initialize(
    RuntimeConfiguration configuration,
    const std::filesystem::path& log_directory_override,
    std::string* error)
{
    logger_.close();
    ready_ = false;
    {
        std::lock_guard lock(mutex_);
        active_run_ = {};
        run_sequence_ = 0;
    }
    solver_for_testing_ = {};
    if (!configuration.validate(error)) {
        return false;
    }
    configuration_ = std::move(configuration);
    if (!catalog_.load(configuration_, error)) {
        return false;
    }
    if (!SolverAdapter::initialize(error)) {
        return false;
    }

    recognizer_ = std::make_unique<BoardRecognizer>(configuration_, catalog_);
    gate_ = std::make_unique<ScreenGate>(configuration_, catalog_);

    log_directory_ = log_directory_override.empty() ? configuration_.log_directory : log_directory_override;
    if (!logger_.open(log_directory_, error)) {
        recognizer_.reset();
        gate_.reset();
        return false;
    }
    ready_ = true;
    return true;
}

bool AgentRuntime::ready() const
{
    return ready_ && recognizer_ != nullptr && gate_ != nullptr;
}

void AgentRuntime::set_solver_for_testing(
    std::function<std::optional<SolveResult>(const BoardState&, std::string*)> solver)
{
    solver_for_testing_ = std::move(solver);
}

ScreenGateResult AgentRuntime::check_screen_gate(const cv::Mat& image) const
{
    if (!gate_) {
        return { false, 0, "screen gate is not initialized" };
    }
    return gate_->match(image);
}

ScreenGateTaskResult AgentRuntime::run_screen_gate(std::uint64_t task_id, const cv::Mat& image)
{
    if (!ready()) {
        return { false, false, 0, "startup_not_ready" };
    }

    std::string run_id;
    {
        std::lock_guard lock(mutex_);
        if (active_run_.active) {
            const auto busy_run_id = next_run_id();
            logger_.write("busy", busy_run_id, 0, "{\"active\":true}", true);
            return { false, true, 0, "busy" };
        }

        active_run_.active = true;
        active_run_.gate_in_progress = true;
        active_run_.cycle_in_progress = false;
        active_run_.task_id = task_id;
        active_run_.run_id = next_run_id();
        active_run_.cycle = 0;
        run_id = active_run_.run_id;
    }

    logger_.write("run_start", run_id, 0, "{\"screen_gate\":\"agent\"}");

    ScreenGateResult gate;
    try {
        gate = gate_->match(image);
    } catch (const cv::Exception& exception) {
        gate.error = "screen gate raised an OpenCV exception: " + std::string(exception.what());
    }

    std::string gate_fields = "{\"passed\":" + std::string(gate.matched ? "true" : "false")
        + ",\"score\":" + number(gate.score) + ",\"width\":" + std::to_string(image.cols)
        + ",\"height\":" + std::to_string(image.rows);
    if (!gate.error.empty()) {
        gate_fields += ",\"error\":\"" + EventLogger::escape(gate.error) + "\"";
    }
    gate_fields += ",\"source\":\"agent\"}";
    logger_.write("screen_gate", run_id, 0, gate_fields, true);

    if (!gate.matched) {
        static_cast<void>(terminate(task_id, run_id, 0, "screen_gate_failed", false, &image));
        return { false, false, gate.score, "screen_gate_failed" };
    }

    {
        std::lock_guard lock(mutex_);
        if (active_run_.active && active_run_.task_id == task_id && active_run_.run_id == run_id) {
            active_run_.gate_in_progress = false;
        }
    }
    return { true, false, gate.score, "screen_gate_passed" };
}

const RuntimeConfiguration& AgentRuntime::configuration() const
{
    return configuration_;
}

const EventLogger& AgentRuntime::logger() const
{
    return logger_;
}

std::string AgentRuntime::next_run_id()
{
    const auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    return "run-" + std::to_string(timestamp) + "-" + std::to_string(++run_sequence_);
}

CycleResult AgentRuntime::terminate(
    std::uint64_t task_id,
    const std::string& run_id,
    std::uint64_t cycle,
    const std::string& reason,
    bool game_over,
    const cv::Mat* failure_image)
{
    if (!game_over) {
        save_failure(run_id, cycle, reason, failure_image);
    }
    logger_.write(
        "termination",
        run_id,
        cycle,
        "{\"reason\":\"" + EventLogger::escape(reason) + "\",\"game_over\":"
            + (game_over ? "true" : "false") + "}",
        true);
    {
        std::lock_guard lock(mutex_);
        if (active_run_.active && active_run_.task_id == task_id) {
            active_run_ = {};
        }
    }
    return { game_over || reason == "cycle_complete", game_over, false, reason };
}

void AgentRuntime::save_failure(
    const std::string& run_id,
    std::uint64_t cycle,
    const std::string& reason,
    const cv::Mat* image) const
{
    if (!configuration_.save_on_error || image == nullptr || image->empty()) {
        return;
    }
    std::error_code filesystem_error;
    const auto debug_directory = log_directory_ / "failures";
    std::filesystem::create_directories(debug_directory, filesystem_error);
    if (filesystem_error) {
        return;
    }
    const auto filename = run_id + "-cycle-" + std::to_string(cycle) + "-" + reason + ".png";
    cv::imwrite((debug_directory / filename).string(), *image);
}

CycleResult AgentRuntime::run_cycle(std::uint64_t task_id, ControllerPort& controller)
{
    if (!ready()) {
        return { false, false, false, "startup_not_ready" };
    }

    std::string run_id;
    std::uint64_t cycle = 0;
    bool new_run = false;
    {
        std::lock_guard lock(mutex_);
        if (active_run_.active
            && (active_run_.task_id != task_id || active_run_.gate_in_progress || active_run_.cycle_in_progress)) {
            const auto busy_run_id = next_run_id();
            logger_.write("busy", busy_run_id, 0, "{\"active\":true}", true);
            return { false, false, true, "busy" };
        }
        if (!active_run_.active) {
            active_run_.active = true;
            active_run_.cycle_in_progress = false;
            active_run_.task_id = task_id;
            active_run_.run_id = next_run_id();
            active_run_.cycle = 0;
            new_run = true;
        }
        run_id = active_run_.run_id;
        cycle = ++active_run_.cycle;
        active_run_.cycle_in_progress = true;
    }

    if (new_run) {
        logger_.write("run_start", run_id, 0, "{\"screen_gate\":\"pipeline\"}");
        logger_.write("screen_gate", run_id, 0, "{\"passed\":true,\"source\":\"pipeline\"}");
    }
    logger_.write("cycle_start", run_id, cycle);

    cv::Mat image;
    std::string controller_error;
    if (!controller.capture(image, controller_error)) {
        logger_.write("screenshot", run_id, cycle, "{\"success\":false,\"error\":\""
                + EventLogger::escape(controller_error) + "\"}");
        return terminate(task_id, run_id, cycle, "screenshot_failed", false);
    }
    logger_.write("screenshot", run_id, cycle, "{\"success\":true,\"width\":" + std::to_string(image.cols)
            + ",\"height\":" + std::to_string(image.rows) + "}");

    const auto recognition = recognizer_->recognize(image);
    logger_.write("recognition", run_id, cycle, "{\"success\":" + std::string(recognition.success ? "true" : "false")
            + ",\"matrix\":" + board_to_json(recognition.board) + ",\"cells\":" + cells_json(recognition.cells)
            + (recognition.error.empty() ? "" : ",\"error\":\"" + EventLogger::escape(recognition.error) + "\"") + "}");
    if (!recognition.success) {
        return terminate(task_id, run_id, cycle, "recognition_failed", false, &image);
    }

    std::string solver_error;
    const auto solver_started = std::chrono::steady_clock::now();
    auto solved = solver_for_testing_ ? solver_for_testing_(recognition.board, &solver_error)
                                      : solver_.solve(recognition.board, &solver_error);
    const auto solver_finished = std::chrono::steady_clock::now();
    const auto elapsed_ms = std::chrono::duration<double, std::milli>(solver_finished - solver_started).count();
    if (!solved) {
        logger_.write("solver", run_id, cycle, "{\"success\":false,\"elapsed_ms\":" + number(elapsed_ms)
                + ",\"error\":\"" + EventLogger::escape(solver_error) + "\"}");
        return terminate(task_id, run_id, cycle, "solver_failed", false, &image);
    }
    solved->diagnostics.elapsed_ms = elapsed_ms;
    if (elapsed_ms > configuration_.solver_timeout_ms) {
        logger_.write("solver", run_id, cycle, "{\"success\":false,\"reason\":\"solver_timeout\",\"has_move\":"
                + std::string(solved->has_move ? "true" : "false") + ",\"discarded_direction\":"
                + (solved->has_move ? "\"" + std::string(direction_name(solved->direction)) + "\"" : "null")
                + ",\"diagnostics\":" + solver_diagnostics_json(solved->diagnostics) + "}", true);
        return terminate(task_id, run_id, cycle, "solver_timeout", false, &image);
    }
    logger_.write("solver", run_id, cycle, "{\"success\":true,\"has_move\":"
            + std::string(solved->has_move ? "true" : "false") + ",\"direction\":"
            + (solved->has_move ? "\"" + std::string(direction_name(solved->direction)) + "\"" : "null")
            + ",\"diagnostics\":"
            + solver_diagnostics_json(solved->diagnostics) + "}");
    if (!solved->has_move) {
        return terminate(task_id, run_id, cycle, "game_over", true);
    }

    const auto swipe_index = direction_index(solved->direction);
    if (!swipe_index) {
        logger_.write("swipe", run_id, cycle, "{\"success\":false,\"error\":\"invalid solver direction\"}");
        return terminate(task_id, run_id, cycle, "invalid_direction", false, &image);
    }
    const auto& swipe = configuration_.swipes[*swipe_index];
    const auto start = scale_point(swipe.start, recognition.scale_x, recognition.scale_y);
    const auto end = scale_point(swipe.end, recognition.scale_x, recognition.scale_y);
    const auto safe_area = scale_rect(configuration_.swipe_safe_area, recognition.scale_x, recognition.scale_y);
    if (!scaled_segment_is_inside(start, end, safe_area)) {
        logger_.write("swipe", run_id, cycle, "{\"success\":false,\"error\":\"scaled swipe outside safe area\"}");
        return terminate(task_id, run_id, cycle, "swipe_safety_failed", false, &image);
    }
    if (!controller.swipe(start, end, configuration_.swipe_duration_ms, controller_error)) {
        logger_.write("swipe", run_id, cycle, "{\"success\":false,\"start\":" + point_json(start)
                + ",\"end\":" + point_json(end) + ",\"error\":\""
                + EventLogger::escape(controller_error) + "\"}");
        return terminate(task_id, run_id, cycle, "swipe_failed", false, &image);
    }
    logger_.write("swipe", run_id, cycle, "{\"success\":true,\"direction\":\""
            + std::string(direction_name(solved->direction)) + "\",\"start\":" + point_json(start) + ",\"end\":"
            + point_json(end) + ",\"duration_ms\":" + std::to_string(configuration_.swipe_duration_ms) + "}");

    std::this_thread::sleep_for(std::chrono::milliseconds(configuration_.min_settle_wait_ms));
    const auto settle_deadline = std::chrono::steady_clock::now()
        + std::chrono::milliseconds(configuration_.settle_timeout_ms);
    BoardState previous_board;
    bool have_previous = false;
    cv::Mat last_stability_image;
    while (std::chrono::steady_clock::now() <= settle_deadline) {
        cv::Mat stability_image;
        if (!controller.capture(stability_image, controller_error)) {
            logger_.write("stability", run_id, cycle, "{\"stable\":false,\"error\":\""
                    + EventLogger::escape(controller_error) + "\"}");
            const auto* failure_image = last_stability_image.empty() ? &image : &last_stability_image;
            return terminate(task_id, run_id, cycle, "stability_screenshot_failed", false, failure_image);
        }
        last_stability_image = stability_image;
        const auto stability_recognition = recognizer_->recognize(stability_image);
        if (!stability_recognition.success) {
            logger_.write("stability", run_id, cycle, "{\"stable\":false,\"error\":\""
                    + EventLogger::escape(stability_recognition.error) + "\"}");
            return terminate(task_id, run_id, cycle, "stability_recognition_failed", false, &stability_image);
        }
        const bool same_as_previous = have_previous && stability_recognition.board == previous_board;
        logger_.write("stability_sample", run_id, cycle, "{\"matrix\":"
                + board_to_json(stability_recognition.board) + ",\"same_as_previous\":"
                + std::string(same_as_previous ? "true" : "false") + "}");
        if (same_as_previous) {
            logger_.write("stability", run_id, cycle, "{\"stable\":true,\"samples\":2}", true);
            {
                std::lock_guard lock(mutex_);
                if (active_run_.active && active_run_.task_id == task_id
                    && active_run_.run_id == run_id && active_run_.cycle == cycle) {
                    active_run_.cycle_in_progress = false;
                }
            }
            return { true, false, false, "cycle_complete" };
        }
        previous_board = stability_recognition.board;
        have_previous = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(configuration_.settle_poll_interval_ms));
    }

    logger_.write("stability", run_id, cycle, "{\"stable\":false,\"timeout\":true}");
    return terminate(task_id, run_id, cycle, "stability_timeout", false, &last_stability_image);
}

} // namespace sgdbz2048
