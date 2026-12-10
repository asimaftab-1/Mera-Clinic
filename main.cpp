#include "crow_all.h"
#include <sqlite3.h>
#include <sodium.h>
#include <cctype>
#include <chrono>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

// Reads a file from the "public" folder and sends it to the browser
crow::response sendFile(const std::string& name, const std::string& type) {
    std::ifstream file("public/" + name, std::ios::binary);
    if (!file) return crow::response(404, "File not found: " + name);
    std::ostringstream content;
    content << file.rdbuf();
    crow::response res(content.str());
    res.set_header("Content-Type", type);
    return res;
}

// Every page loads site.js (dark mode, spinner buttons)
std::string addSiteScript(std::string html) {
    size_t head = html.find("</head>");
    if (head != std::string::npos && html.find("/site.js") == std::string::npos)
        html.insert(head, "<script src=\"/site.js\"></script>");
    return html;
}

// A small result page
crow::response message(int code, const std::string& title, const std::string& text) {
    crow::response res(code, addSiteScript(
        "<!DOCTYPE html><html><head><meta charset='UTF-8'><title>Mera Clinic</title>"
        "<link rel='stylesheet' href='/style.css'></head><body><section>"
        "<h2>" + title + "</h2><p>" + text + "</p>"
        "<p><a href='/login'>Login</a> | <a href='/register'>Register</a> | <a href='/'>Home</a></p>"
        "</section></body></html>"));
    res.set_header("Content-Type", "text/html; charset=utf-8");
    return res;
}

// The soft "back" button shown at the top of inner pages
std::string backPill(const std::string& address, const std::string& label, bool noprint = false) {
    return std::string("<p class='backrow") + (noprint ? " noprint" : "") + "'><a class='pill' href='" + address +
           "'><span>&larr;</span> " + label + "</a></p>";
}

// Creates the users table the first time the program runs
bool createDatabase() {
    sqlite3* db = nullptr;
    if (sqlite3_open("meraclinic.db", &db) != SQLITE_OK) {
        sqlite3_close(db);
        return false;
    }
    const char* sql =
        "CREATE TABLE IF NOT EXISTS users ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " role TEXT NOT NULL,"
        " name TEXT NOT NULL,"
        " email TEXT NOT NULL UNIQUE,"
        " phone TEXT NOT NULL UNIQUE,"
        " password_hash TEXT NOT NULL,"
        " specialization TEXT,"
        " pmdc_no TEXT,"
        " status TEXT NOT NULL,"
        " doctor_code TEXT UNIQUE);";
    bool ok = sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
    sqlite3_close(db);
    return ok;
}

// Saves one user. Prepared statements protect against SQL injection.
int saveUser(const std::vector<std::string>& values) {
    sqlite3* db = nullptr;
    sqlite3_stmt* stmt = nullptr;
    int result = sqlite3_open("meraclinic.db", &db);
    if (result == SQLITE_OK) {
        sqlite3_busy_timeout(db, 3000);
        result = sqlite3_prepare_v2(db,
            "INSERT INTO users (role,name,email,phone,password_hash,specialization,pmdc_no,status)"
            " VALUES (?,?,?,?,?,?,?,?);", -1, &stmt, nullptr);
    }
    if (result == SQLITE_OK) {
        for (int i = 0; i < 8 && i < static_cast<int>(values.size()); i++)
            sqlite3_bind_text(stmt, i + 1, values[i].c_str(), -1, SQLITE_TRANSIENT);
        result = sqlite3_step(stmt);
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return result;
}

// Runs one SQL command and returns all rows as text
using Rows = std::vector<std::vector<std::string>>;
Rows query(const std::string& sql, const std::vector<std::string>& values = {}) {
    Rows rows;
    sqlite3* db = nullptr;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_open("meraclinic.db", &db) == SQLITE_OK) {
        sqlite3_busy_timeout(db, 3000);
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr) == SQLITE_OK) {
            for (int i = 0; i < static_cast<int>(values.size()); i++)
                sqlite3_bind_text(stmt, i + 1, values[i].c_str(), -1, SQLITE_TRANSIENT);
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                std::vector<std::string> row;
                for (int c = 0; c < sqlite3_column_count(stmt); c++) {
                    const unsigned char* text = sqlite3_column_text(stmt, c);
                    row.push_back(text ? reinterpret_cast<const char*>(text) : "");
                }
                rows.push_back(row);
            }
        }
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return rows;
}

