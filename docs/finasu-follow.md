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

