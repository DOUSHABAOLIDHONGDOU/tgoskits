# ROCK 4D 课程作业与实板验证

西北工业大学 · 李文博 · 2026 年 12 月 14 日。对应 [Issue #14](https://github.com/MF-B/tgoskits/issues/14)。[个人仓库](https://github.com/DOUSHABAOLIDHONGDOU/tgoskits)的提交分支为 `feat/rock4d-final-lwb`，基线为 [MF-B/tgoskits 的 rk3576/integration](https://github.com/MF-B/tgoskits/tree/62ecd851684228c990bfbb2d05ba9d8dbf5b7cb7)。

[下载任务 5 原始录像（5 分 13.4 秒）](https://raw.githubusercontent.com/DOUSHABAOLIDHONGDOU/tgoskits/7bd623169a9881696041204c16de7081781b0b26/car_follow.mp4) · [下载同轮日志与交互时间轴](https://raw.githubusercontent.com/DOUSHABAOLIDHONGDOU/tgoskits/7bd623169a9881696041204c16de7081781b0b26/video14take2.zip) · [查看文件和校验值](https://github.com/DOUSHABAOLIDHONGDOU/tgoskits/tree/7bd623169a9881696041204c16de7081781b0b26)

## 1. 作业范围

本次提交覆盖任务 1 至 11，并单列下层 USB 口与 ESP32-C3 直连工作。平台为 ROCK 4D（RK3576）和 ChenlongOS。各项实测在对应开发阶段完成，合并后的源码另做构建与离线复核。

### 1.1 分项结果

表中链接指向各项测试数据。[九项实板复核说明](README.md)给出任务 1 至 4、6 至 8、10 和 11 的环境及复跑命令。任务 5、9 各有独立目录。

| 任务 | 结果与范围 | 证据 |
| --- | --- | --- |
| 1 · tar 目录权限 | GNU tar 1.34 在 ext4 解包从返回 2 变为 0，外、内目录依次为 0750、0700。 | [权限和系统调用](abi/receipts.txt) |
| 2 · TCP SO_LINGER | 修复 Errno 92，验证读回、继承和零等待关闭。ROS 2 daemon 启停与发现节点共通过 4 轮。 | [探针与 CLI](abi/receipts.txt) |
| 3 · 跨机服务发现 | host 和 macvlan 共 8 组配置，成功应答 24/24。另测两次冷启动和 Linux 侧接口停用后恢复。原超时在本板未复现。 | [逐次调用](task3/calls.csv) · [汇总](task3/verify.txt) |
| 4 · 共享内存 | 启动后 `/dev/shm` 为 1777。UID 65534 的进程在 SHM、UDP 各成功校验 8/8 帧。 | [共享内存与权限](abi/receipts.txt) |
| 5 · 实车跟球 | 车载相机、RKNN 推理和 ROS 2 控制连续运行 300.002 秒。前进、转向和停车见录像。 | [控制与复跑](../rock-4d-tennis-follow/README.md) · [标定和保护](../rock-4d-tennis-follow/RESULTS.md) |
| 6 · 相机恢复 | 两次退出重开、两次物理拔插，四次均由新进程取到不同画面，用时 247 至 249 毫秒。 | [首帧时间与摘要](task6/first-frames.csv) |
| 7 · NPU 多模型 | 双进程请求在用户态重叠，驱动按序提交。两轮共 1,680 帧与单跑基线一致。 | [逐帧记录](task7/) |
| 8 · NPU 调频调压 | 在 700 MHz / 775 mV 与 800 MHz / 800 mV 间切换，240 帧一致，拒绝 750 MHz，另测 840 帧并发回归。 | [档位及电压读回](task8/transitions.txt) |
| 9 · H.264 硬解码 | VDPU383、OpenH264 与 FFmpeg 的 12 帧 320 × 192 NV12 逐字节一致。 | [片源、驱动记录与 CPU 对照](../rock-4d-vdpu383/README.md) |
| 10 · 千兆网口 | 集成后复测 1000 Mbps 全双工，双向各 256 个 1,024 字节 UDP 包均通过。 | [链路与收发](task10/receipts.txt) |
| 11 · USB Host 首帧 | 集成后在上层口采集 640 × 480 MJPEG，开流至首帧分别为 74、46 毫秒。 | [换景验证](task11/verify.txt) |

### 1.2 贡献与适用范围

任务 10 的网口支持来自 qqqqcw 的 [PR #9](https://github.com/MF-B/tgoskits/pull/9)，任务 11 的 USB Host 基础支持来自 Pnofd 的 [PR #8](https://github.com/MF-B/tgoskits/pull/8)。分支保留两项原提交，本人完成集成和本板复验。任务 6 使用本分支的 `13d812587`，与另一个 [PR #11](https://github.com/MF-B/tgoskits/pull/11) 涉及相同恢复路径，合入时需要核对重叠改动。

任务 7 验证多进程结果正确性，未证明两个核心同时执行不同模型。任务 9 的自测按配置启用，只验证固定单切片 Baseline IDR 样本。按 24 fps 折算，硬件轮询与软件路径的单核 CPU 占比分别为 4.287% 和 3.040%。时钟 `0x144` 的设频请求仍返回 `InvalidArg`，本次没有测得 CPU 降幅。

## 2. 额外工程工作 · 打通 USB 3.0 组下层口与 ESP32-C3 的串口通信

上层口已接 Suyin 摄像头。小车脱离电脑行驶时，ROCK 4D 还要同时给底盘发送速度并读取应答。保留相机位置，用一根短 USB 线把下层口接到 ESP32-C3 的 Type-C 口，车上即可独立完成视觉和控制。下层口走 USB 2.0 通路，ESP32-C3 以全速枚举，本次未验证 SuperSpeed。

### 2.1 从主机枚举到协议应答

第一版在集线器下游复位后遇到 `UsbTransactionError`。提交 [e49ee2bb8](https://github.com/DOUSHABAOLIDHONGDOU/tgoskits/commit/e49ee2bb880364d6f8a814c8aa7da6152cb367a7) 适配[第二路 DWC3 与 PHY](../../../drivers/ax-driver/src/usb/dwc.rs)，并让[集线器枚举](../../../drivers/usb/usb-host/src/backend/kmod/hub/device.rs)依次完成一个端口的复位和寻址，再处理下一个端口，避免多个新设备同时使用默认地址 0。

再次打开设备时曾出现能写出请求、读不到应答的情况。[USBFS 通信代码](../rock-4d-tennis-follow/esp_cdc.h)按 `303a:1001` 和 CDC 接口描述符识别设备，领取数据接口后清除两个批量端点的暂停状态。程序不依赖固定设备号或 `/dev/ttyACM0`。状态查询发送 `0x21`，检查 `0x91` 应答、校验值和设备状态。

### 2.2 两个接口同时工作

[板端枚举与通信记录](dual-usb/receipts.txt)保留了相机 `1e45:8022`、集线器 `1a40:0101` 和底盘 `303a:1001` 的枚举行。一次打开连续 6 次查询通过，退出后重新打开 10 次也都通过。随后 6 组并行静止检查共取到 432 帧，收到 30/30 次状态应答。其中最后两组使用带超时保护的固件。这里的重开是进程重新打开设备，未覆盖行驶中拔插 ESP32 或按复位键。

## 3. 任务 5 录像与板端时间线

本次采用连续运行 5 分钟的验收方式。录像和日志保存在个人仓库的独立证据分支，链接固定到同一个提交。原视频 `car_follow.mp4` 的 SHA-256 为 `3ab3ba2de24c0aaa3a5d7e64f94e15436dd9f4585747f454a33d0695e7af46f0`。

### 3.1 观察实车动作

在 `video14take2` 这一轮中，[检测器](../rock-4d-tennis-follow/aim/detect.c)、[视觉节点](../rock-4d-tennis-follow/aim/bench_ros.py)和[控制节点](../rock-4d-tennis-follow/aim/track.py)在主板运行。检测结果经 `/task5_follow/video14take2/detections`（`std_msgs/msg/String`）发布，控制节点发布 `/task5_follow/video14take2/requested_velocity`（`geometry_msgs/msg/Twist`）供观察，实际轮速指令通过 CDC 送到 ESP32-C3 与 DRV8833 底盘。[控制策略](../rock-4d-tennis-follow/aim/policy.py)按三点标定修正车身中线，随横向偏差增大两侧速度差，目标过近或丢失时停车。[底盘固件](../rock-4d-tennis-follow/esp32-usb.patch)在有效速度命令中断 400 毫秒后独立撤销驱动。

主板从首帧到程序退出计时 300.002 秒，包含停车等待。共发布 2,836 条检测消息，记录 508 次速度应答和 37 次停车应答，其中 34 段因过近结束、3 段因丢球结束。不同指令段可能来自同一次摆球。合计运动指令时长 52.431 秒，最终状态为 0。末次速度至发停为 92 至 198 毫秒，发停至应答为 4 至 7 毫秒。编码器读数有变化，RPM 字段一直为零，机械起停请对照录像。

### 3.2 离线复核

将日志包解压到空目录。用浏览器打开其中的 `video14take2-timeline.html`，选择本地 MP4，在一次明显起步处对齐该动作对应的指令段。手机和主板各自计时，文件开头并不同步。

以下命令在仓库根目录执行，将 `LOGS` 换成解压目录。先检查原包完整性，再从原始日志重新导出 CSV。这些命令无需连接小车。

```sh
LOGS=/path/to/extracted-logs
(cd "$LOGS" && sha256sum -c SHA256SUMS)
python3 -B benchmarks/starry/rock-4d-validation/verify.py
python3 -B benchmarks/starry/rock-4d-tennis-follow/aim/check.py
python3 -B benchmarks/starry/rock-4d-tennis-follow/aim/review.py video14take2 --root "$LOGS"
```

任务 9 的[逐字节对照命令](../rock-4d-vdpu383/README.md)另需 FFmpeg，使用仓库内的硬件采样复核。
