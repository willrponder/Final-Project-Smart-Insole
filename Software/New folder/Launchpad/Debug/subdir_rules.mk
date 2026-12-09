################################################################################
# Automatically-generated file. Do not edit!
################################################################################

SHELL = cmd.exe

# Each subdirectory must supply rules for building sources it contributes
%.o: ../%.c $(GEN_OPTS) | $(GEN_FILES) $(GEN_MISC_FILES)
	@echo 'Arm Compiler - building file: "$<"'
	"C:/ti/ccs2110/ccs/tools/compiler/ti-cgt-armllvm_5.1.1.LTS/bin/tiarmclang.exe" -c @"device.opt"  -march=thumbv6m -mcpu=cortex-m0plus -mfloat-abi=soft -mlittle-endian -mthumb -O2 -I"C:/Users/sydck/HDrive_Docs/Georgia Tech Classes/ECE_6781/Final-Project-Smart-Insole/Software/New folder/Launchpad" -I"C:/Users/sydck/HDrive_Docs/Georgia Tech Classes/ECE_6781/Final-Project-Smart-Insole/Software/New folder/Launchpad/Debug" -I"C:/ti/mspm0_sdk_2_12_00_08/source/third_party/CMSIS/Core/Include" -I"C:/ti/mspm0_sdk_2_12_00_08/source" -g -Wall -MMD -MP -MF"$(basename $(<F)).d_raw" -MT"$(@)"  $(GEN_OPTS__FLAG) -o"$@" "$<"
	@echo 'Finished building: "$<"'
	@echo ' '

build-1446175873: ../empty.syscfg
	@echo 'SysConfig - building file: "$<"'
	"C:/ti/ccs2110/ccs/utils/sysconfig_1.29.1/sysconfig_cli.bat" -s "C:/ti/mspm0_sdk_2_12_00_08/.metadata/product.json" --script "C:/Users/sydck/HDrive_Docs/Georgia Tech Classes/ECE_6781/Final-Project-Smart-Insole/Software/New folder/Launchpad/empty.syscfg" -o "." --compiler ticlang
	@echo 'Finished building: "$<"'
	@echo ' '

device_linker.cmd: build-1446175873 ../empty.syscfg
device.opt: build-1446175873
device.cmd.genlibs: build-1446175873
ti_msp_dl_config.c: build-1446175873
ti_msp_dl_config.h: build-1446175873
Event.dot: build-1446175873
boot_config.c: build-1446175873
boot_config.h: build-1446175873

%.o: ./%.c $(GEN_OPTS) | $(GEN_FILES) $(GEN_MISC_FILES)
	@echo 'Arm Compiler - building file: "$<"'
	"C:/ti/ccs2110/ccs/tools/compiler/ti-cgt-armllvm_5.1.1.LTS/bin/tiarmclang.exe" -c @"device.opt"  -march=thumbv6m -mcpu=cortex-m0plus -mfloat-abi=soft -mlittle-endian -mthumb -O2 -I"C:/Users/sydck/HDrive_Docs/Georgia Tech Classes/ECE_6781/Final-Project-Smart-Insole/Software/New folder/Launchpad" -I"C:/Users/sydck/HDrive_Docs/Georgia Tech Classes/ECE_6781/Final-Project-Smart-Insole/Software/New folder/Launchpad/Debug" -I"C:/ti/mspm0_sdk_2_12_00_08/source/third_party/CMSIS/Core/Include" -I"C:/ti/mspm0_sdk_2_12_00_08/source" -g -Wall -MMD -MP -MF"$(basename $(<F)).d_raw" -MT"$(@)"  $(GEN_OPTS__FLAG) -o"$@" "$<"
	@echo 'Finished building: "$<"'
	@echo ' '

startup_mspm0l130x_ticlang.o: C:/ti/mspm0_sdk_2_12_00_08/source/ti/devices/msp/m0p/startup_system_files/ticlang/startup_mspm0l130x_ticlang.c $(GEN_OPTS) | $(GEN_FILES) $(GEN_MISC_FILES)
	@echo 'Arm Compiler - building file: "$<"'
	"C:/ti/ccs2110/ccs/tools/compiler/ti-cgt-armllvm_5.1.1.LTS/bin/tiarmclang.exe" -c @"device.opt"  -march=thumbv6m -mcpu=cortex-m0plus -mfloat-abi=soft -mlittle-endian -mthumb -O2 -I"C:/Users/sydck/HDrive_Docs/Georgia Tech Classes/ECE_6781/Final-Project-Smart-Insole/Software/New folder/Launchpad" -I"C:/Users/sydck/HDrive_Docs/Georgia Tech Classes/ECE_6781/Final-Project-Smart-Insole/Software/New folder/Launchpad/Debug" -I"C:/ti/mspm0_sdk_2_12_00_08/source/third_party/CMSIS/Core/Include" -I"C:/ti/mspm0_sdk_2_12_00_08/source" -g -Wall -MMD -MP -MF"$(basename $(<F)).d_raw" -MT"$(@)"  $(GEN_OPTS__FLAG) -o"$@" "$<"
	@echo 'Finished building: "$<"'
	@echo ' '


