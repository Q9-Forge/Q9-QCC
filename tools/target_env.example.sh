#-------------------------------------------------------------------------------------------------
# File:        target_env.example.sh
#
# Description: Template of the local configuration for the target and reference tests. Copy it to
#              $HOME/.config/q9/target_env.sh (or set Q9_ENV_FILE) and fill in the paths of this
#              machine. Never commit the filled-in copy: it holds the login of the target system.
# Owner:       afoe / cla
# Version:     0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-30| 0.10| Initial version                                                          | cla
# 26-12-01| 0.11| Names of the reference tools                                             | cla
#---------+-----+--------------------------------------------------------------------------+------

# Reference tool chain (optional; only for the reference tests)
#Q9_REF_ROOT=/path/to/reference/installation
#Q9_REF_SETUP="$Q9_REF_ROOT/path/to/setup-script.sh"
#Q9_REF_DRIVE=M
#Q9_REF_SYS="$Q9_REF_ROOT/path/to/system-tree"
#Q9_REF_WINE="/path/to/wine"
#Q9_REF_WINEPREFIX="$HOME/.wine"
#Q9_REF_ARCH="arch -x86_64"
# names of the reference tools (without .exe), as installed in Q9_REF_BIN
#Q9_REF_ASM=r68
#Q9_REF_LINK=l68
#Q9_REF_MAKE=
# reference C libraries for the library comparison (Windows paths in link order)
#Q9_REF_CLIBS=

# Disk image tool (ToolShed "os9")
#Q9_TOOLSHED=/path/to/toolshed/os9

# Emulator and system image (target tests). Q9_FLUX may be a private copy with symlinks to the
# emulator build, because the tests write their image copies to $Q9_FLUX/local_images.
#Q9_FLUX=/path/to/Q9-Flux-68k
#Q9_TARGET_IMAGE=/path/to/system-image.hda
#Q9_ROM_IMAGE=/path/to/rom-image.bin
#Q9_TARGET_USER=
#Q9_TARGET_PASSWORD=
