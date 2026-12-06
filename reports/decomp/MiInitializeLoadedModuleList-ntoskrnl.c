
/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

undefined8 MiInitializeLoadedModuleList(longlong param_1)

{
  undefined8 *puVar1;
  bool bVar2;
  longlong lVar3;
  int iVar4;
  longlong local_res8;
  
  local_res8 = 0;
  DAT_140c4cb48 = &DAT_140c4cb40;
  DAT_140c4cb40 = &DAT_140c4cb40;
  if (((KiSpeculationFeatures >> 0x19 & 1) == 0) && ((KiSpeculationFeatures >> 0x1a & 1) == 0)) {
    bVar2 = false;
  }
  else {
    bVar2 = true;
  }
  ExInitializeResourceLite(&PsLoadedModuleResource);
  _ExpCovPushLock = 0;
  DAT_140c2a2b8 = &PsLoadedModuleList;
  PsLoadedModuleList = &PsLoadedModuleList;
  DAT_140c160c8 = &ExpCovUnloadedModuleList;
  ExpCovUnloadedModuleList = &ExpCovUnloadedModuleList;
  NtSetDebugFilterState(0x7e,0,1);
  puVar1 = *(undefined8 **)(param_1 + 0x10);
  MiLocateKernelSections(puVar1);
  while( true ) {
    if (puVar1 == (undefined8 *)(param_1 + 0x10)) {
      MiBuildImportsForBootDrivers();
      return 1;
    }
    iVar4 = MiConstructLoaderEntry(puVar1,puVar1 + 0xb,puVar1 + 9,0,1,&local_res8);
    lVar3 = local_res8;
    if (iVar4 < 0) break;
    if ((*(longlong *)(local_res8 + 0x30) == PsNtosImageBase) && ((MiFlags & 0x80000) == 0)) {
      RtlCreateInvertedFunctionTableCacheEntry
                (*(longlong *)(local_res8 + 0x30),*(undefined4 *)(local_res8 + 0x40));
    }
    MiLockdownSections(local_res8);
    if ((((bVar2) && ((*(uint *)(local_res8 + 0x68) & 0x800000) == 0)) &&
        (iVar4 = MiCaptureBootDriverRetpolineInfo
                           (*(undefined8 *)(local_res8 + 0x30),*(undefined4 *)(local_res8 + 0x40),
                            lVar3 + 0x128), (iVar4 + 0x80000000U & 0x80000000) == 0)) &&
       (iVar4 != -0x3fffff45)) {
      return 0;
    }
    puVar1 = (undefined8 *)*puVar1;
  }
  return 0;
}

