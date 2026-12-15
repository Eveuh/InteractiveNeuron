# Neuron LED display

This implementation uses the connections already recorded in `Application/hardware_map.h`. No rewiring is required.

| LED | Meaning | Lights when |
| --- | --- | --- |
| a | Sodium conductance, first level | gNa ≥ 1 mS/cm² |
| b | Sodium conductance, second level | gNa ≥ 5 mS/cm² |
| c | Sodium conductance, third level | gNa ≥ 15 mS/cm² |
| d | Potassium conductance, first level | gK ≥ 0.5 mS/cm² |
| e | Potassium conductance, second level | gK ≥ 2 mS/cm² |
| f | Potassium conductance, third level | gK ≥ 8 mS/cm² |
| Soma | A calculated action potential in current clamp | An upward zero crossing of Vm |
| Axon 1–5 | Illustration of the output spike | One LED at a time, progressing away from the soma |

The conductance groups are cumulative: when c is lit, a and b are also lit. Sodium and potassium use different display scales so both sets can show useful changes. These are display thresholds, not biological firing thresholds or a linear percentage scale. Conductances come from the existing model: gNa = 120 m³h and gK = 36 n⁴, in mS/cm². Synaptic touches do not directly activate the soma or axon indicators.

Each spike starts a 100 ms soma flash and a 300 ms axon animation, with 60 ms per axon LED. A new spike restarts that animation. These are visible display durations in real time; they do not change the Hodgkin–Huxley equations. The axon sequence is illustrative: the single-compartment model does not calculate conduction speed, spatial propagation or voltage at five axon locations.

## Timing in each experiment

- **Current pulse, voltage step and LEFT automatic synaptic tests:** the STM32 computes the 50 ms experiment first, stores 501 LED frames at 0.1 simulated ms spacing, then replays them with 10 real ms between frames. That is a target slowdown of 100×, lasting five seconds plus any remaining spike-animation tail. UART prints `LED replay: ...` before the replay, then exports the recorded trace afterward. Each of the three automatic tests has its own replay.
- **RIGHT interactive synaptic experiments:** conductance LEDs update once per existing 10 ms acquisition batch, alongside the already slowed simulation. Spike detection still happens at every 0.01 simulated ms integration step. No blocking LED delay is inserted during acquisition. Animation tails finish after the recording, without advancing the neuron state; the exported recording duration excludes that tail.
- **Voltage clamp:** sodium and potassium indicators remain active, but soma and axon firing animation is disabled, including at positive command voltages.
- **Between experiments:** all prototype LEDs are cleared. The four unused shift-register outputs remain masked off. No GPIO changes are needed.

The original numerical trace columns and simulation-time axis are preserved; a `led_mask` column is appended to record the actual output state. The Python drawing displays all twelve LEDs from that column. See [README-live.md](README-live.md) for continuous interaction at 300× slowdown. LED frames are sampled display states, and the slower five-step animation must not be used as a quantitative measurement of action-potential duration or conduction speed. The Python replay has its own controls and is not automatically synchronized with the physical LEDs.

## Check on the board

1. Build and upload the firmware, then connect the existing viewer or UART terminal.
2. In **Current clamp → Current pulse**, try a small pulse and then increase its amplitude. Below firing, there should be no soma/axon sequence. Once the model fires, observe sodium activity, potassium activity and the output sequence.
3. In **Current clamp → Synaptic inputs**, use LEFT for the three repeatable cases: E1; E1+E2; E1+E2+I. At the current strengths, E1+E2 produces a spike; adding I suppresses it.
4. Use RIGHT to record actual touches. Holding a pad produces one synaptic event; release before touching again. The channel LEDs show the resulting neuron conductances rather than pad-held status.
5. In **Voltage clamp**, test a depolarizing step and synaptic inputs. Channel LEDs may light, but soma and axon must remain off. Synaptic voltage-clamp inputs change compensating current while Vm remains held.

The native regression harness verified unchanged numerical traces across pulse, step, synaptic current clamp and synaptic voltage clamp; animation timing/order; timer rollover; unused-output masking; suppression of firing indicators in voltage clamp; and unchanged acquisition scheduling. Those checks do not replace observing the real LEDs after uploading.
