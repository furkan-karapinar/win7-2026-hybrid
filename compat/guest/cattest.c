/* N18 F.9: driver-package signature diagnosis. Claude, 2026-12-07.
 * cattest <file.cat> <member file>  - reproduces the drvstore INF-in-catalog check step by step:
 * hash the member with SHA1 and SHA256 (CryptCATAdminCalcHashFromFileHandle2), open the catalog, look the hash tag up.
 */
#include <windows.h>
#include <wintrust.h>
#include <mscat.h>
#include <stdio.h>
#pragma comment(lib, "wintrust.lib")

static void try_alg(const wchar_t *alg, const wchar_t *cat, const wchar_t *file)
{
    HCATADMIN ha = NULL; HANDLE hf; BYTE h[64]; DWORD cb = sizeof h, i; wchar_t tag[140]; HANDLE hc; CRYPTCATMEMBER *m;
    if (!CryptCATAdminAcquireContext2(&ha, NULL, alg, NULL, 0)) { wprintf(L"%s AcquireContext2 err %lu\n", alg, GetLastError()); return; }
    hf = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (hf == INVALID_HANDLE_VALUE) { wprintf(L"open member err %lu\n", GetLastError()); goto out; }
    if (!CryptCATAdminCalcHashFromFileHandle2(ha, hf, &cb, h, 0)) { wprintf(L"%s CalcHash err 0x%08lx\n", alg, GetLastError()); CloseHandle(hf); goto out; }
    CloseHandle(hf);
    for (i = 0; i < cb; i++) swprintf(tag + i * 2, 3, L"%02X", h[i]);
    wprintf(L"%s hash(%lu) %s\n", alg, cb, tag);
    hc = CryptCATOpen((LPWSTR)cat, CRYPTCAT_OPEN_EXISTING, 0, CRYPTCAT_VERSION_1, 0);
    if (hc == INVALID_HANDLE_VALUE) { wprintf(L"  CryptCATOpen err 0x%08lx\n", GetLastError()); goto out; }
    m = CryptCATGetMemberInfo(hc, tag);
    wprintf(L"  member lookup -> %s (err 0x%08lx)\n", m ? L"FOUND" : L"not found", m ? 0 : GetLastError());
    if (!m) {                                  /* list the first few tags the catalog really holds */
        CRYPTCATMEMBER *e = NULL; int n = 0;
        while ((e = CryptCATEnumerateMember(hc, e)) != NULL && n < 6) { wprintf(L"  cat tag: %s\n", e->pwszReferenceTag); n++; }
        wprintf(L"  (%d+ tags listed)\n", n);
    }
    CryptCATClose(hc);
out:
    CryptCATAdminReleaseContext(ha, 0);
}

int wmain(int argc, wchar_t **argv)
{
    if (argc < 3) { wprintf(L"usage: cattest <file.cat> <member>\n"); return 2; }
    try_alg(L"SHA1", argv[1], argv[2]);
    try_alg(L"SHA256", argv[1], argv[2]);
    return 0;
}
