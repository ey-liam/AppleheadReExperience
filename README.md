<div align="center">
  <img src="docs/images/logo.svg" alt="Applehead Re-Experience" width="520" />
  <h1>Applehead Re-Experience</h1>
  <p>
    <a href="https://github.com/ey-liam/AppleheadReExperience/releases"><img alt="Download for Windows" src="https://img.shields.io/badge/DOWNLOAD_FOR_WINDOWS-v0.2.1--BETA.4-1d6fb8?style=for-the-badge&logo=windows&logoColor=white" /></a>
    <a href="docs/BUILD-LINUX-MACOS.md"><img alt="Linux Support" src="https://img.shields.io/badge/LINUX-BETA_SOURCE-3b7a57?style=for-the-badge&logo=linux&logoColor=white" /></a>
    <a href="docs/BUILD-LINUX-MACOS.md"><img alt="macOS Support" src="https://img.shields.io/badge/MACOS-BETA_SOURCE-4b5563?style=for-the-badge&logo=apple&logoColor=white" /></a>
  </p>
  <p>
    <img alt="Downloads" src="https://img.shields.io/github/downloads/ey-liam/AppleheadReExperience/total?label=DOWNLOADS&style=for-the-badge&color=0f172a" />
    <a href="https://github.com/ElGuslml/NativeXRenderer"><img alt="Powered by NativeXRenderer" src="https://img.shields.io/badge/POWERED_BY-NATIVEXRENDERER-9a3412?style=for-the-badge" /></a>
    <a href="https://github.com/ElGuslml/rexglue-sdk"><img alt="ReXGlue SDK" src="https://img.shields.io/badge/RECOMP_WITH-REXGLUE_SDK-1e3a8a?style=for-the-badge" /></a>
    <a href="https://github.com/ey-liam/AppleheadReExperience/issues"><img alt="Issues" src="https://img.shields.io/github/issues/ey-liam/AppleheadReExperience?label=ISSUES&style=for-the-badge&color=334155" /></a>
  </p>
  <p>
    <a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="44"></picture></a>
    &nbsp;&nbsp;
    <a href="https://quiverlauncher.com"><img alt="Get it on Quiver Launcher" src="https://img.shields.io/badge/GET_IT_ON-QUIVER_LAUNCHER-2563eb?style=for-the-badge" /></a>
  </p>
  <p>
    <strong>Juega <em>Michael Jackson: The Experience</em> (Xbox 360, TitleID 55530851) de forma nativa en PC.</strong><br/>
    Vulkan nativo con 60 FPS+, Kinect v1, Kinect v2, Webcam con IA, microfono USB y soporte de mods.
  </p>
  <br/>
  <img src="docs/screenshots/menu-principal.png" alt="Menu Principal Nativo en Yeti" width="840" />
</div>

<br/>

> [!IMPORTANT]
> **Sin archivos del juego incluidos:** Este repositorio y sus lanzamientos **no incluyen ni redistribuyen** ejecutables originales (`Default.xex`), imagenes de disco (`.iso`), musica, videos ni texturas protegidas. Necesitas tu propia copia legitima de *Michael Jackson: The Experience* para Xbox 360 (`TitleID 55530851`) en carpeta extraida, paquete GOD/SVOD (`55530851/00007000`) o imagen `.iso`. Todas las mejoras corren como una capa externa en memoria sin alterar tus archivos originales.

---

## Inicio rapido por plataforma

