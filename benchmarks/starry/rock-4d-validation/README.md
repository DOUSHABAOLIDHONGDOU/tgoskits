# ROCK 4D 实板验收记录

2026-12-13 在 RK3576 上分阶段完成下列九项验证。仓库从 `62ecd8516` 起集成修复，最后一组实测使用 `50662e1c6`。各项用的是当时的相应内核，下面的离线复核读取当时的记录。2026-12-14 重新编译了测试工具，未把历史记录当作一次全量重跑。

[课程作业总览](SUBMISSION.md)汇总任务 1 至 11，并附任务 5 的实车录像、下层 USB 口与 ESP32-C3 直连记录及任务 9 的硬件解码对照。

| 编号 | 结果 | 复核材料 |
| --- | --- | --- |
| 1 | GNU tar 1.34 在可写 ext4 解包返回 0，外层 0750、内层 0700。此前返回 2，内层未创建。 | [权限和系统调用](abi/receipts.txt) |
| 2 | SO_LINGER 支持读取、设置、继承和复位关闭。真实 ROS 2 Humble CLI 两组共四轮启动、发现节点、停止均通过。 | [探针](abi/receipts.txt) · [CLI](abi/daemon-check.sh) |
| 3 | host 和 macvlan 各 4 组，24/24 次响应与请求编号对应。两次冷启动通过。此前其他板上的超时未在这块板上复现。 | [调用明细](task3/calls.csv) · [汇总](task3/verify.txt) |
| 4 | `/dev/shm` 开机即 1777。UID 65534 的两个进程在 SHM 和 UDP 两种配置下各校验 8/8 帧，受限目录互删测试通过。 | [每帧与回环计数](abi/receipts.txt) |
| 6 | 同一次开机，退出后重开两次、物理拔插两次，5 个不同进程均获得新的可解码首帧。 | [首帧时间和摘要](task6/first-frames.csv) |
| 7 | 两轮并发共 1,680/1,680 帧与两套单跑基线逐字节一致，用户态重叠，驱动提交串行。 | [程序、用户态及内核时间戳](task7/) |
| 8 | 两批各四轮低高低切换共 240/240 帧一致。拒绝 750 MHz 后档位不变，后续推理通过。另有 840 帧并发回归。 | [寄存器及电压读回](task8/transitions.txt) · [逐帧记录](task8/) |
| 10 | 板载 GMAC 重新协商至 1000 Mbps 全双工。双向各 256 个 1024 字节 UDP 包，无丢失、重复或损坏。 | [链路与收发](task10/receipts.txt) |
| 11 | Suyin 1e45:8022 直插 USB 3.0 组上层，获取 640×480 MJPEG。两次开流至首帧 74、46 ms，换景变化 67.25%。 | [摘要及 Linux 对照](task11/verify.txt) · [采集程序](task11/snap.c) |

## 离线复核

从仓库根目录执行，使用 Python 3 标准库。此命令不打开串口、相机、网卡或 NPU。

```sh
python3 benchmarks/starry/rock-4d-validation/verify.py
```

脚本检查已归档的请求、时间戳、状态、换景比例和输出比对标记。串口日志只节选验收行并去除控制字符。没有发布相机照片、模型、运行库或系统镜像。没有原图时无法从摘要重算变化比例，没有模型输出时也无法重做逐字节比较。`checks/mke2fs.conf` 是此前主机扩容回归所用的 ext4 配置，测试环境还需要 sfdisk 与 e2fsprogs。

## 内核改动索引

| 任务 | 相关提交 | 范围 |
| --- | --- | --- |
| 1、4 | `5ed145515`、`5129a8d14`、`7fe52bb4a` | 路径解析、固定文件描述符的权限修改、独占创建、tmpfs 根权限 |
| 2 | `7624c260d`、`38ee246b5`、`d396a1694` | TCP linger、未 accept 的连接清理、关闭前发送 XML-RPC 响应 |
| 3 | `3c558253c` | 在集成版本上进行跨机环境对照，无单独内核补丁 |
| 6 | `13d812587` | USB 端口状态、旧端点与再次枚举 |
| 7、8 | `c3b16d2ab`、`50662e1c6` | 共享设备顺序提交、RK3576 NPU 共享供电与负载调节 |
| 10、11 | `0e446866d`、`31021bd0e` | 分别集成队友 PR #9、PR #8 后在本板验证 |

