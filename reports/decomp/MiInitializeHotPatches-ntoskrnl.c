
void MiInitializeHotPatches(longlong param_1)

{
  MiHotPatchGeneration = 1;
  MiGlobalHotPatchList = 0;
  MiUserSidPatchLists = 0;
  MiSecureImageActivePatches = 0;
  MiHotPatchListLock = 0;
  DAT_140c4cb30 = *(int *)(*(longlong *)(param_1 + 0xf0) + 0xd88) + 0xfffU & 0xfffff000;
  MiUserHotPatchReserveSize = DAT_140c4cb30;
  return;
}

