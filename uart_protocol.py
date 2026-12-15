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
            self.active = TraceRun(parts, title, list(self.context))
            self.runs.append(self.active)
            self.runs = self.runs[-24:]
            self.new_context = False
            self.status = 'Receiving recorded trace'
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
                self.active.rows.append(row)
                self.active.complete = False
            except ValueError:
                self.warnings += 1
            return
        self.finish()
        starts_run = line.startswith(('Current clamp:', 'Voltage clamp:', 'Preparing interactive'))
        if starts_run:
            self.context = [line]
            self.title = line.replace('Preparing interactive ', '').rstrip('.')
            self.new_context = True
            self.status = 'Preparing experiment'
        elif line.startswith('READY:'):
            self.context.append(line)
            self.status = 'Recording on STM32 — waiting for the completed trace'
        elif line.startswith(('Recording complete:', 'Touch events:', 'Detected spikes:', 'Peak voltage:',
                              'Settled voltage:', 'Target:', 'Holding voltage:', 'Electrode current:',
                              'Voltage held:', 'Soma indicator:')):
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
