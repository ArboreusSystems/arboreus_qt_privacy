#!/usr/bin/env bash

# --------------------------
# Check that built libraries are obfuscated with APrivateObfuscation
# (macros A_OBFUSCATE and A_OBFUSCATE_X).
#
# Usage:
#   ./APrivateObfuscationCheck.sh [TARGET...] --input PATH [options]
#
# Example:
#   ./APrivateObfuscationCheck.sh ios --input ./build/Release --source ./MyLibrary
#
# Every library is classified by its content, so the input can be one file or
# any build directory. Release packages (.apk, .aab, .ipa) are unpacked. Two things are checked:
#   1. Readable text: the strings wrapped in the macros (taken from --source or
#      given with --string) must not be readable in the library as UTF-8,
#      UTF-16 or UTF-32 text.
#   2. Traces: names of ay::obfuscate or jm::xorstr are searched in the library.
# Every architecture of a universal (fat) file is checked separately.
#
# Exit codes:
#   0 Every checked library is obfuscated.
#   1 At least one library is not obfuscated, an explicitly requested target
#     has no library, or a --strict rule is broken.
#   2 Usage error, missing tool or nothing to check.
#   3 No library failed, but at least one can't be decided (1 with --strict).
# --------------------------

set -euo pipefail

export LC_ALL=C
export NO_COLOR=1
export TERM=dumb

# --------------------------
# Global variables
# --------------------------

__A_SCRIPT_NAME="$(basename "$0")"
__A_ALL_TARGETS="ios ios-simulator macos android-arm64-v8a android-armeabi-v7a"
__A_TARGETS=""
__A_TARGETS_EXPLICIT="no"
__A_INPUTS=()
__A_SOURCES=()
__A_STRINGS=()
__A_EXCLUDES=()
__A_OUTPUT_DIR="$(pwd)/ObfuscationReport"
__A_NDK_DIR=""
__A_LLVM_STRIP=""
__A_LLVM_STRIP_SEARCHED="no"
__A_TEMP_DIR=""
__A_LIST_FILE=""
__A_STRINGS_FILE=""
__A_STRINGS_COUNT=0
__A_RECORDS_FILE=""
__A_REPORT_FILE=""
__A_STRICT="no"
__A_FAIL_ON_DEBUG_STRINGS="no"
__A_JSON="no"
__A_TIME_MODE="seconds"
__A_TIMESTAMP=""
__A_LIBRARY_ID=0
__A_COUNT_OK=0
__A_COUNT_FAILED=0
__A_COUNT_UNKNOWN=0
__A_ERRORS=0

