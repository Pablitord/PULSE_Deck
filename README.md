# PULSE Deck

Lanzador táctil USB para Windows, con dos páginas de 12 aplicaciones y
monitor de Codex y OpenCode. El agente de Python abre las aplicaciones
en la sesión de Windows del usuario. Spotify es un acceso normal.

Este directorio contiene el **agente de escritorio** (Python) y el **firmware**
de la ESP32-S3. El firmware **no se flashea** sin autorización explícita.

## Uso (firmware 0.7.1 y agente 0.7.0)

Después de instalar el agente de bandeja basta iniciar sesión en Windows y
conectar el Deck por USB. Puede conectarse antes o después del inicio de
sesión. El punto verde junto a **USB** indica comunicación con el agente.
El firmware arranca al recibir alimentación; el reloj se sincroniza con
Windows y las aplicaciones se abren en la sesión del usuario.

- **IA:** abre directamente el resumen con hora, fecha, perfil, estado y
  duración de las tareas y cuotas libres. Toca **OpenCode** para ver su
  contexto estimado y vuelve con la flecha o pulsando **IA**. Toca **Codex**
  o una de las cuotas para abrir Codex, o el perfil para abrir Deck. La línea
  inferior recuerda el último cambio de actividad observado desde el arranque.
- **Apps:** toca una vez para abrir. Desliza horizontalmente o toca otra vez
  Apps para cambiar de página. Los puntos inferiores indican la página.
  El mensaje de confirmación significa que Windows aceptó la solicitud;
  cada aplicación decide si abre una ventana o reutiliza la actual.
- **Codex:** los anillos indican la cuota libre de 5 horas y semanal. Cambian
  a naranja por debajo del 20 % y a rojo por debajo del 10 %. Muestra consumo,
  tiempo hasta la renovación y hora local. Se consulta `account/rateLimits/read`
  cada 60 segundos por defecto sin enviar prompts. Cuando la cuota está completa, se
  oculta la cuenta regresiva.
- **Historial:** toca una tarjeta para ver el máximo porcentaje usado observado
  cada día para esa ventana y la fecha y hora de renovación. Pulsa la flecha
  o Codex para volver. «--» indica que ese día no hubo lecturas. Un 0 % sí
  es una lectura. Si se renueva la cuota varias veces el mismo día, el gráfico
  conserva el valor más alto; no suma ventanas ni estima tokens o coste.
  Solo persisten las fechas y los dos máximos de los últimos siete días en
  `.pulse/codex-peaks.json`, excluido de Git. Se empieza a registrar al
  ejecutar la versión 0.5.0 y se actualiza con lecturas correctas del agente.
- **Avisos de IA:** aparecen como una banda temporal sobre cualquier vista, incluido
  el modo escritorio: trabajo en curso, permiso pendiente, espera de respuesta,
  tarea terminada, error o interrupción. Tocar un aviso solo lo cierra; nunca
  abre la aplicación que hay debajo ni responde una solicitud de OpenCode.
  Los avisos repetidos se suprimen y un evento antiguo no se anuncia al
  reconectar. Desde la bandeja se pueden desactivar con **Avisos de IA**.
- **Deck:** ajusta el brillo con **− / +** (10–100 %), toca **Tema** para
  alternar entre claro y oscuro o **Acento** para cambiar de color. **Equipo**
  muestra versiones, pantalla, contador táctil y brillo. Los cambios se guardan
  en el perfil activo de Windows al estar conectado al agente 0.7.0; sin
  conexión son temporales. La pantalla permanece encendida.
- **Deck → Modo escritorio:** reloj, fecha, cuotas disponibles y el estado de
  actividad más prioritario. Aparece tras el intervalo de inactividad elegido
  si la hora ya se sincronizó. El primer toque solo vuelve a la vista anterior.

OpenCode se consulta mediante su API local autenticada; los permisos y
formularios pendientes se consultan por sesión activa. Codex se lee de forma
pasiva de sus registros locales de sesiones; si no hay ninguno, la tarjeta
muestra «Sin señal» y no se deduce actividad a partir del consumo de cuota.
La sección de actividad solo transmite estado, segundos y número de evento: no
envía prompts, mensajes ni historial, y nunca aprueba permisos ni formularios.

## Hardware objetivo

