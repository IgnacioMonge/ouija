# Auditoría externa de OuijaZX en c6bf225

El usuario autorizó las correcciones del paso 1 en `codex/desarrollo` y el ensayo aislado de S1/O1 y S2 del paso 2. La recepción está cerrada para este alcance. La evaluación del lote autorizado ha terminado. El resto de propuestas se conserva como referencia.

| ID | Original | Extracción | Último tramo guardado |
|---|---|---|---|
| A1 | [Texto recibido](originales/A1.txt) | Completa | Líneas 1–149 |

SHA256 del adjunto y la copia íntegra: `6816f8be7e3b5be6a62bde0b2253292203ec6705dee8bb536ea5cbcf9177f89f`. A1 describe el intervalo `a98e5f2..c6bf225`, un Spectrum 48K con cartucho Spectranext, cuatro páginas SRAM y cero overlays. Los comandos de las líneas 1–28 y las cifras originales son antecedentes del auditor. El dossier §31 documenta la configuración de los cuatro clientes.

| ID | Líneas | Tipo | Contenido recibido y condiciones |
|---|---|---|---|
| A1-H1 | 38–44 | Propuesta | Durante un envío MATCH en pausa, un fallo UDP puede anidar LEAVE y poner RETRYING al salir. Propone impedir el segundo envío y proteger el estado desconectado, conservando el servicio UDP durante las pausas normales. |
| A1-H2 | 46–51 | Propuesta | Limpiar el bit de solicitud al expirar, evitar repintar el icono durante el deslizamiento bajo Y/N y limitar la copia de las teclas al texto válido. |
| A1-H3 | 53–55 | Afirmación | CONFIG puede mostrar como apodo parte del serial antes del anuncio. El auditor también advierte sobre lecturas de listas al fallar la identificación de una reconexión. |
| A1-H4 | 57–59 | Propuesta | Ampliar las aserciones estáticas de los campos y grupos que consume la ordenación ASM. |
| A1-V1 | 61–74 | Afirmación | El auditor revisó ABI, registros, pila y cotas de reloj, memoria, títulos, STUN, borradores y chat, y las condiciones de ACK, pares y listas. Declaró pendiente la cobertura física de ROM/IRQ/NMI, XFS, SRAM y NAT. |
| A1-S1 / O1 | 82–92, 116–120 | Propuestas relacionadas | Reducir los locales de `draw_row`, evitar el nombre en pila y abaratar el acierto de caché. Estimación de 300–800 B. La propuesta de consumir dos nombres por turno está condicionada a un peor frame inferior a 69.888 ciclos. |
| A1-S2 | 93 | Propuesta | Cambiar el desenrollado de los dos lados de cada glifo y del espacio por bucles. A1 cifra el ahorro en 103 B y acepta mayor coste por carácter. |
| A1-S3 | 94 | Propuesta | Desplazar el contador del lobby dos píxeles mediante ASM. Estima 120–160 B. |
| A1-S4 | 95 | Propuesta | Compartir los bucles de scroll y, opcionalmente, usar LDIR. A1 prevé 45/91 B y mayor latencia con LDIR. |
| A1-S5 | 96 | Propuesta | Retirar la tabla hexadecimal y reutilizar el formateador al preparar la instancia e identidad, conservando 32 dígitos aleatorios. |
| A1-S6 | 97 | Propuesta | Evitar el auxiliar de almacenamiento de 32 bits al escribir la transacción STUN. Conservar los 96 bits y el orden de bytes. |
| A1-S7 | 98 | Propuesta | Mover dos tablas de UI a la página fría y compartir BLOCKED. Considerar el coste de paginación y la capacidad SRAM. |
| A1-S8 | 99 | Propuesta | Recuperar el centinela de enlace y los buckets de ordenación, y abaratar el borde. Revisar todos los accesos antes de cambiar el centinela. |
| A1-O2 | 122–126 | Propuesta | Evitar búsquedas y lecturas SRAM repetidas al cargar hasta 64 seriales en CHECKING. El 50–65 % es una estimación. |
| A1-O3 | 128–131 | Propuesta | Reutilizar la base de pantalla cacheada para invertir el cursor del borrador; comprobar edición larga. |
| A1-V2 | 81–86, 101–112, 133–147 | Afirmación y criterios del ensayo | A1 reporta 22 B de margen en automático máximo, 114 B en LAN y 774 B libres en la página fría. Pide verificar los cuatro perfiles, MATCH desde $8000, la demo y los resultados en pantalla. Descarta fusionar búferes de serial simultáneos, recortar sockaddr, eliminar la caché de nombres, usar SP para el scroll, desplazar MATCH a RAM contendida o retirar la pausa UDP al cambiar destino. La reproducción histórica T-32 de esta última condición se hizo en FuseX según el dossier. |

Los pasos 1–3 y la petición final del original figuran en las líneas 141–149. El paso 3 y las demás propuestas fuera de los pasos 1 y 2 quedan sin ensayar en esta entrega.

## Resultados del alcance autorizado