# Perl: read NUL separated paths from stdin, print
# "target<TAB>architecture<TAB>offset<TAB>size<TAB>note<TAB>path<TAB>shown path" for
# every architecture of every supported library or executable. The note is "encrypted"
# (App Store encryption) or "bitcode" (LTO objects) when text can't be found in the
# file, otherwise "-". Backslash, tab and line breaks in the paths are escaped.
# For an unpacked package the arguments are its temporary directory and the
# package path; the paths from stdin start with "./" and are relative to it.
read -r -d '' __A_PERL_CLASSIFY <<'PERL' || true
use strict; use warnings;
my %cpu = (0x0100000c => "arm64", 0x0200000c => "arm64_32", 0x01000007 => "x86_64", 7 => "i386", 12 => "arm");
my %sub = ("arm64/2" => "arm64e", "x86_64/8" => "x86_64h", "arm/9" => "armv7", "arm/11" => "armv7s", "arm/12" => "armv7k");
sub fArch {
	my ($c, $s) = @_;
	my $a = exists $cpu{$c} ? $cpu{$c} : "cpu_$c";
	my $k = $a . "/" . ($s & 0xffffff);
	return exists $sub{$k} ? $sub{$k} : $a;
}
sub fObject {
	my ($d, $o) = @_;
	return ("", "", "-") if length($$d) < $o + 32;
	my $m = substr($$d, $o, 4);
	return ("", "", "bitcode") if $m eq "BC\xc0\xde" || $m eq "\xde\xc0\x17\x0b";
	if ($m eq "\x7fELF") {
		my $e = unpack("v", substr($$d, $o + 18, 2));
		return $e == 183 ? ("android-arm64-v8a", "arm64-v8a", "-") : $e == 40 ? ("android-armeabi-v7a", "armeabi-v7a", "-") : ("", "", "-");
	}
	return ("", "", "-") if $m ne "\xcf\xfa\xed\xfe" && $m ne "\xce\xfa\xed\xfe";
	my ($c, $s, undef, $n) = unpack("VVVV", substr($$d, $o + 4, 16));
	my ($t, $a, $x) = ("", fArch($c, $s), "-");
	my $p = $o + ($m eq "\xcf\xfa\xed\xfe" ? 32 : 28);
	for (1 .. $n) {
		last if length($$d) < $p + 12;
		my ($k, $z, $v) = unpack("VVV", substr($$d, $p, 12));
		if ($k == 0x32 && $t eq "") { $t = $v == 1 ? "macos" : $v == 2 ? "ios" : $v == 7 ? "ios-simulator" : ""; }
		if ($k == 0x24 && $t eq "") { $t = "macos"; }
		if ($k == 0x25 && $t eq "") { $t = $a =~ /^(?:x86_64|i386)/ ? "ios-simulator" : "ios"; }
		if (($k == 0x21 || $k == 0x2c) && length($$d) >= $p + 20 && unpack("V", substr($$d, $p + 16, 4))) { $x = "encrypted"; }
		last if $z < 8;
		$p += $z;
	}
	return ($t, $a, $x);
}
sub fBinary {
	my ($d, $o, $e) = @_;
	return fObject($d, $o) if length($$d) < $o + 8 || substr($$d, $o, 8) ne "!<arch>\n";
	my $p = $o + 8;
	my ($t, $a, $x) = ("", "", "-");
	$e = length($$d) if $e > length($$d);
	while ($p + 60 <= $e) {
		my ($n, $s) = (substr($$d, $p, 16), substr($$d, $p + 48, 10));
		$s =~ s/\s+//g;
		last if $s !~ /^\d+$/;
		my ($u, $b, $y) = fObject($d, $p + 60 + ($n =~ m{^#1/(\d+)} ? $1 : 0));
		($t, $a) = ($u, $b) if $t eq "" && $u ne "";
		$x = $y if $y ne "-";
		$p += 60 + $s + ($s % 2);
	}
	return ($t, $a, $x);
}
my ($base, $package) = @ARGV;
$/ = "\0";
while (my $f = <STDIN>) {
	chomp $f;
	open(my $h, "<:raw", $f) or next;
	my $g = "";
	read($h, $g, 8);
	next if length($g) < 8;
	my $m = substr($g, 0, 4);
	my $fat = $m eq "\xca\xfe\xba\xbe" || $m eq "\xca\xfe\xba\xbf";
	next if $fat && unpack("N", substr($g, 4, 4)) > 30;
	next if !$fat && $g ne "!<arch>\n" && $m ne "\x7fELF" && $m ne "\xcf\xfa\xed\xfe" && $m ne "\xce\xfa\xed\xfe";
	my $d = do { local $/; seek($h, 0, 0); <$h> };
	my @r;
	if ($fat) {
		my $w = $m eq "\xca\xfe\xba\xbf";
		my $z = $w ? 32 : 20;
		for my $i (0 .. unpack("N", substr($d, 4, 4)) - 1) {
			last if length($d) < 8 + ($i + 1) * $z;
			my ($c, $u, $o, $s) = unpack($w ? "NNQ>Q>" : "NNNN", substr($d, 8 + $i * $z, $z));
			my ($t, undef, $x) = fBinary(\$d, $o, $o + $s);
			push @r, [$t, fArch($c, $u), $o, $s, $x];
		}
		# A part without platform information belongs to the platform of the others,
		# but Intel parts next to iOS device parts are for the simulator.
		my ($k) = grep { $_ ne "" } map { $_->[0] } @r;
		for (@r) {
			next if $_->[0] ne "" || !defined $k;
			$_->[0] = $k eq "ios" && $_->[1] =~ /^(?:x86_64|i386)/ ? "ios-simulator" : $k;
		}
	} else {
		my ($t, $a, $x) = fBinary(\$d, 0, length($d));
		push @r, [$t, $a, 0, length($d), $x];
	}
	my @p = ($f, $f);
	@p = ($base . substr($f, 1), $package . "!" . substr($f, 1)) if defined $base;
	s/([\\\t\n\r])/{"\\" => "\\\\", "\t" => "\\t", "\n" => "\\n", "\r" => "\\r"}->{$1}/ge for @p;
	for (@r) { print join("\t", @$_, @p), "\n" if $_->[0] ne ""; }
}
PERL

# Perl: read NUL separated source paths from stdin, print "file:line<NUL>text<NUL>"
# (text as UTF-8) for every string literal wrapped in A_OBFUSCATE or
# A_OBFUSCATE_X. Supported: prefixes u8, u, U and L, raw strings, concatenated
# literals with comments and line breaks between them, surrogate pairs. Comments
# and other literals are skipped. A text with NUL inside is printed in parts.
read -r -d '' __A_PERL_EXTRACT <<'PERL' || true
use strict; use warnings;
my %e = (n => "\n", t => "\t", r => "\r", a => "\a", b => "\b", f => "\f", v => "\x0b");
sub fChar { my $c = chr($_[0]); utf8::encode($c); return $c; }
sub fPair { return fChar(0x10000 + ((hex($_[0]) & 0x3ff) << 10) + (hex($_[1]) & 0x3ff)); }
sub fUnit { my ($v, $w) = @_; return $w ? fChar($v) : chr($v & 255); }
# Decode an ordinary literal. In a wide literal \x and octal escapes are code
# units, in a narrow one they are bytes.
sub fDecode {
	my ($s, $w) = @_;
	my ($hi, $lo) = (qr/[dD][89abAB][0-9a-fA-F]{2}/, qr/[dD][c-fC-F][0-9a-fA-F]{2}/);
	my $x = $w ? qr/\\x0*($hi)\\x0*($lo)(?![0-9a-fA-F])/ : qr/(?!)()()/;
	$s =~ s/\\\r?\n//g;
	$s =~ s/$x|\\u($hi)\\u($lo)|\\x([0-9a-fA-F]+)|\\u([0-9a-fA-F]{4})|\\U([0-9a-fA-F]{8})|\\([0-7]{1,3})|\\(.)/
		defined $1 ? fPair($1, $2) : defined $3 ? fPair($3, $4) :
		defined $5 ? fUnit(hex(substr($5, -8)), $w) : defined $6 ? fChar(hex($6)) : defined $7 ? fChar(hex($7)) :
		defined $8 ? fUnit(oct($8), $w) : exists $e{$9} ? $e{$9} : $9/gsex;
	return $s;
}
my @f = do { local $/ = "\0"; <STDIN> };
for my $f (@f) {
	$f =~ s/\0\z//;
	open(my $h, "<:raw", $f) or die "Can't read $f\n";
	my $d = do { local $/; <$h> };
	next if !defined $d || index($d, "A_OBFUSCATE") < 0;
	my ($l, $p) = (1, 0);
	pos($d) = 0;
	while (pos($d) < length($d)) {
		if ($d =~ /\G\bA_OBFUSCATE(?:_X)?\s*\(/gc) {
			my ($o, $w, @t) = ($-[0], 0);
			while (1) {
				next if $d =~ m{\G(?:\s+|\\\r?\n|//[^\n]*|/\*.*?\*/)}gcs;
				if ($d =~ /\G(u8|u|U|L)?R"([^()\\\s"]{0,16})\((.*?)\)\2"(?!\w)/gcs) {
					$w = 1 if defined $1 && $1 ne "u8";
					push @t, [1, $3];
					next;
				}
				if ($d =~ /\G(u8|u|U|L)?"((?:\\\r?\n|\\.|[^"\\\n])*)"(?!\w)/gcs) {
					$w = 1 if defined $1 && $1 ne "u8";
					push @t, [0, $2];
					next;
				}
				last;
			}
			if (@t && $d =~ /\G\)/gc) {
				$l += (substr($d, $p, $o - $p) =~ tr/\n//);
				$p = $o;
				my $x = join("", map { $_->[0] ? $_->[1] : fDecode($_->[1], $w) } @t);
				for (split(/\0+/, $x)) { print "$f:$l\0$_\0" if $_ ne ""; }
			}
			next;
		}
		$d =~ m{\G(?:
			//[^\n]* | /\*.*?\*/ |
			\b(?:u8|u|U|L)?R"([^()\\\s"]{0,16})\(.*?\)\1" |
			\w+ | "(?:\\\r?\n|\\.|[^"\\\n])*" | '(?:\\.|[^'\\\n])+' | [^\w/"']+ | .
		)}gcsx or last;
	}
}
PERL

# Perl: arguments are the library, offset and size of the checked part and the
# strings file. Prints "TRACE<TAB>name" for every engine trace and
# "TEXT<TAB>number<TAB>origin" for every readable string (UTF-8, UTF-16 or
# UTF-32); special characters in the origin are escaped as in the library list.
# Strings shorter than 8 bytes must be separate strings in the library,
# because they can be a part of an unrelated name.
read -r -d '' __A_PERL_SCAN <<'PERL' || true
use strict; use warnings; use Encode ();
my ($f, $o, $z, $l) = @ARGV;
open(my $h, "<:raw", $f) or die "Can't read $f\n";
seek($h, $o, 0) or die "Can't read $f\n";
my $d = "";
while (length($d) < $z) { my $n = read($h, $d, $z - length($d), length($d)); last if !$n; }
die "Can't read $f\n" if length($d) != $z;
sub fFind {
	my ($t, $u, $short) = @_;
	my ($p, $n, $e) = (0, length($t), "\0" x $u);
	my $z = "\0" x ($u - 1);
	while (($p = index($d, $t, $p)) >= 0) {
		return 1 if !$short;
		my $b = $p >= $u ? substr($d, $p - $u, $u) : $e;
		my $c = ord($b);
		return 1 if substr($d, $p + $n, $u) eq $e && !($c >= 0x20 && $c <= 0x7e && substr($b, 1) eq $z);
		$p++;
	}
	return 0;
}
for (["ay::obfuscate", "2ay15obfuscated_data", "2ay10obfuscator", "E15obfuscated_data"], ["jm::xorstr", "2jm10xor_string"]) {
	my ($n, @m) = @$_;
	print "TRACE\t$n\n" if grep { index($d, $_) >= 0 } @m;
}
open(my $s, "<:raw", $l) or die "Can't read $l\n";
my @r = split(/\0/, do { local $/; my $x = <$s>; defined $x ? $x : "" }, -1);
# Every string in every encoding: text => [bytes, unit size]...
my (%k, @a);
for (my $i = 1; $i < @r; $i += 2) {
	my $t = $r[$i];
	next if exists $k{$t};
	my $c = $t;
	my $w = eval { Encode::decode("UTF-8", $c, Encode::FB_CROAK()) };
	$k{$t} = [[$t, 1]];
	push @{$k{$t}}, [Encode::encode("UTF-16LE", $w), 2], [Encode::encode("UTF-32LE", $w), 4] if defined $w;
	push @a, map { $_->[0] } @{$k{$t}};
}
# One pass over the library finds the candidates for all strings together, only
# they are searched one by one. The longest string wins at a position, so all
# strings it starts with are candidates too.
my %c;
if (@a) {
	${^RE_TRIE_MAXBUF} = 1 << 30;
	my $x = join("|", map { quotemeta } sort { length($b) <=> length($a) || $a cmp $b } @a);
	$x = qr/$x/;
	my %h;
	while ($d =~ /$x/g) { $h{substr($d, $-[0], $+[0] - $-[0])} = 1; pos($d) = $-[0] + 1; }
	for my $m (keys %h) { $c{substr($m, 0, $_)} = 1 for 1 .. length($m); }
}
my $i = 0;
while (@r > 1) {
	my ($g, $t) = splice(@r, 0, 2);
	$i++;
	my $q = length($t) < 8;
	if (ref $k{$t}) { $k{$t} = grep({ $c{$_->[0]} && fFind($_->[0], $_->[1], $q) } @{$k{$t}}) ? 1 : 0; }
	$g =~ s/([\\\t\n\r])/{"\\" => "\\\\", "\t" => "\\t", "\n" => "\\n", "\r" => "\\r"}->{$1}/ge;
	print "TEXT\t$i\t$g\n" if $k{$t};
}
PERL

