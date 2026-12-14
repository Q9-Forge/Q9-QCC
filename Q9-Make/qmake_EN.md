# qmake

Build Q9 projects from a `q9makefile` and toolchain configuration.

## Usage

```text
qmake [options] [target]
qmake -?
```

## Options

| Option | Description |
| --- | --- |
| `-n`, `--dry-run` | Print commands without executing them |
| `-v` | Show target status during the build |
| `-vv` | Show executed commands and detailed dependency checks |
| `-f <file>`, `--file <file>` | Use `<file>` instead of `./q9makefile` |
| `-C <dir>`, `--config-dir <dir>` | Read `<dir>/qmake.conf` for toolchain settings |
| `-P <name>`, `--profile <name>` | Run only configuration `<name>` |
| `-D<NAME>=<value>` | Override a build variable on the command line |
| `--list-configs` | List configuration sections in the project file |
| `--dump-config` | Print variables of the configuration selected with `-P` |
| `--dump-rules` | Print rules and commands of the configuration selected with `-P` |
| `-?`, `-h`, `--help` | Show usage summary |

## Description

`qmake` is the portable build tool of the Q9 toolchain. It reads targets, variables, and dependency rules from `./q9makefile` (or the file given with `-f`) together with toolchain profiles from `qmake.conf`.

When no target is specified, `qmake` builds the global default target or the first target of each matching configuration profile.

## Examples

```text
qmake
qmake -P MQM -v
qmake -n -f project.q9make clean
qmake --list-configs
```
