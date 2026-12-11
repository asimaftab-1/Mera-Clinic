// The doctor's side of Mera Clinic: side menu, requests, schedule, slots, history and profile
// (included by main.cpp after appointments.h, htmlPage() and doctorName())
#pragma once

// New columns for the doctor's profile. On later runs they already exist, so nothing changes.
void createProfileColumns() {
    query("ALTER TABLE users ADD COLUMN fee TEXT;");
    query("ALTER TABLE users ADD COLUMN experience TEXT;");
    query("ALTER TABLE users ADD COLUMN clinic_address TEXT;");
    query("ALTER TABLE users ADD COLUMN timings TEXT;");
    query("ALTER TABLE users ADD COLUMN qualification TEXT;");
    query("ALTER TABLE users ADD COLUMN photo TEXT;");
    query("ALTER TABLE users ADD COLUMN reject_reason TEXT;");
}

// The page frame: dark menu on the left, content on the right
crow::response doctorPage(const std::vector<std::string>& user, const std::string& active,
                          const std::string& content) {
    const std::vector<std::pair<std::string, std::string>> menu = {
        {"/dashboard", "Dashboard"}, {"/doctor/requests", "Requests"},
        {"/doctor/appointments", "Appointments"}, {"/doctor/slots", "My Time Slots"},
        {"/doctor/history", "Patient History"}, {"/doctor/patients", "My Patients"},
        {"/doctor/payments", "Clinic Payments"},
        {"/notifications", "Notifications"}, {"/doctor/profile", "My Profile"}};
    // Only the clinic owner has the "My Clinic" group
    const std::vector<std::pair<std::string, std::string>> ownerMenu = {
        {"/clinic", "Clinic overview"}, {"/clinic/doctors", "Doctors"}, {"/doctor/receptionist", "Receptionist"},
        {"/admin/activity", "Activity log"}, {"/admin/settings", "Settings"}};
    std::string links;
    auto addLinks = [&](const std::vector<std::pair<std::string, std::string>>& list) {
    for (auto& item : list)
        links += "<a class='item" + std::string(item.first == active ? " on" : "") + "' href='" +
                 item.first + "'>" + item.second +
                 (item.first == "/notifications" && unreadCount(user[0]) > 0
                      ? " <i class='nbadge'>" + std::to_string(unreadCount(user[0])) + "</i>" : "") + "</a>";
    };
    addLinks(menu);
    if (isOwner(user)) { links += "<div class='grp'>MY CLINIC (OWNER ONLY)</div>"; addLinks(ownerMenu); }
    return htmlPage(
        "<!DOCTYPE html><html lang='en'><head><meta charset='UTF-8'>"
        "<meta name='viewport' content='width=device-width, initial-scale=1'>"
        "<title>Doctor - Mera Clinic</title><link rel='stylesheet' href='/style.css'></head>"
        "<body class='dpage'><aside class='side'><a class='logo' href='/dashboard'>Mera<span>Clinic</span></a>"
        "<div class='me'><b>" + safe(doctorName(user[2])) + "</b><small>" + safe(user[4]) + " &middot; " +
        safe(user[5]) + "</small></div>" + links +
        "<form class='inline' method='post' action='/logout'><button class='out'>Logout</button></form></aside>"
        "<main class='content'>" + content + "</main></body></html>");
}

std::string box(const std::string& title, const std::string& inside) {
    return "<div class='box2'><h3>" + title + "</h3>" + inside + "</div>";
}

std::string personRow(const std::string& name, const std::string& details, const std::string& right) {
    unsigned char first = name.empty() ? 'P' : static_cast<unsigned char>(name[0]);
    char initial = (first < 128 && std::isalpha(first)) ? static_cast<char>(std::toupper(first)) : 'P';
    return std::string("<div class='row'><div class='av'>") + initial + "</div><div class='who'><b>" +
           safe(name) + "</b><small>" + details + "</small></div><div class='acts'>" + right + "</div></div>";
}

std::string redButton(const std::string& address, const std::string& id, const std::string& label) {
    return "<form class='inline' method='post' action='" + address + "'>"
           "<input type='hidden' name='id' value='" + id + "'><button class='red'>" + label + "</button></form>";
}

const std::string isFuture = "s.slot_date||' '||s.start_time > strftime('%Y-%m-%d %H:%M','now','localtime')";

