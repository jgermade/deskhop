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

Se hará con **Claude Code en el Mac keyboard** (hay permisos de administrador). Procedimiento en
`RECORD.md` (sesión 2). Con la configuración actual no hay que cambiar nada: las dos salidas
tienen `Screen Count = 1`, así que ya mandan coordenadas absolutas sin el arreglo de macOS.

- [x] Preparar el Mac keyboard: clonar el repositorio, instalar Claude Code y, con Homebrew, `cmake` y el compilador ARM (`arm-none-eabi-gcc` con newlib) para compilar y flashear desde allí.
- [ ] Registrar la disposición de pantallas (`NSScreen`) y la posición del cursor (`NSEvent.mouseLocation`) en el Mac keyboard y en el Mac mouse mientras se mueve el ratón por el DeskHop.

Preguntas, en cada SO con dos o más monitores:

- [x] **macOS**: con `Screen Count = 1`, ¿el ratón absoluto llega a todos los monitores o solo al principal (el de la barra de menús)? → Solo al monitor donde está el cursor, sea o no el principal (Mac keyboard). Falta repetirlo en el Mac mouse.
- [x] macOS: ¿el espacio 0–32767 cubre el rectángulo que engloba todos los monitores, en puntos? → No: cubre solo un monitor, en puntos.
- [x] macOS: con el cursor ya en otro monitor, ¿el absoluto pasa a referirse a ese monitor o devuelve el cursor al principal? → Pasa a referirse a ese monitor.
- [x] macOS: cruce hecho por el propio DeskHop, con movimiento relativo y después absoluto. → Funciona (Mac keyboard, con el modo juego).
- [x] macOS: probar `Screen Count = 2` en el Mac mouse (Samsung ↔ MacBook, cruce horizontal que el firmware actual ya contempla). → Funciona.
- [ ] macOS: repetir las mediciones en el Mac mouse (opcional: el uso ya apunta al mismo comportamiento).
- [ ] macOS: ¿se puede cambiar el monitor principal sin permisos de administrador y lo recuerda por combinación de monitores?
- [ ] **Windows**: confirmar que el absoluto solo llega al principal (KB5003637) y si el arreglo de Windows usa píxeles físicos.
- [ ] **Linux** (X11 y Wayland): confirmar que el absoluto cubre todo el escritorio y en qué unidades (lógicas con escala).
- [ ] Probar si presentar el dispositivo como *digitizer*/pen (usage page 0x0D) cambia ese comportamiento en macOS y Windows.

El resultado decide la estrategia de cruce por SO en la fase 3.

## Versión sencilla: disposición configurable (macOS, sin perfiles)

Rama `disposicion-configurable`. Recorre las fases 2, 3 y 4 con lo mínimo. Diseño en `RECORD.md`.

- [x] Firmware: disposición de hasta 8 monitores (4 por ordenador) en su propia página de flash; sin disposición guardada, todo funciona como antes.
- [x] Protocolo por bloques, enviado a las dos placas y con respuesta de cada una.
- [x] Cruces en los cuatro lados, entre monitores y entre ordenadores. Sustituye a `DH_STACKED_MONITORS`.
- [x] Editor en `config.htm`.
- [x] Probar en hardware con el escritorio de referencia.

## Fase 2 · Formato de configuración en el firmware

- [ ] Estructuras nuevas en `config_t` (borrador):
  - `display_t`: posición y tamaño físicos (mm, `int16`).
  - `profile_t`: dueño de cada monitor (bitmask), resolución por monitor en unidades del SO (`uint16` × 2), monitor principal por salida, atajo.
  - Límites: 4 monitores por ordenador, 8 en total, 4 perfiles; perfil activo.
- [ ] Subir `CURRENT_CONFIG_VERSION` y **migrar** `screen_count` / `pos` / `os` a una disposición equivalente (la misma conversión que `fromLegacy()` del prototipo).
- [ ] Comprobar que cabe en la página de flash de la configuración y que el checksum lo cubre.
- [x] Protocolo: el mensaje clave/valor actual (8 bytes) no basta; añadir lectura/escritura por bloques de la disposición (p. ej. `READ_LAYOUT_CHUNK` / `WRITE_LAYOUT_CHUNK`) con validación en el firmware.
- [ ] Sincronizar la disposición con la otra placa por UART (como `SYNC_BORDERS_MSG`).

