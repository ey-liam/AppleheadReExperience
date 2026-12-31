# Registro de cambios (Changelog) — Applehead Re-Experience

Todas las compilaciones actuales corresponden a fase **Alpha temprana** (enfoque local, estable y jugable sin Kinect mediante **Virtual Kinect**, antes de abrir repositorio público).

---

## `[0.1.0-alpha.14]` — 2026-12-31

### Kinect real: el juego ya acepta al jugador (PlaySpace y postura) y se puede jugar de verdad

- **Por qué no bastaba con que el sensor siguiera al jugador:** en las sesiones reales el host entregaba `tracked=1` y píxeles de jugador, pero las comprobaciones internas del juego `sub_82F5C000` (PlaySpace), `sub_82F61B30` (postura erguida) y `sub_82F61EC8` (de frente) devolvían `0` para el esqueleto real (igual que para el muñeco virtual: dependen de estado interno del tracker que la emulación no rellena). El juego rechazaba al jugador real, no seleccionaba jugador activo y no armaba los gestos de saludo/menú. Los tres detours de `AppleheadReExperience_hooks.cpp` ahora devuelven `1` cuando el sensor real tiene un jugador **detectado** (PlaySpace) o **rastreado** (`tracked=2`, postura), igual que ya se hacía en Virtual Kinect.
- **PlaySpace acepta desde el primer `detected`:** la primera comprobación del juego podía ocurrir ~66 ms antes de que el host entregara el esqueleto `tracked` (log `_050`: `PlaySpace ... forced=false` a las 00:04:34.222 y `tracking player skeleton ... tracked=1` a las 00:04:34.288). Ese primer `0` dejaba el título mostrando «Entra en el área de juego». Ahora la aceptación usa el recuento de esqueletos **detectados** en el último frame real (`HasRealDetectedSkeleton`), y las comprobaciones de postura usan los **rastreados** (`HasRealTrackedSkeleton`).
- **Verificado en vivo (log `_050`, 00:04:26–00:15:11, ~11 min, cierre normal sin crash):** sensor real activo con streams de color (640×480) y profundidad (320×240), el juego muestra al jugador «Liam», el sensor lo rastrea (`tracked=1`) con 6 000–30 000 píxeles de jugador en profundidad, se supera la intro y el título, se entra al menú y a una partida (juicio «BUENO» en pantalla), aparece el menú de pausa («SEGUIR JUGANDO») y el juego se cierra limpiamente.
- **Diagnóstico útil en el log:** primera detección de jugador (`Real Kinect v1 sees a player`), primeras 4 comprobaciones de PlaySpace y 3 de postura con `forced=`, y primer saludo reconocido por el detector del propio juego (`Wave gesture recognised by the game (orig=1, ...)`) además de los disparos sintéticos de Virtual Kinect. `DepthRefine` recibió el buffer real (`CamToolsDepthRefine: populated frame depth buffer @ ... w=320`).
- **Versión de recursos corregida:** `resources/applehead.rc` llevaba `FILEVERSION 0,1,0,6`; ahora coincide con la versión (`0,1,0,14`).

---

## `[0.1.0-alpha.13]` — 2026-12-30

### Streams con el mapeo correcto (color/depth intercambiados) y backoff de inicialización

- **Tipos de stream corregidos (comparado con Free-Riders-Recompiled y Xenia `nui.md`):** MJ abre tipo 1 = **COLOR 640×480** y tipo 4 = **DEPTH 320×240** (enumeraciones del SDK). Alpha.7–12 los tenía cruzados (profundidad 640×480 con `depth<<5` para el tipo 1 y YUY2 320×240 para el tipo 4): por eso la foto de fin de canción salía rayada y la silueta nunca se componía. Ahora: tipo 1 entrega X8R8G8B8 big-endian 640×480 tal cual el host; tipo 4 entrega el packed del sensor (`depth<<3|player`) big-endian sin escalar ni reempaquetar, y `DepthRefine` recibe ese buffer real (320 de ancho).
- **Revierte el lock sostenido durante la rutina del micrófono (Alpha.12):** causó el crash del hilo `MicThread` del juego (`SimpList` llena, lectura guest `0x0`, log `_042`) al bloquear los *polls* de estado de su hilo de audio. Se mantienen las guardas (bloque válido, `count≤64`, rutina en rango y contexto mapeado/no nulo) sin sostener el lock durante la ejecución guest.
- **Backoff de `NuiInitialize`:** tras fallos repetidos (sensor ausente o cámara USB en estado Error), se reintenta como máximo cada 10 s y el aviso se throttlea a 30 s, en vez de martillar el dispositivo cada 2 s. Se recuerda si el sensor ya quedó inicializado para no re-inicializar en cada intento de hot-plug.

- **Crash del `MicThread` del juego con el micrófono activo (logs `_042/_044`):** con lecturas USB fluyendo, el Dare/XACT3 del juego cae a los ~40 s (lectura guest `0x0` en `82680714`, hilo MicThread) aunque el worker del SDK ya no crashea. El SDK ahora entrega a la rutina una **foto estable del bloque** de petición (`request_snapshot_ptr_`) en vez del bloque vivo que el juego reescribe, pero el crash del lado del juego persiste. Por estabilidad, el micrófono USB vuelve a **desactivado por defecto** (como en Alpha.6); sigue disponible en `Configuración → Audio → Micrófono para cantar` (aplica al reiniciar) bajo riesgo conocido hasta resolver la ruta XACT3/voz del juego.
- Fix de compilación Alpha.13 (`;` en `BridgeState`): el primer tag `v0.1.0-alpha.13` se rehízo sobre el commit corregido.

> ⚠️ Nota de hardware (sesión de diagnóstico 2026-12-30): la cámara del Kinect quedó en estado **Error** en el Administrador de dispositivos (`USB\VID_045E&PID_02AE`, `NuiInitialize=0x83010007` con cualquier flag). Si te pasa, desconecta el cable USB/alimentación del Kinect 10 s y vuelve a conectarlo para que se re-enumere; ningún código puede recuperarla por software sin elevación.

