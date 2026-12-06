"""dbghelp SymEnumTypes ile PDB structlarini listeler, eslesen uye offsetlerini basar."""
import ctypes, ctypes.wintypes as wt, sys, os

SYMOPT_UNDNAME = 0x2
SYMOPT_LOAD_ANYTHING = 0x40
SYMOPT_NO_PROMPTS = 0x800
TI_GET_SYMNAME = 1
TI_GET_LENGTH = 2
TI_FINDCHILDREN = 7
TI_GET_OFFSET = 10
TI_GET_CHILDRENCOUNT = 13

dbghelp = ctypes.WinDLL("dbghelp.dll")
kernel32 = ctypes.WinDLL("kernel32.dll")
hproc = ctypes.c_void_p(kernel32.GetCurrentProcess())
BASE = 0x10000000

dbghelp.SymSetOptions(SYMOPT_UNDNAME | SYMOPT_NO_PROMPTS | SYMOPT_LOAD_ANYTHING)
assert dbghelp.SymInitializeW(hproc, None, False)
dbghelp.SymSetSearchPathW(hproc, os.path.abspath(sys.argv[2]))

WANT = set(sys.argv[3:])
found = {}

SYMBOL_INFO = ctypes.Structure
class SI(ctypes.Structure):
    _fields_ = [("SizeOfStruct", wt.ULONG), ("TypeIndex", wt.ULONG),
                ("Reserved", ctypes.c_ulonglong * 2), ("Index", wt.ULONG),
                ("Size", wt.ULONG), ("ModBase", ctypes.c_ulonglong),
                ("Flags", wt.ULONG), ("Value", ctypes.c_ulonglong),
                ("Address", ctypes.c_ulonglong), ("Register", wt.ULONG),
                ("Scope", wt.ULONG), ("Tag", wt.ULONG),
                ("NameLen", wt.ULONG), ("MaxNameLen", wt.ULONG),
                ("Name", ctypes.c_char * 2000)]

PSYM_ENUMERATESYMBOLS = ctypes.WINFUNCTYPE(wt.BOOL, ctypes.POINTER(SI), wt.ULONG, ctypes.c_void_p)

@PSYM_ENUMERATESYMBOLS
def cb(sym, size, ctx):
    name = sym.contents.Name.decode()
    if name in WANT:
        found[name] = sym.contents.TypeIndex
    return True

def enum_types(pdb, exe):
    dbghelp.SymUnloadModule64(hproc, ctypes.c_ulonglong(BASE))
    if not dbghelp.SymLoadModuleExW(hproc, None, os.path.abspath(exe), "nt", ctypes.c_ulonglong(BASE), 0, None, 0):
        print(f"[!] modul yuklenemedi err {ctypes.GetLastError()}"); return False
    return dbghelp.SymEnumTypes(hproc, ctypes.c_ulonglong(BASE), cb, None)

def ti(idx, prop):
    v = ctypes.c_ulonglong(0)
    ok = dbghelp.SymGetTypeInfo(hproc, ctypes.c_ulonglong(BASE), wt.ULONG(idx), prop, ctypes.byref(v))
    return v.value if ok else None

class FC(ctypes.Structure):
    _fields_ = [("Count", wt.ULONG), ("Start", wt.ULONG), ("Children", ctypes.c_ulong * 8192)]

def dump(tidx):
    cnt = ti(tidx, TI_GET_CHILDRENCOUNT)
    if not cnt: return
    buf = (ctypes.c_byte * (8 + cnt * 4))()
    pfc = ctypes.cast(buf, ctypes.POINTER(FC))
    pfc.contents.Count = cnt; pfc.contents.Start = 0
    if not dbghelp.SymGetTypeInfo(hproc, ctypes.c_ulonglong(BASE), wt.ULONG(tidx), TI_FINDCHILDREN, ctypes.byref(pfc.contents)):
        return
    for i in range(cnt):
        mid = pfc.contents.Children[i]
        nmp = ti(mid, TI_GET_SYMNAME)
        if not nmp: continue
        nm = ctypes.wstring_at(ctypes.c_void_p(nmp))
        off = ti(mid, TI_GET_OFFSET)
        print(f"  {off or 0:#06x} {nm}")

if __name__ == '__main__':
    exe = sys.argv[1]
    if enum_types(None, exe):
        for name, tidx in found.items():
            size = ti(tidx, TI_GET_LENGTH)
            print(f"== {name} (size {size:#x}) ==")
            dump(tidx)
