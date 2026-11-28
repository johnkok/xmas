#include <Arduino.h>
#include <ArduinoOTA.h>
#include <FastLED.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <time.h>

#include "config.h"
#include "web_page.h"

namespace {
CRGB leds[LED_COUNT];
WebServer server(80);
Preferences preferences;

enum class Animation : uint8_t { Auto, Tree, Santa, Sleigh, Greeting, Flight };

struct Settings {
  Animation animation = Animation::Auto;
  uint8_t brightness = LED_INTENSITY_DEFAULT;
  uint8_t speed = 50;
} settings;

struct Schedule {
  bool enabled = SCHEDULE_ENABLED_DEFAULT;
  uint16_t onMinute = SCHEDULE_ON_MINUTE_DEFAULT;
  uint16_t offMinute = SCHEDULE_OFF_MINUTE_DEFAULT;
} schedule;

uint32_t lastFrameMs = 0;
uint32_t animationStartedMs = 0;
uint32_t frameNumber = 0;
bool otaStarted = false;

uint16_t xy(uint8_t x, uint8_t y) {
  if (x >= MATRIX_WIDTH || y >= MATRIX_HEIGHT) return LED_COUNT;
  uint8_t physicalX = x;
  uint8_t physicalY = y;
  if (DISPLAY_ROTATION == 90) {
    physicalX = y;
    physicalY = PHYSICAL_HEIGHT - 1 - x;
  } else if (DISPLAY_ROTATION == 180) {
    physicalX = PHYSICAL_WIDTH - 1 - x;
    physicalY = PHYSICAL_HEIGHT - 1 - y;
  } else if (DISPLAY_ROTATION == 270) {
    physicalX = PHYSICAL_WIDTH - 1 - y;
    physicalY = x;
  }

  uint8_t logicalPanel = physicalX / PANEL_WIDTH;
  uint8_t panel = PANEL_ORDER_REVERSED ? PANEL_COUNT - 1 - logicalPanel : logicalPanel;
  uint8_t localX = physicalX % PANEL_WIDTH;
  uint8_t localY = physicalY;
  if (PANEL_FLIP_X) localX = PANEL_WIDTH - 1 - localX;
  if (PANEL_FLIP_Y) localY = PANEL_HEIGHT - 1 - localY;
  uint16_t offset = static_cast<uint16_t>(localY) * PANEL_WIDTH;
  if (SERPENTINE_ROWS && (localY & 1U)) localX = PANEL_WIDTH - 1 - localX;
  return static_cast<uint16_t>(panel) * PANEL_WIDTH * PANEL_HEIGHT + offset + localX;
}

void pixel(int16_t x, int16_t y, const CRGB &color) {
  if (x < 0 || x >= MATRIX_WIDTH || y < 0 || y >= MATRIX_HEIGHT) return;
  leds[xy(x, y)] = color;
}

void addPixel(int16_t x, int16_t y, const CRGB &color) {
  if (x < 0 || x >= MATRIX_WIDTH || y < 0 || y >= MATRIX_HEIGHT) return;
  leds[xy(x, y)] += color;
}

void glowPoint(int16_t x, int16_t y, const CRGB &core) {
  CRGB halo = core;
  halo.nscale8(45);
  addPixel(x - 1, y, halo); addPixel(x + 1, y, halo);
  addPixel(x, y - 1, halo); addPixel(x, y + 1, halo);
  addPixel(x, y, core);
}

void block(int16_t x, int16_t y, uint8_t size, const CRGB &color) {
  for (uint8_t yy = 0; yy < size; ++yy)
    for (uint8_t xx = 0; xx < size; ++xx) pixel(x + xx, y + yy, color);
}

void fillBox(int16_t x, int16_t y, uint8_t width, uint8_t height, const CRGB &color) {
  for (uint8_t yy = 0; yy < height; ++yy)
    for (uint8_t xx = 0; xx < width; ++xx) pixel(x + xx, y + yy, color);
}

void line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, const CRGB &color) {
  int16_t dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
  int16_t dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
  int16_t error = dx + dy;
  while (true) {
    pixel(x0, y0, color);
    if (x0 == x1 && y0 == y1) break;
    int16_t twiceError = 2 * error;
    if (twiceError >= dy) { error += dy; x0 += sx; }
    if (twiceError <= dx) { error += dx; y0 += sy; }
  }
}

void snowflake(int16_t x, int16_t y, const CRGB &color) {
  pixel(x, y, color);
  pixel(x - 1, y, color); pixel(x + 1, y, color);
  pixel(x, y - 1, color); pixel(x, y + 1, color);
}

CRGB artColor(char code, uint32_t tick, uint8_t x, uint8_t y) {
  switch (code) {
    case 'K': return CRGB(8, 5, 4);       // outline
    case 'R': return CRGB(235, 8, 18);    // bright red
    case 'r': return CRGB(105, 2, 8);     // red shadow
    case 'W': return CRGB(220, 225, 215); // snow/trim
    case 'w': return CRGB(70, 85, 100);   // shaded snow
    case 'S': return CRGB(255, 130, 75);  // skin
    case 'G': return CRGB(0, 185, 38);    // tree green
    case 'g': return CRGB(0, 58, 18);     // tree shadow
    case 'L': return CRGB(35, 255, 65);   // tree highlight
    case 'Y': return CRGB(255, 175, 15);  // gold
    case 'B': return CRGB(15, 75, 240);   // blue
    case 'C': return CRGB(30, 210, 255);  // cyan
    case 'M': return CRGB(220, 20, 190);  // magenta
    case 'O': return CRGB(135, 55, 10);   // brown
    case '*': return ((tick / 3 + x + y) & 1U) ? CRGB(255, 220, 90) : CRGB::White;
    default: return CRGB::Black;
  }
}

