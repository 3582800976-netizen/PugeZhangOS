/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
#include "mod.h"
#include "../proc/mod.h"

#define BACKSPACE 0x100
#define Ctrl(x) ((x)-'@')

static console_t cons;

void cons_init()
{
	spinlock_init(&cons.lk, "console");
	cons.read_idx = 0;
	cons.writ_idx = 0;
	cons.edit_idx = 0;
}

static void cons_putc(int c)
{
	if (c == BACKSPACE) {
		uart_putc_sync('\b');
		uart_putc_sync(' ');
		uart_putc_sync('\b');
	} else {
		uart_putc_sync(c);
	}
}

/* 数据输出: src -> UART */
uint32 cons_write(uint32 len, uint64 src, bool is_user_src)
{
	char tmp[64];
	uint32 write_len = 0, cut_len;
	proc_t *p = is_user_src ? myproc() : NULL;
	if (is_user_src && (p == NULL || src >= TRAPFRAME || len > TRAPFRAME - src))
		return 0;

	while (write_len < len)
	{
		cut_len = MIN(len-write_len, sizeof(tmp));
		if (is_user_src) {
			if (uvm_copyin(p->pgtbl, (uint64)tmp, src, cut_len) < 0)
				break;
		} else {
			memmove(tmp, (void*)src, cut_len);
		}

		spinlock_acquire(&cons.lk);
		for (uint32 i = 0; i < cut_len; i++)
			cons_putc((uint8)tmp[i]);
		spinlock_release(&cons.lk);
		
		src += cut_len;
		write_len += cut_len;
	}
	return write_len;
}

/* 数据读取: cons.buf -> dst */
uint32 cons_read(uint32 len, uint64 dst, bool is_user_dst)
{
	uint32 read_len = 0;
	proc_t *p = is_user_dst ? myproc() : NULL;
	char c;
	if (is_user_dst && (p == NULL || dst >= TRAPFRAME || len > TRAPFRAME - dst))
		return 0;

	spinlock_acquire(&cons.lk);
	while (read_len < len)
	{
		while (cons.read_idx == cons.writ_idx) {
			if (read_len != 0)
				goto done;
			proc_sleep(&cons.read_idx, &cons.lk);
		}
		
		c = cons.buf[cons.read_idx % CONSOLE_INPUT_BUF];
		if (c == Ctrl('D')) {
			if (read_len == 0)
				cons.read_idx++;
			break;
		}

		if (is_user_dst) {
			if (uvm_copyout(p->pgtbl, dst, (uint64)&c, 1) < 0)
				break;
		} else {
			memmove((void*)dst, &c, 1);
		}
		
		cons.read_idx++;
		dst++;
		read_len++;

		if (c == '\n')
			break;
	}
done:
	spinlock_release(&cons.lk);

	return read_len;
}

/* 数据输入: UART -> cons.buf */
void cons_edit(int c)
{
	spinlock_acquire(&cons.lk);

	switch (c)
	{
	case Ctrl('U'): // 删除当前行
		while (cons.edit_idx != cons.writ_idx &&
			cons.buf[(cons.edit_idx - 1) % CONSOLE_INPUT_BUF] != '\n')
		{
			cons.edit_idx--;
			cons_putc(BACKSPACE);
		}
		break;
	
	case Ctrl('H'): // 处理Backspace
	case '\x7f':
		if (cons.edit_idx != cons.writ_idx) {
			cons.edit_idx--;
			cons_putc(BACKSPACE);
		}
		break;

	default:
		if (c != 0 && cons.edit_idx - cons.read_idx < CONSOLE_INPUT_BUF) {
			if (c == '\r')
				c = '\n';
			
			if (c != Ctrl('D'))
				cons_putc(c);

			cons.buf[cons.edit_idx++ % CONSOLE_INPUT_BUF] = c;

			// 唤醒读者的情况: 读到行尾 / 缓冲区已满
			if (c == '\n' || c == Ctrl('D') || cons.edit_idx == cons.read_idx + CONSOLE_INPUT_BUF) {
				cons.writ_idx = cons.edit_idx;
				proc_wakeup(&cons.read_idx);
			}
		}
		break;
	}

	spinlock_release(&cons.lk);
}
