/*
 * 2048.ino
 *
 * The classic 2048 game played entirely in the Serial Monitor, controlled
 * through RoboReach pilot buttons.
 *
 * Controls (message received from the pilot):
 *   w / forward    slide tiles up
 *   s / backward   slide tiles down
 *   a / left       slide tiles left
 *   d / right      slide tiles right
 *   shift ("down") cycle the render style
 *   space ("up")   restart the game
 *   stop           ignored (sent on button release)
 *
 * Render styles (cycled with the shift button):
 *   0  Unicode box-drawing grid, printed line by line
 *   1  double-ruled border
 *   2  big roomy cells
 *   3  minimalist, no borders
 *   4  over-engineered (ornate banner, bevel cells, column peak gauge, control panel)
 * The ANSI escape code version was dropped because the Arduino IDE
 * Serial Monitor does not support escape codes.
 *
 * The Serial Monitor cannot be cleared, so before every frame we print a
 * burst of blank lines to push the old board out of view. Repeated moves
 * then feel like a screen refresh.
 *
 * Rules recap: after every successful move a new tile (2 or, rarely, 4)
 * appears in a random empty cell. Merging two equal tiles adds their sum
 * to the score. The game is over when no move can change the board.
 */

#include <RoboReach.h>

// --- CONFIGURATION ---
const char *WIFI_SSID = "YourWiFiName";
const char *WIFI_PASSWORD = "YourWiFiPassword";
const char *ROV_TOKEN = "SecretTokenHere"; // from the RoboReach website.

// --- GAME STATE ---
int board[4][4];        // 0 means empty, otherwise the tile value (2, 4, 8...)
long score = 0;
bool gameOver = false;
bool reached2048 = false;  // so the win message is only announced once
const int NUM_STYLES = 4;  // how many render styles exist (0 .. NUM_STYLES - 1)
int renderStyle = 0;       // current style, cycled with "down" (shift button on the pilot page)

// ---------------------------------------------------------------------------
// RENDERING
// ---------------------------------------------------------------------------

// Prints a burst of blank lines so the previous frame scrolls away.
// This is the "clear screen" of the Serial Monitor.
void pushOldFrameAway() {
  Serial.print("\n\n\n\n\n");
  /*for (int i = 0; i < 25; i++) {
    Serial.println();
  }
  */
}

// Formats one tile for printing: the number itself, or "." for an empty
// cell. The buffer must hold at least 8 characters.
const char *cellText(int value, char *buf) {
  if (value == 0) return ".";
  snprintf(buf, 8, "%d", value);
  return buf;
}

// Appends `text` centered in a field of `cols` display columns to `out`,
// filling the rest with the one-column-wide `pad` string. The pad may be a
// multi-byte Unicode block (like ░ or █) because padding is counted by
// characters added, not by byte length.
void appendPaddedText(String &out, const char *text, int cols, const char *pad) {
  int len = strlen(text);
  if (len > cols) len = cols;
  int left = (cols - len) / 2;
  int right = cols - len - left;
  for (int i = 0; i < left; i++) out += pad;
  for (int i = 0; i < len; i++) out += text[i];
  for (int i = 0; i < right; i++) out += pad;
}

// Same as appendPaddedText but takes a tile value and renders it (or "." for
// an empty cell) using the shared cellText() formatting.
void appendPaddedCell(String &out, int value, int cols, const char *pad) {
  char buf[8];
  appendPaddedText(out, cellText(value, buf), cols, pad);
}

// Adds the score header line used at the top of every board.
void appendHeader(String &out) {
  char line[40];
  snprintf(line, sizeof(line), " 2048          SCORE %ld\n", score);
  out += line;
}

// Returns the power-of-two exponent of a tile (2 -> 1, 4 -> 2 ... 2048 -> 11).
// Empty cells return 0.
int levelOf(int value) {
  int level = 0;
  while (value > 1) { value /= 2; level++; }
  return level;
}

// Picks a shading block for a tile so bigger numbers look denser. Used by the
// heatmap style. Empty cells get a plain space.
const char *shadeFor(int value) {
  int level = levelOf(value);
  if (level == 0) return " ";
  if (level <= 2) return "░";
  if (level <= 4) return "▒";
  if (level <= 6) return "▓";
  return "█";
}

