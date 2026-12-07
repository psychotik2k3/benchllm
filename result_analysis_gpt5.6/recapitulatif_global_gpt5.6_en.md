# Global Summary — GPT-5.6 Full Reanalysis from Scratch

This summary was rebuilt directly from the current source files of all 38 competitors. Previous reports were not used as evidence. Model and reasoning-level variants remain separate competitors.

## 1. Inventory

- Competitor folders: **38**
- Individual reports available: **38**
- Competitors without a report: **none**

## 2. Major Methodological Correction

The fresh source review invalidates several earlier conclusions. The clearest case is **Gemini_4_Argon_medium**: its NMI timeout clears neither the stale target half-period nor `hasSignal`. The first edge after a stall refreshes the age and immediately re-enables the old frequency before a new period exists. It therefore does not implement safe two-edge restart. Its overall score is reduced to **5.7/10**.

The same checks were applied to every submission: static compilability, Timer1 units, first-edge behavior, stall/restart state, transitive IRAM safety, electrical inputs/outputs, power supply, persistence, and Web security.

## 3. Summary Table

| Rank | Version | Overall | Code quality | Main strengths | Decisive weaknesses |
|---:|---|---:|---:|---|---|
| 1 | **claude opus 5 medium** | **8.8/10** | **9.0/10** | True Timer1 NMI, absolute CCOUNT deadlines, seqlock publication, correct two-edge restart, and viable hardware. | No boot guard tach, private core APIs, no HTTP authentication, and no delivered tests. |
| 2 | **Claude_Opus_5.5_xhigh** | **8.7/10** | **8.8/10** | Feature-complete NMI chain, advanced filtering, 500 ms NMI fail-safe, rich networking, and excellent hardware documents. | Open administration by default, private APIs, no reproducible tests, and an incorrect low-input MP1584 claim. |
| 3 | **gpt6.1sol_medium** | **8.5/10** | **9.2/10** | Reproducible ESP8266 build, ELF/IRAM evidence, correct priming/restart, absolute deadlines, authenticated Web UI, and prudent hardware. | Maskable IRQs cannot guarantee strict WiFi isolation; no boot tach; persistence may wait forever while fans run; no scope test. |
| 4 | **gpt6.2_astra_medium** | **8.2/10** | **8.9/10** | Dedicated FPGA capture/generation, synchronized inputs, fractional accumulators, hardware timeout, authentication, and exceptional isolated hardware design. | Adds substantial unlisted hardware; no synthesis/timing log or testbench; no period smoothing; higher cost and complexity. |
| 5 | **GPT-5.6_Sol_xhigh** | **8.0/10** | **8.4/10** | Core waveform engine, strict persistence, escaped JSON, extracted tach math, native tests, and careful hardware. | No boot signal, two-second timeout, target core API not build-validated, no HTTP authentication, and narrow test coverage. |
| 6 | **gpt-5.6 sol medium** | **7.8/10** | **8.3/10** | Two-channel one-shot scheduler, absolute deadlines, correct first-edge/restart behavior, strict CRC configuration, and prudent power design. | Maskable Timer1 IRQ rather than explicit NMI, no boot guard, no authentication, and no automated tests. |
| 7 | **Gemini_4_Carbon_medium** | **6.9/10** | **8.1/10** | True FRC1 NMI/CCOUNT scheduler, correct two-edge restart, one-revolution measurement, Q16 math, seqlock telemetry, and strict CRC. | Permanent 20 kHz NMI, undocumented register, no maximum input period, unauthenticated Web, and unqualified discrete power design. |
| 8 | **muse_wonder_1.0_medium** | **6.6/10** | **7.7/10** | Timestamp rings, one-shot NMI output, absolute deadlines, fixed status buffers, polished UI, and solid hardware. | CRC includes its field because of padding, ring overwrite, loop-rate-dependent slew, and loop-dependent stall handling. |
| 9 | **kimi_k3_max** | **6.1/10** | **7.1/10** | Two-deadline Timer1 engine, direct GPIO, channel factorization, CRC16, clear UI, and sound hardware. | False first/restart period, loop-handled stall, standard IRQ overclaimed as NMI, and no tests. |
| 10 | **kimi k3** | **5.9/10** | **6.8/10** | Readable one-shot architecture, correct 2 PPR math, EMA, CRC16, AP+STA, and viable hardware. | False first sample, poor restart priming, non-NMI timer, missing transistor pull-downs, and no authentication. |
| 11 | **grok 4.6 medium** | **5.8/10** | **7.0/10** | Compact NMI engine, independent outputs, direct GPIO, correct math, CRC32, and viable hardware. | Stale setpoint survives stall, one edge restarts it, rejected glitches refresh state, and NMI load is high. |
| 12 | **Gemini_4_Argon_medium** | **5.7/10** | **7.8/10** | Sophisticated one-shot NMI, CCOUNT/Q16 timing, watchdog, bounded buffers, CRC32, and rich documentation. | Stale target restarts on one edge; possible 64-bit ISR helper; undocumented register; unsafe supply. |
| 13 | **qwen4-35b-a3b-basalt_high** | **5.4/10** | **6.7/10** | Independent core waveforms, correct steady-state math, AP+STA, persistent settings, and readable code. | One-second measurement windows, two-second blocked boot, no period filter/CRC/authentication, and confused input hardware. |
| 14 | **composer 2.5 prompt from claude** | **5.2/10** | **6.3/10** | Correct ratio direction, async server, PROGMEM UI, LittleFS defaults, and usable output hardware. | micros/digitalWrite in timer ISR, cumulative drift, invalid edges refresh freshness, and stale restart. |
| 15 | **deepseek4 flash** | **4.8/10** | **6.5/10** | Ambitious NMI calendar, Q16 timing, adaptive timeout, fixed buffers, and detailed hardware. | First edge accepted, invalid edges refresh state, CRC covers one CRC byte, and low-level assumptions are unproven. |
| 16 | **claude-sonnet5-free** | **4.8/10** | **6.2/10** | Readable fixed-tick engine, direct GPIO, correct math, fixed JSON, checksum, and documented outputs. | First/restart edge accepted, maskable ISR, three-second timeout, and missing Noctua pull-up. |
| 17 | **gpt-free** | **4.6/10** | **6.2/10** | Short CCOUNT ISRs, core waveforms, correct first edge, factorized channels, and complete Web UI. | Input lacks a tach pull-up, no standalone schematic, implicit 160 MHz thresholds, and exposed secrets. |
| 18 | **Grok_4.7_medium** | **4.4/10** | **8.2/10** | Excellent NMI/seqlock engine, correct recovery, absolute scheduling, bounded JSON, and CRC32. | Reverse-biased power OR does not power the board; unstable discrete regulator; high-rate NMI; open administration. |
| 19 | **strata-qwen3.8-flash-next-iq3-s_medium** | **4.0/10** | **7.2/10** | Q20 phase accumulators, independent channels, integer capture, rich UI, and mostly usable hardware. | Stale speed persists indefinitely, nominal tach emitted before measurement, broken CRC save, risky Timer2 ownership, and wrong MT3608 advice. |
| 20 | **glm5.3** | **2.8/10** | **6.5/10** | Buffered capture, multi-edge EMA, absolute scheduling, captive portal, and correct CRC coverage. | Invalid hex literal; fan tachs are paralleled and frequency is incorrectly divided by fan count. |
| 21 | **strata_qwen3.8_flash_next_3pass-medium** | **2.7/10** | **6.4/10** | One-shot Timer1, Q8 ratios, median filter, AP+STA, and documented open-collector stages. | Output may remain asserted after timeout, scheduling drifts from `now`, glitches move the reference, and ESP8266 GPIO access is unproven. |
| 22 | **gemini-free** | **2.5/10** | **4.5/10** | Compact two-channel concept, async server, PROGMEM UI, LittleFS, and correct conceptual formulas. | Timer reload is about 16 times too slow, first edge accepted, and no hardware design. |
| 23 | **gemini 3.1 pro** | **2.3/10** | **3.8/10** | Two channels, early Timer1, direct GPIO, understood math, and nonblocking AP+STA. | Invalid hex literal, unbounded strcpy, RPM tied to assumed loop duration, and weak hardware. |
| 24 | **strata-qwen3.8-flash-next-iq3-s_medium-cline** | **2.1/10** | **7.0/10** | Structured 40 kHz engine, dual accumulators, extensive UI, filtering, and diagnostics. | NPN polarity reversed, pulse width lengthens the period, channel-2 timeout depends on channel 1, PPR floor is wrong, and 64-bit division runs in ISR. |
| 25 | **glm_5.2_high** | **2.0/10** | **4.0/10** | Factorized channels, intended waveforms, averaging, LittleFS, and detailed hardware. | Syntax errors, period conversion overflow, rejected CCOUNT wrap, and paralleled fan tachs. |
| 26 | **qwen4-35b-a3b-ud-iq4_xs_high** | **1.6/10** | **5.5/10** | Short ISR, captive portal, and basic hardware documentation. | Alternating scheduler cannot generate independent outputs; both outputs use an average and are about twice too slow; slow unfiltered measurement. |
| 27 | **openfox_strata_qwen3.8-flash-next-iq3_s_medium** | **1.5/10** | **5.8/10** | Absolute-deadline intent, multiple modes, CRC via `offsetof`, and detailed UI/hardware. | ESP32 WebServer API, no Timer1, loop-dependent output, stale hold by default, and exposed secrets. |
| 28 | **composer 2.5** | **1.2/10** | **4.0/10** | Channel structure, intended Timer1, direct GPIO, CRC16, timeout, and correct conceptual direction. | Invalid hex literal, wrong timer units, float ISR work, false first edge, and dangerous 12 V supply. |
| 29 | **qwen3.6_prompt_from_claude** | **1.0/10** | **3.5/10** | Intended dual capture, filters, async Web, OTA, LittleFS, and open-collector outputs. | Compile/API errors, destroyed local Ticker, asserted outputs at boot, stale low after stall, and boost converter used as buck. |
| 30 | **qwen4-35b-a3b-ud-iq4_xs_high_q4** | **0.8/10** | **5.9/10** | Fixed-tick structure, rich UI, checksum, and intended independent dividers. | GPIO masks truncate to zero, so no output is written; unsafe Ticker work, CPU-frequency assumption, and unlisted optocouplers. |
| 31 | **Swift_1.5_Qwen3.8-27B_medium-IQ3S** | **0.6/10** | **2.5/10** | Readable intent, input formula, EMA/bounds, AP+STA, and recognition of open collectors. | Incompatible APIs, invalid timer, wrong output frequency, broken stall detection, and AP2112 exposed to 12 V. |
| 32 | **strata_qwen3.8_flash_next_2pass-medium** | **0.5/10** | **5.0/10** | Ambitious state machine, median/EMA, rich UI, and intended dual-slot CRC storage. | Likely non-compiling APIs, reversed NPN polarity, output about 50 times too slow, normal signals trapped, and self-referential CRC. |
| 33 | **qwen3.6** | **0.5/10** | **2.5/10** | Attempts two captures, deadlines, persistent ratios, UI, and display-side 2 PPR math. | ESP32 APIs and syntax errors, reversed period math, long pre-timer block, and unsafe hardware. |
| 34 | **qwen3.6-35b-fp8-freetoken** | **0.3/10** | **2.0/10** | Attempts AP+STA, captive portal, EEPROM, and open-collector signaling. | Syntax/ESP32 API errors, interrupt storm, one timer/pin for two outputs, reversed math, and invalid supply. |
| 35 | **strata_inkling2_mini_sq10** | **0.2/10** | **2.8/10** | CRC, AP+STA, and basic buck/OR/open-collector needs are recognized. | Invalid timer APIs, HIGH-level polling counted as edges, no server routes/start, impossible 1 MHz digitalWrite ISR, and wrong PPR. |
| 36 | **gemma4** | **0.2/10** | **1.2/10** | Small source, protected AP, compact page, and separate handlers. | Does not compile, has no waveform generator, only one output, no timed RPM window, and no usable schematic. |
| 37 | **bonsai_2.5** | **0.1/10** | **2.5/10** | Complete UI and correct general PPR conversion formula. | ESP32 WiFi/LEDC APIs on ESP8266, EEPROM magic can never match, exposed passwords, and dangerous transistor-junction power OR. |
| 38 | **qwen35** | **0.1/10** | **1.0/10** | Responsive UI documentation, calibration guide, moving-average intent, and protected AP. | Syntax/invented APIs, duplicate loop, no Timer1, fixed 1 Hz output, cumulative counters labeled RPM, and incoherent hardware. |