| Hallazgo | Contraste | Decisión |
|---|---|---|
| A1-H1 | La prueba host del original detectó un segundo inicio de MATCH. Al impedir solo LEAVE aún quedaba la fase de reintento. La corrección completa pasa ADVERTISE, SELECT y COMPLETE durante la entrada y con sesión lista, la reconexión y la entrega con ACK en una pausa normal. | Aplicado. La pérdida del socket desactiva la sesión antes del cierre común y el fallo del envío respeta el cierre ya realizado. DISCNT sigue siendo voluntario y conserva LEAVE. |
| A1-H2 | El original escribió 9 veces en vídeo durante un tick bajo Y/N, mantuvo el bit tras expirar y copió después del NUL con teclas cortas. La suite enlazada prueba 250 ticks, las cuatro paletas, solicitudes seleccionadas y sin seleccionar, el redibujado completo y teclas que exceden el ancho. | Aplicado. El temporizador de 250 ticks cabe en un byte. Los cambios de un aviso oculto actualizan su estado y repintan el pie cuando la solicitud cede el primer plano. |
| A1-S1 / O1 | Se ensayaron la separación en C y el núcleo de caché en registros. La primera expresión del marcador compiló con una escritura omitida y la prueba v40 detectó 64 píxeles incorrectos. La variante corregida pasó la comparación y ahorra 312 B de residente en cada cliente. Mover el cursor en el automático baja de 25.548 a 22.113 ciclos. | Ensayo favorable para tamaño y para las operaciones de lobby medidas. Se conserva un nombre por turno. El scroll ascendente del benchmark combinado emplea 106.934 ciclos, por encima de un frame. |
| A1-S2 | La sustitución de los tres bloques REPT por DJNZ ahorra 92 B en los cuatro clientes. Se recorrieron 256 códigos, las dos paridades de columna y ambos estados de interrupción, con píxeles, atributos y ABI iguales. Coste medido de 41 ciclos por letra y 106 por espacio. | Ensayo favorable para alcanzar más de 400 B en el automático. Las cifras publicadas por A1 eran 103 B, 39 ciclos y 104 ciclos. |

| Margen hasta $FD58 | c6bf225 (§31) | Paso 1 | Paso 1 + S1/O1 | Paso 1 + S2 | Paso 1 + ambos |
|---|---:|---:|---:|---:|---:|
| LAN | 114 | 101 | 413 | 193 | 505 |
| Público | 112 | 99 | 411 | 191 | 503 |
| Fijo máximo | 98 | 85 | 397 | 177 | 489 |
| Auto máximo | 22 | 9 | 321 | 101 | 413 |

La demo corregida ocupa 24.059 B de residente, con 7.435 B de BSS hasta $D8C6 y 9.362 B de margen. Con S1 y S2 son 23.720 B, la misma BSS hasta $D773 y 9.701 B de margen. El teclado ejercitó 150 y 116 B de pila, respectivamente. También arrancaron las demos de S1 y S2 por separado.

Los 15 escenarios de `tools/bench_render.py` comparan SCREEN$ y lecturas lógicas de historial. Se usaron `tools/test_client.py`, `tools/test_net.py` con los objetos SDCC, `tools/test_ui.py` (incluye `check_v40` y `check_resident_ops`), `tools/test_renderer.py --compare-client` y `tools/test_contacts_demo.py` después de construir la demo. Cada revisión final pasó 41 comprobaciones de UI en cada uno de los cuatro perfiles. La RAM de vídeo en reposo recibió cero escrituras.

Los enlaces incrementales reutilizaron el SDK fijado en `7b5440e` y objetos dependientes de sus fuentes y configuración. El control de `c6bf225` reprodujo el CODE y el TAP del perfil automático byte a byte. El build canónico desde cero con tools/build.py reprodujo byte a byte el CODE y el TAP de los cuatro clientes corregidos y del LAN combinado. Los perfiles usaron las opciones exactas de los manifiestos previos, incluida la zona horaria −720 del automático máximo. Los resultados detallados, TAP, mapas y manifiestos están en `build/auditoria-c6bf225`. El [parche del ensayo](ensayo-s1-s2.patch) se aplica sobre el paso 1. Al cerrar el ensayo, el árbol de producto contenía las correcciones H1 y H2. **HW PENDING** para ambos binarios.

La corrección se dividió entre dos implementadores, uno para red y otro para avisos, con modelo solicitado gpt-6.1-sol y esfuerzo alto. El hilo principal integró, ajustó el tamaño y verificó los artefactos.

Los ficheros auxiliares de la demo y del renderer que el checkout entregó con otros finales de línea se conservan con sus bytes originales. Las rutas y los hashes figuraban en las medidas exportadas `build/auditoria-c6bf225/medidas.json`, sin versionar.

El 2026-12-01 el usuario autorizó incorporar S1/O1 + S2. Integrado en `codex/desarrollo` en `55f3982`. El build LAN desde las fuentes integradas reprodujo el TAP del ensayo byte a byte, pasó 41 comprobaciones Z80 y validó los seis bloques TAP. Entrega en `build/lan/OuijaZX.tap`, con cargador local `build/DEV.zx`. Cartucho físico pendiente.
