################################################################################
# Automatically-generated file. Do not edit!
################################################################################

SHELL = cmd.exe

# Each subdirectory must supply rules for building sources it contributes
Hide\ Old\ Empty.c/empty\ -\ ppg\ plot\ success.o: ../Hide\ Old\ Empty.c/empty\ -\ ppg\ plot\ success.c $(GEN_OPTS) | $(GEN_FILES) $(GEN_MISC_FILES)
	@echo 'Arm Compiler - building file: "$<"'
	"C:/ti/ccs2110/ccs/tools/compiler/ti-cgt-armllvm_5.1.1.LTS/bin/tiarmclang.exe" -c @"device.opt"  -march=thumbv6m -mcpu=cortex-m0plus -mfloat-abi=soft -mlittle-endian -mthumb -O2 -I"C:/Users/sydck/HDrive_Docs/Georgia Tech Classes/ECE_6781/Final-Project-Smart-Insole/Software/New folder/Launchpad" -I"C:/Users/sydck/HDrive_Docs/Georgia Tech Classes/ECE_6781/Final-Project-Smart-Insole/Software/New folder/Launchpad/Debug" -I"C:/ti/mspm0_sdk_2_12_00_08/source/third_party/CMSIS/Core/Include" -I"C:/ti/mspm0_sdk_2_12_00_08/source" -g -Wall -MMD -MP -MF"Hide Old Empty.c/empty - ppg plot success.d_raw" -MT"Hide\ Old\ Empty.c/empty\ -\ ppg\ plot\ success.o"  $(GEN_OPTS__FLAG) -o"$@" "$<"
	@echo 'Finished building: "$<"'
	@echo ' '


