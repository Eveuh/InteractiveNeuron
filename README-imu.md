# IMU motion monitoring

The IMU supports activity-based idle behaviour. It is separate from the neuron experiments and does not inject neuronal current. The gyroscope is not enabled.

## Task ownership

- `imu.c/h`: the lab driver configuration, polling SPI transport, and dedicated static FreeRTOS task (priority 3, 384-word stack). The task alone accesses the IMU and publishes its latest report through a one-item static queue.
- `motion.c`: the two algorithms and their shared input preparation.
- `power.c/h`: the HAL Sleep call in the FreeRTOS idle hook and a short assignment-model energy calculation.
- `application.c`: menu, experiments, and all UART printing. It reads reports only outside experiments to preserve CSV/live output.

The sensor functions and active task are grouped in `imu.c/h`. The task calls `imu_record_window()` and `imu_process_window()` in sequence, then pauses and publishes a report. The separate `imu_task.c/h` files have been merged into them. The original lab task was a reference; this task adds recording windows, both detectors, profiling, and idle notifications.

## Acquisition

1. Configure 30 Hz, ±4 g, as in LAB09.
2. Wait 100 ms once at startup. This engineering warm-up choice needs board verification.
3. Clear the FIFO and collect 60 frames: a nominal 2-second block. The sensor sets the rate; the task checks availability every 5 ms and drains available frames without intervening delays.
4. Reject SPI errors, FIFO overflows, unexpected tags, or incomplete recordings after 2.2 seconds. Rejected windows are not processed.
5. Calculate 59 changes shared by both algorithms: `abs(dx) + abs(dy) + abs(dz)` between consecutive samples.
6. A returns the maximum change. B returns the integer mean change. Each function fits within 12 lines.
7. Notify the application if either finds movement, then block the IMU task for 2 seconds and repeat.

The sample buffer uses 360 bytes; the changes buffer uses 236 bytes. Frames acquired during the pause are deliberately discarded before the next recording. Motion entirely within the pause can be missed.

Constant gravity and offsets cancel between consecutive samples. Rotation changes gravity's components and therefore counts as movement. This is an activity indicator, not displacement, force, or membrane deformation. Features use raw-count differences summed across axes, not acceleration magnitude in g.

Initial thresholds in `imu.h`: peak 1200, mean 120. These are starting values, not validated calibration. Compare real stillness, brief movement, and sustained movement before choosing final thresholds.

## Idle and wake

After 15 seconds without buttons, touch, a meaningful potentiometer change, or detected motion, the current-configuration screen waits for activity and clears neuron LEDs. This never interrupts an experiment or advances simulation time.

Either detector wakes the controls after processing. A button or touch also wakes them; the first action is consumed. Potentiometer movement alone does not wake idle controls. Motion notification occurs before the task pause. Detection can take several seconds, and brief motion during the pause can be missed. This is periodic monitoring, not an IMU interrupt wake-up implementation. No new interrupt connection is needed.

## CPU Sleep and profiling

Task blocking alone is not processor sleep. `configUSE_IDLE_HOOK = 1` enables an idle hook that executes WFI when no task needs the CPU. This is ordinary Sleep, with peripherals and the 1 ms RTOS tick running. It preserves UART and clock setup. It is not Stop/Standby and does not promise 15 µW hardware power.

The idle hook uses `HAL_PWR_EnterSLEEPMode(PWR_MAINREGULATOR_ON, PWR_SLEEPENTRY_WFI)`, following the HAL approach in LAB10. The main regulator is used because this project runs at 80 MHz; the low-power regulator setting requires a much lower clock. SysTick remains enabled for RTOS scheduling. There is no custom sleep-time counter or direct SCB/PRIMASK handling in `power.c`.

