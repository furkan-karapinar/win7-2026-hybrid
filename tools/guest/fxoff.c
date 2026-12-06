/* fxoff.exe [off|on|q] : query or switch the session-wide UI effects (animations, fades, shadows, ClearType)
   via SystemParametersInfo. 'off' = Windows "best performance" + standard (non-ClearType) font smoothing,
   broadcast WM_SETTINGCHANGE. Run in the console session (agent 'runsys'). Claude, 2026-12-05 (N18 F).
   Build: cl /O1 fxoff.c user32.lib */
#include <windows.h>
#include <stdio.h>

#ifndef SPI_GETCLIENTAREAANIMATION
#define SPI_GETCLIENTAREAANIMATION 0x1042
#define SPI_SETCLIENTAREAANIMATION 0x1043
#endif

static const struct { const char *n; UINT get, set; } B[] = {
    { "UIEFFECTS",        SPI_GETUIEFFECTS,             SPI_SETUIEFFECTS },
    { "MENUANIMATION",    SPI_GETMENUANIMATION,         SPI_SETMENUANIMATION },
    { "MENUFADE",         SPI_GETMENUFADE,              SPI_SETMENUFADE },
    { "TOOLTIPANIMATION", SPI_GETTOOLTIPANIMATION,      SPI_SETTOOLTIPANIMATION },
    { "TOOLTIPFADE",      SPI_GETTOOLTIPFADE,           SPI_SETTOOLTIPFADE },
    { "SELECTIONFADE",    SPI_GETSELECTIONFADE,         SPI_SETSELECTIONFADE },
    { "COMBOBOXANIM",     SPI_GETCOMBOBOXANIMATION,     SPI_SETCOMBOBOXANIMATION },
    { "LISTBOXSMOOTH",    SPI_GETLISTBOXSMOOTHSCROLLING,SPI_SETLISTBOXSMOOTHSCROLLING },
    { "CURSORSHADOW",     SPI_GETCURSORSHADOW,          SPI_SETCURSORSHADOW },
    { "DROPSHADOW",       SPI_GETDROPSHADOW,            SPI_SETDROPSHADOW },
    { "HOTTRACKING",      SPI_GETHOTTRACKING,           SPI_SETHOTTRACKING },
    { "CLIENTAREAANIM",   SPI_GETCLIENTAREAANIMATION,   SPI_SETCLIENTAREAANIMATION },
};

static void dump(void)
{
    int i; BOOL v; UINT u; ANIMATIONINFO ai = { sizeof ai };
    for (i = 0; i < (int)(sizeof B / sizeof B[0]); i++) {
        v = -1; SystemParametersInfoA(B[i].get, 0, &v, 0); printf("%-17s %d\n", B[i].n, v);
    }
    SystemParametersInfoA(SPI_GETANIMATION, sizeof ai, &ai, 0);           printf("%-17s %d\n", "MINANIMATE", ai.iMinAnimate);
    v = -1; SystemParametersInfoA(SPI_GETDRAGFULLWINDOWS, 0, &v, 0);      printf("%-17s %d\n", "DRAGFULLWINDOWS", v);
    v = -1; SystemParametersInfoA(SPI_GETFONTSMOOTHING, 0, &v, 0);        printf("%-17s %d\n", "FONTSMOOTHING", v);
    u = 0;  SystemParametersInfoA(SPI_GETFONTSMOOTHINGTYPE, 0, &u, 0);    printf("%-17s %u\n", "FONTSMOOTHINGTYPE", u);
}

int main(int argc, char **argv)
{
    const char *m = argc > 1 ? argv[1] : "q";
    if (!lstrcmpiA(m, "off") || !lstrcmpiA(m, "on")) {
        BOOL on = !lstrcmpiA(m, "on");
        int i; ANIMATIONINFO ai = { sizeof ai, on };
        const UINT f = SPIF_UPDATEINIFILE | SPIF_SENDCHANGE;
        for (i = 0; i < (int)(sizeof B / sizeof B[0]); i++)
            if (!SystemParametersInfoA(B[i].set, 0, (PVOID)(INT_PTR)on, f)) printf("set %s failed %lu\n", B[i].n, GetLastError());
        if (!SystemParametersInfoA(SPI_SETANIMATION, sizeof ai, &ai, f))  printf("set MINANIMATE failed %lu\n", GetLastError());
        SystemParametersInfoA(SPI_SETDRAGFULLWINDOWS, on, NULL, f);
        SystemParametersInfoA(SPI_SETFONTSMOOTHING, TRUE, NULL, f);
        SystemParametersInfoA(SPI_SETFONTSMOOTHINGTYPE, 0, (PVOID)(INT_PTR)(on ? FE_FONTSMOOTHINGCLEARTYPE : FE_FONTSMOOTHINGSTANDARD), f);
        InvalidateRect(NULL, NULL, TRUE);
    }
    dump();
    return 0;
}
