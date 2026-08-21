#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace sgdbz2048 {

constexpr std::size_t kBoardCellCount = 16;
constexpr std::uint8_t kMaxSolverRank = 15;

struct BoardState {
    std::array<std::uint8_t, kBoardCellCount> cells {};

    [[nodiscard]] std::uint8_t at(std::size_t row, std::size_t column) const;
    [[nodiscard]] bool is_valid() const;
    [[nodiscard]] std::string to_json_array() const;

    friend bool operator==(const BoardState&, const BoardState&) = default;
};

enum class Direction {
    Up,
    Down,
    Left,
    Right,
};

[[nodiscard]] const char* direction_name(Direction direction);
[[nodiscard]] std::string board_to_json(const BoardState& board);

} // namespace sgdbz2048