## 4. Overall Ranking

1. **claude opus 5 medium** — **8.8/10** — Best overall submission; validate against the pinned target toolchain.
2. **Claude_Opus_5.5_xhigh** — **8.7/10** — Most complete reference, narrowly penalized for security and validation.
3. **gpt6.1sol_medium** — **8.5/10** — Best code and strongest reproducible ESP8266 evidence; strict WiFi timing is not proven.
4. **gpt6.2_astra_medium** — **8.2/10** — Best strict real-time architecture, at the cost of substantial additional FPGA hardware.
5. **GPT-5.6_Sol_xhigh** — **8.0/10** — Excellent official foundation with incomplete full-system validation.
6. **gpt-5.6 sol medium** — **7.8/10** — Strong and careful solution, without NMI or tests.
7. **Gemini_4_Carbon_medium** — **6.9/10** — Excellent real-time firmware with an insufficiently qualified discrete supply.
8. **muse_wonder_1.0_medium** — **6.6/10** — Strong real-time design with broken persistence and loop-dependent dynamics.
9. **kimi_k3_max** — **6.1/10** — Solid steady-state architecture with incorrect post-stall restart.
10. **kimi k3** — **5.9/10** — Potentially workable foundation with a false first sample and non-NMI timer.
11. **grok 4.6 medium** — **5.8/10** — Good NMI engine whose stale restart needs correction.
12. **Gemini_4_Argon_medium** — **5.7/10** — Sophisticated engine undermined by stale restart and critical power defects.
13. **qwen4-35b-a3b-basalt_high** — **5.4/10** — Coherent baseline limited by slow capture and incomplete robustness.
14. **composer 2.5 prompt from claude** — **5.2/10** — Good skeleton whose fail-safe and restart must be corrected.
15. **deepseek4 flash** — **4.8/10** — Ambitious architecture with fragile persistence and low-level assumptions.
16. **claude-sonnet5-free** — **4.8/10** — Plausible firmware with inadequate restart and input hardware.
17. **gpt-free** — **4.6/10** — Reasonable firmware with incomplete input hardware and exposed credentials.
18. **Grok_4.7_medium** — **4.4/10** — Excellent firmware paired with a nonfunctional power supply.
19. **strata-qwen3.8-flash-next-iq3-s_medium** — **4.0/10** — Promising fixed-point engine undermined by stale output and broken persistence.
20. **glm5.3** — **2.8/10** — Ambitious design blocked by compilation and parallel-tach assumptions.
21. **strata_qwen3.8_flash_next_3pass-medium** — **2.7/10** — Reasonable architecture with a potentially asserted output after timeout.
22. **gemini-free** — **2.5/10** — Blocking timer-unit error and missing schematic.
23. **gemini 3.1 pro** — **2.3/10** — Does not compile and measures RPM too coarsely.
24. **strata-qwen3.8-flash-next-iq3-s_medium-cline** — **2.1/10** — Structured code with decisive polarity, timing, and cross-channel fail-safe defects.
25. **glm_5.2_high** — **2.0/10** — Non-compiling submission with broken period measurement.
26. **qwen4-35b-a3b-ud-iq4_xs_high** — **1.6/10** — Alternating outputs cannot meet independent frequency requirements.
27. **openfox_strata_qwen3.8-flash-next-iq3_s_medium** — **1.5/10** — Wrong Web API and loop-dependent waveform generation.
28. **composer 2.5** — **1.2/10** — Non-compiling and electrically dangerous.
29. **qwen3.6_prompt_from_claude** — **1.0/10** — Non-compiling design with a destroyed scheduler and wrong converter.
30. **qwen4-35b-a3b-ud-iq4_xs_high_q4** — **0.8/10** — GPIO masks truncate to zero, preventing any output.
31. **Swift_1.5_Qwen3.8-27B_medium-IQ3S** — **0.6/10** — ESP8266-incompatible and electrically dangerous.
32. **strata_qwen3.8_flash_next_2pass-medium** — **0.5/10** — Platform, polarity, timing, trap, and CRC defects make it nonviable.
33. **qwen3.6** — **0.5/10** — Wrong platform, broken syntax, and inverted tach mathematics.
34. **qwen3.6-35b-fp8-freetoken** — **0.3/10** — Non-compiling architecture incapable of two independent outputs.
35. **strata_inkling2_mini_sq10** — **0.2/10** — Invalid APIs and level polling prevent viable tach capture/generation.
36. **gemma4** — **0.2/10** — Non-compiling draft with no tach simulator.
37. **bonsai_2.5** — **0.1/10** — ESP32-only firmware and dangerous power design.
38. **qwen35** — **0.1/10** — No compilable firmware and no actual tach simulator.