## 实板复跑

以下从本目录出发，主机编译产物需传到板端。主机交叉工具链、板端动态加载器及资源路径按实验环境列出。使用独立测试目录，避免覆盖已有基线。涉及修改网卡状态、清理 ROS 守护进程的步骤只在独立测试环境执行。

### 1、2、4　文件系统和 ROS 2

主机生成测试归档，板端在一个新的可写 ext4 目录用 GNU tar 1.34 解包。另可编译 [补充 ABI 用例](abi/extra-abi.c) 和 [调用跟踪库](abi/tar-trace.c)。

```sh
# Host
mkdir -p outer/inner
chmod 0750 outer
chmod 0700 outer/inner
tar -cf modes.tar outer
aarch64-linux-gnu-gcc -O2 -Wall -Wextra -Werror abi/extra-abi.c -o extra-abi
aarch64-linux-gnu-gcc -O2 -fPIC -shared abi/tar-trace.c -ldl -o tar-trace.so

# ROCK 4D, in an empty directory
tar --version
tar -xpf modes.tar
stat -c '%a %n' outer outer/inner /dev/shm
```

CLI 环境为 `/root/r4check/humble` 下的 Python 3.10、ROS 2 Humble 和 Fast DDS。把 [环境文件](abi/ros-env.sh) 放到该目录，在没有旧 daemon 的独立域里运行 `sh daemon-check.sh` 两遍。仓库的 [TCP 用例](../../../test-suit/starryos/qemu/system/bugfix-tcp-half-close-shutdown/src/main.c) 覆盖选项和关闭语义。

共享内存实验使用原卡 `/opt/ros2-loopback` 的 image-run 和 XML，在角色入口加印 UID。以 nobody 运行 `image-run /opt/ros2-loopback/shm-image.xml 52`，再换成 `udp-loopback.xml` 和域 53。两次各传 8 帧，每帧 230400 字节。对照 `/proc/net/dev` 中 lo 的收发字节增量，纯 SHM 为 0，UDP 每向 1,908,388。`/proc/net/snmp` 的 UDP 行未变化，不能单凭该行区分。

### 10、3　直连网口和跨机服务

采用独立以太网，PC 和板端分别为 `169.254.63.129/16` 与 `169.254.63.130/16`。主机编译 `aarch64-linux-gnu-gcc -O2 task10/udp-r4.c -o udp-r4`。先在板端运行 `./udp-r4 169.254.63.130 169.254.63.129`，看到 `R4_UDP_READY` 后 5 秒内在 PC 运行 `python3 task10/udp-pc.py`。两端都检查结果。另看物理拔插前后的驱动 link down 和 link up 行。

运行 `python3 task3/make-profiles.py` 生成两端共 8 个 XML。板端把服务端程序、脚本和 XML 放在 `/root/r4check/t3`。分别把下列示例中的 peers 改为 auto、bound、peers、autopeer，Linux 客户端分 host 和 macvlan 两组。auto 使用默认发现，bound 限定网卡，autopeer 指定初始对端，peers 同时限定网卡与初始对端。

```sh
# Board
sh /root/r4check/t3/serve.sh peers

# Linux client with the corresponding DDS interface, after SERVER_READY
export RMW_IMPLEMENTATION=rmw_fastrtps_cpp ROS_DOMAIN_ID=49 ROS_LOCALHOST_ONLY=0
export FASTRTPS_DEFAULT_PROFILES_FILE="$PWD/pc-peers.xml"
export FASTDDS_DEFAULT_PROFILES_FILE="$PWD/pc-peers.xml"
python3 -u probe.py client 0
```

当时使用 WSL2 Linux OCI 容器，经独立虚拟网卡和 UDP 转发连接物理网段。复跑应先确认 Linux 能通过 XML 里的地址双向收包。冷启动分别记录 3/3、158/158。中断实验将 Linux 专用接口 r4dds 停用后恢复，原进程保持运行，恢复后 0.843 秒收到首个响应，后续 28/28 成功。另有 3 次超时发生在中断期间。物理拔线证据属于任务 10，任务 3 的恢复数据只覆盖这次逻辑断网。

