# muffinsd.py - Windows 定时关机工具（基于任务计划程序）

import ctypes
import os
import re
import shutil
import subprocess
import sys
import tempfile
from datetime import datetime, timedelta
from pathlib import Path

APP_VERSION = "1.3.0"

# 别名文件写在 muffinsd 所在目录（Python 版取脚本目录）。
EXE_DIR = Path(__file__).resolve().parent
ALIAS_MARKER = "muffinsd.exe"
ALIAS_TEMPLATE = '@echo off\r\n"%~dp0muffinsd.exe" %*\r\n'
ALIAS_RESERVED = (
    "con", "prn", "aux", "nul",
    "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9",
    "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9",
)

# 测试/演示用：设置 MUFFINSD_DRY_RUN=1 后，任何真实电源操作、任务创建和删除都不会执行。
DRY_RUN = os.environ.get("MUFFINSD_DRY_RUN") == "1"


# ===== 语言区 =====
def is_chinese_system():
    """系统界面语言是中文时返回 True。"""
    try:
        langid = ctypes.windll.kernel32.GetUserDefaultUILanguage()
    except (AttributeError, OSError):
        return False
    return (langid & 0x03FF) == 0x04  # LANG_CHINESE


CHINESE = is_chinese_system()


def tr(zh, en):
    """按系统语言选文案：中文系统用中文，其余统一英文。"""
    return zh if CHINESE else en


# ===== 常量区 =====
TASK_NAME = "muffinsd_shutdown"
MAX_MINUTES = 1440

OK = "ok"
NOTHING_TO_CANCEL = "nothing_to_cancel"
ERROR = "error"
ACTIVE = "active"
INACTIVE = "inactive"

SHUTDOWN = "shutdown"
RESTART = "restart"
SLEEP = "sleep"

# 任务 XML 模板。用 XML 而不是命令行参数，是因为 /sc once /sd 的日期格式跟系统语言绑定，
# 而 XML 里的 StartBoundary 是固定的 ISO 格式，换语言也不会变。
TASK_XML = """<?xml version="1.0" encoding="UTF-16"?>
<Task version="1.2" xmlns="http://schemas.microsoft.com/windows/2004/02/mit/task">
  <RegistrationInfo>
    <Description>muffinsd scheduled shutdown</Description>
  </RegistrationInfo>
  <Triggers>
    <TimeTrigger>
      <StartBoundary>__START__</StartBoundary>
      <Enabled>true</Enabled>
    </TimeTrigger>
  </Triggers>
  <Principals>
    <Principal id="Author">
      <LogonType>InteractiveToken</LogonType>
      <RunLevel>LeastPrivilege</RunLevel>
    </Principal>
  </Principals>
  <Settings>
    <MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>
    <DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>
    <StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>
    <AllowHardTerminate>true</AllowHardTerminate>
    <StartWhenAvailable>false</StartWhenAvailable>
    <RunOnlyIfNetworkAvailable>false</RunOnlyIfNetworkAvailable>
    <AllowStartOnDemand>true</AllowStartOnDemand>
    <Enabled>true</Enabled>
    <Hidden>false</Hidden>
    <RunOnlyIfIdle>false</RunOnlyIfIdle>
    <WakeToRun>false</WakeToRun>
    <ExecutionTimeLimit>PT5M</ExecutionTimeLimit>
    <Priority>7</Priority>
  </Settings>
  <Actions Context="Author">
    <Exec>
      <Command>shutdown</Command>
      <Arguments>__ARGS__</Arguments>
    </Exec>
  </Actions>
</Task>
"""

HELP_ZH = (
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
    "注意: --force 会强制关闭程序，未保存的数据可能丢失。"
)

HELP_EN = (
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
    "Note: --force closes programs without saving; unsaved data may be lost."
)


def help_text():
    """帮助文本按系统语言返回。"""
    return tr(HELP_ZH, HELP_EN)


