# Fuentes de audio y licencias

Uso personal. Cada muestra que entre al instrumento se registra aquí con su origen y licencia.
Estado: **E** = evaluada en Fase 0 (muestras sueltas medidas), **P** = pendiente de descarga, **U** = en uso en el instrumento.

| Fuente | Uso previsto | Licencia | Estado | Notas |
|---|---|---|---|---|
| Salamander Grand Piano V3, Alexander Holm, mapeo SFZ de kinwie. https://github.com/sfzinstruments/SalamanderGrandPiano | Piano base | CC BY 3.0 (archivo LICENSE del repo, verificado) | E | 48 kHz / 24 bits, 16 capas, en terceras menores. 81 archivos bajados para análisis en `samples/raw/salamander/`. |
| Accurate-Salamander V6.3 (soundbank #0), C. Yamauchi y H. Narikawa. https://archive.org/details/httpswww.ir.isas.jaxa.jpcyamauchaccuratesalamander | Piano base | CC BY 3.0, misma del original; exige declarar modificaciones | U | Bajado el 16/12/2026 (0.79 GB FLAC). En uso: capas 1, 4, 8, 12 y 16 de las 30 notas raíz. Medido: los WAV no traen la afinación corregida (vive en el SFZ) y la contrafase sigue (C5 pierde 8.4 dB en mono). |
| VCSL, Versilian Studios. https://github.com/sgossner/VCSL | Pianos alternos, campanas de mano, cristal, vibráfono | CC0 1.0 (verificado en el repo) | E | Selección bajada el 16/12/2026 a `samples/raw/vcsl_sel/` (337 archivos, 817 MB): vertical Knight, campanas de mano, tubular bells 2, vibráfono, copas, glockenspiel, glockenspiel tubular y Steinway B capa 2. Sin flautas útiles ni voces. |
| VocalSet. https://zenodo.org/records/1442513 | Voces femeninas | CC BY 4.0 (API de Zenodo) | P | v1.1: 2.1 GB; v1.2: 6.0 GB. Sin cuenta, pero Zenodo responde 403 a descargas automáticas: Enrique la baja desde el navegador. |
| Newari Bansuri, Pianobook. https://www.pianobook.co.uk/packs/newari-bansuri/ | Base del ney | Sin EULA citable; FAQ: "none of the products are commercial" | P | Requiere cuenta. Formato de descarga no verificado. |
| Pleyel Felt, Björn Groos, Pianobook. https://www.pianobook.co.uk/packs/pleyel-felt/ | Comparación de piano de fieltro real | Igual que Pianobook arriba | P, opcional | Requiere cuenta. 2 capas, 2 micrófonos. |
| Strezov duduk freebie. https://bedroomproducersblog.com/2017/12/17/strezov-sampling-duduk-free/ | Color de viento | No especificada | P, opcional | 119 MB, cuenta en Strezov. Disponibilidad actual no verificada. |

## Atribuciones exigidas (CC BY)
- Salamander Grand Piano V3 por Alexander Holm, CC BY 3.0, remasterizado como Accurate-Salamander Grand Piano V6.3 por C. Yamauchi y H. Narikawa, CC BY 3.0. Modificaciones nuestras: recorte de silencio y cola, fundidos, corrección de afinación por muestra hacia la curva del instrumento, selección de capas.
- VocalSet, CC BY 4.0 (si se usa). Autores exactos: copiarlos del registro de Zenodo al descargar.
