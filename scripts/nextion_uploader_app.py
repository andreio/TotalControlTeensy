#!/usr/bin/env python3
"""
Nextion Uploader: a small window around nextion_upload.py.
Pick the .tft built by Nextion Editor (File > TFT file output), check the
display, upload (partial by default). Build a double-clickable app with
scripts/make_uploader_app.sh.
"""
import json
import os
import queue
import sys
import threading
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nextion_upload as nu  # noqa: E402

PREFS = os.path.expanduser("~/Library/Application Support/Nextion Uploader/settings.json")
BAUDS = ["921600", "512000", "256000", "230400", "115200", "57600", "9600"]
HINT = "Close Nextion Editor's serial connection and any serial monitor on the port first."


def load_prefs():
    try:
        with open(PREFS) as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def save_prefs(prefs):
    try:
        os.makedirs(os.path.dirname(PREFS), exist_ok=True)
        with open(PREFS, "w") as f:
            json.dump(prefs, f, indent=2)
    except OSError:
        pass


class App:
    def __init__(self, root):
        self.root = root
        self.events = queue.Queue()
        self.cancel = threading.Event()
        self.busy = False

        prefs = load_prefs()
        self.file = tk.StringVar(value=prefs.get("file", ""))
        self.port = tk.StringVar(value=prefs.get("port", ""))
        self.baud = tk.StringVar(value=prefs.get("baud", "921600"))
        self.partial = tk.BooleanVar(value=prefs.get("partial", True))
        self.display = tk.StringVar(value="Display: not checked yet")
        self.status = tk.StringVar(value=HINT)

        root.title("Nextion Uploader")
        root.minsize(560, 0)
        root.protocol("WM_DELETE_WINDOW", self.quit)
        self.build()
        self.refresh_ports()
        root.after(50, self.poll)

    # ---------------------------------------------------------------- UI ----
    def build(self):
        f = ttk.Frame(self.root, padding=14)
        f.grid(sticky="nsew")
        self.root.columnconfigure(0, weight=1)
        self.root.rowconfigure(0, weight=1)
        f.columnconfigure(1, weight=1)

        ttk.Label(f, text="TFT file").grid(row=0, column=0, sticky="w", pady=3)
        ttk.Entry(f, textvariable=self.file).grid(row=0, column=1, sticky="ew", padx=6)
        self.choose_btn = ttk.Button(f, text="Choose…", command=self.choose_file)
        self.choose_btn.grid(row=0, column=2, sticky="ew")

        ttk.Label(f, text="Port").grid(row=1, column=0, sticky="w", pady=3)
        self.port_box = ttk.Combobox(f, textvariable=self.port)
        self.port_box.grid(row=1, column=1, sticky="ew", padx=6)
        ttk.Button(f, text="Refresh", command=self.refresh_ports).grid(row=1, column=2, sticky="ew")

        ttk.Label(f, text="Baud").grid(row=2, column=0, sticky="w", pady=3)
        options = ttk.Frame(f)
        options.grid(row=2, column=1, columnspan=2, sticky="w", padx=6)
        ttk.Combobox(options, textvariable=self.baud, values=BAUDS, width=9).pack(side="left")
        ttk.Checkbutton(options, text="Partial upload (skip what the display already has)",
                        variable=self.partial).pack(side="left", padx=12)

        ttk.Separator(f).grid(row=3, column=0, columnspan=3, sticky="ew", pady=10)

        ttk.Label(f, textvariable=self.display).grid(row=4, column=0, columnspan=2, sticky="w")
        self.check_btn = ttk.Button(f, text="Check display", command=self.check_display)
        self.check_btn.grid(row=4, column=2, sticky="ew")

        self.bar = ttk.Progressbar(f, maximum=1000)
        self.bar.grid(row=5, column=0, columnspan=3, sticky="ew", pady=(12, 4))
        ttk.Label(f, textvariable=self.status, wraplength=520).grid(row=6, column=0, columnspan=3, sticky="w")

        log_frame = ttk.Frame(f)
        log_frame.grid(row=7, column=0, columnspan=3, sticky="nsew", pady=(10, 0))
        f.rowconfigure(7, weight=1)
        self.log_text = tk.Text(log_frame, height=8, width=70, state="disabled", wrap="word",
                                font=("Menlo", 11), relief="flat", borderwidth=1)
        scroll = ttk.Scrollbar(log_frame, command=self.log_text.yview)
        self.log_text.configure(yscrollcommand=scroll.set)
        self.log_text.pack(side="left", fill="both", expand=True)
        scroll.pack(side="right", fill="y")

        buttons = ttk.Frame(f)
        buttons.grid(row=8, column=0, columnspan=3, sticky="e", pady=(12, 0))
        self.cancel_btn = ttk.Button(buttons, text="Cancel", command=self.cancel.set, state="disabled")
        self.cancel_btn.pack(side="left", padx=6)
        self.upload_btn = ttk.Button(buttons, text="Upload", command=self.start_upload, default="active")
        self.upload_btn.pack(side="left")
        self.root.bind("<Return>", lambda e: self.start_upload())

    def log(self, text):
        self.log_text.configure(state="normal")
        self.log_text.insert("end", text + "\n")
        self.log_text.see("end")
        self.log_text.configure(state="disabled")

    def set_busy(self, busy):
        self.busy = busy
        for button in (self.upload_btn, self.check_btn, self.choose_btn):
            button.configure(state="disabled" if busy else "normal")
        self.cancel_btn.configure(state="normal" if busy else "disabled")

    def refresh_ports(self):
        ports = nu.list_ports()
        self.port_box.configure(values=ports)
        if self.port.get() not in ports:
            modems = [p for p in ports if "usbmodem" in p]
            self.port.set(modems[0] if modems else (ports[0] if ports else ""))

    def choose_file(self):
        start = os.path.dirname(self.file.get()) if self.file.get() else os.path.expanduser("~/Documents")
        path = filedialog.askopenfilename(title="Nextion TFT file", initialdir=start,
                                          filetypes=[("Nextion TFT", "*.tft"), ("All files", "*")])
        if path:
            self.file.set(path)

    def remember(self):
        save_prefs({"file": self.file.get(), "port": self.port.get(),
                    "baud": self.baud.get(), "partial": self.partial.get()})

    def quit(self):
        if self.busy and not messagebox.askyesno(
                "Nextion Uploader", "An upload is running. Stop it and quit?\n\n"
                "The display stays on its update screen until a complete upload."):
            return
        self.cancel.set()
        self.remember()
        self.root.destroy()

    # ------------------------------------------------------------ actions ----
    def check_display(self):
        self.run(self.job_check)

    def start_upload(self):
        if self.busy:
            return
        path = self.file.get()
        try:
            with open(path, "rb") as f:
                tft = f.read()
        except OSError as err:
            messagebox.showerror("Nextion Uploader", f"Can't read the TFT file:\n{err}")
            return
        if not tft:
            messagebox.showerror("Nextion Uploader", f"{path} is empty.")
            return
        try:
            baud = int(self.baud.get())
        except ValueError:
            messagebox.showerror("Nextion Uploader", f"Invalid baud rate: {self.baud.get()}")
            return
        self.bar.configure(value=0)
        self.run(lambda: self.job_upload(path, tft, baud, self.partial.get()))

    def run(self, job):
        if self.busy:
            return
        self.remember()
        self.cancel.clear()
        self.set_busy(True)
        threading.Thread(target=self.guard, args=(job,), daemon=True).start()

    # ---------------------------------------------- worker thread (no Tk!) ----
    def emit(self, kind, *args):
        self.events.put((kind, args))

    def guard(self, job):
        try:
            job()
        except nu.UploadError as err:
            self.emit("error", str(err))
        except Exception as err:  # keep the window alive, show what happened
            self.emit("error", f"{type(err).__name__}: {err}")
        finally:
            self.emit("idle")

    def open_port(self):
        path = self.port.get() or nu.default_port()
        self.emit("log", f"Connecting on {path}…")
        return nu.Port(path)

    def show_display(self, baud, info):
        self.emit("display", "Display: " + nu.describe(info))
        self.emit("log", f"Display found: {nu.describe(info)} (handshake at {baud} baud; "
                         "the upload uses the baud chosen above)")

    def selected_baud(self):
        try:
            return int(self.baud.get())
        except ValueError:
            return None

    def ask(self, question):
        answer = queue.Queue()
        self.emit("ask", question, answer)
        return answer.get()

    def job_check(self):
        port = self.open_port()
        try:
            baud, info = nu.connect(port, self.selected_baud())
            self.show_display(baud, info)
            self.emit("status", "Display found. " + HINT)
        finally:
            port.close()

    def job_upload(self, path, tft, baud, partial):
        port = self.open_port()
        try:
            connect_baud, info = nu.connect(port, baud)
            self.show_display(connect_baud, info)
            status, message = nu.check_model(tft, info.get("model", ""))
            self.emit("log", "Model check: " + message)
            if status == "mismatch" and not self.ask(f"The {message}.\n\nUpload anyway?"):
                raise nu.UploadError("not uploaded: the file is for another display model")
            mode = "partial (v1.2)" if partial else "full (v1.1)"
            self.emit("log", f"Uploading {os.path.basename(path)} ({nu.fmt_size(len(tft))}) "
                             f"at {baud} baud, {mode}")
            skipped, seconds = nu.upload(
                port, tft, baud, partial,
                progress=lambda *p: self.emit("progress", *p),
                log=lambda text: self.emit("log", text),
                cancelled=self.cancel.is_set)
            note = f", {nu.fmt_size(skipped)} skipped" if skipped else ""
            self.emit("done", f"Done in {seconds:.0f} s{note}. The display reboots; "
                              "the controller takes it back about 15 s later.")
        finally:
            port.close()

    # ------------------------------------------- event pump (main thread) ----
    def poll(self):
        try:
            while True:
                kind, args = self.events.get_nowait()
                getattr(self, "on_" + kind)(*args)
        except queue.Empty:
            pass
        self.root.after(50, self.poll)

    def on_log(self, text):
        self.log(text)

    def on_status(self, text):
        self.status.set(text)

    def on_display(self, text):
        self.display.set(text)

    def on_progress(self, offset, size, skipped, speed, eta):
        self.bar.configure(value=1000 * offset / size)
        extra = f"   {nu.fmt_size(skipped)} skipped" if skipped else ""
        self.status.set(f"{100 * offset / size:5.1f}%   {nu.fmt_size(offset)} / {nu.fmt_size(size)}   "
                        f"{speed / 1024:.0f} KB/s   ETA {eta:.0f} s{extra}")

    def on_ask(self, question, answer):
        answer.put(messagebox.askyesno("Nextion Uploader", question, icon="warning"))

    def on_done(self, text):
        self.bar.configure(value=1000)
        self.status.set(text)
        self.log(text)
        self.root.bell()

    def on_error(self, text):
        self.status.set("Error: " + text)
        self.log("Error: " + text)

    def on_idle(self):
        self.set_busy(False)


def main():
    root = tk.Tk()
    App(root)
    root.mainloop()


if __name__ == "__main__":
    main()