# Perl: write summary.json. Arguments are the records file, the target ("-" for
# all targets), the output file and the values shown in the summary.
read -r -d '' __A_PERL_JSON <<'PERL' || true
use strict; use warnings;
my ($f, $g, $o, $strict, $debug, $strings, $time, $code) = @ARGV;
sub fStr {
	my $s = shift;
	utf8::decode($s) or $s =~ s/[^\x00-\x7f]/?/g;
	$s =~ s/(["\\])/\\$1/g;
	$s =~ s/([\x00-\x1f\x7f])/sprintf("\\u%04x", ord($1))/ge;
	utf8::encode($s);
	return "\"$s\"";
}
sub fBool { return $_[0] eq "yes" ? "true" : "false"; }
sub fList { my ($i, @v) = @_; return @v ? "[\n$i\t" . join(",\n$i\t", @v) . "\n$i]" : "[]"; }
my (@l, @e, @s, %n);
$n{$_} = 0 for qw(obfuscated not_obfuscated undecided);
open(my $h, "<:raw", $f) or die "Can't read $f\n";
my @r = split(/\0/, do { local $/; my $x = <$h>; defined $x ? $x : "" }, -1);
while (@r > 1) {
	my ($k, @v) = splice(@r, 0, 1 + shift(@r));
	if ($k eq "F") { push @{$l[-1]{f}}, [@v] if @l && $l[-1]{on}; next; }
	my $on = $g eq "-" || $v[0] eq $g;
	if ($k eq "L") { push @l, {on => $on, v => [@v], f => []}; $n{$v[4]}++ if $on; next; }
	next if !$on;
	my $x = "{\"target\": " . ($v[0] eq "-" ? "null" : fStr($v[0])) . ", \"message\": " . fStr($v[1]) . "}";
	$k eq "E" ? push(@e, $x) : push(@s, $x);
}
my @x;
for my $r (grep { $_->{on} } @l) {
	my ($t, $a, $n, $p, $s, $c) = @{$r->{v}};
	my @f = map {
		my ($w, $q) = @$_;
		my ($u, $i) = $q =~ /^--string \d+$/ ? ("null", "null") : $q =~ /^(.*):(\d+)\z/s ? (fStr($1), $2) : ("null", "null");
		"{\"location\": " . fStr($w) . ", \"origin\": " . fStr($q) . ", \"file\": $u, \"line\": $i}";
	} @{$r->{f}};
	push @x, "{\n\t\t\t" . join(",\n\t\t\t",
		"\"target\": " . fStr($t), "\"arch\": " . fStr($a), "\"name\": " . fStr($n), "\"path\": " . fStr($p),
		"\"result\": " . fStr($s), "\"traces\": [" . join(", ", map { fStr($_) } split(/, /, $c)) . "]",
		"\"findings\": " . fList("\t\t\t", @f)) . "\n\t\t}";
}
if ($code eq "-") {
	$code = @e || $n{not_obfuscated} || ($strict eq "yes" && $n{undecided}) ? 1 : $n{undecided} ? 3 : 0;
}
my %c = (0 => "passed", 1 => "failed", 2 => "error", 3 => "undecided");
open(my $w, ">:raw", $o) or die "Can't write $o\n";
print $w "{\n\t", join(",\n\t",
	"\"result\": " . fStr($c{$code}), "\"exit_code\": $code", "\"timestamp_ms\": $time",
	"\"target\": " . ($g eq "-" ? "null" : fStr($g)),
	"\"strict\": " . fBool($strict), "\"fail_on_debug_strings\": " . fBool($debug), "\"strings_checked\": $strings",
	"\"counts\": {\"obfuscated\": $n{obfuscated}, \"not_obfuscated\": $n{not_obfuscated}, \"undecided\": $n{undecided}}",
	"\"errors\": " . fList("\t", @e), "\"skipped\": " . fList("\t", @s), "\"libraries\": " . fList("\t", @x)), "\n}\n";
close($w) or die "Can't write $o\n";
PERL

# --------------------------
# @fInitTime
# @description Select how fTimestamp gets milliseconds and set __A_TIME_MODE:
#   date    "date" supports %3N (Linux).
#   perl    "date" has no milliseconds (macOS). One perl process is started once
#           and answers all requests through two named pipes (descriptors 8, 9).
#   seconds Neither works, milliseconds are always 000.
#
# @noargs
#
# @exitcode 0 Always.

fInitTime() {

	local __O_PROBE
	local __O_ANSWER=""

	__O_PROBE="$(date '+%s%3N' 2>/dev/null)" || __O_PROBE=""
	if [[ "${__O_PROBE}" =~ ^[0-9]{13}$ ]]; then
		__A_TIME_MODE="date"
		return 0
	fi

	if perl -MTime::HiRes -MPOSIX -e 1 2>/dev/null \
		&& mkfifo "${__A_TEMP_DIR}/time_in" "${__A_TEMP_DIR}/time_out" 2>/dev/null; then
		perl -MTime::HiRes=gettimeofday -MPOSIX=strftime -e \
			'$| = 1; $SIG{INT} = "IGNORE"; while (<STDIN>) { my ($s, $u) = gettimeofday; printf "%d%03d (%s)\n", $s, $u / 1000, strftime("%H:%M:%S", localtime($s)); }' \
			< "${__A_TEMP_DIR}/time_in" > "${__A_TEMP_DIR}/time_out" 2>/dev/null &
		exec 8> "${__A_TEMP_DIR}/time_in" 9< "${__A_TEMP_DIR}/time_out"
		printf '\n' >&8
		if IFS= read -r __O_ANSWER <&9 && [[ -n "${__O_ANSWER}" ]]; then
			__A_TIME_MODE="perl"
		fi
	fi
}

# --------------------------
# @fTimestamp
# @description Set __A_TIMESTAMP to the current time in the format
# UNIX_MILLISECONDS (HH:MM:SS), in the way selected by fInitTime.
#
# @noargs
#
# @exitcode 0 Always.

fTimestamp() {

	__A_TIMESTAMP=""
	case "${__A_TIME_MODE}" in
		date)
			__A_TIMESTAMP="$(date '+%s%3N (%H:%M:%S)')"
			;;
		perl)
			printf '\n' >&8
			IFS= read -r __A_TIMESTAMP <&9 || __A_TIMESTAMP=""
			;;
	esac
	if [[ -z "${__A_TIMESTAMP}" ]]; then
		__A_TIMESTAMP="$(date '+%s000 (%H:%M:%S)')"
	fi
}

