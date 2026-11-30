.DEFAULT_GOAL := build
.DELETE_ON_ERROR:
PLATFORM ?= qemu
ifneq ($(PLATFORM),qemu)
ifneq ($(PLATFORM),vf2)
$(error unsupported PLATFORM: $(PLATFORM))
endif
endif

# 引入通用配置文件
include common.mk

# 自动探测本机可用的RISC-V工具链前缀
# common.mk中默认是riscv64-linux-gnu-, 但有些环境(例如macOS上的brew)装的是riscv64-unknown-elf-
# 探测不到任何工具链时保留common.mk中的默认值, 命令行传入的TOOLPREFIX优先级最高:
#   make TOOLPREFIX=riscv64-linux-gnu-
DETECTED_TOOLPREFIX := $(shell \
	for p in riscv64-linux-gnu- riscv64-unknown-elf- riscv64-elf- riscv64-none-elf-; do \
		if command -v $${p}gcc >/dev/null 2>&1; then echo $$p; break; fi; \
	done)
ifneq ($(DETECTED_TOOLPREFIX),)
TOOLPREFIX = $(DETECTED_TOOLPREFIX)
endif

# QEMU 默认双核，也可切换到单核进行测试。
CPUNUM ?= 2
ifeq ($(PLATFORM),qemu)
ifneq ($(CPUNUM),1)
ifneq ($(CPUNUM),2)
$(error CPUNUM must be 1 or 2 for Lab 9 QEMU)
endif
endif
CFLAGS += -DNCPU=$(CPUNUM)
endif
TARGET = target/$(PLATFORM)
CFLAGS += -I$(TARGET)/user
ifneq ($(CACHE_BUFFERS),)
CFLAGS += -DN_BUFFER=$(CACHE_BUFFERS)
endif
ifeq ($(PLATFORM),vf2)
CFLAGS += -DVISIONFIVE2
endif
# 定义各模块路径
KernelPath = kernel
UserPath = user
USER_SOURCE ?= $(UserPath)/initcode.c
INIT_PROGRAM ?= shell
# 内核链接脚本
KERNEL_LD  = $(TARGET)/kernel/kernel.ld
# 用户程序链接脚本 (用户程序从USER_BASE = 0x1000开始执行)
USER_LD    = linker/user.ld
USER_TEST_LD = linker/user_test.ld
# 定义内核目标文件路径
ELFKernel = $(TARGET)/kernel/kernel-$(PLATFORM).elf
NakedKernel = $(TARGET)/kernel/kernel-$(PLATFORM).bin
# 定义用户程序的目标文件路径
ELFUser = $(TARGET)/user/initcode.elf
NakedUser = $(TARGET)/user/initcode.bin
# initcode数组的头文件 (由proc.c直接#include)
InitcodeHeader = $(TARGET)/user/initcode.h

