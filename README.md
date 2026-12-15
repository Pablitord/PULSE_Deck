# PULSE Deck

> **Estado para retomar — fase 3.2:** firmware instalado en la ESP32; orientación
> y estabilidad de pantalla confirmadas por el usuario. Los pines del FT6336G
> se corrigieron a SDA 16, SCL 15, RESET 18 e INT 17. El controlador y LVGL
> registraron eventos, pero queda pendiente la comprobación física de las cuatro
> esquinas y el centro, y la calibración si fuera necesaria. El diagnóstico se
> activa con `python -m agent --port COM14 --touch-diagnostic`. La interfaz y
> el color siguen pendientes de una referencia visual; no se deben considerar
> validados. La suspensión y el brillo variable están desactivados durante las
> pruebas. Los respaldos de flash permanecen fuera de este repositorio.

PULSE Deck es un dispositivo físico de escritorio para Windows basado en una
ESP32-S3 con pantalla táctil. El objetivo es mostrar cuotas/contexto de
Codex y OpenCode, lanzar apps de Windows y más adelante integrar Spotify.

Este directorio contiene el **agente de escritorio** (Python) y el **firmware**
de la ESP32-S3. El firmware **no se flashea** sin autorización explícita.

## Estado actual (Fase 2 - 2026-12-15)

Implementado:

- Agente Python (`agent/`): monitores Codex/OpenCode (solo lecturas locales, sin
  prompts IA), snapshot con último dato válido (`stale`), transporte serial JSONL
  v1 con detección de ESP32 y reconexión.
- Firmware PULSE Deck (`firmware/PULSE_Deck/`): UI LVGL oscura 320x240 landscape
  (ILI9341V + FT6336G), 4 pantallas (Inicio, Monitor IA, Apps, Ajustes),
  parser JSONL v1, hello/heartbeat/ping handling, estado desconectado con caché.
- Compilación verificada con Arduino CLI + ESP32 core 3.3.13 (sin flasheo).
- Pruebas del agente: 20/20 pasando.

Pendiente (próximas fases):

