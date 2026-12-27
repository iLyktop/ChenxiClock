# 晨夕时钟 (ChenxiClock)

一个轻量、纯净的 **网页 / Android / Windows 桌面时钟**，零 WebView / 零运行库依赖，三端体验同步，开箱即用。

> 由 [iLyk.top](https://www.iLyk.top) 开发制作 · `www.iLyk.top`

---

## 直接体验与下载（v2.4.2）

| 平台 | 体验 / 下载链接 | 说明 |
| --- | --- | --- |
| **网页版 (Web)** | [在线体验晨夕时钟](https://www.ilyk.top/tools/time/) | 无需安装，浏览器直接打开即用（源码见 [`web/index.html`](web/index.html)） |
| **Android (APK)** | [下载 ChenxiClock_Native.apk](https://github.com/iLyktop/ChenxiClock/releases/download/v2.4.1/ChenxiClock_Native.apk) | v2.4.1 纯原生 Java（约 89 KB），支持 Android 7.0+（含安卓 9） |
| **Windows (EXE)** | [下载 ChenxiClock_Windows.exe](https://github.com/iLyktop/ChenxiClock/releases/download/v2.4.2/ChenxiClock_Windows.exe) | 纯 Win32 x64 单文件免安装（约 528 KB），支持 Win 7/8/10/11 |

👉 查看全部版本：[GitHub Releases](https://github.com/iLyktop/ChenxiClock/releases)

---

## 功能特性

- **大字号等宽桌面时钟**：支持横竖屏 / 任意窗口比例自动缩放，带 60 秒细线进度条。
- **纯黑 OLED 省电模式**：`#000000` 纯黑背景、高对比暖白数字（`#E2DDD3`），每分钟防烧屏微位移，**不强行接管手机系统亮度**。
- **自适应自动夜间**：可选 `06:00–19:00` 宣纸晨光，夜间自动切换「暮色琥珀」或「纯黑省电」。
- **内置番茄钟**：支持 25 / 45 / 15 分钟专注与 5 分钟休息，暂停/继续，结束震动或提示音提醒。
- **IP 自动定位天气 + 手动选城市**：网页版与 Android 版默认通过 IP 自动定位获取实时天气（优先 [IP.SB](https://ip.sb) `api.ip.sb/geoip`，自动回退 `ipwho.is` / `geojs.io`；采用「先显缓存 + 后台静默更新」策略，切换网络后自动刷新），并保留在菜单中随时手动切换城市的权利。
- **网页 / Android 专属**：离线农历（ICU `ChineseCalendar` / `Intl`）、Open-Meteo 实时天气、Hitokoto 每日一言、一键全屏（Android 版支持电量显示与屏幕常亮）。
- **Windows 专属**：一键无边框全屏（双击 / `F11` / `F`，`Esc` 退出）、窗口置顶（`T`）、右键菜单、零外部 DLL 依赖。

---

## 快捷键（网页版 / Windows 版）

| 按键 / 操作 | 功能 |
| --- | --- |
| 双击画面 / `F11` / `F` | 一键全屏 / 退出全屏（`Esc` 也可退出） |
| `P` | 切换纯黑 OLED 省电模式 |
| `T` | 窗口置顶开关（仅 Windows 版） |
| `Space` | 番茄钟开启时暂停 / 继续 |
| 鼠标右键（Windows） / 菜单按钮（网页、安卓） | 打开菜单（番茄钟、主题与自动夜间、城市切换、12/24h、秒数显示） |

---

## 源码结构

```text
web/       单文件网页版源码（index.html + .htaccess，可直接部署到任意静态主机）
android/   纯原生 Android 工程源码（使用 aapt2 + javac + d8 + zipalign + apksigner 构建）
windows/   纯原生 Win32 C 源码与图标资源（使用 x86_64-w64-mingw32-gcc 构建）
```

### 数据来源致谢

- IP 定位数据来源：[IP.SB](https://ip.sb)（`ipwho.is` / `geojs.io` 作为兜底）
- 实时天气数据：[Open-Meteo](https://open-meteo.com)
- 每日一言：[Hitokoto 一言](https://hitokoto.cn)

### 开源协议

基于 [MIT License](LICENSE) 开源。


## 更新日志

### v2.4.2（Windows 版乱码紧急修复与多项 Bug 修复）
- **修复中文乱码与搜索 URL 截断**：MinGW-w64 ISO C 的 `swprintf` 中 `%s` 会按窄字符解析 `wchar_t*`，导致星期、天气前缀、天气描述、番茄钟文字乱码以及全球搜索 URL 截断；全部改为可移植的 `%ls`。
- **修复精准定位被手动城市覆盖的严重 Bug**：`WeatherWorkerThread` 中 `else` 改为 `else if (effMode == 1)`，避免系统 GPS 定位成功后坐标和城市名被手动城市覆盖。
- **修复线程安全与注册表缓存**：完善 `RegReadWStr` 类型/边界校验与空终止，持久化 `gpsLat`/`gpsLon`，自动清理升级前可能残留的乱码 `cachedWeather`；`g_gps*` 与 `g_hwnd` 加锁保护，`SavePrefs()` 移回 UI 线程执行。
- **修复 JSON 解析与 Unicode 转义**：严格匹配 `"key":` 防止字符串值误匹配键名；完整支持 `\uXXXX` 与 UTF-16 代理对转义为 UTF-8；限制搜索结果数组在 `]` 处停止。
- **修复 Windows 位置服务冷启动**：轮询 `ILocation_GetReportStatus` 等待 `REPORT_INITIALIZING` 完成，减少首次精准定位失败概率。
- **修复界面与弹窗细节**：`P` 快捷键/菜单可正确退出纯黑主题；12 小时制关闭秒数时准确测量 `AM`/`PM` 宽度；恢复 `memDC` 原始字体；可点击文字显示手型光标；弹窗增加 `WS_TABSTOP`、`IsDialogMessageW`、回车搜索/确认、`Esc`/`WM_CLOSE`、`AdjustWindowRectEx` 精确尺寸与多屏工作区边界钳制；搜索输入变化时自动递增序列号忽略过期异步结果。

### v2.4.0（三端同步：精准区县定位 + 友好权限引导弹窗）
- **友好前置弹窗**：首次打开弹出柔和说明弹窗「使用更精准的位置同步天气」，提供 **「不了，谢谢」** 与 **「继续」** 两个按钮；只有点击「继续」才向系统申请位置权限，拒绝后平滑回退至 IP 自动定位，不打扰用户。
- **经纬度直传天气接口**：开启精准定位后，直接将系统获取的经纬度坐标传给 Open-Meteo 天气 API 获取所在区县级实时天气，无需付费地理编码；同时附带轻量免费区县名称反查（离线或失败时自动回退显示「精准定位」，不影响天气同步）。
- **三端统一三种定位模式**：地区选择器顶部支持随时一键切换 **精准定位（GPS/系统坐标）**、**自动定位（IP 归属地）** 或 **手动三级滚轮/全球搜索**。
- 后台静默刷新保持 **每 5 分钟**一次（省电且远低于接口额度）。


### v2.3.0（三端同步：三级联动滚轮 + 全球混合城市搜索）
- **三端统一离线中文城市库**：内置覆盖全国 34 个省级行政区及 15 个热门海外国家/地区共 247 个常用城市与区县，零延迟离线可选。
- **混合全球搜索**：搜索框优先匹配内置中文城市库，同时实时接入 Open-Meteo Geocoding API 补充全球任意县城与海外城市（自动去重，中英文皆可搜）。
- **三端原生交互适配**：
  - **网页端**：弹窗内集成 iOS 风格三列联动滚轮（`国家/地区｜省/州｜城市`）+ 实时搜索框。
  - **Android 原生端**（`v2.3.0` / `versionCode 10`）：原生三列并排 `NumberPicker` 滚轮 + 实时搜索列表，兼容 Android 9+。
  - **Windows 原生端**：原生 Win32 地区选择窗口，支持三级联动下拉框 + 本地/联网全球搜索。
- 默认保持 **自动定位（IP 归属地，IP.SB）**，三端均调整为 **每 5 分钟后台静默刷新**位置与天气（stale-while-revalidate）。

