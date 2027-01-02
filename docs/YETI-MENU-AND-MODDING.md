# Motor Ubisoft Shape360 / Gear + FIRE  --  Ingeniería Inversa Completa y Guía de Modding Nativo

> Referencia técnica oficial de **Applehead Re-Experience** (`TitleID 55530851`, `MediaID 7E956E6D`, XDK `2.0.20353.0`).  
> Todas las clases, vtables, direcciones PPC, offsets en memoria, animaciones Flash y formatos de paquetes descritos aquí están **verificados tanto por desensamblado estático sobre `Default.xex` como en ejecución real en `v0.1.0-alpha.16`**.

---

## 1. Descubrimiento arquitectónico: el motor real del juego

Aunque tradicionalmente se llamaba «Yeti» al motor de *Michael Jackson: The Experience* (Xbox 360), el desensamblado completo de RTTI, vtables y cadenas del binario reveló la pila real de **Ubisoft Montreal**:

1. **Shape360 / Gear**  --  motor de escena 3D, entidades, transformaciones, streaming de activos y gestión de archivos (`AllFats.BIN` + `*_L.LIN`).
2. **Ubisoft FIRE**  --  runtime **Flash/AS2 embebido en 3D** con hilo dedicado (`FireUpdateThread`), encargado de renderizar todos los menús, fuentes, brillos, estrellas, subtítulos cian y animaciones de botones (`FireEntity`, `FireMovieClip`, `FireTextField`, `FireManager`).
3. **Natal / CamTools + CircularTriggerEntity2**  --  capa radial de Kinect que proyecta las manos del jugador (`jidx=6` muñeca izquierda, `jidx=9` muñeca derecha) sobre zonas angulares 3D y dispara las animaciones Flash `'Idle'` -> `'Hover'` -> `'Validation'`.

---

## 2. Mapa de clases, vtables y funciones verificadas en `Default.xex`

### A. Jerarquía de menús radiales (`CircularTriggerEntity2`)

| Símbolo / Dirección | Clase / Rol verificado | Detalles clave y offsets |
|---|---|---|
| `vt=0x82213970` | `CircularTriggerEntity2` | Entidad raíz de cada menú radial 3D (`mZones` en `+872` [count `>> 3`] y `+880` [arreglo de `Link` de 24 B, puntero al hijo en `+12`]). |
| `sub_82DFAFF0` (`vt[16]`) | `CircularTriggerEntity2::Activate` | Activa las zonas hijas y sus `FireEntity` al entrar a un menú. |
| `sub_82E02558` (`vt[17]`) | `CircularTriggerEntity2::Deactivate` | Desactiva las zonas y sus `FireEntity` al salir del menú (interceptado en `OnCircularTriggerDeactivatePre` para limpiar botones clonados sin fugas ni fantasmas). |
| `sub_82E02250` (`vt[18]`) | `CircularTriggerEntity2::Update` | Actualiza todas las zonas y su máquina de estados radial cada fotograma (interceptado en `OnCircularTriggerUpdatePre/Post`). |
| `sub_82DF9110` (`vt[55]`) | `CircularTriggerEntity2::Render` | Itera `mZones` llamando `zone->vt[14]` (`sub_82E0E218`) -> `Entity::Render` (`sub_82EF2C40`). Interceptado en `OnCircularTriggerRenderPost` para dibujar botones clonados dentro del **mismo pase 3D, perspectiva de cámara, bloom y reflejo planar del escenario**. |
| `vt=0x82213F70` (1632 B) | `CircularTriggerEntity2::Zone` | `+336/+344`: sub-zonas recursivas (`Link[24]`); `+364`: `mParams` (`+92` = `mEntityAngle`); **`+388`: `mEntity` (`FireEntity*`)**; `+436`: `mStateMachine`; `+828`: callbacks; `+888`: condición; `+896/+900`: ángulos `[start, end]`; `+904/+908`: radios `[min_r, max_r]` en mm. |
| `sub_82DFFC00` | Evaluación radial por `Zone` (`btn`, `jidx`) | Evalúa si la mano izquierda (`6`) o derecha (`9`) está dentro del sector angular/radial; retorna `1` en hover o bit `0x40` en estado latente (`state == 5`). |
| `sub_82E0E510` | Dispatcher de confirmación | Ejecuta la lista de callbacks `*(btn + 828)` al completar el gesto del Guante Blanco. |

