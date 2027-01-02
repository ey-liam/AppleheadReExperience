# Changelog

Todos los cambios relevantes de **Applehead Re-Experience** se registran en este archivo.

## [0.2.2] - Beta Publica 5 (Desarrollo local: `0.2.2-alpha.1`)
- **Estabilidad critica en menus (`AppHangB1` al presionar `WASD` / teclas o navegar con el juego activo)**:
  - Introducido `AsyncPadHost` en `src/gamepad_host.h` para mover todas las llamadas a `InputSystem::GetPadInfo` y `InputSystem::SetVibration` fuera del hilo de interfaz (ImGui), exponiendo snapshots cacheados sin bloqueo y eliminando el abrazo mortal AB-BA (`InputSystem::state.mutex` vs `SDL3InputDriver::Pump() -> RunOnUIThread`) mientras el hilo PPC del juego ejecuta `XamInputGetState`.
  - Separadas las entradas de teclado frente a mando en `VirtualKinectHudDialog` (`src/main.cpp`), `DrawKinectTuner` (`src/applehead_overlays.cpp`) y `LauncherHub::PollNavInput` (`src/launcher_hub.cpp`) para activar vibracion tactil solo ante pulsaciones de mando fisico y no al navegar con `WASD` o flechas.
  - Ajustado el orden de arranque en `OnInit()` (`src/main.cpp`): `RefreshPadInfoBlocking(&GetInput())` corre en el hilo UI antes del bucle principal, y `StartAsyncHost(&GetInput())` se lanza al final de `OnInit()` despues de `StartLauncherHub()`, mientras `OnStop()` detiene limpiamente el hilo asincrono tras `BeginStop()`.

## [0.2.1] - Beta Publica 4 (Desarrollo local: `0.2.1-alpha.1`)
- **Estabilidad critica en transicion Hub -> Vulkan (`NativeXRenderer`)**:
  - Invalidacion segura de texturas de Dear ImGui (`ImTextureData`) al cerrar el presenter previo del Launcher Hub y al desacoplar el titulo (`native_x_renderer/src/driver.cpp`, `docs/native_x_renderer_hub.patch`), eliminando la lectura tras liberacion (`0xC0000005` / `IM_ASSERT`) al iniciar el juego desde el Hub.
  - Registro de propiedad en vivo (`live_textures_`) en `Overlay` (`native_x_renderer/src/overlay.h` y `overlay.cpp`) y reinicio preventivo del atlas de texturas en `VirtualKinectHudDialog::Draw()`.
  - Correccion de `resources/applehead.rc` para usar las macros `APPLEHEAD_VERSION_MAJOR/MINOR/PATCH/TWEAK` y reportar `0.2.1` / `0.2.1-alpha.1` en propiedades de Windows y volcados de diagnostico.
- **Compatibilidad pulida y control nativo completo con mandos (`Xbox`, `PlayStation`, `Nintendo Switch`, `SDL3 Genericos`)**:
  - Polling unificado multi-slot (`0..3`) en `src/gamepad_host.h` junto a `hid.shared_pads=true`, `hid.drivers=sdl3,xinput` y reaccion a conexion/desconexion en los 4 puertos de jugador.
  - Cambio dinamico automatico entre iconos de **Xbox**, **PlayStation**, **Nintendo Switch** y **Teclado** segun el ultimo dispositivo activo (con opcion de forzado manual en el Hub, menu avanzado y `recomplauncher.json`).
  - Navegacion espacial 2D en `src/shape360_menu_mod.cpp` con ajuste de borde (`wrap-around`), desplazamiento rapido con `LB` / `RB` en carruseles y disparo de estados nativos Flash `"Hover"` / `"Idle"` en botones 3D del motor Yeti.
  - Control dual de brazos (Stick Izquierdo y Stick Derecho simultaneos) y poses de baile en **Kinect Virtual** durante canciones (`A/B/X/Y`, `LB/RB`, `LT/RT`), ademas de comportamiento contextual del boton `Start` (Inicio -> Wave, Menu Principal -> Ajustes, Carrusel -> Confirmar, Cancion -> Pausa).
  - Vibracion tactil sutil en menus del juego, Hub y **Configurador Kinect (`Y`)**, ademas de navegacion completa con mando en `DrawKinectTuner` y scroll por stick/cruceta en `DrawRecompCredits`.