- ESP32-S3-WROOM-1 N16R8 (16 MB flash, 8 MB PSRAM OPI).
- Pantalla ILI9341V 240x320 física, usada en **landscape 320x240** (rotación 1).
- Táctil FT6336G (I2C 0x38).
- Placa LCDWiki ES3C28P.
- USB detectado: COM14 (VID/PID `303A:1001`, USB JTAG/serial debug).

La configuración de hardware se tomó como referencia (solo lectura) de:
`D:\Pablo Desarrollo\SpotyESP\SpotifyESP_Web\firmware\PULSE_Player\`.

## Estructura

```text
PULSE_Deck/
  agent/                         # agente Python
    config.py
    codex_monitor.py
    opencode_monitor.py
    activity.py                  # avisos de tareas y tiempo transcurrido
    serial_transport.py
    main.py
    desktop.py                   # bandeja, instancia única e inicio con Windows
    history.py                   # máximos diarios y cuenta regresiva de Codex
    launcher.py                  # Shell de Windows en hilo independiente
    apps.json                    # catálogo local de destinos permitidos
  firmware/
    PULSE_Deck/                  # firmware nuevo (independiente)
      PULSE_Deck.ino             # entrypoint Arduino
      pulse_config.h             # pines/constantes
      pulse_state.h              # modelos de estado
      pulse_panel.h/.cpp         # TFT_eSPI + init ILI9341V + backlight
      pulse_touch.h/.cpp         # FT6336G + mapeo landscape
      pulse_protocol.h/.cpp      # parser JSONL v1 (serial)
      pulse_ui.h/.cpp            # UI LVGL (Apps, Codex, IA, Deck y modo escritorio)
      deck_icons.h/.cpp          # iconos RGB565 con transparencia
      deck_fonts.cpp             # caracteres españoles para Montserrat
      lv_conf.h                  # config LVGL 8.3
      build_opt.h                # flags de compilación TFT_eSPI/USB CDC
      build/                     # artefactos de compilación (local)
    libraries/                   # lvgl, TFT_eSPI, ArduinoJson (copias locales)
  tools/
    build_firmware.ps1           # build con arduino-cli (D:)
    measure_resources.py
    arduino-cli.yaml             # config local (rutas D:)
    arduino-cli/                 # binario local (no commitear)
    arduino-data/                # core/paquetes ESP32 (no commitear)
  tests/                         # pytest agente/protocolo
  docs/
  README.md
  AGENTS.md
