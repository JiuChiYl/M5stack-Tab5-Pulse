# 手动发布 Tab5 Pulse 固件

设备出厂配置中的仓库地址为空。项目没有自动创建仓库、上传、推送或发布 Release 的步骤。联网更新适用于 **公开的 GitHub 仓库**。不需要在设备或服务器上填 GitHub 令牌。

## 手动发布 2.1.1

1. 打开本地 `update-packages/v2.1.1/`。此目录被项目根目录的 Git 忽略规则排除。打包命令只写本地文件。源码压缩包也不会包含此目录。
2. 在你的公开仓库中手动新建 Release，Tag 用 `v2.1.1`，标题用 `Tab5 Pulse 2.1.1`。
3. 复制 [RELEASE_NOTES.md](RELEASE_NOTES.md) 的全部正文粘贴到 Release 描述栏。Tab5 读取 GitHub 的 `body` 字段，单独上传 Markdown 附件不会填充弹窗。保留独立的 `## 中文` 和 `## English` 标题，设备按当前语言选段。未分段时显示原文，缺少说明时提示未提供。建议将主要变化写在前面，设备最多保存正文前 4096 个 UTF-8 字节。
4. 把 **`tab5_pulse.bin` 单独作为资产上传**，文件名不要改。可附加 `tab5_pulse.bin.sha256` 和 `offline/Tab5-Pulse-v2.1.1-TF.zip`。ZIP 仅用于离线拷卡。保留历史 Release 的独立应用文件，以支持回退。
5. 确认附件、版本和说明一致后，由维护者手动发布。项目内没有自动上传流程。

从 2.1.0 或更早的版本升级时，由旧版程序执行安装，首次升级仍可能出现强烈闪屏。请在发布说明中保留提醒，确认后避开屏幕并保持供电。旧版无法校时或仍在运行 2.0.1 时，建议使用离线包。关机后将离线 ZIP 中的 `PULSE5` 合并到 TF 卡根目录，保留已有配置，开机从「设置 → 系统更新 → 已下载」手动选择版本。离线包内的同名 `.BIN` 和 `.JSN` 须成对保留。

## 选择要分享的内容

| 文件 | 用途 |
| --- | --- |
| `tab5-pulse-source.zip` | 解压后将其中的源码和文档上传到自己选择的仓库。 |
| `tab5_pulse.bin` | **必须单独附加到每一个可供 Tab5 更新的 Release**，保留此文件名。 |
| `tab5_pulse.bin.sha256` | 可选，方便在电脑上核对完整文件。 |
| `tab5-factory-2.1.1-p4-v1.zip` | P4 1.x 首刷和旧分区迁移包。版本随构建变化。 |
| `tab5-windows-x64.zip` | 含 Node 依赖的 Windows 采集端。需另装 Node.js。 |

请保留字体和依赖的原始许可。发布前按自己的意愿为项目选择开源许可。不要上传整个开发目录、`.env`、账号凭据、设备备份、真实网络截图、构建缓存或串口日志。

## 准备新版本

1. 修改 `firmware/CMakeLists.txt` 里的 `PROJECT_VER`，例如 `2.1.1`。使用项目名 `tab5_pulse` 和兼容的芯片修订版，保持现有分区、配置、引导及新固件自检约定。新增中文文案时先在 `tools/fonts` 执行 `npm.cmd ci` 和 `npm.cmd run build`。
2. 在 ESP-IDF 5.5.4 环境进入 `firmware`，执行 `idf.py build`。从旧工作目录迁移时先备份原 `build` 和 `sdkconfig`，使用 `sdkconfig.defaults` 重新配置。构建检查要求 `CONFIG_LCD_DSI_ISR_CACHE_SAFE=y`、`CONFIG_LWIP_SNTP_MAX_SERVERS=3`，并保留 FreeRTOS 中断相关代码在内部 RAM。只把 `build/tab5_pulse.bin` 作为设备可下载应用。不要将全闪存备份、合并镜像、分区表、引导程序或压缩包改名代替它。
3. 从项目根目录用下面的命令在 Windows 上检查文件。首刷 factory 分区容量为 4 MiB，每个 OTA 分区容量为 0x5E0000 字节。当前构建同时受最小应用分区约束。
   
   ```powershell
   Get-FileHash .\firmware\build\tab5_pulse.bin -Algorithm SHA256
   node --input-type=module -e "import {inspect} from './server/src/firmware.js'; import {readFileSync} from 'node:fs'; console.log(inspect(readFileSync('firmware/build/tab5_pulse.bin')))"
   ```