# ===== 系统调用区 =====
def run_schtasks(args):
    """跑 schtasks 命令，返回 (returncode, output)。"""
    try:
        result = subprocess.run(
            ["schtasks"] + args,
            capture_output=True,
            text=True,
            errors="replace",
        )
    except FileNotFoundError:
        return -1, "command not found: schtasks"
    output = (result.stdout + result.stderr).strip()
    return result.returncode, output


def shutdown_arguments(action, force):
    """按动作生成 shutdown.exe 参数。休眠绝不能带 /t。"""
    if action == SLEEP:
        return "/h /f" if force else "/h"
    if action == RESTART:
        return "/r /f /t 0" if force else "/r /t 0"
    return "/s /f /t 0" if force else "/s /t 0"


def task_xml(target, action, force):
    """把目标时间、动作和参数填进 XML 模板。"""
    text = TASK_XML.replace("__START__", target.strftime("%Y-%m-%dT%H:%M:%S"))
    return text.replace("__ARGS__", shutdown_arguments(action, force))


def create_task(target, action, force):
    """创建（覆盖）任务，返回 (ok, output)。"""
    if DRY_RUN:
        return True, "dry run"
    path = os.path.join(tempfile.gettempdir(), f"muffinsd_{os.getpid()}.xml")
    try:
        with open(path, "w", encoding="utf-16") as f:
            f.write(task_xml(target, action, force))
        rc, output = run_schtasks(["/create", "/tn", TASK_NAME, "/xml", path, "/f"])
        return rc == 0, output
    except OSError as e:
        return False, str(e)
    finally:
        try:
            os.remove(path)
        except OSError:
            pass


def query_task():
    """查询任务，返回 (target, action, force, output, ok)。

    ok=False 表示查询本身失败；ok=True 且 target=None 表示没有计划。
    """
    rc, output = run_schtasks(["/query", "/tn", TASK_NAME, "/xml"])
    if rc == -1:
        return None, SHUTDOWN, False, output, False
    if rc != 0:
        # "拒绝访问" 是真失败，其余按“没有任务”处理
        if "denied" in output.lower() or "拒绝访问" in output:
            return None, SHUTDOWN, False, output, False
        return None, SHUTDOWN, False, "", True

    action = SHUTDOWN
    force = False
    m = re.search(r"<Arguments>([^<]*)</Arguments>", output)
    if m:
        tokens = [token.lower() for token in re.split(r"\s+", m.group(1).strip())
                  if token]
        force = any(token in ("/f", "-f") for token in tokens)
        if "/r" in tokens:
            action = RESTART
        elif "/h" in tokens:
            action = SLEEP

    m = re.search(r"<StartBoundary>([^<]+)</StartBoundary>", output)
    if not m:
        return None, SHUTDOWN, False, "cannot find StartBoundary in task xml", False

    value = m.group(1).strip()[:19]
    try:
        target = datetime.strptime(value, "%Y-%m-%dT%H:%M:%S")
    except ValueError:
        return None, SHUTDOWN, False, f"unexpected StartBoundary format: {m.group(1)}", False
    return target, action, force, "", True


def delete_task():
    """删除任务，返回 (ok, output)。"""
    if DRY_RUN:
        return True, "dry run"
    rc, output = run_schtasks(["/delete", "/tn", TASK_NAME, "/f"])
    return rc == 0, output


def get_task_run_info():
    """任务上次执行结果为 0 时返回 True（说明真的执行过）。"""
    try:
        result = subprocess.run(
            ["powershell", "-NoProfile", "-Command",
             f"(Get-ScheduledTaskInfo -TaskName '{TASK_NAME}').LastTaskResult"],
            capture_output=True,
            text=True,
            errors="replace",
        )
    except FileNotFoundError:
        return False

    lines = [line.strip() for line in result.stdout.splitlines() if line.strip()]
    if not lines:
        return False
    try:
        value = int(lines[-1], 0)
    except ValueError:
        return False
    return value == 0


