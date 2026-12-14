#pragma once
#include <array>
#include <cstdlib>

namespace chess {
enum Piece { Pawn = 1, Knight, Bishop, Rook, Queen, King };

struct Position {
  std::array<int, 64> board{
      -Rook,-Knight,-Bishop,-Queen,-King,-Bishop,-Knight,-Rook,
      -Pawn,-Pawn,-Pawn,-Pawn,-Pawn,-Pawn,-Pawn,-Pawn,
      0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,
      0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,
      Pawn,Pawn,Pawn,Pawn,Pawn,Pawn,Pawn,Pawn,
      Rook,Knight,Bishop,Queen,King,Bishop,Knight,Rook};
  int turn = 1;
  int ep = -1;
  unsigned rights = 15;

  bool attacks(int a, int b) const {
    if (a == b || !board[a]) return false;
    const int x = b % 8 - a % 8, y = b / 8 - a / 8;
    const int dx = std::abs(x), dy = std::abs(y);
    switch (std::abs(board[a])) {
      case Pawn: return dx == 1 && y == (board[a] > 0 ? -1 : 1);
      case Knight: return dx * dy == 2;
      case King: return dx <= 1 && dy <= 1;
      case Bishop: if (dx != dy) return false; break;
      case Rook: if (dx && dy) return false; break;
      case Queen: if (dx && dy && dx != dy) return false; break;
      default: return false;
    }
    const int step = (x > 0) - (x < 0) + 8 * ((y > 0) - (y < 0));
    for (int i = a + step; i != b; i += step) {
      if (board[i]) return false;
    }
    return true;
  }

  bool attacked(int square, int side) const {
    for (int i = 0; i < 64; ++i) {
      if (board[i] * side > 0 && attacks(i, square)) return true;
    }
    return false;
  }

  bool check(int side) const {
    for (int i = 0; i < 64; ++i) {
      if (board[i] == King * side) return attacked(i, -side);
    }
    return true;
  }

  bool legal(int a, int b) const {
    if (a < 0 || a >= 64 || b < 0 || b >= 64 || a == b ||
        board[a] * turn <= 0 || board[b] * turn > 0 || std::abs(board[b]) == King) return false;

    const int type = std::abs(board[a]);
    if (type == Pawn) {
      const int y = b / 8 - a / 8;
      if (a % 8 == b % 8 && !board[b]) {
        const bool doubleStep = a / 8 == (turn == 1 ? 6 : 1) && y == -2 * turn && !board[a - 8 * turn];
        if (y != -turn && !doubleStep) return false;
      } else if (!attacks(a, b) || (!board[b] && b != ep)) {
        return false;
      }
    } else if (type == King && a == (turn == 1 ? 60 : 4) && a / 8 == b / 8 && std::abs(a - b) == 2) {
      const bool kingSide = b > a;
      const unsigned bit = (kingSide ? 1u : 2u) << (turn == 1 ? 0 : 2);
      const int rook = a + (kingSide ? 3 : -4);
      const int next = a + (kingSide ? 1 : -1);
      if (!(rights & bit) || board[rook] != turn * Rook || board[next] || board[b] ||
          (!kingSide && board[a - 3]) || check(turn)) return false;
      Position transit = *this;
      transit.board[next] = transit.board[a];
      transit.board[a] = 0;
      if (transit.check(turn)) return false;
    } else if (!attacks(a, b)) {
      return false;
    }

    Position next = *this;
    next.apply(a, b);
    return !next.check(turn);
  }

  void apply(int a, int b, Piece promotion = Queen) {
    const int piece = board[a], type = std::abs(piece);
    if (type == Pawn && b == ep && !board[b]) board[b + 8 * turn] = 0;
    ep = type == Pawn && std::abs(a - b) == 16 ? (a + b) / 2 : -1;
    if (type == King) {
      rights &= ~(3u << (turn == 1 ? 0 : 2));
      if (std::abs(a - b) == 2) {
        const int rook = a + (b > a ? 3 : -4);
        board[(a + b) / 2] = board[rook];
        board[rook] = 0;
      }
    }
    constexpr int corners[] = {63, 56, 7, 0};
    for (unsigned i = 0; i < 4; ++i) {
      if (a == corners[i] || b == corners[i]) rights &= ~(1u << i);
    }
    board[a] = 0;
    board[b] = type == Pawn && (b < 8 || b >= 56) ? turn * promotion : piece;
    turn = -turn;
  }

  bool hasMove() const {
    for (int a = 0; a < 64; ++a) {
      if (board[a] * turn <= 0) continue;
      for (int b = 0; b < 64; ++b) {
        if (legal(a, b)) return true;
      }
    }
    return false;
  }
};
}  // namespace chess