---

## `[0.1.0-alpha.12]` — 2026-12-30

### Crash del worker de micrófono por carrera con el bloque compartido del juego (SDK)

- **Causa (`logs _027/_040`, hilo USB Microphones, `lr=BCBCBCBC`, lectura guest `0x24`):** la rutina de completado del juego (`828E8348`) lee `context = *(block+12)` y luego `*(context+36)`. El juego reutiliza un único bloque de control desde su hilo de audio cada pocos ms; el worker lo completaba sin lock, así que la rutina llegaba a leer campos ya reescritos (contexto nulo → `0x0+0x24`). Parche ampliado en `patches/rexglue-sdk-usb-mic-guard.patch`: `mutex_` pasa a `recursive_mutex` y se mantiene tomado durante `CallCompletion` en los tres caminos (`Complete`, `CompleteRead` ya no hace unlock/relock, lecturas fallidas por desconexión), porque la rutina re-entra a `Request()` para encolar la siguiente transferencia. Además `CallCompletion` no despacha si el contexto es nulo o no está mapeado. Verificado: corrida real de 180 s viva, sin crash, con lecturas de micrófono fluyendo (`the title reads it, 8 packets a read`).

---

## `[0.1.0-alpha.11]` — 2026-12-30

### Kinect real: el jugador ahora llega en el slot 0 (bug “no detecta nada”) y se puede saltar la intro

- **Compactación de esqueletos host→guest:** el SDK de Windows entregaba al único jugador en `SkeletonData[4]` (medido: `DiagRealSkel[4]`, `user=0`), pero Yeti lee al Jugador 1 desde el slot 0 — el sensor parecía muerto (sin saludo en la intro, sin menús, sin silueta) aunque los logs mostraran `tracked=1`. `ConvertWinFrameToXbox` ahora compacta los esqueletos rastreados a los slots frontales en orden y asigna `dwUserIndex` = nuevo slot.
- **Plano de suelo saneado:** el host devuelve `vFloorClipPlane.w = 0` cuando su ajuste de suelo no está disponible; sin suelo el PlaySpace rechazaba al jugador. Se sintetiza el plano estándar (sensor a ~1.05 m sobre el suelo según la gravedad medida) y se normaliza la gravedad.
- **Auto-salto de intro y botón Saludar también en modo real:** `ConsumeVirtualWaveTrigger` ya no exige modo virtual para los disparos manual/automáticos (`Saludar`, `auto_skip_intro`, `auto_start_title`), y el HUD muestra **Saludar** también con sensor real. Verificado por captura: en real se avanza más allá del video de inicio hasta la pantalla de título, con el jugador en slot 0 (`pos≈1.4–1.7 m`).
- Eliminado el logging diagnóstico temporal de esqueletos.

---

## `[0.1.0-alpha.10]` — 2026-12-30

### DepthRefine con buffer real (sin crash) y botón OPCIONES nativo: investigación

- **`CamToolsDepthRefine` vuelve a correr el original en modo real, sin crashear:** el crash de Alpha.7 (`_025`, lectura guest `0x2A` en `82F62480`) era porque el original lee la profundidad desde `*(frame+72)` con stride `*(frame+48)`, campos que en Xbox rellena el kernel NUI y que nadie poblaba. El hook RAW ahora escribe ahí el buffer de profundidad entregado por el puente (guest addr + ancho 640) antes de llamar al original; en Virtual sigue el stub. Verificado en vivo con jugador rastreado: `CamToolsDepthRefine: populated frame depth buffer`, sin crash en esa ruta (el formato guest `depth<<5|player` coincide con el `&7` que el juego aplica a cada píxel).
- **Worker de micrófono, segunda guarda:** además de validar bloque/rutina, `CompleteRead` descarta lecturas con `count` irreal (>64) que tras una reutilización del bloque habrían desbordado el buffer guest. Diagnóstico con logging de rutinas (`828E8348` control / `828E8928` lecturas, bloques sanos `count=8`): el patrón restante es una carrera del propio juego al reutilizar su bloque de control cada pocos ms; con las guardas, la corrida de diagnóstico de 180 s terminó sin crash.
- **Botón OPCIONES nativo idéntico al juego: investigado, no viable a corto plazo.** Sí existe la ranura dormida (izquierda ~+4.5°, `state5`), pero activarla con texto propio exige mapear los campos de texto/acción del widget radial Yeti (`sub_82DFFC00` solo evalúa hover/ángulos; el texto y la acción viven en la construcción del widget desde scripts `.LIN`) e interceptar su confirmación sin romper el flujo de menús. Riesgo alto de regresiones; se mantiene el botón overlay `OPCIONES ◆` (visible y clicable, verificado por captura en Alpha.9) y queda como trabajo futuro de RE.

---

## `[0.1.0-alpha.9]` — 2026-12-30

### Crash del worker de micrófono (SDK) y botón OPCIONES por fin visible

- **Crash USB Microphones (`log _027`, `lr=BCBCBCBC`, lectura guest `0x24`):** el worker de `rexglue-sdk` completaba lecturas sin validar que el bloque de petición siguiera vigente; si el juego reutiliza/libera el bloque (transiciones de menú/canción), el buffer/rutina leídos son basura `0xBCBCBCBC`. Parche `patches/rexglue-sdk-usb-mic-guard.patch`: `CompleteRead` descarta lecturas cuyo bloque ya no es una petición de lectura válida o cuyo buffer no está mapeado, y `CallCompletion` nunca despacha rutinas fuera de la imagen guest ni a memoria no asignada (mismo criterio que la guarda que el SDK ya tenía para peticiones de control).
- **Botón OPCIONES ◆ visible (verificado por captura):** la firma inicial 1+2 era incorrecta; la telemetría real del menú principal es izquierda=2 con ESCUELA MJ en ~+23° (activo, span estrecho). `IsMainMenuSnapshot` ahora exige esa firma exacta y alimenta `hud.on_main_menu` en modo virtual y real. Captura de verificación: `OPCIONES ◆` dibujado bajo ESCUELA MJ en el menú principal.
- **“Sigo sin verme”:** en la sesión reportada el HUD marcaba `Virtual` (sensor ignorado por `Forzar Virtual Kinect` guardado en el `.toml`, o caída a fallback tras perder el sensor). Los logs confirman que con sensor real la segmentación sí llega (hasta ~77k píxeles de jugador/frame en `_027`); la silueta Player Projection debe verse en selección de canción con el modo real activo.

