/* muffinsd.c - Windows scheduled shutdown via Task Scheduler (C version)
 *
 * Same behaviour as the Python prototype in ../muffinsd-schtasks/muffinsd.py:
 *   - schedule a shutdown at "30" / "30m" / "1h30m" / "23:00"
 *   - query the plan back from schtasks
 *   - cancel it
 *
 * UI language: Chinese when the Windows UI language is Chinese, English otherwise.
 *
 * Build: gcc -std=c99 -O2 -o muffinsd.exe muffinsd.c
 * Build a harmless test binary: gcc -DSELFTEST -o muffinsd_test.exe muffinsd.c
 * Force English for testing:    gcc -DFORCE_ENGLISH -o muffinsd_en.exe muffinsd.c
 */

#define _CRT_SECURE_NO_WARNINGS

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <ctype.h>
#include <wchar.h>

#define MAX_MINUTES 1440
#define APP_VERSION "1.3.0"

/* status codes */
#define ST_OK        0
#define ST_NOTHING   1
#define ST_ERROR     2
#define ST_ACTIVE    3
#define ST_INACTIVE  4

/* power actions */
#define ACT_SHUTDOWN 0
#define ACT_RESTART  1
#define ACT_SLEEP    2

#ifdef SELFTEST
#define TASK_NAME_W  L"muffinsd_selftest_task"
#define ACTION_EXE   "cmd"
#else
#define TASK_NAME_W  L"muffinsd_shutdown"
#define ACTION_EXE   "shutdown"
#endif

/* XML is written as UTF-16LE; the template is pure ASCII on purpose. */
static const char *TASK_XML =
    "<?xml version=\"1.0\" encoding=\"UTF-16\"?>\n"
    "<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\n"
    "  <RegistrationInfo>\n"
    "    <Description>muffinsd scheduled shutdown</Description>\n"
    "  </RegistrationInfo>\n"
    "  <Triggers>\n"
    "    <TimeTrigger>\n"
    "      <StartBoundary>%04d-%02d-%02dT%02d:%02d:%02d</StartBoundary>\n"
    "      <Enabled>true</Enabled>\n"
    "    </TimeTrigger>\n"
    "  </Triggers>\n"
    "  <Principals>\n"
    "    <Principal id=\"Author\">\n"
    "      <LogonType>InteractiveToken</LogonType>\n"
    "      <RunLevel>LeastPrivilege</RunLevel>\n"
    "    </Principal>\n"
    "  </Principals>\n"
    "  <Settings>\n"
    "    <MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>\n"
    "    <DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>\n"
    "    <StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>\n"
    "    <AllowHardTerminate>true</AllowHardTerminate>\n"
    "    <StartWhenAvailable>false</StartWhenAvailable>\n"
    "    <RunOnlyIfNetworkAvailable>false</RunOnlyIfNetworkAvailable>\n"
    "    <AllowStartOnDemand>true</AllowStartOnDemand>\n"
    "    <Enabled>true</Enabled>\n"
    "    <Hidden>false</Hidden>\n"
    "    <RunOnlyIfIdle>false</RunOnlyIfIdle>\n"
    "    <WakeToRun>false</WakeToRun>\n"
    "    <ExecutionTimeLimit>PT5M</ExecutionTimeLimit>\n"
    "    <Priority>7</Priority>\n"
    "  </Settings>\n"
    "  <Actions Context=\"Author\">\n"
    "    <Exec>\n"
    "      <Command>%s</Command>\n"
    "      <Arguments>%s</Arguments>\n"
    "    </Exec>\n"
    "  </Actions>\n"
    "</Task>\n";

static const char *HELP_ZH =
    "用法:\n"
    "\n"
    "  muffinsd <时间> [选项]\n"
    "  muffinsd <动作> <时间> [选项]\n"
    "  muffinsd status | --status | -s\n"
    "  muffinsd cancel | --cancel | -c\n"
    "  muffinsd clean | --clean | -cl\n"
    "  muffinsd alias <名称> [-f]\n"
    "  muffinsd unalias <名称>\n"
    "  muffinsd help | --help | -h\n"
    "  muffinsd --version\n"
    "\n"
    "动作:\n"
    "\n"
    "  shutdown    关机（默认）\n"
    "  restart     重启\n"
    "  sleep       休眠（hibernate 同义）\n"
    "\n"
    "别名:\n"
    "\n"
    "  muffinsd alias sd        创建 sd.bat 别名（-f 强制覆盖冲突）\n"
    "  muffinsd unalias sd      删除别名\n"
    "\n"
    "时间格式:\n"
    "\n"
    "  30          30 分钟后\n"
    "  30m         30 分钟后\n"
    "  30s         30 秒后\n"
    "  1h30m       1 小时 30 分钟后\n"
    "  23:00       指定 23:00 关机\n"
    "\n"
    "选项:\n"
    "\n"
    "  -f, --force       强制关闭正在运行的程序\n"
    "  -s, --status      查看计划关机状态\n"
    "  -c, --cancel      取消已计划的关机\n"
    "  -cl, --clean      清理已过期的历史计划\n"
    "  -h, --help        显示本帮助\n"
    "  -v, --version     显示版本号\n"
    "\n"
    "示例:\n"
    "\n"
    "  muffinsd 30\n"
    "  muffinsd 30 --force\n"
    "  muffinsd 1h30m\n"
    "  muffinsd 23:00 -f\n"
    "  muffinsd restart 30\n"
    "  muffinsd sleep 23:00\n"
    "  muffinsd now\n"
    "  muffinsd status\n"
    "  muffinsd -s\n"
    "  muffinsd cancel\n"
    "  muffinsd -c\n"
    "  muffinsd clean\n"
    "  muffinsd alias sd\n"
    "  muffinsd unalias sd\n"
    "\n"
    "注意: --force 会强制关闭程序，未保存的数据可能丢失。\n";

static const char *HELP_EN =
    "Usage:\n"
    "\n"
    "  muffinsd <time> [options]\n"
    "  muffinsd <action> <time> [options]\n"
    "  muffinsd status | --status | -s\n"
    "  muffinsd cancel | --cancel | -c\n"
    "  muffinsd clean | --clean | -cl\n"
    "  muffinsd alias <name> [-f]\n"
    "  muffinsd unalias <name>\n"
    "  muffinsd help | --help | -h\n"
    "  muffinsd --version\n"
    "\n"
    "Actions:\n"
    "\n"
    "  shutdown    Shut down (default)\n"
    "  restart     Restart\n"
    "  sleep       Hibernate (alias: hibernate)\n"
    "\n"
    "Aliases:\n"
    "\n"
    "  muffinsd alias sd        Create an sd.bat alias (-f overrides a conflict)\n"
    "  muffinsd unalias sd      Delete the alias\n"
    "\n"
    "Time formats:\n"
    "\n"
    "  30          30 minutes\n"
    "  30m         30 minutes\n"
    "  30s         30 seconds\n"
    "  1h30m       1 hour 30 minutes\n"
    "  23:00       Schedule at 23:00\n"
    "\n"
    "Options:\n"
    "\n"
    "  -f, --force       Force close running applications\n"
    "  -s, --status      Show shutdown status\n"
    "  -c, --cancel      Cancel the scheduled shutdown\n"
    "  -cl, --clean      Clean up an expired plan\n"
    "  -h, --help        Show this help\n"
    "  -v, --version     Show program version\n"
    "\n"
    "Examples:\n"
    "\n"
    "  muffinsd 30\n"
    "  muffinsd 30 --force\n"
    "  muffinsd 1h30m\n"
    "  muffinsd 23:00 -f\n"
    "  muffinsd restart 30\n"
    "  muffinsd sleep 23:00\n"
    "  muffinsd now\n"
    "  muffinsd status\n"
    "  muffinsd -s\n"
    "  muffinsd cancel\n"
    "  muffinsd -c\n"
    "  muffinsd clean\n"
    "  muffinsd alias sd\n"
    "  muffinsd unalias sd\n"
    "\n"
    "Note: --force closes programs without saving; unsaved data may be lost.\n";

