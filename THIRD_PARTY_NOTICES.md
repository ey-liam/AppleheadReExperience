# Avisos de terceros (`THIRD_PARTY_NOTICES`)

Este proyecto se construye sobre el trabajo de la comunidad de preservación y recompilación estática de código abierto. Ninguno de los proyectos listados está afiliado con Ubisoft, Triumph International / Estate of Michael Jackson ni Microsoft.

## 1. ReXGlue SDK y fork de ElGuslml

- **ReXGlue SDK**: https://github.com/rexglue/rexglue-sdk  --  Licencia **BSD 3-Clause**, Copyright (c) 2026 Tom Clay (`tomc@tctechstuff.com`) y contribuidores.
- **Fork `ElGuslml/rexglue-sdk` (`main`)**: https://github.com/ElGuslml/rexglue-sdk  --  Parches y mejoras para títulos de ritmo en Xbox 360 (incluyendo soporte de micrófono USB en PC, `apu.usb_microphone_in_turn`, aliases de configuración y mejoras para `NativeXRenderer`).

### Nota sobre componentes LGPL en ReXGlue SDK

Cuando el ejecutable se compile enlazando `rexglue-sdk`, sus dependencias incluyen **FFmpeg** (configurado sin componentes GPL ni nonfree) y **libmspack** bajo licencia **LGPL 2.1**. Conforme a la LGPL, el código fuente completo correspondiente se mantendrá disponible a través del repositorio y el submódulo fijado de `rexglue-sdk` para permitir su recompilación.

## 2. Xenia Project

- **Xenia**: https://xenia.jp  --  Licencia **BSD 3-Clause**, Copyright (c) 2022 Ben Vanik y contribuidores de Xenia. Porciones de la capa de runtime de ReXGlue derivan de Xenia.

## 3. NativeXRenderer

- **NativeXRenderer**: https://github.com/ElGuslml/NativeXRenderer  --  Licencia **GNU GPL v3.0 only** con términos adicionales (`ADDITIONAL-TERMS.md`), Copyright (c) 2026 Gustavo Garcia (`@ElGuslml`) y contribuidores.

Atribución requerida:

> Includes code from NativeXRenderer, Copyright (c) 2026 Gustavo Garcia and the NativeXRenderer contributors: https://github.com/ElGuslml/NativeXRenderer

Componentes principales incluidos por `NativeXRenderer` (cada uno conserva su licencia original):
- **DiligentCore** y **SPIRV-Cross** (Apache 2.0)
- **volk** (MIT)
- **SMAA** (MIT-style)
- **AMD FidelityFX FSR 1**, **CAS**, **FidelityFX API** (MIT)
- **NVIDIA Image Scaling (NIS)** (MIT)
- **XeGTAO**
- **NVIDIA DLSS / NGX** (NVIDIA RTX SDKs License  --  componente propietario opcional en tiempo de ejecución)

## 4. Xenia Canary Kinect y documentación del protocolo NUI

- **Xenia Canary Kinect (`ryantimjohn/xenia-canary`, rama `kinect`)**: https://github.com/ryantimjohn/xenia-canary/tree/kinect  --  Licencia **BSD 3-Clause**.
- Referencias adicionales estudiadas para el protocolo NUI de Xbox 360: `dcwestra/xenia-edge`, notas de `MMagTech` y `davicarlos/kixenia` (documentación bajo CC BY 4.0).

## 5. Referencia de arquitectura Kinect HLE y webcam IA (`Free-Riders-Recompiled`)

- **Sonic Free Riders Recompiled (`YuutaTsubasa/Free-Riders-Recompiled`)**: https://github.com/YuutaTsubasa/Free-Riders-Recompiled  --  Licencia **GNU GPL v3.0**. Referencia arquitectónica estudiada para hooks de alto nivel (HLE) sobre funciones estáticas `Nui*` en código recompilado (`src/nui_hooks.cpp`), backends para **Kinect v1** (`Kinect10.dll`), **Kinect v2** (`Kinect20.dll`) y pipeline opcional de cámara web con **ONNX Runtime 1.30.0** (MIT) y modelos **OpenCV Zoo MediaPipe** de detección de persona y pose (Apache 2.0).

## 6. RecompLauncher, Quiver Launcher y RecompAchievements

- **RecompLauncher**: https://github.com/elripalda/RecompLauncher  --  Estandar abierto de manifiesto `recomplauncher.json`, integracion de launchers, Looks y soporte runtime de DLSS.
- **Quiver Launcher**: https://quiverlauncher.com  --  Launcher de recompilaciones y API de validacion automatica de lanzamientos compatible con `recomplauncher.json` y variables `QUIVERLAUNCHER` / `QUIVER_DATA`.
- **RecompAchievements**: https://github.com/elripalda/RecompAchievements  --  Licencia **Recomp Achievements License 1.1**, Copyright (c) 2026 Ripalda (`thirdparty/recomp-achievements/`). Puente nativo `x360` de logros hacia RecompLauncher, con componentes MIT incluidos (**rcheevos** y **cJSON**).

## 7. Kinect v2, Legacy Sensor Open Source, Webcam IA y herramientas de analisis

- **Legacy Sensor Open Source (`VexorstudioitsVexorOpenSource`)**: https://github.com/VexorstudioitsVexorOpenSource/LegacySensorOpenSource y https://itsvexor.github.io/LegacySensor/  --  Licencia **MIT**. Referencia del formato de memoria compartida (`LegacyWebcamKinectPoseV2`/`V1`, `LegacyWebcamKinectImageV2`/`V1`) y pipeline basado en MoveNet MultiPose.
- **ONNX Runtime v1.20.1 (`microsoft/onnxruntime`)**: https://github.com/microsoft/onnxruntime  --  Licencia **MIT** (`thirdparty/onnxruntime/LICENSE`). Cabecera C API `thirdparty/onnxruntime/onnxruntime_c_api.h` incluida para carga dinamica opcional de `onnxruntime.dll` / `libonnxruntime.so` / `libonnxruntime.dylib`.
- **MoveNet MultiPose Lightning**: Modelo de estimacion de postura multiusuario (Google Research, licencia **Apache 2.0**), descargado bajo demanda por el usuario para el modo Webcam IA.
- **LegacyDownloader (`VenB304/LegacyDownloader`)**: https://github.com/VenB304/LegacyDownloader  --  Referencia de flujo de comprobacion y descarga asistida de SDKs y dependencias oficiales para juegos de ritmo/camara en PC.
- **Ghidra (`NationalSecurityAgency/ghidra`)**: https://github.com/NationalSecurityAgency/ghidra  --  Licencia **Apache 2.0**, National Security Agency. Herramienta de ingenieria inversa empleada para documentar estructuras internas del motor Yeti / Shape360.
- **Microsoft Kinect for Windows SDK v1.8 y SDK v2.0 (1409)**: Componentes oficiales de Microsoft Corporation descargados e instalados directamente por el usuario final; no se redistribuyen binarios propietarios (`Kinect10.dll` / `Kinect20.dll`) dentro de este repositorio ni en los paquetes de lanzamiento.
