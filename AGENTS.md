# AGENTS / Arquitectura de PULSE Deck

Documento operativo para humanos y agentes que trabajen en este repo.

## Objetivo

PULSE Deck es un dispositivo de escritorio (ESP32-S3 + pantalla táctil) que
muestra estado de Codex/OpenCode y ejecuta acciones en Windows. La PC corre un
agente ligero; la ESP32 muestra UI y envía acciones.

## Reglas de seguridad (obligatorias)

- **No modificar** `D:\Pablo Desarrollo\SpotyESP\SpotifyESP_Web` (solo referencia).
- **No tocar** `D:\Pablo Desarrollo\SpotyESP\PULSE_backups\factory_backup.bin`.
- **No flashear** ni sobrescribir firmware de la ESP32 sin autorización explícita.
- No generar solicitudes de IA desde los monitores.
- No desactivar autenticación de OpenCode ni extraer/guardar credenciales.
- No almacenar credenciales ni historiales completos.
- No usar Docker ni servicios de pago.
- Preferir trabajo en disco D; minimizar CPU/RAM/disco.

## Arquitectura

```text
+--------------------+        USB JSONL (v1)        +----------------------+
|  Windows Agent     | <--------------------------> |  ESP32-S3 PULSE Deck |
|  (Python, .venv)   |   115200, newline-delimited   |  (Arduino + LVGL)    |
|                    |                               |  UI 320x240 landscape|
|  codex_monitor ----+                               +----------------------+
|  opencode_monitor -+--> status/heartbeat/hello_ack
|  serial_transport  |<-- hello / launch / telemetry
+--------------------+
```

### Módulos agente (Python)

- `agent/config.py`: intervalos, TTLs, USB IDs, versión protocolo.
- `agent/codex_monitor.py`: `codex app-server` stdio + `account/rateLimits/read`.
- `agent/opencode_monitor.py`: `opencode api GET ...` con caché de modelo/contexto y observación de actividad.
- `agent/activity.py`: estados transitorios de tareas OpenCode/Codex, tiempo transcurrido y deduplicación. Solo publica estado, segundos y número de evento; no guarda prompts ni historial.
- `agent/serial_transport.py`: detección COM ESP32, JSONL framing, validación, RX thread, backoff.
- `agent/main.py`: orquestación, snapshot, `stale`/último dato bueno, actividad, CLI.
- `agent/launcher.py` y `agent/apps.json`: IDs permitidos, cola acotada y apertura local con Windows Shell. No aceptar rutas ni argumentos por USB.
- `agent/desktop.py`: entrada de bandeja de Windows, inicio por usuario y exclusión de instancias. Pausar o salir antes de abrir el puerto por otra vía. **Avisos de IA** activa o desactiva las notificaciones sin detener los monitores.
- `agent/preferences.py` y `agent/configurator.py`: tres perfiles, validación y guardado atómico local en `.pulse/settings.json`, editor Tk bajo demanda. Los destinos de apps solo se editan en Windows. El perfil Diagnóstico no habilita el diagnóstico táctil.
- `agent/history.py`: solo fecha y máximos diarios de las cuotas observadas, siete días, en `.pulse/`; nunca guardar snapshots, prompts ni títulos de sesión.

### Módulos firmware (ESP32-S3)

- `firmware/PULSE_Deck/PULSE_Deck.ino`: setup/loop no bloqueante.
- `pulse_config.h`: pines, tamaños, tiempos, protocolo.
- `pulse_state.h`: modelos de estado (Codex/OpenCode/actividad/clock/estado conexión).
- `pulse_panel.*`: ILI9341V via TFT_eSPI (HSPI), rotación landscape, backlight PWM.
- `pulse_touch.*`: FT6336G por I2C, mapeo USB derecha `(rawY, 239-rawX)`. Brillo PWM 10–100 %, suspensión desactivada.
- `pulse_protocol.*`: parser JSONL v1 tolerante (líneas incompletas/basura/overflow), límites de buffer/JSON.
- `pulse_ui.*`: LVGL, dos páginas de Apps 4×3, Codex con historial por ventana, IA con resumen y acceso al contexto desde la tarjeta OpenCode, y Deck. El reloj lateral es informativo. Avisos transitorios sobre cualquier vista, incluido el modo escritorio; el toque solo cierra el aviso. Reloj tras 3 minutos por defecto o manual; consumir el primer toque al salir. Reconstruir la paleta fuera de callbacks táctiles. Mantener MADCTL `0x68`.
- `deck_icons.cpp` y `deck_fonts.cpp`: regenerar con `tools/deck_icons.py` (Windows) y `tools/spanish_fonts.py` respectivamente; requieren Pillow.

