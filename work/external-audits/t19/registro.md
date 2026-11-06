# OuijaZX — aplicación de hallazgos T-19

Base: `072305f`, rama `codex/ui-editor`, árbol inicialmente limpio. Recepción cerrada por petición de aplicar el lote adjunto. Implementación y verificación terminadas; HW PENDING.

Restricciones: cartucho Spectranext, conservar lobby/presencia, ocho contactos, SDK fijado sin modificar, sin escritorio/FuseX ni red real. HW PENDING. Builds host/CPU lab y native, memoria y hashes medidos; sin versiones inventadas. Original íntegro copiado del adjunto, SHA256 `96c01e71a1162babf9b414c3e5d59d9fbf00277e35c3f37917cfabf4314baf64`.

| ID | Original | Extracción | Último tramo guardado |
|---|---|---|---|
| A1 | [originales/A1.txt](originales/A1.txt) | completa | Solo observaciones: A-3/P-2; fin |

El usuario autorizó aplicar el lote; eligió explícitamente menú «Olvidar contacto» para A-1. A-3 y P-2 quedan fuera de implementación por instrucción del original. Los costes individuales del original eran estimaciones; el ahorro neto medido se registra abajo.

| ID | Localizador original | Afirmación y propuesta | Disposición final / evidencia ejecutada |
|---|---|---|---|
| A1-H1 / X-1 | Corrección X-1 | Destino `..` permite borrado raíz; limitar lab/native, validar ruta y preparar/verificar antes de reemplazar. | PROBADO ADAPTADO. Whitelist/ruta resuelta/staging/rename solicitados, más rollback recuperable y hash de ambos manifiestos; 10pruebas stdlib PASS. `..` ya no llega al borrado. Sustitución real de lab/native PASS. |
| A1-H2 / X-2 | Corrección X-2 | Carga corta/fallida de favoritos permite sobrescribir datos válidos. | PROBADO LITERAL. 141B en bucle; read corto/error/EOF/oversize, open fallido, checksum/magic/entradas inválidas cubiertos en las4configuraciones de red. Apertura fallida permite sobrescribir por decisión expresa: ENOENT/EIO indistinguibles. |
| A1-H3 / X-3 | Corrección X-3 | Sesión creada antes de conocer token real. | PROBADO LITERAL. Primer M con stage2/token real; semillas y ticks idénticos, UUID distintos, sesiones distintas y2entregas; reintentos estables. 4configuraciones PASS. |
| A1-H4 / A-1 | Corrección A-1 | Ocho ranuras nunca se liberan; automático o menú. | PROBADO ADAPTADO. Opción B elegida: OLVID. Host+CPU prueban guardia ACK, borrar/reutilizar y lobby vacío; red prueba MATCH obsoleto, UDP de otros contactos y COMPLETE ajeno. Favorito guardado se conserva; sin tombstone, un anuncio nuevo puede reincorporar. Maqueta fija sólo avisa. |
| A1-H5 / A-2 | Corrección A-2 | BORRA conserva offset de recepción parcial. | PROBADO LITERAL. BORRA pone seq=0; host y CPU reintentan120caracteres tras fallo parcial y recuperan las3filas completas. |
| A1-H6 / P-1 | Rendimiento P-1 | Append relee la fila recién escrita. | PROBADO LITERAL. app pasa fila existente, ABI fastcall probado en ambos TAP. Contadores CPU:0lecturas al añadir envío/recepción,1al actualizar ACK. |
| A1-H7 / C-1 | Craft C-1 | Mensajes de error HTTP almacenados pero no consumidos. | PROBADO LITERAL. fail sin texto, error[32] eliminado; se conserva string(0,0), tipo ERROR y status409. Parser host cubre errores largos/Unicode, sintaxis inválida y HTTP sin JSON. |
| A1-H8 / C-2 | Craft C-2 | Conversores hex/decimal duplicados. | PROBADO ADAPTADO. codec.c/h comparte hex_value(255 inválido) y decimal_digits iterativo; pruebas0/65535/hex inválido, enlaces host y Z80 PASS. Módulo separado permite aislar los stubs de parser/red. |
| A1-H9 / C-3 | Craft C-3 | requires_code/initiator sin consumidor. | PROBADO LITERAL. requires_code ignorado, initiator con skip y bit de presencia obligatorio; JSON malformado, profundidad y PAIR sin initiator rechazados en host. |
| A1-H10 / C-4 | Craft C-4 | Mezcla de entropía repetida con multiplicaciones. | PROBADO ADAPTADO. XOR y xorshift por cada uno de16bytes, compartido; conserva orden/influencia. Sesiones con UUID distintos probadas. Ahorro medido sólo para conjunto T-19:−958B/variante; no se atribuye una cifra aislada a C-4. |
| A1-H11 / C-5 | Craft C-5 | Reloj duplicado app/UI. | PROBADO LITERAL. app conserva hora/minuto/segundo/validez; UI sólo lee. Host prueba medianoche y valores inválidos; CPU prueba cambios de minuto y0escrituras por segundo. |
| A1-H12 / C-6 | Craft C-6 | Validación repetida en app_receive y decode_token. | PROBADO LITERAL. Único llamador productivo app_receive: udp_poll con enlace/ID/tamaño/ASCII validados; UUID sólo desde PAIR validado. Regresiones de entrada host conservadas; llamadas inválidas directas retiradas. |
| A1-H13 / C-7 | Craft C-7 | history_close, self_id/lab_mode, literales, modulo, wrapper y alias. | PROBADO ADAPTADO. history_close sólo host; self_id/lab_mode eliminados; ancla ABI self_name; connection compartido, true/false ya únicos tras C-3; módulo MAX_CONTACTS, callback directo app_connect, alias ASM retirados. Host/CPU/maqueta PASS; alias/wrapper fusionado no reciben ahorro ficticio. |
| A1-H14 / A-3 | Observación A-3 | Un envío global pendiente limita paralelismo. | EXCLUIDO por instrucción. Un único envío global permanece; no se probó alternativa de paralelismo. |
| A1-H15 / P-2 | Observación P-2 | Lecturas al seleccionar y relleno inicial de ranuras altas. | EXCLUIDO por instrucción. Selección/primera asignación se conservan; no se ejecutó medida física ni alternativa. |

