# Ekaterina

Instrumento VST3 + AU + Standalone para FL Studio en Mac. Piano suave con halo, pads, campanas trap, ney, voces. 40 presets excelentes.
Brief completo: `docs/BRIEF.md`. Plan y arquitectura: `docs/PLAN.md`.

## Al empezar cada sesión
1. Leer `CLAUDE.md`, `PROGRESS.md` y `TASTE.md`.
2. Antes de diseñar cualquier sonido, releer `TASTE.md`.

## Reglas de trabajo con Enrique
1. Trabajar por fases (sección 8 del brief). En cada STOP, esperar respuesta. Nunca empezar la siguiente fase por cuenta propia.
2. Claude no oye. Nunca decir que algo "suena bien". Reportar qué se midió, qué se cambió y qué escuchar.
3. Las mediciones prueban que algo está roto, no que está bien. Solo los oídos de Enrique aprueban un sonido.
4. Comentario vago ("muy synth", "barato", "delgado"): traducirlo en 2 o 3 causas técnicas, renderizar una corrección por causa como A/B/C.
5. Si un sonido falla tres rondas, reconstruirlo con otra fuente o método, y decirlo.
6. Mantener al día `CLAUDE.md`, `PROGRESS.md` y `TASTE.md`.
7. git: commit por paso que funciona; tag por fase aprobada (`fase-N`). Muestras grandes fuera de git (`samples/` está en `.gitignore`).
8. Preguntar antes de instalar software del sistema, usar `sudo` o descargar más de 200 MB. Agrupar las preguntas.
9. Nada de placeholders, controles falsos ni "próximamente".
10. Reportar fallas con honestidad, antes de que Enrique las encuentre.

## Comandos
- Compilar: `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build`
- Pruebas: `./build/tests/motor/ekaterina_pruebas_motor` y `.venv/bin/python -m pytest -q tests`
- Preparar piano: `.venv/bin/python -I tools/preparar_piano.py --origen samples/raw/accurate/48khz24bit --sfz samples/raw/accurate/sfz_minimum/Accurate-SalamanderGrandPiano_flat.Recommended.sfz --destino samples/built/piano --capas 1,4,8,12,16`
- Gates: `.venv/bin/python -I tools/gates.py --render build/render/ekaterina_render_artefacts/Release/ekaterina_render --preset presets/piano_fase1.json --muestras samples/built --salida build/gates`
- Instalar y validar: `scripts/instalar.sh && scripts/validar.sh`
- Capturas de la interfaz: `./build/tools/captura/ekaterina_captura_artefacts/Release/ekaterina_captura build/capturas`

## Arquitectura
- `engine/`: todo el DSP en C++20, sin UI ni JUCE GUI. Probado de forma aislada.
- `plugin/`: wrapper JUCE e interfaz.
- `render/`: CLI que carga preset + MIDI y escribe WAV con el mismo código de `engine/`.
- `tools/`: scripts Python de análisis offline y preparación de muestras (halos, recortes, afinación). Entorno en `.venv` (uv, Python 3.12).
- `samples/`: fuentes crudas (`raw/`), entrada manual (`inbox/`) y multimuestras procesadas (`built/`). Fuera de git.
- `listening/round-XX/`: kits de escucha. `references/`: audio de referencia, solo para medir.
- Detalle en `docs/PLAN.md`.

## Decisiones técnicas vigentes
- Nombre definitivo: **Ekaterina** (16/12/2026). Fija los IDs del plugin; no se cambia.
- C++20, CMake, JUCE **8.0.18-security** fijado por tag en `external/JUCE` (clon superficial, fuera de git) y comprobado por CMake.
- Curva de afinación única para todo el instrumento: temperamento igual exacto hasta C5 (MIDI 72); de C5 a C7 (MIDI 96) sube lineal hasta +8 cents; arriba de C7 se queda en +8. **Todas las capas de un preset siguen la misma curva** (halo y cristal incluidos). El gate de 3 cents se mide contra esta curva.
- Estéreo del piano: nunca sumar L+R para hacer mono (las notas en contrafase pierden cuerpo). En Fase 2 se comparan A (mejor canal por nota + ancho nuestro) y B (canales alineados en fase por nota, grave en mono, estéreo natural arriba). Meta: íntimo y real, sin ancho artificial.
- LLVM/clang-tidy: no instalado. Si hace falta para revisar el hilo de audio, se pide en Fase 3.
- Binario universal `arm64;x86_64`, firma ad hoc.
- IDs fijos del plugin (no se cambian nunca): fabricante `Ektr`, plugin `Ek01`, bundle `com.ekaterina.instrumento`, AU tipo `aumu`.
- Notación de notas en documentos y código: C4 = MIDI 60. FL Studio llama C5 a esa misma nota.
- Afinación medida con ajuste de los primeros 6 parciales al modelo inarmónico (`afinacion_parciales`), igual en preparación y gates.
- Curva de velocidad lineal en dB: rango = 60 dB × Dinámica; cruce completo de potencia constante entre centros de capas.
- Muestras verificadas por tamaño y SHA-256 del mapa; se leen enteras a memoria y se decodifican en paralelo.
- Textos con acentos en C++ que pasan por `juce::String`: siempre con `ekaterina::texto ("...")` (UTF-8).
- El audio thread no asigna memoria, no bloquea y no toca archivos. Muestras cargadas en RAM al cambiar preset, en un hilo aparte.
- Estado del plugin: versión de esquema + parámetros + nombre del preset; compatible hacia adelante.

## Reglas y quién las hace cumplir
| Regla | Quién la hace cumplir |
|---|---|
| Lint en cero (Python) | `calidad.toml` + hook de commit |
| Sin comentarios en código (Python; en C++ por convención) | hook de commit (Python) / revisión (C++) |
| Prueba con cada cambio de código | hook de commit |
| Revisión por subagente en cambios grandes | hook de commit |
| Gates de audio (sección 10 del brief) | `tools/` y pruebas automatizadas, desde Fase 1 |
