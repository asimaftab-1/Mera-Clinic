// desk.h - the doctor's receptionist ("front desk"): her pages, the doctor's pages to manage her,
// walk-in patients, check-in/check-out times and clinic payment records.
// (included by main.cpp after more.h)
#pragma once

void createDeskTables() {
    query("ALTER TABLE users ADD COLUMN employer_id INTEGER;");
    query("ALTER TABLE users ADD COLUMN employed_from TEXT;");
    query("ALTER TABLE users ADD COLUMN blocked_at TEXT;");
    query("ALTER TABLE users ADD COLUMN blocked_reason TEXT;");
    query("ALTER TABLE users ADD COLUMN desk_doctor INTEGER;");
    query("ALTER TABLE users ADD COLUMN is_owner INTEGER NOT NULL DEFAULT 0;");
    query("CREATE TABLE IF NOT EXISTS clinic (id INTEGER PRIMARY KEY CHECK (id=1), name TEXT NOT NULL, city TEXT NOT NULL DEFAULT '',"
          " phone TEXT NOT NULL DEFAULT '', address TEXT NOT NULL DEFAULT '', created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')));");
    query("ALTER TABLE clinic ADD COLUMN open_time TEXT NOT NULL DEFAULT '09:00';");
    query("ALTER TABLE clinic ADD COLUMN close_time TEXT NOT NULL DEFAULT '20:00';");
    query("ALTER TABLE clinic ADD COLUMN open_days TEXT NOT NULL DEFAULT '1,2,3,4,5,6';");
    query("ALTER TABLE appointments ADD COLUMN checkin_at TEXT;");
    query("ALTER TABLE appointments ADD COLUMN checkout_at TEXT;");
    query("ALTER TABLE appointments ADD COLUMN walkin INTEGER NOT NULL DEFAULT 0;");
    query("ALTER TABLE appointments ADD COLUMN booked_by INTEGER;");
    query("CREATE TABLE IF NOT EXISTS clinic_payments ("
          " id INTEGER PRIMARY KEY AUTOINCREMENT, appointment_id INTEGER NOT NULL, doctor_id INTEGER NOT NULL,"
          " patient_id INTEGER NOT NULL, amount INTEGER NOT NULL, method TEXT NOT NULL, receipt_no TEXT NOT NULL DEFAULT '',"
          " recorded_by INTEGER NOT NULL, recorded_at TEXT NOT NULL DEFAULT (datetime('now','localtime')),"
          " status TEXT NOT NULL DEFAULT 'recorded', note TEXT NOT NULL DEFAULT '', resolved_at TEXT);");
    // one live payment per appointment; a cancelled (voided) one lets it be recorded again
    query("CREATE UNIQUE INDEX IF NOT EXISTS one_live_clinic_payment ON clinic_payments(appointment_id) WHERE status<>'voided';");
    query("CREATE TABLE IF NOT EXISTS daily_close ("
          " doctor_id INTEGER NOT NULL, day TEXT NOT NULL, total INTEGER NOT NULL,"
          " closed_at TEXT NOT NULL DEFAULT (datetime('now','localtime')), PRIMARY KEY (doctor_id, day));");
}

std::string tagSpan(const std::string& text, const std::string& cls) { return "<span class='tg " + cls + "'>" + text + "</span>"; }
std::string todayText() { Rows r = query("SELECT date('now','localtime');"); return r.empty() ? "" : r[0][0]; }
std::string cleanDay(const std::string& wanted) {
    Rows r = query("SELECT COALESCE((SELECT ?1 WHERE date(?1)=?1), date('now','localtime'));", {wanted});
    return r.empty() ? "" : r[0][0];
}
std::string hhmm(const std::string& stamp) { return stamp.size() >= 16 ? stamp.substr(11, 5) : stamp; }

// ---------- The receptionist's page frame ----------
crow::response deskPage(const std::vector<std::string>& user, const std::string& active, const std::string& content) {
    std::string docId = employerOf(user[0]);
    Rows doc = query("SELECT name FROM users WHERE id=?;", {docId});
    Rows waiting = query("SELECT COUNT(*) FROM appointments a JOIN slots s ON s.id=a.slot_id WHERE s.doctor_id=? AND a.mode='online'"
                         " AND a.status='requested' AND s.slot_date||' '||s.start_time > strftime('%Y-%m-%d %H:%M','now','localtime');", {docId});
    std::string wait = (!waiting.empty() && waiting[0][0] != "0") ? " <i class='nbadge'>" + waiting[0][0] + "</i>" : "";
    const std::vector<std::pair<std::string, std::string>> menu = {
        {"/desk", "Schedule"}, {"/desk/requests", "Requests" + wait}, {"/desk/walkin", "Walk-in patient"},
        {"/desk/payments", "Clinic payments"}, {"/desk/slots", "Time slots"}, {"/notifications", "Notifications"}};
    std::string links;
    // She works for the whole clinic: tabs to choose the doctor
    Rows docs = query("SELECT id,name FROM users WHERE role='doctor' AND status='active' ORDER BY is_owner DESC,id;");
    std::string tabs;
    if (docs.size() > 1) {
        tabs = "<div class='doctabs'><span>Working on:</span>";
        for (auto& d : docs)
            tabs += "<a class='" + std::string(d[0] == docId ? "on" : "") + "' href='/desk/choose?doc=" + d[0] + "&to=" +
                    (active == "/notifications" ? "/desk" : active) + "'>" + safe(doctorName(d[1])) + "</a>";
        tabs += "</div>";
    }
    for (auto& item : menu)
        links += "<a class='item" + std::string(item.first == active ? " on" : "") + "' href='" + item.first + "'>" + item.second +
                 (item.first == "/notifications" && unreadCount(user[0]) > 0
                      ? " <i class='nbadge'>" + std::to_string(unreadCount(user[0])) + "</i>" : "") + "</a>";
    return htmlPage(
        "<!DOCTYPE html><html lang='en'><head><meta charset='UTF-8'>"
        "<meta name='viewport' content='width=device-width, initial-scale=1'>"
        "<title>Front desk - Mera Clinic</title><link rel='stylesheet' href='/style.css'></head>"
        "<body class='dpage'><aside class='side'><a class='logo' href='/desk'>Mera<span>Clinic</span></a>"
        "<div class='me'><b>" + safe(user[2]) + "</b><small>Front desk &middot; " + safe(doc.empty() ? "" : doctorName(doc[0][0])) +
        "</small></div>" + links +
        "<form class='inline' method='post' action='/logout'><button class='out'>Logout</button></form></aside>"
        "<main class='content'>" + tabs + content + "</main></body></html>");
}

