// Availability and appointments for Mera Clinic
// (included by main.cpp after query(), safe(), message(), redirect() and currentUser())
#pragma once
#include "core2.h"

void createAppointmentTables() {
    query("CREATE TABLE IF NOT EXISTS slots ("
          " id INTEGER PRIMARY KEY AUTOINCREMENT,"
          " doctor_id INTEGER NOT NULL,"
          " slot_date TEXT NOT NULL,"
          " start_time TEXT NOT NULL,"
          " UNIQUE(doctor_id, slot_date, start_time));");
    query("CREATE TABLE IF NOT EXISTS appointments ("
          " id INTEGER PRIMARY KEY AUTOINCREMENT,"
          " patient_id INTEGER NOT NULL,"
          " slot_id INTEGER NOT NULL,"
          " mode TEXT NOT NULL,"
          " reason TEXT NOT NULL,"
          " status TEXT NOT NULL);");
    // One slot can have only one active appointment (no double booking)
    query("CREATE UNIQUE INDEX IF NOT EXISTS one_booking_per_slot ON appointments(slot_id)"
          " WHERE status IN ('requested','confirmed','completed');");
    // Remembers who cancelled. On later runs the column already exists, so nothing changes.
    query("ALTER TABLE appointments ADD COLUMN cancelled_by TEXT;");
    // A removed slot that has history is hidden instead of deleted
    query("ALTER TABLE slots ADD COLUMN removed INTEGER NOT NULL DEFAULT 0;");
    // One rating (1 to 5 stars and a short comment) for each completed appointment
    query("CREATE TABLE IF NOT EXISTS ratings ("
          " id INTEGER PRIMARY KEY AUTOINCREMENT,"
          " appointment_id INTEGER NOT NULL UNIQUE,"
          " doctor_id INTEGER NOT NULL,"
          " patient_id INTEGER NOT NULL,"
          " stars INTEGER NOT NULL CHECK (stars BETWEEN 1 AND 5),"
          " comment TEXT NOT NULL DEFAULT '',"
          " created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')));");
    // One prescription for each completed appointment
    query("CREATE TABLE IF NOT EXISTS prescriptions ("
          " id INTEGER PRIMARY KEY AUTOINCREMENT,"
          " appointment_id INTEGER NOT NULL UNIQUE,"
          " diagnosis TEXT NOT NULL DEFAULT '',"
          " medicines TEXT NOT NULL DEFAULT '',"
          " advice TEXT NOT NULL DEFAULT '',"
          " follow_up TEXT NOT NULL DEFAULT '',"
          " created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')));");
}

// A small form that is only a button
std::string actionButton(const std::string& address, const std::string& id, const std::string& label) {
    return "<form class='inline' method='post' action='" + address + "'>"
           "<input type='hidden' name='id' value='" + id + "'><button>" + label + "</button></form> ";
}

// Free future time slots of one doctor. Patients get a Book button.
std::string doctorSlots(const std::string& doctorId, const std::string& chosenMode, bool canBook, const std::string& patientId = "") {
    std::string forSelect;
    if (canBook && !patientId.empty() && !query("SELECT 1 FROM family_members WHERE owner_id=? AND removed=0;", {patientId}).empty())
        forSelect = "<select name='member' title='Who is the visit for?'>" + memberOptions(patientId) + "</select> ";
    Rows slots = query(
        "SELECT id,slot_date,start_time FROM slots s WHERE doctor_id=? AND removed=0"
        " AND slot_date||' '||start_time > strftime('%Y-%m-%d %H:%M','now','localtime')"
        " AND NOT EXISTS (SELECT 1 FROM appointments a WHERE a.slot_id=s.id"
        " AND a.status IN ('requested','confirmed','completed'))"
        " ORDER BY slot_date,start_time;", {doctorId});
    std::string html = "<h3 class='gap'>Available time slots</h3>";
    if (slots.empty()) return html + "<p>This doctor has no free time slot at the moment.</p>";
    html += "<table><tr><th>Date</th><th>Time</th><th>Book</th></tr>";
    for (auto& s : slots) {
        html += "<tr><td>" + safe(s[1]) + "</td><td>" + safe(s[2]) + "</td><td>";
        if (canBook)
            html += "<form class='inline' method='post' action='/appointments/book'>"
                    "<input type='hidden' name='slot' value='" + s[0] + "'>"
                    "<select name='mode'><option value='clinic'>Clinic visit</option>"
                    "<option value='online'" + std::string(chosenMode == "online" ? " selected" : "") +
                    ">Video consultation</option></select> " + forSelect +
                    "<input name='reason' placeholder='Reason' maxlength='200' required> "
                    "<button>Book Appointment</button></form>";
        else
            html += "<a href='/login'>Login as a patient to book</a>";
        html += "</td></tr>";
    }
    return html + "</table>";
}

