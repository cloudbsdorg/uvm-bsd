# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# pins_lib.sh - helpers for source-level pin tests (sourced, not run).
# A pin looks at comment-stripped source, so a commented-out call does not
# count, and every pin is tested against planted defects (testing-standard
# rule 6): the pin must pass on the real tree and fail on each mutation.

# strip C comments (block and line), keeping line numbers
pin_strip() {
	awk '
	{ line = $0; out = ""
	  while (length(line) > 0) {
		if (inc) { i = index(line, "*/"); if (i == 0) { line = ""; break } line = substr(line, i + 2); inc = 0; continue }
		i = index(line, "/*"); j = index(line, "//")
		if (j > 0 && (i == 0 || j < i)) { out = out substr(line, 1, j - 1); line = ""; break }
		if (i == 0) { out = out line; line = ""; break }
		out = out substr(line, 1, i - 1); line = substr(line, i + 2); inc = 1
	  }
	  print out }' "$1"
}

# pin_fn FILE NAME: the comment-stripped body of function NAME (definition at column 0)
pin_fn() {
	pin_strip "$1" | awk -v fn="$2" '$0 ~ "^" fn "\\(" { f = 1 } f { print } f && /^}/ { exit }'
}

# pin_has TEXT REGEX: the text has a line matching the (extended) regex
pin_has() { printf '%s\n' "$1" | grep -Eq -- "$2"; }

# pin_dead TEXT: the text has no disabled-code idiom
pin_dead() {
	! printf '%s\n' "$1" | grep -Eq -- 'if \((0|1|false|true)\b|\(0 &&|\|\| 1\b|^#[[:space:]]*if[[:space:]]+[01]\b'
}

# pin_flat SRCDIR DESTDIR: every .c and .h file under SRCDIR (the module sources live in subdirectories by
# domain) copied flat into DESTDIR.  The pins name a file, not its directory, so a file may move between
# directories of the tree without its pins changing.  A basename that exists twice is an error and nothing
# is copied (the view would silently keep one of the two).  The headers a module build generates in the
# source directory (*_if.h, vnode_if*.h, opt_*.h) are left out.  Callers must stop when this returns non-zero.
pin_flat() {
	_pf_tmp=$(mktemp "${TMPDIR:-/tmp}/pin_flat.XXXXXX") || return 1
	if ! find "$1" -type f \( -name '*.c' -o -name '*.h' \) ! -name '*_if.h' ! -name 'vnode_if*.h' \
	    ! -name 'opt_*.h' > "$_pf_tmp"; then
		rm -f "$_pf_tmp"
		return 1
	fi
	_pf_dup=$(awk -F/ '{ n[$NF]++ } END { for (k in n) if (n[k] > 1) print k }' "$_pf_tmp")
	if [ -n "$_pf_dup" ]; then
		echo "pin_flat: a file name exists twice under $1: $_pf_dup (rename one of the files)" >&2
		rm -f "$_pf_tmp"
		return 1
	fi
	mkdir -p "$2" || { rm -f "$_pf_tmp"; return 1; }
	while read -r _f; do cp "$_f" "$2"/ || { rm -f "$_pf_tmp"; return 1; }; done < "$_pf_tmp"
	rm -f "$_pf_tmp"
}

# pin_flat_or_die SRCDIR DESTDIR: pin_flat, and stop the test when it fails
pin_flat_or_die() {
	pin_flat "$1" "$2" || { echo "FAIL pin_flat: no flat view of $1 (the cause is above)"; exit 1; }
}

# pin_inline SRC OUT: SRC with every include of a split-out part header of the ioctl test programs replaced by the
# header's text.  The test programs keep their long functions in static headers (uvm_owner_probe_*.h and the like);
# the tests that read, mutate or copy such a program work on the one text.
pin_inline() {
	awk -v dir="$(dirname "$1")" 'BEGIN { bad = 0 }
	    /^#include "uvm_(owner_probe|owner_race|ioctl_test)_[a-z]+\.h"/ {
		f = $2; gsub(/"/, "", f); path = dir "/" f
		n = 0
		while ((r = (getline l < path)) > 0) { print l; n++ }
		close(path)
		if (r < 0 || n == 0) { print "pin_inline: cannot read " path > "/dev/stderr"; bad = 1 }
		next }
	    { print }
	    END { exit bad }' "$1" > "$2"
}

# mutation self-test: pin_mutate NAME PIN_FN FILE SED_EXPR  (PIN_FN takes the sys directory)
#   copies $SYS to a scratch directory, applies the sed expression to FILE
#   there, and requires the pin function to fail.
pin_mutate() {
	_name=$1; _fn=$2; _files=$3; _expr=$4
	_d=$PIN_TMP/m.$$.$PIN_N; PIN_N=$((PIN_N + 1))
	pin_flat "$SYS" "$_d" || { echo "FAIL self-test $_name: pin_flat failed"; rc=1; return; }
	# FILES may name several files of one domain (a split file): the expression is applied to each and must change one
	_changed=0
	for _file in $_files; do
		sed -e "$_expr" "$_d/$_file" > "$_d/$_file.new" || { echo "FAIL self-test $_name: sed failed on $_file"; rc=1; return; }
		if cmp -s "$_d/$_file" "$_d/$_file.new"; then rm -f "$_d/$_file.new"; else mv "$_d/$_file.new" "$_d/$_file"; _changed=1; fi
	done
	if [ "$_changed" = 0 ]; then
		echo "FAIL self-test $_name: the mutation changed nothing"; rc=1; return
	fi
	if "$_fn" "$_d" >/dev/null 2>&1; then
		echo "FAIL self-test $_name: planted defect not caught"; rc=1
	fi
	rm -rf "$_d"
}
