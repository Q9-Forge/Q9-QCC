#-------------------------------------------------------------------------------------------------
# File:        target_env.sh
#
# Description: Common environment of the target and reference tests (sourced by the test
#              scripts). Target tests run programs built with the own tool chain in the Q9-Flux
#              emulator on a system disk image; reference tests compare qr68k/ql68k
#              byte-for-byte with the native reference assembler/linker, run through Wine as a
#              black box. Nothing here is shipped with the repository: every external part is
#              configured through the variables below, either in the environment or in the
#              local file ${Q9_ENV_FILE:-$HOME/.config/q9/target_env.sh} (template:
#              tools/target_env.example.sh). A test whose parts are missing reports SKIP and
#              exits with 77.
# Owner:       afoe / cla
# Version:     0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-30| 0.10| Initial version (replaces fixed paths in the target tests)               | cla
# 26-12-01| 0.11| Reference tool names configurable, target session helpers               | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Variables
#   Q9_REF_SETUP        optional script sourced before the reference tools are used
#   Q9_REF_ROOT         root of the reference installation (Unix path: sources, DEFS, ports)
#   Q9_REF_DRIVE        Wine drive letter that maps Q9_REF_ROOT (for example M)
#   Q9_REF_SYS          system source tree inside the reference installation (Unix path)
#   Q9_REF_BIN          Windows directory of the reference tools (default <drive>:\DOS\BIN)
#   Q9_REF_WINE         Wine binary
#   Q9_REF_WINEPREFIX   Wine prefix for the reference tools
#   Q9_REF_ARCH         command prefix for Wine (macOS on ARM: "arch -x86_64")
#   Q9_REF_ASM          name of the reference assembler (without .exe)
#   Q9_REF_LINK         name of the reference linker
#   Q9_REF_MAKE         name of the reference make tool
#   Q9_REF_CLIBS        reference C libraries (Windows paths, link order, blank-separated)
#   Q9_TOOLSHED         ToolShed "os9" tool (disk image access; default: os9 in PATH)
#   Q9_FLUX             Q9-Flux-68k directory (emulator build/macos/q9.exe)
#   Q9_TARGET_IMAGE     system disk image used as the base of target runs
#   Q9_ROM_IMAGE        ROM image for emulator runs that need one
#   Q9_TARGET_USER      login name on the target system
#   Q9_TARGET_PASSWORD  password of that login (local configuration only)

Q9_ENV_FILE="${Q9_ENV_FILE:-$HOME/.config/q9/target_env.sh}"
# shellcheck disable=SC1090
[ -f "$Q9_ENV_FILE" ] && . "$Q9_ENV_FILE"

: "${Q9_REF_DRIVE:=M}"
: "${Q9_REF_BIN:=${Q9_REF_DRIVE}:\\DOS\\BIN}"
: "${Q9_REF_ARCH:=}"
if [ -z "${Q9_TOOLSHED:-}" ] && command -v os9 >/dev/null 2>&1; then
	Q9_TOOLSHED="$(command -v os9)"
fi

#-------------------------------------------------------------------------------------------------
# Function:    q9_skip
# Description: Report that a test cannot run here and leave with exit code 77.
# Parameter:   text                                  reason
# Return:      does not return
#-------------------------------------------------------------------------------------------------
q9_skip() {
	echo "SKIP: $*"
	exit 77
}

#-------------------------------------------------------------------------------------------------
# Function:    q9_need_ref
# Description: Make sure the reference tool chain is configured: run Q9_REF_SETUP, check the
#              root, Wine and the tool names, export the Wine settings. Skips the test
#              otherwise. Q9_REF_ASM and Q9_REF_LINK are always required.
# Parameter:   [NAME ...]                            further variables that must be set
# Return:      0
#-------------------------------------------------------------------------------------------------
q9_need_ref() {
	[ -n "${Q9_REF_ROOT:-}" ] && [ -d "$Q9_REF_ROOT" ] || q9_skip "reference tools not configured (Q9_REF_ROOT)"
	[ -n "${Q9_REF_WINE:-}" ] && [ -x "$Q9_REF_WINE" ] || q9_skip "Wine not configured (Q9_REF_WINE)"
	local v
	for v in Q9_REF_ASM Q9_REF_LINK "$@"; do
		[ -n "${!v:-}" ] || q9_skip "reference tool not configured ($v)"
	done
	if [ -n "${Q9_REF_SETUP:-}" ]; then
		# shellcheck disable=SC1090
		. "$Q9_REF_SETUP" >/dev/null 2>&1 || q9_skip "Q9_REF_SETUP failed: $Q9_REF_SETUP"
	fi
	export WINEPREFIX="${Q9_REF_WINEPREFIX:-$HOME/.wine}" WINEDEBUG=-all
}

