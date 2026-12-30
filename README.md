# Applehead Re-Experience

Proyecto de recompilación estática a PC (Windows x64) de ***Michael Jackson: The Experience* (Xbox 360)**, diseñado para correr de forma nativa sin emulación de CPU/JIT y con soporte híbrido para **Kinect** (físico v1 o **Virtual Kinect** con mouse y teclado) y **micrófono** (planeado).

> [!IMPORTANT]
> **Necesitas tu propia copia legal del juego.**
> - Este repositorio **no incluye** ni incluirá archivos del juego (`Default.xex`, `.iso`, paquetes GOD/SVOD, música, videos, texturas ni claves de consola).
> - Cada usuario aporta los archivos extraídos de su propia copia original en `assets/` (ver [`assets/README.md`](assets/README.md)).
> - Por favor, no pidas ni compartas archivos con derechos de autor ni enlaces de descarga.
> - **Estado (Alpha):** publicado como Alpha temprana `v0.1.0-alpha.7` (pre-release, solo código fuente; sin binario portable hasta cerrar el empaquetado `--prepare` de RecompLauncher). Ver limitaciones conocidas en el CHANGELOG.

---

## Estado actual (`v0.1.0-alpha.7`)

Versión **Alpha temprana** compilada en `out/build/win-amd64/Release/Applehead Re-Experience.exe` (consulta el historial completo y benchmarks en [`CHANGELOG.md`](CHANGELOG.md) y [`docs/native-x-renderer-applehead.md`](docs/native-x-renderer-applehead.md)):

