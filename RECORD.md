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

Dos Macs, con el nombre de lo que tiene conectado su placa:

- **Mac keyboard**: salida A, con administrador (antes «Mac 2»).
- **Mac mouse**: salida B, sin permisos de administrador (antes «Mac 1»).

| Monitor | Ordenador | Tamaño | Resolución (SO) | Posición |
|---|---|---|---|---|
| DELL P2421D | Mac keyboard (normal) / Mac mouse (switch) | 23,8" (24") 16:9 | 1920 × 1080 HiDPI, fijo | Arriba a la izquierda |
| Arzopa 14" | Mac keyboard | 14" 3:2 | 1440 × 960 (se va a fijar; confirmar valor) | Debajo del DELL |
| Samsung LS28AG700N | Mac mouse | 28" 4K 16:9 | 1920 × 1080 HiDPI, fijo | A la derecha del DELL |
| MacBook Pro 14" M4 Pro (integrada) | Mac mouse | 14,2" | 1512 × 982 | A la derecha del Samsung |

- **Normal**: cruce DELL ↔ Samsung (izquierda/derecha).
- **HDMI switch**: el DELL pasa al Mac mouse a la izquierda del Samsung; cruce DELL ↕ Arzopa (arriba/abajo).
- Con el DELL en el Mac mouse, macOS pasaba el DELL y el Samsung a 1920 × 1080; por eso se fijaron ambos en 1920 × 1080.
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
| A | Mac mouse (Samsung + MacBook, sin admin) | Right | MacOS | 1 |
| B | Mac keyboard (DELL + Arzopa apilados, con admin) | Left | Linux (valor por defecto) | 1 |

- Speed X 16, Speed Y 28 y bordes sin calibrar (0 / 32767) en las dos.
- Con `Screen Count = 1` no se llama nunca a `switch_virtual_desktop()`, así que las dos salidas mandan coordenadas absolutas puras, **salvo en modo juego** (relativo). *Gaming Mode Default ON* estaba marcado, así que el uso diario hasta el 21-12-2026 era en relativo y no servía como resultado de la fase 1 (ver sesión 2).
- **Corrección (sesión 2):** la columna *Ordenador* de esta tabla está al revés. La salida A es el Mac keyboard y la B, el Mac mouse, como en el prototipo.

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

Claude Code en el **Mac keyboard**, nueva rama desde `main`:
1. Preparar el entorno (repositorio, Claude Code, Homebrew con `cmake` y compilador ARM).
2. Fase 1: medir en el Mac keyboard y luego en el Mac mouse, anotar los resultados aquí y decidir la estrategia de cruce por SO.
3. Fase 2: diseño del formato de configuración.

## 2026-12-21 · Sesión 2: mediciones de la fase 1 en el Mac keyboard

Rama `fase-1-mediciones`.

### Entorno

- Mac keyboard: Mac mini M4 (`Mac16,10`), macOS 27.2.1, con permisos de administrador. Tiene `cmake` y `swiftc`. Compilador ARM 16.2.rel1 en `~/.local/arm-gnu-toolchain/Payload/bin` (extraído del `.pkg` de Homebrew, que pide contraseña de administrador; se quita borrando la carpeta).
- Pantallas en puntos (origen arriba a la izquierda, Y hacia abajo): DELL 1920 × 1080 en (0, 0), principal; Arzopa **1440 × 960** en (448, 1080). Las dos a escala 2.
- En macOS el Arzopa no está centrado bajo el DELL (sería x = 240). Falta confirmar si físicamente tampoco.

### Método

Registrador en Swift con `IOHIDManager`: valores X/Y que manda el DeskHop (absolutos y relativos) emparejados con la posición del cursor (`CGEvent.location`) cada 10 ms. Necesita permiso de *Monitorización de entrada*.

### Resultado: DELL como principal, `Screen Count = 1`

- **Partiendo del DELL, el ratón absoluto no sale del DELL.** 0–32767 corresponde a x = 0–1920 e y = 0–1080, con error máximo de 0,02 puntos en 22 posiciones estables.
- Empujando hacia abajo (Y absoluta fija en 32767, x entre 852 y 1201, dentro del ancho del Arzopa) el cursor se queda en y = 1079,98. No pasó nunca al Arzopa.
- Queda **descartado para esta configuración** el supuesto de que el absoluto cubre el rectángulo que engloba los monitores (1920 × 2040).
- En modo juego (relativo) el cursor sí recorre los dos monitores.

