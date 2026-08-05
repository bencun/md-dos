@echo off
call C:\BUILD.BAT
if errorlevel 1 goto done

if exist C:\BUILD\MDDOS.EXE C:\BUILD\MDDOS.EXE TEST.MD

:done
