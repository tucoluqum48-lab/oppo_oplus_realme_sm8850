# FinaSU 跟版流程与踩坑记录

记录日期：2026-12-13
适用仓库：`tucoluqum48-lab/FinaSU`（品牌分叉）、`tucoluqum48-lab/BakaSU`（管理器构建）、
`tucoluqum48-lab/oppo_oplus_realme_sm8850`（内核构建 + 脚本留档）

---

## 一、版本号怎么来的

```
内核与管理器都用：KSU_VERSION = 30000 + git rev-list --count HEAD
（内核在 kernel/Kbuild 里算，管理器在 manager/build.gradle.kts 里算，
  我们的分叉改成写死 FIXED_MANAGER_VERSION）
```

已核对过的映射：

| 提交 | 提交数 | 版本 | 说明 |
|---|---|---|---|
| e2be5f05 | 3394 | 33394 | v2.0.2 |
| 8633a6dc | 3418 | 33418 | 曾经的 v2.0.3（tag 已被上游删除） |
| caf6a41b | 3419 | 33419 | master |
| f410f6cb | 3426 | 33426 | v2.0.4 首次发布 |
| b6e1ce74 | 3428 | 33428 | v2.0.4 重新发布（tag 被移到这个提交） |

**关键教训**：上游会"覆盖同名 tag"（v2.0.4 从 f410f6cb 移到 b6e1ce74），
每次跟版前必须用 API 核对 `git/ref/tags/<tag>` 指向的提交，不能凭 tag 名判断。

---

## 二、内核构建（fastbuild_finasu.yml）

### 输入

```
finasu_ref :
  - 分支：dev / master / main
  - 标签：v2.0.2 / v2.0.4
  - 提交 SHA：8633a6dc …（用于 tag 被删但想在历史上取某点）
其余开关：ksu_type=deepseeksu / hook_backend=inline / susfs_enable=true /
          susfs_patch_mode=full / baseband_guard=false（绝对不能开）/ kpm_enable=false
```

### 三处已修的坑

1. **setup.sh 拉取只试 refs/heads**
   - 现象：填标签或 SHA 时 `curl 404` → 把 404 页面当脚本执行
   - 修法：三段回退 `refs/heads → refs/tags → 裸 ref/SHA`

2. **注入步骤必须放在补丁应用之后**
   - PRIO_USER 注释、uid 覆盖扩展、dentry 失效包装，都是对已打补丁源码做文本注入
   - 顺序错会 "锚点未找到"

3. **KSU 会执行 `boot-completed.d` / `service.d` 下所有文件（不看扩展名）**
   - 想临时禁用脚本：清空内容（`exit 0`）或移出目录
   - 改名 `.off` 无效
   - 备份文件也不能留在这些目录里，否则开机会被一起执行

### 当前内核侧能力（33426/33428）

```
· SUSFS 2.4.0 全量补丁（27 块）+ PRIORITY_UID_FILTER
· uid 过滤扩展（构建时注入到 fs/oplus_mem_zone.c）：
    susfs_hide_uid_filtered_ext(uid)
      1) uid % 100000 归一（覆盖工作资料/分身）
      2) 90000-99999 一律隐藏（隔离进程）
      3) 其余查 HMA 名单位图
· hide_modules：/proc/modules、/proc/kallsyms、/sys/module 三处一致
· 挂载前缀隐藏（6 点）+ dex2oat 挂载过滤（2 点）
· 三个控制节点对非 root 不可见（lookup+readdir），写后失效 dentry
· SELinux attr 时序均衡 + 路径 unify
```

---

## 三、管理器跟版（build-fina-manager.yml + replay-finasure.yml）

### 服务器端重放（推荐）

```
replay-finasure.yml：
  1. checkout 我们 fork 的 v203-brand（完整历史）
  2. fetch 上游 tag（v2.0.4）
  3. git diff --binary <base> v203-brand > ours.patch      ← 必须 --binary
  4. git checkout -B v204-brand <上游提交>
  5. git apply --3way ours.patch
  6. sed 版本号 33418 → 目标版本、v2.0.3 → 目标版本名
  7. commit + push
```

### 三处已修的坑

1. **不能 `git fetch` 裸 SHA**（GitHub 服务端拒绝）
   - 修法：从 tag 取目标提交；基线用本地已有历史（v203-brand 的祖先）

