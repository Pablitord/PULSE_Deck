"""Windows notification area and per-user sign-in shortcut for PULSE Deck."""
from __future__ import annotations

import argparse
import ctypes
import sys
import threading
import time
from pathlib import Path

import win32api
import win32con as con
import win32event
import win32gui as gui
import winerror
from win32com.client import Dispatch
from win32com.shell import shell, shellcon

from .config import AGENT_VERSION, DEVICE_NAME, DISPLAY_INTERVAL_S
from .history import UsageHistory
from .main import PulseAgent
from .preferences import Preferences, PROFILES
from .serial_transport import SerialTransport

ROOT = Path(__file__).resolve().parents[1]
ICON = ROOT / "agent" / "pulse.ico"
WINDOW = "PulseDeckTray"
TRAY = con.WM_APP + 1
STOPPED = con.WM_APP + 2
PAUSE, RESTART, AUTOSTART, EXIT, ALERTS, SETTINGS, PROFILE = range(1, 8)


def shortcut(folder: int) -> Path:
    return Path(shell.SHGetFolderPath(0, folder, None, 0)) / (DEVICE_NAME + ".lnk")


def set_shortcut(folder: int, enabled: bool) -> None:
    path = shortcut(folder)
    link = Dispatch("WScript.Shell").CreateShortcut(str(path))
    if path.exists() and link.Arguments != "-m agent.desktop":
        raise FileExistsError(f"El acceso existente no pertenece al agente: {path}")
    if not enabled:
        path.unlink(missing_ok=True)
        return
    link.TargetPath = str(Path(sys.executable).with_name("pythonw.exe"))
    link.Arguments = "-m agent.desktop"
    link.WorkingDirectory = str(ROOT)
    link.Description = "PULSE Deck · Lanzador USB y cuotas de Codex"
    link.IconLocation = str(ICON) + ",0"
    link.Save()


