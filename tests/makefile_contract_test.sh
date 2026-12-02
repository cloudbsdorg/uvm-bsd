#!/bin/sh
# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# makefile_contract_test.sh - the Makefile of this repository follows the project Makefile contract (purpose
# application: help first, purpose, preflight, build, test) and preflight.sh behaves: the targets run under make (and
# gmake when present), preflight names what is missing, refuses globs and option-like names, and SYSDIR still comes from
# the environment.  Plants (deliberately broken copies) must turn the matching check red.
#
# Run: sh tests/makefile_contract_test.sh

set -u
PATH=/sbin:/bin:/usr/sbin:/usr/bin:/usr/local/bin
LC_ALL=C
export PATH LC_ALL
TESTSDIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
REPO=$(CDPATH= cd -- "$TESTSDIR/.." && pwd)
WORK=${GB10_WORK:-$HOME/work/gb10}
mkdir -p "$WORK/tmp"
T=$(mktemp -d "$WORK/tmp/makefile-contract.XXXXXXXX") && [ -d "$T" ] || { echo "makefile_contract_test.sh: cannot make a scratch directory under $WORK/tmp" >&2; exit 2; }
trap 'rm -rf "$T"' EXIT HUP INT QUIT TERM
rc=0
ok() { echo "ok   $*"; }
bad() { echo "FAIL $*"; rc=1; }
show() {
	[ ! -f "$1" ] || sed -n '1,40p' "$1"
}

cp "$REPO/Makefile" "$REPO/preflight.sh" "$T/"
cd "$T" || exit 2

# help is the first target and the first line names the purpose
[ "$(make 2>&1 | head -1)" = "purpose: application" ] && ok "a bare make prints help, purpose first" || bad "a bare make does not print 'purpose: application' first"
[ "$(make help 2>&1 | head -1)" = "purpose: application" ] && ok "make help: purpose first" || bad "make help: the first line is not the purpose"
[ "$(make purpose 2>&1)" = application ] && ok "make purpose prints the value" || bad "make purpose"
grep -q '^REPO_PURPOSE = application$' Makefile && ok "REPO_PURPOSE is a plain assignment" || bad "REPO_PURPOSE is not declared as REPO_PURPOSE = application"
for t in help purpose preflight install-prereqs deps install-deps configure build build-native test lint install deinstall uninstall clean; do
	make -n "$t" > /dev/null 2>&1 && ok "make -n $t" || bad "make -n $t fails"
done
if ! command -v gmake > /dev/null 2>&1; then echo "skip gmake is not installed: the GNU make checks did not run"; else
	for t in help purpose preflight install-prereqs deps install-deps configure build build-native test lint install deinstall uninstall clean; do
		gmake -r -n "$t" > /dev/null 2>&1 && ok "gmake -r -n $t" || bad "gmake -r -n $t fails"
	done
fi

# preflight
make preflight > "$T/pf.out" 2>&1 && grep -q '^preflight: all [0-9]* command(s) present$' "$T/pf.out" && ok "make preflight passes with the tools present" || { cat "$T/pf.out"; bad "make preflight"; }
make preflight JSON=1 > "$T/pf.json" 2>&1 && grep -q '"purpose": "application"' "$T/pf.json" && grep -q '"schema_version"' "$T/pf.json" && ok "make preflight JSON=1 writes the contract with the purpose" || { cat "$T/pf.json"; bad "make preflight JSON=1"; }
sh preflight.sh --purpose application no-such-tool-xyz > "$T/pf.miss" 2>&1; r=$?
[ "$r" = 1 ] && grep -q 'no-such-tool-xyz' "$T/pf.miss" && ok "preflight exits 1 and names a missing tool" || bad "preflight on a missing tool exited $r"
sh preflight.sh -- -x > /dev/null 2>&1; [ "$?" = 2 ] && ok "preflight refuses a command name that starts with a dash" || bad "preflight accepted a dash name"
mkdir -p "$T/g" && : > "$T/g/make" && ( cd "$T/g" && sh ../preflight.sh --purpose application 'ma*' > "$T/pf.glob" 2>&1 ); [ "$?" = 2 ] && ok "preflight does not glob a command name" || { cat "$T/pf.glob"; bad "preflight globbed 'ma*'"; }