/* ===== language layer ===== */

static int g_chinese = 0;

static int detect_chinese(void)
{
#ifdef FORCE_ENGLISH
    return 0;
#else
    LANGID id = GetUserDefaultUILanguage();
    return (id & 0x03FF) == 0x04; /* LANG_CHINESE */
#endif
}

static const char *tr(const char *zh, const char *en)
{
    return g_chinese ? zh : en;
}

/* ===== small helpers ===== */

static void copy_lower(char *dst, size_t size, const char *src)
{
    size_t i;

    for (i = 0; src[i] != 0 && i < size - 1; i++) {
        dst[i] = (char)tolower((unsigned char)src[i]);
    }
    dst[i] = 0;
}

static void wide_to_utf8(const wchar_t *src, char *dst, size_t size)
{
    int n;

    n = WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, (int)size, NULL, NULL);
    if (n <= 0 && size > 0) {
        dst[0] = 0;
    }
}

/* Copy the text between <tag> and </tag>; returns 1 when found. */
static int copy_element(const char *xml, const char *tag, char *out, size_t size)
{
    char open[64];
    char close[64];
    const char *start;
    const char *end;
    size_t len;

    _snprintf(open, sizeof(open), "<%s>", tag);
    _snprintf(close, sizeof(close), "</%s>", tag);

    start = strstr(xml, open);
    if (start == NULL) {
        return 0;
    }
    start += strlen(open);
    end = strstr(start, close);
    if (end == NULL) {
        return 0;
    }

    len = (size_t)(end - start);
    if (len >= size) {
        len = size - 1;
    }
    memcpy(out, start, len);
    out[len] = 0;
    return 1;
}

/* True when the task arguments contain an exact "/f" or "-f" token. */
static int args_have_force(const char *args)
{
    const char *p;

    p = args;
    while (*p != 0) {
        const char *start;
        size_t len;

        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
            p++;
        }
        if (*p == 0) {
            break;
        }

        start = p;
        while (*p != 0 && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
            p++;
        }
        len = (size_t)(p - start);

        if (len == 2 && (start[0] == '/' || start[0] == '-') &&
            (start[1] == 'f' || start[1] == 'F')) {
            return 1;
        }
    }
    return 0;
}

/* Action encoded in the task arguments: /s shutdown, /r restart, /h sleep. */
static int args_action(const char *args)
{
    const char *p;
    int action;

    p = args;
    action = ACT_SHUTDOWN;

    while (*p != 0) {
        const char *start;
        size_t len;
        char letter;

        while (isspace((unsigned char)*p)) {
            p++;
        }
        if (*p == 0) {
            break;
        }

        start = p;
        while (*p != 0 && !isspace((unsigned char)*p)) {
            p++;
        }
        len = (size_t)(p - start);

        if (len == 2 && (start[0] == '/' || start[0] == '-')) {
            letter = (char)tolower((unsigned char)start[1]);
            if (letter == 'r') {
                action = ACT_RESTART;
            } else if (letter == 'h') {
                action = ACT_SLEEP;
            } else if (letter == 's') {
                action = ACT_SHUTDOWN;
            }
        }
    }
    return action;
}

static const char *shutdown_arguments(int action, int force)
{
#ifdef SELFTEST
    /* keep the action/force tokens so status can still detect them,
     * but the command is harmless "cmd /c exit" */
    if (action == ACT_SLEEP) {
        return force ? "/c exit /h /f" : "/c exit /h";
    }
    if (action == ACT_RESTART) {
        return force ? "/c exit /r /f" : "/c exit /r";
    }
    return force ? "/c exit /s /f" : "/c exit /s";
#else
    if (action == ACT_SLEEP) {
        return force ? "/h /f" : "/h";
    }
    if (action == ACT_RESTART) {
        return force ? "/r /f /t 0" : "/r /t 0";
    }
    return force ? "/s /f /t 0" : "/s /t 0";
#endif
}

static void append(char *buf, size_t size, const char *fmt, ...)
{
    size_t used;
    va_list ap;

    used = strlen(buf);
    if (used >= size - 1) {
        return;
    }

    va_start(ap, fmt);
    _vsnprintf(buf + used, size - used, fmt, ap);
    va_end(ap);

    buf[size - 1] = 0;
}

/* ===== system call layer ===== */

static void make_temp_path(wchar_t *buf, size_t size, const wchar_t *name)
{
    wchar_t dir[MAX_PATH];
    DWORD len;

    len = GetTempPathW(MAX_PATH, dir);
    if (len == 0 || len >= MAX_PATH) {
        dir[0] = L'\0';
    }

    _snwprintf(buf, size - 1, L"%s%s", dir, name);
    buf[size - 1] = L'\0';
}

/* Run a command line, redirect its output to a temp file, and read it back.
 * Returns 1 when the process ran, 0 when it did not start. */
