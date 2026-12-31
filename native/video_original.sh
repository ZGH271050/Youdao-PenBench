#!/bin/sh
# 单次解码，音视频 FIFO 分流；视频写后台缓冲后由 fbstream 做 FBIOPAN_DISPLAY 切换。
# 用法: sh /userdisk/play_fb.sh <视频文件> [起始秒] [倍速]
# 进度: ffmpeg 的 -progress 写到 /tmp/playfb.progress（追加写，应用只读最后一条），
#       停止时由 stop_fb.sh 删除它。
# 节拍: 不再用 ffmpeg -re（它会锁死 1x 读速，无法倍速）。改为两个消费者各自按墙钟节拍：
#       - fbstream --fps (20*倍速)：输出视频是 20fps CFR（内容时间轴），按 20*倍速 帧/秒上屏 → 内容按倍速推进
#       - aplay：ALSA 48k 实时消费；音频经 atempo=倍速 后样本数 = 内容秒*48000/倍速 → 内容按倍速推进
#       两者都实时消费 → 反向阻塞 ffmpeg，整条流水线自然按倍速走；进度 out_time 仍是内容时间。

FILE="$1"
SS="${2:-0}"
SPEED="${3:-1}"
case "$SPEED" in
    0.5)  FPS=10;;
    0.75) FPS=15;;
    1)    FPS=20;;
    1.25) FPS=25;;
    1.5)  FPS=30;;
    2)    FPS=40;;
    *)    SPEED=1; FPS=20;;
esac
LOG=/tmp/playfb.log
PROG=/tmp/playfb.progress
VFIFO=/tmp/playfb-video.fifo
AFIFO=/tmp/playfb-audio.fifo
VF="transpose=2,scale=172:560:force_original_aspect_ratio=decrease,pad=172:560:(ow-iw)/2:(oh-ih)/2,setsar=1"

[ -f "$FILE" ] || { echo "no file" > "$LOG"; exit 1; }
[ -x /userdisk/fbstream ] || { echo "fbstream missing" > "$LOG"; exit 1; }

# 静默清理上一次的流水线（不加 -w：此时绝不能往输入设备写轻点，否则会把刚落地的应用点成暂停）
sh /userdisk/stop_fb.sh >/dev/null 2>&1
rm -f "$VFIFO" "$AFIFO" "$PROG"
mkfifo "$VFIFO" || exit 1
: > "$LOG"

HAS_AUDIO=$(ffprobe -v error -select_streams a:0 -show_entries stream=index -of csv=p=0 "$FILE" 2>/dev/null | head -n 1)
if [ -n "$HAS_AUDIO" ]; then
    mkfifo "$AFIFO" || exit 1
    # 若 SoundPlayer 正占着播放 PCM，先等它自然结束（最多 1.5s）再 STOP：
    # 冻结在“占设备”状态会让 aplay 打不开 hw:2,0 直接退出 → 音频 FIFO 写端 Broken pipe
    SPIDS=" $(pidof SoundPlayer 2>/dev/null) "
    i=0
    while [ $i -lt 15 ]; do
        ST=$(cat /proc/asound/card2/pcm0p/sub0/status 2>/dev/null)
        case "$ST" in
            *RUNNING*|*PREPARED*|*SETUP*)
                OP=$(echo "$ST" | sed -n 's/.*owner_pid[^0-9]*\([0-9]*\).*/\1/p' | head -n 1)
                case "$SPIDS" in
                    *" $OP "*) sleep 0.1; i=$((i+1)); continue;;
                esac
                ;;
        esac
        break
    done
    kill -STOP $(pidof SoundPlayer) 2>/dev/null
    amixer -c 2 cset numid=4 1 >/dev/null 2>&1
    amixer -c 2 cset numid=1 1,1 >/dev/null 2>&1
    amixer -c 2 cset numid=3 0,0 >/dev/null 2>&1
    aplay -D hw:2,0 -f S16_LE -c 2 -r 48000 --period-size=2400 --buffer-size=9600 -q < "$AFIFO" 2>>"$LOG" &
    APID=$!
fi

/userdisk/fbstream --fps "$FPS" < "$VFIFO" 2>>"$LOG" &
VPID=$!

if [ -n "$HAS_AUDIO" ]; then
    if [ "$SPEED" = "1" ]; then
        ffmpeg -hide_banner -nostats -loglevel warning -stats_period 1 -progress "$PROG" \
            -y -threads 1 -ss "$SS" -i "$FILE" \
            -map 0:v:0 -filter_threads 1 -vf "$VF" -r 20 -pix_fmt bgra -f rawvideo "$VFIFO" \
            -map 0:a:0 -ac 2 -ar 48000 -f s16le "$AFIFO" 2>>"$LOG" &
    else
        ffmpeg -hide_banner -nostats -loglevel warning -stats_period 1 -progress "$PROG" \
            -y -threads 1 -ss "$SS" -i "$FILE" \
            -map 0:v:0 -filter_threads 1 -vf "$VF" -r 20 -pix_fmt bgra -f rawvideo "$VFIFO" \
            -map 0:a:0 -af "atempo=$SPEED" -ac 2 -ar 48000 -f s16le "$AFIFO" 2>>"$LOG" &
    fi
else
    # 无音轨：只有 fbstream 在按 --fps 节拍送显，同样按倍速推进
    ffmpeg -hide_banner -nostats -loglevel warning -stats_period 1 -progress "$PROG" \
        -y -threads 1 -ss "$SS" -i "$FILE" \
        -map 0:v:0 -filter_threads 1 -vf "$VF" -r 20 -pix_fmt bgra -f rawvideo "$VFIFO" 2>>"$LOG" &
fi
FPID=$!
wait "$FPID"
RC=$?

# 收尾：先停音频读端，再删 fifo，最后恢复系统音频状态
kill "$APID" 2>/dev/null
wait "$APID" 2>/dev/null
rm -f "$AFIFO" "$VFIFO"
kill "$VPID" 2>/dev/null
wait "$VPID" 2>/dev/null
kill -CONT $(pidof SoundPlayer) 2>/dev/null
amixer -c 2 cset numid=4 0 >/dev/null 2>&1
amixer -c 2 cset numid=1 0,0 >/dev/null 2>&1
# 不复位 pan：合成器会自己把应用 UI 画回来（见 stop_fb.sh 注释）
echo "done rc=$RC speed=$SPEED $(date '+%H:%M:%S')" >> "$LOG"
exit "$RC"
