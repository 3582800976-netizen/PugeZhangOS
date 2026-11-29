// test-1: read superblock
#include "sys.h"

int main()
{
    syscall(SYS_print_str, "hello, world!\n");
    for (;;) { }
}