- Validación física en hardware (COM14) **solo con autorización de flasheo**.
- Ajuste fino de mapeo táctil/rotación si la prueba física lo requiere.
- Icono en bandeja, pausa/salida/inicio automático.
- Lanzador real de apps Windows (actualmente botones demo en firmware).
- Brillo/suspensión persistentes y controles avanzados.
- Integración Spotify (reusar referencia de `SpotifyESP_Web`, sin modificarla).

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
    serial_transport.py
    main.py
  firmware/
    PULSE_Deck/                  # firmware nuevo (independiente)
      PULSE_Deck.ino             # entrypoint Arduino
      pulse_config.h             # pines/constantes
      pulse_state.h              # modelos de estado
      pulse_panel.h/.cpp         # TFT_eSPI + init ILI9341V + backlight
      pulse_touch.h/.cpp         # FT6336G + mapeo landscape
      pulse_protocol.h/.cpp      # parser JSONL v1 (serial)
      pulse_ui.h/.cpp            # UI LVGL (4 pantallas)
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
cd D:\Pablo Desarrollo\SpotyESP\PULSE_Deck
py -3.11 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
```

### Uso

```powershell
.\.venv\Scripts\python.exe -m agent --detect-port
.\.venv\Scripts\python.exe -m agent --once --no-serial
.\.venv\Scripts\python.exe -m agent
```

Opciones: `--port COM14`, `--no-serial`.

## Contrato serial JSONL v1 (fuente de verdad: agente)

- Transporte: USB serial, 115200 por defecto.
- Formato: **un objeto JSON por línea** (UTF-8, `\n`).
- Campos: `v`, `type`, `ts`, `source`, `payload`.
- Agente -> dispositivo: `hello_ack`, `status`, `heartbeat`, `pong`.
- Dispositivo -> agente: `hello`, `ping` (futuro), `get_status` (futuro).
- Líneas inválidas/parciales se ignoran. Reconnect/backoff en agente.
- Firmware limita línea JSON a 4096 bytes y documento JSON a 6144 bytes.

Ejemplo:

```json
{"v":1,"type":"status","ts":"2026-12-14T23:00:00-05:00","source":"agent","payload":{"codex":{...},"opencode":{...}}}
```

## Firmware (Fase 2)

### Qué implementa

- **Inicio**: hora/fecha (desde `ts` del agente), estado USB/agente, accesos rápidos.
- **Monitor IA**: Codex (5h + semanal, % disponible, barras, reset; si 5h completa no muestra cuenta regresiva engañosa) y OpenCode (modelo/proveedor/variante/tokens/capacidad/% contexto estimado). Estados offline/idle/active/desactualizado.
- **Aplicaciones**: grilla 4x2 (Codex, OpenCode, Edge, Word, VS Code, Spotify, Terminal, Explorador). Botones demo (sin ejecutar acciones en Windows).
- **Ajustes**: brillo, suspensión, estado conexión, info dispositivo.
- **Comportamiento**: no bloquea LVGL con serial; parseo por líneas no bloqueante; ignora basura/JSON inválido; conserva últimos datos y marca desconexión por timeout.

### Compilar (sin flashear)

```powershell
cd D:\Pablo Desarrollo\SpotyESP\PULSE_Deck
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\build_firmware.ps1
```

Compilación verificada (2026-12-15):

- Sketch: `627,227 bytes` (19%) de 3,145,728 bytes.
- RAM global: `45,360 bytes` (13%) de 327,680 bytes (libres ~282,320 bytes para locals/stack).
- Binario app: `PULSE_Deck.ino.bin` (627,376 bytes).
- Sin errores de compilación; warnings no detectados en el log final.

## Pruebas

Agente:

```powershell
cd D:\Pablo Desarrollo\SpotyESP\PULSE_Deck
.\.venv\Scripts\python.exe -m pytest -q
```

Resultado verificado: `20 passed`.

Firmware:

- Compilación completa con `arduino-cli` (ESP32 core 3.3.13, board ESP32-S3, PSRAM OPI, USB CDC on boot). 
- No hay pruebas host-side automatizadas de LVGL/UI en esta fase; la validación de parser/protocolo está cubierta del lado agente y el parser del firmware se validó por compilación y revisión defensiva.

## Mediciones de recursos (agente, fase anterior)

- Agente real `--no-serial` (30 s): RSS promedio ~22.5 MB, máximo ~22.6 MB, 2 procesos Python observados.
- La medición puede no capturar picos muy breves de procesos hijos CLI.

## Limitaciones conocidas

- `context.used_percent` de OpenCode es **estimación** (tokens de contexto / límite modelo), no cuota proveedor.
- `quota` OpenCode se reporta `null` (no disponible de forma fiable).
- Mapeo táctil landscape se implementó por referencia de rotación; requiere confirmación en hardware real.
- Hora/fecha dependen de timestamps `ts` recibidos del agente.
- Sin flasheo realizado en esta fase (por seguridad). No se probó en pantalla real todavía.
- Apps en firmware son demo visual; no ejecutan acciones en Windows.
- No hay pruebas automáticas de UI LVGL en host.

## Seguridad / reglas

- No modificar `D:\Pablo Desarrollo\SpotyESP\SpotifyESP_Web`.
- No tocar `D:\Pablo Desarrollo\SpotyESP\PULSE_backups\factory_backup.bin`.
- No flashear/erase/overwrite ESP32 sin autorización explícita.
- No prompts IA desde monitores. No desactivar auth OpenCode. No credenciales/historial completo.
- No Docker ni servicios de pago.

## Primera prueba física (requiere autorización antes de flashear)

1. Confirmar que el puerto es COM14 y que no hay sesión serial ocupando el puerto.
2. Pedir autorización explícita para flasheo (sin autorización, no ejecutar).
3. Hacer backup del firmware actual (ya existe backup de fábrica; no sobrescribirlo). Guardar nuevo backup en ruta nueva.
4. Flashear `firmware/PULSE_Deck/build/PULSE_Deck.ino.bin` con arduino-cli/esptool.
5. Abrir monitor serial a 115200 y verificar boot + mensajes `hello`.
6. Ejecutar agente: `.\.venv\Scripts\python.exe -m agent --port COM14`.
7. Validar en pantalla: hora/fecha, estado USB/agente, datos Codex/OpenCode, cambio de pantallas, touch, brillo y suspensión/despertar por toque.
