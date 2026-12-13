# muffinsd

**一款轻量级的 Windows 定时关机命令行工具 / A lightweight command-line scheduled shutdown utility for Windows.**

<p align="center">
  <a href="#简体中文"><b>简体中文</b></a> ｜ <a href="#english">English</a>
</p>

---

## 简体中文

`muffinsd` 旨在让系统定时关机变得简单、直接且易于管理。

通过命令行，用户可以创建、查询和取消定时关机任务，并根据需要选择普通关机或强制关机模式。

### 项目简介

有时候，我们只是希望电脑在一段时间后自动关机。

`muffinsd` 希望让这件事变得简单而可控。

它采用 Windows 任务计划程序管理定时关机任务。完成任务创建后，程序即可退出，由 Windows 负责后续执行，无需让工具始终在后台运行。

### 功能特性

- **多种电源动作** —— 关机、重启、休眠（`shutdown` / `restart` / `sleep`）。
- **定时或立即执行** —— 支持 `30`、`30m`、`1h30m`、`23:00`，以及 `now` / `0` 立即执行。
- **任务查询** —— 查看计划时间、剩余时间与关机模式。
- **任务取消** —— 取消由 `muffinsd` 创建的关机任务。
- **命令别名** —— 用 `alias` 生成短命令（如 `sd`），`status` 可查看当前别名。
- **强制关机** —— 支持强制关闭正在运行的应用程序。
- **轻量命令行** —— 简洁直观的命令行操作，程序无需常驻后台。
- **中英双语** —— 根据 Windows 系统界面语言自动切换。

### 环境要求

- Windows 10 / 11（64 位）
- 定时任务不需要管理员权限（以当前用户身份运行）；在安装目录创建别名需要写权限，安装版通常要管理员。
- 从源码构建需要 C 编译器（如 MinGW-w64 `gcc`）

### 安装

#### 下载

