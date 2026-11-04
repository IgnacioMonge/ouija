# OuijaZX: dossier de producto

Fecha de inicio: 2026-11-04.
Stage: spec. Demand: Standard para el handoff; reevaluar el esfuerzo al implementar.
Canonical dossier: `specs/ouijazx.md`.
Concepto y nombre aceptados por el usuario. Spec accepted: pending para los criterios detallados y el primer hito de código.
Auto-advance milestones: no.
Estado: preparación documental; no existe implementación de OuijaZX.

## 1. Intención y autorización

El usuario quiere una mensajería propia para el cartucho Spectranext, con la experiencia de un AOL/AIM antiguo. Sus aclaraciones son el contrato de producto:

> «La cosa es crear una mensajería propia para spctx».

> «Una aplicación que entrara en el lobby, mostrara los usuarios, el estado, etc».

Después solicitó un handoff que reuniera las ideas de Gemini y las del asistente, un repositorio remoto y un directorio en `C:\dev`. Eligió **OuijaZX** como nombre. Estas instrucciones autorizan la preparación y publicación inicial del repositorio documental, no una implementación o un despliegue.

## 2. Concepto y primera versión propuesta

Al arrancar, el usuario entra con su identidad, ve a otros usuarios y sus estados, abre conversaciones privadas y recibe avisos sin perder lo que estaba haciendo. El lobby es persistente como experiencia: conversar no debe impedir que otros contactos lo encuentren o le escriban.

Alcance propuesto:

- Identidad persistente, con alias visible y mecanismo de autenticación por definir.
- Lobby actualizado y contactos favoritos.
- Disponible, ausente y ocupado; desconectado como estado observado por el servicio.
- Conversaciones privadas con varios contactos, aunque solo una se muestre en primer plano.
- Avisos de mensajes no leídos, cambio de conversación e historial reciente acotado.
- Desconexión y recuperación explícitas, sin mostrar un envío fallido como entregado.

Fuera del primer hito, salvo decisión posterior: grupos, adjuntos, voz, mensajes almacenados para usuarios desconectados, historial ilimitado, confirmaciones de lectura e indicador de escritura. Estos últimos siguen siendo ideas válidas de Gemini para una fase posterior.

No se han fijado todavía el máximo de contactos, conversaciones, mensajes o longitud de texto. Deben derivarse de un build y de la experiencia objetivo; no de estimaciones genéricas.

## 3. Nombre e identidad visual

- Nombre aprobado: **OuijaZX**.
- Destino local solicitado: `C:\dev\OuijaZX`.
- Destino remoto previsto: cuenta `IgnacioMonge`, repositorio `OuijaZX`.
- Visibilidad inicial: privada, decisión operativa reversible.
- El usuario destacó la identidad Spectranext y propuso un fantasma estilizado. El nombre elegido posteriormente prevalece sobre los nombres anteriores con «Spectra».
- Dirección visual propuesta: fantasma geométrico, silueta reconocible a tamaño pequeño y posible forma de bocadillo. No existe un logo aprobado.
- El subtítulo puede explicar el destino: «Mensajería para Spectranext».

## 4. Arquitectura recomendada y alternativas

### Dirección recomendada: servicio propio

Un servicio central mantiene las identidades, la presencia y el enrutado de mensajes. Cada cartucho mantiene una conexión al servicio, suficiente para recibir presencia y mensajes de varios contactos. El cliente ofrece la experiencia completa del lobby mientras conversa.

Esta es una recomendación de diseño, no una capacidad ya medida ni una decisión de infraestructura cerrada. No se han elegido lenguaje, framework, proveedor o alojamiento. Usar la solución más pequeña que cubra el contrato, sin introducir colas, cachés o servicios adicionales por anticipado.

### Qué aporta MATCH

El MATCH actual permite registrarse, consultar usuarios y elegir un par; NetChessZX/Shatranj ya muestra su propio selector y soporta códigos. La interfaz inspeccionada tiene nueve slots y un snapshot con fase de sesión, revisión, identificador de dispositivo, nombre y código. Esas fases no son estados personales como «ausente».

MATCH es una referencia útil y podría ser una pieza si una comprobación demuestra que satisface el contrato. No está probado que mantenga presencia global, varios interlocutores o mensajería durante un emparejamiento. Una alternativa basada solo en MATCH debe superar los mismos criterios del producto; no reducirlos para encajar.

