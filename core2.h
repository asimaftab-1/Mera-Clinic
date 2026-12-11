// core2.h - shared helpers for notifications, payments, chat, settings, activity and login lockout.
// (included by main.cpp after query(), safe() and the session code)
#pragma once
#include <set>

void createFeatureTables() {
    query("ALTER TABLE appointments ADD COLUMN meeting_link TEXT;");
    query("ALTER TABLE appointments ADD COLUMN reminded INTEGER NOT NULL DEFAULT 0;");
    query("CREATE TABLE IF NOT EXISTS notifications ("
          " id INTEGER PRIMARY KEY AUTOINCREMENT, user_id INTEGER NOT NULL, message TEXT NOT NULL,"
          " link TEXT NOT NULL DEFAULT '', is_read INTEGER NOT NULL DEFAULT 0,"
          " created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')));");
    query("CREATE TABLE IF NOT EXISTS payments ("
          " id INTEGER PRIMARY KEY AUTOINCREMENT, appointment_id INTEGER NOT NULL UNIQUE,"
          " amount INTEGER NOT NULL, method TEXT NOT NULL, status TEXT NOT NULL,"
          " paid_at TEXT NOT NULL DEFAULT (datetime('now','localtime')), refunded_at TEXT);");
    query("CREATE TABLE IF NOT EXISTS messages ("
          " id INTEGER PRIMARY KEY AUTOINCREMENT, appointment_id INTEGER NOT NULL, sender_id INTEGER NOT NULL,"
          " body TEXT NOT NULL, created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')));");
    query("CREATE TABLE IF NOT EXISTS activity ("
          " id INTEGER PRIMARY KEY AUTOINCREMENT, who TEXT NOT NULL, action TEXT NOT NULL,"
          " created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')));");
    query("CREATE TABLE IF NOT EXISTS settings (key TEXT PRIMARY KEY, value TEXT NOT NULL);");
    query("CREATE TABLE IF NOT EXISTS resets ("
          " id INTEGER PRIMARY KEY AUTOINCREMENT, user_id INTEGER NOT NULL, status TEXT NOT NULL,"
          " token_hash TEXT, expires TEXT, created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')));");
}

std::string setting(const std::string& key, const std::string& fallback) {
    Rows r = query("SELECT value FROM settings WHERE key=?;", {key});
    return r.empty() ? fallback : r[0][0];
}

void logActivity(const std::string& who, const std::string& action) {
    query("INSERT INTO activity (who,action) VALUES (?,?);", {who, action});
}

void notify(const std::string& userId, const std::string& text, const std::string& link = "") {
    query("INSERT INTO notifications (user_id,message,link) VALUES (?,?,?);", {userId, text, link});
}

// Reminders: a confirmed appointment in the next 24 hours reminds both people once
void makeReminders() {
    static std::chrono::steady_clock::time_point last;
    auto now = std::chrono::steady_clock::now();
    if (last.time_since_epoch().count() != 0 && now - last < std::chrono::seconds(30)) return;
    last = now;
    Rows due = query(
        "SELECT a.id,a.patient_id,s.doctor_id,s.slot_date,s.start_time FROM appointments a"
        " JOIN slots s ON s.id=a.slot_id WHERE a.status='confirmed' AND a.reminded=0"
        " AND s.slot_date||' '||s.start_time > strftime('%Y-%m-%d %H:%M','now','localtime')"
        " AND s.slot_date||' '||s.start_time <= strftime('%Y-%m-%d %H:%M','now','localtime','+24 hours');");
    for (auto& d : due) {
        std::string text = "Reminder: appointment on " + d[3] + " at " + d[4] + ".";
        notify(d[1], text, "/my-appointments");
        notify(d[2], text, "/doctor/appointments");
        query("UPDATE appointments SET reminded=1 WHERE id=?;", {d[0]});
    }
}

int unreadCount(const std::string& userId) {
    makeReminders();
    Rows r = query("SELECT COUNT(*) FROM notifications WHERE user_id=? AND is_read=0;", {userId});
    return r.empty() ? 0 : std::atoi(r[0][0].c_str());
}

// patient id, patient name, doctor id, doctor name, date, time, mode, status
std::vector<std::string> apptInfo(const std::string& id) {
    Rows r = query("SELECT a.patient_id,p.name,s.doctor_id,d.name,s.slot_date,s.start_time,a.mode,a.status"
                   " FROM appointments a JOIN slots s ON s.id=a.slot_id JOIN users p ON p.id=a.patient_id"
                   " JOIN users d ON d.id=s.doctor_id WHERE a.id=?;", {id});
    return r.empty() ? std::vector<std::string>{} : r[0];
}

