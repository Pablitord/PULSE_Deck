"""On-demand Windows preferences editor; no serial or monitor work here."""
from __future__ import annotations

import tkinter as tk
from tkinter import filedialog, messagebox, ttk
from pathlib import Path

from .launcher import APPS
from .preferences import ACCENTS, DEFAULTS, OPTIONS, PROFILES

BG, PANEL, INK, DIM, BLUE = "#0a101d", "#151f32", "#f2f6ff", "#b2c1dc", "#69d5ff"
TABS = ("Pantalla", "Actividad", "Aplicaciones")


class Configurator:
    def __init__(self, root, store):
        self.root, self.store = root, store
        root.title("PULSE Deck · Configuración")
        root.configure(bg=BG)
        root.iconbitmap(str(Path(__file__).with_name("pulse.ico")))
        root.resizable(False, False)
        root.option_add("*Font", "{Segoe UI} 10")
        style = ttk.Style(root)
        style.theme_use("clam")
        style.configure("TCombobox", padding=6, arrowsize=15, arrowcolor=BLUE,
                        background="#233652", bordercolor="#344962", lightcolor="#344962",
                        darkcolor="#344962", selectbackground="#233652", selectforeground=INK)
        style.map("TCombobox", fieldbackground=[("readonly", "#233652")],
                  foreground=[("readonly", INK)], background=[("active", "#305478")])
        root.grid_columnconfigure(1, minsize=435)
        data = self.original = store.data
        self.profile = data["profile"]
        self.values = {name: data[name].copy() for name in PROFILES}
        self.apps = data["apps"].copy()
        self.app = next(iter(APPS))
        self.tab = 0
        self.text(root, "PULSE  /  Deck", BLUE, 14).grid(row=0, column=0, padx=24, pady=18, sticky="w")
        profiles = tk.Frame(root, bg=BG)
        profiles.grid(row=0, column=1, sticky="e", padx=22)
        self.profiles = [self.btn(profiles, name, lambda n=name: self.switch(n)) for name in PROFILES]
        for b in self.profiles:
            b.pack(side="left", padx=2)
        side = tk.Frame(root, bg=BG)
        side.grid(row=1, column=0, sticky="ns", padx=16)
        self.tabs = [self.btn(side, title, lambda i=i: self.show(i)) for i, title in enumerate(TABS)]
        for b in self.tabs:
            b.pack(fill="x", pady=4)
        self.btn(side, "Restablecer perfil", self.reset).pack(side="bottom", pady=6)
        self.panel = tk.Frame(root, bg=PANEL, padx=22, pady=16)
        self.panel.grid(row=1, column=1, sticky="nsew", padx=(0, 24))
        footer = tk.Frame(root, bg=BG)
        footer.grid(row=2, column=0, columnspan=2, sticky="ew", padx=22, pady=18)
        self.note = self.text(footer, "", DIM)
        self.note.pack(side="left")
        self.btn(footer, "Guardar y activar", self.save, True).pack(side="right")
        self.btn(footer, "Cancelar", root.destroy).pack(side="right", padx=8)
        self.show(0)

    @staticmethod
    def text(parent, title, color=INK, size=10):
        return tk.Label(parent, text=title, fg=color, bg=parent["bg"], anchor="w",
                        font=("Segoe UI Semibold" if size > 10 else "Segoe UI", size))

    @staticmethod
    def btn(parent, title, command, primary=False):
        return tk.Button(parent, text=title, command=command, relief="flat", bd=0,
                         cursor="hand2", padx=12, pady=7, bg=BLUE if primary else PANEL,
                         fg=BG if primary else INK, activebackground="#a5e6ff", activeforeground=BG)

    def switch(self, name):
        self.profile = name
        self.show(self.tab)

    def reset(self):
        self.values[self.profile] = DEFAULTS[PROFILES.index(self.profile)].copy()
        self.show(0)

    def choice(self, row, title, key, labels):
        panel = self.panel
        self.text(panel, title).grid(row=row, column=0, sticky="w", pady=5, padx=(0, 25))
        panel.grid_columnconfigure(1, weight=1)
        options = OPTIONS[key]
        box = ttk.Combobox(panel, values=labels, state="readonly", width=21)
        box.current(options.index(self.values[self.profile][key]))
        box.grid(row=row, column=1, sticky="ew", pady=4)
        box.bind("<<ComboboxSelected>>",
                 lambda _: self.values[self.profile].update({key: options[box.current()]}))

    def show(self, tab):
        self.tab = tab
        for buttons, selected in ((self.profiles, PROFILES.index(self.profile)), (self.tabs, tab)):
            for i, button in enumerate(buttons):
                button.configure(bg="#233d5d" if i == selected else BG, fg=BLUE if i == selected else DIM)
        self.note.configure(text="Perfil al guardar: " + self.profile)
        for child in self.panel.winfo_children():
            child.destroy()
        self.text(self.panel, TABS[tab], INK, 15).grid(row=0, column=0, columnspan=2, sticky="w", pady=(0, 10))
        if tab == 0:
            self.choice(1, "Pantalla inicial", "home", ("IA · Resumen", "Apps"))
            self.choice(2, "Tema", "light", ("Oscuro", "Claro"))
            self.choice(3, "Color de acento", "accent", ACCENTS)
            self.choice(4, "Brillo", "brightness", [f"{n} %" for n in OPTIONS["brightness"]])
            self.choice(5, "Indicadores de IA", "symbols", ("Símbolos", "Puntos"))
            self.choice(6, "Pulso al trabajar", "motion", ("Activado", "Desactivado"))
            self.choice(7, "Modo escritorio", "idle", [f"Tras {n} min" if n else "Solo manual" for n in OPTIONS["idle"]])
        elif tab == 1:
            self.choice(1, "Avisos de IA", "alerts", ("Activados", "Silenciados"))
            self.choice(2, "Duración del aviso", "banner", [f"{n} s" for n in OPTIONS["banner"]])
            self.choice(3, "Consulta de OpenCode", "opencode", [f"Cada {n} s" for n in OPTIONS["opencode"]])
            self.choice(4, "Cuotas de Codex", "codex", [f"Cada {n} s" for n in OPTIONS["codex"]])
            self.text(self.panel, "El inicio de tarea se anuncia durante 3 s.\n"
                      "Silenciar conserva las tarjetas de actividad.\n"
                      "La actividad de Codex se lee cada 3 s.", DIM).grid(
                          row=5, column=0, columnspan=2, sticky="w", pady=16)
        else:
            self.app_panel()
        # Keep the frame stable across tabs and adapt to Windows font scaling.
        self.root.update_idletasks()
        self.root.grid_columnconfigure(1, minsize=max(self.root.grid_columnconfigure(1)["minsize"],
                                                      self.panel.winfo_reqwidth()+24))
        self.root.grid_rowconfigure(1, minsize=max(self.root.grid_rowconfigure(1)["minsize"],
                                                   self.panel.winfo_reqheight()))

    def app_panel(self):
        panel = self.panel
        self.text(panel, "Accesos compartidos por todos los perfiles", DIM).grid(
            row=1, column=0, columnspan=2, sticky="w", pady=6)
        keys = list(APPS)
        box = ttk.Combobox(panel, state="readonly", values=[
            f"{i+1:02}   {APPS[key]['label']}" for i, key in enumerate(keys)])
        box.current(keys.index(self.app))
        box.grid(row=2, column=0, columnspan=2, sticky="ew", pady=8)
        target = self.text(panel, "")
        target.configure(wraplength=340, justify="left", height=4)
        target.grid(row=3, column=0, columnspan=2, sticky="w")

        def refresh(*_):
            self.app = keys[box.current()]
            target.configure(text=self.apps.get(self.app, APPS[self.app]["target"]))

        def browse():
            path = filedialog.askopenfilename(parent=self.root, title="Elegir ejecutable local",
                                              filetypes=[("Aplicación", "*.exe")])
            if path:
                self.apps[self.app] = str(Path(path))
                refresh()

        def restore():
            self.apps.pop(self.app, None)
            refresh()

        box.bind("<<ComboboxSelected>>", refresh)
        refresh()
        self.btn(panel, "Elegir .exe…", browse, True).grid(row=4, column=0, sticky="w", pady=8)
        self.btn(panel, "Usar original", restore).grid(row=4, column=1, sticky="e")
        self.text(panel, "Se conserva el nombre y el icono del Deck.", DIM).grid(
            row=5, column=0, columnspan=2, sticky="w", pady=8)

    def save(self):
        # Merge only edits: the user may have adjusted brightness on the Deck.
        changes = {n: {k: v for k, v in values.items() if v != self.original[n][k]}
                   for n, values in self.values.items()}
        try:
            self.store.save(dict(changes, apps=self.apps, profile=self.profile))
        except (ValueError, OSError) as error:
            messagebox.showerror("No se pudo guardar", str(error), parent=self.root)
            return
        self.root.destroy()


def _raise_window(root, focus):
    if focus.is_set():
        focus.clear()
        root.deiconify()
        root.lift()
        root.focus_force()
    root.after(250, _raise_window, root, focus)


def edit(store, focus):
    root = tk.Tk()
    Configurator(root, store)
    _raise_window(root, focus)
    root.mainloop()