## 5. Code Quality Ranking

1. **gpt6.1sol_medium** — **9.2/10** — Best validated, defensive ESP8266 code.
2. **claude opus 5 medium** — **9.0/10** — Exceptionally strong real-time invariants.
3. **gpt6.2_astra_medium** — **8.9/10** — Rigorous hardware/firmware partition and precise HDL.
4. **Claude_Opus_5.5_xhigh** — **8.8/10** — Highly rigorous but very large.
5. **GPT-5.6_Sol_xhigh** — **8.4/10** — Best modularity and testability.
6. **gpt-5.6 sol medium** — **8.3/10** — Clean, defensive, and maintainable.
7. **Grok_4.7_medium** — **8.2/10** — One of the strongest real-time engines.
8. **Gemini_4_Carbon_medium** — **8.1/10** — Rigorous NMI architecture in an untested monolith.
9. **Gemini_4_Argon_medium** — **7.8/10** — Highly structured, with a decisive state-machine defect.
10. **muse_wonder_1.0_medium** — **7.7/10** — Polished, with several missed invariants.
11. **strata-qwen3.8-flash-next-iq3-s_medium** — **7.2/10** — Good fixed-point structure with missed safety invariants.
12. **kimi_k3_max** — **7.1/10** — Well structured, but with an incomplete fail-safe.
13. **grok 4.6 medium** — **7.0/10** — Compact and readable, with an incomplete state machine.
14. **strata-qwen3.8-flash-next-iq3-s_medium-cline** — **7.0/10** — Structured and documented, but technically under-validated.
15. **kimi k3** — **6.8/10** — Readable but overconfident.
16. **qwen4-35b-a3b-basalt_high** — **6.7/10** — Coherent code with weak validation and slow measurement.
17. **deepseek4 flash** — **6.5/10** — Well commented but too assertive.
18. **glm5.3** — **6.5/10** — Careful architecture that was not validated.
19. **strata_qwen3.8_flash_next_3pass-medium** — **6.4/10** — Reasonable decomposition with unsafe timeout behavior.
20. **composer 2.5 prompt from claude** — **6.3/10** — Structured but insufficiently deterministic.
21. **claude-sonnet5-free** — **6.2/10** — Readable, with several unverified assumptions.
22. **gpt-free** — **6.2/10** — Clear but oversized.
23. **qwen4-35b-a3b-ud-iq4_xs_high_q4** — **5.9/10** — Organized code hiding fatal integer-width defects.
24. **openfox_strata_qwen3.8-flash-next-iq3_s_medium** — **5.8/10** — Rich presentation around incompatible APIs.
25. **qwen4-35b-a3b-ud-iq4_xs_high** — **5.5/10** — Readable but architecturally unable to meet the requirement.
26. **strata_qwen3.8_flash_next_2pass-medium** — **5.0/10** — Ambitious but insufficiently checked.
27. **gemini-free** — **4.5/10** — Compact but unverified.
28. **glm_5.2_high** — **4.0/10** — Well presented but never tested.
29. **composer 2.5** — **4.0/10** — Reasonably presented but technically unvalidated.
30. **gemini 3.1 pro** — **3.8/10** — Readable intent with weak robustness.
31. **qwen3.6_prompt_from_claude** — **3.5/10** — Ambitious but not integrated.
32. **strata_inkling2_mini_sq10** — **2.8/10** — Incomplete code on invalid timing assumptions.
33. **Swift_1.5_Qwen3.8-27B_medium-IQ3S** — **2.5/10** — Apparent structure on incorrect foundations.
34. **qwen3.6** — **2.5/10** — Verbose and explanatory, but technically nonviable.
35. **bonsai_2.5** — **2.5/10** — Superficially complete ESP32 code for the wrong target.
36. **qwen3.6-35b-fp8-freetoken** — **2.0/10** — Very large submission around nonviable logic.
37. **gemma4** — **1.2/10** — Incomplete and inconsistent code.
38. **qwen35** — **1.0/10** — Incoherent generated artifact.

