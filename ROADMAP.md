# ROADMAP: soporte de varios monitores configurable desde la web

Objetivo: que DeskHop soporte disposiciones de monitores arbitrarias (varios por ordenador,
tamaños y resoluciones distintos, HiDPI, cruces entre ordenadores por cualquier borde y
monitores que cambian de ordenador con un switch) configurándolas desde la página web,
sin instalar nada en los ordenadores. No es un desarrollo para un escritorio concreto: el
escritorio de referencia de `RECORD.md` es el caso de prueba.

Decisiones y contexto en [`RECORD.md`](RECORD.md).

## Fase 0 · Prototipo del editor ✅

- [x] Editor visual autónomo en `webconfig/prototype/layout-editor.html` (sin conexión a la Pico).
- [x] Mesa física en cm, monitores arrastrables con ajuste a bordes.
- [x] Perfiles: a qué ordenador pertenece cada monitor y su resolución, por perfil.
- [x] Cruces entre ordenadores calculados (izquierda/derecha y arriba/abajo).
- [x] Disposición en el sistema operativo (puntos/píxeles) derivada de la mesa; vista previa por ordenador.
- [x] Modo "Try the mouse" con punto de llegada en unidades del SO y absolutas.
- [x] SO por salida, límites del firmware, atajo por perfil, arranque desde la configuración actual.
- [x] `mini.js` adaptado (de `jgermade/esp32-wifi-server`) con `$hid` en lugar de `$http`.

## Fase 1 · Verificar en hardware real (antes de escribir firmware)

Con el firmware actual, en cada SO con dos o más monitores:

- [ ] **macOS**: con `Screen Count = 1`, ¿el ratón absoluto llega a todos los monitores o solo al principal (el de la barra de menús)?
- [ ] macOS: ¿el espacio 0–32767 cubre el rectángulo que engloba todos los monitores, en puntos?
- [ ] macOS: ¿se puede cambiar el monitor principal sin permisos de administrador y lo recuerda por combinación de monitores?
- [ ] **Windows**: confirmar que el absoluto solo llega al principal (KB5003637) y si el arreglo de Windows usa píxeles físicos.
- [ ] **Linux** (X11 y Wayland): confirmar que el absoluto cubre todo el escritorio y en qué unidades (lógicas con escala).
- [ ] Probar si presentar el dispositivo como *digitizer*/pen (usage page 0x0D) cambia ese comportamiento en macOS y Windows.

El resultado decide la estrategia de cruce por SO en la fase 3.

## Fase 2 · Formato de configuración en el firmware ✅

- [x] `layout_t` en `src/include/layout.h` (480 bytes, sin relleno, little endian):
  - `display_t`: posición y tamaño físicos (mm, `int16`/`uint16`) y nombre.
  - `profile_t`: dueño de cada monitor (A, B o apagado), resolución por monitor en unidades del SO, monitor principal por salida, atajo y nombre.
  - Límites: 4 monitores por ordenador, 8 en total, 4 perfiles; perfil activo.
- [x] Guardada en las páginas 1–2 del sector de configuración, con su propio magic, versión y CRC32. **Sin subir `CURRENT_CONFIG_VERSION`**: si falta o no es válida se deriva de `screen_count` / `pos` (`layout_from_legacy()`, la misma conversión que `fromLegacy()`), así que nadie pierde sus ajustes.
- [x] Cabe en el sector (comprobado con `_Static_assert`) y el checksum la cubre.
- [x] Protocolo por palabras de 4 bytes: `READ_LAYOUT_MSG` (26), `WRITE_LAYOUT_MSG` (27) a una copia temporal y `COMMIT_LAYOUT_MSG` (28), que valida y responde con código de error e índice. `SAVE_CONFIG_MSG` la graba.
- [x] La otra placa la recibe por el mismo proxy que el resto de ajustes (sin mensaje de sincronización aparte).
- [x] Pruebas en el ordenador: `make -C test`.

## Fase 3 · Lógica del ratón

- [ ] Seguir la posición del cursor en coordenadas de la mesa (o del SO activo) en lugar de solo `pointer_x/y` + `screen_index`.
- [ ] Detectar bordes en X **y en Y**; cruzar solo donde dos monitores comparten borde.
- [ ] Calcular el punto de llegada: posición física → monitor destino → unidades del SO → absoluto 0–32767.
- [ ] Estrategia por SO según la fase 1 (absoluto directo en Linux; arreglo de macOS/Windows extendido a cruces verticales).
- [ ] Atajos de perfil (Left Ctrl + Right Shift + 1..4) y confirmación con el LED.
- [ ] Sustituir la calibración de bordes (`Right Shift + F12 + Y`) por la geometría, o mantenerla como ajuste fino.
- [ ] Respetar `switch_lock`, modo juego, `jump_threshold` y botones pulsados al cruzar.

## Fase 4 · Interfaz web

- [ ] Llevar el editor y `mini.js` a `webconfig/templates/` y generarlos con `render.py`.
- [ ] `$hid` real: conectar, leer y guardar la disposición; leer la configuración actual al abrir.
- [ ] Reorganizar el resto de ajustes en secciones (Ratón, Teclado, Salidas, LED, Salvapantallas) con explicaciones.
- [ ] `render.py`: minificar antes de comprimir y usar `DecompressionStream('deflate-raw')` en lugar de `tiny-inflate` (~4,3 KB menos).
- [ ] Mantener la página por debajo de 64 KB comprimida (hoy 14,4 KB).
- [ ] Prueba en vivo con el dispositivo: mostrar dónde cree el DeskHop que está el cursor.
- [ ] Aviso para revisar las resoluciones si se cambia el escalado en el SO.

## Fase 5 · Documentación

- [ ] README: sección nueva de disposición de monitores y perfiles; quitar o actualizar "Multiple screens per output" y las limitaciones conocidas.
- [ ] Guía de dónde encontrar la resolución en cada SO.

## Preguntas abiertas

- ¿Los cruces deben depender solo de la geometría, o permitir marcar bordes "sin paso" a mano?
- Con monitores de distinto tamaño en el borde, ¿alinear por posición física (lo actual) o estirar proporcionalmente?
- ¿Cómo indicar el perfil activo además del LED (por ejemplo, LEDs del teclado)?
- Interfaz en inglés (como ahora) con traducción posterior, o i18n desde el principio.
