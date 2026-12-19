/**
 * ============================================================================
 * RAAJ DOOT — Premium 3D Bus Booking & Management System
 * Backend Server (C++17 + Crow + SQLite3)
 * ----------------------------------------------------------------------------
 * Demonstrates OOPM Concepts:
 *  - Encapsulation, Abstraction, Constructors/Destructors (RAII)
 *  - Inheritance & Polymorphism (User -> Customer / Admin)
 *  - Composition (Application, BookingManager, AuthManager, PaymentManager)
 *  - Exception Handling, STL Containers, Atomic SQLite Transactions
 * ============================================================================
 */

#define _WIN32_WINNT 0x0A00
#define ASIO_STANDALONE

#include "crow_all.h"
#include "sqlite3.h"

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#endif

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

// ============================================================================
// Security & Hashing Utilities (Iterated Salted SHA-256 via Windows CNG)
// ============================================================================
class SecurityUtil {
public:
    static std::string toHex(const unsigned char* data, size_t len) {
        std::ostringstream oss;
        for (size_t i = 0; i < len; ++i) {
            oss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(data[i]);
        }
        return oss.str();
    }

    static std::string generateRandomHex(size_t bytes = 16) {
        std::vector<unsigned char> buf(bytes);
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<unsigned int> dis(0, 255);
        for (size_t i = 0; i < bytes; ++i) {
            buf[i] = static_cast<unsigned char>(dis(gen));
        }
        return toHex(buf.data(), buf.size());
    }

    static std::string sha256Hex(const std::string& input) {
#ifdef _WIN32
        BCRYPT_ALG_HANDLE hAlg = nullptr;
        BCRYPT_HASH_HANDLE hHash = nullptr;
        DWORD hashLen = 0, cbData = 0;

        if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
            throw std::runtime_error("Failed to open SHA-256 provider");
        }
        BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashLen), sizeof(DWORD), &cbData, 0);
        std::vector<unsigned char> hash(hashLen);

        if (BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0) != 0) {
            BCryptCloseAlgorithmProvider(hAlg, 0);
            throw std::runtime_error("Failed to create SHA-256 hash");
        }
        BCryptHashData(hHash, reinterpret_cast<PUCHAR>(const_cast<char*>(input.data())), static_cast<ULONG>(input.size()), 0);
        BCryptFinishHash(hHash, hash.data(), hashLen, 0);

        BCryptDestroyHash(hHash);
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return toHex(hash.data(), hash.size());
#else
        return input; // Fallback placeholder for non-Windows builds
#endif
    }

    static std::string hashPassword(const std::string& password, const std::string& salt) {
        std::string current = salt + ":" + password;
        for (int i = 0; i < 10000; ++i) {
            current = sha256Hex(current + ":" + salt);
        }
        return current;
    }

    static bool verifyPassword(const std::string& password, const std::string& salt, const std::string& expectedHash) {
        return hashPassword(password, salt) == expectedHash;
    }
};

// ============================================================================
// Domain OOP Hierarchy (User -> Customer / Admin)
// ============================================================================
class User {
protected:
    int id_;
    std::string fullName_;
    std::string email_;
    std::string phone_;
    std::string role_;

public:
    User(int id, std::string fullName, std::string email, std::string phone, std::string role)
        : id_(id), fullName_(std::move(fullName)), email_(std::move(email)), phone_(std::move(phone)), role_(std::move(role)) {}

    virtual ~User() = default;

    int getId() const { return id_; }
    const std::string& getFullName() const { return fullName_; }
    const std::string& getEmail() const { return email_; }
    const std::string& getPhone() const { return phone_; }
    const std::string& getRole() const { return role_; }

    // Polymorphic methods
    virtual std::string getRoleLabel() const = 0;
    virtual bool canManageFleet() const = 0;

    virtual crow::json::wvalue toJson() const {
        crow::json::wvalue j;
        j["id"] = id_;
        j["full_name"] = fullName_;
        j["email"] = email_;
        j["phone"] = phone_;
        j["role"] = role_;
        j["role_label"] = getRoleLabel();
        return j;
    }
};

class Customer : public User {
public:
    Customer(int id, std::string fullName, std::string email, std::string phone)
        : User(id, std::move(fullName), std::move(email), std::move(phone), "customer") {}

    std::string getRoleLabel() const override { return "Traveller"; }
    bool canManageFleet() const override { return false; }
};

class Admin : public User {
public:
    Admin(int id, std::string fullName, std::string email, std::string phone)
        : User(id, std::move(fullName), std::move(email), std::move(phone), "admin") {}

    std::string getRoleLabel() const override { return "Fleet Administrator"; }
    bool canManageFleet() const override { return true; }
};

// ============================================================================
// Domain Entities (Bus, Route, Schedule, Seat, Booking)
// ============================================================================
class Bus {
private:
    int id_;
    std::string busCode_;
    std::string name_;
    std::string category_;
    int totalSeats_;
    std::string facilities_;
    bool isDemo_;

public:
    Bus(int id, std::string code, std::string name, std::string category, int seats, std::string facilities, bool isDemo)
        : id_(id), busCode_(std::move(code)), name_(std::move(name)), category_(std::move(category)),
          totalSeats_(seats), facilities_(std::move(facilities)), isDemo_(isDemo) {}

    int getId() const { return id_; }
    const std::string& getName() const { return name_; }

    crow::json::wvalue toJson() const {
        crow::json::wvalue j;
        j["id"] = id_;
        j["bus_code"] = busCode_;
        j["name"] = name_;
        j["category"] = category_;
        j["total_seats"] = totalSeats_;
        j["facilities"] = facilities_;
        j["is_demo"] = isDemo_;
        return j;
    }
};

class Route {
private:
    int id_;
    std::string source_;
    std::string destination_;
    int distanceKm_;
    std::string estimatedDuration_;

public:
    Route(int id, std::string src, std::string dst, int dist, std::string dur)
        : id_(id), source_(std::move(src)), destination_(std::move(dst)),
          distanceKm_(dist), estimatedDuration_(std::move(dur)) {}

    crow::json::wvalue toJson() const {
        crow::json::wvalue j;
        j["id"] = id_;
        j["source"] = source_;
        j["destination"] = destination_;
        j["distance_km"] = distanceKm_;
        j["estimated_duration"] = estimatedDuration_;
        return j;
    }
};

class Schedule {
private:
    int id_;
    int busId_;
    int routeId_;
    std::string travelDate_;
    std::string departureTime_;
    std::string arrivalTime_;
    double baseFare_;
    std::string status_;

public:
    Schedule(int id, int busId, int routeId, std::string date, std::string dep, std::string arr, double fare, std::string status)
        : id_(id), busId_(busId), routeId_(routeId), travelDate_(std::move(date)),
          departureTime_(std::move(dep)), arrivalTime_(std::move(arr)), baseFare_(fare), status_(std::move(status)) {}

    int getId() const { return id_; }
    double getBaseFare() const { return baseFare_; }
    const std::string& getStatus() const { return status_; }
};