# --------------------------
# @fLog
# @description Print a log line without colors in the format:
# UNIX_MILLISECONDS (HH:MM:SS) [LEVEL] MESSAGE
# The same line is added to the report of the current target, if there is one.
#
# @arg $1 string Log level label (INFO, OK, WARN, ERROR).
# @arg $@ string Message text.
#
# @stderr Formatted log line.
# @exitcode 0 Always.

fLog() {

	local __IN_LEVEL="$1"
	shift
	local __IN_MESSAGE="$*"
	local __O_LINE

	fTimestamp
	printf -v __O_LINE '%s [%-5s] %s' "${__A_TIMESTAMP}" "${__IN_LEVEL}" "${__IN_MESSAGE}"
	printf '%s\n' "${__O_LINE}" >&2
	if [[ -n "${__A_REPORT_FILE}" ]]; then
		printf '%s\n' "${__O_LINE}" >> "${__A_REPORT_FILE}"
	fi
}

# --------------------------
# @fFail
# @description Print an error log line and stop the script. Used for usage
# errors, missing tools and unreadable input, not for check results.
#
# @arg $@ string Error message text.
#
# @stderr Formatted error log line.
# @exitcode 2 Always (exits the script).

fFail() {

	local __IN_MESSAGE="$*"

	fLog "ERROR" "${__IN_MESSAGE}"
	exit 2
}

# --------------------------
# @fUsage
# @description Print the command line help.
#
# @noargs
#
# @stdout Help text.
# @exitcode 0 Always.

fUsage() {

	cat <<USAGE
Usage: ${__A_SCRIPT_NAME} [TARGET...] --input PATH [options]

Targets (default: all):
  ios                   iOS device, arm64
  ios-simulator         iOS Simulator, arm64
  macos                 macOS, arm64
  android-arm64-v8a     Android arm64-v8a
  android-armeabi-v7a   Android armeabi-v7a
  android               Both Android targets
  all                   All targets; as for every target given by name, a target
                        without a library is an error

Options:
  -i, --input PATH      Library, directory with built libraries, or release
                        package .apk, .aab, .ipa (repeatable)
  -e, --exclude PATTERN Skip files whose whole path matches the pattern, for
                        example '*/merged_native_libs/*' (repeatable). In a
                        package the path starts at its root, for example
                        'Payload/MyApp.app/PlugIns/*'
  -s, --source PATH     Source file or directory; strings wrapped in A_OBFUSCATE
                        and A_OBFUSCATE_X are taken from it (repeatable)
  -t, --string TEXT     String that must not be readable (repeatable)
  -o, --out DIR         Output directory for reports
                        (default: ./ObfuscationReport)
  -n, --ndk DIR         Android NDK with llvm-strip (default: the newest NDK in
                        ANDROID_HOME/ndk; if there is none, ANDROID_NDK_HOME,
                        ANDROID_NDK_ROOT, the newest NDK in
                        ANDROID_SDK_ROOT/ndk, then llvm-strip of the system)
      --strict          Fail (exit code 1) when there are no strings to check or
                        when a library can't be decided
      --fail-on-debug-strings
                        Fail when a string is readable in debug information
      --json            Write summary.json next to every report.txt and one for
                        all targets to <out>/summary.json
  -h, --help            Show this help

Reports:
  <out>/ios/report.txt
  <out>/ios-simulator/report.txt
  <out>/macos/report.txt
  <out>/android/arm64-v8a/report.txt
  <out>/android/armeabi-v7a/report.txt

Exit codes:
  0 obfuscated, 1 not obfuscated, 2 usage or tool error, 3 can't be decided
  (with --strict 1 instead of 3)
USAGE
}

# --------------------------
# @fCleanup
# @description Remove the temporary directory with all its content. Called by
# the EXIT trap.
#
# @noargs
#
# @exitcode 0 Always.

fCleanup() {

	# Closing the pipes stops the perl process of fInitTime.
	exec 8>&- 9<&- 2>/dev/null || true
	if [[ -n "${__A_TEMP_DIR}" && -d "${__A_TEMP_DIR}" ]]; then
		rm -rf "${__A_TEMP_DIR}" || true
	fi
}

# --------------------------
# @fAddTarget
# @description Add targets to __A_TARGETS, each of them only once, and mark the
# target list as explicitly given.
#
# @arg $@ string Target names.
#
# @exitcode 0 Always.

fAddTarget() {

	local __O_TARGET

	__A_TARGETS_EXPLICIT="yes"
	for __O_TARGET in "$@"; do
		case " ${__A_TARGETS} " in
			*" ${__O_TARGET} "*) ;;
			*) __A_TARGETS="${__A_TARGETS:+${__A_TARGETS} }${__O_TARGET}" ;;
		esac
	done
}

# --------------------------
# @fParseArguments
# @description Parse the command line and set the global variables with targets,
# inputs, exclude patterns, sources, strings, output directory and NDK
# directory. Without a target all targets are selected.
#
# @arg $@ string Command line arguments of the script.
#
# @stdout Help text, if -h or --help is given.
# @stderr Error log line, if an argument is wrong.
# @exitcode 0 Arguments are parsed, or help is shown (exits the script).
# @exitcode 2 Invalid arguments (exits the script).

