# Progreso

## Dónde estamos
Fase 0 terminada, en STOP esperando respuestas de Enrique (16/12/2026).

## Hecho en Fase 0
- Revisión de herramientas, fuentes y licencias.
- Análisis de 81 muestras de Salamander y 18 de VCSL con `tools/analizar_muestras.py`.
- Arquitectura y plan en `docs/PLAN.md`. Brief en `docs/BRIEF.md`.

## Esperando respuesta
1. Nombre definitivo del plugin (fija los IDs que guarda FL).
2. Versión de JUCE: 8.0.18-security (propuesta) o 9.0.7.
3. Permiso para instalar: CMake y Ninja (Homebrew), pluginval v1.0.4 en `tools/bin` del proyecto, y opcional LLVM (clang-tidy) para lint de C++.
4. Permiso para descargar: Accurate-Salamander FLAC (0.8 GB), selección de VCSL (hasta 1.2 GB), VocalSet v1.1 (2.1 GB).
5. Descargas con cuenta (las hace Enrique y las deja en `samples/inbox/`): Newari Bansuri y, opcional, Pleyel Felt.
6. Afinación del piano: temperamento igual hasta C5 con estiramiento suave arriba (propuesta) o igual estricto.

## Siguiente
Fase 1, solo después de la respuesta: plugin mínimo que carga y suena en FL Studio.
