#!/bin/bash
#
# check_hardening.sh - verify binary hardening of macOS .app, iOS .ipa and
# Android .apk/.aab packages. Treats the package as untrusted input.
#
# Usage:  check_hardening.sh <App.app | App.ipa | App.apk | App.aab>
#
# Environment (all optional):
#   HARDEN_ONLY=<glob>             only check binaries whose file name matches
#                                  (default: every binary; the macOS/iOS main
#                                  executable is always checked)
#   HARDEN_STRICT=1                treat WARN as failure
#   HARDEN_MAX_UNPACKED_BYTES=<n>  refuse archives larger than n bytes unpacked
#                                  (default 4 GiB, zip-bomb guard)
#   LLVM_READELF=<absolute path>   readelf used for ELF checks
#   ANDROID_NDK_HOME / ANDROID_NDK_ROOT / ANDROID_HOME / ANDROID_SDK_ROOT
#                                  used to locate llvm-readelf, aapt2, apksigner
#
# Exit codes: 0 = no FAIL, 1 = at least one FAIL (or WARN with HARDEN_STRICT=1),
#             2 = usage, unsafe input or tool error.

set -Eeuo pipefail
shopt -s nullglob
umask 077
export PATH="/usr/bin:/bin:/usr/sbin:/sbin"
export LC_ALL=C
IFS=$'\n\t'

readonly __A_ONLY="${HARDEN_ONLY:-*}"
readonly __A_STRICT="${HARDEN_STRICT:-0}"
readonly __A_MAX_UNPACKED_BYTES="${HARDEN_MAX_UNPACKED_BYTES:-4294967296}"
readonly __A_PLISTBUDDY="/usr/libexec/PlistBuddy"

__A_FAILS=0
__A_WARNS=0
__A_TMP_DIR=""
__A_ROOT_DIR=""
__A_READELF=""


# --------------------------
# @fDie
# @description Print an error message to stderr and terminate the script.
#   Used for usage errors, unsafe input and missing tools, where continuing
#   would give an incomplete or misleading report.
# @arg $@ string Error message.
# @stderr "ERROR: <message>".
# @exitcode 2 Always (terminates the script).

fDie() {

	printf 'ERROR: %s\n' "$*" >&2; exit 2;
}


# --------------------------
# @fPass
# @description Report a check that passed.
# @arg $@ string Check label.
# @stdout "[PASS] <label>".
# @exitcode 0 Always.

fPass() {

	printf '[PASS] %s\n' "$*";
}


# --------------------------
# @fFail
# @description Report a check that failed and count it. Any FAIL makes
#   the script exit with code 1 at the end.
# @arg $@ string Check label or failure reason.
# @set __A_FAILS int Incremented by one.
# @stdout "[FAIL] <label>".
# @exitcode 0 Always.

fFail() {

	printf '[FAIL] %s\n' "$*"; __A_FAILS=$((__A_FAILS + 1));
}


# --------------------------
# @fWarn
# @description Report a check that needs review and count it. WARN only
#   fails the run when HARDEN_STRICT=1.
# @arg $@ string Check label or warning text.
# @set __A_WARNS int Incremented by one.
# @stdout "[WARN] <label>".
# @exitcode 0 Always.

fWarn() {

	printf '[WARN] %s\n' "$*"; __A_WARNS=$((__A_WARNS + 1));
}


# --------------------------
# @fInfo
# @description Print an informational line that does not affect the result.
# @arg $@ string Message.
# @stdout "[INFO] <message>".
# @exitcode 0 Always.

fInfo() {

	printf '[INFO] %s\n' "$*";
}


# --------------------------
# @fCleanup
# @description EXIT trap handler: delete the private temporary directory
#   holding extracted package contents and entitlements. Does nothing if the
#   directory was never created.
# @noargs
# @exitcode 0 Directory removed or nothing to remove.
# @exitcode >0 rm failed.
# shellcheck disable=SC2329  # invoked via trap

fCleanup() {

	if [[ -n "$__A_TMP_DIR" && -d "$__A_TMP_DIR" ]]; then
		rm -rf -- "$__A_TMP_DIR"
	fi
}


# --------------------------
trap fCleanup EXIT
trap 'exit 130' INT TERM
trap 'printf "ERROR: unexpected failure at line %s\n" "$LINENO" >&2' ERR


# --------------------------
# @fHas
# @description Test text against an extended regular expression. The text
#   is fed through a here-string rather than a pipe, so under pipefail there is
#   no SIGPIPE from an early-exiting grep -q (which caused false results in
#   the original "otool ... | grep -q" checks).
# @arg $1 string Extended regular expression.
# @arg $2 string Text to search (multi-line allowed; matched line by line).
# @exitcode 0 At least one line matches.
# @exitcode 1 No line matches.
# @exitcode 2 Invalid regular expression.

fHas() {

	grep -Eq -- "$1" <<<"$2";
}


# --------------------------
# @fNot
# @description Run a command and invert its exit status. Lets fCheck express
#   "this must be absent" checks.
# @arg $@ string Command and its arguments.
# @exitcode 0 The command failed.
# @exitcode 1 The command succeeded.
# shellcheck disable=SC2329  # invoked via check

fNot() {

	! "$@";
}

# --------------------------
# @fCheck
# @description Run a test command and report the result: PASS when the
#   command succeeds, otherwise the given reporter (fFail or fWarn) is called
#   with the same label, which also updates the FAIL/WARN counters.
# @arg $1 string Reporter used on failure: fFail or fWarn.
# @arg $2 string Check label shown in the report.
# @arg $@ string Test command and its arguments (from $3 on).
# @stdout One "[PASS]", "[FAIL]" or "[WARN]" line.
# @exitcode 0 Always (the outcome is recorded, not returned).