void renderArtCircular(const char art[][36], uint8_t rows, uint32_t tick,
                       uint8_t horizontalShift) {
  fill_solid(leds, LED_COUNT, CRGB::Black);
  uint8_t height = rows < MATRIX_HEIGHT ? rows : MATRIX_HEIGHT;
  for (uint8_t y = 0; y < height; ++y) {
    for (uint8_t sourceX = 0; sourceX < MATRIX_WIDTH && sourceX < 32; ++sourceX) {
      char code = art[y][sourceX];
      if (code == '.' || code == '\0') continue;
      uint8_t destinationX = (sourceX + horizontalShift) % MATRIX_WIDTH;
      pixel(destinationX, y, artColor(code, tick, sourceX, y));
    }
  }
}

static const char SLEIGH_ART[][36] PROGMEM = {
  "..YYY.......................*....",
  ".YYYY...................*.........",
  ".YYY..............................",
  "..YY........*.....................",
  "............................Y.Y...",
  "...........W................YYY...",
  "..........RRW...............YOY...",
  ".........WWWWWW.............OOO...",
  "....GGG..KSSSSK............OOOOO..",
  "....GYG..KS.KSK.............O.KO..",
  "..BBYBB..KWWWWK............OOOOO..",
  "..BYYYB..KRRRRK...........OO.O.O..",
  "..BBBBB.KRRRRRRK..........O..O..O.",
  ".YYYY...KRRRYRRRK.........OO..O..OO",
  ".YMMY..KRRRRRRRRRK...YYYYOOOOOOOOO",
  "RRRRRRRRRRRRRRRRRRRRYYYYYOOOOROOO",
  "rRRRRRRRRRRRRRRRRRRr.....OOOOOOOO",
  ".rRRRRRRRRRRRRRRRRr........O....O.",
  "..YYYYYYYYYYYYYYYYY.........O....O.",
  "...Y.............Y.........O......O",
  "....YYYYYYYYYYYYY..........O......O",
  "......Y.......Y............O......O",
  "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW",
  "wwWwwWwwWwwWwwWwwWwwWwwWwwWwwWww"
};

void animateTrees(uint32_t tick) {
  // Moonlit blue-black sky, subtly brighter near the snowy ground.
  for (uint8_t y = 0; y < MATRIX_HEIGHT; ++y)
    for (uint8_t x = 0; x < MATRIX_WIDTH; ++x)
      pixel(x, y, CRGB(0, y / 8, 6 + y / 3));

  // Irregular branch tiers create a natural evergreen silhouette instead of
  // a single geometric triangle.
  static const uint8_t leftEdge[]  = {15,14,13,12,14,11,10,9,12,8,7,6,10,5,4,3,1};
  static const uint8_t rightEdge[] = {16,17,18,19,17,20,21,22,19,23,24,25,21,26,27,28,30};
  constexpr uint8_t firstTreeY = 3;
  constexpr uint8_t treeRows = sizeof(leftEdge) / sizeof(leftEdge[0]);
  for (uint8_t row = 0; row < treeRows; ++row) {
    uint8_t y = firstTreeY + row;
    for (uint8_t x = leftEdge[row]; x <= rightEdge[row]; ++x) {
      bool edge = x == leftEdge[row] || x == rightEdge[row];
      uint8_t texture = (x * 17 + y * 23 + row * 7) % 11;
      CRGB green = edge ? CRGB(0, 38, 10)
                        : texture < 3 ? CRGB(0, 72, 15)
                        : texture > 8 ? CRGB(12, 185, 42)
                                      : CRGB(0, 120, 25);
      pixel(x, y, green);
    }
    // Drooping needles at the tips make each tier less symmetrical.
    if (row > 2 && (row % 4) != 0) {
      pixel(leftEdge[row], y + 1, CRGB(0, 45, 10));
      if (row & 1U) pixel(rightEdge[row], y + 1, CRGB(0, 52, 12));
    }
  }

  // Dark glimpses of the trunk and inner branches add depth.
  pixel(15, 7, CRGB(50, 24, 6)); pixel(16, 11, CRGB(60, 27, 7));
  pixel(15, 15, CRGB(55, 25, 6)); pixel(16, 18, CRGB(62, 28, 7));

  // Snow lies only on upward-facing boughs, with cool shaded undersides.
  const CRGB snow(190, 220, 235);
  const CRGB snowShade(45, 85, 120);
  line(13, 5, 16, 5, snow); pixel(17, 5, snowShade);
  line(11, 8, 15, 8, snow); line(18, 8, 20, 8, snowShade);
  line(9, 12, 14, 12, snow); line(19, 12, 23, 12, snow);
  line(6, 16, 12, 16, snow); line(21, 16, 26, 16, snowShade);
  line(3, 19, 9, 19, snowShade); line(23, 19, 29, 19, snow);

  // Three gently curved garland passes follow the branch contours.
  const CRGB garland(255, 155, 12);
  line(12, 7, 15, 8, garland); line(15, 8, 19, 8, garland);
  line(9, 11, 15, 13, garland); line(15, 13, 22, 12, garland);
  line(6, 15, 14, 17, garland); line(14, 17, 25, 16, garland);

  // Baubles in varied sizes/colors sit at different branch depths.
  const int8_t ornamentX[] = {14,18,12,20,9,16,23,6,13,19,26,4,11,22,28};
  const int8_t ornamentY[] = {6,8,10,10,13,14,13,17,18,17,17,19,19,19,19};
  const CRGB ornamentColors[] = {
    CRGB(245,8,18), CRGB(255,180,12), CRGB(20,85,255), CRGB(220,15,180),
    CRGB(245,8,18), CRGB(255,185,18), CRGB(25,95,255), CRGB(225,20,175),
    CRGB(245,8,18), CRGB(255,180,12), CRGB(20,85,255), CRGB(245,8,18),
    CRGB(255,180,12), CRGB(220,15,180), CRGB(245,8,18)
  };
  for (uint8_t i = 0; i < sizeof(ornamentX) / sizeof(ornamentX[0]); ++i) {
    pixel(ornamentX[i], ornamentY[i], ornamentColors[i]);
    if ((i + tick / 6) % 7 == 0) glowPoint(ornamentX[i], ornamentY[i], ornamentColors[i]);
  }

  // Warm-white fairy lights pulse independently instead of blinking together.
  const uint8_t lightX[] = {15,13,17,11,19,8,14,21,6,12,18,25,3,9,23,29};
  const uint8_t lightY[] = {4,7,7,9,9,12,11,12,15,14,15,15,18,18,18,18};
  for (uint8_t i = 0; i < sizeof(lightX) / sizeof(lightX[0]); ++i) {
    CRGB light = ((tick / 3 + i * 2) % 9 < 3) ? CRGB(255, 245, 160)
                                                : CRGB(95, 55, 5);
    if (light.r > 200) glowPoint(lightX[i], lightY[i], light);
    else pixel(lightX[i], lightY[i], light);
  }

  // Five-point impression of a star with a breathing golden center.
  line(15, 0, 15, 3, CRGB(255, 180, 18));
  line(13, 1, 17, 1, CRGB(255, 195, 25));
  pixel(14, 2, CRGB(255, 135, 8)); pixel(16, 2, CRGB(255, 135, 8));
  CRGB starCore = ((tick / 4) & 1U) ? CRGB(255, 255, 190) : CRGB(255, 195, 35);
  glowPoint(15, 1, starCore);

  // Bark-textured trunk, snow bank and wrapped presents at the base.
  fillBox(14, 20, 4, 3, CRGB(75, 31, 7));
  pixel(15, 20, CRGB(135, 62, 12)); pixel(17, 21, CRGB(45, 18, 5));
  line(0, 22, 31, 22, CRGB(185, 215, 235));
  for (uint8_t x = 0; x < MATRIX_WIDTH; ++x)
    pixel(x, 23, (x & 1U) ? CRGB(45, 75, 105) : CRGB(120, 155, 185));
  fillBox(4, 19, 5, 4, CRGB(190, 5, 15));
  line(6, 19, 6, 22, CRGB(255, 180, 15)); line(4, 20, 8, 20, CRGB(255, 180, 15));
  fillBox(24, 20, 5, 3, CRGB(15, 65, 210));
  line(26, 20, 26, 22, CRGB(255, 180, 15));

  // Slow snow falls in front and behind the tree on separate paths.
  const uint8_t snowX[] = {1,5,10,21,27,31,3,24};
  for (uint8_t i = 0; i < sizeof(snowX) / sizeof(snowX[0]); ++i) {
    uint8_t y = (tick / (3 + (i & 1U)) + i * 5) % 21;
    CRGB flake = (i & 1U) ? CRGB(55, 95, 145) : CRGB(135, 185, 225);
    pixel(snowX[i], y, flake);
  }
}