2. **补丁必须 `git diff --binary`**
   - 否则 `kpimg` / `kptools` / `magiskboot` / 图标 png 等二进制报
     "cannot apply binary patch ... without full index line"

3. **ksud 源要能容错**
   - 上游删过 release（v2.0.3），导致下载到 9 字节错误页 → unzip 失败
   - 修法：固定版本失败时回退到 `releases/latest` 里的 APK

### 品牌与自有改动清单（111 个文件）

```
· manager/build.gradle.kts          版本号写死 334xx / v2.0.x
· manager/app/build.gradle.kts      defaultManagerName = DeepseekSU
· SettingsCategoryContent.kt        插入 41 行「KPM 模块管理」入口（COUI 用 SettingsItem）
· WebViewHelper.kt                  内置 KPM WebUI 支持（BuiltinWebUI/builtinRoot）
· res/values*/strings.xml, susfs.xml  品牌替换 FinaSU → DeepseekSU（38 个）
· assets/kpmscripts/*               自愈脚本（含 99/95 的 UIDNORM 改动）
· assets/kmppatch/* 等              自有打包脚本
```

---

## 四、uid 隐藏的上下游配合（重要）

```
内核侧：只提供位图与判断；名单由用户态下发
用户态：99-uidhide.sh（开机）+ 95-uid-refresh.sh（轮询）读 HMA 配置 → 写 /proc 节点
自愈：管理器 APK 的 assets/kpmscripts/ 里存同一份脚本，
      被误删/重装时从 APK 复原 → 所以改脚本必须同步改 APK 内置副本
```

### UIDNORM（工作资料/分身）

```
问题：工作资料的 uid 形如 1010101，直接下发会被上游范围检查（≤19999）丢弃
修法：脚本侧 `[ "$u" -ge 100000 ] && u=$((u % 100000))`
      内核侧 `uid % 100000` 归一后再查位图
      两边必须同时改，否则归一对不上
```

### 验证工具（放在 /data/local/tmp）

```
gp_uid <uid>   getpriority(PRIO_USER, uid)：退出码 3=ESRCH(被过滤) / 140=正常(nice)
gp2 <pid>      getpriority(PRIO_PROCESS, pid)
被测 uid 必须有进程在跑，否则 ESRCH 是正常语义（容易误判）
```

---

## 五、检测相关结论（春秋 Native check-Eros 4.6.6 / Maple）

```
· 春秋的探测线程叫 probe-leaf-1/2/3，扫 uid 10000-19999（21,662 次 PRIO_USER）
· 它只用自己的 pid、INT_MAX、非法 which 做自洽测试，不扫别人的 pid
· 我们的过滤让它看到"uid 不存在"，与真的不存在无法区分
· 残余异常「Fgetpriority」属"隐身痕迹"的组合判定：
    过滤开 → 报 Fgetpriority
    过滤关 → 报「隐藏应用列表生效」
  两者互斥，只能靠 /proc 层全隐藏或不做隐藏来消除
· Maple 靠 task_range 10000-19999 枚举，被 uid 过滤压制后不再报 HMA
```

---

## 六、常用核对命令

```sh
# 内核版本
su -c "dmesg | grep -m1 'KernelSU version'"

# 管理器版本
su -c "dumpsys package ly.deepseek.dsh | grep -E 'versionName|versionCode'"

# uid 过滤状态（用正在跑的隐藏 uid / 隔离 uid）
su -c "/data/local/tmp/gp_uid <uid>; echo \$?"

# 控制节点可见性（非 root 应 ENOENT）
su 2000 -c "ls -l /proc/susfs_hide_modules /proc/susfs_hide_mounts /proc/oplus_mem_zone"

# 自愈脚本一致性
A=$(su -c "pm path ly.deepseek.dsh" | sed 's/package://')
su -c "unzip -p $A assets/kpmscripts/99-uidhide.sh | grep -c UIDNORM"
su -c "grep -c UIDNORM /data/adb/boot-completed.d/99-uidhide.sh"
```

---

## 七、待办 / 未做

```
· LSM cap_task_fix_setuid 层（防 setuid/root 助手换身份绕过）：未做，成本高
· /proc/<pid> 全隐藏（消掉 Fgetpriority 的唯一途径）：未做，2~3 周
· 隔离进程精细化（只隐藏隐藏应用的隔离子进程）：未做，
  现为"90000-99999 一律隐藏"；若将来检测器开始扫该段再改
· 实时规则同步（netlink）：现靠 95 轮询，延迟分钟级，影响很小
```