fCheck() {

	local __A_LEVEL="$1" __A_LABEL="$2"
	shift 2
	if "$@"; then fPass "$__A_LABEL"; else "$__A_LEVEL" "$__A_LABEL"; fi
}


# --------------------------
# @fNeed
# @description Make sure a required tool exists in the trusted PATH
#   (/usr/bin:/bin:/usr/sbin:/sbin), so no binary from a user-writable
#   directory is ever run.
# @arg $1 string Tool name.
# @stderr Error message if the tool is missing.
# @exitcode 0 Tool found.
# @exitcode 2 Tool missing (terminates the script via fDie).

fNeed() {

	command -v -- "$1" >/dev/null 2>&1 || fDie "required tool '$1' not found in trusted PATH ($PATH)"
}


# --------------------------
# @fFirstExec
# @description Select the first candidate that is an absolute path to an
#   existing executable regular file. Relative paths are ignored so a tool can
#   never be resolved from the current directory.
# @arg $@ string Candidate paths, in order of preference.
# @stdout Path of the first suitable candidate.
# @exitcode 0 A candidate was found.
# @exitcode 1 No candidate is suitable.

fFirstExec() {

	local __A_C
	for __A_C in "$@"; do
		if [[ "$__A_C" == /* && -f "$__A_C" && -x "$__A_C" ]]; then
			printf '%s\n' "$__A_C"
			return 0
		fi
	done
	return 1
}


# --------------------------
# @fSelected
# @description Decide whether a binary is in scope, by matching its file
#   name (not its path) against the HARDEN_ONLY glob.
# @arg $1 string Path to the binary.
# @exitcode 0 File name matches __A_ONLY.
# @exitcode 1 File name does not match.

fSelected() {

	local __A_NAME="${1##*/}"
	# shellcheck disable=SC2053  # glob match is intended
	[[ "$__A_NAME" == $__A_ONLY ]]
}


# --------------------------
# @fRel
# @description Shorten a path for the report by removing the package root
#   (the .app or the temporary extraction directory).
# @arg $1 string Absolute path inside __A_ROOT_DIR.
# @stdout Path relative to __A_ROOT_DIR, without a trailing newline.
# @exitcode 0 Always.

fRel() { printf '%s' "${1#"$__A_ROOT_DIR"/}"; }


# ---------------------------------------------------------------------------
# Untrusted archive extraction
# ---------------------------------------------------------------------------

# --------------------------
# @fSafeUnzip
# @description Extract an untrusted zip archive (.ipa, .apk, .aab) safely.
#   Before anything is written it rejects entries with absolute or "../"
#   paths or backslashes (zip slip), symbolic-link entries, archives whose
#   unpacked size exceeds HARDEN_MAX_UNPACKED_BYTES (zip bomb) and archives
#   that fail the CRC integrity test. After extraction it verifies that no
#   symbolic link exists in the destination.
# @arg $1 string Absolute path to the archive.
# @arg $2 string Destination directory (created if missing).
# @arg $@ string Optional unzip patterns limiting what is extracted (from $3 on).
# @stderr Error message when the archive is unsafe or extraction fails.
# @exitcode 0 Archive extracted (patterns matching nothing is not an error).
# @exitcode 2 Unsafe archive or unzip error (terminates the script via fDie).

fSafeUnzip() {

	local __A_ARCHIVE="$1" __A_DEST="$2"
	shift 2
	local __A_NAMES __A_LISTING __A_TOTALS __A_TOTAL __A_RC=0
	fNeed unzip

	__A_NAMES=$(unzip -Z1 "$__A_ARCHIVE") || fDie "cannot list archive: $__A_ARCHIVE"
	# shellcheck disable=SC1003  # literal backslash in regex
	if fHas '^/|(^|/)\.\.(/|$)|\\' "$__A_NAMES"; then
		fDie "archive contains absolute or parent-relative paths: $__A_ARCHIVE"
	fi

	__A_LISTING=$(unzip -Z "$__A_ARCHIVE") || fDie "cannot list archive: $__A_ARCHIVE"
	if fHas '^l' "$__A_LISTING"; then
		fDie "archive contains symbolic links: $__A_ARCHIVE"
	fi

	__A_TOTALS=$(unzip -Zt "$__A_ARCHIVE") || fDie "cannot read archive totals: $__A_ARCHIVE"
	__A_TOTAL=$(awk '{ for (i = 1; i < NF - 1; i++) if ($(i + 1) == "bytes" && $(i + 2) == "uncompressed,") print $i }' <<<"$__A_TOTALS")
	[[ "$__A_TOTAL" =~ ^[0-9]+$ ]] || fDie "cannot determine unpacked size of $__A_ARCHIVE"
	if (( __A_TOTAL > __A_MAX_UNPACKED_BYTES )); then
		fDie "unpacked size $__A_TOTAL exceeds limit $__A_MAX_UNPACKED_BYTES: $__A_ARCHIVE"
	fi

	unzip -tqq "$__A_ARCHIVE" >/dev/null || fDie "archive integrity test failed: $__A_ARCHIVE"

	mkdir -p -- "$__A_DEST"
	unzip -qq -o "$__A_ARCHIVE" "$@" -d "$__A_DEST" || __A_RC=$?
	# 11 = no entries matched the patterns; reported later as "no libraries".
	if (( __A_RC != 0 && __A_RC != 11 )); then
		fDie "unzip failed with code $__A_RC: $__A_ARCHIVE"
	fi
	if [[ -n "$(find "$__A_DEST" -type l -print -quit)" ]]; then
		fDie "symbolic links appeared after extraction: $__A_ARCHIVE"
	fi
}


# ---------------------------------------------------------------------------
# Mach-O (macOS / iOS)
# ---------------------------------------------------------------------------

# --------------------------
# @fIsMacho
# @description Detect whether a file is a Mach-O binary (thin or universal)
#   using file(1), so resources and scripts inside a bundle are skipped.
# @arg $1 string Path to the file.
# @exitcode 0 File is Mach-O.
# @exitcode 1 File is not Mach-O or cannot be read.

fIsMacho() {

	local __A_DESC
	__A_DESC=$(file -b -- "$1") || return 1
	[[ "$__A_DESC" == *Mach-O* ]]
}


# --------------------------
# @fLoadValues
# @description Extract the values of one field from every load command of a
#   given type in "otool -l" output, e.g. the path of each LC_RPATH or the name
#   of each LC_LOAD_DYLIB. The trailing "(offset N)" is removed and paths
#   containing spaces are kept intact.
# @arg $1 string Output of "otool -l" for one architecture.
# @arg $2 string Load command name, e.g. LC_RPATH.
# @arg $3 string Field name, e.g. path, name or cryptid.
# @stdout One value per line (nothing if the command is absent).
# @exitcode 0 Always.

fLoadValues() {

	awk -v cmd="$2" -v key="$3" '
		$1 == "cmd" { in_cmd = ($2 == cmd); next }
		in_cmd && $1 == key {
			sub(/^[[:space:]]*[^[:space:]]+[[:space:]]+/, "")
			sub(/[[:space:]]+\(offset [0-9]+\)[[:space:]]*$/, "")
			print
			in_cmd = 0
		}' <<<"$1"
}


# --------------------------
# @fPlistGet
# @description Read a value from a property list (XML or binary) with
#   PlistBuddy. Keys are separated by ":", so dotted entitlement keys such as
#   com.apple.security.app-sandbox are read correctly.
# @arg $1 string Path to the plist file.
# @arg $2 string Key path, e.g. NSAppTransportSecurity:NSAllowsArbitraryLoads.
# @stdout The value as printed by PlistBuddy.
# @exitcode 0 Key exists.
# @exitcode 1 Key missing or file unreadable.

fPlistGet() {

	"$__A_PLISTBUDDY" -c "Print :$2" "$1" 2>/dev/null;
}


# --------------------------
# @fPlistIsTrue
# @description Test whether a plist key is the boolean true. A missing key
#   counts as false.
# @arg $1 string Path to the plist file.
# @arg $2 string Key path (":" separated).
# @exitcode 0 Value is true.
# @exitcode 1 Value is false, not boolean or missing.

fPlistIsTrue() {

	[[ "$(fPlistGet "$1" "$2" || true)" == "true" ]];
}


# --------------------------
# @fCheckMacho
# @description Check the hardening of one Mach-O binary, separately for every
#   architecture slice: PIE (executables only), no executable stack, code
#   signature load command, stack canaries, FORTIFY_SOURCE imports, unsafe libc
#   imports, rpaths and dylib paths confined to the bundle or the system
#   (dylib hijacking), weak dylibs and, for the iOS main executable, FairPlay
#   encryption. Finally reports the number of exported global symbols.
# @arg $1 string Absolute path to the binary.
# @arg $2 string Platform: macos or ios.
# @arg $3 string Role: main (bundle executable) or nested (framework, plugin...).
# @stdout Check results.
# @exitcode 0 Always (results are counted by fFail/fWarn).

fCheckMacho() {

	local __A_BIN="$1" __A_PLATFORM="$2" __A_ROLE="$3"
	local __A_ARCHS __A_ARCH __A_HDR __A_LOADS __A_UNDEF __A_FORTIFY __A_FOUND __A_P __A_BAD
	local -a __A_ARCH_LIST

	echo "=== Mach-O ($__A_ROLE): $(fRel "$__A_BIN") ==="
	__A_ARCHS=$(lipo -archs "$__A_BIN") || { fFail "lipo cannot read architectures"; return 0; }
	IFS=' ' read -r -a __A_ARCH_LIST <<<"$__A_ARCHS"

	# Every slice of a universal binary is checked, not just the first one.
	for __A_ARCH in "${__A_ARCH_LIST[@]}"; do
		__A_HDR=$(otool -arch "$__A_ARCH" -hv "$__A_BIN") || { fFail "[$__A_ARCH] otool -hv failed"; continue; }
		__A_LOADS=$(otool -arch "$__A_ARCH" -l "$__A_BIN") || { fFail "[$__A_ARCH] otool -l failed"; continue; }
		__A_UNDEF=$(nm -u -arch "$__A_ARCH" "$__A_BIN" 2>/dev/null) || __A_UNDEF=""

		if fHas '[[:space:]]EXECUTE[[:space:]]' "$__A_HDR"; then
			fCheck fFail "[$__A_ARCH] PIE" fHas '[[:space:]]PIE([[:space:]]|$)' "$__A_HDR"
		fi
		fCheck fFail "[$__A_ARCH] stack not executable (no MH_ALLOW_STACK_EXECUTION)" \
			fNot fHas '[[:space:]]ALLOW_STACK_EXECUTION([[:space:]]|$)' "$__A_HDR"
		fCheck fFail "[$__A_ARCH] LC_CODE_SIGNATURE present" \
			fHas '^[[:space:]]*cmd LC_CODE_SIGNATURE$' "$__A_LOADS"
		fCheck fFail "[$__A_ARCH] stack canary (___stack_chk_fail)" \
			fHas '^___stack_chk_(fail|guard)$' "$__A_UNDEF"

		# The old "_chk" grep also matched ___stack_chk_fail, so FORTIFY
		# always "passed" whenever canaries were on.
		__A_FORTIFY=$(grep -E '^___[A-Za-z0-9_]+_chk$' <<<"$__A_UNDEF" | grep -Evc '^___stack_chk_(fail|guard)$' || true)
		if (( __A_FORTIFY > 0 )); then
			fPass "[$__A_ARCH] FORTIFY_SOURCE ($__A_FORTIFY *_chk imports)"
		else
			fWarn "[$__A_ARCH] FORTIFY_SOURCE: no *_chk imports"
		fi

		__A_FOUND=""
		for __A_P in _gets _strcpy _strcat _sprintf _vsprintf _system _popen _mktemp _tmpnam _tempnam; do
			if grep -Fxq -- "$__A_P" <<<"$__A_UNDEF"; then __A_FOUND+=" ${__A_P#_}"; fi
		done
		if [[ -n "$__A_FOUND" ]]; then
			fWarn "[$__A_ARCH] unsafe libc imports:$__A_FOUND"
		else
			fPass "[$__A_ARCH] no unsafe libc imports"
		fi

		# Dylib hijacking: rpaths and absolute dylib paths outside bundle/system.
		__A_BAD=0
		while IFS= read -r __A_P; do
			case "$__A_P" in
				''|@executable_path/*|@loader_path/*|/usr/lib/*|/System/*) ;;
				*) fFail "[$__A_ARCH] rpath outside bundle/system: $__A_P"; __A_BAD=1 ;;
			esac
		done < <(fLoadValues "$__A_LOADS" LC_RPATH path)
		while IFS= read -r __A_P; do
			case "$__A_P" in
				''|@rpath/*|@executable_path/*|@loader_path/*|/usr/lib/*|/System/*) ;;
				*) fFail "[$__A_ARCH] links dylib outside bundle/system: $__A_P"; __A_BAD=1 ;;
			esac
		done < <(fLoadValues "$__A_LOADS" LC_LOAD_DYLIB name; fLoadValues "$__A_LOADS" LC_REEXPORT_DYLIB name)
		if (( __A_BAD == 0 )); then fPass "[$__A_ARCH] rpaths and dylib paths confined to bundle/system"; fi

		while IFS= read -r __A_P; do
			if [[ -n "$__A_P" ]]; then fWarn "[$__A_ARCH] weak dylib (silently skipped if missing): $__A_P"; fi
		done < <(fLoadValues "$__A_LOADS" LC_LOAD_WEAK_DYLIB name)

		if [[ "$__A_PLATFORM" == ios && "$__A_ROLE" == main ]]; then
			__A_P=$(fLoadValues "$__A_LOADS" LC_ENCRYPTION_INFO_64 cryptid; fLoadValues "$__A_LOADS" LC_ENCRYPTION_INFO cryptid)
			if [[ "$__A_P" == 1 ]]; then
				fPass "[$__A_ARCH] FairPlay encrypted"
			else
				fInfo "[$__A_ARCH] not FairPlay encrypted (normal before App Store processing)"
			fi
		fi
	done

	__A_P=$(nm -gU "$__A_BIN" 2>/dev/null | wc -l | tr -d ' ') || __A_P="?"
	fInfo "exported global symbols: $__A_P"
}


# --------------------------
# @fCheckAppleBundle
# @description Check bundle-level protections: the code signature verifies
#   (--deep --strict) and is not ad-hoc; on macOS the hardened runtime is on;
#   get-task-allow is not granted (not debuggable); on macOS no entitlement
#   weakens the hardened runtime and the App Sandbox is enabled; App Transport
#   Security does not allow arbitrary loads. Entitlements are written to a
#   file in __A_TMP_DIR.
# @arg $1 string Absolute path to the .app bundle.
# @arg $2 string Platform: macos or ios.
# @arg $3 string Path to the bundle's Info.plist.
# @arg $4 string Path to the main executable.
# @stdout Check results.
# @exitcode 0 Always (results are counted by fFail/fWarn).

fCheckAppleBundle() {

	local __A_BUNDLE="$1" __A_PLATFORM="$2" __A_PLIST="$3" __A_MAIN="$4"
	local __A_SIG __A_KEY __A_ENT="$__A_TMP_DIR/entitlements.plist"

	echo "=== Bundle: ${__A_BUNDLE##*/} ($__A_PLATFORM) ==="
	fCheck fFail "code signature valid (codesign --verify --deep --strict)" \
		codesign --verify --deep --strict "$__A_BUNDLE"

	__A_SIG=$(codesign -dv --verbose=4 "$__A_BUNDLE" 2>&1) || __A_SIG=""
	fCheck fFail "not ad-hoc signed" fNot fHas 'Signature=adhoc' "$__A_SIG"
	if [[ "$__A_PLATFORM" == macos ]]; then
		fCheck fFail "hardened runtime enabled" fHas 'flags=0x[0-9a-f]+\([^)]*runtime' "$__A_SIG"
	fi

	if { codesign -d --entitlements - --xml "$__A_MAIN" >"$__A_ENT" 2>/dev/null ||
	     codesign -d --entitlements :- "$__A_MAIN" >"$__A_ENT" 2>/dev/null; } && [[ -s "$__A_ENT" ]]; then
		fCheck fFail "get-task-allow not granted (not debuggable)" fNot fPlistIsTrue "$__A_ENT" get-task-allow
		if [[ "$__A_PLATFORM" == macos ]]; then
			for __A_KEY in com.apple.security.get-task-allow \
			           com.apple.security.cs.allow-unsigned-executable-memory \
			           com.apple.security.cs.disable-executable-page-protection \
			           com.apple.security.cs.disable-library-validation \
			           com.apple.security.cs.allow-dyld-environment-variables; do
				fCheck fFail "entitlement not granted: $__A_KEY" fNot fPlistIsTrue "$__A_ENT" "$__A_KEY"
			done
			if fPlistIsTrue "$__A_ENT" com.apple.security.cs.allow-jit; then
				fWarn "entitlement granted: com.apple.security.cs.allow-jit (only needed for QML JIT)"
			fi
			fCheck fWarn "App Sandbox enabled" fPlistIsTrue "$__A_ENT" com.apple.security.app-sandbox
		fi
	elif [[ "$__A_PLATFORM" == ios ]]; then
		fWarn "could not read entitlements of $(fRel "$__A_MAIN")"
	else
		fInfo "no entitlements"
	fi

	fCheck fFail "ATS: NSAllowsArbitraryLoads not enabled" \
		fNot fPlistIsTrue "$__A_PLIST" NSAppTransportSecurity:NSAllowsArbitraryLoads
	for __A_KEY in NSAllowsArbitraryLoadsInWebContent NSAllowsArbitraryLoadsForMedia; do
		if fPlistIsTrue "$__A_PLIST" "NSAppTransportSecurity:$__A_KEY"; then fWarn "ATS: $__A_KEY enabled"; fi
	done
	if fPlistGet "$__A_PLIST" NSAppTransportSecurity:NSExceptionDomains >/dev/null; then
		fWarn "ATS: NSExceptionDomains present - review each exception"
	fi
}


