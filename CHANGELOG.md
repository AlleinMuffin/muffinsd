# 更新日志

`muffinsd` 的所有重要变更记录在这里。
格式参考 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)；正式版本号遵循语义化版本，之前的 `indev` / `alpha` 只是开发阶段标签。

C 版（`c/muffinsd.c`）与 Python 版（`python/muffinsd.py`）保持功能一致。

## [未发布]

- 暂无

## [1.3.0] - 2026-12-14

新增命令别名，状态可以盘点当前别名。

### 新增

- `alias <name> [-f]`：在 `muffinsd.exe` 同级目录生成 `<name>.bat` 指针，不复制 exe
- `unalias <name>`：删除由 `alias` 生成的 `.bat`
- `status` 末尾显示“当前可用别名”，扫描同级目录中内容含 `muffinsd.exe` 的 `.bat`
- 别名名称校验：仅 ASCII 字母、数字和 `.` `_` `-`，禁止 `muffinsd`、`shutdown` 与 Windows 保留名
- 别名冲突检测：`shutil.which` / `SearchPathW`（含 PATHEXT）；目标一致可覆盖，否则需 `-f`

### 变更

- 帮助文档新增“别名”段和 `alias` / `unalias` 示例
- 创建别名需要安装目录写权限，安装版通常需要管理员

## [1.2.0] - 2026-12-08

新增电源动作与立刻执行；任务和状态都带上动作信息。

### 新增

- 动作参数：`shutdown`（默认）、`restart`、`sleep`（`hibernate` 同义），写在时间之前，例如 `muffinsd restart 30`
- `now` / `0` / `0s` 立即执行；剩余时间在 5 秒以内都按立刻处理
- 立刻执行不再创建任务：先清理旧任务，再直接调用 `shutdown`（`/s`、`/r`、`/h`）
- `status` 与 `clean` 显示/播报对应动作（计划关机/重启/休眠时间）
- Python 增加 `MUFFINSD_DRY_RUN=1` 安全开关，测试时不会执行真实电源操作

### 变更

- 任务 XML 的 `<Arguments>` 按动作生成：`/s /t 0`、`/r /t 0`、`/h`；强制模式加 `/f`
- 休眠参数永远不带 `/t`
- 时间解析允许 `0`，不再要求必须大于 0
- 帮助文本新增“动作”段和 `restart` / `sleep` / `now` 示例

### 修复

- 休眠执行失败时给出明确提示：请确认系统已开启休眠功能

## [1.1.0] - 2026-12-08

计划清理与帮助入口调整；`status` 为纯只读。

### 新增

- `clean` / `--clean` / `-cl`：清理已过期的历史计划，按 `LastTaskResult` 播报“成功执行”或“已错过”
- `muffinsd help` 作为查看完整帮助的第三种方式（与 `-h` / `--help` 等价）
- 无参数运行时显示版本、当前状态和 `muffinsd help` 提示，不再打印完整帮助
- 过期计划的状态查询会读取任务上次执行结果（`LastTaskResult`）

### 变更

- `status` 恢复为纯只读：发现过期计划只提示用 `clean` 清理，不再自动删除
- `clean` 遇到未过期的计划会拒绝执行，提示改用 `cancel`
- 禁止 `-C`：取消用 `-c`，清理用 `-cl`；`cancel` 与 `clean` 不能同时使用
- 帮助文本更新：新增 `clean`、`help` 的用法与示例

## [1.0.0] - 2026-12-05

首个正式版本（`APP_VERSION = "1.0.0"`）：Windows 定时关机 CLI，支持正常/强制关机、状态查询、取消与中英双语。

### 新增

- 命令行参数：`-h/--help`、`-v/--version`、`-s/--status`、`-c/--cancel`、`-f/--force`
- 参数顺序不限：`muffinsd 30 --force` 与 `muffinsd --force 30` 等价
- 参数校验：未知参数、重复时间、`cancel`/`status` 与时间或 `--force` 混用时给出错误提示和帮助入口
- `status` 详情：计划时间、剩余时间、模式（Normal / Force）、任务名；强制模式额外输出两行 `[WARN]` 警告
- 设置成功的提示附带剩余时长，例如“（30 分钟后）”
- 版本号常量 `APP_VERSION`，`-v/--version` 可查看

