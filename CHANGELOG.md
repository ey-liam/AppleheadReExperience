# Changelog

Todos los cambios relevantes de **Applehead Re-Experience** se registran en este archivo.

## [0.1.0] - Beta Pública 1 (Desarrollo local: `0.1.0-alpha.17`)

### Añadido
- **Menú y carrusel 3D nativo en el motor Yeti / Shape360 (`shape360_menu_mod`):**
  - Botón `OPCIONES` nativo (`FireEntity` + `FireMovieClip` + `FireTextField`) integrado directamente en el Menú Principal 3D con soporte para ratón y gesto con Kinect real.
  - Ampliación no destructiva del carrusel 3D de opciones del juego conservando las 5 opciones originales esenciales (*Volumen del micrófono*, *Corrección de pitch*, *Subtítulos*, *Idioma de voces* y *Créditos*), retirando las 3 opciones obsoletas de consola (*Cambiar perfil*, *Guía de Kinect* y *Unidad de almacenamiento*) e integrando ajustes directos de PC (*Nombre de jugador*, *Pantalla*, *Resolución*, *V-Sync*, *Escalado/AA*, *Post-procesado*, *Partículas*, *Modo Foto*, *Configurador de Kinect*, *Micrófono PC*, *Ajustes avanzados* y *Salir del juego* exclusivo del Menú Principal).
  - Pantalla previa de **Créditos del Recompilado** al seleccionar `CRÉDITOS`, seguida automáticamente por los créditos originales del juego.
  - Soporte declarativo de mods de menús mediante `menu_patches.toml`.
- **Gráficos avanzados, partículas y Modo Foto / Cámara Libre (`F8` / `L3 + R3`):**
  - Integración completa de **NativeXRenderer** sobre Vulkan con **SMAA**, **FXAA**, **AMD FSR 3.1** (Nativo, Calidad, Equilibrado, Rendimiento, Ultra Rendimiento), **NVIDIA DLAA / DLSS 3.10** (modelos Transformer y CNN) y **Frame Generation (AMD FSR 3.1)**.
  - Modo **DXGI Swapchain** para compatibilidad con **Windows 11 Auto HDR** y **NVIDIA RTX HDR**.
  - Control en tiempo real de densidad de partículas del escenario, pases de desenfoque/post-procesado y reflejos planares del motor Yeti.
  - **Modo Foto / Cámara Libre 3D** con 6 grados de libertad, zoom FOV y ocultamiento total del HUD (`H`).
- **Controles de inicio conscientes del mando y Configurador de Kinect (`Y` / `Triángulo`):**
  - Inicio en pantalla de título y salto opcional de la cinemática de apertura mediante **`Enter`**, **`A`** (Xbox / Nintendo) o **`X`** (PlayStation), con textos dinámicos adaptados al control detectado.
  - **Configurador de Kinect interactivo (`Y` / `Triángulo`)** con vista previa en vivo de cámara/profundidad y esqueleto, telemetría de distancia, guía oficial de espacio/iluminación y selector entre *Kinect Real (v1)*, *Kinect Virtual* y *Webcam (En desarrollo)*.
- **Hub previo al juego, Auto-Actualizador y RecompLauncher SDK v1:**
  - Hub de inicio con selección de Kinect, micrófono de canto con medidor dBFS en vivo, perfil de usuario, gráficos, audio y gestor de mods (`mods/`) y texturas HD (`textures/`).
  - Verificador y actualizador automático desde GitHub Releases (desactivado automáticamente bajo `RECOMPLAUNCHER=1`).
  - Manifiesto `recomplauncher.json` (`format: 1`) completo con `inputs`, `prepare`, `start --from_launcher`, `config`, `saves`, `folders`, `settings` y `actions`.