std::string hashPassword(const std::string& password) {
    char hash[crypto_pwhash_STRBYTES];
    if (crypto_pwhash_str(hash, password.c_str(), password.size(),
            crypto_pwhash_OPSLIMIT_INTERACTIVE, crypto_pwhash_MEMLIMIT_INTERACTIVE) != 0)
        return "";
    return hash;
}

// On the first run, asks you to choose the admin password
void createAdmin() {
    if (!query("SELECT id FROM users WHERE role='admin';").empty()) return;
    std::string password;
    while (password.size() < 8) {
        std::cout << "Choose an admin password (at least 8 characters): ";
        if (!std::getline(std::cin, password)) return;
    }
    saveUser({"admin", "Administrator", "admin@meraclinic.com", "0000000000",
              hashPassword(password), "", "", "active"});
    std::cout << "Admin created. Email: admin@meraclinic.com\n";
}

// ---------- Sessions (who is logged in) ----------
struct Session {
    std::string userId;
    std::chrono::steady_clock::time_point lastUsed;
};
std::map<std::string, Session> sessions;
std::mutex sessionLock;

std::string startSession(const std::string& userId) {
    unsigned char bytes[32];
    char token[65];
    randombytes_buf(bytes, sizeof bytes);
    sodium_bin2hex(token, sizeof token, bytes, sizeof bytes);
    std::lock_guard<std::mutex> guard(sessionLock);
    sessions[token] = {userId, std::chrono::steady_clock::now()};
    return token;
}

std::string getToken(const crow::request& req) {
    std::string cookies = "; " + req.get_header_value("Cookie");
    size_t start = cookies.find("; session=");
    if (start == std::string::npos) return "";
    start += 10;
    size_t end = cookies.find(';', start);
    return cookies.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

// Returns {id, role, name, status, doctor_code, specialization} or an empty list
std::vector<std::string> currentUser(const crow::request& req) {
    std::string userId;
    {
        std::lock_guard<std::mutex> guard(sessionLock);
        auto found = sessions.find(getToken(req));
        if (found == sessions.end()) return {};
        auto now = std::chrono::steady_clock::now();
        if (now - found->second.lastUsed > std::chrono::minutes(30)) {
            sessions.erase(found);
            return {};
        }
        found->second.lastUsed = now;
        userId = found->second.userId;
    }
    Rows rows = query("SELECT id,role,name,status,doctor_code,specialization FROM users"
                      " WHERE id=? AND status='active';", {userId});
    return rows.empty() ? std::vector<std::string>{} : rows[0];
}

// Adds "Dr." only if the doctor did not already type it
std::string doctorName(const std::string& name) {
    bool has = name.rfind("Dr ", 0) == 0 || name.rfind("Dr.", 0) == 0 ||
               name.rfind("dr ", 0) == 0 || name.rfind("dr.", 0) == 0;
    return has ? name : "Dr. " + name;
}

crow::response redirect(const std::string& address) {
    crow::response res(303);
    res.set_header("Location", address);
    return res;
}

// Stops user input from being treated as HTML
std::string safe(const std::string& text) {
    std::string out;
    for (char c : text) {
        if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '&') out += "&amp;";
        else if (c == '"') out += "&quot;";
        else if (c == '\'') out += "&#39;";
        else out += c;
    }
    return out;
}

#include "appointments.h"

