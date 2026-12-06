
void MiMapBBTMemory(longlong param_1)

{
  undefined8 *puVar1;
  bool bVar2;
  bool bVar3;
  int iVar4;
  longlong *plVar5;
  ulonglong uVar6;
  ulonglong uVar7;
  ulonglong *puVar8;
  longlong *plVar9;
  ulonglong uVar10;
  longlong lVar11;
  longlong lVar12;
  
  plVar9 = (longlong *)0x0;
  if (BBTPagesToReserve == (longlong *)0x0) {
    return;
  }
  plVar5 = *(longlong **)(*(longlong *)(param_1 + 0xf0) + 0xb08);
  if (plVar5 == (longlong *)0x0) {
    uVar6 = (longlong)BBTPagesToReserve + 0x1ff;
    plVar5 = (longlong *)MiObtainSystemVa(uVar6 >> 9,9);
    if (plVar5 != (longlong *)0x0) {
      puVar8 = (ulonglong *)(((ulonglong)plVar5 >> 9 & 0x7ffffffff8) - 0x98000000000);
      iVar4 = MiMakeZeroedPageTablesEx(puVar8,puVar8 + ((uVar6 & 0xfffffffffffffe00) - 1),0,9,0);
      if (iVar4 != 0) {
        uVar6 = MiMakeValidPte(puVar8,0,0xa0000004);
        for (puVar1 = *(undefined8 **)(param_1 + 0x20); puVar1 != (undefined8 *)(param_1 + 0x20);
            puVar1 = (undefined8 *)*puVar1) {
          if (*(int *)(puVar1 + 2) == 0x17) {
            lVar11 = puVar1[4];
            lVar12 = puVar1[3];
            if (BBTPagesToReserve < (longlong *)(lVar11 + (longlong)plVar9)) {
              lVar11 = (longlong)BBTPagesToReserve - (longlong)plVar9;
            }
            plVar9 = (longlong *)((longlong)plVar9 + lVar11);
            uVar10 = uVar6;
            do {
              uVar6 = uVar10 ^ (lVar12 << 0xc ^ uVar10) & 0xfffffffff000;
              iVar4 = MiPteInShadowRange(puVar8);
              uVar7 = uVar6;
              if (iVar4 == 0) {
                bVar2 = false;
              }
              else {
                iVar4 = MiPteHasShadow();
                if (iVar4 == 0) {
                  bVar2 = false;
                  uVar10 = uVar6;
                  bVar3 = false;
                  if ((*(uint *)(*(longlong *)((longlong)SystemReserved1[0xf] + 0xb8) + 0x87c) &
                      0x1000) != 0) goto LAB_140a85015;
                }
                else {
                  bVar2 = true;
                  bVar3 = bVar2;
                  if (DAT_140c4de89 == '\0') {
LAB_140a85015:
                    bVar2 = bVar3;
                    if ((uVar10 & 1) != 0) {
                      uVar7 = uVar6 | 0x8000000000000000;
                    }
                  }
                }
              }
              *puVar8 = uVar7;
              if (bVar2) {
                MiWritePteShadow(puVar8,uVar7);
              }
              puVar8 = puVar8 + 1;
              lVar12 = lVar12 + 1;
              lVar11 = lVar11 + -1;
              uVar10 = uVar6;
            } while (lVar11 != 0);
            if (plVar9 == BBTPagesToReserve) break;
          }
        }
        if (plVar9 < BBTPagesToReserve) {
          BBTPagesToReserve = plVar9;
        }
        goto LAB_140a8509b;
      }
      MiReturnSystemVa(plVar5,(longlong)(puVar8 + ((uVar6 & 0xfffffffffffffe00) - 1)) * 0x2000000 +
                              0x10000000 >> 0x10,9);
      plVar5 = plVar9;
    }
    BBTPagesToReserve = (longlong *)0x0;
    BBTBuffer = plVar5;
  }
  else {
    plVar9 = (longlong *)((longlong)BBTPagesToReserve + 0x1ffU & 0xfffffffffffffe00);
LAB_140a8509b:
    KeZeroPages(plVar5,(longlong)plVar9 << 0xc);
    *plVar5 = (longlong)plVar9 << 0xc;
    BBTBuffer = plVar5;
  }
  return;
}

