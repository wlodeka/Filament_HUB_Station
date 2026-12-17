"""FHS Easy Install for Windows."""
import ctypes
from pathlib import Path
import threading
import tkinter as tk
from tkinter import filedialog, ttk

import planner
from ssh_backend import execute, Stop, paramiko

NAVY, TEXT, MUTED = "#12273c", "#162d43", "#52697d"
TEAL, MINT, BG, WHITE, EDGE = "#00796d", "#68e6c6", "#f3f6f9", "#ffffff", "#c5d2dd"
FONT = "Segoe UI"


def label(parent, text, size=10, color=TEXT, bold=False, **kw):
    return tk.Label(parent, text=text, fg=color, bg=parent["bg"], anchor="w",
                    font=(FONT, size, "bold" if bold else "normal"), **kw)


def button(parent, text, action, primary=False):
    return tk.Button(parent, text=text, command=action, relief="flat", bd=0, cursor="hand2",
                     bg=TEAL if primary else "#e2ebf1", fg=WHITE if primary else TEXT,
                     activebackground="#075d57", activeforeground=WHITE, padx=14, pady=6,
                     font=(FONT, 10, "bold"))


def entry(parent, secret=False):
    edge = tk.Frame(parent, bg=WHITE, highlightbackground=EDGE, highlightcolor=TEAL, highlightthickness=1)
    box = tk.Entry(edge, font=(FONT, 11), width=12, bg=WHITE, fg=TEXT, bd=0, relief="flat",
                   insertbackground=TEAL, show="\u2022" if secret else "", exportselection=False)
    box.pack(fill="x", padx=9, pady=6)
    return edge, box


