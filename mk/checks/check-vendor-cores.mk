CHECKS += check-vendor-cores
#@ handhelds
#| the cores a handheld's payload gets (mk/vendor-cores.sh): every core in vendor/cores/, then the
#| builds for its CPU (vendor/cores-<ZYDEV_CPU>/) over them, then the ones for that handheld alone
#| (vendor/cores-<id>/); a device with no config/device file is refused. A core that
#| `config/device-cores` gives to some handhelds is on no other's card, and a card of its own
#| handhelds is not built without it
