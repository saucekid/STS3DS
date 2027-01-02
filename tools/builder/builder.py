"""STS3DS Builder: makes sts3ds.cia and sts3ds.3dsx from your own copy of Slay the Spire. Double-click it, press Build.
   STS3DS-Builder.exe [--build <desktop-1.0.jar or the game's folder> <output folder>]   (the second form has no window)
It holds no game files: pictures, sounds, texts and tables are all read from the copy of the game on this PC, which is
only read, never changed. Packed into one exe by tools/builder/make_exe.py."""
import glob, os, re, shutil, subprocess, sys, tempfile, threading, time, traceback, zipfile

FROZEN = getattr(sys, "frozen", False)
HERE = os.path.dirname(os.path.abspath(__file__))
RES = sys._MEIPASS if FROZEN else os.environ.get("STS3DS_KIT", os.path.join(HERE, "..", "..", "build", "kit"))
JAR, NEED = "desktop-1.0.jar", 1500 << 20            # the work folder's most, with room to spare
FILES = 2215                                         # what the packer leaves in romfs, for the progress bar

WORK = [""]

class Problem(Exception): """something the player can put right: shown as it is"""

def find_game():
    """the installed game's folder: Steam's libraries, then GOG and the usual places"""
    tries = []
    try:
        import winreg
        for root, key, val in ((winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam", "SteamPath"), (winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\WOW6432Node\Valve\Steam", "InstallPath")):
            try:
                with winreg.OpenKey(root, key) as k: steam = winreg.QueryValueEx(k, val)[0]
            except OSError: continue
            libs = [steam]
            try: libs += [p.replace("\\\\", "\\") for p in re.findall(r'"path"\s*"([^"]+)"', open(os.path.join(steam, "steamapps", "libraryfolders.vdf"), encoding="utf8").read())]
            except OSError: pass
            tries += [os.path.join(l, "steamapps", "common", "SlayTheSpire") for l in libs]
    except ImportError: pass
    for d in "CDEFG": tries += [d + r":\GOG Games\Slay the Spire", d + r":\Program Files (x86)\GOG Galaxy\Games\Slay the Spire"]
    return next((os.path.normpath(t) for t in tries if os.path.isfile(os.path.join(t, JAR))), "")

def build(game, out, say):
    """say(share done 0-1, what is happening)"""
    jar = game if os.path.isfile(game) else os.path.join(game, JAR)
    if not os.path.isfile(jar): raise Problem("There is no %s in that folder. Pick the folder Slay the Spire is installed in." % JAR)
    try: z = zipfile.ZipFile(jar); names = z.namelist()
    except (zipfile.BadZipFile, OSError): raise Problem("%s can't be read. Try Steam's \"Verify integrity of game files\"." % JAR)
    if "com/megacrit/cardcrawl/helpers/CardLibrary.class" not in names: raise Problem("That isn't Slay the Spire's %s." % JAR)
    os.makedirs(out, exist_ok=True)
    for d in (tempfile.gettempdir(), out):
        if shutil.disk_usage(d).free < NEED: raise Problem("Not enough free space on %s: about 1.5 GB is needed while it builds." % os.path.splitdrive(os.path.abspath(d))[0])
    for d in glob.glob(os.path.join(tempfile.gettempdir(), "sts3ds-work-*")):     # one left by a build that was cut short
        if time.time() - os.path.getmtime(d) > 3600: shutil.rmtree(d, ignore_errors=True)
    work = WORK[0] = tempfile.mkdtemp(prefix="sts3ds-work-")
    was = os.getcwd()
    try: return steps(z, jar, out, work, say)
    finally:
        os.chdir(was); shutil.rmtree(work, ignore_errors=True)