class Seat {
private:
    std::string seatNumber_;
    std::string seatType_;
    bool isBooked_;

public:
    Seat(std::string num, std::string type, bool booked)
        : seatNumber_(std::move(num)), seatType_(std::move(type)), isBooked_(booked) {}

    crow::json::wvalue toJson() const {
        crow::json::wvalue j;
        j["seat_number"] = seatNumber_;
        j["seat_type"] = seatType_;
        j["is_booked"] = isBooked_;
        return j;
    }
};

class Booking {
private:
    std::string bookingRef_;
    int userId_;
    int scheduleId_;
    double totalFare_;
    std::string status_;

public:
    Booking(std::string ref, int userId, int scheduleId, double fare, std::string status)
        : bookingRef_(std::move(ref)), userId_(userId), scheduleId_(scheduleId), totalFare_(fare), status_(std::move(status)) {}

    const std::string& getRef() const { return bookingRef_; }
    double getTotalFare() const { return totalFare_; }
    const std::string& getStatus() const { return status_; }
};

// ============================================================================
// RAII SQLite Statement & Transaction Helpers
// ============================================================================
class SqlStatement {
private:
    sqlite3_stmt* stmt_ = nullptr;

public:
    SqlStatement(sqlite3* db, const std::string& sql) {
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt_, nullptr) != SQLITE_OK) {
            std::cerr << "[SQLite Prepare Error] " << sqlite3_errmsg(db) << "\n";
            throw std::runtime_error("Internal database error.");
        }
    }

    ~SqlStatement() {
        if (stmt_) sqlite3_finalize(stmt_);
    }

    SqlStatement(const SqlStatement&) = delete;
    SqlStatement& operator=(const SqlStatement&) = delete;

    sqlite3_stmt* get() const { return stmt_; }

    void bindText(int idx, const std::string& val) {
        sqlite3_bind_text(stmt_, idx, val.c_str(), -1, SQLITE_TRANSIENT);
    }
    void bindInt(int idx, int val) { sqlite3_bind_int(stmt_, idx, val); }
    void bindDouble(int idx, double val) { sqlite3_bind_double(stmt_, idx, val); }
    void bindNull(int idx) { sqlite3_bind_null(stmt_, idx); }
};

class TransactionGuard {
private:
    sqlite3* db_;
    bool committed_ = false;

public:
    explicit TransactionGuard(sqlite3* db) : db_(db) {
        char* err = nullptr;
        if (sqlite3_exec(db_, "BEGIN IMMEDIATE;", nullptr, nullptr, &err) != SQLITE_OK) {
            std::string msg = err ? err : "Failed to begin transaction";
            sqlite3_free(err);
            throw std::runtime_error(msg);
        }
    }

    ~TransactionGuard() {
        if (!committed_) {
            sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
        }
    }

    void commit() {
        char* err = nullptr;
        if (sqlite3_exec(db_, "COMMIT;", nullptr, nullptr, &err) != SQLITE_OK) {
            std::string msg = err ? err : "Failed to commit transaction";
            sqlite3_free(err);
            throw std::runtime_error(msg);
        }
        committed_ = true;
    }
};

// ============================================================================
// DatabaseManager — Persistent SQLite Storage + Auto-Schema + Idempotent Seed
// ============================================================================
class DatabaseManager {
private:
    sqlite3* db_ = nullptr;
    std::mutex dbMutex_;

