# Progreso

## Dónde estamos
Fase 1 terminada en la rama `fase-1`, en STOP: Enrique prueba que el plugin abre y suena en FL Studio.

## Fase 0 (terminada, 16/12/2026)
- Herramientas, fuentes y licencias revisadas; plan en `docs/PLAN.md`.
- Respuestas de Enrique: nombre Ekaterina; JUCE 8.0.18-security; curva de afinación; CMake, Ninja y pluginval (LLVM no por ahora); descargas aprobadas; él baja Newari Bansuri y Pleyel Felt a `samples/inbox/`.

## Fase 1 (hecha, esperando prueba en FL)
- Motor sampler, cargador, plugin VST3/AU/Standalone universal firmado, render y herramienta de capturas.
- Piano: Accurate-Salamander, 5 capas (1, 4, 8, 12, 16), 150 zonas, 475 MB en RAM, estéreo tal como se grabó.
- Validación: auval PASA, pluginval strictness 10 PASA en VST3 y AU.
- Gates: ver `build/gates/gates.json` y el reporte del cierre de fase.

## Problemas conocidos (se resuelven en Fase 2)
- Contrafase de origen en varias notas (C5 pierde 8.4 dB en mono, A3 5.5, F#7 6.4). Comparar A/B las dos opciones estéreo acordadas.
- RAM: solo caben 5 capas en 500 MB con estéreo en float. La opción estéreo A (mono por nota) libera la mitad.
- Es un piano de cola brillante; el carácter suave y de fieltro es trabajo de Fase 2.

## Pendiente de Enrique
- Probar en FL Studio (pasos en el mensaje de cierre de Fase 1).
- Bajar VocalSet v1.1 desde el navegador (Zenodo bloquea la descarga automática) a `samples/inbox/`.
- Newari Bansuri y Pleyel Felt a `samples/inbox/` antes de la Fase 2.
