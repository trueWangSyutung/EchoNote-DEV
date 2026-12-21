#!/usr/bin/env bash
# 生成 EchoNote 设备 UI 的 GB2312 全字符字体(霞鹜文楷 Regular)。
# 依赖: node + `npx lv_font_conv@1.5.3`;字体来自 https://github.com/lxgw/LxgwWenKai v1.530 (OFL)。
# 覆盖: ASCII 0x20-0x7E + assets/fonts/gb2312_symbols.txt 中的 7445 个非 ASCII GB2312 码点。
set -euo pipefail
SIZE=20; BPP=4; NAME=echonote_cjk_20
cd "$(dirname "$0")/../.."   # 仓库根
npx --yes lv_font_conv@1.5.3 \
  --font assets/fonts/LXGWWenKai-Regular.ttf \
  --range 0x20-0x7E \
  --symbols "$(cat assets/fonts/gb2312_symbols.txt)" \
  --size "$SIZE" --bpp "$BPP" --format lvgl --no-compress \
  --lv-font-name "$NAME" --lv-include lvgl.h \
  --output "assets/fonts/${NAME}.c"
echo "generated assets/fonts/${NAME}.c"