### B. Runtime Ubisoft FIRE (`FireEntity`, `FireMovieClip`, `FireTextField`)

| Símbolo / Dirección | Clase / Método verificado | Layout y notas críticas |
|---|---|---|
| `vt=0x82222FE0` (3064 B) | `FireEntity` | `+176`: reloj interno; `+180`: flags activas (`0xDA000000`); **`+324`: `WorldMat` 4×4** (`scale=(4,4,1)`, `pos` en `+48/+52/+56`); **`+388`: `LocalMat` 4×4**; `+876`: `FireWorld*` compartido; `+888/+892`: dimensiones `800×400`; **`+940/+944`: `mDefaultMovieClip` (`FireMovieClip*`)**; **`+960/+968`: `mMovieElements`** (`Link[24]`: `[0]` título `FireTextField`, `[1]` subtítulo `FireTextField`, `[2]` animación `FireMovieClip`); `+984`: visible (`1`); `+988`: RGBA (`0xFF`); `+2656`: estado de carga (`0` antes de `Activate`); **`+2676`: `m_FireFile` (SWF)**. |
| `sub_8255C990` | `FireEntity::Clone(0, src_fe)` | Fábrica de clonación (invoca copy ctor `sub_8255E048`). **Nota:** hace copia superficial de `mDefaultMovieClip` y `mMovieElements` y deja `+2676` (`m_FireFile`) vacío; es obligatorio copiar `+2676`/`+876` y clonar en profundidad cada `FireMovieClip` y `FireTextField`. |
| `sub_82DCCB50` | `FireEntity::Activate(fe, 0, immediate)` | Con `immediate = 0` encola de forma *thread-safe* la instanciación SWF en el hilo `FireUpdateThread` (`sub_82DC71C8`). |
| `sub_82DCA9D0` | `FireEntity::Deactivate(fe, 0, immediate)` | Libera y desregistra de forma segura la instancia SWF en `FireUpdateThread`. |
| `sub_82DC88C8` (`vt[18]`) | `FireEntity::Update(fe, dt)` | Actualiza la entidad y sincroniza `mDefaultMovieClip` + `mMovieElements`. |
| `sub_82EF5D80` (`vt[51]`) | `Entity::SetWorldMatrix(ent, mat4*, b)` | Actualiza la matriz 3D de la entidad y recalcula su transformada de mundo. |
| `sub_82EF2C40` / `sub_82DCAEA0` | `Entity::Render` / `FireEntity::Render` (`vt[55]`) | Dibuja el SWF de la `FireEntity` en el pase 3D activo. |
| `vt=0x82223280` (584 B) | `FireTextField` | Clonador: **`sub_8255C828(0, src_tf)`**. `+484`: `FireEntity*` padre; `+488`: handle Flash (se resuelve automáticamente al activar si es `0`); `+508`: estado enlazado; `+528`: pista de animación compartida (**poner a `0` al clonar** para no compartir estado con el botón plantilla); `+540`: `Gear::String` clave/texto; `+576`: flag dirty (`0` fuerza reenvío a Flash). |
| `sub_825570E0` (`vt[23]`) | `FireTextField::SetText(tf, GearString*)` | Asigna una clave `"@LOC_KEY"` o texto literal; `FireTextField::Update` (`sub_82DCD770`) pasa por `LocalizationManager::Resolve` (`sub_82EC7658`), convierte a UTF-16BE (`sub_82556D70`) y llama a `sub_82898228` (Flash `SetText`). |
| `vt=0x822231F0` (628 B) | `FireMovieClip` | Copy ctor: **`sub_8255DF48(dst, src_mc)`** (reservar 704 B vía `SystemHeapAlloc`). `+484`: padre; `+488`: handle Flash; `+528/+568`: pistas de animación compartidas (poner a `0`); `+552/+580`: `mLabel` actual; `+592`: `mLastPlayedLabel`; `+616/+624`: `mSubMovieClips` recursivos. |
| `sub_82557058` (`vt[22]`) | `FireMovieClip::PlayLabel(mc, GearString*)` | Asigna `mc+580 = label` y limpia `mc+592 = ""`; en el siguiente tick `FireMovieClip::Update` (`sub_82DCD8C8`) llama nativamente a **`sub_82898350(out, fh, cstr, 1)`** (`FlashMovieClip::GotoAndPlay`). |
| `sub_82EC7658` | `LocalizationManager::Resolve(out, mgr, in)` | Resuelve claves `"@..."` en el idioma activo (por ejemplo **`@CTRL_OPTIONS`** ya existe nativamente en el juego y resuelve a `"OPCIONES"` / `"OPTIONS"` / `"OPTIONEN"` / `"OPZIONI"`). Los textos sin `@` pasan intactos. Interceptado para aplicar `[text_overrides]` en todo el juego. |
| `sub_83003388` / `sub_822ABF10` | `Gear::String` (12 B) | `AssignCStr(gs, cstr)` y `ReleaseBuf(gs + 4)`. |

