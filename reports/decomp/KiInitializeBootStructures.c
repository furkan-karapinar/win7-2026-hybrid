
/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void KiInitializeBootStructures(longlong param_1)

{
  uint *puVar1;
  uint uVar2;
  int iVar3;
  longlong lVar4;
  uint *puVar5;
  ulonglong uVar6;
  void *pvVar7;
  void *pvVar8;
  char cVar9;
  undefined4 uVar10;
  char *_Str;
  uint uVar11;
  code *pcVar12;
  code *pcVar13;
  uint local_res8 [2];
  uint local_res10 [2];
  undefined4 local_res18 [4];
  
  pvVar8 = FiberData;
  pvVar7 = SubSystemTib;
  local_res10[0] = 0;
  local_res8[0] = 0;
  local_res18[0] = 0;
  *(undefined4 *)((longlong)SubSystemTib + 0x60) = 0x10001;
  *(undefined4 *)((longlong)pvVar8 + 0x88) = 0x10001;
  *(undefined1 *)((longlong)pvVar8 + 0x8c) = 0;
  uVar2 = *(uint *)((longlong)pvVar7 + 0x1a4);
  if (uVar2 == 0) {
    InitializeBuildStrings(*(undefined8 *)(param_1 + 0xf0));
    KiFeatureSettings = *(undefined4 *)(*(longlong *)(param_1 + 0xf0) + 0xd84);
    KiFeatureSimulations = *(uint *)(*(longlong *)(param_1 + 0xf0) + 0x84) >> 0x15 & 0x3f;
    *(undefined **)(param_1 + 0x90) = &KiInitialProcess;
    *(undefined4 **)(param_1 + 0x98) = &KiInitialThread;
    KeKernelStackSize = *(undefined4 *)(param_1 + 0xa0);
    lVar4 = *(longlong *)(param_1 + 0x80);
    *(longlong *)((longlong)pvVar8 + 0x85d8) = lVar4 + 0x7000;
    *(code **)(lVar4 + 0xdfd8) = KiExceptionDispatchOnExceptionStackContinue;
    *(longlong *)((longlong)pvVar8 + 0x7f28) = lVar4 + 0xdfb0;
  }
  *(longlong *)((longlong)pvVar8 + 0x8448) = (longlong)pvVar8 + 0x8880;
  puVar5 = *(uint **)(param_1 + 0x98);
  *(undefined8 *)((longlong)pvVar8 + 0x10) = 0;
  *(uint **)((longlong)pvVar8 + 8) = puVar5;
  *(uint **)((longlong)pvVar8 + 0x18) = puVar5;
  if ((uVar2 == 0) || (cVar9 = PoEnergyEstimationEnabled(), cVar9 != '\0')) {
    LOCK();
    *puVar5 = *puVar5 | 0x200000;
    UNLOCK();
  }
  *(undefined8 *)(puVar5 + 0x2e) = *(undefined8 *)(param_1 + 0x90);
  puVar1 = puVar5 + 0x26;
  *(uint **)(puVar5 + 0x28) = puVar1;
  *(uint **)puVar1 = puVar1;
  if (uVar2 == 0) {
    CmInitBootFeatureConfigurations(param_1);
  }
  (&KiProcessorBlock)[uVar2] = pvVar8;
  lVar4 = *(longlong *)(param_1 + 0x80);
  *(code **)(lVar4 + -0x28) = KiDispatchInterruptContinue;
  *(longlong *)((longlong)pvVar8 + 0x3110) = lVar4 + -0x50;
  if (*(longlong *)((longlong)pvVar8 + 0x85c0) == 0) {
    *(undefined4 *)((longlong)pvVar8 + 0x85c8) = 0x10000b;
    *(longlong *)((longlong)pvVar8 + 0x85c0) = (longlong)pvVar8 + 0x1f0;
  }
  lVar4 = *(longlong *)((longlong)pvVar7 + 0x38);
  uVar10 = KiGetProcessorSignature
                     ((char *)((longlong)pvVar8 + 0x8d),local_res10,local_res8,local_res18);
  *(undefined1 *)((longlong)pvVar8 + 0x41) = 1;
  *(char *)((longlong)pvVar8 + 0x40) = (char)local_res10[0];
  *(ushort *)((longlong)pvVar8 + 0x42) = (short)local_res8[0] << 8 | (ushort)local_res18[0];
  if ((*(char *)((longlong)pvVar8 + 0x8d) == '\x02') &&
     ((0xe < local_res10[0] || ((local_res10[0] == 6 && (0xd < local_res8[0])))))) {
    uVar6 = rdmsr(0x1a0);
    wrmsr(0x1a0,uVar6 & 0xffffffffffbfffff);
  }
  if (uVar2 == 0) {
    KiSetProcessorSignature(pvVar8,uVar10);
    *(void **)(lVar4 + 0x1070) = pvVar7;
    HvlEnableVsmCalls(param_1);
    ExRngInitializeSystem();
    KiDetermineRetpolineEnablement(param_1);
    MmInitSystem(0xffffffff,param_1);
    uVar11 = *(uint *)(*(longlong *)(param_1 + 0xf0) + 0x84);
    if ((uVar11 & 8) != 0) {
      KiBootDebuggerActive = 1;
      uVar11 = *(uint *)(*(longlong *)(param_1 + 0xf0) + 0x84);
    }
    if ((uVar11 >> 8 & 1) != 0) {
      KiSystemCallSelector = 1;
    }
    KiInitializeIdt(lVar4,0);
    HalInitializeBios(0xffffffff,param_1);
    InbvDriverInitialize(0xffffffff,param_1,0);
    if ((*(char **)(param_1 + 0xd8) != (char *)0x0) &&
       (_Str = strstr(*(char **)(param_1 + 0xd8),"GROUPSIZE"), _Str != (char *)0x0)) {
      for (; (cVar9 = *_Str, cVar9 != '\0' && ((cVar9 != ' ' && (9 < (byte)(cVar9 - 0x30U)))));
          _Str = _Str + 1) {
      }
      KiMaximumGroupSize = atoi(_Str);
      if ((0x3f < KiMaximumGroupSize - 1) || ((KiMaximumGroupSize & KiMaximumGroupSize - 1) != 0)) {
        KiMaximumGroupSize = 0x40;
      }
    }
  }
  *(undefined2 *)(*(longlong *)((longlong)pvVar7 + 8) + 0x66) = 0x68;
  KiInitializeNXSupport();
  HalInitializeProcessor(uVar2,param_1);
  KiSetFeatureBits(pvVar8);
  iVar3 = *(int *)((longlong)pvVar8 + 0x24);
  pcVar12 = KiSystemCall32;
  pcVar13 = KiSystemCall64;
  if (iVar3 == 0) {
    KiEnableKvaShadowing(pvVar8,*(longlong *)pvVar7 + -0x2fb0);
    iVar3 = *(int *)((longlong)pvVar8 + 0x24);
  }
  if (KiKvaShadow != '\0') {
    pcVar12 = KiSystemCall32Shadow;
    pcVar13 = KiSystemCall64Shadow;
  }
  if (iVar3 == 0) {
    KiTsxSupportedAtBoot = KiDetectTsx();
  }
  if (*(longlong *)((longlong)pvVar8 + 0x2d00) != 0) {
    wrmsr(0x122,*(longlong *)((longlong)pvVar8 + 0x2d00));
  }
  if (*(int *)((longlong)pvVar8 + 0x24) == 0) {
    _DAT_140c01650 = &KiDebugTraps;
    _DAT_140c01658 = 0x40;
    *(code **)(&KiDebugTraps + (ulonglong)KiDebugTrapIndex * 8) = pcVar13;
    uVar11 = KiDebugTrapIndex + 1;
    KiDebugTrapIndex = KiDebugTrapIndex + 2;
    *(code **)(&KiDebugTraps + (ulonglong)uVar11 * 8) = pcVar12;
  }
  wrmsr(0xc0000081,0x23001000000000);
  wrmsr(0xc0000083,pcVar12);
  wrmsr(0xc0000082,pcVar13);
  wrmsr(0xc0000084,0x4700);
  KiInitPrcb(pvVar8,uVar2);
  ExInitPoolLookasidePointers();
  if (uVar2 == 0) {
    KeNumberProcessors = 1;
    KeNumberProcessors = 1;
    KeInitializeAffinityEx(&KeActiveProcessors);
    KeAddProcessorAffinityEx(&KeActiveProcessors,0);
  }
  KiSaveInitialProcessorControlState((longlong)pvVar8 + 0x100);
  return;
}

