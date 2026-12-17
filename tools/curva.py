"""Curva única de afinación del instrumento; espejo de engine/Afinacion.h."""

NOTA_INICIO = 72
NOTA_FIN = 96
CENTS_MAXIMOS = 8.0


def curva_cents(nota: float) -> float:
    if nota <= NOTA_INICIO:
        return 0.0
    return CENTS_MAXIMOS * min((nota - NOTA_INICIO) / (NOTA_FIN - NOTA_INICIO), 1.0)