### C. Etiquetas nativas de línea de tiempo Flash en el Menú Principal

Verificadas en tiempo real mediante `sub_82898350` (`FlashMovieClip::GotoAndPlay`):

- **`"Idle"`** (en `mDefaultMovieClip` y `anim_mc`): estado de reposo  --  texto principal visible con brillo cálido, subtítulo cian oculto, rombo con estrella blanca.
- **`"Hover"`** (en `mDefaultMovieClip`): animación nativa de enfoque  --  atenúa/anima el título, despliega el **subtítulo cian en la fuente Flash original** y muestra el **Guante Blanco de confirmación de Michael Jackson** junto al subtítulo.
- **`"Validation"`** (en `anim_mc`): animación de destello al confirmar un botón.

### D. Coordenadas 3D verificadas del Menú Principal (espacio Shape360)

> En el espacio 3D del menú principal de Shape360, **X negativa está a la izquierda**, **Y más negativa está arriba** (`-Y = arriba`, `+Y = abajo`) y **Z sigue la profundidad de cámara** (alrededor de `-14600` a `-14950` en reposo; durante transiciones puede desplazarse junto con el nodo padre).

| Botón nativo | Clave de localización | Plantilla (`side`) | Posición 3D típica `(X, Y, Z)` | Escala |
|---|---|---|---|---|
| **ESCUELA MJ *** | `@MAIN_CTRL_MJSCHOOL` | `"left"` (rombo a la derecha) | `(-760, -1874, Z)` | `4.0` |
| *** UN JUGADOR** | `@MAIN_CTRL_TOUR` | `"right"` (rombo a la izquierda) | `(+741, -1864, Z)` | `4.0` |
| *** GRUPO** | `@MAIN_CTRL_COOP` | `"right"` (rombo a la izquierda) | `(+500, -1276, Z)` *(reposo `WorldMat` `X~+77, Y~-1458`)* | `4.0` |
| **OPCIONES *** *(nativo clonado en `alpha.16`)* | `@CTRL_OPTIONS` | `"left"` (clon de `ESCUELA MJ`) | `(-coop.x - 220, coop.y, school.z)` -> `(-297, -1458, Z)` | `4.0` |

### E. Otros hooks clave de Kinect y Audio en `Default.xex`