### Resultado: cursor colocado en el Arzopa por software

A los 4 s de movimiento absoluto, `CGWarpMouseCursorPosition` lleva el cursor al centro del Arzopa y se sigue moviendo el ratón del DeskHop.

- **El absoluto se refiere al monitor donde está el cursor, no al principal.** Tras el salto, 0–32767 pasa a cubrir el Arzopa entero (x = 448–1888, y = 1080–2040), con error máximo de 0,03 puntos en 89 posiciones. En los 36 s siguientes no volvió al DELL.
- Con Y absoluta = 0 el cursor se queda en y = 1080: en absoluto tampoco se sale del Arzopa.
- Consecuencia para macOS: para cambiar de monitor basta con cruzar el borde (movimiento relativo) y seguir en absoluto con las coordenadas del monitor nuevo. Es el principio de `switch_virtual_desktop_macos()`, que hoy solo cruza en horizontal y por el centro del borde; hay que cruzar por un punto del **tramo compartido** (aquí x = 448–1888).

### Resultado: cruce hecho solo con el DeskHop

Modo juego activado en el DELL, bajar al Arzopa, modo juego desactivado y seguir moviendo.

- En relativo cruzó del DELL al Arzopa por el borde compartido (x ≈ 726). Al volver al absoluto **se quedó en el Arzopa** 45 s y lo cubrió entero, con error máximo de 0,03 puntos en 99 posiciones.
- **Estrategia para macOS validada en el Mac keyboard**: relativo para cruzar el borde y absoluto dentro de cada monitor. Falta probarla con el cruce automático del firmware y en el Mac mouse.

### Efecto en el uso diario

Con `Screen Count = 1` y sin modo juego, el cursor queda confinado en un monitor de cada ordenador: se puede saltar entre ordenadores, pero no al otro monitor del mismo. El usuario lo vio en los dos Macs (Arzopa en el Mac keyboard, pantalla integrada en el Mac mouse), lo que apunta a que el Mac mouse se comporta igual (sin medir). Para salir: modo juego, trackpad u otro ratón.

### Incidencias

- Las primeras grabaciones salieron solo con eventos relativos porque *Gaming Mode Default ON* estaba marcado. Al desmarcarlo hay que reiniciar **las dos placas**: *Exit* solo reinicia una.
- En la primera grabación el DeskHop mandaba círculos relativos de ~49 puntos cada 2 s, que este firmware no genera. Origen sin confirmar (posible *jiggler*).

### Versión provisional: cruce vertical

- Opción de CMake `DH_STACKED_MONITORS`, **desactivada por defecto**; sin ella el binario es idéntico al anterior. Disposición fija en `src/include/stacked.h` (DELL sobre Arzopa, salida A: `STACKED_OUTPUT`); lógica en `src/mouse.c`.
- Cruce: borde en absoluto → 3 empujones relativos de 10 → absoluto en el monitor nuevo. Solo por el tramo compartido, conservando la X. Al otro ordenador solo se salta desde el DELL, y al volver siempre se entra por el DELL.
- Los absolutos y los relativos van por endpoints USB distintos y su orden no está garantizado: la cola espera 5 ms al cambiar de modo (`STACKED_SETTLE_US`, valor por ajustar).
- Si otro dispositivo mueve el cursor de monitor, se corrige al empujar contra el borde exterior.
- La velocidad se escala para que sea igual en puntos en los dos monitores. `switch_lock` y el modo juego bloquean el cruce.
- Limitaciones: el monitor actual solo lo conoce la placa que tiene el ratón; con un ratón en cada placa se desincronizaría.
- La lógica es la de la placa del **ratón**; la espera de la cola, la de la placa del ordenador con los monitores apilados. Aquí son distintas (el ratón va en la placa del Mac mouse), así que hay que actualizar las dos.
- La versión sigue en 0.80 a propósito: con un número mayor, esta placa volvería a actualizar a la otra al intentar deshacer el cambio.
- Probado con un simulador del comportamiento medido de macOS (no incluido en el repositorio).

