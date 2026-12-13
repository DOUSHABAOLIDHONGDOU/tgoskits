# ROCK 4D 的 VDPU383 H.264 验证

**开发中，像素验收未通过。** 2026-12-14 的 RK3576 内存试启动记录了 12 次完成，12 帧的 NV12 摘要均与软件不同。不能将完成次数当作正确解码次数，不能据此宣称加速。默认构建不包含这个自测。

## 这次实测

| 项目 | 结果 |
| --- | --- |
| 片源 | 49,353 字节，SHA-256 为 `034eac00768d74ff37d34cd5bf28628972b86b98dcf5a36564eb3364c9e7b5f2` |
| [板端软件路径](results/software.txt) | OpenH264 2.6.0，12 帧，NV12 共 1,105,920 字节。主机 FFmpeg 7.1.6、ARM64 交叉运行及板上输出一致。 |
| [板端硬件路径](results/hardware.txt) | VDPU383 链路基址 `0x27b00000`，两个 MMU 状态均为 `0x18`。帧 0 至 11 各一次 `irq=0x1`，哈希一致 0/12。 |
| CPU 与计时 | 软件墙钟 15.243 ms、进程 CPU 15.257 ms。硬件同步调用合计 20.117 ms。旧镜像没有采集硬解线程 CPU 时间，暂不能对比两条路径的 CPU 占用。 |
| 启动 | 试验镜像 SHA-256 为 `8f9bab2b2a30d3c40f89d61c5dc05278d822f930b40a0941accdf4b12d25c3e4`。热重启后 U-Boot 读分区表全 FF，改为串口上传到内存，验证内核、设备树和入口的 CRC32 后启动。未改默认启动文件。 |

硬件日志保留了两项异常。设备树的 assigned-clocks 请求 0x144 设置频率时返回 InvalidArg，驱动随后开门控并完成提交，未核实实际运行频率。第 12 帧日志之后，系统无法准备 SD 根分区并停机。两项异常与像素不一致的因果关系均未确定。原日志只有每帧摘要，无法推算具体像素或误差分布。

在仓库根目录可直接审计现有结果。此处特意复现失败，第二个参数 `-` 表示只读已存的软件哈希。使用实际软件像素重算时，结果与该命令相同。

```sh
B=benchmarks/starry/rock-4d-vdpu383
python3 "$B/compare.py" drivers/ax-driver/src/vdpu383/clip.h264 - \
    "$B/results/software.txt" "$B/results/hardware.txt"
# Expected exit 1 with completed=12 equal=0 and FAIL pixel mismatch
```

使用 FFmpeg 独立复核参考像素时，在另一个空目录里使用同一份输入。完整 NV12 的 SHA-256 应为 `7cb688c102a9a1de98e8591e2711559fe5a1be600fcd3b4d350d4af77ff0311d`。

```sh
ffmpeg -v error -i clip.h264 -pix_fmt nv12 -f rawvideo ff.nv12
sha256sum ff.nv12
cmp ff.nv12 sw.nv12
```

## 输入与验收

本例在 ChenlongOS 上用同一段本地 H.264 文件对照 OpenH264 和 VDPU383。片源为本目录脚本生成的 12 张不同图案，每帧 320 × 192，24 帧每秒，逐行、8 位、4:2:0、Baseline、单切片 IDR。输出统一为紧密排列的 NV12，每帧 92,160 字节。验收时逐帧检查显示顺序、字节数和 SHA-256，并核对完成数与错误状态。

## 设计与边界

现有 JPEG 驱动使用不同的寄存器和参数表。直接复用其 MPP 命令白名单无法解码 H.264。软件路径用于建立参考，用户态直写物理寄存器会暴露 DMA 地址。此处选用可选的内核自测，保留现有 JPEG 和默认启动配置。暂不提供通用的用户态 MPP H.264 ABI，也不支持 CABAC、隔行或依赖参考帧的码流。

