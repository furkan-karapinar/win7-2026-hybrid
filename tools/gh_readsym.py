"""Ghidra: sembolun bellek degerini yazar. Kullanim: gh_readsym.py <exe> <pdb> <Symbol>"""
import os, sys

os.environ.setdefault("GHIDRA_INSTALL_DIR", r"C:\tools\ghidra_12.1.4_PUBLIC")
sys.path.insert(0, r"C:\Users\Furkan\.dsh\dsh-runtimes\dsh-primary-runtime\dependencies\python\Lib\site-packages")
import pyghidra
pyghidra.start()
from java.io import File
from ghidra.base.project import GhidraProject
from ghidra.app.plugin.core.analysis import PdbUniversalAnalyzer

exe, pdb, sym = sys.argv[1], sys.argv[2], sys.argv[3]
proj = GhidraProject.createProject(os.path.abspath("ghidra_proj"), "winproj2", False)
program = proj.importProgram(File(os.path.abspath(exe)))
PdbUniversalAnalyzer.setPdbFileOption(program, File(os.path.abspath(pdb)))
for n in program.getOptions("Analyzers").getOptionNames():
    if "esource" in str(n):
        program.getOptions("Analyzers").setBoolean(n, False)
proj.analyze(program)
st = program.getSymbolTable()
for sym in [sys.argv[3], sys.argv[3].lstrip("_"), "_" + sys.argv[3].lstrip("_")]:
    syms = list(st.getSymbols(sym))
    if not syms:
        continue
    mem = program.getMemory()
    addr = syms[0].getAddress()
    try:
        print(f"{sym} @ {addr} = {int.from_bytes(bytes(mem.getInt(addr)), 'little'):#x}")
    except Exception as e:
        print("okuma hata", e)
    break
else:
    print("YOK", sys.argv[3])
proj.close()
