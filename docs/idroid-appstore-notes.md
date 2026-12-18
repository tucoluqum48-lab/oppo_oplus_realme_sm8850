# iDroid 登录 App Store 相关：hakios 四段闭环方法整理

来源：酷安帖《#iDroid# #iOS27#》作者 三尾呆龙（2026-12-16）
帖子引用的三个仓库：
- https://github.com/GIT-LINCC/nx789j-hakios-ios26 —— 红魔 10 Pro(NX789J) 原生 iOS 26 双系统；
  README 记载「Apple ID、App Store 与 iCloud 正常（非 ADP）」
- https://github.com/apple-auth/apple-auth —— Apple device provisioning / anisette /
  GrandSlam / Store 认证 / 加密 IPA 下载库（hakios 的 redwood_anisetted 由它编出）
- https://github.com/Nwflower/Reims-Go —— Windows 上的 macOS 虚拟机启动器（帖里的"黑苹果虚拟机"）

帖文原话要点：「舒服了，gemini攻打了几天终于跑通了……需要一台黑苹果虚拟机，
跑通了就可以脱离了，我用的 Reims-Go 直接开的」。

---

## 一、总体思路（四段闭环）

1. 端侧 Anisette（本地 127.0.0.1:6969）→ 让 iOS 能过 Apple ID 身份校验（免 SEP）
2. 一次性跨机提 FairPlay 凭证：Intel macOS VM + 手机端 arm64e kbsync 中继 → `SC Info.sidb`
3. 离线解码 → 16 字节 `credential.bin`（每个 Apple ID 只做一次，永久有效）
4. 导入 `credential.bin` → App Store 下载时自动解密安装

> iDroid 现状：官方 README 写「App Store downloads are encrypted and will not run」；
> issues #2508「App Store is unavailable」、#2470「cannot login Apple account」仍 open。
> 帖子的做法是社区自己改造的（非 iDroid 官方能力）。

---

## 二、阶段 2：开 anisette 并登录 Apple ID（设备端）

```bash
# 1) 写 anisette_url.txt，触发 launchd 拉起 redwood_anisetted
python scripts/host/hot.py run /redwood/bin/redwood_bio_ctl anisette local
# 2) 验 anisette / Store AMD / kbsync 健康（首次请求完成惰性配网）
python scripts/host/hot.py run /redwood/bin/redwood_bio_ctl test-anisette
```

然后手机 设置 → 登录 Apple 账户（或直接在 App Store）登录自己的 Apple ID；
再下一个免费小 App，留下 .sinf 样本（后面解码要用）。

## 三、阶段 3：一次性提取 credential.bin

### 3.1 VM 侧准备

- OpenCore config.plist 临时关 SIP：`csr-active-config = 0x087f`（Base64 `fwgAAA==`）
- VM 里 Music.app 登录同一 Apple ID
- `lipo -thin arm64e` 抽 5 个切片到 `/tmp/vm_slices/`：
  - `CoreFP_arm64e.bin`      ← `.../CoreFP.framework/Versions/A/CoreFP`
  - `fairplayd_arm64e.bin`   ← `.../CoreFP.framework/Versions/A/fairplayd`
  - `storedownloadd_arm64e`  ← `.../CommerceKit.framework/Versions/A/Resources/storedownloadd`
  - `AMPLibraryAgent_arm64e` ← `.../AMPLibrary.framework/Versions/A/Support/AMPLibraryAgent`
  - `CoreFP.icxs`            ← `.../CoreFP.framework/Versions/A/Resources/CoreFP.icxs`

### 3.2 编 arm64e 中继

```bash
# A（macOS 本机/VM，带 Xcode）
python3 scripts/fairplay/prepare_arm64e_relay.py --slices-dir /tmp/vm_slices --out-dir /tmp/fp_out
# B（Linux/WSL2 交叉编译）
python3 scripts/fairplay/prepare_arm64e_relay.py --slices-dir /tmp/vm_slices --out-dir /tmp/fp_out \
  --extra-path ".../hakios-arm64e-dada/base/xnu-deps/host/bin" --sdk /path/to/iPhoneOS.sdk
```

