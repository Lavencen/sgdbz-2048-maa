#include "board_state.h"

#include <stdexcept>

namespace sgdbz2048 {

std::uint8_t BoardState::at(std::size_t row, std::size_t column) const
{
    if (row >= 4 || column >= 4) {
        throw std::out_of_range("2048 board coordinate out of range");
    }
    return cells[row * 4 + column];
}

bool BoardState::is_valid() const
{
    for (const auto level : cells) {
        if (level > kMaxSolverRank) {
            return false;
        }
    }
    return true;
}

std::string BoardState::to_json_array() const
{
    return board_to_json(*this);
}

const char* direction_name(Direction direction)
{
    switch (direction) {
    case Direction::Up:
        return "up";
    case Direction::Down:
        return "down";
    case Direction::Left:
        return "left";
    case Direction::Right:
        return "right";
    }
    return "unknown";
}

std::string board_to_json(const BoardState& board)
{
    std::string result = "[";
    for (std::size_t index = 0; index < board.cells.size(); ++index) {
        if (index != 0) {
            result += ',';
        }
        result += std::to_string(board.cells[index]);
    }
    result += ']';
    return result;
}

} // namespace sgdbz2048