# --------------------------
# @fRunApple
# @description Check a macOS or iOS .app bundle. The main executable is taken
#   from CFBundleExecutable in Info.plist and validated (plain file name, no
#   path components, not a symlink) because the plist is untrusted. Runs the
#   bundle checks and the Mach-O checks on the main executable, then on every
#   other Mach-O in the bundle (frameworks, plugins, app extensions) selected
#   by HARDEN_ONLY. Symlinks are never followed.
# @arg $1 string Absolute path to the .app bundle.
# @arg $2 string Platform: macos or ios.
# @stdout Check results.
# @stderr Error message on missing tools or a malformed bundle.
# @exitcode 0 Checks completed.
# @exitcode 2 Missing tool, Info.plist or executable, or unsafe executable name
#   (terminates the script via fDie).

fRunApple() {

	local __A_BUNDLE="$1" __A_PLATFORM="$2" __A_PLIST __A_EXE_DIR __A_EXE __A_MAIN __A_F
	local __A_NAME_RE='^[A-Za-z0-9._ +-]+$'

	fNeed otool; fNeed nm; fNeed lipo; fNeed codesign; fNeed file
	[[ -x "$__A_PLISTBUDDY" ]] || fDie "required tool not found: $__A_PLISTBUDDY"

	if [[ "$__A_PLATFORM" == macos ]]; then
		__A_PLIST="$__A_BUNDLE/Contents/Info.plist"; __A_EXE_DIR="$__A_BUNDLE/Contents/MacOS"
	else
		__A_PLIST="$__A_BUNDLE/Info.plist"; __A_EXE_DIR="$__A_BUNDLE"
	fi
	[[ -f "$__A_PLIST" && ! -L "$__A_PLIST" ]] || fDie "Info.plist missing or a symlink: $__A_PLIST"

	# Executable name comes from untrusted Info.plist: no path components.
	__A_EXE=$(fPlistGet "$__A_PLIST" CFBundleExecutable) || fDie "CFBundleExecutable missing in $__A_PLIST"
	[[ "$__A_EXE" =~ $__A_NAME_RE && "$__A_EXE" != "." && "$__A_EXE" != ".." ]] || fDie "unsafe CFBundleExecutable value"
	__A_MAIN="$__A_EXE_DIR/$__A_EXE"
	[[ -f "$__A_MAIN" && ! -L "$__A_MAIN" ]] || fDie "main executable missing or a symlink: $__A_MAIN"

	fCheckAppleBundle "$__A_BUNDLE" "$__A_PLATFORM" "$__A_PLIST" "$__A_MAIN"
	fCheckMacho "$__A_MAIN" "$__A_PLATFORM" main

	# Frameworks, plugins, app extensions: every Mach-O in the bundle.
	while IFS= read -r -d '' __A_F; do
		if [[ "$__A_F" == "$__A_MAIN" ]]; then continue; fi
		fSelected "$__A_F" || continue
		fIsMacho "$__A_F" || continue
		fCheckMacho "$__A_F" "$__A_PLATFORM" nested
	done < <(find "$__A_BUNDLE" -type f -print0)
}