#-------------------------------------------------------------------------------------------------
# Function:    q9_need_toolshed
# Description: Make sure the ToolShed os9 tool is available; skips the test otherwise.
# Parameter:   none
# Return:      0
#-------------------------------------------------------------------------------------------------
q9_need_toolshed() {
	[ -n "${Q9_TOOLSHED:-}" ] && [ -x "$Q9_TOOLSHED" ] || q9_skip "ToolShed os9 not found (Q9_TOOLSHED)"
}

#-------------------------------------------------------------------------------------------------
# Function:    q9_need_target
# Description: Make sure emulator, system image and login are configured; skips otherwise.
# Parameter:   none
# Return:      0
#-------------------------------------------------------------------------------------------------
q9_need_target() {
	q9_need_toolshed
	[ -n "${Q9_FLUX:-}" ] && [ -x "$Q9_FLUX/build/macos/q9.exe" ] || q9_skip "emulator not found (Q9_FLUX)"
	[ -n "${Q9_TARGET_IMAGE:-}" ] && [ -f "$Q9_TARGET_IMAGE" ] || q9_skip "system image not found (Q9_TARGET_IMAGE)"
	[ -n "${Q9_TARGET_USER:-}" ] && [ -n "${Q9_TARGET_PASSWORD:-}" ] || q9_skip "target login not configured (Q9_TARGET_USER/Q9_TARGET_PASSWORD)"
	export Q9_FLUX Q9_TARGET_IMAGE Q9_TARGET_USER Q9_TARGET_PASSWORD
}

