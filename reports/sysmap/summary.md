# sysmap: V:/Windows/System32

- x64 modules: 2407 (origin: 10=185, 7=2112, compat=110)
- unresolved imports: 592 (static 1, delay 591)
- modules that cannot load (unresolved static import): 1
- distinct missing (host, symbol): 530
- Win7/Win10 export differences: 15082

## Top of the worklist (static importers first)

| host | symbol | static | delay | reason |
|---|---|---|---|---|
| wdsutil.dll | IsCrossArchitectureInstall | 1 | 0 | no-dll |
| windows.storage.dll | SHGetKnownFolderPath | 0 | 6 | no-dll |
| ext-ms-win32-subsystem-query-l1-1-0.dll | QueryWin32SubsystemHost | 0 | 5 | apiset-unmapped |
| ext-ms-win-core-winrt-remote-l1-1-0.dll | RemoteWinRTActivation | 0 | 4 | apiset-unmapped |
| windows.staterepositorycore.dll | SRCacheContext_Close | 0 | 4 | no-dll |
| windows.staterepositorycore.dll | SRCacheContext_EnumerateData | 0 | 4 | no-dll |
| windows.staterepositorycore.dll | SRCacheContext_GetField_String | 0 | 4 | no-dll |
| windows.staterepositorycore.dll | SRCacheContext_GetField_UInt32 | 0 | 4 | no-dll |
| windows.staterepositorycore.dll | SRCacheContext_GetField_UInt64 | 0 | 4 | no-dll |
| windows.staterepositorycore.dll | SRCacheContext_Open | 0 | 4 | no-dll |
| windows.staterepositorycore.dll | SRCacheContext_OpenSubContext | 0 | 4 | no-dll |
| windows.staterepositorycore.dll | SRCacheManager_Close | 0 | 4 | no-dll |
| windows.staterepositorycore.dll | SRCacheManager_Open | 0 | 4 | no-dll |
| windows.staterepositorycore.dll | SRCache_AllocStringBuffer | 0 | 4 | no-dll |
| windows.staterepositorycore.dll | SRCache_Free | 0 | 4 | no-dll |
| ext-ms-win-core-winrt-remote-l1-1-0.dll | GetLocalEndPointMapperCrossVmPipeName | 0 | 3 | apiset-unmapped |
| ntdsa.dll | CrackSingleName | 0 | 3 | no-dll |
| vaultcli.dll | VaultUnlockVault | 0 | 3 | no-export |
| daxexec.dll | GetApplicationExecutableRelativePath | 0 | 2 | no-dll |
| daxexec.dll | PostCreateProcessDesktopAppXActivation | 0 | 2 | no-dll |
| daxexec.dll | PrepareDesktopAppXActivation | 0 | 2 | no-dll |
| efsext.dll | EfsPlatform_GetCallerID | 0 | 2 | no-dll |
| embeddedmodesvcapi.dll | IsEmbeddedModeAllowed | 0 | 2 | no-dll |
| ext-ms-win-core-winrt-remote-l1-1-0.dll | GetEndPointMapperCrossVmPipeNamespace | 0 | 2 | apiset-unmapped |
| ext-ms-win-core-winrt-remote-l1-1-0.dll | IsPackagedAppExemptFromSuspend | 0 | 2 | apiset-unmapped |
| ext-ms-win-core-winrt-remote-l1-1-0.dll | WinRTPerMachineSingleInstancing | 0 | 2 | apiset-unmapped |
| twinapi.appcore.dll | #2 | 0 | 2 | no-dll |
| twinapi.appcore.dll | PsmRegisterAppStateChangeNotification | 0 | 2 | no-dll |
| twinapi.appcore.dll | PsmUnregisterAppStateChangeNotification | 0 | 2 | no-dll |
| api-ms-win-coreui-secruntime-l1-1-0.dll | OpenProcessForQuery | 0 | 1 | apiset-unmapped |
| api-ms-win-coreui-secruntime-l1-1-0.dll | OpenProcessTokenForQuery | 0 | 1 | apiset-unmapped |
| api-ms-win-coreui-secruntime-l1-1-0.dll | OpenThreadForQuery | 0 | 1 | apiset-unmapped |
| api-ms-win-rtcore-session-l1-1-1.dll | CompositorNotifyForegroundChanged | 0 | 1 | apiset-unmapped |
| apisethost.appexecutionalias.dll | CompleteAppExecutionAliasProcessCreationEx | 0 | 1 | no-dll |
| apisethost.appexecutionalias.dll | FreeAppExecutionAliasInfoEx | 0 | 1 | no-dll |
| apisethost.appexecutionalias.dll | GetAppExecutionAliasPath | 0 | 1 | no-dll |
| apisethost.appexecutionalias.dll | LoadAppExecutionAliasInfoEx | 0 | 1 | no-dll |
| apisethost.appexecutionalias.dll | PerformAppxLicenseRundownEx | 0 | 1 | no-dll |
| appxdeploymentclient.dll | #44 | 0 | 1 | no-dll |
| appxdeploymentclient.dll | AppxCreateSharedLocalFolder | 0 | 1 | no-dll |
| appxdeploymentclient.dll | AppxValidatePackages | 0 | 1 | no-dll |
| authentication.dll | AuthzGetAccountType | 0 | 1 | no-dll |
| authentication.dll | AuthzRequestTicketWithWindow | 0 | 1 | no-dll |
| bcd.dll | BcdCloseObject | 0 | 1 | no-dll |
| bcd.dll | BcdCloseStore | 0 | 1 | no-dll |
| bcd.dll | BcdEnumerateAndUnpackElements | 0 | 1 | no-dll |
| bcd.dll | BcdGetElementData | 0 | 1 | no-dll |
| bcd.dll | BcdOpenObject | 0 | 1 | no-dll |
| bcd.dll | BcdOpenSystemStore | 0 | 1 | no-dll |
| bcd.dll | BcdQueryObject | 0 | 1 | no-dll |
| bcd.dll | BcdSetElementData | 0 | 1 | no-dll |
| bcd.dll | SyspartGetSystemPartition | 0 | 1 | no-dll |
| certenroll.dll | #49 | 0 | 1 | no-ordinal |
| cmclient.dll | CmsCloseActivity | 0 | 1 | no-dll |
| cmclient.dll | CmsCloseContainer | 0 | 1 | no-dll |
| cmclient.dll | CmsCreateActivity | 0 | 1 | no-dll |
| cmclient.dll | CmsOpenContainer | 0 | 1 | no-dll |
| cmclient.dll | CmsRegisterForContainerNotifications | 0 | 1 | no-dll |
| cmclient.dll | CmsStartActivityAsync | 0 | 1 | no-dll |
| d3d11on12.dll | OpenAdapter_D3D11On12 | 0 | 1 | no-dll |