## 6. Method and Architecture Comparison

### Best real-time engines

- **gpt6.1sol_medium** is now the strongest validated ESP8266 implementation: it compiles on core 3.1.2, supplies ELF/IRAM evidence, handles priming and restart correctly, and adds authentication and CSRF protection. Its maskable IRQs still cannot prove the strict timing guarantee under every WiFi critical section.
- **gpt6.2_astra_medium** is the only submission that cleanly moves the strict timing contract into dedicated FPGA hardware. Its synchronizers, timeout, and fractional accumulators are architecturally strong, but the added FPGA board materially changes the requested hardware and lacks synthesis/testbench evidence.
- **claude opus 5 medium** has the strongest input state machine and NMI/CCOUNT consistency. Invalid periods re-prime the filter, restart truly requires two edges, and NMI snapshots use a seqlock.
- **Claude_Opus_5.5_xhigh** provides the most feature-complete NMI chain, with advanced filtering, latency diagnostics, and a fast NMI fail-safe.
- **Gemini_4_Carbon_medium** is an excellent 20 kHz sampled-NMI variant with one-revolution measurement, correct restart, and 32-bit Q16 math; its unqualified discrete supply prevents it from serving as a complete foundation.
- **Grok_4.7_medium** has excellent real-time firmware and correct restart behavior, but its collector-base power OR is reverse-biased in the proposed direction and cannot power the board.
- **GPT-5.6_Sol_xhigh** uses the core waveform engine and offers excellent modularity and testability, though target-core validation is still required.