### 11、6　UVC 采集和恢复

主机用 `bash task11/build.sh arm64`，依赖 aarch64-linux-musl-gcc、libusb1-sys 0.7.0 和 norm-uvc-src 0.3.0-nc 的源码。可用 US、UV 指定两个 crate 根目录。将产物传到板端并命名为 snap。执行 `./snap 1e45 8022 640 480 30 sample.jpg`，每次换文件名，确认进程退出再换景。Linux 对照可用 `gcc -O2 task11/v4l2.c -o v4l2`。

桌面与白纸交替，重开两次，再退出后物理拔插两次。记录 USB 地址 002 → 003 → 004。相邻画面的变化比例按 RGB 三通道平均绝对差大于 20 的像素数计算。第二次拔出期间出现一次恢复探测告警，最终重新枚举并得到新画面。未测试持续推流中途强拔。表中 297 ms 是工具观察到重新出现至收到首帧通知的间隔，包含进程启动和串口通知。

### 7、8　NPU 并发和调档

使用本板 RKNN 2.3.2，编译时提供匹配的 `rknn_api.h`。A 使用原卡 `/opt/rk3576-npu-demo` 下的测试模型、input.ppm 和 librknnrt.so。B 使用 [RK3576 MobileNet V1](https://github.com/airockchip/rknn-toolkit2/blob/42aa1d426c0a9e0869b6374edba009f7208a1926/rknpu2/examples/rknn_api_demo/model/RK3576/mobilenet_v1.rknn)，在工作目录命名为 mobile.rknn。A 与 B 每帧核对 3,588,000 和 2,002 字节。

```sh
# Host
aarch64-linux-gnu-gcc -O2 -Wall -Wextra -Werror -std=gnu11 -rdynamic \
  -I"$RKNN_INCLUDE" task7/bench.c -ldl -o bench
aarch64-linux-gnu-gcc -O2 task8/opp.c -o opp
aarch64-linux-gnu-gcc -O2 task8/guard.c -o guard

# Board, new working directory containing bench, mobile.rknn and opp
export LD_LIBRARY_PATH=/opt/rk3576-npu-demo:/opt/ros2-loopback/lib
./bench A 1 1 refa - 0 1
./bench B 2 1 refb - 0 1
./bench A 1 40 newsa - 0 0 > newsa.txt
./bench B 2 800 newtb - 0 0 > newtb.txt
for name in dual confirm; do
    ./bench A 1 40 "${name}a" "${name}b" 0 0 > "${name}a.txt" &
    a=$!
    ./bench B 2 800 "${name}b" "${name}a" 0 0 > "${name}b.txt" &
    b=$!
    wait "$a" && wait "$b" || exit 1
done
```

命令假定板端可直接运行交叉编译的程序，原实验用 `/opt/ros2-loopback/lib/ld-linux-aarch64.so.1 --library-path /opt/rk3576-npu-demo:/opt/ros2-loopback/lib` 显式加载。两轮均关闭重试。R 行依次为迭代号、输入开始、运行开始、运行结束、获取输出结束、输出字节数和是否一致。时间单位为 ns，负迭代为预热。用户态运行重叠 1064.825 和 1073.880 ms。内核串口有丢行，测量段分别保留 1832/3600、1836/3600 个提交窗口，复核仅覆盖保留的窗口。未验证两个核心同时执行不同模型。

仅在支持该策略的 ROCK 4D 上使用 opp。先用 `./opp get` 记录固定 800 MHz / 800 mV，运行 `./bench A 1 30 base - 0 0`。执行 `./opp start` 后等待空闲降至 700 MHz / 775 mV。每轮用不同标签运行 30 帧，同时记录执行前、执行中、空闲后的 `./opp get` 与内核日志。升档先升压，降档先降频。三轮后在空闲时执行 `./opp invalid`，确认返回 -22 且两次读数一致，再跑 recovery。两批实测各四轮。`guard` 是权限探针，会在自身进程内降低 UID。上述档位以本板实际供电和驱动校验为前提。