---

## 八、SUSFS 主体的核对（构建日志判据）

SUSFS 内核补丁不是我们维护的，构建时每次现拉上游，所以"是否完整落地"必须从日志判断。

### 来源与版本

```
git clone --depth=1 https://github.com/cctv18/susfs4oki.git susfs4ksu -b oki-android16-6.12
→ 每次构建都取该分支最新（截至 2026-12-13，分支头 2ea91d1c，2026-11-17）
```

```
日志里应出现：
  SUSFS 版本: #define SUSFS_VERSION "v2.4.0"
```

### 判据（按重要性排序）

| 日志特征 | 含义 | 期望 |
|---|---|---|
| `使用: 50_add_susfs_in_gki-android16-6.12.patch (27 块)` | 选中的是 full 模式主补丁 | 27 块 |
| **`无 .rej`** | 补丁没有产生拒绝块 | **必须出现** |
| `Hunk #N succeeded at … (offset -22 lines)` | 上下文有漂移但已按 offset 应用 | 正常，可接受 |
| `有 .rej：补丁未完全应用` | 有块打不上 | **出现即失败，需重新适配** |
| `缺失项: 0` | 关键符号/函数齐全 | 0 |

### 常见误读

```
日志里这些不是错误：
  · "Compilation failed: 189 / 1165 (16.22%)"   —— 构建前的 clang 自检探测统计
  · "Preprocessing failed: 315 / 1165 (27.04%)" —— 同上
  · Hunk succeeded at … (offset …)              —— 上下文偏移，patch -F3 正常对齐
```

### 自研补丁的核对（和 SUSFS 分开看）

```
hide_modules（我们自己的，仓库 susfs_hide_modules/0001-…patch）：
  · 补丁大小: 41,511 字节
  · 补丁应用：git apply（失败才回退 patch -F 3）
  · hide_modules 应用完成

配套注入（构建时对源码做文本注入，日志里各有标记）：
  · 前缀过滤点数量: 6
  · 过滤点数量: 2（dex2oat）
  · APPEND ext function / patched calls: sys.c=2 ioprio.c=2（uid 覆盖扩展）
  · injected: dentry-invalidate wrapper（控制节点写后失效 dentry）
  · 时序均衡 / unify 标记各 1
```

### 上游更新节奏（截至 2026-12-13）

```
cctv18/susfs4oki : oki-android16-6.12 分支最后提交 2026-11-17
                   最近几次：Fix patch for 6.12 multi-baselines /
                   Sync with upstream / Add sus_path_uid_filter / Bump 2.4.0
→ 我们已经吃到 2.4.0 + sus_path_uid_filter；
  上游一有更新，下次构建自动带上，不需要改我们的任何配置
```

---

## 九、hid 过滤开关与 KPM 对照（2026-12-14 定稿）

### 工作流当前开关（fastbuild_finasu.yml）

| 输入 | 取值 | 作用 |
|---|---|---|
| `prio_sites` | `all` / `getpriority` / `getpriority,setpriority` / `ioprio_get` / `ioprio_set` / `none` | 保留哪些 PRIO_USER 插桩（none = 全部注释，优先级过滤完全交给外部 KPM） |
| `hide_mode` | `esrch`（默认）/ `spoof` | 命中过滤时：返回 -ESRCH / 伪造正常值（getpriority→20、setpriority→0、ioprio→0） |
| `isolated_hide` | `true`（默认）/ `false` | 隔离进程段 90000-99999 是否一律隐藏（ISOLATED_HIDE_ON 宏） |
| `ksym_filter` | `on`（默认）/ `off` | /proc/kallsyms 里 ksu/kernelsu/susfs 符号名过滤（仅 app 域） |

已撤掉的实验开关：`entry_hook`（入口级过滤）、`isolated_spoof`（隔离段返回 20）、`prio_hooks`（旧的全开/全关）。

### 两套可用配置

```
A. 内核自己过滤（之前稳定）：
     prio_sites = getpriority
     hide_mode  = spoof
     isolated_hide = true
     ksym_filter = on
   → 春秋：Fgetpriority 不出现、root 不出现；仅剩「隐藏应用列表生效」（HMA 包隐藏的固有代价）

B. 交给 UidHide.kpm 过滤：
     prio_sites = none          （四处插桩全注释，内核不参与优先级过滤）
     ksym_filter = on           （与 getpriority 无关，可留）
     hide_mode / isolated_hide 随意（没有钩子时无意义）
   → KPM 挂上后由它返回 -ESRCH；实测这样"全绿"
```