---

## `[0.1.0-alpha.8]` — 2026-12-30

### Crash de CamTools corregido, streams en hot-plug, foto de fin de canción, botón OPCIONES, ayudas de menú, RecompLauncher y README nuevo

- **Crash con jugador rastreado (`log _025`, hilo CamTools `lr=82F62480`):** reactivar el `CamToolsDepthRefine` original en Alpha.7 provocaba `ACCESS_VIOLATION` (lectura guest `0x2A`) al entrar el jugador en cámara. Vuelve el stub en todos los modos (la corona por esqueleto `sub_82F8FA10` ya cubre ese refinamiento). Verificado en vivo 40 s con jugador rastreado (`tracked=1`, hasta 62k píxeles de jugador en el stream de profundidad), 0 crashes.
- **Streams de imagen en hot-plug:** los streams abiertos mientras el Kinect estaba en modo virtual nunca se armaban. `ArmImageStreamLocked` centraliza la apertura host + asignación guest y se invoca también al activar el sensor real (Initialize y hot-plug); al perder el sensor se invalidan los handles host tras `NuiShutdown`.
- **Foto rayada de fin de canción:** `GetLevelDesc` no rellenaba el formato (`UNKNOWN=0`) y el guest subía el buffer de color con el pitch equivocado. Ahora se reporta `D3DFMT_G8R8_G8B8/YUY2 (29)` para color y `L16 (81)` para profundidad, con tamaño y pitch en la descripción.
- **Botón OPCIONES ◆ en el menú principal:** entrada en el hueco bajo ESCUELA MJ, con el estilo de las opciones nativas, clicable con mouse; se muestra solo en el menú principal (firma de telemetría radial: 1 botón izquierdo + 2 derechos). La telemetría de botones ahora también fluye en modo real para detectarlo con sensor físico.
- **Ayudas de menú completadas:** textos `help` (panel derecho) para resolución/intensidad XeGTAO, presupuesto VRAM de packs, hashes de texturas y las tres opciones del micrófono (dispositivo, ganancia y audio puro), explicando qué hace cada cosa y cuándo aplica.
- **RecompLauncher (`recomplauncher.json` + modos headless):** entrada personalizada `REX_TITLE_APP_MAIN` con `--prepare --game=<ruta>` (valida la copia: carpeta extraída, paquete GOD o `.iso`; enlaza `assets/` por junction si hace falta; escribe `{data}/prepared.toml`; imprime `progress …` / `wrong-input game …`) y `--play --game=<ruta>` (reescribe a `--title.game_root`). `recomplauncher.json` actualizado al formato vigente (`repo: ey-liam/AppleheadReExperience`, `check.ids: ["55530851"]`).
- **README reescrito** con la estructura de GHWoR Ultimate Edition (badges, pasos de inicio, funciones, tabla de pestañas, controles sin Kinect, build, tips, known issues, créditos).

---

## `[0.1.0-alpha.7]` — 2026-12-29

### Kinect real: frames de profundidad/color al juego (Player Projection) y micrófono USB por defecto

- **Streams de imagen reales (`src/kinect_nui_bridge.{h,cpp}`, `src/AppleheadReExperience_hooks.cpp`):** antes `NuiImageStreamGetNextFrame` devolvía siempre `E_NUI_FRAME_NO_DATA`, así que el juego jamás recibía profundidad y no podía dibujar la silueta del jugador. Ahora el puente abre en `Kinect10.dll` los streams host correspondientes (profundidad+índice de jugador 320×240 y color 640×480, inicializando el sensor con las flags `DEPTH_AND_PLAYER_INDEX|COLOR|SKELETON`), convierte cada frame al formato guest (profundidad 640×480 `depth<<5|playerIndex` big-endian con upscale 2×; color 320×240 YUY2) y lo entrega en un `NUI_IMAGE_FRAME` guest sintetizado con su `INuiFrameTexture` (vtable con thunks `LockRect/GetLevelDesc/BufferLen/Pitch/UnlockRect` vía `AllocateThunk`, doble buffer de píxeles). Verificado en vivo 50 s: ambos streams entregan frames (`First image frame delivered to guest (type=1/type=4)`), 0 crashes. *Pendiente de verificación visual por el usuario: pararse frente al sensor y confirmar que la silueta Player Projection se dibuja en menús.*
- **`CamToolsDepthRefine` (`sub_82F622F0`) ya no está stubbeada en modo real:** se convirtió en detour que solo devuelve 0 en Virtual Kinect y ejecuta el original con sensor real.
- **Micrófono USB activado por defecto (`src/main.cpp` — `OnConfigure` + `Configuración → Audio`):** el default del SDK era `""` (desactivado), por lo que el juego arrancaba sin micrófono. Si no hay valor guardado se aplica `apu.usb_microphone_1 = 'default'` (dispositivo de grabación predeterminado de Windows: laptop/USB/Kinect). Verificado: `USB microphone 1: opened ... the title reads it` sin pasar flags CLI. Cambiar de dispositivo (laptop/USB/Kinect) en el menú ahora marca **“Aplica al próximo inicio”** y activa el botón de reinicio (el backend lee el dispositivo una sola vez al arrancar); el centinela `none` = Desactivado explícito. Ganancia y audio puro igual.
- **Nota:** si `Configuración → Kinect y Controles → Forzar Virtual Kinect` está activado, el sensor real se ignora aunque esté conectado (guardado en el `.toml`).

