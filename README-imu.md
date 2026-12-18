# IMU motion monitoring

The IMU supports activity-based idle behaviour. It is separate from the neuron experiments and does not inject neuronal current. The gyroscope is not enabled.

## Task ownership

- `imu.c/h`: the lab driver configuration, polling SPI transport, and dedicated static FreeRTOS task (priority 3, 384-word stack). The task alone accesses the IMU and publishes its latest report through a one-item static queue.
- `motion.c`: the two algorithms and their shared input preparation.
- `power.c`: ordinary Cortex-M Sleep in the FreeRTOS idle hook, timed using existing TIM2.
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

The idle hook masks interrupts with PRIMASK around its timer readings, WFI, and sleep-counter update. Eligible pending interrupts can wake WFI while masked; handlers run after restoring the mask. Pending scheduler/tick work is checked before sleeping. TIM2 continues in ordinary Sleep; individual intervals are much shorter than its wrap period.

DWT profiles each feature function on the same array at the recorded SystemCoreClock, using explicit start/stop reads as in LAB11. FreeRTOS critical sections prevent task switches and mask RTOS-compatible interrupts during each short measurement; higher-priority interrupts remain able to run. Cycles include function-call/counter-read overhead. Acquisition, shared change calculation, UART, and threshold comparisons are outside feature measurements. For 59 changes, A makes 59 comparisons with data-dependent maximum updates; B makes 59 additions and one integer division. These are logical operations, not machine-instruction counts. Both functions are measured once per valid window; repeat windows to observe variation. Host tests do not provide hardware cycle results.

If either measured cycle count is zero, detection still works and profiling is marked unavailable. Record the build type; collect Debug results before optionally comparing Release.

## Energy model

UART reports active and WFI-sleep durations for the whole acquisition/pause cycle, using TIM2 and accumulated WFI intervals. These include other application work during the interval, including previous UART reports. Small instruction/timer-read overhead remains in WFI interval estimates. These are software timings, not current measurements.

Assignment assumptions:

- Active power = 0.5 mW/MHz × clock_MHz (40 mW at 80 MHz).
- Sleep power = 15 µW.
- Active energy in nJ = active_us × clock_Hz / 2,000,000.
- Sleep energy in nJ = sleep_us × 15 / 1000.
- Processing energy in pJ = cycles × 500.

The observed cycle executes both algorithms. The A-only estimate subtracts B's processing energy; B-only subtracts A's. Both keep measured common overhead. They are estimates for the same observed cycle, not separately measured firmware runs. Differences can be small because acquisition/communication overhead dominates these short algorithms.

Cycles overlapping neuron experiments are marked, and A-only/B-only estimates are suppressed. Use idle-menu recordings for comparison. The model excludes actual IMU, shield, LEDs, USB/ST-Link and regulator consumption; sleep power is the assignment assumption.

## Board checks

1. Upload/reset with the board still. After about four seconds expect IMU #1 with 60/60 samples and small features. Check clock, nonzero cycles and nonzero WFI-sleep duration.
2. Record several still windows to establish the noise floor. Wait 15 seconds without activity and confirm the idle message.
3. Move the board during acquisition; confirm larger features and wake. A button should also wake within roughly 50 ms.
4. Compare stillness, brief movement and sustained movement repeatedly. Adjust thresholds based on false positives/misses.
5. Test current pulse, voltage step and continuous synaptic input. IMU messages must not interrupt experiment traces; LEDs/buttons should still work.

Debugger: `imu_trace`, `changes`, and local `report` in `imu.c`. Inspect RTOS stack high-water marks after experiments. Actual timing numbers, thresholds and electrical power require board validation. Eve writes the report herself.
