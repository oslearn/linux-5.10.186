#!bin/bash
make ARCH=arm64 CROSS_COMPILE=~/00tools/aarch64_eabi_gcc9.2.0_glibc2.31.0_fp/bin/aarch64-linux-gnu- O=./output -j64

cp ./output/arch/arm64/boot/Image ../02qemu_run/;cd ../02qemu_run/;./qemu.sh;cd ../01linux-5.10.186/

cd / ; mkdir /shared ; mount -t 9p -o trans=virtio,version=9p2000.L hostshare /shared/ ;cd /shared; ls

