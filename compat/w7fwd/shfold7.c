/*
 * w7shellfolders-compat-forwarder-l1-1.dll (source shfold7.c) - api-set stand-in for 19041 d3d9 (N16n).
 * Claude, 2026-11-29. 19041 d3d9 imports SHGetKnownFolderPath from api-ms-win-shell-shellfolders-l1-1-0.dll, which
 * the 19041 api-set schema maps to windows.storage.dll (not staged: the Win7 shell keeps the function in shell32).
 * The staged d3d9 import is renamed to this 40-character name (same length) and forwarded to Win7 shell32.
 */
#pragma comment(linker, "/EXPORT:SHGetKnownFolderPath=shell32.SHGetKnownFolderPath")
