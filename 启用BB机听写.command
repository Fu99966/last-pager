#!/bin/zsh
set -eu
cd "$(dirname "$0")"
if [[ ! -x ".venv/bin/python" || ! -x ".work/PagerMic.app/Contents/MacOS/PagerMic" || ! -e ".work/voice-setup/model.int8.onnx" ]]; then
  echo "本地听写组件未安装，请参考 firmware/pager/README.md。"
  exit 1
fi
export PYTHONPATH="$PWD/.work/voice-libs"
export PYTHONNOUSERSITE=1
echo "BB 机本地听写 · 启动时麦克风保持关闭。请等待听写就绪。"
exec "$PWD/.venv/bin/python" -B -u "$PWD/pager_usb.py" --home --voice "$@"
