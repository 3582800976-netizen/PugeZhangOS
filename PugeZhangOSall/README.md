# PugeZhangOS

这是基于 ECNU OSLab 课程框架的 RISC-V 教学内核。当前源码来自本仓库的 `lab8/course/`，按内核、用户程序、宿主工具和链接布局组织。构建入口适配此目录。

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
│   ├── fs/        磁盘驱动、块缓存、位图、inode、目录项和路径
│   └── proc/      进程创建、上下文切换、调度和回收
├── user/          第一个用户程序和系统调用封装
├── tools/mkfs/    在宿主上生成虚拟磁盘镜像
├── linker/        kernel.ld 和 user.ld，定义内核及用户程序的链接布局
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

`make run` 默认使用两个 hart，启动时打印磁盘布局和 `[lab8] root ready`，列出根目录后，由用户程序打印 `hello, world!`。使用 `make run CPUNUM=1` 可切换到单 hart。退出 QEMU 时，先按 `Ctrl+A`，松开后按 `X`。

`make build` 生成 `target/qemu/kernel/kernel-qemu.elf`。`make disk` 创建默认的 `target/qemu/lab8-disk.img`（稀疏镜像），`make run` 会准备这两个文件后启动 QEMU。再次运行沿用同一个镜像，`make clean` 保留镜像。

## 阅读源码

- 启动时，OpenSBI 把执行权交给 [`kernel/boot/entry.S`](kernel/boot/entry.S)。入口准备栈，经过 `start.c` 进入内核的 `main()`。内核初始化内存、中断和进程，创建首个进程并进入调度器。见 [kernel/main.c](kernel/main.c) 和 [kernel/proc/proc.c](kernel/proc/proc.c)。
- 构建时，Makefile 把首个用户程序转换成 `initcode.h` 字节数组。内核创建首进程时把机器码放到用户地址空间，再由调度器选中它执行。见 [Makefile](Makefile) 和 [user/initcode.c](user/initcode.c)。
- 宿主工具创建镜像并预置根目录和两个文件。首个进程在内核中读出磁盘布局并找到根 inode。目录项按名字提供 inode 编号，inode 再把文件位置换成磁盘块号。见 [tools/mkfs/mkfs.c](tools/mkfs/mkfs.c)、[kernel/fs/fs.c](kernel/fs/fs.c)、[kernel/fs/dentry.c](kernel/fs/dentry.c) 和 [kernel/fs/inode.c](kernel/fs/inode.c)。
- 用户程序打印时执行 `ecall`。内核保存用户寄存器，根据调用编号分派请求，检查并复制用户字符串，再用串口输出。见 [kernel/trap/trap_user.c](kernel/trap/trap_user.c)、[kernel/syscall/syscall.c](kernel/syscall/syscall.c) 和 [kernel/syscall/sysfunc.c](kernel/syscall/sysfunc.c)。

当前内核包含用户态、虚拟内存、多进程调度和 Lab 8 的文件组织与路径查找。用户文件接口、通用程序加载、Shell 和开发板适配仍待后续实现。运行入口使用 QEMU 的 `virt` 平台。
