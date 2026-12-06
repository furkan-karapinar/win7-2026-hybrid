
/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

ulonglong OslInitializeLoaderBlock
                    (uint param_1,undefined8 *param_2,ulonglong *param_3,char *param_4)

{
  ulonglong *puVar1;
  uint uVar2;
  uint extraout_EAX;
  ulonglong *_Dst;
  ulonglong uVar3;
  ulonglong *puVar4;
  int *piVar5;
  ulonglong uVar6;
  longlong *plVar7;
  ulonglong *puVar8;
  ulonglong *puVar9;
  ulonglong *puVar10;
  undefined8 uVar11;
  ulonglong *local_res10;
  ulonglong *local_res18 [2];
  longlong local_98;
  int local_8c;
  int local_88 [2];
  undefined4 local_80;
  undefined4 local_78;
  
  puVar8 = (ulonglong *)0x0;
  *param_2 = 0;
  _Dst = BlMmAllocateHeap(0xf0,param_2,param_3,(longlong)param_4);
  if (_Dst == (ulonglong *)0x0) {
    return 0xc0000017;
  }
  puVar10 = (ulonglong *)0xf0;
  plVar7 = (longlong *)0x0;
  memset(_Dst,0,0xf0);
  *(undefined4 *)_Dst = 6;
  *(undefined4 *)((longlong)_Dst + 4) = 1;
  *(undefined4 *)(_Dst + 1) = 0xf0;
  if (OslLoadOptions == (ulonglong *)0x0) {
    puVar4 = BlMmAllocateHeap(1,plVar7,puVar10,(longlong)param_4);
    _Dst[0x13] = (ulonglong)puVar4;
    if (puVar4 != (ulonglong *)0x0) {
      *(undefined1 *)puVar4 = 0;
      goto LAB_004039f6;
    }
  }
  else {
    _strupr((char *)OslLoadOptions);
    uVar6 = 0xffffffffffffffff;
    puVar10 = OslLoadOptions;
    do {
      if (uVar6 == 0) break;
      uVar6 = uVar6 - 1;
      uVar3 = *puVar10;
      puVar10 = (ulonglong *)((longlong)puVar10 + 1);
    } while ((char)uVar3 != '\0');
    puVar10 = puVar8;
    puVar4 = OslLoadOptions;
    puVar9 = puVar8;
    if (~uVar6 != 1) {
      do {
        if (*(char *)((longlong)puVar10 + (longlong)puVar4) == '/') {
          *(char *)((longlong)puVar10 + (longlong)puVar4) = ' ';
          puVar4 = OslLoadOptions;
        }
        puVar9 = (ulonglong *)(ulonglong)((int)puVar9 + 1);
        puVar10 = (ulonglong *)((longlong)puVar10 + 1);
      } while (puVar9 < (ulonglong *)(~uVar6 - 1));
    }
    _Dst[0x13] = (ulonglong)puVar4;
LAB_004039f6:
    uVar11 = 0;
    local_res18[0] = (ulonglong *)0x0;
    memset(local_88,0,0x48);
    plVar7 = &local_98;
    puVar10 = (ulonglong *)CONCAT71((int7)((ulonglong)uVar11 >> 8),1);
    local_88[0] = 0;
    local_80 = 0x48;
    local_78 = 0;
    local_98 = 0;
    local_8c = 0;
    uVar6 = BlDeviceEnumerateDeviceClass(local_88,(longlong)plVar7);
    uVar3 = uVar6 & 0xffffffff;
    puVar4 = puVar8;
    if (-1 < (int)uVar6) {
      plVar7 = &local_98;
      uVar3 = OslpBuildSystemNode(local_res18,plVar7);
      if (-1 < (int)uVar3) {
        param_4 = "ISA";
        plVar7 = (longlong *)0xc;
        puVar10 = (ulonglong *)0xffffffff;
        uVar3 = OslpInitializeControllerNode(3,0xc,(ulonglong *)0xffffffff,"ISA",4,&local_res10);
        puVar4 = local_res18[0];
        puVar9 = local_res10;
        if (-1 < (int)uVar3) {
          plVar7 = &local_98;
          *local_res10 = (ulonglong)local_res18[0];
          local_res18[0][1] = (ulonglong)local_res10;
          uVar2 = OslpBuildDiskControllerTree(&local_res10,plVar7);
          puVar1 = local_res10;
          uVar3 = (ulonglong)uVar2;
          if (-1 < (int)uVar2) {
            *local_res10 = (ulonglong)puVar9;
            puVar9[1] = (ulonglong)local_res10;
            uVar6 = OslpBuildKeyboardControllerNode(&local_res10);
            uVar3 = uVar6 & 0xffffffff;
            if (-1 < (int)uVar6) {
              *local_res10 = *puVar1;
              puVar1[2] = (ulonglong)local_res10;
              uVar6 = OslpBuildAcpiBiosNode(&local_res10);
              uVar3 = uVar6 & 0xffffffff;
              if (-1 < (int)uVar6) {
                *local_res10 = *puVar9;
                puVar9[2] = (ulonglong)local_res10;
                _Dst[0xe] = (ulonglong)puVar4;
              }
            }
          }
          goto LAB_00403b38;
        }
      }
      uVar3 = uVar3 & 0xffffffff;
      puVar4 = local_res18[0];
    }
LAB_00403b38:
    if (local_8c != 0) {
      BlMmFreeHeap(local_98,plVar7,puVar10,param_4);
    }
    if (((int)uVar3 < 0) &&
       (OslpCleanupControllerNode((longlong *)puVar4,plVar7,puVar10,param_4), (int)uVar3 < 0))
    goto LAB_004038e6;
    puVar8 = (ulonglong *)OslpInitializeDevicePathInformation((longlong)_Dst);
    uVar2 = (uint)puVar8;
    uVar3 = (ulonglong)extraout_EAX;
    if ((int)extraout_EAX < (int)uVar2) goto LAB_004038e6;
    puVar4 = _Dst + 2;
    *puVar4 = (ulonglong)puVar4;
    _Dst[3] = (ulonglong)puVar4;
    puVar4 = _Dst + 6;
    *puVar4 = (ulonglong)puVar4;
    _Dst[7] = (ulonglong)puVar4;
    puVar4 = _Dst + 4;
    *puVar4 = (ulonglong)puVar4;
    _Dst[5] = (ulonglong)puVar4;
    puVar4 = BlMmAllocateHeap(0x148,plVar7,puVar10,(longlong)param_4);
    _Dst[0x17] = (ulonglong)puVar4;
    if (puVar4 != puVar8) {
      memset(puVar4,0,0x148);
      *(undefined4 *)_Dst[0x17] = 0x148;
      *(undefined2 *)(_Dst[0x17] + 4) = 2;
      *(undefined2 *)(_Dst[0x17] + 8) = 3;
      *(short *)(_Dst[0x17] + 10) = (short)puVar8;
      *(uint *)(_Dst[0x17] + 0xc) = uVar2;
      *(uint *)(_Dst[0x17] + 0x10) = uVar2;
      uVar11 = uRam00000000004b6a4c;
      if ((BlpApplicationEntry & 1) == 0) {
        uVar6 = _Dst[0x17];
        *(undefined8 *)(uVar6 + 0xa0) = _DAT_004b6a44;
        *(undefined8 *)(uVar6 + 0xa8) = uVar11;
      }
      *(ulonglong *)(_Dst[0x17] + 0x68) = _Dst[0x17] + 0x60;
      *(undefined8 *)(_Dst[0x17] + 0x60) = *(undefined8 *)(_Dst[0x17] + 0x68);
      puVar10 = (ulonglong *)(_Dst[0x17] + 0x28);
      OslpLoadCrashDump(param_1,(undefined8 *)(_Dst[0x17] + 0xb8),puVar10);
      OslpCopySmBiosTable((undefined8 *)(_Dst[0x17] + 0x40));
      plVar7 = (longlong *)(_Dst[0x17] + 0x38);
      OslpCopyEmsSettings(*(longlong *)(_Dst[0x17] + 0x40),plVar7,puVar10,(longlong)param_4);
      uVar6 = OslpInitializeNetworkLoaderBlock(&local_res10,plVar7,puVar10,(longlong)param_4);
      uVar3 = uVar6 & 0xffffffff;
      if ((int)uVar6 < (int)uVar2) goto LAB_004038e6;
      *(ulonglong **)(_Dst[0x17] + 0x58) = local_res10;
      puVar4 = BlMmAllocateHeap(0x10,plVar7,puVar10,(longlong)param_4);
      *(ulonglong **)(_Dst[0x17] + 0x80) = puVar4;
      puVar4 = *(ulonglong **)(_Dst[0x17] + 0x80);
      if (puVar4 != puVar8) {
        *puVar4 = 0;
        puVar4[1] = 0;
        *(ulonglong *)(_Dst[0x17] + 0x90) = _Dst[0x17] + 0x88;
        *(undefined8 *)(_Dst[0x17] + 0x88) = *(undefined8 *)(_Dst[0x17] + 0x90);
        if (ResumeContext != puVar8) {
          uVar6 = (ulonglong)(uint)ResumeContext[1];
          puVar4 = puVar8;
          if (uVar2 < (uint)ResumeContext[1]) {
            piVar5 = (int *)((longlong)ResumeContext + 0x3c);
            uVar3 = uVar6;
            do {
              if ((*piVar5 == -0xffffffc) || (*piVar5 == -0xffffffb)) {
                puVar4 = (ulonglong *)((longlong)puVar4 + *(longlong *)(piVar5 + -3));
              }
              piVar5 = piVar5 + 0xc;
              uVar3 = uVar3 - 1;
              uVar6 = 0;
            } while (uVar3 != 0);
          }
          *(int *)(_Dst[0x17] + 0xb0) = (int)puVar4 + 0xc00;
          puVar4 = puVar8;
          local_res10 = puVar8;
          if (((DAT_004b2070 & 1) != 0) &&
             (uVar6 = ResFwGetContext(&local_res10,uVar6,puVar10,(ulonglong *)param_4),
             puVar4 = local_res10, (int)uVar6 < (int)uVar2)) {
            puVar4 = puVar8;
          }
          *(ulonglong **)(_Dst[0x17] + 0xc0) = puVar4;
          *(ulonglong *)(_Dst[0x17] + 0xe0) = _Dst[0x17] + 0xd8;
          *(undefined8 *)(_Dst[0x17] + 0xd8) = *(undefined8 *)(_Dst[0x17] + 0xe0);
          OslpGatherTpmBootEntropy((longlong *)(_Dst[0x17] + 0xf8));
          *(undefined8 *)(_Dst[0x17] + 0x140) = BlpTimePerformanceFrequency;
          uVar6 = _Dst[0x17];
          *param_2 = _Dst;
          *(uint *)(uVar6 + 0x7c) = *(uint *)(uVar6 + 0x7c) | 4;
          return (ulonglong)puVar8 & 0xffffffff;
        }
        uVar3 = 0xc0000001;
        goto LAB_004038e6;
      }
    }
  }
  uVar3 = 0xc0000017;
LAB_004038e6:
  if ((ulonglong *)_Dst[0x17] != puVar8) {
    puVar4 = (ulonglong *)((ulonglong *)_Dst[0x17])[0x10];
    if (puVar4 != puVar8) {
      BlMmFreeHeap((longlong)puVar4,plVar7,puVar10,param_4);
      plVar7 = (longlong *)_Dst[0x17];
      plVar7[0x10] = (longlong)puVar8;
    }
    if (*(ulonglong **)(_Dst[0x17] + 0x58) != puVar8) {
      BlMmFreeHeap((longlong)*(ulonglong **)(_Dst[0x17] + 0x58),plVar7,puVar10,param_4);
      plVar7 = (longlong *)_Dst[0x17];
      plVar7[0xb] = (longlong)puVar8;
    }
    if (*(ulonglong **)(_Dst[0x17] + 0x28) != puVar8) {
      BlMmFreeHeap((longlong)*(ulonglong **)(_Dst[0x17] + 0x28),plVar7,puVar10,param_4);
      plVar7 = (longlong *)_Dst[0x17];
      plVar7[5] = (longlong)puVar8;
    }
    if (*(ulonglong **)(_Dst[0x17] + 0xb8) != puVar8) {
      BlMmFreeHeap((longlong)*(ulonglong **)(_Dst[0x17] + 0xb8),plVar7,puVar10,param_4);
      plVar7 = (longlong *)_Dst[0x17];
      plVar7[0x17] = (longlong)puVar8;
    }
    if (*(ulonglong **)(_Dst[0x17] + 0x40) != puVar8) {
      BlMmFreeHeap((longlong)*(ulonglong **)(_Dst[0x17] + 0x40),plVar7,puVar10,param_4);
      plVar7 = (longlong *)_Dst[0x17];
      plVar7[8] = (longlong)puVar8;
    }
    BlMmFreeHeap(_Dst[0x17],plVar7,puVar10,param_4);
    _Dst[0x17] = (ulonglong)puVar8;
  }
  puVar4 = (ulonglong *)_Dst[0x13];
  if ((puVar4 != puVar8) && (puVar4 != OslLoadOptions)) {
    BlMmFreeHeap((longlong)puVar4,plVar7,puVar10,param_4);
    _Dst[0x13] = (ulonglong)puVar8;
  }
  BlMmFreeHeap((longlong)_Dst,plVar7,puVar10,param_4);
  return uVar3;
}

