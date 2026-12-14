#include "ChessActivity.h"

#include <ArduinoJson.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <HalDisplay.h>

#include <algorithm>
#include <cstdio>

#include "ChessBot.h"
#include "ChessPieces.h"
#include "MappedInputManager.h"
#include "fontIds.h"

namespace {
constexpr int boardTop = 124;
constexpr int rowTop = 124;
constexpr int rowStep = 72;
constexpr int buttonHeight = 54;
constexpr int setupStep = 99;
constexpr chess::Piece promotions[] = {chess::Queen, chess::Rook, chess::Bishop, chess::Knight};

struct Session {
  chess::Position board;
  bool started = false;
  bool finished = false;
  bool vsBot = true;
  int human = 1;
  int playerColor = 1;
  int difficulty = 2;
  bool hints = true;
  bool showCaptures = true;
  bool dark = false;
  int captures[2]{};
  unsigned wins = 0, losses = 0, draws = 0, localGames = 0;
};

Session game;
bool storageError = false;
constexpr char savePath[] = "/.crosspoint/chess.json";
constexpr char tempPath[] = "/.crosspoint/chess.tmp";
constexpr char backupPath[] = "/.crosspoint/chess.bak";

bool readGame(const char* path) {
  HalFile file;
  if (!Storage.openFileForRead("CHESS", path, file) || file.size() > 4096) return false;
  JsonDocument doc;
  auto readByte = [&file] { return file.read(); };
  struct Reader {
    decltype(readByte)& next;
    int read() { return next(); }
    size_t readBytes(char* buffer, size_t count) {
      size_t i = 0;
      for (; i < count; ++i) {
        const int c = next();
        if (c < 0) break;
        buffer[i] = static_cast<char>(c);
      }
      return i;
    }
  } reader{readByte};
  if (deserializeJson(doc, reader) || doc["version"] != 1) return false;
  const auto squares = doc["board"].as<JsonArrayConst>();
  if (squares.size() != 64) return false;

  Session loaded;
  int i = 0, whiteKings = 0, blackKings = 0;
  for (auto value : squares) {
    if (!value.is<int>()) return false;
    const int piece = value.as<int>();
    if (piece < -chess::King || piece > chess::King) return false;
    whiteKings += piece == chess::King;
    blackKings += piece == -chess::King;
    loaded.board.board[i++] = piece;
  }
  loaded.board.turn = doc["turn"] | 0;
  loaded.board.ep = doc["ep"] | -2;
  loaded.board.rights = doc["rights"] | 16u;
  loaded.human = doc["human"] | 0;
  loaded.playerColor = doc["color"] | 0;
  loaded.difficulty = doc["level"] | 0;
  if (whiteKings != 1 || blackKings != 1 || std::abs(loaded.board.turn) != 1 ||
      (loaded.board.ep != -1 && (loaded.board.ep < 16 || loaded.board.ep >= 48)) ||
      loaded.board.rights > 15 || std::abs(loaded.human) != 1 ||
      std::abs(loaded.playerColor) != 1 || loaded.difficulty < 1 || loaded.difficulty > 3) return false;

  loaded.started = doc["started"] | false;
  loaded.finished = doc["finished"] | false;
  loaded.vsBot = doc["bot"] | true;
  loaded.hints = doc["hints"] | true;
  loaded.showCaptures = doc["showCaptures"] | true;
  loaded.dark = doc["dark"] | false;
  loaded.captures[0] = std::clamp(doc["whiteTakes"] | 0, 0, 15);
  loaded.captures[1] = std::clamp(doc["blackTakes"] | 0, 0, 15);
  loaded.wins = doc["wins"] | 0u;
  loaded.losses = doc["losses"] | 0u;
  loaded.draws = doc["draws"] | 0u;
  loaded.localGames = doc["localGames"] | 0u;
  game = loaded;
  return true;
}

bool writeGame() {
  JsonDocument doc;
  doc["version"] = 1;
  auto squares = doc["board"].to<JsonArray>();
  for (int piece : game.board.board) squares.add(piece);
  doc["turn"] = game.board.turn;
  doc["ep"] = game.board.ep;
  doc["rights"] = game.board.rights;
  doc["human"] = game.human;
  doc["color"] = game.playerColor;
  doc["level"] = game.difficulty;
  doc["started"] = game.started;
  doc["finished"] = game.finished;
  doc["bot"] = game.vsBot;
  doc["hints"] = game.hints;
  doc["showCaptures"] = game.showCaptures;
  doc["dark"] = game.dark;
  doc["whiteTakes"] = game.captures[0];
  doc["blackTakes"] = game.captures[1];
  doc["wins"] = game.wins;
  doc["losses"] = game.losses;
  doc["draws"] = game.draws;
  doc["localGames"] = game.localGames;
  if (doc.overflowed()) return false;

  HalFile file;
  if (!Storage.openFileForWrite("CHESS", tempPath, file)) return false;
  const bool written = serializeJson(doc, file) == measureJson(doc);
  if (!file.close() || !written) return false;
  if (Storage.exists(savePath)) {
    if (Storage.exists(backupPath) && !Storage.remove(backupPath)) return false;
    if (!Storage.rename(savePath, backupPath)) return false;
  }
  return Storage.rename(tempPath, savePath);
}

void saveGame() { storageError = !writeGame(); }

int squareSize(GfxRenderer& renderer) {
  return std::min(renderer.getScreenWidth() - 24, renderer.getScreenHeight() - boardTop - 100) / 8;
}

void text(GfxRenderer& renderer, int x, int y, int width, const char* label, bool black = true) {
  renderer.drawText(UI_12_FONT_ID, x + (width - renderer.getTextWidth(UI_12_FONT_ID, label)) / 2, y, label, black);
}

void button(GfxRenderer& renderer, int x, int y, int w, const char* label, bool active = false) {
  if (active) renderer.fillRect(x + 3, y, w - 6, buttonHeight);
  else renderer.drawRect(x + 3, y, w - 6, buttonHeight);
  text(renderer, x, y + 17, w, label, !active);
}

int rowAt(int y, int start = rowTop, int step = rowStep) {
  if (y < start || (y - start) % step >= buttonHeight) return -1;
  return (y - start) / step;
}
}  // namespace