std::string reviewCard(const std::vector<std::string>& d, bool rejected) {
    // d: id, name, email, phone, specialization, pmdc_no, reject_reason
    Rows same = query("SELECT COUNT(*) FROM users WHERE pmdc_no=? AND id<>? AND role='doctor';", {d[5], d[0]});
    std::string warn = (!same.empty() && same[0][0] != "0")
        ? "<div class='revwarn'>&#9888; This PMDC number is also used by another doctor account.</div>" : "";
    std::string html = "<div class='rev'><div class='revhead'><b>" + safe(d[1]) + "</b><span class='revbadge" +
        std::string(rejected ? " no" : "") + "'>" + (rejected ? "Rejected" : "Waiting") + "</span></div>"
        "<div class='revgrid'>"
        "<div><small>Specialization</small>" + safe(d[4]) + "</div>"
        "<div><small>PMDC number</small>" + safe(d[5]) + "</div>"
        "<div><small>Email</small>" + safe(d[2]) + "</div>"
        "<div><small>Phone</small>" + safe(d[3]) + "</div></div>" + warn;
    if (rejected) html += "<p class='revnote'>Reason: " + safe(d[6]) + "</p>";
    html += "<div class='revact'><form class='inline' method='post' action='/admin/approve'>"
            "<input type='hidden' name='id' value='" + d[0] + "'><button class='ok'>" +
            (rejected ? "Approve anyway" : "Approve") + "</button></form>";
    if (!rejected)
        html += "<form class='inline rejform' method='post' action='/admin/reject'>"
                "<input type='hidden' name='id' value='" + d[0] + "'>"
                "<input name='reason' maxlength='200' placeholder='Reason for rejecting' required>"
                "<button class='no'>Reject</button></form>";
    return html + "</div></div>";
}

std::string adminSection() {
    Rows waiting = query("SELECT id,name,email,phone,specialization,pmdc_no,reject_reason FROM users"
                         " WHERE role='doctor' AND status='pending' ORDER BY id;");
    Rows rejected = query("SELECT id,name,email,phone,specialization,pmdc_no,reject_reason FROM users"
                          " WHERE role='doctor' AND status='rejected' ORDER BY id;");
    std::string html = "<h3>Doctor review</h3><p>Check each doctor's PMDC number on the official PMDC register "
                       "before you approve.</p>";
    if (waiting.empty()) html += "<p><b>No doctors are waiting.</b></p>";
    for (auto& d : waiting) html += reviewCard(d, false);
    if (!rejected.empty()) {
        html += "<h3>Rejected doctors</h3>";
        for (auto& d : rejected) html += reviewCard(d, true);
    }
    return "<div class='revlist'>" + html + "</div>";
}

#include "home.h"

// ---------- Pages for logged-in users ----------
std::string readPage(const std::string& name) {
    return sendFile(name, "text/html").body;
}

void replaceText(std::string& page, const std::string& from, const std::string& to) {
    size_t at = page.find(from);
    if (at != std::string::npos) page.replace(at, from.size(), to);
}

// Shows the clinic phone and email chosen by the admin (Settings page)
void replaceAll(std::string& page, const std::string& from, const std::string& to) {
    for (size_t at = page.find(from); at != std::string::npos; at = page.find(from, at + to.size()))
        page.replace(at, from.size(), to);
}

// Once the clinic is registered, "Register your clinic" links disappear
void hideClinicLinks(std::string& html) {
    if (html.find("/register-clinic\">") == std::string::npos || query("SELECT 1 FROM clinic WHERE id=1;").empty()) return;
    replaceAll(html, " &nbsp;&middot;&nbsp; <a href=\"/register-clinic\">Register your clinic</a>", "");
    replaceAll(html, "<a href=\"/register-clinic\">Register your clinic</a><br>", "");
    replaceAll(html, "<a href=\"/register-clinic\">Register your clinic</a>", "");
}

