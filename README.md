# 有道词典笔极速跑分 · PenBench 1.7.0

> [!WARNING]
> **实验性调压功能可能损坏硬件。** DCDC2 可能与其他器件共用，CV1826 的安全电压上限尚未确认。高频或加压可能造成死机、重启、数据丢失或永久损坏。请先备份重要内容，日常跑分建议关闭两个超频开关。
>
> **退出应用不会停止全程超频，也不会撤销加压。没有 60 秒自动停止。** 更新、卸载或回退前，关闭全程和动态超频及视频加速，在选频页右上角核对当前值已恢复为 **1.000 GHz / 0.900 V**。如果无法恢复，请停止测试并重启设备。

[下载 1.7.0 AMR](https://github.com/ZGH271050/Youdao-PenBench/releases/download/v1.7.0/PenBench-1.7.0.amr) · [安装包和离线图解](https://github.com/ZGH271050/Youdao-PenBench/releases/download/v1.7.0/PenBench-1.7.0.zip) · [本版源码](https://github.com/ZGH271050/Youdao-PenBench/archive/refs/tags/v1.7.0.zip) · [保留原厂电压的 1.6.3](https://github.com/ZGH271050/Youdao-PenBench/releases/tag/v1.6.3)

面向有道词典笔 S6 Pro 的性能测试小程序，支持 CPU、内存、软件绘图跑分和 CPU 持续压测。两个版本使用同一应用编号。只需跑分或不希望使用调压功能时，可选 1.6.3。旧版仍有超频风险。

![测试机首页，两个超频开关均关闭](shots/restored170.png)

## 选频和调压

| 项目 | 1.7.0 的行为 |
| --- | --- |
| 全程选频 | 共 16 档，低频保留 1.050、1.100、1.150、1.200 GHz，之后每档增加 25 MHz，最高 1.500 GHz |
| DCDC2 | 0.900 至 0.950 V 共六档，每档相差 10 mV。选择高频不会自动加压 |
| 默认目标 | 1.200 GHz / 0.900 V。两个开关关闭时保持原频原压 |
| 动态模式 | 目标固定为 1.200 GHz，使用原压，不采用全程模式的调压设置 |

从首页进入「选频」，点「电压」查看六档设置。右上角显示当前频率和调压器设定值，无法反映 CPU 引脚的瞬时电压。全程模式关闭时，「保存设置」只记录目标。高于 1.200 GHz 或任何加压组合都需要额外确认，加压按钮延迟亮起。

![全程选频](shots/selector170.png)
![DCDC2 六档选择](shots/voltage170.png)

**恢复原频原压**　先关闭全程模式并核对当前值，再用「重置频率电压」和「保存设置」恢复默认目标。「恢复原压」只修改待选电压。不要仅凭按钮上的目标值判断是否已恢复。

## 实测范围与保护限制

- 测试机原压尝试 1.400 和 1.425 GHz 时曾重启。独立试验中 1.500 GHz / 0.950 V 仅完成过一次约 60 秒计算，未验证长期稳定性、耐久性或其他设备。该组合不作为推荐设置。
- 开发版实机界面验收覆盖选择、保存和取消，在确认页点了取消。公开版重新编译后，在一支 S6 Pro 上通过只读识别、7 项反向检查、96 种频压组合的模拟逻辑测试及 370 个模拟供电故障测试。本次没有用公开包实际升频或加压。
- CPU 达到 75°C、电池达到 45°C、测温失效或供电异常时，程序尝试恢复。上述温度是软件退出阈值，无法保证硬件安全。整机锁死时恢复程序可能无法运行。低电量下可能提前关机。

![开发版确认页示例，实机验收选择了取消](shots/confirm170.png)


## 安装与首次测试

本版用于支持第三方 AMR 小程序的 S6 Pro。使用已有的小程序安装工具打开 AMR 即可。下载 ZIP 的用户先解压，里面的 HTML 选频指南可以离线阅读。如果设备已启用 ADB 并允许使用 miniapp_cli，也可在安装包所在目录执行以下命令。

```sh
adb push PenBench-1.7.0.amr /userdisk/PenBench-1.7.0.amr
adb shell miniapp_cli install /userdisk/PenBench-1.7.0.amr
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

## 设备兼容性

不同序列号的设备使用同一份 AMR，无需填写序列号或重新编译。程序在访问时钟寄存器前逐项核对以下信息。读取失败或有任何一项不同，程序都会拒绝调频。

| 检查项 | 已验证的 S6 Pro |
| --- | --- |
| 设备树型号 | Cvitek Cv1826 for Youdao PineApple V0 version |
| 芯片兼容标识 | cvitek,cv182x |
| 时钟控制器 | cvitek,cv182x-clk |
| 内核 | 4.19.164-tag--g4584812ba2ce-dirty，2026-01-20 20:10:25 CST 构建，完整版本字符串必须一致 |

程序还会检查运行权限和时钟状态。出现「设备不匹配」时，请保持原频。其他内核、硬件批次和同系列型号尚未验证。即使通过校验，不同芯片的高频稳定性也可能不同。调压还要求 AXP2101 的 DCDC2 通道、内核调压接口、占用状态和初始电压通过检查。

[查看机型判断源码](native/identity.h) · [原压版 1.6.3](https://github.com/ZGH271050/Youdao-PenBench/releases/tag/v1.6.3)

## 从源码构建

[浏览本版源码](https://github.com/ZGH271050/Youdao-PenBench/tree/v1.7.0)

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

第一条构建命令生成 `out/PenBench.amr`，检查清单、资源哈希、QuickJS 字节码、ARM ABI、型号标识和频率档位。第二条生成模拟供电故障测试程序 `build/rail_mock`、独立测试程序 `build/probe` 和只读机型检测程序 `build/identity`，不会自动连接设备。将 identity 单独放到笔上运行可检查兼容性，不会执行调频。

构建校验通过后运行 `python tools/bundle.py`，可生成带版本号的 AMR 和附离线选频指南的 ZIP。

## 发布文件校验

| 文件 | SHA-256 |
| --- | --- |
| PenBench-1.7.0.amr | `5b949d2bd0b533daccf016a2883ffbe9aba85c2e9ba33d14f9811a5a4f8b9414` |
| PenBench-1.7.0.zip | `f468fd576f6e103996fd891f80c41577f9dc19bc98defabf0c621dcbeb669d30` |

