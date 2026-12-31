# 视频与测量模块

- `fbstream.c` 将视频帧转换为帧缓冲区使用的像素格式。由 build.ps1 交叉编译，再由 tools/video_assets.py 打包。
- `measure.h` 为离线处理程序提供测量逻辑，复用 native/clock_hw.h 的时钟定义。

这两个文件都参与 AMR 构建。视频播放器适配依赖特定版本的启动脚本，机型匹配不代表播放器一定兼容。