// Fee text such as "Rs. 1,500" becomes the number 1500 (0 when there is no fee)
int feeAmount(const std::string& text) {
    long value = 0;
    for (char c : text) if (c >= '0' && c <= '9' && value < 10000000) value = value * 10 + (c - '0');
    return (int)value;
}

// If the appointment was paid, the money is marked as refunded (demo payment)
void refundIfPaid(const std::string& appointmentId) {
    Rows r = query("UPDATE payments SET status='refunded', refunded_at=datetime('now','localtime')"
                   " WHERE appointment_id=? AND status='paid' RETURNING amount;", {appointmentId});
    if (r.empty()) return;
    auto info = apptInfo(appointmentId);
    if (!info.empty()) notify(info[0], "Refund of Rs. " + r[0][0] + " was made for your cancelled appointment (demo).", "/my-payments");
}

void endSessionsOf(const std::string& userId) {
    std::lock_guard<std::mutex> guard(sessionLock);
    for (auto it = sessions.begin(); it != sessions.end();)
        it = it->second.userId == userId ? sessions.erase(it) : std::next(it);
}

// ---------- Login lockout: 5 wrong passwords lock the email for 15 minutes ----------
struct LoginTries { int fails = 0; std::chrono::steady_clock::time_point until; };
std::map<std::string, LoginTries> loginTries;
std::mutex triesLock;

std::string lowerText(std::string s) { for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; }

// Minutes left if the email is locked, otherwise 0
int lockedMinutes(const std::string& email) {
    std::lock_guard<std::mutex> g(triesLock);
    auto f = loginTries.find(lowerText(email));
    if (f == loginTries.end()) return 0;
    auto left = std::chrono::duration_cast<std::chrono::seconds>(f->second.until - std::chrono::steady_clock::now()).count();
    return left > 0 ? (int)((left + 59) / 60) : 0;
}
void failedLogin(const std::string& email) {
    std::lock_guard<std::mutex> g(triesLock);
    if (loginTries.size() > 5000) loginTries.clear();
    auto& t = loginTries[lowerText(email)];
    auto now = std::chrono::steady_clock::now();
    if (t.until > now) return;
    if (++t.fails >= 5) { t.fails = 0; t.until = now + std::chrono::minutes(15); }
}
void clearLoginTries(const std::string& email) {
    std::lock_guard<std::mutex> g(triesLock);
    loginTries.erase(lowerText(email));
}

std::string notifyBadge(const std::string& userId) {
    int n = unreadCount(userId);
    return n > 0 ? "<i class='nbadge'>" + std::to_string(n) + "</i>" : "";
}

// ================= Round 2: family, medicine reminders, templates, leave days =================
void createMoreTables() {
    query("ALTER TABLE appointments ADD COLUMN member_id INTEGER NOT NULL DEFAULT 0;");
    query("CREATE TABLE IF NOT EXISTS family_members ("
          " id INTEGER PRIMARY KEY AUTOINCREMENT, owner_id INTEGER NOT NULL, name TEXT NOT NULL, relation TEXT NOT NULL DEFAULT '',"
          " age TEXT NOT NULL DEFAULT '', gender TEXT NOT NULL DEFAULT '', blood_group TEXT NOT NULL DEFAULT '',"
          " allergies TEXT NOT NULL DEFAULT '', conditions TEXT NOT NULL DEFAULT '', medicines TEXT NOT NULL DEFAULT '',"
          " removed INTEGER NOT NULL DEFAULT 0);");
    query("CREATE TABLE IF NOT EXISTS med_reminders (appointment_id INTEGER PRIMARY KEY, patient_id INTEGER NOT NULL);");
    query("CREATE TABLE IF NOT EXISTS med_taken (appointment_id INTEGER NOT NULL, line_no INTEGER NOT NULL, day TEXT NOT NULL,"
          " PRIMARY KEY (appointment_id, line_no, day));");
    query("CREATE TABLE IF NOT EXISTS rx_templates ("
          " id INTEGER PRIMARY KEY AUTOINCREMENT, doctor_id INTEGER NOT NULL, name TEXT NOT NULL,"
          " diagnosis TEXT NOT NULL DEFAULT '', medicines TEXT NOT NULL DEFAULT '', advice TEXT NOT NULL DEFAULT '',"
          " follow_up TEXT NOT NULL DEFAULT '');");
    query("CREATE TABLE IF NOT EXISTS leave_days (doctor_id INTEGER NOT NULL, day TEXT NOT NULL, PRIMARY KEY (doctor_id, day));");
}

