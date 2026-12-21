# Interactive Neuron desktop viewer

The STM32 runs the neuron model, reads the sensors and transmits experiment results over UART. This Python application receives UART output, plots recorded or continuously streamed data, and provides a slow replay with the board’s exported LED states. See [README-live.md](README-live.md) for continuous interaction at 300× slowdown. It does not simulate a second neuron on the computer.

## Start

From the InteractiveNeuron project folder:

```sh
./.venv-viewer/bin/python neuron_viewer.py
```

Or double-click `run_viewer.command`. Use `--demo` to start with the supplied offline recording:

```sh
./.venv-viewer/bin/python neuron_viewer.py --demo
```

If the environment has not been installed, use Python 3.12 or newer:

```sh
python3 -m venv .venv-viewer
./.venv-viewer/bin/python -m pip install -r requirements-viewer.txt
```

## Use with the board

1. Close your other serial terminal. Select the NUCLEO USB serial port (usually `/dev/cu.usbmodem…` on this Mac), then click **Connect**. UART is 115200 baud, 8 data bits, no parity, 1 stop bit.
2. Use the physical ENTER / UP / DOWN buttons to choose and confirm an experiment. Adjust the potentiometer, then use RIGHT to run it. LEFT starts the automatic synaptic comparison tests in current-clamp synaptic mode.
3. For interactive synaptic experiments, wait for the board’s READY message, then touch E1, E2 or I during the recording. Open the **UART console** tab to see the full menu and messages.
4. The original fixed-duration experiments send buffered results after they end. The new **Continuous synaptic inputs** mode streams while it runs; RIGHT stops it. A five-second recording therefore produces its plots afterward. Data reception runs in a separate thread so the interface remains responsive.
5. Select a recording, click **Replay**, or drag the slider. The default 100× slowdown replays 50 simulated milliseconds over five seconds. The graph axis always remains simulation time in milliseconds. For synaptic recordings, the cursor also reports the board’s measured elapsed real time.

The application does not send commands to the board; its current firmware has no UART command receiver. Button selection remains on the NUCLEO. Upload the updated firmware to use continuous mode and LED-mask replay. Older firmware traces still open, with unavailable LED states labelled.

## Displays and interpretation

- Voltage is converted from exported µV to mV. Current densities are converted from nA/cm² to µA/cm². CSV export retains the original column names and units.
- Current pulse: membrane voltage and injected electrode current.
- Voltage step: voltage, sodium, potassium, leak, capacitive and clamp currents.
- Synaptic current clamp: voltage, E1/E2/I and total synaptic currents, touch events.
- Synaptic voltage clamp: the same synaptic data plus compensating clamp current. A positive holding voltage is not treated as a spike.
- Choose a current group to inspect small synaptic currents separately from large ionic currents. Unavailable current series are not reconstructed.
- E1/E2/I circles highlight new-touch events; they do not directly display receptor conductance. All twelve labelled LED indicators follow `led_mask` when present. For older traces without LED states, a soma highlight uses upward zero crossings of the exported voltage in current clamp. These markers are derived from the sampled trace; the STM32’s spike count in the settings panel is authoritative because the board computes at a finer time step.
- The drawing represents the one membrane voltage of the single-compartment model. It does not represent propagation along dendrites or the axon.
- The current UART output does not include m, h or n, so those gates are not plotted.

**Demo** loads three computer-generated traces from the existing firmware test harness: E1+E2 excitation, E1+E2 with inhibition, and synaptic voltage clamp at −65 mV. These are offline examples, not physical sensor measurements.

**Save CSV** exports the selected trace. **Save UART log** preserves all bytes received since this viewer was opened or a log was loaded. **Open log / CSV** loads saved results while disconnected. CSV alone contains the trace, whereas a UART log also contains experiment settings. The viewer retains the latest 24 runs, at most 2000 rows per live run, the latest 6000 console lines, and at most 32 MiB of raw UART data per session. The complete raw log can be saved separately from the retained live CSV window.

## IMU comparison

The third tab displays the latest IMU report received from the STM32: sample count/rate, real acquisition time, clock, A/B calculated changes, decisions, cycles, processing time, processing energy, and active/nominal-sleep/total cycle energy estimates. Threshold settings appear once above the table, using the received values. The calculated change is the maximum (A) or integer mean (B) of the summed absolute X/Y/Z differences between consecutive raw sensor samples. Bar charts compare processing time and processing energy. Missing values are shown as dashes, and each new window clears the previous measurements.

With `IMU_DEBUG = 0`, the tab shows movement status only. Set `IMU_DEBUG = 1` in `Application/imu.h`, rebuild and upload to receive detailed comparisons. This uses the existing firmware messages; the viewer does not run the detectors or estimate unseen measurements. It only converts transmitted ns/pJ/nJ to µs/µJ for display. Initialization/acquisition failures and unavailable or excluded energy results are shown explicitly.

The same tab works with saved UART logs through **Open log / CSV**. Use **Save UART log** to retain all reports for later analysis; the existing **Save CSV** button exports neuron traces. Energy values use the assignment assumptions and nominal pause duration; they are not measured electrical consumption. Reports arrive outside neuron experiments, and idle controls can pause their UART display until activity resumes.

## Files and checks

- `neuron_viewer.py`: Qt interface, plotting, background UART reader and replay.
- `uart_protocol.py`: UART line framing and recorded-trace parsing, independent of Qt.
- `test_uart_protocol.py`: tests for all four formats, fragmented reception, units, metadata, corrupt rows and CSV round trips.
- `test_viewer.py`: offline GUI and virtual serial-port checks; does not open the NUCLEO port.
- `test_imu_viewer.py`: IMU message parsing, unit conversions, partial/error reports and the third tab.

```sh
./.venv-viewer/bin/python -m unittest test_uart_protocol -v
QT_QPA_PLATFORM=offscreen ./.venv-viewer/bin/python -m unittest test_viewer test_imu_viewer -v
```

Dependencies: [PyQt6](https://www.riverbankcomputing.com/software/pyqt/), [PyQtGraph](https://pyqtgraph.readthedocs.io/en/latest/), [pySerial](https://pyserial.readthedocs.io/en/latest/). They are installed only in `.venv-viewer`.
