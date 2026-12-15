# Tab5 Pulse

用 M5Stack Tab5 监看 Windows Server 上的 CPU、内存、网络、功耗、算力卡和 AI 模型。Node.js 服务端每秒推送一份状态。设备可同时连接 USB 和局域网，优先使用选中的来源，掉线时自动尝试另一条通道。

[项目功能介绍](docs/PROJECT.md) · [2.1.1 更新说明](docs/RELEASE_NOTES.md) · [手动发布指南](docs/RELEASING.md)

![总览，Tab5 实机使用 DEMO 模拟数据](docs/demo-0.png)

点算力卡、模型卡片可进入 [GPU 详情](docs/demo-1.png) 和 [AI 模型详情](docs/demo-2.png)。截图来自设备端，示例主机和数据为模拟值。正常采集时缺少传感器或探针会显示缺失状态。

**English quick start** · Install Node.js x64 22.9+ on Windows Server. In `server`, run `npm.cmd ci`. For USB, copy `.env.example` to `.env`, set `SERIAL_PORT` and run `.\start.ps1`. For LAN, run `.\setup-lan.ps1 -OpenFirewall -AutoStart` in an elevated PowerShell. On Tab5, open **Settings → Network → Wi-Fi**, select a 2.4 GHz network and enter its password. Under **LAN server** enter the server IPv4, port and token, then select **Settings → Prefer → Wi-Fi**. Only use `-TrustedLan` to omit the token on a trusted private subnet. English is the default. To install a compatible release, enter a public GitHub repository under **Settings → Firmware → Repository**, swipe through the list, read the release notes and confirm the download. Installation requires a separate confirmation.

## 快速开始

- 新机器先按下方「首次烧录」安装对应固件。在 Tab5 上选择 **Settings → Language → 中文** 即可切换界面语言。
- 采集端需要 Node.js x64 22.9 或更新版本。使用 Windows 发行包时直接在解压目录操作。使用源码时进入 `server`，先执行 `npm.cmd ci`。
- 完整的开机启动、防火墙、授权及排障步骤见 [Windows Server 指南](server/WINDOWS.md)。

### 局域网

在服务器的管理员 PowerShell 中选择一种方式运行。服务器可通过网线接入，Tab5 连接 2.4 GHz Wi-Fi。状态接口使用 HTTP，请勿暴露到公网。

```powershell
# 默认要求令牌
.\setup-lan.ps1 -OpenFirewall -AutoStart

# 仅限可信私网，允许同一子网的设备读取状态，Tab5 只需要 IP 和端口
.\setup-lan.ps1 -TrustedLan -OpenFirewall -AutoStart
```

1. 记下脚本输出的 IPv4 和端口，默认端口为 8787。使用默认鉴权时另记下 Token。
2. Tab5 打开 **设置 → 网络 → Wi-Fi**。上下滑动选择可见的 SSID，用屏幕键盘输入密码，点 **连接**。Shift 切换大小写，#+= 打开符号。支持开放网络和个人密码网络，键盘支持可打印 ASCII 字符。
3. 返回 **网络 → 局域网服务器**，分开填写 IP 和端口，需要时再填 Token。点 **保存**，在 **设置 → 数据来源** 选择 **Wi-Fi**。设备 IP、网络、服务器和代理状态均可在网络页查看。无需用服务器或串口传 Wi-Fi 密码。
4. GitHub 直连不通时，打开 **设置 → 网络 → GitHub 代理**，选择 HTTP（CONNECT）或 SOCKS5，输入代理主机和端口。仅支持无需账号密码的代理。局域网监控数据始终直连。

### USB 直连

在实际连接 Tab5 的电脑上运行。按实际情况修改 `.env` 的 `SERIAL_PORT`，例如 `COM10`。只走串口时设 `HTTP_PORT=0`。若先前运行过局域网脚本，需重新填入串口号才能同时启用两种方式。

```powershell
if (!(Test-Path .env)) { Copy-Item .env.example .env }
notepad.exe .env
.\start.ps1
```

查看 `pulse.log` 和 `pulse-error.log`，`PULSE ACK` 为设备应答。用 `.\stop.ps1` 停止后台进程。也可用 `npm.cmd start` 以前台方式运行，避免多个程序争用同一串口。默认 HTTP 仅监听本机回环地址。

## 主题、语言与动画

![主题和显示设置](docs/demo-4.png)

