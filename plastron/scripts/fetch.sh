# SPDX-License-Identifier: GPL-3.0-or-later
# One download for plastron's build scripts, sourced by them:
#
#   . "$(dirname "$0")/fetch.sh"
#   plastron_fetch NAME FILE URL    # URL into FILE; NAME says whose line it is
#
# FILE is there whole or not at all. A server that refuses for a moment (403,
# 429 or a 5xx: git.kernel.org answered 403 once in six on 2026-12-26, and a
# kernel build ended there without a word) and a connection that fails, its
# name's lookup too, are asked again, four times in all, up to 10 s apart. When it still does not
# come, one line names the address and what wget said last, and the script
# ends. What came is not looked at here: the caller checks its pinned sum, and
# a file with a wrong sum is never fetched a second time.
#
# FETCH_WAIT: the longest wait between two tries, in seconds (a check's).

plastron_fetch() {
	if _said=$(wget -nv -S --tries=4 --waitretry="${FETCH_WAIT:-10}" --timeout=60 \
		--retry-connrefused --retry-on-host-error --retry-on-http-error=403,429,500,502,503,504 \
		-O "$2.part" "$3" 2>&1); then
		mv "$2.part" "$2"
		return 0
	fi
	rm -f "$2.part"
	# Its last word of a cause, the server's answer (-S) among them: of a
	# refusal it asks again for, it says no more than the address by itself
	_why=$(printf '%s\n' "$_said" | grep -iE '^ *HTTP/|error|failed|unable|timed out|refused' | tail -n 1)
	echo "$1: could not download $3: ${_why:-$(printf '%s' "$_said" | tr '\n' ' ')}" >&2
	exit 1
}