Cobertura del original: corrección H1–H5; rendimiento H6; craft H7–H13; observaciones H14–H15. No faltan tramos ni hallazgos sin disposición. Resultado:13aplicados (8literales,5adaptados),2excluidos;0pendientes de decisión/implementación. Alternativas automáticas de A-1 y observaciones A-3/P-2 no probadas.


## Evidencia y límites

- Host ejecutado por integración: `tools/test_client.py`, `tools/test_net.py` (lab/native × nombre por defecto/expreso, HTTP/JSON e historial), todos PASS con GCC y warnings-as-errors. `tools/test_archive.py`:10pruebas PASS, ejecución delegada en fixtures temporales; se reutiliza esa evidencia válida. Los fallos inyectados incluyen staging corrupto, copia, rename y rollback; si falla también rollback, conserva el conjunto antiguo en la ruta de recuperación indicada.
- CPU ejecutado por integración:34checks por variante, arranque CRT y controles reales, ABI SP/IX/IY/IFF, cuatro temas,0escrituras VRAM en300ticks, pila ejercitada144/512B. XFS interceptado y transporte/frame_wait sustituidos en RAM; no es firmware. Maqueta regenerada y `tools/test_mockup.py` PASS, TAP15.044B, pila121/512B, aviso OLVID comprobado.
- Lab: TAP36.209B, residente36.129B, BSS6.160B, final$EAE1, margen2.591B. Native: TAP35.889B, residente35.809B, BSS6.158B, final$E9A1, margen2.911B. En ambos:−958B residente y−63B BSS frente a T-18; ORG$5DC0, SP$FF58, reserva512B, cero overlays. No se midieron ciclos ni tiempos de I/O físicos; P-1 demuestra eliminación de lectura/seek por fila, no una latencia física.
- [verification.json](verification.json) conserva hashes de fuentes y artefactos, medidas y cobertura. Los6ficheros de cada variante se archivaron con la herramienta corregida; todos sus hashes, fuentes actuales, SDK fijado y script CPU contrastados. Salida raíz idéntica a native. Baseline local `build/before-t19/{lab,native}`.
- Revisión independiente sólo lectura del modelo/UI/red:sin hallazgos accionables. Se descartó un supuesto fallo de OLVID durante STUN: phase0 vuelve a ejecutar STUN antes de MATCH. No se usa esa inspección como sustituto de las pruebas anteriores.
- Versionado: tags locales/remotos vacíos y API releases `[]` comprobados; no existe baseline estable publicada. Unreleased conserva el neto acumulado de todo el proyecto. La validación terminó antes de publicar. Después el usuario autorizó commit, integración en main y push a origin; sin release.
- HW PENDING. Sin FuseX, escritorio, NAT público ni persistencia física probados. La excepción de apertura de favoritos permite escribir incluso si el firmware ocultó un EIO: riesgo aceptado expresamente para poder crear el primer archivo. SDK y fuentes de origen intactos.