# ---------------------------------------------------------------------------
# ELF (Android)
# ---------------------------------------------------------------------------

# --------------------------
# @fFindNdkReadelf
# @description Locate llvm-readelf in an Android NDK installed inside the
#   Android SDK given by ANDROID_HOME. NDKs installed side by side in
#   <sdk>/ndk/<version> are tried from the newest version down (numeric
#   version sort, so 27.x wins over 25.x); the legacy <sdk>/ndk-bundle is
#   tried last. Any host prebuilt directory (darwin-x86_64, linux-x86_64...)
#   is accepted. Only absolute paths to executable regular files are returned.
# @arg $1 string Android SDK directory (usually "$ANDROID_HOME"); may be empty.
# @stdout Absolute path to llvm-readelf.
# @exitcode 0 llvm-readelf found.
# @exitcode 1 SDK directory empty, no NDK installed or no llvm-readelf in it.

fFindNdkReadelf() {

	local __A_SDK="$1" __A_D
	[[ -n "$__A_SDK" ]] || return 1
	while IFS=$'\t' read -r _ __A_D; do
		if fFirstExec "$__A_D"/toolchains/llvm/prebuilt/*/bin/llvm-readelf; then return 0; fi
	done < <(for __A_D in "$__A_SDK"/ndk/*; do printf '%s\t%s\n' "${__A_D##*/}" "$__A_D"; done |
	         sort -t. -k1,1nr -k2,2nr -k3,3nr)
	fFirstExec "$__A_SDK"/ndk-bundle/toolchains/llvm/prebuilt/*/bin/llvm-readelf
}

# --------------------------
# @fFindReadelf
# @description Locate the readelf used for ELF checks. LLVM_READELF wins
#   when set and must then be valid; otherwise the Android NDK
#   (ANDROID_NDK_HOME, ANDROID_NDK_ROOT, then the newest NDK inside
#   ANDROID_HOME via fFindNdkReadelf, then ANDROID_SDK_ROOT/ndk), Homebrew
#   LLVM and /usr/bin are searched in that order. Only absolute paths are accepted.
# @noargs
# @set __A_READELF string Absolute path to the selected readelf.
# @stdout "[INFO] readelf: <path>" when found by search.
# @stderr Error message if none is found.
# @exitcode 0 readelf found.
# @exitcode 2 LLVM_READELF invalid or no readelf found (terminates via fDie).

fFindReadelf() {

	if [[ -n "${LLVM_READELF:-}" ]]; then
		__A_READELF=$(fFirstExec "$LLVM_READELF") || fDie "LLVM_READELF must be an absolute path to an executable"
		return 0
	fi
	__A_READELF=$(fFirstExec \
		"${ANDROID_NDK_HOME:-/nonexistent}"/toolchains/llvm/prebuilt/*/bin/llvm-readelf \
		"${ANDROID_NDK_ROOT:-/nonexistent}"/toolchains/llvm/prebuilt/*/bin/llvm-readelf) ||
	__A_READELF=$(fFindNdkReadelf "${ANDROID_HOME:-}") ||
	__A_READELF=$(fFirstExec \
		"${ANDROID_SDK_ROOT:-/nonexistent}"/ndk/*/toolchains/llvm/prebuilt/*/bin/llvm-readelf \
		/opt/homebrew/opt/llvm/bin/llvm-readelf \
		/usr/local/opt/llvm/bin/llvm-readelf \
		/usr/bin/llvm-readelf \
		/usr/bin/readelf) || fDie "no readelf found; set LLVM_READELF to an absolute path"
	fInfo "readelf: $__A_READELF"
}

# --------------------------
# @fFindSdkTool
# @description Locate an Android SDK build tool (aapt2, apksigner) in
#   ANDROID_HOME or ANDROID_SDK_ROOT, preferring the newest build-tools
#   version (numeric version sort).
# @arg $1 string Tool name.
# @stdout Absolute path to the tool.
# @exitcode 0 Tool found.
# @exitcode 1 SDK not configured or tool not found.
fFindSdkTool() {

	local __A_NAME="$1" __A_SDK __A_D
	for __A_SDK in "${ANDROID_HOME:-}" "${ANDROID_SDK_ROOT:-}"; do
		[[ -n "$__A_SDK" ]] || continue
		while IFS=$'\t' read -r _ __A_D; do
			if fFirstExec "$__A_D/$__A_NAME"; then return 0; fi
		done < <(for __A_D in "$__A_SDK"/build-tools/*; do printf '%s\t%s\n' "${__A_D##*/}" "$__A_D"; done |
		         sort -t. -k1,1nr -k2,2nr -k3,3nr)
	done
	return 1
}