fParseArguments() {

	local __IN_OPTION
	local __O_PATH

	while [[ $# -gt 0 ]]; do
		__IN_OPTION="$1"
		case "${__IN_OPTION}" in
			-i|--input|-e|--exclude|-s|--source|-t|--string|-o|--out|-n|--ndk)
				if [[ $# -lt 2 || -z "$2" ]]; then
					fFail "Option ${__IN_OPTION} requires a value"
				fi
				case "${__IN_OPTION}" in
					-i|--input) __A_INPUTS+=("$2") ;;
					-e|--exclude) __A_EXCLUDES+=("$2") ;;
					-s|--source) __A_SOURCES+=("$2") ;;
					-t|--string) __A_STRINGS+=("$2") ;;
					-o|--out) __A_OUTPUT_DIR="$2" ;;
					-n|--ndk) __A_NDK_DIR="$2" ;;
				esac
				shift 2
				;;
			-h|--help)
				fUsage
				exit 0
				;;
			ios|ios-simulator|macos|android-arm64-v8a|android-armeabi-v7a)
				fAddTarget "${__IN_OPTION}"
				shift
				;;
			android)
				fAddTarget android-arm64-v8a android-armeabi-v7a
				shift
				;;
			all)
				# shellcheck disable=SC2086  # a list of targets
				fAddTarget ${__A_ALL_TARGETS}
				shift
				;;
			--strict)
				__A_STRICT="yes"
				shift
				;;
			--fail-on-debug-strings)
				__A_FAIL_ON_DEBUG_STRINGS="yes"
				shift
				;;
			--json)
				__A_JSON="yes"
				shift
				;;
			*)
				fFail "Unknown argument: ${__IN_OPTION} (see --help)"
				;;
		esac
	done

	if [[ -z "${__A_TARGETS}" ]]; then
		__A_TARGETS="${__A_ALL_TARGETS}"
	fi
	if [[ ${#__A_INPUTS[@]} -eq 0 ]]; then
		fFail "Nothing to check: --input is required (see --help)"
	fi
	for __O_PATH in "${__A_INPUTS[@]}" ${__A_SOURCES[@]+"${__A_SOURCES[@]}"}; do
		if [[ ! -e "${__O_PATH}" ]]; then
			fFail "Path not found: ${__O_PATH}"
		fi
	done
	if [[ -n "${__A_NDK_DIR}" ]] && ! fUseNdk "${__A_NDK_DIR}"; then
		fFail "llvm-strip not found in Android NDK: ${__A_NDK_DIR}"
	fi
}

# --------------------------
# @fCheckTools
# @description Check that all required command line tools are installed.
#
# @arg $@ string Names of the required tools.
#
# @stderr Error log line, if a tool is missing.
# @exitcode 0 All tools are found.
# @exitcode 2 A tool is missing (exits the script).

fCheckTools() {

	local __O_TOOL

	for __O_TOOL in "$@"; do
		if ! command -v "${__O_TOOL}" >/dev/null 2>&1; then
			fFail "Required tool not found: ${__O_TOOL}"
		fi
	done
}

# --------------------------
# @fRecord
# @description Add one record for summary.json: L library, F finding of the last
# library, E error, S skipped target. Every field ends with NUL and the number of
# fields goes first, so any path is safe.
#
# @arg $1 string Kind of the record (L, F, E, S).
# @arg $@ string Fields of the record.
#
# @exitcode 0 Always.

fRecord() {

	printf '%s\0' "$(($# - 1))" "$@" >> "${__A_RECORDS_FILE}"
}

# --------------------------
# @fWriteSummary
# @description Write summary.json, if --json is given. The summary has the
# result, counters, errors and every checked library with its findings. The text
# of readable strings is never written, only its origin.
#
# @arg $1 string Target name, or "-" for all targets.
# @arg $2 string Output directory.
# @arg $3 string Exit code of the script, or "-" to get it from the results.
#
# @stderr Log line with the path, or an error log line.
# @exitcode 0 The summary is written or not requested.
# @exitcode 2 The summary can't be written (exits the script).

fWriteSummary() {

	local __IN_TARGET="$1"
	local __IN_DIR="$2"
	local __IN_CODE="$3"

	if [[ "${__A_JSON}" != "yes" ]]; then
		return 0
	fi
	fTimestamp
	if ! mkdir -p -- "${__IN_DIR}" || ! perl -e "${__A_PERL_JSON}" -- "${__A_RECORDS_FILE}" "${__IN_TARGET}" \
		"${__IN_DIR}/summary.json" "${__A_STRICT}" "${__A_FAIL_ON_DEBUG_STRINGS}" "${__A_STRINGS_COUNT}" \
		"${__A_TIMESTAMP%% *}" "${__IN_CODE}"; then
		__A_JSON="no"
		fFail "Can't write summary: ${__IN_DIR}/summary.json"
	fi
	fLog "INFO" "Summary: ${__IN_DIR}/summary.json"
}

# --------------------------
# @fFindPaths
# @description Print paths of regular files. An option-like path (starting with
# a dash) is made safe for find.
#
# @arg $1 string File or directory.
# @arg $@ string Additional find conditions.
#
# @stdout NUL separated paths.
# @exitcode 0 Files are listed.
# @exitcode >0 find failed.

fFindPaths() {

	local __IN_PATH="$1"
	shift

	case "${__IN_PATH}" in
		-*) __IN_PATH="./${__IN_PATH}" ;;
	esac
	find -H "${__IN_PATH}" -type f "$@" -print0
}

# --------------------------
# @fUseNdk
# @description Set __A_LLVM_STRIP to llvm-strip of the given Android NDK.
#
# @arg $1 string NDK directory (may be empty).
#
# @exitcode 0 llvm-strip is found.
# @exitcode 1 The directory is empty, missing or has no llvm-strip.

fUseNdk() {

	local __IN_DIR="$1"
	local __O_FILE

	if [[ -z "${__IN_DIR}" ]]; then
		return 1
	fi
	for __O_FILE in "${__IN_DIR}"/toolchains/llvm/prebuilt/*/bin/llvm-strip; do
		if [[ -x "${__O_FILE}" ]]; then
			__A_LLVM_STRIP="${__O_FILE}"
			return 0
		fi
	done
	return 1
}

# --------------------------
# @fUseSdk
# @description Set __A_LLVM_STRIP to llvm-strip of the newest NDK in the "ndk"
# folder of the given Android SDK. A version without llvm-strip (an incomplete
# installation) is skipped and the next older one is used.
#
# @arg $1 string SDK directory (may be empty).
#
# @exitcode 0 llvm-strip is found.
# @exitcode 1 The directory is empty or has no NDK with llvm-strip.

fUseSdk() {

	local __IN_DIR="$1"
	local __O_VERSION

	if [[ -z "${__IN_DIR}" ]]; then
		return 1
	fi
	while IFS= read -r __O_VERSION; do
		if [[ -n "${__O_VERSION}" ]] && fUseNdk "${__IN_DIR}/ndk/${__O_VERSION}"; then
			return 0
		fi
	done <<<"$(find -H "${__IN_DIR}/ndk" -mindepth 1 -maxdepth 1 2>/dev/null \
		| sed 's|.*/||' | grep -E '^[0-9]' | sort -t. -k1,1nr -k2,2nr -k3,3nr || true)"
	return 1
}

# --------------------------
# @fFindLlvmStrip
# @description Find llvm-strip and set __A_LLVM_STRIP. The first found is used:
#   1. NDK from --ndk
#   2. The newest NDK in ANDROID_HOME/ndk
#   3. NDK from ANDROID_NDK_HOME, then ANDROID_NDK_ROOT
#   4. The newest NDK in ANDROID_SDK_ROOT/ndk
#   5. llvm-strip in PATH, then in the Homebrew LLVM folders
# The search is done only once: before the first Android target, or when debug
# information of an Apple library must be removed without Xcode.
#
# @noargs
#
# @stderr Log line with the used llvm-strip, and a warning if ANDROID_HOME is set
# but has no usable NDK.
# @exitcode 0 llvm-strip is found.
# @exitcode 1 llvm-strip is not found.

fFindLlvmStrip() {

	local __O_FILE

	if [[ "${__A_LLVM_STRIP_SEARCHED}" == "no" ]]; then
		__A_LLVM_STRIP_SEARCHED="yes"
		if [[ -z "${__A_LLVM_STRIP}" && -n "${ANDROID_HOME:-}" ]] && ! fUseSdk "${ANDROID_HOME}"; then
			fLog "WARN" "No Android NDK with llvm-strip in ANDROID_HOME: ${ANDROID_HOME}/ndk"
		fi
		if [[ -z "${__A_LLVM_STRIP}" ]] \
			&& ! fUseNdk "${ANDROID_NDK_HOME:-}" \
			&& ! fUseNdk "${ANDROID_NDK_ROOT:-}" \
			&& ! fUseSdk "${ANDROID_SDK_ROOT:-}"; then
			for __O_FILE in "$(command -v llvm-strip 2>/dev/null || true)" \
				/opt/homebrew/opt/llvm/bin/llvm-strip /usr/local/opt/llvm/bin/llvm-strip; do
				if [[ -n "${__O_FILE}" && -x "${__O_FILE}" ]]; then
					__A_LLVM_STRIP="${__O_FILE}"
					break
				fi
			done
		fi
		if [[ -n "${__A_LLVM_STRIP}" ]]; then
			case "${__A_LLVM_STRIP}" in
				*/toolchains/llvm/prebuilt/*) fLog "INFO" "Android NDK: ${__A_LLVM_STRIP%/toolchains/llvm/prebuilt/*}" ;;
				*) fLog "INFO" "llvm-strip: ${__A_LLVM_STRIP}" ;;
			esac
		fi
	fi
	[[ -n "${__A_LLVM_STRIP}" ]]
}

# --------------------------
# @fLoadStrings
# @description Collect the strings that must not be readable from --source and
# --string into __A_STRINGS_FILE and set __A_STRINGS_COUNT. Strings shorter than
# 4 bytes are skipped, because they are found in any library. With --strict no
# strings at all is an error.
#
# @noargs
#
# @stderr Log lines with the number of collected and skipped strings.
# @exitcode 0 Strings are collected (there can be none).
# @exitcode 2 Sources can't be read (exits the script).

fLoadStrings() {

	local __O_ALL="${__A_TEMP_DIR}/strings.all"
	local __O_PATH
	local __O_TEXT
	local __O_INDEX=0
	local __O_COUNTS

	: > "${__O_ALL}"
	for __O_PATH in ${__A_SOURCES[@]+"${__A_SOURCES[@]}"}; do
		fFindPaths "${__O_PATH}" \( -name '*.h' -o -name '*.hh' -o -name '*.hpp' -o -name '*.hxx' \
			-o -name '*.inl' -o -name '*.ipp' -o -name '*.c++' -o -name '*.cc' -o -name '*.cpp' \
			-o -name '*.cxx' -o -name '*.mm' \) \
			| perl -e "${__A_PERL_EXTRACT}" >> "${__O_ALL}" \
			|| fFail "Can't read sources: ${__O_PATH}"
	done
	for __O_TEXT in ${__A_STRINGS[@]+"${__A_STRINGS[@]}"}; do
		__O_INDEX=$((__O_INDEX + 1))
		printf -- '--string %d\0%s\0' "${__O_INDEX}" "${__O_TEXT}" >> "${__O_ALL}"
	done

	__O_COUNTS="$(perl -0 -e '
		open(my $o, ">:raw", $ARGV[1]) or die;
		open(my $i, "<:raw", $ARGV[0]) or die;
		my ($n, $s) = (0, 0);
		while (defined(my $k = <$i>)) {
			my $t = <$i>;
			if (length($t) < 5) { $s++; next; }
			print $o $k, $t; $n++;
		}
		print "$n $s";' "${__O_ALL}" "${__A_STRINGS_FILE}")" || fFail "Can't collect strings"
	__A_STRINGS_COUNT="${__O_COUNTS% *}"

	if [[ "${__O_COUNTS#* }" -gt 0 ]]; then
		fLog "WARN" "Strings shorter than 4 bytes are not checked: ${__O_COUNTS#* }"
	fi
	if [[ ${__A_STRINGS_COUNT} -eq 0 && "${__A_STRICT}" == "yes" ]]; then
		fLog "ERROR" "No strings to check: --strict requires strings from --source or --string"
		fRecord E - "No strings to check"
		__A_ERRORS=$((__A_ERRORS + 1))
	elif [[ ${__A_STRINGS_COUNT} -gt 0 ]]; then
		fLog "INFO" "Strings to check: ${__A_STRINGS_COUNT}"
	elif [[ ${#__A_SOURCES[@]} -gt 0 ]]; then
		fLog "WARN" "No A_OBFUSCATE or A_OBFUSCATE_X strings to check in the sources"
	else
		fLog "WARN" "No --source or --string given: readable text is not checked, only traces"
	fi
}

# --------------------------
# @fUnpack
# @description Unpack the native binaries of a release package:
#   .apk  lib/<abi>/*.so
#   .aab  <module>/lib/<abi>/*.so, base and feature modules
#   .ipa  Payload/<name>.app with all frameworks and extensions
#
# @arg $1 string Path to the package.
# @arg $2 string Directory for the unpacked files, created by the function.
#
# @stderr Log lines.
# @exitcode 0 The package is unpacked (it can have no native binaries).
# @exitcode 2 unzip is missing or the package can't be unpacked (exits the
# script).

fUnpack() {

	local __IN_FILE="$1"
	local __IN_DIR="$2"
	local __O_PATTERN
	local __O_CODE=0

	fCheckTools unzip
	case "${__IN_FILE}" in
		*.apk) __O_PATTERN='lib/*.so' ;;
		*.aab) __O_PATTERN='*/lib/*.so' ;;
		*) __O_PATTERN='Payload/*.app/*' ;;
	esac
	case "${__IN_FILE}" in
		-*) __IN_FILE="./${__IN_FILE}" ;;
	esac

	fLog "INFO" "Unpacking ${__IN_FILE}"
	mkdir "${__IN_DIR}" || fFail "Can't create temporary directory: ${__IN_DIR}"
	unzip -q -o "${__IN_FILE}" "${__O_PATTERN}" -d "${__IN_DIR}" </dev/null >/dev/null 2>&1 || __O_CODE=$?

	# 1 is a warning, the files are unpacked. 11 means that no file matches.
	case "${__O_CODE}" in
		0|1) ;;
		11) fLog "WARN" "No native binaries in ${__IN_FILE}" ;;
		*) fFail "Can't unpack ${__IN_FILE} (unzip exit code ${__O_CODE})" ;;
	esac
}

# --------------------------
# @fCollectLibraries
# @description Find all libraries and executables of the supported targets in
# the inputs and write them to __A_LIST_FILE. The target is taken from the file
# content, not from its name or folder. Every architecture has its own line.
# Release packages given as input are unpacked first. Object files, dSYM bundles,
# CMake internal files and files matching --exclude are skipped.
#
# @noargs
#
# @stderr Log lines.
# @exitcode 0 The list is written (it can be empty).
# @exitcode 2 An input can't be read (exits the script).

fCollectLibraries() {

	local __O_PATH
	local __O_PATTERN
	local __O_DIR
	local __O_ID=0
	local __O_CONDITIONS=(! -name '*.o' ! -path '*.dSYM/*' ! -path '*/CMakeFiles/*')

	for __O_PATTERN in ${__A_EXCLUDES[@]+"${__A_EXCLUDES[@]}"}; do
		__O_CONDITIONS+=(! -path "${__O_PATTERN}")
		# Paths inside a package start with "./", which can be left out.
		case "${__O_PATTERN}" in
			'*'*|/*|./*) ;;
			*) __O_CONDITIONS+=(! -path "./${__O_PATTERN}") ;;
		esac
	done

	: > "${__A_LIST_FILE}"
	for __O_PATH in "${__A_INPUTS[@]}"; do
		if [[ -f "${__O_PATH}" && "${__O_PATH}" =~ \.(apk|aab|ipa)$ ]]; then
			__O_ID=$((__O_ID + 1))
			__O_DIR="${__A_TEMP_DIR}/unpacked_${__O_ID}"
			fUnpack "${__O_PATH}" "${__O_DIR}"
			# Relative paths, so patterns never match the temporary directory.
			(cd "${__O_DIR}" && fFindPaths . "${__O_CONDITIONS[@]}" \
				| perl -e "${__A_PERL_CLASSIFY}" -- "${__O_DIR}" "${__O_PATH}") >> "${__A_LIST_FILE}" \
				|| fFail "Can't read input: ${__O_PATH}"
			continue
		fi
		fFindPaths "${__O_PATH}" "${__O_CONDITIONS[@]}" \
			| perl -e "${__A_PERL_CLASSIFY}" >> "${__A_LIST_FILE}" \
			|| fFail "Can't read input: ${__O_PATH}"
	done
	sort -u -o "${__A_LIST_FILE}" "${__A_LIST_FILE}"
}

# --------------------------
# @fStripDebug
# @description Write a copy of a library without debug information. Apple
# libraries are stripped with strip of Xcode, or with llvm-strip when there is no
# Xcode (Linux). Android libraries are stripped with llvm-strip. The Xcode option
# that hides the warning about a signature is left out when it isn't supported.
#
# @arg $1 string Target name.
# @arg $2 string Path to the library.
# @arg $3 string Path of the copy.
#
# @stderr Warning, if there is no tool to remove debug information.
# @exitcode 0 The copy is written.
# @exitcode >0 There is no tool, or it failed.

fStripDebug() {

	local __IN_TARGET="$1"
	local __IN_FILE="$2"
	local __IN_COPY="$3"

	case "${__IN_TARGET}" in
		android-*) ;;
		*)
			if command -v xcrun >/dev/null 2>&1; then
				xcrun strip -S -no_code_signature_warning -o "${__IN_COPY}" "${__IN_FILE}" >/dev/null 2>&1 \
					|| xcrun strip -S -o "${__IN_COPY}" "${__IN_FILE}" >/dev/null 2>&1
				return
			fi
			;;
	esac

	if ! fFindLlvmStrip; then
		fLog "WARN" "[${__IN_TARGET}] no tool to remove debug information: install the Android NDK, LLVM or Xcode"
		return 1
	fi
	"${__A_LLVM_STRIP}" -S -o "${__IN_COPY}" "${__IN_FILE}" >/dev/null 2>&1
}

# --------------------------
# @fCheckLibrary
# @description Check one architecture of one library and count the result:
#   OK    No checked string is readable, or without strings to check traces are
#         found. A stripped library has no traces and passes by its strings.
#   ERROR A checked string is readable.
#   WARN  Can't be decided: no strings to check and no traces, or the text is
#         hidden from the check by App Store encryption or in LTO bitcode.
# Strings readable only in debug information are a warning, or an error with
# --fail-on-debug-strings. The text of the strings is never printed, only its
# origin. All temporary files have the number of the check in their names.
#
# @arg $1 string Number of the check, unique in one run.
# @arg $2 string Target name.
# @arg $3 string Architecture.
# @arg $4 string Offset of the checked part in the file.
# @arg $5 string Size of the checked part.
# @arg $6 string Note of the library list: "-", encrypted or bitcode.
# @arg $7 string Path to the library, escaped as in the library list.
# @arg $8 string Path to show in the results, escaped too. It is different for
# libraries of a release package.
#
# @stderr Result log lines.
# @exitcode 0 Always (the result is counted).

fCheckLibrary() {

	local __IN_ID="$1"
	local __IN_TARGET="$2"
	local __IN_ARCH="$3"
	local __IN_OFFSET="$4"
	local __IN_SIZE="$5"
	local __IN_NOTE="$6"
	local __IN_PATH="$7"
	local __IN_SHOWN="$8"
	local __O_LABEL="[${__IN_TARGET}-${__IN_ARCH}] ${__IN_SHOWN##*/}"
	local __O_FILE
	local __O_SHOWN
	local __O_PART="${__A_TEMP_DIR}/lib_${__IN_ID}.part"
	local __O_COPY="${__A_TEMP_DIR}/lib_${__IN_ID}.stripped"
	local __O_SCAN
	local __O_TEXTS
	local __O_REAL
	local __O_TRACES
	local __O_TEXT
	local __O_ORIGIN
	local __O_RESULT
	local __O_DEBUG=0
	local __O_FINDINGS=()

	case "${__IN_TARGET}" in
		android-*) __O_LABEL="[${__IN_TARGET}] ${__IN_SHOWN##*/}" ;;
	esac
	printf -v __O_FILE '%b' "${__IN_PATH}"
	printf -v __O_SHOWN '%b' "${__IN_SHOWN}"
	fLog "INFO" "${__O_LABEL}: ${__IN_SHOWN}"

	if ! __O_SCAN="$(perl -e "${__A_PERL_SCAN}" -- "${__O_FILE}" "${__IN_OFFSET}" "${__IN_SIZE}" "${__A_STRINGS_FILE}" 2>/dev/null)"; then
		fLog "WARN" "${__O_LABEL}: can't be decided, the file can't be read"
		fRecord L "${__IN_TARGET}" "${__IN_ARCH}" "${__O_SHOWN##*/}" "${__O_SHOWN}" undecided ""
		__A_COUNT_UNKNOWN=$((__A_COUNT_UNKNOWN + 1))
		return 0
	fi
	__O_TRACES="$(sed -n 's/^TRACE.//p' <<<"${__O_SCAN}" | paste -s -d ',' - | sed 's/,/, /g')"
	__O_TEXTS="$(sed -n 's/^TEXT.//p' <<<"${__O_SCAN}")"
	__O_REAL="${__O_TEXTS}"

	# Readable text can be only in debug information, which is not shipped.
	if [[ -n "${__O_TEXTS}" ]]; then
		if perl -e 'open(my $i, "<:raw", $ARGV[0]) or exit 1;
			seek($i, $ARGV[1], 0) or exit 1;
			open(my $o, ">:raw", $ARGV[3]) or exit 1;
			my ($n, $b) = ($ARGV[2]);
			while ($n > 0) { my $r = read($i, $b, $n > 1048576 ? 1048576 : $n) or exit 1; print $o $b; $n -= $r; }
			close($o) or exit 1;' -- "${__O_FILE}" "${__IN_OFFSET}" "${__IN_SIZE}" "${__O_PART}" 2>/dev/null \
			&& fStripDebug "${__IN_TARGET}" "${__O_PART}" "${__O_COPY}" \
			&& __O_SCAN="$(perl -e "${__A_PERL_SCAN}" -- "${__O_COPY}" 0 "$(($(wc -c < "${__O_COPY}")))" "${__A_STRINGS_FILE}" 2>/dev/null)"; then
			__O_REAL="$(sed -n 's/^TEXT.//p' <<<"${__O_SCAN}")"
		else
			fLog "WARN" "${__O_LABEL}: debug information can't be removed, it is checked too"
		fi
		rm -f "${__O_PART}" "${__O_COPY}"
	fi

	while IFS= read -r __O_TEXT; do
		if [[ -z "${__O_TEXT}" ]]; then
			continue
		fi
		__O_ORIGIN="${__O_TEXT#*	}"
		if grep -Fxq -- "${__O_TEXT}" <<<"${__O_REAL}"; then
			fLog "ERROR" "${__O_LABEL}: readable string from ${__O_ORIGIN}"
			__O_FINDINGS+=("binary	${__O_ORIGIN}")
			continue
		fi
		__O_DEBUG=$((__O_DEBUG + 1))
		__O_FINDINGS+=("debug	${__O_ORIGIN}")
		if [[ "${__A_FAIL_ON_DEBUG_STRINGS}" == "yes" ]]; then
			fLog "ERROR" "${__O_LABEL}: string from ${__O_ORIGIN} is readable in debug information"
		else
			fLog "WARN" "${__O_LABEL}: string from ${__O_ORIGIN} is readable in debug information, strip it before release"
		fi
	done <<<"${__O_TEXTS}"

	if [[ -n "${__O_REAL}" ]]; then
		fLog "ERROR" "${__O_LABEL}: NOT OBFUSCATED"
		__O_RESULT="not_obfuscated"
		__A_COUNT_FAILED=$((__A_COUNT_FAILED + 1))
	elif [[ ${__O_DEBUG} -gt 0 && "${__A_FAIL_ON_DEBUG_STRINGS}" == "yes" ]]; then
		fLog "ERROR" "${__O_LABEL}: NOT OBFUSCATED in debug information"
		__O_RESULT="not_obfuscated"
		__A_COUNT_FAILED=$((__A_COUNT_FAILED + 1))
	elif [[ "${__IN_NOTE}" != "-" ]]; then
		case "${__IN_NOTE}" in
			encrypted) fLog "WARN" "${__O_LABEL}: can't be decided, the binary has App Store encryption" ;;
			*) fLog "WARN" "${__O_LABEL}: can't be decided, the library has LTO bitcode, check the linked binary" ;;
		esac
		__O_RESULT="undecided"
		__A_COUNT_UNKNOWN=$((__A_COUNT_UNKNOWN + 1))
	elif [[ -n "${__O_TRACES}" || ${__A_STRINGS_COUNT} -gt 0 ]]; then
		fLog "OK" "${__O_LABEL}: OBFUSCATED (traces: ${__O_TRACES:-none}; strings checked: ${__A_STRINGS_COUNT}, none readable)"
		__O_RESULT="obfuscated"
		__A_COUNT_OK=$((__A_COUNT_OK + 1))
	else
		fLog "WARN" "${__O_LABEL}: can't be decided, no traces and no strings to check"
		__O_RESULT="undecided"
		__A_COUNT_UNKNOWN=$((__A_COUNT_UNKNOWN + 1))
	fi

	fRecord L "${__IN_TARGET}" "${__IN_ARCH}" "${__O_SHOWN##*/}" "${__O_SHOWN}" "${__O_RESULT}" "${__O_TRACES}"
	for __O_TEXT in ${__O_FINDINGS[@]+"${__O_FINDINGS[@]}"}; do
		printf -v __O_ORIGIN '%b' "${__O_TEXT#*	}"
		fRecord F "${__O_TEXT%%	*}" "${__O_ORIGIN}"
	done
}