static int run_capture(const wchar_t *cmdline, char *out, DWORD out_size,
                       DWORD *exit_code)
{
    wchar_t cmd[2048];
    wchar_t out_path[MAX_PATH];
    wchar_t pid_part[64];
    HANDLE file;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD waited;
    DWORD size;
    DWORD read_bytes;
    HANDLE read_file;

    out[0] = 0;
    *exit_code = 1;

    _snwprintf(pid_part, 64, L"muffinsd_out_%lu.txt",
               (unsigned long)GetCurrentProcessId());
    make_temp_path(out_path, MAX_PATH, pid_part);

    file = CreateFileW(out_path, GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        return 0;
    }
    SetHandleInformation(file, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);

    _snwprintf(cmd, 2048, L"%s", cmdline);
    cmd[2047] = L'\0';

    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = file;
    si.hStdError = file;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    ZeroMemory(&pi, sizeof(pi));

    if (!CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                        NULL, NULL, &si, &pi)) {
        CloseHandle(file);
        DeleteFileW(out_path);
        return 0;
    }

    waited = WaitForSingleObject(pi.hProcess, 30000);
    if (waited == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 5000);
    }

    GetExitCodeProcess(pi.hProcess, exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(file);

    read_file = CreateFileW(out_path, GENERIC_READ, FILE_SHARE_READ, NULL,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (read_file != INVALID_HANDLE_VALUE) {
        size = GetFileSize(read_file, NULL);
        if (size >= out_size) {
            size = out_size - 1;
        }
        if (size > 0) {
            ReadFile(read_file, out, size, &read_bytes, NULL);
            out[size] = 0;
        }
        CloseHandle(read_file);
    }

    DeleteFileW(out_path);
    return 1;
}

/* Run schtasks with the given arguments. */
static int run_schtasks(const wchar_t *args, char *out, DWORD out_size,
                        DWORD *exit_code)
{
    wchar_t cmd[2048];

    _snwprintf(cmd, 2048, L"schtasks.exe %s", args);
    cmd[2047] = L'\0';
    return run_capture(cmd, out, out_size, exit_code);
}

static int write_utf16le(const wchar_t *path, const char *text)
{
    FILE *f;
    const unsigned char *p;

    f = _wfopen(path, L"wb");
    if (f == NULL) {
        return 0;
    }

    fputc(0xFF, f);
    fputc(0xFE, f);
    for (p = (const unsigned char *)text; *p != 0; p++) {
        fputc(*p, f);
        fputc(0, f);
    }

    fclose(f);
    return 1;
}

static int create_task(time_t target, int action, int force, char *output,
                       DWORD out_size)
{
    char xml[4096];
    wchar_t xml_path[MAX_PATH];
    wchar_t args[1024];
    DWORD code;
    struct tm *lt;
    int written;

    lt = localtime(&target);
    if (lt == NULL) {
        return 0;
    }

    written = _snprintf(xml, sizeof(xml), TASK_XML,
                        lt->tm_year + 1900, lt->tm_mon + 1, lt->tm_mday,
                        lt->tm_hour, lt->tm_min, lt->tm_sec,
                        ACTION_EXE, shutdown_arguments(action, force));
    if (written < 0 || (size_t)written >= sizeof(xml)) {
        return 0;
    }

    make_temp_path(xml_path, MAX_PATH, L"muffinsd_task.xml");
    if (!write_utf16le(xml_path, xml)) {
        return 0;
    }

    _snwprintf(args, 1024, L"/create /tn " TASK_NAME_W L" /xml \"%s\" /f",
               xml_path);
    args[1023] = L'\0';

    if (!run_schtasks(args, output, out_size, &code)) {
        output[0] = 0;
    }
    DeleteFileW(xml_path);

    return code == 0;
}

/* Returns 1 when a task was found, 0 when there is none, -1 on error.
 * On success, *force tells whether the task runs with /f, and *action
 * tells which power action it performs. */
static int query_task(time_t *target, int *force, int *action)
{
    char out[8192];
    char args[512];
    char *start;
    char *end;
    DWORD code;
    int y, mo, d, h, mi, s;
    struct tm tm_value;

    *force = 0;
    *action = ACT_SHUTDOWN;

    if (!run_schtasks(L"/query /tn " TASK_NAME_W L" /xml", out, sizeof(out),
                      &code)) {
        return -1;
    }
    if (code != 0) {
        /* "cannot find" means no task; "denied" is a real query failure */
        if (strstr(out, "denied") != NULL || strstr(out, "拒绝访问") != NULL) {
            return -1;
        }
        return 0;
    }

    /* read arguments before truncating the buffer at StartBoundary */
    if (copy_element(out, "Arguments", args, sizeof(args))) {
        *force = args_have_force(args);
        *action = args_action(args);
    }

    start = strstr(out, "<StartBoundary>");
    if (start == NULL) {
        return -1;
    }
    start += strlen("<StartBoundary>");
    end = strstr(start, "</StartBoundary>");
    if (end == NULL) {
        return -1;
    }
    *end = 0;

    if (sscanf(start, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s) != 6) {
        return -1;
    }

    ZeroMemory(&tm_value, sizeof(tm_value));
    tm_value.tm_year = y - 1900;
    tm_value.tm_mon = mo - 1;
    tm_value.tm_mday = d;
    tm_value.tm_hour = h;
    tm_value.tm_min = mi;
    tm_value.tm_sec = s;
    tm_value.tm_isdst = -1;

    *target = mktime(&tm_value);
    return *target == (time_t)-1 ? -1 : 1;
}

static int delete_task(char *output, DWORD out_size)
{
    DWORD code;

    if (!run_schtasks(L"/delete /tn " TASK_NAME_W L" /f", output, out_size,
                      &code)) {
        output[0] = 0;
        return 0;
    }
    return code == 0;
}

/* Returns 1 when the task's last run result is 0 (it really executed),
 * 0 otherwise: never ran, failed, or the query itself failed. */
static int get_task_run_info(void)
{
    wchar_t cmd[1024];
    char out[2048];
    char *line;
    char *last;
    char *end;
    long value;
    DWORD code;

    _snwprintf(cmd, 1024,
               L"powershell.exe -NoProfile -Command \"(Get-ScheduledTaskInfo -TaskName '%s').LastTaskResult\"",
               TASK_NAME_W);
    cmd[1023] = L'\0';

    if (!run_capture(cmd, out, sizeof(out), &code)) {
        return 0;
    }

    last = NULL;
    for (line = strtok(out, "\r\n"); line != NULL;
         line = strtok(NULL, "\r\n")) {
        if (*line != 0) {
            last = line;
        }
    }
    if (last == NULL) {
        return 0;
    }

    value = strtol(last, &end, 0);
    if (end == last) {
        return 0;
    }
    return value == 0;
}

/* ===== alias layer ===== */

#define ALIAS_OK           0
#define ALIAS_ERR_EMPTY    1
#define ALIAS_ERR_LONG     2
#define ALIAS_ERR_CHAR     3
#define ALIAS_ERR_RESERVED 4
#define ALIAS_ERR_DEVICE   5

static int contains_nocase(const char *haystack, const char *needle)
{
    size_t nlen;
    const char *p;

    nlen = strlen(needle);
    if (nlen == 0) {
        return 1;
    }
    for (p = haystack; *p != 0; p++) {
        if (_strnicmp(p, needle, nlen) == 0) {
            return 1;
        }
    }
    return 0;
}

/* Alias names are limited to ASCII letters, digits and . _ - */
static int alias_check_name(const char *name)
{
    static const char *device_names[] = {
        "con", "prn", "aux", "nul",
        "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8",
        "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7",
        "lpt8", "lpt9", NULL
    };
    size_t i;
    size_t len;

    len = strlen(name);
    if (len == 0) {
        return ALIAS_ERR_EMPTY;
    }
    if (len > 60) {
        return ALIAS_ERR_LONG;
    }
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
        return ALIAS_ERR_CHAR;
    }
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)name[i];
        if (!(isalnum(c) || c == '.' || c == '_' || c == '-')) {
            return ALIAS_ERR_CHAR;
        }
    }
    if (_stricmp(name, "muffinsd") == 0 || _stricmp(name, "shutdown") == 0) {
        return ALIAS_ERR_RESERVED;
    }
    for (i = 0; device_names[i] != NULL; i++) {
        if (_stricmp(name, device_names[i]) == 0) {
            return ALIAS_ERR_DEVICE;
        }
    }
    return ALIAS_OK;
}