void drawWalkingSanta(int16_t x, int16_t y, uint8_t pose, uint32_t tick) {
  const CRGB coat(225, 5, 16);
  const CRGB coatLight(255, 25, 28);
  const CRGB coatShadow(105, 0, 8);
  const CRGB fur(225, 235, 230);
  const CRGB furShade(85, 105, 120);
  const CRGB skin(255, 125, 78);
  const CRGB boot(34, 16, 8);

  // Rounded sack behind the body, with its own bounce and visible presents.
  int16_t sackY = y + 8 + ((pose == 1 || pose == 2) ? 1 : 0);
  line(x, sackY + 2, x + 2, sackY, CRGB(150, 2, 12));
  fillBox(x - 1, sackY + 2, 7, 7, CRGB(92, 0, 8));
  line(x - 1, sackY + 3, x + 4, sackY + 1, CRGB(205, 8, 18));
  line(x, sackY + 8, x + 5, sackY + 8, coatShadow);
  fillBox(x + 1, sackY - 1, 2, 3, CRGB(0, 135, 38));
  pixel(x + 1, sackY - 1, CRGB(255, 185, 20));
  fillBox(x + 3, sackY, 2, 2, CRGB(25, 80, 230));
  pixel(x + 4, sackY, CRGB(255, 185, 20));

  // Tapered hat, face in profile and a layered beard rather than a square head.
  line(x + 8, y + 4, x + 13, y + 1, coatLight);
  line(x + 9, y + 3, x + 14, y + 3, coat);
  glowPoint(x + 13, y + 1, fur);
  line(x + 7, y + 4, x + 14, y + 4, fur);
  fillBox(x + 9, y + 5, 5, 4, skin);
  pixel(x + 11, y + 6, CRGB(12, 5, 4));
  pixel(x + 14, y + 7, CRGB(255, 70, 52));
  pixel(x + 13, y + 8, CRGB(190, 70, 50));
  line(x + 8, y + 8, x + 13, y + 9, fur);
  line(x + 7, y + 9, x + 12, y + 11, fur);
  line(x + 8, y + 11, x + 11, y + 12, furShade);

  // Shaped coat with darker side panel, white front seam, belt and buckle.
  fillBox(x + 6, y + 11, 7, 7, coatShadow);
  line(x + 7, y + 11, x + 12, y + 11, coatLight);
  fillBox(x + 8, y + 12, 5, 5, coat);
  line(x + 12, y + 11, x + 12, y + 17, fur);
  line(x + 6, y + 17, x + 13, y + 17, fur);
  line(x + 6, y + 14, x + 13, y + 14, CRGB(15, 7, 5));
  pixel(x + 9, y + 14, CRGB(255, 180, 18));
  pixel(x + 10, y + 14, CRGB(255, 180, 18));

  // Arms swing opposite the legs; the rear hand keeps hold of the sack.
  static const int8_t handX[] = {16,15,12,14};
  static const int8_t handY[] = {13,15,16,12};
  line(x + 11, y + 12, x + handX[pose], y + handY[pose], coatLight);
  glowPoint(x + handX[pose], y + handY[pose], fur);
  line(x + 7, y + 12, x + 4, sackY + 2, coat);
  pixel(x + 4, sackY + 2, fur);

  // Four distinct poses produce a smoother, more natural walking gait.
  static const int8_t frontKneeX[] = {13,12,10,9};
  static const int8_t frontFootX[] = {16,14,10,7};
  static const int8_t backKneeX[]  = {8,9,11,12};
  static const int8_t backFootX[]  = {6,8,13,15};
  line(x + 11, y + 18, x + frontKneeX[pose], y + 20, coat);
  line(x + frontKneeX[pose], y + 20, x + frontFootX[pose], y + 21, boot);
  line(x + 8, y + 18, x + backKneeX[pose], y + 20, coatShadow);
  line(x + backKneeX[pose], y + 20, x + backFootX[pose], y + 21, boot);
  line(x + frontFootX[pose] - 1, y + 22, x + frontFootX[pose] + 1, y + 22, boot);
  line(x + backFootX[pose] - 1, y + 22, x + backFootX[pose] + 1, y + 22, boot);

  // Small coat highlights shimmer independently of the gait.
  if ((tick / 3) & 1U) pixel(x + 8, y + 12, CRGB(255, 60, 45));
}

