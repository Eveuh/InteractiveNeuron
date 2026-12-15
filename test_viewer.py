import os
import sys
import time
import unittest
from pathlib import Path

from PyQt6 import QtWidgets

from neuron_viewer import SerialReader, Viewer
from uart_protocol import read_log


class ViewerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QtWidgets.QApplication.instance() or QtWidgets.QApplication(sys.argv[:1])

    def setUp(self):
        self.window = Viewer()

    def tearDown(self):
        self.window.close()
        self.app.processEvents()

    def test_demo_plots_replay_and_voltage_clamp(self):
        self.window.load_demo()
        self.assertEqual(len(self.window.parser.runs), 3)
        self.assertEqual([len(run.rows) for run in self.window.parser.runs], [501, 501, 501])
        self.window.history.setCurrentRow(0)
        self.assertEqual(len(self.window.selected.spike_times), 1)
        self.window.seek(2500)
        self.assertAlmostEqual(self.window.replay_time, 12.5)
        self.window.toggle_replay()
        self.window.last_tick -= 0.2
        self.window.tick()
        self.assertGreater(self.window.replay_time, 12.5)
        self.window.history.setCurrentRow(1)
        self.assertEqual(self.window.selected.spike_times, [])
        self.window.history.setCurrentRow(2)
        self.assertTrue(self.window.selected.voltage_clamp)
        self.assertFalse(self.window.drawing.firing)
        self.assertEqual(len(self.window.current_plot.listDataItems()), 5)
        self.window.current_filter.setCurrentText('Synaptic')
        self.assertEqual(len(self.window.current_plot.listDataItems()), 4)

    def test_electrical_formats(self):
        text = ('Current clamp: pulse=10000 nA/cm2\n'
                't_us,V_m_uV,J_cmd_nA_cm2\n0,-60000,0\n100,20000,10000\n'
                'Voltage clamp: hold=-65000 uV, step=40000 uV\n'
                't_us,V_m_uV,J_Na_nA_cm2,J_K_nA_cm2,J_L_nA_cm2,J_C_nA_cm2,J_clamp_nA_cm2\n'
                '0,-65000,-1,2,3,0,4\n100,40000,-5,6,7,8,16\n')
        self.window.load_text(text, 'Electrical format test')
        self.assertTrue(self.window.selected.voltage_clamp)
        self.assertEqual(len(self.window.current_plot.listDataItems()), 5)
        self.window.seek(10000)
        self.assertFalse(self.window.drawing.firing)
        self.window.history.setCurrentRow(0)
        self.assertEqual(len(self.window.current_plot.listDataItems()), 1)

    def test_delayed_uart_rows_still_join_the_same_recording(self):
        self.window.receive(b't_us,V_m_uV,J_cmd_nA_cm2\n0,-60000,0\n')
        self.window.last_data -= 1
        self.window.tick()
        self.window.receive(b'100,10000,1000\n')
        self.window.tick()
        self.assertEqual(len(self.window.parser.runs), 1)
        self.assertEqual(self.window.selected.voltage_mv, [-60, 10])

    def test_live_plots_scroll_and_keep_up_after_buffer_rollover(self):
        text = ('LIVE BEGIN: current clamp; slowdown=300\n'
                't_sim_us,t_wall_ms,V_m_uV,J_cmd_nA_cm2,spike_count,press_mask,led_mask\n')
        text += ''.join(f'{i * 100},{i * 30},-60000,0,0,0,2\n' for i in range(2002))
        self.window.receive(text.encode())
        self.window.tick()
        self.assertTrue(self.window.selected.streaming)
        self.assertFalse(self.window.play_button.isEnabled())
        self.assertEqual(len(self.window.selected.rows), 2000)
        self.assertAlmostEqual(self.window.replay_time, 200.1)
        self.assertEqual(self.window.drawing.led_mask, 2)
        self.window.receive(b'200200,60060,-58000,0,1,3,8320\n')
        self.window.tick()
        self.assertEqual(self.window.plotted_rows, 2003)
        self.assertEqual(self.window.drawing.led_mask, 8320)
        self.assertTrue(self.window.drawing.firing)
        self.assertAlmostEqual(self.window.replay_time, 200.2)
        self.window.last_data -= 1
        self.window.tick()
        self.assertTrue(self.window.selected.streaming)
        self.window.receive(b'LIVE END: reason=button; spikes=1\n')
        self.window.tick()
        self.assertTrue(self.window.play_button.isEnabled())
        self.window.toggle_replay()
        self.assertAlmostEqual(self.window.replay_time, self.window.selected.time_ms[0])

    def test_replay_uses_exported_led_masks(self):
        self.window.load_text('t_us,V_m_uV,J_cmd_nA_cm2,led_mask\n'
                              '0,-60000,0,0\n100,20000,1000,8334\n200,-60000,0,560\n', 'LED replay')
        self.window.seek(5000)
        self.assertEqual(self.window.drawing.led_mask, 8334)
        self.assertTrue(self.window.drawing.firing)
        self.window.seek(10000)
        self.assertEqual(self.window.drawing.led_mask, 560)
        self.assertFalse(self.window.drawing.firing)

    @unittest.skipUnless(hasattr(os, 'openpty'), 'Needs POSIX pseudo-terminals')
    def test_background_serial_fragmented_recording(self):
        master, slave = os.openpty()
        reader = SerialReader(os.ttyname(slave))
        errors, opened = [], []
        reader.received.connect(self.window.receive)
        reader.failed.connect(errors.append)
        reader.connected.connect(lambda: opened.append(True))
        reader.start()
        try:
            deadline = time.monotonic() + 3
            while not opened and not errors and time.monotonic() < deadline:
                self.app.processEvents()
                time.sleep(0.01)
            self.assertEqual(errors, [])
            self.assertTrue(opened)
            payload = b'LIVE BEGIN: current clamp; slowdown=300\r\nt_us,V_m_uV,J_cmd_nA_cm2,spike_count,led_mask\r\n0,-60000,0,0,0\r\n100,20000,10000,1,8320\r\n'
            for i in range(0, len(payload), 7):
                os.write(master, payload[i:i + 7])
            deadline = time.monotonic() + 3
            while time.monotonic() < deadline:
                self.app.processEvents()
                if self.window.parser.runs and len(self.window.parser.runs[0].rows) == 2:
                    break
                time.sleep(0.01)
            self.window.tick()
            self.assertEqual(self.window.selected.voltage_mv, [-60, 20])
            self.assertTrue(self.window.selected.streaming)
            self.assertEqual(self.window.drawing.led_mask, 8320)
            self.assertEqual(b''.join(self.window.raw_chunks), payload)
            self.assertIn('100,20000,10000', self.window.console.toPlainText())
        finally:
            reader.requestInterruption()
            reader.wait(1500)
            os.close(master)
            os.close(slave)


if __name__ == '__main__':
    unittest.main()
