
/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

ulonglong MiInitializeApiSets(longlong param_1)

{
  undefined8 uVar1;
  void *pvVar2;
  uint uVar3;
  ulonglong uVar4;
  undefined8 local_res8;
  void *local_res10;
  ulonglong local_res18 [2];
  
  local_res10 = (void *)0x0;
  local_res8 = 0;
  local_res18[0] = (ulonglong)*(uint *)(*(longlong *)(param_1 + 0xf0) + 0xa88);
  uVar4 = MmCreateSection(&local_res8,0xf001f,0,local_res18,4,0x8000000,0,0);
  uVar1 = local_res8;
  if (-1 < (int)uVar4) {
    local_res18[0] = 0;
    uVar3 = MmMapViewInSystemSpace(local_res8,&local_res10,local_res18);
    pvVar2 = local_res10;
    uVar4 = (ulonglong)uVar3;
    if ((int)uVar3 < 0) {
      ObfDereferenceObjectWithTag(uVar1,0x746c6644);
    }
    else {
      RtlCopyMemory(local_res10,*(void **)(*(longlong *)(param_1 + 0xf0) + 0xa80),
                    (ulonglong)*(uint *)(*(longlong *)(param_1 + 0xf0) + 0xa88));
      DAT_140c4ca78 = uVar1;
      DAT_140c4ca80 = pvVar2;
      _DAT_140c4ca88 = (ulonglong)*(uint *)(*(longlong *)(param_1 + 0xf0) + 0xa88);
      uVar4 = 0;
    }
  }
  return uVar4;
}

