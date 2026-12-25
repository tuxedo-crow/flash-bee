#include <cassert>
#include <cstdio>
#include <initializer_list>
#include "clear_gate.h"
#include "confirm_gate.h"

// loop() order: sensor (strikes), ageing, blindTick(), gapClearTick().
struct Sim {
  Stats s = {};
  ConfirmGate g = {};
  BlindWatch b = {};
  uint32_t now;
  bool blind = false;                                      // lost, muted or held back by noise: strikes are not used
  bool away = false;                                       // strikes are used, but another page or message covers Main
  explicit Sim(uint32_t t0) : now(t0) {}
  void pass() {
    ageCap(s, now);
    gateAge(g, now);
    blindTick(b, blind, now);
    gapClearTick(b, s, blind || away, now);
  }
  void wait(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i += 500) { now += 500; pass(); }
  }
  void minutes(uint32_t m) { wait(m * 60000UL); }
  void strike(uint8_t d) {
    if (blind) return;
    bool c = gateConfirms(g, s, now);
    if (c) gatePromote(s, g, now);
    addStrike(s, 1, d, now, c);
    if (!c) gateHold(g, 1, d, now);
  }
  void shelter() {                                         // two close strikes; the countdown starts at the second
    strike(5);
    wait(20000);
    strike(5);
    assert(s.clearRunning && s.clearFromMs == now);
    pass();
  }
  bool due() const { return s.clearDoneShow && !s.clearRunning; }
  bool green() const { return clearGreen(b, s); }
  bool orange() const { return clearOrange(b, s); }
  bool lit() const { return clearOrangeHolds(b, s, blind, now); }
};

int main() {
  for (uint32_t t0 : {5000u, UINT32_MAX - 600000u, UINT32_MAX - 1800000u}) {   // the millis rollover inside the countdown
    Sim ok(t0);                                            // a sensor that worked all the time
    ok.shelter();
    ok.minutes(30);
    assert(ok.green() && !ok.orange());
    ok.wait(20000);
    ok.blind = true;                                       // muted or noisy after a clean countdown: no green, and no orange either
    ok.wait(500);
    assert(!ok.green() && !ok.orange() && !ok.lit());
    ok.blind = false;
    ok.wait(500);
    assert(!ok.green() && !ok.orange());

    Sim gap(t0);                                           // blind from minute 1 to 28: strikes there restarted nothing
    gap.shelter();
    gap.minutes(1);
    gap.blind = true;
    gap.minutes(20);
    gap.strike(5);
    gap.minutes(7);
    gap.blind = false;
    gap.minutes(2);
    assert(gap.due() && !gap.green() && gap.orange());

    Sim page(t0);                                          // another page is open at the end: the orange minute waits for Main
    page.shelter();
    page.minutes(5);
    page.blind = true;
    page.minutes(1);
    page.blind = false;
    page.away = true;
    page.minutes(27);
    assert(page.due() && page.orange() && page.lit());
    page.away = false;
    page.wait(59000);
    assert(page.orange() && !page.green());
    page.wait(1500);
    assert(!page.orange() && !page.green());

    Sim one(t0);                                           // one pass is enough
    one.shelter();
    one.minutes(10);
    one.blind = true;
    one.wait(500);
    one.blind = false;
    one.minutes(20);
    assert(one.due() && !one.green() && one.orange());

    Sim before(t0);                                        // a gap before the countdown does not matter
    before.blind = true;
    before.minutes(5);
    before.blind = false;
    before.wait(1000);
    before.shelter();
    before.minutes(30);
    assert(before.green());

    Sim two(t0);                                           // one gap before it and one inside it
    two.blind = true;
    two.minutes(2);
    two.blind = false;
    two.wait(1000);
    two.shelter();
    two.minutes(5);
    two.blind = true;
    two.minutes(1);
    two.blind = false;
    two.minutes(24);
    assert(two.due() && !two.green() && two.orange());

    // Still blind when it ends: the minute of the message starts when strikes count again.
    Sim late(t0);
    late.shelter();
    late.minutes(20);
    late.blind = true;
    late.minutes(10);
    assert(late.s.clearDoneShow && late.lit());            // SHELTER is over: the reason stays on the screen for a minute
    late.wait(CLEAR_SHOW_MS - 1000);
    assert(late.lit());
    late.wait(2000);
    assert(!late.lit());
    late.minutes(34);
    assert(late.due() && !late.green() && late.orange());
    late.blind = false;
    late.wait(CLEAR_SHOW_MS - 1000);
    assert(late.due() && !late.green() && late.orange() && late.lit());
    late.wait(2000);
    assert(!late.s.clearDoneShow);

    Sim again(t0);                                         // a new countdown after the gap is a clean one
    again.shelter();
    again.blind = true;
    again.minutes(5);
    again.blind = false;
    again.wait(1000);
    again.strike(8);
    again.minutes(30);
    assert(again.green());

    // The countdown starts back at the first strike, confirmed 13 min later, and the gap lies between the two.
    Sim back(t0);
    back.strike(5);
    uint32_t first = back.now;
    back.minutes(1);
    back.blind = true;
    back.minutes(11);
    back.blind = false;
    back.minutes(1);
    back.strike(24);
    assert(back.s.clearRunning && back.s.clearFromMs == first);
    back.minutes(17);
    assert(back.due() && !back.green() && back.orange());
  }

  // One lost strike 20 ms after the start, and a pass that comes 5 s late after the end: orange until the message goes.
  Sim slow(1000);
  slow.shelter();
  slow.now += 20;
  blindTick(slow.b, true, slow.now);
  slow.minutes(30);
  assert(slow.orange());
  slow.wait(CLEAR_SHOW_MS - 1000);
  slow.now += 990;
  slow.pass();
  assert(slow.due() && slow.orange() && !slow.green());
  // blindTick() at once can use a newer time than the pass that follows
  blindTick(slow.b, true, slow.now + 3);
  blindTick(slow.b, false, slow.now);
  assert(slow.b.seen);

  // Forgotten once it cannot matter, so a gap never comes back after half a millis() turn.
  Sim old(1000);
  old.blind = true;
  old.pass();
  old.blind = false;
  old.wait(CLEAR_MS + ALERT_WINDOW_MS);
  assert(old.b.seen);
  old.wait(500);
  assert(!old.b.seen);

  // Muted when a countdown ends, and left like that: the message is dropped after 12 h.
  Sim days(5000);
  days.shelter();
  days.minutes(29);
  days.blind = true;
  days.minutes(12 * 60 - 30);
  assert(days.due() && days.orange());
  days.minutes(4);
  assert(!days.s.clearDoneShow);

  // A real alert: a waiting strike, ACTIVITY or SHELTER, and the orange message. Not a calm device or the green one.
  Sim on(1000);
  assert(!realAlertOn(on.s, on.g, on.b, on.now));
  on.strike(5);
  assert(realAlertOn(on.s, on.g, on.b, on.now));
  Sim after(1000);
  after.shelter();
  assert(realAlertOn(after.s, after.g, after.b, after.now));
  after.minutes(30);
  assert(after.green() && !realAlertOn(after.s, after.g, after.b, after.now));
  Sim gap(1000);
  gap.shelter();
  blindTick(gap.b, true, gap.now + 1);
  gap.minutes(30);
  assert(gap.orange() && realAlertOn(gap.s, gap.g, gap.b, gap.now));
  puts("ok: no ALL CLEAR after a gap in the countdown");
}
