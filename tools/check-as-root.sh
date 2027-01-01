# SPDX-License-Identifier: GPL-3.0-only
# Sourced by a check that is written for root (check-zyrun, check-zyapp,
# check-portstate), after its cd: a user of a Linux computer who has sudo with
# no password (GitHub's runners) runs the whole of it as root, as
# `tools/linux-run.py --root` does. Half of it as the user, with sudo at some
# lines, is another check: a file the user made is not the program's to write
# in its box, and one that root made is not the user's. Without such a sudo
# the check goes on and says what it skips. What it built is the user's again.
if [ "$(uname -s)" = Linux ] && [ "$(id -u)" != 0 ] && sudo -n true 2> /dev/null; then
	mkdir -p build-native
	sudo -n env "PATH=$PATH" "CC=${CC:-cc}" PYTHONDONTWRITEBYTECODE=1 sh "tools/${0##*/}"
	as_root_rc=$?
	sudo -n chown -R "$(id -u):$(id -g)" build-native
	exit $as_root_rc
fi
