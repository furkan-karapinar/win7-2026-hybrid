
undefined8 MiCreateEnclaveRegions(longlong param_1)

{
  void *pvVar1;
  longlong *plVar2;
  byte bVar3;
  int iVar4;
  undefined8 uVar5;
  longlong lVar6;
  longlong *plVar7;
  longlong lVar8;
  undefined8 *puVar9;
  uint uVar10;
  undefined8 uVar11;
  ulonglong uVar12;
  longlong lVar13;
  byte bVar14;
  ulonglong in_CR8;
  
  lVar6 = 0;
  DAT_140c4ed30 = &DAT_140c4ed28;
  DAT_140c4ed28 = &DAT_140c4ed28;
  DAT_140c4ed38 = 0;
  ExInitializePushLock(&DAT_140c4ed40);
  uVar5 = MiSwizzleInvalidPte(0x80);
  for (puVar9 = *(undefined8 **)(param_1 + 0x20); puVar9 != (undefined8 *)(param_1 + 0x20);
      puVar9 = (undefined8 *)*puVar9) {
    if ((*(int *)(puVar9 + 2) - 0x21U & 0xfffffffd) == 0) {
      uVar12 = puVar9[3];
      lVar13 = puVar9[4];
      if ((lVar6 == 0) || (uVar12 != *(longlong *)(lVar6 + 0x18) + *(longlong *)(lVar6 + 0x20))) {
        lVar6 = MiAllocatePool(0x40,0x28,0x52456d4d);
        if (lVar6 == 0) goto LAB_140a84e7c;
        *(ulonglong *)(lVar6 + 0x18) = uVar12;
        uVar11 = 0;
        *(longlong *)(lVar6 + 0x20) = lVar13;
        plVar2 = DAT_140c4ed00;
        plVar7 = DAT_140c4ed00;
        if (DAT_140c4ed00 != (longlong *)0x0) {
          do {
            while (plVar7 = plVar2, uVar12 < (ulonglong)plVar7[3]) {
              plVar2 = (longlong *)*plVar7;
              if ((longlong *)*plVar7 == (longlong *)0x0) goto LAB_140a84d1b;
            }
            plVar2 = (longlong *)plVar7[1];
          } while ((longlong *)plVar7[1] != (longlong *)0x0);
          uVar11 = 1;
        }
LAB_140a84d1b:
        RtlAvlInsertNodeEx(&DAT_140c4ed00,plVar7,uVar11,lVar6);
      }
      else {
        *(longlong *)(lVar6 + 0x20) = *(longlong *)(lVar6 + 0x20) + lVar13;
      }
      MiUpdateLargePageBitMap(&MiSystemPartition,uVar12,lVar13,0,0);
      lVar8 = uVar12 * 0x30 + -0x58000000000;
      for (; lVar13 != 0; lVar13 = lVar13 + -1) {
        bVar14 = (byte)in_CR8;
        bVar3 = MiLockPageInline(lVar8);
        in_CR8 = (ulonglong)bVar3;
        *(ulonglong *)(lVar8 + 0x18) = *(ulonglong *)(lVar8 + 0x18) & 0x8000000000000000;
        *(undefined2 *)(lVar8 + 0x20) = 0;
        *(undefined8 *)(lVar8 + 0x10) = uVar5;
        *(ulonglong *)(lVar8 + 0x28) =
             *(ulonglong *)(lVar8 + 0x28) & 0x9fffffffffffffff | 0x1000000000000000;
        if (*(int *)(puVar9 + 2) == 0x21) {
          MiInsertPageInFreeOrZeroedList(uVar12);
        }
        else {
          MiInitializeMdlPfn(lVar8);
        }
        LOCK();
        *(ulonglong *)(lVar8 + 0x18) = *(ulonglong *)(lVar8 + 0x18) & 0x7fffffffffffffff;
        pvVar1 = FiberData;
        UNLOCK();
        if (((((KiIrqlFlags != 0) && ((KiIrqlFlags & 1) != 0)) && (bVar14 < 0x10)) &&
            ((bVar3 < 0x10 && (1 < bVar14)))) &&
           (uVar10 = *(uint *)(*(longlong *)((longlong)FiberData + 0x84b8) + 0x14) &
                     ~((uint)(-1L << (bVar3 + 1 & 0x3f)) & 0xffff),
           *(uint *)(*(longlong *)((longlong)FiberData + 0x84b8) + 0x14) = uVar10, uVar10 == 0)) {
          KiRemoveSystemWorkPriorityKick(pvVar1);
        }
        lVar8 = lVar8 + 0x30;
        uVar12 = uVar12 + 1;
      }
      DAT_140c4ee38 = DAT_140c4ee38 - puVar9[4];
    }
  }
  if ((DAT_140c4ed00 == (longlong *)0x0) || (iVar4 = MiInitializeEnclaveMetadataPage(), iVar4 != 0))
  {
    uVar5 = 1;
  }
  else {
LAB_140a84e7c:
    uVar5 = 0;
  }
  return uVar5;
}

