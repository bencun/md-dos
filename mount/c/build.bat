@echo off
rem Build MD-DOS inside DOSBox-X using Open Watcom for DOS.

if exist C:\OW\OWSETENV.BAT call C:\OW\OWSETENV.BAT
if exist C:\WATCOM\OWSETENV.BAT call C:\WATCOM\OWSETENV.BAT

if "%WATCOM%"=="" goto no_watcom

if not exist C:\BUILD mkdir C:\BUILD
cd \SRC\MDDOS

wcl -q -bt=dos -ml -2 -fe=C:\BUILD\MDDOS.EXE MAIN.C
if errorlevel 1 goto build_failed

echo.
echo Built C:\BUILD\MDDOS.EXE
goto done

:no_watcom
echo Open Watcom environment is not set.
echo Expected C:\OW\OWSETENV.BAT or C:\WATCOM\OWSETENV.BAT.
goto done

:build_failed
echo Build failed.

:done
