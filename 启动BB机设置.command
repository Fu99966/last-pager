#!/bin/zsh
set -eu
cd "$(dirname "$0")"
if [[ ! -x "$PWD/.venv/bin/python" ]]; then
  echo "未找到项目的 Python 环境，请先恢复 .venv 和 pyserial。"
  exit 1
fi
echo "BB 机联系人设置工具已启动。等待双板就绪后，双击压力片，再用手机扫码。"
export PYTHONPATH="$PWD/.work/voice-libs"
exec "$PWD/.venv/bin/python" -B -u "$PWD/pager_usb.py" --home "$@"