void animateSanta(uint32_t tick) {
  // Cold night backdrop and snowy ground provide contrast for the red suit.
  for (uint8_t y = 0; y < MATRIX_HEIGHT; ++y)
    for (uint8_t x = 0; x < MATRIX_WIDTH; ++x)
      pixel(x, y, CRGB(0, y / 8, 7 + y / 3));
  line(0, 22, MATRIX_WIDTH - 1, 22, CRGB(120, 165, 200));
  for (uint8_t x = 0; x < MATRIX_WIDTH; ++x)
    pixel(x, 23, (x & 1U) ? CRGB(32, 58, 85) : CRGB(70, 105, 135));

  constexpr int16_t santaWidth = 19;
  uint8_t pose = (tick / 3) % 4;
  int16_t santaX = -santaWidth +
                   static_cast<int16_t>((tick / 2) % (MATRIX_WIDTH + santaWidth));
  int16_t bob = (pose == 1 || pose == 3) ? 1 : 0;

  // Soft moving shadow and footprints sell contact with the ground.
  line(santaX + 5, 22, santaX + 15, 22, CRGB(20, 32, 45));
  pixel(santaX + 1, 22, CRGB(42, 65, 88));
  pixel(santaX - 4, 22, CRGB(35, 55, 78));
  drawWalkingSanta(santaX, bob, pose, tick);

  // Snow layers cross at different speeds, some behind and some in front.
  const uint8_t snowX[] = {2,7,12,18,24,29,4,21};
  for (uint8_t i = 0; i < sizeof(snowX) / sizeof(snowX[0]); ++i) {
    uint8_t y = (tick / (3 + (i & 1U)) + i * 4) % 20;
    CRGB flake = (i & 1U) ? CRGB(55, 95, 145) : CRGB(150, 205, 240);
    if ((i + tick / 7) % 5 == 0) glowPoint(snowX[i], y, flake);
    else pixel(snowX[i], y, flake);
  }
}

void animateSleigh(uint32_t tick) {
  uint8_t shift = (tick / 2) % MATRIX_WIDTH;
  renderArtCircular(SLEIGH_ART, sizeof(SLEIGH_ART) / sizeof(SLEIGH_ART[0]), tick, shift);
  uint8_t pose = (tick / 4) & 1U;
  // Rudolph and his running hooves travel with the circularly wrapped scene.
  pixel((30 + shift) % MATRIX_WIDTH, 14,
        (tick / 2 & 1U) ? CRGB::Red : CRGB(90, 0, 0));
  pixel(((pose ? 25 : 23) + shift) % MATRIX_WIDTH, 21, CRGB(135, 55, 10));
  pixel(((pose ? 29 : 27) + shift) % MATRIX_WIDTH, 21, CRGB(135, 55, 10));
  // Snow remains fixed to the sky, strengthening the sense of forward movement.
  snowflake((tick * 3 / 2) % MATRIX_WIDTH, 3 + (tick / 7) % 5, CRGB(60, 105, 180));
  pixel((17 + tick / 3) % MATRIX_WIDTH, 7, CRGB(130, 175, 230));
}

void drawFlightReindeer(int16_t x, int16_t y, bool runningPose, bool lead) {
  const CRGB gold(255, 158, 12);
  const CRGB highlight(255, 225, 65);
  const CRGB shadow(105, 38, 3);

  // Sculpted body, tail, chest and raised neck with a warm neon outline.
  line(x - 2, y + 5, x, y + 4, highlight);
  line(x - 2, y + 5, x - 1, y + 6, gold);
  fillBox(x, y + 4, 6, 3, shadow);
  line(x, y + 4, x + 5, y + 4, highlight);
  pixel(x, y + 5, gold); pixel(x + 5, y + 5, gold);
  line(x + 1, y + 7, x + 4, y + 7, gold);
  fillBox(x + 4, y + 2, 2, 5, gold);
  pixel(x + 5, y + 3, highlight);
  fillBox(x + 5, y + 1, 3, 2, shadow);
  line(x + 5, y + 1, x + 7, y + 1, highlight);
  pixel(x + 7, y + 2, gold);
  pixel(x + 6, y + 1, CRGB::White);
  pixel(x + 4, y + 3, lead ? CRGB(220, 8, 18) : CRGB(0, 165, 45));
  glowPoint(x + 8, y + 2, lead ? CRGB(255, 8, 8) : highlight);

  // Branching antlers, ears and face details.
  line(x + 5, y + 1, x + 4, y - 2, gold);
  line(x + 4, y - 1, x + 2, y - 2, highlight);
  line(x + 4, y - 1, x + 5, y - 3, highlight);
  line(x + 6, y + 1, x + 7, y - 2, gold);
  line(x + 7, y - 1, x + 8, y - 2, highlight);
  line(x + 7, y - 1, x + 6, y - 3, gold);
  pixel(x + 4, y + 1, highlight); pixel(x + 7, y, gold);

  // Two-frame four-leg gallop keeps the anatomy readable on the matrix.
  if (runningPose) {
    line(x + 1, y + 8, x - 1, y + 11, gold);
    line(x + 2, y + 8, x + 4, y + 10, shadow);
    line(x + 4, y + 8, x + 7, y + 10, highlight);
    line(x + 5, y + 8, x + 4, y + 11, gold);
    pixel(x - 1, y + 11, highlight); pixel(x + 7, y + 10, highlight);
  } else {
    line(x + 1, y + 8, x + 4, y + 10, highlight);
    line(x + 2, y + 8, x, y + 11, shadow);
    line(x + 4, y + 8, x + 2, y + 11, gold);
    line(x + 5, y + 8, x + 7, y + 11, shadow);
    pixel(x + 4, y + 10, highlight); pixel(x + 2, y + 11, highlight);
  }
}

