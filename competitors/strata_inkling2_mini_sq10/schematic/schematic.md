# Deye Fan Tach Simulator — Schematic

## Overview

Two channels (9cm Noctua and 6cm Noctua), each:
- Input: Noctua tach → resistor divider + Schmitt trigger → ESP8266 GPIO
- Output: ESP8266 GPIO → open-collector transistor → inverter tach pin
- Power: 12V from fan connector → buck converter → 5V → Wemos 5V pin
- LED: D5 (active simulation indicator)

## Power Supply

```
Fan connector (+12V) ──┬──> Buck converter (12V → 5V, e.g. MP1584 / LM2596)
                       │
                       └──> 5V → Wemos D1 Mini V2.3.0 (5V pin)
                            (Wemos V2.3.0 onboard regulator: accepts 5V, max 5.5V)
```

The two fan connectors are not necessarily powered at the same time or at the same
voltage. The buck converter must handle 9–15V input. Use a buck with wide input
range (9–18V). The Wemos is powered from the buck output. If only one connector
is powered, the buck still works (input 9–15V). If both are powered, the buck
must be fed from the highest available 12V line (or use a diode-OR / ideal diode
 to combine the two 12V lines).

```
Connector A (+12V) ── diode ──┐
                              ├──> Buck (12V → 5V) ──> Wemos 5V pin
Connector B (+12V) ── diode ──┘
```

Use a diode (e.g. 1N4007 or Schottky) per connector to OR the two 12V lines.

## Input Circuit (Noctua tach → ESP8266)

Noctua tach output: 3-wire fan, tach is a pulse train at 12V (open collector or
push-pull depending on fan). We must handle 3.3V, 5V, or 12V input from the inverter.

```
Noctua tach (12V) ── R1 (10k) ──┬── Schmitt trigger (74HC14 or transistor)
                                │
                                └── R2 (100k) ── GND
                                    (divider to ~3.3V max)

Schmitt trigger output ── ESP8266 GPIO (D1 for 9cm, D2 for 6cm)
```

Alternative (transistor stage):
```
Noctua tach (12V) ── R1 (10k) ── base of NPN (2N2222)
                        collector ── 3.3V (via resistor)
                        emitter ── GND
                        base ── ESP8266 GPIO (D1/D2)
```

The divider + Schmitt trigger ensures the input is safe for the ESP8266 (max 3.3V)
regardless of whether the inverter tach is 3.3V, 5V or 12V.

## Output Circuit (ESP8266 → Inverter tach)

The inverter drives the tach pin. We drive it as open-collector (active-low).
The inverter's tach pin is pulled up by the inverter (or by a resistor) to its
voltage (3.3V, 5V or 12V). Our transistor stage pulls the pin low when the ESP
outputs LOW, and leaves it floating (high) when the ESP outputs HIGH.

```
ESP8266 GPIO (D3/D4) ── R3 (1k) ── base of NPN (2N2222)
                        collector ── inverter tach pin
                        emitter ── GND
```

The inverter tach pin is pulled up by the inverter (or by a resistor) to its
voltage. Our transistor pulls it low when the ESP outputs LOW.

## LED

```
ESP8266 D5 ── R4 (330Ω) ── LED (green) ── GND
```

LED is HIGH when the system is actively simulating RPM (tach input being read),
LOW when waiting.

## Wiring Summary

| Component | Pin | Connection |
|-----------|-----|------------|
| 9cm Noctua tach | D1 | divider + Schmitt trigger |
| 6cm Noctua tach | D2 | divider + Schmitt trigger |
| 9cm output | D3 | open-collector transistor → inverter tach 9cm |
| 6cm output | D4 | open-collector transistor → inverter tach 6cm |
| LED | D5 | 330Ω → green LED → GND |
| Power | 5V | buck (12V → 5V) → Wemos 5V pin |
