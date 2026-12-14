# ROCK 4D ROS 2 daemon 的 TCP 关闭验证

ROCK 4D 上的 ROS 2 daemon 在设置 `SO_LINGER` 时遇到 `Errno 92`。即使选项调用成功，监听端仍可能残留尚未 accept 的连接，XML-RPC 的尾段应答也可能在关闭时丢失。需要独立复现并覆盖客户端收尾与反复启动的场景。

## 1. 验证结果

实测使用 RK3576 上的 ChenlongOS。以下记录采自当时的板端环境，离线程序只读取归档文件。

### 1.1 实测记录

设置、读回、继承和复位关闭探针通过。实板完成四轮 daemon 启动、列出节点和停止。

### 1.2 离线复核

进入本目录执行 `python3 -B verify.py`，可核对[实测数据](receipts.txt)。检查两份日志中各两次出现已知节点和成功停止的消息。`daemon-check.sh` 只应在专用 ROS 域使用，避免影响其他进程。

## 2. 实板复现

补齐 TCP 选项的设置、读回、继承和零等待关闭语义。关闭监听端时处理尚未接收的连接，写方向关闭前处理已排队的数据，避免最后一段 XML-RPC 应答丢失。

### 2.1 环境准备

主机在本目录交叉编译 `aarch64-linux-gnu-gcc -O2 -Wall -Wextra -Werror probe.c -o probe`，将产物传到独立的板端测试目录。在 Linux 和板端各执行一次 `./probe`，检查 `SO_LINGER` 的选项长度、继承、复位及错误消费顺序。

### 2.2 操作步骤

CLI 环境为 `/root/r4check/humble` 下的 Python 3.10、ROS 2 Humble 和 Fast DDS。把 [环境文件](../humble/ros-env.sh) 放到该目录，在没有旧 daemon 的独立域里运行 `sh daemon-check.sh` 两遍。仓库的 [TCP 用例](../../../../test-suit/starryos/qemu/system/bugfix-tcp-half-close-shutdown/src/main.c) 覆盖选项和关闭语义。
