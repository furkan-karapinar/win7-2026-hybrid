
/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

ulonglong OslInitializeLoaderBlock(uint param_1,int param_2,ulonglong ***param_3,longlong *param_4)

{
  uint *puVar1;
  uint uVar2;
  void *_Src;
  longlong lVar3;
  uint uVar4;
  uint uVar5;
  int iVar6;
  longlong lVar7;
  ulonglong uVar8;
  ulonglong *puVar9;
  undefined8 uVar10;
  ulonglong uVar11;
  ulonglong ***pppuVar12;
  ulonglong uVar13;
  ulonglong *puVar14;
  int local_res10 [2];
  ulonglong ***local_res18;
  ulonglong local_res20;
  
  lVar3 = OslLoaderBlock;
  uVar2 = OslSystemHiveHandle;
  uVar13 = (ulonglong)OslSystemHiveHandle;
  lVar7 = OslLoaderBlock + 0x10;
  *(longlong *)(OslLoaderBlock + 0x18) = lVar7;
  *(longlong *)lVar7 = lVar7;
  lVar7 = lVar3 + 0x30;
  *(longlong *)(lVar3 + 0x38) = lVar7;
  *(longlong *)lVar7 = lVar7;
  lVar7 = lVar3 + 0x40;
  *(longlong *)(lVar3 + 0x48) = lVar7;
  *(longlong *)lVar7 = lVar7;
  lVar7 = lVar3 + 0x50;
  *(longlong *)(lVar3 + 0x58) = lVar7;
  *(longlong *)lVar7 = lVar7;
  lVar7 = lVar3 + 0x60;
  *(longlong *)(lVar3 + 0x68) = lVar7;
  *(longlong *)lVar7 = lVar7;
  lVar7 = lVar3 + 0x70;
  *(longlong *)(lVar3 + 0x78) = lVar7;
  *(longlong *)lVar7 = lVar7;
  lVar7 = lVar3 + 0x20;
  *(longlong *)(lVar3 + 0x28) = lVar7;
  *(longlong *)lVar7 = lVar7;
  lVar7 = *(longlong *)(lVar3 + 0xf0) + 0xe8;
  *(longlong *)(*(longlong *)(lVar3 + 0xf0) + 0xf0) = lVar7;
  *(longlong *)lVar7 = lVar7;
  lVar7 = *(longlong *)(lVar3 + 0xf0) + 0xa90;
  *(longlong *)(*(longlong *)(lVar3 + 0xf0) + 0xa98) = lVar7;
  *(longlong *)lVar7 = lVar7;
  local_res10[0] = param_2;
  local_res18 = param_3;
  uVar8 = OslUpdateLoadOptions(lVar3,(ulonglong *)0x0,param_3,param_4);
  uVar11 = uVar8 & 0xffffffff;
  if (-1 < (int)uVar8) {
    uVar8 = uVar13;
    puVar9 = OslInitializeLoaderBlockFwDependent(param_1,uVar2,lVar3,(char *)param_4);
    uVar11 = (ulonglong)puVar9 & 0xffffffff;
    if (-1 < (int)puVar9) {
      lVar7 = *(longlong *)(lVar3 + 0xf0);
      *(undefined4 *)(lVar7 + 0xdec) = 1;
      uVar10 = OslGetSubkeyByPath(uVar2,uVar8,(longlong *)&PTR_u_Control_180167468,2,
                                  (longlong *)&local_res18);
      if (-1 < (int)uVar10) {
        OslGetDWordValue(uVar2,(longlong)local_res18,0x180140d60,(undefined4 *)(lVar7 + 0xdec));
      }
      _Src = UtlAcpiOverrideBuffer;
      *(undefined2 *)(*(longlong *)(lVar3 + 0xf0) + 4) = 2;
      uVar5 = UtlAcpiOverrideBufferSize;
      uVar8 = (ulonglong)UtlAcpiOverrideBufferSize;
      *(undefined2 *)(*(longlong *)(lVar3 + 0xf0) + 8) = 3;
      uVar10 = uRam00000001801a0658;
      lVar7 = *(longlong *)(lVar3 + 0xf0);
      *(undefined8 *)(lVar7 + 0x100) = _OslApplicationIdentifier;
      *(undefined8 *)(lVar7 + 0x108) = uVar10;
      *(undefined4 *)(*(longlong *)(lVar3 + 0xf0) + 0xb88) = 0xa000008;
      if (uVar5 != 0) {
        uVar4 = BlMmAllocatePhysicalPagesInRange
                          ((ulonglong *)&local_res18,(ulonglong)(uVar5 + 0xfff >> 0xc),-0x1fffffe4,0
                           ,0,(ulonglong *)0x0,0);
        if ((int)uVar4 < 0) {
          return (ulonglong)uVar4;
        }
        uVar11 = BlMmMapPhysicalAddressEx
                           ((ulonglong *)(*(longlong *)(lVar3 + 0xf0) + 0x78),(ulonglong)local_res18
                            ,uVar8,0,0);
        if ((int)uVar11 < 0) {
          BlMmFreePhysicalPages((ulonglong)local_res18);
          return uVar11 & 0xffffffff;
        }
        memcpy(*(void **)(*(longlong *)(lVar3 + 0xf0) + 0x78),_Src,uVar8);
        *(uint *)(*(longlong *)(lVar3 + 0xf0) + 0x80) = uVar5;
      }
      puVar9 = (ulonglong *)0x20000;
      uVar5 = BlMmAllocatePagesInRange
                        ((ulonglong *)&local_res18,0x20,-0x1fffffef,0x20000,0,(ulonglong *)0x0,0);
      pppuVar12 = local_res18;
      uVar11 = (ulonglong)uVar5;
      if (-1 < (int)uVar5) {
        memset(local_res18,0,0x1f040);
        local_res18 = (ulonglong ***)0x0;
        *(ulonglong ****)(lVar3 + 0x88) = pppuVar12 + 0x30;
        iVar6 = BlGetBootOptionInteger(DAT_18019fe58,0x25000033,&local_res20);
        if ((-1 < iVar6) && (local_res20 != 0)) {
          puVar9 = (ulonglong *)0x0;
          BlMmAllocatePhysicalPagesInRange
                    ((ulonglong *)&local_res18,
                     (local_res20 & 0xfffffffffff) * 0x100 + 0x1ff & 0xfffffffffffffe00,-0x1fffffef,
                     0,0x200,(ulonglong *)0x0,0);
          if (local_res18 != (ulonglong ***)0x0) {
            BlMmFreePhysicalPages((ulonglong)local_res18);
          }
        }
        *(undefined8 *)(*(longlong *)(lVar3 + 0xf0) + 0x9c0) = BlpTimePerformanceFrequency;
        puVar1 = (uint *)(*(longlong *)(lVar3 + 0xf0) + 0x84);
        *puVar1 = *puVar1 | 4;
        lVar7 = *(longlong *)(HiveTable + uVar13 * 8);
        uVar5 = *(uint *)(lVar7 + 0x12f8);
        if (uVar5 != 0xffffffff) {
          puVar9 = (ulonglong *)local_res10;
          uVar10 = CmpGetMemoryManagementUlong
                             (lVar7 + 0x10,(ulonglong)uVar5,(ushort *)&CmpGpuIommuSetting,
                              (undefined4 *)puVar9,'\0');
          if ((char)uVar10 != '\0') {
            *(uint *)(*(longlong *)(lVar3 + 0xf0) + 0x84) =
                 -(uint)(local_res10[0] != 0) & 0x80000000 |
                 *(uint *)(*(longlong *)(lVar3 + 0xf0) + 0x84) & 0x7fffffff;
          }
        }
        iVar6 = BlGetBootOptionBoolean(DAT_18019fe58,0x26000090,(undefined1 *)local_res10);
        if ((-1 < iVar6) && ((char)local_res10[0] != '\0')) {
          puVar1 = (uint *)(*(longlong *)(lVar3 + 0xf0) + 0x84);
          *puVar1 = *puVar1 | 0x800;
        }
        OslGetBuildStrings(uVar2,*(longlong *)(lVar3 + 0xf0));
        uVar5 = *(uint *)(*(longlong *)(HiveTable + uVar13 * 8) + 0x12f8);
        puVar14 = (ulonglong *)(ulonglong)uVar5;
        if (((uVar5 != 0xffffffff) &&
            (iVar6 = OslHiveGetSidSharingPolicy(uVar2,local_res10,uVar5), -1 < iVar6)) &&
           (local_res10[0] == 1)) {
          puVar1 = (uint *)(*(longlong *)(lVar3 + 0xf0) + 0x84);
          *puVar1 = *puVar1 | 0x40;
        }
        if (-1 < DAT_180167930) {
          puVar1 = (uint *)(*(longlong *)(lVar3 + 0xf0) + 0x84);
          *puVar1 = *puVar1 | 0x80;
        }
        OslReadXsaveRegistryValues(uVar2,lVar3);
        uVar8 = BlNumaGetNumaMemoryRanges
                          ((undefined8 *)(*(longlong *)(lVar3 + 0xf0) + 0xde0),
                           (undefined4 *)(*(longlong *)(lVar3 + 0xf0) + 0xde8),puVar14,puVar9);
        uVar11 = uVar8 & 0xffffffff;
        if (-1 < (int)uVar8) {
          pppuVar12 = (ulonglong ***)(*(longlong *)(lVar3 + 0xf0) + 0x128);
          OslHiveFindNumaData(uVar2,(longlong *)pppuVar12,
                              (longlong *)(*(longlong *)(lVar3 + 0xf0) + 0x130));
          uVar10 = OslGetSubkeyByPath(uVar2,pppuVar12,(longlong *)&PTR_u_Control_180167490,3,
                                      (longlong *)&local_res18);
          if ((-1 < (int)uVar10) &&
             (pppuVar12 = local_res18,
             uVar10 = OslGetDWordValue(uVar2,(longlong)local_res18,0x180140cd0,local_res10),
             -1 < (int)uVar10)) {
            pppuVar12 = *(ulonglong ****)(lVar3 + 0xf0);
            *(uint *)((longlong)pppuVar12 + 0x84) =
                 -(uint)(local_res10[0] != 0) & 0x2000 |
                 *(uint *)((longlong)pppuVar12 + 0x84) & 0xffffdfff;
          }
          uVar10 = OslGetSubkeyByPath(uVar2,pppuVar12,(longlong *)&PTR_u_Control_1801673f0,3,
                                      (longlong *)&local_res18);
          if ((-1 < (int)uVar10) &&
             (uVar10 = OslGetDWordValue(uVar2,(longlong)local_res18,0x180140cf8,local_res10),
             -1 < (int)uVar10)) {
            *(uint *)(*(longlong *)(lVar3 + 0xf0) + 0x84) =
                 -(uint)(local_res10[0] != 0) & 0x8000 |
                 *(uint *)(*(longlong *)(lVar3 + 0xf0) + 0x84) & 0xffff7fff;
          }
          uVar11 = 0;
        }
      }
    }
  }
  return uVar11;
}

