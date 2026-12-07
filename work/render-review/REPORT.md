# OuijaZX: revisión del render de texto y del scroll frente a SpecTalkZX

Fecha: 2026-12-07. Solo análisis y medida: nada integrado, nada confirmado en git.
Estado de hardware de todo lo propuesto: **HW PENDING**.

Todas las cifras de ciclos son estáticas (contadas sobre el código) o simuladas
(`z80.Z80Machine`, CPU sola). Ninguna incluye la contención de la ULA: el render y el
scroll leen y escriben en `$4000..$5AFF`, así que en un 48K real costarán más. Las
proporciones entre variantes deberían mantenerse, pero no está medido.

## 0. Veredictos

| Rutina | Frente a SpecTalkZX | Veredicto |
|---|---|---|
| Renderer de glifos `_print_str64_char` | Ya es más rápido (767/760 T frente a 789/782 T estáticos) | **Aplicar G1**: −23 B y −77 T por glifo (−10 %). Desenrollado (C5/C5b) solo si sobra margen |
| Scroll de panel `scroll_panel` | Peor por byte: 25,1 T/B frente a 20,4 T/B de `scroll_pane` | **Aplicar S2 (zigzag LDI/LDD) + S4 (marca por división)**: 19,0 T/B, scroll −17 %, marca 10.290 → 2.013 T. A2 llega a −21 % por 63 B más. El tramo contiguo de ancho completo no se transfiere |
| Renderer de línea completa | No existe en OuijaZX | **NO portar `_print_line64_fast` tal cual; SÍ a `chat_line` (variante B, residente)**: +115 B, cambio de sala −40 %, fila recibida −9,5 %. **Condición**: aceptar 11 escrituras de VRAM por ACK en vez de 9 (límite de `tools/test_ui.py:2330`), o usar la alternativa sin transitorio (estática, no medida) |

Dentro del punto 1 (`paint_input`), **E1**: acotar el barrido de celdas del editor, +17 B,
`draft_letter` 30.133 → 8.823 T (−70,7 %).

Conjunto recomendado (L1 + G1 + S2 + S4 + E1 + CA), medido junto: **+206 B residentes,
margen a la pila 2.281 → 2.075 B**, pantallas y caché idénticas a la línea base en las 38
muestras. Las suites pasan **con dos límites de prueba cambiados dentro de los parches**:
escrituras del ACK 9 → 11 (`tools/test_ui.py:2330`, por L1) y ventana de tiempo de la marca
`9_000 < worst < 10_500` → `1_500 < worst < 2_100` (`tools/test_ui.py:763`, por S4). Sin
esos dos cambios `test_ui.py` falla. No encontré el límite de 9 escrituras en el dossier
(es un límite de la prueba); la marca sí está descrita en `specs/ouijazx.md` §31.12
("102 sumas" y sus cifras) y §32.6, que habría que actualizar al integrar.

## 1. Línea base

| Dato | Valor |
|---|---|
| Worktree | `C:\dev\OuijaZX\.claude\worktrees\render-scroll-review-1c4233` |
| `git rev-parse HEAD` | `54f81e390ab9550b1f4008a5ffd06e703e837ccc` |
| SHA256 `src/ui_render.asm` | `667fc0c5ceb3db92d313b7ef7e9734e45986045e90304e4365f1694ea206aab2` |
| SHA256 `src/ui.c` | `5dd59c99230135aa85c61054ff836e1c48c0e1515a60e005706cc457f3fe510a` |
| Build | `tools/build.py --spectranext C:/dev/SpectraNext --service ouijazx.dev --stun 192.168.0.211 --stun-port 3478 --utc-offset 60` |
| TAP | 41.925 B, SHA256 `6de463e151245b087386a11a310b4f7ab17a7f1a6b85e4070700e123b17c9968` (igual al dossier §31.12/§32.6) |
| `OuijaZX_CODE.bin` SHA256 | `c0ecc0654e6b8fd828afc7ba5606a7cd7819c03b04c8ef28a9a3a90ec88b6706` |
| Residente | 30.855 B |
| Fin de BSS | `$F517` |
| Margen hasta la pila | 2.281 B (pila 512 B) |
| Overlays | match 3.720 B (BSS 712), saved 3.106 B, panels 2.107 B |
| Página fría / assets | 3.330 B / 1.016 B |
| Pila medida (`test_ui.py`) | 143 B |
| Suites | `test_layers.py --cartridge`, `test_renderer.py`, `test_v40.py`, `test_ui.py` (47 comprobaciones), `test_resident_ops.py`, `test_chat_pages.py`, `test_saved_io.py`, `test_client.py`, `test_net.py`: todas PASS |

Upstream (solo lectura, árbol sucio): `C:\dev\SpecTalkZX dev`, HEAD `75ad09a`;
`asm/spectalk_asm/30_rendering.asm` SHA256 `51a33117…1f003b`,
`40_text_numeric_screen.asm` SHA256 `ca2f8faf…1c81`.

### 1.1 `tools/bench_render.py` (T-states, simulado)

| Operación | T |
|---|---:|
| `chat_older` | 112.514 |
| `chat_newer` | 113.779 |
| `chat_receive` | 202.895 |
| `draft_letter` | 30.133 |
| `contact_next` | 1.925 |
| `contacts_scroll_down` | 71.033 |
| `contacts_scroll_up` | 2.098 |
| `theme_2` / `theme_3` / `theme_4` / `theme_1` | 149.032 / 154.729 / 147.460 / 155.198 |
| `glyph_col_4` / `glyph_col_5` | 767 / 760 |
| `blink_quiet` / `blink_unread_request` | 3.095 / 11.004 |

### 1.2 Muestras añadidas (`work/render-review/bench_extra.py`)

El banco de serie redibuja filas casi idénticas (la fila entrante cambia 3 caracteres) y no
tiene repintado completo, cambio de sala ni núcleos aislados. Mismo fixture, 16 filas distintas.

| Operación | T | Operación | T |
|---|---:|---|---:|
| `receive_full_row` | 202.042 | `smz_up_1` | 66.128 |
| `receive_3_rows` | 353.633 | `smz_up_3` | 54.192 |
| `send_enter` | 126.240 | `smz_down_1` | 66.099 |
| `ack_marker` | 17.862 | `lobby_up` / `lobby_down` | 26.973 / 27.005 |
| `repaint_all` | 1.236.355 | `glyph_hit_col_4/5` | 767 / 760 |
| `repaint_chat_same` | 127.850 | `glyph_miss_col_4/5` | 1.014 / 1.007 |
| `room_switch_to_0` / `_to_1` | 608.652 / 572.668 | `space_hit_col_4/5` | 549 / 547 |
| `older_distinct` / `newer_distinct` | 112.372 / 123.863 | `space_miss_col_4/5` | 796 / 794 |

### 1.3 Dónde se va el tiempo (perfil por símbolo, `baseline/profile.txt`)

| Operación | Reparto |
|---|---|
| `chat_older` (≈100k) | `scroll_panel` 65 %, marca de scroll 9 %, `format_chat` 5 %, bucle `changed_text` 5 %, núcleo de glifo 2 % |
| `chat_receive` (203k) | `sound_wait` 38 % (pitido bloqueante, fuera de alcance), `scroll_panel` 32 %, núcleo de glifo 11 % |
| `draft_letter` (30k) | barrido de celdas de `paint_input` 77 %, glifo 5 % |
| `repaint_all` (1,26M) | núcleo de glifo 41 %, `dzx0` ≈16 %, bucle `changed_text` 9 %, `format_chat` 5 % |
| cambio de sala (463k) | núcleo de glifo 45 %, bucle `changed_text` 17 % |

Un cuadro son 69.888 T. Con interrupciones deshabilitadas salvo en `frame_wait_plain`,
cada operación larga alarga la iteración del bucle principal (teclado, red, temporizadores).

## 2. Renderer de glifos

Rutinas: `_print_str64_char` y auxiliares (`packed_glyph_addr`, `p64_get_scr_base`,
`dbc_add_col`, `p64_set_attr`), `_ikkle_draw`, `changed_text` y `paint_input` en `src/ui.c`,
bucle por carácter de `src/ui_panels.c`.

### 2.1 Diferencias con SpecTalkZX (estático, instrucción a instrucción)

| Tramo | OuijaZX | SpecTalkZX | Resultado |
|---|---:|---:|---|
| Glifo, columna par / impar, con CALL | 767 / 760 T | 789 / 782 T | mejor, −22 T |
| Espacio | 549 / 547 T | 579 / 577 T | mejor, −30 T |
| Cola de atributo | 48 / 59 T | 76 / 87 T | mejor, −28 T y −6 B: reutiliza L y solo carga la página (`ld a,(cache_atr_base+1)`), upstream recalcula `col/2` |
| Fallo de caché de fila | +247 T | +274 T | mejor, −27 T |
| Comprobación de rango | 38 T, `jp` | 32 T, `jr` | peor, +6 T y +2 B |
| Dirección de glifo, base de fila, suma de columna, bucles de pares | iguales | iguales | igual (mismo código) |
| Fila de chat entera | carácter a carácter con `changed_text` (+181 T de bucle por carácter cambiado) | `_print_line64_fast` | peor: ver §4 |
| Editor | `paint_input` + `_v40_editor_char` | `_put_char64_input_cached` | comparable por celda; el coste real es el barrido (E1) |
| Ikkle | preparación por cadena mejor; clasificación del carácter +26 T | — | mixto |
| Bucle por carácter de `src/ui_panels.c` (línea 254-268) | `call ic_row` y `_print_str64_char` por carácter | — | no comparado instrucción a instrucción; ver §6 |

Las cifras de upstream son estáticas (no se compiló upstream). Las de OuijaZX coinciden con
la simulación (767/760 medidos).

### 2.2 Candidatos, por ganancia por byte