# --------------------------
# @fCheckElf
# @description Check the hardening of one ELF shared library: ELF type DYN,
#   no text relocations, RELRO, BIND_NOW (full RELRO), non-executable stack
#   (PT_GNU_STACK present without E), no writable and executable LOAD segment,
#   no RPATH/RUNPATH, stack canaries, FORTIFY_SOURCE imports, unsafe libc
#   imports, stripped symbol table and no debug sections.
# @arg $1 string Absolute path to the .so file.
# @stdout Check results.
# @exitcode 0 Always (results are counted by fFail/fWarn).

fCheckElf() {

	local __A_SO="$1" __A_HDR __A_PROG __A_DYN __A_SYMS __A_SECS __A_NAMES __A_FORTIFY __A_FOUND __A_P

	echo "=== ELF: $(fRel "$__A_SO") ==="
	__A_HDR=$("$__A_READELF" -hW "$__A_SO" 2>/dev/null) || { fFail "readelf cannot parse file"; return 0; }
	__A_PROG=$("$__A_READELF" -lW "$__A_SO")
	__A_DYN=$("$__A_READELF" -dW "$__A_SO")
	__A_SYMS=$("$__A_READELF" --dyn-syms -W "$__A_SO")
	__A_SECS=$("$__A_READELF" -SW "$__A_SO")
	fInfo "$(awk -F': *' '/Machine:/ { print "machine: " $2 }' <<<"$__A_HDR")"

	fCheck fFail "ELF type DYN (position independent)" fHas '^[[:space:]]*Type:[[:space:]]+DYN' "$__A_HDR"
	fCheck fFail "no text relocations (TEXTREL)" fNot fHas '\(TEXTREL\)|\(FLAGS\).*TEXTREL' "$__A_DYN"
	fCheck fFail "RELRO (PT_GNU_RELRO)" fHas '^[[:space:]]*GNU_RELRO[[:space:]]' "$__A_PROG"
	# The old "BIND_NOW|NOW" pattern matched any line containing NOW.
	fCheck fFail "BIND_NOW (full RELRO)" \
		fHas '\(BIND_NOW\)|\(FLAGS\).*BIND_NOW|\(FLAGS_1\).*[[:space:]]NOW([[:space:]]|$)' "$__A_DYN"

	__A_P=$(awk '$1 == "GNU_STACK" { print $7 }' <<<"$__A_PROG")
	if [[ -z "$__A_P" ]]; then
		fFail "NX stack: PT_GNU_STACK missing"
	elif [[ "$__A_P" == *E* ]]; then
		fFail "NX stack: stack is executable ($__A_P)"
	else
		fPass "NX stack"
	fi
	fCheck fFail "no writable+executable LOAD segment" \
		fNot fHas '^[[:space:]]*LOAD[[:space:]].*[[:space:]]RWE[[:space:]]' "$__A_PROG"
	fCheck fFail "no RPATH/RUNPATH" fNot fHas '\((RPATH|RUNPATH)\)' "$__A_DYN"

	__A_NAMES=$(awk 'NF >= 8 && $1 ~ /^[0-9]+:$/ { n = $8; sub(/@.*/, "", n); print n }' <<<"$__A_SYMS")
	fCheck fFail "stack canary (__stack_chk_fail)" fHas '^__stack_chk_(fail|guard)$' "$__A_NAMES"

	__A_FORTIFY=$(grep -E '^__[A-Za-z0-9_]+_chk$' <<<"$__A_NAMES" | grep -Evc '^__stack_chk_(fail|guard)$' || true)
	if (( __A_FORTIFY > 0 )); then
		fPass "FORTIFY_SOURCE ($__A_FORTIFY *_chk imports)"
	else
		fWarn "FORTIFY_SOURCE: no *_chk imports"
	fi

	__A_FOUND=""
	for __A_P in gets strcpy strcat sprintf vsprintf system popen mktemp tmpnam tempnam; do
		if grep -Fxq -- "$__A_P" <<<"$__A_NAMES"; then __A_FOUND+=" $__A_P"; fi
	done
	if [[ -n "$__A_FOUND" ]]; then fWarn "unsafe libc imports:$__A_FOUND"; else fPass "no unsafe libc imports"; fi

	fCheck fWarn "stripped (.symtab absent)" fNot fHas '[[:space:]]\.symtab[[:space:]]' "$__A_SECS"
	fCheck fWarn "no debug info (.debug_* absent)" fNot fHas '[[:space:]]\.debug_' "$__A_SECS"
}