# SYSDIR still comes from the environment, and make build runs in sys/.  MAKEFLAGS of a parent make carries
# its command-line assignments (SYSDIR=... of "make test SYSDIR=..."), and a command-line assignment
# outranks the environment, so the check runs the sub-make without the inherited MAKEFLAGS.
env -u MAKEFLAGS SYSDIR=/from/env make -n build > "$T/env-build.out" 2>&1
if grep -q 'SYSDIR="/from/env"' "$T/env-build.out"; then
	ok "SYSDIR from the environment reaches the build"
else
	bad "SYSDIR from the environment is ignored"
	show "$T/env-build.out"
	env | grep -E '^(SYSDIR|MAKE)' | sed 's/^/    env: /'
	echo "    make: $(command -v make)"
fi
make -n build SYSDIR=/from/cmd 2>&1 | grep -q 'SYSDIR="/from/cmd"' && ok "SYSDIR on the command line wins" || bad "SYSDIR on the command line is ignored"
make -n build 2>&1 | grep -q '^cd sys && ' && ok "build runs in sys/" || bad "build does not run in sys/"

# build must depend on build-native: the native module has one recipe, and the bridge command is the only
# thing build adds.  A real build in a tree with fake sys/ and sys/linux/ Makefiles proves it: the fake
# Makefiles leave a marker, so the test can see which of the two was built.
cat > "$T/fake-sys.mk" <<'EOF'
all:
	@printf '%s\n' 'native' > native.marker
EOF
cat > "$T/fake-linux.mk" <<'EOF'
all:
	@printf '%s\n' 'bridge' > bridge.marker
EOF
native_only_build() {	# native_only_build <makefile>: the native marker and no bridge marker
	_f=$1
	_tree=$T/native-only
	rm -rf "$_tree"
	mkdir -p "$_tree/sys/linux"
	cp "$_f" "$_tree/Makefile"
	cp "$T/fake-sys.mk" "$_tree/sys/Makefile"
	cp "$T/fake-linux.mk" "$_tree/sys/linux/Makefile"
	(cd "$_tree" && make build-native) > "$T/native-only.out" 2>&1
	[ -f "$_tree/sys/native.marker" ] && [ ! -e "$_tree/sys/linux/bridge.marker" ]
}
if native_only_build "$REPO/Makefile"; then
	ok "make build-native builds the native module and not the bridge"
else
	bad "make build-native did not build only the native module"
	show "$T/native-only.out"
fi
# one native recipe: build depends on build-native, so the two targets cannot drift apart
if [ "$(grep -c '^	cd sys && .*SYSDIR="$(SYSDIR)"$' "$REPO/Makefile")" = 1 ]; then
	ok "the native build command is written once"
else
	bad "the native build command is written more than once"
fi
grep -q '^build: build-native$' "$REPO/Makefile" && ok "build depends on build-native" || bad "build does not depend on build-native"
build_tree=$T/build-both
rm -rf "$build_tree"
mkdir -p "$build_tree/sys/linux"
cp "$REPO/Makefile" "$build_tree/"
cp "$T/fake-sys.mk" "$build_tree/sys/Makefile"
cp "$T/fake-linux.mk" "$build_tree/sys/linux/Makefile"
if (cd "$build_tree" && make build) > "$T/build-both.out" 2>&1 &&
    [ -f "$build_tree/sys/native.marker" ] && [ -f "$build_tree/sys/linux/bridge.marker" ]; then
	ok "make build builds the native module and the bridge"
else
	bad "make build did not build both modules"
	show "$T/build-both.out"
fi

# The standard test path must not fail open: it builds the modules first and requires the module checks.
# A missing module has to fail there, not be skipped.
test_requires_build() {	# test_requires_build <makefile>
	grep -q '^test: build$' "$1" && grep -q 'UVM_TEST_REQUIRE_MODULES=1' "$1"
}
if test_requires_build "$REPO/Makefile"; then
	ok "make test builds the modules and requires the module checks"
else
	bad "make test does not build the modules and require the module checks"
fi

# Staging and prefix overrides must survive an environment-only invocation.
grep -q '^PREFIX ?= /usr/local$' Makefile && ok "PREFIX uses ?=" || bad "PREFIX does not use ?="
grep -q '^DESTDIR ?=$' Makefile && ok "DESTDIR uses ?=" || bad "DESTDIR does not use ?="
grep -q '^YES = 0$' Makefile && ok "YES remains a plain assignment" || bad "YES is no longer a plain assignment"
env_install=$(env -u MAKEFLAGS DESTDIR=/from/env-destdir PREFIX=/from/env-prefix make -n install 2>&1)
printf '%s\n' "$env_install" | grep -qF 'MK_DESTDIR="/from/env-destdir"' && ok "DESTDIR from the environment reaches install" || bad "DESTDIR from the environment is ignored"
printf '%s\n' "$env_install" | grep -qF 'MK_PREFIX="/from/env-prefix"' && ok "PREFIX from the environment reaches install" || bad "PREFIX from the environment is ignored"