Compilar:
```
export PATH=$HOME/.local/arm-gnu-toolchain/Payload/bin:$PATH
cmake -S . -B build -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DDH_STACKED_MONITORS=ON && cmake --build build -j8
```

### Primera prueba en hardware: no cruza (salida equivocada)

- Instalado en las dos placas. 14 contactos con los bordes superior e inferior del DELL y ningún empujón relativo; además, el salto entre ordenadores iba al revés.
- Explicación: el **Mac keyboard es la salida A** y el Mac mouse la B, al contrario que la tabla de la sesión 1. El papel A/B lo fija el circuito de cada placa (`board_autoprobe()`), no la configuración. Confirmado en la segunda prueba.
- Los ajustes leídos de la placa eran los mismos de la tabla de la sesión 1 (A = Right, B = Left): no se perdieron al actualizar. Lo más probable es que el salto ya estuviera al revés y no se notara, porque el modo juego lo bloqueaba.
- Corregido a A = Left, B = Right en las dos placas, enviando por USB los mismos mensajes que `config.htm` (verificado releyendo la placa del Mac keyboard; la otra no se puede releer desde aquí).
- El teclado está en la placa del Mac keyboard y el ratón en la del Mac mouse.

### Segunda prueba en hardware: funciona

Con `STACKED_OUTPUT` = A y los lados corregidos, 40 s de uso:

- **10 cruces verticales de 10** (5 bajadas y 5 subidas), conservando la X (diferencia ≤ 26 puntos, por el movimiento del ratón entre muestras). El cambio de monitor se ve en 9–12 ms.
- 9 entradas desde el Mac mouse, todas por el DELL. Pasan un instante por el centro del borde superior antes de colocarse.
- Error máximo de 0,04 puntos en 68 posiciones. Ningún fallo con la espera de 5 ms.
- Sin medir: arrastrar ventanas al cruzar y uso prolongado.

### Mac mouse: Samsung ↔ MacBook con el firmware existente

- Salida B con *Screen Count* = 2 y *Operating System* = MacOS (antes 1 y Linux). El cruce horizontal que ya traía el firmware funciona: el usuario se mueve entre los cuatro monitores sin modo juego. Comprobado en uso, sin grabación en el Mac mouse.

### Estado instalado (21-12-2026)

| Salida | Ordenador | Screen Position | Operating System | Screen Count |
|---|---|---|---|---|
| A | Mac keyboard (DELL + Arzopa, teclado) | Left | MacOS | 1 (el cruce vertical va por `DH_STACKED_MONITORS`) |
| B | Mac mouse (Samsung + MacBook, ratón) | Right | MacOS | 2 |

- *Gaming Mode Default ON* desactivado; velocidades 16 / 28 en las dos.
- Firmware compilado en local con `DH_STACKED_MONITORS=ON`. La placa del teclado lleva la primera compilación (`STACKED_OUTPUT` = B) y la del ratón la corregida. Con el ratón en la placa del Mac mouse no importa; si se cambia de placa, hay que actualizar también la del teclado.
- Un `.uf2` de Actions o de las releases no incluye el cruce vertical.

## 2026-12-21 · Sesión 2 (cont.): disposición configurable, versión sencilla

Rama `disposicion-configurable`.

### Diseño

- `layout_t` (`src/include/layout.h`, 252 bytes): hasta 8 monitores. De cada uno se guarda su sitio en la **mesa** (mm) y en la **disposición del SO** (puntos), a qué salida pertenece, si es el principal y un nombre de 12 bytes.
- La **mesa** decide por dónde se cruza y a qué altura aparece el cursor, también entre monitores del mismo ordenador. Las coordenadas del SO solo sirven para saber por dónde empujarlo (ver «Corrección» más abajo).
- Va en la **segunda página del sector de configuración**, con su versión y su CRC32. `config_t` no cambia, así que los ajustes se conservan al actualizar. Sin disposición válida se usa la lógica anterior (`screen_count`, `pos`).
- `src/layout.c` es geometría pura, sin hardware. El movimiento está en `src/mouse.c`.
- Cada salida recuerda en qué monitor está su cursor. Al entrar en un ordenador se lleva el cursor al monitor correcto, paso a paso si hace falta.
- El empujón se da al menos 24 puntos dentro del borde compartido, por si la disposición real no es exactamente la declarada.
- La velocidad se iguala en puntos tomando como referencia 1920 × 1080.
- Mensajes `SET_BLOCK` / `GET_BLOCK` / `SAVE_BLOCK` / `BLOCK_STATUS` (26–29): bloques de 6 bytes. Nada se usa hasta validar el CRC. Cada placa responde con el CRC que está usando, así que la página confirma las dos.
- La posición en el SO se deduce de la mesa alineando los centros, o se fija a mano.

