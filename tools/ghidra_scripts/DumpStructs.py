# Ghidra headless script: verilen struct isimlerinin uye offsetlerini basar.
# usage: analyzeHeadless ... -postScript DumpStructs.py _KPCR _EPROCESS _KTHREAD
from ghidra.program.model.data import Composite, Struct, Union

args = getScriptArgs()
names = set(args) if args else {"_KPCR", "_EPROCESS", "_KTHREAD"}
dtm = currentProgram.getDataTypeManager()

def find_dt(name):
    d = dtm.getDataType("/" + name)
    if d is not None:
        return d
    it = dtm.getAllDataTypes(name)
    for x in it:
        return x
    return None

for name in names:
    dt = find_dt(name)
    if dt is None:
        print("BULUNAMADI: " + name)
        continue
    print("== %s (size 0x%x) ==" % (name, dt.getLength()))
    if isinstance(dt, Composite):
        for c in dt.getComponents():
            print("  0x%05x %s %s" % (c.getOffset(), c.getFieldName() if c.getFieldName() else "-", c.getDataType().getName()))
    else:
        print("  (composite degil: %s)" % type(dt))
