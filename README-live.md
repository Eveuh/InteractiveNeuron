# Continuous interaction at 300× slowdown

## Try it

1. Build and upload the updated STM32 firmware. Close and reopen `run_viewer.command` to load the updated Python app.
2. Connect the viewer to the NUCLEO serial port at 115200 baud, closing other serial terminals first.
3. On the board, choose **Current clamp → Continuous synaptic inputs**, then confirm with ENTER.
4. Release the touch pads, then press RIGHT. Release RIGHT again after starting.
5. Touch E1/E2/I while watching the physical LEDs, live scrolling plots and labelled neuron drawing. Touches change synaptic conductances; they do not directly force spikes.
6. Press RIGHT again to stop. The neuron state is retained throughout the session, then reset and settled for the next session. After stopping, use Replay or the slider to inspect the retained trace and its recorded LED states.

The original five-second synaptic recordings, pulse/step experiments and LEFT automatic tests remain separate options. Their original time scales are unchanged.

In **Voltage clamp → Continuous synaptic inputs**, set the potentiometer before starting. It sets the holding voltage once, and that voltage remains fixed for the entire session. Touches change compensating clamp current. Sodium/potassium LEDs can be on, while soma and axon firing indicators stay off.

## What 300× means

300 real milliseconds correspond to 1 simulated millisecond. Controls are polled every 10 real ms; the STM32 advances 3, 3 and 4 integration steps in successive batches. Each step is still 0.01 simulated ms, so three batches advance 0.1 simulated ms in 30 real ms. Missed deadlines are counted and the scheduler resynchronizes without computing an artificial catch-up burst. If deadlines are missed, actual elapsed time can exceed the nominal slowdown; both times are exported.

The STM32 sends one sample per three batches, around 33 samples/second, using interrupt-driven UART transmission. A busy UART skips a telemetry attempt rather than blocking the model. `skipped_frames`, `late_batches` and `tx_complete` are printed when the session stops. The final UART drain and any remaining LED-animation tail occur after neuron computation stops. That tail does not advance simulation time.

Each sample contains simulation time, elapsed real time, membrane voltage, sodium/potassium/leak currents, E1/E2/I and total synaptic currents, electrode or clamp current, the cumulative model spike count, new-touch bits and the actual LED output mask. Touch bits are accumulated between successful transmissions, so event markers are quantized to the next transmitted sample. The cumulative spike count preserves detection even if a spike is missed by waveform sampling. No neuron equations are evaluated by Python.

## Drawing and replay

The simplified drawing follows the printed model with the **axon pointing right**. The lower branches connect **a to E1, b to I and c to E2**. The a–c LEDs show sodium conductance, d–f potassium conductance, S the soma and 1–5 the axon illustration. Diagram colours identify roles and do not prescribe the physical LED colours.

Firmware adds `led_mask` to all existing trace formats too. It is the shift-register output bitmask captured at the trace sample. The app decodes it using the existing hardware mapping, rather than deriving LED activity from voltage or simulating HH gates. Legacy logs still open, but their unavailable LED states are explicitly labelled. Physical animation after the final sample is outside the recorded simulation interval and is not reconstructed as extra model time.

The live plot follows the latest 50 simulated ms, equivalent to 15 real seconds at 300×. The app retains the most recent 2000 live rows, about one minute of real time. **Save CSV** exports that retained window; **Save UART log** preserves all received data up to the existing 32 MiB session limit. Replay slowdown can be changed independently after stopping; the simulation-time axis remains unchanged. Disconnecting the viewer does not stop the board: use RIGHT to stop it.

## Implementation

- `Application/application.c`: continuous model loop, stop-button debounce, samples and LED-mask capture.
- `Application/live_stream.c`: persistent transmit buffer, nonblocking UART send and bounded shutdown drain.
- `Core/Src/stm32l4xx_it.c`: USART2 interrupt forwards to the existing STM32 HAL driver.
- `Application/menu.c`: continuous mode alongside the existing experiments.
- `uart_protocol.py`: live/session framing, validation and bounded live history.
- `neuron_viewer.py`: scrolling plots, labelled LEDs and replay of exported bitmasks.

The sensor acquisition, two-algorithm comparison, cycle profiling, energy estimates and hardware sleep requirement are separate remaining assignment work. This live interaction mode does not complete those requirements.