// Formats a tile as its exponent label, for example "2^11", or "." if empty.
const char *cellExp(int value, char *buf) {
  if (value == 0) return ".";
  snprintf(buf, 8, "2^%d", levelOf(value));
  return buf;
}

// Style 0: compact ASCII grid, one line per row.
void renderAscii() {
  char b0[8], b1[8], b2[8], b3[8];
  Serial.printf(" 2048          SCORE %ld\n", score);
  Serial.println("+------+------+------+------+");
  for (int r = 0; r < 4; r++) {
    Serial.printf("| %4s | %4s | %4s | %4s |\n",
                  cellText(board[r][0], b0), cellText(board[r][1], b1),
                  cellText(board[r][2], b2), cellText(board[r][3], b3));
    Serial.println("+------+------+------+------+");
  }
}

// Style 1: Unicode box-drawing grid. The IDE 2.x monitor handles UTF-8 fine.
void renderUnicode() {
  char b0[8], b1[8], b2[8], b3[8];
  Serial.printf(" 2048          SCORE %ld\n", score);
  Serial.println("┌──────┬──────┬──────┬──────┐");
  for (int r = 0; r < 4; r++) {
    Serial.printf("│ %4s │ %4s │ %4s │ %4s │\n",
                  cellText(board[r][0], b0), cellText(board[r][1], b1),
                  cellText(board[r][2], b2), cellText(board[r][3], b3));
    if (r < 3) Serial.println("├──────┼──────┼──────┼──────┤");
  }
  Serial.println("└──────┴──────┴──────┴──────┘");
}

// Style 2: same Unicode grid as style 1, but assembled into one String and
// sent with a single print() so the frame arrives as one burst.
void renderUnicodeOneShot() {
  char b0[8], b1[8], b2[8], b3[8];
  char line[64];
  String frame;
  snprintf(line, sizeof(line), " 2048          SCORE %ld\n", score);
  frame += line;
  frame += "┌──────┬──────┬──────┬──────┐\n";
  for (int r = 0; r < 4; r++) {
    snprintf(line, sizeof(line), "│ %4s │ %4s │ %4s │ %4s │\n",
             cellText(board[r][0], b0), cellText(board[r][1], b1),
             cellText(board[r][2], b2), cellText(board[r][3], b3));
    frame += line;
    if (r < 3) frame += "├──────┼──────┼──────┼──────┤\n";
  }
  frame += "└──────┴──────┴──────┴──────┘\n";
  Serial.print(frame);
}

// Style 3: tall cells. Each board row is three text lines high, with blank
// padding above and below the number so the grid has more room to breathe.
void renderTall() {
  String f;
  appendHeader(f);
  f += "┌───────┬───────┬───────┬───────┐\n";
  for (int r = 0; r < 4; r++) {
    f += "│       │       │       │       │\n";
    for (int c = 0; c < 4; c++) {
      f += "│";
      appendPaddedCell(f, board[r][c], 7, " ");
    }
    f += "│\n";
    f += "│       │       │       │       │\n";
    if (r < 3) f += "├───────┼───────┼───────┼───────┤\n";
  }
  f += "└───────┴───────┴───────┴───────┘\n";
  Serial.print(f);
}

// Style 4: heatmap. Each cell is filled with a shading block that grows denser
// as the tile value climbs, so the board reads a bit like a depth sounder.
void renderHeatmap() {
  String f;
  appendHeader(f);
  f += "┌──────┬──────┬──────┬──────┐\n";
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) {
      f += "│";
      appendPaddedCell(f, board[r][c], 6, shadeFor(board[r][c]));
    }
    f += "│\n";
    if (r < 3) f += "├──────┼──────┼──────┼──────┤\n";
  }
  f += "└──────┴──────┴──────┴──────┘\n";
  Serial.print(f);
}

// Style 5: double-ruled border, a heavier framed variant of style 1.
void renderDouble() {
  String f;
  appendHeader(f);
  f += "╔══════╦══════╦══════╦══════╗\n";
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) {
      f += "║";
      appendPaddedCell(f, board[r][c], 6, " ");
    }
    f += "║\n";
    if (r < 3) f += "╠══════╬══════╬══════╬══════╣\n";
  }
  f += "╚══════╩══════╩══════╩══════╝\n";
  Serial.print(f);
}