---

## `[0.1.0-alpha.6]` — 2026-12-29

### Audio sin cortes, 1 % low ~57–58 FPS, packs de texturas HD, panorámica Hor+, efectos modernos y tema monocromático blanco/azul hielo

- **Audio anti-cortes (`src/main.cpp` — `ApplyAudioInitSettings` + `applehead.audio_mode`):**
  - El intervalo predeterminado `0` permitía ráfagas de callbacks en Windows (`~0.1 ms`), provocando huecos en el decodificador XMA de Yeti (**`74`** huecos totales / **`24`** cada 30 s en gameplay). Con **`Estabilidad y sincronía de audio`** en **`Sin cortes (Recomendado)`** (`apu.callback_min_interval_us = "2500"`, `apu.max_queued_frames = "12"`, `apu.thread_priority = "true"` MMCSS `Pro Audio`, `apu.keep_time = "true"` y `apu.keep_time_device_gaps = "true"`), los huecos bajaron **12×**: **`0` huecos y `0.0 %` periodos vacíos** los primeros 30 s y solo **`3` huecos con frames disponibles en 30 s** (`6` desde el inicio, `0` dips, `0.0 %` de `5627` periodos vacíos) durante *Bad* (`out/verify_a6_audio_perf.log`).
- **Fluidez real a 60 FPS (`src/main.cpp` — `OnConfigure`):**
  - Corregido el *frame pacing* en `NativeXRenderer` activando por defecto `native_x_renderer.present_mode = "vsync"` (`VK_PRESENT_MODE_FIFO_KHR`), `record_thread = "true"`, `display_queue_drain = "true"` y `present_with_swaps = "true"`.
  - Resultado medido en gameplay (*Bad*): CPU del hilo renderizador reducida **4–6×** (`9.08 ms` → **`1.59–2.35 ms/frame`**), espera por GPU en **`0.00 ms`**, intervalo promedio **`16.67–16.69 ms`**, p99 **`17.20–17.63 ms`** y **`1 % low`** elevado de `23.2–37.7 FPS` a **`56.7–57.8 FPS`** (hasta `58.2 FPS` en menú/transición) con `0` frames descartados.
- **Packs de texturas HD externos y herramientas para creadores (`src/main.cpp`, `EnsureCustomTexturesFolderAndGuide`):**
  - Crea automáticamente `<exe_dir>/textures/` y [`LEEME-TEXTURAS.txt`](out/build/win-amd64/Release/textures/LEEME-TEXTURAS.txt) al iniciar y apunta `native_x_renderer.texture_replacements = "textures"`.
  - Nueva pestaña **`Texturas (Mods)`** con carga por hash de 16 dígitos (`.png`/`.dds`/`.jpg`/`.tga`), **Recarga en vivo al editar** (`texture_reload`, cada 0.5 s), presupuesto VRAM (`texture_memory_mb`), **Volcar texturas del juego a DDS** (`texture_dump` hacia `texture_dump/`, verificado con **`448` archivos `.dds`**) y registro de hashes.
- **Nombre personalizado del jugador sin perder partidas (`src/main.cpp`):**
  - Nueva clave `applehead.player_name` enlazada a `kernel.profile_name`: muestra tu gamertag (hasta 15 caracteres ASCII) en la fila **`Nombre del jugador: <nombre>`** en `General` (con diálogo `ShowPrompt`) y en el Menú Principal del juego en lugar de `"User"`, conservando intacta la carpeta de guardado XUID `user/B13EBABEBABEBABE/`.
- **Cambios en vivo vs inicio sin reinicios molestos:**
  - Los ajustes en vivo (`Desenfoque / Bloom (Yeti)`, `Reflejos del escenario (Yeti)`, resolución/modo de ventana, volumen, micrófono, Virtual Kinect) se aplican al instante.
  - Los ajustes de inicio se etiquetan **`Aplica al próximo inicio`**, y el botón **`Reiniciar ahora (cambios pendientes)`** solo aparece dinámicamente (`pending_restart_`) cuando modificas realmente una opción de arranque.
- **Tema monocromático blanco y azul hielo muy claro (`ApplyMonochromeIceTheme` + `VirtualKinectHudDialog`):**
  - Reemplazada por completo la paleta naranja por blanco frío (`#F5F9FD`), azul hielo claro (`#CDE7FF` / `#D8ECFF`), pizarra oscuro (`#0B0F17` / `#16202F`) y retícula azul hielo en la barra HUD.
- **Panorámica Hor+ real sin franjas negras (`src/native_x_renderer_applehead.cpp`, `src/native_x_renderer_profile.cpp`):**
  - Activado `widens_cameras = true` junto con el hook de matriz perspectiva en `SetVertexShaderConstantF` (`sub_825723E0`, `LooksLikePerspective` con filtro de proporción `0.48 < ||x||/||y|| < 0.65`) y envoltura de pases 2D/HUD (`sub_82F872C8` y `sub_82F812A8` con `SetGameAspectBox`). Verificado en `1680x720` (`21:9` Hor+): amplía el escenario lateral sin franjas negras y sin estirar bailarines ni UI.
- **Efectos modernos y calibración Yeti (`src/applehead_gfx_hooks.h`, `src/native_x_renderer_applehead.cpp`, `src/native_x_renderer_profile.cpp`):**
  - Nueva pestaña **`Efectos`** (8 pestañas totales en `Configuración`): **`Desenfoque / Bloom (Yeti)`** en vivo (`REX_HOOK_RAW(sub_82F897C8)` en modos `original`, `reduced` y `off`), **`Reflejos del escenario (Yeti)`** en vivo (`REX_HOOK_RAW(sub_82F89C30)`), **Oclusión Ambiental `XeGTAO`** calibrada a unidades en centímetros del motor Yeti (`p.ao_radius = 60.0f` tras observar `near 199.7, far 69999`), **Resolución de mapas de sombra** (`1.5x`–`4.0x`) y **Post-proceso a resolución base (`D127`)** (`unscaled_screen_fractions = true`, `upscale_resolve_caller = 0x82f694d4`).
  - Nueva pestaña **`Gráficos`** ampliada con **`Escala 3D (HUD nítido)`** (`scene_scale`), **`Hilo de grabación Vulkan`** (`record_thread`) y **`Nitidez de texturas 3D (LOD Bias)`**.
