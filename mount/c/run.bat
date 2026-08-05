@echo off
if "%1"=="" goto no_file
if exist C:\BUILD\MDDOS.EXE C:\BUILD\MDDOS.EXE %1
goto done

:no_file
if exist C:\BUILD\MDDOS.EXE C:\BUILD\MDDOS.EXE
if not exist C:\BUILD\MDDOS.EXE echo C:\BUILD\MDDOS.EXE not found. Run scripts/build.sh first.

:done