- **Correccion del Launcher Hub (`Controles`)**:
  - Solucionada la desalineacion de indices entre la columna de dispositivos y el panel central, agregando la nueva pestana **`Mando / Control`** con probador en vivo (joysticks, gatillos, botones y boton **Probar vibracion**), selector de iconos y zona muerta configurable (`15 %` - `38 %`).

## [0.2.0] - Beta Publica 3 (Desarrollo local: `0.2.0-alpha.1`)
- **Soporte nativo para Kinect v2 (Xbox One / Windows `Kinect20.dll`)**:
  - Puente COM dinamico sin librerias estaticas del SDK (`src/kinect_v2_backend.cpp`) con deteccion en vivo, remapeo anatomico de 25 a 20 articulaciones del formato Xbox 360 (`SpineShoulder -> SHOULDER_CENTER`), video a color `1080p -> 640x480` y mapa combinado de profundidad + mascara corporal `512x424 -> 320x240` para proyectar tu silueta dentro del escenario.
- **Rastreo por Webcam multiplataforma en 3 niveles (`src/webcam_tracker.cpp`)**:
  - **Nivel 1 - Legacy Sensor Open Source (`ItsVexor`)**: lectura directa de memoria compartida V2/V1 (`Local\LegacyWebcamKinectPoseV2`, `Local\LegacyWebcamKinectPose`, imagenes RGB y silueta corporal).
  - **Nivel 2 - Motor nativo ONNX Runtime `v1.20.1` + `MoveNet MultiPose Lightning`**: captura de webcam por SO (Windows Media Foundation sin libs externas / Linux V4L2 `<linux/videodev2.h>`) con inferencia de hasta 2 jugadores simultaneos y generacion de silueta `320x240`.
  - **Nivel 3 - Respaldo por flujo de movimiento**: deteccion basica de postura/saludo sin descargas previas cuando aun no esta instalado el pack de IA.
  - Cambio en caliente entre `Kinect v1`, `Kinect v2`, `Webcam` y `Kinect Virtual` desde el Launcher (`Controles`), Configurador (`Y` / `Triangulo`) y menu avanzado (`F2`).
- **Gestor integrado de requisitos y SDKs oficiales (estilo *LegacyDownloader*)**:
  - Verificacion automatica de **Kinect SDK v1.8**, **Kinect SDK v2.0 (1409)**, **Visual C++ Redistributable 2015-2022 (x64)**, **Vulkan Runtime**, **Pack Webcam IA (ONNX Runtime + MoveNet)** y **Legacy Sensor Open Source** en `Ajustes -> Requisitos`, tarjetas de `Controles` y banner de aviso en `Inicio`, con descarga e instalacion guiada en 1 clic.
- **Portabilidad host para Linux y macOS + CI automatizado**:
  - Reemplazo de utilidades Win32 en capas host (captura de entrada ImGui en plataformas POSIX, `GetExecutableDir` via `/proc/self/exe` y `_NSGetExecutablePath`, apertura de carpetas con `xdg-open`/`open`, y `auto_updater` multiplataforma via `curl` y paquetes `win64`/`linux`/`macos`).
  - Nueva guia [docs/BUILD-LINUX-MACOS.md](docs/BUILD-LINUX-MACOS.md) y flujo de GitHub Actions `.github/workflows/verify-crossplatform.yml` verificando compilacion C++23 en `ubuntu-24.04` y `macos-15`.
- **Presentacion y documentacion**:
  - Nuevo logotipo vectorial `docs/images/logo.svg`, rediseño completo del `README.md` inspirado en *GHWoR: Ultimate Edition* y creditos actualizados con **Legacy Sensor Open Source**, **LegacyDownloader**, **ONNX Runtime**, **MoveNet** y **Ghidra**.

## [0.1.1] - Beta Pública 2 (Desarrollo local: `0.1.1-alpha.1`)
- **Integración completa con Quiver Launcher y CI de lanzamientos**:
  - Soporte en runtime para variables de entorno `QUIVERLAUNCHER` / `QUIVER_DATA` junto a `RECOMPLAUNCHER` / `RECOMPLAUNCHER_DATA`, permitiendo arrancar directamente con `--play`/`--from_launcher` o abrir el Hub propio sin perder el almacenamiento gestionado (`saves`, `mods`, `textures`, logs y auto-updater).
  - Flujo de GitHub Actions `.github/workflows/quiver-release.yml` que notifica nuevos lanzamientos al endpoint oficial `/api/v1/apps/{slug}/check` de Quiver usando `QUIVER_TOKEN`.
  - Créditos actualizados en el modal in-game y documentación con Quiver Launcher.