| # | Candidato | Bytes | T estáticos | Medido | Riesgo |
|---|---|---:|---|---|---|
| 1 | **C3** dirección de glifo en línea, directa a DE; fuera `packed_glyph_addr` y el `push hl`/`pop de` | −3 | −44 por glifo | en G1 | ninguno |
| 2 | **C2** `p64_get_scr_base` cae en `dbc_add_col`; fuera 4 `call dbc_add_col` | −12 | −27 por celda | en G1 | ninguno |
| 3 | **IK1** una sola prueba de rango en `_ikkle_draw` | −12 | −40 por carácter Ikkle | en G1 | ninguno |
| 4 | **C1** `jp` → `jr` en la prueba de rango | −2 | −6 por glifo | en G1 | ninguno; incompatible con C5 salvo mover el camino de espacio |
| 5 | **C6** cursor y reloj toman la celda de L tras `_print_str64_char` | 0 | −114 por celda de cursor/reloj | en G1 | depende de que `_print_str64_char` deje L = byte de la celda (cierto en ambos caminos; documentarlo) |
| 6 | **CA** tramos de atributos de la fila de chat en ensamblador (`chat_attrs`) | +26 | ≈ −1,2k por fila repintada | −1.239 T por fila (`chat_older`), −15,4k en cambio de sala | ninguno; medido sobre L1 |
| 7 | **C5b** borrado de espacio desenrollado (`REPT 8`) | +24 | −106 por espacio | en G2 | ninguno |
| 8 | **C5** bucles de pares desenrollados (`REPT 3`) | +68 | −41 por glifo | en G2 | ninguno |
| 9 | **S** entrada por cadena: `changed_text` en ensamblador sobre un núcleo `p64_cell` | +86 | −241 por glifo cambiado | no medido | ninguno; tras L1 solo sirve a lobby, estado y cabeceras |
| 10 | **NA** saltarse la cola de atributo parcheando el primer opcode de `p64_set_attr` | ≈ +10 | −38 por carácter de chat | no medido | **`smc`**. Alternativa limpia: núcleo sin atributo con retorno apilado (≈ +50 B). Con L1 deja de hacer falta |
| 11 | **C4** escritura de atributo incondicional | −2 | −1 / −12 | no medido | sube el recuento de escrituras; `test_ui.py` limita el ACK |

Descartados con motivo: byte de glifo en registro (más lento), fuente alineada o planar
(+474 B), no escribir los scans 0/7 (no demostrado: `_v40_clock_char` pone datos en el scan 0).

Confianza: **PROVEN** (medido, pantallas idénticas, suites PASS) C1, C2, C3, C6, IK1, CA,
C5, C5b y E1. **LIKELY** (recuento estático de un modelo que coincidió con la medida en G1)
S y C4. **SPECULATIVE** NA.

Anclas en `54f81e3`: C1 `src/ui_render.asm:197-200`; C2 `:168-185`, `:208-209`, `:293-294`,
`:314-321`; C3 `:147-156`, `:204-211`; C6 `:71-76`, `:92-97`; IK1 `:469-484`; C5 `:223-242`,
`:255-274`; C5b `:302-310`; NA y C4 `:279-289`; CA `src/ui.c:1087-1091`; S `src/ui.c:9-54`;
E1 `src/ui.c:1218-1255`.

**G1 = C1+C2+C3+C6+IK1** (solo `src/ui_render.asm`), medido:

| | G1-glyph-c1c2c3c6-ik1 | G2-glyph-g1-plus-unroll |
|---|---:|---:|
| residente (B) | -23 | +69 |
| margen a pila (B) | 2304 | 2212 |
| suites | PASS | PASS |
| `chat_older` 112.514 | 112.470 (−0,0 %) | 112.429 (−0,1 %) |
| `chat_newer` 113.779 | 113.735 (−0,0 %) | 113.694 (−0,1 %) |
| `chat_receive` 202.895 | 200.974 (−0,9 %) | 199.359 (−1,7 %) |
| `draft_letter` 30.133 | 29.950 (−0,6 %) | 29.797 (−1,1 %) |
| `contacts_scroll_down` 71.033 | 70.708 (−0,5 %) | 70.457 (−0,8 %) |
| `theme_2` 149.032 | 148.471 (−0,4 %) | 148.471 (−0,4 %) |
| `theme_3` 154.729 | 154.168 (−0,4 %) | 154.168 (−0,4 %) |
| `theme_4` 147.460 | 146.899 (−0,4 %) | 146.899 (−0,4 %) |
| `theme_1` 155.198 | 154.637 (−0,4 %) | 154.637 (−0,4 %) |
| `glyph_col_4` 767 | 690 (-10.0 %) | 649 (-15.4 %) |
| `glyph_col_5` 760 | 683 (-10.1 %) | 642 (-15.5 %) |
| `receive_full_row` 202.042 | 199.940 (−1,0 %) | 198.426 (−1,8 %) |
| `receive_3_rows` 353.633 | 345.583 (−2,3 %) | 336.588 (−4,8 %) |
| `send_enter` 126.240 | 125.376 (−0,7 %) | 124.152 (−1,7 %) |
| `ack_marker` 17.862 | 17.818 (−0,2 %) | 17.777 (−0,5 %) |
| `repaint_all` 1.236.355 | 1.191.979 (−3,6 %) | 1.135.275 (−8,2 %) |
| `room_switch_to_0` 608.652 | 580.986 (−4,5 %) | 558.534 (−8,2 %) |
| `room_switch_to_1` 572.668 | 550.823 (−3,8 %) | 522.525 (−8,8 %) |
| `older_distinct` 112.372 | 111.593 (−0,7 %) | 108.711 (−3,3 %) |
| `newer_distinct` 123.863 | 121.742 (−1,7 %) | 120.299 (−2,9 %) |
| `glyph_hit_col_4` 767 | 690 (-10.0 %) | 649 (-15.4 %) |
| `glyph_miss_col_4` 1.014 | 970 (−4,3 %) | 929 (−8,4 %) |
| `glyph_hit_col_5` 760 | 683 (-10.1 %) | 642 (-15.5 %) |
| `glyph_miss_col_5` 1.007 | 963 (−4,4 %) | 922 (−8,4 %) |
| `space_hit_col_4` 549 | 524 (-4.6 %) | 412 (-25.0 %) |
| `space_miss_col_4` 796 | 804 (+1.0 %) | 692 (-13.1 %) |
| `space_hit_col_5` 547 | 522 (-4.6 %) | 410 (-25.0 %) |
| `space_miss_col_5` 794 | 802 (+1.0 %) | 690 (-13.1 %) |

La suma estática de G1 (6 + 27 + 44 = 77 T por glifo) coincide con lo medido (767 → 690).
G2 añade C5 + C5b sobre G1: +92 B para −41 T por glifo y −112 T por espacio.

Diff de G1 contra la línea base (`G1-glyph-c1c2c3c6-ik1.patch`):

```diff
diff --git a/src/ui_render.asm b/src/ui_render.asm
index 47c375b..f2cc34d 100644
--- a/src/ui_render.asm
+++ b/src/ui_render.asm
@@ -68,12 +68,13 @@ _v40_editor_char:
     bit 7,l
     jp z,_print_str64_char
     res 7,l
-    call _print_str64_char
-    call p64_get_scr_base
-    call dbc_add_col
+    call _print_str64_char      ; leaves L = the cell's byte offset
+    ld a,(cache_scr_base + 1)
+    ld h,a
+    ld a,(_g_ps64_col)
+    rra
     ld c,0xE0
-    bit 0,b
-    jr z,editor_cursor
+    jr nc,editor_cursor
     ld c,0x0E
 editor_cursor:
     inc h
@@ -89,12 +90,13 @@ editor_cursor_scan:
 ; Clock/status use the same BOWL glyph, one scanline higher than body text.
 ; Move only this half-cell so an adjacent character can be updated independently.
 _v40_clock_char:
-    call _print_str64_char
-    call p64_get_scr_base
-    call dbc_add_col
+    call _print_str64_char      ; leaves L = the cell's byte offset
+    ld a,(cache_scr_base + 1)
+    ld h,a
+    ld a,(_g_ps64_col)
+    rra
     ld c,0xf0
-    bit 0,b
-    jr z,v40_clock_move
+    jr nc,v40_clock_move
     ld c,0x0f
 v40_clock_move:
     ld b,7
@@ -143,18 +145,6 @@ _compute_attr_base:
     add hl, de
     ret

-; A=ASCII32..127, HL=three packed row pairs. Clobbers BC, preserves DE/IX/IY.
-packed_glyph_addr:
-    ld l, a
-    ld h, 0
-    ld c, l
-    ld b, h
-    add hl, hl
-    add hl, bc
-    ld bc, font64_packed - 96
-    add hl, bc
-    ret
-
 ; =============================================================================
 ; 64-COLUMN PRINTING
 ; =============================================================================
@@ -171,6 +161,14 @@ p64_get_scr_base:
     cp (hl)
     jr nz, p64_scr_miss
     ld hl, (cache_scr_base)
+; HL += col/2 and B = col, for the caller's parity test.
+dbc_add_col:
+    ld a, (_g_ps64_col)
+    ld b, a
+    srl a
+    ; screen row base L is a multiple of 32; col/2 0..31 never carries into H
+    add a, l
+    ld l, a
     ret
 p64_scr_miss:
     ld (hl), a             ; A = g_ps64_y, HL = &cache_row_y
@@ -179,10 +177,12 @@ p64_scr_miss:
     ld (cache_scr_base), hl
     ld a, b
     push hl                ; Guardar screen base
+    push de                ; the glyph pointer
     call _compute_attr_base
     ld (cache_atr_base), hl
+    pop de
     pop hl                 ; Devolver screen base
-    ret
+    jr dbc_add_col

 ; -----------------------------------------------------------------------------
 ; void print_str64_char(uint8_t ch) __z88dk_fastcall
@@ -195,20 +195,24 @@ _print_str64_char:
     ; Validate character. Space/control/high bytes use direct clear path.
     ld a, l
     cp 33
-    jp c, p64_space_path
+    jr c, p64_space_path
     cp 130                  ; 128..129: chat-mark triangles after the font
-    jp nc, p64_space_path
+    jr nc, p64_space_path

 p64_not_space:
-    ; Locate the packed glyph (3 bytes = 6 scanlines).
-    call packed_glyph_addr  ; Input: A = char, Output: HL = packed glyph
-    push hl                 ; Save the packed font pointer
-
-    ; Obtener screen base (cache o lookup)
-    call p64_get_scr_base   ; HL = screen row base
-    call dbc_add_col        ; HL += col/2, B = col (for parity)
+    ; Locate the packed glyph (3 bytes = 6 scanlines) in DE.
+    ld l, a
+    ld h, 0
+    ld e, l
+    ld d, h
+    add hl, hl
+    add hl, de
+    ld de, font64_packed - 96
+    add hl, de
+    ex de, hl

-    pop de                  ; DE = packed font pointer
+    ; Screen base (cache or lookup) plus col/2; B = col (for parity)
+    call p64_get_scr_base

     ; Decidir lado izquierdo o derecho
     bit 0, b
@@ -290,8 +294,7 @@ p64_set_attr:

 p64_space_path:
     ; Obtener screen base (cache o lookup)
-    call p64_get_scr_base   ; HL = screen row base
-    call dbc_add_col        ; HL += col/2, B = col (for parity)
+    call p64_get_scr_base   ; HL = screen byte, B = col (for parity)

     ; Space clear (8 scanlines): C = nibble preserve mask
     ; Even col (bit0=0) -> AND 0x0F ; odd col (bit0=1) -> AND 0xF0
@@ -309,17 +312,6 @@ p64_clear_scan:
     djnz p64_clear_scan
     jr p64_set_attr

-; Shared: HL += col/2, and B = col (for parity test by caller).
-; Caller _print_str64_char needs B = col for `bit 0, b`.
-dbc_add_col:
-    ld a, (_g_ps64_col)
-    ld b, a
-    srl a
-    ; screen row base L is a multiple of 32; col/2 0..31 never carries into H
-    add a, l
-    ld l, a
-    ret
-
 ; =============================================================================
 ; IKKLE-4 FONT DATA (nibble-packed, 128 bytes, uppercase only)
 ; =============================================================================
@@ -467,20 +459,12 @@ id_char_loop:
     ld b, a                     ; B = physical x byte

     ld a, (hl)
-    cp 32
-    jr c, id_set_attr_space
-    cp 132
-    jr nc, id_set_attr_space
-    cp 128
-    jr nc, id_arrow
-    cp 96
-    jr c, id_no_fold
-    sub 32                      ; lowercase -> uppercase
-id_no_fold:
     sub 32
-    jr id_glyph
-id_arrow:
-    sub 64
+    cp 100                      ; below 32 or above 131: no glyph
+    jr nc, id_set_attr_space
+    cp 64
+    jr c, id_glyph
+    sub 32                      ; lowercase folds to uppercase; 128..131 are the arrows
 id_glyph:
     add a, a
     ld e, a
```

