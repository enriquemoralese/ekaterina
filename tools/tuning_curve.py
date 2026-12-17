"""The instrument's single tuning curve; mirrors engine/Tuning.h."""

STRETCH_START_NOTE = 72
STRETCH_END_NOTE = 96
MAX_STRETCH_CENTS = 8.0


def curve_cents(note: float) -> float:
    if note <= STRETCH_START_NOTE:
        return 0.0
    return MAX_STRETCH_CENTS * min((note - STRETCH_START_NOTE) / (STRETCH_END_NOTE - STRETCH_START_NOTE), 1.0)


def frequency_hz(note: float) -> float:
    return 440.0 * 2 ** ((note - 69 + curve_cents(note) / 100) / 12)
