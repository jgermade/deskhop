# RECORD: soporte de varios monitores

Registro de lo averiguado y decidido. El plan está en [`ROADMAP.md`](ROADMAP.md).

## 2026-12-17 · Sesión 1: análisis y prototipo del editor

Rama `claude/focused-brown-u391su`, PR [#1](https://github.com/jgermade/deskhop/pull/1).

### Estado del firmware antes de empezar

- Cada salida tiene `screen_count`, `screen_index`, `os` y `pos` (`src/include/screen.h`). El modelo es una fila: el monitor principal junto al otro ordenador y los extra hacia fuera (`do_screen_switch`, `switch_virtual_desktop` en `src/mouse.c`).
- `pos` es el lado en que está esa salida respecto a la otra: por defecto A = `RIGHT`, B = `LEFT` (`src/defaults.c`), coherente con el diagrama `B2 B1 | A1 A2 A3` de `src/mouse.c`.
- Solo hay cruces horizontales: `is_screen_switch_needed` mira solo el eje X.
- Por SO: **Windows** pasa a ratón relativo fuera del principal, con deriva por la aceleración; **macOS** coloca el cursor en el centro del borde y lo empuja con movimientos relativos (frágil); **Linux** usa `screen_count = 1` porque el absoluto cubre todo el escritorio, pero el firmware no conoce la disposición.
- Calibración de bordes (`border.top/bottom`): una por salida, no por monitor.
- Atajos libres: Left Ctrl + Right Shift + 1..4 no los usa ningún atajo existente (`src/keyboard.c`).

### Configuración web actual

- No hay red: en modo configuración (Left Ctrl + Right Shift + C + O) la Pico aparece como unidad USB "DESKHOP" con `config.htm` (`src/ramdisk.c`). La página se abre desde `file://` y habla con la Pico por **WebHID** (solo Chrome, Edge o Brave).
- Se genera con `webconfig/render.py` (Jinja + `form.py`) y se empaqueta comprimida (deflate + base64 + `tiny-inflate`) en una partición de **64 KB**.
- Medidas: HTML 36 KB → `config.htm` **14,4 KB**. Minificar antes de comprimir ahorra ~6 %; `tiny-inflate` ocupa ~4,3 KB y se puede sustituir por `DecompressionStream`.
- Protocolo de ajustes: clave + valor de hasta 8 bytes por mensaje (`getValAllMsg`, `setValMsg`).

### Decisiones

1. **Sin agentes en los ordenadores.** Se consideró una app de barra de menús (detectaría el switch HDMI y colocaría el cursor con `CGWarpMouseCursorPosition`), pero en uno de los Macs no hay permisos de administrador y se prefiere configurarlo todo desde la web.
2. **La disposición se describe en la web** con un editor visual, no con campos sueltos.
3. **Modelo de datos** (prototipo):
   - Monitores en una **mesa física en cm** (posición y tamaño a partir de pulgadas y proporción). Los cruces entre ordenadores salen de qué monitores comparten borde.
   - **Perfiles**: a qué ordenador pertenece cada monitor, su resolución en unidades del SO, el monitor principal por ordenador y un atajo de teclado. Cubre switches HDMI/KVM y entradas de monitor.
   - **Resolución por perfil y por monitor, en las unidades del SO**: "Usar como" en **puntos** en macOS (con HiDPI no son los píxeles del panel), resolución en Windows, tamaño lógico en Linux. macOS puede cambiar el escalado según qué monitores estén conectados.
   - La disposición en el SO se deriva de la mesa: desde el monitor principal, recorriendo los bordes compartidos y convirtiendo el desplazamiento físico con la escala del monitor ya colocado.
   - El espacio absoluto 0–32767 de cada ordenador cubre el rectángulo que engloba sus monitores en unidades del SO (**supuesto por verificar**, fase 1).
4. **Límites**: 4 monitores por ordenador, 8 en total, 4 perfiles.
5. **Arranque**: la página parte de la configuración actual (`screen_count`/`pos`/`os` convertidos con `fromLegacy()`); el escritorio de referencia es un ejemplo cargable.
6. **`mini.js`** de `jgermade/esp32-wifi-server` adoptado con cambios: `$hid` en lugar de `$http` (fetch no sirve sin red); el observador solo mira nodos añadidos y se salta `[data-no-directives]`; la detección de eventos duplicados funciona (en el original `eventsRegistered` se crea dentro del bucle y nunca detecta nada; **sin corregir en ese repo**); los manejadores de error reciben `$error`; las pestañas por `fetch` no sirven desde `file://`.
7. Interfaz en inglés, como el resto de la configuración web.

### Escritorio de referencia (caso de prueba)

Dos Macs. En el Mac 1 no hay permisos de administrador.

| Monitor | Ordenador | Tamaño | Resolución (SO) | Posición |
|---|---|---|---|---|
| DELL P2421D | Mac 2 (normal) / Mac 1 (switch) | 23,8" (24") 16:9 | 1920 × 1080 HiDPI, fijo | Arriba a la izquierda |
| Arzopa 14" | Mac 2 | 14" 3:2 | 1440 × 960 (se va a fijar; confirmar valor) | Debajo del DELL |
| Samsung LS28AG700N | Mac 1 | 28" 4K 16:9 | 1920 × 1080 HiDPI, fijo | A la derecha del DELL |
| MacBook Pro 14" M4 Pro (integrada) | Mac 1 | 14,2" | 1512 × 982 | A la derecha del Samsung |