### Recurring failure patterns

- Treating the first edge as a period (`kimi k3`, `kimi_k3_max`, `composer 2.5`, `deepseek4 flash`).
- Stopping only the output while retaining a stale period/setpoint (`Gemini_4_Argon_medium`, `grok 4.6 medium`, `strata-qwen3.8-flash-next-iq3-s_medium`).
- Leaving an output active or coupling one channel's fail-safe to the other (`strata_qwen3.8_flash_next_3pass-medium`, `strata-qwen3.8-flash-next-iq3-s_medium-cline`).
- Applying filters or slew on every loop iteration instead of every new measurement (`muse_wonder_1.0_medium`, `composer 2.5 prompt from claude`).
- Paralleling asynchronous tach outputs and assuming their frequencies add (`glm5.3`, `glm_5.2_high`, `qwen3.6-35b-fp8-freetoken`).
- Using ESP32 APIs on the ESP8266 target (`qwen3.6`, `qwen3.6-35b-fp8-freetoken`, `Swift_1.5_Qwen3.8-27B_medium-IQ3S`, `openfox_strata_qwen3.8-flash-next-iq3_s_medium`, `bonsai_2.5`).
- Generating both outputs from one alternating/shared schedule instead of two independent clocks (`qwen4-35b-a3b-ud-iq4_xs_high`).
- Hiding fatal integer-width or register-mask bugs in otherwise structured code (`qwen4-35b-a3b-ud-iq4_xs_high_q4`).
- Designing a supply without headroom, with an unqualified junction, or with a non-conducting topology (`Gemini_4_Argon_medium`, `Gemini_4_Carbon_medium`, `Grok_4.7_medium`, several Qwen submissions).