G2 completo está en `G2-glyph-g1-plus-unroll.patch`. Sobre G1 cambia `ld b,3 … djnz` por
`REPT 3 … ENDR` en los dos bucles de pares, mueve `p64_space_path` delante de la entrada
(para conservar los `jr` de C1) y lo desenrolla con `REPT 7` más un último scan sin `inc h`.

CA (sobre L1, `CA-over-L1.patch`):

```diff
diff --git a/src/ui.c b/src/ui.c
index d413270..91d871f 100644
--- a/src/ui.c
+++ b/src/ui.c
@@ -1061,12 +1061,55 @@ static uint8_t format_chat(const char *line, const char *name, const char *cache
     __endasm;
 }

+/* Attribute cells 1..21 of a chat row: `cells` of the prefix colour, then the body colour.
+   Writes only the cells that change. */
+static void chat_attrs(uint8_t row, uint8_t cells, uint8_t prefix_attr, uint8_t attr) __naked __z88dk_callee
+{
+    (void)row; (void)cells; (void)prefix_attr; (void)attr;
+    __asm
+        pop hl
+        pop bc                  ; C = row, B = prefix cells
+        pop de                  ; E = prefix colour, D = body colour
+        push hl
+        ld a,c
+        rrca
+        rrca
+        rrca
+        ld l,a
+        and 3
+        or 0x58
+        ld h,a
+        ld a,l
+        and 0xE0
+        inc a
+        ld l,a                  ; HL = 0x5801 + row * 32
+        ld a,21
+        sub b
+        ld c,a                  ; body cells
+        ld a,e
+        call ca_run
+        ld b,c
+        ld a,d
+    ca_run:
+        inc b
+        jr ca_next
+    ca_cell:
+        cp (hl)
+        jr z,ca_same
+        ld (hl),a
+    ca_same:
+        inc l
+    ca_next:
+        djnz ca_cell
+        ret
+    __endasm;
+}
+
 void ui_chat_row(uint8_t index, const char *row_text) __z88dk_callee
 {
     const char *line, *name = ROW_SELF;
     char *cache;
-    uint8_t kind, body, attr, prefix_attr, col, row, cells;
-    uint8_t *attrs;
+    uint8_t kind, body, attr, prefix_attr, row, cells;
     if (index >= CHAT_ROWS) return;
     line = view_text(row_text);
     kind = line[0];
@@ -1079,11 +1122,7 @@ void ui_chat_row(uint8_t index, const char *row_text) __z88dk_callee
         attr = palette->ink[kind == ROW_OUT_NEXT || (cells && kind != ROW_IN_FIRST) ? 6 : 7];
         prefix_attr = palette->ink[kind == ROW_IN_FIRST ? 5 : 3];
         chat_line(chat_text, cache, row);
-        attrs = (uint8_t *)(0x5801u + (uint16_t)row * 32u);
-        for (col = 0; col < 21; ++col, ++attrs) {
-            uint8_t desired = col < cells ? prefix_attr : attr;
-            if (*attrs != desired) *attrs = desired;
-        }
+        chat_attrs(row, cells, prefix_attr, attr);
         cache[41] = body;
         cache[42] = kind;
     }
```

### 2.3 E1: barrido del editor (hallazgo colateral)

Tras insertar un carácter, `paint_input` recorre las celdas desde el cursor hasta la 118
aunque el texto acabe mucho antes: 23,1k de los 30,1k T de `draft_letter`. E1 acota el fin
en la celda del texto más largo (el dibujado o el nuevo) más la del cursor. Cuando cambian
la ventana o el corte de palabra sigue el barrido completo (`ei_all`), que es también el
camino tras invalidar la caché: `ui_render(UI_ALL)` pone `input_break = 0`
(`src/ui.c:1409`) y `ui_init` también (`src/ui.c:1448`).

| | E1-editor-scan-bound |
|---|---:|
| residente (B) | +17 |
| margen a pila (B) | 2264 |
| suites | PASS |
| `draft_letter` 30.133 | 8.823 (−70,7 %) |
| `send_enter` 126.240 | 105.683 (−16,3 %) |
| `repaint_all` 1.236.355 | 1.236.394 (+0,0 %) |
| `room_switch_to_0` 608.652 | 587.155 (−3,5 %) |
| `room_switch_to_1` 572.668 | 551.171 (−3,8 %) |

```diff
diff --git a/src/ui.c b/src/ui.c
index 10c1798..aa90b09 100644
--- a/src/ui.c
+++ b/src/ui.c
@@ -1218,8 +1218,14 @@ static void paint_input(const char *draft, uint8_t length, uint8_t cursor) __nak
     ei_viewport:
         push hl
         pop ix                  ; first visible byte of the draft
+        ld hl,_input_length
+        ld a,(hl)
+        ld (hl),c
+        cp c
+        jr nc,ei_reach
         ld a,c
-        ld (_input_length),a
+    ei_reach:
+        ex af,af'               ; the longer of the drawn and the new text
         ld a,(_input_caret)
         bit 7,a
         jr nz,ei_hidden
@@ -1250,7 +1256,14 @@ static void paint_input(const char *draft, uint8_t length, uint8_t cursor) __nak
         jr ei_end
     ei_all:
         ld c,0
+        jr ei_whole
     ei_end:
+        ex af,af'               ; nothing changes past the longer text and its caret
+        call ei_cell_index
+        inc a
+        cp 118
+        jr c,ei_bounds
+    ei_whole:
         ld a,118
     ei_bounds:
         ld b,a                  ; exclusive end
```

