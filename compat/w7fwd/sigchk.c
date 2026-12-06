/* sigchk: diagnostic, prints each step of user-mode catalog signature verification for the given files
 * (CryptCATAdmin hash -> catalog lookup -> WinVerifyTrust catalog/embedded). Claude, 2026-12-06 (N18 F.6). */
#include <windows.h>
#include <softpub.h>
#include <mscat.h>
#include <stdio.h>

static void check(const wchar_t *path, const GUID *alg)
{
    HCATADMIN ca = NULL; HANDLE f; BYTE h[64]; DWORD cb = sizeof(h), i; HCATINFO ci; CATALOG_INFO inf; wchar_t tag[130];
    WINTRUST_DATA wd; WINTRUST_FILE_INFO fi; WINTRUST_CATALOG_INFO wc; GUID act = WINTRUST_ACTION_GENERIC_VERIFY_V2; LONG r;
    wprintf(L"== %s (%s)\n", path, alg ? L"sha256" : L"sha1");
    ZeroMemory(&fi, sizeof(fi)); fi.cbStruct = sizeof(fi); fi.pcwszFilePath = path;
    ZeroMemory(&wd, sizeof(wd)); wd.cbStruct = sizeof(wd); wd.dwUIChoice = WTD_UI_NONE; wd.fdwRevocationChecks = WTD_REVOKE_NONE;
    wd.dwUnionChoice = WTD_CHOICE_FILE; wd.pFile = &fi; wd.dwStateAction = WTD_STATEACTION_VERIFY;
    r = WinVerifyTrust(NULL, &act, &wd); wprintf(L"  embedded WinVerifyTrust -> %08lx\n", r);
    wd.dwStateAction = WTD_STATEACTION_CLOSE; WinVerifyTrust(NULL, &act, &wd);
    if (alg) {
        typedef BOOL (WINAPI *A2)(HCATADMIN *, const GUID *, PCWSTR, PCCERT_STRONG_SIGN_PARA, DWORD);
        A2 a2 = (A2)GetProcAddress(GetModuleHandleW(L"wintrust.dll"), "CryptCATAdminAcquireContext2");
        if (!a2 || !a2(&ca, NULL, L"SHA256", NULL, 0)) { wprintf(L"  AcquireContext2 failed %lu\n", GetLastError()); return; }
    } else if (!CryptCATAdminAcquireContext(&ca, NULL, 0)) { wprintf(L"  AcquireContext failed %lu\n", GetLastError()); return; }
    f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) { wprintf(L"  open failed %lu\n", GetLastError()); goto out; }
    if (alg) {
        typedef BOOL (WINAPI *H2)(HCATADMIN, HANDLE, DWORD *, BYTE *, DWORD);
        H2 h2 = (H2)GetProcAddress(GetModuleHandleW(L"wintrust.dll"), "CryptCATAdminCalcHashFromFileHandle2");
        if (!h2 || !h2(ca, f, &cb, h, 0)) { wprintf(L"  hash2 failed %lu\n", GetLastError()); CloseHandle(f); goto out; }
    } else if (!CryptCATAdminCalcHashFromFileHandle(f, &cb, h, 0)) { wprintf(L"  hash failed %lu\n", GetLastError()); CloseHandle(f); goto out; }
    CloseHandle(f);
    for (i = 0; i < cb; i++) wsprintfW(tag + i * 2, L"%02X", h[i]);
    wprintf(L"  hash %s\n", tag);
    ci = CryptCATAdminEnumCatalogFromHash(ca, h, cb, 0, NULL);
    if (!ci) { wprintf(L"  no catalog (gle %lu)\n", GetLastError()); goto out; }
    ZeroMemory(&inf, sizeof(inf)); inf.cbStruct = sizeof(inf); CryptCATCatalogInfoFromContext(ci, &inf, 0);
    wprintf(L"  catalog %s\n", inf.wszCatalogFile);
    ZeroMemory(&wc, sizeof(wc)); wc.cbStruct = sizeof(wc); wc.pcwszCatalogFilePath = inf.wszCatalogFile;
    wc.pcwszMemberFilePath = path; wc.pcwszMemberTag = tag; wc.pbCalculatedFileHash = h; wc.cbCalculatedFileHash = cb;
    ZeroMemory(&wd, sizeof(wd)); wd.cbStruct = sizeof(wd); wd.dwUIChoice = WTD_UI_NONE; wd.fdwRevocationChecks = WTD_REVOKE_NONE;
    wd.dwUnionChoice = WTD_CHOICE_CATALOG; wd.pCatalog = &wc; wd.dwStateAction = WTD_STATEACTION_VERIFY;
    r = WinVerifyTrust(NULL, &act, &wd); wprintf(L"  catalog WinVerifyTrust -> %08lx\n", r);
    wd.dwStateAction = WTD_STATEACTION_CLOSE; WinVerifyTrust(NULL, &act, &wd);
    CryptCATAdminReleaseCatalogContext(ca, ci, 0);
out:
    CryptCATAdminReleaseContext(ca, 0);
}

int wmain(int argc, wchar_t **argv)
{
    int i;
    for (i = 1; i < argc; i++) { check(argv[i], NULL); check(argv[i], (const GUID *)1); }
    return 0;
}
