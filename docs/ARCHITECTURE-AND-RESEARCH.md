# Arquitectura e investigación técnica: Applehead Re-Experience

Este documento consolida la investigación técnica realizada para **Applehead Re-Experience** (recompilación estática a Windows x64 de *Michael Jackson: The Experience* para Xbox 360), combinando la auditoría legal, el protocolo Kinect/NUI, la evaluación de proyectos comunitarios y la inspección directa del paquete real `55530851` y su `Default.xex`.

---

## 1. Auditoría de licencias y viabilidad técnica (`rexglue-sdk` + `NativeXRenderer`)

### A. Compatibilidad de licencias
Sí **se pueden usar legalmente** ambos componentes juntos en un proyecto abierto:

1. **`ElGuslml/rexglue-sdk` (y `rexglue/rexglue-sdk`):** licencia **BSD 3-Clause** (derivado de Xenia Project, también BSD 3-Clause). Permite su uso y modificación manteniendo los avisos de copyright. *Nota:* al compilar enlaza **FFmpeg** (sin GPL/nonfree) y **libmspack** bajo **LGPL 2.1**, lo que exige mantener disponible el código fuente del submódulo para reconstruir las librerías dinámicas.
2. **`ElGuslml/NativeXRenderer`:** licencia **GNU GPL v3.0 only** con [`ADDITIONAL-TERMS.md`](../ADDITIONAL-TERMS.md) (sección 7 de la GPL v3).
   - **Implicación clave:** Si el proyecto enlaza `NativeXRenderer`, el código propio del recompilado debe ser **código abierto bajo GPL 3.0 only** y conservar la atribución literal:
     > `Includes code from NativeXRenderer, Copyright (c) 2026 Gustavo Garcia and the NativeXRenderer contributors: https://github.com/ElGuslml/NativeXRenderer`
   - Sus términos adicionales autorizan explícitamente enlazar con código C++ generado por recompilación estática del juego, datos aportados por el usuario, NVIDIA DLSS/NGX y AMD FidelityFX. En nuestro `ADDITIONAL-TERMS.md` se añade además la carga dinámica de los runtimes oficiales de Windows (`Kinect10.dll` / `Kinect20.dll`).

### B. Compatibilidad técnica con la PC actual
Verificado en el equipo de desarrollo:
- **GPU y Vulkan:** `AMD Radeon (TM) Graphics` con driver Vulkan activo (`amd-vulkan64.json` y `vulkan-1.dll`).
  - *Nota sobre upscalers:* **DLSS / DLAA** requieren GPU NVIDIA RTX y no correrán en una GPU AMD, pero **SMAA, FXAA, AMD FSR 1, CAS, FSR 3.1, NVIDIA Image Scaling (NIS)**, **XeGTAO**, resoluciones panorámicas y reemplazo de texturas sobre Vulkan **sí funcionan** en AMD.