// Style 6: big cells. Wider columns with the number centered, for a roomy,
// easy-to-read board.
void renderBig() {
  String f;
  appendHeader(f);
  f += "┌─────────┬─────────┬─────────┬─────────┐\n";
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) {
      f += "│";
      appendPaddedCell(f, board[r][c], 9, " ");
    }
    f += "│\n";
    if (r < 3) f += "├─────────┼─────────┼─────────┼─────────┤\n";
  }
  f += "└─────────┴─────────┴─────────┴─────────┘\n";
  Serial.print(f);
}

// Style 7: exponent labels. Shows each tile as a power of two ("2^11" instead
// of 2048), which keeps every cell the same short width.
void renderExponent() {
  String f;
  char buf[8];
  appendHeader(f);
  f += "┌──────┬──────┬──────┬──────┐\n";
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) {
      f += "│";
      appendPaddedText(f, cellExp(board[r][c], buf), 6, " ");
    }
    f += "│\n";
    if (r < 3) f += "├──────┼──────┼──────┼──────┤\n";
  }
  f += "└──────┴──────┴──────┴──────┘\n";
  Serial.print(f);
}

// Style 8: minimalist. No borders at all, just the numbers spaced out on an
// open field with dots for empty cells.
void renderMinimal() {
  String f;
  char num[8];
  appendHeader(f);
  f += "\n";
  for (int r = 0; r < 4; r++) {
    f += "   ";
    for (int c = 0; c < 4; c++) {
      appendPaddedText(f, cellText(board[r][c], num), 7, " ");
    }
    f += "\n\n";
  }
  Serial.print(f);
}

// Style 9: depth gauge. Under each number sits a small bar of blocks whose
// length grows with the tile value, like the level meters on a dive computer.
void renderGauge() {
  String f;
  appendHeader(f);
  f += "┌───────┬───────┬───────┬───────┐\n";
  for (int r = 0; r < 4; r++) {
    // First line of the row: the number, centered.
    for (int c = 0; c < 4; c++) {
      f += "│";
      appendPaddedCell(f, board[r][c], 7, " ");
    }
    f += "│\n";
    // Second line of the row: a left-aligned bar sized by the tile level.
    for (int c = 0; c < 4; c++) {
      f += "│";
      int fill = (levelOf(board[r][c]) * 7) / 11;   // 0..7 filled columns
      if (board[r][c] > 0 && fill == 0) fill = 1;    // always show at least one
      for (int i = 0; i < fill; i++) f += "█";
      for (int i = fill; i < 7; i++) f += " ";
    }
    f += "│\n";
    if (r < 3) f += "├───────┼───────┼───────┼───────┤\n";
  }
  f += "└───────┴───────┴───────┴───────┘\n";
  Serial.print(f);
}

// Draws a full frame: blank line burst, the board in the current style,
// then a footer with the controls and any win/lose message.
void renderFrame() {
  switch (renderStyle) {
    case 0:  renderUnicode();        break;
    case 1:  renderDouble();         break;
    case 2:  renderBig();            break;
    default: renderMinimal(); break;
  }

  Serial.println();
  Serial.printf("wasd = move   shift = style (%d/%d)   space = restart\n",
                renderStyle, NUM_STYLES - 1);
  if (gameOver) {
    Serial.println("GAME OVER! Press space to restart.");
  } else if (reached2048) {
    Serial.println("You reached 2048! Keep going for a higher score.");
  }
}

// ---------------------------------------------------------------------------
// GAME LOGIC
// ---------------------------------------------------------------------------

// Slides one line of 4 cells toward index 0 and merges equal neighbors.
// Each tile can only merge once per move (standard 2048 rule), which the
// merge loop guarantees by always moving forward after a merge.
// Returns true if the line changed.
bool slideLine(int line[4]) {
  int result[4] = { 0, 0, 0, 0 };

  // Step 1: compact all non-empty tiles toward index 0.
  int n = 0;
  for (int i = 0; i < 4; i++) {
    if (line[i] != 0) result[n++] = line[i];
  }

  // Step 2: merge equal neighbors, then close the gap left by the merge.
  for (int i = 0; i < 3; i++) {
    if (result[i] != 0 && result[i] == result[i + 1]) {
      result[i] *= 2;
      score += result[i];
      for (int j = i + 1; j < 3; j++) result[j] = result[j + 1];
      result[3] = 0;
    }
  }

  // Step 3: write back and detect whether anything changed.
  bool changed = false;
  for (int i = 0; i < 4; i++) {
    if (line[i] != result[i]) changed = true;
    line[i] = result[i];
  }
  return changed;
}