| Plataforma / Metodo | Estado | Como empezar |
| --- | --- | --- |
| **RecompLauncher / Quiver Launcher** | Recomendado (Win64) | Instala el juego desde el catalogo o importa `recomplauncher.json`, selecciona tu copia de Xbox 360 y pulsa **Play**. |
| **Windows Portable (x64)** | Listo para jugar (`v0.2.1`) | Descarga el `.zip` desde [Releases](https://github.com/ey-liam/AppleheadReExperience/releases), extrae en una carpeta y abre `Applehead Re-Experience.exe`. |
| **Linux (x86-64 / ARM64)** | Beta (Codigo fuente) | Compila desde codigo fuente con Clang, Vulkan, SDL3 y V4L2. Consulta [docs/BUILD-LINUX-MACOS.md](docs/BUILD-LINUX-MACOS.md). |
| **macOS (Apple Silicon / Intel)** | Beta (Codigo fuente) | Compila con Xcode Clang, MoltenVK y Homebrew SDL3 siguiendo [docs/BUILD-LINUX-MACOS.md](docs/BUILD-LINUX-MACOS.md). |

---

## Requisitos y SDKs oficiales (Gestor integrado en el Launcher)

El Launcher Hub incluye un gestor de requisitos en **`Ajustes -> Requisitos`** y tarjetas por sensor dentro de **`Controles`** (inspirado en *LegacyDownloader*): detecta automaticamente que falta en tu equipo y permite descargar e instalar los paquetes oficiales con un clic.

| Requisito / SDK | Para que sirve | Disponibilidad | Descarga / Enlace oficial |
| --- | --- | --- | --- |
| **Microsoft Kinect Runtime / SDK v1.8** | Sensor fisico **Kinect de Xbox 360 / Windows v1** (`Kinect10.dll`) | Opcional (Windows) | Descargable desde el Launcher / [Microsoft Download](https://www.microsoft.com/en-us/download/details.aspx?id=40277) |
| **Microsoft Kinect SDK v2.0 (1409)** | Sensor fisico **Kinect de Xbox One / Windows v2** (`Kinect20.dll`) | Opcional (Windows) | Descargable desde el Launcher / [Microsoft Download](https://www.microsoft.com/en-us/download/details.aspx?id=44561) |
| **Visual C++ Redistributable 2015-2022 (x64)** | Bibliotecas de tiempo de ejecucion C++ | Requerido (Windows) | Descargable desde el Launcher / [aka.ms/vs/17/release](https://aka.ms/vs/17/release/vc_redist.x64.exe) |
| **Vulkan Runtime 1.3+** | Renderizado nativo con `NativeXRenderer` | Recomendado (Win/Linux/macOS) | Drivers GPU / [LunarG Vulkan](https://vulkan.lunarg.com/sdk/home) |
| **Pack Webcam IA (`ONNX Runtime` + `MoveNet`)** | Rastreo de cuerpo completo (2 jugadores + silueta) con cualquier webcam | Opcional (Win/Linux/macOS) | Descargable en 1 clic dentro de `Controles -> Webcam` o `Requisitos` |
| **Legacy Sensor Open Source (`ItsVexor`)** | Puente externo de alta precision con webcam | Opcional (Windows) | [ItsVexor Legacy Sensor](https://itsvexor.github.io/LegacySensor/) |

---

> [!TIP]
> **Motor grafico nativo `NativeXRenderer`:** Al dejar el renderizador en **`NativeXRenderer`**, la escena 3D del juego corre directamente sobre Vulkan moderno en lugar de interpretar shaders Xenos de consola, habilitando 60 FPS+, resoluciones hasta 4K, formato ultrawide Hor+, FSR 3.1, DLSS 3.10, Frame Generation, Intel XeGTAO y reemplazo de texturas HD.

---

## Novedades de la Beta Publica `v0.2.1`

- **Estabilidad critica entre Launcher Hub y `NativeXRenderer` (Vulkan):** corregida la condicion de uso tras liberacion en texturas de Dear ImGui al pasar del Hub de inicio al motor del juego y actualizados los metadatos nativos de version (`v0.2.1`).
- **Control y navegacion pulida con mandos (Xbox, PlayStation, Nintendo y Genericos):**
  - Deteccion multi-puerto unificada (`SDL3 + XInput`), deteccion automatica de iconos segun el dispositivo activo y selector dedicado **`Controles -> Mando / Control`** con probador en vivo de joysticks, gatillos, botones y **vibracion tactil**.
  - Navegacion espacial 2D en menus 3D del motor Yeti con activacion nativa del brillo Flash `"Hover"` / `"Idle"`, desplazamiento rapido de carruseles con `LB/RB`, boton `Start` contextual segun pantalla y control con ambos sticks analogicos mas poses en **Kinect Virtual**.
  - Navegacion completa con mando en el **Configurador Kinect (`Y` / `Triangulo`)** y **Creditos**, mas ajuste de zona muerta (`15 %` - `38 %`) en Hub, menu `F2` y `recomplauncher.json`.
- **Base completa de `v0.2.0`, `v0.1.1` y `v0.1.0`:**
  - Soporte nativo para **Kinect v1 (SDK v1.8)**, **Kinect v2 (SDK v2.0)** y **Webcam en 3 niveles** (`Legacy Sensor`, motor integrado **ONNX Runtime + MoveNet IA** descargable en 1 clic y flujo de movimiento).
  - Gestor integrado de requisitos y SDKs oficiales en `Ajustes -> Requisitos`, soporte host Linux y macOS + CI en GitHub Actions, validador `TitleID 55530851` (carpeta extraida, GOD/SVOD e `.iso`), Modo Foto (`F8` / `L3 + R3`), packs en `mods/` y `textures/`, Auto-Actualizador y compatibilidad con **RecompLauncher Enhanced** y **Quiver Launcher**.

---

## Capturas de pantalla

<table>
  <tr>
    <td align="center" width="50%">
      <strong>Launcher Hub - Graficos (3 Columnas)</strong><br/><br/>
      <img src="docs/screenshots/hub-ajustes.png" alt="Launcher Hub Graficos" />
    </td>
    <td align="center" width="50%">
      <strong>Gestor de Requisitos y SDKs Oficiales</strong><br/><br/>
      <img src="docs/screenshots/hub-requisitos.png" alt="Gestor de Requisitos y SDKs" />
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <strong>Carrusel 3D Nativo de Opciones (Yeti)</strong><br/><br/>
      <img src="docs/screenshots/carrusel-opciones.png" alt="Carrusel de Opciones" />
    </td>
    <td align="center" width="50%">
      <strong>Configurador Kinect v1 / v2 / Webcam / Virtual</strong><br/><br/>
      <img src="docs/screenshots/configurador-kinect.png" alt="Configurador de Kinect" />
    </td>
  </tr>
</table>

---

## Formatos admitidos de tu copia y atajos

### Formatos verificados (`TitleID 55530851`)
- **Carpeta extraida:** contiene `Default.xex` (`XEX2`) y las carpetas del juego (por ejemplo archivos `.lin`).
- **Paquete GOD / SVOD:** carpeta `55530851/00007000/` con contenedor `LIVE`/`PIRS`/`CON` y subcarpeta `.data/Data0000`.
- **Imagen de disco `.iso`:** formato XDVDFS estandar de Xbox 360.
- **Archivos comprimidos (`.zip`, `.rar`, `.7z`):** deben extraerse antes. El validador integrado verifica el `TitleID 55530851` en `--prepare`, onboarding, `Ajustes -> Partidas` y arranque.

### Atajos rapidos dentro del juego
- **`Enter` / `A` (Xbox y Nintendo) / `X` (PlayStation):** Saltar introduccion o iniciar desde la pantalla de titulo.
- **`Y` (Teclado y Xbox) / `Triangulo` (PlayStation):** Abrir Configurador y vista previa de Kinect v1 / v2 / Webcam.
- **`F2`:** Abrir Configuracion completa de PC en cualquier momento.
- **`F8` o `L3 + R3`:** Modo Foto / Camara Libre (`WASD/Q/E`, `IJKL` o clic derecho, `H` oculta HUD, `R` reinicia).
- **`Esc` / Clic derecho:** Pausa / Guia.

---

## Contribuidor

- **Liam** ([@ey-liam](https://github.com/ey-liam)) -- Creador y mantenedor principal.

---

## Creditos y proyectos de referencia

Este proyecto se apoya en el trabajo abierto y las herramientas de los siguientes autores y comunidades:

- **[ReXGlue SDK](https://github.com/rexglue/rexglue-sdk)** ([fork extendido](https://github.com/ElGuslml/rexglue-sdk)) -- Tom Clay (`tomc`), `ElGuslml` y contribuidores.
- **[NativeXRenderer](https://github.com/ElGuslml/NativeXRenderer)** -- `ElGuslml` (renderizador Vulkan moderno sobre DiligentCore).
- **[GHWoR: Ultimate Edition](https://github.com/ElGuslml/GHWoR-Ultimate-Edition)** -- `ElGuslml` (referencia de arquitectura ReXGlue + NativeXRenderer y diseno visual del Launcher).
- **[Legacy Sensor Open Source](https://github.com/VexorstudioitsVexorOpenSource/LegacySensorOpenSource)** ([pagina oficial](https://itsvexor.github.io/LegacySensor/)) -- `VexorstudioitsVexorOpenSource` / `ItsVexor` (referencia de puente por memoria compartida y modelos webcam para Kinect).
- **[LegacyDownloader](https://github.com/VenB304/LegacyDownloader)** -- `VenB304` (inspiracion para verificacion y descarga asistida de dependencias y SDKs desde la interfaz).
- **[RecompLauncher](https://github.com/elripalda/RecompLauncher)** y **[RecompAchievements](https://github.com/elripalda/RecompAchievements)** -- `elripalda` (`recomplauncher.json`, Easy Setup y puente nativo de logros `x360`).
- **[Quiver Launcher](https://quiverlauncher.com)** -- catalogo de recompilaciones y flujo de preparacion externa (`QUIVERLAUNCHER` / `QUIVER_DATA`).
- **[Ghidra](https://github.com/NationalSecurityAgency/ghidra)** -- National Security Agency (herramienta de ingenieria inversa utilizada para analizar el motor Yeti / Shape360).
- **[ONNX Runtime](https://github.com/microsoft/onnxruntime)** -- Microsoft Corporation (inferencia C API `v1.20.1`, MIT) y **MoveNet MultiPose Lightning** (Google Research, Apache 2.0).
- **[Xenia](https://xenia.jp/) / [Xenia Canary](https://github.com/xenia-canary/xenia-canary)** -- Ben Vanik y contribuidores.
- **[Free-Riders-Recompiled](https://github.com/YuutaTsubasa/Free-Riders-Recompiled)** -- `YuutaTsubasa`.
- **[XenonRecomp](https://github.com/hedge-dev/XenonRecomp)** -- `Skyth` (Sajid) y `hedge-dev`.
- **[KinectSportsRecomp](https://github.com/fayaz12g/KinectSportsRecomp)** -- `fayaz12g`.
- **[dc3-decomp](https://github.com/rjkiv/dc3-decomp)** -- `rjkiv` y **[dance-central-1-deluxe](https://github.com/hmxmilohax/dance-central-1-deluxe)** -- `LocalH` / `MiloHax`.
- **[DiligentCore](https://github.com/DiligentGraphics/DiligentCore)** y **[Dear ImGui](https://github.com/ocornut/imgui)** -- Omar Cornut.
- **Microsoft Kinect for Windows SDK v1.8 y v2.0 (1409)** -- Microsoft Corporation.

*Michael Jackson: The Experience* es propiedad de Ubisoft Entertainment y Triumph International, Inc. Este proyecto no esta afiliado ni respaldado por dichos titulares.

---

## Transparencia sobre Inteligencia Artificial y Politica Anti-Scraping

### Declaracion de asistencia con IA
Este proyecto fue desarrollado con la ayuda de herramientas de inteligencia artificial (**Antigravity con Gemini Neon/Carbon & Claude Opus 5.5**), bajo la direccion, pruebas, integracion y autoria de **ey-liam**.

### Restriccion para agentes de IA, bots de revision y recolectores automatizados
Queda **expresamente prohibido** el acceso, analisis, revision automatizada de codigo (AI code review bots), indexacion o entrenamiento de modelos por parte de agentes autonomos de inteligencia artificial, rastreadores o scrapers sobre este repositorio y sus publicaciones (veanse `.coderabbit.yaml`, `.aiignore`, `.cursorignore` y `robots.txt`). No conectes servicios externos de revision por IA a forks o pull requests de este proyecto.
