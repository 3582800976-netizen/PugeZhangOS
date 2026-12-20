# PugeZhangOS 华东区域赛工程初稿

以 ECNU OSLab 课程框架为基础的 RV64 教学操作系统，方向为操作系统原理赛道的内核实现。已具备启动、内存、进程、系统调用、静态 ELF、文件系统和 Shell，增加系统调用故障诊断和内存分配策略可视化。设计重点为完整流程、可解释行为和可重复实验。

本次本地复测通过 26 项 QEMU 运行场景及 1 项 VisionFive 2 交叉编译。具体环境、时间、源码 SHA-256 与结果见 [测试记录](evidence/summary.json)。开发板已完成卡上默认启动配置、正常重启及针对性检查，见 [实机记录](docs/BOARD_RUN.md)。赛事平台提交和成绩仍待验证。

## 快速运行

Linux/WSL 需要 make、宿主 C 编译器、riscv64-linux-gnu-gcc/binutils、Python 3、xxd、QEMU。

```bash
make demo CPUNUM=2
# 等待 pgos$ 后逐行输入
# diag
# memview
# memview 2 4 3
# exit
```

`make demo` 使用重启恢复初始内容的 RAM 盘，进入真实课程 Shell。`diag` 对比缺失接口的备用路径、强依赖路径和真实 dup，预期退出状态依次为 0、1、0。`memview` 比较首次适应与最佳适应，第二组参数展示首次适应更合适的情况。演示中的 NO 表示当前连续空闲空间不足，最后 PASS 表示行为符合检查。

```bash
make all                         # 生成 kernel-rv
make run                         # 默认 VirtIO 持久化磁盘
make PROFILE=linux-smoke STORAGE=ram run
make check                       # 临时副本运行测试，更新 evidence
make package                     # 检查被测源码后打包
```

用户程序退出后 init 常驻。按 Ctrl+A，松开后按 X 退出 QEMU。VirtIO 已有镜像保留已有文件，新增程序演示优先使用 `make demo`。

## 完整架构

```text
PugeZhangOScomp/
├── kernel/
│   ├── boot/          固件入口、栈、S-mode 初始化
│   ├── arch/          RISC-V 寄存器、SBI、hart 编号
│   ├── lib/           UART、打印、控制台和基础函数
│   ├── lock/          自旋锁与睡眠锁
│   ├── mem/           物理页、Sv39、用户内存、堆和映射
│   ├── trap/          异常、中断、时钟、内核与用户态切换
│   ├── proc/          进程、调度、fork、wait 和静态 ELF
│   ├── syscall/       课程接口与最小 Linux ABI 验证入口
│   ├── fs/            块缓存、inode、目录、文件、VirtIO 和 RAM 盘
│   └── main.c         初始化与启动调度器
├── user/              课程 Shell、用户程序和 Linux ABI 自建验证程序
├── tools/mkfs/        课程文件系统格式化工具
├── linker/            内核及用户程序的地址布局
├── tests/             自动串口回归与已有课程检查
├── scripts/           打包和校验
├── docs/              设计、来源、AI 使用披露、提交缺口与答辩提纲
├── evidence/          本次真实日志和机器可读结果
├── reference/         基础源码快照、校验值、官方版本和已有开发历史
├── dist/              make package 生成的交付压缩包
├── Makefile           构建、启动、检查与打包
├── Dockerfile         自用构建和复测环境
└── LICENSE            继承的 GPL v2 许可原文
```


## 阅读顺序

先读 [整体设计](docs/DESIGN.md)，再读 [创新点与实验分析](docs/EXPERIMENTS.md)、[验证状态](docs/READINESS.md) 和 [讲稿与答辩](docs/DEFENSE.md)。来源与 AI 参与分别见 [SOURCES](docs/SOURCES.md) 和 [AI_USE](docs/AI_USE.md)。[五页 PPT](docs/PugeZhangOS_三分钟模拟汇报.pptx) 与 [Word 讲稿](docs/PugeZhangOS_三分钟模拟汇报讲稿.docx) 已同步。

## 移植与许可

`make PLATFORM=vf2` 生成板卡 RAM 盘内核，已实机进入 Shell 并运行两个演示。卡上已配置默认启动项并验证正常重启，原 Linux 回退已验证，设备树路径警告已消除；新设备树的完整冷启动也已验证；实体复位认卡偶发超时仍待排查。Linux 验证配置覆盖 dup、write、getpid、exit 及部分错误语义，使用自建原始 RV64 程序。Linux ELF 启动栈、libc 和 Ext4 尚未实现。Dockerfile 已提供，本机容器构建待验证。

代码保留 GPL v2 原许可和第三方来源标注，设计材料采用 CC-BY-SA 4.0。团队信息、来源审核、AI 交互导出和正式赛事托管记录需要本人核对。目录当前未建立独立 Git 仓库。

## 本轮交付

[交付检查与复现说明](docs/DELIVERY.md) 汇总本轮改动、验证及待人工确认项。新版压缩包为 [v0.2 华东赛初稿](dist/PugeZhangOScomp-v0.2-east-draft.tar.gz)，同目录附 SHA-256 校验文件。