# --------------------------
# @fSkipTarget
# @description Report a target that can't be checked. It is an error for an
# explicitly given target, otherwise a warning.
#
# @arg $1 string Target name.
# @arg $@ string Reason.
#
# @stderr Formatted log line.
# @exitcode 0 Always.

fSkipTarget() {

	local __IN_TARGET="$1"
	shift
	local __IN_REASON="$*"

	if [[ "${__A_TARGETS_EXPLICIT}" == "yes" ]]; then
		fLog "ERROR" "[${__IN_TARGET}] ${__IN_REASON}"
		fRecord E "${__IN_TARGET}" "${__IN_REASON}"
		__A_ERRORS=$((__A_ERRORS + 1))
	else
		fLog "WARN" "[${__IN_TARGET}] skipped: ${__IN_REASON}"
		fRecord S "${__IN_TARGET}" "${__IN_REASON}"
	fi
}

# --------------------------
# @fCheckTarget
# @description Check all found libraries of one target and write its report.
# Only Android has architecture folders in the output directory.
#
# @arg $1 string Target name.
#
# @stderr Result log lines.
# @exitcode 0 The target is checked or skipped (results are counted).
# @exitcode 2 The report can't be written (exits the script).

fCheckTarget() {

	local __IN_TARGET="$1"
	local __O_REPORT_DIR
	local __O_TARGET
	local __O_ARCH
	local __O_OFFSET
	local __O_SIZE
	local __O_NOTE
	local __O_FILE
	local __O_SHOWN

	if ! grep -q "^${__IN_TARGET}	" "${__A_LIST_FILE}"; then
		fSkipTarget "${__IN_TARGET}" "no library found in the input"
		return 0
	fi

	case "${__IN_TARGET}" in
		android-*)
			__O_REPORT_DIR="${__A_OUTPUT_DIR}/android/${__IN_TARGET#android-}"
			fFindLlvmStrip || true
			;;
		*) __O_REPORT_DIR="${__A_OUTPUT_DIR}/${__IN_TARGET}" ;;
	esac

	mkdir -p -- "${__O_REPORT_DIR}" || fFail "Can't create output directory: ${__O_REPORT_DIR}"
	: > "${__O_REPORT_DIR}/report.txt" || fFail "Can't write report: ${__O_REPORT_DIR}/report.txt"
	__A_REPORT_FILE="${__O_REPORT_DIR}/report.txt"

	while IFS='	' read -r __O_TARGET __O_ARCH __O_OFFSET __O_SIZE __O_NOTE __O_FILE __O_SHOWN <&3; do
		if [[ "${__O_TARGET}" == "${__IN_TARGET}" ]]; then
			__A_LIBRARY_ID=$((__A_LIBRARY_ID + 1))
			fCheckLibrary "${__A_LIBRARY_ID}" "${__O_TARGET}" "${__O_ARCH}" "${__O_OFFSET}" "${__O_SIZE}" "${__O_NOTE}" "${__O_FILE}" "${__O_SHOWN}"
		fi
	done 3< "${__A_LIST_FILE}"

	__A_REPORT_FILE=""
	fLog "INFO" "[${__IN_TARGET}] report: ${__O_REPORT_DIR}/report.txt"
	fWriteSummary "${__IN_TARGET}" "${__O_REPORT_DIR}" -
}