static void alias_error_message(int code, const char *name, char *msg,
                                size_t size)
{
    switch (code) {
    case ALIAS_ERR_EMPTY:
        _snprintf(msg, size, "%s",
                  tr("别名名称不能为空。", "Alias name cannot be empty."));
        break;
    case ALIAS_ERR_LONG:
        _snprintf(msg, size, "%s",
                  tr("别名名称过长（最多 60 个字符）。",
                     "Alias name is too long (max 60 characters)."));
        break;
    case ALIAS_ERR_RESERVED:
        _snprintf(msg, size,
                  tr("不允许使用 \"%s\" 作为别名。",
                     "\"%s\" cannot be used as an alias."), name);
        break;
    case ALIAS_ERR_DEVICE:
        _snprintf(msg, size,
                  tr("\"%s\" 是 Windows 保留名称，不能作为别名。",
                     "\"%s\" is a reserved Windows name and cannot be used as an alias."),
                  name);
        break;
    default:
        _snprintf(msg, size,
                  tr("别名名称包含非法字符：%s",
                     "Alias name contains invalid characters: %s"), name);
        break;
    }
}

static int get_exe_dir(wchar_t *dir, size_t size)
{
    wchar_t path[MAX_PATH];
    DWORD len;
    wchar_t *slash;

    len = GetModuleFileNameW(NULL, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return 0;
    }
    slash = wcsrchr(path, L'\\');
    if (slash == NULL) {
        return 0;
    }
    *slash = L'\0';
    if (wcslen(path) >= size) {
        return 0;
    }
    wcscpy(dir, path);
    return 1;
}

static int to_wide(const char *src, wchar_t *dst, int count)
{
    return MultiByteToWideChar(CP_ACP, 0, src, -1, dst, count) > 0;
}

static void build_alias_path(const wchar_t *dir, const wchar_t *name,
                             wchar_t *out, size_t size)
{
    _snwprintf(out, size, L"%s\\%s.bat", dir, name);
    out[size - 1] = L'\0';
}

static int search_with_ext(const wchar_t *name, const wchar_t *ext,
                           wchar_t *found, size_t size)
{
    wchar_t pattern[MAX_PATH];
    DWORD len;

    _snwprintf(pattern, MAX_PATH, L"%s%s", name, ext);
    pattern[MAX_PATH - 1] = L'\0';
    len = SearchPathW(NULL, pattern, NULL, (DWORD)size, found, NULL);
    return len > 0 && len < (DWORD)size;
}

/* Look the name up like "where": try common extensions, then PATHEXT. */
static int find_command(const wchar_t *name, wchar_t *found, size_t size)
{
    static const wchar_t *defaults[] = {
        L".COM", L".EXE", L".BAT", L".CMD", NULL
    };
    wchar_t path_ext[1024];
    wchar_t *p;
    int i;

    for (i = 0; defaults[i] != NULL; i++) {
        if (search_with_ext(name, defaults[i], found, size)) {
            return 1;
        }
    }

    if (GetEnvironmentVariableW(L"PATHEXT", path_ext, 1024) == 0) {
        return 0;
    }
    p = path_ext;
    while (*p != 0) {
        wchar_t *semi;
        wchar_t ext[16];
        size_t len;

        semi = wcschr(p, L';');
        if (semi != NULL) {
            *semi = L'\0';
        }
        len = wcslen(p);
        if (len > 0 && len < sizeof(ext) / sizeof(ext[0])) {
            wcsncpy(ext, p, sizeof(ext) / sizeof(ext[0]) - 1);
            ext[sizeof(ext) / sizeof(ext[0]) - 1] = L'\0';
            if (search_with_ext(name, ext, found, size)) {
                return 1;
            }
        }
        if (semi == NULL) {
            break;
        }
        p = semi + 1;
    }
    return 0;
}

static int write_alias_file(const wchar_t *path)
{
    FILE *f;

    f = _wfopen(path, L"wb");
    if (f == NULL) {
        return 0;
    }
    fputs("@echo off\r\n\"%~dp0muffinsd.exe\" %*\r\n", f);
    fclose(f);
    return 1;
}

static int make_alias(const char *name, int force, char *msg, size_t size)
{
    wchar_t wname[128];
    wchar_t dir[MAX_PATH];
    wchar_t target[MAX_PATH];
    wchar_t found[MAX_PATH];
    char found_a[MAX_PATH * 3];
    char target_a[MAX_PATH * 3];
    int code;

    code = alias_check_name(name);
    if (code != ALIAS_OK) {
        alias_error_message(code, name, msg, size);
        return ST_ERROR;
    }
    if (!to_wide(name, wname, 128) || !get_exe_dir(dir, MAX_PATH)) {
        _snprintf(msg, size, "%s",
                  tr("无法确定 muffinsd 所在目录。",
                     "Cannot determine the muffinsd directory."));
        return ST_ERROR;
    }
    build_alias_path(dir, wname, target, MAX_PATH);

    if (find_command(wname, found, MAX_PATH) &&
        _wcsicmp(found, target) != 0 && !force) {
        wide_to_utf8(found, found_a, sizeof(found_a));
        _snprintf(msg, size,
                  tr("系统已存在名为 \"%s\" 的命令（位于 %s）。为防止冲突，已取消创建。如确需创建，请使用：muffinsd alias %s -f。",
                     "A command named \"%s\" already exists (%s). Creation canceled to avoid a conflict. To create it anyway, run: muffinsd alias %s -f."),
                  name, found_a, name);
        return ST_NOTHING;
    }

    if (!write_alias_file(target)) {
        wide_to_utf8(target, target_a, sizeof(target_a));
        _snprintf(msg, size,
                  tr("创建别名失败：无法写入 %s",
                     "Failed to create alias: cannot write %s"), target_a);
        return ST_ERROR;
    }

    _snprintf(msg, size,
              tr("成功创建别名 \"%s\"！请重新打开终端（或重启 CMD/PowerShell），输入 %s 即可使用。",
                 "Alias \"%s\" created. Reopen the terminal (or restart CMD/PowerShell) and type %s to use it."),
              name, name);
    return ST_OK;
}

