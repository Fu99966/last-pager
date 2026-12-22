# 全世界最后一台 BB 机 · Last Pager

![Last Pager 封面：两下轻敲，就是我想你了](docs/cover.jpg)

**两下轻敲是「我想你了」，短、长、短是「我到家了，放心吧」。**

这是一台用薄膜压力片写短信的桌面原型。按一下蓝色 B1 键，进入 CODE 模式。敲两下，停 1.1 秒，小屏会显示第一句话。再碰一下压力片就能取消。只有事先为当前联系人启用了短信，核对尾号和正文后，重新按住 B1 满两秒，设备才会向 EC200U 提交短信。

![模拟按压下的三幅固件画面，使用测试尾号 0001](docs/modes.png)

| CODE · 私人暗号 | ABC · 摩尔斯电码 | BEAT · 手敲心跳 |
| --- | --- | --- |
| 1 到 5 拍映射自定义短句 | 输入字母和数字，例如 HI | 保留点、划和节奏分组，不测量心率 |

[硬件实拍与制作过程](https://forumschinese.quectel.com/t/topic/17533) · [按键、暗号表和设置手册](firmware/pager/README.md) · [测试记录](docs/verification.md)

## 在电脑上试跑

先用模拟串口跑通消息流程，无需开发板、SIM 卡或联系人，不会发送短信。建议使用 macOS、Python 3.12 和支持 ASan/UBSan 的 Clang。

```sh
git clone https://github.com/Fu99966/last-pager.git
cd last-pager
python3.12 -m venv .venv
.venv/bin/python -m pip install -r requirements.txt
./tests/run-pager.sh
.venv/bin/python -m pytest -q tests/test_pager*.py
```

[电码测试](tests/morse_native.cpp) 用虚拟号码和模拟模组应答走完预览、撤销、长按确认、编码和超时。Python 的本机语音测试需要额外模型和合成音频，缺失时跳过。中文点阵工具使用 macOS 自带的黑体字体。

## 硬件

| 设备 | 原型接法或功能 |
| --- | --- |
| NUCLEO-F413ZH | STM32 主控，B1 USER 对应 PC13 |
| 移远 QADP-EC200U-Arduino | 叠插，USART6 使用 PG9 RX、PG14 TX，115200 波特。短信需天线及开通短信业务的 SIM 卡 |
| 128 × 64 I²C OLED | D15 / PB8 接 SCL，D14 / PB9 接 SDA |
| 薄膜压力模块 | S 接 A1 / PC0，保持信号在 ADC 允许范围内 |
| XIAO ESP32-S3 | 存储联系人，配置时和白板分别通过 USB 接 Mac |

上表为原型信号连接。按各模块实际规格核对电源、电平与共地。日常发信使用 STM32 和 EC200U，配置联系人时再接入 Mac 和 XIAO。手机与 Mac 需在同一可信家庭网络，双击压力片可扫码进入三分钟临时设置页。网页只能管理配置，不能发送短信。普通话听写需要 Mac 麦克风，识别在本地完成，结果只供预览。

## 从源码编译

原型使用 Arduino CLI、STM32 core 2.11.0 和 ESP32 core 3.3.13。先在 Arduino CLI 安装对应平台并让命令可从 PATH 访问。以下脚本只编译。

```sh
./firmware/build-pager.sh
./firmware/build-link.sh
```

**请勿把 STM32 的完整 `.ino.bin` 直接写入板子。** 本项目使用分段布局。脚本把向量和应用分成 `.work/build-pager/vectors.bin`（0x08000000）和 `code.bin`（0x08020000）。0x08007000 为名册，0x08040000 为追加配置。原型 XIAO 使用既有引导和分区，应用地址 0x10000。烧录前应备份并核对实际分区与擦除范围，避免覆盖名册、引导或 NVS。仓库不含设备备份、分区镜像或自动烧录脚本。

## 本地工具

安装上述 Python 依赖后，运行 `./启动BB机设置.command`。若还需要听写，在 macOS 13 以上并安装 Swift 的环境中先运行 `./voice/setup.sh` 下载并校验模型，再用 `./启用BB机听写.command` 代替设置工具。两者不能同时占用串口。

- [STM32 主程序](firmware/pager/pager.ino) · [输入与确认](firmware/pager/morse.h) · [短信状态机](firmware/pager/sms.h)
- [XIAO 名册](firmware/pager_link/pager_link.ino) · [USB 转接](pager_usb.py) · [临时设置页](pager_lan.py) · [离线听写](pager_voice.py)

## 使用边界

**默认仅预览。** 真实短信可能产生费用。SUBMITTED 表示收到模组提交应答，实际送达仍需接收端确认。UNKNOWN 不自动重发。当前已测试实机入网，短信流程使用模拟回执，尚未验证真实送达。

联系人和自定义短句以明文保存在本地设备。只在可信网络上使用临时 HTTP 页面，不要分享二维码、日志或含个人信息的固件备份。不要转让尚未清除联系人信息的开发板。设备不适合作为紧急呼救的唯一手段。

## 许可

原创代码采用 [MIT](LICENSE) 许可。项目未打包语音模型、系统字体、Arduino 平台或第三方依赖，使用时请遵守各自的许可条款。