### KPM（UidHide.kpm v0.17.0）技术要点

```
· ELF REL 的 KPM 模块（author AiLi，源文件 uidfilter.c），由 ksud/KernelPatch 加载
· 候选符号（按顺序 kallsyms_lookup_name 取第一个存在的）：
    __do_sys_getpriority / __arm64_sys_getpriority / __se_sys_getpriority / sys_getpriority
  本内核上只有 __arm64_sys_getpriority 存在 → 钩的就是 syscall 包装入口
· 行为：which == PRIO_USER(2) && who >= 10000 && current_uid != who && who 在 hide-list
        → 返回 -3（ESRCH）并跳过原函数
· 没有 spoof 模式（"spoofed=" 只是状态计数输出）
· 不碰 setpriority / ioprio_get / ioprio_set / 隔离段
· 控制接口：kpatch kpm ctl0 UidHide "clear" / "add <uid>" / list
```

### 脚本对 KPM 的下发（v12 + 95 补丁）

```
99-uidhide.sh（开机一次）：
  · 读 HMA config.json → 包名 → uid（UIDNORM：uid>=100000 取 %100000）
  · 写内核节点：puid <uid...>（只写 puid，不写 papp）
  · 若 kpatch kpm list 有 UidHide：clear + 逐个 add
95-uid-refresh.sh（常驻，每 60 秒）：
  · stat packages.list / HMA config.json 的 mtime，变化 → 重算 md5 → 重推
  · 重推时同样同时下发内核节点与 UidHide.kpm（v12 后补）
  · HMA 名单为空 → 内核 puid clear + KPM clear
```

### 为什么曾经"清空脚本仍报 Fgetpriority"

```
· papp（包名列表）被内核 susfs_spuid_appstr 线程周期解析回填位图 →
  只清 puid 不够，必须不下发 papp（v12 已移除）
· 后来确认：让名单 uid 返回 ESRCH 会让春秋报 Fgetpriority（与 KPM 的差异未解）
  → 我们改用 spoof（返回 20）绕过该检测
```

### 已知未解之谜

```
· 同样返回 -ESRCH 的 UidHide.kpm 能让春秋全绿，我们内核的（体内/入口级）插桩却报 Fgetpriority
  · 已排除：名单内容（两边 25 个 uid 完全一致）、返回值、隔离段、kallsyms 过滤、调用者条件
  · 试过入口级（entry_hook）、隔离段 spoof（isolated_spoof）均未解决
  → 暂时搁置：改用 spoof 方案（A 配置）或直接交给 KPM（B 配置）
```

---

## 十、Fgetpriority 排查实验记录（2026-12-15，定稿）

### 工具

```
· gpstats 调试计数器（debug_stats 开关，已从工作流移除）
  /proc/oplus_mem_zone 读输出多一行：
  gpstats: total=… user=… who0=… eval=… nonapp=… hit=…
· /data/local/tmp/gptime：无 libc 静态 aarch64 微基准
  （nostdlib + 裸 syscall clock_gettime(113)/getpriority(141)）
```

### 观测数据（#105 内核，prio_sites=getpriority + hide_mode=esrch + isolated_hide=false）

```
两次春秋 + 一次鸭子（共约 3 遍扫描）：
  total=196060 user=171949 who0=4 eval=171899 nonapp=0 hit=437

解释：
  · 春秋单遍 ≈ 81,000 次 PRIO_USER 查询 ≈ 10000 uid × 8 遍（比早期 FPROBE 的 2 遍/次 高 4 倍）
  · 鸭子一遍 ≈ 10,000 次（它自述 10000/10000）
  · hit=437 ≈ 25 个名单 uid × 8 遍 × 2 + 鸭子的 25 → 吻合
  · nonapp=0 → 全部来自 app 域（≥10000）
  · user-eval=50 → 自身 uid 的查询（绕过钩子）
```

### 关键实验：名单只放"无进程"的 uid

```
做法：把 25 个名单 uid 里"当前有进程在跑"的（10433/10387）剔除 → 只下发 23 个无进程 uid
结果：返回值与原生完全一致（无进程 uid 原生也返回 ESRCH）→ 春秋 仍然报 Fgetpriority
      gpstats 增量 hit 437→631（+190 ≈ 23×8）
→ 结论：触发点不是"返回值被改得不一样"
```

