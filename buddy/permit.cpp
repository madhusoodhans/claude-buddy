// The permission card: Claude Code wants to run something and the Mac asked us
// (P message, PROTOCOL.md). Shows what it is, a countdown, Deny / Allow, and when
// Claude offers one, Always (like the terminal's "Yes, and don't ask again for ...").
// The answer goes back as "R|id|allow", "R|id|always" or "R|id|deny". With no answer
// before the countdown ends, Claude asks in the terminal instead, so ignoring it is safe.
//
// A press counts only if it starts after the card has been up for a moment, so a
// finger that was already on the glass can't answer by accident.

#include <cheeko_board.h>

#include "model.h"
#include "ui.h"

namespace permit {

using namespace ui;
using board::fb;

static constexpr uint32_t ARM_MS = 700;      // ignore taps this long after the card appears
static constexpr uint32_t RESULT_MS = 1100;  // how long "Allowed" / "Denied" stays up
static constexpr int BTN_Y = 228, BTN_H = 44;
static constexpr int DENY_X = 22, ALLOW_X = 124, BTN_W = 94;
static constexpr int ALWAYS_Y = 186, ALWAYS_H = 36;  // the Always button, above Deny / Allow

static int result = 0;  // 1 allowed, 2 always allowed, -1 denied, shown until resultUntil
static uint32_t resultUntil = 0;
static bool pressing = false;
static int pressX, pressY;
static uint32_t pressAt = 0;

bool showing(uint32_t now) {
  if (permission.active && (int32_t)(now - permission.until) > 0) permission.active = false;  // the Mac gave up
  return permission.active || (int32_t)(resultUntil - now) > 0;
}

// Word-wraps s into up to maxLines lines of at most maxW pixels; the last line gets "..." if cut.
static int wrap(const char* s, const AaFont& f, int maxW, char out[][64], int maxLines) {
  int n = 0;
  while (*s && n < maxLines) {
    while (*s == ' ') ++s;
    int len = 0, lastSpace = -1, w = 0;
    char* line = out[n];
    while (s[len] && len < 63) {
      char c[2] = {s[len], 0};
      int cw = aa::textWidth(c, f);
      if (w + cw > maxW) break;
      w += cw;
      if (s[len] == ' ') lastSpace = len;
      ++len;
    }
    if (s[len] && s[len] != ' ' && lastSpace > 0) len = lastSpace;  // break between words when we can
    memcpy(line, s, len);
    line[len] = 0;
    s += len;
    ++n;
  }
  if (*s && n > 0) {  // more text than lines: end the last one with "..."
    char* last = out[n - 1];
    char tmp[72];
    snprintf(tmp, sizeof(tmp), "%s...", last);
    aa::fit(tmp, f, maxW, last, 64);
    if (!strstr(last, "...")) strlcat(last, "...", 64);
  }
  return n;
}

static void answer(int verdict, uint32_t now) {  // 1 allow, 2 always, -1 deny
  bool allow = verdict > 0;
  char line[48];
  snprintf(line, sizeof(line), "R|%s|%s", permission.id, verdict == 2 ? "always" : allow ? "allow" : "deny");
  sendToMac(line);
  permission.active = false;
  result = verdict;
  resultUntil = now + RESULT_MS;
  if (soundOn) {
    if (allow) board::sfx({{988, 50}, {1319, 90}});
    else board::sfx({{523, 70}, {392, 110}});
  }
}

void draw(uint32_t now) {
  fb->fillScreen(BG);
  if (!permission.active) {  // the answer, briefly
    uint16_t c = result > 0 ? GREEN : RED;
    aa::disc(120, 128, 42, c);
    if (result > 0) {
      aa::line(100, 130, 114, 144, 7, BG);
      aa::line(114, 144, 142, 112, 7, BG);
    } else {
      aa::line(104, 112, 136, 144, 7, BG);
      aa::line(136, 112, 104, 144, 7, BG);
    }
    centered(120, 206, result == 2 ? "Always allowed" : result > 0 ? "Allowed" : "Denied", fontTitle, TEXT);
    return;
  }

  // What Claude wants
  float t = now / 1000.0f;
  spark(120 - aa::textWidth("Claude asks", fontSmall) / 2 - 14, 25, 6 + sinf(t * 6), 0, AMBER, 2.2f);
  aa::text(120 + 8, 30, "Claude asks", fontSmall, DIM, aa::Align::Center);
  centered(120, 66, permission.title, fontTitle, TEXT, 210);

  // With an Always button the detail box and the countdown move up to make room.
  bool always = permission.always[0];
  int boxH = always ? 76 : 116, lineMax = always ? 4 : 6;
  aa::roundRect(12, 78, 216, boxH, 14, CARD);
  char lines[6][64];
  int n = wrap(permission.detail[0] ? permission.detail : "(no details)", fontSmall, 192, lines, lineMax);
  for (int i = 0; i < n; ++i) aa::text(24, 98 + i * 17, lines[i], fontSmall, TEXT);

  // Countdown: when it runs out, the terminal asks instead
  uint32_t total = max<uint32_t>(1, permission.until - permission.shownAt);
  uint32_t left = (int32_t)(permission.until - now) > 0 ? permission.until - now : 0;
  int bw = (int)(216 * (float)left / total);
  int barY = always ? 160 : 202;
  aa::roundRect(12, barY, 216, 4, 2, TRACK);
  if (bw > 4) aa::roundRect(12, barY, bw, 4, 2, DIM);
  char secs[48];
  snprintf(secs, sizeof(secs), "%us left, then ask in terminal", (unsigned)((left + 999) / 1000));
  centered(120, barY + 17, secs, fontTiny, FAINT);

  bool armed = now - permission.shownAt > ARM_MS;
  bool live = pressing && (int32_t)(pressAt - permission.shownAt) >= (int32_t)ARM_MS;
  bool overDeny = live && pressY >= BTN_Y && pressX < 120, overAllow = live && pressY >= BTN_Y && pressX >= 120;
  if (always) {
    bool over = live && pressY >= ALWAYS_Y - 4 && pressY < BTN_Y;
    aa::roundRect(DENY_X, ALWAYS_Y, ALLOW_X + BTN_W - DENY_X, ALWAYS_H, ALWAYS_H / 2, over ? FAINT : PILL);
    char label[64], fitted[64];
    snprintf(label, sizeof(label), "Always: %s", permission.always);
    aa::fit(label, fontSmall, 172, fitted, sizeof(fitted));
    aa::text(120, ALWAYS_Y + 23, fitted, fontSmall, armed ? CLAY : CLAY_SLEEP, aa::Align::Center);
  }
  aa::roundRect(DENY_X, BTN_Y + 6, BTN_W, BTN_H, BTN_H / 2, overDeny ? FAINT : PILL);
  aa::roundRect(ALLOW_X, BTN_Y + 6, BTN_W, BTN_H, BTN_H / 2, overAllow ? CLAY_DARK : (armed ? CLAY : CLAY_SLEEP));
  aa::text(DENY_X + BTN_W / 2, BTN_Y + 34, "Deny", fontBody, TEXT, aa::Align::Center);
  aa::text(ALLOW_X + BTN_W / 2, BTN_Y + 34, "Allow", fontBody, TEXT, aa::Align::Center);
}

// Call with every touch reading, card or not. Buttons answer on release, and only
// for a press that began after the card had been up for ARM_MS.
void touch(bool down, int x, int y, uint32_t now) {
  bool began = down && !pressing;
  bool ended = !down && pressing;
  if (began) pressAt = now;
  if (down) {
    pressX = x;
    pressY = y;
  }
  pressing = down;
  if (!ended || !permission.active) return;
  if ((int32_t)(pressAt - permission.shownAt) < (int32_t)ARM_MS) return;
  if (permission.always[0] && pressY >= ALWAYS_Y - 4 && pressY < BTN_Y) {
    if (pressX >= DENY_X - 4 && pressX < ALLOW_X + BTN_W + 4) answer(2, now);
    return;
  }
  if (pressY < BTN_Y - (permission.always[0] ? 0 : 10)) return;
  if (pressX >= DENY_X - 6 && pressX < DENY_X + BTN_W + 4) answer(-1, now);
  else if (pressX >= ALLOW_X - 4 && pressX < ALLOW_X + BTN_W + 6) answer(1, now);
}

}  // namespace permit
