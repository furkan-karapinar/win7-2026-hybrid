
void HvlEnableVsmCalls(longlong param_1)

{
  int iVar1;
  
  if ((*(uint *)(*(longlong *)(param_1 + 0xf0) + 0x84) & 0x100) != 0) {
    iVar1 = HvlpTryConfigureInterface();
    if (-1 < iVar1) {
      HvlpGetVtlCallVa();
      VslBindNtIum();
    }
  }
  return;
}