### 时序测量（自写微基准，su 10153）

```
有进程 uid（完整遍历）        : 267~291 微秒
无进程 uid 命中过滤（ESRCH）  : 239~400 ns
无进程 uid 原生 ESRCH         : 276~422 ns
→ 差距在噪声内，测不出
```

### 其它表面检查（app 视角 uid 10432）

```
/proc/kallsyms   : 0 条 susfs/ksu（被 ksym 过滤挡掉）；root 侧 119 条 ksu + 1 条 susfs
/proc 顶层        : 无 susfs/ksu/fget/oplus_mem_zone 条目
/proc/modules    : 无 susfs/ksu/qpace 相关
/sys/module      : 无 fget
搜 kallsyms "fget" → 无任何符号
→ 没有"别处存在的 Fgetpriority"被扫到
```

### 结论（定稿）

```
· 插桩存在（哪怕返回值与原生相同）→ 春秋 报 Fgetpriority
· 四处插桩全注释（prio_sites=none）→ 不报；此时 KPM（UidHide.kpm）过滤 → 春秋 + Duck 全绿
· 四处插桩 + spoof（返回 20）→ Fgetpriority 不报，但「隐藏应用列表生效」仍在
→ 机制未定位（返回值/耗时/符号/节点都排除），实测定稿方案：
      B：prio_sites=none + ksym_filter=on + UidHide.kpm（全绿，推荐）
      A：prio_sites=getpriority + hide_mode=spoof + isolated_hide=true + ksym_filter=on（仅剩 隐藏应用列表）
```

### 已移除的实验开关

```
entry_hook（入口级过滤） / isolated_spoof（隔离段返回 20） / debug_stats（gpstats 计数）
工作流当前只保留：prio_sites / hide_mode / isolated_hide / ksym_filter（+ 原有输入）
```

### 追加实验：运行时 kretprobe（#107）

```
做法：prio_sites=none（源码插桩全注释）+ kprobe_filter=on
      → fs/oplus_mem_zone.c 里 register_kretprobe(&sf_gp_krp) 钩 __arm64_sys_getpriority
         entry_handler 读入参（regs->regs[0] 指向用户 pt_regs，取 which/who），
         命中则 handler 里 regs->regs[0] = -ESRCH
      isolated_hide=false / ksym_filter=on / KPM 未加载

验证：dmesg "susfs: kretprobe getpriority installed"；探针 10433/10387 → 3（过滤生效）

结果：春秋 仍然报 Fgetpriority
→ 运行时钩子方式也没过（不是"源码 vs 运行时"的形式差别）
→ 推测与开销有关：kretprobe 每次调用两次陷阱（进入+返回），
   春秋 单次扫描 17 万次 getpriority → 可统计出明显变慢；
   KPM 的 hook_wrap 是 inline patch（跳转），开销最小 → 不报
→ ftrace 方案不可用：CONFIG_FUNCTION_TRACER 未开；FinaSU 的 syscall 表钩子
  在 hook_backend=inline 构建里也没编入

已回退：kprobe_filter 开关与 kretprobe 步骤已从工作流删除（提交 f0f1248a）
```

### 检测原理（来自春秋 4.6.6 的详情页）

```
两个隔离服务进程：
  :fgp_probe         FgpPriorityProbeService（Messenger，回传 5 个状态码 + 3 个字符串）
  :fgetpriority_probe FgetpriorityProbeService（裸 Binder onTransact，传 Parcel）
跨进程调用 fgetpriority 获取调度优先级（nice 值）与进程组状态，
识别异常进程调度或调试器/注入器导致的优先级偏移。
春秋 自己给的解决办法：更换为 HMA UID Fake
→ isolated_hide=true 会打断这两个隔离探针（它们跑在 90000-99999 的隔离 uid 上）
```

### 更正：四处全 ESRCH 早已试过（原始状态就是）

```
最初（v2.0.2 33418，SUSFS 原样）就是 prio_sites=all + 命中返回 -ESRCH：
  · 四处插桩全在
  · 上游脚本下发 puid+papp
  · 隔离段当时也参与（尚未有 isolated_hide 开关）
→ 从这个原始状态开始就一直在报 Fgetpriority
所以"四处口径一致 = 能过"不成立（那正是我们最初的配置）
```

