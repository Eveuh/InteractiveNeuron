import codecs
import csv
import io
import math
import re
from dataclasses import dataclass, field


class LineBuffer:
    def __init__(self):
        self.decoder = codecs.getincrementaldecoder('utf-8')(errors='replace')
        self.pending = ''

    def feed(self, data):
        self.pending += self.decoder.decode(data)
        lines = self.pending.split('\n')
        self.pending = lines.pop()
        if len(self.pending) > 262144:
            self.pending = ''
            raise ValueError('UART line exceeds 256 KiB')
        return [line.rstrip('\r') for line in lines]


@dataclass
class TraceRun:
    columns: tuple
    title: str
    messages: list = field(default_factory=list)
    rows: list = field(default_factory=list)
    complete: bool = False
    live: bool = False
    discarded_rows: int = 0

    @property
    def streaming(self):
        return self.live and not self.complete

    @property
    def total_rows(self):
        return len(self.rows) + self.discarded_rows

    @property
    def voltage_clamp(self):
        return 'J_clamp_nA_cm2' in self.columns

    def values(self, name):
        index = self.columns.index(name)
        return [row[index] for row in self.rows]

    @property
    def time_ms(self):
        return [row[0] / 1000 for row in self.rows]

    @property
    def voltage_mv(self):
        return [v / 1000 for v in self.values('V_m_uV')]

    @property
    def spike_times(self):
        if self.voltage_clamp:
            return []
        times, volts = self.time_ms, self.voltage_mv
        if 'spike_count' in self.columns:
            counts = self.values('spike_count')
            return [times[i] for i in range(1, len(counts)) if counts[i] > counts[i - 1]]
        return [times[i] for i in range(1, len(volts)) if volts[i - 1] < 0 <= volts[i]]

    def events(self, bit):
        if 'press_mask' not in self.columns:
            return []
        return [t for t, mask in zip(self.time_ms, self.values('press_mask')) if int(mask) & bit]

    def to_csv(self):
        output = io.StringIO(newline='')
        writer = csv.writer(output)
        writer.writerow(self.columns)
        writer.writerows(tuple(int(x) if x.is_integer() else x for x in row) for row in self.rows)
        return output.getvalue()


class UARTParser:
    def __init__(self):
        self.runs = []
        self.active = None
        self.context = []
        self.title = 'Imported trace'
        self.status = 'Waiting for a recording'
        self.warnings = 0
        self.new_context = False
        self.pending_live = False

    def finish(self):
        if self.active is not None:
            self.active.complete = True
            self.active = None

    def consume(self, line):
        line = line.strip().lstrip('\ufeff')
        parts = tuple(item.strip() for item in line.split(','))
        if parts[0] in ('t_us', 't_sim_us') and 'V_m_uV' in parts:
            self.finish()
            if len(set(parts)) != len(parts):
                self.warnings += 1
                return
            title = self.title
            if title == 'Imported trace':
                title = 'Voltage clamp' if 'J_clamp_nA_cm2' in parts else 'Current clamp'
            self.active = TraceRun(parts, title, list(self.context), live=self.pending_live or 'spike_count' in parts)
            self.runs.append(self.active)
            self.runs = self.runs[-24:]
            self.new_context = False
            self.status = 'LIVE · 300× slowdown · RIGHT stops the run' if self.active.live else 'Receiving recorded trace'
            self.pending_live = False
            return
        if not line:
            return
        if self.active is not None and re.match(r'^[+\-\d.]', line) and ',' in line:
            try:
                row = tuple(float(item) for item in parts)
                if len(row) != len(self.active.columns) or not all(math.isfinite(x) for x in row):
                    raise ValueError()
                if row[0] < 0 or (self.active.rows and row[0] <= self.active.rows[-1][0]):
                    raise ValueError()
                if 'press_mask' in self.active.columns:
                    mask = row[self.active.columns.index('press_mask')]
                    if mask != int(mask) or not 0 <= mask <= 7:
                        raise ValueError()
                if 'led_mask' in self.active.columns:
                    mask = row[self.active.columns.index('led_mask')]
                    if mask != int(mask) or not 0 <= mask <= 65535 or int(mask) & 0xC101:
                        raise ValueError()
                if 'spike_count' in self.active.columns:
                    count = row[self.active.columns.index('spike_count')]
                    if count != int(count) or count < 0:
                        raise ValueError()
                    if self.active.rows and count < self.active.rows[-1][self.active.columns.index('spike_count')]:
                        raise ValueError()
                self.active.rows.append(row)
                self.active.complete = False
                if self.active.live and len(self.active.rows) > 2000:
                    del self.active.rows[0]
                    self.active.discarded_rows += 1
            except ValueError:
                self.warnings += 1
            return
        self.finish()
        if line.startswith('LIVE BEGIN:'):
            self.context = [line]
            self.title = line.removeprefix('LIVE BEGIN:').strip()
            self.new_context = True
            self.pending_live = True
            self.status = 'Preparing continuous experiment at 300× slowdown'
            return
        if line.startswith('LIVE END:'):
            if self.runs:
                self.runs[-1].messages.append(line)
            self.pending_live = False
            self.status = 'Live session stopped · replay and CSV export available'
            return
        starts_run = line.startswith(('Current clamp:', 'Voltage clamp:', 'Preparing interactive'))
        if starts_run:
            self.pending_live = False
            self.context = [line]
            self.title = line.replace('Preparing interactive ', '').rstrip('.')
            self.new_context = True
            self.status = 'Preparing experiment'
        elif line.startswith('READY:'):
            self.context.append(line)
            self.status = 'Recording on STM32 — waiting for the completed trace'
        elif line.startswith(('Recording complete:', 'Touch events:', 'Detected spikes:', 'Peak voltage:',
                              'Settled voltage:', 'Target:', 'Holding voltage:', 'Electrode current:',
                              'Voltage held:', 'Soma indicator:', 'Live controls:')):
            self.context.append(line)
            if not self.new_context and self.runs:
                self.runs[-1].messages.append(line)
            if line.startswith('Recording complete:'):
                self.status = 'Recording complete — receiving results'
        elif 'not implemented' in line or 'ADC read failed' in line:
            self.status = line


