#!/bin/sh
# Alternativa ao Makefile: compila direto com o devkitPPC (Linux, macOS ou MSYS2).
set -e
: "${DEVKITPRO:=/opt/devkitpro}"
: "${DEVKITPPC:=$DEVKITPRO/devkitPPC}"
"$DEVKITPPC/bin/powerpc-eabi-gcc" -O2 -Wall -DGEKKO -mrvl -mcpu=750 -meabi -mhard-float \
  -I"$DEVKITPRO/libogc/include" -I"$DEVKITPRO/portlibs/ppc/include" \
  source/main.c -o boot.elf \
  -L"$DEVKITPRO/libogc/lib/wii" -L"$DEVKITPRO/portlibs/ppc/lib" \
  -lfat -lwiiuse -lbte -logc -lm
"$DEVKITPRO/tools/bin/elf2dol" boot.elf boot.dol
echo "Pronto: boot.dol"
