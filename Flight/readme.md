# Group 10 - Flight Telemetry
## How to Run

1. Open `Flight.sln` in Visual Studio
2. **Build → Build Solution** 
3. Set `server` as startup project
4. Open `dashboard/dashboard.html` in your browser

---

## Running a Single Client

Open terminsl in the `Flight/` folder and run:

.\x64\Debug\client.exe 127.0.0.1 27015 .\data\katl-kefd-B737-700.txt


Or just double click `client.exe` in x64\Debug\

---

## Spawning Multiple Clients (Load Test)

Just  click one of the bat files in `x64\Debug\`:
- `LoadTest.bat` → spawns 25 aircraft using `katl-kefd-B737-700.txt`
- `LoadTest_Telem1.bat` → spawns 25 aircraft using `Telem1.txt`
- `LoadTest_Telem2.bat` → spawns 25 aircraft using `Telem2.txt`
- `LoadTest_Telem3.bat` → spawns 25 aircraft using `Telem3.txt`

Run multiple bat files at once to get 50, 75, or 100 aircraft simultaneously.

**To adjust the number of clients**, open the bat file change the `count` value:
```
SET /A "count = 25"   ← change this, Elliot recommended having max as 100
```



## Endurance Test



```
SET /A "count = 25"       ← number of clients per wave (match  load test count)
timeout 250 > NUL         ← seconds between waves 
```