### 变更

- 默认正常关机（`/s /t 0`），只有显式 `--force` / `-f` 时才使用 `/s /f /t 0`
- 查询任务时同时读取任务 XML 的 `<Arguments>`，按参数 token 判断是否包含 `/f`，不再只读 `<StartBoundary>`
- `status` 输出由单行改为多行
- 帮助文本重写：完整命令、时间格式、选项、示例，以及 `--force` 可能导致数据丢失的警告
- 剩余时间统一四舍五入，30 分钟的任务显示“30 分钟”，不会因为几毫秒误差显示成“29 分钟”

### 修复

- 查询被拒绝（access denied）时不再误报为“没有计划关机”
- 设置提示与 `status` 的剩余时间显示不一致

## [alpha] 版本 - 2026-12-04（未发布）

第一个使用 `schtasks` + 任务 XML 的原型：Windows 定时关机、查询与取消。

### 新增

- 通过 `schtasks.exe` + 任务 XML 创建一次性关机任务（固定任务名 `muffinsd_shutdown`）
- 时间格式：`30`（分钟）、`30m`、`30s`、`1h30m`、`23:00`（当天已过则顺延到明天）
- 时长上限 24 小时
- 查询与取消计划关机；删除失败后会重新查询，避免“任务已被手动删除”被误报为失败
- 中英文界面，按 Windows 系统 UI 语言自动切换
- 任务 XML 以 UTF-16LE 写入，`StartBoundary` 使用 ISO 格式，避免 `schtasks /sc once /sd` 的本地化日期格式问题
- 无参数运行时显示当前状态与帮助

### 说明

- 早期原型曾尝试用 WMI `Win32_OperatingSystem.ShutDownTime` 查询计划任务，实测在 `shutdown /t` 之后该属性仍为空，方案作废，改为读取任务计划 XML。
- 本版本默认强制关机（`/s /f /t 0`）；1.0.0 起改为需要显式 `--force`。

## [indev] 阶段（2026-11-26 ~ 2026-12-02，未发布）

`indev`（in development）指正式版本之前的实验性尝试，不参与语义化版本。这些文件都留在团队仓库 `MuffinLab-Org/dev-lab`，不属于 1.0.0 的命令行接口，仅作为演进记录。

| 编号 | 日期 | 位置 | 内容 | 结果 |
| :-- | :-- | :-- | :-- | :-- |
| indev-1 | 2026-11-26 | `playground/alleinmuffin/py_code/shutdown-tool/shutdown-tool_v1.py` | 菜单式定时关机，仅 Windows，按分钟设置（对应提交 `7dea960`） | 可用原型 |
| indev-2 | 2026-11-30 | 同目录 `shutdown-tool_v2.py` | 增加 `platform` 判断，支持 Linux / macOS（`sudo shutdown -h`）（对应提交 `a925d4a`） | 无环境测试，维护成本上升 |
| indev-3 | 2026-12-01 | 同目录 `shutdown-tool_v3.py` | 跨平台重构：systemd-run、sudo 探测、返回码处理（对应提交 `d0db2a5`，快照与提交内容一致） | 超出维护能力，决定放弃跨平台 |
| indev-4 | 2026-12-02 | `projects/shutdown-tool/` | 纯 Windows 菜单版：1190 / 1116 处理、`/c` 提示、显示具体关机时间（提交 `f75e5d5`） | 可用，后被 CLI 版取代 |

> v1 / v2 的快照是 2026-12-01 归档进仓库的（提交 `930a589`），与对应提交的原始内容有少量差异；上表日期以实际开发提交为准。

## 版本说明

- 版本命名：`indev`（实验）→ `alpha`（可用原型）→ `1.0.0`（首个正式版本）→ `1.3.0`。
- 当前正式版本为 **1.3.0**。
- 版本号以 `c/muffinsd.c` 和 `python/muffinsd.py` 中的 `APP_VERSION` 为准，发布时需同步更新本文件。
