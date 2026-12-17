"""Escribe archivos MIDI simples (formato 0) para renders de prueba y kits de escucha."""

import struct
from dataclasses import dataclass
from pathlib import Path

TICKS_POR_NEGRA = 480
MICROSEGUNDOS_POR_NEGRA = 500_000


@dataclass(frozen=True)
class Nota:
    inicio: float
    duracion: float
    nota: int
    velocidad: int


def _variable(valor: int) -> bytes:
    if valor < 0:
        raise ValueError("delta negativo")
    partes = [valor & 0x7F]
    valor >>= 7
    while valor:
        partes.append((valor & 0x7F) | 0x80)
        valor >>= 7
    return bytes(reversed(partes))


def _ticks(segundos: float) -> int:
    return round(segundos * TICKS_POR_NEGRA * 1_000_000 / MICROSEGUNDOS_POR_NEGRA)


def escribir_midi(ruta: Path, notas: list[Nota], controles: list[tuple[float, int, int]] | None = None) -> None:
    """Notas y controles (segundo, número de CC, valor) a un MIDI de una pista a 120 BPM."""
    eventos: list[tuple[int, int, bytes]] = []
    for n in notas:
        if not (0 <= n.nota <= 127 and 1 <= n.velocidad <= 127 and n.duracion > 0 and n.inicio >= 0):
            raise ValueError(f"nota inválida: {n}")
        eventos.append((_ticks(n.inicio), 1, bytes([0x90, n.nota, n.velocidad])))
        eventos.append((_ticks(n.inicio + n.duracion), 0, bytes([0x80, n.nota, 0])))
    for segundo, cc, valor in controles or []:
        eventos.append((_ticks(segundo), 0, bytes([0xB0, cc, valor])))
    eventos.sort(key=lambda e: (e[0], e[1]))

    pista = bytearray(b"\x00\xff\x51\x03" + MICROSEGUNDOS_POR_NEGRA.to_bytes(3, "big"))
    anterior = 0
    for tick, _, datos in eventos:
        pista += _variable(tick - anterior) + datos
        anterior = tick
    pista += b"\x00\xff\x2f\x00"

    cabecera = b"MThd" + struct.pack(">IHHH", 6, 0, 1, TICKS_POR_NEGRA)
    ruta.parent.mkdir(parents=True, exist_ok=True)
    ruta.write_bytes(cabecera + b"MTrk" + struct.pack(">I", len(pista)) + bytes(pista))
