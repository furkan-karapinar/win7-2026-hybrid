
ulonglong entry(longlong *param_1,undefined8 param_2,undefined8 param_3,
               undefined8 ***********param_4)

{
  ulonglong uVar1;
  undefined8 ***********pppppppppppuVar2;
  int **ppiVar3;
  undefined4 *puVar4;
  undefined *puVar5;
  uint local_res8 [2];
  undefined4 local_58;
  undefined4 local_54;
  undefined4 local_50;
  undefined4 local_4c;
  undefined4 local_48;
  undefined8 local_40;
  undefined4 local_38;
  undefined8 local_30;
  undefined4 local_20;
  undefined4 local_10;
  
  local_48 = 0;
  local_40 = 0;
  local_38 = 0;
  puVar4 = (undefined4 *)((ulonglong)*(uint *)((longlong)param_1 + 0x34) + (longlong)param_1);
  puVar5 = (undefined *)0x28;
  *puVar4 = 1;
  local_58 = 0x14;
  local_54 = 1;
  local_50 = 0x400;
  local_4c = 0x200000;
  memcpy(&local_30,&local_58,0x28);
  ppiVar3 = (int **)&local_30;
  local_30._4_4_ = 1;
  local_20 = 0x20000;
  local_10 = 0x400;
  uVar1 = BlInitializeLibrary(param_1,ppiVar3,puVar5,(short **)param_4);
  if ((int)uVar1 < 0) {
    puVar4[1] = (int)uVar1;
  }
  else {
    pppppppppppuVar2 = OslpMain((undefined8 ***********)local_res8,ppiVar3,puVar5,param_4);
    puVar4[2] = local_res8[0];
    uVar1 = (ulonglong)pppppppppppuVar2 & 0xffffffff;
    puVar4[1] = (int)pppppppppppuVar2;
    BlDestroyLibrary((ulonglong)local_res8[0],ppiVar3,puVar5,(undefined1 **)param_4);
  }
  return uVar1;
}