| Dirección | Rol verificado |
|---|---|
| `sub_826CE050` + `0x8205CD70` / `0x8205CE00` | Constructor XDK de `NUI_IMAGE_FRAME` con `IDirect3DTexture9` reales en RAM física (`Color 640×480` pitch `0xA00`, `Depth+Player 320×240` pitch `0x300`). |
| `sub_82F68448` / `sub_82F69618` | Receptor Shape360 de texturas NUI para *Player Projection* (`XGTileTextureLevel` `sub_827612C0`). |
| `sub_82F622F0` | `CamToolsDepthRefine` (recibe `*(frame + 72)` = píxeles, `*(frame + 48)` = stride `384 px`). |
| `sub_828E8028` | Reset inline de `X_KEVENT` en `XMic` (detour que limpia el `EventObject` del host y elimina el crash de micrófono USB). |
| `sub_82F4D000` | Monitoreo vocal XAudio2 (`SubmitSourceBuffer`, protegido cuando `*(voice + 440) >= 12`). |

---

## 3. Formato en disco de `AllFats.BIN`, `*_L.LIN` y `Database.xmplr`

El juego almacena sus niveles, escenarios, SWF de FIRE y recursos en **199 paquetes `*_L.LIN`** más el índice maestro **`AllFats.BIN`** y el paquete **`Database.xmplr`**:

1. **Capa de compresión `0x0FF512ED` (Xbox 360 `XFileCompress` / LZX Native)**  --  decodificada desde `sub_827556E8`, `sub_82757D40` y `sub_827551B8`:
   - `+0x00` (`u32 BE`): magic `0x0FF512ED`.
   - `+0x04` (`u32 BE`): versión/flags (`0x01000000`).
   - `+0x08` (`u32 BE`): checksum / metadato de archivo.
   - `+0x0C` (`u32 BE`): palabra de control empaquetada por bits:
     - `bits [3..0]`: tipo de compresión (`2` = LZX).
     - `bits [5..4]`: `window_shift` -> `window_size = 32768 << window_shift` (`2` = `128 KB`).
     - `bits [21..6]`: `num_blocks` (cantidad de bloques LZX independientes).
     - `bits [23..22]`: `bits_idx` (`0` -> `20 bits/entrada`, `!= 0` -> `32 bits/entrada`).
   - `+0x10`: tabla *seek* MSB-first con `num_blocks` tamaños descomprimidos (`sub_827551B8` los suma para obtener el tamaño exacto descomprimido), seguida del flujo de bloques LZX.
   - En conjunto, los 199 `*_L.LIN` ocupan **384.37 MB** en disco y descomprimen a **1,608.04 MB** (ratio promedio `23.9%`); `AllFats.BIN` ocupa **4.13 MB** en disco y descomprime a **11.02 MB** (`34` bloques).
2. **Capa de índice Shape360 FAT (`AllFats.BIN` descomprimido)**  --  decodificada desde `sub_82FF8800` y `sub_82FF8410`:
   - Cabecera maestra (`sub_82FF8800`): magic `0x11111415` (LE en disco, byte-swapped en RAM) + 16 B de cabecera.
   - Bloques por `.LIN` (`sub_82FF8410`): magic `0x12121313` (`+0x00`), `body_size` (`+0x04`), nombre del archivo `.LIN` null-terminated de 28 B (`+0x08..+0x23`), seguido de una **tabla de texto ASCII delimitada por `\n` (`0x0A`)** con las entradas del paquete (304 B por descriptor en memoria).
3. **`Database.xmplr`**: contenedor Xbox 360 STFS (`PIRS`, `TitleID=0xFFFE07DF`, `12.18 MB`) que aloja `database.gmsodf`.

### Herramienta incluida: `tools/shape360_lin_inspector.py`

Puedes auditar cualquier paquete o toda tu carpeta `assets/` desde terminal (Python 3 estándar, cero dependencias):

```powershell
python tools\shape360_lin_inspector.py "out\build\win-amd64\Release\assets" --top 15
python tools\shape360_lin_inspector.py "out\build\win-amd64\Release\assets\AllFats.BIN" --blocks
```

---

## 4. API nativa de Modding de Menús y Textos (`menu_patches.toml`)

A partir de **`v0.1.0-alpha.16`**, el módulo [`src/shape360_menu_mod.cpp`](../src/shape360_menu_mod.cpp) lee parches declarativos desde:

