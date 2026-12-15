# Tab5 Pulse · Windows Server 部署

## 准备

在 Windows Server 上安装系统级 Node.js x64 22.9 或更高版本，推荐 24。将 `tab5-windows-x64.zip` 解压到服务器的本地目录，例如 `C:\Tab5Pulse`。这个包包含串口运行依赖。从源码部署时先进入 `server` 并运行 `npm.cmd ci`。

### 通过局域网连接

服务器可以接网线。仅当同一子网的设备都可以读取机器名、模型名称和负载数据时，才使用下面的免令牌模式。在服务器上以管理员身份打开 PowerShell，进入含 `setup-lan.ps1` 的目录。

```powershell
Set-Location C:\Tab5Pulse
.\setup-lan.ps1 -TrustedLan -OpenFirewall -AutoStart
```

1. 选择 Tab5 可访问的服务器 IPv4。也可以在命令后附加 `-Address 192.168.1.8 -Port 8787`。多网卡时选内网网卡，推荐设置 DHCP 地址保留。
2. 记下打印的 IP 和端口。脚本把配置写入 `.env` 并检查 `/v1/status`。每次执行都会将 `SERIAL_PORT` 置空。
3. 在 Tab5 点 **Settings → Network → Wi-Fi**。默认扫描 2.4 GHz 网络，上下滑动或点 Up / Down，选 SSID，输入密码点 **Connect**。开放网络点选即连接。需要重新配网时重新扫描即可。点两次 **Forget** 清除保存的 Wi-Fi。
4. 回到 **Network → LAN server**，分别填服务器的 IPv4 和端口。IP 框只填数字和点，不填协议或路径。在免令牌模式下清空 Token，点 **Save**。网络页右上角是 Tab5 自身的 IP。
5. 在 **Settings → Prefer** 选 **Wi-Fi**。回总览检查顶部 Wi-Fi 标记和服务器名称。**Settings → Language → 中文** 可切换为中文，中文菜单为 **设置 → 网络 → Wi-Fi / 局域网服务器** 和 **设置 → 数据来源**。

如果需要限制访问，去掉 `-TrustedLan` 再运行配置脚本。默认模式生成或复用令牌，需要在 Tab5 的 LAN server 中额外输入 **Token**。先填 IP 和端口，再填令牌，修改地址会清空输入框中的旧令牌。旧设备保留已有网络配置，服务端配置未变时无需重填。切换到免令牌模式会清空服务器令牌，切回时需要配对新令牌。

两种模式都使用局域网 HTTP 明文传输，请勿映射到公网。免令牌模式只监听指定的私网 IPv4，并核对来访地址与本机子网掩码。域或专用网络的防火墙规则只允许本地子网访问指定程序、IP 和 TCP 端口。访客 Wi-Fi、客户端隔离、公用网络或跨 VLAN 可能阻断访问。不同网段需要管理员配置路由和防火墙，并启用令牌模式。

## 通过 USB 发送

将 Tab5 的 USB 数据线接到运行采集程序的机器。设备管理器中确认端口号。在程序目录运行以下命令，已存在配置时会保留原文件。

```powershell
if (!(Test-Path .env)) { Copy-Item .env.example .env }
notepad.exe .env
```

设置 `SERIAL_PORT=COM10`，按实际情况替换。只使用串口可设 `HTTP_PORT=0`。需要双通道时保留局域网监听配置。保存后执行 `.\start.ps1`，已有计划任务时请执行 `.\autostart.ps1` 使修改生效。

- 日志出现 `PULSE ACK` 代表设备已应答。`standby=1` 表示 Wi-Fi 优先且局域网数据正常。USB 断开时发送端每 3 秒重连。
- 首选来源超过约 3.2 秒没有有效数据时，Tab5 尝试另一路。5 秒没有新数据会显示离线。默认优先 USB。
- 想从电脑发送固件时，在同一目录执行 `.\update-usb.ps1 -File C:\Downloads\tab5_pulse.bin -SerialPort COM10`。需要 2.x 固件和已挂载的 TF 卡。脚本会暂停并恢复本目录由 `start.ps1` 启动的进程。若串口由前台命令、串口监视器或计划任务占用，请先关闭该程序或用 `Stop-ScheduledTask -TaskName 'Tab5 Pulse'` 暂停，完成后用 `Start-ScheduledTask -TaskName 'Tab5 Pulse'` 恢复。安装仍需在 Tab5 上确认。

## 运行与排障

- `-AutoStart` 创建名为 `Tab5 Pulse` 的开机计划任务，以 LOCAL SERVICE 运行。确保该账号能读取程序、配置和传感器文件，限制其他用户的修改权限。用 `Get-ScheduledTaskInfo -TaskName 'Tab5 Pulse'` 查看状态。修改配置后运行 `.\autostart.ps1` 重启，`.\autostart.ps1 -Remove` 可停止并移除任务。
- 不需要开机运行时省略 `-AutoStart`，用 `.\start.ps1` 和 `.\stop.ps1` 管理当前登录会话的后台进程。日志在 `pulse.log` 和 `pulse-error.log`。不重复启动多个实例。防火墙已有规则时可省略 `-OpenFirewall`。
- `npm.cmd run sample` 可输出一帧数据，不占用串口。完整参数见 `.env.example`。Windows 网络统计初次启动可能需数秒。
- 未获得 IP 时检查 2.4 GHz 覆盖、密码及 DHCP。HTTP 401 检查 Token，403 检查私网和掩码，503 检查采集程序是否已有新数据。若只在 USB 拔掉后不再更新，检查 LAN server 和服务器防火墙。
- GitHub 访问失败时在 **设置 → 网络 → GitHub 代理** 选择 HTTP CONNECT 或 SOCKS5，填 Tab5 可以到达的代理 IP 或主机名与端口。代理程序需允许 LAN 客户端。不要填 127.0.0.1 或协议前缀。该选项只用于访问 GitHub，设备仍需能校时。
- Wi-Fi 密码只在 Tab5 输入，网络配置保存于机内未加密的 NVS。服务器令牌保存在服务器的 `.env` 和设备 NVS。请勿分享配置、闪存备份和显示真实网络或服务器信息的截图。
