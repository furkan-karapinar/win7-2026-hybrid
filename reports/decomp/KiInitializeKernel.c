
/* WARNING: Function: __security_check_cookie replaced with injection: security_check_cookie */
/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void KiInitializeKernel(longlong param_1,undefined8 param_2,undefined8 param_3,longlong param_4,
                       int param_5,longlong param_6)

{
  undefined4 *puVar1;
  uint *puVar2;
  longlong lVar3;
  undefined8 uVar4;
  char cVar5;
  uint uVar6;
  ulonglong uVar7;
  undefined4 extraout_var;
  ulonglong uVar8;
  byte bVar9;
  ulonglong uVar10;
  uint uVar11;
  ulonglong uVar12;
  longlong lVar13;
  uint uVar14;
  uint uVar15;
  uint uVar16;
  int iVar17;
  undefined8 in_CR8;
  undefined1 auStack_308 [32];
  IMAGE_DOS_HEADER *local_2e8;
  undefined4 local_2e0;
  char local_2d8;
  char local_2d7;
  ulonglong local_2d0;
  uint local_2c8;
  uint local_2c4;
  longlong local_2c0;
  uint local_2b8;
  uint local_2b4;
  uint local_2b0;
  uint local_2ac;
  ulonglong local_2a8;
  longlong local_2a0;
  longlong local_298;
  longlong local_290;
  ulonglong uStack_288;
  longlong local_280;
  undefined8 local_278;
  undefined8 local_270;
  undefined8 local_268;
  longlong local_260;
  longlong local_258;
  undefined8 local_250;
  ulonglong uStack_248;
  undefined1 local_238 [28];
  int local_21c;
  ulonglong local_38;
  
  local_38 = __security_cookie ^ (ulonglong)auStack_308;
  local_298 = param_6;
  local_258 = param_6;
  local_290 = 0;
  uStack_288 = 0;
  local_250 = 0;
  uStack_248 = 0;
  local_2a0 = param_1;
  local_278 = param_3;
  local_270 = param_2;
  local_268 = param_2;
  local_260 = param_4;
  if ((param_5 == 0) && (HvlPhase0Initialize(param_6), KiSystemCallSelector == 1)) {
    FUN_1409a513c();
    return;
  }
  uVar10 = *(ulonglong *)(param_4 + 0x85a0);
  local_2d0 = uVar10;
  if ((byte)(*(char *)(param_4 + 0x8d) - 1U) < 3) {
    KiSetHardwareSpeculationControlFeatures(param_4);
  }
  KiCheckMicrocode(param_4);
  memset(local_238,0,0x200);
  cVar5 = (char)in_CR8;
  _fxsave(local_238);
  local_2c0 = param_4;
  if (param_5 == 0) {
    KiFpuLeakage = KiDetectFpuLeakage();
    if (KiFpuLeakage != 0) {
      uVar10 = uVar10 | 0x20000000000;
    }
    if ((KiFlushPcid != '\0') &&
       (*(char *)(*(longlong *)((longlong)SystemReserved1[0xf] + 0xb8) + 0x390) == '\0')) {
      KiSetUserTbFlushPending();
    }
    KiSetPageAttributesTable();
    if (DAT_fffff78000000280 == '\0') {
      local_2d0 = uVar10 & 0xffffffff7fffffff | 0x40000000;
    }
    else {
      local_2d0 = uVar10 | 0x80000000;
    }
    if ((KiFlushPcid != '\0') &&
       (*(char *)(*(longlong *)((longlong)SystemReserved1[0xf] + 0xb8) + 0x390) == '\0')) {
      KiSetUserTbFlushPending();
    }
    KiConfigureInitialNodes(param_4);
    KiConfigureProcessorBlock(param_4);
    *(uint *)(param_4 + 0x8438) =
         *(uint *)(param_4 + 0xd4) & -(*(int *)(param_4 + 0x9c) * *(int *)(param_4 + 0x98));
    *(undefined4 *)(param_4 + 0x8390) = 0x140001;
    *(undefined4 *)(param_4 + 0x8394) = 0;
    memset((void *)(param_4 + 0x8398),0,0xa0);
    KeAddProcessorAffinityEx((undefined4 *)(param_4 + 0x8390),0);
    *(undefined8 *)(param_4 + 0x8458) = *(undefined8 *)(param_4 + 200);
    KiMxCsrMask = 0xffbf;
    if (local_21c != 0) {
      KiMxCsrMask = local_21c;
    }
    local_2e8 = &switchD_1402f61d6::caseD_3;
    KeCompactServiceTable(&KiServiceTable,&KiArgumentTable,0x1d8,0);
  }
  else {
    if (KiFpuLeakage != 0) {
      local_2d0 = uVar10 | 0x20000000000;
    }
    KiSetPageAttributesTable();
    puVar1 = (undefined4 *)(param_4 + 0x8390);
    *puVar1 = 0x140001;
    *(undefined4 *)(param_4 + 0x8394) = 0;
    memset((void *)(param_4 + 0x8398),0,0xa0);
    KeAddProcessorAffinityEx(puVar1,param_5);
    cVar5 = (char)in_CR8;
    puVar2 = (uint *)(param_4 + 0x9c);
    if ((*(int *)(param_4 + 0x98) == 1) && (*puVar2 == 1)) {
      *(undefined8 *)(param_4 + 0x8458) = *(undefined8 *)(param_4 + 200);
      *(undefined4 *)(param_4 + 0x8438) = *(undefined4 *)(param_4 + 0xd4);
    }
    else {
      uVar11 = *(int *)(param_4 + 0x98) * *puVar2;
      local_2b4 = ~(uVar11 - 1);
      uVar16 = *(uint *)(param_4 + 0xd4) & local_2b4;
      *(uint *)(param_4 + 0x8438) = uVar16;
      local_2ac = ~(*puVar2 - 1);
      local_2c8 = *(uint *)(param_4 + 0xd4) & local_2ac;
      uVar10 = *(ulonglong *)(param_4 + 200);
      local_2d8 = '\0';
      local_2c4 = 0;
      lVar13 = param_4;
      local_2b8 = uVar11;
      local_2b0 = uVar16;
      local_2a8 = uVar10;
      uVar15 = local_2b4;
      uVar14 = local_2c8;
      if (KeNumberProcessors != 0) {
        do {
          local_2d7 = local_2d8;
          lVar3 = (&KiProcessorBlock)[local_2c4];
          local_280 = lVar13;
          if ((uVar15 & *(uint *)(lVar3 + 0xd4)) == uVar16) {
            KeAddProcessorAffinityEx(puVar1,(ulonglong)local_2c4);
            KeAddProcessorAffinityEx(lVar3 + 0x8390,param_5);
            if (local_2d8 == '\0') {
              local_2d8 = '\x01';
            }
            local_2c0 = lVar3;
            if (local_2d7 != '\0') {
              local_2c0 = local_280;
            }
            uVar6 = KeCountSetBitsAffinityEx(lVar3 + 0x8390);
            uVar10 = local_2a8;
            lVar13 = local_2c0;
            uVar11 = local_2b8;
            uVar16 = local_2b0;
            uVar15 = local_2b4;
            uVar14 = local_2c8;
            if (local_2b8 < uVar6) {
              local_2e8 = (IMAGE_DOS_HEADER *)(ulonglong)*(uint *)(lVar3 + 0x9c);
                    /* WARNING: Subroutine does not return */
              KeBugCheckEx(0x3e,lVar3,uVar6,*(undefined4 *)(lVar3 + 0x98));
            }
          }
          cVar5 = (char)in_CR8;
          if (((local_2ac & *(uint *)(lVar3 + 0xd4)) == uVar14) &&
             (*(longlong *)(lVar3 + 0xc0) == *(longlong *)(param_4 + 0xc0))) {
            uVar10 = uVar10 | *(ulonglong *)(lVar3 + 200);
            *(ulonglong *)(lVar3 + 0x8458) = *(ulonglong *)(lVar3 + 0x8458) | uVar10;
            local_2a8 = uVar10;
          }
          local_2c4 = local_2c4 + 1;
        } while (local_2c4 < KeNumberProcessors);
      }
      uVar16 = KeCountSetBitsAffinityEx(puVar1);
      if (uVar11 < uVar16) {
        local_2e8 = (IMAGE_DOS_HEADER *)(ulonglong)*puVar2;
                    /* WARNING: Subroutine does not return */
        KeBugCheckEx(0x3e,param_4,uVar16,*(undefined4 *)(param_4 + 0x98));
      }
      *(ulonglong *)(param_4 + 0x8458) = local_2a8;
    }
  }
  KiSetCacheInformation();
  PoInitializePrcb(param_4);
  uVar10 = local_2d0;
  *(undefined8 *)(param_4 + 0x8498) = 0;
  *(longlong *)(param_4 + 0x84a0) = param_4 + 0x84a0;
  if (CONCAT71(uRamfffff780000003d9,DAT_fffff780000003d8) != 0) {
    uVar12 = local_2d0 | 0x800000;
    local_2d0 = uVar12;
    uVar7 = KeGetXSaveFeatureFlags();
    if ((uVar7 & 8) != 0) {
      uVar12 = uVar10 | 0x808000;
      local_2d0 = uVar12;
    }
    if ((uVar7 & 0x10) != 0) {
      local_2d0 = uVar12 | 0x4000000000;
    }
  }
  KiSetControlEnforcement(param_4);
  if (param_5 == 0) {
    KeProcessorArchitecture = 9;
    KeProcessorLevel = (short)*(char *)(param_4 + 0x40);
    KeProcessorRevision = *(undefined2 *)(param_4 + 0x42);
    _KeFeatureBits = local_2d0;
    if ((((KiIrqlFlags != 0) && ((KiIrqlFlags & 1) != 0)) && ((byte)(cVar5 - 2U) < 0xe)) &&
       (uVar11 = *(uint *)(*(longlong *)((longlong)FiberData + 0x84b8) + 0x14) & 0xffff0003,
       *(uint *)(*(longlong *)((longlong)FiberData + 0x84b8) + 0x14) = uVar11, uVar11 == 0)) {
      KiRemoveSystemWorkPriorityKick();
    }
    uVar7 = local_2d0;
    KiFreezeExecutionLock = 0;
    KiInitSystem();
    lVar13 = local_2a0;
    DAT_140c31af8 = &KiProcessListHead;
    _KiProcessListHead = &KiProcessListHead;
    uStack_288 = (ulonglong)(ushort)(KiProcessorIndexToNumberMappingTable >> 6);
    local_290 = 1L << ((byte)KiProcessorIndexToNumberMappingTable & 0x3f);
    local_2e0 = 1;
    local_2e8 = (IMAGE_DOS_HEADER *)0x0;
    KeInitializeProcess(local_2a0,0,&local_290,0);
    *(undefined1 *)(lVar13 + 0x281) = 0x7f;
    uVar10 = rdtsc();
    uVar12 = CONCAT44(extraout_var,(int)uVar10);
    uVar8 = uVar12 | uVar10 & 0xffffffff00000000;
    bVar9 = (byte)uVar10 & 0xf;
    uVar10 = (uVar12 << 0x2b | uVar8 >> 0x15) ^ uVar8;
    KiWaitNever = uVar10 >> bVar9 | uVar10 << 0x40 - bVar9;
    uVar10 = rdtsc();
    uVar12 = CONCAT44((int)(uVar8 >> 0x20),(int)uVar10) | uVar10 & 0xffffffff00000000;
    bVar9 = (byte)uVar10 & 0xf;
    uVar12 = uVar12 ^ (uVar12 >> 0x2f | uVar12 << 0x11);
    KiWaitAlways = uVar12 << bVar9 | uVar12 >> 0x40 - bVar9;
    HviGetHypervisorFeatures(&local_250);
    if ((uStack_248 & 0x100000000000) != 0) {
      FUN_1409a52ce();
      return;
    }
  }
  else {
    iVar17 = 0xffbf;
    if (local_21c != 0) {
      iVar17 = local_21c;
    }
    uVar10 = _KeFeatureBits & 0xffffffff3fffffff | 0x8000000;
    if ((local_2d0 & 0x8000000) == 0) {
      uVar10 = _KeFeatureBits & 0xffffffff37ffffff;
    }
    if (((*(char *)(param_4 + 0x8d) == '\x02') && (*(char *)(param_4 + 0x40) == '\x06')) &&
       ((*(char *)(param_4 + 0x43) == '\x17' &&
        ((*(char *)(param_4 + 0x42) == '\n' &&
         (local_2d0 = local_2d0 & 0xffffffffffefffff,
         (*(uint *)(local_2c0 + 0x85a0) & 0x100000) != 0)))))) {
      local_2d0 = local_2d0 | 0x100000;
    }
    if ((((local_2d0 != uVar10) || (iVar17 != KiMxCsrMask)) ||
        (*(int *)(KiProcessorBlock + 0xe8) != *(int *)(param_4 + 0xe8))) ||
       ((*(int *)(KiProcessorBlock + 0x98) != *(int *)(param_4 + 0x98) ||
        (*(int *)(KiProcessorBlock + 0x9c) != *(int *)(param_4 + 0x9c))))) {
      local_2e8 = (IMAGE_DOS_HEADER *)0x0;
                    /* WARNING: Subroutine does not return */
      KeBugCheckEx(0x3e,local_2d0);
    }
    if (((KiIrqlFlags != 0) && ((KiIrqlFlags & 1) != 0)) &&
       (((byte)(cVar5 - 2U) < 0xe &&
        (uVar11 = *(uint *)(*(longlong *)((longlong)FiberData + 0x84b8) + 0x14) & 0xffff0007,
        *(uint *)(*(longlong *)((longlong)FiberData + 0x84b8) + 0x14) = uVar11, uVar11 == 0)))) {
      KiRemoveSystemWorkPriorityKick();
    }
    uVar7 = local_2d0;
    HvlEnlightenProcessor(0);
    lVar13 = local_2a0;
  }
  if (KiNPIEPEnabled != 0) {
    wrmsr(0x40000040,0xf);
  }
  KiEnableXSave();
  uVar4 = local_270;
  _DAT_fffff780000002f8 = 0xc3;
  DAT_fffff78000000276 = 1;
  DAT_fffff78000000277 = 1;
  DAT_fffff7800000027a = 1;
  DAT_fffff7800000027c = 1;
  DAT_fffff7800000027d = 1;
  DAT_fffff7800000027e = 1;
  DAT_fffff78000000282 = 1;
  if ((uVar7 >> 0x13 & 1) != 0) {
    DAT_fffff78000000281 = 1;
  }
  if ((uVar7 >> 0xe & 1) != 0) {
    DAT_fffff7800000027b = 1;
  }
  if ((uVar7 >> 0x17 & 1) != 0) {
    DAT_fffff78000000285 = 1;
  }
  if ((uVar7 >> 0x1c & 1) != 0) {
    DAT_fffff7800000028a = 1;
  }
  if ((uVar7 >> 0x1a & 1) != 0) {
    DAT_fffff78000000288 = 1;
  }
  if ((uVar7 >> 0x1b & 1) != 0) {
    DAT_fffff78000000289 = 1;
  }
  if ((uVar7 & 0x100000000) != 0) {
    DAT_fffff78000000290 = 1;
  }
  if ((uVar7 & 0x400000000) != 0) {
    DAT_fffff78000000294 = 1;
  }
  if ((uVar7 & 0x800000000000) != 0) {
    DAT_fffff78000000298 = 1;
  }
  if ((uVar7 & 0x1000000000000) != 0) {
    DAT_fffff78000000299 = 1;
  }
  if ((uVar7 & 0x2000000000000) != 0) {
    DAT_fffff7800000029a = 1;
  }
  if ((uVar7 >> 0x32 & 1) != 0 && (DAT_fffff780000003d8 & 4) != 0) {
    DAT_fffff7800000029b = 1;
  }
  if ((uVar7 >> 0x33 & 1) != 0 && (DAT_fffff780000003d8 & 4) != 0) {
    DAT_fffff7800000029c = 1;
  }
  if (((uVar7 & 0x10000000000000) != 0) && ((DAT_fffff780000003d8 & 0xe0) != 0)) {
    DAT_fffff7800000029d = 1;
  }
  DAT_fffff780000002ed = KiVirtFlags;
  KiInitializeIdleThread(local_270,local_278,lVar13,param_4);
  lVar13 = local_298;
  if (param_5 == 0) {
    InitBootProcessor(local_298);
  }
  else {
    cVar5 = HalpInitSystemPhase1(0);
    lVar13 = local_298;
    if (cVar5 == '\0') {
                    /* WARNING: Subroutine does not return */
      KeBugCheck(0x5c);
    }
  }
  KiCompleteKernelInit(param_4,uVar4,param_5);
  *(undefined8 *)(lVar13 + 0x88) = 0;
  return;
}

