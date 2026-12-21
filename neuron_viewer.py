import argparse
import bisect
import sys
import time
from pathlib import Path

import pyqtgraph as pg
import serial
from serial.tools import list_ports
from PyQt6 import QtCore, QtGui, QtWidgets

from uart_protocol import IMUParser, LineBuffer, UARTParser, read_log


COLORS = {'J_cmd': '#efc86b', 'J_Na': '#ff8a80', 'J_K': '#71b7ff', 'J_L': '#adb8ce',
          'J_C': '#d8b0ff', 'J_clamp': '#f3c464', 'J_E1': '#5fdec1', 'J_E2': '#83baff',
          'J_I': '#d69cf5', 'J_syn': '#ffffff'}


class SerialReader(QtCore.QThread):
    received = QtCore.pyqtSignal(bytes)
    connected = QtCore.pyqtSignal()
    failed = QtCore.pyqtSignal(str)

    def __init__(self, port, baud=115200):
        super().__init__()
        self.port, self.baud = port, baud

    def run(self):
        try:
            with serial.Serial(self.port, self.baud, timeout=0.1) as connection:
                self.connected.emit()
                while not self.isInterruptionRequested():
                    data = connection.read(max(1, min(connection.in_waiting, 8192)))
                    if data:
                        self.received.emit(data)
        except (serial.SerialException, OSError) as error:
            self.failed.emit(str(error))


class NeuronDrawing(QtWidgets.QWidget):
    def __init__(self):
        super().__init__()
        self.setMinimumSize(360, 260)
        self.setMaximumHeight(330)
        self.voltage = None
        self.active = (False, False, False)
        self.firing = False
        self.clamped = False
        self.led_mask = None

    def paintEvent(self, event):
        painter = QtGui.QPainter(self)
        painter.setRenderHint(QtGui.QPainter.RenderHint.Antialiasing)
        scale = min(self.width() / 500, self.height() / 360)
        painter.translate((self.width() - 500 * scale) / 2, (self.height() - 360 * scale) / 2)
        painter.scale(scale, scale)
        painter.setPen(QtGui.QPen(QtGui.QColor('#778baa'), 8, QtCore.Qt.PenStyle.SolidLine,
                                 QtCore.Qt.PenCapStyle.RoundCap, QtCore.Qt.PenJoinStyle.RoundJoin))
        branches = (
            ((262, 105), (280, 68), (300, 45), (305, 23)),
            ((280, 68), (309, 66), (326, 46)), ((300, 45), (282, 28)),
            ((237, 100), (231, 67), (219, 40), (205, 24)),
            ((231, 67), (246, 44), (250, 22)), ((219, 40), (192, 40)),
            ((205, 115), (167, 91), (140, 73), (115, 61)),
            ((167, 91), (151, 54), (137, 38)), ((140, 73), (111, 85)),
            ((265, 185), (292, 214), (325, 244), (350, 278)),
            ((325, 244), (349, 230), (370, 235)), ((292, 214), (310, 199)),
            ((240, 190), (240, 227), (238, 260), (230, 291)),
            ((238, 260), (260, 276)), ((240, 227), (216, 243)),
            ((205, 178), (180, 207), (144, 237), (105, 280)),
            ((144, 237), (116, 235)), ((180, 207), (158, 191)),
            ((285, 145), (315, 146), (343, 158), (375, 164), (408, 160), (440, 164), (467, 168)),
            ((467, 168), (482, 146), (490, 128)), ((467, 168), (486, 181), (492, 202)),
            ((467, 168), (492, 165)))
        for points in branches:
            path = QtGui.QPainterPath(QtCore.QPointF(*points[0]))
            for point in points[1:]:
                path.lineTo(*point)
            painter.drawPath(path)
        painter.setBrush(QtGui.QColor('#4b422c' if self.firing else '#314763'))
        painter.setPen(QtGui.QPen(QtGui.QColor('#93b4d8'), 2))
        painter.drawEllipse(QtCore.QPointF(240, 145), 48, 48)
        painter.setFont(QtGui.QFont('Arial', 13))
        painter.setPen(QtGui.QColor('#e5edf9'))
        label = '—' if self.voltage is None else f'{self.voltage:.1f}'
        painter.drawText(QtCore.QRectF(203, 143, 74, 36), QtCore.Qt.AlignmentFlag.AlignCenter, f'{label}\nmV')
        for i, (name, color, x, y) in enumerate((('E1', '#5fdec1', 350, 278),
                                                ('E2', '#83baff', 105, 280), ('I', '#d69cf5', 230, 291))):
            painter.setBrush(QtGui.QColor(color if self.active[i] else '#233047'))
            painter.setPen(QtGui.QPen(QtGui.QColor(color), 2))
            painter.drawEllipse(QtCore.QPointF(x, y), 14, 14)
            painter.drawText(QtCore.QRectF(x - 23, y + 17, 46, 22), QtCore.Qt.AlignmentFlag.AlignCenter, name)
        leds = (('a', 1, 280, 204, '#ff9c8b'), ('b', 2, 240, 211, '#ff9c8b'),
                ('c', 3, 185, 198, '#ff9c8b'), ('d', 4, 185, 102, '#83baff'),
                ('e', 5, 235, 84, '#83baff'), ('f', 6, 269, 87, '#83baff'),
                ('1', 7, 305, 145, '#f3c464'), ('2', 9, 340, 155, '#f3c464'),
                ('3', 10, 371, 162, '#f3c464'), ('4', 11, 403, 160, '#f3c464'),
                ('5', 12, 435, 164, '#f3c464'), ('S', 13, 240, 123, '#f3c464'))
        painter.setFont(QtGui.QFont('Arial', 12, QtGui.QFont.Weight.Bold))
        for name, bit, x, y, color in leds:
            on = self.led_mask is not None and bool(self.led_mask & (1 << bit))
            if on:
                painter.setPen(QtCore.Qt.PenStyle.NoPen)
                glow = QtGui.QColor(color)
                glow.setAlpha(65)
                painter.setBrush(glow)
                painter.drawEllipse(QtCore.QPointF(x, y), 12, 12)
            painter.setPen(QtGui.QPen(QtGui.QColor(color), 1.5))
            painter.setBrush(QtGui.QColor(color if on else '#152235'))
            painter.drawEllipse(QtCore.QPointF(x, y), 6, 6)
            painter.setPen(QtGui.QColor(color))
            painter.drawText(QtCore.QRectF(x - 14, y - 26, 28, 18), QtCore.Qt.AlignmentFlag.AlignCenter, name)
        painter.setPen(QtGui.QColor('#b7c5da'))
        painter.setFont(QtGui.QFont('Arial', 12))
        caption = 'Voltage held by clamp' if self.clamped else 'Single-compartment model · axon animation illustrative'
        painter.drawText(QtCore.QRectF(0, 332, 500, 24), QtCore.Qt.AlignmentFlag.AlignCenter, caption)


