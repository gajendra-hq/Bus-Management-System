# RAAJ DOOT — Premium 3D Bus Booking & Management System

**Tagline:** *Your Journey, Our Commitment.*  
**Stack:** C++17 + Crow + SQLite3 + HTML5 + CSS3 + Vanilla JavaScript + Three.js + GSAP

---

## Project Structure

```text
RAAJ-DOOT/
├── index.html          # Semantic HTML5 frontend (3D Hero, Search, Seat Map, Bookings, Admin)
├── style.css           # Royal Forest Green (#173C34), Warm Ivory (#F4F0E7), Champagne Gold (#C49A52)
├── script.js           # Three.js 5s 3D bus intro + REST API integration
├── server.cpp          # C++17 OOP backend (Crow HTTP + SQLite3 + BCrypt SHA-256 auth)
├── raajdoot-bus.glb    # 3D luxury coach model (CC BY 4.0 base + RAAJ DOOT livery)
├── raajdoot-logo.png   # Official RAAJ DOOT logo
├── raajdoot.db         # Auto-created SQLite database on first server run
├── CMakeLists.txt      # C++17 CMake build configuration
└── third_party/        # Self-contained Crow, standalone Asio, and SQLite3 amalgamation
```

---

## OOP Concepts Demonstrated in `server.cpp`

- **Encapsulation & RAII:** `DatabaseManager`, `SqlStatement`, and `TransactionGuard` manage SQLite handles, prepared statements, and atomic `BEGIN IMMEDIATE / COMMIT / ROLLBACK` transactions.
- **Inheritance & Polymorphism:** Abstract base class `User` with `Customer` and `Admin` subclasses overriding `getRoleLabel()` and `canManageFleet()`.
- **Composition:** `Application` composes `DatabaseManager`, `AuthManager`, and `BookingManager`; `BookingManager` uses `PaymentManager` for server-side fare calculation.
- **Exception Handling & STL:** `std::vector`, `std::unordered_map`, `std::mutex`, `std::unique_ptr`, and `std::runtime_error` / `std::invalid_argument`.

---

## Build & Run Instructions (Beginner-Friendly)

Using CMake + MinGW-w64 (`g++` C++17):

```powershell
cd C:\Users\gtraj\.gemini\antigravity\scratch\RAAJ-DOOT
cmake -S . -B build -G "MinGW Makefiles"
cmake --build build --config Release
.\build\raajdoot_server.exe
```

Then open **`http://localhost:8080`** in your browser.  
`raajdoot.db` is created and seeded automatically on first launch.

---

## Demo Login Credentials (Seeded in SQLite)

- **Demo Customer:** `guest@raajdoot.demo` / `Guest@123`
- **Demo Admin:** `admin@raajdoot.demo` / `Admin@123`

*(Note: Payments are simulated as Demo Simulation; no real card numbers or CVV are collected or stored.)*
