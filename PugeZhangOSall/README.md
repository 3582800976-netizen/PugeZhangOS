# PugeZhangOS

这是基于 ECNU OSLab 课程框架的 RISC-V 教学内核。当前源码来自本仓库的 `lab9/course/`，按内核、用户程序、宿主工具和链接布局组织。构建入口适配此目录。

```text
PugeZhangOSall/
├── kernel/
│   ├── main.c     初始化内核并启动调度器
│   ├── boot/      启动入口与每个 hart 的启动栈
│   ├── arch/      RISC-V 寄存器、平台常量和 SBI 固件接口
│   ├── lib/       串口、打印、CPU 信息和基础工具
│   ├── lock/      自旋锁和睡眠锁
│   ├── mem/       物理页、页表、用户内存、堆和映射
│   ├── trap/      内核与用户态的切换、异常、时钟和外部中断
│   ├── syscall/   系统调用分发、参数检查和处理
│   ├── fs/        磁盘、块缓存、inode、目录、文件对象和设备
│   └── proc/      进程创建、调度、ELF 加载和资源回收
├── user/          Shell、课程程序、首个进程和系统调用封装
├── tools/mkfs/    在宿主上生成虚拟磁盘镜像
├── linker/        内核、首个进程和用户 ELF 的链接脚本
├── Makefile       编译并启动 QEMU
├── common.mk      交叉编译工具和编译参数
└── LICENSE        课程框架许可
```

## 启动

在装有 GNU Make、宿主 C 编译器、RISC-V 交叉工具链（GCC、`ld` 和 `objcopy`）、`xxd` 和 `qemu-system-riscv64` 的 Linux 或 WSL 终端运行。QEMU 使用它提供的默认 OpenSBI 固件。

```bash
cd /home/zpg/Work/PugeZhang/PugeZhangOSall
make run
```

`make run` 默认使用两个 hart，启动后出现 `pgos$ `。可以输入 `help`、`ls /`、`mkdir demo`、`cd demo` 和 `pwd`。用 `make run CPUNUM=1` 切换到单 hart。输入 `exit` 结束 Shell，再按 `Ctrl+A`、松开、按 `X` 退出 QEMU。

`make build` 生成 `target/qemu/kernel/kernel-qemu.elf`。`make disk` 创建 `target/qemu/lab9-disk.img` 并放入 Shell 和四个课程 ELF。再次运行沿用同一个镜像，`make clean` 保留镜像。用 `make run INIT_PROGRAM=test_1` 可直接启动老师的第一个程序。修改用户源码后，给 `DISKIMG` 一个新的镜像路径才能看到该版本写入磁盘。

## 阅读源码

- 启动时，OpenSBI 把执行权交给 [`kernel/boot/entry.S`](kernel/boot/entry.S)。入口准备栈，经过 `start.c` 进入内核的 `main()`。内核初始化内存、中断和进程，创建首个进程并进入调度器。见 [kernel/main.c](kernel/main.c) 和 [kernel/proc/proc.c](kernel/proc/proc.c)。
- 构建时，Makefile 把首个用户程序转换成 `initcode.h` 字节数组。内核创建首进程时把机器码放到用户地址空间，再由调度器选中它执行。见 [Makefile](Makefile) 和 [user/initcode.c](user/initcode.c)。
- 宿主工具创建磁盘并放入 ELF。内核从磁盘读出根目录并建立 `/dev`，首个进程通过 `fork` 和 `exec` 把 Shell 装入子进程。见 [tools/mkfs/mkfs.c](tools/mkfs/mkfs.c)、[kernel/fs/fs.c](kernel/fs/fs.c)、[user/initcode.c](user/initcode.c) 和 [kernel/proc/exec.c](kernel/proc/exec.c)。
- Shell 通过系统调用请求打开、读写和运行程序，内核根据文件描述符找到文件对象或设备。见 [user/shell.c](user/shell.c)、[kernel/syscall/sysfunc.c](kernel/syscall/sysfunc.c) 和 [kernel/fs/device.c](kernel/fs/device.c)。

当前内核支持课程用的静态 RV64 ELF、文件操作和基本 Shell。动态加载、管道和重定向未实现，开发板和掉电恢复待验证。运行入口使用 QEMU 的 `virt` 平台。