# 收集内核源代码文件（.c和.S汇编文件）
KernelSourceFile = $(wildcard $(KernelPath)/*.c) $(wildcard $(KernelPath)/*.S)
KernelSourceFile += $(wildcard $(KernelPath)/*/*.c) $(wildcard $(KernelPath)/*/*.S)
# 生成目标文件（.o）路径列表
KernelOBJ = $(patsubst $(KernelPath)/%.S, $(TARGET)/kernel/%.o, $(filter %.S, $(KernelSourceFile)))
KernelOBJ += $(patsubst $(KernelPath)/%.c, $(TARGET)/kernel/%.o, $(filter %.c, $(KernelSourceFile)))
UserOBJ = $(TARGET)/user/initcode.o
UserAppSource = $(wildcard $(UserPath)/test_[1-4].c $(UserPath)/test_extra*.c $(UserPath)/shell.c)
UserAppNames = $(notdir $(basename $(UserAppSource)))
UserAppOBJ = $(addprefix $(TARGET)/user/,$(addsuffix .o,$(UserAppNames)))
UserAppELF = $(UserAppOBJ:.o=.elf)
UserSeedNames = $(filter-out test_extra%,$(UserAppNames)) $(filter test_extra%,$(INIT_PROGRAM))
UserSeedELF = $(addprefix $(TARGET)/user/,$(addsuffix .elf,$(UserSeedNames)))
UserLibOBJ = $(TARGET)/user/help.o $(TARGET)/user/syscall.o

# 磁盘映像由宿主工具格式化，存在时继续使用原映像。
HOSTCC ?= cc
MKFS = $(TARGET)/mkfs
DISKIMG ?= $(TARGET)/lab9-disk.img

# QEMU模拟器配置
QEMU     = qemu-system-riscv64  # 指定QEMU程序
QEMUOPTS = -machine virt -bios default -kernel $(ELFKernel)  # 使用OpenSBI启动S-mode内核
QEMUOPTS += -m 130M -smp $(CPUNUM) -nographic  # 物理内存从0x80000000到0x88200000
QEMUOPTS += -global virtio-mmio.force-legacy=on
QEMUOPTS += -drive "file=$(DISKIMG),if=none,format=raw,id=x0"
QEMUOPTS += -device virtio-blk-device,drive=x0,bus=virtio-mmio-bus.0

# 调试相关配置
GDBPORT ?= $(shell expr `id -u` % 5000 + 25000)
QEMUGDB = -gdb tcp:127.0.0.1:$(GDBPORT)

# 引入编译器生成的依赖文件(.d)
# CFLAGS中的-MD会为每个.o生成同名的.d文件, 里面记录了该目标文件依赖的所有头文件
# 不引入它们的话, 修改头文件(例如timer/type.h中的INTERVAL)不会触发重新编译
-include $(KernelOBJ:.o=.d) $(UserAppOBJ:.o=.d) $(UserLibOBJ:.o=.d)
# 切换用户程序时跳过前一个程序的依赖清单。
ifeq ($(shell cat "$(TARGET)/user/.source" 2>/dev/null),$(USER_SOURCE))
-include $(UserOBJ:.o=.d)
endif

# 运行目标：先构建再启动QEMU
.PHONY: build run debug disk user-programs clean
ifeq ($(PLATFORM),qemu)
run: build disk
	$(QEMU) $(QEMUOPTS)

# 调试目标：启动带GDB调试的QEMU
debug: build disk
	$(QEMU) $(QEMUOPTS) -S $(QEMUGDB)
else
run debug:
	@echo "PLATFORM=vf2: use U-Boot booti"
	@exit 1
endif

$(MKFS): tools/mkfs/mkfs.c tools/mkfs/mkfs.h | $(TARGET)
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -o $@ $<

user-programs: $(UserAppELF)

disk: $(MKFS) $(UserSeedELF)
	@if [ ! -f "$(DISKIMG)" ]; then \
		mkdir -p "$(dir $(DISKIMG))" && "$(MKFS)" "$(DISKIMG)" $(UserSeedELF); \
	fi

# 构建目标：创建输出目录并编译内核
build: $(TARGET) $(ELFKernel)
ifeq ($(PLATFORM),vf2)
build: $(NakedKernel)
endif

# 创建输出目录结构（如果不存在）
.PHONY: $(TARGET)
$(TARGET):
	@mkdir -p $(TARGET)/kernel
	@mkdir -p $(TARGET)/kernel/arch
	@mkdir -p $(TARGET)/kernel/boot
	@mkdir -p $(TARGET)/kernel/lock
	@mkdir -p $(TARGET)/kernel/lib
	@mkdir -p $(TARGET)/kernel/mem
	@mkdir -p $(TARGET)/kernel/trap
	@mkdir -p $(TARGET)/kernel/proc
	@mkdir -p $(TARGET)/kernel/fs
	@mkdir -p $(TARGET)/kernel/syscall
	@mkdir -p $(TARGET)/user

.PHONY: FORCE_BUILD_CONFIG
FORCE_BUILD_CONFIG:
$(TARGET)/.build-config: FORCE_BUILD_CONFIG | $(TARGET)
	@printf '%s\n' '$(CPUNUM)' '$(CACHE_BUFFERS)' '$(USER_SOURCE)' '$(TOOLPREFIX)' '$(INIT_PROGRAM)' | cmp -s - "$@" || \
		printf '%s\n' '$(CPUNUM)' '$(CACHE_BUFFERS)' '$(USER_SOURCE)' '$(TOOLPREFIX)' '$(INIT_PROGRAM)' > "$@"

$(KernelOBJ) $(UserOBJ) $(UserAppOBJ) $(UserLibOBJ): $(TARGET)/.build-config

# 编译规则：将汇编文件(.S)编译为目标文件(.o)
$(TARGET)/kernel/%.o: $(KernelPath)/%.S | $(TARGET)
	$(CC) $(CFLAGS) -c -o $@ $<

# 编译规则：将C文件(.c)编译为目标文件(.o)
$(TARGET)/kernel/%.o: $(KernelPath)/%.c | $(TARGET)
	$(CC) $(CFLAGS) -c -o $@ $<

# 编译用户态程序
$(UserOBJ): $(USER_SOURCE) | $(TARGET)
	$(CC) $(CFLAGS) -I$(UserPath) '-DINIT_PROGRAM="$(INIT_PROGRAM)"' -c -o $@ $(USER_SOURCE)
	@printf '%s\n' '$(USER_SOURCE)' > "$(TARGET)/user/.source"

$(TARGET)/user/%.o: $(UserPath)/%.c | $(TARGET)
	$(CC) $(CFLAGS) -I$(UserPath) -c -o $@ $<

$(UserAppELF): $(TARGET)/user/%.elf: $(TARGET)/user/%.o $(UserLibOBJ) $(USER_TEST_LD)
	$(LD) $(LDFLAGS) -s -static -T $(USER_TEST_LD) $< $(UserLibOBJ) -o $@

# 链接生成用户程序ELF (main位于USER_BASE, 由user.ld保证)
$(ELFUser): $(UserOBJ) $(USER_LD)
	$(LD) $(LDFLAGS) -T $(USER_LD) $(UserOBJ) -o $@

# 转换成平坦二进制映像: 第一个字节就是USER_BASE处的指令
$(NakedUser): $(ELFUser)
	$(OBJCOPY) -O binary $< $@

# 转换成内核可以直接使用的数组
$(InitcodeHeader): $(NakedUser)
	xxd -i -n target_user_initcode $< > $@

# proc.c会#include initcode.h, 因此它必须等待initcode生成完毕
$(TARGET)/kernel/proc/proc.o: $(InitcodeHeader)

# 不使用CFLAGS中的-MD，避免生成的依赖覆盖源链接脚本。
$(KERNEL_LD): linker/kernel.ld | $(TARGET)
	$(CC) -E -P -x c $(if $(filter vf2,$(PLATFORM)),-DVISIONFIVE2) $< -o $@

$(NakedKernel): $(ELFKernel)
	$(OBJCOPY) -O binary $< $@

# 链接生成内核ELF文件
$(ELFKernel): $(KernelOBJ) $(KERNEL_LD)
	$(LD) $(LDFLAGS) -T $(KERNEL_LD) $(KernelOBJ) -o $@

# 保留磁盘映像中已有的数据，只删除编译产物。
clean:
	rm -rf "$(TARGET)/kernel" "$(TARGET)/user" "$(MKFS)" "$(TARGET)/.build-config"