    void execSql(const std::string& sql) {
        char* err = nullptr;
        if (sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &err) != SQLITE_OK) {
            std::string msg = err ? err : "SQLite exec error";
            sqlite3_free(err);
            throw std::runtime_error(msg);
        }
    }

    void createTables() {
        execSql("PRAGMA foreign_keys = ON;");
        execSql(R"SQL(
            CREATE TABLE IF NOT EXISTS users (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                full_name TEXT NOT NULL,
                email TEXT NOT NULL UNIQUE,
                phone TEXT NOT NULL,
                password_hash TEXT NOT NULL,
                salt TEXT NOT NULL,
                role TEXT NOT NULL DEFAULT 'customer',
                created_at TEXT NOT NULL DEFAULT (datetime('now'))
            );

            CREATE TABLE IF NOT EXISTS buses (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                bus_code TEXT NOT NULL UNIQUE,
                name TEXT NOT NULL,
                category TEXT NOT NULL,
                total_seats INTEGER NOT NULL DEFAULT 32,
                facilities TEXT NOT NULL,
                is_active INTEGER NOT NULL DEFAULT 1,
                is_demo INTEGER NOT NULL DEFAULT 1
            );

            CREATE TABLE IF NOT EXISTS routes (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                source TEXT NOT NULL,
                destination TEXT NOT NULL,
                distance_km INTEGER NOT NULL,
                estimated_duration TEXT NOT NULL,
                UNIQUE(source, destination)
            );

            CREATE TABLE IF NOT EXISTS schedules (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                bus_id INTEGER NOT NULL,
                route_id INTEGER NOT NULL,
                travel_date TEXT NOT NULL,
                departure_time TEXT NOT NULL,
                arrival_time TEXT NOT NULL,
                base_fare REAL NOT NULL,
                status TEXT NOT NULL DEFAULT 'Scheduled',
                FOREIGN KEY(bus_id) REFERENCES buses(id) ON DELETE CASCADE,
                FOREIGN KEY(route_id) REFERENCES routes(id) ON DELETE CASCADE
            );

            CREATE TABLE IF NOT EXISTS seats (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                schedule_id INTEGER NOT NULL,
                seat_number TEXT NOT NULL,
                seat_type TEXT NOT NULL DEFAULT 'Standard',
                is_booked INTEGER NOT NULL DEFAULT 0,
                booking_id INTEGER,
                UNIQUE(schedule_id, seat_number),
                FOREIGN KEY(schedule_id) REFERENCES schedules(id) ON DELETE CASCADE
            );

            CREATE TABLE IF NOT EXISTS bookings (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                booking_ref TEXT NOT NULL UNIQUE,
                user_id INTEGER NOT NULL,
                schedule_id INTEGER NOT NULL,
                total_fare REAL NOT NULL,
                status TEXT NOT NULL DEFAULT 'Confirmed' CHECK(status IN ('Confirmed', 'Cancelled')),
                created_at TEXT NOT NULL DEFAULT (datetime('now')),
                cancelled_at TEXT,
                FOREIGN KEY(user_id) REFERENCES users(id),
                FOREIGN KEY(schedule_id) REFERENCES schedules(id)
            );

            CREATE TABLE IF NOT EXISTS booking_passengers (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                booking_id INTEGER NOT NULL,
                seat_number TEXT NOT NULL,
                passenger_name TEXT NOT NULL,
                age INTEGER NOT NULL,
                gender TEXT NOT NULL,
                phone TEXT NOT NULL,
                email TEXT NOT NULL,
                FOREIGN KEY(booking_id) REFERENCES bookings(id) ON DELETE CASCADE
            );

            CREATE TABLE IF NOT EXISTS payments (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                booking_id INTEGER NOT NULL,
                amount REAL NOT NULL,
                method TEXT NOT NULL DEFAULT 'Demo Simulation',
                status TEXT NOT NULL DEFAULT 'DEMO_PAID' CHECK(status IN ('DEMO_PAID', 'REFUNDED_DEMO')),
                transaction_ref TEXT NOT NULL UNIQUE,
                created_at TEXT NOT NULL DEFAULT (datetime('now')),
                FOREIGN KEY(booking_id) REFERENCES bookings(id) ON DELETE CASCADE
            );

            CREATE TABLE IF NOT EXISTS admin_activity_logs (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                admin_user_id INTEGER NOT NULL,
                action TEXT NOT NULL,
                details TEXT NOT NULL,
                created_at TEXT NOT NULL DEFAULT (datetime('now')),
                FOREIGN KEY(admin_user_id) REFERENCES users(id)
            );

            CREATE INDEX IF NOT EXISTS idx_routes_src_dst ON routes(source, destination);
            CREATE INDEX IF NOT EXISTS idx_schedules_route_date ON schedules(route_id, travel_date);
            CREATE INDEX IF NOT EXISTS idx_seats_sched_booked ON seats(schedule_id, is_booked);
            CREATE INDEX IF NOT EXISTS idx_bookings_user ON bookings(user_id);
        )SQL");
    }

    static std::string todayDateOffset(int daysOffset) {
        auto now = std::chrono::system_clock::now() + std::chrono::hours(24 * daysOffset);
        std::time_t t = std::chrono::system_clock::to_time_t(now);
        std::tm tmBuf{};
#ifdef _WIN32
        localtime_s(&tmBuf, &t);
#else
        localtime_r(&t, &tmBuf);
#endif
        std::ostringstream oss;
        oss << std::put_time(&tmBuf, "%Y-%m-%d");
        return oss.str();
    }

    void seedSeatsForSchedule(int scheduleId, const std::vector<std::string>& preBooked) {
        const char* cols[] = {"A", "B", "C", "D"};
        for (int r = 1; r <= 8; ++r) {
            for (int c = 0; c < 4; ++c) {
                std::string seatNum = std::to_string(r) + cols[c];
                std::string seatType = (c == 0 || c == 3) ? "Window" : "Aisle";
                int booked = std::find(preBooked.begin(), preBooked.end(), seatNum) != preBooked.end() ? 1 : 0;

                SqlStatement st(db_, "INSERT OR IGNORE INTO seats(schedule_id, seat_number, seat_type, is_booked) VALUES(?, ?, ?, ?);");
                st.bindInt(1, scheduleId);
                st.bindText(2, seatNum);
                st.bindText(3, seatType);
                st.bindInt(4, booked);
                sqlite3_step(st.get());
            }
        }
    }

    void seedInitialDataIfEmpty() {
        // Check if users already exist (idempotent seed)
        {
            SqlStatement check(db_, "SELECT COUNT(*) FROM users;");
            if (sqlite3_step(check.get()) == SQLITE_ROW && sqlite3_column_int(check.get(), 0) > 0) {
                return;
            }
        }

        TransactionGuard tx(db_);

        // 1. Seed Demo Admin & Demo Customer
        {
            std::string adminSalt = SecurityUtil::generateRandomHex(16);
            std::string adminHash = SecurityUtil::hashPassword("Admin@123", adminSalt);
            SqlStatement st(db_, "INSERT INTO users(full_name, email, phone, password_hash, salt, role) VALUES(?, ?, ?, ?, ?, 'admin');");
            st.bindText(1, "Raaj Doot Admin (Demo)");
            st.bindText(2, "admin@raajdoot.demo");
            st.bindText(3, "+91 90000 00001");
            st.bindText(4, adminHash);
            st.bindText(5, adminSalt);
            sqlite3_step(st.get());
        }
        {
            std::string custSalt = SecurityUtil::generateRandomHex(16);
            std::string custHash = SecurityUtil::hashPassword("Guest@123", custSalt);
            SqlStatement st(db_, "INSERT INTO users(full_name, email, phone, password_hash, salt, role) VALUES(?, ?, ?, ?, ?, 'customer');");
            st.bindText(1, "Aarav Sharma (Demo)");
            st.bindText(2, "guest@raajdoot.demo");
            st.bindText(3, "+91 90000 00002");
            st.bindText(4, custHash);
            st.bindText(5, custSalt);
            sqlite3_step(st.get());
        }

        // 2. Seed Sample Buses
        const std::vector<std::tuple<std::string, std::string, std::string, std::string>> sampleBuses = {
            {"RD-101", "Raaj Doot Malwa Executive", "AC Sleeper", "Air Conditioning,USB-C Charging,Reading Lights,Luggage Space,Sleeper Facilities"},
            {"RD-102", "Raaj Doot Narmada Cruiser", "Premium Luxury Coach", "Air Conditioning,USB-C Charging,Reading Lights,Luggage Space,Sleeper Facilities,Wi-Fi"},
            {"RD-103", "Raaj Doot Avantika Shuttle", "AC Seater", "Comfortable Seating,Air Conditioning,USB-C Charging,Luggage Space"},
            {"RD-104", "Raaj Doot Vindhya Tourer", "AC Sleeper", "Air Conditioning,USB-C Charging,Reading Lights,Luggage Space,Sleeper Facilities"}
        };

        for (const auto& b : sampleBuses) {
            SqlStatement st(db_, "INSERT INTO buses(bus_code, name, category, total_seats, facilities, is_demo) VALUES(?, ?, ?, 32, ?, 1);");
            st.bindText(1, std::get<0>(b));
            st.bindText(2, std::get<1>(b));
            st.bindText(3, std::get<2>(b));
            st.bindText(4, std::get<3>(b));
            sqlite3_step(st.get());
        }

        // 3. Seed Sample Madhya Pradesh Routes
        const std::vector<std::tuple<std::string, std::string, int, std::string>> sampleRoutes = {
            {"Indore", "Bhopal", 195, "3h 30m"},
            {"Bhopal", "Jabalpur", 320, "6h 15m"},
            {"Indore", "Ujjain", 56, "1h 30m"},
            {"Gwalior", "Bhopal", 415, "7h 30m"}
        };

        for (const auto& r : sampleRoutes) {
            SqlStatement st(db_, "INSERT INTO routes(source, destination, distance_km, estimated_duration) VALUES(?, ?, ?, ?);");
            st.bindText(1, std::get<0>(r));
            st.bindText(2, std::get<1>(r));
            st.bindInt(3, std::get<2>(r));
            st.bindText(4, std::get<3>(r));
            sqlite3_step(st.get());
        }

        // 4. Seed Sample Schedules for Today & Tomorrow
        std::string today = todayDateOffset(0);
        std::string tomorrow = todayDateOffset(1);

        const std::vector<std::tuple<int, int, std::string, std::string, std::string, double, std::vector<std::string>>> sampleScheds = {
            {1, 1, today, "07:15", "10:45", 550.0, {"1A", "1B", "2C", "3D"}},
            {2, 1, today, "17:30", "21:00", 690.0, {"1C", "2A", "4B"}},
            {2, 2, today, "21:30", "03:45", 890.0, {"1A", "2B", "5C"}},
            {3, 3, today, "09:00", "10:30", 240.0, {"1D", "2C"}},
            {4, 4, today, "20:00", "03:30", 1120.0, {"1A", "3B", "4D"}},
            {1, 1, tomorrow, "07:15", "10:45", 550.0, {"1A", "2C"}},
            {2, 2, tomorrow, "21:30", "03:45", 890.0, {"1B"}},
            {3, 3, tomorrow, "09:00", "10:30", 240.0, {}},
            {4, 4, tomorrow, "20:00", "03:30", 1120.0, {"1D"}}
        };

        for (const auto& s : sampleScheds) {
            SqlStatement st(db_, "INSERT INTO schedules(bus_id, route_id, travel_date, departure_time, arrival_time, base_fare) VALUES(?, ?, ?, ?, ?, ?);");
            st.bindInt(1, std::get<0>(s));
            st.bindInt(2, std::get<1>(s));
            st.bindText(3, std::get<2>(s));
            st.bindText(4, std::get<3>(s));
            st.bindText(5, std::get<4>(s));
            st.bindDouble(6, std::get<5>(s));
            sqlite3_step(st.get());
            int schedId = static_cast<int>(sqlite3_last_insert_rowid(db_));
            seedSeatsForSchedule(schedId, std::get<6>(s));
        }

        tx.commit();
        std::cout << "[DB] Seeded initial demonstration RAAJ DOOT data into SQLite.\n";
    }