// a: id, patient, phone, date, time, mode, reason, status, cancelled_by, future, has prescription
Rows doctorAppointments(const std::string& doctorId, const std::string& condition, const std::string& order) {
    return query("SELECT a.id,u.name||COALESCE(' (for '||(SELECT f.name FROM family_members f WHERE f.id=a.member_id)||')',''),u.phone,s.slot_date,s.start_time,a.mode,a.reason,a.status,a.cancelled_by," +
                 isFuture + ",EXISTS(SELECT 1 FROM prescriptions p WHERE p.appointment_id=a.id)"
                 " FROM appointments a JOIN slots s ON s.id=a.slot_id"
                 " JOIN users u ON u.id=a.patient_id WHERE s.doctor_id=? AND " + condition +
                 " ORDER BY " + order + ";", {doctorId});
}

// Button to write (or edit) the prescription of a completed appointment
std::string rxButton(const std::string& appointmentId, bool exists) {
    return "<a class='btn small" + std::string(exists ? " light" : "") + "' href='/doctor/prescription/" + appointmentId + "'>" +
           (exists ? "Edit Prescription" : "Write Prescription") + "</a>";
}

std::string details(const std::vector<std::string>& a) {
    return safe(a[3]) + ", " + safe(a[4]) + " &middot; " + safe(a[6]) + " &middot; " + safe(a[2]);
}

// Doctor pastes the meeting link (Google Meet, Zoom...) for a video consultation
std::string linkForm(const std::string& id) {
    Rows r = query("SELECT COALESCE(meeting_link,'') FROM appointments WHERE id=?;", {id});
    std::string cur = r.empty() ? "" : r[0][0];
    return "<form class='inline linkform' method='post' action='/appointments/link'>"
           "<input type='hidden' name='id' value='" + id + "'>"
           "<input name='link' maxlength='300' placeholder='Meeting link (https://...)' value='" + safe(cur) + "'>"
           "<button>" + std::string(cur.empty() ? "Save link" : "Update link") + "</button></form> ";
}

std::string scheduleTools(const std::string& doctorId, const crow::request& req);   // defined in more.h
std::string receptionistTip(const std::string& doctorId);                           // defined in desk.h

std::string videoSection(const std::string& doctorId) {
    std::string requests, approved;
    for (auto& a : doctorAppointments(doctorId,
             "a.mode='online' AND a.status='requested' AND " + isFuture, "s.slot_date,s.start_time"))
        requests += personRow(a[1], details(a), "<a class='btn small light' href='/chat/" + a[0] + "'>Chat</a> " +
                                                actionButton("/appointments/accept", a[0], "Accept") +
                                                redButton("/appointments/cancel", a[0], "Reject"));
    if (requests.empty()) requests = "<p class='empty'>No new requests.</p>";
    for (auto& a : doctorAppointments(doctorId,
             "a.mode='online' AND a.status='confirmed'", "s.slot_date,s.start_time"))
        approved += personRow(a[1], details(a), linkForm(a[0]) + "<a class='btn small light' href='/chat/" + a[0] + "'>Chat</a> " +
                                                actionButton("/appointments/complete", a[0], "Completed") +
                                                redButton("/appointments/cancel", a[0], "Cancel"));
    if (!approved.empty()) approved = "<h4>Approved video consultations</h4>" + approved;
    return box("New video requests", requests + approved);
}