void animateFlight(uint32_t tick) {
  // Deep blue vertical gradient gives the neon figures more separation.
  for (uint8_t y = 0; y < MATRIX_HEIGHT; ++y)
    for (uint8_t x = 0; x < MATRIX_WIDTH; ++x)
      pixel(x, y, CRGB(0, y / 5, 8 + y / 2));

  // Blue hanging light curtain with bright animated bulbs at varied depths.
  for (uint8_t x = 1; x < MATRIX_WIDTH; x += 5) {
    uint8_t length = 4 + ((x * 3) % 7);
    for (uint8_t y = 0; y < length; ++y) {
      uint8_t glow = ((tick / 2 + x + y) % 6 == 0) ? 180 : 28;
      addPixel(x, y, CRGB(0, glow / 2, glow));
    }
    glowPoint(x, length, CRGB(65, 160, 255));
  }
  const uint8_t starX[] = {3, 14, 22, 30, 8, 18};
  const uint8_t starY[] = {3, 1, 5, 2, 8, 3};
  uint8_t activeStar = (tick / 5) % 6;
  snowflake(starX[activeStar], starY[activeStar], CRGB(125, 205, 255));
  glowPoint(starX[(activeStar + 3) % 6], starY[(activeStar + 3) % 6], CRGB(35, 90, 210));

  int16_t bob = ((tick / 6) & 1U) ? 1 : 0;
  bool pose = ((tick / 3) & 1U) != 0;

  // Rounded gift sack with visible colored presents and ribbons.
  line(0, 11 + bob, 2, 9 + bob, CRGB(230, 8, 18));
  fillBox(0, 11 + bob, 5, 4, CRGB(105, 0, 8));
  line(0, 11 + bob, 4, 10 + bob, CRGB(245, 20, 28));
  fillBox(1, 8 + bob, 2, 3, CRGB(0, 135, 35));
  pixel(1, 8 + bob, CRGB(255, 185, 15));
  fillBox(3, 9 + bob, 2, 2, CRGB(25, 75, 230));
  pixel(4, 9 + bob, CRGB(255, 185, 15));

  // Santa: tapered hat, expressive face, layered beard, belt and waving arm.
  line(7, 5 + bob, 11, 2 + bob, CRGB(245, 8, 18));
  line(8, 4 + bob, 12, 4 + bob, CRGB(245, 8, 18));
  glowPoint(11, 2 + bob, CRGB::White);
  line(6, 5 + bob, 12, 5 + bob, CRGB::White);
  fillBox(7, 6 + bob, 5, 3, CRGB(255, 120, 70));
  pixel(8, 7 + bob, CRGB(15, 5, 4)); pixel(11, 7 + bob, CRGB(15, 5, 4));
  pixel(12, 8 + bob, CRGB(255, 75, 55));
  line(6, 9 + bob, 12, 9 + bob, CRGB::White);
  line(7, 10 + bob, 11, 11 + bob, CRGB(170, 190, 210));
  fillBox(5, 11 + bob, 8, 4, CRGB(205, 4, 14));
  line(5, 14 + bob, 12, 14 + bob, CRGB(10, 6, 5));
  pixel(8, 14 + bob, CRGB(255, 185, 20)); pixel(9, 14 + bob, CRGB(255, 185, 20));
  line(11, 12 + bob, pose ? 15 : 14, pose ? 8 + bob : 11 + bob, CRGB(240, 8, 18));
  block(pose ? 15 : 14, pose ? 7 + bob : 10 + bob, 2, CRGB::White);

  // Layered curved sleigh: bright rim, shaded body, curled prow and runner.
  line(0, 14 + bob, 15, 14 + bob, CRGB(255, 175, 20));
  line(1, 15 + bob, 15, 15 + bob, CRGB(245, 10, 20));
  line(2, 16 + bob, 14, 17 + bob, CRGB(165, 2, 12));
  line(3, 17 + bob, 13, 18 + bob, CRGB(85, 0, 7));
  line(14, 17 + bob, 17, 13 + bob, CRGB(255, 35, 18));
  line(16, 13 + bob, 17, 10 + bob, CRGB(255, 175, 20));
  pixel(16, 10 + bob, CRGB(255, 225, 65));
  line(2, 18 + bob, 2, 20 + bob, CRGB(255, 175, 20));
  line(13, 18 + bob, 12, 20 + bob, CRGB(255, 175, 20));
  line(1, 20 + bob, 14, 20 + bob, CRGB(255, 205, 35));
  line(14, 20 + bob, 16, 19 + bob, CRGB(255, 205, 35));
  for (uint8_t x = 3; x < 14; x += 3) {
    CRGB trim = ((tick / 2 + x) & 1U) ? CRGB::White : CRGB(255, 135, 10);
    glowPoint(x, 16 + bob, trim);
  }

  // Two reindeer, twin pulsing reins and alternating gallop phases.
  line(16, 13 + bob, 20, 12 + bob, (tick & 1U) ? CRGB(255, 210, 45) : CRGB(150, 75, 5));
  line(16, 14 + bob, 27, 11 + bob, CRGB(255, 155, 12));
  drawFlightReindeer(17, 8 + bob, pose, false);
  drawFlightReindeer(24, 7 + bob, !pose, true);

  // Three parallax snow layers cross the scene at different speeds.
  glowPoint((tick / 2 + 5) % MATRIX_WIDTH, 12, CRGB(90, 165, 255));
  pixel((tick / 3 + 19) % MATRIX_WIDTH, 18, CRGB(80, 145, 230));
  pixel((tick + 27) % MATRIX_WIDTH, 6, CRGB(175, 220, 255));
}