# ===== 别名区 =====
def alias_name_error(name):
    """返回名称错误说明；合法时返回 None。"""
    if not name:
        return tr("别名名称不能为空。", "Alias name cannot be empty.")
    if len(name) > 60:
        return tr("别名名称过长（最多 60 个字符）。",
                  "Alias name is too long (max 60 characters).")
    if name in (".", ".."):
        return tr("别名名称无效。", "Invalid alias name.")
    for ch in name:
        if not (ch.isascii() and (ch.isalnum() or ch in "._-")):
            return tr(f"别名名称包含非法字符：{name}",
                      f"Alias name contains invalid characters: {name}")

    lowered = name.lower()
    if lowered in ("muffinsd", "shutdown"):
        return tr(f'不允许使用 "{name}" 作为别名。',
                  f'"{name}" cannot be used as an alias.')
    if lowered in ALIAS_RESERVED:
        return tr(f'"{name}" 是 Windows 保留名称，不能作为别名。',
                  f'"{name}" is a reserved Windows name and cannot be used as an alias.')
    return None


def get_aliases():
    """扫描 muffinsd 所在目录，返回调用 muffinsd.exe 的 .bat 别名。"""
    names = []
    try:
        for path in EXE_DIR.glob("*.bat"):
            try:
                text = path.read_text(encoding="ascii", errors="ignore")
            except OSError:
                continue
            if ALIAS_MARKER in text.lower():
                names.append(path.stem)
    except OSError:
        return []
    return sorted(names, key=str.lower)


def alias_status_line():
    """状态输出末尾的别名行；没有别名时返回空字符串。"""
    aliases = get_aliases()
    if not aliases:
        return ""
    joined = ", ".join(aliases)
    return tr(f"[INFO] 当前可用别名：{joined}\n",
              f"[INFO] Active aliases: {joined}\n")


def make_alias(name, force):
    """创建 <name>.bat 别名，返回 (status, message)。"""
    problem = alias_name_error(name)
    if problem is not None:
        return ERROR, problem

    target = EXE_DIR / f"{name}.bat"
    found = shutil.which(name)
    if found:
        same = (os.path.normcase(os.path.abspath(found)) ==
                os.path.normcase(os.path.abspath(target)))
        if not same and not force:
            return NOTHING_TO_CANCEL, tr(
                f'系统已存在名为 "{name}" 的命令（位于 {found}）。为防止冲突，已取消创建。'
                f'如确需创建，请使用：muffinsd alias {name} -f。',
                f'A command named "{name}" already exists ({found}). Creation canceled '
                f'to avoid a conflict. To create it anyway, run: muffinsd alias {name} -f.')

    try:
        target.write_bytes(ALIAS_TEMPLATE.encode("ascii"))
    except OSError as e:
        return ERROR, tr(f"创建别名失败：{e}", f"Failed to create alias: {e}")

    return OK, tr(
        f'成功创建别名 "{name}"！请重新打开终端（或重启 CMD/PowerShell），输入 {name} 即可使用。',
        f'Alias "{name}" created. Reopen the terminal (or restart CMD/PowerShell) '
        f'and type {name} to use it.')


def remove_alias(name):
    """删除 <name>.bat 别名，返回 (status, message)。"""
    problem = alias_name_error(name)
    if problem is not None:
        return ERROR, problem

    target = EXE_DIR / f"{name}.bat"
    try:
        text = target.read_text(encoding="ascii", errors="ignore")
    except OSError:
        return NOTHING_TO_CANCEL, tr(f'未找到名为 "{name}" 的别名。',
                                     f'No alias named "{name}" was found.')

    if ALIAS_MARKER not in text.lower():
        return NOTHING_TO_CANCEL, tr(f'未找到名为 "{name}" 的别名。',
                                     f'No alias named "{name}" was found.')

    try:
        target.unlink()
    except OSError as e:
        return ERROR, tr(f"删除别名失败：{e}", f"Failed to delete alias: {e}")

    return OK, tr(f'成功删除别名 "{name}"。', f'Alias "{name}" deleted.')