class Viewer(QtWidgets.QMainWindow):
    def __init__(self):
        super().__init__()
        self.setWindowTitle('Interactive Neuron · UART viewer')
        available = QtWidgets.QApplication.primaryScreen().availableGeometry()
        self.resize(min(1480, available.width() - 40), min(980, available.height() - 60))
        self.parser = UARTParser()
        self.imu_parser = IMUParser()
        self.framer = LineBuffer()
        self.worker = None
        self.selected = None
        self.raw_chunks = []
        self.raw_size = 0
        self.dirty = False
        self.last_data = 0
        self.replaying = False
        self.replay_time = 0.0
        self.last_tick = time.monotonic()
        self.plotted_rows = -1
        self.build_ui()
        self.refresh_ports()
        self.timer = QtCore.QTimer(self)
        self.timer.timeout.connect(self.tick)
        self.timer.start(40)

    def build_ui(self):
        central = QtWidgets.QWidget()
        self.setCentralWidget(central)
        layout = QtWidgets.QVBoxLayout(central)
        top = QtWidgets.QHBoxLayout()
        self.ports = QtWidgets.QComboBox()
        self.ports.setMinimumWidth(260)
        top.addWidget(QtWidgets.QLabel('UART · 115200 baud'))
        top.addWidget(self.ports)
        self.button(top, 'Refresh', self.refresh_ports)
        self.connect_button = self.button(top, 'Connect', self.toggle_connection)
        top.addStretch()
        self.button(top, 'Open log / CSV', self.open_log)
        self.button(top, 'Demo', self.load_demo)
        self.button(top, 'Save CSV', self.save_csv)
        self.button(top, 'Save UART log', self.save_log)
        layout.addLayout(top)
        self.status = QtWidgets.QLabel('Disconnected · connect the NUCLEO or open a saved log')
        self.status.setStyleSheet('color: #80d8c4; padding: 8px; background: #182537; border-radius: 5px;')
        layout.addWidget(self.status)
        split = QtWidgets.QSplitter()
        layout.addWidget(split, 1)
        side = QtWidgets.QWidget()
        side.setMinimumWidth(390)
        side.setMaximumWidth(470)
        left = QtWidgets.QVBoxLayout(side)
        self.source = QtWidgets.QLabel('No trace selected')
        self.source.setWordWrap(True)
        self.source.setStyleSheet('font-size: 16px; font-weight: bold;')
        left.addWidget(self.source)
        self.summary = QtWidgets.QLabel('')
        self.summary.setWordWrap(True)
        left.addWidget(self.summary)
        self.drawing = NeuronDrawing()
        left.addWidget(self.drawing)
        note = QtWidgets.QLabel('a–c: sodium conductance · d–f: potassium conductance\nS: soma spike · 1–5: axon animation\nLED colours identify roles; lit states come from the board.')
        note.setWordWrap(True)
        left.addWidget(note)
        replay = QtWidgets.QHBoxLayout()
        self.play_button = self.button(replay, 'Replay', self.toggle_replay)
        replay.addWidget(QtWidgets.QLabel('Slowdown'))
        self.slowdown = QtWidgets.QComboBox()
        for value in (1, 10, 50, 100, 200, 300):
            self.slowdown.addItem(f'{value}×', value)
        self.slowdown.setCurrentIndex(3)
        replay.addWidget(self.slowdown)
        left.addLayout(replay)
        self.slider = QtWidgets.QSlider(QtCore.Qt.Orientation.Horizontal)
        self.slider.setRange(0, 10000)
        self.slider.sliderMoved.connect(self.seek)
        left.addWidget(self.slider)
        self.time_label = QtWidgets.QLabel('Simulation time: —')
        left.addWidget(self.time_label)
        left.addWidget(QtWidgets.QLabel('Recordings'))
        self.history = QtWidgets.QListWidget()
        self.history.setMaximumHeight(100)
        self.history.currentRowChanged.connect(self.select_run)
        left.addWidget(self.history)
        self.follow = QtWidgets.QCheckBox('Select newest recording')
        self.follow.setChecked(True)
        left.addWidget(self.follow)
        self.details = QtWidgets.QPlainTextEdit()
        self.details.setReadOnly(True)
        self.details.setMaximumHeight(110)
        self.details.setPlaceholderText('The STM32’s experiment settings and measurements appear here.')
        left.addWidget(self.details)
        controls = QtWidgets.QLabel('On the board\nENTER: choose / confirm\nUP / DOWN: browse\nRIGHT: run / stop continuous mode\nLEFT: automatic synaptic tests (current clamp)\n\nClose other serial terminals before connecting.\nPlots and LEDs come from the STM32.')
        controls.setWordWrap(True)
        left.addWidget(controls)
        left.addStretch()
        sidebar = QtWidgets.QScrollArea()
        sidebar.setWidgetResizable(True)
        sidebar.setMinimumWidth(410)
        sidebar.setMaximumWidth(490)
        sidebar.setFrameShape(QtWidgets.QFrame.Shape.NoFrame)
        sidebar.setWidget(side)
        split.addWidget(sidebar)
        self.tabs = QtWidgets.QTabWidget()
        split.addWidget(self.tabs)
        plots = QtWidgets.QWidget()
        plot_layout = QtWidgets.QVBoxLayout(plots)
        options = QtWidgets.QHBoxLayout()
        options.addWidget(QtWidgets.QLabel('Current traces'))
        self.current_filter = QtWidgets.QComboBox()
        self.current_filter.addItems(['All', 'Electrode / clamp', 'Ionic', 'Synaptic'])
        self.current_filter.currentTextChanged.connect(self.redraw)
        options.addWidget(self.current_filter)
        options.addStretch()
        plot_layout.addLayout(options)
        self.voltage_plot = self.make_plot('Membrane voltage', 'Voltage', 'mV')
        self.current_plot = self.make_plot('Currents', 'Current density', 'µA/cm²')
        self.current_plot.addLegend(offset=(12, 10))
        self.event_plot = self.make_plot('Recorded touch events', 'Input', '')
        self.event_plot.getAxis('left').setTicks([[(1, 'E1'), (2, 'E2'), (3, 'I')]])
        self.event_plot.setYRange(0.5, 3.5)
        self.event_plot.setMaximumHeight(155)
        self.current_plot.setXLink(self.voltage_plot)
        self.event_plot.setXLink(self.voltage_plot)
        self.cursors = []
        for plot in (self.voltage_plot, self.current_plot, self.event_plot):
            plot_layout.addWidget(plot, 1)
            cursor = pg.InfiniteLine(pos=0, pen=pg.mkPen('#e9edf7', width=1, style=QtCore.Qt.PenStyle.DashLine))
            plot.addItem(cursor)
            self.cursors.append(cursor)
        axis_note = QtWidgets.QLabel('Time axis: simulated milliseconds. Electrode and synaptic currents: positive inward. Ionic currents: positive outward.')
        axis_note.setWordWrap(True)
        plot_layout.addWidget(axis_note)
        self.tabs.addTab(plots, 'Experiment plots')
        self.console = QtWidgets.QPlainTextEdit()
        self.console.setReadOnly(True)
        self.console.setMaximumBlockCount(6000)
        self.console.setLineWrapMode(QtWidgets.QPlainTextEdit.LineWrapMode.NoWrap)
        self.console.setFont(QtGui.QFont('Menlo', 11))
        self.tabs.addTab(self.console, 'UART console')
        self.build_imu_tab()
        split.setSizes([430, 1050])

    def build_imu_tab(self):
        content = QtWidgets.QWidget()
        layout = QtWidgets.QVBoxLayout(content)
        title = QtWidgets.QLabel('IMU algorithm comparison')
        title.setStyleSheet('font-size: 18px; font-weight: bold;')
        layout.addWidget(title)
        self.imu_status = QtWidgets.QLabel()
        self.imu_status.setWordWrap(True)
        layout.addWidget(self.imu_status)
        self.imu_metadata = QtWidgets.QLabel()
        self.imu_metadata.setWordWrap(True)
        layout.addWidget(self.imu_metadata)
        self.imu_thresholds = QtWidgets.QLabel()
        self.imu_thresholds.setWordWrap(True)
        layout.addWidget(self.imu_thresholds)
        self.imu_hint = QtWidgets.QLabel('For detailed results, set IMU_DEBUG = 1 in imu.h, rebuild and upload. '
                                       'Short MOVING/STILL messages contain no timing or energy measurements.')
        self.imu_hint.setWordWrap(True)
        layout.addWidget(self.imu_hint)
        rows = ['Calculated change · raw counts', 'Decision', 'Processing cycles',
                'Processing time · µs', 'Processing energy · µJ', 'Active-phase estimate · µJ',
                'Nominal sleep estimate · µJ', 'Total cycle estimate · µJ']
        self.imu_table = QtWidgets.QTableWidget(len(rows), 3)
        self.imu_table.setHorizontalHeaderLabels(['Measurement', 'A · Peak change', 'B · Mean change'])
        self.imu_table.verticalHeader().hide()
        self.imu_table.horizontalHeader().setSectionResizeMode(QtWidgets.QHeaderView.ResizeMode.Stretch)
        self.imu_table.setEditTriggers(QtWidgets.QAbstractItemView.EditTrigger.NoEditTriggers)
        self.imu_table.setSelectionMode(QtWidgets.QAbstractItemView.SelectionMode.NoSelection)
        self.imu_table.setMinimumHeight(300)
        for row, name in enumerate(rows):
            self.imu_table.setItem(row, 0, QtWidgets.QTableWidgetItem(name))
        layout.addWidget(self.imu_table)
        charts = QtWidgets.QHBoxLayout()
        self.imu_time_plot = pg.PlotWidget(title='Processing time')
        self.imu_energy_plot = pg.PlotWidget(title='Processing energy')
        for plot, label in ((self.imu_time_plot, 'Time · µs'), (self.imu_energy_plot, 'Energy · µJ')):
            plot.setLabel('left', label)
            plot.setLabel('bottom', 'Algorithm')
            plot.getAxis('left').enableAutoSIPrefix(False)
            plot.getAxis('bottom').setTicks([[(1, 'A · Peak'), (2, 'B · Mean')]])
            plot.setXRange(0.4, 2.6, padding=0)
            plot.showGrid(y=True, alpha=0.15)
            plot.setMinimumHeight(190)
            plot.setMaximumHeight(250)
            charts.addWidget(plot)
        layout.addLayout(charts)
        self.imu_energy_note = QtWidgets.QLabel()
        self.imu_energy_note.setWordWrap(True)
        layout.addWidget(self.imu_energy_note)
        assumptions = QtWidgets.QLabel('Energy is estimated, not measured electrically. Assumptions: '
            '0.5 mW/MHz active and 15 µW sleep; the configured pause is treated as nominal sleep. '
            'Shared preprocessing, UART and interrupt overheads are not separately measured. '
            'The charts isolate processing costs; the table also includes acquisition and nominal sleep.')
        assumptions.setWordWrap(True)
        layout.addWidget(assumptions)
        layout.addStretch()
        scroll = QtWidgets.QScrollArea()
        scroll.setWidgetResizable(True)
        scroll.setFrameShape(QtWidgets.QFrame.Shape.NoFrame)
        scroll.setWidget(content)
        self.tabs.addTab(scroll, 'IMU comparison')
        self.update_imu_tab()

    def update_imu_tab(self):
        window = self.imu_parser.latest
        self.imu_status.setText(self.imu_parser.status)
        self.imu_hint.setVisible(window is None)
        self.imu_metadata.setText('Measurements come from the STM32 UART.' if window is None else
            f'Window #{window.number} · {window.samples}/{window.expected} samples · {window.rate_hz} Hz · '
            f'acquisition {window.acquisition_ms} ms · pause {window.pause_ms} ms · '
            f'clock {window.clock_hz / 1000000:g} MHz · real acquisition time')
        self.imu_energy_note.setText(window.energy_note if window is not None else 'Detailed measurements unavailable.')
        algorithms = (window.a, window.b) if window is not None else (None, None)
        thresholds = ['—' if algorithm is None or algorithm.threshold is None else f'{algorithm.threshold:,}'
                      for algorithm in algorithms]
        self.imu_thresholds.setText(f'Threshold settings · A: {thresholds[0]} · B: {thresholds[1]} · raw-count change')
        self.imu_thresholds.setVisible(any(value != '—' for value in thresholds))
        for column, algorithm in enumerate(algorithms, 1):
            values = ['—'] * 8
            if algorithm is not None:
                for row, attr in ((0, 'feature'), (2, 'cycles')):
                    value = getattr(algorithm, attr)
                    if value is not None:
                        values[row] = f'{value:,}'
                values[1] = algorithm.decision
                if algorithm.time_ns is not None:
                    values[3] = f'{algorithm.time_ns / 1000:.3f}'
                if algorithm.processing_energy_pj is not None:
                    values[4] = f'{algorithm.processing_energy_pj / 1000000:.6f}'.rstrip('0').rstrip('.')
                for row, attr in ((5, 'active_energy_nj'), (6, 'sleep_energy_nj'), (7, 'total_energy_nj')):
                    value = getattr(algorithm, attr)
                    if value is not None:
                        values[row] = f'{value / 1000:,.3f}'
            for row, value in enumerate(values):
                item = QtWidgets.QTableWidgetItem(value)
                item.setTextAlignment(QtCore.Qt.AlignmentFlag.AlignCenter)
                self.imu_table.setItem(row, column, item)
        for plot, attr, scale in ((self.imu_time_plot, 'time_ns', 1000),
                                  (self.imu_energy_plot, 'processing_energy_pj', 1000000)):
            plot.clear()
            heights = []
            for x, algorithm, color in zip((1, 2), algorithms, ('#5fdec1', '#83baff')):
                value = None if algorithm is None else getattr(algorithm, attr)
                if value is not None:
                    height = value / scale
                    heights.append(height)
                    plot.addItem(pg.BarGraphItem(x=[x], height=[height], width=0.55, brush=color, pen=None))
            plot.setYRange(0, max(heights) * 1.2 if heights and max(heights) > 0 else 1, padding=0)

    @staticmethod
    def button(layout, text, callback):
        button = QtWidgets.QPushButton(text)
        button.clicked.connect(callback)
        layout.addWidget(button)
        return button

    @staticmethod
    def make_plot(title, label, units):
        plot = pg.PlotWidget(title=title)
        plot.setLabel('left', label, units=units)
        plot.setLabel('bottom', 'Simulation time', units='ms')
        plot.showGrid(x=True, y=True, alpha=0.15)
        plot.getAxis('left').enableAutoSIPrefix(False)
        plot.getAxis('bottom').enableAutoSIPrefix(False)
        return plot

    def refresh_ports(self):
        previous = self.ports.currentData()
        self.ports.clear()
        available = sorted(list_ports.comports(), key=lambda p: ('usbmodem' not in p.device, p.device))
        for port in available:
            self.ports.addItem(f'{port.device} · {port.description}', port.device)
        index = self.ports.findData(previous)
        if index >= 0:
            self.ports.setCurrentIndex(index)

    def toggle_connection(self):
        if self.worker is not None:
            self.disconnect()
            return
        port = self.ports.currentData()
        if not port:
            self.status.setText('No serial port found. Plug in the NUCLEO and refresh.')
            return
        self.parser.finish()
        self.imu_parser = IMUParser()
        self.update_imu_tab()
        self.framer = LineBuffer()
        self.worker = SerialReader(port)
        self.worker.received.connect(self.receive)
        self.worker.connected.connect(lambda: self.status.setText('Connected · use the board buttons to choose and run an experiment'))
        self.worker.failed.connect(self.serial_error)
        self.worker.finished.connect(self.serial_finished)
        self.connect_button.setText('Disconnect')
        self.ports.setEnabled(False)
        self.status.setText(f'Opening {port}…')
        self.worker.start()

    def disconnect(self):
        if self.worker is not None:
            self.worker.requestInterruption()
            self.worker.wait(1500)
        self.status.setText('Disconnected · recorded traces remain available')

    def serial_error(self, message):
        self.status.setText(f'UART error: {message}')

    def serial_finished(self):
        worker = self.sender()
        if self.worker is worker:
            self.worker = None
            self.parser.finish()
            self.dirty = True
            self.connect_button.setText('Connect')
            self.ports.setEnabled(True)
        worker.deleteLater()

    def receive(self, data):
        if self.raw_size + len(data) > 32 * 1024 * 1024:
            self.disconnect()
            self.status.setText('UART log reached 32 MiB. Save it and restart the viewer to continue.')
            return
        self.raw_chunks.append(data)
        self.raw_size += len(data)
        try:
            lines = self.framer.feed(data)
        except ValueError as error:
            self.status.setText(str(error))
            return
        if lines:
            self.console.appendPlainText('\n'.join(lines))
        imu_changed = False
        for line in lines:
            self.parser.consume(line)
            imu_changed = self.imu_parser.consume(line) or imu_changed
        if imu_changed:
            self.update_imu_tab()
        self.last_data = time.monotonic()
        self.dirty = True
        self.status.setText(self.parser.status)

    def sync_history(self):
        old = self.selected
        self.history.blockSignals(True)
        self.history.clear()
        for i, run in enumerate(self.parser.runs):
            self.history.addItem(f'{i + 1}. {run.title.split(":")[0]} · {len(run.rows)} samples')
        if self.follow.isChecked() and self.parser.runs:
            index = len(self.parser.runs) - 1
        else:
            index = next((i for i, run in enumerate(self.parser.runs) if run is old), -1)
        self.history.setCurrentRow(index)
        self.history.blockSignals(False)
        if index >= 0:
            self.select_run(index)

    def select_run(self, index):
        if not 0 <= index < len(self.parser.runs):
            return
        run = self.parser.runs[index]
        changed = run is not self.selected
        if changed:
            self.replaying = False
            self.play_button.setText('Replay')
            self.replay_time = run.time_ms[0] if run.rows else 0
            self.plotted_rows = -1
        self.selected = run
        self.play_button.setEnabled(not run.streaming)
        self.slider.setEnabled(not run.streaming)
        self.slowdown.setEnabled(not run.streaming)
        if run.streaming:
            self.replaying = False
            self.play_button.setText('Live · 300×')
            self.slowdown.setCurrentIndex(self.slowdown.findData(300))
            if run.rows:
                self.replay_time = run.time_ms[-1]
        elif self.play_button.text().startswith('Live'):
            self.play_button.setText('Replay')
        self.source.setText(('Voltage clamp' if run.voltage_clamp else 'Current clamp') +
                            (' · synaptic inputs' if 'press_mask' in run.columns else ' · electrode protocol'))
        crossings = 'Voltage held; no firing inference' if run.voltage_clamp else (f'{int(run.values("spike_count")[-1])} spikes counted on STM32' if 'spike_count' in run.columns and run.rows else f'{len(run.spike_times)} plotted upward zero crossings')
        self.summary.setText(f'{run.total_rows} received · {len(run.rows)} retained · {run.time_ms[-1] if run.rows else 0:g} sim ms\n{crossings}')
        self.details.setPlainText('\n'.join(run.messages))
        if changed or run.total_rows != self.plotted_rows:
            if run.rows:
                self.redraw()
            else:
                for plot in (self.voltage_plot, self.current_plot, self.event_plot):
                    plot.clear()
                self.drawing.voltage = None
                self.drawing.led_mask = None
                self.drawing.active = (False, False, False)
                self.drawing.firing = False
                self.drawing.clamped = run.voltage_clamp
                self.drawing.update()

    def redraw(self):
        run = self.selected
        if run is None or not run.rows:
            return
        self.plotted_rows = run.total_rows
        for plot in (self.voltage_plot, self.current_plot, self.event_plot):
            plot.clear()
        times, volts = run.time_ms, run.voltage_mv
        self.voltage_plot.plot(times, volts, pen=pg.mkPen('#80d8c4', width=2))
        spikes = run.spike_times
        if spikes:
            self.voltage_plot.plot(spikes, [0] * len(spikes), pen=None, symbol='t', symbolBrush='#f3c464', symbolSize=10)
        group = self.current_filter.currentText()
        for column in run.columns:
            if not column.endswith('_nA_cm2'):
                continue
            key = column.removesuffix('_nA_cm2')
            if group == 'Electrode / clamp' and key not in ('J_cmd', 'J_clamp', 'J_C'):
                continue
            if group == 'Ionic' and key not in ('J_Na', 'J_K', 'J_L'):
                continue
            if group == 'Synaptic' and key not in ('J_E1', 'J_E2', 'J_I', 'J_syn'):
                continue
            self.current_plot.plot(times, [x / 1000 for x in run.values(column)], name=key,
                                   pen=pg.mkPen(COLORS.get(key, '#ffffff'), width=1.5))
        for bit, y, key in ((1, 1, 'J_E1'), (2, 2, 'J_E2'), (4, 3, 'J_I')):
            events = run.events(bit)
            self.event_plot.plot(events, [y] * len(events), pen=None, symbol='o', symbolSize=10,
                                 symbolBrush=COLORS[key], symbolPen=None)
        for plot, cursor in zip((self.voltage_plot, self.current_plot, self.event_plot), self.cursors):
            plot.addItem(cursor)
        left_edge = max(times[0], times[-1] - 50.0) if run.streaming else times[0]
        self.voltage_plot.setXRange(left_edge, max(times[-1], left_edge + 0.1), padding=0.02)
        self.event_plot.setYRange(0.5, 3.5)
        self.show_cursor()

    def show_cursor(self):
        run = self.selected
        if run is None or not run.rows:
            return
        times = run.time_ms
        t = max(times[0], min(self.replay_time, times[-1]))
        index = max(0, bisect.bisect_right(times, t) - 1)
        self.drawing.voltage = run.voltage_mv[index]
        self.drawing.clamped = run.voltage_clamp
        window = max(0.1, 100 / self.slowdown.currentData())
        self.drawing.active = tuple(any(0 <= t - event < window for event in run.events(bit)) for bit in (1, 2, 4))
        self.drawing.led_mask = int(run.values('led_mask')[index]) if 'led_mask' in run.columns else None
        self.drawing.firing = bool(self.drawing.led_mask & (1 << 13)) if self.drawing.led_mask is not None else any(0 <= t - spike < window for spike in run.spike_times)
        self.drawing.update()
        for cursor in self.cursors:
            cursor.setValue(t)
        self.slider.setValue(round(10000 * (t - times[0]) / max(times[-1] - times[0], 0.001)))
        wall = ''
        if 't_wall_ms' in run.columns:
            wall = f' · recorded real time {run.values("t_wall_ms")[index] / 1000:.2f} s'
        led_note = '' if self.drawing.led_mask is not None else ' · LED states unavailable in this older trace'
        self.time_label.setText(f'Simulation time: {t:.2f} ms{wall}{led_note}')
        self.time_label.setWordWrap(True)

    def toggle_replay(self):
        if self.selected is None or not self.selected.rows:
            return
        self.replaying = not self.replaying
        if self.replaying and self.replay_time >= self.selected.time_ms[-1]:
            self.replay_time = self.selected.time_ms[0]
        self.last_tick = time.monotonic()
        self.play_button.setText('Pause' if self.replaying else 'Replay')

    def seek(self, value):
        if self.selected is not None and self.selected.rows:
            times = self.selected.time_ms
            self.replay_time = times[0] + value / 10000 * (times[-1] - times[0])
            self.show_cursor()

    def tick(self):
        now = time.monotonic()
        if self.parser.active is not None and self.parser.active.streaming and now - self.last_data > 1:
            self.status.setText('Live stream paused · waiting for UART data; RIGHT stops the board')
        if self.parser.active is not None and not self.parser.active.live and not self.parser.active.complete and now - self.last_data > 0.6:
            self.parser.active.complete = True
            self.status.setText('Trace received · ready to replay or run another experiment')
            self.dirty = True
        if self.dirty:
            self.sync_history()
            self.dirty = False
        if self.replaying and self.selected is not None and self.selected.rows:
            self.replay_time += (now - self.last_tick) * 1000 / self.slowdown.currentData()
            if self.replay_time >= self.selected.time_ms[-1]:
                self.replay_time = self.selected.time_ms[-1]
                self.replaying = False
                self.play_button.setText('Replay')
            self.show_cursor()
        self.last_tick = now

    def load_text(self, text, source):
        if self.worker is not None:
            self.status.setText('Disconnect UART before opening a saved recording.')
            return
        self.parser = read_log(text)
        self.imu_parser = IMUParser()
        for line in text.splitlines():
            self.imu_parser.consume(line)
        self.update_imu_tab()
        if self.imu_parser.latest is not None and not self.parser.runs:
            self.tabs.setCurrentIndex(2)
        self.framer = LineBuffer()
        self.raw_chunks = [text.encode('utf-8')]
        self.raw_size = len(self.raw_chunks[0])
        self.console.setPlainText(text)
        self.selected = None
        self.sync_history()
        self.status.setText(f'{source} · {len(self.parser.runs)} recordings · {self.parser.warnings} rejected rows')

    def open_log(self):
        path, _ = QtWidgets.QFileDialog.getOpenFileName(self, 'Open UART log or CSV', '', 'Recordings (*.txt *.log *.csv);;All files (*)')
        if path:
            try:
                self.load_text(Path(path).read_text(encoding='utf-8', errors='replace'), Path(path).name)
            except OSError as error:
                self.status.setText(str(error))

    def load_demo(self):
        try:
            self.load_text(Path(__file__).with_name('viewer_demo.txt').read_text(), 'OFFLINE DEMO · computer-generated firmware test, not a board measurement')
        except OSError as error:
            self.status.setText(str(error))

    def save_csv(self):
        if self.selected is None or not self.selected.rows:
            self.status.setText('Select a recorded trace before saving CSV.')
            return
        path, _ = QtWidgets.QFileDialog.getSaveFileName(self, 'Save selected trace', 'neuron-trace.csv', 'CSV (*.csv)')
        if path:
            self.write_file(path, self.selected.to_csv().encode())

    def save_log(self):
        path, _ = QtWidgets.QFileDialog.getSaveFileName(self, 'Save complete UART log', 'neuron-uart.log', 'UART log (*.log)')
        if path:
            self.write_file(path, b''.join(self.raw_chunks))

    def write_file(self, path, data):
        try:
            Path(path).write_bytes(data)
            self.status.setText(f'Saved {Path(path).name}')
        except OSError as error:
            self.status.setText(str(error))

    def closeEvent(self, event):
        self.timer.stop()
        if self.worker is not None:
            self.worker.requestInterruption()
            if not self.worker.wait(1500):
                event.ignore()
                return
        event.accept()


