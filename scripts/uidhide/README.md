# uid 隐藏脚本（99 / 95）

内核侧「按 uid 隐藏」的用户态部分。内核补丁只提供位图与判断函数，
名单由这两个脚本从 HMA 配置里读出来、写到控制节点。

## 文件

| 文件 | 目标路径 | 作用 |
|---|---|---|
| `99-uidhide.sh` | `/data/adb/boot-completed.d/99-uidhide.sh` | 开机后下发一次名单（puid + papp） |
| `95-uid-refresh.sh` | `/data/adb/service.d/95-uid-refresh.sh` | 轮询 HMA 配置，变化时重新下发 |
| `restore.sh` | 设备上任意位置 | 一键把上面两个装回去并立即下发 |

## 名单来源

```
/data/misc/hide_my_applist_*/config.json → appList → 包名
pm list packages -U                          → 包名 → uid
```

## 为什么脚本里要做 UIDNORM

```
工作资料 / 分身里的应用，uid 形如 1010101（= 10×100000 + 10101）
内核侧扩展函数会把查询 uid 归一（%100000）后再查位图，
所以名单里也必须存归一后的 10101，否则两边对不上 → 过滤不生效。

脚本在取到 uid 后：
  [ "$u" -ge 100000 ] && u=$((u % 100000))
```

## 内核侧配套

```
susfs_hide_modules 补丁 + SUSFS 的 CONFIG_KSU_SUSFS_PRIORITY_UID_FILTER
扩展函数（构建时注入）：
  susfs_hide_uid_filtered_ext(uid)
    · uid % 100000 归一（多用户/分身）
    · 90000-99999 一律隐藏（隔离进程）
    · 其余走名单位图
```

## 恢复

```sh
su -c 'sh restore.sh'
```

## 注意

```
· KSU 会执行 /data/adb/{boot-completed,service}.d 下的所有文件，不看扩展名
  → 想临时禁用请把文件内容清空（exit 0）或移出目录，改名 .off 无效
· 备份文件（*.pre-uidnorm / *.orig.sh）仅作对照，不要留在 *.d 目录里
```
