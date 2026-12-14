#pragma once
#include "ChessPosition.h"
#include <algorithm>
#include <chrono>

namespace chess {
struct Move {
  int from = -1;
  int to = -1;
};

inline int evaluate(const Position& p) {
  constexpr int values[] = {0, 100, 320, 330, 500, 900, 0};
  int score = 0;
  for (int i = 0; i < 64; ++i) {
    const int piece = p.board[i];
    if (!piece) continue;
    const int type = std::abs(piece);
    const int centrality = 14 - std::abs(2 * (i % 8) - 7) - std::abs(2 * (i / 8) - 7);
    score += (piece > 0 ? 1 : -1) * (values[type] + (type != King ? centrality : 0));
  }
  return score;
}

class Search {
 public:
  using Clock = std::chrono::steady_clock;

  explicit Search(int milliseconds) : deadline(Clock::now() + std::chrono::milliseconds(milliseconds)) {}

  Move choose(const Position& position, int maxDepth) {
    Move best;
    for (int depth = 1; depth <= maxDepth; ++depth) {
      const Move previous = best;
      Move candidate;
      int alpha = -100000;
      for (int pass = 0; pass < 3 && !stopped; ++pass) {
        for (int a = 0; a < 64 && !stopped; ++a) {
          if (position.board[a] * position.turn <= 0) continue;
          for (int b = 0; b < 64 && !stopped; ++b) {
            const bool preferred = a == previous.from && b == previous.to;
            if (pass != (preferred ? 0 : tactical(position, a, b) ? 1 : 2)) continue;
            if (!position.legal(a, b)) continue;
            if (best.from < 0 && depth == 1) best = {a, b};
            Position next = position;
            next.apply(a, b);
            const int score = -search(next, depth - 1, 3, 1, -100000, -alpha);
            if (score > alpha) {
              alpha = score;
              candidate = {a, b};
            }
          }
        }
      }
      if (stopped || candidate.from < 0) break;
      best = candidate;
      if (alpha > 89000) break;
    }
    return best;
  }

 private:
  Clock::time_point deadline;
  bool stopped = false;

  static bool tactical(const Position& p, int a, int b) {
    return p.board[b] * p.turn < 0 ||
           (std::abs(p.board[a]) == Pawn && (b == p.ep || b < 8 || b >= 56));
  }

  int search(const Position& p, int depth, int extensions, int ply, int alpha, int beta) {
    if (Clock::now() >= deadline) {
      stopped = true;
      return 0;
    }

    const bool checked = p.check(p.turn);
    const bool quietSearch = depth == 0;
    const bool capturesOnly = quietSearch && !checked;
    const bool canExtend = !quietSearch || extensions > 0;
    int best = capturesOnly ? evaluate(p) * p.turn : -100000;
    bool found = false;
    for (int pass = 0; pass < 2; ++pass) {
      for (int a = 0; a < 64; ++a) {
        if (p.board[a] * p.turn <= 0) continue;
        for (int b = 0; b < 64; ++b) {
          if (tactical(p, a, b) != (pass == 0) || !p.legal(a, b)) continue;
          // Confirm that the position is not stalemate before using a static score.
          if (capturesOnly && (pass == 1 || !canExtend || best >= beta)) return best;
          if (!canExtend) return evaluate(p) * p.turn;
          found = true;
          Position next = p;
          next.apply(a, b);
          if (capturesOnly) alpha = std::max(alpha, best);
          const int score = -search(next, std::max(0, depth - 1), extensions - (quietSearch ? 1 : 0),
                                    ply + 1, -beta, -alpha);
          if (stopped) return 0;
          best = std::max(best, score);
          alpha = std::max(alpha, best);
          if (alpha >= beta) return best;
        }
      }
    }
    if (found) return best;
    return checked ? -90000 + ply : 0;
  }
};

inline Move chooseMove(const Position& position, int difficulty) {
  constexpr int budgets[] = {120, 450, 1000};
  difficulty = std::clamp(difficulty, 1, 3);
  return Search(budgets[difficulty - 1]).choose(position, difficulty == 1 ? 1 : difficulty + 1);
}
}  // namespace chess
