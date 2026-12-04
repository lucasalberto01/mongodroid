# Firmware de referência: A015MUBS5CWI3 (Android 12).
image_name=mongodroid-a01.img
samsung_firmware=A015MUBS5CWI3
odin_name=Mongodroid_SM-A015M_A015MUBS5CWI3_AP.tar
apps=(calculadora doom gallery mini-http notes terminal kgsl-probe)
arm_flags=(-march=armv7-a -mfloat-abi=soft)
boot_args=(
  --header_version 2
  --board SRPSI03D005
  --base 0x80000000
  --kernel_offset 0x00008000
  --ramdisk_offset 0x02000000
  --tags_offset 0x01e00000
  --dtb_offset 0x01f00000
  --second_offset 0x00000000
  --pagesize 2048
  --os_version 12.0.0
  --os_patch_level 2023-08
  --cmdline "console=ttyMSM0,115200,n8 androidboot.console=ttyMSM0 androidboot.hardware=qcom user_debug=30 msm_rtb.filter=0x237 ehci-hcd.park=3 androidboot.bootdevice=7824900.sdhci lpm_levels.sleep_disabled=1 earlycon=msm_hsl_uart,0x78B0000 vmalloc=300M androidboot.usbconfigfs=true loop.max_part=7"
)
