#include "agent_runtime.h"

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <atomic>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <mutex>
#include <memory>
#include <thread>

using namespace sgdbz2048;

namespace {

std::filesystem::path project_root()
{
    return std::filesystem::path(SGDBZ_SOURCE_DIR);
}

std::filesystem::path unique_directory(const char* prefix)
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() / (std::string(prefix) + std::to_string(stamp));
}

RuntimeConfiguration configuration()
{
    RuntimeConfiguration output;
    std::string error;
    if (!RuntimeConfiguration::load_from_file(project_root() / "resource/config/2048.json", output, &error)) {
        std::cerr << "configuration load failed: " << error << '\n';
        std::abort();
    }
    output.min_settle_wait_ms = 0;
    output.settle_poll_interval_ms = 1;
    output.settle_timeout_ms = 100;
    return output;
}

cv::Mat image(const char* name)
{
    const auto output = cv::imread((project_root() / "resource/image" / name).string(), cv::IMREAD_COLOR);
    assert(!output.empty());
    return output;
}

cv::Mat scaled_image(const char* name)
{
    cv::Mat output;
    cv::resize(image(name), output, { 720, 1600 }, 0, 0, cv::INTER_AREA);
    return output;
}

std::unique_ptr<AgentRuntime> runtime_at(const std::filesystem::path& log_directory)
{
    auto runtime = std::make_unique<AgentRuntime>();
    std::string error;
    if (!runtime->initialize(configuration(), log_directory, &error)) {
        std::cerr << "runtime initialization failed: " << error << '\n';
        std::abort();
    }
    return runtime;
}