- **Validador real de copias de Xbox 360 (`TitleID 55530851`)**:
  - Validación y resolución unificada para carpeta extraída (`Default.xex` `XEX2` + assets del juego), paquete GOD/SVOD (`LIVE`/`PIRS`/`CON ` con `55530851` y `.data/Data0000`, rechazando DLC sueltos como paquete base) e imagen `.iso` (XDVDFS).
  - Detección y rechazo explícito de archivos comprimidos (`.zip`, `.rar`, `.7z`, `.tar`, `.gz`, `.bz2`, `.xz`), carpetas vacías o juegos distintos con reporte exacto de `TitleID` en `--prepare`, onboarding del Hub, `Ajustes -> Partidas` y arranque directo.
- **Launcher Hub y documentación**:
  - Selector dual en onboarding y `Ajustes -> Partidas` para elegir tanto carpeta (extraída o GOD) como archivo (`.iso` o contenedor GOD), mostrando insignia de formato validado y mensaje claro si falta descomprimir o hay error.
  - Añadidas 4 capturas de pantalla `1280x720` en `docs/screenshots/` y guía detallada de formatos soportados y verificación en `README.md`.
  - Adoptado esquema SemVer explícito: correcciones menores en `0.1.x`, actualizaciones grandes de Beta en `0.x.0` y lanzamiento estable en `1.0.0`.

## [0.1.0] - Beta Pública 1 (Desarrollo local: `0.1.0-alpha.19`)

### Añadido y mejorado
- **Navegación directa con mando, teclado y ratón + corrección de bloqueo con `Esc`:**
  - Navegación directa en menús 3D de Shape360 / Yeti con cruceta, joystick izquierdo, flechas del teclado, confirmar (`A` / `Enter` / `X`), atrás (`B` / `Esc`) y clic izquierdo de 1 toque sin simular gestos virtuales.
  - Compatibilidad con controles **Xbox**, **PlayStation**, **Nintendo Switch Pro / Joy-Con** (con opción de intercambio A/B) y **controles genéricos USB** auto-mapeados en SDL3 (`patches/rexglue-sdk-generic-gamepad.patch`).
  - Corrección del bloqueo al pulsar `Esc` más de dos veces consecutivas en menús y sincronización segura de pausa/Guía Kinect.
- **Hub de inicio en 3 columnas (estilo *GHWoR: Ultimate Edition*):**
  - Nuevo diseño de **3 columnas** para *Ajustes* (categorías con íconos vectoriales, lista de controles con indicadores de cambios/recomendado y tarjeta derecha de descripción y radio en vivo), navegable al 100% con teclado y control (`Q`/`E` o `LB`/`RB`, `Z`/`C` o `LT`/`RT`, flechas y `Enter`/`A`) sin advertencias de Dear ImGui.
- **Correcciones gráficas y renderizado de efectos:**
  - Eliminado el fallo de pantalla blanca al reducir o desactivar desenfoque/post-procesado y partículas; unificadas las rutas de resolución, relación de aspecto, HDR, V-Sync y cambio de backend gráfico (`NativeXRenderer` / `D3D12`).
- **RecompLauncher Enhanced y RecompAchievements (`x360`):**
  - Integrado el SDK oficial de **RecompAchievements** (`thirdparty/recomp-achievements/`, puente nativo `src/recomp_achievements_bridge.cpp`) con detección automática de modo silencioso (`quiet`) para evitar notificaciones duplicadas.
  - Enrutamiento automático de `mods/` y `textures/` hacia `{data}` cuando el juego corre administrado por **RecompLauncher** (`RECOMPLAUNCHER_DATA`), y manifiesto `recomplauncher.json` actualizado con entrada runtime opcional `nvidia.dlss`, `looks`, `mods.loader = "folder"`, `scene_scale`, `scaling`, `sharpness`, `shadow_scale` y `nintendo_swap_ab`.