# --------------------------
# @fCheckApkMeta
# @description Check APK-level protections with Android SDK tools when they
#   are available. With aapt2: android:debuggable, usesCleartextTraffic and
#   testOnly are not true, allowBackup is explicitly false, and a
#   networkSecurityConfig is reported for review. With apksigner: the signature
#   verifies, uses scheme v2 or newer (not v1 only, Janus) and is not the
#   Android debug certificate. A missing tool is reported as WARN.
# @arg $1 string Absolute path to the .apk file.
# @stdout Check results.
# @exitcode 0 Always (results are counted by fFail/fWarn).

fCheckApkMeta() {

	local __A_PKG="$1" __A_AAPT2 __A_APKSIGNER __A_XML __A_OUT
	local __A_T='\([^)]*\)=(true|.*0xffffffff)'

	echo "=== APK manifest and signature ==="
	if __A_AAPT2=$(fFindSdkTool aapt2); then
		if __A_XML=$("$__A_AAPT2" dump xmltree --file AndroidManifest.xml "$__A_PKG" 2>/dev/null); then
			fCheck fFail "android:debuggable not true" fNot fHas ":debuggable$__A_T" "$__A_XML"
			fCheck fFail "android:usesCleartextTraffic not true" fNot fHas ":usesCleartextTraffic$__A_T" "$__A_XML"
			fCheck fFail "android:testOnly not true" fNot fHas ":testOnly$__A_T" "$__A_XML"
			fCheck fWarn "android:allowBackup explicitly false" \
				fHas ':allowBackup\([^)]*\)=(false|.*0x0+$)' "$__A_XML"
			if fHas ':networkSecurityConfig' "$__A_XML"; then
				fInfo "networkSecurityConfig present - review it"
			fi
		else
			fFail "aapt2 cannot read AndroidManifest.xml"
		fi
	else
		fWarn "aapt2 not found (set ANDROID_HOME); manifest not checked"
	fi

	if __A_APKSIGNER=$(fFindSdkTool apksigner); then
		if __A_OUT=$("$__A_APKSIGNER" verify --verbose --print-certs "$__A_PKG" 2>&1); then
			fPass "APK signature verifies"
			fCheck fFail "signed with scheme v2 or newer (not v1-only)" \
				fHas 'Verified using v(2|3|3\.1|4) scheme[^:]*: true' "$__A_OUT"
			fCheck fFail "not signed with the Android debug certificate" fNot fHas 'CN=Android Debug' "$__A_OUT"
		elif fHas 'DOES NOT VERIFY' "$__A_OUT"; then
			fFail "APK signature does not verify"
		else
			fWarn "apksigner could not run (Java not in $PATH?); signature not checked"
		fi
	else
		fWarn "apksigner not found (set ANDROID_HOME); signature not checked"
	fi
}


