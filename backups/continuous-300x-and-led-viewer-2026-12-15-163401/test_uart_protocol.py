import unittest

from uart_protocol import LineBuffer, UARTParser, read_log


CC = 't_us,V_m_uV,J_cmd_nA_cm2'
VC = 't_us,V_m_uV,J_Na_nA_cm2,J_K_nA_cm2,J_L_nA_cm2,J_C_nA_cm2,J_clamp_nA_cm2'
SCC = 't_sim_us,t_wall_ms,V_m_uV,J_E1_nA_cm2,J_E2_nA_cm2,J_I_nA_cm2,J_syn_nA_cm2,press_mask'
SVC = SCC.replace(',press_mask', ',J_clamp_nA_cm2,press_mask')


class ProtocolTests(unittest.TestCase):
    def test_all_schemas_units_and_roundtrip(self):
        for schema in (CC, VC, SCC, SVC):
            with self.subTest(schema=schema):
                columns = schema.split(',')
                rows = []
                for t, voltage in ((0, -60000), (100, 15000), (200, -50000)):
                    fields = {'t_us': t, 't_sim_us': t, 't_wall_ms': t // 10, 'V_m_uV': voltage,
                              'press_mask': 3 if t == 100 else 0}
                    rows.append(','.join(str(fields.get(c, 1000)) for c in columns))
                parser = read_log(schema + '\n' + '\n'.join(rows))
                run = parser.runs[0]
                self.assertEqual(run.time_ms, [0, 0.1, 0.2])
                self.assertEqual(run.voltage_mv, [-60, 15, -50])
                self.assertEqual(run.spike_times, [] if run.voltage_clamp else [0.1])
                self.assertEqual(run.events(1), [0.1] if 'press_mask' in columns else [])
                self.assertEqual(run.events(4), [])
                self.assertEqual(read_log(run.to_csv()).runs[0].rows, run.rows)

    def test_fragmented_uart(self):
        original = 'Menu µA\r\n' + CC + '\r\n0,-60000,0\r\n100,-59000,1000\r\n'
        for size in (1, 2, 7, 31, 4096):
            framer, parser = LineBuffer(), UARTParser()
            data = original.encode()
            for i in range(0, len(data), size):
                for line in framer.feed(data[i:i + size]):
                    parser.consume(line)
            self.assertEqual(len(parser.runs[0].rows), 2)
            self.assertEqual(framer.pending, '')

    def test_metadata_and_menu_previews(self):
        parser = read_log('Current clamp: pulse=10000 nA/cm2\nDetected spikes: 1\n' + CC +
                          '\n0,-60000,0\n100,15000,10000\nPeak voltage: 15000 uV\n' +
                          '| Choose clamp |\n| > Voltage clamp |\n' +
                          'Preparing interactive voltage clamp...\nHolding voltage: 40000 uV\nREADY: recording\n' +
                          SVC + '\n0,0,40000,0,0,0,0,20,0\n')
        self.assertEqual(len(parser.runs), 2)
        self.assertIn('Peak voltage: 15000 uV', parser.runs[0].messages)
        self.assertTrue(parser.runs[0].title.startswith('Current clamp:'))
        self.assertFalse(parser.runs[0].voltage_clamp)
        self.assertTrue(parser.runs[1].voltage_clamp)
        self.assertEqual(parser.runs[1].spike_times, [])
        self.assertNotIn('Detected spikes: 1', parser.runs[1].messages)

    def test_reject_corrupted_and_nonmonotonic_rows(self):
        parser = read_log(CC + '\n0,-60000,0\n100,NaN,0\n100,0\n-10,0,0\n0,0,0\n100,inf,0\n100,-59000,1000\n')
        self.assertEqual(len(parser.runs[0].rows), 2)
        self.assertEqual(parser.warnings, 5)
        parser = read_log(SCC + '\n0,0,-60000,0,0,0,0,9\n100,10,-60000,0,0,0,0,1.5\n')
        self.assertEqual(parser.warnings, 2)

    def test_recording_status_and_boundaries(self):
        parser = UARTParser()
        parser.consume('Preparing interactive current clamp...')
        parser.consume('READY: touch')
        self.assertIn('Recording on STM32', parser.status)
        parser.consume(CC)
        parser.consume('0,-60000,0')
        parser.consume(CC)
        parser.consume('0,-59000,0')
        parser.finish()
        self.assertEqual(len(parser.runs), 2)
        self.assertTrue(all(run.complete for run in parser.runs))

    def test_reject_duplicate_columns(self):
        parser = read_log('t_us,V_m_uV,V_m_uV\n0,-60000,-60000\n')
        self.assertEqual(parser.runs, [])
        self.assertEqual(parser.warnings, 1)


if __name__ == '__main__':
    unittest.main()
