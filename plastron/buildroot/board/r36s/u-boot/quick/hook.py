"""hook.py U-BOOT-TREE HERE: puts zyquick into an unpacked and patched U-Boot tree (scripts/build-quickloader.sh). Stops when a place it
changes is not there exactly once."""
import sys, os, shutil
t, here = sys.argv[1:3]
def sub(f, a, b):
    p = os.path.join(t, f); s = open(p).read()
    if s.count(a) != 1: sys.exit(f'{f}: {s.count(a)} times: {a!r}')
    open(p, 'w').write(s.replace(a, b))
d = 'board/hardkernel/odroid_go2/'
for f in ('zyquick.c', 'zyquick.h', 'zylz4.h'): shutil.copy(os.path.join(here, f), os.path.join(t, d, f))
c = os.path.join(t, d, 'zyquick.c'); s = open(c).read()
# 0: the loader for people. 1 to 4 are the tests' own (zyquick.c says what each does), and only they ask where the loader itself lies
open(c, 'w').write('#define ZYQ_DISARM\t0\n#define ZYQ_SELF\t26624\n' + s)
m = os.path.join(t, d, 'Makefile'); s = open(m).read(); assert 'go2.o' in s
open(m, 'w').write(s + '\nifndef CONFIG_XPL_BUILD\nobj-y += zyquick.o\nCFLAGS_zyquick.o := -O2 $(call cc-option,-mno-strict-align)\nendif\n')
g = d + 'go2.c'
sub(g, 'int rk_board_late_init(void)\n{\n', 'void zyquick_boot(void);\nbool zyquick_known(void);\n\nint rk_board_late_init(void)\n{\n')
sub(g, '\tpx2_charge_boot();\n', '\tpx2_charge_boot();\n\tzyquick_boot();\n')
# Linux writes the record only for a loader that reads it
sub(g, 'return fdt_find_and_setprop(blob, "/chosen", "zyperos,fast-lz4", NULL, 0, 1);',
    'if (zyquick_known()) fdt_find_and_setprop(blob, "/chosen", "zyperos,quick", NULL, 0, 1);\n\treturn fdt_find_and_setprop(blob, "/chosen", "zyperos,fast-lz4", NULL, 0, 1);')