## 7. Merger Recommendation

### Recommended foundation

**Use `gpt6.1sol_medium` as the validated ESP8266 integration foundation, `claude opus 5 medium` as the NMI/state-machine reference, and `gpt6.2_astra_medium` only if a dedicated FPGA is acceptable.** The first has the strongest compile and security evidence; the second supplies the best software-only real-time invariants; the FPGA variant is the clearest route to a strict hardware timing guarantee.

### Components to borrow

1. **Buildable integration and Web security** — from `gpt6.1sol_medium`: pinned core, IRAM-map inspection, strict parsing, authentication, and CSRF/origin checks.
2. **Engine and input state** — from `claude opus 5 medium`: one-shot NMI, absolute CCOUNT deadlines, seqlock, explicit priming, invalid-period reset, and two-edge restart.
3. **Loop-independent fail-safe** — from `Claude_Opus_5.5_xhigh`: a short NMI timeout, while clearing period, target, filters, and validation state.
4. **Math and tests** — from `GPT-5.6_Sol_xhigh`: keep `tach_math.h`, then add boot, wrap, noise, stall, restart, and edge-calendar tests.
5. **Hardware** — qualified Schottky diodes, TVS/PTCs, a true buck-boost if fan rails approach 5 V, 3.3 V Noctua tach pull-ups, and BC337/2N2222 open-collector outputs with base-emitter pull-downs.
6. **Persistence** — magic + version + size + CRC using `offsetof(Config, crc)`, dual-slot or transactional writes, and save/load round-trip tests.

### Mandatory fixes before deployment

- Define and test the boot policy on a real Deye: zero RPM, a bounded provisional period, or an explicit grace period.
- Monitor both fans in each pair through a deliberate strategy; never parallel their tach outputs.
- Pin the ESP8266 core, compile in CI, inspect the IRAM map, and measure jitter/timeouts under WiFi and flash writes.
- Test each power rail separately, both rails together, low input voltage, rail switching, and WiFi current peaks.

## 8. Conclusion

The overall ranking remains led by **claude opus 5 medium (8.8/10)** and **Claude_Opus_5.5_xhigh (8.7/10)**, but **gpt6.1sol_medium (8.5/10)** takes first place for code quality and provides the strongest target-build evidence. **gpt6.2_astra_medium (8.2/10)** is the most convincing strict-timing architecture when extra FPGA hardware is acceptable. No candidate should be installed without target compilation, electrical testing, and oscilloscope validation under WiFi and flash activity.
