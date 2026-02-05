#!/bin/bash

CROSS_COMPILE=/home/liaozenghui/lab/crosscompile/gcc-linaro-14.0.0-2023.06-x86_64_aarch64-linux-gnu/bin/aarch64-linux-gnu-
ARCH=arm64
make ARCH=$ARCH CROSS_COMPILE=$CROSS_COMPILE O=output/ menuconfig
make ARCH=$ARCH CROSS_COMPILE=$CROSS_COMPILE O=output/ -j40
#make CROSS_COMPILE=/home/liaozenghui/lab/crosscompile/gcc-linaro-14.0.0-2023.06-x86_64_aarch64-linux-gnu/bin/aarch64-linux-gnu- ARCH=arm64 O=output/  