void ChessActivity::onEnter() {
  Activity::onEnter();
  static bool loaded = false;
  if (!loaded) {
    const bool primaryExists = Storage.exists(savePath);
    const bool backupExists = Storage.exists(backupPath);
    if (primaryExists || backupExists) storageError = !readGame(savePath) && !readGame(backupPath);
    loaded = true;
  }
  requestUpdate(true);
}

void ChessActivity::checkResult() {
  if (game.finished || game.board.hasMove()) return;
  game.finished = true;
  if (!game.vsBot) ++game.localGames;
  else if (!game.board.check(game.board.turn)) ++game.draws;
  else if (game.board.turn == game.human) ++game.losses;
  else ++game.wins;
}

void ChessActivity::playMove(int from, int to, int promotion) {
  const bool takes = game.board.board[to] ||
                     (std::abs(game.board.board[from]) == chess::Pawn && to == game.board.ep);
  if (takes) ++game.captures[game.board.turn < 0];
  game.board.apply(from, to, static_cast<chess::Piece>(promotion));
  checkResult();
}

void ChessActivity::startGame() {
  game.board = {};
  game.started = true;
  game.finished = false;
  game.vsBot = nextBotGame;
  game.human = game.playerColor;
  game.captures[0] = game.captures[1] = 0;
  selected = promotionTarget = -1;
  screen = Screen::Board;
  if (game.vsBot && game.human < 0) {
    const auto reply = chess::chooseMove(game.board, game.difficulty);
    if (reply.from >= 0) playMove(reply.from, reply.to, chess::Queen);
  }
  saveGame();
}