crow::response htmlPage(std::string html) {
    if (html.find("+92 000 0000000") != std::string::npos || html.find("tel:+920000000000") != std::string::npos ||
        html.find("care@meraclinic.com") != std::string::npos) {
        std::string phone = setting("phone", "+92 000 0000000"), email = setting("email", "care@meraclinic.com"), dial;
        for (char c : phone) if (std::isdigit((unsigned char)c) || (c == '+' && dial.empty())) dial += c;
        replaceAll(html, "tel:+920000000000", "tel:" + dial);
        replaceAll(html, "+92 000 0000000", safe(phone));
        replaceAll(html, "care@meraclinic.com", safe(email));
    }
    hideClinicLinks(html);
    crow::response res(addSiteScript(html));
    res.set_header("Content-Type", "text/html; charset=utf-8");
    res.set_header("Cache-Control", "no-store");
    return res;
}

// Changes the top menu: a logged-in user sees Logout instead of Register and Login
std::string userMenu(std::string page, const std::vector<std::string>& user) {
    if (user.empty()) return page;
    replaceText(page, "<a href=\"/register-clinic\">Register your clinic</a>", "");
    replaceText(page, "<a href=\"/register?role=patient\">Register as Patient</a>",
        user[1] == "patient" ? "<a href=\"/my-appointments\">My Appointments</a><a href=\"/notifications\">Notifications" + notifyBadge(user[0]) + "</a>"
                             : "<a href=\"/dashboard\">My Dashboard</a>");
    replaceText(page, "<a class=\"login\" href=\"/login\">Login</a>",
        "<form class=\"inline\" method=\"post\" action=\"/logout\"><button>Logout</button></form>");
    return page;
}

// The patient's home page: the main page with the patient's own name
crow::response patientHome(const std::vector<std::string>& user) {
    std::string page = userMenu(fillHome(readPage("index.html"), user), user);
    unsigned char first = user[2].empty() ? 'P' : static_cast<unsigned char>(user[2][0]);
    char initial = (first < 128 && std::isalpha(first)) ? static_cast<char>(std::toupper(first)) : 'P';
    replaceText(page, "<span>G</span> Hello, Guest!",
                std::string("<span>") + initial + "</span> Hello, " + safe(user[2]) + "!");
    // Today's medicines (if a reminder is on) and quick links
    std::string meds = todaysMedicines(user[0]);
    replaceText(page, "<div class=\"services\">", meds + "<div class=\"services\">");
    replaceText(page, "</main>", "<div class='quicklinks'><a href='/family'>Family members</a><a href='/my-history'>Medical history</a>"
                                 "<a href='/my-payments'>Payment history</a><a href='/notifications'>Notifications</a></div></main>");
    return htmlPage(page);
}

// Puts our own content between the home page's top menu and footer
crow::response sitePage(const std::vector<std::string>& user, const std::string& content) {
    std::string page = readPage("index.html");
    size_t start = page.find("<main"), end = page.find("<footer");
    if (start == std::string::npos || end == std::string::npos) return htmlPage(content);
    page.replace(start, end - start, "<section>" + content + "</section>\n  ");
    return htmlPage(userMenu(page, user));
}

#include "captcha.h"
#include "doctor.h"
#include "extras.h"
#include "patient.h"
#include "otp.h"
#include "features.h"
#include "more.h"
#include "desk.h"
#include "clinic.h"

crow::response dashboard(const std::vector<std::string>& user, const std::string& day) {
    if (user[1] == "patient") return patientHome(user);
    if (user[1] == "doctor") return doctorHome(user);
    if (user[1] == "receptionist") { crow::response r(303); r.set_header("Location", "/desk"); return r; }
    return adminPage(user, "/dashboard", adminSection());
}

// Run as:  app.exe --reset-admin   to choose a new admin password (all data is kept)
int resetAdminPassword() {
    if (query("SELECT id FROM users WHERE role='admin';").empty()) {
        std::cout << "No admin account yet. Start the app normally and it will ask for a password.\n";
        return 1;
    }
    std::string password;
    while (password.size() < 8) {
        std::cout << "Type a NEW admin password (at least 8 characters): ";
        if (!std::getline(std::cin, password)) return 1;
    }
    query("UPDATE users SET password_hash=? WHERE role='admin';", {hashPassword(password)});
    std::cout << "Done. Admin email: admin@meraclinic.com - log in with the new password.\n";
    return 0;
}