public:
    explicit DatabaseManager(const std::string& dbPath) {
        if (sqlite3_open(dbPath.c_str(), &db_) != SQLITE_OK) {
            throw std::runtime_error("Unable to open SQLite database: " + dbPath);
        }
        createTables();
        seedInitialDataIfEmpty();
    }

    ~DatabaseManager() {
        if (db_) sqlite3_close(db_);
    }

    DatabaseManager(const DatabaseManager&) = delete;
    DatabaseManager& operator=(const DatabaseManager&) = delete;

    sqlite3* raw() const { return db_; }
    std::mutex& mutex() { return dbMutex_; }

    void createSeatsForNewSchedule(int scheduleId) {
        seedSeatsForSchedule(scheduleId, {});
    }
};

// ============================================================================
// AuthManager — Registration, Login, Session Expiry & Role Checks
// ============================================================================
struct SessionInfo {
    int userId;
    std::string role;
    std::chrono::steady_clock::time_point expiresAt;
};

class AuthManager {
private:
    DatabaseManager& db_;
    std::unordered_map<std::string, SessionInfo> sessions_;
    std::mutex sessionMutex_;

public:
    explicit AuthManager(DatabaseManager& db) : db_(db) {}

    std::pair<std::string, std::unique_ptr<User>> registerUser(
        const std::string& fullName,
        const std::string& email,
        const std::string& phone,
        const std::string& password
    ) {
        if (fullName.size() < 2 || email.find('@') == std::string::npos || phone.size() < 8 || password.size() < 6) {
            throw std::invalid_argument("Invalid registration details. Password must be at least 6 characters.");
        }

        std::lock_guard<std::mutex> lock(db_.mutex());
        {
            SqlStatement check(db_.raw(), "SELECT id FROM users WHERE lower(email) = lower(?);");
            check.bindText(1, email);
            if (sqlite3_step(check.get()) == SQLITE_ROW) {
                throw std::runtime_error("An account with this email already exists.");
            }
        }

        std::string salt = SecurityUtil::generateRandomHex(16);
        std::string hash = SecurityUtil::hashPassword(password, salt);

        SqlStatement ins(db_.raw(), "INSERT INTO users(full_name, email, phone, password_hash, salt, role) VALUES(?, lower(?), ?, ?, ?, 'customer');");
        ins.bindText(1, fullName);
        ins.bindText(2, email);
        ins.bindText(3, phone);
        ins.bindText(4, hash);
        ins.bindText(5, salt);
        if (sqlite3_step(ins.get()) != SQLITE_DONE) {
            throw std::runtime_error("Failed to create user account.");
        }

        int newId = static_cast<int>(sqlite3_last_insert_rowid(db_.raw()));
        auto user = std::make_unique<Customer>(newId, fullName, email, phone);
        std::string token = issueToken(newId, "customer");
        return {token, std::move(user)};
    }

    std::pair<std::string, std::unique_ptr<User>> login(const std::string& email, const std::string& password) {
        std::lock_guard<std::mutex> lock(db_.mutex());
        SqlStatement st(db_.raw(), "SELECT id, full_name, email, phone, password_hash, salt, role FROM users WHERE lower(email) = lower(?);");
        st.bindText(1, email);

        if (sqlite3_step(st.get()) != SQLITE_ROW) {
            throw std::runtime_error("Invalid email or password.");
        }

        int id = sqlite3_column_int(st.get(), 0);
        std::string fullName = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 1));
        std::string dbEmail = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 2));
        std::string phone = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 3));
        std::string hash = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 4));
        std::string salt = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 5));
        std::string role = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 6));

        if (!SecurityUtil::verifyPassword(password, salt, hash)) {
            throw std::runtime_error("Invalid email or password.");
        }

        std::unique_ptr<User> user;
        if (role == "admin") {
            user = std::make_unique<Admin>(id, fullName, dbEmail, phone);
        } else {
            user = std::make_unique<Customer>(id, fullName, dbEmail, phone);
        }

        std::string token = issueToken(id, role);
        return {token, std::move(user)};
    }

    std::string issueToken(int userId, const std::string& role) {
        std::lock_guard<std::mutex> lock(sessionMutex_);
        std::string token = SecurityUtil::generateRandomHex(24);
        sessions_[token] = SessionInfo{
            userId,
            role,
            std::chrono::steady_clock::now() + std::chrono::hours(2)
        };
        return token;
    }

    void logout(const std::string& token) {
        std::lock_guard<std::mutex> lock(sessionMutex_);
        sessions_.erase(token);
    }

    std::unique_ptr<User> authenticateRequest(const crow::request& req) {
        std::string auth = req.get_header_value("Authorization");
        if (auth.rfind("Bearer ", 0) != 0) {
            return nullptr;
        }
        std::string token = auth.substr(7);

        int userId = -1;
        {
            std::lock_guard<std::mutex> lock(sessionMutex_);
            auto it = sessions_.find(token);
            if (it == sessions_.end()) return nullptr;
            if (std::chrono::steady_clock::now() > it->second.expiresAt) {
                sessions_.erase(it);
                return nullptr;
            }
            userId = it->second.userId;
        }

        std::lock_guard<std::mutex> dbLock(db_.mutex());
        SqlStatement st(db_.raw(), "SELECT id, full_name, email, phone, role FROM users WHERE id = ?;");
        st.bindInt(1, userId);
        if (sqlite3_step(st.get()) != SQLITE_ROW) return nullptr;

        int id = sqlite3_column_int(st.get(), 0);
        std::string fullName = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 1));
        std::string email = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 2));
        std::string phone = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 3));
        std::string role = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 4));

        if (role == "admin") return std::make_unique<Admin>(id, fullName, email, phone);
        return std::make_unique<Customer>(id, fullName, email, phone);
    }
};

