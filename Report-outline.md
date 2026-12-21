# Interactive Neuron — report outline

Working outline: replace prompts with your own explanations and final results. Target: 1.5 pages, plus half a page for the two snippets. This file is not ready for submission.

## 1. Goal and setup

[Write 2–3 sentences explaining the educational goal and the role of the accelerometer.]

Facts to use:

- NUCLEO-L476RG + PBL Shield; 3D-printed neuron, potentiometer, E1/E2/I touch inputs and conductance/firing LEDs.
- Single-compartment Hodgkin–Huxley at 6.3 °C, conductance-based synapses, current clamp and voltage clamp; computation on STM32, display through UART/Python.
- IMU supports activity-based idle/wake, separately from neuronal stimulation. Continuous neuron interaction is slowed 300×; IMU acquisition uses real time.

## 2. Acquisition, algorithms and implementation

[Explain the signal and compare the two detectors in approximately one short paragraph.]

Setup: LSM6DSV16BX through SPI2, ±4 g, 30 Hz, 60 samples per nominal 2-second recording and a 2-second pause. Separate application and IMU tasks. Controls become idle after 15 seconds without activity, outside experiments. CPU Sleep uses the RTOS idle hook; SysTick remains enabled. Motion wake is periodic, not an immediate IMU-interrupt wake.

Both algorithms receive the same 59 changes:

$$
d_i=|x_i-x_{i-1}|+|y_i-y_{i-1}|+|z_i-z_{i-1}|.
$$

- A: maximum change; initial movement threshold 1200.
- B: integer mean change; initial movement threshold 120.

Features use summed raw-count differences, not g. Constant offsets cancel; rotation changes gravity's components. For 59 inputs, A has 59 comparisons and data-dependent updates; B has 59 additions and one division, currently using a 64-bit accumulator. These are logical operations, not instruction counts.

## 3. Validation, performance and energy

[Replace this example with repeated, labelled trials on the final firmware. Record the build type and Git revision.]

**Provisional example:** one development UART window: 60/60 samples, acquisition 1975 ms, clock 80 MHz. Its physical condition was not recorded, so the MOVING outputs do not establish classification accuracy. Re-measure after the latest cleanup.

| Quantity | A: peak | B: mean |
|---|---:|---:|
| Feature value | 6609 | 1126 |
| Threshold | 1200 | 120 |
| Processing cycles | 1525 | 2104 |
| Processing time | 19.0625 µs | 26.3000 µs |
| Processing energy estimate | 0.7625 µJ | 1.0520 µJ |
| Active-phase estimate, as printed | 79000.768 µJ | 79001.048 µJ |
| Nominal sleep energy | 30 µJ | 30 µJ |
| Total cycle estimate, as printed | 79030.768 µJ | 79031.048 µJ |

DWT times each feature function, excluding acquisition, shared preprocessing, UART and threshold checks. It includes timing/call overhead; high-priority interrupts can still run. Enable `IMU_DEBUG=1` for measurements. Build: [fill]; Git revision: [fill]. Record repeated trials:

| Known physical condition | Repetitions | A detections | B detections |
|---|---:|---:|---:|
| Stationary | [fill] | [fill] | [fill] |
| Brief movement during acquisition | [fill] | [fill] | [fill] |
| Sustained movement during acquisition | [fill] | [fill] | [fill] |

Energy uses the assignment assumptions, not an electrical power measurement:

$$
t_p=\frac{\text{cycles}}{f},\qquad
P_{\mathrm{active}}=0.5\,\mathrm{mW/MHz}\times f_{\mathrm{MHz}},\qquad
P_{\mathrm{sleep}}=15\,\mu\mathrm{W}.
$$

$$
E_{\mathrm{cycle}}=P_{\mathrm{active}}(t_{\mathrm{acquisition}}+t_p)
+P_{\mathrm{sleep}}\,t_{\mathrm{pause}}.
$$

At 80 MHz, assumed active power is 40 mW. The model budgets acquisition at active power and the pause at sleep power. Actual CPU sleep is not measured: interrupts can run during the pause, while the CPU can sleep between samples. Shared preprocessing, UART/actuation and wake-up overheads are omitted. State these approximations; displayed values also have floating-point rounding.

## 4. Discussion and conclusion

[Write your interpretation after testing.]

- Which detector worked better for brief versus sustained movement? Give observed false positives/misses and justify thresholds.
- Compare timing and energy; discuss the common acquisition cost and accumulator type.
- State limitations: missed motion during pauses, idealised energy, one neuronal compartment and illustrative axon propagation. The HH reference is not a validated human sensory neuron.
- Conclude with demonstrated behaviour and one improvement.

Attribution: describe AI assistance with the Python viewer and firmware, and reused lab/driver code, accurately in your own words.

---

## Code snippets — separate half page after the report

From current `Application/motion.c`; update if algorithms change. Each snippet is eight lines.

Algorithm A:

```c
uint32_t motion_peak(const uint32_t *changes, uint32_t count) {
  if (changes == NULL || count == 0U) return 0U;
  uint32_t peak = 0U;
  for (uint32_t i = 0U; i < count; i++) {
    if (changes[i] > peak) peak = changes[i];
  }
  return peak;
}
```

Algorithm B:

```c
uint32_t motion_mean(const uint32_t *changes, uint32_t count) {
  if (changes == NULL || count == 0U) return 0U;
  uint64_t sum = 0U;
  for (uint32_t i = 0U; i < count; i++) {
    sum += changes[i];
  }
  return (uint32_t)(sum / count);
}
```