int main(int argc, char** argv) {
    if (sodium_init() < 0 || !createDatabase()) return 1;
    if (argc > 1 && std::string(argv[1]) == "--reset-admin") return resetAdminPassword();
    createAppointmentTables();
    createFeatureTables();
    createMoreTables();
    createDeskTables();
    createProfileColumns();
    createPatientTables();

    crow::SimpleApp app;
    addAppointmentRoutes(app);
    addDoctorRoutes(app);
    addExtraRoutes(app);
    addPatientRoutes(app);
    addCaptchaRoutes(app);
    addFeatureRoutes(app);
    addMoreRoutes(app);
    addDeskRoutes(app);
    addOtpRoutes(app);
    addClinicRoutes(app);
    std::filesystem::create_directories("uploads");

    // Guests see the main page; logged-in users go to their own dashboard
    CROW_ROUTE(app, "/")([](const crow::request& req) {
        if (!currentUser(req).empty()) return redirect("/dashboard");
        return htmlPage(fillHome(readPage("index.html"), {}));
    });

    CROW_ROUTE(app, "/style.css")([] {
        return sendFile("style.css", "text/css");
    });
    CROW_ROUTE(app, "/dark.css")([] { return sendFile("dark.css", "text/css"); });
    CROW_ROUTE(app, "/site.js")([] { return sendFile("site.js", "application/javascript; charset=utf-8"); });

    CROW_ROUTE(app, "/register")([] {
        return authPage("register.html", "", {});
    });

    CROW_ROUTE(app, "/register").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto form = req.get_body_params();
        auto get = [&form](const char* key) {
            const char* value = form.get(key);
            return std::string(value ? value : "");
        };

        std::string role = get("role"), name = get("name"), email = get("email"),
                    phone = get("phone"), password = get("password"),
                    specialization = get("specialization"), pmdc = get("pmdc_no");

        // Security check first. Boxes are filled again so nothing has to be typed twice.
        const char* ct = form.get("captcha_token");
        const char* ca = form.get("captcha");
        if (!checkCaptcha(ct ? ct : "", ca ? ca : ""))
            return authPage("register.html", "The security characters were wrong. Please try again.",
                {{"role", role}, {"name", name}, {"email", email}, {"phone", phone},
                 {"specialization", specialization}, {"pmdc_no", pmdc}});

        if (role != "patient")
            return message(400, "Error", "Only patients register here. Doctors are added by the clinic owner.");
        if (name.empty() || email.find('@') == std::string::npos || phone.size() < 10)
            return message(400, "Error", "Enter your name, a valid email and phone number.");
        if (password.size() < 8)
            return message(400, "Error", "Password must have at least 8 characters.");
        if (role == "doctor" && (specialization.empty() || pmdc.empty()))
            return message(400, "Error", "Doctors must enter specialization and PMDC number.");

        // Never store the real password, only its hash
        char hash[crypto_pwhash_STRBYTES];
        if (crypto_pwhash_str(hash, password.c_str(), password.size(),
                crypto_pwhash_OPSLIMIT_INTERACTIVE, crypto_pwhash_MEMLIMIT_INTERACTIVE) != 0)
            return message(500, "Error", "Please try again.");

        // Doctors wait for admin approval
        std::string status = (role == "doctor") ? "pending" : "active";

        // Already used? Tell the person now, before any email is sent.
        if (!query("SELECT id FROM users WHERE email=?1 OR phone=?2;", {email, phone}).empty())
            return message(409, "Already registered", "This email or phone number is already used.");

        // Prove the email is real: send a 6-digit code. The account is created only after it is typed.
        return startVerification({role, name, email, phone, hash, specialization, pmdc, status});
    });

    CROW_ROUTE(app, "/login")([] {
        return authPage("login.html", "", {});
    });

    CROW_ROUTE(app, "/login").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto form = req.get_body_params();
        const char* e = form.get("email");
        const char* p = form.get("password");
        std::string email = e ? e : "", password = p ? p : "";

        // The security check must be right before anything else is looked at
        const char* ct = form.get("captcha_token");
        const char* ca = form.get("captcha");
        if (!checkCaptcha(ct ? ct : "", ca ? ca : ""))
            return authPage("login.html", "The security characters were wrong. Please try again.", {{"email", email}});

        if (int wait = lockedMinutes(email))
            return authPage("login.html", "Too many wrong passwords. This account is locked. Try again in " +
                            std::to_string(wait) + " minute(s).", {{"email", email}});

        Rows rows = query("SELECT id,password_hash,status,reject_reason FROM users WHERE email=?;", {email});
        if (rows.empty() || crypto_pwhash_str_verify(rows[0][1].c_str(),
                password.c_str(), password.size()) != 0) {
            failedLogin(email);
            return authPage("login.html", "Wrong email or password.", {{"email", email}});
        }
        if (rows[0][2] == "rejected")
            return authPage("login.html", "Your doctor registration was not approved. Reason: " + rows[0][3] +
                            ". Please contact " + setting("email", "care@meraclinic.com") + ".", {{"email", email}});
        if (rows[0][2] == "disabled")
            return authPage("login.html", "Your account has been disabled. Please contact the clinic.", {{"email", email}});
        if (rows[0][2] != "active")
            return authPage("login.html", "Your account is waiting for admin approval.", {{"email", email}});

        clearLoginTries(email);
        crow::response res = redirect("/dashboard");
        res.set_header("Set-Cookie",
            "session=" + startSession(rows[0][0]) + "; Path=/; HttpOnly; SameSite=Strict");
        return res;
    });

    // The two big buttons: guests log in first, patients go to choose a doctor
    CROW_ROUTE(app, "/book/<string>")([](const crow::request& req, const std::string& type) {
        auto user = currentUser(req);
        if (user.empty()) return redirect("/login");
        if (user[1] != "patient") return redirect("/dashboard");
        return redirect(type == "online" ? "/doctors?mode=online" : "/doctors?mode=clinic");
    });

    // Only shows what the patient has booked. Booking is done through Find Doctors.
    CROW_ROUTE(app, "/my-appointments")([](const crow::request& req) {
        auto user = currentUser(req);
        if (user.empty()) return redirect("/login");
        if (user[1] != "patient") return redirect("/dashboard");
        std::string note = req.url_params.get("done")
            ? successTick("Your booking is saved. Video consultations wait for the doctor's approval.") : "";
        return sitePage(user, backPill("/dashboard", "Home") + "<h2>My Appointments</h2><p><a class='btn small light' href='/my-payments'>Payment history</a></p>" +
                              note + patientAppointments(user[0]));
    });

    CROW_ROUTE(app, "/labs")([](const crow::request& req) {
        return htmlPage(userMenu(readPage("labs.html"), currentUser(req)));
    });
    CROW_ROUTE(app, "/medicines")([](const crow::request& req) {
        return htmlPage(userMenu(readPage("medicines.html"), currentUser(req)));
    });
    CROW_ROUTE(app, "/health-hub")([](const crow::request& req) {
        return htmlPage(userMenu(readPage("health-hub.html"), currentUser(req)));
    });
    CROW_ROUTE(app, "/surgeries")([](const crow::request& req) {
        return htmlPage(userMenu(readPage("surgeries.html"), currentUser(req)));
    });

    // Public list of approved doctors: choose one here
    CROW_ROUTE(app, "/doctors")([](const crow::request& req) {
        auto user = currentUser(req);
        const char* m = req.url_params.get("mode");
        const char* sp = req.url_params.get("spec");
        std::string mode = m ? m : "", spec = sp ? sp : "";
        std::string suffix = mode == "online" ? "?mode=online" : mode == "clinic" ? "?mode=clinic" : "";
        std::string kind = mode == "online" ? "Video Request" : mode == "clinic" ? "Physical Appointment" : "";
        std::string body = backPill(user.empty() ? "/" : "/dashboard", "Home") + "<h2>" +
            (kind.empty() ? "" : kind + " &middot; ") +
            (spec.empty() ? std::string("Choose your Doctor") : "Doctors: " + safe(spec)) + "</h2>";
        if (!spec.empty()) body += "<p><a href='/doctors" + suffix + "'>Show all doctors</a></p>";
        Rows doctors = activeDoctors(spec, 200);
        if (doctors.empty()) body += "<p>No approved doctors yet.</p>";
        else {
            body += "<div class='hm-dgrid'>";
            for (auto& d : doctors) body += doctorCard(d, "/doctors/" + safe(d[1]) + suffix);
            body += "</div>";
        }
        return sitePage(user, body);
    });

    // One doctor's page with the free time slots
    CROW_ROUTE(app, "/doctors/<string>")([](const crow::request& req, const std::string& code) {
        auto user = currentUser(req);
        Rows d = query("SELECT id,name,specialization,doctor_code FROM users"
                       " WHERE doctor_code=? AND role='doctor' AND status='active';", {code});
        if (d.empty()) return message(404, "Not found", "This doctor was not found.");
        const char* m = req.url_params.get("mode");
        bool canBook = !user.empty() && user[1] == "patient";
        std::string back = std::string("/doctors") + (m && std::string(m) == "online" ? "?mode=online" :
                                                     m && std::string(m) == "clinic" ? "?mode=clinic" : "");
        std::string body = backPill(back, "All Doctors") + "<h2>" + safe(doctorName(d[0][1])) + "</h2>"
                           "<p>" + safe(d[0][2]) + " &middot; ID: " + safe(d[0][3]) + "</p>" + profileLines(d[0][0]);
        if (!user.empty() && !canBook) body += "<p>Only patient accounts can book appointments.</p>";
        else body += doctorSlots(d[0][0], m ? m : "", canBook, canBook ? user[0] : std::string());
        return sitePage(user, body);
    });

    CROW_ROUTE(app, "/dashboard")([](const crow::request& req) {
        auto user = currentUser(req);
        if (user.empty()) return redirect("/login");
        return dashboard(user, dayOf(req));
    });

    CROW_ROUTE(app, "/admin/approve").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto user = currentUser(req);
        if (user.empty() || user[1] != "admin")
            return message(403, "Not allowed", "Only the admin can approve doctors.");
        auto form = req.get_body_params();
        const char* id = form.get("id");
        // Gives the doctor the next unique ID, such as DOC-0001
        Rows done = query("UPDATE users SET status='active', reject_reason=NULL, doctor_code=COALESCE(doctor_code, printf('DOC-%04d',"
              " (SELECT COUNT(*)+1 FROM users WHERE doctor_code IS NOT NULL)))"
              " WHERE id=? AND role='doctor' AND status IN ('pending','rejected') RETURNING name,email,doctor_code;", {id ? id : ""});
        // Tell the doctor by email (the admin may take days to review)
        if (!done.empty()) sendApprovalMail(done[0][1], done[0][0], done[0][2]);
        return redirect("/dashboard");
    });

    CROW_ROUTE(app, "/admin/reject").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto user = currentUser(req);
        if (user.empty() || user[1] != "admin")
            return message(403, "Not allowed", "Only the admin can reject doctors.");
        auto form = req.get_body_params();
        const char* id = form.get("id");
        const char* reason = form.get("reason");
        std::string why = reason ? reason : "";
        if (why.empty()) why = "Details could not be verified";
        if (why.size() > 200) why.resize(200);
        query("UPDATE users SET status='rejected', reject_reason=? WHERE id=? AND role='doctor' AND status='pending';",
              {why, id ? id : ""});
        return redirect("/dashboard");
    });

    CROW_ROUTE(app, "/logout").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        {
            std::lock_guard<std::mutex> guard(sessionLock);
            sessions.erase(getToken(req));
        }
        crow::response res = redirect("/login");
        res.set_header("Set-Cookie", "session=; Path=/; Max-Age=0");
        return res;
    });

    app.port(18080).multithreaded().run();
}