# ===== 时间解析区 =====
def parse_time_input(text):
    """把用户输入解析成目标 datetime，失败返回 None。"""
    text = text.strip().lower()
    now = datetime.now()

    if text == "now":
        return now

    # 时间点：HH:MM
    m = re.fullmatch(r"(\d{1,2}):(\d{2})", text)
    if m:
        hour = int(m.group(1))
        minute = int(m.group(2))
        if not (0 <= hour < 24 and 0 <= minute < 60):
            print(tr("[WARN] 时间无效：小时 0-23，分钟 0-59。",
                     "[WARN] Invalid time. Hour 0-23, minute 0-59."))
            return None
        target = now.replace(hour=hour, minute=minute, second=0, microsecond=0)
        if target <= now:
            target += timedelta(days=1)  # 今天已过，顺延到明天
            hhmm = target.strftime("%H:%M")
            print(tr(f"[INFO] 该时间今天已过，改为明天 {hhmm} 关机。",
                     f"[INFO] Time has passed, scheduling for tomorrow at {hhmm}."))
        return target

    # 时长：h/m/s
    m = re.fullmatch(r"(?:(\d+)h)?(?:(\d+)m)?(?:(\d+)s)?", text)
    if m and any(m.groups()):
        hours = int(m.group(1) or 0)
        minutes = int(m.group(2) or 0)
        seconds = int(m.group(3) or 0)
        total_seconds = hours * 3600 + minutes * 60 + seconds
        if total_seconds > MAX_MINUTES * 60:
            limit = MAX_MINUTES // 60
            print(tr(f"[WARN] 时长无效：需在 1 秒到 {limit} 小时之间。",
                     f"[WARN] Invalid duration. Must be between 1 second and {limit} hours."))
            print(tr("[INFO] 更长的时长请直接使用 Windows 任务计划程序。",
                     "[INFO] Please use Windows Task Scheduler directly for longer durations."))
            return None
        return now + timedelta(seconds=total_seconds)

    # 纯数字：分钟
    if text.isdigit():
        minutes = int(text)
        if not (0 <= minutes <= MAX_MINUTES):
            print(tr(f"[WARN] 时长无效：需在 1 到 {MAX_MINUTES} 分钟之间。",
                     f"[WARN] Invalid duration. Must be between 1 and {MAX_MINUTES} minutes."))
            print(tr("[INFO] 更长的时长请直接使用 Windows 任务计划程序。",
                     "[INFO] Please use Windows Task Scheduler directly for longer durations."))
            return None
        return now + timedelta(minutes=minutes)

    print(tr("[WARN] 格式错误：请用 HH:MM、时长（30m / 1h30m）或分钟数（30）。",
             "[WARN] Invalid format. Use HH:MM, duration (30m / 1h30m) or minutes (30)."))
    return None


# ===== 核心层 =====
def action_word(action):
    """动作的本地化名称（小写/中文）。"""
    if action == RESTART:
        return tr("重启", "restart")
    if action == SLEEP:
        return tr("休眠", "sleep")
    return tr("关机", "shutdown")


def action_cap(action):
    """英文句首大写；中文原样返回。"""
    word = action_word(action)
    return word if CHINESE else word[0].upper() + word[1:]


def format_left(minutes):
    """把剩余分钟数格式化成 '1 小时 30 分钟' / '1h 30m'。"""
    if minutes < 1:
        return tr("不到 1 分钟", "less than a minute")
    if minutes >= 60:
        hours, minutes = divmod(minutes, 60)
        if minutes == 0:
            return tr(f"{hours} 小时", f"{hours}h")
        return tr(f"{hours} 小时 {minutes} 分钟", f"{hours}h {minutes}m")
    return tr(f"{minutes} 分钟", f"{minutes}m")


def run_action(action, force):
    """直接执行电源动作，返回 (ok, output)。"""
    if DRY_RUN:
        return True, "dry run"
    args = shutdown_arguments(action, force).split()
    try:
        result = subprocess.run(
            ["shutdown"] + args,
            capture_output=True,
            text=True,
            errors="replace",
        )
    except FileNotFoundError:
        return False, "command not found: shutdown"

    output = (result.stdout + result.stderr).strip()
    if result.returncode != 0:
        return False, output
    if action == SLEEP and ("hibernat" in output.lower() or "休眠" in output):
        return False, output
    return True, output