Riesgo: usa `ex af,af'` como temporal dentro de `paint_input` (documentado; ningún código
llamado en ese tramo toca AF'). Las inserciones de `test_ui.py` ("draft N"), borrado,
movimiento de cursor y cambio de borrador pasan.

### 2.4 Veredicto

El renderer por carácter ya está por delante de upstream; no hay nada que portar. **Aplicar
G1** (ahorra bytes y ciclos). **Aplicar CA** junto con L1. C5/C5b quedan como opción si se
quiere gastar 92 B en lobby, estado y editor. S, NA y C4: no.

## 3. Scroll de panel

Rutinas: `_scroll_main_zone`, `_scroll_lobby_pixels`, `scroll_panel`, `scroll_attributes`
y la marca de scroll del commit `54f81e3`.

### 3.1 Diferencias con SpecTalkZX

| Aspecto | OuijaZX | SpecTalkZX | Resultado |
|---|---|---|---|
| Copia de un scanline | `push bc/hl/de`, `ld b,0`, `ldir`, tres `pop`, `inc d`, `inc h`, `djnz`: 527 T para 21 B = **25,1 T/B** | `scroll_pane`: `push hl/de`, `REPT 16 ldi`, dos `pop`, `inc h`, `inc d`, `dec ixl`, `jr nz`: 326 T para 16 B = **20,4 T/B** | peor |
| Ancho completo | no existe (el panel ocupa 21 de 32 bytes) | `_scroll_main_zone`: por scanline, tramos contiguos de 128/32/224/32/96 B con `smz_copy16n` (16 LDI + `jp pe`), ≈16,6 T/B | no aplicable |
| Dirección de fila | dos `_compute_screen_base` y tres push/pop: 354 T por fila; admite L > 1 y los dos sentidos | una `pane_row_addr` por fila (≈204 T): la fila origen pasa a ser el siguiente destino; solo sube una fila | peor en T, más general |
| Atributos | `ldir` de 21 celdas por fila: 524 T (25 T/B) | `smz_copy16n`: 21,9 T/B por fila en panel, 16,6 T/B en el tramo de 512 B | peor |
| Tamaño del bucle de scanline | 16 B | 45 B | OuijaZX más pequeño |
| Contador | `djnz` y pila | `IXL` (no documentado) | OuijaZX más limpio |
| Interrupciones / IY | DI todo el tiempo, IY intacto | `di; ld iy,$5C3A; … ei` salvo `_spxn_rom_held`; vuelve con DI | OuijaZX más simple |
| Caché de filas | mueve `chat_cache` con `ldir`/`lddr`: 473 B ≈ 9,9k T | no tiene caché de filas | coste propio de OuijaZX |
| Marca de scroll | bucle de 102 sumas: 10.290 T en el peor caso | no existe | coste propio |

Modelo estático de la línea base: por fila, preparación 287 + 8 × 527 − 5 = 4.211 de
píxeles + 524 de atributos + 67 de cola = 5.089 (lobby 2.443); más el movimiento de la
caché, 10.054 T con L = 1. El modelo reproduce exactamente las cinco medidas:

| Caso | Modelo estático | Medido |
|---|---:|---:|
| chat arriba 1 | 44 + (46 + 11·5.089 − 5 + 10) + 10.054 = 66.128 | 66.128 |
| chat abajo 1 | 44 + 56.064 + 9.991 = 66.099 | 66.099 |
| chat arriba 3 | 44 + 45.852 + 8.296 = 54.192 | 54.192 |
| lobby arriba / abajo | 26.973 / 27.005 | 26.973 / 27.005 |
| peor marca | 76 + 17 + 627 + 8.908 + 36 + 626 = 10.290 | 10.290 |

Reparto de chat arriba 1: `ldir` de bitmap 38.368, sobrecarga por scanline 7.953,
preparación de filas 3.157, atributos 5.764, colas 732, caché 10.054. Tamaños según el mapa:
`_scroll_main_zone` 50 B, `scroll_panel` 73 B, `scroll_attributes` 17 B, marca 90 B.

En total, upstream a ancho completo cuesta ≈86.800 T estáticos (4.608 B a ≈17,4 T/B) y su
panel partido ≈51.800 T; OuijaZX mueve 2.079 B en 56.030 T (26,9 T/B) más la caché. En
tiempo absoluto gana al ancho completo porque mueve menos; por byte pierde frente a ambos.

**¿Se transfiere el tramo contiguo de ancho completo?** No. Upstream encadena filas porque
copia los 32 bytes: dentro de un tercio, el mismo scanline de filas consecutivas es
contiguo. El panel de chat son los bytes 1..21 y el lobby los 24..30; un tramo contiguo
arrastraría el marco y el otro panel. Lo que sí se transfiere: grupos exactos de LDI con
`jp pe` (S1a, S2) y "el origen es el siguiente destino" (S5).

### 3.2 Candidatos, por ganancia por byte

| # | Candidato | Bytes | T estáticos | Medido | Riesgo |
|---|---|---:|---|---|---|
| 1 | **S2 zigzag**: pares de scanlines LDI×7 hacia la derecha y LDD×7 hacia la izquierda, sin guardar ni restaurar punteros | +41 | 399,5 T por scanline (19,0 T/B) | chat −17,2 %, lobby −25,9 % | ninguno; opcodes documentados |
| 2 | **S4 marca por multiplicación y división** (102·top en 16 bits, división 16/8 de ocho pasos) | +30 | peor caso ≈2,0k | 10.290 → 2.013 T; `chat_older` −7.356 | ninguno; cambia la ventana de tiempo de `tools/test_ui.py:763` |
| 3 | **S1a** LDI×7 + `jp pe` en línea, conservando push/pop | +15 | ≈457 T por scanline | −9,3 % | ninguno; superado por S2 |
| 4 | **R caché en anillo**: un byte `chat_top`; el scroll gira el índice y copia solo las L filas entrantes (43 B cada una) en vez de mover 473 B | +37 de ensamblador, +1 de BSS; C sin compilar | −8.510 (arriba 1), −8.434 (abajo 1), −3.942 (arriba 3) | no medido, no ensamblado | toca `ui.c` (1074, 1155-1163), `ui_panels.c` (123-131, 152) y dos comprobaciones de `test_ui.py` (635-637, 1486-1500) que leen la caché en orden lineal; tarea aparte |
| 5 | **A2**: S2 más paso de fila por suma/resta de 32 con acarreo de tercio (sin `_compute_screen_base`), atributos con el grupo LDI×7 y fin de fila por `bit 1,h`/`bit 2,h` | +104 | chat 52.012 / 52.056 / 42.680; lobby 17.807 / 17.912 | **52.012** / 52.072 / 42.680; lobby 17.807 / 17.928 (−21,3 % y −34 %) | destruye AF' (ancho en A'); nada residente lo mantiene vivo hoy. Sobre S2 son +63 B para −2.731 T: 43 T/B |
| 6 | **C8** copia de la caché en grupos de 8 LDI/LDD (alternativa a R, excluyentes) | +48 | −1.720 / −1.770 / −1.368 | no medido | ninguno |
| 7 | **A1b** dos pares de scanlines desenrollados | +40 | −770 por scroll | no medido | ninguno; 19 T/B |
| 8 | Desenrollado completo del chat (21 LDI + 21 LDD) | ≈ +330 | ≈ −4,1k | no medido | 12 T/B; no |
| 9 | **Copia por SP** (`pop`/`push`): **rechazada** | — | 21 B por scanline son 10 pares y medio: más de los 8 pares de registros, dos cargas de SP por scanline y un byte suelto; con operandos automodificados ≈18 T/B, sin ventaja sobre el zigzag (≈18,6 T/B) | no medido | **`sp_abuse`**, **`smc`**, **`interrupt_windows`**: una NMI (botón Magic) empuja PC bajo SP y escribe en celdas de pantalla o en la caché; las pruebas llaman con IFF1 = 1, haría falta DI interno. Alternativa limpia: S2 o A2 |

| | S1a-ldi7-inline | S2-zigzag | S9-A2-row-step-zigzag | S4-mark-divide |
|---|---:|---:|---:|---:|
| residente (B) | +15 | +41 | +104 | +30 |
| margen a pila (B) | 2266 | 2240 | 2177 | 2251 |
| suites | - | PASS | PASS | FAIL/PASS |
| `chat_older` 112.514 | 106.354 (−5,5 %) | 101.129 (−10,1 %) | 98.487 (−12,5 %) | 105.158 (−6,5 %) |
| `chat_newer` 113.779 | 107.619 (−5,4 %) | 102.394 (−10,0 %) | 99.663 (−12,4 %) | 105.496 (−7,3 %) |
| `chat_receive` 202.895 | 196.735 (−3,0 %) | 191.510 (−5,6 %) | 188.779 (−7,0 %) | = |
| `contacts_scroll_down` 71.033 | 69.273 (−2,5 %) | 64.048 (−9,8 %) | 61.867 (−12,9 %) | = |
| `theme_2` 149.032 | = | 149.031 (−0,0 %) | 149.031 (−0,0 %) | 149.031 (−0,0 %) |
| `theme_3` 154.729 | = | 154.728 (−0,0 %) | 154.728 (−0,0 %) | 154.728 (−0,0 %) |
| `theme_4` 147.460 | = | 147.459 (−0,0 %) | 147.459 (−0,0 %) | 147.459 (−0,0 %) |
| `theme_1` 155.198 | = | 155.197 (−0,0 %) | 155.197 (−0,0 %) | 155.197 (−0,0 %) |
| `receive_full_row` 202.042 | 195.882 (−3,0 %) | 190.657 (−5,6 %) | 187.926 (−7,0 %) | = |
| `receive_3_rows` 353.633 | 349.153 (−1,3 %) | 345.353 (−2,3 %) | 343.413 (−2,9 %) | = |
| `send_enter` 126.240 | 120.080 (−4,9 %) | 114.855 (−9,0 %) | 112.124 (−11,2 %) | = |
| `older_distinct` 112.372 | 106.212 (−5,5 %) | 100.987 (−10,1 %) | 98.345 (−12,5 %) | 105.179 (−6,4 %) |
| `newer_distinct` 123.863 | 117.703 (−5,0 %) | 112.478 (−9,2 %) | 109.747 (−11,4 %) | 116.308 (−6,1 %) |
| `smz_up_1` 66.128 | 59.968 (−9,3 %) | 54.743 (−17,2 %) | 52.012 (−21,3 %) | = |
| `smz_up_3` 54.192 | 49.152 (−9,3 %) | 44.877 (−17,2 %) | 42.680 (−21,2 %) | = |
| `smz_down_1` 66.099 | 59.939 (−9,3 %) | 54.714 (−17,2 %) | 52.072 (−21,2 %) | = |
| `lobby_up` 26.973 | 25.213 (−6,5 %) | 19.988 (−25,9 %) | 17.807 (−34,0 %) | = |
| `lobby_down` 27.005 | 25.245 (−6,5 %) | 20.020 (−25,9 %) | 17.928 (−33,6 %) | = |

Confianza: **PROVEN** S1a, S2, A2 y S4 (medidos; S1a sin suites). **LIKELY** C8 y A1b
(recuento estático del mismo modelo que predijo A2 al T). **SPECULATIVE** R (sin ensamblar,
toca C y pruebas), el desenrollado completo y la copia por SP.

Anclas en `54f81e3`: S1a, S2 y A2 `src/ui_render.asm:607-662` y `:667-681`; S4 `:701-720`;
R y C8 `:565-593`, más `src/ui.c:1074`, `:1155-1163` y `src/ui_panels.c:123-131`, `:152`.

Nota: la celda de suites de S4 dice FAIL/PASS porque la primera pasada falló solo en la
ventana de tiempo `9_000 < worst < 10_500`; con el límite ajustado dentro del propio parche
(`1_500 < worst < 2_100`) pasa, con las 6.902 posiciones de la marca iguales al píxel.

S2 (`S2-zigzag.patch`):

