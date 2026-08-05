@echo off
if "%1"=="" goto default_file
if exist C:\BUILD\MDDOS.EXE C:\BUILD\MDDOS.EXE %1
goto done

:default_file
if exist C:\BUILD\MDDOS.EXE C:\BUILD\MDDOS.EXE TEST.MD
if not exist C:\BUILD\MDDOS.EXE echo C:\BUILD\MDDOS.EXE not found. Run scripts/build.sh first.

:done
