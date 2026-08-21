#include "solver_adapter.h"

#include "2048.h"

#include <chrono>
#include <mutex>

namespace sgdbz2048 {
namespace {

std::once_flag g_tables_once;
bool g_tables_initialized = false;

bool initialize_tables(std::string* error)
{
    std::call_once(g_tables_once, [] {
        init_tables();
        g_tables_initialized = true;
    });
    if (!g_tables_initialized && error) {
        *error = "2048-ai lookup tables were not initialized";
    }
    return g_tables_initialized;
}

} // namespace

SolverAdapter::SolverAdapter()
{
    (void)initialize();
}

bool SolverAdapter::initialize(std::string* error)
{
    return initialize_tables(error);
}

bool SolverAdapter::to_solver_board(const BoardState& board, std::uint64_t& output, std::string* error)
{
    if (!board.is_valid()) {
        if (error) {
            *error = "board contains a rank outside the 4-bit solver range 0..15";
        }
        return false;
    }

    output = 0;
    for (std::size_t index = 0; index < board.cells.size(); ++index) {
        // The game level is already the 2048-ai rank. Do not convert it to 2^n.
        output |= static_cast<std::uint64_t>(board.cells[index]) << (index * 4);
    }
    return true;
}

std::optional<Direction> SolverAdapter::direction_from_solver_move(int move)
{
    switch (move) {
    case 0:
        return Direction::Up;
    case 1:
        return Direction::Down;
    case 2:
        return Direction::Left;
    case 3:
        return Direction::Right;
    default:
        return std::nullopt;
    }
}

std::optional<SolveResult> SolverAdapter::solve(const BoardState& board, std::string* error) const
{
    if (!initialize_tables(error)) {
        return std::nullopt;
    }

    std::uint64_t solver_board = 0;
    if (!to_solver_board(board, solver_board, error)) {
        return std::nullopt;
    }

    solver_diagnostics_t raw_diagnostics {};
    const auto started = std::chrono::steady_clock::now();
    const int move = find_best_move_silent(solver_board, &raw_diagnostics);
    const auto finished = std::chrono::steady_clock::now();

    SolveResult result;
    result.diagnostics.elapsed_ms = std::chrono::duration<double, std::milli>(finished - started).count();
    for (std::size_t index = 0; index < result.diagnostics.move_scores.size(); ++index) {
        result.diagnostics.move_scores[index] = raw_diagnostics.move_scores[index];
        result.diagnostics.moves_evaluated[index] = raw_diagnostics.moves_evaled[index];
        result.diagnostics.cache_hits[index] = raw_diagnostics.cache_hits[index];
        result.diagnostics.max_depth[index] = raw_diagnostics.max_depth[index];
    }

    if (move == -1) {
        result.has_move = false;
        return result;
    }

    const auto direction = direction_from_solver_move(move);
    if (!direction) {
        if (error) {
            *error = "2048-ai returned an invalid direction code";
        }
        return std::nullopt;
    }

    result.has_move = true;
    result.direction = *direction;
    return result;
}

} // namespace sgdbz2048