// ============================================================================
// PaymentManager — Server-Side Fare Calculation & Demo Payment Simulation
// ============================================================================
class PaymentManager {
public:
    static double calculateServerTotalFare(double baseFarePerSeat, int seatCount) {
        double base = baseFarePerSeat * seatCount;
        double tax = std::round(base * 0.05); // 5% service & GST calculated on server
        return base + tax;
    }

    static std::string recordDemoPayment(sqlite3* db, int bookingId, double amount) {
        std::string txRef = "PAY-DEMO-" + SecurityUtil::generateRandomHex(4);
        std::transform(txRef.begin(), txRef.end(), txRef.begin(), ::toupper);

        SqlStatement st(db, "INSERT INTO payments(booking_id, amount, method, status, transaction_ref) VALUES(?, ?, 'Demo Simulation (No Real Card Stored)', 'DEMO_PAID', ?);");
        st.bindInt(1, bookingId);
        st.bindDouble(2, amount);
        st.bindText(3, txRef);
        if (sqlite3_step(st.get()) != SQLITE_DONE) {
            throw std::runtime_error("Failed to record demo payment.");
        }
        return txRef;
    }
};

// ============================================================================
// BookingManager — Atomic Transactional Seat Reservation & Cancellation
// ============================================================================
class BookingManager {
private:
    DatabaseManager& db_;

public:
    explicit BookingManager(DatabaseManager& db) : db_(db) {}

    crow::json::wvalue createBooking(
        int userId,
        int scheduleId,
        const std::vector<std::string>& seats,
        const std::string& paxName,
        int paxAge,
        const std::string& paxGender,
        const std::string& paxPhone,
        const std::string& paxEmail
    ) {
        if (seats.empty() || seats.size() > 6) {
            throw std::invalid_argument("Select between 1 and 6 seats.");
        }
        if (paxName.size() < 2 || paxAge < 1 || paxAge > 120 || paxPhone.size() < 8 || paxEmail.find('@') == std::string::npos) {
            throw std::invalid_argument("Invalid passenger details.");
        }

        std::lock_guard<std::mutex> lock(db_.mutex());
        TransactionGuard tx(db_.raw());

        // 1. Fetch authoritative schedule fare from DB (never trust client price)
        double baseFare = 0.0;
        {
            SqlStatement st(db_.raw(), "SELECT base_fare FROM schedules WHERE id = ? AND status = 'Scheduled';");
            st.bindInt(1, scheduleId);
            if (sqlite3_step(st.get()) != SQLITE_ROW) {
                throw std::runtime_error("Selected schedule is unavailable.");
            }
            baseFare = sqlite3_column_double(st.get(), 0);
        }

        // 2. Verify all requested seats exist and are unbooked atomically
        for (const auto& seatNum : seats) {
            SqlStatement st(db_.raw(), "SELECT is_booked FROM seats WHERE schedule_id = ? AND seat_number = ?;");
            st.bindInt(1, scheduleId);
            st.bindText(2, seatNum);
            if (sqlite3_step(st.get()) != SQLITE_ROW) {
                throw std::runtime_error("Seat " + seatNum + " does not exist on this schedule.");
            }
            if (sqlite3_column_int(st.get(), 0) != 0) {
                throw std::runtime_error("Seat " + seatNum + " is already booked. Please choose another seat.");
            }
        }

        double totalFare = PaymentManager::calculateServerTotalFare(baseFare, static_cast<int>(seats.size()));
        std::string bookingRef = "RD-" + SecurityUtil::generateRandomHex(3);
        std::transform(bookingRef.begin(), bookingRef.end(), bookingRef.begin(), ::toupper);

        // 3. Insert booking
        int bookingId = 0;
        {
            SqlStatement st(db_.raw(), "INSERT INTO bookings(booking_ref, user_id, schedule_id, total_fare, status) VALUES(?, ?, ?, ?, 'Confirmed');");
            st.bindText(1, bookingRef);
            st.bindInt(2, userId);
            st.bindInt(3, scheduleId);
            st.bindDouble(4, totalFare);
            if (sqlite3_step(st.get()) != SQLITE_DONE) {
                throw std::runtime_error("Failed to create booking.");
            }
            bookingId = static_cast<int>(sqlite3_last_insert_rowid(db_.raw()));
        }

        // 4. Lock seats & insert passenger rows
        for (const auto& seatNum : seats) {
            SqlStatement upd(db_.raw(), "UPDATE seats SET is_booked = 1, booking_id = ? WHERE schedule_id = ? AND seat_number = ? AND is_booked = 0;");
            upd.bindInt(1, bookingId);
            upd.bindInt(2, scheduleId);
            upd.bindText(3, seatNum);
            if (sqlite3_step(upd.get()) != SQLITE_DONE || sqlite3_changes(db_.raw()) != 1) {
                throw std::runtime_error("Concurrent booking conflict on seat " + seatNum);
            }

            SqlStatement pax(db_.raw(), "INSERT INTO booking_passengers(booking_id, seat_number, passenger_name, age, gender, phone, email) VALUES(?, ?, ?, ?, ?, ?, ?);");
            pax.bindInt(1, bookingId);
            pax.bindText(2, seatNum);
            pax.bindText(3, paxName);
            pax.bindInt(4, paxAge);
            pax.bindText(5, paxGender);
            pax.bindText(6, paxPhone);
            pax.bindText(7, paxEmail);
            sqlite3_step(pax.get());
        }

        // 5. Record simulated payment
        std::string txRef = PaymentManager::recordDemoPayment(db_.raw(), bookingId, totalFare);
        tx.commit();

        crow::json::wvalue res;
        res["booking_ref"] = bookingRef;
        res["total_fare"] = totalFare;
        res["status"] = "Confirmed";
        res["payment_ref"] = txRef;
        res["payment_mode"] = "Demo Simulation";
        return res;
    }

