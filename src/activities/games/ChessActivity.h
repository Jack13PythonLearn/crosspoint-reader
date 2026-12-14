#pragma once

#include "activities/Activity.h"

class ChessActivity final : public Activity {
 public:
  ChessActivity(GfxRenderer& renderer, MappedInputManager& input) : Activity("Chess", renderer, input) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  enum class Screen { Menu, Setup, Board, Stats, Replace };
  Screen screen = Screen::Menu;
  bool nextBotGame = true;
  int selected = -1;
  int promotionTarget = -1;

  void startGame();
  void playMove(int from, int to, int promotion);
  void checkResult();
};
