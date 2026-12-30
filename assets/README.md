# Carpeta de archivos del juego (`assets/`)

Coloca aquí **tu propia copia legal** de *Michael Jackson: The Experience* para Xbox 360.

## Cómo importar tu copia del juego

### 1. Hoy (desarrollo / línea de comandos)
Tienes dos formas sin redistribuir archivos:
- **Carpeta extraída en `assets/`:** extrae tu `.iso` (por ejemplo con [extract-xiso](https://github.com/XboxDev/extract-xiso/releases)) o tu paquete GOD (`55530851\00007000`) dentro de esta carpeta `assets/`, de modo que exista `assets/Default.xex` junto con el resto de archivos y carpetas del juego (`1,076` archivos).
- **Directo desde cualquier ruta con `--title.game_root`:** ReXGlue admite montaje nativo de carpetas extraídas, imágenes `.iso` (GDFX) y paquetes GOD/SVOD directamente como unidad `game:`:
  ```powershell
  .\AppleheadReExperience.exe --title.game_root="C:\ruta\a\tu\carpeta_o_iso_o_paquete_GOD"
  ```

### 2. Con RecompLauncher (cuando el soporte `--prepare` quede publicado)
Una vez que el proyecto active su manifiesto `recomplauncher.json` (actualmente borrador en [`recomplauncher.json.template`](../recomplauncher.json.template)), el usuario solo elegirá su `.iso` o carpeta local una única vez desde la interfaz de RecompLauncher; el launcher ejecutará `AppleheadReExperience.exe --prepare --game={input:game}` de forma automática.

### 3. DLC / Addons propios (ej. *Another Part of Me*)
Los paquetes adicionales propios (como `55530851\00000002\...` de *Another Part of Me*) jamás se redistribuyen y en fases posteriores se cargarán desde tu carpeta local de usuario mediante `title.game_overlays` / `{data}`.

---

## Regla estricta (Derechos de Autor)

**Nunca subas, publiques ni compartas archivos del juego en este repositorio, en releases, issues o Discord.**  
El archivo `.gitignore` bloquea todo el contenido de `assets/*` (excepto este `README.md`), además de archivos `*.iso`, `*.xex`, `*.xcp` y `*.god`.