```

## Agente (Python)

### Instalación

```powershell
cd "D:\Pablo Desarrollo\SpotyESP\PULSE_Deck"
py -3.11 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
.\.venv\Scripts\python.exe -m agent.desktop --install
```

`--install` crea dos accesos del usuario actual: **Inicio → PULSE Deck**
y la carpeta de inicio automático de Windows. Abre PULSE Deck desde Inicio
para usarlo de inmediato. La aplicación usa `pythonw.exe` del entorno local
sin abrir consola. No muevas la carpeta del proyecto sin recrear el entorno
y actualizar los accesos. El agente detecta el puerto del ESP32 y reintenta
la conexión si se desconecta. La versión de bandeja admite una sola instancia.

Pulsa el icono de pulso azul en la bandeja (puede estar bajo **∧** junto al
reloj) para ver el estado y el puerto, pausar/reanudar, reiniciar el agente,
activar o desactivar **Avisos de IA**, activar o desactivar **Iniciar con
Windows**, o salir. Pausar detiene los monitores y libera el puerto. Salir
cierra el agente hasta abrirlo de nuevo o iniciar la siguiente sesión si sigue
marcado el inicio automático.

Para quitar ambos accesos, sal del agente y ejecuta:

```powershell
.\.venv\Scripts\python.exe -m agent.desktop --uninstall
```

### Configuración y perfiles

Abre **PULSE Deck → Configuración…** en la bandeja. Selecciona un perfil,
edita sus opciones y pulsa **Guardar y activar**. Puedes cambiar de perfil
directamente en la bandeja. Los cambios se aplican sin reiniciar el agente;
la pantalla inicial se elige al arrancar el Deck.

| Perfil | Ajustes iniciales |
|---|---|
| Trabajo | Brillo 100 %, avisos 8 s, escritorio tras 3 min. |
| Silencioso | Brillo 40 %, sin bandas ni animación, escritorio tras 1 min. Las tarjetas siguen actualizándose. |
| Diagnóstico | Escritorio manual, avisos 12 s y cuotas cada 30 s. El resumen indica segundos desde el último estado y errores RX. No activa el diagnóstico táctil. |

- **Pantalla:** inicio en IA · Resumen o Apps, tema, acento, brillo, símbolos
  o puntos, animación de trabajo y escritorio manual o tras 1–30 min.
- **Actividad:** avisos de 3 a 15 s (inicio de tarea: 3 s), intervalo de
  OpenCode de 5 a 15 s y de cuotas Codex de 30 a 300 s.
- **Aplicaciones:** asigna un ejecutable local a uno de los 24 accesos o
  restaura su destino original. Se comparten entre perfiles y mantienen
  el icono y nombre del firmware.

El agente guarda preferencias en `.pulse/settings.json`, excluido de Git.
**Restablecer perfil** recupera los valores iniciales del perfil seleccionado;
guarda para confirmar. Los destinos personalizados solo se usan en Windows.
El agente 0.7.0 funciona con firmware 0.6.0; para cambiar el aspecto de la
pantalla se requiere firmware 0.7.0.

### Diagnóstico por consola

Pausa o cierra el agente de bandeja antes de abrir COM14 manualmente.

```powershell
.\.venv\Scripts\python.exe -m agent --detect-port
.\.venv\Scripts\python.exe -m agent --once --no-serial
.\.venv\Scripts\python.exe -m agent --port COM14
```

Para comprobar las cuatro esquinas y el centro, iniciar el agente con
`--touch-diagnostic`. Este modo bloquea el lanzamiento de apps. Utilizar
un solo proceso con acceso al puerto. Sin `--port`, busca el USB `303A:1001`.
En ambos modos, `--health-log tools\deck.log` guarda estado de monitores y
telemetría USB en dos archivos rotativos de hasta 1 MB cada uno. Por defecto
el acceso automático no activa el registro.
Para ver el resumen sin ocupar el puerto, ejecuta
`.\.venv\Scripts\python.exe tools\check_health.py tools\deck.log`.

### Cambiar las aplicaciones

`agent/apps.json` contiene los IDs, nombres e identificadores de Inicio
(`Get-StartApps`) o rutas absolutas de ejecutables de esta laptop. Para
actualizar rutas de software portátil basta editar el destino y reiniciar
el agente. Si cambian los ID, iconos, nombres u orden, conservar 24 entradas
y regenerar los recursos antes de compilar:

```powershell
.\.venv\Scripts\python.exe -m pip install "Pillow>=12.1"
.\.venv\Scripts\python.exe tools\deck_icons.py
```

El script usa la API de iconos del Shell de Windows. Los recursos generados
ya están incluidos en el firmware; no se transmiten imágenes por USB.

## Contrato serial JSONL v1 (fuente de verdad: agente)

- Transporte: USB serial, 115200 por defecto.
- Formato: **un objeto JSON por línea** (UTF-8, `\n`).
- Campos: `v`, `type`, `source`, `payload` y `ts` local en mensajes del agente.
- Agente -> dispositivo: `hello_ack`, `status`, `heartbeat`, `pong`,
  `touch_diagnostic`, `launch_result`.
- Dispositivo -> agente: `hello`, `telemetry`, `touch_event`,
  `touch_diagnostic_ack`, `pong`, `launch`.
- Líneas inválidas/parciales se ignoran. Reconnect/backoff en agente.
- Firmware limita línea JSON a 4096 bytes y documento JSON a 6144 bytes.
- `status.payload.weekday`: lunes = 0, domingo = 6. En `codex.data.primary`
  y `secondary`, `reset_seconds` se calcula con las zonas horarias de la
  marca de renovación y del instante actual; `peaks` contiene siete valores
  de 0 a 100 o `null`, desde hace seis días hasta hoy.
- `status.payload.activity.{opencode,codex}`: `{state, elapsed, event}`.
  `state` es `unknown`, `idle`, `working`, `approval`, `input`, `done`,
  `failed` o `interrupted`; `elapsed` son segundos de la tarea actual y
  `event` solo es distinto de cero para un aviso reciente. Si falta la
  fuente, `state` es `unknown` y no se inventa actividad. Este bloque no
  contiene prompts, mensajes ni historial.
- `status.payload.settings` contiene `profile`, `brightness`, `light`, `accent`,
  `symbols`, `motion`, `home`, `idle` (minutos, 0 = manual), `banner` (segundos)
  y `alerts`. El Deck puede enviar `display_setting` con `{profile,key,value}`
  exclusivamente para brillo, tema y acento del perfil activo.

Ejemplo:

```json
{"v":1,"type":"launch","source":"device","payload":{"app":"spotify","request_id":12543}}
{"v":1,"type":"launch_result","source":"agent","payload":{"request_id":12543,"result":"accepted"}}
```

El agente anuncia `launcher: true` en `status`. Solo acepta el ID del
catálogo y un identificador de solicitud, sin argumentos ni comandos.
No hay reintentos automáticos de apertura. Otros resultados posibles:
`unknown`, `busy`, `failed`.

## Firmware

### Compilar (sin flashear)

```powershell
cd "D:\Pablo Desarrollo\SpotyESP\PULSE_Deck"
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\build_firmware.ps1
```

El binario de aplicación queda en `firmware/PULSE_Deck/build/PULSE_Deck.ino.bin`.

## Pruebas

Agente:

```powershell
cd "D:\Pablo Desarrollo\SpotyESP\PULSE_Deck"
.\.venv\Scripts\python.exe -m pytest -q
```

Las pruebas de actividad usan eventos sintéticos: no consultan sesiones
reales, no envían prompts y no abren el puerto serial. El simulador opcional
en Windows usa el mismo LVGL, parser y UI, con puerto, panel y entrada
simulados. Genera `tools/sim/build/preview.png` y `notifications.png` con
datos de ejemplo. `settings.png` compara resumen, ajustes y tarjetas en ambos
temas. Añadir `--rebuild` al cambiar la configuración LVGL.

```powershell
.\.venv\Scripts\python.exe -m pip install ziglang==0.14.1 Pillow
.\.venv\Scripts\python.exe tools\sim\build.py
```

## Mediciones de recursos (agente, fase anterior)

- Agente real `--no-serial` (30 s): RSS promedio ~22.5 MB, máximo ~22.6 MB, 2 procesos Python observados.
- La medición puede no capturar picos muy breves de procesos hijos CLI.

## Limitaciones conocidas

- `context.used_percent` de OpenCode es **estimación** (tokens de contexto / límite modelo), no cuota proveedor.
- `quota` OpenCode se reporta `null` (no disponible de forma fiable).
- Los avisos de Codex CLI funcionan también desde la terminal de IntelliJ si
  el agente y la CLI usan la misma carpeta (`~/.codex/sessions` o
  `CODEX_HOME/sessions`). Se admiten eventos con y sin `ordinal`. Al arrancar,
  el agente busca tareas abiertas en los últimos 4 MiB de cada registro
  actualizado en los últimos cinco minutos. No repite avisos de tareas ya
  cerradas. Si no existe la carpeta de sesiones, se muestra «Sin señal».
- Un aviso se anuncia una sola vez y solo durante unos segundos. Si el Deck o
  el agente están desconectados en ese momento, no se reproduce al reconectar.
- Mapeo táctil USB a la derecha confirmado por el usuario en la versión 0.4.0.
- Hora/fecha dependen de timestamps `ts` recibidos del agente.
- La simulación no valida orientación física del FT6336G ni colores del LCD.

## Seguridad / reglas

- No modificar `D:\Pablo Desarrollo\SpotyESP\SpotifyESP_Web`.
- No tocar `D:\Pablo Desarrollo\SpotyESP\PULSE_backups\factory_backup.bin`.
- No flashear/erase/overwrite ESP32 sin autorización explícita.
- No prompts IA desde monitores. No desactivar auth OpenCode. No credenciales/historial completo.
- No Docker ni servicios de pago.

## Validación física (requiere autorización antes de flashear)

1. Confirmar que el puerto es COM14 y que no hay sesión serial ocupando el puerto.
2. Pedir autorización explícita para flasheo (sin autorización, no ejecutar).
3. Respetar los respaldos existentes y la configuración de `build/flash_args`.
4. Probar primero el diagnóstico táctil, luego el agente normal, sin monitor
   serial simultáneo. Comprobar un toque en Calc, un deslizamiento sin
   apertura, el acceso lateral Codex y la reconexión.
