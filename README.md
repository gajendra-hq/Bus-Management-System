# RAAJ DOOT — Backend & SQLite Package (For Teammate)

This folder contains the complete **C++17 + Crow + SQLite3** backend for the RAAJ DOOT Bus Management System.

## Files Included
- `server.cpp` — Full OOP backend (`DatabaseManager`, `User`, `Customer`, `Admin`, `Bus`, `Route`, `Schedule`, `Seat`, `Booking`, `BookingManager`, `AuthManager`, `PaymentManager`, `Application`)
- `CMakeLists.txt` — CMake build configuration
- `third_party/` — Self-contained Crow (`crow_all.h`), standalone Asio, and SQLite3 (`sqlite3.c`, `sqlite3.h`)

*(Note: `raajdoot.db` is created and seeded automatically when the server runs for the first time.)*

## How to Combine with Frontend on GitHub
1. Put `server.cpp`, `CMakeLists.txt`, and `third_party/` into the root of the shared `bus-management-system` repository alongside `index.html`, `style.css`, `script.js`, `raajdoot-bus.glb`, and `raajdoot-logo.png`.
2. Add `raajdoot.db`, `*.exe`, `*.o`, and `build/` to `.gitignore`.
3. Build & run using CMake or `g++`:
   ```powershell
   gcc -O2 -c third_party/sqlite3.c -o sqlite3.o
   g++ -std=c++17 -O2 -DASIO_STANDALONE -DCROW_MAIN -Ithird_party server.cpp sqlite3.o -o raajdoot_server.exe -lws2_32 -lmswsock -lbcrypt
   .\raajdoot_server.exe
   ```
4. Open `http://localhost:8080`.