std::string read_all(const std::filesystem::path& path)
{
    std::ifstream stream(path);
    return { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
}

std::optional<SolveResult> deterministic_left_solver(const BoardState&, std::string*)
{
    SolveResult result;
    result.has_move = true;
    result.direction = Direction::Left;
    result.diagnostics.move_scores = { 1.0F, 2.0F, 3.0F, 4.0F };
    result.diagnostics.moves_evaluated = { 4, 4, 4, 4 };
    result.diagnostics.cache_hits = { 0, 0, 0, 0 };
    result.diagnostics.max_depth = { 1, 1, 1, 1 };
    return result;
}

class FailingSwipeController final : public ControllerPort {
public:
    explicit FailingSwipeController(cv::Mat frame)
        : frame_(std::move(frame))
    {
    }

    bool capture(cv::Mat& image, std::string&) override
    {
        image = frame_.clone();
        return true;
    }

    bool swipe(const IntPoint&, const IntPoint&, int, std::string& error) override
    {
        error = "injected swipe failure";
        return false;
    }

private:
    cv::Mat frame_;
};

class FailingStabilityCaptureController final : public ControllerPort {
public:
    explicit FailingStabilityCaptureController(cv::Mat initial)
        : initial_(std::move(initial))
    {
    }

    bool capture(cv::Mat& image, std::string& error) override
    {
        if (captured_initial_) {
            error = "injected stability screenshot failure";
            return false;
        }
        captured_initial_ = true;
        image = initial_.clone();
        return true;
    }

    bool swipe(const IntPoint&, const IntPoint&, int, std::string&) override
    {
        return true;
    }

private:
    cv::Mat initial_;
    bool captured_initial_ = false;
};

class AlternatingController final : public ControllerPort {
public:
    AlternatingController(cv::Mat first, cv::Mat second)
        : first_(std::move(first))
        , second_(std::move(second))
    {
    }

    bool capture(cv::Mat& image, std::string&) override
    {
        if (capture_count_++ == 0) {
            image = first_.clone();
        } else if (capture_count_ % 2 == 0) {
            image = first_.clone();
        } else {
            image = second_.clone();
        }
        return true;
    }

    bool swipe(const IntPoint&, const IntPoint&, int, std::string&) override
    {
        return true;
    }

private:
    cv::Mat first_;
    cv::Mat second_;
    std::size_t capture_count_ = 0;
};

class SlowController final : public ControllerPort {
public:
    SlowController(cv::Mat initial, cv::Mat stable)
        : initial_(std::move(initial))
        , stable_(std::move(stable))
    {
    }

    bool capture(cv::Mat& image, std::string&) override
    {
        entered.store(true);
        if (capture_count_ == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        image = (capture_count_++ == 0 ? initial_ : stable_).clone();
        return true;
    }

    bool swipe(const IntPoint&, const IntPoint&, int, std::string&) override
    {
        return true;
    }

    std::atomic_bool entered = false;

private:
    cv::Mat initial_;
    cv::Mat stable_;
    std::size_t capture_count_ = 0;
};

void test_single_cycle_and_structured_log()
{
    const auto log_directory = unique_directory("sgdbz-2048-cycle-");
    auto runtime = runtime_at(log_directory);
    runtime->set_solver_for_testing(deterministic_left_solver);
    ReplayControllerPort controller({ image("2048.jpg"), image("2048_1.jpg"), image("2048_1.jpg") });

    const auto result = runtime->run_cycle(1, controller);
    assert(result.callback_success);
    assert(result.reason == "cycle_complete");
    assert(controller.swipes().size() == 1);
    assert(runtime->configuration().swipe_safe_area.contains(controller.swipes()[0].start));
    assert(runtime->configuration().swipe_safe_area.contains(controller.swipes()[0].end));

    const auto events = read_all(log_directory / "agent-events.jsonl");
    assert(events.find("\"run_id\":\"run-") != std::string::npos);
    assert(events.find("\"cycle\":1") != std::string::npos);
    assert(events.find("\"matrix\":[0,0,0,0,0,0,1,2,1,1,4,4,1,4,1,9]") != std::string::npos);
    assert(events.find("\"event\":\"solver\"") != std::string::npos);
    assert(events.find("\"event\":\"swipe\"") != std::string::npos);
    assert(events.find("\"event\":\"stability\"") != std::string::npos);
}

void test_busy_task_is_rejected()
{
    const auto log_directory = unique_directory("sgdbz-2048-busy-");
    auto runtime = runtime_at(log_directory);
    runtime->set_solver_for_testing(deterministic_left_solver);
    SlowController slow(image("2048.jpg"), image("2048_1.jpg"));
    ReplayControllerPort second({ image("2048.jpg"), image("2048_1.jpg"), image("2048_1.jpg") });

    auto first = std::async(std::launch::async, [&] { return runtime->run_cycle(100, slow); });
    while (!slow.entered.load()) {
        std::this_thread::yield();
    }
    const auto busy = runtime->run_cycle(200, second);
    assert(busy.busy);
    assert(!busy.callback_success);
    assert(busy.reason == "busy");
    const auto first_result = first.get();
    assert(first_result.callback_success);

    const auto events = read_all(log_directory / "agent-events.jsonl");
    assert(events.find("\"event\":\"busy\"") != std::string::npos);
}

void test_faults_stop_and_save_screenshot()
{
    {
        const auto log_directory = unique_directory("sgdbz-2048-swipe-failure-");
        auto runtime = runtime_at(log_directory);
        runtime->set_solver_for_testing(deterministic_left_solver);
        FailingSwipeController controller(image("2048.jpg"));
        const auto result = runtime->run_cycle(1, controller);
        assert(!result.callback_success);
        assert(result.reason == "swipe_failed");
        assert(std::filesystem::exists(log_directory / "failures"));
    }

    {
        const auto log_directory = unique_directory("sgdbz-2048-stability-screenshot-failure-");
        auto runtime = runtime_at(log_directory);
        runtime->set_solver_for_testing(deterministic_left_solver);
        FailingStabilityCaptureController controller(image("2048.jpg"));
        const auto result = runtime->run_cycle(1, controller);
        assert(!result.callback_success);
        assert(result.reason == "stability_screenshot_failed");
        assert(std::filesystem::exists(log_directory / "failures"));
    }

    {
        const auto log_directory = unique_directory("sgdbz-2048-stability-failure-");
        auto runtime = runtime_at(log_directory);
        runtime->set_solver_for_testing(deterministic_left_solver);
        AlternatingController controller(image("2048.jpg"), image("2048_1.jpg"));
        const auto result = runtime->run_cycle(1, controller);
        assert(!result.callback_success);
        assert(result.reason == "stability_timeout");
        const auto events = read_all(log_directory / "agent-events.jsonl");
        assert(events.find("\"reason\":\"stability_timeout\"") != std::string::npos);
    }
}

void test_game_over_is_normal_stop()
{
    const auto log_directory = unique_directory("sgdbz-2048-game-over-");
    auto runtime = runtime_at(log_directory);
    runtime->set_solver_for_testing([](const BoardState&, std::string*) {
        return std::optional<SolveResult>(SolveResult {});
    });
    ReplayControllerPort controller({ image("2048_2.jpg") });

    const auto result = runtime->run_cycle(1, controller);
    assert(result.callback_success);
    assert(result.game_over);
    assert(result.reason == "game_over");
    assert(controller.swipes().empty());
    const auto events = read_all(log_directory / "agent-events.jsonl");
    assert(events.find("\"reason\":\"game_over\"") != std::string::npos);
}

void test_invalid_startup_is_hard_failure()
{
    const auto log_directory = unique_directory("sgdbz-2048-startup-failure-");
    auto runtime = std::make_unique<AgentRuntime>();
    auto invalid = configuration();
    invalid.swipe_safe_area = {};
    std::string error;
    assert(!runtime->initialize(std::move(invalid), log_directory, &error));
    assert(!runtime->ready());
    assert(error.find("swipe_safe_area") != std::string::npos);

    auto missing_templates = std::make_unique<AgentRuntime>();
    auto missing_template_configuration = configuration();
    missing_template_configuration.level_template_dir = unique_directory("sgdbz-2048-missing-templates-");
    error.clear();
    assert(!missing_templates->initialize(std::move(missing_template_configuration), log_directory, &error));
    assert(!missing_templates->ready());
    assert(error.find("level template directory does not exist") != std::string::npos);
}

void test_soft_timeout_drops_move()
{
    const auto log_directory = unique_directory("sgdbz-2048-soft-timeout-");
    auto runtime = std::make_unique<AgentRuntime>();
    auto config = configuration();
    config.solver_timeout_ms = 1;
    std::string error;
    assert(runtime->initialize(std::move(config), log_directory, &error));
    runtime->set_solver_for_testing([](const BoardState&, std::string*) -> std::optional<SolveResult> {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        SolveResult result;
        result.has_move = true;
        result.direction = Direction::Left;
        return result;
    });
    ReplayControllerPort controller({ image("2048.jpg") });
    const auto result = runtime->run_cycle(1, controller);
    assert(!result.callback_success);
    assert(result.reason == "solver_timeout");
    assert(controller.swipes().empty());
}

void test_invalid_direction_stops_without_swipe()
{
    const auto log_directory = unique_directory("sgdbz-2048-invalid-direction-");
    auto runtime = runtime_at(log_directory);
    runtime->set_solver_for_testing([](const BoardState&, std::string*) {
        SolveResult result;
        result.has_move = true;
        result.direction = static_cast<Direction>(99);
        return std::optional<SolveResult>(result);
    });
    ReplayControllerPort controller({ image("2048.jpg") });

    const auto result = runtime->run_cycle(1, controller);
    assert(!result.callback_success);
    assert(result.reason == "invalid_direction");
    assert(controller.swipes().empty());
    const auto events = read_all(log_directory / "agent-events.jsonl");
    assert(events.find("invalid solver direction") != std::string::npos);
    assert(events.find("\"reason\":\"invalid_direction\"") != std::string::npos);
}

void test_same_task_can_continue_after_stable_cycle()
{
    const auto log_directory = unique_directory("sgdbz-2048-multi-cycle-");
    auto runtime = runtime_at(log_directory);
    runtime->set_solver_for_testing(deterministic_left_solver);
    ReplayControllerPort controller({
        image("2048.jpg"), image("2048_1.jpg"), image("2048_1.jpg"),
        image("2048.jpg"), image("2048_1.jpg"), image("2048_1.jpg") });

    const auto first = runtime->run_cycle(1, controller);
    const auto second = runtime->run_cycle(1, controller);
    assert(first.callback_success && first.reason == "cycle_complete");
    assert(second.callback_success && second.reason == "cycle_complete");
    assert(controller.swipes().size() == 2);
}

void test_all_scaled_swipe_directions_stay_inside_safe_area()
{
    const std::array<Direction, 4> directions {
        Direction::Up, Direction::Down, Direction::Left, Direction::Right,
    };
    for (const auto direction : directions) {
        const auto log_directory = unique_directory("sgdbz-2048-direction-");
        auto runtime = runtime_at(log_directory);
        runtime->set_solver_for_testing([direction](const BoardState&, std::string*) {
            SolveResult result;
            result.has_move = true;
            result.direction = direction;
            return std::optional<SolveResult>(result);
        });
        ReplayControllerPort controller({
            scaled_image("2048.jpg"), scaled_image("2048_1.jpg"), scaled_image("2048_1.jpg") });

        const auto result = runtime->run_cycle(1, controller);
        assert(result.callback_success);
        assert(controller.swipes().size() == 1);
        const auto& swipe = controller.swipes().front();
        const auto& base_safe_area = runtime->configuration().swipe_safe_area;
        const IntRect scaled_safe_area {
            static_cast<int>(std::floor(base_safe_area.x * (720.0 / 1080.0))),
            static_cast<int>(std::floor(base_safe_area.y * (1600.0 / 2400.0))),
            static_cast<int>(std::ceil((base_safe_area.x + base_safe_area.width) * (720.0 / 1080.0)))
                - static_cast<int>(std::floor(base_safe_area.x * (720.0 / 1080.0))),
            static_cast<int>(std::ceil((base_safe_area.y + base_safe_area.height) * (1600.0 / 2400.0)))
                - static_cast<int>(std::floor(base_safe_area.y * (1600.0 / 2400.0))),
        };
        assert(scaled_segment_is_inside(swipe.start, swipe.end, scaled_safe_area));
        assert(swipe.duration_ms == runtime->configuration().swipe_duration_ms);
        switch (direction) {
        case Direction::Up:
            assert(swipe.end.y < swipe.start.y);
            break;
        case Direction::Down:
            assert(swipe.end.y > swipe.start.y);
            break;
        case Direction::Left:
            assert(swipe.end.x < swipe.start.x);
            break;
        case Direction::Right:
            assert(swipe.end.x > swipe.start.x);
            break;
        }
    }
}

} // namespace

int main()
{
    test_single_cycle_and_structured_log();
    test_busy_task_is_rejected();
    test_faults_stop_and_save_screenshot();
    test_game_over_is_normal_stop();
    test_invalid_startup_is_hard_failure();
    test_soft_timeout_drops_move();
    test_invalid_direction_stops_without_swipe();
    test_same_task_can_continue_after_stable_cycle();
    test_all_scaled_swipe_directions_stay_inside_safe_area();
    std::cout << "runtime_tests: passed\n";
}