const uint8_t *glyph(char value) {
  static const uint8_t A[] = {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11};
  static const uint8_t C[] = {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E};
  static const uint8_t E[] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F};
  static const uint8_t H[] = {0x11,0x11,0x11,0x1F,0x11,0x11,0x11};
  static const uint8_t I[] = {0x1F,0x04,0x04,0x04,0x04,0x04,0x1F};
  static const uint8_t M[] = {0x11,0x1B,0x15,0x15,0x11,0x11,0x11};
  static const uint8_t R[] = {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11};
  static const uint8_t S[] = {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E};
  static const uint8_t T[] = {0x1F,0x04,0x04,0x04,0x04,0x04,0x04};
  static const uint8_t Y[] = {0x11,0x11,0x0A,0x04,0x04,0x04,0x04};
  switch (value) {
    case 'A': return A; case 'C': return C; case 'E': return E; case 'H': return H;
    case 'I': return I; case 'M': return M; case 'R': return R; case 'S': return S;
    case 'T': return T; default: return Y;
  }
}

void drawText(const char *text, int16_t x, int16_t y, const CRGB &color,
              bool mirrorHorizontal = false) {
  int16_t wordWidth = static_cast<int16_t>(strlen(text)) * 6 - 1;
  for (uint8_t letter = 0; text[letter]; ++letter) {
    const uint8_t *rows = glyph(text[letter]);
    for (uint8_t row = 0; row < 7; ++row)
      for (uint8_t col = 0; col < 5; ++col)
        if (rows[row] & (0x10 >> col)) {
          int16_t localX = letter * 6 + col;
          if (mirrorHorizontal) localX = wordWidth - 1 - localX;
          pixel(x + localX, y + row, color);
        }
  }
}

void animateGreeting(uint32_t tick) {
  fill_solid(leds, LED_COUNT, CRGB(5, 1, 0));
  // Dark wooden backdrop and chasing marquee bulbs.
  for (uint8_t x = 3; x < MATRIX_WIDTH; x += 7)
    line(x, 0, x, MATRIX_HEIGHT - 1, CRGB(10, 3, 1));
  for (uint8_t x = 0; x < MATRIX_WIDTH; x += 3) {
    CRGB bulb = ((x / 3 + tick / 3) & 1U) ? CRGB(70, 40, 3) : CRGB(255, 150, 15);
    pixel(x, 0, bulb); pixel(MATRIX_WIDTH - 1 - x, MATRIX_HEIGHT - 1, bulb);
  }
  // Dim offset layers create a neon halo around the crisp letter cores.
  drawText("MERRY", 0, 4, CRGB(55, 0, 3), true);
  drawText("MERRY", 2, 4, CRGB(55, 0, 3), true);
  drawText("MERRY", 1, 3, CRGB(245, 12, 20), true);
  constexpr int16_t wordWidth = 9 * 6 - 1;
  // Move in logical +X so the horizontally mirrored panel scrolls right-to-left.
  int16_t x = -wordWidth + static_cast<int16_t>((tick / 2) % (MATRIX_WIDTH + wordWidth));
  drawText("CHRISTMAS", x - 1, 15, CRGB(0, 45, 8), true);
  drawText("CHRISTMAS", x + 1, 15, CRGB(0, 45, 8), true);
  drawText("CHRISTMAS", x, 14, CRGB(5, 235, 50), true);
  // Santa hat, holly leaves and animated neon sparkle.
  line(1, 3, 5, 1, CRGB::Red); line(2, 3, 7, 3, CRGB::Red);
  fillBox(1, 3, 7, 1, CRGB::White); pixel(5, 1, CRGB::White);
  pixel(29, 2, CRGB::Green); pixel(30, 1, CRGB::Green); pixel(30, 3, CRGB::Green);
  pixel(31, 2, CRGB::Red);
  snowflake((tick / 2) % MATRIX_WIDTH, 11, CRGB(150, 210, 255));
}

const char *animationName(Animation animation) {
  switch (animation) {
    case Animation::Tree: return "tree";
    case Animation::Santa: return "santa";
    case Animation::Sleigh: return "sleigh";
    case Animation::Greeting: return "greeting";
    case Animation::Flight: return "flight";
    default: return "auto";
  }
}

Animation parseAnimation(const String &name) {
  if (name == "tree") return Animation::Tree;
  if (name == "santa") return Animation::Santa;
  if (name == "sleigh") return Animation::Sleigh;
  if (name == "greeting") return Animation::Greeting;
  if (name == "flight") return Animation::Flight;
  return Animation::Auto;
}

Animation currentAnimation() {
  if (settings.animation != Animation::Auto) return settings.animation;
  constexpr Animation show[] = {Animation::Tree, Animation::Santa, Animation::Sleigh,
                                Animation::Greeting, Animation::Flight};
  return show[((millis() - animationStartedMs) / 20000UL) % 5];
}