# --------------------------
# @fMain
# @description Entry point: parse arguments, collect strings and libraries,
# check every selected target and print the summary.
#
# @arg $@ string Command line arguments of the script.
#
# @stderr Progress, result and error log lines.
# @exitcode 0 Every checked library is obfuscated.
# @exitcode 1 A library is not obfuscated, an explicit target has no library, or
# a --strict rule is broken.
# @exitcode 2 Usage error, missing tool or nothing to check.
# @exitcode 3 No library failed, but at least one can't be decided.

fMain() {

	local __O_TARGET
	local __O_SUMMARY
	local __O_CODE=0

	trap fCleanup EXIT
	trap 'exit 130' INT TERM
	fCheckTools perl find sed grep sort paste wc mkfifo mktemp
	__A_TEMP_DIR="$(mktemp -d)" || fFail "Can't create temporary directory"
	__A_LIST_FILE="${__A_TEMP_DIR}/libraries"
	__A_STRINGS_FILE="${__A_TEMP_DIR}/strings"
	__A_RECORDS_FILE="${__A_TEMP_DIR}/records"
	: > "${__A_RECORDS_FILE}"
	fInitTime
	fParseArguments "$@"

	fLoadStrings
	fCollectLibraries

	for __O_TARGET in ${__A_TARGETS}; do
		fCheckTarget "${__O_TARGET}"
	done

	if [[ ${__A_COUNT_FAILED} -gt 0 || ${__A_ERRORS} -gt 0 ]]; then
		__O_CODE=1
	elif [[ $((__A_COUNT_OK + __A_COUNT_UNKNOWN)) -eq 0 ]]; then
		__O_CODE=2
	elif [[ ${__A_COUNT_UNKNOWN} -gt 0 ]]; then
		__O_CODE=3
		if [[ "${__A_STRICT}" == "yes" ]]; then
			__O_CODE=1
		fi
	fi
	fWriteSummary - "${__A_OUTPUT_DIR}" "${__O_CODE}"

	__O_SUMMARY="obfuscated: ${__A_COUNT_OK}, not obfuscated: ${__A_COUNT_FAILED}, can't be decided: ${__A_COUNT_UNKNOWN}, errors: ${__A_ERRORS}"
	case "${__O_CODE}" in
		0) fLog "OK" "Check passed (${__O_SUMMARY})" ;;
		1) fLog "ERROR" "Check failed (${__O_SUMMARY})" ;;
		2) fLog "ERROR" "No library was checked" ;;
		3) fLog "WARN" "Check is not complete (${__O_SUMMARY})" ;;
	esac
	exit "${__O_CODE}"
}

fMain "$@"