def execute_now(action, force):
    """立刻执行：先清理旧任务，再直接调用 shutdown，不走 schtasks。"""
    delete_task()
    ok, output = run_action(action, force)

    if ok:
        return OK, tr(f"已执行{action_word(action)}。",
                      f"{action_cap(action)} executed.")
    if action == SLEEP:
        return ERROR, tr("休眠失败，请确保系统已开启休眠功能。",
                         "Failed to sleep; make sure hibernation is enabled.")
    return ERROR, tr(f"{action_word(action)}失败：{output}",
                     f"Failed to {action_word(action)}: {output}")


def schedule(target, action, force):
    """创建任务或立刻执行，返回 (status, message)。"""
    remaining = (target - datetime.now()).total_seconds()
    if remaining <= 5:
        return execute_now(action, force)

    previous, _, _, _, _ = query_task()

    ok, output = create_task(target, action, force)
    if not ok:
        return ERROR, tr(f"创建任务失败：{output}",
                         f"Failed to create the task: {output}")

    left = format_left(int((remaining + 30) // 60))
    when = target.strftime("%Y-%m-%d %H:%M")

    if previous is not None:
        old = previous.strftime("%Y-%m-%d %H:%M")
        if force:
            return OK, tr(f"已安排在 {when} {action_word(action)}（{left}后，替换了原计划 {old}）。",
                          f"{action_cap(action)} scheduled at {when} (force, in {left}, replaced the plan for {old}).")
        return OK, tr(f"已安排在 {when} {action_word(action)}（{left}后，替换了原计划 {old}）。",
                      f"{action_cap(action)} scheduled at {when} (in {left}, replaced the plan for {old}).")

    if force:
        return OK, tr(f"已安排在 {when} {action_word(action)}（{left}后）。",
                      f"{action_cap(action)} scheduled at {when} (force, in {left}).")
    return OK, tr(f"已安排在 {when} {action_word(action)}（{left}后）。",
                  f"{action_cap(action)} scheduled at {when} (in {left}).")


def cancel():
    """删除关机任务，返回 (status, message)。"""
    target, action, force, output, ok = query_task()
    if not ok:
        return ERROR, tr("无法查询任务。", "Cannot query the task.")
    if target is None:
        return NOTHING_TO_CANCEL, tr("当前没有计划关机。",
                                     "No shutdown is scheduled.")

    deleted, output = delete_task()
    if deleted:
        return OK, tr("已取消计划关机。", "Scheduled shutdown canceled.")

    # 任务可能在这两步之间被人手动删掉了
    remaining, action, force, _, query_ok = query_task()
    if query_ok and remaining is None:
        return NOTHING_TO_CANCEL, tr("当前没有计划关机。",
                                     "No shutdown is scheduled.")
    return ERROR, tr(f"删除任务失败：{output}",
                     f"Failed to delete the task: {output}")


def clean():
    """清理已过期的历史计划，返回 (status, message)。"""
    target, action, force, output, ok = query_task()
    if not ok:
        return ERROR, tr("无法查询任务。", "Cannot query the task.")
    if target is None:
        return INACTIVE, tr("当前没有需要清理的记录。",
                            "There is no record to clean up.")
    if (target - datetime.now()).total_seconds() > 0:
        return NOTHING_TO_CANCEL, tr("当前有正在倒计时的计划，请使用 cancel 取消。",
                                     "A shutdown is currently counting down; use cancel to remove it.")

    executed = get_task_run_info()
    when = target.strftime("%Y-%m-%d %H:%M")
    deleted, output = delete_task()
    if not deleted:
        return ERROR, tr(f"清理失败：{output}",
                         f"Failed to clean up: {output}")

    if executed:
        return OK, tr(f"已清理原定于 {when} 的{action_word(action)}计划（状态：成功执行）。",
                      f"Cleaned up the historical {action_word(action)} plan for {when} (status: executed successfully).")
    return OK, tr(f"已清理原定于 {when} 的{action_word(action)}计划（状态：已错过）。",
                  f"Cleaned up the historical {action_word(action)} plan for {when} (status: missed).")


def get_status():
    """查询当前状态，返回 (status, 多行文本)。"""
    target, action, force, output, ok = query_task()
    if not ok:
        return ERROR, tr("[ERROR] 无法查询任务。\n",
                         "[ERROR] Cannot query the task.\n")
    if target is None:
        return INACTIVE, tr("[INFO] 当前没有计划关机。\n",
                            "[INFO] No shutdown is currently scheduled.\n") + alias_status_line()

    remaining = (target - datetime.now()).total_seconds()
    when = target.strftime("%Y-%m-%d %H:%M")
    if remaining <= 0:
        lines = [
            tr(f"[INFO] 计划{action_word(action)}时间：{when}\n",
               f"[INFO] {action_cap(action)} scheduled at {when}.\n"),
            tr("[WARN] 发现已过期的历史计划，运行 muffinsd clean (-cl) 可清理。\n",
               "[WARN] An expired plan was found. Run \"muffinsd clean (-cl)\" to clean it up.\n"),
        ]
        return INACTIVE, "".join(lines) + alias_status_line()

    minutes = int((remaining + 30) // 60)
    left = format_left(minutes)

    lines = [
        tr(f"[INFO] 计划{action_word(action)}时间：{when}\n",
           f"[INFO] {action_cap(action)} scheduled at {when}.\n"),
        tr(f"[INFO] 剩余时间：{left}\n",
           f"[INFO] Remaining time: {left}\n"),
    ]
    if force:
        lines.append(tr("[WARN] 模式：强制（会关闭正在运行的程序）\n",
                        "[WARN] Mode: Force\n"))
        lines.append(tr("[WARN] 未保存的数据可能丢失。\n",
                        "[WARN] Unsaved data may be lost.\n"))
    else:
        lines.append(tr("[INFO] 模式：普通\n", "[INFO] Mode: Normal\n"))
    lines.append(tr(f"[INFO] 任务：{TASK_NAME}\n",
                    f"[INFO] Task: {TASK_NAME}\n"))
    lines.append(alias_status_line())
    return ACTIVE, "".join(lines)


# ===== 表现层 =====
def format_status(status, message):
    """把状态映射成 [INFO]/[WARN]/[ERROR] 前缀。"""
    if status == ERROR:
        label = "ERROR"
    elif status == NOTHING_TO_CANCEL:
        label = "WARN"
    else:
        label = "INFO"
    return f"[{label}] {message}"


def usage_error(detail):
    """参数错误：说明 + 帮助提示。"""
    print(f"[ERROR] {detail}")
    print(tr("运行 muffinsd --help 查看用法。",
             "Run 'muffinsd --help' for usage."))
    return 1


def show_status_and_help():
    """无参数时的落点：版本 + 状态 + 提示，然后等回车。"""
    print(f"muffinsd v{APP_VERSION}")
    _, block = get_status()
    print(block, end="")
    print()
    print(tr("运行 muffinsd help 获取更多信息。（按回车键退出）",
             "Run 'muffinsd help' for more information. (Press Enter to exit)"))
    try:
        input()
    except EOFError:
        pass


def run_cli(args):
    """命令行入口，返回退出码。"""
    if not args:
        show_status_and_help()
        return 0

    lowered = [arg.lower() for arg in args]

    # help / version 只能单独使用
    for item in lowered:
        if item in ("-h", "--help", "help"):
            if len(args) > 1:
                return usage_error(tr("help/--help 不能与其他参数一起使用。",
                                      "help/--help cannot be combined with other arguments."))
            print(help_text())
            return 0
        if item in ("-v", "--version"):
            if len(args) > 1:
                return usage_error(tr("--version 不能与其他参数一起使用。",
                                      "--version cannot be combined with other arguments."))
            print(f"muffinsd {APP_VERSION}")
            return 0

    action = SHUTDOWN
    action_set = False
    force = False
    want_status = False
    want_cancel = False
    want_clean = False
    want_alias = False
    want_unalias = False
    alias_name = None
    time_text = None

    for original in args:
        if original == "-C":
            return usage_error(tr("不支持 -C；取消请用 -c，清理请用 -cl。",
                                  "Unsupported -C; use -c to cancel and -cl to clean."))
        item = original.lower()

        if item in ("-f", "--force"):
            force = True
        elif item in ("-s", "--status", "status"):
            want_status = True
        elif item in ("-c", "--cancel", "cancel"):
            want_cancel = True
        elif item in ("-cl", "--clean", "clean"):
            want_clean = True
        elif item == "alias":
            want_alias = True
        elif item == "unalias":
            want_unalias = True
        elif item.startswith("-") and len(item) > 1:
            return usage_error(tr(f"未知参数：{original}",
                                  f"Unknown argument: {original}"))
        elif (not action_set and time_text is None and
              not want_alias and not want_unalias and
              item in ("shutdown", "restart", "sleep", "hibernate")):
            action_set = True
            if item == "restart":
                action = RESTART
            elif item in ("sleep", "hibernate"):
                action = SLEEP
        else:
            if want_alias or want_unalias:
                if alias_name is not None:
                    return usage_error(tr("只能指定一个别名。",
                                          "Only one alias name is allowed."))
                alias_name = original
            else:
                if time_text is not None:
                    return usage_error(tr("只能指定一个时间参数。",
                                          "Only one time value is allowed."))
                time_text = item

    if want_alias and want_unalias:
        return usage_error(tr("alias 和 unalias 不能同时使用。",
                              "alias and unalias cannot be used together."))
    if (want_alias or want_unalias) and (
            time_text is not None or want_status or want_cancel or
            want_clean or action_set):
        return usage_error(tr("alias/unalias 不能与其他参数一起使用。",
                              "alias/unalias cannot be combined with other arguments."))
    if want_unalias and force:
        return usage_error(tr("unalias 不接受 --force。",
                              "unalias does not accept --force."))
    if want_alias or want_unalias:
        if alias_name is None:
            return usage_error(tr("缺少别名名称，例如：muffinsd alias sd",
                                  "Missing alias name, e.g. muffinsd alias sd"))

    if want_alias:
        status, message = make_alias(alias_name, force)
        print(format_status(status, message))
        return 0 if status == OK else 1

    if want_unalias:
        status, message = remove_alias(alias_name)
        print(format_status(status, message))
        return 0 if status == OK else 1

    if want_cancel and want_clean:
        return usage_error(tr("cancel 和 clean 不能同时使用。",
                              "cancel and clean cannot be used together."))
    if want_cancel and (time_text is not None or want_status or force or action_set):
        return usage_error(tr("cancel 不能与其他参数一起使用。",
                              "cancel cannot be combined with other arguments."))
    if want_status and (time_text is not None or force or action_set):
        return usage_error(tr("status 不能与时间、动作或 --force 一起使用。",
                              "status cannot be combined with a time value, an action or --force."))
    if want_clean and (time_text is not None or want_status or force or action_set):
        return usage_error(tr("clean 不能与其他参数一起使用。",
                              "clean cannot be combined with other arguments."))

    if want_cancel:
        status, message = cancel()
        print(format_status(status, message))
        return 0

    if want_clean:
        status, message = clean()
        print(format_status(status, message))
        return 0 if status in (OK, INACTIVE) else 1

    if want_status:
        status, block = get_status()
        print(block, end="")
        return 0 if status != ERROR else 1

    if time_text is None:
        return usage_error(tr("缺少时间参数，例如：muffinsd 30",
                              "Missing time value, e.g. muffinsd 30"))

    target = parse_time_input(time_text)
    if target is None:
        return 1

    status, message = schedule(target, action, force)
    print(format_status(status, message))
    return 0 if status == OK else 1


def main():
    return run_cli(sys.argv[1:])


if __name__ == "__main__":
    sys.exit(main())