# --------------------------
# @fRunAndroid
# @description Check an Android package. Extracts only native libraries
#   (lib/*.so for APK, */lib/*.so for every AAB module) with fSafeUnzip, runs
#   the ELF checks on each library selected by HARDEN_ONLY and fails when none
#   is found. Runs the manifest and signature checks for APK; for AAB they are
#   reported as not checked.
# @arg $1 string Absolute path to the .apk or .aab file.
# @arg $2 string Package kind: apk or aab.
# @set __A_ROOT_DIR string Extraction directory.
# @stdout Check results.
# @exitcode 0 Checks completed.
# @exitcode 2 No readelf or unsafe archive (terminates the script via fDie).

fRunAndroid() {

	local __A_PKG="$1" __A_KIND="$2" __A_DEST="$__A_TMP_DIR/pkg" __A_SO __A_COUNT=0

	fFindReadelf
	__A_ROOT_DIR="$__A_DEST"
	if [[ "$__A_KIND" == apk ]]; then
		fSafeUnzip "$__A_PKG" "$__A_DEST" 'lib/*.so'
	else
		fSafeUnzip "$__A_PKG" "$__A_DEST" '*/lib/*.so'
	fi

	while IFS= read -r -d '' __A_SO; do
		fSelected "$__A_SO" || continue
		__A_COUNT=$((__A_COUNT + 1))
		fCheckElf "$__A_SO"
	done < <(find "$__A_DEST" -type f -name '*.so' -print0)
	if (( __A_COUNT == 0 )); then fFail "no native libraries found (HARDEN_ONLY=$__A_ONLY)"; fi

	if [[ "$__A_KIND" == apk ]]; then
		fCheckApkMeta "$__A_PKG"
	else
		fWarn "AAB: manifest and signature not checked - run this on the APKs bundletool builds"
	fi
}


