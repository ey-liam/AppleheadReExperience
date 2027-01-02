# NativeXRenderer  --  Integración en Applehead Re-Experience

Documento técnico de seguimiento siguiendo [`native_x_renderer/docs/integrating-a-game.md`](../native_x_renderer/docs/integrating-a-game.md).

## 0. Baseline y resultados comparativos (D3D12 Xenos vs NativeXRenderer Vulkan)

**Hardware de prueba:**
- **CPU:** AMD Ryzen 7 5825U (8 núcleos / 16 hilos)
- **GPU:** AMD Radeon (TM) Graphics (Vega 8 iGPU integrada, ~2 GB VRAM compartida, driver `31.0.21925.1001`, Vulkan `1.3.260`)
- **Salida de pantalla:** `1920x1080`

| Escena | Backend / Configuración | FPS (HUD) | CPU total (%) | Hilos CPU | Uso GPU 3D (%) | Intervalo / GPU ms |
|---|---|---:|---:|---:|---:|---|
| Menú Principal | Xenos D3D12 (`1x` 720p + FXAA) | **46 FPS** | 11.2 % | 1.79 | **99.4 %** | Saturación Xenos |
| Menú Principal | NativeXRenderer Vulkan (`1.5x` 1080p nativo + SMAA) | **52 FPS** (+13 %) | 13.1 % | 2.09 | 96.0 % | `16.67-17.84 ms` |
| Menú Principal | NativeXRenderer Vulkan (`1.0x` 720p + SMAA + NIS `0.5`) | **60 FPS** (+30 %) | 13.9 % | 2.22 | 87.7 % | `16.67 ms` clavados |
| Gameplay (*Bad*) | Xenos D3D12 (`1x` 720p + FXAA) | **35 FPS** | 14.5 % | 2.31 | **98.9 %** | Saturación Xenos |
| Gameplay (*Bad*) | NativeXRenderer Vulkan (`1.5x` 1080p nativo + SMAA) | **45 FPS** (+28.6 %) | 18.1 % | 2.90 | 96.4 % | `22.03 ms` (`19.24 ms` GPU) |
| Gameplay (*Bad*) | NativeXRenderer Vulkan (`1.0x` 720p + SMAA + NIS `0.5`) | **60 FPS** (+71 %) | 20.7 % | 3.31 | 94.2 % | `17.03 ms` (`15.88 ms` GPU) |

**Conclusión (`alpha.5`):** El CPU en D3D12 rondaba el 11-15 %, mientras la GPU integrada estaba saturada al **~99 %** por la emulación Xenos. Al activar `NativeXRenderer` (Vulkan directo vía DiligentCore) a igualdad de píxeles internos (`1.0x = 1280x720`) con `SMAA` + `NIS` (`sharpness = 0.5`), el juego alcanza **60 FPS** en Menú y en Gameplay 3D pesado (*Bad*).

### Actualización `alpha.6`: Frame pacing (1 % low), audio, Hor+, efectos Yeti y estabilidad `pipeline_storage`

| Métrica medida (`1.0x`, Ryzen 7 5825U / Vega 8) | Baseline anterior (sin tuning) | `alpha.6` optimizado | Log de verificación |
|---|---:|---:|---|
| **1 % low FPS en *Bad* (p99 frame interval)** | `23.2-37.7 FPS` | **`56.7-57.9 FPS`** (`17.20-17.63 ms`) | `verify_a6_audio_perf.log`, `verify_a6_boot1/2.log` |
| **CPU del renderizador / Espera GPU** | `9.08 ms/frame` | **`1.30-2.35 ms/frame`** · GPU wait **`0.00 ms`** | `verify_a6_audio_perf.log` (frames `2400-4200`) |
| **Huecos de audio XMA (60 s / ventana 30 s)** | `74` totales / `24` en 30 s | **`6` totales / `3` en 30 s** (`0.0 %` vacíos) | `verify_a6_audio_perf.log` (`2500 us`, cola `12`) |
| **Texturas volcadas a DDS (`texture_dump`)** |  --  | **`448` `.dds` generados** en `texture_dump/` | Verificación `alpha.6` |
| **Arranque con caché `55530851.pipelines` (`512 KB`)** | Crash worker `0xc0000005` | **`2/2` arranques limpios (`0` crashes)** | `verify_a6_boot1.log`, `verify_a6_boot2.log` |

