/* ldtest.exe <dll> : LoadLibrary a DLL; on failure walk its import table (recursively, once per DLL)
   and report which imported DLL fails to load or which named import is missing.
   Claude, 2026-12-05 (N18 E.9b). Build: cl /O1 ldtest.c */
#include <windows.h>
#include <stdio.h>

static char seen[256][MAX_PATH]; static int nseen;

static int was_seen(const char *n) {
    for (int i = 0; i < nseen; i++) if (!_stricmp(seen[i], n)) return 1;
    if (nseen < 256) lstrcpynA(seen[nseen++], n, MAX_PATH);
    return 0;
}

static void walk(const char *name, int depth)
{
    if (was_seen(name)) return;
    HMODULE ok = LoadLibraryA(name);
    DWORD err = GetLastError();
    if (ok && depth > 0) return;           /* loads fine: nothing below it to blame */
    if (!ok) printf("%*s%s: LoadLibrary error %lu\n", depth * 2, "", name, err);
    HMODULE m = LoadLibraryExA(name, 0, DONT_RESOLVE_DLL_REFERENCES);
    if (!m) { printf("%*s  (cannot map %s: %lu)\n", depth * 2, "", name, GetLastError()); return; }
    BYTE *b = (BYTE *)((ULONG_PTR)m & ~(ULONG_PTR)3);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dd.VirtualAddress) return;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(b + dd.VirtualAddress); d->Name; d++) {
        const char *dn = (const char *)(b + d->Name);
        HMODULE h = LoadLibraryA(dn);
        if (!h) { walk(dn, depth + 1); continue; }
        IMAGE_THUNK_DATA *t = (IMAGE_THUNK_DATA *)(b + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        for (; t->u1.AddressOfData; t++) {
            if (IMAGE_SNAP_BY_ORDINAL(t->u1.Ordinal)) {
                if (!GetProcAddress(h, (LPCSTR)IMAGE_ORDINAL(t->u1.Ordinal)))
                    printf("%*s  %s: missing %s!#%llu\n", depth * 2, "", name, dn, (unsigned long long)IMAGE_ORDINAL(t->u1.Ordinal));
            } else {
                const char *fn = (const char *)((IMAGE_IMPORT_BY_NAME *)(b + t->u1.AddressOfData))->Name;
                if (!GetProcAddress(h, fn)) printf("%*s  %s: missing %s!%s\n", depth * 2, "", name, dn, fn);
            }
        }
    }
    /* delay-load imports are only listed (they do not stop the load) */
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) { nseen = 0; printf("== %s\n", argv[i]); walk(argv[i], 0); }
    return 0;
}
