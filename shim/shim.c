/*
 * loader-block adaptor shim (v0) — freestanding, kutuphanesiz.
 * 6.1 _LOADER_PARAMETER_BLOCK (0xf0) -> 10.0 duzeni (0x160).
 * build: cl /c /O2 /GS- /std:c11 /D_AMD64_ shim.c
 * link : link /NODEFAULTLIB /SUBSYSTEM:NATIVE /ENTRY:ShimTransform /BASE:0x140000000 /OUT:shim.dll
 */
typedef unsigned __int64 u64;
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

#include <intrin.h>

#define OLD_SIZE 0xf0u
#define NEW_SIZE 0x160u
#define INITOPT_SIZE 0x1000u

static u8 gNewBlock[NEW_SIZE];
static u8 gInitOpt[INITOPT_SIZE];

static void copy(u8 *dst, const u8 *src, u64 n)
{
    while (n--) *dst++ = *src++;
}

static void zero(u8 *p, u64 n)
{
    while (n--) *p++ = 0;
}

/* kutuphanesiz link icin memset */
void *memset(void *dst, int c, unsigned __int64 n)
{
    u8 *p = (u8 *)dst;
    while (n--) *p++ = (u8)c;
    return dst;
}

void *memcpy(void *dst, const void *src, unsigned __int64 n)
{
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    while (n--) *d++ = *s++;
    return dst;
}

static void init_list(u8 *head, u64 base)
{
    /* LIST_ENTRY: Flink/Blink kendine isaret */
    *(u64 *)(head + 0) = base;
    *(u64 *)(head + 8) = base;
}

static u64 rdtsc(void)
{
    return __rdtsc();
}

__declspec(dllexport) void *ShimTransform(void *oldBlock)
{
    const u8 *o = (const u8 *)oldBlock;
    u8 *n = gNewBlock;

    if (!oldBlock) return oldBlock;

    zero(n, NEW_SIZE);
    zero(gInitOpt, INITOPT_SIZE);

    /* baslik: surum 10.0 */
    *(u32 *)(n + 0x00) = 10;
    *(u32 *)(n + 0x04) = 0;
    *(u32 *)(n + 0x08) = NEW_SIZE;
    *(u32 *)(n + 0x0c) = 0; /* OsLoaderSecurityVersion */

    /* liste basliklari: 0x10/0x20/0x30 ayni offsette -> icerik kopya */
    copy(n + 0x10, o + 0x10, 0x30);

    /* 0x40-0x80: EarlyLaunch/CoreDriver/CoreExtensions/TpmCore listeleri bos */
    init_list(n + 0x40, (u64)&n[0x40]);
    init_list(n + 0x50, (u64)&n[0x50]);
    init_list(n + 0x60, (u64)&n[0x60]);
    init_list(n + 0x70, (u64)&n[0x70]);

    /* kritik isaretciler */
    *(u64 *)(n + 0x80) = *(u64 *)(o + 0x40); /* KernelStack */
    *(u64 *)(n + 0x88) = *(u64 *)(o + 0x48); /* Prcb */
    *(u64 *)(n + 0x90) = *(u64 *)(o + 0x50); /* Process */
    *(u64 *)(n + 0x98) = *(u64 *)(o + 0x58); /* Thread */
    *(u32 *)(n + 0xa0) = 0xC000u;            /* KernelStackSize */

    /* registry / boot yollari */
    *(u32 *)(n + 0xa4) = *(u32 *)(o + 0x60); /* RegistryLength */
    *(u64 *)(n + 0xa8) = *(u64 *)(o + 0x68);
    *(u64 *)(n + 0xb0) = *(u64 *)(o + 0x70);
    *(u64 *)(n + 0xb8) = *(u64 *)(o + 0x78);
    *(u64 *)(n + 0xc0) = *(u64 *)(o + 0x80);
    *(u64 *)(n + 0xc8) = *(u64 *)(o + 0x88);
    *(u64 *)(n + 0xd0) = *(u64 *)(o + 0x90);
    *(u64 *)(n + 0xd8) = *(u64 *)(o + 0x98); /* LoadOptions */
    *(u64 *)(n + 0xe0) = *(u64 *)(o + 0xa0); /* NlsData */
    *(u64 *)(n + 0xe8) = *(u64 *)(o + 0xa8); /* ArcDiskInformation */

    /* InitializationOptions blogu (10.0'a ozgu; 6.1 karsiligi yok) */
    *(u64 *)(n + 0xf0) = (u64)gInitOpt;
    *(u32 *)(gInitOpt + 0x84) = 0;        /* flags: VBS(0x100) yok, dbg yok */
    *(u64 *)(gInitOpt + 0x9c0) = 10000000ull; /* gecici performans frekansi */
    *(u32 *)(gInitOpt + 0xd84) = 0;       /* KiFeatureSettings: kapat */
    *(u32 *)(gInitOpt + 0xd88) = 0;       /* hotpatch rezerv */
    *(u32 *)(gInitOpt + 0xa88) = 0;       /* apiset sema boyutu (v1'de doldurulacak) */
    copy(gInitOpt + 0xde0, "9600MP", 7);
    copy(gInitOpt + 0xde8, "7601.x (Win7 2026)", 19);

    /* u / FirmwareInformation kopyasi */
    copy(n + 0xf8, o + 0xc0, 0x10);
    copy(n + 0x108, o + 0xd0, 0x40);

    return n;
}

long ShimEntry(void) { return 0; }