### Limitaciones

- Varios monitores por ordenador, solo con macOS (lo impide la página). Sin perfiles.
- El monitor actual solo lo conoce la placa del ratón.

### Compilar con la página

```
cd webconfig && python3 render.py && cd .. && python3 disk/update.py
```
`disk/update.py` sustituye `config.htm` en `disk.img` sin Linux ni sudo (`create.sh` sigue valiendo en CI). Después, `cmake` como antes, sin opciones especiales.

### Pruebas

- Simulador con dos Macs: 4000 disposiciones aleatorias y 2,4 millones de movimientos sin que el firmware pierda el cursor; también con el Arzopa declarado con 20 puntos de error.
- Página comprimida en Chrome con un DeskHop simulado; lo guardado lo acepta `layout_validate()`.
- Los simuladores no están en el repositorio.

### Primera prueba en hardware

- Instalada en las dos placas, que confirman el mismo CRC de la disposición. Los ajustes anteriores se conservaron.
- Mac keyboard, 50 s de uso: 10 cruces DELL ↔ Arzopa de 10 (5 bajadas y 5 subidas), error máximo de 0,04 puntos en 133 posiciones.
- Mac mouse: pendiente de la impresión del usuario (alturas, velocidad y cruce Samsung ↔ MacBook).
- Datos reales del Mac mouse: el principal es el **MacBook** (1512 × 982 en 0, 0) y el Samsung está a **2048 × 1152** en (-2048, -98), con Y hacia abajo. No a 1920 × 1080, como se había supuesto.

### Corrección: la mesa manda en todos los cruces

- En la primera versión, dentro de un ordenador mandaba la disposición del SO. El usuario alineó por abajo el Samsung y el MacBook en el editor y no tuvo efecto: la posición de macOS estaba fijada a mano y era la única que contaba en ese cruce.
- Ahora se empuja el cursor por el punto más cercano del borde que comparten en el SO y después se coloca en absoluto a la altura de la mesa. Si en el SO no se tocan por ese lado, se llega dando un rodeo.
- Donde los monitores no se tocan en la mesa ya no se cruza, aunque en macOS sí se toquen.
- El formato guardado no cambia.
- La vista de la disposición del SO queda plegada en «Check against MacOS».
- Simulador: 12 811 cruces aleatorios, ninguno fuera del borde de la mesa; el firmware anterior no pasa esa prueba.
- En hardware (21-12-2026, las dos placas actualizadas, disposición conservada): 6 cruces DELL ↔ Arzopa de 6 en 50 s, a la altura que marca la mesa, y una resincronización automática correcta. El usuario da por buenos los cruces del Mac mouse.
- `disk.S` depende ahora de `disk.img`: antes una compilación incremental podía dejar la página anterior dentro del firmware.

## 2026-12-21 · Sesión 2 (cont.): remapeador y configuración en los dos ordenadores

Sin probar en hardware.

### Remapeador

- `keymap_t` (`src/include/keymap.h`, 252 bytes): hasta 20 reglas, cada una con hasta 3 teclas más modificadores y botones, en el origen y en el resultado. Tercera página del sector de configuración.
- Se aplica en la **placa de la salida activa**, justo antes del USB (`src/remap.c`): es la única que ve las teclas y los botones de las dos placas, así que las combinaciones mixtas no necesitan mensajes nuevos.
- Reglas de `src/keymap.c`, que es lógica pura: gana la combinación más grande; lo que usa una regla no llega al ordenador; al soltar primero el modificador, la tecla no se escribe; los modificadores vuelven en cuanto ninguna regla los usa.
- Los atajos del DeskHop se miran antes, con las teclas sin remapear. En modo configuración los remapeos siguen activos, pero el clic izquierdo solo siempre es clic izquierdo: basta para deshacer uno malo desde la página. (La primera versión los pausaba y confundía: el usuario los guardó, los probó sin salir y parecía que no funcionaban.)
- Una tecla remapeada a clic usa la última posición enviada; si aún no se conoce, espera a que se mueva el ratón.
- Arrastrar con una tecla remapeada a clic no bloquea el paso al otro ordenador, al contrario que arrastrar con el ratón.
- `CAPTURE_MSG` (30): la página pide la próxima combinación y el DeskHop se la da sin que llegue al ordenador (se puede capturar Cmd+Q). Caduca a los 10 s.