#-------------------------------------------------------------------------------------------------
# Function:    q9_winpath
# Description: Convert a Unix path to the Wine path seen by the reference tools: below
#              Q9_REF_ROOT through the reference drive, everything else through Z:.
# Parameter:   path                                  Unix path
# Return:      prints the Windows path
#-------------------------------------------------------------------------------------------------
q9_winpath() {
	case "$1" in
	"$Q9_REF_ROOT"/*) printf '%s:%s' "$Q9_REF_DRIVE" "$(printf '%s' "${1#"$Q9_REF_ROOT"}" | sed 's#/#\\#g')";;
	*)                printf 'Z:%s' "$(printf '%s' "$1" | sed 's#/#\\#g')";;
	esac
}

#-------------------------------------------------------------------------------------------------
# Function:    q9_ref_run
# Description: Run a reference tool ($Q9_REF_ASM, $Q9_REF_LINK, ...) in a directory through Wine.
#              Further variable assignments for cmd may come before the tool as NAME=value.
# Parameter:   dir                                   working directory (Unix path)
#              [NAME=value ...]                      cmd "set" commands before the call
#              tool                                  tool name without .exe
#              args                                  arguments (Windows syntax), one string
# Return:      exit code of Wine
#-------------------------------------------------------------------------------------------------
q9_ref_run() {
	local dir="$1" wd sets="" tool
	shift
	while [ $# -gt 0 ] && [[ "$1" == *=* ]] && [[ "$1" != -* ]]; do
		sets="$sets && set $1"
		shift
	done
	tool="$1"
	shift
	wd="$(q9_winpath "$dir")"
	# shellcheck disable=SC2086
	$Q9_REF_ARCH "$Q9_REF_WINE" cmd /c \
		"${wd%%:*}: && cd ${wd#*:} && set PATH=$Q9_REF_BIN;%PATH%$sets && $Q9_REF_BIN\\$tool.exe $*"
}

#-------------------------------------------------------------------------------------------------
# Function:    q9_rof_stamp
# Description: Print the six timestamp bytes of a ROF header as "a,b,c,d,e,f" (for -fdate=).
# Parameter:   file                                  ROF file
# Return:      prints the stamp
#-------------------------------------------------------------------------------------------------
q9_rof_stamp() {
	python3 -c 'import sys; d=open(sys.argv[1],"rb").read(); print(",".join(str(b) for b in d[12:18]))' "$1"
}

#-------------------------------------------------------------------------------------------------
# Function:    q9_need_rom
# Description: Make sure the ROM image for emulator runs is configured; skips the test otherwise.
# Parameter:   none
# Return:      0
#-------------------------------------------------------------------------------------------------
q9_need_rom() {
	[ -n "${Q9_ROM_IMAGE:-}" ] && [ -f "$Q9_ROM_IMAGE" ] || q9_skip "ROM image not found (Q9_ROM_IMAGE)"
	export Q9_ROM_IMAGE
}

#-------------------------------------------------------------------------------------------------
# Function:    q9_image_copy
# Description: Copy the system image to a private file (copy-on-write where possible), so that a
#              run never touches the configured image.
# Parameter:   dest                                  destination file
# Return:      exit code of cp
#-------------------------------------------------------------------------------------------------
q9_image_copy() {
	cp -c "$Q9_TARGET_IMAGE" "$1" 2>/dev/null || cp "$Q9_TARGET_IMAGE" "$1"
}

#-------------------------------------------------------------------------------------------------
# Function:    q9_image_put
# Description: Copy a module into a disk image and make it executable ("copy -r" alone sets no
#              execute attribute, and the target refuses to start the module with error 214).
# Parameter:   image                                 disk image file
#              file                                  local module file
#              path                                  path in the image (for example /CMDS/x)
# Return:      0 on success, 1 otherwise
#-------------------------------------------------------------------------------------------------
q9_image_put() {
	"$Q9_TOOLSHED" copy -r "$2" "$1,$3" >/dev/null 2>&1 || return 1
	"$Q9_TOOLSHED" attr "$1,$3" -e -w -r -pe -pr >/dev/null 2>&1
	return 0
}

#-------------------------------------------------------------------------------------------------
# Function:    q9_target_run
# Description: Boot the emulator on an image, log in and run an expect script body; everything
#              the target prints goes to a log file. The body sees the Tcl variable "prompt"
#              and ends the session itself or falls through to the common end (Ctrl-]).
#              Problems inside the body are written to the log as lines "TEST: <reason>".
#              The login comes from Q9_TARGET_USER/Q9_TARGET_PASSWORD through the
#              environment and never appears in a file.
# Parameter:   image                                 disk image file (a private copy)
#              log                                   log file
#              body                                  file with the expect commands to run
#              [timeout]                             expect timeout in seconds (default 240)
# Return:      exit code of expect
#-------------------------------------------------------------------------------------------------
q9_target_run() {
	local image="$1" log="$2" body="$3" tmo="${4:-240}" exp
	exp="$(dirname "$log")/q9_session.exp"
	{
		printf 'log_file -a {%s}\nset timeout %s\n' "$log" "$tmo"
		cat <<'EOF'
set send_slow {1 .003}
set prompt {[#$] ?$}
spawn ./build/macos/q9.exe --rom $env(Q9_ROM_IMAGE) --cf $env(Q9_SESSION_IMAGE)
expect {
	"devices online" {}
	timeout { send_log "\nTEST: BOOT TIMEOUT\n"; exit 1 }
}
send "\r"
set li 0
for {set i 0} {$i < 10 && !$li} {incr i} {
	expect {
		"User name?:" { send "$env(Q9_TARGET_USER)\r"; exp_continue }
		-re {Password[^\r\n]*:} { log_user 0; send "$env(Q9_TARGET_PASSWORD)\r"; log_user 1; exp_continue }
		-re $prompt { set li 1 }
		timeout { send "\r" }
	}
}
if {!$li} { send_log "\nTEST: LOGIN FAILED\n"; exit 1 }
EOF
		cat "$body"
		printf '\nsend "\\x1d"\nexpect eof\n'
	} > "$exp"
	( cd "$Q9_FLUX" && Q9_SESSION_IMAGE="$image" expect -f "$exp" >/dev/null 2>&1 )
}
