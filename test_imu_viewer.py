import sys
import unittest

from PyQt6 import QtWidgets
import pyqtgraph as pg

from neuron_viewer import Viewer
from uart_protocol import IMUParser, LineBuffer


IMU_LOG = (
    'IMU #10: 60/60 samples, 30 Hz, acquisition=1975 ms, pause=2000 ms, clock=80000000 Hz\r\n'
    'IMU motion: A peak=6609/1200 -> MOVING; B mean=1126/120 -> MOVING (raw-count changes)\r\n'
    'IMU A: 1525 cycles, 19062 ns, 762500 pJ; B: 2104 cycles, 26300 ns, 1052000 pJ\r\n'
    'IMU energy model: acquisition + one algorithm + 2000 ms nominal sleep.\r\n'
    'IMU A estimate: active=79000768 nJ, sleep=30000 nJ, total=79030768 nJ\r\n'
    'IMU B estimate: active=79001048 nJ, sleep=30000 nJ, total=79031048 nJ\r\n'
)
NEXT_WINDOW = 'IMU #11: 60/60 samples, 30 Hz, acquisition=2000 ms, pause=2000 ms, clock=80000000 Hz'


def parse_imu(text):
    parser = IMUParser()
    for line in text.splitlines():
        parser.consume(line)
    return parser


class IMUParserTests(unittest.TestCase):
    def test_detailed_report_uses_transmitted_values(self):
        window = parse_imu(IMU_LOG).latest
        self.assertEqual((window.number, window.samples, window.rate_hz, window.clock_hz), (10, 60, 30, 80000000))
        self.assertEqual((window.a.feature, window.a.threshold, window.a.decision), (6609, 1200, 'MOVING'))
        self.assertEqual((window.b.cycles, window.b.time_ns, window.b.processing_energy_pj), (2104, 26300, 1052000))
        self.assertEqual((window.a.active_energy_nj, window.a.sleep_energy_nj, window.a.total_energy_nj),
                         (79000768, 30000, 79030768))

    def test_new_window_and_compact_status_clear_previous_measurements(self):
        parser = parse_imu(IMU_LOG)
        parser.consume(NEXT_WINDOW)
        self.assertIsNone(parser.latest.a.cycles)
        self.assertIsNone(parser.latest.b.total_energy_nj)
        parser.consume('IMU: STILL')
        self.assertIsNone(parser.latest)
        self.assertIn('STILL', parser.status)

    def test_fragmented_uart_recovers_a_complete_report(self):
        parser, framer = IMUParser(), LineBuffer()
        data = IMU_LOG.encode()
        for offset in range(0, len(data), 7):
            for line in framer.feed(data[offset:offset + 7]):
                parser.consume(line)
        self.assertEqual(parser.latest.b.total_energy_nj, 79031048)

    def test_errors_clear_values_and_orphan_messages_are_not_assigned(self):
        parser = parse_imu(IMU_LOG)
        parser.consume('IMU window rejected: SPI/FIFO error')
        self.assertIsNone(parser.latest)
        parser.consume(IMU_LOG.splitlines()[2])
        self.assertIsNone(parser.latest)
        self.assertIn('Incomplete', parser.status)
        parser.consume('IMU initialization failed; neuron controls remain available.')
        self.assertIn('initialization failed', parser.status)

    def test_unavailable_profiling_and_overlapping_experiment_clear_energy(self):
        parser = parse_imu(IMU_LOG)
        parser.consume('IMU energy comparison skipped during neuron experiment activity.')
        self.assertIsNone(parser.latest.a.total_energy_nj)
        self.assertEqual(parser.latest.a.cycles, 1525)
        self.assertIn('excluded', parser.latest.energy_note)
        parser.consume('IMU profiling unavailable: cycle counter did not advance.')
        self.assertIsNone(parser.latest.b.cycles)
        self.assertIsNone(parser.latest.b.processing_energy_pj)

    def test_bad_headers_and_malformed_data_do_not_become_measurements(self):
        parser = parse_imu(IMU_LOG)
        parser.consume(NEXT_WINDOW.replace('80000000', '0'))
        self.assertIsNone(parser.latest)
        parser.consume(NEXT_WINDOW)
        parser.consume(IMU_LOG.splitlines()[2].replace('1525', 'NaN'))
        self.assertIsNone(parser.latest.a.cycles)
        self.assertIn('Malformed', parser.status)
        self.assertFalse(parser.consume('t_us,V_m_uV,J_cmd_nA_cm2'))


class IMUTabTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QtWidgets.QApplication.instance() or QtWidgets.QApplication(sys.argv[:1])

    def setUp(self):
        self.window = Viewer()

    def tearDown(self):
        self.window.close()
        self.app.processEvents()

    def test_third_tab_table_units_and_bar_charts(self):
        self.window.load_text(IMU_LOG, 'IMU test fixture')
        self.assertEqual(self.window.tabs.tabText(2), 'IMU comparison')
        self.assertEqual(self.window.tabs.currentIndex(), 2)
        self.assertEqual(self.window.imu_table.item(3, 1).text(), '19.062')
        self.assertEqual(self.window.imu_table.item(4, 1).text(), '0.7625')
        self.assertEqual(self.window.imu_table.item(7, 2).text(), '79,031.048')
        bars = [item for item in self.window.imu_time_plot.getPlotItem().items if isinstance(item, pg.BarGraphItem)]
        self.assertEqual(len(bars), 2)
        self.assertAlmostEqual(bars[0].opts['height'][0], 19.062)
        self.assertIn('80 MHz', self.window.imu_metadata.text())
        self.assertEqual(self.window.imu_table.rowCount(), 8)
        self.assertIn('A: 1,200', self.window.imu_thresholds.text())
        self.assertIn('B: 120', self.window.imu_thresholds.text())

    def test_compact_status_and_failures_have_no_stale_charts(self):
        self.window.load_text(IMU_LOG, 'IMU test fixture')
        self.window.receive(b'IMU: STILL\r\n')
        self.assertIn('STILL', self.window.imu_status.text())
        self.assertEqual(self.window.imu_table.item(3, 1).text(), '—')
        self.assertEqual(self.window.imu_time_plot.getPlotItem().items, [])
        self.assertFalse(self.window.imu_hint.isHidden())
        self.assertTrue(self.window.imu_thresholds.isHidden())
        self.window.receive(b'IMU initialization failed; neuron controls remain available.\r\n')
        self.assertIn('failed', self.window.imu_status.text())

    def test_partial_next_report_does_not_reuse_previous_energy(self):
        self.window.load_text(IMU_LOG, 'IMU test fixture')
        self.window.receive((NEXT_WINDOW + '\r\n').encode())
        self.assertEqual(self.window.imu_table.item(7, 1).text(), '—')
        self.assertEqual(self.window.imu_table.item(0, 2).text(), '—')
        self.window.receive(IMU_LOG.splitlines()[1].encode() + b'\r\n')
        self.assertEqual(self.window.imu_table.item(1, 2).text(), 'MOVING')
        self.assertEqual(self.window.imu_table.item(3, 2).text(), '—')

    def test_imu_and_neuron_recordings_coexist(self):
        payload = IMU_LOG + 't_us,V_m_uV,J_cmd_nA_cm2\r\n0,-60000,0\r\n100,20000,1000\r\n'
        for offset in range(0, len(payload), 11):
            self.window.receive(payload[offset:offset + 11].encode())
        self.window.tick()
        self.assertEqual(self.window.selected.voltage_mv, [-60, 20])
        self.assertEqual(self.window.imu_table.item(2, 1).text(), '1,525')
        self.assertEqual(b''.join(self.window.raw_chunks).decode(), payload)


if __name__ == '__main__':
    unittest.main()