class App:
    def __init__(self, root):
        self.root, self.busy, self.fields = root, False, {}
        root.title("FHS Easy Install")
        root.configure(bg=BG)
        root.resizable(False, False)
        root.iconbitmap(str(Path(__file__).with_name("fhs.ico")))
        root.protocol("WM_DELETE_WINDOW", self.close)
        self.scale = root.winfo_fpixels("1i") / 96
        width = int(600 * self.scale)
        head = tk.Frame(root, bg=NAVY, width=width, height=int(97*self.scale))
        head.pack(fill="x")
        head.pack_propagate(False)
        icon = tk.Canvas(head, width=56, height=56, bg=NAVY, highlightthickness=0)
        icon.pack(side="left", padx=(24, 12))
        for r in (23, 16, 8):
            icon.create_oval(27-r, 27-r, 27+r, 27+r, outline=MINT, width=3)
        icon.create_line(27, 50, 54, 50, fill=MINT, width=3)
        title = tk.Frame(head, bg=NAVY)
        title.pack(side="left")
        label(title, "FHS Easy Install", 18, WHITE, True).pack(anchor="w")
        label(title, "FHS PRO   /   No Coding. No Hassle. Just Print.", 10, MINT).pack(anchor="w")
        body = tk.Frame(root, bg=BG)
        body.pack(fill="x", padx=25, pady=(13, 0))

        def section(number, text):
            line = tk.Frame(body, bg=BG)
            line.pack(fill="x", pady=(5, 6))
            label(line, number, 10, TEAL, True).pack(side="left")
            label(line, text, 11, TEXT, True).pack(side="left", padx=7)
            tk.Frame(line, height=1, bg=EDGE).pack(side="left", fill="x", expand=True, padx=(4, 0))

        def pair(a, b):
            row = tk.Frame(body, bg=BG)
            row.pack(fill="x", pady=(0, 9))
            for n, (key, caption) in enumerate((a, b)):
                cell = tk.Frame(row, bg=BG)
                cell.pack(side="left", fill="x", expand=True, padx=(0, 7) if not n else (7, 0))
                label(cell, caption, 10, MUTED).pack(fill="x", pady=(0, 3))
                frame, self.fields[key] = entry(cell)
                frame.pack(fill="x")
            return row

        section("01", "Server access")
        pair(("host", "Server IP"), ("user", "SSH Username"))
        self.auth = tk.StringVar(value="Password")
        self.mode = tk.StringVar(value="quick")
        self.key = ""
        row = tk.Frame(body, bg=BG)
        row.pack(fill="x", pady=(0, 5))
        self.credential = label(row, "SSH Password", 10, MUTED)
        self.credential.pack(side="left")
        self.options = []
        for name in ("Private key", "Password"):
            opt = tk.Radiobutton(row, text=name, variable=self.auth, value=name, bg=BG, fg=TEXT,
                                 font=(FONT, 10), activebackground=BG, command=self.switch)
            opt.pack(side="right")
            self.options.append(opt)
        line = tk.Frame(body, bg=BG)
        line.pack(fill="x", pady=(0, 9))
        box, self.fields["password"] = entry(line, True)
        self.browse = button(line, "Choose key...", self.choose)
        box.pack(side="left", fill="x", expand=True)
        section("02", "Installation mode")
        modes = tk.Frame(body, bg=BG)
        modes.pack(fill="x", pady=(0, 4))
        for i, (name, value) in enumerate((("QUICK INSTALL", "quick"), ("BRIDGE ONLY", "bridge-only"))):
            opt = tk.Radiobutton(modes, text=name, value=value, variable=self.mode, indicatoron=False,
                                 font=(FONT, 10, "bold"), cursor="hand2", relief="flat", bd=0,
                                 offrelief="flat", bg="#e1e9ef", fg=NAVY, selectcolor=MINT,
                                 activebackground="#b9f4e3", activeforeground=NAVY, width=16,
                                 pady=8, command=self.switch)
            opt.pack(side="left", expand=True, fill="x", padx=(0, 3) if not i else (3, 0))
            self.options.append(opt)
        self.hint = label(body, "", 9, MUTED)
        self.hint.pack(fill="x", pady=(0, 6))
        section("03", "Devices")
        pair(("u1", "Snapmaker U1 IP"), ("fhs", "FHS PRO IP"))
        self.extra = pair(("spoolman", "Spoolman IP"), ("port", "Spoolman Port"))
        self.fields["port"].insert(0, "7912")
        foot = tk.Frame(root, bg=WHITE)
        foot.pack(fill="x", pady=(7, 0))
        style = ttk.Style()
        style.theme_use("clam")
        style.configure("Horizontal.TProgressbar", background=TEAL, troughcolor="#dce6ee",
                        borderwidth=0, lightcolor=TEAL, darkcolor=TEAL)
        self.bar = ttk.Progressbar(foot, maximum=100, length=100)
        self.bar.pack(fill="x", padx=25, pady=(16, 9), ipady=0)
        self.go = button(foot, "INSTALL", self.start, True)
        self.go.configure(width=12, pady=10)
        self.go.pack(side="right", padx=(6, 25), pady=(0, 17))
        self.status = label(foot, "Review the plan before any changes.", 10, TEXT, True,
                            wraplength=int(363*self.scale), justify="left")
        self.status.pack(side="left", padx=(24, 0), pady=(0, 17))
        self.switch()
        self.fields["host"].focus_set()

    def close(self):
        if not self.busy:
            self.root.destroy()
        else:
            self.root.bell()

    def choose(self):
        path = filedialog.askopenfilename(title="Choose an SSH private key", filetypes=[("Private key", "*")])
        if path:
            self.key = path
            self.browse.configure(text=Path(path).name[:22])
            self.fields["password"].delete(0, "end")

    def switch(self):
        key = self.auth.get() == "Private key"
        if key != getattr(self, "using_key", False):
            self.fields["password"].delete(0, "end")
        self.using_key = key
        self.credential.configure(text="Key passphrase (if encrypted)" if key else "SSH Password")
        if key:
            self.browse.pack(side="right", padx=(10, 0))
        else:
            self.browse.pack_forget()
        if self.mode.get() == "quick":
            self.extra.pack_forget()
            self.hint.configure(text="New Spoolman and, for STOCK only, Stock Bridge.")
        else:
            self.extra.pack(fill="x", pady=(0, 9))
            self.hint.configure(text="Use an existing Spoolman. Native integration needs no Bridge.")
        self.root.update_idletasks()
        h = self.root.winfo_reqheight()
        w = self.root.winfo_reqwidth()
        self.root.geometry(f"+{max(0,(self.root.winfo_screenwidth()-w)//2)}+{max(0,(self.root.winfo_screenheight()-h-65)//2)}")

    def dialog(self, title, text, action, secret=False, info=False):
        win = tk.Toplevel(self.root)
        win.withdraw()
        win.title("FHS Easy Install")
        win.configure(bg=WHITE)
        win.resizable(False, False)
        win.transient(self.root)
        label(win, title, 15, TEAL, True).pack(anchor="w", padx=22, pady=(20, 10))
        message = label(win, text, 11, TEXT, wraplength=int(492*self.scale), justify="left")
        message.pack(fill="x", padx=22, pady=(0, 18))
        result = []
        if secret:
            frame, box = entry(win, True)
            frame.pack(fill="x", padx=22, pady=(0, 14))
            box.focus_set()
        def accept():
            result.append(box.get() if secret else True)
            win.destroy()
        buttons = tk.Frame(win, bg=BG)
        buttons.pack(fill="x")
        button(buttons, action, accept, True).pack(side="right", padx=18, pady=14)
        if not info:
            button(buttons, "Cancel", win.destroy).pack(side="right")
        win.bind("<Escape>", lambda _: win.destroy())
        win.update_idletasks()
        win.geometry(f"+{self.root.winfo_x()+(self.root.winfo_width()-win.winfo_reqwidth())//2}"
                     f"+{max(0,self.root.winfo_y()+(self.root.winfo_height()-win.winfo_reqheight())//2)}")
        win.deiconify()
        win.grab_set()
        self.root.wait_window(win)
        return result[0] if result else None

    def ask(self, *args):
        done = threading.Event()
        result = []
        def show():
            try:
                result.append(self.dialog(*args))
            finally:
                done.set()
        self.root.after(0, show)
        done.wait()
        return result[0] if result else None

    def progress(self, n, text):
        self.bar["value"] = n
        self.status.configure(text=text)

    def toggle(self, busy):
        self.busy = busy
        for widget in [self.go, self.browse, *self.fields.values(), *self.options]:
            widget.configure(state="disabled" if busy else "normal")

    def start(self):
        data = {k: v.get() if k == "password" else v.get().strip() for k, v in self.fields.items()}
        data.update(key=self.key if self.using_key else "", mode=self.mode.get())
        try:
            for field in ("host", "u1", "fhs"):
                planner.address(data[field])
            if data["mode"] == "bridge-only":
                planner.address(data["spoolman"])
                data["port"] = str(planner.port(data["port"]))
        except (ValueError, planner.argparse.ArgumentTypeError):
            return self.progress(0, "Check the IPv4 addresses and port.")
        if not data["user"] or not (self.key if self.using_key else data["password"]):
            return self.progress(0, "Enter a username and select a key or enter a password.")
        self.fields["password"].delete(0, "end")
        self.toggle(True)
        threading.Thread(target=self.worker, args=(data,), daemon=True).start()

    def worker(self, data):
        result, error = None, None
        try:
            result = execute(data, self.ask, lambda n, t: self.root.after(0, self.progress, n, t))
        except Stop as exc:
            error = str(exc)
        except paramiko.AuthenticationException:
            error = "SSH authentication failed. Check the username, password or key."
        except (OSError, paramiko.SSHException):
            error = "SSH connection or host verification failed. Check the server and its saved host key."
        except Exception:
            error = "The server response could not be verified. Check the server before retrying."
        finally:
            data.pop("password", None)
            self.root.after(0, self.finish, data, result, error)

    def finish(self, data, result, error):
        self.toggle(False)
        if error or result.get("status") not in ("Installed", "Not required"):
            self.progress(0, "Stopped. Review the details before retrying.")
            self.dialog("Installation stopped", error or result.get("reason", "Check the server."),
                        "Close", info=True)
            return
        native = result["environment"] == "native"
        ip = data["host"] if data["mode"] == "quick" else data["spoolman"]
        port = "7912" if data["mode"] == "quick" else data["port"]
        title = "No Bridge required" if result["status"] == "Not required" else "Installation complete"
        self.progress(100, title)
        details = f"FHS PRO settings\n\nSpoolman    http://{ip}:{port}\n"
        if native:
            details += f"PAXX12    http://{data['u1']}:7125\nUse the same Spoolman in SpoolLink. No Stock Bridge needed."
        else:
            details += (f"STOCK Bridge    http://{data['host']}:8095\n\nInternal services: {result['bridge_internal']}"
                        f"\nSTOCK telemetry: {result['stock_telemetry']}\nBridge accounting: active at verification")
        details += "\n\nFHS client connectivity: unverified. Check on the device."
        self.dialog(title, details, "Done", info=True)


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDPIAware()
    root = tk.Tk()
    App(root)
    root.mainloop()
