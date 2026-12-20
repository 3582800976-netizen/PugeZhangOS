# 来源与增量说明

## 基础版本

本初稿从 `/home/zpg/Work/PugeZhangOSall` 的 2026-12-05 工作区复制。该目录由团队项目 Lab 9 整理，含此前开发板 RAM 盘移植增量。它已被用户移到原 Git 仓库之外，当前独立目录自身没有 Git 历史。本次保留原样快照 `reference/base-source.tar.gz` 和逐文件哈希 `base-manifest.json`，用于比较本次新增内容。

团队课程仓库最近提交为 `6a1d5c6a6fb5efe689e57a3ed144efa85c71d372`，历史摘要保存在 reference/project-git-history.txt。基础工作区包含该提交之后的 RAM 盘和 VF2 准备，不能将快照全部归于这个提交。

课程框架来自 ECNU OSLab。老师提供了目录结构、类型和实验接口，团队与 Agent 在其中填写功能。各模块源码上的来源注释指向本文，基础快照可以逐文件核对。原课程 README、原许可和参考注释保留在快照中。[课程仓库](https://gitee.com/christinaaa/ecnu-oslab-2026-task)

## 模块来源

| 文件范围 | 来源和用途 |
| --- | --- |
| kernel、user、tools/mkfs、linker、common.mk、Makefile 的已有部分 | 课程框架和团队 Lab 9/独立项目的实现，用于构成完整课程系统 |
| kernel/fs/sdio.c、kernel/fs/type.h 中 SDIO 部分 | 继承了原注释标出的 os-module/visionfive2-sd，当前构建未链接 SDIO 驱动 |
| kernel/arch、lib、trap 的 VF2 常量 | 上一轮按 JH7110 官方设备树核对，相关主源见下方 |
| tests/course_regression.py | 团队 lab9/tests/run-qemu-checks.py，本次仅改独立工程路径 |
| Linux ABI 入口、原始探针与交付工具 | 本次由 Codex 辅助新写，设计和测试见 DESIGN.md、AI_USE.md |

SDIO 原作者及具体许可需在正式发布前进一步核对，不能仅以外层 LICENSE 替代第三方许可。课程整体参考 xv6 的教学原理，已有模块仍需按教师框架历史核对更细的引用。本文保留已知来源，来源清单仍需本人审核。

## 官方参考

Linux 调用号与错误返回约定参考 Linux UAPI 和 Linux man-pages，没有复制 Linux 内核实现。[Linux 通用系统调用号](https://github.com/torvalds/linux/blob/master/include/uapi/asm-generic/unistd.h) · [write](https://man7.org/linux/man-pages/man2/write.2.html)

VF2 平台资料来自 Linux JH7110 设备树和 StarFive U-Boot 的板级配置。[JH7110 设备树](https://github.com/torvalds/linux/blob/master/arch/riscv/boot/dts/starfive/jh7110.dtsi) · [StarFive U-Boot 配置](https://github.com/starfive-tech/u-boot/blob/JH7110_VisionFive2_devel/include/configs/starfive-visionfive2.h)

官方比赛测试版本与镜像参考库的差异见 reference/official.lock.json。本次没有把官方测试源码改写为本队代码，也没有运行官方评测并产生分数。

## 本轮华东区域赛教学扩展

故障诊断、策略切换、页表观察、对照程序、边界测试和汇报生成由 Codex 辅助开发。沿用课程的进程、页表和 mmap 基础机制。首次适应、最佳适应和错误日志均为已有技术，本轮贡献为真实内核中的小规模对照、生命周期约束及可复现教学实验。

[Lefeuvre 等，Loupe，ASPLOS 2024](https://orbi.uliege.be/bitstream/2268/316427/1/3617232.3624861.pdf) 研究系统调用需求和缺失行为对应用的影响。本项目借鉴对照思路，仅用自建课程程序验证，未复制论文工具，也未复现论文的应用兼容性结果。

[Wilson 等，Dynamic Storage Allocation: A Survey and Critical Review，1995](https://www.cs.hmc.edu/~oneill/gc-library/Wilson-Alloc-Survey-1995.pdf) 综述分配策略、碎片和工作负载。本项目采用经典 first fit 与 best fit，实验对象为连续虚拟地址空隙，结论限定于所选申请序列。

[华东区域赛官方技术方案](https://gitlab.eduxiji.net/csc1/csc-os/os2026-regional/os2026-east-china-region/-/blob/main/2026年操作系统设计赛华东区域赛技术方案-1010.pdf) 用于赛事定位和交付核对，正式报名信息由成员确认。

## 实板设备树副本

artifacts/vf2-v1.3b.dtb 来自已烧录的 StarFive 官方 6.0.0 镜像，文件路径为 /boot/dtbs/6.12.5-starfive/starfive/jh7110-starfive-visionfive-2-v1.3b.dtb。[镜像发布页](https://github.com/starfive-tech/VisionFive2/releases/tag/6.0.0)。用于匹配原厂启动脚本和本板硬件，未将其计入本队实现。SHA-256 与保留内存比对见 evidence/board/dtb-comparison.json。设备树原作者、对应源码和许可需要随原 Linux 源工程一并核对，原有第三方审核要求仍适用。

原厂启动脚本涉及 OPP 和 CMA 的路径处理，核对了 [StarFive U-Boot 配置](https://raw.githubusercontent.com/starfive-tech/u-boot/JH7110_VisionFive2_devel/include/configs/starfive-visionfive2.h)。本轮改用卡中匹配的设备树，实际重启验证原六条路径警告消失，没有改写启动固件。