class Tray:
    def __init__(self, health_log: str | None):
        self.health_log = health_log
        self.preferences = Preferences()
        self.editor = None
        self.focus = threading.Event()
        self.agent = None
        self.stopping = False
        self.tip = ""
        self.taskbar = gui.RegisterWindowMessage("TaskbarCreated")
        wc = gui.WNDCLASS()
        wc.lpszClassName = WINDOW
        wc.hInstance = win32api.GetModuleHandle(None)
        wc.lpfnWndProc = self.on_message
        gui.RegisterClass(wc)
        self.hwnd = gui.CreateWindow(WINDOW, DEVICE_NAME, 0, 0, 0, 0, 0, 0, 0, wc.hInstance, None)
        self.icon = gui.LoadImage(0, str(ICON), con.IMAGE_ICON, 32, 32, con.LR_LOADFROMFILE)

    def start(self):
        self.agent = PulseAgent(serial=SerialTransport(), history=UsageHistory(), preferences=self.preferences)
        if self.health_log:
            self.agent.enable_health_log(self.health_log)
        self.agent.start()
        self.refresh()

    def status(self):
        if self.stopping:
            return "Deteniendo…"
        if not self.agent:
            return "En pausa"
        port = self.agent.serial.connected_port
        return f"Conectado · {port}" if port else "Esperando al Deck por USB"

    def refresh(self):
        tip = f"{DEVICE_NAME} · {self.status()}"
        if self.tip == tip:
            return
        flags = gui.NIF_ICON | gui.NIF_MESSAGE | gui.NIF_TIP
        try:
            gui.Shell_NotifyIcon(gui.NIM_MODIFY if self.tip else gui.NIM_ADD,
                                 (self.hwnd, 1, flags, TRAY, self.icon, tip))
            self.tip = tip
        except gui.error:
            self.tip = ""  # Explorer may still be loading after sign-in.

    def menu(self):
        menu = gui.CreatePopupMenu()
        try:
            gui.AppendMenu(menu, con.MF_GRAYED, 0, f"{DEVICE_NAME} {AGENT_VERSION} · {self.status()}")
            gui.AppendMenu(menu, con.MF_SEPARATOR, 0, "")
            disabled = con.MF_GRAYED if self.stopping else 0
            gui.AppendMenu(menu, disabled, PAUSE, "Pausar" if self.agent else "Reanudar")
            gui.AppendMenu(menu, disabled, RESTART, "Reiniciar agente")
            gui.AppendMenu(menu, con.MF_CHECKED if self.preferences.current["alerts"] else 0, ALERTS, "Avisos de IA")
            gui.AppendMenu(menu, con.MF_SEPARATOR, 0, "")
            for i, name in enumerate(PROFILES):
                checked = con.MF_CHECKED if name == self.preferences.data["profile"] else 0
                gui.AppendMenu(menu, checked, PROFILE+i, "Perfil · " + name)
            gui.AppendMenu(menu, 0, SETTINGS, "Configuración…")
            gui.AppendMenu(menu, con.MF_SEPARATOR, 0, "")
            checked = con.MF_CHECKED if shortcut(shellcon.CSIDL_STARTUP).exists() else 0
            gui.AppendMenu(menu, checked, AUTOSTART, "Iniciar con Windows")
            gui.AppendMenu(menu, con.MF_SEPARATOR, 0, "")
            gui.AppendMenu(menu, 0, EXIT, "Salir")
            x, y = gui.GetCursorPos()
            gui.SetForegroundWindow(self.hwnd)
            gui.TrackPopupMenu(menu, con.TPM_RIGHTBUTTON, x, y, 0, self.hwnd, None)
            gui.PostMessage(self.hwnd, con.WM_NULL, 0, 0)
        finally:
            gui.DestroyMenu(menu)

    def command(self, action):
        if action == EXIT:
            gui.DestroyWindow(self.hwnd)
        elif action == SETTINGS:
            if self.editor and self.editor.is_alive():
                self.focus.set()
            else:
                from .configurator import edit
                self.editor = threading.Thread(target=edit, args=(self.preferences, self.focus), daemon=True)
                self.editor.start()
        elif action == ALERTS or PROFILE <= action < PROFILE+len(PROFILES):
            name = self.preferences.data["profile"]
            try:
                self.preferences.save({name: {"alerts": not self.preferences.current["alerts"]}}
                                      if action == ALERTS else {"profile": PROFILES[action-PROFILE]})
            except OSError as exc:
                gui.MessageBox(self.hwnd, str(exc), DEVICE_NAME, con.MB_ICONERROR)
        elif action == AUTOSTART:
            folder = shellcon.CSIDL_STARTUP
            try:
                set_shortcut(folder, not shortcut(folder).exists())
            except Exception as exc:
                gui.MessageBox(self.hwnd, str(exc), DEVICE_NAME, con.MB_ICONERROR)
        elif action in (PAUSE, RESTART) and not self.stopping:
            if not self.agent:
                self.start()
                return
            self.stopping = True
            self.refresh()
            agent = self.agent

            def stop():
                agent.stop()
                if gui.IsWindow(self.hwnd):
                    gui.PostMessage(self.hwnd, STOPPED, int(action == RESTART), 0)

            threading.Thread(target=stop, daemon=True).start()

    def on_message(self, hwnd, msg, wparam, lparam):
        if msg == TRAY and lparam in (con.WM_LBUTTONUP, con.WM_RBUTTONUP):
            self.menu()
        elif msg == con.WM_COMMAND:
            self.command(wparam & 0xffff)
        elif msg == STOPPED:
            self.agent = None
            self.stopping = False
            if wparam:
                self.start()
            else:
                self.refresh()
        elif msg == self.taskbar:
            self.tip = ""
            self.refresh()
        elif msg == con.WM_DESTROY:
            gui.Shell_NotifyIcon(gui.NIM_DELETE, (hwnd, 1))
            gui.PostQuitMessage(0)
        else:
            return gui.DefWindowProc(hwnd, msg, wparam, lparam)
        return 0

    def run(self):
        self.start()
        next_report = time.monotonic() + DISPLAY_INTERVAL_S
        try:
            while not gui.PumpWaitingMessages():
                now = time.monotonic()
                if now >= next_report:
                    self.refresh()
                    if self.health_log and self.agent and not self.stopping:
                        self.agent.report_health()
                    next_report = now + DISPLAY_INTERVAL_S
                wait_ms = max(1, int((next_report - time.monotonic()) * 1000))
                win32event.MsgWaitForMultipleObjects((), False, wait_ms, con.QS_ALLINPUT)
        finally:
            if self.agent and not self.stopping:
                self.agent.stop()
            gui.DestroyIcon(self.icon)


def main():
    parser = argparse.ArgumentParser()
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--install", action="store_true", help="Crear accesos de Inicio e inicio automático")
    group.add_argument("--uninstall", action="store_true", help="Quitar ambos accesos")
    parser.add_argument("--health-log")
    args = parser.parse_args()
    if args.install or args.uninstall:
        for folder in (shellcon.CSIDL_PROGRAMS, shellcon.CSIDL_STARTUP):
            set_shortcut(folder, args.install)
        return
    mutex = win32event.CreateMutex(None, False, r"Local\PULSE_Deck_Tray")
    if win32api.GetLastError() == winerror.ERROR_ALREADY_EXISTS:
        return
    try:
        ctypes.windll.user32.SetProcessDPIAware()
        Tray(args.health_log).run()
    finally:
        mutex.Close()


if __name__ == "__main__":
    main()
