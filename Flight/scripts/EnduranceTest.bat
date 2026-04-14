@echo off
SET /A "index = 1"
SET /A "count = 900"

:while
@echo %time%
     :spawnloop
     if %index% leq %count% (
          START /MIN Client.exe 127.0.0.1 27015 katl-kefd-B737-700.txt
          SET /A index = %index% + 1
          @echo %index%
          goto :spawnloop
          )
     timeout 250 > NUL
     SET /A index = 1
     goto :while