static int remove_alias(const char *name, char *msg, size_t size)
{
    wchar_t wname[128];
    wchar_t dir[MAX_PATH];
    wchar_t target[MAX_PATH];
    FILE *f;
    char content[512];
    size_t n;
    int code;

    code = alias_check_name(name);
    if (code != ALIAS_OK) {
        alias_error_message(code, name, msg, size);
        return ST_ERROR;
    }
    if (!to_wide(name, wname, 128) || !get_exe_dir(dir, MAX_PATH)) {
        _snprintf(msg, size, "%s",
                  tr("无法确定 muffinsd 所在目录。",
                     "Cannot determine the muffinsd directory."));
        return ST_ERROR;
    }
    build_alias_path(dir, wname, target, MAX_PATH);

    f = _wfopen(target, L"rb");
    if (f == NULL) {
        _snprintf(msg, size,
                  tr("未找到名为 \"%s\" 的别名。",
                     "No alias named \"%s\" was found."), name);
        return ST_NOTHING;
    }
    n = fread(content, 1, sizeof(content) - 1, f);
    fclose(f);
    content[n] = 0;

    if (!contains_nocase(content, "muffinsd.exe")) {
        _snprintf(msg, size,
                  tr("未找到名为 \"%s\" 的别名。",
                     "No alias named \"%s\" was found."), name);
        return ST_NOTHING;
    }

    if (!DeleteFileW(target)) {
        _snprintf(msg, size,
                  tr("删除别名失败：%s", "Failed to delete alias: %s"), name);
        return ST_ERROR;
    }

    _snprintf(msg, size,
              tr("成功删除别名 \"%s\"。", "Alias \"%s\" deleted."), name);
    return ST_OK;
}

static void get_aliases(char *out, size_t size)
{
    wchar_t dir[MAX_PATH];
    wchar_t pattern[MAX_PATH];
    WIN32_FIND_DATAW data;
    HANDLE handle;
    char names[16][64];
    int count;
    int i;
    int j;

    out[0] = 0;
    count = 0;

    if (!get_exe_dir(dir, MAX_PATH)) {
        return;
    }
    _snwprintf(pattern, MAX_PATH, L"%s\\*.bat", dir);
    pattern[MAX_PATH - 1] = L'\0';

    handle = FindFirstFileW(pattern, &data);
    if (handle == INVALID_HANDLE_VALUE) {
        return;
    }

    do {
        wchar_t full[MAX_PATH];
        wchar_t base[64];
        FILE *f;
        char content[512];
        size_t n;
        wchar_t *dot;

        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            continue;
        }
        if (count >= 16) {
            break;
        }
        _snwprintf(full, MAX_PATH, L"%s\\%s", dir, data.cFileName);
        full[MAX_PATH - 1] = L'\0';
        f = _wfopen(full, L"rb");
        if (f == NULL) {
            continue;
        }
        n = fread(content, 1, sizeof(content) - 1, f);
        fclose(f);
        content[n] = 0;
        if (!contains_nocase(content, "muffinsd.exe")) {
            continue;
        }

        wcsncpy(base, data.cFileName, 63);
        base[63] = L'\0';
        dot = wcsrchr(base, L'.');
        if (dot != NULL && _wcsicmp(dot, L".bat") == 0) {
            *dot = L'\0';
        }
        wide_to_utf8(base, names[count], sizeof(names[count]));
        count++;
    } while (FindNextFileW(handle, &data));

    FindClose(handle);

    for (i = 1; i < count; i++) {
        char tmp[64];
        strncpy(tmp, names[i], sizeof(tmp) - 1);
        tmp[sizeof(tmp) - 1] = 0;
        j = i - 1;
        while (j >= 0 && _stricmp(names[j], tmp) > 0) {
            strncpy(names[j + 1], names[j], sizeof(names[j + 1]) - 1);
            names[j + 1][sizeof(names[j + 1]) - 1] = 0;
            j--;
        }
        strncpy(names[j + 1], tmp, sizeof(names[j + 1]) - 1);
        names[j + 1][sizeof(names[j + 1]) - 1] = 0;
    }

    for (i = 0; i < count; i++) {
        size_t used;

        if (i > 0) {
            used = strlen(out);
            if (used >= size - 1) {
                break;
            }
            strncat(out, ", ", size - used - 1);
        }
        used = strlen(out);
        if (used >= size - 1) {
            break;
        }
        strncat(out, names[i], size - used - 1);
    }
}

static void append_alias_line(char *msg, size_t size)
{
    char aliases[512];

    get_aliases(aliases, sizeof(aliases));
    if (aliases[0] != 0) {
        append(msg, size,
               tr("[INFO] 当前可用别名：%s\n",
                  "[INFO] Active aliases: %s\n"),
               aliases);
    }
}

/* ===== time parsing layer ===== */

/* Returns 1 when parsed, 0 when the text is not a duration at all,
 * -1 when it looks like a duration but is out of range. */
static int parse_duration(const char *text, time_t now, time_t *out)
{
    const char *p;
    long total;
    long value;
    int last_rank;
    int any;
    char *end;

    total = 0;
    last_rank = 4;
    any = 0;
    p = text;

    while (*p != 0) {
        int rank;

        if (!isdigit((unsigned char)*p)) {
            return 0;
        }

        value = strtol(p, &end, 10);
        if (end == p || value < 0 || value > (long)MAX_MINUTES * 60) {
            return -1;
        }

        switch (*end) {
        case 'h':
            rank = 3;
            break;
        case 'm':
            rank = 2;
            break;
        case 's':
            rank = 1;
            break;
        default:
            return 0;
        }

        /* same order rule as the Python regex: h, then m, then s */
        if (rank >= last_rank) {
            return 0;
        }
        last_rank = rank;
        any = 1;
        total += value * (rank == 3 ? 3600 : (rank == 2 ? 60 : 1));
        p = end + 1;
    }

    if (!any) {
        return 0;
    }
    if (total > (long)MAX_MINUTES * 60) {
        return -1;
    }

    *out = now + (time_t)total;
    return 1;
}

static int all_digits(const char *text)
{
    const char *p;

    if (*text == 0) {
        return 0;
    }
    for (p = text; *p != 0; p++) {
        if (!isdigit((unsigned char)*p)) {
            return 0;
        }
    }
    return 1;
}