    void cancelBooking(int userId, bool isAdmin, const std::string& bookingRef) {
        std::lock_guard<std::mutex> lock(db_.mutex());
        TransactionGuard tx(db_.raw());

        int bookingId = 0;
        int ownerId = 0;
        std::string status;
        {
            SqlStatement st(db_.raw(), "SELECT id, user_id, status FROM bookings WHERE booking_ref = ?;");
            st.bindText(1, bookingRef);
            if (sqlite3_step(st.get()) != SQLITE_ROW) {
                throw std::runtime_error("Booking not found.");
            }
            bookingId = sqlite3_column_int(st.get(), 0);
            ownerId = sqlite3_column_int(st.get(), 1);
            status = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 2));
        }

        if (!isAdmin && ownerId != userId) {
            throw std::runtime_error("Forbidden: You can only cancel your own booking.");
        }
        if (status == "Cancelled") {
            throw std::runtime_error("Booking is already cancelled.");
        }

        {
            SqlStatement upd(db_.raw(), "UPDATE bookings SET status = 'Cancelled', cancelled_at = datetime('now') WHERE id = ?;");
            upd.bindInt(1, bookingId);
            sqlite3_step(upd.get());
        }
        {
            SqlStatement release(db_.raw(), "UPDATE seats SET is_booked = 0, booking_id = NULL WHERE booking_id = ?;");
            release.bindInt(1, bookingId);
            sqlite3_step(release.get());
        }
        {
            SqlStatement pay(db_.raw(), "UPDATE payments SET status = 'REFUNDED_DEMO' WHERE booking_id = ?;");
            pay.bindInt(1, bookingId);
            sqlite3_step(pay.get());
        }

        tx.commit();
    }
};

// ============================================================================
// Application — Crow HTTP Server + Static File Serving + JSON REST APIs
// ============================================================================
class Application {
private:
    DatabaseManager db_;
    AuthManager auth_;
    BookingManager bookingMgr_;
    crow::App<crow::CORSHandler> app_;

    static crow::response jsonError(int code, const std::string& msg) {
        crow::json::wvalue j;
        j["error"] = msg;
        crow::response res(code, j);
        res.add_header("Content-Type", "application/json");
        return res;
    }

    static std::string mimeTypeFor(const std::string& path) {
        if (path.size() >= 5 && path.rfind(".html") == path.size() - 5) return "text/html; charset=utf-8";
        if (path.size() >= 4 && path.rfind(".css") == path.size() - 4) return "text/css; charset=utf-8";
        if (path.size() >= 3 && path.rfind(".js") == path.size() - 3) return "application/javascript; charset=utf-8";
        if (path.size() >= 4 && path.rfind(".png") == path.size() - 4) return "image/png";
        if (path.size() >= 4 && path.rfind(".glb") == path.size() - 4) return "model/gltf-binary";
        return "application/octet-stream";
    }

    static crow::response serveStaticFile(const std::string& filename) {
        if (filename.find("..") != std::string::npos || filename.find('/') != std::string::npos || filename.find('\\') != std::string::npos) {
            return crow::response(403, "Forbidden");
        }
        std::ifstream file(filename, std::ios::binary);
        if (!file) {
            return crow::response(404, "Not Found");
        }
        std::ostringstream ss;
        ss << file.rdbuf();
        crow::response res(200, ss.str());
        res.add_header("Content-Type", mimeTypeFor(filename));
        return res;
    }

    void logAdminAction(int adminId, const std::string& action, const std::string& details) {
        SqlStatement st(db_.raw(), "INSERT INTO admin_activity_logs(admin_user_id, action, details) VALUES(?, ?, ?);");
        st.bindInt(1, adminId);
        st.bindText(2, action);
        st.bindText(3, details);
        sqlite3_step(st.get());
    }

