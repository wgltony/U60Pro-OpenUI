# v1.3 · Aurora / Earth dashboards

[简体中文](../README.md) · [English README](../README.en.md)

## 中文：新增功能与使用边界

### 触摸屏

- **Earth / Aurora**：320×480 原生像素地球背景、柔光卡片与微动效。横滑切换首页、蜂窝、客户端、代理和系统；唤醒摘要上滑进入。可在 Web → DevUI 关闭动效、改纯黑背景或返回经典菜单。
- **真实上行速率**：蜂窝、中继和认证中继分别取计数；切换、计数器复位和采样过期时清空曲线，不拼接两个接口的数据。手机所见 Wi-Fi 协商速率不等于实际网速。
- **用量与电池**：今日/本期蜂窝用量、最近七个 UTC 日、充电上限、温度；额度达到 80% / 95% 提醒，不断网。统计并非运营商账单，重启/缺测可能留空。
- **摆位 A/B**：比较两处的 RSRP / SINR 样本，不自动下载测速。SIM / APN / 服务状态单独显示，不把紧急服务信号当作已联网。
- **扫码与 PIN**：Wi-Fi 入网、管理页、短信和 APN 网页入口；二维码不会绕过 Web 登录。可设独立六位 DevUI PIN。**PIN 不保护原厂界面、电源菜单或 ADB，不是整机安全锁。**
- **壁纸**：内置八种背景，也可上传自己的图片；浏览器裁切、调暗并转成 RGB565 后再传给设备，原图元数据不会传入。首页与唤醒页分别设置。

### Web 控制台

- **Wi-Fi 扫码**：网络 → Wi-Fi → 二维码按钮。二维码编码密码，只在可信环境展示；60 秒后隐藏，切到后台也隐藏。密码文字单独限时显示。
- **短信**：侧栏短信 → 收件箱 / 已发送 / 新建；读取、回复和删除依赖原厂 WMS 已就绪。发送可能产生运营商费用。
- **Bark 通知（自选）**：只向 `api.day.app` 发送新增未读数量，不转发号码、正文或验证码；默认关闭，密钥不放入仓库。
- **监控与定时**：近一小时信号、七天蜂窝用量、Wi-Fi 客户端累计排行、可选单设备限速、Wi-Fi / 蜂窝开关定时。排行包含局域网流量，从首次观测累计，不等于某设备的互联网账单。
- **限速边界**：只约束内核转发路径；硬件加速、代理或新地址可能绕过。它不是按用户计费、隔离访客网或防滥用的安全保证。
- **诊断与开关**：相邻小区、蜂窝重连、NFC、USB 输出（仅固件支持时）；5 MB Cloudflare 下载测试必须手动确认，可能消耗蜂窝流量。没有新增 DNS 广告拦截服务。
- **自动 APN**：Modem → APN → 换卡自动切换。按 SIM 的运营商标识记住已验证成功的 APN；无法唯一匹配时等待手动选择，不猜密码或循环改网。服务注册与数据会话分开显示。
- **时间与时区**：DevUI → 设备时间与时区。自动模式结合运营商偏移与当前物理上行的 IP 时区；网络源冲突时不盲目切换。也可固定城市（跟随夏令时）或 UTC 偏移。定时任务固定在保存的时区，旅行不会悄悄改执行时间。
- **时间隐私**：自动 IP 时区查询会向外部查询服务暴露公网 IP，不发送 SIM/Wi-Fi 标识；若不需要此查询，选择城市或固定偏移。UTC 未验证前，屏幕时钟和定时任务等待，不用错误时间执行。

### 更新和隐私

使用 `bash install.sh --update`，保留现有凭据。更新前备份；替换屏幕程序后按 [屏幕文档](SCREEN.md) 完成人工恢复验证。仍仅面向 MU5250 / CN B31，不代表完成所有干净原厂机首装验收。

仓库和 Release 不包含任何人的实际 Tailscale 身份、Clash 订阅/节点密钥、WireGuard 私钥、Wi-Fi 密码、短信导出、设备备份或个人截图。代理能力代码、公开测试用的假数据和编译配置会保留。打赏二维码只包含公开的 `https://paypal.me/wgltony`，与路由器凭据无关。

## English: changes and boundaries

- Native Earth/Aurora dashboards, wake summary, original Earth composition, optional reduced motion/midnight/classic modes, separate home/wake wallpapers, and a **DevUI-only** six-digit PIN. Stock UI, ADB and the power menu are not secured by this PIN.
- Current-uplink throughput, source-isolated charts, mobile allowance warnings, battery/thermal views and signal-only placement A/B. Counters are observational, not carrier billing; stale/missing readings stay unknown.
- Local Wi-Fi join QR with timed hiding, authenticated management/SMS/APN QR links; SMS inbox/send/reply/delete through firmware WMS. SMS may cost money.
- Optional Bark unread-count alerts, never message bodies/numbers/codes; disabled by default. Enabled alerts contact `api.day.app`.
- Signal/usage history, Wi-Fi station usage rankings, optional forwarding-path caps and zone-pinned Wi-Fi/mobile schedules. LAN traffic counts; offload, proxies and new addresses can bypass caps. Caps are not a security or billing boundary.
- Explicitly confirmed neighbor scans, reconnection and 5 MB Cloudflare download tests; supported NFC/USB-output controls. No added DNS ad blocker.
- SIM-aware APN learning based on a previously working profile; unmatched cases wait for user selection. Cellular service registration and data-session health remain distinct.
- Verified UTC plus automatic carrier/current-uplink IP time zone, manual IANA cities with DST or fixed offsets. IP lookup services see the public IP but receive no SIM/Wi-Fi IDs; select a city/fixed offset to stop lookups. Schedules stay in their saved zone when traveling.
- Update with `bash install.sh --update`; keep a backup and complete the supervised screen recovery check after replacing the panel binary. B31 hardware support and clean-stock qualification limits remain unchanged.

All README images use synthetic fixtures, not a router snapshot. Neither source nor release assets contain personal runtime configurations, identities or backups. Public demo fixtures and proxy implementation code remain intentionally included.

## Screenshot provenance / reproducing

Web: build the dashboard, install `playwright-core@1.56.1` separately (or provide `PLAYWRIGHT_MODULE`), then run `node web-app/tools/capture-readme.cjs` with Google Chrome installed. Requests are intercepted locally; external requests are blocked and fail the capture. No device or server is used.

Panel: `sh screen/build.sh --preview` produces `build/screen/earth-*.ppm` and English variants. Convert those fixture renders to PNG without real-device captures. The Earth background is derived from [NASA PIA18033](https://images-assets.nasa.gov/image/PIA18033/PIA18033~orig.jpg); see [screen/NOTICE](../screen/NOTICE) for licensing and attribution.

Tip QR: `python3 scripts/make-paypal-qr.py` (optional Python dependency: `qrcode[pil]`). It is a static public URL with no amount and no payment credentials.