### Modo configuración en las dos placas

- `CONFIG_MODE_MSG` (31): el atajo avisa a la otra placa. El latido lleva los segundos que quedan, para que ninguna se reinicie mientras se usa la página en la otra: al reiniciar se activa la salida A.
- El botón Exit reinicia las dos.

### Detección de monitores

- `window.getScreenDetails()` de Chrome da resolución («Se ve como»), posición y nombre, también con la página abierta como archivo. No da el tamaño físico ni ve los monitores del otro ordenador.

### Pruebas

- Remapeador simulado: 1,2 millones de pulsaciones con reglas al azar, sin teclas atascadas ni fantasma; cada fallo introducido a propósito se detecta.
- Página en Chrome con un DeskHop simulado, incluida la detección con los monitores del Mac mouse; lo guardado lo acepta `keymap_validate()`.

### Actualizar sin desconectar las placas

- Shift izquierdo + shift derecho + A pone en modo de carga la placa del teclado sin tocar cables ni botones; se copia el `.uf2` y arranca. En cuanto la otra placa ve una versión **mayor**, la copia por el cable que las une, la comprueba y se reinicia (`firmware_upgrade_task`).
- Con el mismo número de versión no se copia nada: hay que subir `VERSION_PATCH` (nuevo) en cada versión que se instale. Se guarda en 16 bits como `mayor × 10000 + menor × 100 + revisión + 100`; las del proyecto original usan `mayor × 1000 + menor + 100`, que siempre da menos, así que para volver a una de ellas hay que poner las dos placas en modo de carga.
- Para volver atrás hay que compilar el código antiguo con un número mayor, o poner las dos placas en modo de carga: si no, la placa con la versión mayor se la vuelve a pasar a la otra.
- Mientras se copia, no conviene usar el teclado ni el ratón, ni desconectar nada. Si la copia sale mal, la placa se queda en modo de carga y se recupera como siempre.

### 0.81.1: página reorganizada y rueda del ratón

Instalada en las dos placas el 21-12-2026; falta que el usuario pruebe la rueda y la página.

- Las salidas se llaman **Output keyboard** y **Output mouse** (pedido por el usuario). La placa que recibe el atajo de configuración es la del teclado; la otra se entera por `CONFIG_MODE_MSG`. Se guarda en `MAGIC_WORD_2` o `MAGIC_WORD_3` para que sobreviva al reinicio y la página lo lee en los campos 85 (tiene el teclado) y 86 (qué salida es). Hasta que se conecta, la página dice Output A y B. Si el teclado y el ratón están en la misma placa, la otra se llamará «mouse» igualmente.
- Cabecera fija con el nombre, las pestañas, el indicador de conexión y el botón de conectar o salir. Borrar toda la configuración pide ahora confirmación y explica qué se pierde.
- La rueda se trata como cuatro teclas más, `WHEEL_UP` a `WHEEL_RIGHT` (0xF0 a 0xF3, reservados en las tablas HID). Nadie avisa de que se sueltan: una muesca vertical es una pulsación de 12 ms y la inclinación lateral dura mientras el ratón la repite, con 150 ms de margen. Mantener algo remapeado a la rueda sigue desplazando (a los 300 ms y luego cada 80 ms).
- Sin remapeos de la rueda, pasa tal cual.

### 0.81.2: la copia por el cable ya no se puede cortar

Compilada, sin instalar.

