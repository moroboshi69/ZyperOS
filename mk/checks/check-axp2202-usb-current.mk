CHECKS += check-axp2202-usb-current
#@ handhelds
#| on a computer's USB port the battery fills: each board tree with an AXP2202 USB node
#| (`x-powers,axp2202-usb-power-supply`) names `pmu_usbpc_cur` and `pmu_usbad_cur`, and a
#| computer's current is below a charger's, as TrimUI's own trees have them (500 and 2500 mA).
#| X-Powers' axp2202_usb_power moves the input to the charger's current 5 s after the cable comes
#| in unless a limit below it was asked for, which the USB device controller does at a computer's
#| bus reset; with the two the same, a computer kept the charger's limit and the Smart Pro S
#| stopped charging near 85%. A tree's /include/ files and its `&label` blocks count, as dtc reads
#| them. Host Python, no device

# A computer's USB current below a charger's (plastron/scripts/axp2202-usb-current-check.py)
check-axp2202-usb-current:
	@python3 -I plastron/scripts/axp2202-usb-current-check.py