// A small animated tick with a message (after booking, paying ...)
std::string successTick(const std::string& text) {
    return "<div class='tickbanner'><svg class='tick' viewBox='0 0 52 52' aria-hidden='true'><circle class='tc' cx='26' cy='26' r='24'/>"
           "<path class='tp' d='M14 27l8 8 16-17'/></svg><span>" + text + "</span></div>";
}

// "Myself" and the family members of a patient, as <option>s
std::string memberOptions(const std::string& patientId, const std::string& chosen = "0") {
    std::string html = "<option value='0'>Myself</option>";
    for (auto& m : query("SELECT id,name,relation FROM family_members WHERE owner_id=? AND removed=0 ORDER BY id;", {patientId}))
        html += "<option value='" + m[0] + "'" + (m[0] == chosen ? " selected" : "") + ">" + safe(m[1]) +
                (m[2].empty() ? "" : " (" + safe(m[2]) + ")") + "</option>";
    return html;
}

// Health profile of a family member as a table (same look as the patient's own)
std::string memberProfileTable(const std::vector<std::string>& m) {   // m: age, gender, blood, allergies, conditions, medicines
    const char* labels[] = {"Age", "Gender", "Blood group", "Allergies", "Long-term illness", "Current medicines"};
    std::string html = "<table class='plain'>";
    for (int i = 0; i < 6; i++)
        html += std::string("<tr><th>") + labels[i] + "</th><td class='pre'>" + (m[i].empty() ? "-" : safe(m[i])) + "</td></tr>";
    return html + "</table>";
}

// ----- medicine lines and how many days each one lasts -----
std::vector<std::string> medLines(const std::string& text) {
    std::vector<std::string> lines;
    std::string cur;
    for (size_t i = 0; i <= text.size(); i++) {
        if (i == text.size() || text[i] == '\n') {
            size_t a = cur.find_first_not_of(" \t\r"), b = cur.find_last_not_of(" \t\r");
            if (a != std::string::npos) lines.push_back(cur.substr(a, b - a + 1));
            cur.clear();
        } else cur += text[i];
    }
    return lines;
}

// "3 days", "5 din", "1 week" ... gives the number of days (5 when nothing is written)
int medDays(const std::string& line) {
    std::string l = lowerText(line);
    const std::pair<const char*, int> words[] = {{"days", 1}, {"day", 1}, {"din", 1}, {"weeks", 7}, {"week", 7}};
    for (auto& w : words)
        for (size_t pos = l.find(w.first); pos != std::string::npos; pos = l.find(w.first, pos + 1)) {
            size_t j = pos;
            while (j > 0 && l[j - 1] == ' ') j--;
            size_t k = j;
            while (k > 0 && std::isdigit((unsigned char)l[k - 1])) k--;
            if (k < j && j - k <= 3) return std::max(1, std::min(60, std::atoi(l.substr(k, j - k).c_str()) * w.second));
        }
    return 5;
}

// The "Today's medicines" card of the patient's home page
std::string todaysMedicines(const std::string& patientId) {
    Rows rx = query("SELECT r.appointment_id,p.medicines,date(p.created_at),d.name FROM med_reminders r"
                    " JOIN prescriptions p ON p.appointment_id=r.appointment_id JOIN appointments a ON a.id=r.appointment_id"
                    " JOIN slots s ON s.id=a.slot_id JOIN users d ON d.id=s.doctor_id WHERE r.patient_id=?"
                    " ORDER BY r.appointment_id DESC;", {patientId});
    Rows t = query("SELECT date('now','localtime');");
    std::string today = t.empty() ? "" : t[0][0], rows;
    for (auto& r : rx) {
        std::set<std::string> taken;
        for (auto& x : query("SELECT line_no FROM med_taken WHERE appointment_id=? AND day=?;", {r[0], today})) taken.insert(x[0]);
        auto lines = medLines(r[1]);
        for (size_t i = 0; i < lines.size(); i++) {
            Rows e = query("SELECT date(?1,'+'||?2||' day');", {r[2], std::to_string(medDays(lines[i]))});
            if (e.empty() || e[0][0] < today) continue;
            bool done = taken.count(std::to_string(i)) > 0;
            rows += "<form class='medrow" + std::string(done ? " done" : "") + "' method='post' action='/reminders/taken'>"
                    "<input type='hidden' name='id' value='" + r[0] + "'><input type='hidden' name='line' value='" + std::to_string(i) + "'>"
                    "<input type='hidden' name='state' value='" + (done ? "0" : "1") + "'>"
                    "<button class='medtick' title='Mark as taken'>" + (done ? "&#10003;" : "") + "</button>"
                    "<span>" + safe(lines[i]) + "<small>" + safe(doctorName(r[3])) + "</small></span></form>";
        }
    }
    if (rows.empty()) return "";
    return "<div class='medcard'><h3>Today's medicines</h3>" + rows + "</div>";
}