def steps(z, jar, out, work, say):
    tools, bin_ = os.path.join(RES, "tools"), os.path.join(RES, "bin")
    os.environ["PATH"] = bin_ + os.pathsep + os.environ["PATH"]
    os.environ["TEX3DS"], os.environ["FFMPEG"] = os.path.join(bin_, "tex3ds.exe"), os.path.join(bin_, "ffmpeg.exe")
    sys.path[:0] = [tools, os.path.join(tools, "builder")]
    exe = lambda name, *a: subprocess.check_call([os.path.join(bin_, name + ".exe"), *a])
    os.chdir(work)
    for d in ("src/content", "src/ui", "build/gen", "build/meta"): os.makedirs(d)
    say(0, "Reading your game")
    want = [i for i in z.infolist() if not i.is_dir() and not i.filename.startswith(("com/", "org/", "net/", "de/", "javazoom/", "META-INF/")) and "/" in i.filename]
    for k, i in enumerate(want):
        z.extract(i, "sts-assets")
        if k % 100 == 0: say(.05 * k / len(want), "Reading your game")
    import jar_tables, template
    jar_tables.main(jar, "build/gen", template.GEN[0], template.GEN[1])

    say(.05, "Converting art and text")
    import pack_proto
    err = []
    def pack():
        try: pack_proto.main("sts-assets", "romfs", "build/proto", template.GEN[2]); pack_proto.tex3ds_wait()
        except BaseException as e: err.append(e); traceback.print_exc()
    t = threading.Thread(target=pack, daemon=True); t.start()
    while t.is_alive():
        t.join(1); n = sum(len(f) for _, _, f in os.walk("romfs"))
        say(.05 + .85 * min(1, n / FILES), "Converting art, text and sound")
    if err: raise err[0]
    import words, frames                             # for code-only updates, and for mods from the workshop
    words.write("sts-assets", "romfs"); frames.write("sts-assets", "romfs")

    say(.90, "Putting the game together")
    try: template.fill(os.path.join(RES, "sts3ds.template"), ".", "sts3ds.elf")
    except template.WrongVersion as e: raise Problem("This copy of Slay the Spire isn't the version the builder was made for (2.3.4). Update the game, or turn off any beta branch, and try again.\n\n(%s)" % e)
    script("make_icon.py", os.path.join(os.path.dirname(jar), "SlayTheSpire.exe"), "build/meta/icon.png", "sts-assets/images/ui/icon.png")
    script("make_banner.py", "sts-assets", "build/meta")
    say(.93, "Making the HOME Menu banner")
    meta = os.path.abspath("build/meta")
    os.chdir(os.path.join(RES, "pycgfx")); sys.path.insert(0, os.getcwd())
    try: script("banner_cgfx.py", os.path.join(meta, "banner.gltf"), os.path.join(meta, "banner.cgfx"))
    finally: os.chdir(work)
    exe("bannertool", "makebanner", "-ci", "build/meta/banner.cgfx", "-a", "build/meta/banner.wav", "-o", "build/meta/banner.bnr")
    exe("smdhtool", "--create", "Slay the Spire", "Slay the Spire", "sts3ds", "build/meta/icon.png", "sts3ds.smdh")
    say(.95, "Writing sts3ds.3dsx"); exe("3dsxtool", "sts3ds.elf", "sts3ds.3dsx", "--smdh=sts3ds.smdh", "--romfs=romfs")
    say(.97, "Writing sts3ds.cia")
    exe("makerom", "-f", "cia", "-o", "sts3ds.cia", "-elf", "sts3ds.elf", "-rsf", os.path.join(RES, "sts3ds.rsf"), "-icon", "sts3ds.smdh", "-banner", "build/meta/banner.bnr",
        "-exefslogo", "-target", "t", "-DAPP_TITLE=STS3DS", "-DAPP_PRODUCT_CODE=CTR-H-STSD", "-DAPP_UNIQUE_ID=0xB7E10")
    for f in ("sts3ds.cia", "sts3ds.3dsx"): shutil.copyfile(f, os.path.join(out, f))
    say(1, "Done")

def script(name, *args):
    """runs one of the repo's own tools as `python tools/<name> <args>` would"""
    import runpy
    argv = sys.argv; sys.argv = [name, *args]
    try: runpy.run_path(os.path.join(RES, "tools", name), run_name="__main__")
    finally: sys.argv = argv