## Contrato de datos (snapshot JSONL v1)

Campos comunes: `v`, `type`, `ts`, `source`, `payload`.

Tipos actuales:

| Dirección | type | payload |
|---|---|---|
| device->agent | `hello` | `{device, fw, name}` |
| agent->device | `hello_ack` | `{agent, version}` |
| agent->device | `status` | snapshot completo, incluidos `activity` y `settings` |
| device->agent | `display_setting` | `{profile,key,value}` solo `brightness`, `light`, `accent` del perfil activo |
| agent->device | `heartbeat` | `{ts}` |
| device->agent | `ping` | `{nonce?}` (soportado por agente) |
| agent->device | `pong` | `{nonce?}` |
| device->agent | `get_status` | `{}` (soportado por agente) |
| device->agent | `launch` | `{app, request_id}` |
| agent->device | `launch_result` | `{request_id, result}` |
| agent->device | `touch_diagnostic` | `{enabled}` |
| device->agent | `telemetry`, `touch_event`, `touch_diagnostic_ack` | estado y pulsaciones |

Reglas:
- Rechazar/ignorar versiones desconocidas (`v!=1`).
- Ignorar JSON inválido, líneas no JSON y payloads malformados.
- No bloquear UI por lectura serial.
- Conservar último dato válido cuando llega error/desconexión (`stale`).
- `status.payload.activity.{opencode,codex}` contiene `{state, elapsed, event}`.
  `state` puede ser `unknown`, `idle`, `working`, `approval`, `input`, `done`,
  `failed` o `interrupted`. `event` solo es distinto de cero durante el aviso
  transitorio; el firmware lo usa para deduplicar. Sin fuente fiable se envía
  `unknown`; nunca se deduce actividad del consumo de cuota.
- La actividad no transporta prompts, mensajes, títulos nuevos ni historial.
  OpenCode se consulta con su API autenticada; Codex solo lee registros locales
  de sesiones y no aprueba permisos ni formularios.

## Hardware (referencia validada del proyecto anterior)

- ESP32-S3 N16R8 (16MB flash, 8MB PSRAM OPI), LCDWiki ES3C28P.
- ILI9341V SPI (HSPI/SPI2): `SCK=12, MISO=13, MOSI=11, CS=10, DC=46, BL=45`.
- FT6336G I2C: `SDA=16, SCL=15, RST=18, INT=17`, addr `0x38` (referencia Spotify; corregido en fase 3.2).
- USB CDC on boot habilitado (`ARDUINO_USB_CDC_ON_BOOT=1`).

## Estrategia de pruebas

- `pytest` en `tests/` (agente y transporte/protocolo Python, simulado).
- `tests/test_activity.py` usa eventos sintéticos y dobles de la API; no consulta sesiones reales, no envía prompts y no abre el puerto serial.
- No tocar servicios reales en tests automatizados; no enviar prompts IA.
- Firmware: compilación `arduino-cli` (sin flasheo) como verificación mínima.
- Prueba de UI y protocolo en Windows: `.\.venv\Scripts\python.exe tools\sim\build.py` (Zig y Pillow, ver README). Cubre avisos, prioridad, cierre táctil, modo escritorio y diagnóstico.

## Compilación firmware

```powershell
cd "D:\Pablo Desarrollo\SpotyESP\PULSE_Deck"
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\build_firmware.ps1
```

- Artefacto: `firmware/PULSE_Deck/build/PULSE_Deck.ino.bin`

## Notas de implementación

- OpenCode `context` es estimación; `quota` no fiable -> `null`.
- Si Codex 5h está completa, UI muestra “Cuota completa” para evitar cuenta regresiva engañosa.
- Los avisos de Codex requieren registros locales en `~/.codex/sessions` o `CODEX_HOME`; sin ellos se muestra «Sin señal» y no se crean sesiones artificiales.
- La actividad se anuncia una sola vez y caduca; una desconexión durante el aviso no lo reproduce al reconectar.
- OpenCode expone permisos y formularios pendientes por sesión (`/api/session/{id}/permission` y `/form`); la lista global puede venir filtrada por otro directorio.
- Mapeo landscape con USB derecha confirmado por el usuario en la versión 0.4.0.
- Cualquier flasheo/erase de ESP32 requiere autorización explícita previa.