### 现在剩下的唯一线索：拦截点选在哪

```
· hma-uidfake：inline hook find_user() → 返回 NULL（四个接口都经 find_user → ESRCH）
· KPM（UidHide.kpm）：hook __arm64_sys_getpriority 入口（只做 getpriority）
· 我们试过的：getpriority 函数体内 if / 入口级 / kretprobe —— 都报

→ 可能不是"返回值/接口数/开销"，而是"拦截点不同"
  （hook find_user 这种底层做法，正好也是 春秋 自己推荐的"解决办法：更换为 HMA UID Fake"）
→ 未验证的方向：在 find_user（kernel/user.c）处做名单过滤，模拟 hma-uidfake
→ 用户选择不再继续
```

---

## 十一、FinaSU v2.0.5 跟版记录（2026-12-15）

### 上游 v2.0.5

```
tag v2.0.5 → e8e7fd49（= dev 头），发布 2026-12-15 13:40，版本号 33430
变动：
  Manager：默认皮肤改为 Material（COUI 仍可在 设置→外观 选用）
  ksud：软重启时把 crashrecovery.rescue_boot_count 清零
  Driver：无内核改动，uapi 仍 7
APK：FinaSU_v2.0.5_33430-release.apk（30,907,505 B）
```

### 跟版步骤（与 v2.0.4 相同，但基线不同）

```
1. 重放：服务器端 workflow（BakaSU/replay-finasure.yml）
   —— 基线要用 v204-brand（包含 99 v12 / 95 KPM 下发等最新改动），
      不要用旧的 v203-brand（否则 95 补的 KPM 下发段会丢）
   git diff --binary b6e1ce74 v204-brand > ours.patch
   应用到 v2.0.5 tag → v205-brand
   版本 sed：33428→33430、v2.0.4→v2.0.5
2. 顺带修：v204-brand 里 99 还带"无效的 papp clear" → 换成最终版（4,832 B）
3. manager 工作流 ksud 源：FinaSU_v2.0.5_33430-release.apk
   （注意 URL 的 tag 也要改；本次只换了文件名，靠 latest 回退才拿到对的包，
    事后已修正为 .../download/v2.0.5/... 并同步步骤名）
4. 构建管理器（BakaSU #57）→ 产物 DeepseekSU_v2.0.5_33430-release.apk
5. 校验：
   libksud.so 8,098,992 B（v2.0.4 是 8,098,768）
   KPM 资产 30 / 品牌 DeepseekSU 439 / FinaSU 0 / dex 含「KPM 模块管理」
   kpmscripts 99（4,832 B）+ 95（5,314 B）均带 UIDNORM、kpm ctl0、无 papp clear
6. 推送到 /sdcard/Download/DSHA/，覆盖安装
```

### 设备终态（核对）

```
管理器  v2.0.5 (33430)           ksud 2.0.5 (uapi: 7)
内核    v2.0.5-e8e7fd49 (33430)  ← 已对齐
KPM     UidHide 已加载（25 个 uid）
脚本    设备 99=4,832 / 95=5,314，与 APK 内置一致
```

---

## 十二、收敛结论：节点自加入口全删 + 只走上游 supercall，仍报 Fgetpriority

### 做了什么（2026-12-16）

```
· 脚本 v13/v14/v15：
  · 内核下发改走 supercall CMD_SUSFS_SET_PRIORITY_UID_FILTER(0x60030)，
    按包名（与 管理器 SUSFS 页 / ksud susfs apply 完全同一条路）
  · 自写 /data/adb/kpm-tool/susfs_prio（无 libc，裸 reboot syscall：
    magic1=0xdeadbeef magic2=0xfafafafa cmd=0x60030 ∈ Text<65535>+err）
  · v14：去掉节点 puid 回退；v15：去掉 sallow 段
· 内核 hide_modules 补丁（37,575 B）：删掉我们加的节点命令与包装
  · puid + susfs_kernel_set_priority_uids
  · papp + susfs_kernel_set_priority_apps
  · sallow + susfs_kernel_set_sus_path_apps
  · /proc/oplus_mem_zone 只剩 add/del/clear（模块名隐藏用）
  · filter 文案改为 supercall 按包名下发
  · 工作流校验行改为 grep susfs_hide_show
· 构建 #111：prio_sites=all / hide_mode=esrch / isolated_hide=false /
  ksym_filter=on / finasu_ref=v2.0.5
  日志：补丁 37575 B、PRIO_SITES=all（注释 0 处）、生效调用总数 4、ISOLATED_HIDE_ON=0
```