    void registerRoutes() {
        // Static Frontend Files (Same Origin)
        CROW_ROUTE(app_, "/")([]() { return serveStaticFile("index.html"); });
        CROW_ROUTE(app_, "/index.html")([]() { return serveStaticFile("index.html"); });
        CROW_ROUTE(app_, "/style.css")([]() { return serveStaticFile("style.css"); });
        CROW_ROUTE(app_, "/script.js")([]() { return serveStaticFile("script.js"); });
        CROW_ROUTE(app_, "/raajdoot-logo.png")([]() { return serveStaticFile("raajdoot-logo.png"); });
        CROW_ROUTE(app_, "/raajdoot-bus.glb")([]() { return serveStaticFile("raajdoot-bus.glb"); });

        // -------------------- AUTHENTICATION --------------------
        CROW_ROUTE(app_, "/api/auth/register").methods("POST"_method)([this](const crow::request& req) {
            try {
                auto body = crow::json::load(req.body);
                if (!body) return jsonError(400, "Invalid JSON payload.");
                auto [token, user] = auth_.registerUser(
                    body["full_name"].s(),
                    body["email"].s(),
                    body["phone"].s(),
                    body["password"].s()
                );
                crow::json::wvalue res;
                res["token"] = token;
                res["user"] = user->toJson();
                return crow::response(201, res);
            } catch (const std::invalid_argument& e) {
                return jsonError(400, e.what());
            } catch (const std::exception& e) {
                return jsonError(409, e.what());
            }
        });

        CROW_ROUTE(app_, "/api/auth/login").methods("POST"_method)([this](const crow::request& req) {
            try {
                auto body = crow::json::load(req.body);
                if (!body) return jsonError(400, "Invalid JSON payload.");
                auto [token, user] = auth_.login(body["email"].s(), body["password"].s());
                crow::json::wvalue res;
                res["token"] = token;
                res["user"] = user->toJson();
                return crow::response(200, res);
            } catch (const std::exception& e) {
                return jsonError(401, e.what());
            }
        });

        CROW_ROUTE(app_, "/api/auth/logout").methods("POST"_method)([this](const crow::request& req) {
            std::string auth = req.get_header_value("Authorization");
            if (auth.rfind("Bearer ", 0) == 0) auth_.logout(auth.substr(7));
            crow::json::wvalue res;
            res["message"] = "Logged out.";
            return crow::response(200, res);
        });

        CROW_ROUTE(app_, "/api/auth/me").methods("GET"_method)([this](const crow::request& req) {
            auto user = auth_.authenticateRequest(req);
            if (!user) return jsonError(401, "Authentication required.");
            return crow::response(200, user->toJson());
        });

        // -------------------- PUBLIC ROUTES & SCHEDULES --------------------
        CROW_ROUTE(app_, "/api/routes").methods("GET"_method)([this]() {
            std::lock_guard<std::mutex> lock(db_.mutex());
            SqlStatement st(db_.raw(), "SELECT id, source, destination, distance_km, estimated_duration FROM routes ORDER BY id;");
            std::vector<crow::json::wvalue> items;
            while (sqlite3_step(st.get()) == SQLITE_ROW) {
                Route r(
                    sqlite3_column_int(st.get(), 0),
                    reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 1)),
                    reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 2)),
                    sqlite3_column_int(st.get(), 3),
                    reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 4))
                );
                items.push_back(r.toJson());
            }
            crow::json::wvalue res = std::move(items);
            return crow::response(200, res);
        });

        CROW_ROUTE(app_, "/api/schedules").methods("GET"_method)([this](const crow::request& req) {
            std::string from = req.url_params.get("from") ? req.url_params.get("from") : "";
            std::string to = req.url_params.get("to") ? req.url_params.get("to") : "";
            std::string date = req.url_params.get("date") ? req.url_params.get("date") : "";

            std::lock_guard<std::mutex> lock(db_.mutex());
            std::string sql = R"SQL(
                SELECT s.id, b.id, b.bus_code, b.name, b.category, b.total_seats, b.facilities,
                       r.source, r.destination, r.distance_km, r.estimated_duration,
                       s.travel_date, s.departure_time, s.arrival_time, s.base_fare, s.status,
                       (SELECT COUNT(*) FROM seats st WHERE st.schedule_id = s.id AND st.is_booked = 0) AS avail_seats
                FROM schedules s
                JOIN buses b ON b.id = s.bus_id
                JOIN routes r ON r.id = s.route_id
                WHERE b.is_active = 1
                  AND (? = '' OR lower(r.source) = lower(?))
                  AND (? = '' OR lower(r.destination) = lower(?))
                  AND (? = '' OR s.travel_date = ?)
                ORDER BY s.travel_date, s.departure_time;
            )SQL";

            SqlStatement st(db_.raw(), sql);
            st.bindText(1, from); st.bindText(2, from);
            st.bindText(3, to);   st.bindText(4, to);
            st.bindText(5, date); st.bindText(6, date);

            std::vector<crow::json::wvalue> items;
            while (sqlite3_step(st.get()) == SQLITE_ROW) {
                crow::json::wvalue j;
                j["schedule_id"] = sqlite3_column_int(st.get(), 0);
                j["bus_id"] = sqlite3_column_int(st.get(), 1);
                j["bus_code"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 2));
                j["bus_name"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 3));
                j["category"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 4));
                j["total_seats"] = sqlite3_column_int(st.get(), 5);
                j["facilities"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 6));
                j["source"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 7));
                j["destination"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 8));
                j["distance_km"] = sqlite3_column_int(st.get(), 9);
                j["duration"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 10));
                j["travel_date"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 11));
                j["departure_time"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 12));
                j["arrival_time"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 13));
                j["base_fare"] = sqlite3_column_double(st.get(), 14);
                j["status"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 15));
                j["available_seats"] = sqlite3_column_int(st.get(), 16);
                j["is_demo"] = true;
                items.push_back(std::move(j));
            }
            crow::json::wvalue res = std::move(items);
            return crow::response(200, res);
        });

        CROW_ROUTE(app_, "/api/schedules/<int>/seats").methods("GET"_method)([this](int scheduleId) {
            std::lock_guard<std::mutex> lock(db_.mutex());
            SqlStatement st(db_.raw(), "SELECT seat_number, seat_type, is_booked FROM seats WHERE schedule_id = ? ORDER BY id;");
            st.bindInt(1, scheduleId);
            std::vector<crow::json::wvalue> items;
            while (sqlite3_step(st.get()) == SQLITE_ROW) {
                Seat seat(
                    reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 0)),
                    reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 1)),
                    sqlite3_column_int(st.get(), 2) == 1
                );
                items.push_back(seat.toJson());
            }
            crow::json::wvalue res = std::move(items);
            return crow::response(200, res);
        });

        // -------------------- BOOKINGS --------------------
        CROW_ROUTE(app_, "/api/bookings").methods("POST"_method)([this](const crow::request& req) {
            auto user = auth_.authenticateRequest(req);
            if (!user) return jsonError(401, "Please login to confirm a booking.");

            try {
                auto body = crow::json::load(req.body);
                if (!body) return jsonError(400, "Invalid JSON payload.");

                std::vector<std::string> seats;
                for (const auto& s : body["seats"]) {
                    seats.push_back(s.s());
                }

                auto res = bookingMgr_.createBooking(
                    user->getId(),
                    static_cast<int>(body["schedule_id"].i()),
                    seats,
                    body["passenger_name"].s(),
                    static_cast<int>(body["age"].i()),
                    body["gender"].s(),
                    body["phone"].s(),
                    body["email"].s()
                );
                return crow::response(201, res);
            } catch (const std::invalid_argument& e) {
                return jsonError(400, e.what());
            } catch (const std::exception& e) {
                return jsonError(409, e.what());
            }
        });

        CROW_ROUTE(app_, "/api/bookings/me").methods("GET"_method)([this](const crow::request& req) {
            auto user = auth_.authenticateRequest(req);
            if (!user) return jsonError(401, "Authentication required.");

            std::lock_guard<std::mutex> lock(db_.mutex());
            std::string sql = R"SQL(
                SELECT bk.booking_ref, bk.total_fare, bk.status, bk.created_at,
                       s.travel_date, s.departure_time, s.arrival_time,
                       b.name, r.source, r.destination,
                       GROUP_CONCAT(bp.seat_number, ', ') AS seat_list,
                       MAX(bp.passenger_name) AS pax_name
                FROM bookings bk
                JOIN schedules s ON s.id = bk.schedule_id
                JOIN buses b ON b.id = s.bus_id
                JOIN routes r ON r.id = s.route_id
                LEFT JOIN booking_passengers bp ON bp.booking_id = bk.id
                WHERE bk.user_id = ?
                GROUP BY bk.id
                ORDER BY bk.id DESC;
            )SQL";
            SqlStatement st(db_.raw(), sql);
            st.bindInt(1, user->getId());

            std::vector<crow::json::wvalue> items;
            while (sqlite3_step(st.get()) == SQLITE_ROW) {
                crow::json::wvalue j;
                j["booking_ref"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 0));
                j["total_fare"] = sqlite3_column_double(st.get(), 1);
                j["status"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 2));
                j["created_at"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 3));
                j["travel_date"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 4));
                j["departure_time"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 5));
                j["arrival_time"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 6));
                j["bus_name"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 7));
                j["source"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 8));
                j["destination"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 9));
                j["seats"] = sqlite3_column_text(st.get(), 10) ? reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 10)) : "";
                j["passenger_name"] = sqlite3_column_text(st.get(), 11) ? reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 11)) : "";
                items.push_back(std::move(j));
            }
            crow::json::wvalue res = std::move(items);
            return crow::response(200, res);
        });

        CROW_ROUTE(app_, "/api/bookings/<string>/cancel").methods("POST"_method)([this](const crow::request& req, const std::string& ref) {
            auto user = auth_.authenticateRequest(req);
            if (!user) return jsonError(401, "Authentication required.");
            try {
                bookingMgr_.cancelBooking(user->getId(), user->canManageFleet(), ref);
                crow::json::wvalue res;
                res["booking_ref"] = ref;
                res["status"] = "Cancelled";
                return crow::response(200, res);
            } catch (const std::exception& e) {
                return jsonError(400, e.what());
            }
        });

        // -------------------- PROTECTED ADMIN APIs --------------------
        CROW_ROUTE(app_, "/api/admin/stats").methods("GET"_method)([this](const crow::request& req) {
            auto user = auth_.authenticateRequest(req);
            if (!user) return jsonError(401, "Authentication required.");
            if (!user->canManageFleet()) return jsonError(403, "Admin role required.");

            std::lock_guard<std::mutex> lock(db_.mutex());
            auto countScalar = [&](const char* sql) {
                SqlStatement st(db_.raw(), sql);
                return sqlite3_step(st.get()) == SQLITE_ROW ? sqlite3_column_int(st.get(), 0) : 0;
            };
            double revenue = 0.0;
            {
                SqlStatement st(db_.raw(), "SELECT COALESCE(SUM(total_fare), 0) FROM bookings WHERE status != 'Cancelled';");
                if (sqlite3_step(st.get()) == SQLITE_ROW) revenue = sqlite3_column_double(st.get(), 0);
            }

            crow::json::wvalue res;
            res["total_buses"] = countScalar("SELECT COUNT(*) FROM buses WHERE is_active = 1;");
            res["total_routes"] = countScalar("SELECT COUNT(*) FROM routes;");
            res["total_schedules"] = countScalar("SELECT COUNT(*) FROM schedules;");
            res["total_bookings"] = countScalar("SELECT COUNT(*) FROM bookings;");
            res["total_users"] = countScalar("SELECT COUNT(*) FROM users;");
            res["occupied_seats"] = countScalar("SELECT COUNT(*) FROM seats WHERE is_booked = 1;");
            res["total_seats"] = countScalar("SELECT COUNT(*) FROM seats;");
            res["revenue"] = revenue;
            return crow::response(200, res);
        });

        CROW_ROUTE(app_, "/api/admin/buses").methods("GET"_method, "POST"_method)([this](const crow::request& req) {
            auto user = auth_.authenticateRequest(req);
            if (!user) return jsonError(401, "Authentication required.");
            if (!user->canManageFleet()) return jsonError(403, "Admin role required.");

            std::lock_guard<std::mutex> lock(db_.mutex());
            if (req.method == "GET"_method) {
                SqlStatement st(db_.raw(), "SELECT id, bus_code, name, category, total_seats, facilities, is_demo FROM buses WHERE is_active = 1 ORDER BY id DESC;");
                std::vector<crow::json::wvalue> items;
                while (sqlite3_step(st.get()) == SQLITE_ROW) {
                    Bus b(
                        sqlite3_column_int(st.get(), 0),
                        reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 1)),
                        reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 2)),
                        reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 3)),
                        sqlite3_column_int(st.get(), 4),
                        reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 5)),
                        sqlite3_column_int(st.get(), 6) == 1
                    );
                    items.push_back(b.toJson());
                }
                crow::json::wvalue res = std::move(items);
                return crow::response(200, res);
            }

            try {
                auto body = crow::json::load(req.body);
                if (!body) return jsonError(400, "Invalid JSON.");
                SqlStatement st(db_.raw(), "INSERT INTO buses(bus_code, name, category, total_seats, facilities, is_demo) VALUES(?, ?, ?, 32, ?, 1);");
                st.bindText(1, body["bus_code"].s());
                st.bindText(2, body["name"].s());
                st.bindText(3, body["category"].s());
                st.bindText(4, body["facilities"].s());
                if (sqlite3_step(st.get()) != SQLITE_DONE) return jsonError(409, "Bus code already exists.");
                int newId = static_cast<int>(sqlite3_last_insert_rowid(db_.raw()));
                logAdminAction(user->getId(), "ADD_BUS", body["name"].s());
                crow::json::wvalue res;
                res["id"] = newId;
                return crow::response(201, res);
            } catch (const std::exception& e) {
                return jsonError(400, e.what());
            }
        });

        CROW_ROUTE(app_, "/api/admin/buses/<int>").methods("DELETE"_method)([this](const crow::request& req, int busId) {
            auto user = auth_.authenticateRequest(req);
            if (!user) return jsonError(401, "Authentication required.");
            if (!user->canManageFleet()) return jsonError(403, "Admin role required.");

            std::lock_guard<std::mutex> lock(db_.mutex());
            SqlStatement st(db_.raw(), "UPDATE buses SET is_active = 0 WHERE id = ?;");
            st.bindInt(1, busId);
            sqlite3_step(st.get());
            logAdminAction(user->getId(), "REMOVE_BUS", "bus_id=" + std::to_string(busId));
            crow::json::wvalue res;
            res["deleted"] = true;
            return crow::response(200, res);
        });

        CROW_ROUTE(app_, "/api/admin/bookings").methods("GET"_method)([this](const crow::request& req) {
            auto user = auth_.authenticateRequest(req);
            if (!user) return jsonError(401, "Authentication required.");
            if (!user->canManageFleet()) return jsonError(403, "Admin role required.");

            std::lock_guard<std::mutex> lock(db_.mutex());
            std::string sql = R"SQL(
                SELECT bk.booking_ref, u.full_name, u.email, b.name, r.source, r.destination,
                       s.travel_date, bk.total_fare, bk.status,
                       GROUP_CONCAT(bp.seat_number, ', ') AS seat_list
                FROM bookings bk
                JOIN users u ON u.id = bk.user_id
                JOIN schedules s ON s.id = bk.schedule_id
                JOIN buses b ON b.id = s.bus_id
                JOIN routes r ON r.id = s.route_id
                LEFT JOIN booking_passengers bp ON bp.booking_id = bk.id
                GROUP BY bk.id
                ORDER BY bk.id DESC;
            )SQL";
            SqlStatement st(db_.raw(), sql);
            std::vector<crow::json::wvalue> items;
            while (sqlite3_step(st.get()) == SQLITE_ROW) {
                crow::json::wvalue j;
                j["booking_ref"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 0));
                j["user_name"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 1));
                j["user_email"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 2));
                j["bus_name"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 3));
                j["source"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 4));
                j["destination"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 5));
                j["travel_date"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 6));
                j["total_fare"] = sqlite3_column_double(st.get(), 7);
                j["status"] = reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 8));
                j["seats"] = sqlite3_column_text(st.get(), 9) ? reinterpret_cast<const char*>(sqlite3_column_text(st.get(), 9)) : "";
                items.push_back(std::move(j));
            }
            crow::json::wvalue res = std::move(items);
            return crow::response(200, res);
        });
    }

public:
    explicit Application(const std::string& dbPath = "raajdoot.db")
        : db_(dbPath), auth_(db_), bookingMgr_(db_) {
        auto& cors = app_.get_middleware<crow::CORSHandler>();
        cors.global()
            .origin("*")
            .methods("GET"_method, "POST"_method, "PUT"_method, "DELETE"_method, "OPTIONS"_method)
            .headers("Content-Type", "Authorization");
        registerRoutes();
    }

    void run(uint16_t port = 8080) {
        std::cout << "====================================================\n";
        std::cout << " RAAJ DOOT Full-Stack C++17 + Crow + SQLite Server\n";
        std::cout << " Listening on http://localhost:" << port << "\n";
        std::cout << "====================================================\n";
        app_.port(port).multithreaded().run();
    }
};

int main() {
    try {
        Application app("raajdoot.db");
        app.run(8080);
    } catch (const std::exception& ex) {
        std::cerr << "[FATAL] " << ex.what() << "\n";
        return 1;
    }
    return 0;
}
