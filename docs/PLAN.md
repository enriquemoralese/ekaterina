# Plan y arquitectura (Fase 0, 16/12/2026)

## 1. Herramientas en la Mac (medido)
| Cosa | Estado |
|---|---|
| Chip y RAM | M3 Pro, 18 GB según el sistema (el brief dice 16; no cambia nada) |
| macOS | 27.2.1 |
| Disco libre | 335 GB |
| Compilador | Apple clang 17 (Command Line Tools). Sin Xcode completo |
| CMake, Ninja | No instalados |
| pluginval | No instalado. Última versión: v1.0.4 (zip de 9 MB) |
| auval | Presente (`/usr/bin/auval`) |
| clang-tidy / clang-format | No instalados |
| Python | 3.15 del sistema; entorno del proyecto en `.venv` con Python 3.12, numpy, scipy, soundfile |
| JUCE | Última: 9.0.7 (7/12/2026). Rama 8: 8.0.18-security (misma fecha) |

Xcode completo no hace falta para compilar VST3, AU y Standalone universales ni para firmar: basta Command Line Tools. Lo confirmo en la Fase 1 con el primer build. Xcode sí trae Instruments, útil para medir CPU y asignaciones en la Fase 6; se puede decidir entonces.

## 2. Lo que medí en el audio
Herramienta: `tools/analizar_muestras.py` (ruido, afinación por parciales, brillo de ataque y sostén, decaimiento, imagen estéreo).

