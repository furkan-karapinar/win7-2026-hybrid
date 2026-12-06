
/* WARNING: Function: __security_check_cookie replaced with injection: security_check_cookie */

int MiCreateSlabAllocationsFromLoaderBlock(longlong param_1)

{
  ulonglong uVar1;
  ulonglong uVar2;
  int iVar3;
  undefined8 uVar4;
  undefined8 *puVar5;
  undefined1 auStack_b8 [32];
  undefined8 local_98;
  undefined1 local_88 [8];
  ulonglong local_80;
  ulonglong local_18;
  
  local_18 = __security_cookie ^ (ulonglong)auStack_b8;
  if ((DAT_140c50c04 & 8) != 0) {
    uVar4 = MiGetSlabAllocator(&MiSystemPartition,0,0x18);
    for (puVar5 = *(undefined8 **)(param_1 + 0x20); puVar5 != (undefined8 *)(param_1 + 0x20);
        puVar5 = (undefined8 *)*puVar5) {
      if ((*(int *)(puVar5 + 2) == 0x1d) || (*(int *)(puVar5 + 2) == 0x24)) {
        uVar1 = puVar5[4];
        uVar2 = puVar5[3];
        if (((((uVar1 | uVar2) & 0x1ff) != 0) ||
            (((uVar2 == 0 || (uVar1 == 0)) || (uVar1 + uVar2 < uVar2)))) ||
           (0xfffffffff < (uVar1 + uVar2) - 1)) {
          local_98 = 0;
                    /* WARNING: Subroutine does not return */
          KeBugCheckEx(0x1a,0x3030310,uVar2,uVar1);
        }
        iVar3 = MiCreateBootSlabEntries(uVar4,uVar2,uVar1,0);
        if (iVar3 < 0) {
          return iVar3;
        }
      }
    }
  }
  iVar3 = 0;
  if ((MiFlags & 0x8000) != 0) {
    memset(local_88,0,0x68);
    local_80 = (ulonglong)(DAT_140c50c04 >> 3 & 1);
    iVar3 = VslpEnterIumSecureMode(2,0xdb,0,local_88);
  }
  return iVar3;
}