`hot.py push` 把产物推到手机 `/tmp/fp_test/`（CoreFP 放到
`/tmp/fp_test/CoreFP.framework/Versions/A/CoreFP`，icxs 放到 `.../Resources/CoreFP.icxs`）

### 3.3 双端握手

- 手机侧后台保活（传 64 位 Apple DSID 与 VM 的 en0 MAC）：
  `hot.py run ... e2e_arm64e_wait ...` → 同进程起 fairplayd 绕过服务，发 1 次 212 B arm64e kbsync
- VM 侧 4 个硬件断点脚本：
  ```bash
  sudo /usr/bin/python3 /tmp/fpd_test/vm_catch_swap.py $(pgrep -x Music | head -n1) \
       --kbsync /tmp/fpd_test/nx_kb_tx2.bin --out-dir /tmp/fpd_test/captured_swap
  ```
  （只设 `breakpoint set -H` 硬件断点；软断点 0xCC 会触发 `-42408` 反调试）
- VM 的 Music.app 手动点：帐户 → 授权 → 授权这台电脑…
- 把捕获的 `swap_divbag_*.bin` / `swap_keybag_*.bin` 拉回 → push 到手机
  `/tmp/fp_test/arm64e_enroll/` → 手机写出 `SC Info.sidb`

### 3.4 离线解码

```bash
git clone https://github.com/DrWhax/unfairplay.git
mkdir -p unfairplay/cmd/probe_arm64e
cp scripts/fairplay/probe_export.go unfairplay/internal/recovery/probe_export.go
cp scripts/fairplay/probe_arm64e_main.go unfairplay/cmd/probe_arm64e/main.go
cd unfairplay
go run ./cmd/probe_arm64e --sinf <阶段2的.sinf> --sidb <SC Info.sidb> --mac <VM_EN0_MAC_HEX> --out credential.bin
```

输出 16 字节 `credential.bin`（0600）。之后删手机 `/tmp/fp_test`、VM `/tmp/fpd_test`，
还原 opencore.iso（开回 SIP）。

## 四、阶段 4：导入 + 日常使用

```bash
python scripts/host/hot.py push ./credential.bin /private/var/tmp/my_cred.bin --mode 0600
python scripts/host/hot.py run /redwood/bin/redwood_fpdec --import /private/var/tmp/my_cred.bin \
       --selector <8hex_user>:<8hex_key> --json
python scripts/host/hot.py run /bin/rm -f /private/var/tmp/my_cred.bin

# 验证
python scripts/host/hot.py tunnel 16969 127.0.0.1:6969
curl -fsS http://127.0.0.1:16969/v1/fairplay/status   # 期望 cred_count:1
```

下载流程：`libredwood26_store.dylib`（注入 AppStore/appstored/accountsd/akd）→ 下 Variant B + 配套 .sinf；
`inject_fp26.c`（注入 installd/installcoordinationd）在 `finalizeInstallationWithError`（转圈 ~80%）时
同步解密重签，转圈结束即可直接打开。
老 App 补救：`redwood_fpdec --scan-installed --resign /var/jb/usr/bin/ldid --json`

## 五、映射到 iDroid 需要补的东西

- 上面路径/工具（hot.py、/redwood/bin、/var/jb、inject_fp26 的 installd 挂点、
  内核 `/dev/hakios_fp` 透明解密）都是 NX789J 那套的；iDroid 的 ikernel 里没有
- 搬到 iDroid 至少要：
  1. anisette 守护进程（redwood_anisetted，源自 apple-auth）
  2. 登录时的 GSA/AuthKit 身份对齐补丁（hakios 的"免 SEP 全链路"）
  3. FairPlay 解密链路（内核透明解 / 或 installd 挂钩 + credential.bin）
- 只做 1+2 → 能登录、能下载；下载的 IPA 仍加密，要真跑还得做 3