发布后可从 [Releases](https://github.com/AlleinMuffin/muffinsd/releases) 页面获取最新版本（`v1.3.0`）；发布之前，请按“从源码构建”一节自行编译。

1. 下载适用于 Windows 的可执行文件。
2. 如果下载的是压缩包，请先解压。
3. 将 `muffinsd.exe` 放置在合适的目录中。
4. 通过命令提示符或 PowerShell 运行程序。

#### 添加到 PATH（可选）

将 `muffinsd.exe` 所在目录添加到 Windows 环境变量 `PATH` 中。

完成后，即可在任意终端目录下直接使用 `muffinsd` 命令。

### 使用方法

#### 动作

| 动作 | 说明 |
|---|---|
| `shutdown` | 关机（默认，可省略） |
| `restart` | 重启 |
| `sleep` | 休眠（`hibernate` 同义） |

动作写在时间前面，例如 `muffinsd restart 30`、`muffinsd sleep 23:00`。

#### 时间格式

| 输入 | 说明 |
|---|---|
| `30` | 30 分钟后 |
| `30m` | 30 分钟后 |
| `30s` | 30 秒后 |
| `1h30m` | 1 小时 30 分钟后 |
| `23:00` | 当天 23:00（若已过则顺延到明天） |
| `now` / `0` / `0s` | 立即执行（5 秒内视为立刻） |

时间上限为 24 小时。

#### 基本命令

```powershell
# 30 分钟后关机
muffinsd 30

# 30 分钟后强制关机
muffinsd 30 --force

# 30 分钟后重启
muffinsd restart 30

# 23:00 休眠
muffinsd sleep 23:00

# 立即关机
muffinsd now

# 查询当前关机任务
muffinsd status

# 取消已计划的关机任务
muffinsd cancel

# 清理已过期的历史计划
muffinsd clean

# 创建别名 sd
muffinsd alias sd

# 删除别名 sd
muffinsd unalias sd

# 查看帮助信息
muffinsd help

# 查看版本信息
muffinsd --version
```

#### 命令说明

| 命令 | 说明 |
|---|---|
| `muffinsd <time>` | 创建定时关机任务（默认 shutdown） |
| `muffinsd <action> <time>` | 指定动作：shutdown / restart / sleep |
| `muffinsd <time> --force` / `-f` | 创建强制关机任务 |
| `muffinsd status` / `--status` / `-s` | 查询当前关机任务 |
| `muffinsd cancel` / `--cancel` / `-c` | 取消关机任务 |
| `muffinsd clean` / `--clean` / `-cl` | 清理已过期的历史计划 |
| `muffinsd alias <name> [-f]` | 创建别名（`-f` 强制覆盖冲突） |
| `muffinsd unalias <name>` | 删除别名 |
| `muffinsd help` / `--help` / `-h` | 显示帮助信息 |
| `muffinsd --version` / `-v` | 显示版本信息 |
| `muffinsd` | 显示版本、当前状态与帮助提示 |

参数位置不限，`muffinsd 30 --force` 与 `muffinsd --force 30` 等价。

`status` 为只读操作；如果发现已过期的历史计划，会提示用 `muffinsd clean` 清理。

#### 别名

`alias` 会在 `muffinsd.exe` 所在目录生成 `<name>.bat`，不会复制可执行文件：

```powershell
muffinsd alias sd        # 创建 sd.bat
muffinsd unalias sd      # 删除 sd.bat
```

- 别名名只支持 ASCII 字母、数字和 `.` `_` `-`，最长 60 个字符；
- 不能使用 `muffinsd`、`shutdown` 或 Windows 保留名（如 `con`）；
- PATH 中已有同名命令时默认拒绝创建，需加 `-f` 强制覆盖；
- 创建后重新打开终端，即可直接运行 `sd`。

#### 状态输出示例

```text
[INFO] 计划关机时间：2026-12-05 23:00
[INFO] 剩余时间：2 小时 15 分钟
[INFO] 模式：普通
[INFO] 任务：muffinsd_shutdown
[INFO] 当前可用别名：sd
```

强制关机模式会额外显示两行警告：

```text
[WARN] 模式：强制（会关闭正在运行的程序）
[WARN] 未保存的数据可能丢失。
```

#### 关于强制关机

强制关机模式允许 Windows 在不等待应用程序正常退出的情况下关闭正在运行的程序。

**未保存的数据可能会丢失。**

请谨慎使用此功能。普通模式（默认）不会强制关闭程序。

### 工作原理

`muffinsd` 使用 Windows 任务计划程序管理定时关机操作。

基本工作流程如下：

1. 接收用户指定的关机时间。
2. 创建或更新对应的计划任务（任务名 `muffinsd_shutdown`）。
3. 由 Windows 任务计划程序负责后续执行。
4. 用户可以随时通过命令行查询或取消任务。

普通模式执行 `shutdown /s /t 0`，强制模式执行 `shutdown /s /f /t 0`。

这种方式不需要程序持续运行在后台，减少了不必要的资源占用。

### 已知限制

- 仅支持 Windows。
- 任务以当前用户身份创建，需要该用户保持登录状态；注销后任务不会执行。
- 计划时刻如果电脑处于关机或睡眠状态，Windows 不会补执行（避免开机后立刻关机）。
- 强制模式会跳过程序的正常退出流程，可能丢失未保存的数据。

### 项目版本

`muffinsd` 在不同开发阶段采用了两种实现方式，均保留在仓库中。

#### Python Edition

项目的早期实现版本，由个人与 AI 协助共同开发。

该版本承载了项目最初的功能设计与开发实践，也是整个项目的起点。

#### C Edition

后续基于原有需求，由 AI 编程代理协助重写的 C 语言实现版本。

该版本侧重于轻量化的原生实现，并作为项目的主要发布版本。

### 从源码构建

C Edition 支持通过源代码进行编译。

**环境要求**

- Windows 开发环境
- 兼容的 C 编译器（如 MinGW-w64 `gcc`）

编译命令（在仓库根目录执行）：

```powershell
gcc -std=c99 -Wall -Wextra -O2 -o muffinsd.exe c/muffinsd.c
```

测试用构建（任务动作替换为无害命令，不会真的关机）：

```powershell
gcc -std=c99 -Wall -Wextra -O2 -DSELFTEST -o muffinsd_test.exe c/muffinsd.c
```

Python Edition 可直接运行（需要 Python 3.8+）：

```powershell
python python/muffinsd.py --help
```

### 开发理念

`muffinsd` 同时也是一次关于 AI 辅助软件开发的实践。

项目采用以下开发思路：

- 明确问题与预期功能。
- 根据需求选择合适的技术方案。
- 利用 AI 辅助提高开发效率。
- 对生成的实现进行测试与审查。
- 尽可能保持项目的简洁性与可维护性。

项目并不以排斥 AI 为目标，而是将 AI 作为开发工具，同时由项目维护者负责整体方向、需求决策与最终质量。

### 未来计划

未来可能考虑的改进方向：

- [ ] 现代化图形用户界面（GUI）
- [ ] 完善安装与分发方式
- [ ] 增加自动化测试
- [ ] 持续改善使用体验

命令行接口仍将作为项目的基础。未来的图形界面可以在现有功能之上构建，而不是重复实现底层逻辑。

### 许可证

本项目遵循仓库中 [LICENSE](LICENSE) 文件所规定的许可证（MIT）。

---

**muffinsd**

*专注于一件事，并把它做好。*

[↑ 返回顶部](#muffinsd)

---

## English

`muffinsd` is a small utility designed to make system shutdown scheduling simple and straightforward.

It provides a command-line interface for scheduling, inspecting, and cancelling shutdown tasks, with support for normal and forced shutdown modes.

### Overview

Sometimes you just need your computer to shut down after a certain amount of time.

`muffinsd` aims to make that process simple, predictable, and easy to manage.

Rather than running as a background service, it uses the Windows Task Scheduler to manage scheduled shutdown tasks. The command-line program can exit after scheduling a task, leaving Windows to handle the execution.

### Features

- **Scheduled Shutdown** — Shutdown, restart, or hibernate (`shutdown` / `restart` / `sleep`).
- **Scheduled or Immediate** — Supports `30`, `30m`, `1h30m`, `23:00`, and `now` / `0` for immediate execution.
- **Task Inspection** — Shows the scheduled time, remaining time, and shutdown mode.
- **Task Cancellation** — Cancels shutdown tasks created by `muffinsd`.
- **Aliases** — Create short commands (e.g. `sd`) with `alias`; `status` lists them.
- **Force Mode** — Optionally force running applications to close.
- **Lightweight CLI** — A simple command-line interface; no background process required.
- **Bilingual** — Chinese or English, following the Windows UI language.

### Requirements

- Windows 10 / 11 (64-bit)
- No administrator privileges are needed for scheduled tasks (they run as the current user); creating aliases in the install directory needs write permission, usually administrator for the installed edition.
- A C compiler (e.g. MinGW-w64 `gcc`) to build from source

### Installation

#### Download

The latest release (`v1.3.0`) will be available on the [Releases](https://github.com/AlleinMuffin/muffinsd/releases) page; until it is published, build from source as described below.

1. Download the appropriate Windows executable.
2. Extract the downloaded archive, if applicable.
3. Place `muffinsd.exe` in a convenient directory.
4. Run it from Command Prompt or PowerShell.

#### Add to PATH (Optional)

Add the directory containing `muffinsd.exe` to your Windows `PATH` environment variable.

This allows you to run `muffinsd` from any terminal location.

### Usage

#### Actions

| Action | Meaning |
|---|---|
| `shutdown` | Shut down (default, may be omitted) |
| `restart` | Restart |
| `sleep` | Hibernate (alias: `hibernate`) |

The action goes before the time, e.g. `muffinsd restart 30` or `muffinsd sleep 23:00`.

#### Time Formats

| Input | Meaning |
|---|---|
| `30` | 30 minutes from now |
| `30m` | 30 minutes from now |
| `30s` | 30 seconds from now |
| `1h30m` | 1 hour 30 minutes from now |
| `23:00` | Today at 23:00 (tomorrow if already passed) |
| `now` / `0` / `0s` | Execute immediately (within 5 seconds) |

The maximum duration is 24 hours.

#### Basic Commands

```powershell
# Schedule a shutdown in 30 minutes
muffinsd 30

# Schedule a forced shutdown in 30 minutes
muffinsd 30 --force

# Restart in 30 minutes
muffinsd restart 30

# Hibernate at 23:00
muffinsd sleep 23:00

# Shut down immediately
muffinsd now

# Check the current shutdown task
muffinsd status

# Cancel the scheduled shutdown
muffinsd cancel

# Clean up an expired historical plan
muffinsd clean

# Create an alias named sd
muffinsd alias sd

# Delete the sd alias
muffinsd unalias sd

# Display help information
muffinsd help

# Display version information
muffinsd --version
```

#### Command Reference

| Command | Description |
|---|---|
| `muffinsd <time>` | Schedule a shutdown (default action) |
| `muffinsd <action> <time>` | Action: shutdown / restart / sleep |
| `muffinsd <time> --force` / `-f` | Schedule a forced shutdown |
| `muffinsd status` / `--status` / `-s` | Display the scheduled task |
| `muffinsd cancel` / `--cancel` / `-c` | Cancel the scheduled task |
| `muffinsd clean` / `--clean` / `-cl` | Clean up an expired historical plan |
| `muffinsd alias <name> [-f]` | Create an alias (`-f` overrides a conflict) |
| `muffinsd unalias <name>` | Delete an alias |
| `muffinsd help` / `--help` / `-h` | Display help |
| `muffinsd --version` / `-v` | Display version |
| `muffinsd` | Show version, current status, and a help hint |

Options may appear before or after the time: `muffinsd 30 --force` and `muffinsd --force 30` are equivalent.

`status` is read-only; when an expired historical plan is found, it suggests running `muffinsd clean`.

#### Aliases

`alias` writes `<name>.bat` next to `muffinsd.exe`; the executable is not copied:

```powershell
muffinsd alias sd        # creates sd.bat
muffinsd unalias sd      # deletes sd.bat
```

- Alias names may only contain ASCII letters, digits, `.`, `_`, and `-` (max 60 characters);
- `muffinsd`, `shutdown`, and Windows reserved names (such as `con`) are rejected;
- If PATH already contains a command with that name, creation is refused unless `-f` is given;
- Reopen the terminal after creating an alias, then run `sd` directly.

#### Example Status Output

```text
[INFO] Shutdown scheduled at 2026-12-05 23:00.
[INFO] Remaining time: 2h 15m
[INFO] Mode: Normal
[INFO] Task: muffinsd_shutdown
[INFO] Active aliases: sd
```

Force mode adds two warning lines:

```text
[WARN] Mode: Force
[WARN] Unsaved data may be lost.
```

#### Force Mode Warning

Force mode allows Windows to close running applications without waiting for them to exit normally.

**Unsaved work may be lost.**

Use this option carefully. The default (normal) mode does not force applications to close.

### How It Works

`muffinsd` uses the Windows Task Scheduler to manage scheduled shutdown operations.

Its general workflow is:

1. Receive the requested shutdown time.
2. Create or update a scheduled task (named `muffinsd_shutdown`).
3. Let Windows Task Scheduler handle the execution.
4. Allow users to inspect or cancel the task through the CLI.

Normal mode runs `shutdown /s /t 0`; force mode runs `shutdown /s /f /t 0`.

This approach avoids the need for a continuously running background process.

### Known Limitations

- Windows only.
- The task runs as the current user and requires that user to stay logged on; it will not run after signing out.
- If the machine is off or asleep at the scheduled time, Windows will not run the task later (this avoids shutting down right after boot).
- Force mode skips the normal application exit flow and may lose unsaved data.

### Project Editions

`muffinsd` has two implementations developed at different stages of the project, and both are kept in the repository.

#### Python Edition

The original implementation, developed through a combination of personal coding and AI assistance.

It represents the initial development stage and the foundation of the project's functionality.

#### C Edition

A subsequent implementation rewritten in C with the assistance of an AI coding agent.

It focuses on a more lightweight native implementation and serves as the primary release edition.

### Build from Source

The C Edition can be built from its source code.

**Requirements**

- Windows development environment
- A compatible C compiler (e.g. MinGW-w64 `gcc`)

Build command (run from the repository root):

```powershell
gcc -std=c99 -Wall -Wextra -O2 -o muffinsd.exe c/muffinsd.c
```

Test build (the task action is replaced with a harmless command; nothing will actually shut down):

```powershell
gcc -std=c99 -Wall -Wextra -O2 -DSELFTEST -o muffinsd_test.exe c/muffinsd.c
```

The Python Edition runs directly (Python 3.8+):

```powershell
python python/muffinsd.py --help
```

### Development Philosophy

`muffinsd` is also an exploration of AI-assisted software development.

The project follows a practical approach:

- Define the problem and expected behavior.
- Choose appropriate implementation technologies.
- Use AI assistance to accelerate development.
- Test and review the resulting software.
- Keep the project simple and maintainable.

The goal is not to avoid using AI, but to use it as a development tool while maintaining responsibility for the project's direction and quality.

### Roadmap

Potential future improvements:

- [ ] Modern graphical user interface (GUI)
- [ ] Improved installation and distribution
- [ ] Additional automated tests
- [ ] Further usability improvements

The CLI remains the foundation of the project. Future graphical interfaces may build upon its existing functionality rather than duplicating the underlying logic.

### License

This project is distributed under the license specified in [LICENSE](LICENSE) (MIT).

---

**muffinsd**

*A small tool, built to do one thing well.*

[↑ Back to top](#muffinsd)
