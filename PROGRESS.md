# Progreso

## Dónde estamos
Fase 1 en curso (rama `fase-1`): plugin mínimo real que carga y suena en FL Studio.

## Fase 0 (terminada, 16/12/2026)
- Herramientas, fuentes y licencias revisadas; 81 muestras de Salamander y 18 de VCSL medidas. Plan en `docs/PLAN.md`.
- Respuestas de Enrique: nombre Ekaterina; JUCE 8.0.18-security; curva de afinación (ver `CLAUDE.md`); instalar CMake, Ninja y pluginval (LLVM no por ahora); descargar Accurate-Salamander, selección de VCSL y VocalSet v1.1; Enrique baja Newari Bansuri y Pleyel Felt a `samples/inbox/` antes de la Fase 2.

## Fase 1: tareas
- [x] CMake 4.5.1 y Ninja instalados; pluginval 1.0.4 en `tools/bin/`; JUCE 8.0.18-security en `external/JUCE`.
- [ ] Descargas aprobadas.
- [ ] Re-medir afinación y fase en Accurate-Salamander (no asumir que ya está corregido).
- [ ] Preparación de muestras con la curva de afinación.
- [ ] Motor: capa sampler, voces, envolvente, pedal.
- [ ] Plugin VST3/AU/Standalone universal, firmado, instalado.
- [ ] `render/` y pruebas automáticas del motor.
- [ ] auval y pluginval (strictness 10).
- [ ] Pasos para escanear en FL Studio. STOP.

## Pendiente para Fase 2
- Comparar estéreo A/B del piano (ver `CLAUDE.md`).
- A/B Salamander procesado contra Pleyel Felt.