### 结果

```
设备：#111 内核 + v15 脚本（supercall 下发，日志 “supercall(按包名) 已下发: 25 包 [ret=0 err=0]”）
     无 KPM
扫春秋：⚠ 仍然报 Fgetpriority
```

### 因此可以排除的变量

| 变量 | 试过 | 结论 |
|---|---|---|
| 位图写入路径 | 节点 puid / papp / sallow / supercall 按包名 | 都报 |
| 隔离段 90000-99999 | isolated_hide=true/false | 都报（与隔离段无关）|
| 返回值 | esrch / spoof（返回 20）| esrch 报；spoof 不报 Fgetpriority 但剩「隐藏应用列表」|
| 钩子形态 | 函数体内 if / 入口级 / kretprobe | 都报 |
| 名单 | 25 个 / 23 个无进程 / 空 | 都报 |
| kallsyms 过滤、节点、隐藏模块等 | 有/无 | 无影响（#103/#106 全注释也不报）|

### 最终结论（定稿）

```
只要内核里**存在**那四处 SUSFS 优先级插桩（哪怕是 upstream 原样的调用），
春秋 4.6.6 就报 Fgetpriority；
prio_sites=none（四处注释掉）→ 不报 → 用 UidHide.kpm 过滤 → 春秋 + Duck 全绿。
→ 日常用 B 配置（prio_sites=none + ksym_filter=on + UidHide.kpm）
```

```
未解：为何 KPM 的钩子（__arm64_sys_getpriority 入口）能过而我们的各种插桩都不过。
春秋 详情页的检测方式是两个隔离探针进程（:fgp_probe / :fgetpriority_probe）
跨进程调 fgetpriority 看 nice 值与进程组状态；它自己给的办法是换 HMA UID Fake
（inline hook find_user 返回 NULL）—— 这条未测，是唯一剩下的方向。
```

### 补充（同日）：恢复上游原样 —— 去掉 ext 包装与 isolated_hide

```
确认 LingLuo 的 FinaSU-33426 android14-6.1-157 包（小米14 Pro 全绿）：
  解包 Image → IKCONFIG 可解 → CONFIG_KSU_SUSFS_PRIORITY_UID_FILTER=y
  → 四处插桩同样编在核心里，但 春秋 Normal
→ 推翻"插桩存在就必然报"的普适性结论（我们这台能翻结果，仅限本机环境）

同时确认我们自己的 ext 包装（susfs_hide_uid_filtered_ext）是冗余：
  · 上游 susfs_is_priority_uid_filtered() 本来就做 app_id = uid % 100000
  · isolated_hide 关掉后 ext 只剩转发 + 重复取模
  · susfs.c 里优先级过滤两个函数与上游逐字节相同

改动（工作流 ec2767b1）：
  · 删除步骤「扩大 uid 过滤范围（多用户归一 + 隔离进程隐藏开关）」
  · 删除输入 isolated_hide、删除 ext 函数相关代码
  · 四处调用恢复上游原样：susfs_is_priority_uid_filtered(uid.val)
  · 计数行/selector/spoof 正则去掉 ext 名字（只匹配上游函数名）
  · 输入项：ksym_filter / hide_mode / prio_sites / finasu_ref / …
```

---

## 十三、FinaSU v2.0.6 跟版记录（2026-12-16）

### 上游 v2.0.6

```
tag v2.0.6 → commit 2021267c6a，版本 33434，发布 2026-12-16 16:23
  Kernel : Per-app 动态管理器版本覆盖（新 supercall KSU_IOCTL_DYNAMIC_MANAGER_COMPAT，
           对应 ksud dynamic compat <uid> 与 App Profile 的「版本兼容」）；
           ksu 系统调用标记与 tracepoint 标志分开
  Manager: COUI 搜索栏滚动优化 (#119)
  Driver : 有内核源码改动；uapi 仍 7；内嵌 ksud 2.0.6
  APK    : FinaSU_v2.0.6_33434-release.apk (31,034,481 B)
```

### 跟版步骤