板级适配从设备树解析设备窗口、时钟、复位和电源域。自测独占解码器。可移植驱动解析参数集和 IDR、建立寄存器与连续 DMA 工作区，在有限时间内轮询本次状态。只在独立完成位有效且无错误时交付一帧。异常后隔离设备和仍可能被访问的缓冲区，禁止重用。重新冷启动原镜像可撤销本次试验。自测配置在板级适配层读取调度器的计时。普通内核与可移植解码器核心均无需这项依赖。

寄存器和参数包参考 [Linux VDPU383 H.264 驱动](https://github.com/torvalds/linux/blob/master/drivers/media/platform/rockchip/rkvdec/rkvdec-vdpu383-h264.c)、[寄存器定义](https://github.com/torvalds/linux/blob/master/drivers/media/platform/rockchip/rkvdec/rkvdec-vdpu383-regs.h)、[Rockchip MPP HAL](https://github.com/rockchip-linux/mpp/blob/develop/mpp/hal/rkdec/h264d/hal_h264d_vdpu383.c) 及 [BSP 时钟定义](https://github.com/rockchip-linux/kernel/blob/develop-6.1/drivers/clk/rockchip/clk-rk3576.c)。本板沿用厂商设备树的时钟编号，主线编号不同。

## 复跑软件基线

Linux 主机安装 x264、Python 3 和 AArch64 交叉编译器。在仓库根目录执行以下命令。仓库中固定了实际送入硬件的 [Annex B 文件](../../../drivers/ax-driver/src/vdpu383/clip.h264)，换用其他版本 x264 可能产生不同字节。两条解码路径务必使用同一份输入。

```sh
set -eu
B="$PWD/benchmarks/starry/rock-4d-vdpu383"
H="$PWD/drivers/ax-driver/src/vdpu383/clip.h264"
D=$(mktemp -d)
cd "$D"
cp "$H" clip.h264
echo '034eac00768d74ff37d34cd5bf28628972b86b98dcf5a36564eb3364c9e7b5f2  clip.h264' | sha256sum -c -
# Optional regeneration in a separate directory.
mkdir regen
(cd regen && python3 "$B/make_clip.py")
cmp clip.h264 regen/clip.h264
deb=libopenh264-dev_2.6.0+dfsg-2_arm64.deb
curl -fLO "https://deb.debian.org/debian/pool/main/o/openh264/$deb"
echo "6adcd1be26c5accec68671f6cefb0c923d421351aec41feff4a8dfd1340cd8bd  $deb" | sha256sum -c -
dpkg-deb -x "$deb" arm64
aarch64-linux-gnu-g++ -static -O2 -Wall -Wextra -Werror -Iarm64/usr/include \
    "$B/software.cpp" arm64/usr/lib/aarch64-linux-gnu/libopenh264.a -pthread -s -o software
```

将 `software` 和 `clip.h264` 传入板端临时目录，在该目录中执行以下命令。保留输出文件，重启前将 `sw.log` 和 `sw.nv12` 取回主机。

```sh
set -e
chmod +x software
./software clip.h264 sw.nv12 > sw.log
sha256sum sw.nv12 clip.h264 >> sw.log
i=0
while [ "$i" -lt 12 ]; do
    printf 'SW_HASH %s ' "$i" >> sw.log
    dd if=sw.nv12 bs=92160 skip="$i" count=1 2>/dev/null | sha256sum >> sw.log
    i=$((i+1))
done
cat sw.log
```

## 复跑硬件解码

仓库根目录下使用开发环境的工具链构建。自测片段通过 `include_bytes!` 嵌入，修改片源后需重建。

```sh
cargo xtask starry build --preset rock-4d -c benchmarks/starry/rock-4d-vdpu383/build.toml
sha256sum target/aarch64-unknown-none-softfloat/release/starryos.bin
```

在 ROCK 4D 上试启动该镜像，设备树须启用 `rockchip,rkv-decoder-rk3576`。从复位前开始将 1500000 8N1 控制台录为 `hw.log`。驱动在 PostKernel 阶段自动执行一次，不需要摄像头、网络或用户态命令。建议保留原卡启动项，使用经过校验的内存试启动。把同一次运行的日志交给以下脚本，多个启动拼接、异常状态、乱序、缺帧、像素不一致均应失败。

```sh
python3 benchmarks/starry/rock-4d-vdpu383/compare.py \
    drivers/ax-driver/src/vdpu383/clip.h264 sw.nv12 sw.log hw.log
```

### 如何读 CPU 记录

软件解码将 I420 转为 NV12，硬件路径将 DMA 区复制到同格式的输出缓冲。两边的解码时间均包含转换或复制，排除文件读写、逐帧哈希和串口打印。软件记录进程 CPU 时间和单调时钟。两种时钟的读数有先后，短片的进程 CPU 时间可能略高于墙钟。

新自测镜像在同一个线程上逐帧取 [调度器快照](../../../components/ax-task/src/sched/system/task_system/thread_api.rs)。每帧用单调时钟包住两次采样和同步解码调用。`VDPU383_FRAME` 的 `ns` 是这段墙钟时间，`VDPU383_CPU` 的 `task_ns` 是线程前后两次已计入 CPU 时间的差。内核忙轮询仍然计入。若未取得活动线程快照、差值不为正或超出对应墙钟区间，驱动输出 `unavailable` 并保留像素诊断。检查脚本要求 12 份有效的 CPU 样本按帧号依次出现。旧日志仍能复核像素，缺失数据不会以墙钟代填。

`busy_percent` 表示该路径的 CPU 时间除以解码区间墙钟时间。`24fps one_core_estimate` 分别用进程和线程的 CPU 时间除以 12 帧的名义播放时长 0.5 秒，估计等帧率的单核时间占比。实板性能复测使用 `build.toml`，先检查像素一致性和启动是否正常。诊断版导出数据会改变帧间间隔，数据仅用于定位问题。

## 下一轮像素诊断

[已上板的自测版本](https://github.com/DOUSHABAOLIDHONGDOU/tgoskits/commit/c848a50b4) 只记录了摘要。新增的 `vdpu383-capture` 是单独选择的诊断配置，额外逐块打印合成片源的解码结果。它已交叉构建，尚未在实板运行。普通内核和 `build.toml` 都不输出像素。保留原卡默认内核，冷启动核对分区和备份后再从内存试启动。不要在分区表异常时向启动分区写入任何内容。

```sh
B=benchmarks/starry/rock-4d-vdpu383
cargo xtask starry build --preset rock-4d -c "$B/capture.toml"
# Boot this image and record the entire raw console to capture.log
python3 "$B/inspect_pixels.py" sw.nv12 capture.log
python3 "$B/compare.py" drivers/ax-driver/src/vdpu383/clip.h264 sw.nv12 sw.log capture.log
(cd "$B" && python3 -B -m unittest -v test_compare)
```

[诊断脚本](inspect_pixels.py) 要求每帧 720 段、每段 128 字节，帧号、偏移、总数和 SHA-256 均吻合后才比较 Y、U、V 三个分量。报告各分量不同的样本数、最大绝对差和第一个差异坐标，UV 坐标按 160×96 表示。若仅交换 U、V 即可吻合会指出该现象，仍保留原始失败判定。串口丢行或混入输出时需重新采集。该模式会增加帧间等待，不适合做性能结论。

开发检查包括相关 21 个包的标准库测试、ax-driver 的 61 项配置检查、rockchip-vdpu383 与 rockchip-soc 的 Clippy，以及 5 个离线日志测试。离线测试使用明确标注的模拟字节检查导出顺序、丢段、内容损坏、通道定位和 CPU 样本缺失、乱序、越界，并断言已发布的失败样本无法误判为通过。此前九项独立的板级验证见 [验收汇总](../rock-4d-validation/README.md)。