```diff
diff --git a/src/ui_render.asm b/src/ui_render.asm
index 47c375b..3928a06 100644
--- a/src/ui_render.asm
+++ b/src/ui_render.asm
@@ -619,36 +619,27 @@ sp_row_loop:
     push bc                     ; row_count, row_delta
     push de                     ; col, width
     push af                     ; dest_row
+    add a, c
     call _compute_screen_base
     ld a, l
     or d
     ld l, a
     pop af
-    push hl                     ; dest ptr
     push af                     ; dest_row
-    add a, c
+    push hl                     ; src ptr
     call _compute_screen_base
     ld a, l
     or d
-    ld l, a                     ; HL = src ptr
-    ld c, e                     ; C = width
-    pop af                      ; dest_row
-    pop de                      ; DE = dest ptr
-    push af                     ; dest_row
-    ld b, 8
-sp_scanline_loop:
-    push bc
-    push hl
-    push de
-    ld b, 0
-    ldir
-    pop de
-    pop hl
-    pop bc
-    inc d
-    inc h
-    djnz sp_scanline_loop
+    ld l, a
+    ld a, e                     ; A = width for the whole row
+    ex de, hl                   ; DE = dest ptr
+    pop hl                      ; HL = src ptr
     ld b, 0
+    call sp_scan_pair
+    call sp_scan_pair
+    call sp_scan_pair
+    call sp_scan_pair
+    ld c, a
     call scroll_attributes
     pop af
     pop de
@@ -661,6 +652,31 @@ sp_next:
     djnz sp_row_loop
     ret

+; Two scanlines, the first left to right and the second right to left, so neither pointer is
+; saved or reloaded. A = width, a multiple of 7; B = 0. HL and DE end two scanlines below.
+sp_scan_pair:
+    ld c, a
+sp_scan_right:
+    REPT 7
+    ldi
+    ENDR
+    jp pe, sp_scan_right
+    inc h
+    inc d
+    dec l
+    dec e
+    ld c, a
+sp_scan_left:
+    REPT 7
+    ldd
+    ENDR
+    jp pe, sp_scan_left
+    inc h
+    inc d
+    inc l
+    inc e
+    ret
+

 ; After the eighth scanline H/D are $48, $50 or $58. Map to attribute pages $58..$5A.
 ; HL = source, DE = destination, BC = panel width in cells.
```

S4 (`S4-mark-divide.patch`):

```diff
diff --git a/src/ui_render.asm b/src/ui_render.asm
index 47c375b..928d983 100644
--- a/src/ui_render.asm
+++ b/src/ui_render.asm
@@ -701,19 +701,46 @@ _scroll_mark_chat:
     inc hl
     sub (hl)
     ld d, a                     ; top = last top - scroll
-    call mark_off               ; the mark showing, if any; keeps DE, leaves BC = 0
-    ld hl, 0x4196               ; x = 181, y = 33
-    ld b, 102                   ; 102 * D / E in 102 additions, one scanline a carry
-mark_step:
-    ld a, c
-    add a, d
-    cp e
-    jr c, mark_keep
+    call mark_off               ; the mark showing, if any; keeps DE
+    ld l, d
+    ld h, 0
+    ld b, h
+    ld c, l
+    add hl, hl
+    add hl, bc
+    add hl, hl                  ; 6 * top
+    ld b, h
+    ld c, l
+    add hl, hl
+    add hl, hl
+    add hl, hl
+    add hl, hl
+    add hl, bc                  ; 102 * top <= 12954
+    ld b, 8                     ; L = HL / E in eight steps: H < E because top <= last
+mark_divide:
+    add hl, hl
+    ld a, h
     sub e
-mark_keep:
+    jr c, mark_less
+    ld h, a
+    inc l
+mark_less:
+    djnz mark_divide
+    ld a, l
+    add a, 33                   ; y0 = 33..135
     ld c, a
-    call nc, mark_down
-    djnz mark_step
+    rrca
+    rrca
+    rrca
+    and 31
+    call _compute_screen_base   ; keeps BC
+    ld a, c
+    and 7
+    or h
+    ld h, a
+    ld a, l
+    or 22                       ; x = 181 is in byte 22
+    ld l, a
     ld (mark_at), hl
     ld a, 45
     ld (mark_ticks), a
diff --git a/tools/test_ui.py b/tools/test_ui.py
index e127ca6..dfbb9a2 100644
--- a/tools/test_ui.py
+++ b/tools/test_ui.py
@@ -760,7 +760,7 @@ def scroll_mark_test():
             places += 1
             assert lines(m) == dotted(whole, top, last), ("place", top, last)
     frames(m, 45)
-    assert lines(m) == whole and 9_000 < worst < 10_500, worst
+    assert lines(m) == whole and 1_500 < worst < 2_100, worst
     print(f"PASS: scroll mark, {places} places to the pixel, worst scroll {worst} T")
```

S1a (`S1a-ldi7-inline.patch`):

```diff
diff --git a/src/ui_render.asm b/src/ui_render.asm
index 47c375b..23853c0 100644
--- a/src/ui_render.asm
+++ b/src/ui_render.asm
@@ -641,7 +641,11 @@ sp_scanline_loop:
     push hl
     push de
     ld b, 0
-    ldir
+sp_ldi7:
+    REPT 7                      ; both widths, 21 and 7, are multiples of 7
+    ldi
+    ENDR
+    jp pe, sp_ldi7
     pop de
     pop hl
     pop bc
```

A2 (`S9-A2-row-step-zigzag.patch`). El código del subagente necesitó un arreglo para
ensamblar: el segundo `djnz sp_row_loop` quedaba fuera de rango y pasó a `dec b / jp nz`
(+2 B, +1 T por fila al bajar). La predicción estática del subagente (52.012 T) coincide
con la medida:

```diff
diff --git a/src/ui_render.asm b/src/ui_render.asm
index 47c375b..b1a6db5 100644
--- a/src/ui_render.asm
+++ b/src/ui_render.asm
@@ -605,66 +605,68 @@ _scroll_lobby_pixels:
 slp_down:
     ld de, (24 << 8) | 7        ; D = col 24, E = width 7
 scroll_panel:
-    ld c, l                     ; source = destination + L
-    ld a, CHAT_CACHE_ROWS
-    sub l
-    ld b, a                     ; 12 - L rows move
+    ld a, e
+    ex af, af'                  ; A' = width, 7 or 21: whole groups of seven bytes
     ld a, l
     or a
-    ld a, 5
-    jr nz, sp_row_loop
-    ld bc, ((CHAT_CACHE_ROWS - 1) << 8) | 255           ; 11 rows; source = destination - 1
-    ld a, 5 + CHAT_CACHE_ROWS - 1
-sp_row_loop:
-    push bc                     ; row_count, row_delta
-    push de                     ; col, width
-    push af                     ; dest_row
-    call _compute_screen_base
+    jr z, sp_down
+    ld c, l                     ; up: source = destination + L
+    add a, 5
+    call _compute_screen_base   ; source: row 5 + L; keeps BC, DE
     ld a, l
     or d
     ld l, a
-    pop af
-    push hl                     ; dest ptr
-    push af                     ; dest_row
-    add a, c
-    call _compute_screen_base
-    ld a, l
-    or d
-    ld l, a                     ; HL = src ptr
-    ld c, e                     ; C = width
-    pop af                      ; dest_row
-    pop de                      ; DE = dest ptr
-    push af                     ; dest_row
-    ld b, 8
-sp_scanline_loop:
-    push bc
-    push hl
-    push de
+    ld a, d
+    or 0xA0
+    ld e, a
+    ld d, 0x40                  ; destination: row 5
+    ld a, CHAT_CACHE_ROWS
+    sub c
+    ld b, a                     ; 12 - L rows move
+    jr sp_row_loop
+sp_down:
+    ld a, d
+    or 0xE0
+    ld l, a
+    ld h, 0x48                  ; source: row 15
+    ld e, d
+    ld d, 0x50                  ; destination: row 16
+    ld bc, ((CHAT_CACHE_ROWS - 1) << 8) | 255   ; 11 rows; C bit 7: down
+sp_row_loop:
+    push bc                     ; row_count, row_delta
+    ex af, af'                  ; A = width
     ld b, 0
-    ldir
-    pop de
-    pop hl
-    pop bc
+; Zig-zag: even scanlines forward, odd ones back; each next scanline is one INC/DEC away.
+sp_scan_pair:
+    ld c, a
+sp_forward:
+    REPT 7
+    ldi
+    ENDR
+    jp pe, sp_forward           ; P/V = BC != 0
+    inc h
     inc d
+    dec l
+    dec e
+    ld c, a
+sp_back:
+    REPT 7
+    ldd
+    ENDR
+    jp pe, sp_back
     inc h
-    djnz sp_scanline_loop
-    ld b, 0
-    call scroll_attributes
-    pop af
-    pop de
-    pop bc
-    inc a                       ; next destination: up
-    bit 7, c
-    jr z, sp_next
-    sub 2                       ; down
-sp_next:
-    djnz sp_row_loop
-    ret
-
-
+    inc d
+    inc l
+    inc e
+    bit 1, h
+    jr nz, sp_scan_pair         ; scanlines 2 and 6 next
+    bit 2, h
+    jr nz, sp_scan_pair         ; scanline 4 next
 ; After the eighth scanline H/D are $48, $50 or $58. Map to attribute pages $58..$5A.
-; HL = source, DE = destination, BC = panel width in cells.
-scroll_attributes:
+    ld c, a
+    ex af, af'                  ; A' = width
+    push hl
+    push de
     ld a, h
     rrca
     rrca
@@ -677,7 +679,58 @@ scroll_attributes:
     rrca
     add a, 0x4F
     ld d, a
-    ldir
+sp_attributes:
+    REPT 7
+    ldi
+    ENDR
+    jp pe, sp_attributes
+    pop de
+    pop hl
+    pop bc
+    bit 7, c
+    jr nz, sp_step_down
+    ld a, l                     ; next row down the screen; a carry crossed a third
+    add a, 32
+    ld l, a
+    jr c, sp_src_up
+    ld a, h
+    sub 8
+    ld h, a
+sp_src_up:
+    ld a, e
+    add a, 32
+    ld e, a
+    jr c, sp_dst_up
+    ld a, d
+    sub 8
+    ld d, a
+sp_dst_up:
+    djnz sp_row_loop
+    ld a, 17
+    sub c                       ; one past the last destination row: 17 - L
+    ret
+sp_step_down:
+    ld a, l                     ; next row up the screen; a borrow crossed a third
+    sub 32
+    ld l, a
+    ld a, h
+    jr nc, sp_src_down
+    sub 8
+sp_src_down:
+    sub 8
+    ld h, a
+    ld a, e
+    sub 32
+    ld e, a
+    ld a, d
+    jr nc, sp_dst_down
+    sub 8
+sp_dst_down:
+    sub 8
+    ld d, a
+    dec b
+    jp nz, sp_row_loop          ; out of DJNZ range
+    ld a, 5                     ; one past the last destination row going up
     ret

 ; Scroll mark (user decisions 2026-12-07). While the user scrolls the chat, four black dots
```