// Button on the prescription page: switch the reminder on or off
std::string remindForm(const std::string& appointmentId) {
    bool on = !query("SELECT 1 FROM med_reminders WHERE appointment_id=?;", {appointmentId}).empty();
    return "<form class='noprint remindform' method='post' action='/reminders/toggle'><input type='hidden' name='id' value='" + appointmentId + "'>"
           "<button class='" + std::string(on ? "light" : "") + "'>" + (on ? "Reminder is on. Turn off" : "Remind me about these medicines") +
           "</button><small>Your medicines will show on your home page each day.</small></form>";
}

// ----- prescription templates -----
std::string templateSelect(const std::string& doctorId) {
    Rows t = query("SELECT id,name,diagnosis,medicines,advice,follow_up FROM rx_templates WHERE doctor_id=? ORDER BY name;", {doctorId});
    if (t.empty()) return "";
    std::string html = "<label>Use a template<select id='tplsel'><option value=''>Choose a template</option>";
    for (auto& r : t)
        html += "<option data-d='" + safe(r[2]) + "' data-m='" + safe(r[3]) + "' data-a='" + safe(r[4]) + "' data-f='" + safe(r[5]) + "'>" + safe(r[1]) + "</option>";
    return html + "</select></label><script>document.getElementById('tplsel').addEventListener('change',function(){"
           "var o=this.options[this.selectedIndex];if(!o.dataset.m)return;var f=this.form;"
           "f.diagnosis.value=o.dataset.d;f.medicines.value=o.dataset.m;f.advice.value=o.dataset.a;f.follow_up.value=o.dataset.f;});</script>";
}
std::string templateSave() {
    return "<label class='chk'><input type='checkbox' name='save_template' value='1'> Save this as a template</label>"
           "<label>Template name (for example Flu)<input name='template_name' maxlength='60'></label>";
}
std::string templateList(const std::string& doctorId) {
    Rows t = query("SELECT id,name FROM rx_templates WHERE doctor_id=? ORDER BY name;", {doctorId});
    if (t.empty()) return "";
    std::string html = "<h4>My templates</h4><div class='tpls'>";
    for (auto& r : t)
        html += "<form class='inline chip' method='post' action='/doctor/templates/delete'><input type='hidden' name='id' value='" + r[0] + "'>" +
                safe(r[1]) + "<button title='Delete template'>&times;</button></form>";
    return html + "</div>";
}


// ---------- Front-desk (receptionist) helpers ----------
// The doctor whose schedule a receptionist is working on right now. She works for the whole clinic and
// picks the doctor with the tabs on her pages (saved in users.desk_doctor). Empty if she may not work.
std::string employerOf(const std::string& userId) {
    Rows r = query("SELECT d.id FROM users u JOIN users o ON o.id=u.employer_id"
                   " JOIN users d ON d.role='doctor' AND d.status='active'"
                   " WHERE u.id=?1 AND u.role='receptionist' AND u.status='active' AND o.role='doctor' AND o.status='active'"
                   " ORDER BY (d.id=COALESCE(u.desk_doctor,0)) DESC, d.is_owner DESC, d.id LIMIT 1;", {userId});
    return r.empty() ? std::string() : r[0][0];
}
// The doctor whose schedule this user may manage: a doctor (own schedule), or her receptionist (chosen doctor).
std::string staffDoctor(const std::vector<std::string>& user) {
    if (user.empty()) return "";
    if (user[1] == "doctor") return user[0];
    if (user[1] == "receptionist") return employerOf(user[0]);
    return "";
}
// ---------- The clinic (only one per website) ----------
Rows clinicRow() { return query("SELECT name,city,phone,address,open_time,close_time,open_days FROM clinic WHERE id=1;"); }
std::string clinicName() { Rows c = clinicRow(); return c.empty() ? std::string() : c[0][0]; }
bool isOwner(const std::vector<std::string>& user) {
    return !user.empty() && user[1] == "doctor" && !query("SELECT 1 FROM users WHERE id=? AND is_owner=1;", {user[0]}).empty();
}
const int MAX_DOCTORS = 3;   // including the owner
int activeDoctorCount() { Rows r = query("SELECT COUNT(*) FROM users WHERE role='doctor' AND status='active';"); return r.empty() ? 0 : std::atoi(r[0][0].c_str()); }