- **Normal**: cruce DELL ↔ Samsung (izquierda/derecha).
- **HDMI switch**: el DELL pasa al Mac 1 a la izquierda del Samsung; cruce DELL ↕ Arzopa (arriba/abajo).
- Con el DELL en el Mac 1, macOS pasaba el DELL y el Samsung a 1920 × 1080; por eso se fijaron ambos en 1920 × 1080.
- Alineación física supuesta (pendiente de confirmar): Arzopa centrado bajo el DELL; Samsung y MacBook con la parte inferior al nivel del DELL.

### Sin verificar

- Cómo reparte macOS (y Windows) el ratón absoluto con varios monitores; el README dice que solo llega al principal.
- Que un *digitizer* cambie ese comportamiento.
- Que el arreglo de pantallas de Windows use píxeles físicos.

### Commits

- `ed48431` prototipo del editor de disposición.
- `4da0751` tamaños reales y resoluciones "Usar como".
- `f541475` modelos reales del escritorio de referencia.
- `529d8a6` resolución por perfil.
- `af3bee0` DELL y Samsung a 1920 × 1080.
- `7c518e6` arranque genérico, SO por salida, límites y atajos.

### Siguiente sesión

Nueva rama. Empezar por la fase 1 (verificar en hardware) y el diseño del formato de configuración de la fase 2.

## 2026-12-20 · Sesión 2: formato de la disposición en el firmware (fase 2)

Rama `claude/elegant-albattani-4tch3r`.

La fase 1 necesita los ordenadores y monitores reales: sigue pendiente y no bloquea el formato, que es igual para cualquier estrategia de cruce.

### Decisiones

1. **La disposición va aparte de `config_t`.** `config_t` ocupa una página de flash (256 bytes) y no cabe una disposición con nombres. `layout_t` (480 bytes) va en las páginas 1–2 del mismo sector de 4 KB; `save_config()` escribe las tres páginas (la primera borra el sector).
2. **No se sube `CURRENT_CONFIG_VERSION`.** Hoy un cambio de versión devuelve todo a los valores por defecto. Con su propio magic/versión/CRC, una disposición ausente o inválida se deriva de `screen_count`/`pos` al arrancar y el resto de ajustes se conserva. Al hacer "wipe config" pasa lo mismo.
3. **Formato** (`src/include/layout.h`, tamaños y desplazamientos fijados con `_Static_assert` para que la web los copie):
   - Cabecera 12 bytes (`magic` "LAYO", `version` 1, número de monitores y perfiles, perfil activo).
   - 8 × `display_t` (x, y en mm con signo, y hacia abajo; ancho y alto en mm).
   - 4 × `profile_t` de 60 bytes: resolución por monitor, dueño (`0` A, `1` B, `0xFF` apagado), principal por salida (`0xFF` si no tiene monitores), atajo 1–4 o 0, nombre.
   - Nombres de monitores y ordenadores: 16 bytes UTF-8, máximo 15 (el último siempre NUL). El editor tendrá que recortarlos.
   - CRC32 (el mismo que `config_t`: zlib/IEEE) de todo menos el propio campo.
4. **Validación en el firmware** (`layout_validate()`): cabecera, CRC, recuentos, tamaños 50–3000 mm, coordenadas dentro de ±10 m, **sin solapes** (tocarse sí), dueños válidos, ≤ 4 por salida, resolución 200–16384 en los monitores encendidos, principal propio de su salida, atajos sin repetir, nombres terminados. Devuelve código + índice para que la web diga qué falla.
5. **Se permite** que un ordenador se quede sin monitores en un perfil (un switch se los lleva) y monitores apagados en un perfil.
6. **Protocolo por palabras de 4 bytes**: `data[0]` = índice de palabra (120 palabras), `data[1..4]` = datos. Cabe también en un paquete con proxy (7 bytes útiles), así que la web llega a la otra placa como con el resto de ajustes y no hace falta un mensaje de sincronización propio. Escribir va a `layout_staging`; `COMMIT` valida y aplica (si falta un paquete, falla el CRC); `SAVE_CONFIG` graba. Las respuestas solo se envían si la placa está en modo configuración (una petición que llega por proxy no tiene a quién responder).
7. Migración desde lo heredado: monitores de 24" 16:9 (531 × 299 mm) a 1920 × 1080, A a la derecha y B a la izquierda (si ambos dicen el mismo lado, se usan esos valores por defecto), el primero de cada fila es el principal, perfil "Default" con el atajo 1.
8. `layout.c` no depende del SDK de la Pico: `test/` lo compila en el ordenador con ASan/UBSan (`make -C test`).

### Sin hacer todavía

- El ratón aún no usa la disposición (fase 3): `screen_count`, `pos` y la calibración de bordes siguen mandando.
- Guardar el perfil activo al cambiarlo con un atajo escribiría flash en cada cambio; decidir en la fase 3 si se guarda o se arranca siempre en el último guardado desde la web.
- La web aún no lee ni escribe la disposición (fase 4).

### Siguiente sesión

Fase 1 en hardware si ya está hecha la prueba; si no, empezar la fase 3 por el seguimiento del cursor en coordenadas de la mesa (independiente del SO), o la fase 4 por el `$hid` real (lectura/escritura de `layout_t`).