- 四个顶部标签分别为总览、算力卡、AI 模型、设置。设置中可选薄荷夜色、深海蓝、暖琥珀和晴昼，调整屏幕亮度、优先来源和中英文。默认英文，重启后读取已保存的选择。右上角显示电池电量和充电标记，每 5 秒采样一次，电量估算可能随负载变化。
- 启动时播放 Pulse 波形，切页和主题切换使用 P4 的 PPA 硬件进行透明度混合。关闭 **实时动画** 可跳过启动动画、主题及切页渐变，并停止实时曲线动画，保留静态图表和每秒数据更新。
- CPU 与网络曲线采用保形插值和亚像素边缘覆盖。图表和 Wi-Fi 列表按屏幕刷新同步更新。Wi-Fi 拖动支持惯性、松手对齐和上下页按钮。列表使用环形缓存，避免反复绘制相同文字。该配置下的面板实测约 57 Hz，实际帧率随负载变化。
- 使用 FAT16 / FAT32 的 TF 卡，开机自动挂载，挂载失败不会自动格式化。视图配置保存在 `PULSE5/VIEW.CFG`，另有临时文件和备份。优先读取卡内配置，无卡时使用机内设置。更改后等待「已保存」再关机，关机后取卡。网络凭据和仓库设置保存在机内 NVS。
- 可按以下格式编辑 `VIEW.CFG`，使用 UTF-8，少于 512 字节。主题可用 `mint`、`ocean`、`amber`、`paper`。亮度为 20 到 255 的整数，`source` 为 `usb` 或 `wifi`，`lang` 为 `en` 或 `zh`。

```json
{"app":"Tab5Pulse","version":1,"theme":"mint","brightness":175,"source":"usb","animate":true,"lang":"en"}
```

## 设备时间

从 2.1.1 开始，顶栏显示 Tab5 的设备时间。黄色 Wi-Fi 标记表示设备已连上无线网络，暂时没收到服务器数据。只要 Wi-Fi 能访问互联网，就可以校时、查看发布列表和下载固件。无需配置 Windows Server、接入 USB 或保持采集程序运行。

打开 **设置 → 网络 → 日期和时间**（Settings → Network → Date & time），可以查看时间来源并点「立即校时」。设备启动时读取板载时钟，Wi-Fi 取得 IP 后自动尝试三个 NTP 服务。校时后将 UTC 时间写入板载时钟。默认显示 UTC+08:00，点减号或加号按 15 分钟调整，留空日期输入区再点「保存」只改变时区。

如果防火墙屏蔽 NTP，选好时区，输入当地年月日时分共 12 位数字，再点「保存」。例如 2026 年 12 月 16 日 09 时 05 分输入 `202612160905`。自动校时仍会在网络恢复后纠正偏差。GitHub 代理只转发 HTTPS，NTP 单独直连。若提示证书错误，请核对设备日期和时间。

## 更新与回退

联网、USB 传输和离线更新都需要已挂载的 TF 卡。安装期间保持供电。项目没有预设仓库。制作 Release 的步骤见 [手动发布指南](docs/RELEASING.md)。

1. 在 **设置 → 系统更新 → 仓库地址** 输入 `owner/repository` 或公开仓库的完整 HTTPS 地址，点 **获取版本**。等待网络校时后，可按标题、Tag 和预发布标记浏览列表。上下滑动连续浏览，接近列表底部时自动读取历史版本，点刷新重新获取。发现更新时点右上角图标可跳到对应版本。[仓库输入界面](docs/demo-repo.png)
2. 点击版本阅读更新说明。点 **确认下载** 后将 `tab5_pulse.bin` 下载到 TF 卡并校验。点 **取消** 返回列表，不发起下载。也可以在接 USB 的电脑上从程序目录执行下方命令，传输同一格式的独立应用文件。
3. 「固件已就绪」窗口显示当前版本、目标版本、来源、大小和摘要。点 **确认更新并重启** 才会写入备用应用分区。点 **取消** 保留已下载的固件。在 [已下载](docs/demo-saved.png) 中再次点文件可重新确认，点 **删除** 并确认可移除文件。文件和元数据保存在 `PULSE5/UPDATES`。
4. 要回退，从版本列表下载较早的兼容固件，或选择卡中已有的历史版本，按同一流程确认。请选择可信来源。内置校验可发现文件损坏，无法替代发布者签名。旧单分区固件需使用首刷流程。

```powershell
.\update-usb.ps1 -SerialPort COM10 -File C:\Downloads\tab5_pulse.bin
```

> 首次升级到 2.1.1 时，仍由旧版程序写入固件，可能出现强烈闪屏。确认后请避开屏幕，保持供电，等待自动重启。新显示刷新逻辑从 2.1.1 启动后生效。
>
> 旧版无法校时或仍运行 2.0.1 时，可关机取卡，解压 `Tab5-Pulse-v2.1.1-TF.zip`，将其中的 `PULSE5` 合并到卡根目录，保留已有配置。开机进入 **设置 → 系统更新 → 已下载**，选择 2.1.1 确认。TF 卡和 USB 传输不依赖网络时间，二者都由当前固件执行安装。

![更新确认示例](docs/demo-update.png)

## 采集范围与可选设置