- [x] **Renderizado nativo con [`NativeXRenderer`](https://github.com/ElGuslml/NativeXRenderer) (Vulkan) y 1 % low ~57–58 FPS:** activo por defecto (`1.0x` + `SMAA` + `NIS 50 %` + `V-Sync FIFO` + `record_thread` + `display_queue_drain` + guarda SEH `TranslateProtected`), reduciendo **4–6×** la carga CPU del renderizador (`1.59–2.35 ms/frame`), con `0.00 ms` de espera GPU y **`1 % low 56.7–57.9 FPS`** en gameplay pesado (*Bad*), manteniendo **Direct3D 12** y **Vulkan (Xenos)** como respaldo seleccionable.
- [x] **Audio estable sin cortes en canciones:** modo predeterminado **`Sin cortes (Recomendado)`** (`apu.callback_min_interval_us = 2500`, cola de `12` cuadros, prioridad Windows `Pro Audio` y `keep_time`), reduciendo los huecos de mezcla XMA **12×** con **`0.0 %`** de periodos vacíos.
- [x] **Packs de texturas HD externos y volcado DDS (`textures/`, `texture_dump/`):** soporte para reemplazar texturas por hash de 16 dígitos (`.png`/`.dds`/`.jpg`/`.tga`), **Recarga en vivo al editar** cada 0.5 s, presupuesto VRAM y extractor `.dds` integrado (con guía en [`LEEME-TEXTURAS.txt`](out/build/win-amd64/Release/textures/LEEME-TEXTURAS.txt)).
- [x] **Nombre de jugador personalizado y estética blanco / azul hielo:** edita tu gamertag (hasta 15 caracteres ASCII) desde `Configuración → General` sin tocar la carpeta de guardado `user/`, con tema monocromático blanco/azul hielo (`#CDE7FF` / `#F5F9FD` / `#0B0F17`) y reinicio condicional solo cuando cambias opciones de arranque.
- [x] **Panorámica Hor+ real y efectos modernos en vivo:** modos `Panorámica / Llenar (Hor+)`, `16:10`, `21:9` y `32:9` sin franjas negras ni estiramiento 3D/HUD; controles en vivo de **Desenfoque / Bloom (Yeti)** (`Original / Reducido / Desactivado`) y **Reflejos del escenario**, más **XeGTAO** calibrado (`ao_radius = 60 cm`) y **Resolución de mapas de sombra** hasta `4.0x`.
- [x] **Configuración completa PC en 8 pestañas (`F2` o botón en pantalla):** **`General`**, **`Pantalla`**, **`Gráficos`**, **`Efectos`**, **`Texturas (Mods)`**, **`Audio`**, **`Kinect y Controles`** y **`Partidas y Carpetas`**.
- [x] **Arranque en 1 clic, barra HUD y Virtual Kinect:** autodetección de `assets/`, botón directo `Configuración` / `Pausa / Guía` / `Saludar`, puntero 1:1 en menús de 1–3 barras y puente dinámico `Kinect10.dll` (`x64`) cuando hay un Kinect v1 conectado.
- [ ] **Pendiente para futuras Alphas/Beta:** verificación visual de la silueta Player Projection con el jugador frente al sensor (frames de profundidad/color ya entregados), validación de puntuación vocal/canto en vivo, soporte Kinect v2 / webcam, empaquetado final para `RecompLauncher` y pruebas extendidas de packs HD de comunidad.

---

## Información verificada del objetivo (Xbox 360)

Inspección realizada sobre copia retail en paquete GOD/SVOD (`TitleID 55530851`):

- **Title ID / Media ID:** `55530851` / `7E956E6D` (`Ver 0.0.0.2`, 1 disco, region-free)
- **Ejecutable (`Default.xex`):** `7,090,176` bytes (`CRC32=0C5557BB`), `ImageBase 0x82000000`, `EntryPoint 0x8273BDB8`
- **Xbox 360 XDK:** `2.0.20353.0` (`D3D9` y `NUI` en `2.0.20353.1`), con librerías estáticas `D3D9`, `D3DX9`, `NUI`, `NUISP`, `XAUDIO2`, `XACT3`, `XMIC`, `XHV2`, `XINP2`, `XMP`
- **Motor real identificado en disco:** **Ubisoft Yeti** (paquetes `.lin` + `AllFats.BIN`, scripts `.script`, shaders `HLSL/Binary/*.cache`), audio **Ubisoft Dare** (`Audio/xenon/Dare/Packages/*.pk/.spk/.lpk`), video **Bink** (`431` archivos `.bik`) y coreografías en `Data/PostureRecording/*.dat` (`184` archivos).

---

## Arquitectura prevista

- **Recompilación y Runtime (CPU/OS/Audio/Xenos):** [`ElGuslml/rexglue-sdk`](https://github.com/ElGuslml/rexglue-sdk) (rama `main`, basada en ReXGlue SDK 0.13 + soporte para micrófonos USB en Windows).
- **Renderizado Nativo en Vulkan:** [`ElGuslml/NativeXRenderer`](https://github.com/ElGuslml/NativeXRenderer) sobre DiligentCore (altas resoluciones, relación panorámica, SMAA/FXAA/FSR/NIS, XeGTAO y reemplazo de texturas por hash).
- **Capa NUI / Kinect:** Fase 1 enfocada en **Kinect v1 (Xbox 360)** cargando dinámicamente `Kinect10.dll` del *Kinect for Windows Runtime v1.8* (`x64`). La arquitectura sigue la estrategia de hooks HLE sobre `Nui*` validada por [`YuutaTsubasa/Free-Riders-Recompiled`](https://github.com/YuutaTsubasa/Free-Riders-Recompiled) para habilitar a futuro **NativeXRenderer**, **Kinect v2** (`Kinect20.dll`) y seguimiento por cámara web local (ONNX MediaPipe + segmentación de jugador para *Player Projection*).
- **Integración con RecompLauncher:** preparada desde el diseño mediante [`recomplauncher.json.template`](recomplauncher.json.template) (se activará como `recomplauncher.json` cuando `AppleheadReExperience.exe`, `--prepare` y los flujos de preparación estén implementados).

Para el análisis técnico completo del motor, las referencias de comunidad y el protocolo Kinect/NUI, consulta [`docs/ARCHITECTURE-AND-RESEARCH.md`](docs/ARCHITECTURE-AND-RESEARCH.md).

---

## Cómo ejecutar y controles sin Kinect (`Virtual Kinect`)

Haz doble clic en **`Jugar Applehead Re-Experience.lnk`** (en la raíz del proyecto) o en **`out/build/win-amd64/Release/Applehead Re-Experience.exe`**. El juego detecta automáticamente tu carpeta `assets/` (y si la moviste, abre un selector de carpeta una sola vez). También puedes iniciarlo por CLI si lo prefieres:

```powershell
& ".\out\build\win-amd64\Release\Applehead Re-Experience.exe"
```

### Cómo funcionan los botones y menús en pantalla (100% con Mouse)
- **Barra de botones abajo a la izquierda:** haz clic directo en **`Configuración`**, **`Pausa / Guía`** o **`Saludar`** sin tener que usar combinaciones de teclado (también puedes abrir Configuración desde **`LANZAR EL CONFIGURADOR DE KINECT (Y)`**).
- **Menús radiales (arriba, en medio o abajo):** mueve el **Mouse** al elemento; la mira se iluminará en **verde/dorado** cuando el juego detecte hover. En pantallas de confirmación de 2 pasos con **Guante Blanco**, mantén **Clic Izquierdo** o desliza un poco al guante; en menús de 3+ botones (fin de canción, selector de temas) apunta directo al que quieras.

| Acción | Mouse / Teclado | Notas |
| --- | --- | --- |
| **Botones en pantalla** | Clic en **`Configuración`** / **`Pausa / Guía`** / **`Saludar`** | Esquina inferior izquierda (muestra FPS en tiempo real). |
| **Wave (Saltar intro / Título)** | Botón **`Saludar`** en pantalla, o `Espacio`/`Enter`/`W` | El saludo automático de intro viene activo por defecto (`--applehead.auto_skip_intro=true`). |
| **Menús radiales** | **Mouse** (apuntar arriba / centro / abajo) | En prompts de 2 pasos, mantén `Clic Izquierdo` para confirmar el Guante Blanco. |
| **Menús con teclado (opcional)** | `Izq`/`Der` (`A`/`D`) + `Arriba`/`Abajo` | Alternativa sin mouse para opciones superiores, guante medio o inferiores. |
| **Pausa / Gesto Guide** | Botón **`Pausa / Guía`**, `Clic Derecho`, `P` o `Esc` | Enfriamiento de 500 ms tras cerrar menús para evitar disparos accidentales. |
| **Overlays PC (opcional)** | `F2` (Config) · `F4` (Avanzado) · `F3` (FPS) · `F7` (Logros) | También accesible con 1 clic en el botón **`Configuración`**. |
| **Poses rápidas en canción** | `1`, `2`, `3`, `4`, `Q`, `E` | Poses de prueba sin Kinect físico conectado. |

### Opciones de línea de comandos (`--applehead.*`)
- `--applehead.perf_profile=performance|balanced|accurate` — perfil GPU (`performance` activa `RTV` sin bloqueo de readback CPU, ideal para 60 FPS; default: `performance`).
- `--applehead.gpu_backend=native|d3d12|vulkan` — renderizador gráfico: `native` activa `NativeXRenderer` (Vulkan nativo); `d3d12` y `vulkan` usan el respaldo Xenos (aplicado antes de inicializar drivers; default: `native`).
- `--applehead.audio_channels=auto|stereo|mono` — mezcla de canales de audio (default: `auto`).
- `--applehead.audio_mode=stable|balanced|low_latency` — perfil de estabilidad/latencia de audio (`stable` espacia callbacks a `2500 us`, `12` frames en cola y prioridad `Pro Audio`; default: `stable`).
- `--applehead.audio_low_latency=true|false` — interruptor heredado (sustituido por `audio_mode`; default: `false`).
- `--applehead.player_name=...` — gamertag mostrado en juego hasta 15 caracteres ASCII sin alterar `user/` (default: vacío = `"User"`).
- `--applehead.custom_textures=true|false` — habilita packs de texturas HD externos desde `textures/` (default: `true`).
- `--applehead.yeti_blur_mode=original|reduced|off` — modo en vivo de desenfoque/bloom del motor Yeti (default: `original`).
- `--applehead.yeti_reflections=true|false` — habilita en vivo el pase de reflejos planares del escenario (default: `true`).
- `--applehead.force_virtual_kinect=true|false` — fuerza `Virtual Kinect` aunque haya un Kinect v1 conectado (default: `false`).
- `--applehead.mouse_cursor_control=true|false` — habilita control del brazo virtual con el cursor dentro de la ventana (default: `true`).
- `--applehead.show_virtual_hud=true|false` — muestra u oculta la barra de botones clicables y la mira HUD (default: `true`).
- `--applehead.aspect_mode=auto|stretch|16:9|16:10|21:9|32:9|4:3` — relación de aspecto con soporte Hor+ panorámico real en `NativeXRenderer` (default: `auto`).
- `--applehead.game_language=0|5|1|...` — idioma XLanguage del juego (`0` = sistema, `5` = Español, `1` = English; default: `0`).
- `--applehead.auto_skip_intro=true|false` — realiza el saludo automático al final del video introductorio (default: `true`).
- `--applehead.auto_start_title=true|false` — secuencia automática solo para pruebas (`kNoSave`, default: `false`).
- `--applehead.log_menu_buttons=true|false` — registra diagnóstico periódico de sectores radiales activos (`kNoSave`, default: `false`).

---

## Cómo importar tu copia del juego

1. **Directo hoy (desarrollo / CLI):** coloca tu copia extraída dentro de `assets/` (con `assets/Default.xex`), o bien apunta directo a tu carpeta extraída, imagen `.iso` (GDFX) o paquete GOD/SVOD mediante `--title.game_root`:
   ```powershell
   & ".\out\build\win-amd64\Release\Applehead Re-Experience.exe" --title.game_root="C:\ruta\a\tu\copia"
   ```
2. **Con RecompLauncher (cuando se active `recomplauncher.json`):** seleccionarás tu `.iso` o carpeta extraída una sola vez desde la interfaz gráfica; RecompLauncher llamará a `"Applehead Re-Experience.exe" --prepare --game={input:game}` sin redistribuir archivos del juego.
3. **DLC / Addons propios:** paquetes personales como *Another Part of Me* (`55530851/00000002/...`) jamás se incluyen en el repo y se montarán localmente desde la carpeta de usuario (`title.game_overlays` / `{data}`).

Este proyecto no está afiliado, patrocinado ni respaldado por Ubisoft, Triumph International / Estate of Michael Jackson ni Microsoft.

---

## Requisitos del entorno (Windows x64)

- **Compilación:** LLVM/Clang, CMake (>= 3.25), Ninja, Git, Python 3 y Windows SDK 10 (`10.0.26100.0` o superior para compilar `NativeXRenderer` con soporte SuperResolution).
- **Gráficos:** GPU compatible con **Vulkan 1.3** (probado inicialmente en objetivo AMD Radeon Vulkan).
- **Kinect v1 (sensor real):** Sensor Kinect de Xbox 360 con adaptador USB/corriente para PC y **Kinect for Windows SDK / Runtime v1.8** instalado en Windows (no redistribuir `Kinect10.dll`).
- **Submódulos:** Clonar recursivamente tras descargar el repo:

```powershell
git submodule update --init --recursive
# Parches locales de Alpha (guarda SEH + ajustes Vulkan); ver patches/README.md
git -C native_x_renderer apply ..\patches\native_x_renderer-shader-guard.patch
git -C native_x_renderer/thirdparty/diligent-core apply ..\..\..\patches\diligent-core-vulkan-patches.patch
```

---

## Licencia y créditos

- La licencia de este proyecto es **GNU GPL v3.0 only** (texto completo en [`LICENSE`](LICENSE)) junto con los términos adicionales de [`ADDITIONAL-TERMS.md`](ADDITIONAL-TERMS.md), exigidos al enlazar `NativeXRenderer`. Ver [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
- Consulta [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) para los avisos y licencias de **ReXGlue SDK**, **Xenia**, **NativeXRenderer**, **Xenia Canary Kinect**, **Free-Riders-Recompiled** y demás componentes.
