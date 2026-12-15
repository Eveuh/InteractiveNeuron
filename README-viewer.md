# Interactive Neuron desktop viewer

The STM32 runs the neuron model, reads the sensors and transmits experiment results over UART. This Python application receives the same UART output, plots the recorded data and provides a slow replay. It does not simulate a second neuron on the computer.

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
4. The current firmware sends buffered results after the experiment ends. A five-second recording therefore produces its plots afterward. Data reception runs in a separate thread so the interface remains responsive.
5. Select a recording, click **Replay**, or drag the slider. The default 100× slowdown replays 50 simulated milliseconds over five seconds. The graph axis always remains simulation time in milliseconds. For synaptic recordings, the cursor also reports the board’s measured elapsed real time.

The application does not send commands to the board; its current firmware has no UART command receiver. Button selection remains on the NUCLEO. No firmware modifications or flashing are required to use this viewer with the current program.

## Displays and interpretation

- Voltage is converted from exported µV to mV. Current densities are converted from nA/cm² to µA/cm². CSV export retains the original column names and units.
- Current pulse: membrane voltage and injected electrode current.
- Voltage step: voltage, sodium, potassium, leak, capacitive and clamp currents.
- Synaptic current clamp: voltage, E1/E2/I and total synaptic currents, touch events.
- Synaptic voltage clamp: the same synaptic data plus compensating clamp current. A positive holding voltage is not treated as a spike.
- Choose a current group to inspect small synaptic currents separately from large ionic currents. Unavailable current series are not reconstructed.
- E1/E2/I circles highlight the recorded new-touch events during replay; they do not directly display receptor conductance. The soma flashes briefly at upward zero crossings of the exported voltage in current clamp. These markers are derived from the sampled trace; the STM32’s spike count in the settings panel is authoritative because the board computes at a finer time step.
- The drawing represents the one membrane voltage of the single-compartment model. It does not represent propagation along dendrites or the axon.
- The current UART output does not include m, h or n, so those gates are not plotted.

**Demo** loads three computer-generated traces from the existing firmware test harness: E1+E2 excitation, E1+E2 with inhibition, and synaptic voltage clamp at −65 mV. These are offline examples, not physical sensor measurements.

**Save CSV** exports the selected trace. **Save UART log** preserves all bytes received since this viewer was opened or a log was loaded. **Open log / CSV** loads saved results while disconnected. CSV alone contains the trace, whereas a UART log also contains experiment settings. The viewer retains the latest 24 runs, shows the latest 6000 console lines and limits the raw log to 32 MiB per session.

## Files and checks

- `neuron_viewer.py`: Qt interface, plotting, background UART reader and replay.
- `uart_protocol.py`: UART line framing and recorded-trace parsing, independent of Qt.
- `test_uart_protocol.py`: tests for all four formats, fragmented reception, units, metadata, corrupt rows and CSV round trips.
- `test_viewer.py`: offline GUI and virtual serial-port checks; does not open the NUCLEO port.

```sh
./.venv-viewer/bin/python -m unittest test_uart_protocol -v
QT_QPA_PLATFORM=offscreen ./.venv-viewer/bin/python -m unittest test_viewer -v
```

Dependencies: [PyQt6](https://www.riverbankcomputing.com/software/pyqt/), [PyQtGraph](https://pyqtgraph.readthedocs.io/en/latest/), [pySerial](https://pyserial.readthedocs.io/en/latest/). They are installed only in `.venv-viewer`.
