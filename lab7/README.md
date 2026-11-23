# Lab 7：文件系统之磁盘管理

Lab 7 在 Lab 6 的进程和内存管理上加入磁盘块读写、缓冲缓存和位图分配。课程框架来自 [Gitee 的 Lab 7 分支](https://gitee.com/christinaaa/ecnu-oslab-2026-task/tree/lab7) 的提交 `393b5226eee758f16f607c22d36faaf3649c5c50`。导入时核对了 94 个原始文件。进入 [老师的指导书](course/README.md) 可查看接口、三组验收程序和预期输出图。

## 运行

在仓库根目录执行：

```bash
make -C lab7/course run
```

Makefile 用 RISC-V 工具链构建内核，用宿主 C 编译器构建 `mkfs`。首次运行时，`mkfs` 创建 `lab7/course/target/qemu/disk.img`，QEMU 将镜像接到 VirtIO 块设备。课程默认数据区是 5 GiB，镜像以稀疏文件创建，空白区域读出来是零。再次运行会使用同一个镜像，`make clean` 保留镜像中的已有数据。

正常启动时会打印 `disk layout information:`、五个区域的块号范围，以及默认用户程序的 `hello, world!`。退出 QEMU 先按 `Ctrl+A`，松开后按 `X`。可用 `CPUNUM=1` 切换到单核，用 `make -C lab7/course disk` 只生成镜像。

## 按运行顺序看代码

| 阶段 | 文件 | 职责 |
| --- | --- | --- |
| 制作磁盘 | [Makefile](course/Makefile) 和 [mkfs.c](course/src/mkfs/mkfs.c) | 写好第 0 块中的超级块，建立两个位图、inode 区和数据区 |
| 接好设备 | [main.c](course/src/kernel/main.c)、[kvm.c](course/src/kernel/mem/kvm.c) 和 [plic.c](course/src/kernel/trap/plic.c) | 初始化设备，映射设备寄存器，打开磁盘完成中断 |
| 读取磁盘 | [proc.c](course/src/kernel/proc/proc.c)、[fs.c](course/src/kernel/fs/fs.c) 和 [virtio.c](course/src/kernel/fs/virtio.c) | 首个进程在内核中读取第 0 块，等待 I/O 时可睡眠，磁盘完成后由中断唤醒 |
| 管理块 | [buf.c](course/src/kernel/fs/buf.c) 和 [bitmap.c](course/src/kernel/fs/bitmap.c) | 同一磁盘块共享一份缓存，用两条链表和引用数管理条目。位图记录资源是否使用，修改后立即写盘 |
| 提供测试接口 | [sysfunc.c](course/src/kernel/syscall/sysfunc.c) | 接入老师要求的 11 个系统调用，检查地址、磁盘块号和进程持有的句柄 |

块句柄由内核分配给当前进程。用户可以在几次系统调用之间保留缓存引用，实际读写时才拿睡眠锁，退出时统一归还引用。这样能保留老师实验里的 get、read/write、put 顺序，并验证旧句柄及其他进程的句柄会被拒绝。

## 验证与边界

```bash
python3 lab7/tests/run-qemu-checks.py
```

脚本从指导书提取三组原始程序，分别核对超级块、数据块和 inode 位图、写盘读回和六个 LRU 状态。额外检查缓存耗尽、句柄释放、无效的跨页缓冲区、超过 4 GiB 的磁盘偏移及截断镜像。每组在临时目录使用新镜像。[运行记录](docs/evidence/course-2026-11-23/README.md)

当前在 QEMU `virt` 的 legacy VirtIO 模式验证。VisionFive 2 平台常量和实板存储仍待验证。Lab 7 管理块和 inode 编号，目录、路径和用户文件接口由后续实验接入。设备报告实际 I/O 错误时，课程驱动仍会停止内核并报告错误。

默认缓存条目数量表示记录上限，数据页从内核页池按需申请。页池用尽时，可以用 `SYS_flush_buffer` 释放未被引用的缓存页。

原始框架的构建首先在 `proc/type.h` 的 `spinlock_t` 声明处失败，Makefile 也缺镜像规则。本项目继承已验证的 [Lab 6 课程实现](../lab6/course/README.md)，保留老师 Lab 7 的 `fs/` 层和调用编号。代码与验证有 Agent 参与。
