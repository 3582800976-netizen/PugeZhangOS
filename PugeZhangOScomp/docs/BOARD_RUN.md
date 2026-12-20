# VisionFive 2 首次实机运行记录

> 最新验收结果为新版设备树完整冷启动通过，默认卡启动、四核、Shell、两个演示及原 Linux 回退均已验证。早期章节保留当时的操作与限制，当前状态以末尾“新版配置完整冷启动验收”及 cold-boot-current-dtb-summary.json 为准。实体复位偶发认卡失败仍未解决。

本轮已在 4GB VisionFive 2 上启动比赛版内核。启动与检查原文见 evidence/board/serial-20261218T164440Z.log，结果与校验值见 evidence/board/runtime-summary.json。早期准备日志保留在同目录。

## 实际启动过程

板卡从原有 microSD 卡启动到 U-Boot。固件为 OpenSBI v1.2 和 U-Boot 2021.10（2025-09-15）。复位后在倒计时发送空格，停在 StarFive #。Linux 的默认 root 密码验证失败，因此后续在 U-Boot 中操作，无需 Linux 登录。

通过 bdinfo 核对 4GiB DRAM 从 0x40000000 开始，固件保留区为 0x40000000–0x4003ffff，U-Boot 重定位地址为 0xf7efd000。卡设备为 mmc1，分区 1、2 为固件，3 为 EFI，4 为根文件系统。实际设备树位于第三分区 /dtb/starfive/jh7110-starfive-visionfive-2-v1.3b.dtb，37952 字节。

先加载设备树，再通过串口 YMODEM 将 artifacts/kernel-vf2.bin 传入内存。U-Boot 端的实际命令如下。

```text
mmc dev 1
load mmc 1:3 0x50000000 /dtb/starfive/jh7110-starfive-visionfive-2-v1.3b.dtb
fdt addr 0x50000000
fdt rsvmem print
fdt print /reserved-memory
setenv fdt_high 0xffffffffffffffff
loady 0x40200000 115200
```

loady 等待时释放串口终端，由主机 sb -b -k 发送内核。发送程序与终端须轮流持有串口。文件实际大小为 2194032 字节，发送后板上 CRC32 与主机均为 ac33c171。内核和设备树均放入 RAM，本次没有执行 mmc write、fatwrite、SPI 写入或 saveenv。

```text
crc32 0x40200000 0x217a70
booti 0x40200000 - 0x50000000
```

## 实际结果

四个 U74 hart（1–4）启动，内核报告 DTB 为 0x50000000、管理区为 0x40200000–0x48200000。2MB RAM 文件系统初始化后出现 pgos$。

- ls / 列出课程程序和两个演示。
- mkdir boarddemo 后可在 ls / 中读到新目录。
- diag 的三个子进程状态依次为 0、1、0，最终 PASS。
- memview 与 memview 2 4 3 均 PASS，呈现两种策略的相反结果。
- memview 17 显示参数错误，返回 Shell。
- test_2 完成文件写入及定位读回。
- test_3 完成相对路径、硬链接、删除操作，返回 Shell。

这是首轮实机启动与针对性检查，不等同于完整实机回归。26 项 QEMU 运行和 1 项板卡编译仍按原 summary.json 独立统计。

## 首轮临时启动的边界

这是 U-Boot 通过 RAM 临时启动。重启后仍按原来的卡与固件启动，尚未配置上电自动进入 PugeZhangOS。课程文件系统也在 RAM 中，重启后本次创建的文件消失。后续若要持久启动，需要将内核文件保存到卡上并安排启动配置，届时单独记录写入范围和回退方式。

本机串口配置为 minicom -o vf2，115200、8N1、无软硬件流控。检查结束后已释放主机串口，开发板停留在 pgos$。退出主机串口终端不会关闭开发板。

## 卡上默认启动已完成

后续登录原卡 Linux，使用该镜像预设的 user 账号。内核传输到 /tmp 后，SHA-256 与电脑文件相同，再写入 /boot/pgos/kernel-vf2.bin。原设备树复制到 /boot/pgos/vf2-v1.3b.dtb。保存原启动配置到 /boot/pgos-original-boot-20261219，电脑 evidence/board 中也保留 original-extlinux.conf 和 original-uEnv.txt。

extlinux.conf 保留 Ubuntu 的 l0、l0r，新增 pgos 条目并设为默认。uEnv.txt 将 fdt_addr_r 从 0x46000000 改为 0x50000000，避开内核管理内存。未写板载 SPI 固件或分区表。实际安装脚本副本为 evidence/board/installer-used.py。

执行 Linux 的 sudo reboot，观察到菜单自动选择第三项 PugeZhangOS，从卡读取 2194032 字节内核及设备树，四核启动进入 pgos$。再次执行 diag、memview、memview 2 4 3 全部通过。详细结果为 evidence/board/persistent-runtime-summary.json，原始日志为 serial-20261218T181138Z.log。记录时间以电脑 UTC 为准，板上 Linux 时间未校准。

内核文件现已持久保存在卡上，正常软件重启已经验证。运行期间的文件系统仍为 RAM 盘，创建的文件在重启后消失。断电冷启动及安装后原 Linux 菜单入口尚未单独复测。

### 恢复原来的启动配置

菜单第一、二项仍为 Ubuntu 及恢复模式。在 Linux 中执行以下命令可恢复原配置，保留新增内核文件。

```bash
sudo cp /boot/pgos-original-boot-20261219/extlinux.conf /boot/extlinux/extlinux.conf
sudo cp /boot/pgos-original-boot-20261219/uEnv.txt /boot/uEnv.txt
sync
sudo reboot
```

