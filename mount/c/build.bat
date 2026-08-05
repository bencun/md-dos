@echo off
rem Build MD-DOS inside DOSBox-X using Open Watcom for DOS.

if exist C:\AUTOEXEC.BAT call C:\AUTOEXEC.BAT
if "%WATCOM%"=="" if exist C:\WATCOM\OWSETENV.BAT call C:\WATCOM\OWSETENV.BAT
if "%WATCOM%"=="" if exist C:\OW\OWSETENV.BAT call C:\OW\OWSETENV.BAT

if "%WATCOM%"=="" goto no_watcom

if not exist C:\BUILD mkdir C:\BUILD
if not exist C:\SRC\MDDOS\MAIN.C goto no_source

cd \SRC\MDDOS

if exist C:\TEST.MD del C:\TEST.MD
if exist C:\SRC\MDDOS\TEST.MD copy C:\SRC\MDDOS\TEST.MD C:\TEST.MD >NUL

wcl -q -bt=dos -ml -2 -fe=C:\BUILD\MDDOS.EXE MAIN.C EDITOR.C SCREEN.C FILEIO.C
if errorlevel 1 goto build_failed

echo.
echo Built C:\BUILD\MDDOS.EXE
goto done

:no_watcom
echo Open Watcom environment is not set.
echo Expected C:\AUTOEXEC.BAT, C:\WATCOM\OWSETENV.BAT, or C:\OW\OWSETENV.BAT.
goto done

:no_source
echo Source file not found:
echo C:\SRC\MDDOS\MAIN.C
echo Run scripts\sync-to-mount.sh from macOS first.
goto done

:build_failed
echo Build failed.

:done
