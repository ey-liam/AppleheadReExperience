# Compilacion en Linux y macOS (Beta)

Desde la version **`v0.2.0`**, toda la capa host propia de **Applehead Re-Experience** (puentes de sensores Kinect v1/v2 y webcam, gestor de requisitos, validador de copias de Xbox 360, auto-actualizador via `curl` y utilidades del Launcher Hub) evita dependencias exclusivas de Win32 en rutas multiplataforma y verifica su compilacion en **Ubuntu 24.04** y **macOS 15** mediante GitHub Actions (`.github/workflows/verify-crossplatform.yml`).

> [!NOTE]
> Los binarios precompilados oficiales de Release se publican actualmente para **Windows x64**. La compilacion completa del ejecutable final en **Linux** y **macOS** requiere compilar desde codigo fuente junto con los submódulos compatibles.

---

## Estado actual de componentes en Linux y macOS

| Componente | Linux (x86-64 / ARM64) | macOS (Apple Silicon / Intel) | Notas tecnicas |
| --- | --- | --- | --- |
| **Codigo host de Applehead (`src/*.cpp`)** | Compila con Clang + C++23 | Compila con Apple Clang + C++23 | Verificado automaticamente en CI. |
| **Rastreo por Webcam (`MoveNet IA`)** | V4L2 (`/dev/video*`) + `libonnxruntime.so` | Pack IA + lectura compartida / puente | En Linux captura directo via `<linux/videodev2.h>`. |
| **Kinect v1 / Kinect v2 (Hardware Xbox)** | Kinect Virtual / Webcam | Kinect Virtual / Webcam | Los SDK propietarios `Kinect10.dll` / `Kinect20.dll` son exclusivos de Windows. |
| **ReXGlue SDK (`thirdparty/rexglue-sdk`)** | Presets `linux-amd64` / `linux-arm64` | Presets `mac-amd64` / `mac-arm64` | Soporte incluido en `CMakePresets.json`. |
| **NativeXRenderer (`native_x_renderer`)** | Vulkan nativo | Requiere rama `feat/macos` (MoltenVK) | La revision anclada por defecto en `main` aun usa cabeceras Win32 en el submodulo; para macOS cambia `native_x_renderer` a la rama `feat/macos` del repositorio upstream. |

---

## Requisitos del sistema para compilar

### Linux (Ubuntu 24.04+ / Debian / Derivados)
```bash
sudo apt-get update
sudo apt-get install -y \
  clang cmake ninja-build pkg-config curl \
  libvulkan-dev vulkan-validationlayers libsdl3-dev \
  libssl-dev zlib1g-dev
```
Para usar tu webcam fisica con IA en Linux, asegurate de pertenecer al grupo `video` (`sudo usermod -aG video $USER`) y de contar con dispositivos `/dev/video0` visibles.

### macOS (Homebrew + Xcode Command Line Tools)
```bash
xcode-select --install
brew install cmake ninja molten-vk vulkan-loader vulkan-headers sdl3 pkg-config
```

---

## Paso a paso de compilacion

1. **Clonar el repositorio con submodulos:**
```bash
git clone --recursive https://github.com/ey-liam/AppleheadReExperience.git
cd AppleheadReExperience
```

2. **(Opcional para macOS) Seleccionar la rama MoltenVK de `NativeXRenderer`:**
```bash
cd native_x_renderer
git fetch origin
git checkout feat/macos
cd ..
```

3. **Colocar tu copia extraida de Xbox 360 (`TitleID 55530851`):**
Copia `Default.xex` y los archivos de tu copia legitima en `assets/` para que el paso local de `rexglue codegen` genere las unidades C++ estaticas durante la configuracion.

4. **Configurar y compilar:**
```bash
cmake -S . -B out/build/posix -G Ninja \
  -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_BUILD_TYPE=Release
cmake --build out/build/posix
```

---

## Activar el Pack Webcam IA en Linux y macOS

Dentro del Launcher Hub (`Ajustes -> Requisitos` o `Controles -> Webcam`), el boton **Descargar e instalar Pack IA** descarga automaticamente `onnxruntime` `v1.20.1` (`libonnxruntime.so` para Linux x64 o `libonnxruntime.dylib` para macOS Apple Silicon) junto con `MoveNet_MultiPose_Lightning_256.onnx` dentro de la carpeta `webcam_ai/` de datos del usuario.

Tambien puedes colocar manualmente los siguientes archivos en `<carpeta_de_datos>/webcam_ai/`:
- Linux: `libonnxruntime.so` y `MoveNet_MultiPose_Lightning_256.onnx`
- macOS: `libonnxruntime.dylib` y `MoveNet_MultiPose_Lightning_256.onnx`