- **Qué pasó (21-12-2026):** al instalar la 0.81.1, el usuario entró en modo configuración justo después del shift + shift + A. Lo más probable es que el atajo reiniciara la placa del ratón a mitad de la copia (`CONFIG_MODE_MSG`) y la dejara con media versión de cada. Se recuperaron las dos poniéndolas en modo de carga en el Mac keyboard: 0.81.1 en ambas (ratón 14:56, teclado 14:57).
- Mientras se copia, las dos placas ignoran el atajo de configuración, los de modo de carga y los reinicios de la página, y la que recibe no guarda ajustes (la página avisa con `BLOCK_BUSY`).
- Si se pierde un mensaje, se vuelve a pedir a los 50 ms; antes la copia se quedaba parada. Si la otra placa desaparece 2 s, se empieza de nuevo.
- Al final se compara también con la suma que lleva cada versión. Antes solo se comprobaba que lo escrito fuera lo recibido. `firmware_metadata_t` leía esa suma 2 bytes más allá por el relleno del compilador, así que «Running FW checksum» salía mal.
- Simulador de las dos placas: con el código anterior, el atajo a mitad de copia deja la placa inutilizada 40 veces de 40; con el nuevo, 0 de 240 en seis situaciones (mensajes perdidos, atajo, reinicio de la otra placa y vuelta con otra versión).
- Desenchufar la placa que recibe a mitad de copia sigue obligando a ponerla en modo de carga.
- Página: los botones de guardar van en una barra fija por pestaña; contenido a 1200 px; papelera en los remapeos.
- Ajustes de las salidas: *Screen Count*, *Screen Position*, *Border Top* y *Border Bottom* no se usan con una disposición guardada y se ocultan. *Speed X* e *Y* son ahora una sola **Speed**: la vertical se guarda como la horizontal × 16/9. Los del salvapantallas salen solo si está activado.

### 0.81.3: pestaña Device

Compilada, sin instalar.

- Pestañas Outputs, Remaps y Device. Los ajustes del ratón y del teclado van debajo de su salida y se cambian de columna si se cambian los cables. *Onboard LED* y *Enforce Ports* pasan a Device, con la versión y los botones de parpadeo y de borrar.
- 0.81.2 instalada en la placa del teclado el 21-12-2026 a las 15:12; falta confirmar que la del ratón la copió por el cable.
- Renombrado a DeskHopper: página, unidad (`DESKHOPPER`), nombres USB, `deskhopper.uf2` y README. Se mantienen los avisos de autoría y el VID/PID del proyecto original.
- Las dos workflows comparten `.github/actions/build`. `misc/release.py` calcula la versión, comprueba el `.uf2` (tamaño, suma, versión y página) y monta la web. La página de configuración se publica también en `config/`.

### 0.81.4: identidad visual

Compilada, sin instalar.

- Estilo oscuro a partir de la propuesta del usuario: verde `#39FF14` para la salida del teclado y cian `#00E5FF` para la del ratón; se intercambian con los cables. Un borde blanco marca dónde se cruza al otro ordenador; uno discontinuo, entre monitores del mismo.
- La liebre está calcada de la imagen del usuario en SVG (`site/logo.svg`, `logo-light.svg` para fondos claros e `icon.svg`).
- `style.css` deja de incluir Milligram; la página comprimida ocupa menos que antes.

### 0.82.0: configurar en modo normal

Compilada, sin instalar.

- La interfaz WebHID (`ITF_NUM_HID_VENDOR`) está también en modo normal. Sin permiso, la placa solo atiende a `ACCESS_MSG`. Todo lo que llega del ordenador pasa por `check_access()` (`src/access.c`).
- **Permiso:** la página lo pide y alguien mantiene los dos Shift un segundo, sin ninguna otra tecla y con ese ordenador activo. Se miran las teclas físicas, así que un programa no puede simularlas. La petición caduca a los 30 s si la página se va.
- Se cierra al desconectar, al quitar el USB o a los 5 minutos sin uso; usar la página cuenta como uso aunque no envíe nada. Al cerrarse, las dos placas vuelven a los ajustes guardados y la página conserva lo que hubiera sin guardar.
- Mientras está abierto, otro programa del mismo ordenador también podría usarlo. Es el mismo riesgo que en modo configuración.
- Las respuestas a una página cerrada se descartan a los 200 ms; si no, bloquearían las teclas multimedia, que van en la misma cola.
- El clic izquierdo solo está protegido de los remapeos en modo configuración, que queda como salida de emergencia.
- La página lleva la versión del firmware (`PAGE_VERSION`) y avisa si la placa tiene otra. `release.py check` comprueba que coincidan.