# ---------------------------------------------------------------------------

# --------------------------
# @fMain
# @description Entry point. Validates the arguments and the HARDEN_*
#   settings, resolves the package to an absolute physical path (so it can
#   never be read as an option), creates the private temporary directory,
#   dispatches by extension (.app, .ipa, .apk, .aab), prints the summary and
#   exits with the overall result. Never returns.
# @arg $1 string Path to the package.
# @set __A_TMP_DIR string Private temporary directory.
# @set __A_ROOT_DIR string Package root used for relative paths in the report.
# @stdout Check results and summary.
# @stderr Error message on usage, input or tool errors.
# @exitcode 0 No FAIL (and no WARN when HARDEN_STRICT=1).
# @exitcode 1 At least one FAIL, or a WARN when HARDEN_STRICT=1.
# @exitcode 2 Usage error, unsafe input or tool error.

fMain() {

	local __A_IN __A_DIR __A_PKG

	[[ $# -eq 1 ]] || fDie "usage: ${0##*/} <App.app | App.ipa | App.apk | App.aab>"
	[[ "$__A_STRICT" =~ ^[01]$ ]] || fDie "HARDEN_STRICT must be 0 or 1"
	[[ "$__A_MAX_UNPACKED_BYTES" =~ ^[0-9]+$ ]] || fDie "HARDEN_MAX_UNPACKED_BYTES must be a number"

	# Absolute, physical path: nothing can be parsed as an option.
	__A_IN="${1%/}"
	[[ -e "$__A_IN" ]] || fDie "not found: $__A_IN"
	__A_DIR=$(cd -- "$(dirname -- "$__A_IN")" && pwd -P) || fDie "cannot resolve: $__A_IN"
	__A_PKG="$__A_DIR/$(basename -- "$__A_IN")"

	__A_TMP_DIR=$(mktemp -d "${TMPDIR:-/tmp}/hardening.XXXXXXXX") || fDie "mktemp failed"

	case "$__A_PKG" in
		*.app)
			[[ -d "$__A_PKG" ]] || fDie "not a bundle directory: $__A_PKG"
			__A_ROOT_DIR="$__A_PKG"
			if [[ -d "$__A_PKG/Contents" ]]; then fRunApple "$__A_PKG" macos; else fRunApple "$__A_PKG" ios; fi
			;;
		*.ipa)
			[[ -f "$__A_PKG" ]] || fDie "not a file: $__A_PKG"
			fSafeUnzip "$__A_PKG" "$__A_TMP_DIR/pkg"
			set -- "$__A_TMP_DIR"/pkg/Payload/*.app
			[[ $# -eq 1 && -d "$1" && ! -L "$1" ]] || fDie "expected exactly one Payload/*.app in $__A_PKG"
			__A_ROOT_DIR="$__A_TMP_DIR/pkg"
			fRunApple "$1" ios
			;;
		*.apk)
			[[ -f "$__A_PKG" ]] || fDie "not a file: $__A_PKG"
			fRunAndroid "$__A_PKG" apk
			;;
		*.aab)
			[[ -f "$__A_PKG" ]] || fDie "not a file: $__A_PKG"
			fRunAndroid "$__A_PKG" aab
			;;
		*)
			fDie "unsupported package format: $__A_PKG"
			;;
	esac

	echo "=== Summary: $__A_FAILS FAIL, $__A_WARNS WARN ==="
	if (( __A_FAILS > 0 )); then exit 1; fi
	if [[ "$__A_STRICT" == 1 ]] && (( __A_WARNS > 0 )); then exit 1; fi
	exit 0
}

fMain "$@"
