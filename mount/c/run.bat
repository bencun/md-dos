@echo off
if exist C:\BUILD\MDDOS.EXE C:\BUILD\MDDOS.EXE TEST.MD
if not exist C:\BUILD\MDDOS.EXE echo C:\BUILD\MDDOS.EXE not found. Run build.sh first.

:done