def main():
    arguments = argparse.ArgumentParser(description='Interactive Neuron UART viewer')
    arguments.add_argument('--demo', action='store_true')
    arguments.add_argument('--log', type=Path)
    args = arguments.parse_args()
    app = QtWidgets.QApplication(sys.argv[:1])
    app.setStyle('Fusion')
    palette = QtGui.QPalette()
    for role, color in ((QtGui.QPalette.ColorRole.Window, '#111b2a'), (QtGui.QPalette.ColorRole.WindowText, '#e1e8f5'),
                        (QtGui.QPalette.ColorRole.Base, '#0b1422'), (QtGui.QPalette.ColorRole.Text, '#e1e8f5'),
                        (QtGui.QPalette.ColorRole.Button, '#24334b'), (QtGui.QPalette.ColorRole.ButtonText, '#e1e8f5'),
                        (QtGui.QPalette.ColorRole.Highlight, '#326681')):
        palette.setColor(role, QtGui.QColor(color))
    app.setPalette(palette)
    pg.setConfigOptions(background='#0b1422', foreground='#c3cede', antialias=True)
    window = Viewer()
    if args.demo:
        window.load_demo()
    elif args.log:
        window.load_text(args.log.read_text(encoding='utf-8', errors='replace'), args.log.name)
    window.show()
    sys.exit(app.exec())


if __name__ == '__main__':
    main()