## Fase 3 · Lógica del ratón

- [x] Versión provisional del cruce vertical en macOS con disposición fija (`DH_STACKED_MONITORS`): funcionó en el Mac keyboard (10 cruces de 10). Sustituida por la disposición configurable.
- [ ] Seguir la posición del cursor en coordenadas de la mesa (o del SO activo) en lugar de solo `pointer_x/y` + `screen_index`.
- [x] Detectar bordes en X **y en Y**; cruzar solo donde dos monitores comparten borde.
- [ ] Calcular el punto de llegada: posición física → monitor destino → unidades del SO → absoluto 0–32767.
- [ ] Estrategia por SO según la fase 1 (absoluto directo en Linux; arreglo de macOS/Windows extendido a cruces verticales).
- [x] Atajos de perfil (Left Ctrl + Left Shift + 1..4) y confirmación con el LED.
- [ ] Sustituir la calibración de bordes (`Right Shift + F12 + Y`) por la geometría, o mantenerla como ajuste fino.
- [ ] Respetar `switch_lock`, modo juego, `jump_threshold` y botones pulsados al cruzar.

## Fase 4 · Interfaz web

- [ ] Prototipo: ignorar los atajos de perfil si también se pulsa ⌘ u option (la captura ⌘ + control + shift + 4 de macOS los dispara).
- [x] Prototipo: el ejemplo tiene Output A = Mac keyboard y B = Mac mouse. Es correcto: en el dispositivo real también es así (ver `RECORD.md`, sesión 2).

- [ ] Llevar el editor y `mini.js` a `webconfig/templates/` y generarlos con `render.py`.
- [ ] `$hid` real: conectar, leer y guardar la disposición; leer la configuración actual al abrir.
- [x] Cabecera con el nombre del dispositivo, conexión y pestañas (Outputs, Remaps); las dos salidas en columnas bajo la disposición.
- [x] Explicación de cada ajuste de las salidas; las cuatro que sustituye la disposición solo se ven sin ella. Una sola velocidad.
- [ ] Explicaciones de los ajustes comunes.
- [ ] `render.py`: minificar antes de comprimir y usar `DecompressionStream('deflate-raw')` en lugar de `tiny-inflate` (~4,3 KB menos).
- [ ] Mantener la página por debajo de 44 KB comprimida (lo que cabe en la imagen de 64 KB; hoy 30 KB).
- [ ] Prueba en vivo con el dispositivo: mostrar dónde cree el DeskHop que está el cursor.
- [ ] Aviso para revisar las resoluciones si se cambia el escalado en el SO.

## Remapeador de teclado y ratón (pedido el 21-12-2026)

Diseño en `RECORD.md`.

- [x] Origen y resultado: teclas, botones del ratón o combinaciones de ambos. El resultado puede ser «nada».
- [x] Cada remapeo se aplica a la salida A, a la B o a las dos.
- [x] Bloque propio (`BLOCK_KEYMAP`) en su página de flash, con editor en `config.htm`.
- [x] Teclado y ratón en placas distintas: se resuelve en la placa de la salida activa, que ya recibe todo.
- [x] Los atajos del DeskHop van antes, y en modo configuración el clic izquierdo no se puede perder. La captura usa las teclas físicas.
- [ ] Probar en hardware.
- [x] Rueda del ratón, también la inclinación lateral (pedido por el usuario, MX Ergo).
- [ ] Posible ampliación: teclas multimedia.

## Página de configuración en los dos ordenadores (pedido el 21-12-2026)

- [x] El atajo pone en modo configuración las dos placas; se sale a la vez.
- [x] Detectar resolución y posición de los monitores del ordenador donde está abierta la página.
- [ ] Probar en hardware. En el Mac mouse, sin administrador, macOS o Chrome podrían bloquear la unidad o WebHID.

## DeskHopper: nombre propio, releases y actualización desde GitHub (21-12-2026)