// Translates (line number, position along the line) into board coordinates
// so that position 0 is always the edge the tiles slide toward. This lets
// one slideLine() function handle all four directions.
void lineCell(char dir, int line, int i, int &r, int &c) {
  switch (dir) {
    case 'a': r = line;  c = i;      break;  // left: toward column 0
    case 'd': r = line;  c = 3 - i;  break;  // right: toward column 3
    case 'w': r = i;     c = line;   break;  // up: toward row 0
    case 's': r = 3 - i; c = line;   break;  // down: toward row 3
  }
}

// Applies one move to the whole board. Returns true if any tile moved.
bool applyMove(char dir) {
  bool moved = false;
  for (int line = 0; line < 4; line++) {
    int cells[4];
    int r, c;

    // Gather the line, slide it, write it back.
    for (int i = 0; i < 4; i++) {
      lineCell(dir, line, i, r, c);
      cells[i] = board[r][c];
    }
    if (slideLine(cells)) moved = true;
    for (int i = 0; i < 4; i++) {
      lineCell(dir, line, i, r, c);
      board[r][c] = cells[i];
    }
  }
  return moved;
}

// Places a new tile (90% a 2, 10% a 4) in a random empty cell.
void spawnTile() {
  int emptyR[16], emptyC[16];
  int count = 0;
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) {
      if (board[r][c] == 0) {
        emptyR[count] = r;
        emptyC[count] = c;
        count++;
      }
    }
  }
  if (count == 0) return;  // no room, cannot happen right after a valid move

  int pick = random(count);
  board[emptyR[pick]][emptyC[pick]] = (random(10) == 0) ? 4 : 2;
}

// True when no move can change the board: no empty cells and no equal
// neighbors horizontally or vertically.
bool isGameOver() {
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) {
      if (board[r][c] == 0) return false;
      if (c < 3 && board[r][c] == board[r][c + 1]) return false;
      if (r < 3 && board[r][c] == board[r + 1][c]) return false;
    }
  }
  return true;
}

// Checks for the 2048 tile so the win message can be shown once.
void checkWin() {
  if (reached2048) return;
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) {
      if (board[r][c] >= 2048) reached2048 = true;
    }
  }
}

// Resets everything and starts a fresh game with two tiles.
void restartGame() {
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) {
      board[r][c] = 0;
    }
  }
  score = 0;
  gameOver = false;
  reached2048 = false;
  spawnTile();
  spawnTile();
}

// ---------------------------------------------------------------------------
// MAIN
// ---------------------------------------------------------------------------

void setup() {
  Serial.begin(115200);

  RoboReach.begin(WIFI_SSID, WIFI_PASSWORD, ROV_TOKEN, "t-shirt-setback-scuba.ngrok-free.dev", 443);

  restartGame();
  pushOldFrameAway();
  renderFrame();
}

void loop() {
  // Keep the connection alive.
  RoboReach.update();

  // available() is true when the pilot pressed or released a button.
  if (!RoboReach.available()) return;

  String command = RoboReach.read();

  // Button releases and unknown messages are ignored.
  if (command == "stop") return;

  // Map the pilot message to a move direction. Both the custom wasd
  // bindings and the default RoboReach command names are accepted.
  char dir = 0;
  if (command == "w" || command == "forward") dir = 'w';
  if (command == "s" || command == "backward") dir = 's';
  if (command == "a" || command == "left") dir = 'a';
  if (command == "d" || command == "right") dir = 'd';

  if (dir != 0) {
    if (gameOver) return;  // board is stuck, only restart works now

    if (applyMove(dir)) {
      // Something moved: spawn the new tile and update the game state.
      spawnTile();
      checkWin();
      gameOver = isGameOver();
      pushOldFrameAway();
      renderFrame();
    } else {
      // Nothing could slide that way. Note it under the current frame
      // without redrawing, so the board does not jump.
      Serial.println("That direction is blocked.");
      renderFrame();
    }
    return;
  }

  if (command == "down") {
    // Cycle through the three render styles and redraw the same board.
    renderStyle = (renderStyle + 1) % NUM_STYLES;
    pushOldFrameAway();
    renderFrame();
    return;
  }

  if (command == "r" || command == "up") {
    restartGame();
    pushOldFrameAway();
    renderFrame();
    return;
  }
}