原卡的 Linux 镜像预设账号为 user，密码为 starfive，已获用户明确授权并实际登录成功。课程教程中的 root 登录未通过。这些是镜像公开预设值，用户以后自行修改后应以实际账号为准。

### 维护与已知限制

Ubuntu 的 u-boot-update 会重新生成 extlinux.conf，系统更新可能移除自定义入口。当前没有修改更新机制，更新后需要核对菜单并重新添加 pgos。原配置备份可用于回退。

U-Boot 读取本项目复制的设备树时输出六次 FDT_ERR_NOTFOUND 路径警告，随后内核正常启动。本轮检查覆盖串口、四核、RAM 文件系统和两个演示，全部外设及设备树修补逻辑尚未验证。早期复位曾有读卡超时，不能由一次正常重启推断所有冷启动条件均可靠。

串口监听曾只拦截一次倒计时，本轮已修复并检查连续启动与分块提示识别。验证默认启动时关闭自动拦截，确认无需主机发送命令便进入内核。结束后已释放串口，开发板停在 pgos$，可用 minicom -o vf2 查看。

## 断电后启动观察

用户按步骤断开两路 USB，先接串口模块、后接开发板电源，确认已供电。等待期间原一小时监听到时退出，因此未保存完整上电日志。重新连接后收到部分 SPL 输出，发送空行即得到 pgos$，没有向板子发送加载或启动内核命令。diag 和两组 memview 再次通过。结果见 evidence/board/cold-start-summary.json。该记录确认用户所述断电上电后的系统状态，完整连续冷启动日志仍待补录。

## Linux 回退复测的当前阻塞

选择原 Linux 前的实体复位再次触发 dwmci_s Response Timeout 与 BOOT fail 0xffffffff，未到菜单，未发送选择指令。见 evidence/board/fallback-attempt-summary.json。当前尚不能将原 Linux 回退标记为通过。实体复位认卡不稳定，完整断电后的启动以及 Linux 正常软件重启此前曾成功，后续应分别记录三种启动方式。

## 原 Linux 回退与设备树警告处理结果

完整断电后上电，串口记录程序在启动菜单仅选择一次第一项 Ubuntu，没有修改默认条目。Linux 6.12.5-starfive 成功启动，并用已授权的 user 账号登录。检查 /boot 挂载、内核文件 SHA-256 和系统架构均通过。证据见 evidence/board/fallback-runtime-summary.json 与 fallback-20261219T081912Z.log。这补齐了原 Linux 入口的实际回退验证。

比对两份设备树发现，原精简版缺少 opp-312500000、opp-417000000、opp-625000000、opp-1250000000 和 /reserved-memory/linux,cma。原厂启动配置会处理这些路径，与原先六条查找警告相符。参考 StarFive U-Boot 的 include/configs/starfive-visionfive2.h，路径与内存范围核对结果见 evidence/board/dtb-comparison.json。

选择原卡 /boot/dtbs/6.12.5-starfive/starfive/jh7110-starfive-visionfive-2-v1.3b.dtb，模型为 VisionFive 2 v1.3B，58144 字节。电脑对照检查其所有保留内存范围均在 0x40200000–0x48200000 之外，再备份旧副本到 /boot/pgos/vf2-v1.3b.before-vendor-fix.dtb，仅替换 /boot/pgos/vf2-v1.3b.dtb。原 Linux 的文件未更改。最终副本也保存在 artifacts/vf2-v1.3b.dtb。

正常软件重启后，菜单自动选择 PugeZhangOS，加载新设备树，六条 FDT_ERR_NOTFOUND 警告消失，四核启动。diag、两组 memview 和 test_2 文件读写再次通过。

当前尚未对更换设备树后的配置完成完整连续的冷启动录制。此前旧配置的断电上电后运行观察仍有效，但不可代替当前配置的冷启动测试。实体复位曾多次在 BootROM/SPL 读卡阶段失败，此问题尚未修复；SPI 环境 bad CRC 警告也仍存在，当前使用默认环境。原 Linux 回退验证不代表这些可靠性问题已解决。

原精简设备树可在 Linux 中用下面命令恢复。先明确需要回退设备树，再执行，避免覆盖当前验证通过的副本。

```bash
sudo cp /boot/pgos/vf2-v1.3b.before-vendor-fix.dtb /boot/pgos/vf2-v1.3b.dtb
sync
```

## 新版配置完整冷启动验收

2026-12-20，用户按步骤完整断电，先接串口后给开发板供电。独立只读记录进程在上电前就绪，未发送字符、拦截倒计时或选择菜单。完整保存 SPL、OpenSBI、U-Boot、卡上内核及新版设备树加载、四核启动、文件系统初始化到 pgos$ 的连续日志。新版设备树为 58144 字节，位于 0x50000000，原六条 FDT_ERR_NOTFOUND 没有出现。

完整启动原文为 evidence/board/cold-boot-current-dtb-startup-only.log。在保存这份启动原文后，再发送 diag、memview、memview 2 4 3，三项检查均通过，返回 Shell。包含交互的原文为 cold-boot-20261220T022834Z.log，机器可读结果为 cold-boot-current-dtb-summary.json。记录器代码及启动阶段状态也保存在同目录。

至此，卡上默认启动、当前设备树的完整冷启动、原 Linux 登录回退、正常软件重启返回、四核与主要演示的这一轮验收已经完成。仅证明当前配置的一次完整冷启动成功，未进行反复断电压力测试或全部外设验收。之前实体复位读卡失败、原 SPI 环境 bad CRC 提示仍保留为已知限制，没有通过写入固件或掩盖输出处理。

开发板当前继续运行 PugeZhangOS，主机串口记录已停止，可用 minicom -o vf2 接管查看。运行文件系统为 RAM 盘，文件持久化属于后续工作。