1. `config/menu_patches.toml` (parches globales opcionales junto al ejecutable), y
2. `mods/<TuMod>/menu_patches.toml` de **cada mod activado** en el Hub de inicio.

Con un simple archivo TOML puedes modificar textos de **todo el juego**, mover/escalar/renombrar/ocultar los botones 3D nativos de Ubisoft, o **clonar y añadir nuevos botones 3D `FireEntity` completos** con la fuente, brillo, estrella y animaciones Flash originales del juego:

```toml
# 1. Reemplaza CUALQUIER texto localizado del juego (intercepta LocalizationManager::Resolve)
[text_overrides]
"@MAIN_CTRL_TOUR" = "MODO SOLISTA"
"@MAIN_CTRL_MJSCHOOL" = "ACADEMIA MJ"

# 2. Transforma botones nativos existentes del Menú Principal
#    Claves soportadas: "@MAIN_CTRL_MJSCHOOL", "@MAIN_CTRL_TOUR", "@MAIN_CTRL_COOP", "@CTRL_OPTIONS"
[[button_transforms]]
match = "@MAIN_CTRL_COOP"
title = "FIESTA MJ"
subtitle = "Baila y canta con amigos."
offset_xyz = [0.0, 0.0, 0.0]   # Desplazamiento 3D relativo (en unidades Shape360; +Y = abajo, -Y = arriba)
scale = 4.0                    # 0 o ausente = conservar escala original (4.0)
hidden = false                 # true = ocultar el botón nativo

# 3. Clona un botón 3D nativo FireEntity nuevo dentro del motor Shape360 / FIRE
[[custom_buttons]]
id = "mi_boton_extras"
template = "right"             # "left" (clona ESCUELA MJ, rombo der.) o "right" (clona GRUPO, rombo izq.)
title = "MODS 3D"              # Acepta texto directo o clave "@..." de Ubisoft
subtitle = "Botón clonado en FIRE."
action = "open_settings"       # Acción al activar ("open_settings" / "open_mods")
offset_xyz = [0.0, 145.0, 0.0] # Relativo a la plantilla (o usa pos_xyz = [x, y, z] absoluto)
scale = 3.8
```

> **Consejo para descubrir claves `@...` y etiquetas Flash:** ejecuta el juego con `--applehead.log_menu_buttons=true` y revisa `logs/AppleheadReExperience_*.log`; verás cada `SHAPE360_FLASH_TEXT` y `Shape360_FlashGotoLabel` emitido en vivo por el motor.

---

## 5. Cómo crear e instalar Mods de archivos (`mods/` y `textures/`)

Applehead Re-Experience mantiene **tres capas complementarias de modding**, 100 % no destructivas (nunca alteran `assets/` ni tus partidas en `user/`):

1. **Parches nativos de Menús y Textos (`menu_patches.toml`)**  --  dentro de `config/` o de cualquier carpeta de mod en `mods/<TuMod>/`.
2. **Overlays VFS de archivos del motor (`mods/<TuMod>/assets/...`)**  --  montados sobre `assets/` vía `title.game_overlays` al pulsar **Jugar** en el Hub:
   - `Scripts/Default/MainXbox360.script`
   - `Data/PostureRecording/*.dat` (coreografías / pasos)
   - `Bink/*.bik` (videos de fondo / intro)
   - `Audio/xenon/Dare/Packages/*.pk` (audio / canciones custom)
   - `*_L.LIN` (paquetes de niveles / escenarios modificados)
3. **Packs de Texturas HD (`textures/`)**  --  activa **Volcar texturas del juego a DDS** en `Configuración (F2) -> Texturas (Mods)`, edita los `.dds` generados en `texture_dump/` conservando su hash de 16 dígitos al inicio del nombre, guárdalos en `textures/` (`.png`, `.dds`, `.jpg`, `.tga`) y activa **Recarga en vivo al editar** para ver los cambios al instante.