R, sin ensamblar, está en `R-ring-cache.candidate.asm` con la lista de usuarios que hay
que cambiar. La vista lógica tras el scroll es `rows[L:] + rows[12-L:]` al subir y
`rows[:1] + rows[:-1]` al bajar, la misma que exige `test_ui.py:636`; es una derivación,
no una ejecución.

### 3.3 Qué queda después de S2 + S4

`smz_up_1` 54.743 T: 4 pares × 799 = 3.196 T de píxeles por fila, 524 de atributos y ≈355
de preparación y cola; × 11 filas ≈ 44,8k, más 10,1k de mover la caché. El movimiento de la
caché pasa a ser el 18 % del núcleo: R es el siguiente paso con sentido (−8,5k por +37 B).
A2 recorta la preparación y los atributos (−2,7k) a 43 T/B. Apilado estático en el peor
caso: A2 + R + S4 dejaría el paso de scroll en ≈81k T; con S2 en lugar de A2, ≈83k T.

### 3.4 Veredicto

**Aplicar S2 y S4.** S2 deja la copia en 19,0 T/B, por debajo de los 20,4 T/B de upstream,
sin instrucciones no documentadas ni trucos de pila. A2 es la versión máxima medida
(−21,3 % en chat, −34 % en lobby) si se aceptan 63 B más y el uso de AF'. R como tarea
aparte: es el mayor ahorro que queda (−8,5k por paso) y el único que toca C y pruebas. La
copia por SP queda rechazada: con 21 bytes por scanline no gana al zigzag y expone la
pantalla a una NMI.

## 4. Renderer de línea completa

### 4.1 Respuestas

Comprobado por mí con búsquedas directas: el único `ei` de `src/` (`.asm`, `.c`, `.h`) es
`src/frame.asm:10`; `--reserve-regs-iy` está en `C:/z88dk/lib/config/zx.cfg:27`;
`build/sdk/spxn_rom.h:89-94` declara `spxn_rom_held` solo bajo `#ifdef SPXN_ROM_HELD` y ni
`src/` ni `tools/` lo definen; el código de upstream citado en (c) lo leí
(`40_text_numeric_screen.asm:644-681`, `30_rendering.asm:989-1031`). El resto de (a)–(e)
viene del subagente de la línea completa y no lo volví a derivar (puentes del SDK, Makefile
de upstream, cifras estáticas por par).

**(a) ¿Dónde se habilitan las interrupciones?** El único `ei` de `src/` está en
`frame.asm:10` (`frame_wait_plain`: `push iy / ld iy,$5C3A / ei / halt / di / pop iy`). Los
puentes del SDK y de la ROM envuelven con `push_di`/`pop_ei` y restauran IY. El camino de
dibujo corre siempre con IFF1 = 0; `call()` de las pruebas comprueba SP, IX, IY e IFF. No
verificado: el interior del firmware y su manejador de NMI.

**(b) IY e IYL.** IY está reservado por `zx.cfg:27` (`--reserve-regs-iy`) y solo lo lee el
manejador IM1 de la ROM. Usar IYL obliga a `push iy`/`pop iy` (+29 T, +4 B) y es una
instrucción no documentada. Un `djnz` sobre B' cuesta 13 T frente a 18 T de `dec iyl / jr nz`:
IYL no gana nada aquí.

