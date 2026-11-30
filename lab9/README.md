# Lab 9：文件管理与全系统整合

Lab 9 把 Lab 8 的路径和 inode 接到用户程序。用户可以用文件描述符读写文件、切换工作目录、建立硬链接，再用 `fork` 和 `exec` 运行磁盘中的程序。课程框架来自 [Gitee 的 Lab 9 分支](https://gitee.com/christinaaa/ecnu-oslab-2026-task/tree/lab9) 提交 `8dc3abe1738c36574cb586e1437595d6ed21ab5c`，原始 105 个文件已核对。[老师的指导书](course/README.md)

## 启动

在 PugeZhang 仓库根目录执行：

```bash
make -C lab9/course run
```

看到 `pgos$ ` 就进入了用户态 Shell。可直接输入 `help`、`ls /`、`mkdir demo`、`cd demo` 和 `pwd`。输入 `/test_1 one two` 会从磁盘启动课上程序，并等它读入一行。输入 `exit` 退出 Shell，再按 `Ctrl+A`、松开、按 `X` 退出 QEMU。

默认镜像是 `target/qemu/lab9-disk.img`，由宿主 `mkfs` 写入 Shell 和老师的测试 ELF。再次运行会沿用磁盘上的内容，`make clean` 保留镜像。修改用户程序后，可用一个新镜像验证新版本，例如：

```bash
disk_dir=$(mktemp -d)
make -C lab9/course run DISKIMG="$disk_dir/lab9-disk.img"
```

可以用 `INIT_PROGRAM=test_1` 至 `INIT_PROGRAM=test_4` 让第一个进程直接启动相应用例。默认运行 Shell。

## 读代码的顺序

| 入口 | 职责 |
| --- | --- |
| [Makefile](course/Makefile) 和 [mkfs](course/src/mkfs/mkfs.c) | 编译和链接用户 ELF，将它们作为文件写进根目录 |
| [dentry.c](course/src/kernel/fs/dentry.c) | 绝对和相对路径、工作目录反查、创建、硬链接和解除链接 |
| [fs.c](course/src/kernel/fs/fs.c) 和 [device.c](course/src/kernel/fs/device.c) | 打开文件时分配内核文件对象，记录权限和偏移，并处理磁盘文件、目录与六种设备 |
| [sysfunc.c](course/src/kernel/syscall/sysfunc.c) | 实现 Lab 9 的 22 个系统调用，对文件描述符和用户地址作检查 |
| [proc.c](course/src/kernel/proc/proc.c) 和 [exec.c](course/src/kernel/proc/exec.c) | 创建子进程时继承文件和目录引用。运行新程序时验证 ELF、装入段和参数，再换进程的用户地址空间 |
| [console.c](course/src/kernel/lib/console.c) 和 [shell.c](course/src/user/shell.c) | 串口按行输入，Shell 把命令转换成系统调用或运行外部程序 |

两件事可以直接观察。复制或继承的描述符共享当前读取位置，所以子进程读过的字节，父进程会从后面接着读。删除文件名后，已打开的描述符仍然可用，最后一个引用关闭后 inode 和数据块才回收。

## 复测

```bash
python3 lab9/tests/run-qemu-checks.py
```

脚本在临时目录中使用新镜像，检验老师的四个用户程序、引用和 ELF 失败的边界，以及在 Shell 里创建目录、启动程序和重启读回。[日志与验收说明](docs/evidence/course-2026-11-30/README.md)

当前验证范围是 QEMU。加载器支持本课程使用的静态 RV64 ELF，Shell 支持基本内置命令和外部程序。动态链接、管道与重定向、实板及文件系统掉电恢复不在这次验证中。代码与测试有 Agent 参与。