---

## 1. Cableado del proyecto (CMake, ATL shim y `TitleApp`)
- Enlazado `native_x_renderer` (`0.12.1`) en `CMakeLists.txt`, agregando `cmake/nxr_atl_compat/atlbase.h` (shim mínimo `CComPtr<T>` sin modificar el submódulo `diligent-core`) y copia automática de runtime (`nvngx_dlss.dll`, `amd_fidelityfx_vk.dll`).
- Integración en `AppleheadreexperienceApp` (`src/main.cpp`): `OnRegisterModules`, `GetRequirements` (`gpu.driver = "native"` y modo tool headless), `OnConfigure` (`RegisterSettings`, `SetProfile`, puente `applehead.gpu_backend` antes de congelar `kInitOnly`) y `OnInit` (`Describe`, `RunToolMode`).
- Activado por defecto vía `gpu_backend = "native"` (`native_x_renderer.enabled = true`, `resolution_scale = 1.0`, `antialiasing = "smaa"`, `scaling = "nis"`, `sharpness = 0.5`, `present_mode = "vsync"`, `record_thread = "true"`, `display_queue_drain = "true"`, `present_with_swaps = "true"`, `unscaled_screen_fractions = "true"`, `ao = "off"`, `ao_resolution = "half"` y `texture_replacements = "textures"`), dejando **Direct3D 12 (Xenos)** y **Vulkan (Xenos)** disponibles como respaldo en `Configuración -> Gráficos` o mediante `--native_x_renderer.enabled=false`.
- **Guarda SEH en compilación/traducción de shaders (`native_x_renderer/src/shaders.{h,cpp}`):** añadida `TranslateProtected(...)` (`__try/__except (0xC0000005u)`) y recreación automática de `SPIRVShaderTranslator` en `ShaderCache::Worker()`, protegiendo tanto el análisis (`AnalyzeProtected`) como la traducción paralela cuando Yeti envía microcódigo transitorio inválido o se recarga `55530851.pipelines`.

---

## 2. Mapeo D3D y perfil XDK `2.0.20353.0` (`Default.xex`, Title ID `0x55530851`)
Implementado en [`src/native_x_renderer_profile.cpp`](../src/native_x_renderer_profile.cpp), [`src/applehead_gfx_hooks.h`](../src/applehead_gfx_hooks.h) y [`src/native_x_renderer_applehead.cpp`](../src/native_x_renderer_applehead.cpp):

- **Perfil `NativeXRenderer` para Yeti (`alpha.6`):**
  - `scene_resolve_caller = 0x82f694d4u`, `scene_resolve_outer_caller = 0x82f8d46cu`
  - `upscale_resolve_caller = 0x82f694d4u`, `upscale_resolve_outer_caller = 0x82f8d46cu`
  - `widens_cameras = true` (panorámica Hor+ 3D)
  - `unscaled_screen_fractions = true` (mantiene buffers auxiliares `640x360` / `320x180` a `1x`)
  - **`ao_radius = 60.0f`** (calibrado a las unidades en centímetros de Yeti tras medir cámaras en juego: `near 199.714`, `far 69998.8`, `fov 90.0 x 58.7`).
- **`DeviceLayout` verificado:**
  - Sucios/ring: `vs_constants_dirty = 0`, `ps_constants_dirty = 8`, `fetch_constants_dirty = 24`, `fetch_dirty_slot0_bit = 31`, `command_buffer_write = 48`
  - Constantes: `fetch_constants = 1152`, `vs_float_constants = 1920`, `ps_float_constants = 6016`, `bool_loop_constants = 10112`
  - Registro shadow: `{{10368, 0x2000, 16}, {10444, 0x2100, 21}, {10528, 0x2180, 5}, {10548, 0x2200, 12}, {10596, 0x2280, 21}, {10680, 0x2300, 38}, {10832, 0x2380, 8}}`
  - Estado y superficies: `write_back_block = 11024`, `fence_counter = 11036`, `flags = 11068`, `vertex_declaration = 12120`, `index_buffer = 12684`, `render_targets = 12688`, `depth_stencil = 12704`, `vertex_buffers = 12708`, `textures = 12792`, `viewport = 12896`, `pixel_shader = 12940`, `vertex_shader = 12944`, `predication_mask = 12960`, `tile_count = 12996`, `tile_rects = 13000`, `inline_draw_end = 13716`.
