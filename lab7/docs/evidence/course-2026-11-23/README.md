# Lab 7 QEMU 验证记录

日期为 2026-11-23。使用 QEMU 5.1.0、OpenSBI 0.7 和 RISC-V GCC 13.3.0。课程起点为 Gitee `lab7` 提交 `393b5226eee758f16f607c22d36faaf3649c5c50`。

在仓库根目录执行以下命令复跑。每次使用临时源码目录和独立镜像，测试结束后由脚本关闭 QEMU。

```bash
python3 lab7/tests/run-qemu-checks.py --logs /tmp/lab7-qemu-logs
```

| 检查 | 结果与判断依据 | 原始构建和串口输出 |
| --- | --- | --- |
| 课程用例 1，单核 | 读出超级块，块大小与数据区边界和宿主镜像一致 | [superblock-cpu1.log](superblock-cpu1.log) |
| 课程用例 1，双核 | 两个 hart 启动，默认缓存配置下仍能读出布局并进入用户态 | [superblock-cpu2.log](superblock-cpu2.log) |
| 课程用例 2，双核 | 数据块和 inode 分配序号正确，分批释放后相应位清零；宿主镜像中两个位图最终均为零 | [bitmap-cpu2.log](bitmap-cpu2.log) |
| 课程用例 3，双核 | 清缓存后读回 `ABCDEFGH`，宿主镜像中块 5000 的字节一致；六组活跃和不活跃链表状态与预期一致 | [buffer-cpu2.log](buffer-cpu2.log) |
| 额外边界，双核 | 验证缓存满、重复及跨进程句柄、进程退出回收、跨页错误和超过 4 GiB 的读写。宿主在对应偏移也读到写入字节 | [guards-cpu2.log](guards-cpu2.log) |
| 截断镜像，双核 | 保留超级块并缩短镜像，内核发现容量不符，在进入用户态前报告预期错误 | [truncated-disk-cpu2.log](truncated-disk-cpu2.log) |

[测试汇总](summary.txt)记录六项通过。课程三个程序从原始指导书提取，缓存测试使用 8 个条目。测试覆盖 QEMU 的 legacy VirtIO 路径，VisionFive 2 的 SDIO 行为仍待实板验证。链接器对中间用户 ELF 的 RWX 段有警告，实际首用户代码页由内核设为可读、可执行，用户链接脚本禁止可写静态数据。