static int parse_time_input(const char *text, time_t *out)
{
    char buf[64];
    size_t i;
    size_t len;
    time_t now;
    struct tm now_tm;
    struct tm target_tm;
    int hour;
    int minute;
    int consumed;
    int minutes;
    int duration_rc;
    time_t target;

    /* trim and lowercase */
    while (*text != 0 && isspace((unsigned char)*text)) {
        text++;
    }
    len = strlen(text);
    while (len > 0 && isspace((unsigned char)text[len - 1])) {
        len--;
    }
    if (len >= sizeof(buf)) {
        return 0;
    }
    for (i = 0; i < len; i++) {
        buf[i] = (char)tolower((unsigned char)text[i]);
    }
    buf[len] = 0;

    now = time(NULL);

    if (strcmp(buf, "now") == 0) {
        *out = now;
        return 1;
    }

    /* clock time: HH:MM */
    if (strchr(buf, ':') != NULL) {
        consumed = 0;
        if (sscanf(buf, "%d:%d%n", &hour, &minute, &consumed) != 2 ||
            consumed != (int)strlen(buf)) {
            return 0;
        }
        if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
            puts(tr("[WARN] 时间无效：小时 0-23，分钟 0-59。",
                    "[WARN] Invalid time. Hour 0-23, minute 0-59."));
            return 0;
        }

        now_tm = *localtime(&now);
        target_tm = now_tm;
        target_tm.tm_hour = hour;
        target_tm.tm_min = minute;
        target_tm.tm_sec = 0;
        target_tm.tm_isdst = -1;
        target = mktime(&target_tm);

        if (target <= now) {
            target_tm.tm_mday += 1;
            target_tm.tm_isdst = -1;
            target = mktime(&target_tm);
            printf(tr("[INFO] 该时间今天已过，改为明天 %02d:%02d 关机。\n",
                      "[INFO] Time has passed, scheduling for tomorrow at %02d:%02d.\n"),
                   hour, minute);
        }
        if (target == (time_t)-1) {
            return 0;
        }
        *out = target;
        return 1;
    }

    /* duration: 30m / 1h30m / 30s */
    if (strpbrk(buf, "hms") != NULL) {
        duration_rc = parse_duration(buf, now, out);
        if (duration_rc == 1) {
            return 1;
        }
        if (duration_rc == -1) {
            printf(tr("[WARN] 时长无效：需在 1 秒到 %d 小时之间。\n",
                      "[WARN] Invalid duration. Must be between 1 second and %d hours.\n"),
                   MAX_MINUTES / 60);
            puts(tr("[INFO] 更长的时长请直接使用 Windows 任务计划程序。",
                    "[INFO] Please use Windows Task Scheduler directly for longer durations."));
        } else {
            puts(tr("[WARN] 格式错误：请用 HH:MM、时长（30m / 1h30m）或分钟数（30）。",
                    "[WARN] Invalid format. Use HH:MM, duration (30m / 1h30m) or minutes (30)."));
        }
        return 0;
    }

    /* plain number: minutes */
    if (all_digits(buf)) {
        minutes = atoi(buf);
        if (minutes < 0 || minutes > MAX_MINUTES) {
            printf(tr("[WARN] 时长无效：需在 1 到 %d 分钟之间。\n",
                      "[WARN] Invalid duration. Must be between 1 and %d minutes.\n"),
                   MAX_MINUTES);
            puts(tr("[INFO] 更长的时长请直接使用 Windows 任务计划程序。",
                    "[INFO] Please use Windows Task Scheduler directly for longer durations."));
            return 0;
        }
        *out = now + (time_t)minutes * 60;
        return 1;
    }

    puts(tr("[WARN] 格式错误：请用 HH:MM、时长（30m / 1h30m）或分钟数（30）。",
            "[WARN] Invalid format. Use HH:MM, duration (30m / 1h30m) or minutes (30)."));
    return 0;
}

/* ===== core layer ===== */

static void format_time(time_t value, char *buf, size_t size)
{
    struct tm *lt;

    lt = localtime(&value);
    if (lt == NULL) {
        _snprintf(buf, size, "?");
        return;
    }
    strftime(buf, size, "%Y-%m-%d %H:%M", lt);
}

/* Format a remaining time given in minutes, e.g. "59 分钟" / "59m". */
static void format_left(long minutes, char *buf, size_t size)
{
    long hours;
    long mins;

    if (minutes < 1) {
        _snprintf(buf, size, "%s", tr("不到 1 分钟", "less than a minute"));
    } else if (minutes >= 60) {
        hours = minutes / 60;
        mins = minutes % 60;
        if (mins == 0) {
            _snprintf(buf, size, tr("%ld 小时", "%ldh"), hours);
        } else {
            _snprintf(buf, size, tr("%ld 小时 %ld 分钟", "%ldh %ldm"),
                      hours, mins);
        }
    } else {
        _snprintf(buf, size, tr("%ld 分钟", "%ldm"), minutes);
    }
}

static const char *action_word(int action)
{
    if (action == ACT_RESTART) {
        return tr("重启", "restart");
    }
    if (action == ACT_SLEEP) {
        return tr("休眠", "sleep");
    }
    return tr("关机", "shutdown");
}

/* Capitalized action name for English sentences; Chinese is unchanged. */
static void action_cap(int action, char *buf, size_t size)
{
    const char *word = action_word(action);

    if (g_chinese) {
        _snprintf(buf, size, "%s", word);
    } else {
        _snprintf(buf, size, "%c%s", (char)toupper((unsigned char)word[0]),
                  word + 1);
    }
}

/* Run a power action directly; never goes through schtasks. */
static int run_action_now(int action, int force, char *output, DWORD out_size)
{
    wchar_t cmd[1024];
    DWORD code;

    _snwprintf(cmd, 1024, L"%hs %hs", ACTION_EXE,
               shutdown_arguments(action, force));
    cmd[1023] = L'\0';

    if (!run_capture(cmd, output, out_size, &code)) {
        return 0;
    }
    if (code != 0) {
        return 0;
    }
    if (action == ACT_SLEEP &&
        (strstr(output, "hibernat") != NULL || strstr(output, "休眠") != NULL)) {
        return 0;
    }
    return 1;
}

static int execute_now(int action, int force, char *msg, size_t size)
{
    char output[2048];
    char word[32];

    delete_task(output, sizeof(output));
    if (run_action_now(action, force, output, sizeof(output))) {
        action_cap(action, word, sizeof(word));
        _snprintf(msg, size, tr("已执行%s。", "%s executed."), word);
        return ST_OK;
    }

    if (action == ACT_SLEEP) {
        _snprintf(msg, size, "%s",
                  tr("休眠失败，请确保系统已开启休眠功能。",
                     "Failed to sleep; make sure hibernation is enabled."));
    } else {
        _snprintf(msg, size, tr("%s失败：%s", "Failed to %s: %s"),
                  action_word(action), output);
    }
    return ST_ERROR;
}

static int schedule(int action, time_t target, int force, char *msg, size_t size)
{
    char output[2048];
    char when[32];
    char old_text[32];
    char left[64];
    char label[32];
    time_t previous;
    long remaining;
    long minutes;
    int previous_force;
    int previous_action;
    int found;

    remaining = (long)difftime(target, time(NULL));
    if (remaining <= 5) {
        return execute_now(action, force, msg, size);
    }

    found = query_task(&previous, &previous_force, &previous_action);
    if (!create_task(target, action, force, output, sizeof(output))) {
        _snprintf(msg, size,
                  tr("创建任务失败：%s", "Failed to create the task: %s"),
                  output);
        return ST_ERROR;
    }

    minutes = (remaining + 30) / 60;
    format_left(minutes, left, sizeof(left));
    format_time(target, when, sizeof(when));
    action_cap(action, label, sizeof(label));

    if (found == 1) {
        format_time(previous, old_text, sizeof(old_text));
        if (g_chinese) {
            _snprintf(msg, size, "已安排在 %s %s（%s后，替换了原计划 %s）。",
                      when, action_word(action), left, old_text);
        } else if (force) {
            _snprintf(msg, size,
                      "%s scheduled at %s (force, in %s, replaced the plan for %s).",
                      label, when, left, old_text);
        } else {
            _snprintf(msg, size,
                      "%s scheduled at %s (in %s, replaced the plan for %s).",
                      label, when, left, old_text);
        }
    } else {
        if (g_chinese) {
            _snprintf(msg, size, "已安排在 %s %s（%s后）。",
                      when, action_word(action), left);
        } else if (force) {
            _snprintf(msg, size, "%s scheduled at %s (force, in %s).",
                      label, when, left);
        } else {
            _snprintf(msg, size, "%s scheduled at %s (in %s).",
                      label, when, left);
        }
    }
    return ST_OK;
}

