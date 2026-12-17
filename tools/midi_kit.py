"""Writes simple format-0 MIDI files for test renders and listening kits."""

import struct
from dataclasses import dataclass
from pathlib import Path

TICKS_PER_QUARTER = 480
DEFAULT_TEMPO_US = 500_000


@dataclass(frozen=True)
class Note:
    start: float
    duration: float
    note: int
    velocity: int


def _variable(value: int) -> bytes:
    if value < 0:
        raise ValueError("negative delta")
    parts = [value & 0x7F]
    value >>= 7
    while value:
        parts.append((value & 0x7F) | 0x80)
        value >>= 7
    return bytes(reversed(parts))


def _ticks(seconds: float) -> int:
    return round(seconds * TICKS_PER_QUARTER * 1_000_000 / DEFAULT_TEMPO_US)


def write_midi(path: Path, notes: list[Note], controls: list[tuple[float, int, int]] | None = None) -> None:
    """Notes and controllers (second, CC number, value) to a one-track MIDI file; times are in seconds."""
    events: list[tuple[int, int, bytes]] = []
    for n in notes:
        if not (0 <= n.note <= 127 and 1 <= n.velocity <= 127 and n.duration > 0 and n.start >= 0):
            raise ValueError(f"invalid note: {n}")
        events.append((_ticks(n.start), 1, bytes([0x90, n.note, n.velocity])))
        events.append((_ticks(n.start + n.duration), 0, bytes([0x80, n.note, 0])))
    for second, cc, value in controls or []:
        events.append((_ticks(second), 0, bytes([0xB0, cc, value])))
    events.sort(key=lambda e: (e[0], e[1]))

    track = bytearray(b"\x00\xff\x51\x03" + DEFAULT_TEMPO_US.to_bytes(3, "big"))
    previous = 0
    for tick, _, data in events:
        track += _variable(tick - previous) + data
        previous = tick
    track += b"\x00\xff\x2f\x00"

    header = b"MThd" + struct.pack(">IHHH", 6, 0, 1, TICKS_PER_QUARTER)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(header + b"MTrk" + struct.pack(">I", len(track)) + bytes(track))