void renderAnimation() {
  static bool wasDisplayEnabled = true;
  bool displayEnabled = true;
  if (schedule.enabled) {
    struct tm localTime;
    if (getLocalTime(&localTime, 0)) {
      uint16_t nowMinute = localTime.tm_hour * 60 + localTime.tm_min;
      if (schedule.onMinute != schedule.offMinute) {
        displayEnabled = schedule.onMinute < schedule.offMinute
                             ? nowMinute >= schedule.onMinute && nowMinute < schedule.offMinute
                             : nowMinute >= schedule.onMinute || nowMinute < schedule.offMinute;
      }
    }
  }
  if (!displayEnabled) {
    if (wasDisplayEnabled) {
      FastLED.clear(true);
      wasDisplayEnabled = false;
    }
    return;
  }
  if (!wasDisplayEnabled) {
    wasDisplayEnabled = true;
    animationStartedMs = millis();
    frameNumber = 0;
    lastFrameMs = 0;
  }

  uint32_t now = millis();
  uint16_t interval = map(settings.speed, 1, 100, 150, 20);
  if (now - lastFrameMs < interval) return;
  lastFrameMs = now;
  ++frameNumber;

  switch (currentAnimation()) {
    case Animation::Tree: animateTrees(frameNumber); break;
    case Animation::Santa: animateSanta(frameNumber); break;
    case Animation::Sleigh: animateSleigh(frameNumber); break;
    case Animation::Greeting: animateGreeting(frameNumber); break;
    case Animation::Flight: animateFlight(frameNumber); break;
    default: break;
  }
  FastLED.show();
}

String jsonEscape(const String &input) {
  String output;
  output.reserve(input.length() + 4);
  for (char c : input) {
    if (c == '\\' || c == '"') output += '\\';
    if (c >= 0x20) output += c;
  }
  return output;
}

void saveDisplaySettings() {
  preferences.begin("xmas", false);
  preferences.putUChar("animation", static_cast<uint8_t>(settings.animation));
  preferences.putUChar("brightness", settings.brightness);
  preferences.putUChar("speed", settings.speed);
  preferences.end();
}

void loadSettings() {
  preferences.begin("xmas", true);
  uint8_t storedAnimation = preferences.getUChar("animation", 0);
  settings.animation = storedAnimation <= static_cast<uint8_t>(Animation::Flight)
                           ? static_cast<Animation>(storedAnimation) : Animation::Auto;
  settings.brightness = constrain(preferences.getUChar("brightness", LED_INTENSITY_DEFAULT),
                                  1, LED_INTENSITY_MAX);
  settings.speed = constrain(preferences.getUChar("speed", 50), 1, 100);
  preferences.end();

  preferences.begin("schedule", true);
  schedule.enabled = preferences.getBool("enabled", SCHEDULE_ENABLED_DEFAULT);
  schedule.onMinute = preferences.getUShort("on", SCHEDULE_ON_MINUTE_DEFAULT);
  schedule.offMinute = preferences.getUShort("off", SCHEDULE_OFF_MINUTE_DEFAULT);
  preferences.end();
  if (schedule.onMinute >= 24 * 60) schedule.onMinute = SCHEDULE_ON_MINUTE_DEFAULT;
  if (schedule.offMinute >= 24 * 60) schedule.offMinute = SCHEDULE_OFF_MINUTE_DEFAULT;
}

String clockText(uint16_t minuteOfDay) {
  char value[6];
  uint8_t hour = minuteOfDay / 60;
  uint8_t minute = minuteOfDay % 60;
  value[0] = '0' + hour / 10;
  value[1] = '0' + hour % 10;
  value[2] = ':';
  value[3] = '0' + minute / 10;
  value[4] = '0' + minute % 10;
  value[5] = '\0';
  return String(value);
}

int16_t parseClock(const String &value) {
  if (value.length() != 5 || value.charAt(2) != ':') return -1;
  if (!isDigit(value.charAt(0)) || !isDigit(value.charAt(1)) ||
      !isDigit(value.charAt(3)) || !isDigit(value.charAt(4))) return -1;
  int hour = value.substring(0, 2).toInt();
  int minute = value.substring(3, 5).toInt();
  if (hour < 0 || hour > 23 || minute < 0 || minute > 59) return -1;
  return hour * 60 + minute;
}

void sendStatus() {
  preferences.begin("wifi", true);
  String ssid = preferences.getString("ssid", WIFI_SSID);
  preferences.end();
  struct tm localTime;
  char localTimeText[24] = "not synchronized";
  if (getLocalTime(&localTime, 0))
    strftime(localTimeText, sizeof(localTimeText), "%Y-%m-%d %H:%M:%S", &localTime);
  String json = "{\"animation\":\"" + String(animationName(settings.animation)) +
                "\",\"brightness\":" + settings.brightness +
                ",\"max_intensity\":" + LED_INTENSITY_MAX +
                ",\"speed\":" + settings.speed +
                ",\"connected\":" + (WiFi.status() == WL_CONNECTED ? "true" : "false") +
                ",\"ssid\":\"" + jsonEscape(ssid) +
                "\",\"ip\":\"" + (WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : String("not connected")) +
                "\",\"hostname\":\"" + DEVICE_HOSTNAME +
                "\",\"local_time\":\"" + localTimeText +
                "\",\"schedule\":{\"enabled\":" + (schedule.enabled ? "true" : "false") +
                ",\"on_time\":\"" + clockText(schedule.onMinute) +
                "\",\"off_time\":\"" + clockText(schedule.offMinute) + "\"}}";
  server.send(200, "application/json", json);
}