DWT profiles each feature function on the same array at the recorded SystemCoreClock, using explicit start/stop reads as in LAB11. FreeRTOS critical sections prevent task switches and mask RTOS-compatible interrupts during each short measurement; higher-priority interrupts remain able to run. Cycles include function-call/counter-read overhead. Acquisition, shared change calculation, UART, and threshold comparisons are outside feature measurements. For 59 changes, A makes 59 comparisons with data-dependent maximum updates; B makes 59 additions and one integer division. These are logical operations, not machine-instruction counts. Both functions are measured once per valid window; repeat windows to observe variation. Host tests do not provide hardware cycle results.

If either measured cycle count is zero, detection still works and profiling is marked unavailable. Record the build type; collect Debug results before optionally comparing Release.

## Energy model

`power_estimate()` uses the same power-times-duration calculation as the project slides. It is a phase-budget estimate, not a measurement of electrical power or accumulated CPU Sleep time.

For each algorithm separately:

- Processing time in ms = cycles × 1000 / clock_Hz.
- Active time in ms = measured acquisition duration + that algorithm's processing time.
- Nominal sleep time = the configured 2000 ms IMU task pause.
- Active power in mW = 0.5 × clock_MHz (40 mW at 80 MHz).
- Sleep power in mW = 0.015 (15 µW).
- Active energy in µJ = active_power_mW × active_time_ms.
- Sleep energy in µJ = sleep_power_mW × nominal_sleep_ms.
- Total energy = active energy + sleep energy.

At 80 MHz, a 2000 ms acquisition, 80000 processing cycles (1 ms), and a 2000 ms nominal sleep give 80040 µJ active + 30 µJ sleep = 80070 µJ total. These are illustrative numbers, not board measurements. The C calculations use µJ; UART converts them to nJ.

The acquisition period is budgeted entirely at active power even though the RTOS can sleep between samples. The task pause is budgeted at sleep power even though SysTick, UART, other tasks and interrupts can run during it. Common preprocessing, actuation, scheduler and wake-up overheads are not separately timed. Therefore these values are an idealised comparison for the IMU cycle, not a precise total energy estimate of the concurrent application. The 2000 ms pause must not be reported as 2000 ms of measured continuous CPU sleep.

The model also excludes actual IMU, shield, LEDs, USB/ST-Link and regulator consumption. Cycles overlapping neuron experiments are marked and their energy comparison is suppressed. Use quiet-menu recordings, record the assumptions in the report, and compare processing energy separately. Shared overhead and interrupt wake-ups limit the accuracy of this simple model; state these assumptions alongside the results.

## UART output

Set `IMU_DEBUG` in `imu.h`, then rebuild and upload:

- `0` (default): one short `IMU: MOVING` or `IMU: STILL` message per available report.
- `1`: detailed acquisition, detector, cycle/time and energy results for testing and the report.

Initialization and recording errors are printed in both settings. Both algorithms, profiling, energy calculations and idle/wake behaviour still run in both settings. Reports are printed outside neuron experiments.

## Board checks

1. Set `IMU_DEBUG` to `1`, rebuild and upload/reset with the board still. After about four seconds expect IMU #1 with 60/60 samples and small features. Check the clock, nonzero cycles and labelled A/B energy estimates. The nominal sleep duration is the configured pause, not a measured CPU duration.
2. Record several still windows to establish the noise floor. Wait 15 seconds without activity and confirm the idle message.
3. Move the board during acquisition; confirm larger features and wake. A button should also wake within roughly 50 ms. To inspect CPU Sleep entry, set a debugger breakpoint in `vApplicationIdleHook()` or `HAL_PWR_EnterSLEEPMode()`.
4. Compare stillness, brief movement and sustained movement repeatedly. Adjust thresholds based on false positives/misses.
5. Test current pulse, voltage step and continuous synaptic input. IMU messages must not interrupt experiment traces; LEDs/buttons should still work.

Debugger: `imu_trace`, `changes`, and local `report` in `imu.c`. Inspect RTOS stack high-water marks after experiments. Actual timing numbers, thresholds and electrical power require board validation. Eve writes the report herself.