- **Menú y carrusel 3D nativo en el motor Yeti / Shape360 (`shape360_menu_mod`):**
  - Botón `OPCIONES` nativo (`FireEntity` + `FireMovieClip` + `FireTextField`) integrado en el Menú Principal 3D con proyección a pantalla en tiempo real, respuesta directa al pasar el ratón o hacer clic, y activación por gesto con Kinect real.
  - Ampliación no destructiva del carrusel 3D de opciones conservando las 5 opciones originales esenciales (*Volumen del micrófono*, *Corrección de pitch*, *Subtítulos*, *Idioma de voces* y *Créditos*), retirando las 3 opciones obsoletas de consola (*Cambiar perfil*, *Guía de Kinect* y *Unidad de almacenamiento*) e integrando ajustes directos de PC (*Nombre de jugador*, *Pantalla*, *Resolución*, *V-Sync*, *Escalado/AA*, *Post-procesado*, *Partículas*, *Modo Foto*, *Configurador de Kinect*, *Micrófono PC*, *Ajustes avanzados* y *Salir del juego* exclusivo del Menú Principal).
  - Pantalla previa de **Créditos del Recompilado** al seleccionar `CRÉDITOS`, seguida automáticamente por los créditos originales del juego.
  - Apuntado mejorado en menús inferiores (como listas de 3 barras y opciones en la mitad inferior de la pantalla) para evitar perder el enfoque al bajar el cursor.
  - Soporte declarativo de mods de menús mediante `menu_patches.toml`.
- **Gráficos avanzados, rendimiento en iGPU, partículas y Modo Foto (`F8` / `L3 + R3`):**
  - Integración completa de **NativeXRenderer** sobre Vulkan con **SMAA**, **FXAA**, **AMD FSR 3.1** (Nativo, Calidad, Equilibrado, Rendimiento, Ultra Rendimiento), **NVIDIA DLAA / DLSS 3.10** (modelos Transformer y CNN) y **Frame Generation (AMD FSR 3.1)**.
  - Botón directo **Optimizar 60 FPS (GPU integrada / Laptop)** tanto en el Hub como en el menú avanzado de Gráficos.
  - Modo **DXGI Swapchain** compatible con **Windows 11 Auto HDR** y **NVIDIA RTX HDR**.
  - Ruta de cámara/proyección y cámara libre sin mutexes en el bucle de render (`std::atomic` + seqlock), más captura de vista previa Kinect bajo demanda únicamente cuando el Configurador está abierto.
  - Control en tiempo real de densidad de partículas del escenario, pases de desenfoque/post-procesado y reflejos planares del motor Yeti.
  - **Modo Foto / Cámara Libre 3D** con 6 grados de libertad, zoom FOV y ocultamiento total del HUD (`H`).
- **HUD superior izquierdo por íconos vectoriales y Configurador de Kinect (`Y` / `Triángulo`):**
  - Nueva barra minimalista en la esquina superior izquierda con íconos vectoriales propios para **Ajustes**, **Configurador de Kinect** (con indicador de estado en vivo), **Pausa / Guía**, **Saltar / Empezar** e indicador compacto de FPS.
  - Corrección del aviso de límites de Dear ImGui en la pestaña **Ajustes** del Hub de inicio.
  - Inicio en pantalla de título y salto opcional de la cinemática inicial con **`Enter`**, **`A`** (Xbox / Nintendo) o **`X`** (PlayStation), reescribiendo textos dinámicos en las rutas Flash (`Gear::String` -> `FireWString` y cadenas localizadas) según el dispositivo detectado.
  - **Configurador de Kinect interactivo (`Y` / `Triángulo`)** con vista previa en vivo de cámara/profundidad y esqueleto, telemetría de distancia, guía oficial de espacio/iluminación y selector entre *Kinect Real (v1)*, *Kinect Virtual* y *Webcam (En desarrollo)*.
- **Auto-Actualizador y RecompLauncher SDK v1:**
  - Verificador y actualizador automático desde GitHub Releases (desactivado automáticamente bajo `RECOMPLAUNCHER=1`).
  - Manifiesto `recomplauncher.json` (`format: 1`) completo con `inputs`, `prepare`, `start --from_launcher`, `config`, `saves`, `folders`, `settings` y `actions`.