// Shown on the doctor's dashboard until she has a receptionist
std::string receptionistTip(const std::string& doctorId) {
    if (query("SELECT 1 FROM users WHERE id=? AND is_owner=1;", {doctorId}).empty()) return "";
    if (!query("SELECT 1 FROM users WHERE role='receptionist' AND employer_id=? AND status='active';", {doctorId}).empty()) return "";
    return "<div class='box2 tipbox'><h3>Need help at the front desk?</h3>"
           "<p>Add a receptionist for the whole clinic. He/she can accept bookings, manage the doctors' time slots, register walk-in patients and record cash payments, "
           "while the doctors focus on patients. He/she <b>cannot</b> see medical records or prescriptions.</p>"
           "<p><a class='btn' href='/doctor/receptionist'>+ Add my receptionist</a></p></div>";
}

// A receptionist reaching a page: logged in, a receptionist, and her doctor is active
#define DESK_GATE                                                                                   \
    auto user = currentUser(req);                                                                   \
    if (user.empty()) return redirect("/login");                                                    \
    if (user[1] != "receptionist") return redirect("/dashboard");                                   \
    std::string docId = employerOf(user[0]);                                                        \
    if (docId.empty()) return message(403, "Not available", "Your account cannot work right now. Please ask the clinic owner.");

// The owner (a doctor who registered the clinic) reaching a page
#define OWNER_GATE                                                                                  \
    auto user = currentUser(req);                                                                   \
    if (user.empty()) return redirect("/login");                                                    \
    if (user[1] != "doctor") return redirect("/dashboard");                                         \
    if (!isOwner(user)) return message(403, "Owner only", "Only the clinic owner can open this page.");

// The doctor
#define DOC_GATE                                                                                    \
    auto user = currentUser(req);                                                                   \
    if (user.empty()) return redirect("/login");                                                    \
    if (user[1] != "doctor") return redirect("/dashboard");

std::string flashNote(const crow::request& req) {
    std::string html;
    if (const char* s = req.url_params.get("saved")) html += "<p class='saved'>" + safe(s) + "</p>";
    if (const char* e = req.url_params.get("err")) html += "<p class='bad'>" + safe(e) + "</p>";
    return html;
}

