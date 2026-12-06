
/* WARNING: Function: __security_check_cookie replaced with injection: security_check_cookie */

undefined8 MiInitializeDriverImages(undefined8 param_1)

{
  ushort *puVar1;
  ushort uVar2;
  uint uVar3;
  code *pcVar4;
  short sVar5;
  int iVar6;
  undefined8 uVar7;
  undefined8 *puVar8;
  ulonglong *puVar9;
  longlong lVar10;
  ulonglong uVar11;
  undefined1 *puVar12;
  undefined1 *puVar13;
  uint *puVar14;
  ushort *puVar15;
  ushort *puVar16;
  ulonglong uVar17;
  undefined1 auStack_a8 [8];
  undefined1 auStack_a0 [24];
  undefined4 local_88;
  ulonglong local_78 [8];
  ulonglong local_38;
  
  uVar11 = DAT_140c4fa08;
  puVar13 = auStack_a8;
  local_38 = __security_cookie ^ (ulonglong)auStack_a8;
  uVar7 = MiSystemVaToDynamicBitmap(0xc);
  iVar6 = MiBuildDynamicRegion(uVar7,uVar11,0x8000000000);
  puVar12 = auStack_a8;
  if (iVar6 != 0) {
    uVar17 = uVar11 + 0x7fffffffff;
    puVar9 = local_78 + 1;
    lVar10 = 4;
    do {
      uVar11 = (uVar11 >> 9 & 0x7ffffffff8) - 0x98000000000;
      uVar17 = (uVar17 >> 9 & 0x7ffffffff8) - 0x98000000000;
      puVar9[-1] = uVar11;
      *puVar9 = uVar17;
      puVar9 = puVar9 + 2;
      lVar10 = lVar10 + -1;
    } while (lVar10 != 0);
    local_88 = 3;
    MxMarkActiveDriverBits(&DAT_140c4df60,uVar11,uVar17,local_78);
    puVar14 = (uint *)((DAT_140c4df68 >> 9 & 0x7ffffffff8) - 0x98000000000);
    uVar17 = 0;
    uVar11 = DAT_140c4df68;
    if (DAT_140c4df60 != 0) {
      do {
        if ((*puVar14 >> 0xb & 1) == 0) {
          iVar6 = MiSplitBitmapPages(5,uVar11);
          puVar12 = auStack_a8;
          if (iVar6 == 0) goto LAB_140a4d36e;
          RtlClearBitsEx(&DAT_140c4df60,uVar17,0x8000);
        }
        puVar14 = puVar14 + 2;
        uVar17 = uVar17 + 0x8000;
        uVar11 = uVar11 + 0x1000;
      } while (uVar17 < DAT_140c4df60);
    }
    DAT_140c4df60 = uVar17;
    uVar7 = MiSystemVaToDynamicBitmap(0xb,DAT_140c4cc28);
    iVar6 = MiBuildDynamicRegion(uVar7);
    puVar12 = auStack_a8;
    if (iVar6 != 0) {
      DAT_140c4cb70 = 0xffffffffffffffff;
      DAT_140c4cba8 = 0;
      DAT_140c4cb80 = &DAT_140c4cb78;
      DAT_140c4cb78 = &DAT_140c4cb78;
      puVar12 = auStack_a8;
      if (MmLargePageDriverBufferLength != 0xffffffff) {
        puVar1 = (ushort *)
                 ((longlong)&MmLargePageDriverBuffer +
                 ((ulonglong)MmLargePageDriverBufferLength - 2 & 0xfffffffffffffffe));
        for (puVar16 = &MmLargePageDriverBuffer; puVar12 = auStack_a8, puVar16 < puVar1;
            puVar16 = puVar16 + 1) {
          uVar2 = *puVar16;
          if (((0x20 < uVar2) || ((0x100002601U >> ((ulonglong)uVar2 & 0x3f) & 1) == 0)) &&
             (uVar2 != 0x3000)) {
            if (uVar2 != 0x2a) {
              puVar15 = puVar16;
              if (puVar16 < puVar1) {
                while( true ) {
                  uVar2 = *puVar15;
                  if ((uVar2 < 0x21) && ((0x100002601U >> ((ulonglong)uVar2 & 0x3f) & 1) != 0))
                  break;
                  if ((uVar2 == 0x3000) || (puVar15 = puVar15 + 1, puVar1 <= puVar15)) break;
                }
              }
              puVar8 = (undefined8 *)MiAllocatePool(0x40,0x20,0x704c6d4d);
              puVar12 = auStack_a8;
              if (puVar8 == (undefined8 *)0x0) break;
              sVar5 = (short)((longlong)puVar15 - (longlong)puVar16 >> 1) * 2;
              puVar8[3] = puVar16;
              *(short *)(puVar8 + 2) = sVar5;
              *(short *)((longlong)puVar8 + 0x12) = sVar5;
              if ((undefined8 **)*DAT_140c4cb80 == &DAT_140c4cb78) {
                *puVar8 = &DAT_140c4cb78;
                puVar8[1] = DAT_140c4cb80;
                *DAT_140c4cb80 = puVar8;
                puVar16 = puVar15;
                DAT_140c4cb80 = puVar8;
                goto LAB_140a82e53;
              }
              pcVar4 = (code *)swi(0x29);
              (*pcVar4)(3);
              puVar13 = auStack_a0;
            }
            DAT_140c4cb69 = 1;
            puVar12 = puVar13;
            break;
          }
LAB_140a82e53:
        }
      }
      DAT_140c4cbe0 = 0;
      *(undefined8 *)(puVar12 + -8) = 0x140a4d2e2;
      iVar6 = MiInitializeBootLoadedDriverPfns(param_1);
      if (iVar6 != 0) {
        *(undefined8 *)(puVar12 + -8) = 0x140a4d2f2;
        iVar6 = MiInitializeDriverPtes(param_1);
        if (iVar6 != 0) {
          lVar10 = *(longlong *)(DAT_140c4cb98 + 0x30);
          uVar3 = *(uint *)(DAT_140c4cb98 + 0x40);
          *(undefined8 *)(puVar12 + -8) = 0x140a4d30c;
          MiFreeKernelPadSections(lVar10,(ulonglong)uVar3 + lVar10);
          *(undefined8 *)(puVar12 + -8) = 0x140a4d314;
          iVar6 = MiReloadBootLoadedDrivers(param_1);
          if (iVar6 != 0) {
            *(undefined8 *)(puVar12 + -8) = 0x140a4d31d;
            iVar6 = MiCreateInitialSystemWsles();
            if (iVar6 != 0) {
              *(undefined8 *)(puVar12 + -8) = 0x140a4d329;
              VfInitBootDriversLoaded(param_1);
              uVar7 = 1;
              DAT_140c4cb90 = &DAT_140c4cb88;
              DAT_140c4cb88 = &DAT_140c4cb88;
              goto LAB_140a4d343;
            }
          }
        }
      }
    }
  }
LAB_140a4d36e:
  uVar7 = 0;
LAB_140a4d343:
  *(undefined8 *)(puVar12 + -8) = 0x140a4d350;
  return uVar7;
}

