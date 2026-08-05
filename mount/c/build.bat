@echo off
rem Build MD-DOS inside DOSBox-X using Open Watcom for DOS.

if not exist C:\BUILD mkdir C:\BUILD
if exist C:\BUILD\BUILD.LOG del C:\BUILD\BUILD.LOG
if exist C:\BUILD\BUILD.OK del C:\BUILD\BUILD.OK
if exist C:\BUILD\BUILD.FAIL del C:\BUILD\BUILD.FAIL

echo Building MD-DOS with Open Watcom... > C:\BUILD\BUILD.LOG
echo. >> C:\BUILD\BUILD.LOG

if exist C:\AUTOEXEC.BAT call C:\AUTOEXEC.BAT
if "%WATCOM%"=="" if exist C:\WATCOM\OWSETENV.BAT call C:\WATCOM\OWSETENV.BAT
if "%WATCOM%"=="" if exist C:\OW\OWSETENV.BAT call C:\OW\OWSETENV.BAT

if "%WATCOM%"=="" goto no_watcom

if not exist C:\SRC\MDDOS\MAIN.C goto no_source

cd \SRC\MDDOS

if exist C:\TEST.MD del C:\TEST.MD
if exist C:\SRC\MDDOS\TEST.MD copy C:\SRC\MDDOS\TEST.MD C:\TEST.MD >NUL

wcl -q -bt=dos -ml -2 -fe=C:\BUILD\MDDOS.EXE MAIN.C EDITOR.C SCREEN.C FILEIO.C FILEDLG.C DIALOG.C DOCUMENT.C MARKDOWN.C HELP.C >> C:\BUILD\BUILD.LOG
if errorlevel 1 goto build_failed

echo.
echo Built C:\BUILD\MDDOS.EXE
echo. >> C:\BUILD\BUILD.LOG
echo Built C:\BUILD\MDDOS.EXE >> C:\BUILD\BUILD.LOG
echo OK > C:\BUILD\BUILD.OK
goto done

:no_watcom
echo Open Watcom environment is not set.
echo Expected C:\AUTOEXEC.BAT, C:\WATCOM\OWSETENV.BAT, or C:\OW\OWSETENV.BAT.
echo Open Watcom environment is not set. >> C:\BUILD\BUILD.LOG
echo Expected C:\AUTOEXEC.BAT, C:\WATCOM\OWSETENV.BAT, or C:\OW\OWSETENV.BAT. >> C:\BUILD\BUILD.LOG
echo FAIL > C:\BUILD\BUILD.FAIL
goto done

:no_source
echo Source file not found:
echo C:\SRC\MDDOS\MAIN.C
echo Run scripts\sync-to-mount.sh from macOS first.
echo Source file not found: >> C:\BUILD\BUILD.LOG
echo C:\SRC\MDDOS\MAIN.C >> C:\BUILD\BUILD.LOG
echo Run scripts\sync-to-mount.sh from macOS first. >> C:\BUILD\BUILD.LOG
echo FAIL > C:\BUILD\BUILD.FAIL
goto done

:build_failed
echo Build failed.
echo. >> C:\BUILD\BUILD.LOG
echo Build failed. >> C:\BUILD\BUILD.LOG
echo FAIL > C:\BUILD\BUILD.FAIL

:done