def read_log(text):
    parser = UARTParser()
    for line in text.splitlines():
        parser.consume(line)
    parser.finish()
    return parser


@dataclass
class IMUAlgorithm:
    feature: int | None = None
    threshold: int | None = None
    decision: str = '—'
    cycles: int | None = None
    time_ns: int | None = None
    processing_energy_pj: int | None = None
    active_energy_nj: int | None = None
    sleep_energy_nj: int | None = None
    total_energy_nj: int | None = None


@dataclass
class IMUWindow:
    number: int
    samples: int
    expected: int
    rate_hz: int
    acquisition_ms: int
    pause_ms: int
    clock_hz: int
    a: IMUAlgorithm = field(default_factory=IMUAlgorithm)
    b: IMUAlgorithm = field(default_factory=IMUAlgorithm)
    energy_note: str = 'Waiting for energy estimates from the STM32.'


class IMUParser:
    def __init__(self):
        self.latest = None
        self.status = 'Waiting for IMU data from the STM32.'
        self.pending_header = None

    def start_window(self, values):
        window = IMUWindow(*values)
        self.pending_header = None
        if window.expected == 0 or window.samples > window.expected or window.rate_hz == 0 or window.clock_hz == 0:
            self.latest = None
            self.status = 'Invalid IMU recording header.'
        else:
            self.latest = window
            self.status = f'Latest detailed recording: window #{window.number}.'
        return True

    def consume(self, line):
        line = line.strip()
        if line in ('IMU: MOVING', 'IMU: STILL'):
            self.pending_header = None
            self.latest = None
            self.status = f'{line} · detailed measurements are not being sent.'
            return True
        if line.startswith(('IMU initialization failed', 'IMU window rejected:')):
            self.pending_header = None
            self.latest = None
            self.status = line
            return True
        if line.startswith('Idle:'):
            self.status = ('Controls idle · last detailed measurements retained.' if self.latest is not None
                           else 'Controls idle · waiting for movement or a button.')
            return True
        if line.startswith('Activity detected:'):
            self.status = 'Controls awake · waiting for the next IMU report.'
            return True
        number = r'(\d{1,10})'
        readable_header = re.fullmatch(
            rf'IMU #{number} \| {number}/{number} samples at {number} Hz \| clock={number} Hz', line)
        if readable_header:
            self.latest = None
            self.pending_header = tuple(map(int, readable_header.groups()))
            self.status = f'Receiving IMU recording #{self.pending_header[0]}.'
            return True
        duration = re.fullmatch(rf'Acquisition: {number} ms \| Nominal pause: {number} ms', line)
        if duration:
            if self.pending_header is None:
                self.latest = None
                self.status = 'Incomplete IMU report · waiting for a recording header.'
                return True
            sequence, samples, expected, rate, clock = self.pending_header
            acquisition, pause = map(int, duration.groups())
            return self.start_window((sequence, samples, expected, rate, acquisition, pause, clock))
        thresholds = re.fullmatch(rf'Thresholds \(raw counts\): A={number} \| B={number}', line)
        cells = [cell.strip() for cell in line.strip('|').split('|')] if line.startswith('|') else []
        table_fields = {
            'Change (raw counts)': ('feature', 1),
            'Cycles': ('cycles', 1),
            'Time (us)': ('time_ns', 1000),
            'Processing energy (uJ)': ('processing_energy_pj', 1000000),
            'Active estimate (uJ)': ('active_energy_nj', 1000),
            'Nominal sleep (uJ)': ('sleep_energy_nj', 1000),
            'Total estimate (uJ)': ('total_energy_nj', 1000),
        }
        table_row = len(cells) == 3 and (cells[0] in table_fields or cells[0] == 'Decision')
        if thresholds or table_row:
            if self.latest is None:
                self.status = 'Incomplete IMU report · waiting for a recording header.'
                return True
            if thresholds:
                self.latest.a.threshold, self.latest.b.threshold = map(int, thresholds.groups())
            elif cells[0] == 'Decision':
                if cells[1] not in ('MOVING', 'STILL') or cells[2] not in ('MOVING', 'STILL'):
                    self.status = 'Malformed IMU message ignored.'
                else:
                    self.latest.a.decision, self.latest.b.decision = cells[1:]
            else:
                attr, scale = table_fields[cells[0]]
                try:
                    numbers = [float(value) for value in cells[1:]]
                    if any(not math.isfinite(value) or value < 0 or
                           (scale == 1 and value != int(value)) for value in numbers):
                        raise ValueError()
                    values = [round(value * scale) for value in numbers]
                    if any(value > 0xFFFFFFFF for value in values):
                        raise ValueError()
                    for algorithm, value in zip((self.latest.a, self.latest.b), values):
                        setattr(algorithm, attr, value)
                except (ValueError, OverflowError):
                    self.status = 'Malformed IMU message ignored.'
            return True
        header = re.fullmatch(
            rf'IMU #{number}: {number}/{number} samples, {number} Hz, '
            rf'acquisition={number} ms, pause={number} ms, clock={number} Hz', line)
        if header:
            return self.start_window(tuple(map(int, header.groups())))
        if line.startswith('IMU #'):
            self.pending_header = None
            self.latest = None
            self.status = 'Invalid IMU recording header.'
            return True
        motion = re.fullmatch(
            rf'IMU motion: A peak={number}/{number} -> (MOVING|STILL); '
            rf'B mean={number}/{number} -> (MOVING|STILL) \(raw-count changes\)', line)
        timing = re.fullmatch(
            rf'IMU A: {number} cycles, {number} ns, {number} pJ; '
            rf'B: {number} cycles, {number} ns, {number} pJ', line)
        energy = re.fullmatch(rf'IMU ([AB]) estimate: active={number} nJ, sleep={number} nJ, total={number} nJ', line)
        relevant = line.startswith(('IMU motion:', 'IMU A:', 'IMU energy model:', 'IMU A estimate:',
                                    'IMU B estimate:', 'IMU profiling unavailable:', 'IMU energy comparison skipped'))
        if not relevant:
            return False
        if self.latest is None:
            self.status = 'Incomplete IMU report · waiting for a recording header.'
            return True
        window = self.latest
        if motion:
            values = motion.groups()
            for algorithm, offset in ((window.a, 0), (window.b, 3)):
                algorithm.feature = int(values[offset])
                algorithm.threshold = int(values[offset + 1])
                algorithm.decision = values[offset + 2]
        elif timing:
            values = tuple(map(int, timing.groups()))
            for algorithm, offset in ((window.a, 0), (window.b, 3)):
                algorithm.cycles, algorithm.time_ns, algorithm.processing_energy_pj = values[offset:offset + 3]
        elif energy:
            algorithm = window.a if energy[1] == 'A' else window.b
            algorithm.active_energy_nj, algorithm.sleep_energy_nj, algorithm.total_energy_nj = map(int, energy.groups()[1:])
        elif line.startswith('IMU energy model:'):
            window.energy_note = line.removeprefix('IMU energy model:').strip()
        elif line.startswith('IMU profiling unavailable:'):
            for algorithm in (window.a, window.b):
                algorithm.cycles = algorithm.time_ns = algorithm.processing_energy_pj = None
                algorithm.active_energy_nj = algorithm.sleep_energy_nj = algorithm.total_energy_nj = None
            window.energy_note = 'Profiling unavailable · energy comparison unavailable.'
        elif line.startswith('IMU energy comparison skipped'):
            for algorithm in (window.a, window.b):
                algorithm.active_energy_nj = algorithm.sleep_energy_nj = algorithm.total_energy_nj = None
            window.energy_note = 'Energy comparison excluded: neuron experiment overlapped this recording.'
        else:
            self.status = 'Malformed IMU message ignored.'
        return True
