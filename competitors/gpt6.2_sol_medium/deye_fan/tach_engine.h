#pragma once

#include <stdint.h>

// IRAM_ATTR est fourni par Arduino. Sur banc logiciel, ce fichier est aussi
// compilable par un compilateur hôte, avec un temps simulé.
#if defined(ARDUINO_ARCH_ESP8266)
#include <Arduino.h>
#define TACH_INLINE inline __attribute__((always_inline))
#else
#define TACH_INLINE inline
#endif

namespace tach {
constexpr uint16_t MIN_RATIO = 50;
constexpr uint16_t MAX_RATIO = 800;
constexpr uint32_t MIN_PERIOD = 4000;    // 7500 tr/min avec 2 impulsions/tour
constexpr uint32_t MAX_PERIOD = 250000;  // 120 tr/min
constexpr uint32_t IDLE_US = 4000;
constexpr uint32_t Q = 16384;
static_assert(uint64_t(MAX_PERIOD) * Q + Q / 2 <= UINT32_MAX,
              "Produit de demi-periode hors plage");

struct Channel {
  uint32_t inputEdge, estimate, expires, next, half, outputEdge, outputPeriod;
  uint32_t resyncs;
  uint16_t scale;      // arrondi de Q / (2 * ratio)
  uint8_t samples;     // 0, 1 ou 2 périodes cohérentes
  bool seeded, running, sink, haveOutputEdge;
};

inline uint16_t ratioScale(uint16_t ratio100) {
  return (Q * 50 + ratio100 / 2) / ratio100; // division hors ISR
}

TACH_INLINE bool due(uint32_t now, uint32_t deadline) {
  return int32_t(now - deadline) >= 0;
}

TACH_INLINE void capture(volatile Channel& c, uint32_t now) {
  if (!c.seeded) {
    c.seeded = true;
    c.inputEdge = now;
    return;
  }
  const uint32_t elapsed = now - c.inputEdge;
  const uint32_t old = c.estimate;
  // Ne pas avancer la référence sur un glitch hors plage. Ne pas imposer
  // une fraction de l'ancienne période ici : cela aliaserait un vrai
  // redémarrage du ventilateur à plus du double de sa vitesse précédente.
  if (elapsed < MIN_PERIOD) return;
  c.inputEdge = now;
  if (elapsed > MAX_PERIOD) {
    c.estimate = 0;
    c.samples = 0;
    return;
  }
  // Un changement brutal doit se confirmer avec une seconde période.
  if (!old || elapsed > old + (old >> 1) || elapsed < old - (old >> 2)) {
    c.estimate = elapsed;
    c.samples = 1;
  } else {
    c.estimate = (3 * old + elapsed + 2) >> 2;
    c.samples = 2;
  }
  const uint32_t limit = 3 * c.estimate;
  c.expires = now + (limit < 120000 ? 120000 : limit);
}

TACH_INLINE uint32_t step(volatile Channel& c, uint32_t now) {
  if (c.seeded && ((c.samples && due(now, c.expires)) ||
                   (!c.samples && now - c.inputEdge > MAX_PERIOD))) {
    c.seeded = false;
    c.samples = 0;
    c.estimate = 0;
  }
  if (c.samples < 2) {
    c.sink = c.running = c.haveOutputEdge = false;
    c.outputPeriod = c.half = 0;
    return IDLE_US;
  }

  if (!c.running || due(now, c.next)) {
    if (!c.running) {
      c.running = true;
      c.next = now;
    }
    c.sink = !c.sink;
    if (c.sink) {
      // Une seule mise à jour par cycle complet : deux demi-périodes égales
      // en consigne, même si le ratio change au milieu d'un cycle.
      c.half = (c.estimate * c.scale + Q / 2) >> 14;
      if (c.haveOutputEdge) c.outputPeriod = now - c.outputEdge;
      c.outputEdge = now;
      c.haveOutputEdge = true;
    }
    const uint32_t span = c.half;
    // Un long retard ne doit pas créer un train de fronts de rattrapage.
    // Pour les petits retards, conserver la phase de l'horloge.
    if (now - c.next >= (span >> 2)) {
      ++c.resyncs;
      c.next = now;
    }
    c.next += span;
  }
  const uint32_t edgeWait = c.next - now;
  const uint32_t lossWait = c.expires - now;
  return edgeWait < lossWait ? edgeWait : lossWait;
}
}  // namespace tach

#undef TACH_INLINE