| 数据 | 来源与单位 |
| --- | --- |
| CPU、内存 | 逻辑 CPU 时间差、内存用量和总量。使用 Node.js 的系统统计。 |
| 网络 | Windows 通过常驻 PowerShell 采集 .NET 网卡统计。默认合计非回环接口，虚拟网卡可能重复计数。可用 `NET_IFACE=Ethernet` 或 `NET_IFACE=WLAN` 选择单个接口。 |
| 整机功耗 | `POWER_FILE` 指向内容为瓦数的文本文件，或设 `IPMI=1` 使用本地 `ipmitool dcmi power reading`。文件优先。 |
| CPU 功耗 | `CPU_POWER_FILE` 指向由传感器程序更新的瓦数文件。两种功率文件均接受 UTF-8 或带 BOM 的 UTF-16LE 纯数字文本，例如 `138.6`。 |
| 算力卡 | `GPU=auto` 优先调用 nvidia-smi，失败后尝试 rocm-smi。可设 nvidia、amd 或 off。指定 `NVIDIA_SMI` 可覆盖可执行文件路径。AMD 需要环境中有兼容的 `rocm-smi`。采集利用率、显存、温度和板卡功耗。多厂商混装时选择其中一种。 |
| Ollama | 默认读取本机 11434 的 [/api/ps](https://docs.ollama.com/api/ps)。`OLLAMA_URL=` 禁用。已加载不代表在推理。 |
| vLLM | 设置 `VLLM_URL=http://127.0.0.1:8000`，多个服务用英文逗号分隔。使用 [vLLM 的活动请求指标](https://docs.vllm.ai/en/stable/usage/metrics/)，不提供指标时回退到 /v1/models 并标为“已提供”。服务密钥使用 `VLLM_KEY` 或 `OLLAMA_KEY`。 |
| 名称 | `SERVER_NAME` 可替换主机名。默认每秒采样，模型每 2 秒更新，失败的可选探针 10 秒后重试。 |

功耗卡的大数字优先显示整机功耗，其次显示 CPU 封装或算力卡合计。右上角标注来源。没有传感器时不估算。算力卡总览显示最忙的一张，点卡片进入详情，单页 4 张卡或 5 个模型。每帧最多携带前 16 张卡和 16 个模型，数量字段保留总数。模型探针部分出错时只显示成功获取的服务。

## 首次烧录

本配置面向 16 MB Flash 的 ESP32-P4 1.x，实测硬件为 P4 v1.3。[Tab5 官方资料](https://docs.m5stack.com/zh_CN/core/Tab5) · [官方烧录说明](https://docs.m5stack.com/zh_CN/arduino/m5tab5/program)。P4 3.x 需要单独适配芯片修订版并构建。工程使用 ESP-Hosted 连接板载 ESP32-C6，不改写 C6 固件。

**首次安装或从旧版单分区迁移会替换引导程序、分区表、出厂应用并重置 OTA 选择信息。请先备份并关闭串口发送端。** 已安装 2.x 时，日常更新使用独立应用文件即可。

使用已激活的 ESP-IDF 5.5.4 环境，从源码构建并首刷可执行以下命令。

```powershell
cd firmware
$env:IDF_TARGET="esp32p4"
idf.py build
idf.py -p COM10 -b 460800 flash
```

已有对应的 factory 首刷包时，将其解压，在含 `flash_args` 的目录使用 ESP-IDF 5.5.4 的 Python 和 esptool 4.x 运行以下命令。

```powershell
python -m esptool --chip esp32p4 -p COM10 -b 460800 --after watchdog_reset write_flash "@flash_args"
```

如果停在 `waiting for download`，关机再开机，或用同一 Python 环境执行 `python reboot.py -p COM10`。该脚本只复位 P4。

`firmware/main/fonts.bin` 是预生成字库。添加中文文案后进入 `tools/fonts` 运行 `npm.cmd ci` 和 `npm.cmd run build`，再编译固件。字体使用 Manrope 和 Noto Sans SC，授权文件在同目录。动态中文使用 M5GFX 字体补充。

## 测试和协议

在 `server` 目录运行 `npm.cmd test` 执行无硬件测试，`npm.cmd run sample` 输出一帧真实数据。硬件基准测试先停止串口发送并关闭串口监视器，确保 `.env` 中有相应串口号。测试期间会暂时显示 DEMO 数据，完成后用 `.\start.ps1` 恢复发送。

- `npm.cmd run benchmark -- --scroll` 使用 32 个模拟 SSID 测试列表滑动，统计绘制帧数、屏幕刷新次数和抽样像素差异，不连接测试网络。
- `npm.cmd run benchmark` 在 USB 优先、实时动画开启时测试局部曲线帧率和切页用时。追加 `-- --all` 可让其他数据卡也随样本变化。页面耗时包括渐变，未计入实际手指触控和队列等待。

USB 使用 115200、8N1，UTF-8 JSON 按换行分帧，最大 15360 字节。`GET /v1/status` 使用同一格式，令牌模式传 `Authorization: Bearer <TAB5_TOKEN>`。协议版本为 `v=1`，内存和显存为 MiB，速率为 B/s，功耗为 W，温度为摄氏度，负载为百分数，缺失数值为 null。串口待机时应答带 `standby=1`。
