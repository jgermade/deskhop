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

La PR #1 se fusionó en `main` como un único commit (`95fc203`).

## 2026-12-20 / 21 · Sesión 1 (cont.): firmware, configuración real y preparación de la fase 1

### Dónde está el build

- `.github/workflows/build.yml` compila en cada push a `main` y en cada PR contra `main`: genera la página (`webconfig`, `make`), la imagen de disco (`disk/create.sh`) y el firmware, y sube `build/deskhop.uf2` como **artifact** `deskhop-gha-<n>` (no como release).
- Está al final de la página de cada ejecución en Actions, sección *Artifacts*, con sesión iniciada en GitHub. El de `main` tras la PR #1 es `deskhop-gha-5` (ejecución 50146065714, caduca el 17-03-2027).
- También sirven las releases oficiales de `hrvach/deskhop`: el firmware de esta rama funciona igual, porque solo se añadieron el prototipo y documentos.

### Actualizar y configurar

- `config.htm` va **dentro del `.uf2`**: `disk/create.sh` lo mete en una imagen FAT (`disk/disk.img`) que `disk/disk.S` incluye en el firmware. Al actualizar se actualiza también la página.
- Modo configuración: **control izquierdo + shift derecho + C + O** (en Mac, control ⌃, no command ⌘), con el teclado conectado al DeskHop. La unidad DESKHOP aparece en el ordenador conectado a la placa donde está el teclado; esa placa se actualiza y luego actualiza la otra por UART.
- Teclado y ratón pueden ir en cualquiera de las dos placas, salvo con *Enforce Ports* (teclado en A, ratón en B; desactivado por defecto). Los ajustes son por placa: cada ordenador debe ir siempre a la misma.
- Alternativa: botón de la Pico al conectarla → unidad RPI-RP2, en cada placa.

### Configuración real del dispositivo

| Salida | Ordenador | Screen Position | Operating System | Screen Count |
|---|---|---|---|---|
| A | Mac 1 (Samsung + MacBook, sin admin) | Right | MacOS | 1 |
| B | Mac 2 (DELL + Arzopa apilados, con admin) | Left | Linux (valor por defecto) | 1 |

- Speed X 16, Speed Y 28 y bordes sin calibrar (0 / 32767) en las dos.
- Con `Screen Count = 1` no se llama nunca a `switch_virtual_desktop()`, así que **las dos salidas mandan coordenadas absolutas puras**: el comportamiento diario ya es el resultado de la prueba de la fase 1.
- El prototipo tiene A y B al revés que el dispositivo (pendiente en el ROADMAP, fase 4).

### Procedimiento de la fase 1 (macOS, sin admin)

Disposición de pantallas en puntos:
```
osascript -l JavaScript -e 'ObjC.import("AppKit"); var s=$.NSScreen.screens, o=[]; for (var i=0;i<s.count;i++){var n=s.objectAtIndex(i), f=n.frame; o.push(n.localizedName.js+": x="+f.origin.x+" y="+f.origin.y+" w="+f.size.width+" h="+f.size.height)} o.join("\n")'
```
Posición del cursor (origen en la esquina inferior izquierda del principal, Y hacia arriba):
```
osascript -l JavaScript -e 'ObjC.import("AppKit"); function run(){ while(true){ var p=$.NSEvent.mouseLocation; console.log(Math.round(p.x)+", "+Math.round(p.y)); delay(0.2) } }'
```
1. Con el ratón del DeskHop, ¿el cursor llega a todos los monitores o solo al principal?
2. Coordenadas en las cuatro esquinas.
3. Mover la barra de menús a otro monitor (Ajustes › Pantallas › Alinear…) y repetir.
4. ¿Velocidad distinta entre monitores o zonas inalcanzables?

Sin resultados todavía.

### Incidencias

- El prototipo interpreta ⌘ + control + shift + 4 (captura de macOS al portapapeles) como el atajo de perfil 4. Pendiente.
- Confusión fácil entre el prototipo (`webconfig/prototype/layout-editor.html`, no conecta) y la configuración real (`config.htm` de la unidad DESKHOP).

### Siguiente sesión

Claude Code en el **Mac 2**, nueva rama desde `main`:
1. Preparar el entorno (repositorio, Claude Code, Homebrew con `cmake` y compilador ARM).
2. Fase 1: medir en el Mac 2 y luego en el Mac 1, anotar los resultados aquí y decidir la estrategia de cruce por SO.
3. Fase 2: diseño del formato de configuración.