std::string dayTabs(const std::string& docId, const std::string& day, const std::string& page) {
    const char* names[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    std::string tabs = "<div class='days'>";
    Rows week = query("WITH RECURSIVE n(i) AS (SELECT 0 UNION ALL SELECT i+1 FROM n WHERE i<6)"
                      " SELECT d, strftime('%w',d), strftime('%d',d),"
                      " (SELECT COUNT(*) FROM appointments a JOIN slots s ON s.id=a.slot_id WHERE s.doctor_id=?"
                      "  AND s.slot_date=d AND a.status IN ('requested','confirmed','completed'))"
                      " FROM (SELECT date('now','localtime','+'||i||' day') AS d FROM n);", {docId});
    for (auto& w : week) {
        tabs += "<a class='" + std::string(w[0] == day ? "on" : "") + "' href='" + page + "?day=" + w[0] + "'>" +
                names[(w[1].empty() ? 0 : w[1][0] - '0')] + " " + w[2];
        if (w[3] != "0") tabs += " <i>" + w[3] + "</i>";
        tabs += "</a>";
    }
    return tabs + "</div><form class='pick' method='get' action='" + page + "'><label>Other date "
           "<input type='date' name='day' value='" + safe(day) + "' required></label><button>Show</button></form>";
}

void addDeskRoutes(crow::SimpleApp& app) {
    // ---------- Receptionist: schedule ----------
    CROW_ROUTE(app, "/desk")([](const crow::request& req) {
        DESK_GATE
        std::string day = cleanDay(dayOf(req));
        // r: id, patient, phone, time, mode, status, checkin, checkout, pay status, pay amount, walkin, future
        Rows list = query(
            "SELECT a.id,u.name,u.phone,s.start_time,a.mode,a.status,COALESCE(a.checkin_at,''),COALESCE(a.checkout_at,''),"
            " COALESCE((SELECT p.status FROM payments p WHERE p.appointment_id=a.id),''),"
            " COALESCE((SELECT p.amount FROM payments p WHERE p.appointment_id=a.id),''),a.walkin," + isFuture +
            " FROM appointments a JOIN slots s ON s.id=a.slot_id JOIN users u ON u.id=a.patient_id"
            " WHERE s.doctor_id=?1 AND s.slot_date=?2 AND a.status IN ('requested','confirmed','completed')"
            " ORDER BY s.start_time;", {docId, day});
        std::string rows;
        for (auto& r : list) {
            std::string info = safe(r[3]) + " &middot; " + (r[4] == "online" ? "Video" : "Clinic visit") + (r[10] == "1" ? " &middot; Walk-in" : "") +
                               " &middot; " + safe(r[2]) + "<br>";
            if (r[5] == "requested") info += tagSpan("Waiting for approval", "t1");
            else if (r[5] == "completed") info += tagSpan("Seen by doctor", "t2");
            else info += tagSpan("Confirmed", "t3");
            if (!r[6].empty()) info += " Arrived " + hhmm(r[6]);
            if (!r[7].empty()) info += " &middot; Left " + hhmm(r[7]);
            if (r[4] == "clinic") info += r[8] == "paid" ? " &middot; " + tagSpan("Paid Rs. " + safe(r[9]), "t2") : " &middot; " + tagSpan("Unpaid", "t1");
            std::string acts;
            if (r[5] == "requested") acts += actionButton("/appointments/accept", r[0], "Accept") + redButton("/appointments/cancel", r[0], "Reject");
            if (r[5] == "confirmed" && r[4] == "clinic") {
                if (r[6].empty()) acts += actionButton("/desk/arrived", r[0], "Arrived");
                else if (r[7].empty()) acts += actionButton("/desk/left", r[0], "Left");
            }
            if (r[4] == "clinic" && r[8] != "paid" && (r[5] == "confirmed" || r[5] == "completed"))
                acts += "<a class='btn small light' href='/desk/payments?appt=" + r[0] + "'>Record payment</a> ";
            if ((r[5] == "requested" || r[5] == "confirmed") && r[11] == "1")
                acts += "<a class='btn small light' href='/desk/reschedule/" + r[0] + "'>Reschedule</a>" + redButton("/appointments/cancel", r[0], "Cancel");
            rows += personRow(r[1], info, acts);
        }
        if (rows.empty()) rows = "<p class='empty'>No appointments on this day.</p>";
        Rows cnt = query("SELECT (SELECT COUNT(*) FROM appointments a JOIN slots s ON s.id=a.slot_id WHERE s.doctor_id=?1 AND s.slot_date=?2 AND a.status IN ('requested','confirmed','completed')),"
                         " (SELECT COUNT(*) FROM appointments a JOIN slots s ON s.id=a.slot_id WHERE s.doctor_id=?1 AND a.mode='online' AND a.status='requested' AND " + isFuture + "),"
                         " (SELECT COUNT(*) FROM appointments a JOIN slots s ON s.id=a.slot_id WHERE s.doctor_id=?1 AND s.slot_date=?2 AND a.mode='clinic' AND a.status IN ('confirmed','completed')"
                         "   AND NOT EXISTS (SELECT 1 FROM payments p WHERE p.appointment_id=a.id));", {docId, day});
        std::string stats = "<div class='stats'>" + statBox("/desk?day=" + day, cnt[0][0], "Appointments") +
                            statBox("/desk/requests", cnt[0][1], "Waiting for approval") +
                            statBox("/desk/payments", cnt[0][2], "Clinic visits unpaid") + "</div>";
        return deskPage(user, "/desk", "<h1>Schedule</h1>" + stats + dayTabs(docId, day, "/desk") + box("Appointments on " + safe(day), rows) +
                                       "<p><a class='btn' href='/desk/walkin'>+ Add walk-in patient</a></p>");
    });

    CROW_ROUTE(app, "/desk/arrived").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        DESK_GATE
        query("UPDATE appointments SET checkin_at=datetime('now','localtime') WHERE id=? AND checkin_at IS NULL AND status='confirmed'"
              " AND mode='clinic' AND slot_id IN (SELECT id FROM slots WHERE doctor_id=?);", {field(req, "id"), docId});
        logActivity(user[2], "Marked patient arrived (appointment #" + field(req, "id") + ")");
        return redirect(backPage(req) == "/dashboard" ? "/desk" : backPage(req));
    });
    CROW_ROUTE(app, "/desk/left").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        DESK_GATE
        query("UPDATE appointments SET checkout_at=datetime('now','localtime') WHERE id=? AND checkin_at IS NOT NULL AND checkout_at IS NULL"
              " AND mode='clinic' AND slot_id IN (SELECT id FROM slots WHERE doctor_id=?);", {field(req, "id"), docId});
        logActivity(user[2], "Marked patient left (appointment #" + field(req, "id") + ")");
        return redirect(backPage(req) == "/dashboard" ? "/desk" : backPage(req));
    });

    // ---------- Receptionist: video requests ----------
    CROW_ROUTE(app, "/desk/requests")([](const crow::request& req) {
        DESK_GATE
        std::string rows;
        for (auto& r : query("SELECT a.id,u.name,u.phone,s.slot_date,s.start_time FROM appointments a JOIN slots s ON s.id=a.slot_id"
                             " JOIN users u ON u.id=a.patient_id WHERE s.doctor_id=? AND a.mode='online' AND a.status='requested' AND " + isFuture +
                             " ORDER BY s.slot_date,s.start_time;", {docId}))
            rows += personRow(r[1], safe(r[3]) + " at " + safe(r[4]) + " &middot; Video &middot; " + safe(r[2]),
                              actionButton("/appointments/accept", r[0], "Accept") + redButton("/appointments/cancel", r[0], "Reject"));
        if (rows.empty()) rows = "<p class='empty'>No new requests.</p>";
        return deskPage(user, "/desk/requests", "<h1>Requests</h1>" + box("New video requests", rows));
    });

    // ---------- Receptionist: move an appointment ----------
    CROW_ROUTE(app, "/desk/reschedule/<int>")([](const crow::request& req, int id) {
        DESK_GATE
        std::string sid = std::to_string(id);
        Rows cur = query("SELECT u.name,s.slot_date,s.start_time FROM appointments a JOIN slots s ON s.id=a.slot_id JOIN users u ON u.id=a.patient_id"
                         " WHERE a.id=? AND s.doctor_id=? AND a.status IN ('requested','confirmed') AND " + isFuture + ";", {sid, docId});
        if (cur.empty()) return message(404, "Not found", "This appointment cannot be moved.");
        Rows slots = query("SELECT id,slot_date,start_time FROM slots s WHERE doctor_id=? AND removed=0 AND " + isFuture +
                           " AND NOT EXISTS (SELECT 1 FROM appointments a WHERE a.slot_id=s.id AND a.status IN ('requested','confirmed','completed'))"
                           " ORDER BY slot_date,start_time LIMIT 80;", {docId});
        std::string body = backPill("/desk", "Schedule") + "<h1>Reschedule</h1><p>" + safe(cur[0][0]) + ": now <b>" + safe(cur[0][1]) + " at " + safe(cur[0][2]) + "</b></p>";
        if (slots.empty()) return deskPage(user, "/desk", body + "<p class='empty'>There is no other free slot.</p>");
        body += "<table><tr><th>Date</th><th>Time</th><th></th></tr>";
        for (auto& s : slots)
            body += "<tr><td>" + safe(s[1]) + "</td><td>" + safe(s[2]) + "</td><td><form class='inline' method='post' action='/desk/reschedule'>"
                    "<input type='hidden' name='id' value='" + sid + "'><input type='hidden' name='slot' value='" + s[0] + "'><button>Move here</button></form></td></tr>";
        return deskPage(user, "/desk", body + "</table>");
    });
    CROW_ROUTE(app, "/desk/reschedule").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        DESK_GATE
        std::string sid = field(req, "id");
        Rows moved = query(
            "UPDATE appointments SET slot_id=?2, reminded=0, meeting_link=NULL, status=CASE WHEN mode='online' THEN 'requested' ELSE status END"
            " WHERE id=?1 AND status IN ('requested','confirmed')"
            " AND slot_id IN (SELECT id FROM slots WHERE doctor_id=?3 AND slot_date||' '||start_time > strftime('%Y-%m-%d %H:%M','now','localtime'))"
            " AND ?2 IN (SELECT id FROM slots WHERE doctor_id=?3 AND removed=0 AND slot_date||' '||start_time > strftime('%Y-%m-%d %H:%M','now','localtime'))"
            " RETURNING id;", {sid, field(req, "slot"), docId});
        if (moved.empty()) return message(409, "Not moved", "That slot is not available. Please choose another one.");
        auto info = apptInfo(sid);
        if (!info.empty()) notify(info[0], "Your appointment was moved to " + info[4] + " at " + info[5] + ".", "/my-appointments");
        logActivity(user[2], "Rescheduled appointment #" + sid);
        return redirect("/desk");
    });

    // ---------- Receptionist: walk-in patient ----------
    CROW_ROUTE(app, "/desk/walkin")([](const crow::request& req) {
        DESK_GATE
        Rows slots = query("SELECT s.id,s.slot_date,s.start_time FROM slots s WHERE s.doctor_id=? AND s.removed=0 AND s.slot_date=date('now','localtime')"
                           " AND s.slot_date||' '||s.start_time > strftime('%Y-%m-%d %H:%M','now','localtime','-60 minutes')"
                           " AND NOT EXISTS (SELECT 1 FROM appointments a WHERE a.slot_id=s.id AND a.status IN ('requested','confirmed','completed'))"
                           " ORDER BY s.slot_date,s.start_time LIMIT 60;", {docId});
        std::string opts;
        for (auto& s : slots) opts += "<option value='" + s[0] + "'>" + safe(s[1]) + " at " + safe(s[2]) + "</option>";
        std::string form = slots.empty() ? "<p class='empty'>There is no free slot left today. Make more time slots first (Time slots page).</p>" :
            "<form class='stack' method='post' action='/desk/walkin'><label>Patient name<input name='name' maxlength='60' required></label>"
            "<label>Phone<input name='phone' maxlength='20' placeholder='03XX-XXXXXXX' required></label>"
            "<label>Free slot<select name='slot'>" + opts + "</select></label>"
            "<button>Book walk-in</button></form>";
        return deskPage(user, "/desk/walkin", "<h1>Walk-in patient</h1>" + flashNote(req) +
            "<p>For someone who arrives at the clinic without an account. Their arrival time is saved now. "
            "If the phone number already belongs to a patient, that patient's record is used.</p>" + box("Register and book", form));
    });
    CROW_ROUTE(app, "/desk/walkin").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        DESK_GATE
        std::string name = field(req, "name"), phone, raw = field(req, "phone");
        for (char c : raw) if (std::isdigit((unsigned char)c) || (c == '+' && phone.empty())) phone += c;
        while (!name.empty() && name.back() == ' ') name.pop_back();
        if (name.size() < 2 || name.size() > 60 || phone.size() < 10 || phone.size() > 15)
            return redirect("/desk/walkin?err=Enter the patient's name and a valid phone number.");
        std::string patientId;
        Rows have = query("SELECT id,role FROM users WHERE phone=?;", {phone});
        if (!have.empty()) {
            if (have[0][1] != "patient") return redirect("/desk/walkin?err=This phone number belongs to another kind of account.");
            patientId = have[0][0];
        } else {
            int rc = saveUser({"patient", name, "walkin-" + phone + "@walkin.invalid", phone, "!", "", "", "walkin"});
            Rows made = query("SELECT id FROM users WHERE phone=?;", {phone});
            if ((rc != SQLITE_DONE && rc != SQLITE_CONSTRAINT) || made.empty()) return redirect("/desk/walkin?err=Could not save the patient. Try again.");
            patientId = made[0][0];
        }
        Rows saved = query(
            "INSERT INTO appointments (patient_id,slot_id,mode,reason,status,member_id,walkin,booked_by,checkin_at)"
            " SELECT ?1,s.id,'clinic','Walk-in','confirmed',0,1,?4,datetime('now','localtime') FROM slots s"
            " WHERE s.id=?2 AND s.doctor_id=?3 AND s.removed=0 AND s.slot_date=date('now','localtime')"
            " AND s.slot_date||' '||s.start_time > strftime('%Y-%m-%d %H:%M','now','localtime','-60 minutes') RETURNING id;",
            {patientId, field(req, "slot"), docId, user[0]});
        if (saved.empty()) return redirect("/desk/walkin?err=That slot was just taken. Choose another one.");
        logActivity(user[2], "Booked walk-in patient (appointment #" + saved[0][0] + ")");
        return redirect("/desk/payments?appt=" + saved[0][0] + "&saved=Walk-in booked and arrival time saved. You can record the payment now.");
    });

    // ---------- Receptionist: time slots and days off (same tools as the doctor) ----------
    CROW_ROUTE(app, "/desk/slots")([](const crow::request& req) {
        DESK_GATE
        return deskPage(user, "/desk/slots", "<h1>Time slots</h1>" + scheduleTools(docId, req) + slotSection(docId, "500"));
    });

    // ---------- Receptionist: clinic payments ----------
    CROW_ROUTE(app, "/desk/payments")([](const crow::request& req) {
        DESK_GATE
        std::string chosen = req.url_params.get("appt") ? req.url_params.get("appt") : "";
        Rows open = query("SELECT a.id,u.name,s.slot_date,s.start_time FROM appointments a JOIN slots s ON s.id=a.slot_id JOIN users u ON u.id=a.patient_id"
                          " WHERE s.doctor_id=? AND a.mode='clinic' AND a.status IN ('confirmed','completed')"
                          " AND s.slot_date BETWEEN date('now','localtime','-7 day') AND date('now','localtime','+1 day')"
                          " AND NOT EXISTS (SELECT 1 FROM payments p WHERE p.appointment_id=a.id) ORDER BY s.slot_date DESC,s.start_time DESC;", {docId});
        Rows fee = query("SELECT fee FROM users WHERE id=?;", {docId});
        int amount = fee.empty() ? 0 : feeAmount(fee[0][0]);
        std::string opts;
        for (auto& o : open)
            opts += "<option value='" + o[0] + "'" + (o[0] == chosen ? " selected" : "") + ">" + safe(o[2]) + " " + safe(o[3]) + " &middot; " + safe(o[1]) + "</option>";
        std::string form = open.empty() ? "<p class='empty'>No clinic visit is waiting for a payment.</p>" :
            "<form class='stack' method='post' action='/desk/payments/record'><label>Appointment<select name='appt'>" + opts + "</select></label>"
            "<label>Amount (Rs.)<input type='number' name='amount' min='1' max='1000000' value='" + (amount ? std::to_string(amount) : "") + "' required></label>"
            "<label>Method<select name='method'><option value='cash'>Cash</option><option value='card'>Card at desk</option></select></label>"
            "<button>Save payment</button></form>"
            "<p><small>A saved payment is locked. You cannot edit or delete it. If you made a mistake, ask the doctor for a correction below.</small></p>";
        std::string rows = "<table><tr><th>Receipt</th><th>Patient</th><th>Amount</th><th>Method</th><th>Saved</th><th>Status</th><th></th></tr>";
        Rows mine = query("SELECT cp.id,cp.receipt_no,u.name,cp.amount,cp.method,cp.recorded_at,cp.status FROM clinic_payments cp JOIN users u ON u.id=cp.patient_id"
                          " WHERE cp.doctor_id=? AND cp.recorded_at >= datetime('now','localtime','-30 days') ORDER BY cp.id DESC LIMIT 60;", {docId});
        for (auto& p : mine) {
            std::string st = p[6] == "recorded" ? tagSpan("Saved", "t2") : p[6] == "correction" ? tagSpan("Waiting for doctor", "t1") : tagSpan("Cancelled", "t4");
            std::string act = p[6] != "recorded" ? "" :
                "<form class='inline' method='post' action='/desk/payments/correction'><input type='hidden' name='id' value='" + p[0] + "'>"
                "<input name='reason' placeholder='What was wrong?' maxlength='150' required><button class='red'>Request correction</button></form>";
            rows += "<tr><td>" + safe(p[1]) + "</td><td>" + safe(p[2]) + "</td><td>Rs. " + safe(p[3]) + "</td><td>" + (p[4] == "card" ? "Card" : "Cash") +
                    "</td><td>" + safe(p[5]) + "</td><td>" + st + "</td><td>" + act + "</td></tr>";
        }
        rows += "</table>";
        if (mine.empty()) rows = "<p class='empty'>No payments recorded yet.</p>";
        return deskPage(user, "/desk/payments", "<h1>Clinic payments</h1>" + flashNote(req) + box("Record a payment", form) +
            box("Payments I recorded", rows) +
            "<div class='lockbox'>Every payment you record shows on the doctor's Clinic Payments page with your name and the time.</div>");
    });
    CROW_ROUTE(app, "/desk/payments/record").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        DESK_GATE
        std::string appt = field(req, "appt"), method = field(req, "method");
        int amount = std::atoi(field(req, "amount").c_str());
        if ((method != "cash" && method != "card") || amount < 1 || amount > 1000000)
            return redirect("/desk/payments?err=Enter an amount and choose a method.");
        if (!query("SELECT 1 FROM daily_close WHERE doctor_id=? AND day=date('now','localtime');", {docId}).empty())
            return redirect("/desk/payments?err=Today has been closed by the doctor. Please ask the doctor.");
        Rows a = query("SELECT a.patient_id FROM appointments a JOIN slots s ON s.id=a.slot_id WHERE a.id=? AND s.doctor_id=? AND a.mode='clinic'"
                       " AND a.status IN ('confirmed','completed');", {appt, docId});
        if (a.empty()) return redirect("/desk/payments?err=This appointment cannot take a payment.");
        std::string label = method == "cash" ? "Cash at clinic" : "Card at clinic";
        Rows p = query("INSERT OR IGNORE INTO payments (appointment_id,amount,method,status) VALUES (?1,?2,?3,'paid') RETURNING id;", {appt, std::to_string(amount), label});
        if (p.empty()) return redirect("/desk/payments?err=This appointment already has a payment.");
        Rows c = query("INSERT INTO clinic_payments (appointment_id,doctor_id,patient_id,amount,method,recorded_by) VALUES (?1,?2,?3,?4,?5,?6) RETURNING id;",
                       {appt, docId, a[0][0], std::to_string(amount), method, user[0]});
        if (c.empty()) { query("DELETE FROM payments WHERE id=?;", {p[0][0]}); return redirect("/desk/payments?err=Could not save the payment."); }
        char rno[24];
        snprintf(rno, sizeof rno, "CP-%04d", std::atoi(c[0][0].c_str()));
        query("UPDATE clinic_payments SET receipt_no=? WHERE id=?;", {rno, c[0][0]});
        logActivity(user[2], std::string("Recorded clinic payment ") + rno + " Rs. " + std::to_string(amount));
        return redirect(std::string("/desk/payments?saved=Payment saved. Receipt ") + rno + ".");
    });
    CROW_ROUTE(app, "/desk/payments/correction").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        DESK_GATE
        std::string reason = field(req, "reason");
        if (reason.empty() || reason.size() > 150) return redirect("/desk/payments?err=Please say what was wrong.");
        Rows r = query("UPDATE clinic_payments SET status='correction', note=? WHERE id=? AND doctor_id=? AND status='recorded' RETURNING receipt_no;",
                       {reason, field(req, "id"), docId});
        if (!r.empty()) {
            logActivity(user[2], "Asked for a correction on " + r[0][0]);
            notify(docId, "The receptionist asked for a correction on payment " + r[0][0] + ".", "/doctor/payments");
        }
        return redirect("/desk/payments?saved=Sent to the doctor. The doctor will decide.");
    });

    // ================= The doctor's side =================
    CROW_ROUTE(app, "/doctor/payments")([](const crow::request& req) {
        DOC_GATE
        std::string day = cleanDay(dayOf(req)), docId = user[0];
        Rows sums = query("SELECT COALESCE(SUM(amount),0),COUNT(*) FROM clinic_payments WHERE doctor_id=?1 AND date(recorded_at)=?2 AND status<>'voided';", {docId, day});
        Rows fix = query("SELECT cp.id,cp.receipt_no,u.name,cp.amount,cp.note,r.name FROM clinic_payments cp JOIN users u ON u.id=cp.patient_id"
                         " JOIN users r ON r.id=cp.recorded_by WHERE cp.doctor_id=? AND cp.status='correction' ORDER BY cp.id;", {docId});
        Rows unpaid = query("SELECT a.id,u.name,s.slot_date,s.start_time FROM appointments a JOIN slots s ON s.id=a.slot_id JOIN users u ON u.id=a.patient_id"
                            " WHERE s.doctor_id=? AND a.mode='clinic' AND a.status IN ('confirmed','completed') AND NOT " + isFuture +
                            " AND s.slot_date >= date('now','localtime','-7 day') AND NOT EXISTS (SELECT 1 FROM payments p WHERE p.appointment_id=a.id)"
                            " ORDER BY s.slot_date DESC,s.start_time DESC LIMIT 30;", {docId});
        std::string attention;
        for (auto& u : unpaid)
            attention += "<div class='li'>&bull; <b>" + safe(u[1]) + "</b> had a clinic visit on " + safe(u[2]) + " at " + safe(u[3]) + " but <b>no payment is recorded</b>.</div>";
        for (auto& f : fix)
            attention += "<div class='li'>&bull; Payment <b>" + safe(f[1]) + "</b> (Rs. " + safe(f[3]) + ", " + safe(f[2]) + ") &mdash; " + safe(f[5]) +
                         " asks for a correction: <i>" + safe(f[4]) + "</i> "
                         "<form class='inline' method='post' action='/doctor/payments/resolve'><input type='hidden' name='id' value='" + f[0] + "'>"
                         "<button name='action' value='approve'>Cancel this payment</button><button class='red' name='action' value='reject'>Keep it</button></form></div>";
        int attn = (int)(unpaid.size() + fix.size());
        std::string head = "<div class='stats'>" + statBox("/doctor/payments?day=" + day, "Rs. " + sums[0][0], "Received on " + safe(day)) +
                           statBox("/doctor/payments?day=" + day, sums[0][1], "Payments") +
                           statBox("/doctor/payments", std::to_string(attn), "Need your attention") + "</div>";
        Rows led = query("SELECT cp.receipt_no,substr(cp.recorded_at,12,5),u.name,COALESCE(a.checkin_at,''),COALESCE(a.checkout_at,''),cp.amount,cp.method,r.name,cp.status"
                         " FROM clinic_payments cp JOIN users u ON u.id=cp.patient_id JOIN users r ON r.id=cp.recorded_by JOIN appointments a ON a.id=cp.appointment_id"
                         " WHERE cp.doctor_id=? AND date(cp.recorded_at)=? ORDER BY cp.id;", {docId, day});
        std::string table = "<table><tr><th>Time</th><th>Patient</th><th>Arrived</th><th>Left</th><th>Amount</th><th>Method</th><th>Receipt</th><th>Recorded by</th><th></th></tr>";
        for (auto& l : led)
            table += "<tr><td>" + safe(l[1]) + "</td><td>" + safe(l[2]) + "</td><td>" + (l[3].empty() ? "-" : hhmm(l[3])) + "</td><td>" + (l[4].empty() ? "-" : hhmm(l[4])) +
                     "</td><td>Rs. " + safe(l[5]) + "</td><td>" + (l[6] == "card" ? "Card" : "Cash") + "</td><td>" + safe(l[0]) + "</td><td>" + safe(l[7]) + "</td><td>" +
                     (l[8] == "voided" ? tagSpan("Cancelled", "t4") : l[8] == "correction" ? tagSpan("Correction asked", "t1") : "") + "</td></tr>";
        table += "</table>";
        if (led.empty()) table = "<p class='empty'>No payments were recorded on this day.</p>";
        Rows closed = query("SELECT total,substr(closed_at,12,5) FROM daily_close WHERE doctor_id=? AND day=?;", {docId, day});
        std::string close = !closed.empty()
            ? "<p>" + tagSpan("Day closed", "t2") + " You confirmed Rs. " + safe(closed[0][0]) + " at " + safe(closed[0][1]) + ".</p>"
            : "<form class='inline' method='post' action='/doctor/payments/close'><input type='hidden' name='day' value='" + safe(day) + "'>"
              "<button>Close the day: I received Rs. " + sums[0][0] + "</button></form>"
              "<p><small>Count the cash and card slips first. After you close a day, the receptionist cannot record more payments that day.</small></p>";
        return doctorPage(user, "/doctor/payments", "<h1>Clinic Payments</h1><p>Every payment the receptionist records appears here, with who recorded it and when.</p>" +
            flashNote(req) + head + (attention.empty() ? "" : box("Check these", attention)) + dayTabs(docId, day, "/doctor/payments") +
            box("Payments on " + safe(day), table + close));
    });
    CROW_ROUTE(app, "/doctor/payments/resolve").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        DOC_GATE
        std::string id = field(req, "id"), action = field(req, "action");
        if (action == "approve") {
            Rows r = query("UPDATE clinic_payments SET status='voided', resolved_at=datetime('now','localtime') WHERE id=? AND doctor_id=? AND status='correction' RETURNING appointment_id,receipt_no;", {id, user[0]});
            if (!r.empty()) {
                query("DELETE FROM payments WHERE appointment_id=? AND method LIKE '%at clinic';", {r[0][0]});
                logActivity(user[2], "Cancelled clinic payment " + r[0][1]);
            }
        } else if (action == "reject") {
            query("UPDATE clinic_payments SET status='recorded', resolved_at=datetime('now','localtime') WHERE id=? AND doctor_id=? AND status='correction';", {id, user[0]});
        }
        return redirect("/doctor/payments");
    });
    CROW_ROUTE(app, "/doctor/payments/close").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        DOC_GATE
        std::string day = cleanDay(field(req, "day"));
        if (!query("SELECT 1 FROM clinic_payments WHERE doctor_id=? AND status='correction';", {user[0]}).empty())
            return redirect("/doctor/payments?day=" + day + "&err=Decide the corrections first, then close the day.");
        query("INSERT OR IGNORE INTO daily_close (doctor_id,day,total) SELECT ?1,?2,COALESCE(SUM(amount),0) FROM clinic_payments"
              " WHERE doctor_id=?1 AND date(recorded_at)=?2 AND status<>'voided';", {user[0], day});
        logActivity(user[2], "Closed the clinic payments of " + day);
        return redirect("/doctor/payments?day=" + day + "&saved=Day closed.");
    });

    // ---------- The doctor manages her receptionist ----------
    CROW_ROUTE(app, "/doctor/receptionist")([](const crow::request& req) {
        OWNER_GATE
        Rows cur = query("SELECT id,name,email,phone,employed_from FROM users WHERE role='receptionist' AND employer_id=? AND status='active';", {user[0]});
        Rows old = query("SELECT id,name,employed_from,blocked_at FROM users WHERE role='receptionist' AND employer_id=? AND status<>'active' ORDER BY id DESC;", {user[0]});
        std::string body = "<h1>My Receptionist</h1><p>One receptionist works for you and sees only your schedule. He/she cannot see medical records or prescriptions.</p>" + flashNote(req);
        if (!cur.empty()) {
            std::string block = req.url_params.get("block")
                ? "<div class='box2 dangerbox'><h3>Block " + safe(cur[0][1]) + "?</h3><p>His/her login stops working <b>immediately</b>, even if he/she is logged in right now. "
                  "Everything he/she recorded stays saved and visible to you.</p>"
                  "<form class='stack' method='post' action='/doctor/receptionist/block'><label>Reason (only you can see it)<input name='reason' maxlength='150' placeholder='Left the job' required></label>"
                  "<button class='red'>Yes, block him/her</button> <a class='btn light' href='/doctor/receptionist'>Cancel</a></form></div>" : "";
            body += box("Current receptionist", "<table><tr><th>Name</th><th>Email</th><th>Since</th><th></th></tr><tr><td>" + safe(cur[0][1]) + "</td><td>" + safe(cur[0][2]) +
                    "</td><td>" + safe(cur[0][4].substr(0, 10)) + "</td><td><a class='btn small light' href='/doctor/receptionist/" + cur[0][0] + "'>His/her records</a> "
                    "<a class='btn small red' href='/doctor/receptionist?block=1'>Block and replace</a></td></tr></table>") + block;
        } else {
            body += box("Create receptionist login",
                "<form class='stack' method='post' action='/doctor/receptionist/create'><label>Full name<input name='name' maxlength='60' required></label>"
                "<label>Email (he/she uses it to log in)<input type='email' name='email' maxlength='80' required></label>"
                "<label>Phone<input name='phone' maxlength='20' placeholder='03XX-XXXXXXX' required></label>"
                "<label>Temporary password (at least 8 characters)<input type='text' name='password' minlength='8' maxlength='60' required></label>"
                "<button>Create receptionist</button></form>"
                "<p><small>Tell him/her the password yourself. He/she logs in on the normal Login page, and can use \"Forgot password?\" there later. "
                "A welcome email with the website address is sent to him/her.</small></p>");
        }
        body += box("What he/she can and cannot do",
            "<div class='two'><div><b>He/she can</b><div class='li ok'>&#10004; Accept or reject booking requests</div><div class='li ok'>&#10004; Reschedule or cancel appointments</div>"
            "<div class='li ok'>&#10004; Make time slots and days off</div><div class='li ok'>&#10004; Register walk-in patients</div><div class='li ok'>&#10004; Record payments taken at the clinic</div></div>"
            "<div><b>He/she cannot</b><div class='li no'>&#10008; See medical history or health profiles</div><div class='li no'>&#10008; See or write prescriptions</div>"
            "<div class='li no'>&#10008; Open another doctor's schedule</div><div class='li no'>&#10008; Edit or delete a saved payment</div></div></div>");
        if (!old.empty()) {
            std::string t = "<table><tr><th>Name</th><th>Worked</th><th>Status</th><th></th></tr>";
            for (auto& o : old)
                t += "<tr><td>" + safe(o[1]) + "</td><td>" + safe(o[2].substr(0, 10)) + " to " + safe(o[3].substr(0, 10)) + "</td><td>" + tagSpan("Blocked", "t4") +
                     "</td><td><a class='btn small light' href='/doctor/receptionist/" + o[0] + "'>View his/her records</a></td></tr>";
            body += box("Former receptionists", t + "</table>");
        }
        return doctorPage(user, "/doctor/receptionist", body);
    });
    CROW_ROUTE(app, "/doctor/receptionist/create").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        OWNER_GATE
        std::string name = field(req, "name"), email = field(req, "email"), phone, raw = field(req, "phone"), pw = field(req, "password");
        for (char c : raw) if (std::isdigit((unsigned char)c) || (c == '+' && phone.empty())) phone += c;
        bool mailOk = email.size() >= 5 && email.size() <= 80 && email.find('@') != std::string::npos && email.find_first_of(" \"'<>&,;") == std::string::npos;
        if (!query("SELECT 1 FROM users WHERE role='receptionist' AND employer_id=? AND status='active';", {user[0]}).empty())
            return redirect("/doctor/receptionist?err=You already have a receptionist. Block him/her first to add a new one.");
        if (name.size() < 2 || name.size() > 60 || !mailOk || phone.size() < 10 || phone.size() > 15 || pw.size() < 8)
            return redirect("/doctor/receptionist?err=Enter his/her name, a valid email, a phone number and a password of at least 8 characters.");
        char hash[crypto_pwhash_STRBYTES];
        if (crypto_pwhash_str(hash, pw.c_str(), pw.size(), crypto_pwhash_OPSLIMIT_INTERACTIVE, crypto_pwhash_MEMLIMIT_INTERACTIVE) != 0)
            return redirect("/doctor/receptionist?err=Please try again.");
        int rc = saveUser({"receptionist", name, email, phone, hash, "", "", "active"});
        if (rc == SQLITE_CONSTRAINT) return redirect("/doctor/receptionist?err=This email or phone number is already used by another account.");
        if (rc != SQLITE_DONE) return redirect("/doctor/receptionist?err=Could not save. Please try again.");
        query("UPDATE users SET employer_id=?1, employed_from=datetime('now','localtime') WHERE email=?2 AND role='receptionist';", {user[0], email});
        sendMail(email, "Your Mera Clinic front-desk account",
            "Assalam o Alaikum " + oneLine(name) + ",\r\n\r\n" + oneLine(doctorName(user[2])) + " added you as the receptionist on Mera Clinic.\r\n\r\n"
            "Website: " + setting("site_url", "http://localhost:18080") + "/login\r\nYour login email: " + email + "\r\n\r\n"
            "The doctor will give you your password. If you forget it later, use \"Forgot password?\" on the login page.\r\n\r\nMera Clinic");
        logActivity(user[2], "Added receptionist " + name);
        return redirect("/doctor/receptionist?saved=Receptionist created. He/she can log in now.");
    });
    CROW_ROUTE(app, "/doctor/receptionist/block").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        OWNER_GATE
        Rows r = query("UPDATE users SET status='disabled', blocked_at=datetime('now','localtime'), blocked_reason=?1 WHERE role='receptionist' AND employer_id=?2 AND status='active' RETURNING id,name;",
                       {field(req, "reason"), user[0]});
        if (!r.empty()) {
            endSessionsOf(r[0][0]);                      // logs him/her out at once
            logActivity(user[2], "Blocked receptionist " + r[0][1]);
        }
        return redirect("/doctor/receptionist?saved=Blocked. You can now add a new receptionist.");
    });
    CROW_ROUTE(app, "/doctor/receptionist/<int>")([](const crow::request& req, int id) {
        OWNER_GATE
        std::string rid = std::to_string(id);
        Rows who = query("SELECT name,status,employed_from,COALESCE(blocked_at,''),COALESCE(blocked_reason,'') FROM users WHERE id=? AND role='receptionist' AND employer_id=?;", {rid, user[0]});
        if (who.empty()) return message(404, "Not found", "This receptionist was not found.");
        Rows pays = query("SELECT cp.receipt_no,cp.recorded_at,u.name,cp.amount,cp.method,cp.status FROM clinic_payments cp JOIN users u ON u.id=cp.patient_id"
                          " WHERE cp.recorded_by=? AND cp.doctor_id=? ORDER BY cp.id DESC LIMIT 200;", {rid, user[0]});
        Rows tot = query("SELECT COALESCE(SUM(amount),0),COUNT(*) FROM clinic_payments WHERE recorded_by=? AND doctor_id=? AND status<>'voided';", {rid, user[0]});
        std::string t = "<table><tr><th>Receipt</th><th>When</th><th>Patient</th><th>Amount</th><th>Method</th><th>Status</th></tr>";
        for (auto& p : pays)
            t += "<tr><td>" + safe(p[0]) + "</td><td>" + safe(p[1]) + "</td><td>" + safe(p[2]) + "</td><td>Rs. " + safe(p[3]) + "</td><td>" + (p[4] == "card" ? "Card" : "Cash") + "</td><td>" +
                 (p[5] == "voided" ? "Cancelled" : p[5] == "correction" ? "Correction asked" : "Saved") + "</td></tr>";
        t += "</table>";
        if (pays.empty()) t = "<p class='empty'>He/she recorded no payments.</p>";
        Rows walk = query("SELECT COUNT(*) FROM appointments WHERE booked_by=?;", {rid});
        return doctorPage(user, "/doctor/receptionist",
            backPill("/doctor/receptionist", "My Receptionist") + "<h1>" + safe(who[0][0]) + "</h1><p>Worked from " + safe(who[0][2].substr(0, 10)) +
            (who[0][3].empty() ? " (active)" : " to " + safe(who[0][3].substr(0, 10)) + ". Reason: " + safe(who[0][4])) + "</p>" +
            "<div class='stats'>" + statBox("#", "Rs. " + tot[0][0], "Recorded (not cancelled)") + statBox("#", tot[0][1], "Payments") + statBox("#", walk.empty() ? "0" : walk[0][0], "Walk-ins booked") + "</div>" +
            box("Payments he/she recorded", t));
    });
}