La 0.82.0 está instalada desde el 21-12-2026 a las 15:55. El usuario confirma que funciona en los dos Macs.

### 0.83.0: perfiles de disposición

Compilada, sin instalar.

- Cuatro disposiciones (`src/profiles.c`). La que había pasa a ser el perfil 1; los otros van en las páginas 3 a 5 del sector de configuración. `config.profile` ocupa un byte que estaba reservado, así que se conservan los ajustes.
- **Left Ctrl + Left Shift + 1 a 4** (elegido por el usuario), sin ningún otro modificador (macOS usa ⌘ + control + shift + 4). Un perfil vacío no hace nada; si cambia, parpadea el LED. Las dos placas lo recuerdan al reiniciar.
- Al cambiar, se supone que el cursor sigue en el mismo monitor (mismo nombre y ordenador); si ya no está, en el principal. Repetir el atajo supone que está en el principal: sirve para recuperarlo si se pierde la cuenta.
- Borrar el perfil en uso pasa al primero que quede.
- Página: un perfil vacío empieza como copia del que se estaba viendo; los dibujos sin guardar se conservan al cambiar de perfil.
- **Ducky One 2 SF** (USB `0416:0123`): según las fichas 1668 y 2353 de OpenRGB, solo expone interfaces de teclado, ratón y multimedia, y el fabricante no tiene programa. Los proyectos que controlan el color por tecla son para el One 2 RGB (`04d9:0348`), con otro controlador. La placa sí puede encender y apagar las luces de bloqueo.

La 0.83.0 está en la placa del teclado desde el 21-12-2026 a las 16:40; falta confirmar la del ratón y probar los perfiles con el switch.

### 0.83.1: Layouts en su pestaña

Compilada, sin instalar. Pestañas **Outputs, Layouts, Remaps y Device**, cada una con su botón de guardar (pedido por el usuario).

Estilo claro a partir de la segunda propuesta del usuario, en lugar del oscuro de la 0.81.4: cabecera oscura, tarjetas blancas, naranja `#D85A33` para la salida del teclado y verde azulado `#247B88` para la del ratón. La liebre nueva está calcada de su imagen (`site/logo.svg` e `icon.svg`, que sirven para fondo claro y oscuro).

### 0.84.0: primera release (21-12-2026)

- Publicada en GitHub con `release.yml`, con la landing y la página de configuración en GitHub Pages. Es la 0.83.1 con otro número.
- La primera ejecución falló en las pruebas, sin publicar nada: la de la página llevaba la versión escrita. Ahora la lee de `CMakeLists.txt`.
- La versión solo la sube `release.yml`: no hay que cambiarla en las ramas.
- Instalada en la placa del teclado a las 17:20; falta confirmar la del ratón y probar los perfiles con el switch.

### 0.85.0 (21-12-2026)

- Publicada con `release.yml` a la primera, tras ensayarla en una copia. Es la primera que se puede instalar con el botón de la página.
- Los perfiles pasan a ser pestañas en la barra fija de Layouts (pedido por el usuario).
- **Salto al entrar en un monitor del otro ordenador** (visto por el usuario en el perfil 2, al subir del Arzopa al DELL): en cada entrada se llevaba el cursor al borde de al lado y se empujaba, por si un trackpad lo había movido. Ahora solo se hace si la posición es una suposición: al arrancar y al cambiar de perfil (`monitor_known`). A cambio, si alguien usó el trackpad para llevarlo a otro monitor, el cursor entra por ese monitor y se corrige empujando hacia un borde exterior.
- **Actualizar desde la página** (`src/update.c`, `webconfig/templates/update.js`): botón *Check for updates* en Device. Solo entonces la página lee `firmware/latest.json`; descarga el `.uf2`, comprueba el SHA-256 y lo envía en mensajes de 8 bytes (las páginas en blanco, con uno solo: unos 16.600 mensajes).
  - La placa lo guarda en `FW_STAGING` y sigue con el suyo. Exige suma correcta y una versión mayor, y pide otra vez los dos Shift (en modo configuración no hace falta). Mientras tanto no se guarda nada más en la flash.
  - Al instalar, la primera página se borra la primera y se escribe la última: un corte de luz deja la placa como `RPI-RP2`. En la prueba, 1.199 cortes simulados y ninguno la deja a medias.
  - La otra placa la copia por el cable, como siempre.
  - Probado en la placa del teclado con dos compilaciones de prueba, la 0.84.2 y la 0.84.3 (no publicadas): se instala con el botón desde una página servida en `localhost`.
