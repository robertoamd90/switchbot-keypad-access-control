#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Build-time gzip for the embedded web page; fixed mtime keeps builds reproducible.
import gzip
import sys

with open(sys.argv[1], "rb") as source, open(sys.argv[2], "wb") as target:
    with gzip.GzipFile(filename="", mode="wb", fileobj=target, compresslevel=9, mtime=0) as packed:
        packed.write(source.read())
