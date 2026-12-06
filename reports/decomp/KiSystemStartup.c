
/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void entry(longlong param_1)

{
  undefined8 uVar1;
  undefined2 uVar2;
  undefined4 uVar3;
  undefined4 *puVar4;
  longlong lVar5;
  undefined8 uVar6;
  undefined4 extraout_var;
  longlong *plVar7;
  ulonglong uVar8;
  ulonglong uVar9;
  undefined8 in_CR0;
  undefined8 in_CR2;
  undefined8 in_CR3;
  undefined8 in_CR4;
  undefined1 auStack_38 [48];
  
  KeLoaderBlock = param_1;
  if (*(int *)(*(longlong *)(param_1 + 0x88) + 0x24) == 0) {
    KdInitSystem(0xffffffff);
  }
  puVar4 = *(undefined4 **)(KeLoaderBlock + 0x88);
  plVar7 = (longlong *)(puVar4 + -0x60);
  *(longlong **)(puVar4 + -0x5a) = plVar7;
  *(undefined4 **)(puVar4 + -0x58) = puVar4;
  *(undefined8 *)(puVar4 + 0x40) = in_CR0;
  *(undefined8 *)(puVar4 + 0x42) = in_CR2;
  *(undefined8 *)(puVar4 + 0x44) = in_CR3;
  *(undefined8 *)(puVar4 + 0x46) = in_CR4;
  uVar1 = GlobalDescriptorTableRegister();
  *(undefined8 *)((longlong)puVar4 + 0x156) = uVar1;
  lVar5 = *(longlong *)(puVar4 + 0x56);
  *plVar7 = lVar5;
  uVar1 = InterruptDescriptorTableRegister();
  *(undefined8 *)((longlong)puVar4 + 0x166) = uVar1;
  *(undefined8 *)(puVar4 + -0x52) = *(undefined8 *)(puVar4 + 0x5a);
  uVar2 = TaskRegister();
  *(undefined2 *)(puVar4 + 0x5c) = uVar2;
  uVar3 = LocalDescriptorTableRegister();
  *(undefined4 *)((longlong)puVar4 + 0x172) = uVar3;
  *puVar4 = 0x1f80;
  MXCSR = *puVar4;
  if (puVar4[9] == 0) {
    *(undefined2 *)(lVar5 + 0x50) = 0x3c00;
  }
  if (VslVsmEnabled == '\0') {
    LocalDescriptorTableRegister(0);
  }
  *(undefined2 *)(puVar4 + -0x5e) = *(undefined2 *)(lVar5 + 0x42);
  *(undefined1 *)((longlong)puVar4 + -0x176) = *(undefined1 *)(lVar5 + 0x44);
  *(undefined1 *)((longlong)puVar4 + -0x175) = *(undefined1 *)(lVar5 + 0x47);
  puVar4[-0x5d] = *(undefined4 *)(lVar5 + 0x48);
  uVar8 = (ulonglong)plVar7 >> 0x20;
  wrmsr(0xc0000101,uVar8 << 0x20 | (ulonglong)plVar7 & 0xffffffff);
  wrmsr(0xc0000102,uVar8 << 0x20 | (ulonglong)plVar7 & 0xffffffff);
  if (puVar4[9] == 0) {
    __guard_dispatch_icall_fptr = _guard_dispatch_icall;
    __guard_check_icall_fptr = _guard_check_icall;
  }
  KiInitializeBootStructures(KeLoaderBlock,uVar8);
  if (*(int *)(*(longlong *)(KeLoaderBlock + 0x88) + 0x24) == 0) {
    KdInitSystem(0);
  }
  KiInitializeXSave(KeLoaderBlock,*(undefined4 *)(*(longlong *)(KeLoaderBlock + 0x88) + 0x24));
  lVar5 = KeLoaderBlock;
  uVar9 = (ulonglong)(auStack_38 + -(ulonglong)KiXSaveAreaLength) & 0xffffffffffffffc0;
  uVar1 = *(undefined8 *)(KeLoaderBlock + 0x90);
  uVar6 = *(undefined8 *)(KeLoaderBlock + 0x98);
  if ((KiKvaShadow & 1) == 0) {
    SystemReserved1[0x13] = *(void **)((longlong)StackBase + 4);
  }
  else {
    SystemReserved1[0x13] = *(void **)((longlong)EnvironmentPointer + 0x1078);
    _DAT_ff00009008 = SystemReserved1[0x13];
  }
  *(ulonglong *)(uVar9 - 400) = (ulonglong)*(uint *)(*(longlong *)(KeLoaderBlock + 0x88) + 0x24);
  *(longlong *)(uVar9 - 0x188) = lVar5;
  *(undefined8 *)(uVar9 - 0x1b8) = 0x140992219;
  KiInitializeKernel(uVar1,uVar6);
  if (SystemReserved1[0x12]._4_2_ == 0) {
    uVar8 = rdtsc();
    uVar8 = CONCAT44(extraout_var,(int)uVar8) | uVar8 & 0xffffffff00000000;
    __security_cookie =
         (ulonglong)
         ((uint6)uVar8 ^ ((uint6)(uVar8 >> 0x31) | (uint6)(uVar8 << 0xf)) ^
         (uint6)ExpSecurityCookieRandomData);
    __security_cookie_complement = ~__security_cookie;
  }
  uVar8 = (longlong)SystemReserved1[0x13] - (ulonglong)KiXSaveAreaLength;
  *(undefined1 *)((longlong)SystemReserved1[0xf] + 0x186) = 2;
  do {
  } while (KiBarrierWait != 0);
  *(undefined8 *)((uVar8 & 0xffffffffffffffc0) - 0x38) = 0x140992299;
  KiIdleLoop();
  return;
}

