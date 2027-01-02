CHECKS += check-usbsetup
#| SSH over USB on, or Receive closed, with no cable in, and the plug after it (`tools/usbsetup-check.sh`):
#| the RK3326's USB PHY is off without a cable, and the controller's soft reset ends only with the
#| PHY's clock. The functions of both drivers, out of the kernel patch that holds them whole, run
#| over a controller and a port that the check plays: a gadget bound with no cable hangs no reset,
#| the PHY is off again after it, a dongle's host starts and a computer meets the gadget. So do a
#| resume, a change of role as the power goes, and a bind in a charger detection, which says its
#| answer once. The drivers without the patch must fail at the named cases. GNU patch, which a
#| kernel build uses, refuses unequal context, so that is looked at too

check-usbsetup:
	@sh tools/usbsetup-check.sh
