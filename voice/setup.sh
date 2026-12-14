#!/bin/bash
# One-time bootstrap for this Mac. Does not request access or record sound.
set -euo pipefail
cd "$(dirname "$0")/.."
umask 077
py=.venv/bin/python
mkdir -p .work/voice-setup
if ! PYTHONPATH=.work/voice-libs "$py" -c 'from importlib.metadata import version; assert all(version(n)==v for n,v in (l.strip().split("==") for l in open("voice/requirements.txt") if l.strip()))' 2>/dev/null; then
  "$py" -m pip install --disable-pip-version-check --target .work/voice-libs --upgrade --only-binary=:all: -r voice/requirements.txt
fi
archive=.work/voice-setup/paraformer.tar.bz2
if [[ ! -s "$archive" ]]; then
  curl -fL --max-time 360 --retry 2 -o "$archive.part" 'https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/sherpa-onnx-paraformer-zh-small-2024-03-09.tar.bz2'
  mv "$archive.part" "$archive"
fi
"$py" -B - <<'PY'
import hashlib, tarfile
from pathlib import Path
from pager_voice import ASSETS, DATA
archive = DATA / 'paraformer.tar.bz2'
with archive.open('rb') as f:
    if hashlib.file_digest(f,'sha256').hexdigest()!='da92b3db5218c5be53aad53e57d1b6e63e7fc98a0e054fbdd6dbe18e9c6b1450':
        raise SystemExit('本地模型压缩包校验失败，未解压。')
with tarfile.open(archive, 'r:bz2') as arc:
    for entry in arc:
        name = Path(entry.name).name
        if entry.isfile() and name in ASSETS:
            raw = arc.extractfile(entry).read()
            if hashlib.sha256(raw).hexdigest()!=ASSETS[name]:
                raise SystemExit('模型校验失败')
            (DATA/name).write_bytes(raw)
PY
voice/build-mic.sh
PYTHONPATH=.work/voice-libs "$py" -B -c 'from pager_voice import LocalASR;LocalASR(); print("离线模型就绪。")'
