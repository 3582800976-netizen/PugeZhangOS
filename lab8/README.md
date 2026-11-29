# Lab 8：文件系统的数据组织与层次结构

Lab 8 在 Lab 7 的块设备、缓存和位图之上实现 inode、目录项和绝对路径。老师的 [Lab 8 分支](https://gitee.com/christinaaa/ecnu-oslab-2026-task/tree/lab8) 对应提交 `0071e8444ce176ffa7132b3cc672bd7f626e6ed4`。已核对原始版本的 94 个文件，框架放在 `course/`。[老师的指导书和四组用例](course/README.md)

## 运行

在 PugeZhang 仓库根目录执行：

```bash
make -C lab8/course run
```

Makefile 先编译内核和宿主的 `mkfs`，再启动 QEMU。默认镜像是 `lab8/course/target/qemu/lab8-disk.img`。首次创建时会写入根目录、`.`、`..`、`ABCD.txt` 和 `abcd.txt`。再次运行会沿用已存在的镜像。`make clean` 保留镜像。启动成功会打印 `[lab8] root ready`、根目录内容和 `hello, world!`。退出时先按 `Ctrl+A`，再按 `X`。

## 从名称找到文件内容

| 模块 | 负责什么 |
| --- | --- |
| [宿主 mkfs](course/src/mkfs/mkfs.c) | 创建带初始目录和文件的稀疏磁盘镜像，标记已经占用的块和 inode 位 |
| [fs 初始化](course/src/kernel/fs/fs.c) | 从第 0 块读超级块，验证根 inode 并打印根目录 |
| [inode](course/src/kernel/fs/inode.c) | 保存文件大小、类型、索引和内核引用。查找或扩展文件时按逻辑块号选择直接、一级间接或二级间接索引 |
| [目录和路径](course/src/kernel/fs/dentry.c) | 目录项把名称映射到 inode 编号。解析绝对路径时从根开始，每次查一个名称。目录删除后可复用留下的槽位 |
| [块缓存](course/src/kernel/fs/buf.c) 和 [位图](course/src/kernel/fs/bitmap.c) | 沿用 Lab 7 的同步写盘和缓存复用。Lab 8 默认 128 个缓存槽，避免大文件把 Lab 6 留给内核的物理页池耗尽 |

可以从根目录里的一项 `ABCD.txt` 开始读。目录项给出 inode 1，inode 记录文件长度和两个数据块的位置；读取走 inode、缓存和磁盘驱动。Lab 8 仍在内核中调用这些接口，Lab 7 的原始块测试调用保留在 Lab 7 独立阶段。用户文件描述符、文件系统调用和从文件加载程序由 Lab 9 接入。

## 验证

```bash
python3 lab8/tests/run-qemu-checks.py
```

脚本把老师的四段实验代码放到各自的临时内核中，使用独立磁盘。指导书第二项最后一次读盘的对象由 `ip_1` 改为实际写入的大文件 `ip_2`，五个连续页的假设改用静态测试缓冲区。大文件体量仍为 174,940,000 字节。还检查单核和双核启动、目录空槽和路径边界，以及重启后沿原路径读回文件。[运行与证据](docs/evidence/course-2026-11-29/README.md)

这是 QEMU 验证。VisionFive 2 实板、崩溃恢复和完整课程交付仍待验证。代码和测试有 Agent 参与。