// One table of the patient's appointments (upcoming or previous)
std::string appointmentTable(const Rows& list, const std::string& emptyText) {
    if (list.empty()) return "<p>" + emptyText + "</p>";
    std::string html = "<table><tr><th>Doctor</th><th>Specialization</th><th>Date</th><th>Time</th>"
                       "<th>Type</th><th>Reason</th><th>Status</th><th>Payment</th><th>Action</th></tr>";
    for (auto& a : list) {
        // a: id, doctor, specialization, date, time, mode, reason, status, cancelled_by, upcoming, can cancel, has prescription, stars
        std::string status = a[7], text, colour;
        bool upcoming = a[9] == "1";
        if (status == "completed") { text = "Check-up completed"; colour = "done"; }
        else if (status == "cancelled") {
            colour = "bad";
            text = a[8] == "doctor" ? "Cancelled by doctor" : a[8] == "patient" ? "Cancelled by you" : "Cancelled";
        }
        else if (!upcoming) { text = status == "requested" ? "Not answered by doctor" : "Time passed"; colour = "old"; }
        else if (status == "requested") { text = "Waiting for doctor's approval"; colour = "wait"; }
        else { text = a[5] == "online" ? "Approved by doctor" : "Confirmed"; colour = "good"; }

        html += "<tr>";
        for (int i = 1; i <= 4; i++) html += "<td>" + safe(a[i]) + "</td>";
        html += std::string("<td>") + (a[5] == "online" ? "Video consultation" : "Clinic visit") + "</td>"
                "<td>" + safe(a[6]) + (a[16].empty() ? "" : "<br><small>For: " + safe(a[16]) + "</small>") + "</td>"
                "<td><span class='badge " + colour + "'>" + text + "</span></td>";
        // Payment column (demo payment)
        int amount = feeAmount(a[13]);
        html += "<td>";
        if (a[14] == "paid") html += "<span class='badge good'>Paid Rs. " + std::to_string(amount) + "</span> <a href='/receipt/" + a[0] + "'>Receipt</a>";
        else if (a[14] == "refunded") html += "<span class='badge old'>Refunded</span> <a href='/receipt/" + a[0] + "'>Receipt</a>";
        else if (amount > 0 && upcoming) html += "<a class='btn small' href='/pay/" + a[0] + "'>Pay Rs. " + std::to_string(amount) + "</a>";
        else html += "-";
        html += "</td><td><div class='acts2'>";
        if (upcoming && a[10] == "1") {
            html += "<a class='btn small light' href='/reschedule/" + a[0] + "'>Reschedule</a>" +
                    actionButton("/appointments/cancel", a[0], "Cancel");
        }
        if (upcoming && a[5] == "online" && status == "confirmed" && !a[15].empty())
            html += "<a class='btn small' target='_blank' rel='noopener' href='" + safe(a[15]) + "'>Join video call</a>";
        if (status != "cancelled") html += "<a class='btn small light' href='/chat/" + a[0] + "'>Chat</a>";
        if (status == "completed") {
            if (a[11] == "1") html += "<a class='btn small' href='/prescription/" + a[0] + "'>View Prescription</a> ";
            html += a[12].empty() ? "<a class='btn small light' href='/rate/" + a[0] + "'>Rate Doctor</a>"
                                  : "<span class='badge done'>You rated " + a[12] + " &#9733;</span> <a href='/rate/" + a[0] + "'>change</a>";
        }
        html += "</div>";
        html += "</td></tr>";
    }
    return html + "</table>";
}

// Everything the patient has booked, now and in the past
std::string patientAppointments(const std::string& patientId) {
    const std::string future = "s.slot_date||' '||s.start_time > strftime('%Y-%m-%d %H:%M','now','localtime')";
    const std::string upcoming = "(" + future + " AND a.status IN ('requested','confirmed'))";
    const std::string select =
        "SELECT a.id,u.name,u.specialization,s.slot_date,s.start_time,a.mode,a.reason,a.status,a.cancelled_by,"
        + upcoming + ","
        " s.slot_date||' '||s.start_time > strftime('%Y-%m-%d %H:%M','now','localtime','+2 hours'),"
        " EXISTS(SELECT 1 FROM prescriptions p WHERE p.appointment_id=a.id),"
        " (SELECT stars FROM ratings r WHERE r.appointment_id=a.id),"
        " COALESCE(u.fee,''), COALESCE((SELECT status FROM payments p WHERE p.appointment_id=a.id),''),"
        " COALESCE(a.meeting_link,''),"
        " COALESCE((SELECT f.name FROM family_members f WHERE f.id=a.member_id),'')"
        " FROM appointments a JOIN slots s ON s.id=a.slot_id JOIN users u ON u.id=s.doctor_id"
        " WHERE a.patient_id=? AND ";
    Rows next = query(select + upcoming + " ORDER BY s.slot_date,s.start_time;", {patientId});
    Rows past = query(select + "NOT " + upcoming + " ORDER BY s.slot_date DESC,s.start_time DESC;", {patientId});
    return "<h3 class='gap'>Upcoming appointments</h3>" +
           appointmentTable(next, "You have no upcoming appointments.") +
           "<h3 class='gap'>Previous and cancelled appointments</h3>" +
           appointmentTable(past, "No previous appointments yet.");
}