### Contrato mínimo por resolver

- Identidad estable y autenticación: un alias o código de emparejamiento no debe tratarse automáticamente como identidad autenticada.
- Framing y límites: protocolo por líneas como candidato, con tamaño máximo, codificación y tratamiento de CR/LF/NUL definidos.
- Presencia: publicación, actualizaciones, caducidad de sesiones, estado manual y reconexión.
- Mensajes: identificador, origen validado, destino y texto; definir duplicados y reintentos.
- Entrega: distinguir aceptado por servidor, recibido por destinatario y leído. No prometer los tres mediante un ACK sin especificar su significado.
- Transporte: comprobar compatibilidad y confidencialidad. El backend de SpecTalkZX inspeccionado rechaza TLS; su TCP actual no acredita transporte cifrado para OuijaZX.
- Sesiones: el contrato de SpecTalkZX posee un socket a la vez. Esto no demuestra que el hardware solo tenga uno; el driver MATCH inspeccionado maneja índices de socket 0..3.
- Persistencia: separar identidad/favoritos/configuración de historiales temporales; comprobar escrituras fallidas y recuperación antes de usar XFS para datos duraderos.

## 5. Reutilización prevista

De SpecTalkZX: renderizado de 64 columnas, entrada de texto, temas, avisos, reloj, recursos, overlays y conocimiento del backend de red/XFS. La reutilización necesita separar las dependencias de IRC y conservar los contratos de memoria, paginación e interrupciones.

La recepción por líneas es aprovechable, pero no sustituye el parser, el ciclo de sesión ni los caminos especiales como ABOUT: el backend actual todavía llama al parser IRC en ese camino.

La lista `friends` sigue nicks IRC; no es por sí sola una agenda de identidades autenticadas. Inbox guarda trece filas temporales de menciones de canal, se limpia al desconectar y no es un almacén de conversaciones privadas ni un buzón offline.

De NetChessZX/Shatranj: patrón de lobby integrado, selección de usuario, códigos, cancelación y manejo de cierres. Reutilizar componentes o lecciones con atribución; no incorporar el motor ni las reglas del ajedrez.

Antes de copiar código, revisar las licencias y avisos de cada fuente. Los README de ambos proyectos declaran GPL v2; verificar también los componentes del driver y recursos concretos. Este repositorio no contiene todavía código derivado.

## 6. Evidencia y límites

Inspección del 2026-11-04. VERIFIED significa inspección de la fuente indicada, no ejecución del producto.

| ID | Afirmación | Clase | Ancla y límite |
|---|---|---|---|
| E1 | SpecTalkZX tiene UI, backend Spectranext y overlays reutilizables como base | VERIFIED | `SpecTalkZX-dev@16b18a5396b2c78366d80d327b370753a245a1f6`; la separación para OuijaZX no se ha implementado |
| E2 | El último informe de Spectranext registra TAP 35002 B, BSS `$EE74`, 1676 B hasta el anillo y atlas 17153 B | VERIFIED como informe histórico | `work/external-audits/about-cadence-20261104/registro.md`; no es un build de OuijaZX ni prueba de RAM disponible para su diseño |
| E3 | MATCH de Shatranj abre una sesión entre pares y reutiliza DIRECT | VERIFIED | `netchesszx@067ef31050647c113ed7d29904699027652d8f3b`, `src/spectrum/overlay/direct_ovl.c`, `.mex/context/protocol-session.md` |
| E4 | La interfaz local MATCH tiene nueve slots y no expone estados personales | VERIFIED para la copia local inspeccionada | `C:/dev/SpectraNext/driver/spxmatch.h`, snapshot y comandos 16..20; revisión local no fijada, volver a comprobar el contrato autoritativo antes de implementar |
| E5 | Inbox es temporal, trece filas, y se vacía al desconectar | VERIFIED | `docs/inbox.md` e `include/inbox.h` de SpecTalkZX |
| E6 | El backend actual rechaza conexiones secure/TLS | VERIFIED | `src/net_spectranext.c:net_connect`; no implica que todas las opciones del firmware estén agotadas |
| E7 | Un servicio central puede representar el producto con una conexión por cliente | ASSUMED como dirección de arquitectura | Pendientes contrato, prototipo y prueba del cliente real |
| E8 | Ahorro de 4–6 KB y «85 % terminado» | UNVERIFIED | Estimaciones de Gemini sin build comparativo ni cobertura de producto |
| E9 | Ejecución, memoria y hardware de OuijaZX | UNVERIFIED / NEEDS BUILD | No existe código ni artefactos de OuijaZX |

