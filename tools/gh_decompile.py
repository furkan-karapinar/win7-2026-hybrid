"""Ghidra projesini bir kez olusturur/kaydeder, sonra fonksiyon dekompilasyonu yapar.

Kullanim: gh_decompile.py <exe> <pdb> <Func1> [Func2 ...]
Ortam: GHIDRA_INSTALL_DIR
"""
import os, sys, time

os.environ.setdefault("GHIDRA_INSTALL_DIR", r"C:\tools\ghidra_12.1.4_PUBLIC")
sys.path.insert(0, r"C:\Users\Furkan\.dsh\dsh-runtimes\dsh-primary-runtime\dependencies\python\Lib\site-packages")

import pyghidra
pyghidra.start()

from java.io import File
from ghidra.base.project import GhidraProject
from ghidra.app.decompiler import DecompInterface, DecompileOptions
from ghidra.app.plugin.core.analysis import PdbUniversalAnalyzer

exe, pdb = sys.argv[1], sys.argv[2]
funcs = sys.argv[3:]

proj_dir = os.path.abspath("ghidra_proj")
name = os.path.splitext(os.path.basename(exe))[0]

# mevcut proje var mi?
import ghidra.base.project.GhidraProject as _GP
already = os.path.isdir(os.path.join(proj_dir, "winproj.rep"))

proj = GhidraProject.openProject(proj_dir, "winproj", True) if already else GhidraProject.createProject(proj_dir, "winproj", False)

if not already:
    program = proj.importProgram(File(os.path.abspath(exe)))
    PdbUniversalAnalyzer.setPdbFileOption(program, File(os.path.abspath(pdb)))
    # headless'ta script bundle isteyen analizer patlıyor → kapat
    program.getOptions("Analyzers").setBoolean("Windows Resource Reference", False)
    t0 = time.time()
    proj.analyze(program)
    print(f"analiz bitti {time.time()-t0:.1f}s")
    proj.save(program)
    proj.close()
    proj = GhidraProject.openProject(proj_dir, "winproj", True)

program = None
stem = os.path.splitext(os.path.basename(exe))[0]
for f in proj.getRootFolder().getFiles():
    fn = f.getName()
    if fn == stem + ".exe" or fn == stem + ".efi" or (stem == "ntoskrnl" and "ntoskrnl" in fn):
        program = proj.openProgram("/", fn, False)
        break
if program is None:
    print("yeni import basliyor")
    program = proj.importProgram(File(os.path.abspath(exe)))
    PdbUniversalAnalyzer.setPdbFileOption(program, File(os.path.abspath(pdb)))
    # headless'ta script bundle isteyen analizer patlıyor → tam adını bulup kapat
    for _n in program.getOptions("Analyzers").getOptionNames():
        if "esource" in str(_n):
            program.getOptions("Analyzers").setBoolean(_n, False)
            print("kapatilan analizer:", _n)
    t0 = time.time()
    proj.analyze(program)
    print(f"analiz bitti {time.time()-t0:.1f}s")
    try:
        proj.save(program)
    except Exception as e:
        print("kaydetme atlandi:", type(e).__name__)
print("program acildi:", program.getName())

st = program.getSymbolTable()
di = DecompInterface()
di.setOptions(DecompileOptions())
di.openProgram(program)

outdir = os.path.abspath("reports\decomp")
os.makedirs(outdir, exist_ok=True)
for f in funcs:
    syms = list(st.getSymbols(f))
    if not syms:
        print(f"FUNC YOK {f}")
        continue
    addr = syms[0].getAddress()
    fn = program.getFunctionManager().getFunctionAt(addr)
    if fn is None:
        print(f"FUNC ADRES {f} {addr} ama fonksiyon yok")
        continue
    res = di.decompileFunction(fn, 120, pyghidra.core.pyghidra_launcher.Monitor() if False else None)
    if res.decompileCompleted():
        import re as _re
        m = _re.search(r"(\d+\.\d+\.\d+\.\d+)", os.path.basename(exe))
        tag = m.group(1) if m else os.path.splitext(os.path.basename(exe))[0][:16]
        out = os.path.join(outdir, f + "-" + tag + ".c")
        open(out, "w", encoding="utf-8").write(res.getDecompiledFunction().getC())
        print(f"DECOMP {f} -> {out} ({os.path.getsize(out)} bayt)")
    else:
        print(f"DECOMP HATA {f}: {res.getErrorMessage()}")
proj.close()
