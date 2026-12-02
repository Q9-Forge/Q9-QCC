@echo off
rem -------------------------------------------------------------------------------------------------
rem File:        qmake.cmd
rem
rem Description: PATH fallback for qmake on Windows. Restores the real qmake.exe from the cache or
rem              rebuilds it with clang, then runs it with the original arguments.
rem Owner:       afoe / cla
rem Version:     0.20
rem
rem This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
rem
rem Edition History
rem ---------+-----+--------------------------------------------------------------------------+------
rem Date     | Ver.| Description                                                              | By
rem ---------+-----+--------------------------------------------------------------------------+------
rem 26-10-04 | 0.10| Initial version                                                          | afoe
rem 26-11-29 | 0.20| Header layout as in all files                                            | cla
rem ---------+-----+--------------------------------------------------------------------------+------
rem Install this directory LAST in PATH, after %Q9SDK%\DEVTOOLS\WINDOWS_X86_64\BIN. While the
rem real qmake.exe exists there, PATH finds it first and never reaches this
rem script. After "qmake clean" removed it, the next plain "qmake" lands here:
rem   1. restore the cached binary (cache\qmake-Windows-x86_64.exe), or
rem   2. only if that is missing, rebuild it with clang from Q9-Make\src.
rem Either way the real binary is installed and started with the original
rem arguments. Same two stages as the POSIX script "qmake" next to this file.
setlocal EnableExtensions EnableDelayedExpansion
if "%Q9SDK%"=="" (
  echo Set Q9SDK to the SDK root before calling qmake 1>&2
  exit /b 1
)
set "REAL=%Q9SDK%\DEVTOOLS\WINDOWS_X86_64\BIN\qmake.exe"
set "SELF=%~dp0"
set "CACHE=%SELF%cache\qmake-Windows-x86_64.exe"
set "SRCDIR=%SELF%..\.."
if not exist "%REAL%" (
  if not exist "%Q9SDK%\DEVTOOLS\WINDOWS_X86_64\BIN" mkdir "%Q9SDK%\DEVTOOLS\WINDOWS_X86_64\BIN"
  if exist "%CACHE%" (
    echo qmake: not found at %REAL%, restoring cached binary ... 1>&2
    copy /Y "%CACHE%" "%REAL%" >nul
  ) else (
    set "BUILD=%SRCDIR%\build\host-Windows"
    echo qmake: no cached binary, bootstrapping with clang into !BUILD! ... 1>&2
    if not exist "!BUILD!" mkdir "!BUILD!"
    clang -std=c89 -D_CRT_SECURE_NO_WARNINGS "-I%SRCDIR%\src" -o "!BUILD!\qmake.exe" "%SRCDIR%\src\qmake.c" "%SRCDIR%\src\platform_windows.c"
    if errorlevel 1 exit /b 1
    if not exist "%SELF%cache" mkdir "%SELF%cache"
    copy /Y "!BUILD!\qmake.exe" "%REAL%" >nul
    copy /Y "!BUILD!\qmake.exe" "%CACHE%" >nul
  )
  echo qmake: installed at %REAL% 1>&2
)
"%REAL%" %*
exit /b %errorlevel%
