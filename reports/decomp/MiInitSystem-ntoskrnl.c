
/* WARNING: Function: __security_check_cookie replaced with injection: security_check_cookie */
/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

undefined8 MiInitSystem(int param_1,undefined8 param_2)

{
  char cVar1;
  int iVar2;
  undefined8 uVar3;
  longlong lVar4;
  uint uVar5;
  code **ppcVar6;
  undefined1 auStack_78 [32];
  undefined8 local_58;
  code *local_50;
  undefined *local_48;
  undefined8 local_38;
  code *local_30 [4];
  ulonglong local_10;
  
  local_10 = __security_cookie ^ (ulonglong)auStack_78;
  local_38 = 0;
  local_30[0] = KeBalanceSetManager;
  local_30[1] = KeSwapProcessOrStack;
  local_30[2] = MiRebuildLargePagesThread;
  local_30[3] = MiZeroPageThread;
  if (param_1 == 0) {
    MmTrackLockedPages = MmTrackLockedPages & 1;
    MiInitializeCrashDumpPtes();
    LOCK();
    DAT_140c4ecc8 = DAT_140c4ecc8 + 1;
    UNLOCK();
    iVar2 = MiInitializeWorkingSetManagerParameters(&MiSystemPartition);
    if ((iVar2 != 0) && (iVar2 = ExInitializePagedHeaps(), -1 < iVar2)) {
      uVar3 = MiGetAnyMultiplexedVm(1);
      iVar2 = MiInitializeSystemWorkingSetList(&MiSystemPartition,uVar3,4);
      if ((iVar2 != 0) && (cVar1 = PsInitializeQuotaSystem(0), cVar1 != '\0')) {
        MiInitializeVadSecuring();
        _DAT_140c4dc98 = 0x12345678;
        iVar2 = MiInitializeSharedUserData();
        if ((iVar2 != 0) && (iVar2 = MiInitializeBootProcess(), -1 < iVar2)) {
          KeFlushCurrentTbOnly(3);
          MiAddLoaderHalIoMappings(MiLowHalVa,0xffffffffffffffff);
          MiAddLoaderHalIoMappings(DAT_140c4fa08,DAT_140c4fa08 + 0x7fffffffff);
          KdAllocateDynamicMemory();
          MiSetSlabAllocatorPolicy(&MiSystemPartition);
          MiInitializeHotPatches(param_2);
          iVar2 = MiInitializeRetpoline();
          if (-1 < iVar2) {
            _DAT_140d58868 = KeQueryPerformanceCounter(0);
            if (2 < DAT_140cfb1d8) {
              DAT_140cfb1d8 = 0;
            }
            if ((((MiFlags & 4) == 0) ||
                (iVar2 = MiCreateSlabAllocationsFromKernelHal(), -1 < iVar2)) &&
               (iVar2 = MiCreateSlabAllocationsFromLoaderBlock(param_2), -1 < iVar2)) {
              _DAT_140d58870 = KeQueryPerformanceCounter(0);
              iVar2 = MiInitializeDriverImages(param_2);
              if (iVar2 != 0) {
                _DAT_140d58878 = KeQueryPerformanceCounter(0);
                _DAT_fffff780000002e8 = 0xffffffff;
                if (DAT_140c52710 < 0x100000000) {
                  _DAT_fffff780000002e8 = (undefined4)DAT_140c52710;
                }
                _DAT_fffff78000000244 = 0;
                MiInitializeSystemSpaceMap(&DAT_140c4cbe8);
                DAT_140c4c9b8 = 0;
                DAT_140c4e3e8 = 0;
                DAT_140c4e3f8 = 0;
                _DAT_140d58880 = KeQueryPerformanceCounter(0);
                iVar2 = MiInitializeLoadedModuleList(param_2);
                if ((iVar2 != 0) && (iVar2 = MiInitializeKernelCfg(), -1 < iVar2)) {
                  RtlInitializeHistoryTable();
                  MiFlags = MiFlags | 0x1000000;
                  DAT_140c51010 = 0;
                  MmConfigurePrefetchSeekThreshold(0x20);
                  PsSetPagePriorityThread(SystemReserved1[0xf],5);
                  MiEnablePagingTheExecutive();
                  ExPageLockHandle = MmLockPagableDataSection(MmShutdownSystem);
                  MmUnlockPagableImageSection(ExPageLockHandle);
                  DAT_140c4ebf0 = MiAllocateDummyPage();
                  DAT_140c4ebf8 = (DAT_140c4ebf0 + 0x58000000000) / 0x30;
                  MmBadPointer = MiReservePtes(&DAT_140c4edc0,1);
                  if (MmBadPointer != 0) {
                    MmBadPointer = MmBadPointer * 0x2000000 >> 0x10;
                    iVar2 = MiInitializeRelocations();
                    if (iVar2 != 0) {
                      _DAT_140d58888 = KeQueryPerformanceCounter(0);
                      MiInitializeTbFlushing();
                      _DAT_140d58890 = KeQueryPerformanceCounter(0);
                      return 1;
                    }
                  }
                }
              }
            }
          }
        }
      }
    }
  }
  else if (param_1 == 1) {
    lVar4 = IoGetCurrentProcess();
    MiSetPageTablePfnBuddy((*(ulonglong *)(lVar4 + 0x28) >> 0xc) * 0x30 + -0x58000000000,lVar4,0);
    LOCK();
    *(uint *)(lVar4 + 0x464) = *(uint *)(lVar4 + 0x464) | 0x400;
    UNLOCK();
    LOCK();
    *(uint *)(lVar4 + 0x464) = *(uint *)(lVar4 + 0x464) | 0x800;
    UNLOCK();
    _DAT_fffff78000000244 = 0x200000;
    MiHotAddBootDeferredDescriptors();
    if (((MiFlags & 0x8000) == 0) || (iVar2 = VslInitializeSecurePool(DAT_140c4f9f8), -1 < iVar2)) {
      MiMapBBTMemory(param_2);
      iVar2 = MiSectionInitialization();
      if ((iVar2 != 0) && (iVar2 = MiInitializeCfg(), -1 < iVar2)) {
        iVar2 = MiCreateEnclaveRegions(param_2);
        if (iVar2 == 0) {
          DAT_140c4e67a = 0x20;
        }
        else {
          DAT_140c4e3c8 = 0;
          DAT_140c4ed88 = &DAT_140c4ed80;
          DAT_140c4ed80 = &DAT_140c4ed80;
          MiInitializeSessionIds();
          iVar2 = MiInitializePartitions(1);
          if (iVar2 != 0) {
            MiInitializeCacheFlushing();
            MiComputeOptimalZeroPath();
            iVar2 = MiInitializeMemoryEvents(&MiSystemPartition);
            if ((iVar2 != 0) && (iVar2 = MiStoreChargeReservedPages(), iVar2 != 0)) {
              MiInitializeModifiedWriterParameters();
              _DAT_140c52528 = MiCreateZeroThreadContext(0,0);
              if (_DAT_140c52528 != 0) {
                uVar5 = 0;
                ppcVar6 = local_30;
                do {
                  local_50 = *ppcVar6;
                  local_48 = &MiSystemPartition;
                  local_58 = 0;
                  iVar2 = PsCreateSystemThread(&local_38,0x1fffff,0,0);
                  if (iVar2 < 0) {
                    return 0;
                  }
                  ObCloseHandle(local_38,0);
                  uVar5 = uVar5 + 1;
                  ppcVar6 = ppcVar6 + 1;
                } while (uVar5 < 4);
                iVar2 = MiInitializeMirroring();
                if (iVar2 != 0) {
                  DAT_140c4dc48 = 0;
                  MiWriteProtectSystemImages();
                  LOCK();
                  DAT_140c4ecc8 = DAT_140c4ecc8 + -1;
                  UNLOCK();
                  iVar2 = MiInitializeApiSets(param_2);
                  if (-1 < iVar2) {
                    return 1;
                  }
                }
              }
            }
          }
        }
      }
    }
  }
  else if (param_1 == 2) {
    MiUnlockBootPageSections();
    TlgRegisterAggregateProviderEx(&DAT_140c04698,MiTracingEnabledCallback,0);
    DAT_140c4ed60 = &DAT_140c04698;
    MiFlushStrongCodeDriverLoadFailures();
    MiFlushDeferredRetpolineImageLoadEvents();
    return 1;
  }
  return 0;
}