**(c) Qué hace upstream con Spectranext.** El hilo principal corre con DI.
`_print_line64_fast` hace `push iy` y usa IYL como contador de pares ("safe only under the
mainline DI contract"). `_scroll_main_zone` hace `di; ld iy,$5C3A; … ei` salvo que
`_spxn_rom_held` esté activo, y vuelve con DI. El Makefile de upstream compila con
`-DSPXN_ROM_HELD`; el SDK de OuijaZX no define nada equivalente y no lo necesita, porque
nunca dibuja con interrupciones abiertas.

**(d) Ventana DI más larga y efectos.** El port no crea ninguna ventana nueva: todo el
dibujo ya va con DI. La ventana más larga hoy es una iteración entera del bucle; las peores
medidas son `repaint_all` 1,24M T (17,7 cuadros) y el cambio de sala 609k T (8,7 cuadros).
Con DI, FRAMES cuenta iteraciones del bucle y no cuadros, así que las iteraciones largas
estiran temporizadores, repetición de tecla y sondeo de red. `chat_line` acorta esas
iteraciones (cambio de sala a 4,8 cuadros con el conjunto completo).

**(e) El port.**
- Columna inicial impar: el texto empieza en la columna 3; el byte 1 contiene las columnas
  2 y 3 y la 2 está siempre en blanco (`v40_assets.py:96-99,113-114`; todo escritor del chat
  empieza en columna ≥ 3). La rutina dibuja el byte 1 con un espacio a la izquierda.
- Dos tramos de atributo: la variante B solo toca el bitmap; los atributos siguen en `ui.c`
  (o en `chat_attrs`, candidato CA).
- Coherencia con `chat_cache`: compara por byte (dos caracteres) contra la caché, dibuja el
  byte entero sin leer la pantalla y deja la caché igual al texto. Exige caché == pantalla,
  que es el invariante actual.
- Glifos 33..129: mismo rango y misma fuente (`font64_packed`); fuera de rango, blanco.
- Residente, no overlay: el dibujo del chat corre mientras hay otros overlays cargados y
  `tools/test_layers.py` impide que un overlay llame a otro. `chat_text` entra como
  argumento, sin EXTERN nuevo.
- Cuándo gana: siempre. Modelo estático por byte: glifo/glifo 549 T, blanco/glifo 500,
  glifo/blanco 489, blanco/blanco 227, byte sin cambios 91. El camino actual cuesta 931/924 T
  por carácter cambiado y 78 T por carácter igual. No hay punto de equilibrio.

### 4.2 Por qué no `_print_line64_fast` tal cual

| Aspecto | `_print_line64_fast` (upstream) | `chat_line` variante B |
|---|---|---|
| Diferencial | no: redibuja toda la línea | sí, por byte contra `chat_cache` |
| Coste estático por par | ≈991 T con glifos, ≈365 T en blanco | 549 T con glifos, 227 T en blanco, 91 T sin cambios |
| Registros | IX (puntero de glifo, `ld c,(ix+0)` 19 T) e IYL (no documentado) | juego alternativo (`exx`, `ex af,af'`) y `rrd`; IX e IY intactos |
| Estado propio | `plf_y_val`, `plf_attr_val`, `_plf_start_byte`, `_plf_pair_count` | 0 B de BSS |
| Atributos | relleno de un solo color al final | fuera de la rutina (dos tramos) |
| Tamaño | no medido aquí | 115 B netos medidos (195 B de rutina menos el código C que sustituye) |

### 4.3 Medida de la variante B (L1)

Modelo estático: fila completa típica 35.494 → 11.138 T; peor caso 38.521 → 12.731 T; un
carácter de ACK 4.541 → 2.529 T; 12 filas 425.928 → 133.656 T.

| | L1-chat-line-B |
|---|---:|
| residente (B) | +115 |
| margen a pila (B) | 2166 |
| suites | FAIL/PASS |
| `chat_older` 112.514 | 110.377 (−1,9 %) |
| `chat_newer` 113.779 | 111.642 (−1,9 %) |
| `chat_receive` 202.895 | 185.244 (−8,7 %) |
| `draft_letter` 30.133 | 29.886 (−0,8 %) |
| `theme_2` 149.032 | 149.031 (−0,0 %) |
| `theme_3` 154.729 | 154.728 (−0,0 %) |
| `theme_4` 147.460 | 147.459 (−0,0 %) |
| `theme_1` 155.198 | 155.197 (−0,0 %) |
| `receive_full_row` 202.042 | 182.833 (−9,5 %) |
| `receive_3_rows` 353.633 | 271.522 (−23,2 %) |
| `send_enter` 126.240 | 119.234 (−5,5 %) |
| `ack_marker` 17.862 | 15.676 (−12,2 %) |
| `repaint_all` 1.236.355 | 941.082 (−23,9 %) |
| `repaint_chat_same` 127.850 | 127.718 (−0,1 %) |
| `room_switch_to_0` 608.652 | 374.687 (−38,4 %) |
| `room_switch_to_1` 572.668 | 343.236 (−40,1 %) |
| `older_distinct` 112.372 | 97.306 (−13,4 %) |
| `newer_distinct` 123.863 | 106.178 (−14,3 %) |

La celda de suites dice FAIL/PASS por un solo límite: `tools/test_ui.py:2330` admite 9
escrituras en VRAM para un ACK y la variante B hace 11. Motivo: en cada uno de los tres
scans superiores escribe primero el byte del glifo derecho y `rrd` deja el valor final, dos
escrituras sobre la misma dirección separadas ≈30 T. Con el límite en 11 (incluido en el
parche) pasa todo, con la pila medida en 130 B (antes 143 B).

Confianza: variante B **PROVEN** (medida). Alternativa sin transitorio **LIKELY** (recuento
estático sobre la mezcla de upstream, no ensamblada). Variante A **SPECULATIVE**. Anclas:
`src/ui.c:1064-1096` (`ui_chat_row`), rutina nueva tras `src/ui_render.asm:321`.

Con `ui_render(UI_ALL)` la caché se rellena con 255 (`src/ui.c:1405`) y el overlay de
paneles invalida sus filas con `0xFF` (`ic_row`, `src/ui_panels.c:123-144`): todos los
bytes difieren y `chat_line` los dibuja enteros, incluido el medio byte de la columna 2.

Riesgos: transitorio de `rrd` (un byte con el glifo derecho sin mezclar durante ≈30 T: si
el haz pasa justo ahí, 8 píxeles de un scanline durante un cuadro); uso del juego alternativo
(nada del proyecto lo usa hoy; documentarlo); redibujado por byte que depende de caché ==
pantalla.

Alternativas junto a B:
- **Sin transitorio** (estático, no medida): glifo izquierdo en IX y byte izquierdo en C, la
  mezcla de upstream (`rrca×4 / xor c / and $0F / xor c`). 136 T por par de scans frente a
  82 T: ≈ +162 T por byte dibujado (fila completa ≈14,5k T en vez de 11,1k), 8 escrituras
  por byte y el límite del ACK se queda en 9. Cuesta `push ix`/`pop ix`.
- **Variante A** (218 B, etiqueta `screen_invariant`): rellena también los atributos y se
  salta los scans 0 y 7. Depende de que esos scans estén siempre a cero; no demostrado.
- Rechazadas: contador en IYL, blitting por SP, tablas de consulta (+194..260 B).

L1 (`L1-chat-line-B.patch`):

```diff
diff --git a/src/ui.c b/src/ui.c
index 10c1798..d413270 100644
--- a/src/ui.c
+++ b/src/ui.c
@@ -1065,7 +1065,7 @@ void ui_chat_row(uint8_t index, const char *row_text) __z88dk_callee
 {
     const char *line, *name = ROW_SELF;
     char *cache;
-    uint8_t kind, body, prefix, attr, prefix_attr, col, row, cells;
+    uint8_t kind, body, attr, prefix_attr, col, row, cells;
     uint8_t *attrs;
     if (index >= CHAT_ROWS) return;
     line = view_text(row_text);
@@ -1078,12 +1078,7 @@ void ui_chat_row(uint8_t index, const char *row_text) __z88dk_callee
         cells = body > 1 ? (body + 1u) >> 1 : 0;
         attr = palette->ink[kind == ROW_OUT_NEXT || (cells && kind != ROW_IN_FIRST) ? 6 : 7];
         prefix_attr = palette->ink[kind == ROW_IN_FIRST ? 5 : 3];
-        prefix = 0;
-        if (cells) {
-            prefix = cells * 2 - 1;
-            changed_text(row, 3, chat_text, prefix, prefix_attr, cache);
-        }
-        changed_text(row, 3 + prefix, chat_text + prefix, 41 - prefix, attr, cache + prefix);
+        chat_line(chat_text, cache, row);
         attrs = (uint8_t *)(0x5801u + (uint16_t)row * 32u);
         for (col = 0; col < 21; ++col, ++attrs) {
             uint8_t desired = col < cells ? prefix_attr : attr;
diff --git a/src/ui_internal.h b/src/ui_internal.h
index 6fd057e..378aa26 100644
--- a/src/ui_internal.h
+++ b/src/ui_internal.h
@@ -9,6 +9,9 @@ extern uint8_t g_ps64_y, g_ps64_col, g_ps64_attr;
 extern char ui_menu_labels[];
 extern char chat_cache[CHAT_ROWS][CHAT_WIDTH + 3];
 void print_str64_char(uint8_t c) __z88dk_fastcall;
+/* Chat text[0..40] in bytes 1..21 of screen row `row`: draws only the bytes whose characters
+   differ from cache and leaves cache equal to text. Bitmap only. */
+void chat_line(const char *text, char *cache, uint8_t row) __z88dk_callee;
 void scroll_lobby_pixels(uint8_t up) __z88dk_fastcall;
 void lobby_heading_rule(uint8_t row, uint8_t halves, uint8_t attr) __z88dk_callee;
 void lobby_count_shift(void);
diff --git a/src/ui_render.asm b/src/ui_render.asm
index 47c375b..3f60b24 100644
--- a/src/ui_render.asm
+++ b/src/ui_render.asm
@@ -320,6 +320,147 @@ dbc_add_col:
     ld l, a
     ret

+; void chat_line(const char *text, char *cache, uint8_t row) __z88dk_callee
+; text[0..40] is drawn at columns 3..43, bytes 1..21 of screen row `row`; column 2, the left
+; half of byte 1, is always blank (v40 frame; every chat writer starts at column 3). A byte is
+; drawn whole, both characters at once with no screen read, only when one of them differs from
+; cache, which then equals text. Bitmap only: ui.c sets the attributes. Uses the alternate set;
+; preserves IX, IY and the interrupt state.
+PUBLIC _chat_line
+_chat_line:
+    pop hl                      ; return
+    exx
+    pop hl                      ; HL' = text
+    pop de                      ; DE' = cache
+    ld b, 21                    ; B' = bytes left
+    exx
+    dec sp
+    pop af                      ; A = row
+    push hl
+    call _compute_screen_base   ; HL = the row's scan 0
+    inc l                       ; byte 1
+    exx
+    ld a, (de)                  ; byte 1 holds text[0] alone
+    cp (hl)
+    jr nz, cl_first
+    inc hl
+    inc de
+    exx
+    inc l
+    exx
+    dec b
+cl_next:                        ; alternate set: HL' text, DE' cache, B' bytes left
+    ld a, (de)
+    cp (hl)
+    jr nz, cl_left_new
+    inc hl
+    inc de
+    ld a, (de)
+    cp (hl)
+    jr nz, cl_right_new
+    inc hl
+    inc de
+    exx
+    inc l                       ; both characters unchanged: skip the byte
+    exx
+    djnz cl_next
+    ret
+cl_first:
+    ld a, ' '                   ; column 2
+    jr cl_have_left
+cl_right_new:
+    dec hl
+    ld a, (hl)                  ; the unchanged left character
+    inc hl
+    jr cl_have_left
+cl_left_new:
+    ld a, (hl)
+    ld (de), a
+    inc hl
+    inc de
+cl_have_left:
+    ex af, af'                  ; A' = left character
+    ld a, (hl)
+    ld (de), a
+    inc hl
+    inc de
+    exx                         ; A = right character, HL = the byte's scan 0
+    sub 33                      ; 33..129 have glyphs; anything else draws blank
+    cp 97
+    jr nc, cl_right_blank
+    push hl
+    ld l, a
+    ld h, 0
+    ld c, l
+    ld b, h
+    add hl, hl
+    add hl, bc
+    ld bc, font64_packed + 3
+    add hl, bc
+    ld b, h
+    ld c, l                     ; BC = right glyph
+    ex af, af'
+    sub 33
+    cp 97
+    jr c, cl_left_glyph
+    ld de, font64_packed        ; the space glyph: three zero bytes
+    pop hl
+    jr cl_write
+cl_right_blank:
+    ex af, af'
+    sub 33
+    cp 97
+    jr nc, cl_blank_byte
+    push hl
+    ld bc, font64_packed
+cl_left_glyph:
+    ld l, a
+    ld h, 0
+    ld e, l
+    ld d, h
+    add hl, hl
+    add hl, de
+    ld de, font64_packed + 3
+    add hl, de
+    ex de, hl                   ; DE = left glyph
+    pop hl
+cl_write:
+    ld (hl), 0                  ; scan 0
+    inc h
+    REPT 3                      ; a glyph byte is [upper:lower] scan nibbles
+    ld a, (bc)                  ; right [UR:LR]
+    ld (hl), a
+    ld a, (de)                  ; left [UL:LL]
+    rrca
+    rrca
+    rrca
+    rrca                        ; [LL:UL]
+    rrd                         ; (hl) = [UL:UR], A = [LL:LR]
+    inc h
+    ld (hl), a
+    inc h
+    inc bc
+    inc de
+    ENDR
+    ld (hl), 0                  ; scan 7
+cl_byte_done:
+    ld a, h
+    sub 7
+    ld h, a
+    inc l
+    exx
+    dec b
+    jp nz, cl_next
+    ret
+cl_blank_byte:
+    xor a
+    REPT 7
+    ld (hl), a
+    inc h
+    ENDR
+    ld (hl), a
+    jr cl_byte_done
+
 ; =============================================================================
 ; IKKLE-4 FONT DATA (nibble-packed, 128 bytes, uppercase only)
 ; =============================================================================
diff --git a/tools/test_ui.py b/tools/test_ui.py
index e127ca6..7577636 100644
--- a/tools/test_ui.py
+++ b/tools/test_ui.py
@@ -2327,7 +2327,7 @@ def main():
     del machine.history_rows[ROWS]; machine.memory[chat_at(machine, 1, COUNT)] = 0
     measured("stale ACK", lambda: (receipt(machine, 1, 1), receipt(machine, 0, 2)), set(), 0)
     reads = machine.history_reads
-    measured("ACK", lambda: receipt(machine, 0, 1), cells(5, 5, 3, 4), 9)
+    measured("ACK", lambda: receipt(machine, 0, 1), cells(5, 5, 3, 4), 11)
     assert machine.history_reads == reads + 1 and history(machine, 0) == [b"+ Hi Ada"]
     reads = machine.history_reads
     measured("incoming", lambda: receive(machine, 0, 1, "Hi Ignacio, still here."), cells(6, 6, 1, 22))
```

### 4.4 Veredicto

**NO** portar `_print_line64_fast` tal cual: no es diferencial, usa IYL e IX y arrastra
estado propio. **SÍ, condicionado**, a `chat_line` variante B, residente: +115 B, 0 B de
BSS, cambio de sala −38..40 %, tres filas recibidas −23 %, fila completa recibida −9,5 %,
ACK −12 %. La condición es aceptar 11 escrituras de VRAM por ACK (el límite de 9 de
`tools/test_ui.py:2330` falla sin cambiarlo) y el transitorio de `rrd`. Si no se aceptan,
la alternativa sin transitorio mantiene 8 escrituras por byte y, según el recuento
estático, la mayor parte de la ganancia; habría que ensamblarla y medirla antes de integrar.

## 5. Recomendación combinada

Orden por ganancia por byte (T ahorrados en su operación principal por byte residente):

| Orden | Candidato | Bytes | Operación principal | Ahorro medido | T por byte |
|---|---|---:|---|---:|---:|
| 1 | G1 (C1+C2+C3+C6+IK1) | −23 | cada glifo | −77 T por glifo; `repaint_all` −44.376 | ahorra bytes |
| 2 | L1 `chat_line` B | +115 | `room_switch_to_0` | −233.965 | 2.034 |
| 3 | E1 barrido del editor | +17 | `draft_letter` | −21.310 | 1.254 |
| 4 | CA atributos (sobre L1) | +26 | `room_switch_to_0` | −15.431 | 593 |
| 5 | S2 zigzag | +41 | `smz_up_1` | −11.385 | 278 |
| 6 | S4 marca | +30 | `chat_older` | −7.356 | 245 |
| 7 | A2 en lugar de S2 (opcional) | +63 sobre S2 | `smz_up_1` | −2.731 sobre S2 | 43 |
| 8 | C5 + C5b (opcional) | +92 | `repaint_all` | −56.704 sobre G1, medido sin L1 | 616 sin L1; no medido con L1, donde el chat deja de usar el núcleo de glifo: por eso va al final |

La métrica de cada fila es la operación medida donde más ahorra. Por evento frecuente el
orden cambia poco: L1 ahorra 19.209 T por fila recibida (167 T/B) y CA 1.239 T por fila
repintada (48 T/B), por debajo de S2 y S4 en un paso de scroll.

Conjunto medido junto (A = L1+G1+S2+S4+E1; B = A + CA):

| | COMBO-A-L1-G1-S2-S4-E1 | COMBO-B-A-plus-CA |
|---|---:|---:|
| residente (B) | +180 | +206 |
| margen a pila (B) | 2101 | 2075 |
| suites | PASS | PASS |
| `chat_older` 112.514 | 91.636 (−18,6 %) | 90.397 (−19,7 %) |
| `chat_newer` 113.779 | 91.974 (−19,2 %) | 90.735 (−20,3 %) |
| `chat_receive` 202.895 | 173.859 (−14,3 %) | 172.620 (−14,9 %) |
| `draft_letter` 30.133 | 8.360 (−72,3 %) | 8.360 (−72,3 %) |
| `contacts_scroll_down` 71.033 | 63.748 (−10,3 %) | 63.748 (−10,3 %) |
| `theme_2` 149.032 | 148.471 (−0,4 %) | 148.472 (−0,4 %) |
| `theme_3` 154.729 | 154.168 (−0,4 %) | 154.169 (−0,4 %) |
| `theme_4` 147.460 | 146.899 (−0,4 %) | 146.900 (−0,4 %) |
| `theme_1` 155.198 | 154.637 (−0,4 %) | 154.638 (−0,4 %) |
| `glyph_col_4` 767 | 690 (-10.0 %) | 690 (-10.0 %) |
| `glyph_col_5` 760 | 683 (-10.1 %) | 683 (-10.1 %) |
| `receive_full_row` 202.042 | 171.448 (−15,1 %) | 170.209 (−15,8 %) |
| `receive_3_rows` 353.633 | 263.242 (−25,6 %) | 257.764 (−27,1 %) |
| `send_enter` 126.240 | 87.028 (−31,1 %) | 85.761 (−32,1 %) |
| `ack_marker` 17.862 | 15.676 (−12,2 %) | 14.493 (−18,9 %) |
| `repaint_all` 1.236.355 | 926.069 (−25,1 %) | 910.719 (−26,3 %) |
| `repaint_chat_same` 127.850 | 127.718 (−0,1 %) | 126.170 (−1,3 %) |
| `room_switch_to_0` 608.652 | 351.722 (−42,2 %) | 336.291 (−44,7 %) |
| `room_switch_to_1` 572.668 | 321.360 (−43,9 %) | 305.591 (−46,6 %) |
| `older_distinct` 112.372 | 78.728 (−29,9 %) | 77.473 (−31,1 %) |
| `newer_distinct` 123.863 | 87.238 (−29,6 %) | 85.983 (−30,6 %) |
| `smz_up_1` 66.128 | 54.743 (−17,2 %) | 54.743 (−17,2 %) |
| `smz_up_3` 54.192 | 44.877 (−17,2 %) | 44.877 (−17,2 %) |
| `smz_down_1` 66.099 | 54.714 (−17,2 %) | 54.714 (−17,2 %) |
| `lobby_up` 26.973 | 19.988 (−25,9 %) | 19.988 (−25,9 %) |
| `lobby_down` 27.005 | 20.020 (−25,9 %) | 20.020 (−25,9 %) |
| `glyph_hit_col_4` 767 | 690 (-10.0 %) | 690 (-10.0 %) |
| `glyph_miss_col_4` 1.014 | 970 (−4,3 %) | 970 (−4,3 %) |
| `glyph_hit_col_5` 760 | 683 (-10.1 %) | 683 (-10.1 %) |
| `glyph_miss_col_5` 1.007 | 963 (−4,4 %) | 963 (−4,4 %) |
| `space_hit_col_4` 549 | 524 (-4.6 %) | 524 (-4.6 %) |
| `space_miss_col_4` 796 | 804 (+1.0 %) | 804 (+1.0 %) |
| `space_hit_col_5` 547 | 522 (-4.6 %) | 522 (-4.6 %) |
| `space_miss_col_5` 794 | 802 (+1.0 %) | 802 (+1.0 %) |

Conjunto B: TAP 42.136 B, residente 31.061 B (+206), fin de BSS `$F5E5`, margen a la pila
2.075 B, overlays sin cambios (3.720 / 3.106 / 2.107 B), pila medida 135 B (línea base 143 B).
Suites: las seis de la tabla más `test_saved_io.py`, `test_client.py` y `test_net.py`, todas
PASS. Pantalla y `chat_cache` idénticas a la línea base en todas las muestras.
Confirmado con `tools/build.py` sin caché: mismo `OuijaZX_CODE.bin` (SHA256 `7e35ad8ff4b4230d4ffbbff1b8f8ca97ab62ec430cb56a4c185cbffcbbf157d6`) y mismo TAP (SHA256 `82c214e53f1243d9bf0116d4582024e5fd25ef9b47e6d072570e178658b7e7cd`).

Parche del conjunto B: `COMBO-B-A-plus-CA.patch` (incluye los dos cambios de límites de
`tools/test_ui.py`: ventana de tiempo de la marca y 11 escrituras del ACK).

Con el conjunto B un paso de scroll del chat queda en ≈90k T (1,29 cuadros). Para bajar de
un cuadro haría falta además R (−8,5k), A2 (−2,7k) y recortar `format_chat` y el resto; no
se alcanza solo con estas tres rutinas.

## 6. Lo que no se comprobó

- `src/ui_panels.c`: su bucle por carácter no se comparó con upstream ni se midió (ningún banco abre ese overlay). Comprobado solo por lectura que invalida `chat_cache` con `0xFF` y que `test_ui.py` (pestañas CONFIG/HELP/ABOUT) pasa con L1. `help_line` guarda un puntero en `cache[39..40]`; una coincidencia de esos dos bytes con el texto dejaría el byte 21 sin redibujar, riesgo que ya existe hoy carácter a carácter.
- Nada en hardware real ni en FuseX (el usuario prueba FuseX). Todo HW PENDING.
- Contención de la ULA, borde flotante y efecto visual real del scroll y del transitorio de `rrd`.
- Interior del firmware Spectranext y su manejador de NMI; comportamiento de una NMI durante el dibujo.
- Las cifras de upstream son estáticas: no se compiló ni se ejecutó SpecTalkZX. Su árbol estaba sucio (hashes en §1).
- El banco corre con XFS y red sustituidos por stubs y sin interrupciones.
- No medidos, solo estimados: S, NA, C4, R, C8, A1b, desenrollado completo, copia por SP, variante A y la alternativa sin transitorio de `chat_line`. R no está ni ensamblado; el tamaño de sus llamadas en C y si `test_ui.py:1486-1500` sigue con `chat_top = 0` no se comprobaron.
- A2 se midió solo, sobre la línea base; no dentro del conjunto combinado.
- Que ningún código residente mantenga AF' vivo a través del scroll (A2), de `paint_input` (E1) o de `chat_line` (L1) se comprobó por lectura y por las suites, no con una herramienta.
- C5 y C5b se midieron juntos sobre G1, no por separado. CA se midió sobre el conjunto A, no solo.
- `sound_wait` (76k T, 38 % de `chat_receive`) queda fuera de alcance: es un pitido bloqueante, no render.
- Contrato de `optimize-z80`: su norma de medir en un worktree temporal desechable queda sustituida por la instrucción de la tarea de trabajar solo dentro de este worktree. Los prototipos quedan como `.patch`; el árbol vuelve a la línea base.
- Los builds de medida usaron `work/render-review/fastbuild.py` (caché de objetos por archivo), validado byte a byte contra `tools/build.py` en la línea base y en el conjunto B.

## Anexo: archivos en `work/render-review/`

| Archivo | Contenido |
|---|---|
| `REPORT.md` | este informe |
| `*.patch` | prototipos como diff unificado contra `54f81e3` (`CA-over-L1.patch` es relativo a L1) |
| `R-ring-cache.candidate.asm`, `a2_scroll_panel.asm` | código del subagente del scroll: R sin ensamblar; A2 antes del arreglo del `djnz` |
| `results/*.json`, `results/*.log` | tamaños, banco antes/después y suites de cada prototipo |
| `baseline/` | build, mapa, binarios, bancos, logs de suites y perfil de la línea base |
| `bench_extra.py`, `profile_ops.py` | muestras añadidas y perfil por símbolo |
| `fastbuild.py`, `measure.py`, `tables.py` | build con caché, medida contra la línea base, tablas |
| `apply_g1.py`, `apply_g2.py`, `apply_e1.py`, `apply_ca.py` | scripts que aplican cada prototipo |