- **Estabilidad de caché de shaders (`native_x_renderer/src/shaders.{h,cpp}`):**
  - Agregada guarda SEH `TranslateProtected` + recuperación automática del `SPIRVShaderTranslator` en workers ante microcódigo corrupto/transitorio de Yeti (complementando `AnalyzeProtected`), resolviendo el cierre al iniciar con `pipeline_storage = true` y caché `55530851.pipelines` (`343` shaders, `456` traducciones, `559` pipelines) — verificado con **`2` arranques consecutivos limpios (`0` crashes, `1 % low 57.3 / 57.9 FPS`)**.
- **Kinect v1 físico — seguimiento completo, suavizado y conexión en caliente (`src/kinect_nui_bridge.{h,cpp}`, `src/AppleheadReExperience_hooks.cpp`, `src/main.cpp`):**
  - Reenvío real de **`NuiSkeletonSetTrackedSkeletons`** (`sub_826D9450`) y **`NuiTransformSmooth`** hacia `Kinect10.dll` (`x64`) + normalización de índice de usuario/enrolamiento (`0`), ya que antes `NuiSkeletonSetTrackedSkeletons` era un stub y el sensor en modo app-controlled (`flags = 0x2`) nunca promovía esqueletos a `TRACKED`.
  - Detección automática en caliente (*hot-plug* cada 2 s si conectas el Kinect después de abrir el juego, y respaldo automático a `Virtual Kinect` si se desconecta) + indicador en vivo en la barra HUD (`Kinect (sin jugador)` / `(detectado)` / `(N jug.)`) y nota de estado en **`Configuración → Kinect y Controles`**. Verificado con sensor real en vivo ([`out/verify_real_kinect.log`](out/verify_real_kinect.log): `sensorCount=1`, `mode=RealKinectV1`, `NuiSkeletonSetTrackedSkeletons` reenviado a `Kinect10.dll`, `0` crashes).

---

## `[0.1.0-alpha.5]` — 2026-12-29

### Integración de NativeXRenderer (Vulkan nativo) — 60 FPS en iGPU y controles de nitidez
- **Motor nativo Vulkan integrado (`CMakeLists.txt`, `src/native_x_renderer_profile.{h,cpp}`, `src/native_x_renderer_applehead.cpp`, `src/main.cpp`):**
  - Enlazado `NativeXRenderer` (`0.12.1`, DiligentCore Vulkan 1.3) junto con un shim ATL mínimo en `cmake/nxr_atl_compat/atlbase.h` (sin modificar `native_x_renderer/thirdparty/diligent-core`).
  - Mapeado completo de structs y 27 entry points D3D del XDK `2.0.20353.0` (`TitleID 0x55530851`), incluyendo `BeginZPass`/`EndZPass` (`0x82580168`/`0x82580460`), `REX_HOOK_RAW(sub_8257CAF8)` para llamadores directos de `ResolveEx` y `scene_resolve_caller` (`0x82f694d4` / `0x82f8d46c`) justo antes del post-proceso y HUD.
  - Verificación con `verify` (observer): **98.4 %** en intro (frame `600`), **96.7 %** en transición (frame `3200`) y **99.4 %** en gameplay 3D completo de *Bad* (frame `3800`, 167/168 draw calls, 0 draws fallidos).
- **Salto de rendimiento medido en AMD Ryzen 7 5825U + Radeon Vega 8 (1080p):**
  - Menú Principal: **46 FPS** (D3D12 Xenos) → **52 FPS** (`1.5x` 1080p nativo + SMAA) → **60 FPS clavados** (`1.0x` 720p + SMAA + NIS `0.5`, GPU 3D `87.7 %`).
  - Gameplay *Bad* (4 bailarines + reflejos): **35 FPS** (D3D12 Xenos, 98.9 % GPU) → **45 FPS** (`1.5x` 1080p + SMAA, **+28.6 %**) → **60 FPS en HUD / 58.7 FPS avg** (`1.0x` + SMAA + NIS `0.5`, **+71 %**, GPU `15.88 ms`).
- **Nuevos controles en `Configuración → Gráficos` (`src/main.cpp`):**
  - **`Renderizador`:** selector entre **`NativeXRenderer (Vulkan · Recomendado)`** (activo por defecto mediante `applehead.gpu_backend = "native"`), **`Direct3D 12 (Xenos · Respaldo)`** y **`Vulkan (Xenos · Respaldo)`**.
  - Sección **`NATIVEXRENDERER (VULKAN)`:** **`Escala de render`** (`Auto`, `1.0x 720p`, `1.25x 900p`, `1.5x 1080p Nativo`, `2.0x 1440p`), **`Antialiasing`** (`SMAA`, `FXAA`, `Desactivado`), **`Escalado de salida`** (`NIS`, `FSR 1.0`, `Bilineal + AMD CAS`), **`Nitidez (Sharpness)`** (`0 %`–`100 %`) y **`Sincronización Vulkan`** (`Automático`, `V-Sync FIFO`, `Mailbox`).
  - Sincronización de `aspect_mode` con `native_x_renderer.fill_screen` / `aspect` y limpieza conjunta de `user/cache/shaders` + `user/cache/native_x_renderer` desde **`Partidas`** (preservando `user/B13EBABEBABEBABE/`).

---

## `[0.1.0-alpha.4]` — 2026-12-29