void ChessActivity::loop() {
  int x = 0, y = 0;
  const bool tap = mappedInput.wasScreenTapped(x, y);
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) || (tap && y < 52 && x < 108)) {
    if (screen == Screen::Menu) {
      finish();
      return;
    }
    RenderLock lock(*this);
    if (promotionTarget >= 0) promotionTarget = -1;
    else screen = Screen::Menu;
    requestUpdate();
    return;
  }
  if (!tap) return;

  RenderLock lock(*this);
  const int width = renderer.getScreenWidth();
  if (x < 0 || x >= width) return;
  const int row = rowAt(y);
  if (screen == Screen::Menu) {
    if (row == 0 && game.started) screen = Screen::Board;
    else if (row == 1 || row == 2) {
      nextBotGame = row == 1;
      if (game.started && !game.finished) screen = Screen::Replace;
      else startGame();
    } else if (row == 3) screen = Screen::Setup;
    else if (row == 4) screen = Screen::Stats;
  } else if (screen == Screen::Replace) {
    if (row == 1) startGame();
    else if (row == 2) screen = Screen::Menu;
  } else if (screen == Screen::Setup) {
    switch (rowAt(y, rowTop + 30, setupStep)) {
      case 0: game.playerColor = x < width / 2 ? 1 : -1; break;
      case 1: game.difficulty = x * 3 / width + 1; break;
      case 2: game.hints = x < width / 2; break;
      case 3: game.showCaptures = x < width / 2; break;
      case 4: game.dark = x >= width / 2; break;
      default: return;
    }
    saveGame();
  } else if (screen == Screen::Board && !game.finished) {
    const int size = squareSize(renderer);
    const int left = (width - size * 8) / 2;
    const bool flipped = game.vsBot && game.human < 0;
    int from = -1, to = -1;
    auto promotion = chess::Queen;
    if (promotionTarget >= 0) {
      if (y >= boardTop + size * 8 + 10 && y < boardTop + size * 8 + 10 + buttonHeight) {
        from = selected;
        to = promotionTarget;
        promotion = promotions[x * 4 / width];
      }
    } else if (x >= left && x < left + size * 8 && y >= boardTop && y < boardTop + size * 8) {
      const int cell = (y - boardTop) / size * 8 + (x - left) / size;
      const int target = flipped ? 63 - cell : cell;
      if (game.board.board[target] * game.board.turn > 0) selected = selected == target ? -1 : target;
      else if (game.board.legal(selected, target)) {
        if (std::abs(game.board.board[selected]) == chess::Pawn && (target < 8 || target >= 56)) {
          promotionTarget = target;
        } else {
          from = selected;
          to = target;
        }
      }
    }
    if (from >= 0) {
      playMove(from, to, promotion);
      selected = promotionTarget = -1;
      if (game.vsBot && !game.finished) {
        const auto reply = chess::chooseMove(game.board, game.difficulty);
        if (reply.from >= 0) playMove(reply.from, reply.to, chess::Queen);
      }
      saveGame();
    }
  }
  requestUpdate();
}

void ChessActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const int width = renderer.getScreenWidth();
  text(renderer, 0, 12, 108, screen == Screen::Menu ? "< Выйти" : "< Назад");
  const char* title = screen == Screen::Setup ? "Настройки шахмат" :
                      screen == Screen::Stats ? "Статистика" : "Шахматы";
  text(renderer, 108, 12, width - 108, title);

  if (screen == Screen::Menu) {
    chess::drawPiece(renderer, width / 2 - 28, 53, 56, -chess::Knight);
    const char* labels[] = {game.started ? "Продолжить" : "Нет сохранённой партии",
                            "Играть с ботом", "Играть вдвоём", "Настройки", "Статистика"};
    for (int i = 0; i < 5; ++i) button(renderer, 0, rowTop + i * rowStep, width, labels[i]);
  } else if (screen == Screen::Setup) {
    const char* labels[] = {"Играть за (следующая партия)", "Сложность бота", "Подсветка ходов",
                            "Показывать взятия", "Фон"};
    const char* options[][3] = {{"Белые", "Чёрные"}, {"Лёгкий", "Средний", "Сложный"},
                                 {"Да", "Нет"}, {"Да", "Нет"}, {"Светлый", "Тёмный"}};
    const int selectedOptions[] = {game.playerColor < 0, game.difficulty - 1, !game.hints,
                                    !game.showCaptures, game.dark};
    for (int row = 0; row < 5; ++row) {
      const int y = rowTop + row * setupStep;
      text(renderer, 0, y, width, labels[row]);
      const int count = row == 1 ? 3 : 2;
      for (int i = 0; i < count; ++i) {
        const int x = width * i / count;
        button(renderer, x, y + 30, width * (i + 1) / count - x, options[row][i], selectedOptions[row] == i);
      }
    }
  } else if (screen == Screen::Stats) {
    const char* labels[] = {"Победы над ботом", "Поражения от бота", "Ничьи с ботом", "Партий вдвоём"};
    const unsigned counts[] = {game.wins, game.losses, game.draws, game.localGames};
    for (int i = 0; i < 4; ++i) {
      char label[96];
      snprintf(label, sizeof(label), "%s: %u", labels[i], counts[i]);
      text(renderer, 0, rowTop + i * rowStep, width, label);
    }
    text(renderer, 0, rowTop + 4 * rowStep, width, "Статистика хранится на microSD");
  } else if (screen == Screen::Replace) {
    text(renderer, 0, rowTop, width, "Заменить текущую партию?");
    button(renderer, 0, rowTop + rowStep, width, "Начать новую");
    button(renderer, 0, rowTop + 2 * rowStep, width, "Отмена");
  } else {
    const int size = squareSize(renderer);
    const int left = (width - size * 8) / 2;
    const bool flipped = game.vsBot && game.human < 0;
    const bool checked = game.board.check(game.board.turn);
    const char* status = game.board.turn > 0 ? "Ход белых" : "Ход чёрных";
    if (checked) status = game.board.turn > 0 ? "Шах белым" : "Шах чёрным";
    if (game.finished) {
      status = !checked ? "Пат. Ничья" : game.board.turn > 0 ? "Мат. Чёрные победили" : "Мат. Белые победили";
    }
    text(renderer, 0, 58, width, status);
    if (game.showCaptures) {
      char label[100];
      snprintf(label, sizeof(label), "Взятия: белые %d · чёрные %d", game.captures[0], game.captures[1]);
      text(renderer, 0, 88, width, label);
    }

    for (int cell = 0; cell < 64; ++cell) {
      const int i = flipped ? 63 - cell : cell;
      const int x = left + cell % 8 * size, y = boardTop + cell / 8 * size;
      if ((cell / 8 + cell % 8) % 2) {
        for (int row = 2; row < size - 1; row += 4) {
          for (int col = 2; col < size - 1; col += 4) renderer.drawPixel(x + col, y + row);
        }
      }
      renderer.drawRect(x, y, size, size);
      const int piece = game.board.board[i];
      if (piece) {
        const int pad = size / 9;
        chess::drawPiece(renderer, x + pad, y + pad, size - 2 * pad, game.dark ? -piece : piece);
      }
      if (selected == i) renderer.drawRect(x + 2, y + 2, size - 4, size - 4);
      else if (game.hints && selected >= 0 && game.board.legal(selected, i)) {
        renderer.fillRect(x + size - 7, y + 3, 4, 4);
      }
    }
    const int y = boardTop + size * 8 + 10;
    if (promotionTarget >= 0) {
      constexpr const char* names[] = {"Ферзь", "Ладья", "Слон", "Конь"};
      for (int i = 0; i < 4; ++i) {
        button(renderer, width * i / 4, y, width * (i + 1) / 4 - width * i / 4, names[i]);
      }
    } else {
      text(renderer, 0, y + 12, width, game.vsBot ? "Партия с ботом" : "Партия вдвоём");
    }
  }
  if (storageError) text(renderer, 0, renderer.getScreenHeight() - 28, width, "Ошибка сохранения на microSD");
  if (game.dark) renderer.invertScreen();
  renderer.displayBuffer(HalDisplay::RefreshMode::FAST_REFRESH);
}