4. 编辑 `docs/RELEASE_NOTES.md`。在 `server` 目录执行 `npm.cmd ci` 和 `npm.cmd test`。固件和 Windows 采集端各自维护版本，无需为固件发布改动采集端版本。项目根目录执行 `node tools/build-update.mjs` 只生成更新包。执行 `.\tools\package.ps1` 同时生成更新包和 `dist` 中的完整发行文件。两项命令都使用 Windows 自带的 tar.exe。
5. 按上面的流程将文件附加到对应版本的 Release。也兼容附件名 `tab5-pulse-p4-v1.bin`，每个版本只提供一个匹配的镜像。
6. 在 Tab5 的 **设置 → 系统更新 → 仓库地址** 输入 `owner/repository` 或完整 HTTPS 仓库 URL，点 **获取版本**。页面显示 Release 标题和 Tag，预发布版带 PRE 标记，草稿不可见。列表按每批 20 条连续加载，单批响应大小上限为 1.5 MiB。没有匹配附件的版本会标为「无兼容固件」。确认窗口中的目标版本来自镜像内部的版本字段。
7. 先用测试设备验证下载、取消与重开、安装后重启、旧版本回退。保留一个已验证的首刷包供恢复。旧版单分区固件无法参与双分区自检，不能作为可靠的 OTA 回退目标。

## 2.1.1 实机回归步骤

1. 断开 USB 数据和监控服务，只连接可以上网的 Wi-Fi。确认「日期和时间」显示网络时间，顶栏走秒，刷新仓库可见版本列表。重启后断开 Wi-Fi，核对板载时钟保持时间。
2. 在阻止 UDP 123 的网络下检查手动校时。核对时区、输入当地时间，再刷新公开仓库。确认输入无效日期时无法保存。关闭网络后可继续使用已下载的文件。
3. 使用**已运行 2.1.1 的设备**再次安装相同的可信镜像，观察百分比变化、蓝白亮带及自动重启。安装完成后等待自检通过。第一次从 2.1.0 升级的录像只能验证旧安装器。
4. 检查镜像损坏、拔网线或取消下载时，设备保留当前固件，界面可继续操作。切勿在擦写时切断供电或拔出卡。

## 提醒规则

设置公开仓库后，设备连上 Wi-Fi 且校时成功，在主界面空闲时自动检查最近一批发布记录。检查成功后间隔 6 小时，失败后 15 分钟重试。也可以手动刷新。继续滑动载入的历史记录同样会参与版本比较。固件只检查元数据，不会自行下载安装。

图标指向已加载版本中比机内版本更新、带匹配应用附件的最高正式版本。Tag 使用 `v主版本.次版本.修订号` 或省略 v 的三段数字。预发布、特殊 Tag 和缺少应用附件的版本不触发提醒，仍可在列表中查看。点击图标可定位到版本，确认下载前可阅读说明。下载完成后还需再次确认安装。

## 完整性与恢复

固件对 GitHub 和附件重定向站点使用 HTTPS 并校验证书。代理只承载隧道。HTTPS 使用设备的 UTC 时间。网络时间服务不可用时，可通过板载时钟或手动设置的时间完成校验。下载完成后核对文件长度、项目、芯片修订版、ESP 镜像内置 SHA-256，以及 GitHub 附件提供的 SHA-256（有此字段时）或 USB 发送端摘要。安装前会再次校验。哈希用于检测损坏，当前没有使用专属签名密钥认证发布者，只应选择信任的仓库和文件。

确认后写入备用分区。新应用启动约 10 秒后检查显示、触控、存储和无线模块初始化状态。30 秒内自检未通过会请求回退。新应用尚未确认就崩溃或重启时，引导程序可回到上一个可用镜像。自检不要求能连上具体服务器。更换分区布局或引导程序需要重新首刷。

可查阅 [GitHub Releases 列表接口](https://docs.github.com/en/rest/releases/releases#list-releases)、[附件元数据](https://docs.github.com/en/rest/releases/assets#get-a-release-asset) 和 [ESP-IDF ESP32-P4 OTA 说明](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32p4/api-reference/system/ota.html)。