### Corrección definitiva de menús de 3 barras y menú de Configuración completo (6 secciones)
- **Fix definitivo en listas radiales anchos y menús de 3 barras (`src/kinect_nui_bridge.{h,cpp}`, `src/AppleheadReExperience_hooks.cpp`):**
  - El diagnóstico en vivo (`--applehead.log_menu_buttons=true`) reveló que pantallas como *Blood On The Dance Floor* (`PRÁCTICA / BAILAR / ACTUAR`) y *Workin' Day And Night* usan un **único widget radial ancho** (`0.0 ± 47.0`, `half_span = 47°`), que antes quedaba bloqueado en una sola inclinación por el imán de `side_btns.size() == 1u`, por el filtro de estado 5 (`res & 0x40`) en `sub_82DFFC00` y por una inversión de signo en `YetiRangeToElevDeg`.
  - Restaurado el signo exacto de Yeti (`mid - 180.0f` izquierdo, `-mid` derecho), aceptados widgets que cruzan `0°/360°` y botones inactivos en estado `5`, restringido el enganche magnético únicamente a botones estrechos (`half_span <= 16°`) y calibrado `center_ny = 0.28f` en listas anchas (`0.40f` en menú principal) para que apuntar a **`PRÁCTICA`**, **`BAILAR`** / **`GRUPO 3`**, o **`ACTUAR`** / **`GRUPO 1`** coincida 1:1 bajo el cursor.
- **Menú de `Configuración` estilo GHWoR Ultimate en 6 secciones (`src/main.cpp`, `CMakeLists.txt`):**
  - **`General`:** Idioma del juego (`Auto (Sistema)` + 7 idiomas), Saltar videos de introducción, Barra y botones en pantalla (HUD), Teclas de depuración (`F3` / `F4` / Consola), Notificaciones de logros (`GetText()`), Confirmar al salir y **`Guardar y reiniciar ahora`**.
  - **`Pantalla`:** Detección real de **`Monitor`** (`GetUI().GetDisplays()`), **`Tipo de pantalla`** (Ventana, Sin bordes, Pantalla completa exclusiva), **`Resolución`** (9 presets de `540p` a `4K`), **`Formato de imagen`**, **`Límite FPS`** (`Sin límite`, `30`–`144 FPS`), **`V-Sync`**, **`Sincronizar con refresco del monitor`** y **`Ocultar cursor inactivo`**.
  - **`Gráficos`:** **`Renderizador`** (`Direct3D 12` / `Vulkan`), **`Perfil de rendimiento GPU`** (`performance` RTV, `balanced`, `accurate` ROV), **`Antialiasing (FXAA)`**, **`Escala de resolución 3D`** (`1x`/`2x`/`3x`), **`Filtrado anisotrópico`**, **`Readback de memoria (CPU)`** (`none`/`fast`/`some`/`full`), **`Compilación asíncrona de shaders`**, **`Guardar caché de shaders en disco`** y aviso transparente de funciones futuras de `NativeXRenderer` (`FSR 3.1 / DLSS`, `SMAA`, `Nitidez`, `Sombras`, `Oclusión ambiental` y pestaña `Efectos`).
  - **`Audio`:** Enumeración real WASAPI de **`Salida de audio`** (`IMMDeviceEnumerator`), **`Canales`** (`Automático`/`Estéreo`/`Mono`), **`Volumen`** (`0 %`–`150 %`), **`Silenciar audio`**, **`Silenciar en segundo plano`**, **`Audio de baja latencia`** (WASAPI exclusivo + prioridad Pro Audio + cola corta), **`Mantener sincronía musical`** y sección **`Micrófono USB (Canto)`** (`GetAudio().ListRecordingDevices()`, ganancia `-12..+12 dB` y modo crudo).
  - **`Kinect y Controles`** y **`Partidas y Carpetas`:** botones directos para abrir `user/`, `logs/`, cambiar `assets/` y limpiar únicamente `user/cache/shaders/` sin tocar partidas guardadas.
  - Nuevas claves puente `kInitOnly` (`gpu_backend`, `audio_output_device`, `audio_channels`, `audio_low_latency`) aplicadas en `OnConfigure()` desde `AppleheadReExperience.toml` antes de cargar los drivers.

### Verificación (`out/alpha4_verify3.log`, `out/alpha4_verify4.log`, `out/alpha4_verify5.log`)
- Confirmado visualmente el desplazamiento y selección bajo el cursor sobre menús de 2/3 barras (`PRÁCTICA`, `ACTUAR`, `GRUPO 3`, `GRUPO 1`, `BAILAR`), las 6 secciones de `Configuración` con detección real `1: SONY TV — 1920x1080 (60 Hz)` y dispositivos de audio WASAPI (`STILL_ALIVE=True`, `0` crashes, partidas en `user/B13EBABEBABEBABE/` intactas).

---

## `[0.1.0-alpha.3]` — 2026-12-29

### Mejoras de control, usabilidad y optimización GPU
- **Apuntado hacia abajo y menús de 3+ botones corregido (`src/kinect_nui_bridge.cpp`):**
  - Rango vertical ampliado a `[-60°, +55°]` y ordenamiento descendente de los botones activos en cada lado (`DedupeAndSortButtons`).
  - La asistencia automática de **Guante Blanco** solo se activa en pares reales de 2 pasos (`size <= 2`), eliminando el secuestro hacia arriba al apuntar botones inferiores como `MENÚ PRINCIPAL` al terminar canción o `GRUPO` en el Menú Principal.
- **Botones clicables en pantalla sin depender del teclado (`VirtualKinectHudDialog` en `src/main.cpp`):**
  - Barra compacta abajo a la izquierda con fuente `Manrope SemiBold`, FPS en vivo y botones de **1 clic**: **`Configuración`**, **`Pausa / Guía`** (`TriggerGuidePauseNow()`) y **`Saludar`** (`TriggerVirtualWaveNow()`).
  - Bloqueo limpio del puntero (`SetHudPointerCaptured`) sobre la barra para evitar clics fantasmas en el juego, además de conectar **`LANZAR EL CONFIGURADOR DE KINECT (Y)`** (`Hook_XamShowNuiTroubleshooterUI` / `sub_826CCF88`) al menú PC.
