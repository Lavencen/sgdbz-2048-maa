#pragma once

#include "board_state.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace sgdbz2048 {

struct SolverDiagnostics {
    std::array<float, 4> move_scores {};
    std::array<std::uint64_t, 4> moves_evaluated {};
    std::array<std::int32_t, 4> cache_hits {};
    std::array<std::int32_t, 4> max_depth {};
    double elapsed_ms = 0;
};

struct SolveResult {
    bool has_move = false;
    Direction direction = Direction::Up;
    SolverDiagnostics diagnostics;
};

class SolverAdapter final {
public:
    SolverAdapter();

    [[nodiscard]] std::optional<SolveResult> solve(const BoardState& board, std::string* error = nullptr) const;

    [[nodiscard]] static bool initialize(std::string* error = nullptr);
    [[nodiscard]] static bool to_solver_board(const BoardState& board, std::uint64_t& output, std::string* error = nullptr);
    [[nodiscard]] static std::optional<Direction> direction_from_solver_move(int move);
};

} // namespace sgdbz2048
