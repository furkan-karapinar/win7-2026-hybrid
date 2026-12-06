
/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

undefined8 MmInitSystem(undefined8 param_1,undefined8 param_2)

{
  uint uVar1;
  char cVar2;
  undefined8 uVar3;
  longlong lVar4;
  int iVar5;
  uint uVar6;
  uint uVar7;
  uint uVar8;
  
  iVar5 = (int)param_1;
  if (iVar5 == -1) {
    DAT_140c29f60 = 0x800;
    DAT_140c29f68 = &DAT_140c29f70;
    _DAT_140c2a0d2 = _DAT_140c2a0d2 | 1;
    uVar7 = VslGetNestedPageProtectionFlags();
    if (uVar7 != 0) {
      uVar8 = MiFlags | 0x2000;
      if ((uVar7 & 4) != 0) {
        uVar8 = MiFlags | 0xe000;
      }
      if ((uVar7 & 1) == 0) {
        MiFlags = uVar8;
        if ((uVar7 & 2) != 0) {
          MiFlags = uVar8 | 0x10000;
        }
      }
      else {
        MiFlags = uVar8 | 0x50000;
      }
      if ((uVar7 & 0x10) == 0) {
        MiFlags = MiFlags | 0x20000;
      }
      if ((uVar7 & 0x40) != 0) {
        MiFlags = MiFlags | 0x100000;
      }
      if ((char)uVar7 < '\0') {
        MiFlags = MiFlags | 0x80000;
      }
    }
    MiInitializeSystemVa(param_2);
LAB_140a527c3:
    uVar3 = 1;
  }
  else {
    if (iVar5 == 0) {
      cVar2 = MiInitNucleus(param_2);
      if (cVar2 != '\0') {
        param_1 = 0;
LAB_140a527ed:
        uVar3 = MiInitSystem(param_1,param_2);
        return uVar3;
      }
    }
    else if (iVar5 == 1) {
      if ((1 < KeNumberNodes) && (lVar4 = KeQueryNumaGraph(), lVar4 != 0)) {
        uVar8 = (uint)KeNumberNodes;
        uVar7 = 0;
        if (uVar8 != 0) {
          do {
            uVar6 = 0;
            do {
              uVar1 = uVar8 * uVar7 + uVar6;
              uVar6 = uVar6 + 1;
              *(uint *)(DAT_140c4dd18 + (ulonglong)uVar1 * 4) =
                   (uint)*(ushort *)(lVar4 + (ulonglong)uVar1 * 2);
            } while (uVar6 < uVar8);
            uVar7 = uVar7 + 1;
          } while (uVar7 < uVar8);
        }
        ExFreePool(lVar4,0);
      }
      MiFlags = MiFlags & 0xffffffdf | 0x10;
      cVar2 = MiInitSystem(1,param_2);
      if (cVar2 != '\0') {
        DAT_140c4ed5c = 1;
        goto LAB_140a527c3;
      }
    }
    else if (iVar5 == 2) {
      MiFlags = MiFlags & 0xffffffef | 0x20;
      goto LAB_140a527ed;
    }
    uVar3 = 0;
  }
  return uVar3;
}

