#include "agent_runtime.h"
#include "maa_controller_port.h"

#include <MaaAgentServer/MaaAgentServerAPI.h>
#include <MaaFramework/MaaAPI.h>

#include <opencv2/imgcodecs.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#ifndef SGDBZ_DEFAULT_RESOURCE_ROOT
#define SGDBZ_DEFAULT_RESOURCE_ROOT "resource"
#endif

namespace {

sgdbz2048::AgentRuntime g_runtime;

enum class DebugFault {
    None,
    Swipe,
};

std::atomic<DebugFault> g_debug_fault = DebugFault::None;

class DebugFaultControllerPort final : public sgdbz2048::ControllerPort {
public:
    DebugFaultControllerPort(MaaController* controller, DebugFault fault)
        : delegate_(controller)
        , fault_(fault)
    {
    }

    [[nodiscard]] bool capture(cv::Mat& image, std::string& error) override
    {
        return delegate_.capture(image, error);
    }

    [[nodiscard]] bool swipe(
        const sgdbz2048::IntPoint& start,
        const sgdbz2048::IntPoint& end,
        int duration_ms,
        std::string& error) override
    {
        if (fault_ == DebugFault::Swipe) {
            error = "injected Maa Debug Controller swipe failure";
            return false;
        }
        return delegate_.swipe(start, end, duration_ms, error);
    }

private:
    sgdbz2048::MaaControllerPort delegate_;
    DebugFault fault_ = DebugFault::None;
};

std::filesystem::path default_log_directory()
{
    return std::filesystem::path(SGDBZ_DEFAULT_RESOURCE_ROOT).parent_path() / "debug";
}

bool configure_maa_logging(const std::filesystem::path& directory)
{
    const auto path = directory.string();
    if (!MaaGlobalSetOption(MaaGlobalOption_LogDir, const_cast<char*>(path.c_str()), path.size())) {
        return false;
    }
    const MaaLoggingLevel stdout_level = MaaLoggingLevel_Error;
    if (!MaaGlobalSetOption(
            MaaGlobalOption_StdoutLevel,
            const_cast<MaaLoggingLevel*>(&stdout_level),
            sizeof(stdout_level))) {
        return false;
    }
    // MaaAgentServer supports LogDir and StdoutLevel. Failure screenshots are
    // owned by AgentRuntime because the server-side SaveOnError option is not
    // available in an Agent process.
    return true;
}

bool maa_image_to_mat(const MaaImageBuffer* buffer, cv::Mat& image, std::string& error)
{
    if (buffer == nullptr) {
        error = "Maa recognition image is null";
        return false;
    }

    const auto width = MaaImageBufferWidth(buffer);
    const auto height = MaaImageBufferHeight(buffer);
    const auto type = MaaImageBufferType(buffer);
    const auto raw_data = MaaImageBufferGetRawData(buffer);
    if (raw_data != nullptr && width > 0 && height > 0 && type >= 0) {
        image = cv::Mat(height, width, type, raw_data).clone();
    } else {
        const auto encoded = MaaImageBufferGetEncoded(buffer);
        const auto encoded_size = MaaImageBufferGetEncodedSize(buffer);
        if (encoded == nullptr || encoded_size == 0
            || encoded_size > static_cast<MaaSize>(std::numeric_limits<int>::max())) {
            error = "Maa recognition image has no decodable pixels";
            return false;
        }
        image = cv::imdecode(
            cv::Mat(1, static_cast<int>(encoded_size), CV_8UC1, encoded), cv::IMREAD_COLOR);
    }

    if (image.empty()) {
        error = "Maa recognition image could not be decoded";
        return false;
    }
    return true;
}

MaaBool page_gate_callback(
    MaaContext*,
    MaaTaskId task_id,
    const char*,
    const char*,
    const char*,
    const MaaImageBuffer* image_buffer,
    const MaaRect*,
    void*,
    MaaRect* out_box,
    MaaStringBuffer* out_detail)
{
    cv::Mat image;
    std::string image_error;
    if (!maa_image_to_mat(image_buffer, image, image_error)) {
        const auto result = g_runtime.run_screen_gate(static_cast<std::uint64_t>(task_id), image);
        if (out_detail != nullptr) {
            const auto detail = "{\"matched\":false,\"reason\":\""
                + sgdbz2048::EventLogger::escape(image_error) + "\"}";
            MaaStringBufferSet(out_detail, detail.c_str());
        }
        return result.callback_success ? 1 : 0;
    }

    const auto result = g_runtime.run_screen_gate(static_cast<std::uint64_t>(task_id), image);
    if (out_detail != nullptr) {
        const auto detail = "{\"matched\":"
            + std::string(result.callback_success ? "true" : "false")
            + ",\"score\":" + std::to_string(result.score) + ",\"reason\":\""
            + sgdbz2048::EventLogger::escape(result.reason) + "\"}";
        MaaStringBufferSet(out_detail, detail.c_str());
    }
    if (result.callback_success && out_box != nullptr) {
        *out_box = MaaRect { 0, 0, image.cols, image.rows };
    }
    return result.callback_success ? 1 : 0;
}

sgdbz2048::CycleResult run_custom_action(std::uint64_t task_id, MaaContext* context)
{
    if (context == nullptr) {
        return { false, false, false, "context_null" };
    }
    MaaTasker* tasker = MaaContextGetTasker(context);
    if (tasker == nullptr) {
        return { false, false, false, "tasker_null" };
    }
    MaaController* controller = MaaTaskerGetController(tasker);
    DebugFaultControllerPort port(controller, g_debug_fault.load());
    auto result = g_runtime.run_cycle(task_id, port);
    if (result.game_over) {
        MaaTaskerPostStop(tasker);
    }
    return result;
}

MaaBool solve_step_callback(
    MaaContext* context,
    MaaTaskId task_id,
    const char*,
    const char*,
    const char*,
    MaaRecoId,
    const MaaRect*,
    void*)
{
    const auto result = run_custom_action(static_cast<std::uint64_t>(task_id), context);
    return result.callback_success ? 1 : 0;
}

std::vector<cv::Mat> load_replay_frames(const std::filesystem::path& resource_root, std::string& error)
{
    std::vector<cv::Mat> frames;
    for (const auto* filename : { "2048.jpg", "2048_1.jpg", "2048_1.jpg" }) {
        const auto image = cv::imread((resource_root / "image" / filename).string(), cv::IMREAD_COLOR);
        if (image.empty()) {
            error = "could not load replay screenshot: " + std::string(filename);
            return {};
        }
        frames.push_back(image);
    }
    return frames;
}

bool copy_debug_frame(
    const std::filesystem::path& resource_root,
    const std::filesystem::path& directory,
    const char* source_name,
    const char* destination_name,
    std::string& error)
{
    std::error_code filesystem_error;
    std::filesystem::create_directories(directory, filesystem_error);
    if (filesystem_error) {
        error = "could not create Maa Debug Controller replay directory: " + filesystem_error.message();
        return false;
    }
    const auto source = resource_root / "image" / source_name;
    const auto destination = directory / destination_name;
    std::filesystem::copy_file(source, destination, std::filesystem::copy_options::overwrite_existing, filesystem_error);
    if (filesystem_error) {
        error = "could not prepare Maa Debug Controller replay frame: " + filesystem_error.message();
        return false;
    }
    return true;
}

std::string read_text_file(const std::filesystem::path& path)
{
    std::ifstream stream(path);
    return { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
}

int run_debug_controller_replay(
    const std::filesystem::path& resource_root,
    const std::filesystem::path& log_directory)
{
    std::string error;
    std::error_code filesystem_error;
    std::filesystem::create_directories(log_directory, filesystem_error);
    if (filesystem_error) {
        std::cerr << "could not create replay log directory: " << filesystem_error.message() << '\n';
        return 1;
    }
    std::ofstream(log_directory / "agent-events.jsonl", std::ios::out | std::ios::trunc).close();
    if (!configure_maa_logging(log_directory) || !g_runtime.initialize(resource_root, log_directory, &error)) {
        std::cerr << "startup hard failure: " << error << '\n';
        return 2;
    }

    const auto replay_directory = log_directory / "maa-debug-frames";
    std::filesystem::remove_all(replay_directory, filesystem_error);
    if (filesystem_error) {
        std::cerr << "could not reset Maa Debug Controller replay directory: "
                  << filesystem_error.message() << '\n';
        return 3;
    }
    if (!copy_debug_frame(resource_root, replay_directory, "2048.jpg", "01-gate.jpg", error)
        || !copy_debug_frame(resource_root, replay_directory, "2048.jpg", "02-cycle-initial.jpg", error)
        || !copy_debug_frame(resource_root, replay_directory, "2048_1.jpg", "03-cycle-stable-a.jpg", error)
        || !copy_debug_frame(resource_root, replay_directory, "2048_1.jpg", "04-cycle-stable-b.jpg", error)
        || !copy_debug_frame(resource_root, replay_directory, "2048_2.jpg", "05-cycle2-pre.jpg", error)
        || !copy_debug_frame(resource_root, replay_directory, "2048_2.jpg", "06-game-over.jpg", error)) {
        std::cerr << error << '\n';
        return 3;
    }

    auto solve_calls = std::make_shared<std::atomic_int>(0);
    g_runtime.set_solver_for_testing([solve_calls](const sgdbz2048::BoardState&, std::string*) {
        sgdbz2048::SolveResult result;
        if (solve_calls->fetch_add(1) == 0) {
            result.has_move = true;
            result.direction = sgdbz2048::Direction::Left;
        }
        return std::optional<sgdbz2048::SolveResult>(result);
    });

    MaaController* controller = MaaDbgControllerCreate(replay_directory.string().c_str());
    if (controller == nullptr) {
        std::cerr << "Maa Debug Controller creation failed\n";
        return 4;
    }
    MaaResource* resource = MaaResourceCreate();
    MaaTasker* tasker = MaaTaskerCreate();
    if (resource == nullptr || tasker == nullptr) {
        MaaTaskerDestroy(tasker);
        MaaResourceDestroy(resource);
        MaaControllerDestroy(controller);
        std::cerr << "Maa replay object creation failed\n";
        return 5;
    }

    const auto connection_id = MaaControllerPostConnection(controller);
    const auto resource_id = MaaResourcePostBundle(resource, resource_root.string().c_str());
    const bool connected = connection_id != MaaInvalidId
        && MaaControllerWait(controller, connection_id) == MaaStatus_Succeeded;
    const bool loaded = resource_id != MaaInvalidId
        && MaaResourceWait(resource, resource_id) == MaaStatus_Succeeded;
    const bool registered = MaaResourceRegisterCustomRecognition(
            resource, "2048_PageGate", page_gate_callback, nullptr)
        && MaaResourceRegisterCustomAction(resource, "2048_SolveStep", solve_step_callback, nullptr);
    const bool bound = connected && loaded && registered
        && MaaTaskerBindResource(tasker, resource)
        && MaaTaskerBindController(tasker, controller)
        && MaaTaskerInited(tasker);
    if (!bound) {
        MaaTaskerDestroy(tasker);
        MaaResourceDestroy(resource);
        MaaControllerDestroy(controller);
        std::cerr << "Maa Debug Controller replay setup failed\n";
        return 6;
    }

    const auto task_id = MaaTaskerPostTask(tasker, "2048_Main", "{}");
    const auto status = task_id == MaaInvalidId ? MaaStatus_Invalid : MaaTaskerWait(tasker, task_id);

    const auto events = read_text_file(log_directory / "agent-events.jsonl");

    MaaTaskerDestroy(tasker);
    MaaResourceDestroy(resource);
    MaaControllerDestroy(controller);
    // MaaTaskerPostStop clears the active runner before MaaTaskerWait returns;
    // the public status can therefore be Invalid even though Maa's task event
    // stream reports a successful, intentional game-over stop.
    if (status != MaaStatus_Succeeded
        && !(status == MaaStatus_Invalid && events.find("\"reason\":\"game_over\"") != std::string::npos)) {
        std::cerr << "Maa Debug Controller replay failed with status " << status << '\n';
        return 7;
    }

    const std::vector<std::string> required_events {
        "\"event\":\"screen_gate\"",
        "\"event\":\"recognition\"",
        "\"matrix\":[0,0,0,0,0,0,1,2,1,1,4,4,1,4,1,9]",
        "\"event\":\"solver\"",
        "\"direction\":\"left\"",
        "\"event\":\"swipe\"",
        "\"success\":true",
        "\"event\":\"stability\"",
        "\"stable\":true",
        "\"cycle\":2",
        "\"reason\":\"game_over\"",
    };
    for (const auto& required : required_events) {
        if (events.find(required) == std::string::npos) {
            std::cerr << "Maa Debug Controller replay log is missing: " << required << '\n';
            return 8;
        }
    }
    return 0;
}

enum class DebugFaultScenario {
    GateFailure,
    RecognitionAmbiguity,
    InvalidDirection,
    SolverTimeout,
    SwipeFailure,
    StabilityTimeout,
    GameOver,
};

const char* debug_fault_name(DebugFaultScenario scenario)
{
    switch (scenario) {
    case DebugFaultScenario::GateFailure:
        return "gate-failure";
    case DebugFaultScenario::RecognitionAmbiguity:
        return "recognition-ambiguity";
    case DebugFaultScenario::InvalidDirection:
        return "invalid-direction";
    case DebugFaultScenario::SolverTimeout:
        return "solver-timeout";
    case DebugFaultScenario::SwipeFailure:
        return "swipe-failure";
    case DebugFaultScenario::StabilityTimeout:
        return "stability-timeout";
    case DebugFaultScenario::GameOver:
        return "game-over";
    }
    return "unknown";
}

bool prepare_debug_fault_frames(
    const std::filesystem::path& resource_root,
    const std::filesystem::path& replay_directory,
    DebugFaultScenario scenario,
    std::string& error)
{
    std::error_code filesystem_error;
    std::filesystem::remove_all(replay_directory, filesystem_error);
    if (filesystem_error) {
        error = "could not reset Maa Debug Controller fault directory: " + filesystem_error.message();
        return false;
    }
    std::filesystem::create_directories(replay_directory, filesystem_error);
    if (filesystem_error) {
        error = "could not create Maa Debug Controller fault directory: " + filesystem_error.message();
        return false;
    }

    switch (scenario) {
    case DebugFaultScenario::GateFailure: {
        const auto source = cv::imread((resource_root / "image/2048.jpg").string(), cv::IMREAD_COLOR);
        if (source.empty()) {
            error = "could not load gate-failure source frame";
            return false;
        }
        const auto wrong_page = cv::Mat::zeros(source.size(), source.type());
        if (!cv::imwrite((replay_directory / "01-gate-failure.jpg").string(), wrong_page)) {
            error = "could not write gate-failure frame";
            return false;
        }
        return true;
    }
    case DebugFaultScenario::RecognitionAmbiguity:
        if (!copy_debug_frame(resource_root, replay_directory, "2048.jpg", "01-gate.jpg", error)) {
            return false;
        }
        {
            const auto source = cv::imread((resource_root / "image/2048.jpg").string(), cv::IMREAD_COLOR);
            if (source.empty() || !cv::imwrite(
                    (replay_directory / "02-ambiguous.jpg").string(),
                    cv::Mat::zeros(source.size(), source.type()))) {
                error = "could not write recognition-ambiguity frame";
                return false;
            }
        }
        return true;
    case DebugFaultScenario::InvalidDirection:
    case DebugFaultScenario::SolverTimeout:
    case DebugFaultScenario::SwipeFailure:
        return copy_debug_frame(resource_root, replay_directory, "2048.jpg", "01-gate.jpg", error)
            && copy_debug_frame(resource_root, replay_directory, "2048.jpg", "02-cycle.jpg", error);
    case DebugFaultScenario::StabilityTimeout:
        if (!copy_debug_frame(resource_root, replay_directory, "2048.jpg", "01-gate.jpg", error)
            || !copy_debug_frame(resource_root, replay_directory, "2048.jpg", "02-cycle.jpg", error)) {
            return false;
        }
        for (int index = 0; index < 24; ++index) {
            const auto* source = index % 2 == 0 ? "2048_1.jpg" : "2048_2.jpg";
            const auto filename = "stable-" + std::to_string(index) + ".jpg";
            if (!copy_debug_frame(resource_root, replay_directory, source, filename.c_str(), error)) {
                return false;
            }
        }
        return true;
    case DebugFaultScenario::GameOver:
        return copy_debug_frame(resource_root, replay_directory, "2048.jpg", "01-gate.jpg", error)
            && copy_debug_frame(resource_root, replay_directory, "2048_2.jpg", "02-game-over.jpg", error);
    }
    return false;
}

bool has_failure_screenshot(const std::filesystem::path& log_directory)
{
    std::error_code filesystem_error;
    const auto directory = log_directory / "failures";
    if (!std::filesystem::is_directory(directory, filesystem_error) || filesystem_error) {
        return false;
    }
    for (const auto& entry : std::filesystem::directory_iterator(directory, filesystem_error)) {
        if (filesystem_error) {
            return false;
        }
        if (entry.is_regular_file()) {
            return true;
        }
    }
    return false;
}

bool initialize_debug_fault_runtime(
    const std::filesystem::path& resource_root,
    const std::filesystem::path& log_directory,
    DebugFaultScenario scenario,
    std::string& error)
{
    sgdbz2048::RuntimeConfiguration configuration;
    if (!sgdbz2048::RuntimeConfiguration::load_from_file(
            resource_root / "config/2048.json", configuration, &error)) {
        return false;
    }
    if (scenario == DebugFaultScenario::SolverTimeout) {
        configuration.solver_timeout_ms = 1;
    }
    if (scenario == DebugFaultScenario::StabilityTimeout) {
        configuration.min_settle_wait_ms = 0;
        configuration.settle_poll_interval_ms = 1;
        configuration.settle_timeout_ms = 80;
    }
    if (!g_runtime.initialize(std::move(configuration), log_directory, &error)) {
        return false;
    }

    g_debug_fault.store(scenario == DebugFaultScenario::SwipeFailure ? DebugFault::Swipe : DebugFault::None);
    g_runtime.set_solver_for_testing([scenario](const sgdbz2048::BoardState&, std::string*) {
        sgdbz2048::SolveResult result;
        if (scenario == DebugFaultScenario::GameOver) {
            return std::optional<sgdbz2048::SolveResult>(result);
        }
        if (scenario == DebugFaultScenario::InvalidDirection) {
            result.has_move = true;
            result.direction = static_cast<sgdbz2048::Direction>(99);
            return std::optional<sgdbz2048::SolveResult>(result);
        }
        if (scenario == DebugFaultScenario::SolverTimeout) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        result.has_move = true;
        result.direction = sgdbz2048::Direction::Left;
        return std::optional<sgdbz2048::SolveResult>(result);
    });
    return true;
}

int run_debug_fault_scenario(
    const std::filesystem::path& resource_root,
    const std::filesystem::path& output_root,
    DebugFaultScenario scenario)
{
    const auto scenario_name = std::string(debug_fault_name(scenario));
    const auto log_directory = output_root / scenario_name;
    const auto replay_directory = log_directory / "maa-debug-frames";
    std::error_code filesystem_error;
    std::filesystem::remove_all(log_directory, filesystem_error);
    if (filesystem_error) {
        std::cerr << "could not reset fault scenario directory: " << filesystem_error.message() << '\n';
        return 1;
    }
    std::filesystem::create_directories(log_directory, filesystem_error);
    if (filesystem_error) {
        std::cerr << "could not create fault scenario directory: " << filesystem_error.message() << '\n';
        return 1;
    }

    std::string error;
    if (!prepare_debug_fault_frames(resource_root, replay_directory, scenario, error)
        || !configure_maa_logging(log_directory)
        || !initialize_debug_fault_runtime(resource_root, log_directory, scenario, error)) {
        std::cerr << scenario_name << " setup failed: " << error << '\n';
        return 2;
    }

    MaaController* controller = MaaDbgControllerCreate(replay_directory.string().c_str());
    MaaResource* resource = MaaResourceCreate();
    MaaTasker* tasker = MaaTaskerCreate();
    if (controller == nullptr || resource == nullptr || tasker == nullptr) {
        MaaTaskerDestroy(tasker);
        MaaResourceDestroy(resource);
        MaaControllerDestroy(controller);
        std::cerr << scenario_name << " Maa object creation failed\n";
        return 3;
    }

    const auto connection_id = MaaControllerPostConnection(controller);
    const auto resource_id = MaaResourcePostBundle(resource, resource_root.string().c_str());
    const bool connected = connection_id != MaaInvalidId
        && MaaControllerWait(controller, connection_id) == MaaStatus_Succeeded;
    const bool loaded = resource_id != MaaInvalidId
        && MaaResourceWait(resource, resource_id) == MaaStatus_Succeeded;
    const bool registered = MaaResourceRegisterCustomRecognition(
            resource, "2048_PageGate", page_gate_callback, nullptr)
        && MaaResourceRegisterCustomAction(resource, "2048_SolveStep", solve_step_callback, nullptr);
    const bool bound = connected && loaded && registered
        && MaaTaskerBindResource(tasker, resource)
        && MaaTaskerBindController(tasker, controller)
        && MaaTaskerInited(tasker);
    if (!bound) {
        MaaTaskerDestroy(tasker);
        MaaResourceDestroy(resource);
        MaaControllerDestroy(controller);
        std::cerr << scenario_name << " Maa setup failed\n";
        return 4;
    }

    const auto task_id = MaaTaskerPostTask(tasker, "2048_Main", "{}");
    const auto status = task_id == MaaInvalidId ? MaaStatus_Invalid : MaaTaskerWait(tasker, task_id);
    const auto events = read_text_file(log_directory / "agent-events.jsonl");
    MaaTaskerDestroy(tasker);
    MaaResourceDestroy(resource);
    MaaControllerDestroy(controller);
    g_debug_fault.store(DebugFault::None);

    if (task_id == MaaInvalidId || (status != MaaStatus_Succeeded && status != MaaStatus_Invalid)) {
        std::cerr << scenario_name << " Maa task failed with status " << status << '\n';
        return 5;
    }

    const std::string expected_reason = scenario == DebugFaultScenario::GateFailure
        ? "screen_gate_failed"
        : scenario == DebugFaultScenario::RecognitionAmbiguity
        ? "recognition_failed"
        : scenario == DebugFaultScenario::InvalidDirection
        ? "invalid_direction"
        : scenario == DebugFaultScenario::SolverTimeout
        ? "solver_timeout"
        : scenario == DebugFaultScenario::SwipeFailure
        ? "swipe_failed"
        : scenario == DebugFaultScenario::StabilityTimeout
        ? "stability_timeout"
        : "game_over";
    const auto expected_event = "\"reason\":\"" + expected_reason + "\"";
    if (events.find(expected_event) == std::string::npos
        || events.find("\"run_id\":\"run-") == std::string::npos) {
        std::cerr << scenario_name << " log is missing expected termination: " << expected_reason << '\n';
        return 6;
    }
    if (scenario == DebugFaultScenario::InvalidDirection
        && events.find("invalid solver direction") == std::string::npos) {
        std::cerr << scenario_name << " log is missing invalid direction diagnostic\n";
        return 7;
    }
    if (scenario == DebugFaultScenario::SolverTimeout
        && events.find("\"event\":\"swipe\"") != std::string::npos) {
        std::cerr << scenario_name << " unexpectedly attempted a swipe after timeout\n";
        return 8;
    }
    if (scenario == DebugFaultScenario::GameOver
        && events.find("\"event\":\"swipe\"") != std::string::npos) {
        std::cerr << scenario_name << " unexpectedly attempted a swipe after game over\n";
        return 9;
    }
    if (scenario != DebugFaultScenario::GameOver
        && !has_failure_screenshot(log_directory)) {
        std::cerr << scenario_name << " did not preserve a failure screenshot\n";
        return 10;
    }
    return 0;
}

int run_debug_fault_replays(
    const std::filesystem::path& resource_root,
    const std::filesystem::path& output_root)
{
    std::error_code filesystem_error;
    std::filesystem::create_directories(output_root, filesystem_error);
    if (filesystem_error) {
        std::cerr << "could not create fault replay output directory: " << filesystem_error.message() << '\n';
        return 1;
    }

    const std::array scenarios {
        DebugFaultScenario::GateFailure,
        DebugFaultScenario::RecognitionAmbiguity,
        DebugFaultScenario::InvalidDirection,
        DebugFaultScenario::SolverTimeout,
        DebugFaultScenario::SwipeFailure,
        DebugFaultScenario::StabilityTimeout,
        DebugFaultScenario::GameOver,
    };
    for (const auto scenario : scenarios) {
        const auto result = run_debug_fault_scenario(resource_root, output_root, scenario);
        if (result != 0) {
            return result;
        }
    }
    return 0;
}

int run_self_test_replay(const std::filesystem::path& resource_root, const std::filesystem::path& log_directory)
{
    std::string error;
    if (!configure_maa_logging(log_directory) || !g_runtime.initialize(resource_root, log_directory, &error)) {
        std::cerr << "startup hard failure: " << error << '\n';
        return 2;
    }

    const auto first_image = cv::imread((resource_root / "image/2048.jpg").string(), cv::IMREAD_COLOR);
    const auto gate = g_runtime.check_screen_gate(first_image);
    if (!gate.matched) {
        std::cerr << "screen gate replay failed: " << gate.error << '\n';
        return 3;
    }

    auto frames = load_replay_frames(resource_root, error);
    if (frames.empty()) {
        std::cerr << error << '\n';
        return 4;
    }
    sgdbz2048::ReplayControllerPort controller(std::move(frames));
    const auto cycle = g_runtime.run_cycle(1, controller);
    if (!cycle.callback_success || cycle.game_over || controller.swipes().size() != 1) {
        std::cerr << "replay cycle failed: " << cycle.reason << '\n';
        return 5;
    }
    for (const auto& swipe : controller.swipes()) {
        const auto& safe_area = g_runtime.configuration().swipe_safe_area;
        if (!safe_area.contains(swipe.start) || !safe_area.contains(swipe.end)
            || !sgdbz2048::scaled_segment_is_inside(swipe.start, swipe.end, safe_area)) {
            std::cerr << "replay swipe left safe area\n";
            return 6;
        }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc >= 2 && std::string(argv[1]) == "--self-test-debug") {
        const auto resource_root = argc >= 3 ? std::filesystem::path(argv[2])
                                             : std::filesystem::path(SGDBZ_DEFAULT_RESOURCE_ROOT);
        const auto log_directory = argc >= 4 ? std::filesystem::path(argv[3]) : default_log_directory();
        return run_debug_controller_replay(resource_root, log_directory);
    }

    if (argc >= 2 && std::string(argv[1]) == "--self-test-debug-faults") {
        const auto resource_root = argc >= 3 ? std::filesystem::path(argv[2])
                                             : std::filesystem::path(SGDBZ_DEFAULT_RESOURCE_ROOT);
        const auto output_root = argc >= 4 ? std::filesystem::path(argv[3])
                                           : default_log_directory() / "debug-faults";
        return run_debug_fault_replays(resource_root, output_root);
    }

    if (argc >= 2 && std::string(argv[1]) == "--self-test-replay") {
        const auto resource_root = argc >= 3 ? std::filesystem::path(argv[2])
                                             : std::filesystem::path(SGDBZ_DEFAULT_RESOURCE_ROOT);
        const auto log_directory = argc >= 4 ? std::filesystem::path(argv[3]) : default_log_directory();
        return run_self_test_replay(resource_root, log_directory);
    }

    if (argc < 2) {
        return 1;
    }
    const auto resource_root = argc >= 3 ? std::filesystem::path(argv[2])
                                         : std::filesystem::path(SGDBZ_DEFAULT_RESOURCE_ROOT);
    const auto log_directory = default_log_directory();
    if (!configure_maa_logging(log_directory)) {
        return 2;
    }

    std::string error;
    if (!g_runtime.initialize(resource_root, log_directory, &error)) {
        std::cerr << "startup hard failure: " << error << '\n';
        return 3;
    }
    if (!MaaAgentServerRegisterCustomAction("2048_SolveStep", solve_step_callback, nullptr)) {
        return 4;
    }
    if (!MaaAgentServerRegisterCustomRecognition("2048_PageGate", page_gate_callback, nullptr)) {
        return 5;
    }
    if (!MaaAgentServerStartUp(argv[1])) {
        return 6;
    }
    MaaAgentServerJoin();
    MaaAgentServerShutDown();
    return 0;
}
