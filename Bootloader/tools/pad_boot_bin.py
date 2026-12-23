#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
把 Keil fromelf 生成的 Bootloader base bin 补齐到芯片 BOOT 分区全长。

背景：
  armlink 的 fromelf --bin 只输出到「最后一个有内容的加载地址」，尾部空洞被截断；
  而 blpack_cli boot-inject 要求输入 bin 长度 == bootSize（f407vg v1.5 = 32768），
  并在偏移 bootSize-8 = 0x7FF8 处写入 8 B Node_ID 配置（magic 'BLND' + nodeId
  + reserved）。BOOT 分区由 64 KB 缩为 32 KB（S0~S1），默认值已同步。

做法：
  用 0xFF（Flash 擦除态）填充到 bootSize；末尾 8 B 保持 0xFF，交给 boot-inject 覆盖。
  同时校验：base bin 不得超过 bootSize - 8，否则说明代码已侵入 Node_ID 保留区。

用法：
  python pad_boot_bin.py --in <base.bin> --out <boot.bin> [--size 0x8000] [--cfg-offset 0x7FF8]
"""
import argparse
import pathlib
import sys


def main():
    ap = argparse.ArgumentParser(description="Pad Bootloader bin to full BOOT partition")
    ap.add_argument("--in", dest="src", required=True)
    ap.add_argument("--out", dest="dst", required=True)
    ap.add_argument("--size", type=lambda x: int(x, 0), default=0x8000)
    ap.add_argument("--cfg-offset", type=lambda x: int(x, 0), default=0x7FF8)
    ap.add_argument("--cfg-size", type=int, default=8)
    args = ap.parse_args()

    src = pathlib.Path(args.src)
    if not src.is_file():
        print("[失败] 输入文件不存在:", src)
        return 3
    data = src.read_bytes()
    limit = args.cfg_offset
    if len(data) > limit:
        print("[失败] base bin 长度 %d 超过 0x%X，代码侵入了 Node_ID 保留区，"
              "请检查分散加载文件" % (len(data), limit))
        return 4
    if args.cfg_offset + args.cfg_size != args.size:
        print("[失败] 保留区不在分区末尾")
        return 4

    out = bytearray(b"\xFF" * args.size)
    out[:len(data)] = data
    pathlib.Path(args.dst).write_bytes(out)
    print("[完成] %s -> %s" % (src, args.dst))
    print("  代码长度 %d B (0x%X)，填充 0xFF 到 %d B (0x%X)" %
          (len(data), len(data), args.size, args.size))
    print("  Node_ID 保留区 0x%X..0x%X 保持 0xFF，待 blpack boot-inject 写入" %
          (args.cfg_offset, args.size - 1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
