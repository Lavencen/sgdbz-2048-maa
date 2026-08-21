#include "solver_adapter.h"

#include <cassert>
#include <iostream>

using sgdbz2048::BoardState;
using sgdbz2048::Direction;
using sgdbz2048::SolverAdapter;

namespace {

void test_rank_encoding()
{
    BoardState board;
    board.cells[0] = 1;
    board.cells[1] = 11;

    std::uint64_t encoded = 0;
    std::string error;
    assert(SolverAdapter::to_solver_board(board, encoded, &error));
    assert(encoded == ((std::uint64_t { 1 }) | (std::uint64_t { 11 } << 4)));
}

void test_invalid_rank_is_rejected()
{
    BoardState board;
    board.cells[0] = 16;
    std::uint64_t encoded = 0;
    std::string error;
    assert(!SolverAdapter::to_solver_board(board, encoded, &error));
    assert(error.find("4-bit") != std::string::npos);
}

void test_direction_mapping()
{
    assert(SolverAdapter::direction_from_solver_move(0) == Direction::Up);
    assert(SolverAdapter::direction_from_solver_move(1) == Direction::Down);
    assert(SolverAdapter::direction_from_solver_move(2) == Direction::Left);
    assert(SolverAdapter::direction_from_solver_move(3) == Direction::Right);
    assert(!SolverAdapter::direction_from_solver_move(-1));
}

void test_game_over_is_normal_result()
{
    BoardState board;
    board.cells = { 1, 2, 1, 2, 2, 1, 2, 1, 1, 2, 1, 2, 2, 1, 2, 1 };
    SolverAdapter adapter;
    std::string error;
    const auto result = adapter.solve(board, &error);
    assert(result);
    assert(!result->has_move);
    assert(error.empty());
}

void test_solver_returns_a_legal_move()
{
    BoardState board;
    board.cells[0] = 1;
    SolverAdapter adapter;
    const auto result = adapter.solve(board);
    assert(result);
    assert(result->has_move);
}

} // namespace

int main()
{
    test_rank_encoding();
    test_invalid_rank_is_rejected();
    test_direction_mapping();
    test_game_over_is_normal_result();
    test_solver_returns_a_legal_move();
    std::cout << "solver_adapter_tests: passed\n";
}