// Day-by-day time schedule of clinic visits and free slots
std::string scheduleSection(const std::string& doctorId, const std::string& wanted, const std::string& page) {
    Rows chosen = query("SELECT COALESCE((SELECT ?1 WHERE date(?1)=?1), date('now','localtime'));", {wanted});
    std::string day = chosen.empty() ? "" : chosen[0][0];
    const char* names[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

    std::string tabs = "<div class='days'>";
    Rows week = query(
        "WITH RECURSIVE n(i) AS (SELECT 0 UNION ALL SELECT i+1 FROM n WHERE i<6)"
        " SELECT d, strftime('%w',d), strftime('%d',d),"
        " (SELECT COUNT(*) FROM appointments a JOIN slots s ON s.id=a.slot_id WHERE s.doctor_id=?"
        "  AND s.slot_date=d AND a.mode='clinic' AND a.status IN ('confirmed','completed'))"
        " FROM (SELECT date('now','localtime','+'||i||' day') AS d FROM n);", {doctorId});
    for (auto& w : week) {
        tabs += "<a class='" + std::string(w[0] == day ? "on" : "") + "' href='" + page + "?day=" + w[0] + "'>" +
                names[(w[1].empty() ? 0 : w[1][0] - '0')] + " " + w[2];
        if (w[3] != "0") tabs += " <i>" + w[3] + "</i>";
        tabs += "</a>";
    }
    tabs += "</div><form class='pick' method='get' action='" + page + "'><label>Other date "
            "<input type='date' name='day' value='" + safe(day) + "' required></label><button>Show</button></form>";

    // r: slot id, time, appointment id, patient, phone, reason, status, mode, removed, future, has prescription
    Rows rows = query(
        "SELECT s.id,s.start_time,a.id,u.name||COALESCE(' (for '||(SELECT f.name FROM family_members f WHERE f.id=a.member_id)||')',''),u.phone,a.reason,a.status,a.mode,s.removed," + isFuture +
        ",EXISTS(SELECT 1 FROM prescriptions p WHERE p.appointment_id=a.id)"
        " FROM slots s LEFT JOIN appointments a ON a.slot_id=s.id"
        " AND a.status IN ('requested','confirmed','completed')"
        " LEFT JOIN users u ON u.id=a.patient_id"
        " WHERE s.doctor_id=? AND s.slot_date=? ORDER BY s.start_time;", {doctorId, day});
    std::string lines;
    for (auto& r : rows) {
        std::string kind, inside;
        if (r[2].empty()) {
            if (r[8] == "1" || r[9] != "1") continue;
            kind = "free";
            inside = "<div class='row'><div class='who'><small>Free slot</small></div><div class='acts'>" +
                     redButton("/slots/delete", r[0], "Remove") + "</div></div>";
        } else if (r[7] == "clinic") {
            std::string right;
            if (r[6] == "completed") { kind = "done"; right = "<span class='badge done'>Completed</span>" + rxButton(r[2], r[10] == "1"); }
            else {
                kind = "booked";
                right = "<a class='btn small light' href='/chat/" + r[2] + "'>Chat</a> " +
                        actionButton("/appointments/complete", r[2], "Completed") +
                        redButton("/appointments/cancel", r[2], "Cancel");
            }
            inside = personRow(r[3], safe(r[5]) + " &middot; " + safe(r[4]), right);
        } else continue;   // video consultations are listed in the video section
        lines += "<div class='line'><b>" + safe(r[1]) + "</b><div class='ev " + kind + "'>" + inside + "</div></div>";
    }
    if (lines.empty()) lines = "<p class='empty'>No physical appointments or free slots on " + safe(day) + ".</p>";
    return box("Physical Appointments", tabs + lines);
}

std::string slotSection(const std::string& doctorId, const std::string& limit) {
    std::string html =
        "<form class='add' method='post' action='/slots/add'><input type='date' name='date' required>"
        "<input type='time' name='time' required><button>Add Slot</button></form>";
    Rows slots = query(
        "SELECT s.id,s.slot_date,s.start_time FROM slots s WHERE s.doctor_id=? AND s.removed=0 AND " + isFuture +
        " AND NOT EXISTS (SELECT 1 FROM appointments a WHERE a.slot_id=s.id"
        " AND a.status IN ('requested','confirmed','completed'))"
        " ORDER BY s.slot_date,s.start_time LIMIT " + limit + ";", {doctorId});
    if (slots.empty()) return box("Add time slot", html + "<p class='empty'>No free slots.</p>");
    for (auto& s : slots)
        html += "<form class='inline chip' method='post' action='/slots/delete'>"
                "<input type='hidden' name='id' value='" + s[0] + "'>" + safe(s[1]) + ", " + safe(s[2]) +
                "<button title='Remove slot'>&times;</button></form>";
    return box("Add time slot", html);
}

std::string historySection(const std::string& doctorId, const std::string& title, const std::string& limit) {
    Rows list = doctorAppointments(doctorId,
        "(a.status IN ('completed','cancelled') OR (NOT " + isFuture +
        " AND (a.status='requested' OR (a.status='confirmed' AND a.mode='clinic'))))",
        "s.slot_date DESC,s.start_time DESC LIMIT " + limit);
    std::string html;
    for (auto& a : list) {
        std::string right;
        if (a[7] == "completed") right = "<span class='badge done'>Completed</span>" + rxButton(a[0], a[10] == "1");
        else if (a[7] == "cancelled")
            right = std::string("<span class='badge bad'>") +
                    (a[8] == "patient" ? "Cancelled by patient" : a[8] == "doctor" ? "Cancelled by you" : "Cancelled") +
                    "</span>";
        else if (a[7] == "confirmed") right = actionButton("/appointments/complete", a[0], "Mark Completed");
        else right = "<span class='badge old'>Not answered</span>";
        html += personRow(a[1], safe(a[3]) + ", " + safe(a[4]) + " &middot; " +
                          (a[5] == "online" ? "Video" : "Clinic visit") + " &middot; " + safe(a[6]), right);
    }
    if (html.empty()) html = "<p class='empty'>No history yet.</p>";
    return box(title, html);
}

std::string statBox(const std::string& link, const std::string& number, const std::string& label) {
    return "<a href='" + link + "'><b>" + number + "</b>" + label + "</a>";
}

std::string dayOf(const crow::request& req) {
    const char* day = req.url_params.get("day");
    return day ? day : "";
}

std::vector<std::string> profileOf(const std::string& doctorId) {
    Rows p = query("SELECT fee,experience,clinic_address,timings,qualification,photo FROM users WHERE id=?;", {doctorId});
    return p.empty() ? std::vector<std::string>{"", "", "", "", "", ""} : p[0];
}

std::string initialOf(const std::string& name) {
    unsigned char c = name.empty() ? 'D' : static_cast<unsigned char>(name[0]);
    return std::string(1, (c < 128 && std::isalpha(c)) ? static_cast<char>(std::toupper(c)) : 'D');
}

std::string alertRow(const std::string& colour, const std::string& text, const std::string& link, const std::string& button) {
    return "<div class='alert " + colour + "'><span>" + text + "</span><a href='" + link + "'>" + button + "</a></div>";
}

std::string plural(const std::string& number, const std::string& one, const std::string& many) {
    return "<b>" + number + " " + (number == "1" ? one : many) + "</b>";
}

// The Dashboard is only an overview. The real work is done on the pages in the side menu.
// A short "finish setting up" box on the doctor's home until the profile and time slots exist
std::string setupChecklist(const std::vector<std::string>& user) {
    bool profile = !profileOf(user[0])[0].empty();
    bool slots = !query("SELECT 1 FROM slots s WHERE s.doctor_id=? AND s.removed=0 AND " + isFuture + " LIMIT 1;", {user[0]}).empty();
    bool owner = isOwner(user);
    bool team = !owner || activeDoctorCount() > 1 || !query("SELECT 1 FROM users WHERE role='receptionist' AND employer_id=? AND status='active';", {user[0]}).empty();
    if (profile && slots && team) return "";
    auto item = [](bool done, const std::string& text, const std::string& hint, const std::string& link, const std::string& button) {
        return "<div class='task'><b class='n" + std::string(done ? " done" : "") + "'>" + (done ? "&#10004;" : "&bull;") + "</b><div class='t'><b>" + text + "</b>" +
               (hint.empty() || done ? "" : "<br><small>" + hint + "</small>") + "</div>" + (done ? "" : "<a class='btn small' href='" + link + "'>" + button + "</a>") + "</div>";
    };
    int done = 1 + (profile ? 1 : 0) + (slots ? 1 : 0) + (owner ? (team ? 1 : 0) : 0), total = owner ? 4 : 3;
    return box("Finish setting up <small>(" + std::to_string(done) + " of " + std::to_string(total) + " done)</small>",
        item(true, "Account ready", "", "", "") +
        item(profile, "Add your fee and profile", "Patients see this when they choose a doctor", "/doctor/profile", "Open profile") +
        item(slots, "Make your time slots", "Without slots nobody can book you", "/doctor/slots", "Make slots") +
        (owner ? item(team, "Add doctors and a receptionist (optional)", "Up to 3 doctors and one receptionist", "/clinic", "My Clinic") : ""));
}

crow::response doctorHome(const std::vector<std::string>& user) {
    const std::string id = user[0];
    Rows n = query(
        "SELECT COALESCE(SUM(a.status='requested' AND a.mode='online' AND " + isFuture + "),0),"
        " COALESCE(SUM(a.status IN ('confirmed','completed') AND s.slot_date=date('now','localtime')),0),"
        " COALESCE(SUM(a.status='confirmed' AND " + isFuture + "),0),"
        " COALESCE(SUM(a.status='completed'),0),"
        " COALESCE(SUM(a.status='confirmed' AND NOT " + isFuture + "),0)"
        " FROM appointments a JOIN slots s ON s.id=a.slot_id WHERE s.doctor_id=?;", {id});
    if (n.empty()) n = {{"0", "0", "0", "0", "0"}};

    Rows hour = query("SELECT CAST(strftime('%H','now','localtime') AS INTEGER);");
    int h = hour.empty() ? 9 : std::atoi(hour[0][0].c_str());
    std::string greeting = h < 12 ? "Good morning!" : h < 17 ? "Good afternoon!" : "Good evening!";

    // Next patient: the nearest approved appointment that has not happened yet
    Rows next = doctorAppointments(id, "a.status='confirmed' AND " + isFuture, "s.slot_date,s.start_time LIMIT 1");
    std::string nextBox;
    if (next.empty())
        nextBox = "<div class='box2 next'><div class='av'>-</div><div class='big'><span>NEXT PATIENT</span>"
                  "<b>No upcoming appointment</b><span>New bookings will appear here.</span></div></div>";
    else {
        auto& a = next[0];
        Rows today = query("SELECT date('now','localtime')=?;", {a[3]});
        std::string when = (!today.empty() && today[0][0] == "1" ? "Today" : a[3]) + ", " + a[4];
        unsigned char c = a[1].empty() ? 'P' : static_cast<unsigned char>(a[1][0]);
        char initial = (c < 128 && std::isalpha(c)) ? static_cast<char>(std::toupper(c)) : 'P';
        nextBox = std::string("<div class='box2 next'><div class='av'>") + initial + "</div><div class='big'><span>NEXT PATIENT &middot; " +
                  safe(when) + "</span><b>" + safe(a[1]) + "</b><span>" + (a[5] == "online" ? "Video consultation" : "Clinic visit") +
                  " &middot; " + safe(a[6]) + "</span></div><a class='btn' href='" +
                  std::string(a[5] == "online" ? "/doctor/requests" : "/doctor/appointments?day=" + a[3]) +
                  "'>" + (a[5] == "online" ? "View requests" : "View schedule") + "</a></div>";
    }

    // Alerts: short messages that point to the right page
    std::string alerts;
    if (n[0][0] != "0")
        alerts += alertRow("y", plural(n[0][0], "video request", "video requests") + " waiting for your answer", "/doctor/requests", "Review");
    if (n[0][4] != "0")
        alerts += alertRow("b", plural(n[0][4], "appointment", "appointments") + " not marked completed yet", "/doctor/history", "Check");
    Rows noRx = query("SELECT COUNT(*) FROM appointments a JOIN slots s ON s.id=a.slot_id"
                      " WHERE s.doctor_id=? AND a.status='completed'"
                      " AND NOT EXISTS (SELECT 1 FROM prescriptions p WHERE p.appointment_id=a.id);", {id});
    if (!noRx.empty() && noRx[0][0] != "0")
        alerts += alertRow("b", plural(noRx[0][0], "completed check-up has", "completed check-ups have") + " no prescription yet", "/doctor/history", "Write");
    Rows free = query(
        "SELECT COUNT(*) FROM slots s WHERE s.doctor_id=? AND s.removed=0 AND " + isFuture +
        " AND s.slot_date <= date('now','localtime','+7 day')"
        " AND NOT EXISTS (SELECT 1 FROM appointments a WHERE a.slot_id=s.id"
        " AND a.status IN ('requested','confirmed','completed'));", {id});
    if (free.empty() || free[0][0] == "0")
        alerts += alertRow("g", "You have <b>no free slots</b> in the next 7 days, so patients cannot book you", "/doctor/slots", "Add slots");
    if (profileOf(id)[0].empty())
        alerts += alertRow("b", "Add your <b>fee, address and timings</b> so patients know more about you", "/doctor/profile", "Edit profile");
    if (alerts.empty()) alerts = "<p class='empty'>All caught up. Nothing needs your attention.</p>";

    // This week: appointments per day, today and the next 6 days
    Rows week = query(
        "WITH RECURSIVE n(i) AS (SELECT 0 UNION ALL SELECT i+1 FROM n WHERE i<6)"
        " SELECT d, strftime('%w',d), (SELECT COUNT(*) FROM appointments a JOIN slots s ON s.id=a.slot_id"
        " WHERE s.doctor_id=? AND s.slot_date=d AND a.status IN ('requested','confirmed','completed'))"
        " FROM (SELECT date('now','localtime','+'||i||' day') AS d FROM n);", {id});
    const char* names[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    int most = 1;
    for (auto& w : week) most = std::max(most, std::atoi(w[2].c_str()));
    std::string chart;
    for (size_t i = 0; i < week.size(); i++) {
        int count = std::atoi(week[i][2].c_str());
        chart += "<div class='col" + std::string(i == 0 ? " today" : "") + "'><b>" + week[i][2] + "</b><i style='height:" +
                 std::to_string(count * 130 / most) + "px'></i><small>" +
                 names[week[i][1].empty() ? 0 : week[i][1][0] - '0'] + (i == 0 ? " (today)" : "") + "</small></div>";
    }

    return doctorPage(user, "/dashboard",
        "<div class='greet'><div><h1>" + greeting.substr(0, greeting.size() - 1) + ", " + safe(doctorName(user[2])) + " &#128075;</h1>"
        "<p>" + (clinicName().empty() ? std::string() : safe(clinicName()) + " &middot; ") + std::string("You have <b>") + n[0][1] + "</b> patient" + (n[0][1] == "1" ? "" : "s") + " today</p></div>"
        "<div class='idc'>Your Doctor ID<b>" + safe(user[4]) + "</b>" + safe(user[5]) + "</div></div>" + setupChecklist(user) +
        "<div class='stats'>" +
        statBox("/doctor/requests", n[0][0], "New requests") +
        statBox("/doctor/appointments", n[0][1], "Today's patients") +
        statBox("/doctor/appointments", n[0][2], "Upcoming") +
        statBox("/doctor/history", n[0][3], "Completed") + "</div>" + nextBox +
        "<div class='two'>" + box("Needs your attention", alerts) +
        box("Quick actions", "<div class='quick'><a href='/doctor/slots'>+ Add Slot</a><a href='/doctor/profile'>Edit Profile</a>"
                             "<a href='/doctor/requests'>Requests</a><a href='/doctor/history'>History</a></div>") + "</div>" +
        box("This week at a glance <small>(appointments per day)</small>", "<div class='chart'>" + chart + "</div>"));
}

// What patients see about a doctor
std::string profileLines(const std::string& doctorId) {
    auto p = profileOf(doctorId);
    std::string html;
    if (!p[4].empty()) html += "<p>Qualification: " + safe(p[4]) + "</p>";
    if (!p[0].empty()) html += "<p>Fee: Rs. " + safe(p[0]) + "</p>";
    if (!p[1].empty()) html += "<p>Experience: " + safe(p[1]) + " years</p>";
    if (!p[2].empty()) html += "<p>Clinic: " + safe(p[2]) + "</p>";
    if (!p[3].empty()) html += "<p>Timings: " + safe(p[3]) + "</p>";
    return html;
}

void addDoctorRoutes(crow::SimpleApp& app) {
// Every page below is only for a logged-in doctor
#define DOCTOR_ONLY                                      \
    auto user = currentUser(req);                        \
    if (user.empty()) return redirect("/login");         \
    if (user[1] != "doctor") return redirect("/dashboard");

    CROW_ROUTE(app, "/doctor/requests")([](const crow::request& req) {
        DOCTOR_ONLY
        return doctorPage(user, "/doctor/requests", "<h1>Requests</h1>" + videoSection(user[0]));
    });

    CROW_ROUTE(app, "/doctor/appointments")([](const crow::request& req) {
        DOCTOR_ONLY
        return doctorPage(user, "/doctor/appointments",
                          "<h1>Appointments</h1>" + scheduleSection(user[0], dayOf(req), "/doctor/appointments"));
    });

    CROW_ROUTE(app, "/doctor/slots")([](const crow::request& req) {
        DOCTOR_ONLY
        return doctorPage(user, "/doctor/slots", "<h1>My Time Slots</h1>" + scheduleTools(user[0], req) + slotSection(user[0], "500"));
    });

    CROW_ROUTE(app, "/doctor/history")([](const crow::request& req) {
        DOCTOR_ONLY
        return doctorPage(user, "/doctor/history",
                          "<h1>Patient History</h1>" + historySection(user[0], "All previous appointments", "500"));
    });

    CROW_ROUTE(app, "/doctor/profile")([](const crow::request& req) {
        DOCTOR_ONLY
        auto p = profileOf(user[0]);
        std::string note = req.url_params.get("saved") ? "<p class='saved'>Profile saved.</p>" : "";
        return doctorPage(user, "/doctor/profile", "<h1>My Profile</h1>" + note + box("Patients see these details",
            "<form class='profile' method='post' action='/doctor/profile'>"
            "<div class='photobox'><img id='photoPrev' alt='' src='" + (p[5].empty() ? "" : "/photo/" + user[0] + "?v=" + safe(p[5])) + "'" +
            (p[5].empty() ? " style='display:none'" : "") + ">"
            "<label>Profile picture (JPG or PNG)<input type='file' id='photoPick' accept='image/*'></label></div>"
            "<input type='hidden' name='photo_data' id='photoData'>"
            "<label>Qualification<input name='qualification' maxlength='100' placeholder='MBBS, FCPS (ENT)' value='" + safe(p[4]) + "'></label>"
            "<label>Consultation fee (Rs.)<input type='number' name='fee' min='0' max='1000000' value='" + safe(p[0]) + "'></label>"
            "<label>Experience (years)<input type='number' name='experience' min='0' max='70' value='" + safe(p[1]) + "'></label>"
            "<label>Clinic address<input name='address' maxlength='200' value='" + safe(p[2]) + "'></label>"
            "<label>Clinic timings<input name='timings' maxlength='100' placeholder='Mon to Sat, 5 pm to 9 pm' value='" + safe(p[3]) + "'></label>"
            "<button>Save Profile</button></form>"
            "<script>"
            "const pick=document.getElementById('photoPick'),hid=document.getElementById('photoData'),prev=document.getElementById('photoPrev');"
            "pick.addEventListener('change',()=>{const f=pick.files[0];if(!f)return;const img=new Image(),url=URL.createObjectURL(f);"
            "img.onload=()=>{const s=Math.min(img.width,img.height),c=document.createElement('canvas');c.width=c.height=300;"
            "const x=c.getContext('2d');x.fillStyle='#fff';x.fillRect(0,0,300,300);"
            "x.drawImage(img,(img.width-s)/2,(img.height-s)/2,s,s,0,0,300,300);"
            "const d=c.toDataURL('image/jpeg',0.85);hid.value=d.split(',')[1];prev.src=d;prev.style.display='block';URL.revokeObjectURL(url)};"
            "img.onerror=()=>{alert('Please choose a JPG or PNG picture.');pick.value=''};img.src=url;});"
            "</script>"));
    });

    CROW_ROUTE(app, "/doctor/profile").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        DOCTOR_ONLY
        std::string fee = field(req, "fee"), years = field(req, "experience"),
                    address = field(req, "address"), timings = field(req, "timings"),
                    qualification = field(req, "qualification"), photo = field(req, "photo_data");
        auto digits = [](const std::string& t) { return t.find_first_not_of("0123456789") == std::string::npos; };
        if (!digits(fee) || fee.size() > 7 || !digits(years) || years.size() > 2 ||
            address.size() > 200 || timings.size() > 100 || qualification.size() > 100)
            return message(400, "Not saved", "Please check the profile details.");
        if (!photo.empty() && !saveDoctorPhoto(user[0], photo))
            return message(400, "Picture not saved", "Please choose a smaller JPG or PNG picture.");
        query("UPDATE users SET fee=?,experience=?,clinic_address=?,timings=?,qualification=? WHERE id=?;",
              {fee, years, address, timings, qualification, user[0]});
        return redirect("/doctor/profile?saved=1");
    });
    // Form to write or edit the prescription of one completed appointment
    CROW_ROUTE(app, "/doctor/prescription/<int>")([](const crow::request& req, int id) {
        DOCTOR_ONLY
        Rows a = query("SELECT u.name,s.slot_date,s.start_time,a.mode,a.reason FROM appointments a"
                       " JOIN slots s ON s.id=a.slot_id JOIN users u ON u.id=a.patient_id"
                       " WHERE a.id=? AND s.doctor_id=? AND a.status='completed';", {std::to_string(id), user[0]});
        if (a.empty()) return message(404, "Not found", "Prescriptions can only be written for your completed appointments.");
        Rows old = query("SELECT diagnosis,medicines,advice,follow_up FROM prescriptions WHERE appointment_id=?;", {std::to_string(id)});
        std::vector<std::string> p = old.empty() ? std::vector<std::string>{"", "", "", ""} : old[0];
        std::string note = req.url_params.get("saved") ? "<p class='saved'>Prescription saved. The patient can now see it.</p>" : "";
        return doctorPage(user, "/doctor/history", "<h1>Prescription</h1>" + note +
            box(safe(a[0][0]) + " &middot; " + safe(a[0][1]) + ", " + safe(a[0][2]) + " &middot; " + safe(a[0][4]),
            "<form class='profile rx' method='post' action='/doctor/prescription/" + std::to_string(id) + "'>" +
            templateSelect(user[0]) +
            "<label>Diagnosis<input name='diagnosis' maxlength='300' value='" + safe(p[0]) + "'></label>"
            "<label>Medicines (one on each line, with dose and days)"
            "<textarea name='medicines' rows='7' maxlength='2000' required placeholder='Tab. Paracetamol 500 mg, 3 times a day, 3 days'>" + safe(p[1]) + "</textarea></label>"
            "<label>Advice<textarea name='advice' rows='4' maxlength='1000' placeholder='Rest, drink plenty of water'>" + safe(p[2]) + "</textarea></label>"
            "<label>Follow-up<input name='follow_up' maxlength='100' placeholder='Visit again after 1 week' value='" + safe(p[3]) + "'></label>" +
            templateSave() + "<button>Save Prescription</button></form>" + templateList(user[0])
            + (old.empty() ? "" : "<p><a class='btn small light' href='/prescription/" + std::to_string(id) + "'>View printable copy</a></p>")));
    });

    CROW_ROUTE(app, "/doctor/prescription/<int>").methods(crow::HTTPMethod::Post)([](const crow::request& req, int id) {
        DOCTOR_ONLY
        std::string diagnosis = field(req, "diagnosis"), medicines = field(req, "medicines"),
                    advice = field(req, "advice"), followUp = field(req, "follow_up");
        if (medicines.find_first_not_of(" \t\r\n") == std::string::npos || diagnosis.size() > 300 ||
            medicines.size() > 2000 || advice.size() > 1000 || followUp.size() > 100)
            return message(400, "Not saved", "Please write the medicines and keep each part short.");
        Rows saved = query(
            "INSERT INTO prescriptions (appointment_id,diagnosis,medicines,advice,follow_up)"
            " SELECT a.id,?2,?3,?4,?5 FROM appointments a JOIN slots s ON s.id=a.slot_id"
            " WHERE a.id=?1 AND s.doctor_id=?6 AND a.status='completed'"
            " ON CONFLICT(appointment_id) DO UPDATE SET diagnosis=excluded.diagnosis, medicines=excluded.medicines,"
            " advice=excluded.advice, follow_up=excluded.follow_up RETURNING id;",
            {std::to_string(id), diagnosis, medicines, advice, followUp, user[0]});
        if (saved.empty()) return message(404, "Not found", "Prescriptions can only be written for your completed appointments.");
        if (field(req, "save_template") == "1" && !field(req, "template_name").empty() && field(req, "template_name").size() <= 60)
            query("INSERT INTO rx_templates (doctor_id,name,diagnosis,medicines,advice,follow_up)"
                  " SELECT ?1,?2,?3,?4,?5,?6 WHERE (SELECT COUNT(*) FROM rx_templates WHERE doctor_id=?1) < 30;",
                  {user[0], field(req, "template_name"), diagnosis, medicines, advice, followUp});
        auto info = apptInfo(std::to_string(id));
        if (!info.empty()) notify(info[0], doctorName(info[3]) + " wrote your prescription.", "/prescription/" + std::to_string(id));
        return redirect("/doctor/prescription/" + std::to_string(id) + "?saved=1");
    });

    // The prescription itself: seen by the patient and by the doctor who wrote it
    CROW_ROUTE(app, "/prescription/<int>")([](const crow::request& req, int id) {
        auto user = currentUser(req);
        if (user.empty()) return redirect("/login");
        Rows r = query(
            "SELECT p.diagnosis,p.medicines,p.advice,p.follow_up,d.name,d.specialization,d.doctor_code,"
            " COALESCE((SELECT f.name FROM family_members f WHERE f.id=a.member_id),pt.name),s.slot_date,s.start_time,a.mode,d.fee,d.clinic_address"
            " FROM prescriptions p JOIN appointments a ON a.id=p.appointment_id JOIN slots s ON s.id=a.slot_id"
            " JOIN users d ON d.id=s.doctor_id JOIN users pt ON pt.id=a.patient_id"
            " WHERE a.id=?1 AND ((?3='patient' AND a.patient_id=?2) OR (?3='doctor' AND s.doctor_id=?2));",
            {std::to_string(id), user[0], user[1]});
        if (r.empty()) return message(404, "Not found", "This prescription was not found.");
        auto& p = r[0];
        std::string sheet =
            "<div class='rxsheet'><div class='rxhead'><div><h2>" + safe(doctorName(p[4])) + "</h2><p>" + safe(p[5]) +
            " &middot; ID: " + safe(p[6]) + "</p>" + (p[12].empty() ? "" : "<p>" + safe(p[12]) + "</p>") +
            "</div><div class='rxlogo'>Mera <span>Clinic</span></div></div>"
            "<div class='rxinfo'><span><b>Patient:</b> " + safe(p[7]) + "</span><span><b>Date:</b> " + safe(p[8]) +
            "</span><span><b>Visit:</b> " + (p[10] == "online" ? "Video consultation" : "Clinic visit") + "</span></div>" +
            (p[0].empty() ? "" : "<h4>Diagnosis</h4><p class='pre'>" + safe(p[0]) + "</p>") +
            "<h4>Medicines</h4><p class='pre'>" + safe(p[1]) + "</p>" +
            (p[2].empty() ? "" : "<h4>Advice</h4><p class='pre'>" + safe(p[2]) + "</p>") +
            (p[3].empty() ? "" : "<h4>Follow-up</h4><p class='pre'>" + safe(p[3]) + "</p>") +
            "<p class='rxfoot'>Student project. Take medicines only as your doctor advised.</p></div>"
            "<p class='noprint'><button onclick='window.print()'>Print</button></p>";
        std::string back = user[1] == "patient" ? "/my-appointments" : "/doctor/history";
        std::string content = backPill(back, user[1] == "patient" ? "My Appointments" : "Patient History", true) + sheet +
                              (user[1] == "patient" ? remindForm(std::to_string(id)) : std::string());
        if (user[1] == "doctor") return doctorPage(user, "/doctor/history", content);
        return sitePage(user, content);
    });
#undef DOCTOR_ONLY
}