# The lint target must be clean.  mandoc resolves .Xr through the current directory and the manpath, not
# through the directory of the file it lints, so the pages are linted from inside man/.  A page with a
# cross-reference to a page that does not exist must turn the target red, so the check is not decoration.
if ! command -v mandoc > /dev/null 2>&1; then
	echo "skip mandoc is not installed: the lint target was not run"
else
	mkdir -p "$T/man"
	cp "$REPO"/man/*.4 "$T/man/"
	( cd "$T" && make lint ) > "$T/lint.out" 2>&1
	r=$?
	# the recipe echoes itself; only mandoc's own diagnostics are a finding
	grep -v '^cd man && mandoc' "$T/lint.out" > "$T/lint.diag"
	if [ "$r" -eq 0 ] && [ ! -s "$T/lint.diag" ]; then
		ok "make lint is clean on the manual pages"
	else
		bad "make lint is not clean (exit $r)"
		show "$T/lint.diag"
	fi
	sed 's|^\.Xr nvidia-uvm-linux 4$|.Xr nvidia-uvm-linux 4 ,\n.Xr no-such-page-xyz 4|' \
	    "$T/man/nvidia-uvm.4" > "$T/man/nvidia-uvm.4.plant"
	mv "$T/man/nvidia-uvm.4.plant" "$T/man/nvidia-uvm.4"
	( cd "$T" && make lint ) > "$T/lint-plant.out" 2>&1
	r=$?
	if [ "$r" -ne 0 ] && grep -q 'no-such-page-xyz' "$T/lint-plant.out"; then
		ok "make lint fails on a manual page with a broken cross-reference"
	else
		bad "make lint stayed green on a broken cross-reference (exit $r)"
		show "$T/lint-plant.out"
	fi
fi

# plants
plant() {	# plant <name> <file> <sed> <check function>
	sed -e "$3" "$2" > "$T/plant-$1"
	if cmp -s "$2" "$T/plant-$1"; then bad "plant $1 changed nothing"; return; fi
	if "$4" "$T/plant-$1"; then bad "plant $1 stays green"; else ok "plant $1 is red"; fi
}
sysdir_from_env() { mkdir -p "$T/pl"; cp "$1" "$T/pl/Makefile"; ( cd "$T/pl" && SYSDIR=/from/env make -n build 2>&1 | grep -q 'SYSDIR="/from/env"' ); }
plant sysdir-not-overridable "$T/Makefile" 's|^SYSDIR?=.*$|SYSDIR = /usr/src/sys|' sysdir_from_env
plant build-native-depends-on-build "$REPO/Makefile" 's|^build: build-native$|build:|; s|^build-native:$|build-native: build|' native_only_build
plant test-does-not-build "$REPO/Makefile" 's|^test: build$|test:|' test_requires_build
plant test-does-not-require "$REPO/Makefile" 's|UVM_TEST_REQUIRE_MODULES=1|UVM_TEST_REQUIRE_MODULES=0|' test_requires_build
no_glob() { ( cd "$T/g" && sh "$1" --purpose application 'ma*' > /dev/null 2>&1; [ "$?" = 2 ] ); }
plant preflight-globs "$T/preflight.sh" 's/^set -f$/:/' no_glob
no_dash() { sh "$1" -- -x > /dev/null 2>&1; [ "$?" = 2 ]; }
plant preflight-dash-name "$T/preflight.sh" 's/^	-\*|\*\[!A-Za-z0-9_.+-\]\*|"")$/	*[!A-Za-z0-9_.+-]*|"")/' no_dash
help_first() { mkdir -p "$T/pl2"; cp "$1" "$T/pl2/Makefile"; [ "$( cd "$T/pl2" && make 2>&1 | head -1 )" = "purpose: application" ]; }
plant help-not-first "$T/Makefile" 's/^help:$/zz-first:\
	@echo not-help\
help:/' help_first

if [ "$rc" = 0 ]; then echo "makefile_contract_test.sh: all checks passed"; else echo "makefile_contract_test.sh: FAILED"; fi
exit $rc