### Salamander (versión natural, la del repo de SFZ Instruments)
- **Formato:** 48 kHz / 24 bits, estéreo, par AB de AKG C414. 16 capas de velocidad, una nota cada tercera menor.
- **Ruido:** piso de -72 a -95 dBFS al final de las notas. Limpio. Arranque sin ruido previo; de 0 a 10 ms antes del golpe.
- **Capas de velocidad (C4, v1 a v16):** pico de -19 a -1 dBFS; brillo del ataque (centroide) de 434 Hz a 1,136 Hz, subiendo en orden. La velocidad cambia el tono, además del volumen. Las capas v1 a v6 casi no tienen energía entre 2 y 5 kHz en el ataque: son redondas de origen. Es el mejor punto de partida que encontré para un piano suave.
- **Afinación (respecto a temperamento igual):** centro casi perfecto (C4 -1, A3 +1, D#5 +3 cents). Graves bajos (A0 cerca de -25, C2 -11). Agudos altos (C6 +8, A6 +15, C7 +24, C8 cerca de +60, este último poco fiable de medir). Es el "estiramiento" normal de un piano de cola, exagerado arriba.
- **Problema estéreo serio:** varias notas tienen los canales en contrafase parcial. A3 pierde 6 dB al sumar a mono, A6 pierde 5.4 dB, D#5 pierde 3.5 dB y además está 13 dB cargado a un lado. En mono (celular, club) esas notas quedarían más bajas que sus vecinas y la imagen suena "fasey".
- **Ruidos mecánicos:** vienen en archivos separados (release, armónicos, pedal). Se excluyen sin esfuerzo.
- **Loops:** los pianos no llevan loop; decaen solos de 12 a 25 s en graves y de 3 a 6 s en agudos. Los loops que necesitemos (halo, pads, voz, flauta) los hacemos nosotros con cruce suave y una prueba automática de clics.

### VCSL (CC0)
- **Steinway B, micrófono cercano:** 44.1 kHz, 3 capas (sin la más suave), normalizado, una nota cada tono. Afinación excelente en el centro (menos de 1 cent). Mucho más brillante que Salamander (sostén de C4 en 1.2 a 1.7 kHz contra 0.5 a 0.9). Útil para "parte alta vidriosa"; débil como piano suave.
- **Vertical Knight (grabado por Ivy Audio):** 2 capas, una nota cada tono. C#6 sube 12 cents. Carácter de vertical casero: candidato para el preset lo-fi y el estilo C418.
- **Vertical Yamaha:** 3 capas con round robin, pero solo notas C y G (habría que estirar hasta 3.5 semitonos) y C4 con fuerte contrafase. Prioridad baja.
- **Campanas de mano (Hand Chimes):** piso de ruido de -110 dBFS, ataque brillante y sostén puro (centroide 577 Hz), 4.8 s de cola. Excelente materia para campanas y capa de cristal.
- **Copas frotadas y vibráfono con arco:** pocas notas; sirven como grano para halos y pads, no como instrumento tocable.
- **Sin flautas útiles** (solo flautas dulces y ocarinas, que son justo lo "tierno" que no quieres) y **sin voces**.

### Lo que no pude medir todavía
- Accurate-Salamander, VocalSet, bansuri, duduk: requieren descargas de más de 200 MB o cuenta. Quedan en la lista de la sección 6.
- Probar si Zenodo permite bajar solo una parte del zip de VocalSet: el intento quedó bloqueado por los permisos de esta sesión.

## 3. Veredicto sobre las fuentes
- **Piano de fieltro:** no encontré una fuente gratuita, con licencia clara y archivos crudos, que sea un piano de fieltro de primer nivel. Lo honesto: Salamander en sus capas suaves es la mejor base medida, pero es un Yamaha C5 de cola, no un vertical con fieltro. El carácter de fieltro (golpe apagado, agudos cortos, "thump") se puede acercar con procesamiento, sin garantía de igualar una grabación real.
  - Plan: en la Fase 2 comparo A/B el Salamander procesado contra un fieltro real de Pianobook (Pleyel Felt, necesita tu cuenta). Si ninguno te convence, la salida es grabar un vertical con tira de fieltro o comprar una librería de fieltro con WAV abiertos; investigo opciones y precios verificados en ese momento.
- **Ney:** no existe gratis con multimuestreo y licencia clara (búsqueda negativa). Plan A: bansuri de Pianobook + respiración, scoop y sobresoplido modelados. Plan B si no convence: Rast Sound "Sufi Ney 3", listado en BestService a 49 USD/EUR con WAV incluidos (precio y contenido según la ficha de la tienda, sin verificar compra).
- **Voz femenina:** VocalSet es la única con licencia limpia y WAV crudos.
- **Duduk:** opcional. Licencia no especificada. Lo dejo fuera salvo que el ney lo necesite.

## 4. Arquitectura, en lenguaje llano
Tres piezas que comparten el mismo motor:
1. **`engine/` (el motor de sonido).** C++ puro. Recibe notas y devuelve audio. No sabe nada de ventanas ni botones. Contiene: voces y capas (sampler, wavetable, FM/aditivo, granular), filtros, envolventes, LFOs, matriz de modulación, macros, cadena de efectos y el sistema de presets.
2. **`plugin/` (lo que abre FL Studio).** JUCE envuelve el motor como VST3, AU y Standalone, guarda el estado en el proyecto y dibuja la interfaz.
3. **`render/` (la máquina de escucha).** Programa de terminal: preset + MIDI → WAV, con el mismo motor. Lo que apruebas en un WAV es lo que suena en FL.

Además:
- **`tools/` (taller offline en Python):** analiza muestras, corrige afinación por nota, recorta, convierte la fuente en mono limpio, y genera los halos (quitar ataque, estirar, difuminar y congelar el espectro de cada nota). Corre antes, no dentro del plugin, para que el plugin solo reproduzca archivos ya preparados.
- **Formato de muestras propio:** las muestras preparadas se guardan en `samples/built/` como FLAC 48 kHz con un mapa JSON (nota, capa, loop, afinación). El plugin las carga a RAM en un hilo aparte al cambiar de preset.

Decisiones técnicas que tomo yo (explicadas):
- **Audio en tiempo real:** el hilo de audio nunca pide memoria, nunca espera candados y nunca lee disco. Por eso cargamos todo antes y nos comunicamos con colas sin bloqueo. Esto es lo que evita clics y cortes.
- **Interpolación del sampler:** sinc con ventana (8 a 16 puntos) para transponer sin ensuciar los agudos. Con muestras cada tercera menor el estiramiento máximo es ±1.5 semitonos.
- **Osciladores sin aliasing:** wavetables con versiones filtradas por octava (mipmaps); FM con sobremuestreo donde haga falta.
- **Reverb:** red de retardos con realimentación (FDN) de 8 a 16 líneas, retardos modulados lentamente, difusión previa con all-pass y filtros de absorción por banda. La modulación y la densidad evitan el sonido metálico. Shimmer como transposición dentro del bucle, mezclable. Es la pieza con más horas asignadas.
- **Estéreo del piano:** el cuerpo se construye en mono limpio a partir de cada nota (elegimos por nota el micrófono o la suma alineada que no pierda nivel en mono), y el ancho lo creamos nosotros con paneo por nota, capas y reverb. Así el grave aguanta en mono, que es un gate del brief.
- **Afinación del piano:** temperamento igual exacto hasta C5, donde viven el 808 y los acordes, y un estiramiento suave arriba (máximo +6 a +8 cents en C7) para que las octavas altas no suenen planas. El gate de 3 cents se mide contra esa curva. Si prefieres temperamento igual estricto en todo el teclado, lo cambio.
- **Calidad del código:** pruebas automáticas del motor (afinación, clics, picos, DC, rendimiento) que corren en cada build; lint de C++ con clang-tidy si apruebas instalarlo.

## 5. Plan por fases (resumen)
| Fase | Qué sale | Riesgo principal |
|---|---|---|
| 1 | Plugin mínimo real: una capa sampler con piano, interfaz sencilla, VST3/AU/Standalone universal, firmado, validado con auval y pluginval, instrucciones de escaneo en FL | Que FL no lo vea; se mitiga con binario universal y validación |
| 2 | Laboratorio de sonido: 6 sonidos héroe × 2 versiones, kit de escucha con página HTML | El piano de fieltro y el ney |
| 3 | Motor completo, macros, presets, guardado de estado, pruebas; re-render que demuestra que los 6 no cambiaron | Tamaño del motor |
| 4 | Tres direcciones visuales en imagen; luego la elegida construida | Que la UI se vea genérica |
| 5 | 34 presets en lotes de ~9 con kits de escucha | Presets parecidos entre sí |
| 6 | Volumen parejo, macros probadas en todo, CPU, guía, backup | CPU de reverb y granular |

## 6. Lo que necesito de ti (una sola lista)
Ver el mensaje de cierre de la Fase 0 y `PROGRESS.md`.