Referencias fijadas:

- [SpecTalkZX: arquitectura](https://github.com/IgnacioMonge/SpecTalkZX-dev/blob/16b18a5396b2c78366d80d327b370753a245a1f6/ARCHITECTURE.md).
- [Backend Spectranext](https://github.com/IgnacioMonge/SpecTalkZX-dev/blob/16b18a5396b2c78366d80d327b370753a245a1f6/src/net_spectranext.c).
- [Informe de ABOUT y tamaños](https://github.com/IgnacioMonge/SpecTalkZX-dev/blob/16b18a5396b2c78366d80d327b370753a245a1f6/work/external-audits/about-cadence-20261104/registro.md).
- [Contrato Inbox](https://github.com/IgnacioMonge/SpecTalkZX-dev/blob/16b18a5396b2c78366d80d327b370753a245a1f6/docs/inbox.md).
- [Contrato del port Spectranext](https://github.com/IgnacioMonge/SpecTalkZX-dev/blob/16b18a5396b2c78366d80d327b370753a245a1f6/specs/spectranext-port.md).
- [MATCH de Shatranj](https://github.com/IgnacioMonge/netchesszx/blob/067ef31050647c113ed7d29904699027652d8f3b/src/spectrum/overlay/direct_ovl.c).
- [Sesiones de Shatranj](https://github.com/IgnacioMonge/netchesszx/blob/067ef31050647c113ed7d29904699027652d8f3b/.mex/context/protocol-session.md).
- [IRCv3: indicador de escritura](https://ircv3.net/specs/client-tags/typing).

El checkout de SpecTalkZX consultado seguía en `e569156`, dos commits por detrás del remoto. Se inspeccionó la comparación remota: los archivos base usados aquí no cambiaban, salvo los ajustes de salida de Inbox y cadencia de ABOUT ya revisados. No se hizo pull ni se modificó ese proyecto.

## 7. Propuesta de Gemini: qué conservar y qué corregir

Original íntegro: [gemini-original.txt](../docs/sources/gemini-original.txt). Atribución: texto aportado por el usuario como resultado de su conversación con Gemini. Las rutas macOS del original son procedencia histórica, no instrucciones de este entorno. SHA256 del original: f0684679fef7249a84debd83248f9882a7846dec68f12ac4bf5fd6d604cb12b7.

| ID | Propuesta o afirmación | Disposición para OuijaZX |
|---|---|---|
| G1 | Reutilizar transporte y procesamiento por líneas | Adoptar como base de estudio; adaptar parser y sesión. No es un cambio transparente |
| G2 | Reutilizar UI, reloj, temas, entrada y overlays | Adoptar donde compense; comprobar acoplamientos y costes |
| G3 | MATCH aleatorio, por código o lobby | Conservar lobby/código como referencias. No afirmar que exista cola aleatoria ni relay multipar sin evidencia |
| G4 | Convertir friends en contactos/presencia | Adaptar: requiere identidad y estados nuevos, además de la presentación |
| G5 | ACK de entrega/lectura | Conservar; definir primero semántica. Lectura fuera del primer hito |
| G6 | Indicador «está escribiendo» | Conservar para después del primer hito; necesita caducidad y limitar frecuencia |
| G7 | Reutilizar Inbox para avisos | Adaptar; su capacidad, captura y vida actuales no cubren conversaciones ni mensajes offline |
| G8 | 85 % hecho, validado en hardware, ahorro 4–6 KB | No aceptar como mediciones. El producto no existe y hay validaciones de origen pendientes |
| G9 | Relay central sobre una conexión | Dirección recomendada para mantener presencia y varias conversaciones; falta verificar contrato y transporte |
| G10 | Funciones imposibles o engorrosas en IRC | Matizar: IRCv3 ya define, por ejemplo, typing. Elegir protocolo propio por alcance y control, no por esa supuesta imposibilidad |
| G11 | Producto independiente o híbrido | Producto independiente propuesto; el usuario confirmó mensajería propia y repositorio separado |

Cobertura: revisión conceptual e inspección de fuentes; no se ha construido ni ensayado ninguna variante de OuijaZX. La comparación no convierte hipótesis de capacidad, rendimiento o seguridad en hechos.

## 8. Criterios propuestos para aceptar el primer hito

| ID | Criterio | Método | Estado |
|---|---|---|---|
| AC-P-01 | Tres identidades entran al lobby; altas, bajas y estados se actualizan sin reiniciar | Sesión con tres clientes y cambios observables | Pendiente de especificación/ejecución |
| AC-P-02 | A y B conversan mientras C sigue viéndolos y puede escribir a A | Transcript y captura de interfaz | Pendiente |
| AC-P-03 | A cambia de conversación sin mezclar mensajes, perder el borrador ni ocultar avisos pendientes | Interacción reproducible con dos conversaciones | Pendiente |
| AC-P-04 | Identidad y favoritos sobreviven a un reinicio; una desconexión no muestra entregas inexistentes | Reinicio y corte controlado de red | Pendiente |
| AC-T-01 | Contrato de identidad, presencia, límites, codificación y entrega definido antes de implementar | Revisión de protocolo y casos de error | Pendiente |
| AC-T-02 | Entradas truncadas, inválidas, repetidas y remitentes no autorizados no alteran identidades ni corrompen estado | Pruebas de contrato y parser | Pendiente |
| AC-T-03 | Cliente Spectranext cabe en su mapa y preserva ABI, paginación, pila e I/O | Build, mapa, pruebas enlazadas y emulador | NEEDS BUILD |
| AC-T-04 | Transporte elegido funciona en firmware objetivo y tiene un modelo de confidencialidad explícito | Prueba del endpoint y cliente reales | UNVERIFIED |

El plazo de presencia, los límites y la política de reintentos deben quedar fijados en T-01. No usar criterios ambiguos como «instantáneo» o «memoria de sobra».

## 9. Primer hito y siguientes tareas

**M1 — Lobby vivo y mensajería privada con tres usuarios.** Un cliente Spectranext y dos clientes de control pueden acreditar el flujo inicial; usar tres cartuchos no es requisito para el primer experimento. La validación física posterior debe incluir el cliente real y no atribuir resultados del emulador al hardware.

El hito conserva la presencia durante las conversaciones. Termina con evidencia de los criterios aplicables, costes medidos y un punto de revisión del producto. Rollback: descartar el prototipo o revertir los commits de la rama sin tocar los proyectos de origen.

| ID | Tipo | Resultado | Dependencias | Superficie | Estado |
|---|---|---|---|---|---|
| T-01 | SPEC/SPIKE | Cerrar identidad, estados, entrega, límites y transporte; comprobar el mínimo que puede invalidar la arquitectura | Este dossier; aceptación del siguiente encargo antes de ejecutar prototipos | Contrato y experimento aislado autorizado, sin cambios en los proyectos de origen | READY para diseño; ejecución pendiente de autorización |
| T-02 | IMPL | Servicio mínimo y cliente Spectranext con lobby, estados y conversaciones privadas | T-01 y aceptación de criterios/hito | Solo OuijaZX; componentes reutilizados con procedencia y licencia | TODO |
| T-03 | VERIFY | Ejecutar escenario de tres usuarios, fallos de red y presupuestos de memoria; registrar emulador/HW por separado | T-02 | Pruebas, evidencia y dossier | TODO |

## 10. Riesgos y siguiente acción

- HIGH: asumir presencia simultánea o mensajería multipar sobre MATCH sin probarlo puede cambiar la arquitectura.
- HIGH: identidad y transporte sin contrato pueden convertir un prototipo en una experiencia de privacidad o entrega engañosa.
- MEDIUM: ahorro residente, historial y sobrecoste de estados necesitan builds; no comprometer límites antes de medir.
- MEDIUM: la persistencia XFS reutilizada requiere revisar fallos de escritura; el port de origen documenta limitaciones de reemplazo atómico.
- LOW: nombre, subtítulo y mascota no requieren cerrar ahora una identidad gráfica completa.

Siguiente acción: continuar T-01 y presentar el contrato y alcance verificable de M1. No empezar copiando todo SpecTalkZX ni eliminando IRC a ciegas. No hay logo, servidor o cliente que mantener todavía.