- **Arranque práctico en 1 clic (`FindDefaultGameRoot` + `Jugar Applehead Re-Experience.lnk`):**
  - El ejecutable autodetecta `assets\Default.xex` (o abre un selector de carpeta una sola vez si falta) y se añade el acceso directo raíz `Jugar Applehead Re-Experience.lnk` (`*.lnk` ignorado en `.gitignore`).
- **Optimización de rendimiento GPU y nuevas opciones de video (`src/main.cpp`):**
  - Nuevo **Perfil de rendimiento GPU** (`performance` por defecto con `gpu.d3d12.render_target_path = "rtv"`, `queue_priority = 2`, `readback_memexport = false`, `native_2x_msaa = false`, `clear_memory_page_state = false`, `render_target_draw_clears = true`, y lectura de `perf_profile` desde `OnConfigure` antes de congelar `kInitOnly`; más modos `balanced` y `accurate`).
  - **9 resoluciones de ventana** (`960x540`, `1280x720`, `1366x768`, `1600x900`, `1920x1080`, `2560x1080`, `2560x1440`, `3440x1440`, `3840x2160`) y nuevo selector **`Suavizado de imagen (FXAA)`** (`none`, `fxaa`, `fxaa_extreme`) para nitidez 1080p con escala 3D en `1x` (explicando por qué Xenos EDRAM solo usa múltiplos enteros `1x`/`2x`/`3x`).
  - Configuración predeterminada guardada en `out/build/win-amd64/Release/AppleheadReExperience.toml` (`1920x1080`, `1x`, `fxaa`, `performance`) preservando intacta la carpeta de guardado `user/`.

### Verificación (`out/alpha3_verify.log` — arranque directo sin `--title.game_root`)
- Autodetección de `assets/` confirmada (`STILL_ALIVE_AFTER_65S=True`, 68 líneas limpias), renderizado `RTV + FXAA + 1080p` verificado sin fallos visuales en pantalla de título (`59 FPS`), apuntado inferior a `GRUPO` con mira verde (`MANO DER *`) y apertura/cierre de **`Configuración`** mediante clic directo en pantalla.

---

## `[0.1.0-alpha.2]` — 2026-12-29

### Correcciones clave reportadas en pruebas reales
- **Apuntado real con Mouse en tutorial y menús (`src/kinect_nui_bridge.cpp`, `src/AppleheadReExperience_hooks.cpp`):**
  - El hook silencioso `sub_82DFFC00` (sin logs) alimenta en tiempo real los sectores radiales activos (`j=6` brazo izquierdo y `j=9` brazo derecho) hacia Virtual Kinect.
  - Cuando solo un lado tiene botones activos (como el paso 2 del Tutorial donde la cámara panea el menú), Virtual Kinect selecciona automáticamente ese brazo independientemente de dónde quede visualmente el ícono `(★)` en pantalla y aplica enganche magnético al cursor.
  - Sostener **Clic Izquierdo** después de activar el **Guante Blanco** confirma automáticamente la selección; `VK_LBUTTON` ya no dispara *Wave* accidentalmente cuando hay botones de menú activos.
- **HUD de mano virtual en pantalla (`VirtualKinectHudDialog` en `src/main.cpp`):**
  - Dibuja una mira discreta sobre el cursor que cambia a verde/dorado (`MANO IZQ *` / `MANO DER *` / `MANTEN CLIC / BAJA`) cuando el juego detecta hover, además de una etiqueta discreta en la esquina inferior izquierda (`[F2 Config]`), ocultándose al abrir `Configuración` o `F4`.
- **Resolución, relación de aspecto real e idioma del juego (`src/main.cpp`):**
  - **Idioma en español por defecto:** `kernel.user_language` ahora inicia en `"0"` (sigue al idioma de Windows) y se agrega selector **`Idioma del juego`** (`Auto (Sistema)`, `Español`, `English`, `Français`, `Deutsch`, `Italiano`, `Nederlands`, `Polski`).
  - **Resolución de ventana al instante:** nueva opción **`Resolución de ventana`** (`720p` a `4K`) modificando `ui.resolution`, `ui.window_width` y `ui.window_height` en caliente.
  - **Escala de resolución 3D visible al instante:** lee `GetText()` en `gpu.resolution_scale_x` para mostrar `1x`/`2x`/`3x` inmediatamente al cambiarla, más botón **`Guardar y reiniciar ahora`** (`RequestRestart()`).
  - **Relación de aspecto real en D3D12:** actualiza `gpu.xenos.present_letterbox`, `gpu.xenos.present_aspect` y `ui.aspect_ratio` juntos mediante `applehead.aspect_mode` (`Auto`, `Estirar (Llenar)`, `16:9`, `16:10`, `21:9`, `4:3`).
- **Prevención de sangrado de teclas al cerrar menús:**
  - `Esc` / cierre de overlays ahora aplican enfriamiento de `500 ms` y detección por flanco en `VK_ESCAPE`/`VK_BACK`/`P`/`Clic Derecho`, evitando que cerrar `Configuración` dispare `XN_SYS_NUIPAUSE`.
  - `--applehead.auto_start_title` marcado `rex::kNoSave` para no quedar guardado en `AppleheadReExperience.toml`.

### Verificación (`out/alpha2_verify.log` — 80 s con mouse real, 0 crashes)
- Arranque en español desde Windows (`Tutorial` -> paso 2 con mouse real en `(0.56, 0.31)` -> `Guante Blanco` -> `CONTINUAR` -> **`MENÚ PRINCIPAL`** -> menú `Configuración` con `F2` -> cierre limpio con `Esc` sin disparo de `XN_SYS_NUIPAUSE`).

---

## `[0.1.0-alpha.1]` — 2026-12-29

