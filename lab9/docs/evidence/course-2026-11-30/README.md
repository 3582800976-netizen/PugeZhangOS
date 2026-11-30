# Lab 9 QEMU 验证记录

2026-11-30，使用 QEMU 5.1.0、OpenSBI 0.7 与 RISC-V GCC 13.3.0。使用 Gitee `lab9` 提交 `8dc3abe1738c36574cb586e1437595d6ed21ab5c` 提供的框架与四个原始程序。

在仓库根目录执行：

```bash
python3 lab9/tests/run-qemu-checks.py --logs /tmp/lab9-qemu-logs
```

脚本用临时目录和新磁盘分别执行课程测试。交互用例通过 QEMU 串口收发文字。Shell 的第二次启动沿用第一轮的磁盘。日志去掉了回车和 NUL 字符。

| 场景 | 复核项 | 日志 |
| --- | --- | --- |
| 课程程序 1，单核和双核 | 从磁盘加载 ELF，四个参数完整，标准输入、输出和错误流 | [单核](test_1-cpu1.log) · [双核](test_1-cpu2.log) |
| 课程程序 2 | 创建文件、写入、seek 后读回末尾 50 字节，读取目录项 | [日志](test_2-cpu2.log) |
| 课程程序 3 | 相对路径、多级目录、工作目录、硬链接共享内容与解除链接 | [日志](test_3-cpu2.log) |
| 课程程序 4 | 设备目录、`zero`、`null` 和 `gpt0` 问答 | [日志](test_4-cpu2.log) |
| 边界 | BSS 清零，权限检查，关闭与 `dup`，跨进程共享偏移，删除后仍能用已打开描述符，坏 ELF 与用户地址返回失败 | [日志](test_extra_io-cpu2.log) |
| 用户 Shell | 串口命令、创建和切换目录、运行磁盘程序、建立链接并读取 | [日志](shell-cpu2.log) |
| 同盘重启 | 再次找到创建的目录和文件内容 | [日志](shell-remount-cpu2.log) |

[汇总](summary.txt)显示 8 项场景全部通过。另将 `PugeZhangOSall/` 复制到空的临时目录，从零构建镜像并用双核 QEMU 跑通同一套 Shell 交互。[独立目录日志](standalone-cpu2.log)

QEMU 检查覆盖静态 RV64 ELF 和本课程的文件系统。VisionFive 2 实板及写入进行中的掉电恢复仍待验证。