def quiet():
    """the tools' chatter goes to a log beside the temp files, and no console windows flash up"""
    log = open(os.path.join(tempfile.gettempdir(), "sts3ds-builder.log"), "w", encoding="utf8", errors="replace", buffering=1)
    sys.stdout = sys.stderr = log
    start = subprocess.Popen.__init__
    def init(self, *a, **k):
        k.setdefault("creationflags", 0x08000000); k.setdefault("stdin", subprocess.DEVNULL); k.setdefault("stdout", log); k.setdefault("stderr", log)
        start(self, *a, **k)
    subprocess.Popen.__init__ = init
    return log.name

def window():
    import queue, tkinter as tk
    from tkinter import filedialog, ttk
    try: import ctypes; ctypes.windll.shcore.SetProcessDpiAwareness(1)
    except Exception: pass
    log, q = quiet(), queue.Queue()
    w = tk.Tk(); w.title("STS3DS Builder"); w.resizable(False, False)
    try: w.iconbitmap(os.path.join(RES, "builder.ico"))
    except tk.TclError: pass
    s = w.winfo_fpixels("1i") / 96; px = lambda v: int(v * s)
    BG, INK, DIM, GOLD, FIELD = "#1d1a22", "#fff6e2", "#a79f94", "#efc851", "#2c2833"
    w.configure(bg=BG, padx=px(24), pady=px(20))
    st = ttk.Style(w); st.theme_use("clam")
    st.configure("TProgressbar", troughcolor=FIELD, background=GOLD, bordercolor=FIELD, lightcolor=GOLD, darkcolor=GOLD)
    label = lambda t, size=10, c=INK, **k: tk.Label(w, text=t, bg=BG, fg=c, font=("Segoe UI", size, k.pop("weight", "normal")), justify="left", anchor="w", wraplength=px(500), **k)
    btn = lambda t, cmd, main=False: tk.Button(w, text=t, command=cmd, relief="flat", bd=0, padx=px(14), pady=px(6), cursor="hand2", font=("Segoe UI", 10, "bold" if main else "normal"),
        bg=GOLD if main else FIELD, fg=BG if main else INK, activebackground=INK if main else "#3b3644", activeforeground=BG if main else INK, disabledforeground="#6d675f")
    label("STS3DS Builder", 18, GOLD, weight="bold").grid(row=0, column=0, columnspan=2, sticky="w")
    label("Makes the 3DS version from your own copy of Slay the Spire. Your game is only read, never changed.", 10, DIM).grid(row=1, column=0, columnspan=2, sticky="w", pady=(px(2), px(16)))
    game, out = tk.StringVar(value=find_game()), tk.StringVar(value=os.path.dirname(sys.executable) if FROZEN else os.getcwd())
    fields = []
    for r, (t, var, ask) in enumerate((("Slay the Spire folder", game, "Where is Slay the Spire installed?"), ("Save the files in", out, "Where should the files go?"))):
        label(t, 9, DIM).grid(row=2 + 2 * r, column=0, sticky="w")
        e = tk.Entry(w, textvariable=var, width=56, relief="flat", bg=FIELD, fg=INK, insertbackground=INK, disabledbackground=FIELD, disabledforeground=DIM, font=("Segoe UI", 10)); e.grid(row=3 + 2 * r, column=0, sticky="we", ipady=px(6), pady=(px(2), px(10)))
        def pick(var=var, ask=ask):
            d = filedialog.askdirectory(title=ask, initialdir=var.get() or None)
            if d: var.set(os.path.normpath(d))
        b = btn("Browse", pick); b.grid(row=3 + 2 * r, column=1, padx=(px(8), 0), pady=(px(2), px(10)), sticky="ns"); fields += [e, b]
    bar = ttk.Progressbar(w, maximum=1000); bar.grid(row=6, column=0, columnspan=2, sticky="we", pady=(px(8), px(6)))
    note = label("Ready. This takes about ten minutes." if game.get() else "Slay the Spire wasn't found. Press Browse and pick the folder it is installed in.", 10); note.grid(row=7, column=0, columnspan=2, sticky="w")
    began = [0]
    def go():
        if began[0]: return
        for f in fields + [run]: f.configure(state="disabled")
        opn.grid_remove(); began[0] = time.time(); g, o = game.get().strip('" '), out.get().strip('" ')
        def work():
            try: build(g, o, lambda p, t: q.put((p, t))); q.put(("done", o))
            except Problem as e: q.put(("fail", str(e)))
            except BaseException as e: traceback.print_exc(); q.put(("fail", "Something went wrong: %s\n\nThe details are in %s" % (e, log)))
        threading.Thread(target=work, daemon=True).start()
    def poll():
        while not q.empty():
            p, t = q.get()
            if p in ("done", "fail"):
                began[0] = 0; bar["value"] = 1000 if p == "done" else 0
                note.configure(text="Done! Copy sts3ds.cia to your SD card and install it with FBI. For the Homebrew Launcher, copy sts3ds.3dsx to /3ds/sts3ds/ instead.\n\nBoth hold files from your copy of the game, so keep them to yourself." if p == "done" else t, fg=GOLD if p == "done" else "#ff8a80")
                for f in fields + [run]: f.configure(state="normal")
                if p == "done": opn.grid()
            else: bar["value"] = 1000 * p; m = int(time.time() - began[0]); note.configure(text="%s ... %d%%   (%d:%02d)" % (t, 100 * p, m // 60, m % 60), fg=INK)
        w.after(200, poll)
    opn = btn("Open the folder", lambda: os.startfile(out.get())); opn.grid(row=8, column=0, sticky="w", pady=(px(14), 0)); opn.grid_remove()
    run = btn("Build", go, True); run.grid(row=8, column=1, sticky="e", pady=(px(14), 0))
    w.bind("<Return>", lambda e: run.invoke())
    if os.environ.get("STS3DS_PRESS"): w.after(1000, run.invoke)         # tests: the button pressed on its own
    def close():
        if began[0]:
            from tkinter import messagebox
            if not messagebox.askyesno("STS3DS Builder", "It is still building. Stop and close?"): return
            w.withdraw(); w.update()
            for _ in range(20):                                          # the converters let go of their files as they end
                shutil.rmtree(WORK[0], ignore_errors=True)
                if not os.path.isdir(WORK[0]): break
                time.sleep(.1)
            os._exit(0)
        w.destroy()
    w.protocol("WM_DELETE_WINDOW", close); poll()
    w.mainloop()

def from_source():
    """what to tell someone who opened this script instead of the exe (None: the kit and the modules are here)"""
    missing = []
    for m in ("numpy", "PIL", "gltflib"):
        try: __import__(m)
        except ImportError: missing.append(m)
    if os.path.isdir(os.path.join(RES, "tools")) and not missing: return None
    return ("This is the builder's source code, which can't build the game by itself.\n\nDownload STS3DS-Builder.exe instead and open that: nothing else to install.\n"
            "https://github.com/saucekid/STS3DS/releases")

if __name__ == "__main__":
    if not FROZEN and (why := from_source()):
        print(why)
        if len(sys.argv) == 1:
            try:
                import tkinter as tk; from tkinter import messagebox
                r = tk.Tk(); r.withdraw(); messagebox.showinfo("STS3DS Builder", why)
            except Exception: pass
        sys.exit(1)
    if len(sys.argv) == 4 and sys.argv[1] == "--build":
        quiet(); prog = open(os.path.join(tempfile.gettempdir(), "sts3ds-builder.progress"), "w", buffering=1)
        try: build(sys.argv[2], sys.argv[3], lambda p, t: prog.write("%.3f %s\n" % (p, t)))
        except BaseException as e: traceback.print_exc(); prog.write("FAILED %s\n" % e); sys.exit(1)
    else: window()