static int cancel(char *msg, size_t size)
{
    char output[2048];
    time_t target;
    int force;
    int action;
    int found;

    found = query_task(&target, &force, &action);
    if (found < 0) {
        _snprintf(msg, size, "%s",
                  tr("无法查询任务。", "Cannot query the task."));
        return ST_ERROR;
    }
    if (found == 0) {
        _snprintf(msg, size, "%s",
                  tr("当前没有计划关机。", "No shutdown is scheduled."));
        return ST_NOTHING;
    }

    if (delete_task(output, sizeof(output))) {
        _snprintf(msg, size, "%s",
                  tr("已取消计划关机。", "Scheduled shutdown canceled."));
        return ST_OK;
    }

    /* the task may have been removed by hand between the query and the delete */
    found = query_task(&target, &force, &action);
    if (found == 0) {
        _snprintf(msg, size, "%s",
                  tr("当前没有计划关机。", "No shutdown is scheduled."));
        return ST_NOTHING;
    }

    _snprintf(msg, size,
              tr("删除任务失败：%s", "Failed to delete the task: %s"),
              output);
    return ST_ERROR;
}

/* Remove an expired historical plan. Never touches an active countdown. */
static int clean(char *msg, size_t size)
{
    char output[2048];
    char when[32];
    time_t target;
    int force;
    int action;
    int found;
    int executed;

    found = query_task(&target, &force, &action);
    if (found < 0) {
        _snprintf(msg, size, "%s",
                  tr("无法查询任务。", "Cannot query the task."));
        return ST_ERROR;
    }
    if (found == 0) {
        _snprintf(msg, size, "%s",
                  tr("当前没有需要清理的记录。",
                     "There is no record to clean up."));
        return ST_INACTIVE;
    }

    if ((long)difftime(target, time(NULL)) > 0) {
        _snprintf(msg, size, "%s",
                  tr("当前有正在倒计时的计划，请使用 cancel 取消。",
                     "A shutdown is currently counting down; use cancel to remove it."));
        return ST_NOTHING;
    }

    executed = get_task_run_info();
    format_time(target, when, sizeof(when));

    if (!delete_task(output, sizeof(output))) {
        _snprintf(msg, size,
                  tr("清理失败：%s", "Failed to clean up: %s"), output);
        return ST_ERROR;
    }

    if (executed) {
        _snprintf(msg, size,
                  tr("已清理原定于 %s 的%s计划（状态：成功执行）。",
                     "Cleaned up the historical plan for %s (%s, executed successfully)."),
                  when, action_word(action));
    } else {
        _snprintf(msg, size,
                  tr("已清理原定于 %s 的%s计划（状态：已错过）。",
                     "Cleaned up the historical plan for %s (%s, missed)."),
                  when, action_word(action));
    }
    return ST_OK;
}

/* Builds the whole multi-line status block (labels included). */
static int get_status(char *msg, size_t size)
{
    char when[32];
    char left[64];
    char task_name[128];
    char word[32];
    time_t target;
    int force;
    int action;
    int found;
    long remaining;
    long minutes;

    msg[0] = 0;

    found = query_task(&target, &force, &action);
    if (found < 0) {
        append(msg, size, "%s\n",
               tr("[ERROR] 无法查询任务。", "[ERROR] Cannot query the task."));
        return ST_ERROR;
    }
    if (found == 0) {
        append(msg, size, "%s\n",
               tr("[INFO] 当前没有计划关机。",
                  "[INFO] No shutdown is currently scheduled."));
        append_alias_line(msg, size);
        return ST_INACTIVE;
    }

    action_cap(action, word, sizeof(word));
    remaining = (long)difftime(target, time(NULL));
    format_time(target, when, sizeof(when));

    if (remaining <= 0) {
        append(msg, size,
               tr("[INFO] 计划%s时间：%s\n",
                  "[INFO] %s scheduled at %s.\n"),
               word, when);
        append(msg, size, "%s\n",
               tr("[WARN] 发现已过期的历史计划，运行 muffinsd clean (-cl) 可清理。",
                  "[WARN] An expired plan was found. Run \"muffinsd clean (-cl)\" to clean it up."));
        append_alias_line(msg, size);
        return ST_INACTIVE;
    }

    minutes = (remaining + 30) / 60;
    format_left(minutes, left, sizeof(left));

    append(msg, size,
           tr("[INFO] 计划%s时间：%s\n", "[INFO] %s scheduled at %s.\n"),
           word, when);
    append(msg, size,
           tr("[INFO] 剩余时间：%s\n", "[INFO] Remaining time: %s\n"), left);

    if (force) {
        append(msg, size, "%s\n",
               tr("[WARN] 模式：强制（会关闭正在运行的程序）",
                  "[WARN] Mode: Force"));
        append(msg, size, "%s\n",
               tr("[WARN] 未保存的数据可能丢失。",
                  "[WARN] Unsaved data may be lost."));
    } else {
        append(msg, size, "%s\n",
               tr("[INFO] 模式：普通", "[INFO] Mode: Normal"));
    }

    wide_to_utf8(TASK_NAME_W, task_name, sizeof(task_name));
    append(msg, size,
           tr("[INFO] 任务：%s\n", "[INFO] Task: %s\n"), task_name);
    append_alias_line(msg, size);

    return ST_ACTIVE;
}

/* ===== presentation layer ===== */

static void print_status(int status, const char *msg)
{
    const char *label;

    if (status == ST_ERROR) {
        label = "ERROR";
    } else if (status == ST_NOTHING) {
        label = "WARN";
    } else {
        label = "INFO";
    }
    printf("[%s] %s\n", label, msg);
}

static void show_status_and_help(void)
{
    char msg[1024];

    printf("muffinsd v%s\n", APP_VERSION);
    get_status(msg, sizeof(msg));
    fputs(msg, stdout);
    printf("\n%s\n", tr("运行 muffinsd help 获取更多信息。（按回车键退出）",
                        "Run 'muffinsd help' for more information. (Press Enter to exit)"));
    fflush(stdout);

    if (getchar() == EOF) {
        /* piped input, nothing to wait for */
    }
}

static int usage_error(const char *detail)
{
    printf("[ERROR] %s\n", detail);
    puts(tr("运行 muffinsd --help 查看用法。",
            "Run 'muffinsd --help' for usage."));
    return 1;
}