- **`ObjectLayout` verificado:** `texture_fetch = 28`, `surface_info = 24`, `surface_color_depth_info = 28`, `surface_size = 36`, `surface_width_minus_one = {18, 14}`, `surface_height_minus_one = {3, 15}`, `buffer_address = 24`, `buffer_size = 28`.
- **Hooks XDK y casos especiales:**
  - `BeginZPass` (`0x82580168`) y `EndZPass` (`0x82580460`)  --  Yeti utiliza Z-prepass (`BeginZPass`/`EndZPass`), no predicated tiling (`BeginTiling`/`EndTiling`).
  - `REX_HOOK_RAW(sub_8257CAF8)`  --  remapea los registros de llamadores directos al helper interno `ResolveEx` (`r8->r6`, `r9->r7`, `r10->r8`, `[sp+84]->r9`, `[sp+92]->r10`).
  - **`REX_HOOK_RAW(sub_825723E0)` (`SetVertexShaderConstantF` + Hor+):** detecta matrices de proyección perspectiva 16:9 (`LooksLikePerspective`, `0.48 < ||x||/||y|| < 0.65`) fuera de pases HUD, escala temporalmente el eje X por `1.0 / AspectFactor()` al enviar al GPU y restaura la memoria guest justo al salir (mantiene intactos mapas de sombras cuadrados y UI).
  - **`REX_HOOK_RAW(sub_82F872C8)` y `REX_HOOK_RAW(sub_82F812A8)`:** envuelven los pases 2D/HUD con `SetGameAspectBox(true/false)` para no estirar letras ni pictos en `21:9` / `32:9`.
  - **`REX_HOOK_RAW(sub_82F897C8)`:** control en vivo de **Desenfoque / Bloom (Yeti)** (`original`, `reduced` poniendo a `0` `[r3+192]` pasadas extra, u `off`).
  - **`REX_HOOK_RAW(sub_82F89C30)`:** interruptor en vivo para el pase de **Reflejos planares del escenario (Yeti)**.
  - **`scene_resolve_caller = 0x82f694d4` / `scene_resolve_outer_caller = 0x82f8d46c`**  --  punto único tras el pase 3D principal (`1280x720`) y previo al post-proceso/HUD, lo que permite aplicar **SMAA** y **XeGTAO** sin afectar textos ni interfaz.

---

## 3. Verificación con Observer, Trace y Capturas Visuales
- **Intro (`frame 600`, `out/nxr_verify1.log`):** 62/63 draw calls coincidentes (**98.4 %**).
- **Transición (`frame 3200`, `out/nxr_verify_gameplay.log`):** 88/91 draw calls coincidentes (**96.7 %**).
- **Gameplay 3D *Bad* (`frame 3800`, 578 CPU draws, `out/nxr_verify_gameplay.log`):** 167/168 draw calls coincidentes (**99.4 %**; 0 mismatches de vertex fetch, texture fetch, microcódigo VS/PS, bool/loop ni memexport; único caso `#42` 2x `VGT_INDX_OFFSET` por doble ejecución).
- **Validación visual y HUD:** confirmados sin corrupción gráfica Menú Principal, canción *Bad* (4 bailarines, iluminación neón, reflejos en piso, niebla, pictos, retícula y barra clicable Virtual Kinect); `fullscreen = true` con `VK_PRESENT_MODE_IMMEDIATE_KHR` evita capturas GDI (`CopyFromScreen` lee negro en DirectFlip), por lo que las capturas automatizadas usan `--ui.fullscreen=false`.