- **Cursor lento y a tirones en los dos ordenadores**: no era el firmware. Llegaban 19 datos por segundo en vez de 100, con huecos múltiplos de 7,5 ms, el ritmo de la radio del ratón. Se arregló cambiando de canal el MX Ergo y volviendo.
- **Nada desplaza a nada** (pedido por el usuario): los perfiles llevan un piloto de ancho fijo y su atajo al lado con `<kbd>`; los mensajes y avisos flotan abajo; los avisos de la disposición van sobre el dibujo; las opciones del salvapantallas se apagan en vez de ocultarse; un solo botón comprueba e instala. `tests/page/run.mjs` mide las posiciones antes y después.
- La cabecera muestra un icono de teclado o de ratón en vez de la palabra.

### 0.86.0 (22-12-2026)

- El diálogo del permiso dibuja un teclado con los dos Shift hundiéndose para invitar a pulsarlos. Al pulsarlos de verdad se ponen en verde, y una barra se llena durante el segundo que hay que mantenerlos (pedido por el usuario). También sale al instalar una versión.
- Inercia en el scroll: `src/inertia.c`, ajustes 89 a 92, guardados detrás de la suma de comprobación: ahí las demás versiones escriben ceros, que valen por los de serie, y no se pierde nada al subir ni al bajar de versión. Funciona en la placa del ordenador activo, sobre lo que de verdad le llega como rueda, y no en modo juego. Prueba nueva `inertia`. La 0.85.1 de prueba tenía solo la duración; tras probarla, el usuario pidió detección, velocidad y pararla con un clic.
- El logo enlaza a la web; conectado, en otra pestaña, para no perder la conexión ni lo que esté sin guardar.
- **El cursor no se pierde en un ordenador que no está** (pedido por el usuario): cada placa dice en el latido si su ordenador está despierto, dormido o apagado (`src/presence.c`), y lo repite en cuanto cambia. Un lado compartido con un ordenador dormido o apagado hace de borde; empujar contra él despierta al dormido. Si se apaga el ordenador activo, o su placa se queda sin corriente, el cursor pasa al otro a los pocos segundos. Con una placa de una versión anterior, que no lo dice, todo sigue como antes. Pruebas: `presence` y casos nuevos en `layout`. Suspendido y apagado con corriente en el USB se ven igual.
- En la 0.85.2 no detectaba un Mac apagado: al apagarse resetea el bus, y eso no cambia `tud_connected` (solo cambia al desenchufar) pero sí `tud_mounted()`. Device muestra ahora cómo ve cada placa a los dos ordenadores y la versión de la otra placa (campos 93 a 95, de solo lectura), y se refresca cada 2 s mientras alguien mira.
- La 0.85.3 de prueba no apareció en el USB del Mac keyboard la primera vez. Instalada de nuevo con el mismo código y `DISABLE_FW_UPGRADE` a 1, arrancó bien. La causa no se conoce: pudo ser puntual, o depender de la copia entre placas, que era la única diferencia.
- El cursor se quita una sola vez a un ordenador apagado, y nunca en los primeros 5 s tras arrancar: si el usuario vuelve con el atajo, se respeta.
- `tud_mounted()` tampoco bastaba: con el cable del ordenador fuera y la placa alimentada por otro lado, seguía diciendo que sí (TinyUSB fuerza la detección de VBUS en el RP2040). Ahora se mira si avanza el número de trama del USB, que un ordenador encendido manda cada milisegundo. Dormido y desconectado se ven igual, así que si se usa el ratón o el teclado y no despierta en 5 s, cuenta como apagado.
- El cruce lo decide la placa del ratón, y preguntaba siempre por el ordenador de la otra placa: con el suyo desconectado, dejaba cruzar a él. Ahora pregunta por el de destino (`can_cross_to`). La prueba tenía el mismo error.

### Sin publicar

- Logo con los colores de las dos salidas: el conejo naranja y «Hopper» verde azulado, en la página y en la landing (pedido por el usuario).
