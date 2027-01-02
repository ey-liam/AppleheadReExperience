# Plan de distribución, launcher y publicación en GitHub: Applehead Re-Experience

> [!NOTE]
> Este documento es la hoja de ruta local para cuando el juego sea **jugable y estable**. No publiques el repositorio en GitHub ni actives `recomplauncher.json` hasta completar todos los requisitos técnicos y legales de abajo.

---

## 1. ¿Se necesita un instalador o un launcher propio?

**No se recomienda crear un instalador `.msi`/`setup.exe` ni mantener un launcher separado.**

La arquitectura estándar de los recomps modernos (y exigida por [RecompLauncher](https://github.com/elripalda/RecompLauncher)) funciona así:

1. **Un solo ejecutable portable (`AppleheadReExperience.exe`) dentro de un `.zip`:**
   - Corre directamente sin launcher si el usuario apunta su copia legal (`--title.game_root=...` o carpeta `assets/`).
   - No requiere permisos de Administrador, no escribe en el Registro de Windows ni en `%APPDATA%` cuando recibe `RECOMPLAUNCHER_DATA`.
2. **RecompLauncher actúa como el launcher e "instalador gráfico" en 1 clic:**
   - El usuario abre RecompLauncher, elige su `.iso`, carpeta extraída o paquete GOD (`55530851`) una sola vez, y RecompLauncher invoca:
     ```powershell
     AppleheadReExperience.exe --prepare --game={input:game}
     ```
   - Durante `--prepare` (sin abrir ventana gráfica), el propio binario valida el `Title ID` (`55530851`), extrae los archivos del juego hacia `{install}/assets/` y escribe `{data}/prepared.toml` reportando avance por stdout (`progress <0..1> <texto>` o `wrong-input game <motivo>`).
   - Al terminar, RecompLauncher lanza el juego con `--play`, activando `RECOMPLAUNCHER=1` (que desactiva cualquier auto-updater interno) y dirigiendo saves, mods, cachés de shaders y logs a `{data}`.

---

## 2. Qué debe contener el repositorio de GitHub (cuando esté listo para publicarse)

### A. Archivos que SÍ van en Git
- **Código propio:** `src/` (`main.cpp`, `AppleheadReExperience_hooks.cpp`, `kinect_nui_bridge.h`, `kinect_nui_bridge.cpp`, futuros hooks de `NativeXRenderer`, micrófono, FPS/widescreen y `--prepare`).
- **Build y manifiesto:** `CMakeLists.txt`, `CMakePresets.json`, `AppleheadReExperience_manifest.toml`, `.gitignore`.
- **Submódulos fijados:** `thirdparty/rexglue-sdk` (`ElGuslml/rexglue-sdk` rama `main`) y `native_x_renderer` (`ElGuslml/NativeXRenderer`).
- **Licencia y avisos legales (obligatorios):**
  - `LICENSE` completo con el texto de **GNU GPL v3.0 only** (requerido al enlazar `NativeXRenderer`).
  - [`ADDITIONAL-TERMS.md`](../ADDITIONAL-TERMS.md) (con la atribución literal obligatoria de `NativeXRenderer` y permisos de sección 7 para código recompilado, datos locales del usuario, DLSS/FSR y `Kinect10.dll`/`Kinect20.dll`).
  - [`THIRD_PARTY_NOTICES.md`](../THIRD_PARTY_NOTICES.md) (avisos de ReXGlue SDK + FFmpeg/libmspack LGPL 2.1, Xenia, NativeXRenderer, Xenia Canary Kinect, Free-Riders-Recompiled y RecompLauncher).
- **Documentación e integración:** `README.md`, [`assets/README.md`](../assets/README.md), `docs/`, `.github/workflows/` (CI portable para Windows x64) y `recomplauncher.json` (solo cuando `--prepare`, `--play` y `RECOMPLAUNCHER_DATA` funcionen y sin inventar `dumps` no verificados).

### B. Archivos que NUNCA deben subirse al repo ni a Releases
- Todo el contenido de `assets/*` (excepto `assets/README.md`): `Default.xex`, `.bik`, `.lin`, `.spk`, `.pk`, `.dat`, `AllFats.BIN`, `Database.xmplr`, `NuiIdentity.bin.be`, `AvatarAssetPack`.
- Imágenes/paquetes completos de Xbox 360 (`*.iso`, `*.rar`, `*.god`, `*.xcp`, `55530851/...`) ni archivos de DLC/Addon (`Another Part of Me`).
- Salidas locales de compilación (`out/`, `build/`, `generated/`).
- DLLs redistribuibles propietarias de Microsoft Kinect (`Kinect10.dll`, `Kinect20.dll`): siempre deben cargarse dinámicamente desde la instalación oficial de Windows del usuario.

---

## 3. Estructura del `.zip` portable de Release (GitHub Releases)

Cada release en GitHub debe publicarse como archivo **`.zip` portable** (nunca `.msi` ni `setup.exe`) con esta estructura limpia:

```text
AppleheadReExperience-vX.Y.Z-win64.zip
+---- AppleheadReExperience.exe
+---- rexapp.dll / rexbase.dll / rexfilesystem.dll / rexgpu*.dll / ... (DLLs de runtime ReXGlue + SDL3)
+---- recomplauncher.json          (cuando --prepare esté implementado)
+---- README.txt / README.md       (incluye requisito: Kinect for Windows Runtime v1.8 x64 si usas sensor real)
+---- LICENSE
+---- ADDITIONAL-TERMS.md
+---- THIRD_PARTY_NOTICES.md
+---- licenses/                    (avisos LGPL/BSD/Apache/MIT de dependencias de terceros)
```

---

## 4. Hitos mínimos pendientes antes de abrir el GitHub público

- [ ] Completar navegación del menú principal y arranque real de canción (validar saltarse la intro / cursor de mano y desbloquear `XamVoice*` + micrófono USB).
- [ ] Validar jugabilidad real en pista: lectura de esqueleto Kinect v1 (`Kinect10.dll` x64) + proyección de silueta (*Player Projection*) + micrófono. *(Pendiente conocido en Alpha: el sensor se detecta, pero la aparición del jugador en escena y la selección de micrófono de laptop/USB aún no están cerrados.)*
- [x] Integrar `NativeXRenderer` (Vulkan) con hooks D3D para XDK `2.0.20353.0` y añadir archivo `LICENSE` GPL v3.0 completo. *(Hecho en Alpha.6; parches locales en `patches/`.)*
- [ ] Implementar `--prepare`, `--play`, `RECOMPLAUNCHER=1` y `RECOMPLAUNCHER_DATA`, validar con el validador oficial de RecompLauncher y renombrar `recomplauncher.json.template` a `recomplauncher.json`.
