# Continuación de OuijaZX

Fuente única: [specs/ouijazx.md](specs/ouijazx.md). Entrega en `main` y `origin/main` autorizada el 2026-11-05 mediante «Pues haz todo y subelo a origin». Continuar desde `main`, creando una rama `codex/` para los siguientes cambios. Sin despliegue ni release estable.

Estado actual: T-13 implementado por «Impleméntalo, ya iremos después corrigiendo cosas». La pantalla compartida aprobada ya forma parte del cliente con red: selección inmediata, mensajes consecutivos, entrada blanca/azul oscuro, línea blanca bajo el banner, sobres individuales y dibujo incremental. Ocho contactos reales; Caps Shift+6/7 selecciona, EDIT abre acciones, CHAT controla historial/VIVO. Fuente, pruebas, límites y medidas en «Integración autorizada» del dossier. El usuario prueba FuseX; no se ha abierto ni automatizado durante esta integración.

Control del escritorio: el usuario ordenó «No toques el escritorio sin mi permiso. Yo pruebo el FuseX». No activar ventanas, abrir sesiones ni enviar entradas mediante automatización sin permiso explícito nuevo. Las pruebas CPU sin interfaz de escritorio siguen disponibles.

El usuario rechazó la dependencia de un servidor propio y ordenó resolverlo con la infraestructura pública MATCH, preservando lobby/presencia y chats. Se sustituyeron servicio Python, credenciales y SQLite por API MATCH HTTPS y socket UDP de aplicación persistente. El stream del controlador MATCH sólo admite una pareja y no permite ese requisito; se usa su API pública para emparejar sucesivamente, conservar enlaces UDP propios y reanunciar con instancia nueva.

T05 probado:27POST200 reales, parejas AB/AC/BC, listas finales con tres identidades y tráfico previo sostenido. Los UDP eran una fixture local; no prueba NAT/HW. Artefacto `build/match-probe.json`.

T06 HTTP/JSON, T07 modelo por eventos+UDP/XFS y T08 verificación local implementados. T09 corrige los tres hallazgos de auditoría: recepción XFS reanudable por sesión sin duplicar filas, validación de todos los bytes UDP antes del ACK e identidad HTTPS estable si caduca el enlace durante un reintento. Si queda una recepción incompleta, el envío a ese contacto espera a completarla o reconectar; conserva borrador y actividad de otros contactos.

Entregas (tras correcciones de auditoría T-14 en rama `codex/audit-fixes`): `build/lab/OuijaZX.tap`36,301B y `build/native/OuijaZX.tap`35,971B (sin `--name`: 35,964B). La salida raíz conserva laboratorio. Cada variante incluye config/build.json/ui-tests.json; host PASS (incluidos `lab=0/1` con y sin `--name`) y30checks CPU PASS en ambas, pila148B de512B, idle0. Laboratorio: residente36,221B, BSS6,198B, final$EB3D y margen2,499B (+201B netos frente a T-13 tras retirar536B de ASM y10B de BSS e incorporar las correcciones de ambas auditorías Z80). Baseline T-10 en `build/before-split-view`; las capturas y PASS antiguos de FuseX no acreditan el nuevo TAP. La maqueta TAP queda como referencia histórica. No reintroducir eco de los peers.

Historial de32filas/contacto en archivo temporal XFS del cartucho; sólo128B de buffers en Spectrum. Favoritos locales con helper atómico; confirmar slot0XFSlocal antes de atribuir RAM física. SDK externo fijado e intacto. NetChessZX contiene trabajo concurrente ajeno.

Órdenes y controles en [README.md](README.md). Laboratorio: FuseX + dos peers UDP + STUN fixture de NetChessZX, API pública. Uso normal sin Python/fixture, STUN público. Reloj NTP con desfase configurado al compilar.

`build/before-match` conserva el prototipo anterior y su servicio. Las cuentas/SQLite locales previas no se borraron. Fuente original de Gemini intacta. `build/` sigue fuera de Git, incluido el SDK externo. Sin versión estable; licencia del SDK y pruebas físicas pendientes.

Preparación de entrega: fuentes, SDK, configuración y artefactos del cliente coinciden con los PASS host/CPU registrados; self-test local STUN/UDP PASS. Maqueta recompilada con el renderer actual sin ASM muerto y pruebas TAP/CPU PASS: 14,067B (−608B frente a maqueta original), pila ejercitada117B; anterior y evidencia FuseX conservados en `build/mockup-before-main`. La nueva maqueta no hereda esa prueba visual. HW PENDING.

La sesión FuseX previa con Ada_lab/Bruno_lab cargó el binario anterior; sus PID están en build/lab-session.json. Compatibilidades SNI (DNS UDP previo sólo laboratorio), CLOSE_WAIT y reutilización HTTPS conservadas, sin tocar el backend. SDK TLS bloqueante aún puede pausar el muestreo de teclado; no atribuir entrada asíncrona ni pruebas físicas.