```
1. replay-finasure.yml 改为 v2.0.6：
     基线 v205-brand，diff e8e7fd49(v2.0.5)..v205-brand → 应用到 v2.0.6 commit → v206-brand
     sed: 33430→33434, v2.0.5→v2.0.6
2. 校验 v206-brand：build.gradle 33434/v2.0.6；susfs_prio 资产 2,512 B；
   KpmRepository 含 susfs_prio（自愈）；99 v15 / 95 v14
3. build-fina-manager.yml 的 ksud 源改 v2.0.6/33434（URL 的 tag 也要改）
4. 构建管理器：首次 #59 失败（gradle 找不到 AGP 9.4.1 插件 —— runner 临时解析问题，
   与 v2.0.5 用的 AGP/wrapper 相同）；重试 #60 success
5. APK 核对：DeepseekSU_v2.0.6_33434-release.apk，libksud.so 8,161,104 B，
   susfs_prio 资产 + dex 含 susfs_prio，品牌 DeepseekSU 439
   → 推到 /sdcard/Download/DSHA/
6. 内核：finasu_ref=v2.0.6 → #114 success
     KernelSU version 33434 / v2.0.6-2021267c
     prio_sites=none（4 处注释，生效 0）、ksym 过滤保留、补丁 37575 B、无 .rej
     日志里有一次 curl 404（setup.sh 的 head/tag 回退之一）属正常
```

### 设备终态

```
管理器 v2.0.6 (33434) / ksud 2.0.6 / 内核 v2.0.6-2021267c (33434)
prio_sites=none + UidHide.kpm（25 uid）
susfs_prio 已加入管理器自愈（assets/kpmscripts + BUNDLED_SCRIPTS）
```

---

## 十四、FinaSU v2.1.0 → v2.1.1 跟版记录（2026-12-21/22，补记）

### v2.1.0（33447）
```
上游 tag v2.1.0 = 4a9b5d6a（note：标签对象，要 ^{} 解引用才是提交）
v210-brand = 65a24889（重放 DeepseekSU 改动，versionCode 33442）+ 1e1f19e（改 33447）
管理器：BakaSU build-fina-manager.yml（finasu_ref=v210-brand, manager_package=ly.deepseek.dsh）
        run 63 success → DeepseekSU_v2.1.0_33447-release.apk → 已装
内核：未重建（kernelsu.ko 未变，uapi 7）
```

### v2.1.1（33448）
```
上游 v2.1.1 只多一个提交 19ab34b1「uapi: Restore upstream fastbootd and UID policy ioctl numbers」
  fastbootd 23；UID policy 24/25（2.0.2~2.1.0 用的是 34/35/36）→ 管理器 2.1.1 必须配 v2.1.1 驱动
分支：从 v2.1.1 tag 建 v211-brand → git diff --binary v2.1.0 v210-brand | git apply --3way
      → 112 files → sed 33447→33448 / v2.1.0→v2.1.1 → commit 7656b4c4（推 fork）
BakaSU 工作流：ksud 源改成 download/v2.1.1/FinaSU_v2.1.1_33448-release.apk（commit a9f8fe5b04）
管理器：run 64 失败（AGP 9.4.1 插件解析临时失败）→ run 65 success
        → DeepseekSU_v2.1.1_33448-release.apk（23.3MB）→ pm install -r -d → 33448 / v2.1.1
内核：fastbuild_finasu.yml run 117（finasu_ref=v2.1.1，其余默认）success
      artifact AnyKernel3_DeepseekSU_33448_6.12_android16-5-gb2a876903b49-ab14541642-4k.zip
      21,108,837 B，sha256 d4598e97… → /sdcard/Download/DSHA/ → Kernel Flasher 刷 + 重启
刷后核对：ksud 2.1.1 (uapi:7)、管理器 33448 v2.1.1、kpm list: UidHide+iohide、
          /proc 有 susfs_hide_modules、susfs_hide_mounts
```

### 跟版要点（追加）
```
· 重放补丁必须 git diff --binary，否则二进制资产报 "cannot apply binary patch ... without full index line"
· github.com:443 有时不通：api.github.com + codeload.github.com 可用；
  git push 可走 git data API（POST blobs→POST trees(base_tree)→POST commits→PATCH ref）
· BakaSU 构建里 gradle 解析 AGP 偶尔失败 → 直接重新 dispatch
· 内核日志判据：无 .rej；SUSFS full 28 块（28 文件）；Inline 插桩 12 项全 OK；kpimg d05；Image 40,476,592 B
```