std::string field(const crow::request& req, const char* key) {
    auto form = req.get_body_params();
    const char* value = form.get(key);
    return value ? value : "";
}

// After a button is pressed, the doctor stays on the same page
std::string backPage(const crow::request& req) {
    std::string from = req.get_header_value("Referer");
    size_t host = from.find("//");
    size_t path = host == std::string::npos ? host : from.find('/', host + 2);
    if (path != std::string::npos) {
        std::string page = from.substr(path);
        if (page.rfind("/doctor/", 0) == 0 || page.rfind("/desk", 0) == 0 || page.rfind("/dashboard", 0) == 0) return page;
    }
    return "/dashboard";
}

void addAppointmentRoutes(crow::SimpleApp& app) {
    CROW_ROUTE(app, "/slots/add").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto user = currentUser(req);
        std::string docId = staffDoctor(user);
        if (docId.empty()) return message(403, "Not allowed", "Doctors and their receptionist only.");
        // Adding a time that was removed earlier brings that slot back
        if (!query(
            "UPDATE slots SET removed=0 WHERE doctor_id=?1 AND slot_date=?2 AND start_time=?3 AND removed=1"
            " AND ?2||' '||?3 > strftime('%Y-%m-%d %H:%M','now','localtime')"
            " AND NOT EXISTS (SELECT 1 FROM slots WHERE doctor_id=?1 AND removed=0 AND"
            " abs(strftime('%s', slot_date||' '||start_time) - strftime('%s', ?2||' '||?3)) < 900)"
            " AND NOT EXISTS (SELECT 1 FROM leave_days WHERE doctor_id=?1 AND day=?2)"
            " RETURNING id;", {docId, field(req, "date"), field(req, "time")}).empty())
            return redirect(backPage(req));
        // The slot must be a real future time and must not overlap another slot
        Rows saved = query(
            "INSERT INTO slots (doctor_id,slot_date,start_time) SELECT ?1,?2,?3"
            " WHERE strftime('%Y-%m-%d %H:%M', ?2||' '||?3) = ?2||' '||?3"
            " AND ?2||' '||?3 > strftime('%Y-%m-%d %H:%M','now','localtime')"
            " AND NOT EXISTS (SELECT 1 FROM slots WHERE doctor_id=?1 AND removed=0 AND"
            " abs(strftime('%s', slot_date||' '||start_time) - strftime('%s', ?2||' '||?3)) < 900)"
            " AND NOT EXISTS (SELECT 1 FROM leave_days WHERE doctor_id=?1 AND day=?2)"
            " RETURNING id;", {docId, field(req, "date"), field(req, "time")});
        if (saved.empty())
            return message(400, "Slot not added", "Choose a future time that does not overlap another slot and is not one of your days off.");
        return redirect(backPage(req));
    });

    CROW_ROUTE(app, "/slots/delete").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto user = currentUser(req);
        std::string docId = staffDoctor(user);
        if (docId.empty()) return message(403, "Not allowed", "Doctors and their receptionist only.");
        // A booked slot cannot be removed. A slot with old history is hidden, others are deleted.
        query("UPDATE slots SET removed=1 WHERE id=? AND doctor_id=?"
              " AND id IN (SELECT slot_id FROM appointments)"
              " AND id NOT IN (SELECT slot_id FROM appointments WHERE status IN ('requested','confirmed','completed'));",
              {field(req, "id"), docId});
        query("DELETE FROM slots WHERE id=? AND doctor_id=?"
              " AND id NOT IN (SELECT slot_id FROM appointments);", {field(req, "id"), docId});
        return redirect(backPage(req));
    });

    CROW_ROUTE(app, "/appointments/book").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto user = currentUser(req);
        if (user.empty() || user[1] != "patient") return message(403, "Not allowed", "Patients only.");
        std::string mode = field(req, "mode"), reason = field(req, "reason"), member = field(req, "member");
        if (member.empty()) member = "0";
        if (member != "0" && query("SELECT 1 FROM family_members WHERE id=? AND owner_id=? AND removed=0;", {member, user[0]}).empty())
            return message(400, "Error", "Please choose a family member from your list.");
        if ((mode != "clinic" && mode != "online") || reason.empty() || reason.size() > 200)
            return message(400, "Error", "Choose a visit type and enter a short reason.");
        // Online requests wait for the doctor; clinic visits are confirmed at once
        std::string status = (mode == "online") ? "requested" : "confirmed";
        Rows saved = query(
            "INSERT INTO appointments (patient_id,slot_id,mode,reason,status,member_id)"
            " SELECT ?1,s.id,?2,?3,?4,?6 FROM slots s JOIN users u ON u.id=s.doctor_id"
            " WHERE s.id=?5 AND s.removed=0 AND u.status='active'"
            " AND s.slot_date||' '||s.start_time > strftime('%Y-%m-%d %H:%M','now','localtime')"
            " RETURNING id;", {user[0], mode, reason, status, field(req, "slot"), member});
        if (saved.empty()) return message(409, "Slot taken", "Please choose another slot.");
        auto info = apptInfo(saved[0][0]);
        if (!info.empty()) {
            notify(user[0], std::string(mode == "online" ? "Video request sent to " : "Clinic visit booked with ") +
                   doctorName(info[3]) + " for " + info[4] + " at " + info[5] + ".", "/my-appointments");
            notify(info[2], (mode == "online" ? "New video request from " : "New clinic booking from ") + info[1] +
                   " for " + info[4] + " at " + info[5] + ".", mode == "online" ? "/doctor/requests" : "/doctor/appointments");
        }
        logActivity(user[2], "Booked appointment #" + saved[0][0]);
        return redirect("/my-appointments?done=1");
    });

    CROW_ROUTE(app, "/appointments/cancel").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto user = currentUser(req);
        if (user.empty()) return redirect("/login");
        std::string actor = user[1] == "patient" || user[1] == "doctor" ? user[0] : staffDoctor(user);   // patient id, doctor id, or the receptionist's doctor
        if (actor.empty()) return message(403, "Not allowed", "You cannot cancel appointments.");
        std::string by = user[1] == "patient" ? "patient" : "doctor";
        std::string sql = "UPDATE appointments SET status='cancelled', cancelled_by='" + by + "' WHERE id=?1"
                          " AND status IN ('requested','confirmed') AND ";
        if (user[1] == "patient")   // patients: own appointment, at least 2 hours before
            sql += "patient_id=?2 AND slot_id IN (SELECT id FROM slots WHERE slot_date||' '||start_time"
                   " > strftime('%Y-%m-%d %H:%M','now','localtime','+2 hours'))";
        else                        // doctors: appointments in their own slots
            sql += "slot_id IN (SELECT id FROM slots WHERE doctor_id=?2)";
        if (query(sql + " RETURNING id;", {field(req, "id"), actor}).empty())
            return message(400, "Not cancelled", "This appointment cannot be cancelled now.");
        refundIfPaid(field(req, "id"));
        auto info = apptInfo(field(req, "id"));
        if (!info.empty()) {
            if (user[1] == "patient")
                notify(info[2], info[1] + " cancelled the appointment on " + info[4] + " at " + info[5] + ".", "/doctor/history");
            else
                notify(info[0], doctorName(info[3]) + " cancelled your appointment on " + info[4] + " at " + info[5] + ".", "/my-appointments");
        }
        logActivity(user[2], "Cancelled appointment #" + field(req, "id"));
        return redirect(user[1] == "patient" ? std::string("/my-appointments") : backPage(req));
    });

    CROW_ROUTE(app, "/appointments/accept").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto user = currentUser(req);
        std::string docId = staffDoctor(user);
        if (docId.empty()) return message(403, "Not allowed", "Doctors and their receptionist only.");
        Rows ok = query("UPDATE appointments SET status='confirmed' WHERE id=? AND status='requested'"
              " AND slot_id IN (SELECT id FROM slots WHERE doctor_id=?) RETURNING id;", {field(req, "id"), docId});
        auto info = ok.empty() ? std::vector<std::string>{} : apptInfo(field(req, "id"));
        if (!info.empty()) notify(info[0], doctorName(info[3]) + " approved your video request for " + info[4] +
                                  " at " + info[5] + ".", "/my-appointments");
        return redirect(backPage(req));
    });

    CROW_ROUTE(app, "/appointments/complete").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto user = currentUser(req);
        if (user.empty() || user[1] != "doctor") return message(403, "Not allowed", "Doctors only.");
        Rows ok = query("UPDATE appointments SET status='completed' WHERE id=? AND status='confirmed'"
              " AND slot_id IN (SELECT id FROM slots WHERE doctor_id=?) RETURNING id;", {field(req, "id"), user[0]});
        auto info = ok.empty() ? std::vector<std::string>{} : apptInfo(field(req, "id"));
        if (!info.empty()) notify(info[0], "Your check-up with " + doctorName(info[3]) +
                                  " is completed. You can now rate the doctor.", "/my-appointments");
        return redirect(backPage(req));
    });
}
