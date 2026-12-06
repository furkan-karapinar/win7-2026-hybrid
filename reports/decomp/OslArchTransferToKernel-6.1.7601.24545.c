
/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

undefined8 OslArchTransferToKernel(undefined8 param_1,undefined8 param_2)

{
  ulonglong uVar1;
  longlong lVar2;
  
  lVar2 = OslArchKernelStack;
  GlobalDescriptorTableRegister(OslArchKernelGdt);
  InterruptDescriptorTableRegister(_OslArchKernelIdt);
  uVar1 = rdmsr(0xc0000080);
  wrmsr(0xc0000080,uVar1 & 0xffffffff00000000 | uVar1 & 0xffffffff | _OslArchEferFlags & 0xffffffff)
  ;
  TaskRegister(0x40);
  *(undefined8 *)(OslArchKernelStack + -8) = 0;
  *(undefined8 *)(lVar2 + -0x10) = 0x10;
  *(undefined8 *)(lVar2 + -0x18) = param_2;
  return 0x40;
}

