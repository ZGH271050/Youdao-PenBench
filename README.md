# 有道词典笔极速跑分 · PenBench 1.6.2

面向有道词典笔 S6 Pro 的性能测试小程序。可以单独测 CPU、内存和软件绘图，也可以持续压测 CPU，观察负载下的表现。

[下载安装包](https://github.com/ZGH271050/Youdao-PenBench/releases/download/v1.6.2/PenBench-1.6.2.amr) · [安装包和图文选频指南](https://github.com/ZGH271050/Youdao-PenBench/releases/download/v1.6.2/PenBench-1.6.2.zip) · [下载本版源码](https://github.com/ZGH271050/Youdao-PenBench/archive/refs/tags/source-v1.6.2.zip)

![极速跑分首页，六项测试全部选中，两个超频开关均关闭](shots/ready162.png)

## 安装与首次测试

本版用于支持第三方 AMR 小程序的 S6 Pro。使用已有的小程序安装工具打开 AMR 即可。下载 ZIP 的用户先解压，里面的 HTML 选频指南可以离线阅读。如果设备已启用 ADB 并允许使用 miniapp_cli，也可在安装包所在目录执行以下命令。

```sh
adb push PenBench-1.6.2.amr /userdisk/PenBench-1.6.2.amr
adb shell miniapp_cli install /userdisk/PenBench-1.6.2.amr
```

1. 打开「极速跑分」，保持两个超频开关关闭，先测原频表现。
2. 点「开始测试」运行全部六项，或点「仅测 CPU」缩短测试时间。
3. 点成绩查看五次采样、中位数和最佳值。对比两次成绩时，尽量保持起始温度、供电和后台任务一致。

| 类别 | 测试项目 | 如何理解结果 |
| --- | --- | --- |
| CPU | 整数加法、浮点乘加 | 分别观察整数运算和 NEON 浮点吞吐量 |
| 内存 | 内存复制、随机延迟 | 复制带宽越高越好，随机访问延迟越低越好 |
| 软件绘图 | 透明混合、图像缩放 | 由 CPU 处理像素，不能用来推断 GPU 性能 |

「CPU 压测」单独运行，不计入快速跑分。按下笔头或页面切到后台会暂停压测，回到前台后手动继续。

## 原压版的选频限制

1.6.2 保持原厂电压，提供 1.025 至 1.400 GHz 共 16 档，每档间隔 25 MHz。默认目标为 1.200 GHz。开关关闭时，保存频率只记录目标。此版不含 1.500 GHz 档位和电压调节。

![选频页，当前为 1.000 GHz，待选目标为 1.200 GHz](shots/selector162.png)

> **实机曾在 1.400 GHz 持续负载下自行重启。** 高频可能导致死机、重启和数据丢失。请先保存重要内容，日常使用建议保持原频。更新或卸载前请先关闭超频和视频加速。

调频程序核对设备序列号、内核构建和时钟控制器。发行包只匹配开发时验证的那支笔，其他同型号设备也可能无法开启超频。温度保护无法保证整机锁死后仍能执行。

## 从源码构建

源码位于本仓库的 main 分支和 [source-v1.6.2](https://github.com/ZGH271050/Youdao-PenBench/tree/source-v1.6.2) 标签。原发行标签 v1.6.2 创建于源码上传之前，下载源码请使用上方专用链接。

- `native/` 包含测试内核、界面绘制、时钟守护及离线处理模块。
- `ui/` 包含小程序入口、应用信息和图标。
- `perflab/` 和 `tools/` 包含视频输出、测量、字形生成和打包工具。
- `test/` 包含 AMR 校验脚本和 ARM 测试程序源码。

在 Windows 上准备 Node.js、Python 3.12、Pillow、pyelftools 和 Noto Sans SC 可变字体。可用环境变量 PEN_FONT 指定字体路径。另需自行提供已安装依赖的 video_probe 工具链，包含 tools/zig/ziglang/zig.exe、miniapp-template 下的 aiot-vue-cli、jsapi/iot-miniapp-sdk 和 node_modules。仓库未附带第三方 SDK。

```powershell
python -m pip install Pillow pyelftools
$env:PEN_VIDEO_PROBE = 'C:\dev\video_probe'
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Test
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Probe
```

第一条构建命令生成 `out/PenBench.amr`，检查清单、资源哈希、QuickJS 字节码和 ARM ABI。第二条仅编译独立测试程序 `build/probe`，不会连接设备。

公开源码将原先写死的设备标识改为构建时读取 PEN_SERIAL。默认使用不匹配真实设备的占位值，调频保持禁用。设备标识会编入二进制，不能作为秘密保存。使用原设备配置复编时，解包后的六个文件与下方发布包逐一比对一致，封装时间等元数据可能改变整个 AMR 的哈希。

## 发布文件校验

| 文件 | SHA-256 |
| --- | --- |
| PenBench-1.6.2.amr | `369278f3115906014e85f46d6c9a42af3b12415d304b0b940094a92ea6b4bbd1` |
| PenBench-1.6.2.zip | `efb97052e508deca983cc37f23a41161162ac7f740f00e9fd80ff248b54c746b` |
