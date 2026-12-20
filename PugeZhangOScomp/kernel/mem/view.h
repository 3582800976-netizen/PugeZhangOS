/* SPDX-License-Identifier: GPL-2.0-only
 * PugeZhangOS 教学扩展，使用 Codex 辅助实现。内核和用户程序共享这些常量。
 */
#pragma once

#define MEMVIEW_PAGES 16
enum memview_mode {
    MEMVIEW_QUERY = 0, // 读当前进程的页表，最低位对应 MMAP_BEGIN
    MEMVIEW_FIRST = 1, // 窗口内首次适应
    MEMVIEW_BEST  = 2, // 窗口内最佳适应
    MEMVIEW_RESET = 3, // 恢复完整 mmap 区域和默认首次适应
};
