/* Derived from the ECNU OSLab based PugeZhangOSall snapshot.
 * File provenance and inherited license details: docs/SOURCES.md.
 */
#include "help.h"

#define SHELL_ARGS 16
#define FAILED ((uint32)-1)

static dentry_t entries[BLOCKSIZE / sizeof(dentry_t)];

static void say(uint32 fd, const char *text)
{
    sys_write(fd, (uint32)strlen(text), (void *)text);
}

static bool equals(const char *a, const char *b)
{
    return strncmp(a, b, MAXLEN_STR + 1) == 0;
}

// Return 0 at EOF, 1 for a line, or -1 after discarding an invalid line.
static int read_line(char *line)
{
    uint32 length = 0;
    bool bad = false;
    for (;;) {
        char ch;
        uint32 count = sys_read(STDIN, 1, &ch);
        if (count == 0) {
            if (length == 0 && !bad)
                return 0;
            break;
        }
        if (count != 1)
            return 0;
        if (ch == '\n' || ch == '\r')
            break;
        if (ch == '\0' || length == MAXLEN_STR)
            bad = true;
        else
            line[length++] = ch;
    }
    line[length] = '\0';
    return bad ? -1 : 1;
}

static bool blank(char ch)
{
    return ch == ' ' || ch == '\t';
}

static int split_words(char *line, char **args)
{
    int count = 0;
    while (*line != '\0') {
        while (blank(*line))
            line++;
        if (*line == '\0')
            break;
        if (count == SHELL_ARGS)
            return -1;
        args[count++] = line;
        while (*line != '\0' && !blank(*line))
            line++;
        if (*line != '\0')
            *line++ = '\0';
    }
    args[count] = NULL;
    return count;
}

static void list_directory(char *path)
{
    uint32 fd = sys_open(path, OPEN_READ);
    if (fd == FAILED) {
        say(STDERR, "ls: cannot open path\n");
        return;
    }
    uint32 size = sys_get_dentries(fd, entries, sizeof(entries));
    sys_close(fd);
    if (size > sizeof(entries) || size % sizeof(dentry_t) != 0) {
        say(STDERR, "ls: cannot read directory\n");
        return;
    }
    for (uint32 i = 0; i < size / sizeof(dentry_t); i++) {
        entries[i].name[MAXLEN_FILENAME - 1] = '\0';
        say(STDOUT, entries[i].name);
        say(STDOUT, "\n");
    }
}

static void show_file(char *path)
{
    uint32 fd = sys_open(path, OPEN_READ);
    if (fd == FAILED) {
        say(STDERR, "cat: cannot open file\n");
        return;
    }
    file_stat_t stat;
    if (sys_fstat(fd, &stat) == FAILED || stat.type == TYPE_DIR) {
        say(STDERR, "cat: cannot read file\n");
        sys_close(fd);
        return;
    }
    char bytes[256];
    for (;;) {
        uint32 size = sys_read(fd, sizeof(bytes), bytes);
        if (size == 0)
            break;
        if (size > sizeof(bytes) || sys_write(STDOUT, size, bytes) != size) {
            say(STDERR, "cat: I/O error\n");
            break;
        }
    }
    sys_close(fd);
}

static bool builtin(int count, char **args)
{
    char *command = args[0];
    if (equals(command, "help")) {
        say(STDOUT, "help  pwd  cd [path]  ls [path]  cat path\n"
                    "mkdir path  link old new  unlink path  exit\n"
                    "diag                compare syscall recovery and exit\n"
                    "memview [pages ...] compare first/best fit, e.g. memview 2 4 3\n"
                    "Run a program by name or path followed by its arguments.\n");
    } else if (equals(command, "pwd")) {
        if (count != 1 || sys_print_cwd() == FAILED)
            say(STDERR, "pwd: cannot print working directory\n");
    } else if (equals(command, "cd")) {
        if (count > 2 || sys_chdir(count == 2 ? args[1] : "/") == FAILED)
            say(STDERR, "cd: cannot change directory\n");
    } else if (equals(command, "ls")) {
        if (count > 2)
            say(STDERR, "usage: ls [path]\n");
        else
            list_directory(count == 2 ? args[1] : ".");
    } else if (equals(command, "cat")) {
        if (count != 2)
            say(STDERR, "usage: cat path\n");
        else
            show_file(args[1]);
    } else if (equals(command, "mkdir")) {
        if (count != 2 || sys_mkdir(args[1]) == FAILED)
            say(STDERR, "mkdir: cannot create directory\n");
    } else if (equals(command, "link")) {
        if (count != 3 || sys_link(args[1], args[2]) == FAILED)
            say(STDERR, "link: cannot create link\n");
    } else if (equals(command, "unlink")) {
        if (count != 2 || sys_unlink(args[1]) == FAILED)
            say(STDERR, "unlink: cannot remove path\n");
    } else {
        return false;
    }
    return true;
}

static void run_program(char **args)
{
    uint32 pid = sys_fork();
    if (pid == FAILED) {
        say(STDERR, "shell: fork failed\n");
        return;
    }
    if (pid == 0) {
        char *name = args[0];
        sys_exec(name, args);
        uint32 length = (uint32)strlen(name);
        bool simple = true;
        for (uint32 i = 0; i < length; i++)
            if (name[i] == '/')
                simple = false;
        if (simple && length < MAXLEN_STR) {
            char path[MAXLEN_STR + 1];
            path[0] = '/';
            memmove(path + 1, name, length + 1);
            sys_exec(path, args);
        }
        say(STDERR, "shell: cannot execute program\n");
        sys_exit(127);
        for (;;) { }
    }

    uint32 status;
    if (sys_wait(&status) != pid)
        say(STDERR, "shell: wait failed\n");
}

void main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    char line[MAXLEN_STR + 1];
    char *args[SHELL_ARGS + 1];
    for (;;) {
        say(STDOUT, "pgos$ ");
        int result = read_line(line);
        if (result == 0)
            break;
        if (result < 0) {
            say(STDERR, "shell: command line too long or invalid\n");
            continue;
        }
        int count = split_words(line, args);
        if (count < 0)
            say(STDERR, "shell: too many arguments\n");
        else if (count != 0) {
            if (equals(args[0], "exit"))
                break;
            if (!builtin(count, args))
                run_program(args);
        }
    }
    sys_exit(0);
    for (;;) { }
}
