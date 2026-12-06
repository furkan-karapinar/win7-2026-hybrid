"""pyghidra ile ntoskrnl acar, PDB'yi atar, istenen structlarin offsetlerini basar.

Kullanim: gh_structs.py <exe> <pdb> <Struct...>
"""
import os, sys, time

os.environ.setdefault("GHIDRA_INSTALL_DIR", r"C:\tools\ghidra_12.1.4_PUBLIC")
sys.path.insert(0, r"C:\Users\Furkan\.dsh\dsh-runtimes\dsh-primary-runtime\dependencies\python\Lib\site-packages")

import pyghidra
pyghidra.start()

from java.io import File
from ghidra.app.plugin.core.analysis import PdbUniversalAnalyzer
from ghidra.program.model.data import Composite

exe, pdb = sys.argv[1], sys.argv[2]
want = sys.argv[3:]

with pyghidra.open_program(
    os.path.abspath(exe),
    project_location=os.path.abspath("ghidra_proj"),
    project_name="winproj",
    analyze=False,
) as flat:
    program = flat.getCurrentProgram()
    print("import tamam:", program.getName())
    PdbUniversalAnalyzer.setPdbFileOption(program, File(os.path.abspath(pdb)))
    if not program.getSymbolTable().getNumSymbols() or True:
        pass
    with pyghidra.transaction(program, "pdb-analysis"):
        t0 = time.time()
        pyghidra.analyze(program)
        print(f"analiz bitti {time.time()-t0:.1f}s")

    funcs = os.environ.get("FUNCS", "").split(",")
    if funcs and funcs != [""]:
        st0 = program.getSymbolTable()
        for f in funcs:
            try:
                syms = list(st0.getSymbols(f.strip()))
                if syms:
                    print(f"FUNC {f} = {syms[0].getAddress()}")
                else:
                    print(f"FUNC {f} YOK")
            except Exception as e:
                print(f"FUNC {f} hata {e}")

    dtm = program.getDataTypeManager()
    st = program.getSymbolTable()
    by_name = {}
    it = dtm.getAllDataTypes()
    while it.hasNext():
        d = it.next()
        nm = d.getName()
        for w in want:
            if nm == w or nm == w.lstrip("_") or nm.endswith(w):
                by_name.setdefault(w, d)
    for w in want:
        dt = by_name.get(w)
        if dt is None:
            print(f"BULUNAMADI {w}")
            continue
        print(f"== {w} size {dt.getLength():#x} ==")
        if isinstance(dt, Composite):
            for c in dt.getComponents():
                print(f"  {c.getOffset():#06x} {c.getFieldName()} {c.getDataType().getName()}")
