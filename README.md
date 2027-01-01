# Applehead Re-Experience

<p>
  <a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>
</p>

**Applehead Re-Experience** es una capa de compatibilidad y recompilación estática para ejecutar **Michael Jackson: The Experience** de Xbox 360 (`TitleID 55530851`) de forma nativa en Windows (x86-64), con renderizador Vulkan nativo, soporte para sensor **Kinect v1** y **Kinect Virtual**, micrófono de canto en PC, opciones gráficas avanzadas y carga de mods sin modificar los archivos originales del juego.

> **Estado actual: Beta Pública `v0.1.0`**
>
> Esta es la **primera Beta Pública (`0.1.0`)**. El proyecto ya es jugable de principio a fin, pero al tratarse de una versión Beta en desarrollo activo todavía presenta errores y áreas por pulir. Se actualizará y mejorará de manera constante; si encuentras algún fallo o tienes sugerencias, puedes abrir un reporte en la sección de [Issues](https://github.com/ey-liam/AppleheadReExperience/issues).

---

## Arquitectura no destructiva y aviso legal

- **Sin archivos del juego incluidos:** este repositorio y sus descargas **no incluyen ni redistribuyen** código original del juego, ejecutables (`Default.xex`), imágenes de disco (`.iso`), música, videos, texturas ni ningún otro recurso protegido por derechos de autor.
- **Tu propia copia:** cada usuario debe contar con su propia copia legítima de *Michael Jackson: The Experience* para Xbox 360 (`TitleID 55530851`) en carpeta extraída con `Default.xex`, paquete GOD o imagen `.iso`.
- **Capa externa tipo LayerFS:** todas las mejoras visuales, ajustes de interfaz, parches de menús, texturas personalizadas y opciones adicionales se aplican en memoria como una capa superior en tiempo de ejecución, dejando intactos los archivos originales del juego en el disco.

---

## Características principales (Beta Pública `0.1.0`)

- **Renderizado nativo en Vulkan (`NativeXRenderer`):**
  - Escalado interno desde `720p` hasta `4K`, formato panorámico y ultrawide **Hor+ real** (`16:10`, `21:9`, `32:9`) sin estirar el HUD ni los menús.
  - Antialiasing y super-resolución: **SMAA**, **FXAA**, **AMD FSR 3.1** (cualquier GPU), **NVIDIA DLAA / DLSS 3.10** (tarjetas NVIDIA RTX) y escalado espacial **NIS / FSR 1.0**.
  - **Frame Generation (AMD FSR 3.1)** para monitores de alta tasa de refresco y modo **DXGI Swapchain** compatible con **Windows 11 Auto HDR / NVIDIA RTX HDR**.
  - Control en vivo de **desenfoque/post-procesado**, **densidad de partículas**, **reflejos del escenario** y oclusión ambiental **Intel XeGTAO**.
- **Modo Foto y Cámara Libre 3D (`F8` o `L3 + R3`):**
  - Desplazamiento libre de 6 grados de libertad por el escenario (`WASD` / `Q` / `E`, rotación con clic derecho o `IJKL`, zoom con rueda del ratón, ocultamiento completo del HUD con `H` y reinicio con `R`).
- **Sensor Kinect v1, Kinect Virtual y Configurador en vivo (`Y` / `Triángulo`):**
  - Compatible con el sensor físico **Kinect de Xbox 360 (v1)** en Windows (cámara RGB `640x480`, profundidad IR `320x240` con proyección de silueta del jugador en el escenario y esqueleto de 20 articulaciones).
  - **Kinect Virtual** integrado para navegar menús y jugar con ratón, teclado o control sin necesidad de sensor físico.
  - **Configurador de Kinect integrado (`Y` / `Triángulo`):** vista previa en vivo de cámara/profundidad y esqueleto, distancia al sensor, recomendaciones oficiales de espacio e iluminación y selector de modo (*Kinect Real*, *Kinect Virtual* y vista previa de *Webcam en desarrollo*).
- **Inicio rápido con teclado o control:**
  - Salto opcional de la cinemática inicial e inicio en la pantalla de título pulsando **`Enter`** (teclado), **`A`** (controles de Xbox / Nintendo) o **`X`** (controles de PlayStation), con textos adaptados automáticamente al dispositivo conectado.
- **Micrófono de canto para PC:**
  - Selección de cualquier micrófono conectado a Windows (arreglo integrado del Kinect, micrófono USB tipo Guitar Hero / Rock Band, micrófono interno de laptop o headset) con medidor de nivel en vivo y control de ganancia.
- **Integración nativa en los menús 3D del motor Yeti / Shape360:**
  - Botón **`OPCIONES`** nativo en el Menú Principal y carrusel 3D de opciones ampliado (nombre de jugador, modo de pantalla, resolución, V-Sync, escalado, post-procesado, partículas, Modo Foto, Configurador de Kinect, micrófono, ajustes avanzados y salida segura desde el Menú Principal), conservando las opciones originales esenciales del juego (*Volumen del micrófono*, *Corrección de pitch*, *Subtítulos*, *Idioma de voces* y *Créditos*).
- **Hub de inicio, Auto-Actualizador y soporte para RecompLauncher:**
  - Hub previo al juego con verificador y actualizador automático desde GitHub Releases (desactivado automáticamente cuando el juego es administrado por **RecompLauncher**).
  - Manifiesto `recomplauncher.json` (`format: 1`) incluido para configuración rápida (Easy Setup), respaldos de partidas y ajustes directos desde RecompLauncher.
- **Soporte para Mods y Packs de Texturas HD:**
  - Superposición de archivos en `mods/`, parches declarativos de menús (`menu_patches.toml`) y reemplazo de texturas por hash en `textures/`. Consulta `docs/LEEME-MODS.txt` y `docs/LEEME-TEXTURAS.txt`.

---

## Requisitos del sistema

| Componente | Mínimo | Recomendado |
| --- | --- | --- |
| **Sistema operativo** | Windows 10 / 11 de 64 bits | Windows 11 de 64 bits |
| **GPU** | Compatible con Vulkan 1.3 o Direct3D 12 | GPU dedicada con soporte Vulkan 1.3 (AMD Radeon, NVIDIA RTX o Intel Arc) |
| **Memoria RAM** | 8 GB | 16 GB |
| **Kinect físico (opcional)** | Adaptador USB/corriente para Kinect Xbox 360 + [Microsoft Kinect for Windows Runtime v1.8](https://www.microsoft.com/en-us/download/details.aspx?id=40277) | Espacio libre de `1.8 m` a `2.5 m` frente al sensor con iluminación uniforme |

---

## Instalación y uso rápido

### Opción A: Con RecompLauncher
1. Abre **RecompLauncher**, instala **Applehead Re-Experience** y selecciona tu copia de *Michael Jackson: The Experience* (Xbox 360: carpeta con `Default.xex` o imagen `.iso`).
2. Ajusta las opciones deseadas en la página del juego y pulsa **Play**.

### Opción B: Uso independiente (Portable)
1. Descarga el archivo `.zip` de la última versión en [Releases](https://github.com/ey-liam/AppleheadReExperience/releases) y extráelo en una carpeta.
2. Ejecuta `Applehead Re-Experience.exe`.
3. En el primer arranque, selecciona la carpeta extraída de tu copia del juego (que contenga `Default.xex`), configura tu sensor Kinect o Kinect Virtual, tu micrófono y tu nombre de jugador, y pulsa **Jugar**.

### Atajos útiles durante el juego
- **`Enter` / `A` (Xbox y Nintendo) / `X` (PlayStation):** Saltar cinemática de apertura o empezar en la pantalla de título.
- **`Y` (Teclado y Xbox) / `Triángulo` (PlayStation):** Abrir el Configurador y vista previa de Kinect.
- **`F2`:** Abrir el menú completo de Configuración de PC en cualquier momento.
- **`F8` o `L3 + R3`:** Activar o desactivar el Modo Foto / Cámara Libre (`H` oculta el HUD, `R` reinicia la cámara).
- **`Esc` / Clic derecho:** Gesto de Pausa / Guía.

---

## Compilación desde el código fuente

1. Clona el repositorio junto con sus submódulos (`thirdparty/rexglue-sdk` y `native_x_renderer`).
2. Coloca tu copia extraída del juego en `assets/` (con `assets/Default.xex`) para que el paso de generación de código (`rexglue codegen`) pueda traducir localmente el ejecutable del usuario.
3. Configura y compila con CMake 3.25+, Ninja y Clang/LLVM en Windows x64:
   - Desarrollo local (mantiene numeración `alpha`): `cmake --preset win-amd64` y `cmake --build out/build/win-amd64 --config Release`
   - Empaquetado de versión pública (`0.1.0`): añade `-DAPPLEHEAD_PUBLIC_RELEASE=ON`.

---

## Contribuidor

- **Liam** ([@ey-liam](https://github.com/ey-liam)) — Creador y único contribuidor del proyecto.

---

## Créditos y proyectos de referencia

Este proyecto fue posible gracias a las herramientas, bibliotecas e investigaciones abiertas de los siguientes proyectos y sus respectivos autores:

- **[ReXGlue SDK](https://github.com/rexglue/rexglue-sdk)** ([fork extendido](https://github.com/ElGuslml/rexglue-sdk)) — Tom Clay (`tomc`), `ElGuslml` y colaboradores.
- **[NativeXRenderer](https://github.com/ElGuslml/NativeXRenderer)** — `ElGuslml` (renderizador Vulkan nativo sobre DiligentCore).
- **[GHWoR: Ultimate Edition](https://github.com/ElGuslml/GHWoR-Ultimate-Edition)** — `ElGuslml` (referencia de integración ReXGlue + NativeXRenderer y diseño de opciones).
- **[RecompLauncher](https://github.com/elripalda/RecompLauncher)** — `elripalda` (estándar de manifiesto `recomplauncher.json` y distribución).
- **[DiligentCore](https://github.com/DiligentGraphics/DiligentCore)** — Diligent Graphics.
- **[Dear ImGui](https://github.com/ocornut/imgui)** — Omar Cornut.
- **[Xenia](https://xenia.jp/) / [Xenia Canary](https://github.com/xenia-canary/xenia-canary)** — Ben Vanik y colaboradores (referencia documental de subsistemas XAM y NUI de Xbox 360).
- **[XenonRecomp](https://github.com/hedge-dev/XenonRecomp)** — `Skyth` (Sajid) y equipo `hedge-dev`.
- **[KinectSportsRecomp](https://github.com/fayaz12g/KinectSportsRecomp)** — `fayaz12g`.
- **[Free-Riders-Recompiled](https://github.com/YuutaTsubasa/Free-Riders-Recompiled)** — `YuutaTsubasa`.
- **[dc3-decomp](https://github.com/rjkiv/dc3-decomp)** — `rjkiv`.
- **[dance-central-1-deluxe](https://github.com/hmxmilohax/dance-central-1-deluxe)** — `LocalH` y equipo `MiloHax`.
- **Microsoft Kinect for Windows SDK / Runtime v1.8** — Microsoft Corporation.

*Michael Jackson: The Experience* es una marca y obra propiedad de Ubisoft Entertainment y Triumph International, Inc. Este proyecto no está afiliado ni respaldado por dichos titulares.

---

## Transparencia sobre Inteligencia Artificial y Política Anti-Scraping

### Declaración de asistencia con IA
Este proyecto fue desarrollado con la ayuda de herramientas de inteligencia artificial (**Antigravity con Gemini Neon/Carbon & Claude Opus 5.5**), bajo la dirección, pruebas, integración y autoría de **ey-liam**.

### Restricción para agentes de IA, bots de revisión y recolectores automatizados
Queda **expresamente prohibido** el acceso, análisis, revisión automatizada de código (AI code review bots), indexación o entrenamiento de modelos por parte de agentes autónomos de inteligencia artificial, rastreadores o scrapers sobre este repositorio y sus publicaciones (véanse `.coderabbit.yaml`, `.aiignore`, `.cursorignore` y `robots.txt`). No conectes servicios externos de revisión por IA a forks o pull requests de este proyecto.