- **Toolchains instalados:** `Windows SDK 10.0.26100.0` (requerido por `NativeXRenderer` CMake para compilar SuperResolution), `clang` / `clang++` `23.1.7`, `cmake` `4.5.2`, `ninja` `1.13.2`, `Git`, `Python 3`, `Node.js`.
- **SDKs de Kinect:**
  - `Kinect SDK v1.8` (`C:\Program Files\Microsoft SDKs\Kinect\v1.8\`, con `C:\Windows\System32\Kinect10.dll` `x64` de `15,046,656` bytes).
  - `Kinect SDK v2.0` (`C:\Program Files\Microsoft SDKs\Kinect\v2.0_1409\`, con `C:\Windows\System32\Kinect20.dll` `x64` de `718,832` bytes).
  - **Importante:** Las DLLs incluidas en juegos de PC de 32 bits (como *Just Dance Offline* `Kinect10.dll` / `Kinect20.dll` `x86`) **no son compatibles** con un binario recompilado `x64` ni deben redistribuirse.

### C. Decisión crítica: GPU Xenos vs. `NativeXRenderer` para Kinect
El checklist oficial de `NativeXRenderer` (`docs/integrating-a-game.md`) establece que **el juego primero debe arrancar y validarse por la ruta Xenos de ReXGlue** antes de activar `gpu.driver = native`.

Además, al confirmar en `Default.xex` que el título enlaza estáticamente **`NUI 2.0.20353.1`** y **`NUISP 2.0.20353.0`**:
- El clasificador corporal original del SDK NUI de Xbox 360 ejecuta shaders en Xenos (`ShadePixelExemplarClassify*`) y lee los resultados en CPU mediante **resolve read-back** y **`memexport`**.
- **`NativeXRenderer` es un renderer rápido en Vulkan sin emulación completa de `memexport`/EDRAM**, y requiere hooks D3D específicos para `D3D9 2.0.20353.1`.
- Por lo tanto usaremos un enfoque en dos etapas:
  1. **Etapa 1 (Validación inicial sobre Xenos):** Llevar `Default.xex` hasta menú / pantalla de título en ReXGlue (con bandera de diagnóstico estilo "no-Kinect" o `PsCamDeviceRequest` simulado) y probar la captura en Xenos.
  2. **Etapa 2 (HLE de alto nivel sobre `Nui*` para desbloquear `NativeXRenderer`):** Siguiendo el patrón probado en `YuutaTsubasa/Free-Riders-Recompiled` (`src/nui_hooks.cpp`), interceptar en C++ las funciones del SDK NUI compiladas dentro del `.xex` para entregar `NUI_SKELETON_FRAME` y máscara de jugador directamente desde **Kinect SDK 1.8 (`Kinect10.dll` x64)**  -- eliminando la dependencia de `memexport` en Xenos y permitiendo usar **NativeXRenderer (Vulkan)** con altos FPS, pantallas panorámicas y texturas custom.

---

## 2. Inspección real del paquete `55530851` y su motor gráfico

### A. Contenedor GOD/SVOD y árbol XDVDFS verificado
La copia local (paquete `55530851\00007000\` en la ruta de descarga del autor) es un paquete Xbox 360 GOD/SVOD (`33` archivos):
- **Cabecera LIVE:** `Magic=LIVE`, `ContentType=0x00007000`, `TitleID=55530851`, `MediaID=7E956E6D`, `DisplayName='Michael Jackson'`, `TitleName='Michael Jackson'`.
- **SVOD:** `features=0x34`, `data_block_count=12718848`, `data_block_offset=1835008`. Firma `MICROSOFT*XBOX*MEDIA` encontrada en `Data0000` en offset físico `0x12000` (`root_sector=36`, `root_size=10240`).
- **Contenido total XDVDFS:** **`1,076` archivos** organizados en:
  - `.bik` (`431` archivos, `3683.53 MB`)  --  videos pregrabados, intros y rutinas (`Bink/`, `Bink_Intro/`, ej. `Bink/APOM_Clip_B1.bik`).
  - `.spk` (`57` archivos, `708.70 MB`), `.pk` (`60` archivos, `138.54 MB`), `.lpk` (`59` archivos, `0.01 MB`)  --  bancos de audio **Ubisoft Dare** en `Audio/xenon/Dare/Packages/` (ej. `bad`, `beat_it`, `billie_jean`, `thriller`, `CommonInit`, `CommonSong`, `MJSchool_*`).
  - `.lin` (`199` archivos, `384.37 MB`) + `AllFats.BIN` (`4,333,238` bytes)  --  paquetes linearizados e índice maestro de **Ubisoft Yeti**.
  - `.dat` (`184` archivos, `88.31 MB`) en `Data/PostureRecording/`  --  datos de postura/coreografía (ej. `AOPOM_M_B1.dat`, `BAD_H_B1.dat`).
  - `.cache` (`75` archivos, `2.51 MB`) en `Common/Shaders/HLSL/Binary/`.
  - `.script` (`2` archivos)  --  `Scripts/Default/Init.script` (`440` B) y `Scripts/Default/MainXbox360.script` (`2,049` B).
  - Archivos raíz notables: `Default.xex` (`7,090,176` B), `Database.xmplr` (`12,771,328` B), `NuiIdentity.bin.be` (`3,272,704` B), `AvatarAssetPack` (`13,799,424` B), `nxeart` (`1,118,208` B), `ww.sku` (`9,779` B).

### B. Hallazgo clave del motor real (corrección frente a fuentes externas)
Aunque diversas fichas en línea atribuyen esta entrega a *Anvil*, los archivos reales de `55530851` demuestran que la versión de Xbox 360 corre sobre **Ubisoft Yeti** (`.lin` + `AllFats.BIN` + `Scripts/Default/*.script` + `Common/Shaders/HLSL/Binary/*.cache`), combinado con audio **Ubisoft Dare** (`Audio/xenon/Dare/Packages/`), **Bink Video** (`.bik`) y coreografías en `Data/PostureRecording/*.dat`.

### C. Cabecera XEX2 verificada de `Default.xex`
- **Tamaño y hashes:** `7,090,176` bytes, `CRC32=0C5557BB`, `SHA256=95152ec40177859c9ad85bc20a2eb49d5c31c72cceaaf7aee9a9f1b2e7db7aec`
- **Cabecera XEX2:** `ModFlags=0x00000001`, `PEDataOff=0x4000`, `SecInfoOff=0xA0`, `OptHeaders=17`, `encryption=1`, `compression=2`
- **Direcciones:** `ImageBase=0x82000000`, `EntryPoint=0x8273BDB8`
- **ExecutionInfo:** `TitleID=55530851`, `MediaID=7E956E6D`, `Ver=0.0.0.2`, `BaseVer=0.0.0.2`, `Disc=1/1`
- **Importaciones (2):** `xam.xex` (`254` registros) y `xboxkrnl.exe` (`421` registros), versión `2.0.20353.0`
- **Librerías estáticas (`24`, XDK `2.0.20353.0` / `.1`):** `LIBCPMT` (`2.0.11886.0`), `D3D9` (`2.0.20353.1`), `D3DX9` (`2.0.20353.0`), `XAUDIO2`, `XAPOBA`, `XNET`, `NUI` (`2.0.20353.1`), `ST`, `XAPILIB`, `XBOXKRNL`, `XONLINE`, `XMP`, `XGRAPHC`, `XHV2`, `XMCORE`, `XACT3`, `X3DAUD`, `XMIC`, `XINP2`, `NUISP`, `XAUD`, `LINK` (`10.0.11886.0`), `C2` (`16.0.11886.0`), `C1` (`16.0.11886.0`).

---

## 3. Cómo implementa Xenia el Kinect (referencia: `ryantimjohn/xenia-canary`, rama `kinect`)

Del análisis directo de `docs/nui.md` y la estructura `src/xenia/nui/` de `ryantimjohn/xenia-canary` (licencia BSD 3-Clause), el runtime estático NUI de Xbox 360 se comunica con `xam` y `xboxkrnl` mediante cuatro capas:

1. **Exports `XamNui*` y Tilt:** `XamNuiGetDeviceStatus` (`status = 3`), `XamNuiCameraElevationGetAngle` (con `status_flags` sin bits de error), `XamNuiCameraTiltGetStatus` (bloque `'XtSs'` de `0x50` bytes con acelerómetro y plano del suelo de `XamNuiCameraRememberFloor`), `XamShowNui*UI` y `XamNuiGetDeviceSerialNumber`.
2. **Mensajes `xam` a la app `0xFE`:** `0x2B001` (keep-alive), `0x2B002` (HUD skeleton frame de `2784` bytes/`0xAE0`), `0x2B003`/`0x2B004` (init/shutdown) y `0x2C009`/`0x2C00C`/`0x2A005-0x2A008` (identidad biométrica; `0x2C009` debe devolver `S_OK`).
3. **Transporte `PsCamDeviceRequest` (`xboxkrnl` ordinal `0x30D`):** `code 0` transiciona de estado `4` (requiere configuración) a `2` (transmitiendo) tras `code 27, 24, 33, 13, 14/11, 25, 15, 35/36`; `code 24` llena una LUT de `8192` enteros `u16`; `code 5` encola 4 buffers de profundidad (`640×480×16-bit`, `0x96000` B) y 4 de color UYVY (`0x96000` B) devueltos vía `STATUS_PENDING` (`0x103`) y `XHostThread`.
4. **Subsistemas auxiliares:** `LDI*` + `XamContentOpenFile` para descomprimir `Database.xmplr` y `NuiIdentity.bin.be`; micrófonos del Kinect vía `XamVoiceGetMicArrayStatus`/`XamVoiceGetMicArrayAudioEx` (256 muestras a 16 kHz) y micrófonos USB vía `ElGuslml/rexglue-sdk` (`apu.usb_microphone_in_turn`).

---

## 4. Evaluación de los 5 repositorios / issues de referencia

| Repositorio / Issue | Qué es y motor | Utilidad para Applehead Re-Experience | Restricciones / notas clave |
| --- | --- | --- | --- |
| **`YuutaTsubasa/Free-Riders-Recompiled`** | Recompilación completa de *Sonic Free Riders* para PC (GPL 3.0). | **Plano principal para Kinect:** hooks HLE sobre `Nui*` (`src/nui_hooks.cpp`, `nui_skeleton.*`), sensores reales Kinect v1 (`kinect_sensor_win32.cpp`) y Kinect v2 (`kinect_v2_win32.cpp`), y webcam opcional con **ONNX Runtime 1.30.0 (MIT)** + modelos **OpenCV Zoo MediaPipe** de pose y persona (**Apache 2.0**). | Su estrategia HLE evita `memexport` en Xenos y permite correr con renderizador nativo; además en nuestro juego habrá que suministrar máscara de silueta/RGB para *Player Projection*. |
| **`fayaz12g/KinectSportsRecomp`** | Prototipo temprano hecho con `XenonRecomp`. | Referencia menor para contrastar nombres o firmas de stubs en juegos Kinect. | `runtime/stubs/generated_kinect.cpp` y los stubs gráficos solo registran logs y devuelven `0`; no implementa captura real de Kinect. |
| **`rjkiv/dc3-decomp`** | Decompilación *matching* de *Dance Central 3* (motor Milo de Harmonix). | **No usable:** es un motor distinto (Milo vs. Ubisoft Yeti) y no es un port/recomp de PC. | Su `README.md` prohíbe expresamente su uso por agentes de IA/LLM: **no se inspeccionó código ni se derivará nada de él**. |
| **`hmxmilohax/dance-central-1-deluxe`** | Mod de *Dance Central 1* para Xbox 360 RGH/JTAG. | Valida la utilidad práctica de un modo/parche **"No Kinect check"** al arranque para probar menús, UI, Bink y audio en emulador/runtime antes de conectar el sensor. | No es recompilación nativa a PC; Xenia se usa solo para pruebas rápidas de desarrollo y menús. |
| **`hedge-dev/XenonRecomp#71`** | Issue comunitaria de 2025 planteando el soporte Kinect en recompilaciones. | Contexto histórico que confirmaba el hueco técnico del clasificador en GPU Xenos. | Sin implementación práctica en ese repo; posteriormente `Free-Riders-Recompiled` (2026) demostró el camino viable vía hooks HLE. |

---

## 5. Comparación ISO (Descargas) vs. copia GOD y resultados del primer build / arranque

### A. Comparación archivo por archivo: ISO de Descargas vs. copia GOD (`55530851`)
Se descomprimió temporalmente en Descargas la imagen `.iso` junto con el addon para compararlos contra `assets/` (y tras comprobar la equivalencia exacta se eliminaron los `.rar`/`.zip`/`.iso` redundantes dejando la carpeta GOD original y `Addon_AnotherPartOfMe`):
- **ISO (`Michael Jackson - The Experience (USA, Europe) (En,Fr,De,Es,It,Nl,Pl).iso`):** `7,838,695,424` bytes (`CRC32=E885122F` en el `.zip`), partición XDVDFS en `0xFD90000` (`root_sector=490892`, `root_size=10240`).
  - **Resultado de la comparación:** **idéntica al 100%** frente a la copia GOD extraída en `assets/`. Contiene exactamente los mismos `1,076` archivos, sin diferencias de tamaño (`Only in ISO: 0`, `Only in GOD: 0`, `Size Diffs: 0`), incluyendo la carpeta de audio `Audio/xenon/Dare/Packages/English` y el mismo `Default.xex` (`7,090,176` bytes, `CRC32=0C5557BB`, `SHA256=95152ec40177859c9ad85bc20a2eb49d5c31c72cceaaf7aee9a9f1b2e7db7aec`). Por ello se conserva `assets/` tal cual.
- **Addon (`Michael Jackson - The Experience - Another Part of Me (World) (Addon)`):** paquete STFS `LIVE` (`55530851/00000002/552789CC804AD3E8B33B62425E6EC0B758024DAF55`, `57,344` bytes, `ContentType=0x00000002`, `Display='Another Part of Me'`), movido a `Michael Jackson 360 K\Addon_AnotherPartOfMe\`; contiene una entrada `AllFats.BIN` de desbloqueo porque los recursos de la canción (`APOM_*`) ya vienen en disco.

### B. Primer build del SDK, `codegen` y arranque en `Release` (verificado el 2026-12-29)
1. **Compilación de `ElGuslml/rexglue-sdk` (`Release`):** configurada con Clang `23.1.7`, Ninja `1.13.2`, CMake `4.5.2` y Visual Studio 2026 BuildTools (`Launch-VsDevShell.ps1` + `-DPython3_EXECUTABLE="C:/Python315/python.exe"` para evitar el alias vacío de Microsoft Store). Instalada en `thirdparty\rexglue-sdk\out\install\win-amd64\bin\rexglue.exe` (`0.14.0.0-dev.unknown`).
2. **Inicialización y análisis estático (`rexglue init` + `rexglue codegen`):**
   - `rexglue codegen AppleheadReExperience_manifest.toml` finalizó en **`18.4s`** con código de salida **`0`** (**`468` archivos escritos** en `generated/default`, `0` errores sin resolver; únicamente 2 avisos de salto `bdz` en `0x826D5288` y `0x826D528C` hacia `0x826D54BC`).
3. **Compilación nativa (`AppleheadReExperience.exe`, `Release`):**
   - Compiló y enlazó `239` objetivos con Clang `23.1.7` (`AppleheadReExperience.exe` de `65,777,664` bytes).
4. **Prueba acotada de arranque (`10s` con `--title.game_root=assets --log.level=info --log.flush_level=info`):**
   - El ejecutable **permaneció estable durante los 10 segundos completos** sin cerrar ni crashear (`out/first_boot_test.log`).
   - Cargó todos los módulos de ReXGlue (`rexfilesystem`, `rexhid`, `rexapu`, `rexui`, `rexgpu`, `rexxam`, `rexxbdm`, `rexkernel`, `rex*-sdl3`, `rexgpu-xenos-d3d12`).
   - Inicializó D3D12 en `AMD Radeon (TM) Graphics` (`vendor 0x1002, device 0x15E7`) y audio SDL3.
   - Cacheó **`47` logros, `47` íconos y `7` idiomas** desde el XEX.
   - Levantó memoria guest (`0x0000000100000000`), hilos de `XAudio2`, registro `XMA` (`0601`) y consultó `d:\dataVersion.txt`.

### C. Prueba visual en ventana (25 s con `--log.level=dev`) y llamadores NUI/Voz mapeados
En la corrida en ventana (`1280x720`, `out/boot_visual_test.log`, `171,986` líneas) con capturas reales:
- **`t = 6s`:** Pantalla de **TRIUMPH INTERNATIONAL , INC** renderizada limpia sobre D3D12.
- **`t = 14s`:** Aviso de autoguardado con el ícono de silueta + mensaje **"To use Kinect's Microphone for gameplay, make sure that Chat Microphone is enabled."**
- **`t = 23s`:** Cinemática introductoria (video + UI en pantalla con el guante y botón **"Wave your hand to skip"**).
- **Eventos del log (`dev`):** Se ejecutaron `BinkThread`, `Dare::AsyncScheduler`, `Dare::HLPLoadingManager`, `Dare::AudioRenderer`, `Dare::XMAStreamManager`, `Dare::StreamStarter` y `Dare::XAudio2VoiceManager`, y el juego consultó `__imp__XamVoiceGetMicArrayStatus` **`169,870` veces** durante los 25 s (además de `NtQueryInformationFile(XFileXctdCompressionInformation)` 30 veces y `XamVoiceSetMicArrayIdleUsers` 12 veces).

**Llamadores `DEFINE_REX_FUNC` mapeados en `generated/default/` (`28` imports NUI/Voz/Cámara/LDI):**
- **Wrappers `Xam` en `0x82747xxx`:** `sub_82747790` (`XamNuiGetDeviceStatus`), `sub_82747430` (`XamShowNuiHardwareRequiredUI`), `sub_82747448` (`XamShowNuiDeviceSelectorUI`), `sub_82747418` (`XamShowNuiGuideUI`), `sub_82747420` (`XamShowNuiSigninUI`), `sub_82747438` (`XamShowNuiMarketplaceUI`), `sub_82747450` (`XamShowNuiMessageBoxUI`).
- **NUI Camera / Tilt / Skeleton (`0x826Cxxxx`-`0x826E9xxx`):** `sub_826D0FE8` (`PsCamDeviceRequest`), `sub_826CEAF0` / `sub_826CED98` / `sub_826CEDF8` / `sub_826CEEA0` / `sub_826CF228` / `sub_826CF2B8` / `sub_826CF490` / `sub_826CF920` / `sub_826CFCE0` / `sub_826D0680` (elevación/tilt/floor), `sub_826CCF88` (`XamShowNuiTroubleshooterUI`), `sub_826DCCD8`..`sub_826E9498` (`XamNuiIdentityGetSessionId`, `XamUserNui*`).
- **Descompresión LDI (`0x8271xxxx`, `0x82979xxx`):** `sub_82715798` / `sub_82979110` (`LDICreateDecompression`), `sub_82714E88` / `sub_82979278` (`LDIDecompress`), `sub_82715798` / `sub_82978FD0` (`LDIDestroyDecompression`).
- **Voz (`0x828Axxxx`):** `sub_828A6208` / `sub_828A7448` / `sub_828A9F78` (`XamVoiceIsActiveProcess`), `sub_828A8268` (`XamVoiceCreate` / `XamVoiceClose`), `sub_828A7A88` / `sub_828A8178` (`XamVoiceClose`), `sub_828A7448` (`XamVoiceHeadsetPresent`), `sub_828A7E18` / `sub_828AC3C8` (`XamVoiceSubmitPacket`).

### D. Implementación Fase 1 de hooks NUI (`Kinect10.dll` + Virtual Kinect) y prueba en ventana de 45 s
Se implementó la primera capa puente HLE en [`src/kinect_nui_bridge.h`](../src/kinect_nui_bridge.h), [`src/kinect_nui_bridge.cpp`](../src/kinect_nui_bridge.cpp) y [`src/AppleheadReExperience_hooks.cpp`](../src/AppleheadReExperience_hooks.cpp) (agregada a [`CMakeLists.txt`](../CMakeLists.txt)):
- **Carga dinámica de `Kinect10.dll` (`x64`):** resuelve vía `LoadLibraryW`/`GetProcAddress` (`NuiGetSensorCount`, `NuiInitialize`, `NuiShutdown`, `NuiSkeletonTrackingEnable`, `NuiSkeletonGetNextFrame`, `NuiCameraElevationGetAngle`, `NuiCameraElevationSetAngle`) y traduce el layout little-endian de Windows (`WinNuiSkeletonData` = `436` B, `WinNuiSkeletonFrame` = `2664` B) a big-endian Xbox 360 (`XboxNuiSkeletonData` = `448` B, `XboxNuiSkeletonFrame` = `2736` B).
- **Fallback automático Virtual Kinect:** si no hay Kinect v1 físico conectado, genera esqueletos de 20 articulaciones a 30 Hz con animación de saludo de mano derecha (`t = 18..30s` o `Espacio`/`Enter`/`W`) y movimiento por flechas.
- **`20` hooks activos vía `REX_HOOK`:** wrappers XAM NUI (`sub_82747790` devuelve `3`, diálogos de error suprimidos `sub_82747430`/`sub_826CCF88`, mensajes `0xFE`) y rutinas NUI de alto nivel (`NuiInitialize` `sub_826D7F90`, `NuiShutdown` `sub_826D5FA0`, `NuiImageStream*` `sub_826CDB30`/`sub_826CE840`/`sub_826CDBD8`/`sub_826CDF00`, `NuiSkeleton*` `sub_826D9BF0`/`sub_826D9D40`/`sub_826D9450`, `NuiCamera*` `sub_826CED98`/`sub_826CF738`).
- **Resultado de compilación y prueba de 45 s (`out/menu_boot_test.log`):**
  - Compiló sin advertencias ni errores (`AppleheadReExperience.exe` = `65,790,464` bytes).
  - En ejecución se dispararon `No physical Kinect v1 detected; running Virtual Kinect fallback (guestFlags=0x80b)`, `NuiImageStreamOpen(type=1, res=2)`, `NuiImageStreamOpen(type=4, res=1)` y `NuiSkeletonTrackingEnable(flags=0x2) ready`.
  - El juego permaneció vivo los 45 s completos sin crashear; las capturas (`t=16s, 26s, 35s, 43s`) muestran el avance continuo de la cinemática introductoria Bink con el guante *"Wave your hand to skip"* sin llegar aún al menú principal porque la cinemática seguía en curso al segundo 43 (siguiente ajuste: validar transición al menú tras el video / afinar el gesto de *wave* o flujo de cámara en `sub_82F8EE40`).

### E. Hito `v0.1.0-alpha.1`: Menú Principal, Selección de Canciones, Configuración PC y Virtual Kinect
Con la ingeniería inversa de la máquina de botones radiales de Ubisoft Yeti y la resolución de fallos críticos de runtime, **`Applehead Re-Experience.exe` (`v0.1.0-alpha.1`)** alcanza estabilidad completa hasta la selección de canciones y menú de opciones sin sensor Kinect conectado (`out/alpha1_final.log`):

1. **Arquitectura verificada de menús radiales (`sub_82E01E40` -> `sub_82DFFEC8` -> `sub_82DFFC00` -> `sub_82DFE168`):**
   - Cada botón valida un sector anular 3D centrado en el pecho del jugador (`cy = 0.17f` en metros Kinect Y-up, `r in [500, 950] mm`, `maxPlaneDist = 350 mm`) usando las muñecas en la tabla interna de Yeti (`j=6` `WRIST_LEFT` y `j=9` `WRIST_RIGHT`).
   - El motor aplica una inclinación fija del sensor de ~22.6° (`tan(22.6°) ~ 0.416`). Compensando la coordenada Z en `ExtendVirtualArm` (`wz = sz + (wy - cy) * 0.416f`), la distancia fuera del plano (`pDist`) cae a `10.3..12.5 mm`.
   - Toda selección usa un patrón en **2 pasos**: hover en `(*)` (~1 s) genera el **Guante Blanco** ~18° más abajo, y bajar levemente al guante (~1.5 s) confirma.
2. **Correcciones definitivas de estabilidad (`src/AppleheadReExperience_hooks.cpp`):**
   - `Hook_NuiIdentityGetEnrollmentInfo` (`sub_826CD280`) enrolla el slot `0` como Xbox User `0` (`{0u, 1u}`), desbloqueando la transición desde *Press/Sign-In*.
   - `sub_82F8FA10` y `Hook_CamToolsDepthRefine` (`sub_82F622F0`) eliminan lecturas nulas al buffer depth en modo solo-esqueleto.
   - `REX_HOOK_RAW(sub_82FED8F0)` valida la cabecera mágica de 6 bytes en `0x82187EC8` antes de deserializar perfiles vacíos, evitando `ACCESS_VIOLATION`.
   - Forwarders XAM UI (`sub_82747450`, `sub_82747448`, `sub_82747420`), `Hook_XamShowNuiGuideUI` (`sub_82747418` -> menú `Configuración`), detours de PlaySpace/postura/wave (`sub_82F5C000`, `sub_82F61B30`, `sub_82F61EC8`, `sub_82F63260`, `sub_82F90E18`) y difusión nativa de `XN_SYS_NUIPAUSE` (`0x0006001Au`).
3. **Menú nativo de Configuración PC (`F2`) y prueba visual de 96 s (`out/alpha1_final.log`):**
   - Menú `GameMenuConfig` en `src/main.cpp` con secciones **Video y Rendimiento**, **Kinect y Controles** y **Guía de Controles sin Kinect**, guardado automático en `AppleheadReExperience.toml` y bloqueo de sangrado de entrada virtual mientras cualquier overlay está abierto.
   - Verificación en ventana `1280x720` (`AMD Radeon (TM) Graphics`, `D3D12`, `60 Hz`, `86` shaders / `130` pipelines): `STILL_ALIVE_AFTER_96S=True`, `65` líneas de log limpias, capturas confirmadas desde *Verifying Track List* (`t=74s`) y Menú Principal (`t=80s`) hasta **`SOLO SONG SELECTION`** (`t=87s`) y **`Configuración`** (`t=93s`).

### F. Hito `v0.1.0-alpha.2`: Telemetría radial para Mouse real, HUD en pantalla, resolución/aspecto real e idioma español
1. **Desbloqueo del paso 2 del Tutorial con mouse real (`sub_82DFFC00` + `kinect_nui_bridge.cpp`):** durante la transición del tutorial donde la cámara panea los botones, `ReportMenuButtonSample` detecta qué brazo tiene sectores activos (`j=6` o `j=9`) sin importar su posición en pantalla, aplica enganche magnético al cursor y permite confirmar sosteniendo Clic Izquierdo una vez aparece el Guante Blanco.
2. **HUD en pantalla (`VirtualKinectHudDialog`):** superposición ImGui no intrusiva con mira verde/dorada cuando el botón responde al hover.
3. **Configuración efectiva en vivo (`src/main.cpp`):** `ui.resolution`/`window_width`/`window_height` redimensionan la ventana en caliente, `applehead.aspect_mode` actualiza `gpu.xenos.present_letterbox` + `present_aspect` + `ui.aspect_ratio`, `gpu.resolution_scale_x` lee `GetText()` para reflejar valores staged, `kernel.user_language = 0` inicia el juego en Español y `Guardar y reiniciar ahora` ejecuta `RequestRestart()`.
4. **Verificación con mouse real de 80 s (`out/alpha2_verify.log`):** `STILL_ALIVE_AFTER_80S=True`, español verificado desde Tutorial hasta **`MENÚ PRINCIPAL`**, hovering real en `(0.56, 0.31)` -> **Guante Blanco** -> **Menú Principal**, apertura/cierre de `Configuración` con `Esc` sin sangrado de `XN_SYS_NUIPAUSE`.

### G. Hito `v0.1.0-alpha.3`: Apuntado inferior multi-botón, Perfil 60 FPS RTV, FXAA y Barra HUD Clicable
1. **Resolución de apuntado en menús multi-botón y zona inferior (`src/kinect_nui_bridge.cpp`):** al ordenar los botones deduplicados por ángulo (`DedupeAndSortButtons`) y limitar la asistencia de Guante Blanco exclusivamente a pares reales de 2 pasos (`size <= 2`), los menús de 3+ elementos (`ELEGIR CANCIÓN` / `REPETIR CANCIÓN` / `MENÚ PRINCIPAL` y `GRUPO`) responden limpiamente desde `[-60°, +55°]`.
2. **Optimización GPU (`RTV` + `FXAA` + lectura pre-`kInitOnly` en `src/main.cpp`):** el perfil `performance` lee `applehead.perf_profile` desde `OnConfigure()` antes de congelar `gpu.d3d12.render_target_path = "rtv"`, desactiva `readback_memexport` y `native_2x_msaa`, habilita `render_target_draw_clears` y aplica `fxaa`, junto con **9 resoluciones de ventana** (`960x540` a `3840x2160`) para lograr nitidez 1080p sin saturar GPUs integradas con escalado 2x de EDRAM.
3. **Acceso en 1 clic (`FindDefaultGameRoot` + `Hook_XamShowNuiTroubleshooterUI` + Barra HUD):** autodetección de `assets/Default.xex` sin argumentos CLI, acceso directo `Jugar Applehead Re-Experience.lnk` y barra ImGui inferior izquierda con `Configuración`, `Pausa / Guía` y `Saludar` (`SetHudPointerCaptured` evita clics al juego subyacente).
4. **Verificación directa (`out/alpha3_verify.log`  --  65 s sin flags CLI):** `STILL_ALIVE_AFTER_65S=True`, autodetección de `assets/` confirmada, pantalla de título a `59 FPS`, apuntado inferior a `GRUPO` (`MANO DER *`) y apertura de `Configuración` haciendo clic directo en pantalla.

### H. Hito `v0.1.0-alpha.4`: Corrección de listas radiales anchos (3 barras) y Configuración PC de 6 secciones
1. **Fix de widgets radiales anchos (`0.0 ± 47.0` en `PRÁCTICA / BAILAR / ACTUAR`):** al inspeccionar `--applehead.log_menu_buttons=true` en *Blood On The Dance Floor* y *Workin' Day And Night*, se confirmó que Yeti evalúa las listas de barras mediante un único sector radial ancho (`half_span = 47°`). Se corrigió el signo invertido en `YetiRangeToElevDeg` (`mid - 180°` izquierda, `-mid` derecha), se dejó el barrido vertical libre para sectores `half_span > 16°` calibrado con `center_ny = 0.28f` y se conservaron botones en estado `5` / wrap `0°/360°` desde `sub_82DFFC00`.
2. **Menú de `Configuración` en 6 secciones (`General`, `Pantalla`, `Gráficos`, `Audio`, `Kinect y Controles`, `Partidas y Carpetas`):** incorpora grupos `kGroup`, detección real de monitores (`IUISystem::GetDisplays`), dispositivos de salida WASAPI (`IMMDeviceEnumerator`) y micrófonos (`IAudioSystem::ListRecordingDevices`), opciones de baja latencia/canales/renderizador pre-aplicadas desde `OnConfigure()` y utilidades para abrir `user/`, `logs/` y limpiar `user/cache/shaders/`, diferenciando claramente qué controles avanzados dependen de la futura integración de `NativeXRenderer`.
3. **Verificación visual (`out/alpha4_verify3.log`, `alpha4_verify4.log`, `alpha4_verify5.log`):** selección confirmada sobre barras superiores, medias e inferiores (`PRÁCTICA`, `ACTUAR`, `GRUPO 3`, `GRUPO 1`, `BAILAR`), renderizado limpio de las 6 secciones y conservación intacta de `user/B13EBABEBABEBABE/`.

---

## 6. Checklist de compatibilidad con RecompLauncher (`ADD-SUPPORT.md` y `DEVELOPERS.md`)

- [x] Confirmar `Title ID` real desde `assets/Default.xex` (`55530851`, `MediaID=7E956E6D`) antes de activar `recomplauncher.json`.
- [ ] Todo el código fuente público en Git como archivos normales (sin zip de fuentes) y sin ningún archivo del juego.
- [ ] Releases portables (`.zip`), **nunca** instaladores `.msi` ni `setup.exe`.
- [ ] Un solo ejecutable (`AppleheadReExperience.exe`) que soporte `--prepare --game={input:game}` (sin ventana, imprimiendo `progress <0..1> <texto>` en UTF-8 y `wrong-input game <motivo>` si el origen es inválido) y arranque directo al juego en Play (`"opens": "game"`).
- [ ] Respetar `RECOMPLAUNCHER=1` (apagar cualquier auto-updater) y `RECOMPLAUNCHER_DATA` (`{data}` para saves, `.toml`, `cache/`, `logs/` y `Mods/`, sin escribir en `%APPDATA%` ni pedir permisos de Administrador).
- [ ] No inventar hashes ni `dumps` de Redump en `recomplauncher.json` sin verificarlos en pruebas reales.