### Hito principal
- El juego arranca de forma nativa en Windows x64 (`D3D12` / `Xenos` a `60 Hz`), supera el video introductorio, la pantalla de título, selector de perfil/almacenamiento y el **Tutorial completo de Kinect**, entra al **Menú Principal** (`MJ SCHOOL`, `SOLO`, `PARTY`), navega hacia **`SOLO SONG SELECTION`** y abre el **menú nativo de Configuración PC (`F2`)** sin requerir un sensor Kinect físico conectado.

### Identidad, binario y rendimiento
- **Binario renombrado y firmado con recursos propios:** ejecutable de salida cambiado a `out/build/win-amd64/Release/Applehead Re-Experience.exe` mediante `CMakeLists.txt`, con título de ventana `Applehead Re-Experience [Alpha v0.1.0-alpha.1]` (`src/version.h`) e ícono personalizado incrustado (`resources/applehead.ico` y `resources/applehead.rc`).
- **Ajustes predeterminados estables (`src/main.cpp`):** ventana `1280x720`, `gpu.vsync=true`, `gpu.vblank_follows_display=true` (60 Hz), `gpu.xenos.allow_invalid_fetch_constants=true`, `gpu.xenos.async_shader_compilation=true` y `gpu.xenos.store_shaders=true` (en prueba final cargó `86` shaders cacheados en `2 ms` y `130` pipelines en `13 ms`).
- **Menú de Configuración PC (`F2`) y guardado automático:** menú nativo de 3 columnas (`Video y Rendimiento`, `Kinect y Controles`, `Guía de Controles sin Kinect`) construido sobre `GameMenuConfig` que persiste cambios en `AppleheadReExperience.toml` (complementado por el overlay avanzado de ReXGlue con `F4`, estadísticas con `F3` y logros con `F7`).

### Correcciones de estabilidad y crashes (`src/AppleheadReExperience_hooks.cpp`)
- **Perfil Kinect enrollado (`Hook_NuiIdentityGetEnrollmentInfo`, `sub_826CD280`):** enrolla el slot `0` como Xbox User `0` (`{0u, 1u}`), eliminando el bucle infinito entre `XamShowNuiMessageBoxUI` y `XamShowNuiSigninUI`.
- **Modo solo-esqueleto sin buffer de profundidad (`sub_82F8FA10` y `Hook_CamToolsDepthRefine` / `sub_82F622F0`):** evita `ACCESS_VIOLATION` al estimar coronilla o refinar profundidad cuando Virtual Kinect no provee buffer depth crudo.
- **Guardia de deserializador Ubisoft (`REX_HOOK_RAW(sub_82FED8F0)`):** intercepta buffers vacíos o sin la firma de 6 bytes esperada en `0x82187EC8` antes de la dereferencia NULL, devolviendo el código de error controlado `16u`.
- **Forwarders de UI del sistema Xbox 360:** reenvía `sub_82747450` -> `XamShowMessageBoxUI`, `sub_82747448` -> `XamShowDeviceSelectorUI` y `sub_82747420` -> `XamShowSigninUI`, y conecta `sub_82747418` (`Hook_XamShowNuiGuideUI`) al menú de Configuración PC (`F2`).
- **Detours de PlaySpace, postura y gestos (`sub_82F5C000`, `sub_82F61B30`, `sub_82F61EC8`, `sub_82F63260`, `sub_82F90E18`):** mantienen activo el tracking en Virtual Kinect, limpian falsas alertas de inclinación del PlaySpace y permiten disparar gestos *Wave*.

### Virtual Kinect y controles sin sensor (`src/kinect_nui_bridge.cpp`)
- **Geometría radial calibrada para menús de Ubisoft Yeti (`ExtendVirtualArm`):** pivote en el pecho (`cy = 0.17f`) con compensación del ángulo de inclinación interno del motor (~22.6°, `wz = sz + (wy - cy) * 0.416f`), resolviendo el mecanismo real de selección en **2 pasos** de los menús (`(★)` -> aparición del **Guante Blanco** debajo -> confirmación).
- **Notificación de Pausa / Guía (`XN_SYS_NUIPAUSE = 0x0006001Au`):** transmitida al runtime al presionar `Clic Derecho`, `Esc`, `Backspace` o `P` (o durante secuencia automática de prueba).
- **Controles Mouse + Teclado:** puntero de mouse mapeado 1-a-1 a la zona del botón, flechas/`WASD` calibradas para apuntar opciones superiores (`+Arriba`), confirmar guante (`Izq/Der`) u opciones inferiores (`+Abajo`), teclas de saludo (`Espacio`, `Enter`, `W`, `Clic Izquierdo`), poses rápidas (`1`–`4`, `Q`, `E`) y bloqueo de entrada virtual cuando un overlay (`F2`/`F4`) está abierto.
- **Verificación (`out/alpha1_final.log`):** corrida visual completa de 96 segundos (`STILL_ALIVE_AFTER_96S=True`, 0 crashes, log limpio de 65 líneas) validando Menú Principal, entrada a `SOLO SONG SELECTION` y apertura de `Configuración`.

---

## `[0.1.0-alpha.0]` — 2026-12-29

### Infraestructura inicial y primer arranque
- Estructura inicial del proyecto `Applehead Re-Experience` (`TitleID 55530851`, `MediaID 7E956E6D`) con compilación de `ElGuslml/rexglue-sdk` en Windows x64 (`Clang` + `Ninja` + `CMake`).
- Análisis estático y generación de código PPC->C++ (`rexglue codegen`, `468` archivos en `generated/default/`).
- Comparación binaria entre `.iso` y paquete GOD (`1,076` archivos idénticos al 100%) y documentación legal/arquitectónica inicial (`README.md`, `docs/ARCHITECTURE-AND-RESEARCH.md`, `recomplauncher.json.template`).
- Primera versión de `src/kinect_nui_bridge.{h,cpp}` y `src/AppleheadReExperience_hooks.cpp` con carga dinámica de `Kinect10.dll` (`x64`) + esqueleto Virtual Kinect de 20 articulaciones a 30 Hz, logrando arranque estable en `Release` hasta el video introductorio Bink.