static int run_cli(int argc, char **argv)
{
    char msg[2048];
    char text[64];
    char time_text[64];
    char alias_name[128];
    char detail[256];
    char time_set;
    char action_set;
    char force;
    char want_status;
    char want_cancel;
    char want_clean;
    char want_alias;
    char want_unalias;
    char alias_set;
    int action;
    time_t target;
    int i;

    if (argc < 2) {
        show_status_and_help();
        return 0;
    }

    /* help / version must be used alone */
    for (i = 1; i < argc; i++) {
        copy_lower(text, sizeof(text), argv[i]);
        if (strcmp(text, "-h") == 0 || strcmp(text, "--help") == 0 ||
            strcmp(text, "help") == 0) {
            if (argc > 2) {
                return usage_error(tr("help/--help 不能与其他参数一起使用。",
                                      "help/--help cannot be combined with other arguments."));
            }
            fputs(tr(HELP_ZH, HELP_EN), stdout);
            return 0;
        }
        if (strcmp(text, "-v") == 0 || strcmp(text, "--version") == 0) {
            if (argc > 2) {
                return usage_error(tr("--version 不能与其他参数一起使用。",
                                      "--version cannot be combined with other arguments."));
            }
            printf("muffinsd %s\n", APP_VERSION);
            return 0;
        }
    }

    time_set = 0;
    action_set = 0;
    action = ACT_SHUTDOWN;
    force = 0;
    want_status = 0;
    want_cancel = 0;
    want_clean = 0;
    want_alias = 0;
    want_unalias = 0;
    alias_set = 0;
    alias_name[0] = 0;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-C") == 0) {
            return usage_error(tr("不支持 -C；取消请用 -c，清理请用 -cl。",
                                  "Unsupported -C; use -c to cancel and -cl to clean."));
        }
        copy_lower(text, sizeof(text), argv[i]);

        if (strcmp(text, "-f") == 0 || strcmp(text, "--force") == 0) {
            force = 1;
        } else if (strcmp(text, "-s") == 0 || strcmp(text, "--status") == 0) {
            want_status = 1;
        } else if (strcmp(text, "cancel") == 0 ||
                   strcmp(text, "-c") == 0 ||
                   strcmp(text, "--cancel") == 0) {
            want_cancel = 1;
        } else if (strcmp(text, "clean") == 0 ||
                   strcmp(text, "-cl") == 0 ||
                   strcmp(text, "--clean") == 0) {
            want_clean = 1;
        } else if (strcmp(text, "status") == 0) {
            want_status = 1;
        } else if (strcmp(text, "alias") == 0) {
            want_alias = 1;
        } else if (strcmp(text, "unalias") == 0) {
            want_unalias = 1;
        } else if (text[0] == '-' && text[1] != 0) {
            _snprintf(detail, sizeof(detail),
                      tr("未知参数：%s", "Unknown argument: %s"), argv[i]);
            return usage_error(detail);
        } else if (!action_set && !time_set && !want_alias && !want_unalias &&
                   (strcmp(text, "shutdown") == 0 ||
                    strcmp(text, "restart") == 0 ||
                    strcmp(text, "sleep") == 0 ||
                    strcmp(text, "hibernate") == 0)) {
            action_set = 1;
            if (strcmp(text, "restart") == 0) {
                action = ACT_RESTART;
            } else if (strcmp(text, "sleep") == 0 ||
                       strcmp(text, "hibernate") == 0) {
                action = ACT_SLEEP;
            } else {
                action = ACT_SHUTDOWN;
            }
        } else {
            if (want_alias || want_unalias) {
                if (alias_set) {
                    return usage_error(tr("只能指定一个别名。",
                                          "Only one alias name is allowed."));
                }
                alias_set = 1;
                strncpy(alias_name, argv[i], sizeof(alias_name) - 1);
                alias_name[sizeof(alias_name) - 1] = 0;
            } else {
                if (time_set) {
                    return usage_error(tr("只能指定一个时间参数。",
                                          "Only one time value is allowed."));
                }
                time_set = 1;
                strncpy(time_text, text, sizeof(time_text) - 1);
                time_text[sizeof(time_text) - 1] = 0;
            }
        }
    }

    if (want_alias && want_unalias) {
        return usage_error(tr("alias 和 unalias 不能同时使用。",
                              "alias and unalias cannot be used together."));
    }
    if ((want_alias || want_unalias) &&
        (time_set || want_status || want_cancel || want_clean || action_set)) {
        return usage_error(tr("alias/unalias 不能与其他参数一起使用。",
                              "alias/unalias cannot be combined with other arguments."));
    }
    if (want_unalias && force) {
        return usage_error(tr("unalias 不接受 --force。",
                              "unalias does not accept --force."));
    }
    if ((want_alias || want_unalias) && !alias_set) {
        return usage_error(tr("缺少别名名称，例如：muffinsd alias sd",
                              "Missing alias name, e.g. muffinsd alias sd"));
    }

    if (want_alias) {
        int status = make_alias(alias_name, (int)force, msg, sizeof(msg));
        print_status(status, msg);
        return status == ST_OK ? 0 : 1;
    }

    if (want_unalias) {
        int status = remove_alias(alias_name, msg, sizeof(msg));
        print_status(status, msg);
        return status == ST_OK ? 0 : 1;
    }

    if (want_cancel && want_clean) {
        return usage_error(tr("cancel 和 clean 不能同时使用。",
                              "cancel and clean cannot be used together."));
    }
    if (want_cancel && (time_set || want_status || force || action_set)) {
        return usage_error(tr("cancel 不能与其他参数一起使用。",
                              "cancel cannot be combined with other arguments."));
    }
    if (want_status && (time_set || force || action_set)) {
        return usage_error(tr("status 不能与时间、动作或 --force 一起使用。",
                              "status cannot be combined with a time value, an action or --force."));
    }
    if (want_clean && (time_set || want_status || force || action_set)) {
        return usage_error(tr("clean 不能与其他参数一起使用。",
                              "clean cannot be combined with other arguments."));
    }

    if (want_cancel) {
        print_status(cancel(msg, sizeof(msg)), msg);
        return 0;
    }

    if (want_clean) {
        int status = clean(msg, sizeof(msg));
        print_status(status, msg);
        return (status == ST_ERROR || status == ST_NOTHING) ? 1 : 0;
    }

    if (want_status) {
        int status = get_status(msg, sizeof(msg));
        fputs(msg, stdout);
        return status == ST_ERROR ? 1 : 0;
    }

    if (!time_set) {
        return usage_error(tr("缺少时间参数，例如：muffinsd 30",
                              "Missing time value, e.g. muffinsd 30"));
    }

    if (!parse_time_input(time_text, &target)) {
        return 1;
    }

    print_status(schedule(action, target, (int)force, msg, sizeof(msg)), msg);
    return 0;
}

int main(int argc, char **argv)
{
    int status;

    SetConsoleOutputCP(CP_UTF8);
    g_chinese = detect_chinese();

    status = run_cli(argc, argv);
    return status == 0 ? 0 : 1;
}
