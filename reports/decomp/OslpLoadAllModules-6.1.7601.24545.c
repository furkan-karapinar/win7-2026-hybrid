
uint OslpLoadAllModules(longlong param_1,wchar_t **param_2,wchar_t **param_3,wchar_t **param_4)

{
  ushort uVar1;
  ushort uVar2;
  longlong *plVar3;
  longlong lVar4;
  ushort uVar5;
  uint uVar6;
  char cVar7;
  int iVar8;
  undefined8 uVar9;
  ulonglong uVar10;
  undefined8 *puVar11;
  uint uVar12;
  wchar_t *pwVar13;
  uint uVar14;
  wchar_t **ppwVar15;
  short *psVar16;
  wchar_t **ppwVar17;
  wchar_t *pwVar18;
  undefined8 uVar19;
  uint uVar20;
  wchar_t **ppwVar21;
  wchar_t **ppwVar22;
  wchar_t **ppwVar23;
  undefined8 local_res10;
  ulonglong in_stack_fffffffffffffec8;
  ulonglong uVar24;
  wchar_t **local_e0;
  undefined8 local_d8;
  wchar_t *local_d0;
  undefined8 local_c8;
  wchar_t **local_c0;
  wchar_t *local_b8;
  undefined8 local_b0;
  wchar_t **local_a8;
  uint local_a0;
  undefined4 uStack_9c;
  wchar_t *local_98 [2];
  ushort local_88;
  short local_86;
  wchar_t **local_80;
  undefined1 *local_78;
  undefined4 local_70 [4];
  wchar_t *local_60 [2];
  wchar_t **local_50;
  
  uVar12 = (uint)param_4;
  uVar1 = *(ushort *)param_2;
  ppwVar23 = (wchar_t **)0x0;
  uVar20 = 0;
  pwVar13 = L"hal.dll";
  local_b8._0_4_ = 0;
  local_78 = (undefined1 *)0x0;
  ppwVar21 = (wchar_t **)0x0;
  local_e0 = (wchar_t **)0x0;
  local_res10._0_4_ = (uint)local_res10 & 0xffffff00;
  local_a8 = (wchar_t **)0x0;
  local_b0 = local_b0 & 0xffffffff00000000;
  local_c0 = (wchar_t **)0x0;
  local_c8 = local_c8 & 0xffffffff00000000;
  local_80 = (wchar_t **)0x0;
  local_86 = 0;
  local_88 = 0;
  ppwVar15 = param_3;
  pwVar18 = (wchar_t *)param_4;
  uVar9 = BlAppendUnicodeToString
                    ((ushort *)&local_c8,L"hal.dll",(ulonglong *)param_3,(longlong)param_4);
  ppwVar17 = ppwVar23;
  if ((char)uVar9 == '\0') {
LAB_00401ebb:
    uVar14 = 0xc0000017;
    goto LAB_00402027;
  }
  pwVar13 = (wchar_t *)0x43495041;
  puVar11 = BlUtlGetAcpiTable((longlong *)local_98,0x43495041);
  uVar14 = (uint)puVar11;
  if (-1 < (int)(uint)puVar11) {
    pwVar13 = L"ntoskrnl.exe";
    uVar9 = BlAppendUnicodeToString
                      ((ushort *)&local_b0,L"ntoskrnl.exe",(ulonglong *)ppwVar15,(longlong)pwVar18);
    ppwVar17 = local_a8;
    uVar14 = uVar20;
    if ((char)uVar9 == '\0') goto LAB_00401ebb;
  }
  ppwVar22 = ppwVar21;
  if ((int)uVar14 < 0) goto LAB_004022c8;
  ppwVar15 = (wchar_t **)&local_d8;
  uVar9 = 0x22000011;
  iVar8 = BlGetBootOptionString(DAT_004b6a58,0x22000011,(ulonglong *)ppwVar15,(longlong)pwVar18);
  if (iVar8 < 0) {
LAB_00401f99:
    ppwVar15 = (wchar_t **)&local_d8;
    pwVar13 = (wchar_t *)0x22000012;
    iVar8 = BlGetBootOptionString(DAT_004b6a58,0x22000012,(ulonglong *)ppwVar15,(longlong)pwVar18);
    uVar14 = uVar20;
    if (-1 < iVar8) {
      if (local_c0 != (wchar_t **)0x0) {
        BlMmFreeHeap((longlong)local_c0,pwVar13,ppwVar15,pwVar18);
        local_c8 = 0;
      }
      pwVar13 = (wchar_t *)CONCAT44(local_d8._4_4_,(uint)local_d8);
      local_c0 = (wchar_t **)0x0;
      local_c8 = local_c8 & 0xffffffff00000000;
      uVar9 = BlAppendUnicodeToString
                        ((ushort *)&local_c8,pwVar13,(ulonglong *)ppwVar15,(longlong)pwVar18);
      BlMmFreeHeap(CONCAT44(local_d8._4_4_,(uint)local_d8),pwVar13,ppwVar15,pwVar18);
      if ((char)uVar9 == '\0') goto LAB_00401f92;
    }
LAB_00402027:
    ppwVar22 = ppwVar23;
    if ((int)uVar14 < 0) goto LAB_004022c8;
    uVar10 = OslArchDetectUpdateLibrary(&local_88,pwVar13,ppwVar15,(longlong)pwVar18);
    uVar14 = (uint)uVar10;
    if ((uint)uVar10 == 0xc00000bb) {
      local_res10._0_4_ = CONCAT31(local_res10._1_3_,1);
      uVar14 = uVar20;
    }
    if ((int)uVar14 < 0) goto LAB_004022c8;
    pwVar13 = L"system32\\";
    uVar9 = BlAppendUnicodeToString
                      ((ushort *)param_2,L"system32\\",(ulonglong *)ppwVar15,(longlong)pwVar18);
    if ((char)uVar9 != '\0') {
      uVar2 = *(ushort *)param_2;
      pwVar13 = (wchar_t *)ppwVar17;
      uVar9 = BlAppendUnicodeToString
                        ((ushort *)param_2,(short *)ppwVar17,(ulonglong *)ppwVar15,(longlong)pwVar18
                        );
      if ((char)uVar9 != '\0') {
        ppwVar23 = (wchar_t **)&local_a0;
        uVar20 = (uint)param_3;
        uVar10 = BlImgGetPEImageSize(uVar20,param_2[1],(uint *)ppwVar23,(byte *)pwVar18);
        uVar14 = (uint)uVar10;
        ppwVar15 = (wchar_t **)(longlong)(int)uVar14;
        if ((int)uVar14 < 0) {
          pwVar13 = param_2[1];
          pwVar18 = (wchar_t *)0x0;
          OslFatalErrorEx(6,pwVar13,(wchar_t *)ppwVar15,(wchar_t *)0x0);
          ppwVar22 = ppwVar21;
          goto LAB_004022c8;
        }
        uVar5 = uVar2 >> 1;
        param_2[1][uVar5] = L'\0';
        *(ushort *)param_2 = uVar2;
        pwVar13 = (wchar_t *)local_c0;
        uVar9 = BlAppendUnicodeToString
                          ((ushort *)param_2,(short *)local_c0,(ulonglong *)ppwVar23,
                           (longlong)pwVar18);
        ppwVar15 = ppwVar23;
        if ((char)uVar9 != '\0') {
          uVar10 = BlImgGetPEImageSize(uVar20,param_2[1],(uint *)&local_d8,(byte *)pwVar18);
          uVar6 = (uint)local_d8;
          uVar14 = (uint)uVar10;
          if ((int)uVar14 < 0) {
LAB_00402114:
            ppwVar15 = (wchar_t **)(longlong)(int)uVar14;
            uVar12 = 7;
LAB_0040211c:
            pwVar13 = param_2[1];
LAB_00402123:
            pwVar18 = (wchar_t *)0x0;
            OslFatalErrorEx(uVar12,pwVar13,(wchar_t *)ppwVar15,(wchar_t *)0x0);
            ppwVar22 = local_e0;
            goto LAB_004022c8;
          }
          pwVar18 = (wchar_t *)&DAT_00030000;
          param_2[1][uVar5] = L'\0';
          ppwVar15 = (wchar_t **)0xe0000012;
          *(ushort *)param_2 = uVar2;
          uVar10 = BlImgAllocateImageBuffer
                             ((ulonglong *)&local_e0,
                              (ulonglong)(uint)local_d8 + 0x21000 + (ulonglong)local_a0,0xe0000012,
                              0x30000,in_stack_fffffffffffffec8 & 0xffffffff00000000,0);
          pwVar13 = (wchar_t *)0x0;
          uVar14 = (uint)uVar10;
          ppwVar22 = local_e0;
          if ((int)uVar14 < 0) goto LAB_004022c8;
          BlArchCpuId(0,0,local_70);
          uVar10 = rdtsc();
          ppwVar15 = local_98;
          BlArchCpuId(0,0,(undefined4 *)ppwVar15);
          uVar24 = rdtsc();
          uVar14 = ((uint)((uVar10 & 0xffffffff) >> 4) & 0x1f) * 0x1000;
          if ((uVar24 & 0x10) == 0) {
            psVar16 = (short *)((ulonglong)uVar14 + (longlong)local_e0);
            local_d0 = (wchar_t *)((ulonglong)local_a0 + (longlong)psVar16);
          }
          else {
            psVar16 = (short *)((ulonglong)(uVar14 + (uVar6 & 0xfffff000)) + (longlong)local_e0);
            local_d0 = (wchar_t *)((longlong)(int)-uVar6 + (longlong)psVar16);
          }
          pwVar13 = (wchar_t *)ppwVar17;
          uVar9 = BlAppendUnicodeToString
                            ((ushort *)param_2,(short *)ppwVar17,(ulonglong *)ppwVar15,
                             (longlong)pwVar18);
          if ((char)uVar9 != '\0') {
            ppwVar21 = (wchar_t **)param_2[1];
            ppwVar23 = (wchar_t **)(param_1 + 0x10);
            pwVar18 = L"ntoskrnl.exe";
            uVar10 = OslLoadImage(uVar20,0xe0000012,(wchar_t *)ppwVar21,L"ntoskrnl.exe",0,psVar16,
                                  local_a0,ppwVar23,local_98,0,4,0,(uint *)0x0);
            uVar14 = (uint)uVar10;
            ppwVar15 = (wchar_t **)(longlong)(int)uVar14;
            if ((int)uVar14 < 0) {
              uVar12 = 6;
              goto LAB_0040211c;
            }
            param_2[1][uVar5] = L'\0';
            *(ushort *)param_2 = uVar2;
            pwVar13 = (wchar_t *)local_c0;
            uVar9 = BlAppendUnicodeToString
                              ((ushort *)param_2,(short *)local_c0,(ulonglong *)ppwVar21,
                               (longlong)pwVar18);
            ppwVar15 = ppwVar21;
            if ((char)uVar9 != '\0') {
              pwVar18 = L"hal.dll";
              uVar24 = 0;
              uVar10 = OslLoadImage(uVar20,0xe0000012,param_2[1],L"hal.dll",0,local_d0,
                                    (uint)local_d8,ppwVar23,(undefined8 *)&local_a0,0,4,0,
                                    (uint *)0x0);
              uVar14 = (uint)uVar10;
              if ((int)uVar14 < 0) goto LAB_00402114;
              ppwVar15 = &local_d0;
              param_2[1][uVar5] = L'\0';
              *(ushort *)param_2 = uVar2;
              iVar8 = BlGetBootOptionString
                                (DAT_004b6a58,0x22000013,(ulonglong *)ppwVar15,(longlong)pwVar18);
              if (iVar8 < 0) {
                ppwVar15 = &local_d0;
                pwVar13 = L"kdcom.dll";
                uVar9 = BlGetBootOptionInteger(DAT_004b6a58,0x15000011,ppwVar15);
                pwVar18 = pwVar13;
                if (-1 < (int)uVar9) {
                  if ((int)local_d0 == 1) {
                    pwVar18 = L"kd1394.dll";
                  }
                  else {
                    pwVar18 = L"kdusb.dll";
                    if ((int)local_d0 != 2) {
                      pwVar18 = pwVar13;
                    }
                  }
                }
                uVar9 = BlAppendUnicodeToString
                                  ((ushort *)param_2,pwVar18,(ulonglong *)ppwVar15,(longlong)pwVar18
                                  );
                cVar7 = (char)uVar9;
              }
              else {
                pwVar13 = local_d0;
                uVar9 = BlAppendUnicodeToString
                                  ((ushort *)param_2,local_d0,(ulonglong *)ppwVar15,
                                   (longlong)pwVar18);
                cVar7 = (char)uVar9;
                BlMmFreeHeap((longlong)local_d0,pwVar13,ppwVar15,pwVar18);
              }
              pwVar13 = (wchar_t *)0x0;
              if (cVar7 != '\0') {
                BlArchCpuId(0,0,local_70);
                uVar10 = rdtsc();
                pwVar18 = (wchar_t *)0x20000;
                ppwVar15 = (wchar_t **)0xe0000012;
                pwVar13 = (wchar_t *)
                          (((ulonglong)((uint)((uVar10 & 0xffffffff) >> 4) & 0x3f) + 1) * 0x1000);
                uVar10 = BlImgAllocateImageBuffer
                                   ((ulonglong *)&local_78,(longlong)pwVar13,0xe0000012,0x20000,
                                    uVar24 & 0xffffffff00000000,0);
                uVar14 = (uint)uVar10;
                ppwVar22 = local_e0;
                if ((int)uVar14 < 0) goto LAB_004022c8;
                ppwVar21 = (wchar_t **)param_2[1];
                pwVar18 = L"kdcom.dll";
                uVar10 = OslLoadImage(uVar20,0xe0000012,(wchar_t *)ppwVar21,L"kdcom.dll",0,
                                      (short *)0x0,0,ppwVar23,&local_d0,0,0,1,(uint *)0x0);
                uVar14 = (uint)uVar10;
                ppwVar15 = (wchar_t **)(longlong)(int)uVar14;
                if ((int)uVar14 < 0) {
                  uVar12 = 8;
                  goto LAB_0040211c;
                }
                param_2[1][uVar5] = L'\0';
                *(ushort *)param_2 = uVar2;
                ppwVar15 = ppwVar21;
                if ((char)local_res10 == '\0') {
                  pwVar13 = (wchar_t *)local_80;
                  uVar9 = BlAppendUnicodeToString
                                    ((ushort *)param_2,(short *)local_80,(ulonglong *)ppwVar21,
                                     (longlong)pwVar18);
                  ppwVar15 = ppwVar21;
                  if ((char)uVar9 == '\0') goto LAB_004022b9;
                  ppwVar15 = (wchar_t **)param_2[1];
                  pwVar18 = L"mcupdate.dll";
                  uVar10 = OslLoadImage(uVar20,0xe0000012,(wchar_t *)ppwVar15,L"mcupdate.dll",0,
                                        (short *)0x0,0,ppwVar23,&local_res10,0,0,1,(uint *)0x0);
                  uVar14 = (uint)uVar10;
                  if (uVar14 == 0xc000000f) {
                    uVar14 = 0;
                  }
                  if ((int)uVar14 < 0) {
                    ppwVar15 = (wchar_t **)(longlong)(int)uVar14;
                    uVar12 = 0xc;
                    goto LAB_0040211c;
                  }
                }
                param_2[1][uVar5] = L'\0';
                *(ushort *)param_2 = uVar2;
                pwVar13 = (wchar_t *)ppwVar17;
                uVar9 = BlAppendUnicodeToString
                                  ((ushort *)param_2,(short *)ppwVar17,(ulonglong *)ppwVar15,
                                   (longlong)pwVar18);
                if ((char)uVar9 != '\0') {
                  ppwVar15 = (wchar_t **)param_2[1];
                  pwVar18 = L"ntoskrnl.exe";
                  uVar10 = OslLoadImage(uVar20,0xe0000012,(wchar_t *)ppwVar15,L"ntoskrnl.exe",0,
                                        (short *)0x0,0,ppwVar23,local_98,0,0,2,(uint *)0x0);
                  pwVar13 = (wchar_t *)0x0;
                  uVar14 = (uint)uVar10;
                  ppwVar22 = local_e0;
                  if ((int)uVar14 < 0) goto LAB_004022c8;
                  param_2[1][uVar5] = L'\0';
                  *(ushort *)param_2 = uVar2;
                  pwVar13 = (wchar_t *)local_c0;
                  uVar9 = BlAppendUnicodeToString
                                    ((ushort *)param_2,(short *)local_c0,(ulonglong *)ppwVar15,
                                     (longlong)pwVar18);
                  if ((char)uVar9 != '\0') {
                    ppwVar15 = (wchar_t **)param_2[1];
                    pwVar18 = L"hal.dll";
                    pwVar13 = (wchar_t *)0xe0000012;
                    uVar10 = OslLoadImage(uVar20,0xe0000012,(wchar_t *)ppwVar15,L"hal.dll",0,
                                          (short *)0x0,0,ppwVar23,(undefined8 *)&local_a0,0,0,2,
                                          (uint *)0x0);
                    uVar14 = (uint)uVar10;
                    ppwVar22 = local_e0;
                    if ((int)uVar14 < 0) goto LAB_004022c8;
                    plVar3 = *(longlong **)(local_d0 + 4);
                    lVar4 = *(longlong *)local_d0;
                    *plVar3 = lVar4;
                    *(longlong **)(lVar4 + 8) = plVar3;
                    pwVar18 = *ppwVar23;
                    *(wchar_t **)local_d0 = pwVar18;
                    *(wchar_t ***)(local_d0 + 4) = ppwVar23;
                    *(wchar_t **)(pwVar18 + 4) = local_d0;
                    *ppwVar23 = local_d0;
                    pwVar13 = (wchar_t *)CONCAT44(uStack_9c,local_a0);
                    plVar3 = *(longlong **)(pwVar13 + 4);
                    lVar4 = *(longlong *)pwVar13;
                    *plVar3 = lVar4;
                    *(longlong **)(lVar4 + 8) = plVar3;
                    pwVar18 = *ppwVar23;
                    *(wchar_t **)pwVar13 = pwVar18;
                    *(wchar_t ***)(pwVar13 + 4) = ppwVar23;
                    *(wchar_t **)(pwVar18 + 4) = pwVar13;
                    *ppwVar23 = pwVar13;
                    plVar3 = *(longlong **)(local_98[0] + 4);
                    lVar4 = *(longlong *)local_98[0];
                    *plVar3 = lVar4;
                    *(longlong **)(lVar4 + 8) = plVar3;
                    pwVar18 = *ppwVar23;
                    *(wchar_t **)local_98[0] = pwVar18;
                    *(wchar_t ***)(local_98[0] + 4) = ppwVar23;
                    *(wchar_t **)(pwVar18 + 4) = local_98[0];
                    *ppwVar23 = local_98[0];
                    uVar9 = BlGetBootOptionBoolean
                                      (DAT_004b6a58,0x26000025,(undefined1 *)&local_res10);
                    pwVar18 = (wchar_t *)&local_res10;
                    ppwVar15 = (wchar_t **)0x1;
                    local_d8._0_4_ = (uint)local_res10 & 0xff;
                    if ((int)uVar9 < 0) {
                      local_d8._0_4_ = 0;
                    }
                    BlFileOpen(uVar20,param_2[1],1,(undefined4 *)pwVar18);
                    pwVar13 = (wchar_t *)local_60;
                    uVar9 = BlFileGetInformation((uint)local_res10,(longlong)pwVar13);
                    uVar14 = (uint)uVar9;
                    ppwVar22 = local_e0;
                    if ((int)uVar14 < 0) goto LAB_004022c8;
                    ppwVar15 = (wchar_t **)L"NTFS";
                    if (local_50 != (wchar_t **)0x0) {
                      ppwVar15 = local_50;
                    }
                    local_50 = ppwVar15;
                    puVar11 = BlUtlGetAcpiTable(&local_res10,0x54464269);
                    if ((int)puVar11 < 0) {
                      lVar4 = *(longlong *)(param_1 + 0xb8);
                      *(undefined8 *)(lVar4 + 0x70) = 0;
                      *(undefined4 *)(lVar4 + 0x78) = 0;
                      uVar14 = BlFwGetSystemTable(4,(ulonglong *)local_98);
                      if (-1 < (int)uVar14) {
                        uVar9 = 0x43;
                        uVar19 = 0;
                        puVar11 = BlMmMapPhysicalAddress(&local_res10,(ulonglong)local_98[0],0x43,0)
                        ;
                        if (-1 < (int)puVar11) {
                          uVar14 = *(uint *)(CONCAT44(local_res10._4_4_,(uint)local_res10) + 4);
                          BlMmUnmapVirtualAddress
                                    (CONCAT44(local_res10._4_4_,(uint)local_res10),0x43,uVar9,uVar19
                                    );
                          puVar11 = BlMmMapPhysicalAddress
                                              (&local_res10,(ulonglong)local_98[0],(ulonglong)uVar14
                                               ,0);
                          if (-1 < (int)puVar11) {
                            *(ulonglong *)(lVar4 + 0x70) =
                                 CONCAT44(local_res10._4_4_,(uint)local_res10);
                            *(uint *)(lVar4 + 0x78) = uVar14;
                          }
                        }
                      }
                    }
                    OslpGetBootDriverFlags(param_1,uVar12,uVar20,(uint *)&local_b8);
                    pwVar18 = (wchar_t *)&local_b8;
                    if ((int)local_b8 == 0) {
                      pwVar18 = (wchar_t *)(wchar_t **)0x0;
                    }
                    ppwVar15 = local_50;
                    uVar14 = OslHiveFindDrivers(uVar12,0,(short *)local_50,(uint *)pwVar18,
                                                (longlong *)(param_1 + 0x30));
                    pwVar13 = (wchar_t *)0x0;
                    ppwVar22 = local_e0;
                    if ((int)uVar14 < 0) goto LAB_004022c8;
                    pwVar18 = (wchar_t *)((ulonglong)param_3 & 0xffffffff);
                    param_2[1][uVar1 >> 1] = L'\0';
                    *(ushort *)param_2 = uVar1;
                    ppwVar15 = param_2;
                    uVar14 = OslLoadDrivers((longlong *)(param_1 + 0x30),ppwVar23,(ushort *)param_2,
                                            (wchar_t **)pwVar18,(char)(uint)local_d8);
                    pwVar13 = (wchar_t *)ppwVar23;
                    ppwVar22 = local_e0;
                    if ((int)uVar14 < 0) goto LAB_004022c8;
                    uVar14 = OslpLoadNlsData(param_1,(ushort *)param_2,
                                             (wchar_t *)((ulonglong)param_3 & 0xffffffff),
                                             (wchar_t **)((ulonglong)param_4 & 0xffffffff));
                    pwVar13 = (wchar_t *)(longlong)(int)uVar14;
                    if (-1 < (int)uVar14) {
                      pwVar18 = (wchar_t *)((ulonglong)param_4 & 0xffffffff);
                      param_2[1][uVar1 >> 1] = L'\0';
                      *(ushort *)param_2 = uVar1;
                      uVar14 = OslpLoadMiscModules(param_1,(ushort *)param_2,
                                                   (ulonglong *)((ulonglong)param_3 & 0xffffffff),
                                                   (longlong)pwVar18);
                      ppwVar15 = (wchar_t **)(*(longlong *)(param_1 + 0xb8) + 0xd0);
                      pwVar13 = (wchar_t *)(*(longlong *)(param_1 + 0xb8) + 200);
                      OslHiveFindNumaData(uVar12,(ulonglong *)pwVar13,(ulonglong *)ppwVar15);
                      ppwVar22 = local_e0;
                      goto LAB_004022c8;
                    }
                    uVar12 = 9;
                    ppwVar15 = (wchar_t **)0x0;
                    goto LAB_00402123;
                  }
                }
              }
            }
LAB_004022b9:
            uVar14 = 0xc0000017;
            ppwVar22 = local_e0;
            goto LAB_004022c8;
          }
        }
        uVar14 = 0xc0000017;
        ppwVar22 = local_e0;
        goto LAB_004022c8;
      }
    }
  }
  else {
    if (ppwVar17 != (wchar_t **)0x0) {
      BlMmFreeHeap((longlong)ppwVar17,uVar9,ppwVar15,pwVar18);
      local_b0 = 0;
    }
    pwVar13 = (wchar_t *)CONCAT44(local_d8._4_4_,(uint)local_d8);
    local_a8 = (wchar_t **)0x0;
    local_b0 = local_b0 & 0xffffffff00000000;
    uVar9 = BlAppendUnicodeToString
                      ((ushort *)&local_b0,pwVar13,(ulonglong *)ppwVar15,(longlong)pwVar18);
    BlMmFreeHeap(CONCAT44(local_d8._4_4_,(uint)local_d8),pwVar13,ppwVar15,pwVar18);
    ppwVar17 = local_a8;
    if ((char)uVar9 != '\0') goto LAB_00401f99;
  }
LAB_00401f92:
  uVar14 = 0xc0000017;
  ppwVar22 = ppwVar21;
LAB_004022c8:
  param_2[1][uVar1 >> 1] = L'\0';
  *(ushort *)param_2 = uVar1;
  if (local_b0._2_2_ != 0) {
    BlMmFreeHeap((longlong)ppwVar17,pwVar13,ppwVar15,pwVar18);
  }
  if (local_c8._2_2_ != 0) {
    BlMmFreeHeap((longlong)local_c0,pwVar13,ppwVar15,pwVar18);
  }
  if (local_86 != 0) {
    BlMmFreeHeap((longlong)local_80,pwVar13,ppwVar15,pwVar18);
  }
  if (((int)uVar14 < 0) && (ppwVar22 != (wchar_t **)0x0)) {
    BlMmFreePages((undefined1 *)ppwVar22,pwVar13,ppwVar15,(ulonglong)pwVar18);
  }
  if (local_78 != (undefined1 *)0x0) {
    BlMmFreePages(local_78,pwVar13,ppwVar15,(ulonglong)pwVar18);
  }
  return uVar14;
}

