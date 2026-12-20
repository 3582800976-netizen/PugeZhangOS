# 本次本地验证证据

`make check` 在隔离临时副本运行，记录了 26 项 QEMU 场景和 1 项 VF2 交叉编译。summary.json 保存 UTC 起止时间、环境和被测源码 SHA-256。日志为原始编译及串口输出。

每种存储各包含课程测试、I/O 边界、内存边界、诊断生命周期、单/双核演示、Shell，以及 VirtIO 重挂载或 RAM 重启。另有两项 Linux 单/双核探针和一项 VF2 编译。

`*-demo-cpu*.log` 含两组策略对照和非法参数后再次运行。`*-test_extra_diag-cpu2.log` 应有三条未知调用记录，涵盖父进程、子进程和成功 exec。`*-test_extra_mem-cpu2.log` 应含 [mem-edge] PASS。`experiments.json` 从原始串口提取实验指标。

运行结束时测试器终止常驻 QEMU，日志中的 signal 15 属于该收尾动作。出现 PASS 的前提是相应检查全部成立。VF2 记录只证明交叉编译。kind=local-regression，official_score=null。

assets 中的终端图片由日志原文绘制，用于 PPT 展示，可回溯到对应日志，未添加模拟运行结果。