- [x] Renombrado a **DeskHopper** en `github.com/jgermade/deskhopper` (público). La licencia GPL-3.0 obliga a mantenerla, conservar los avisos de autoría y publicar el código. El VID/PID 0x1209:0xC000 es del proyecto original.
- [x] `tests/`: todas las pruebas en el repositorio (`tests/run.sh`).
- [x] `build.yml` (main y PR): pruebas y firmware. `release.yml` (manual, mayor/menor/revisión): sube la versión, prueba, compila, etiqueta, crea la release con el `.uf2` y publica la landing.
- [x] Primera ejecución de los dos en GitHub.
- [x] Botón «Check for updates» en la pestaña Device. Comprobado: `api.github.com` y `raw.githubusercontent.com` permiten leer desde la página (CORS); los adjuntos de una versión, no, así que cada release deja el firmware en GitHub Pages, que sí lo permite: `firmware/latest.json` y `firmware/deskhopper.uf2`.
  - Descargar, comprobar la suma, enviarlo por WebHID a la zona de reserva (`FW_STAGING`, 256 KB, hoy sin uso), comprobarlo otra vez y copiarlo. La otra placa se actualiza por el cable.
- [x] Probar en hardware la actualización desde la página: de la 0.84.2 a la 0.84.3 de prueba (21-12-2026).
- [ ] Firmar el firmware, para que la placa solo acepte el publicado. Hoy comprueba que esté entero y sea más nuevo, no quién lo ha hecho.

## Configurar sin modo configuración (pedido el 21-12-2026)

- [x] La conexión WebHID existe también en modo normal, y la página pide mantener los dos Shift un segundo.
- [x] Aviso si la versión de la placa y la de la página no coinciden.
- [x] Probar en hardware: que macOS acepte la conexión nueva en los dos Macs.

## Perfiles de disposición (21-12-2026)

- [x] Hasta 4 disposiciones guardadas en las dos placas, con atajo y selector en la página.
- [ ] Probar en hardware con el switch HDMI: dónde deja macOS el cursor al ganar o perder el DELL.
- [ ] Cambio automático sin depender de la página (lo descarta el usuario): un programa pequeño en el Mac keyboard, un cable desde el switch, o que la placa mande sobre el switch por infrarrojos. Comprobado en el Mac keyboard: deja de ver el DELL al cambiar el switch.
- [ ] Color del teclado (Ducky One 2 SF) según el ordenador o el perfil: sin protocolo conocido, ver `RECORD.md`.

## Inercia en el scroll (pedido el 21-12-2026)

- [x] Tras un impulso rápido de la rueda, la placa sigue mandando pasos cada vez más espaciados (`src/inertia.c`). Se frena al girar al revés, hacer clic, pulsar una tecla, llevar el cursor lejos o cambiar de ordenador. Tres barras en Mouse (duración, detección y velocidad), la opción de que el clic que la para no haga nada más, y una lista y una gráfica para probarla sin guardar.
- [ ] Probarla en los dos Macs con la 0.85.2 de prueba, y elegir los valores de serie.
- [ ] Ver cómo se lleva con el suavizado de macOS: los pasos son enteros, y los finos (*Resolution Multiplier*) no van bien ahí según Ploopy.

## Ordenadores que no están (pedido el 22-12-2026)

- [x] No cruzar a un ordenador dormido o apagado; despertarlo al empujar; pasar al otro si se apaga el activo.
- [ ] Probarlo en la mesa en los dos sentidos (0.85.7 de prueba): apagar, dormir y desconectar cada Mac, y arrancar con uno apagado.

## Fase 5 · Documentación

- [ ] README: sección nueva de disposición de monitores y perfiles; quitar o actualizar "Multiple screens per output" y las limitaciones conocidas.
- [ ] Guía de dónde encontrar la resolución en cada SO.

## Preguntas abiertas

- ¿Los cruces deben depender solo de la geometría, o permitir marcar bordes "sin paso" a mano?
- Con monitores de distinto tamaño en el borde, ¿alinear por posición física (lo actual) o estirar proporcionalmente?
- ¿Cómo indicar el perfil activo además del LED (por ejemplo, LEDs del teclado)?
- Interfaz en inglés (como ahora) con traducción posterior, o i18n desde el principio.