void configureWebServer() {
  server.on("/", HTTP_GET, [] { server.send_P(200, "text/html", CONTROL_PAGE); });
  server.on("/api/status", HTTP_GET, sendStatus);
  server.on("/api/settings", HTTP_POST, [] {
    if (!server.hasArg("animation") || !server.hasArg("brightness") || !server.hasArg("speed")) {
      server.send(400, "application/json", "{\"error\":\"missing fields\"}");
      return;
    }
    settings.animation = parseAnimation(server.arg("animation"));
    settings.brightness = constrain(server.arg("brightness").toInt(), 1, LED_INTENSITY_MAX);
    settings.speed = constrain(server.arg("speed").toInt(), 1, 100);
    FastLED.setBrightness(settings.brightness);
    animationStartedMs = millis();
    frameNumber = 0;
    saveDisplaySettings();
    server.send(200, "application/json", "{\"ok\":true}");
  });
  server.on("/api/schedule", HTTP_POST, [] {
    int16_t onMinute = parseClock(server.arg("on_time"));
    int16_t offMinute = parseClock(server.arg("off_time"));
    if (onMinute < 0 || offMinute < 0) {
      server.send(400, "application/json", "{\"error\":\"invalid time\"}");
      return;
    }
    schedule.enabled = server.hasArg("enabled") && server.arg("enabled") == "1";
    schedule.onMinute = onMinute;
    schedule.offMinute = offMinute;
    preferences.begin("schedule", false);
    preferences.putBool("enabled", schedule.enabled);
    preferences.putUShort("on", schedule.onMinute);
    preferences.putUShort("off", schedule.offMinute);
    preferences.end();
    server.send(200, "application/json", "{\"ok\":true}");
  });
  server.on("/api/wifi", HTTP_POST, [] {
    String ssid = server.arg("ssid");
    String password = server.arg("password");
    if (ssid.isEmpty() || ssid.length() > 32 || password.length() > 63) {
      server.send(400, "application/json", "{\"error\":\"invalid credentials\"}");
      return;
    }
    preferences.begin("wifi", false);
    preferences.putString("ssid", ssid);
    preferences.putString("password", password);
    preferences.end();
    server.send(200, "application/json", "{\"ok\":true}");
    delay(500);
    ESP.restart();
  });
  server.onNotFound([] { server.send(404, "application/json", "{\"error\":\"not found\"}"); });
  server.begin();
}

void configureOTA() {
  if (!OTA_ENABLED || otaStarted || WiFi.status() != WL_CONNECTED) return;

  ArduinoOTA.setHostname(DEVICE_HOSTNAME);
  ArduinoOTA.setPort(OTA_PORT);
  if (strlen(OTA_PASSWORD) > 0) ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.onStart([] {
    Serial.println(ArduinoOTA.getCommand() == U_FLASH
                       ? "OTA: firmware update started"
                       : "OTA: filesystem update started");
    FastLED.clear(true);
  });
  ArduinoOTA.onEnd([] { Serial.println("\nOTA: update complete; restarting"); });
  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    Serial.printf("OTA: %u%%\r", total ? (progress * 100U) / total : 0U);
  });
  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("\nOTA error [%u]: ", error);
    switch (error) {
      case OTA_AUTH_ERROR: Serial.println("authentication failed"); break;
      case OTA_BEGIN_ERROR: Serial.println("begin failed"); break;
      case OTA_CONNECT_ERROR: Serial.println("connection failed"); break;
      case OTA_RECEIVE_ERROR: Serial.println("receive failed"); break;
      case OTA_END_ERROR: Serial.println("end failed"); break;
      default: Serial.println("unknown error"); break;
    }
  });
  ArduinoOTA.begin();
  otaStarted = true;
  Serial.printf("OTA ready: %s.local:%u\n", DEVICE_HOSTNAME, OTA_PORT);
}

void configureNetwork() {
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(DEVICE_HOSTNAME);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);

  preferences.begin("wifi", true);
  String ssid = preferences.getString("ssid", WIFI_SSID);
  String password = preferences.getString("password", WIFI_PASSWORD);
  preferences.end();
  if (!ssid.isEmpty() && ssid != "YOUR_WIFI_NAME") {
    Serial.printf("Connecting to Wi-Fi station: %s", ssid.c_str());
    WiFi.begin(ssid.c_str(), password.c_str());
    uint32_t started = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - started < WIFI_CONNECT_TIMEOUT_MS) {
      Serial.print('.');
      delay(250);
    }
    Serial.println();
  } else {
    Serial.println("Wi-Fi is not configured. Set WIFI_SSID and WIFI_PASSWORD in include/config.h.");
  }
  if (WiFi.status() == WL_CONNECTED && MDNS.begin(DEVICE_HOSTNAME))
    MDNS.addService("http", "tcp", 80);
  configTzTime(TIMEZONE, NTP_SERVER_1, NTP_SERVER_2);
  configureWebServer();
  configureOTA();

  if (WiFi.status() == WL_CONNECTED)
    Serial.printf("Wi-Fi: %s (http://%s or http://%s.local)\n", ssid.c_str(), WiFi.localIP().toString().c_str(), DEVICE_HOSTNAME);
  else
    Serial.println("Wi-Fi connection failed; the controller will keep retrying automatically.");
}
} // namespace

void setup() {
  Serial.begin(115200);
  loadSettings();
  FastLED.addLeds<WS2812B, DATA_PIN, GRB>(leds, LED_COUNT).setCorrection(TypicalLEDStrip);
  FastLED.setBrightness(settings.brightness);
  FastLED.setMaxPowerInVoltsAndMilliamps(5, MAX_MILLIAMPS);
  fill_solid(leds, LED_COUNT, CRGB::Black);
  FastLED.show();
  random16_add_entropy(esp_random());
  animationStartedMs = millis();
  configureNetwork();
}

void loop() {
  if (!otaStarted && WiFi.status() == WL_CONNECTED) configureOTA();
  if (otaStarted) ArduinoOTA.handle();
  server.handleClient();
  renderAnimation();
  delay(1);
}

