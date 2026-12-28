# The TrimUI Smart Pro S's part of boot.scr, before board/zyperos/bootstate.cmd
# (which slot boots) and board/smartpros/boot-slot.cmd (the slot's kernel,
# initramfs and device tree): what board/brick/post-image.sh puts in front of
# them for this board.
#
# Where bootstate.cmd reads and writes: the card's boot partition. Its U-Boot
# has no distro boot (CONFIG_DISTRO_DEFAULTS off), which would set these.
setenv devtype mmc
setenv devnum 0
setenv distro_bootpart 1
# When neither slot starts (board/zyperos/start-refused.cmd): off, by the
# AXP717's power-off, bit 0 of its register 0x27, as SPL and TF-A do it.
# U-Boot's poweroff sets the AXP152's bit, in another register, and this chip
# stays on. The register's other bits are settings, so they are read first
# and written as they were.
setenv zy_off 'i2c dev 0 && i2c read 34 27 1 ${zy_state} && setexpr.b zy_pm *${zy_state} "|" 1 && i2c mw 34 27 ${zy_pm}'
