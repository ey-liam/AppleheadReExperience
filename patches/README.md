# Parches locales sobre submódulos

Los submódulos se fijan a commits públicos de terceros (`ElGuslml/NativeXRenderer`
`291aebc` y, dentro de él, `diligent-core` `074060c`). Applehead aplica además dos
parches locales que **no** están en esos commits; sin ellos el build clonado no
reproduce el binario Alpha local (guarda SEH de shaders y ajustes Vulkan):

| Parche | Se aplica en | Contenido |
| --- | --- | --- |
| `native_x_renderer-shader-guard.patch` | `native_x_renderer/` | Guarda SEH `TranslateProtected` en `src/shaders.{h,cpp}` |
| `diligent-core-vulkan-patches.patch` | `native_x_renderer/thirdparty/diligent-core/` | Ajustes Vulkan en DiligentCore (23 archivos) |
| `rexglue-sdk-usb-mic-guard.patch` | `thirdparty/rexglue-sdk/` | Guarda en el worker de micrófonos USB: no completar lecturas con bloques reutilizados/liberados ni despachar rutinas fuera de la imagen guest (crash `_027`) |

Aplicar tras `git submodule update --init --recursive` (desde la raíz del repo):

```powershell
git -C native_x_renderer apply ..\patches\native_x_renderer-shader-guard.patch
git -C native_x_renderer/thirdparty/diligent-core apply ..\..\..\patches\diligent-core-vulkan-patches.patch
git -C thirdparty/rexglue-sdk apply ..\patches\rexglue-sdk-usb-mic-guard.patch
```

Verificar que están aplicados (debe salir sin error):

```powershell
git -C native_x_renderer apply --check -R ..\patches\native_x_renderer-shader-guard.patch
```

Si un parche deja de aplicar tras actualizar un submódulo, regenerar con
`git -C <submódulo> diff` y revisar el contenido antes de commitear el nuevo `.patch`.
