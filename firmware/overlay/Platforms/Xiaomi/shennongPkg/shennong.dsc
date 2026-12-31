# SPDX-License-Identifier: BSD-2-Clause-Patent
[Defines]
  PLATFORM_NAME                  = shennong
  PLATFORM_GUID                  = 5D7E41B2-C903-49A1-9E15-82B76A0C4F31
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010005
  OUTPUT_DIRECTORY               = Build/shennongPkg
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = DEBUG
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = shennongPkg/shennong.fdf
  USE_CUSTOM_DISPLAY_DRIVER      = 0
  SOC_TYPE                       = 2

!if $(USE_CUSTOM_DISPLAY_DRIVER) != 0
  !error shennong builds with the ABL scanout only
!endif
!if $(ENABLE_SECUREBOOT) != 0
  !error shennong has no UEFI Secure Boot keys
!endif

!include LanaiPkg/LanaiPkg.dsc.inc

[PcdsFixedAtBuild]
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x80000000

  gArmPlatformTokenSpaceGuid.PcdCPUCoresStackBase|0xA760D000
  gArmPlatformTokenSpaceGuid.PcdCPUCorePrimaryStackSize|0x40000

  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemManufacturer|"Xiaomi"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Xiaomi 14 Pro"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"23116PN5BC"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"shennong"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemBoardModel|"shennong"

  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferWidth|1440
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferHeight|3200
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferColorDepth|32

  gQcomPkgTokenSpaceGuid.PcdPlatformType|"LA"
  gQcomPkgTokenSpaceGuid.PcdBuildXblHobs|FALSE

  gUniXNUPkgTokenSpaceGuid.PcdUniXNUDeviceModel|"Xiaomi 14 Pro"

  gShennongPkgTokenSpaceGuid.PcdDeadManTimeoutMs|30000
  gShennongPkgTokenSpaceGuid.PcdDeadManBudgetSeconds|$(DEAD_MAN_BUDGET)
  gShennongPkgTokenSpaceGuid.PcdDeadManBiteProbe|$(DEAD_MAN_BITE_PROBE)

[LibraryClasses]
  MemoryMapLib|shennongPkg/Library/MemoryMapLib/MemoryMapLib.inf
  DeadManLib|shennongPkg/Library/DeadManLib/DeadManLib.inf
  UniXNULib|UniXNUPkg/Library/UniXNULib/UniXNULib.inf
  FdtLib|MdePkg/Library/BaseFdtLib/BaseFdtLib.inf

[LibraryClasses.common.SEC]
  PlatformSecLib|shennongPkg/Library/PlatformSecLib/PlatformSecLib.inf
  PlatformPeiLib|shennongPkg/Library/PlatformPeiLib/PlatformPeiLib.inf

[Components]
  UniXNUPkg/Application/UniXNU/UniXNU.inf
  UniXNUPkg/Driver/UniXNUDxe/UniXNUDxe.inf
  UniXNUPkg/Driver/UniXNURamDiskDxe/UniXNURamDiskDxe.inf
  DarwinBootPkg/Driver/DarwinBoot.inf {
    <LibraryClasses>
      NULL|MdeModulePkg/Library/LzmaCustomDecompressLib/LzmaCustomDecompressLib.inf
      ExtractGuidedSectionLib|MdePkg/Library/DxeExtractGuidedSectionLib/DxeExtractGuidedSectionLib.inf
    <BuildOptions>
      *_*_*_CC_FLAGS = -DDARWINBOOT_REFUSAL_WAIT
  }
  shengPkg/Drivers/ShengKeyInputDxe/ShengKeyInputDxe.inf
  shennongPkg/Drivers/ShennongDeadManDxe/ShennongDeadManDxe.inf
