#include "../deye_fan/tach_engine.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

int main() {
  for (uint16_t r = tach::MIN_RATIO; r <= tach::MAX_RATIO; ++r) {
    for (uint32_t t : {tach::MIN_PERIOD, tach::MAX_PERIOD}) {
      const auto q = tach::ratioScale(r);
      const uint32_t half = (t * q + tach::Q / 2) >> 14;
      const double want = 50.0 * t / r;
      // Bornes de l'arrondi du facteur Q14 puis de la demi-période.
      const double errorBound = double(t) / (2 * tach::Q) + 0.5;
      assert(half >= 250 && half <= tach::MAX_PERIOD);
      assert(half >= want - errorBound && half <= want + errorBound);
    }
  }

  tach::Channel nine{}, six{};
  nine.scale = tach::ratioScale(300);
  six.scale = tach::ratioScale(200);
  uint32_t nCycles = 0, sCycles = 0;
  for (uint32_t us = 0; us < 1100000; ++us) {
    if (us <= 600000 && us % 18750 == 0) tach::capture(nine, us);
    if (us % 10000 == 0) tach::capture(six, us);
    if (us == 15000 || us == 30100) tach::capture(six, us); // second = glitch bref
    // Horloge simulée idéale, alimentant chaque canal à sa propre échéance.
    const bool nWasLow = nine.sink, sWasLow = six.sink;
    tach::step(nine, us);
    tach::step(six, us);
    if (!nWasLow && nine.sink && nine.outputPeriod) {
      assert(nine.outputPeriod >= 6248 && nine.outputPeriod <= 6252);
      ++nCycles;
    }
    if (!sWasLow && six.sink && six.outputPeriod && us >= 100000) {
      assert(six.outputPeriod == 5000);
      ++sCycles;
    }
    if (us >= 720000) assert(!nine.running && !nine.sink && !nine.outputPeriod);
  }
  assert(nCycles > 100 && sCycles > 150 && six.running);
  for (uint32_t us = 1110000; us <= 1130000; us += 10000) {
    tach::capture(nine, us);
    tach::step(nine, us);
    assert(nine.running == (us == 1130000));
  }

  // Expiration et échéances après le bouclage de micros() à 32 bits.
  tach::Channel wrap{};
  wrap.scale = tach::ratioScale(100);
  tach::capture(wrap, 0xffffb000u);
  tach::capture(wrap, 0xffffd710u);
  tach::capture(wrap, 0xfffffe20u);
  assert(tach::step(wrap, 0xfffffe20u) == 5000 && wrap.sink);
  const uint32_t dueAt = wrap.next;
  assert(tach::step(wrap, dueAt - 1) == 1 && wrap.sink);
  assert(tach::step(wrap, dueAt) == 5000 && !wrap.sink);
  // Une IRQ trop tardive recale la phase au lieu de créer un front proche.
  assert(tach::step(wrap, dueAt + 6500) == 5000);
  assert(wrap.resyncs == 1 && wrap.next == dueAt + 11500);
  assert(tach::step(wrap, wrap.expires) == tach::IDLE_US && !wrap.sink);

  // Le nouveau ratio est pris au début d'un cycle, jamais à mi-cycle.
  tach::Channel change{};
  change.scale = tach::ratioScale(100);
  tach::capture(change, 0);
  tach::capture(change, 20000);
  tach::capture(change, 40000);
  assert(tach::step(change, 40000) == 10000);
  change.scale = tach::ratioScale(200);
  assert(tach::step(change, 50000) == 10000);
  assert(tach::step(change, 60000) == 5000);
  // Une accélération par un facteur supérieur à 2 se verrouille
  // sur la nouvelle période, sans compter un front sur deux.
  tach::capture(change, 65000);
  tach::capture(change, 71500);
  assert(change.samples == 1 && change.outputPeriod == 20000);
  assert(tach::step(change, 71500) == tach::IDLE_US && !change.running);
  tach::capture(change, 78000);
  assert(change.samples == 2 && change.estimate == 6500);
  assert(tach::step(change, 78000) == 1625 && change.running);

  std::puts("Tach: ratios, canaux, expiration, reprise, wrap, retard et transition OK");
}
