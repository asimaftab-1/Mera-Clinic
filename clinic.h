// clinic.h - the one clinic of this website: registering it, its owner, the doctors the owner adds,
// and the receptionist's doctor tabs.   (included by main.cpp after desk.h)
#pragma once
#include <set>

// ---------- Pages of the registration ----------
crow::response clinicReadyPage(const std::string& name) {
    std::string html =
        "<!DOCTYPE html><html lang='en'><head><meta charset='UTF-8'><meta name='viewport' content='width=device-width, initial-scale=1'>"
        "<title>Your clinic is ready - Mera Clinic</title><link rel='stylesheet' href='/style.css'></head>"
        "<body class='okbody'><main class='okcard'><a class='oklogo' href='/'>Mera<span>Clinic</span></a>"
        "<div class='oktick'><svg viewBox='0 0 52 52'><path d='M14 27l8 8 16-17'/></svg></div>"
        "<h1>" + safe(name) + " is ready!</h1><p class='oksub'>Thank you for joining. Finish setting up your team:</p>"
        "<div class='okwait' style='text-align:left'><div>&#10004; Clinic registered</div><div>&#10004; You are the owner and Doctor 1</div>"
        "<div>&#9744; Add more doctors (optional, up to " + std::to_string(MAX_DOCTORS) + " in total)</div>"
        "<div>&#9744; Add your receptionist (optional)</div><div>&#9744; Add your fee, timings and time slots</div></div>"
        "<div class='okbtns'><a class='okbtn' href='/login'>Log in to my clinic</a><a class='okbtn o' href='/'>Back to Home</a></div></main></body></html>";
    crow::response res(200, addSiteScript(html));
    res.set_header("Content-Type", "text/html; charset=utf-8");
    res.set_header("Cache-Control", "no-store");
    return res;
}

// Called after the email code was typed correctly. values: role,name,email,phone,hash,spec,pmdc,status, then clinic,city,cphone,address
crow::response finishOwner(const std::vector<std::string>& v) {
    if (v.size() < 12) return message(400, "Error", "Please register again.");
    // The clinic row has id 1 only: a second clinic cannot be created, even by two people at the same moment
    if (query("INSERT OR IGNORE INTO clinic (id,name,city,phone,address) VALUES (1,?1,?2,?3,?4) RETURNING id;", {v[8], v[9], v[10], v[11]}).empty())
        return message(409, "Clinic already registered", "A clinic is already registered on this website. Please log in instead.");
    int rc = saveUser({"doctor", v[1], v[2], v[3], v[4], v[5], v[6], "active"});
    if (rc != SQLITE_DONE) {
        query("DELETE FROM clinic WHERE id=1;");
        return rc == SQLITE_CONSTRAINT ? message(409, "Already registered", "This email or phone number is already used.")
                                       : message(500, "Error", "Could not save. Please try again.");
    }
    query("UPDATE users SET is_owner=1, doctor_code=printf('DOC-%04d',(SELECT COUNT(*)+1 FROM users WHERE doctor_code IS NOT NULL)) WHERE email=?;", {v[2]});
    logActivity(v[1], "Registered the clinic " + v[8]);
    return clinicReadyPage(v[8]);
}

// ---------- Owner pages ----------
std::string seatsLine() {
    int n = activeDoctorCount();
    std::string s;
    for (int i = 1; i <= MAX_DOCTORS; i++) s += "<span class='seat" + std::string(i <= n ? "" : " e") + "'>" + std::to_string(i) + "</span>";
    int free = MAX_DOCTORS - n; if (free < 0) free = 0;
    return "<p>Doctor seats: " + s + " &nbsp;" + std::to_string(n) + " of " + std::to_string(MAX_DOCTORS) + " used" +
           (free ? " &middot; " + std::to_string(free) + " free" : " &middot; full") + "</p>";
}

void addClinicRoutes(crow::SimpleApp& app) {
    CROW_ROUTE(app, "/register-clinic")([](const crow::request&) {
        if (!clinicName().empty()) return message(403, "Clinic already registered", "A clinic is already registered on this website. Please log in.");
        return authPage("clinic-register.html", "", {});
    });
    CROW_ROUTE(app, "/register-clinic").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        if (!clinicName().empty()) return message(403, "Clinic already registered", "A clinic is already registered on this website. Please log in.");
        std::map<std::string, std::string> v;
        for (const char* k : {"clinic", "city", "cphone", "address", "name", "email", "phone", "specialization", "pmdc_no"}) v[k] = field(req, k);
        std::string pw = field(req, "password");
        auto form = req.get_body_params();
        const char* ct = form.get("captcha_token"); const char* ca = form.get("captcha");
        auto bad = [&](const std::string& e) { return authPage("clinic-register.html", e, v); };
        if (!checkCaptcha(ct ? ct : "", ca ? ca : "")) return bad("The security characters were wrong. Please try again.");
        std::string phone, cphone;
        for (char c : v["phone"]) if (std::isdigit((unsigned char)c) || (c == '+' && phone.empty())) phone += c;
        for (char c : v["cphone"]) if (std::isdigit((unsigned char)c) || c == '+' || c == ' ' || c == '-') cphone += c;
        const std::string& email = v["email"];
        bool mailOk = email.size() >= 5 && email.size() <= 80 && email.find('@') != std::string::npos && email.find_first_of(" \"'<>&,;") == std::string::npos;
        if (v["clinic"].size() < 2 || v["city"].size() < 2 || cphone.size() < 7 || v["address"].size() < 3 || v["name"].size() < 2 ||
            v["specialization"].size() < 2 || v["pmdc_no"].size() < 3 || !mailOk || phone.size() < 10 || phone.size() > 15)
            return bad("Please fill every box correctly (valid email and phone number).");
        if (pw.size() < 8) return bad("Password must have at least 8 characters.");
        if (!query("SELECT id FROM users WHERE email=?1 OR phone=?2;", {email, phone}).empty())
            return bad("This email or phone number is already used.");
        std::string hash = hashPassword(pw);
        if (hash.empty()) return bad("Please try again.");
        return startVerification({"owner", v["name"], email, phone, hash, v["specialization"], v["pmdc_no"], "active",
                                  v["clinic"], v["city"], cphone, v["address"]});
    });

    // ----- Clinic overview -----
    CROW_ROUTE(app, "/clinic")([](const crow::request& req) {
        OWNER_GATE
        Rows c = clinicRow();
        Rows rec = query("SELECT name FROM users WHERE role='receptionist' AND employer_id=? AND status='active';", {user[0]});
        auto one = [](const std::string& sql) { Rows r = query(sql); return r.empty() ? std::string("0") : r[0][0]; };
        std::string today = one("SELECT COUNT(*) FROM appointments a JOIN slots s ON s.id=a.slot_id WHERE s.slot_date=date('now','localtime') AND a.status IN ('confirmed','completed')");
        std::string cash = one("SELECT COALESCE(SUM(amount),0) FROM clinic_payments WHERE date(recorded_at)=date('now','localtime') AND status<>'voided'");
        std::string todo;
        if (activeDoctorCount() < MAX_DOCTORS)
            todo += "<div class='li'>&#10133; <b>Add a doctor</b> <span class='muted'>&mdash; " + std::to_string(MAX_DOCTORS - activeDoctorCount()) +
                    " seat(s) free</span> <a class='btn small' href='/clinic/doctors'>Add doctor</a></div>";
        if (rec.empty())
            todo += "<div class='li'>&#129489;&#8205;&#128188; <b>Add a receptionist</b> <span class='muted'>&mdash; handles bookings and the front desk</span> "
                    "<a class='btn small' href='/doctor/receptionist'>Add receptionist</a></div>";
        if (todo.empty()) todo = "<p class='empty'>Your team is complete.</p>";
        Rows docs = query("SELECT u.name,u.specialization,u.doctor_code,u.is_owner,"
                          "(SELECT COUNT(*) FROM appointments a JOIN slots s ON s.id=a.slot_id WHERE s.doctor_id=u.id AND s.slot_date=date('now','localtime') AND a.status IN ('confirmed','completed')),"
                          "(SELECT COALESCE(SUM(amount),0) FROM clinic_payments cp WHERE cp.doctor_id=u.id AND date(cp.recorded_at)=date('now','localtime') AND cp.status<>'voided')"
                          " FROM users u WHERE u.role='doctor' AND u.status='active' ORDER BY u.is_owner DESC,u.id;");
        std::string t = "<table><tr><th>Doctor</th><th>Today's patients</th><th>Clinic payments today</th></tr>";
        for (auto& d : docs)
            t += "<tr><td>" + safe(doctorName(d[0])) + (d[3] == "1" ? " " + tagSpan("Owner", "t3") : "") + "<br><small>" + safe(d[1]) + " &middot; " + safe(d[2]) +
                 "</small></td><td>" + d[4] + "</td><td>Rs. " + d[5] + "</td></tr>";
        t += "</table>";
        return doctorPage(user, "/clinic",
            "<h1>" + safe(c.empty() ? "My clinic" : c[0][0]) + "</h1><p>" + (c.empty() ? std::string() : safe(c[0][1]) + " &middot; " + safe(c[0][3]) + " &middot; " + safe(c[0][2]) + " &middot; ") + "you are the owner</p>"
            "<div class='stats'>" + statBox("/clinic/doctors", std::to_string(activeDoctorCount()) + " of " + std::to_string(MAX_DOCTORS), "Doctors") +
            statBox("/doctor/receptionist", rec.empty() ? "0 of 1" : "1 of 1", "Receptionist") + statBox("#", today, "Patients today") +
            statBox("#", "Rs. " + cash, "Clinic payments today") + "</div>" +
            box("Next steps", todo) + box("Doctors today", t) +
            "<p class='muted'>Only you (the owner) see the <b>My Clinic</b> menu. Other doctors and the receptionist never see it.</p>");
    });

    // ----- Doctors -----
    CROW_ROUTE(app, "/clinic/doctors")([](const crow::request& req) {
        OWNER_GATE
        Rows docs = query("SELECT id,name,specialization,doctor_code,is_owner,status FROM users WHERE role='doctor' ORDER BY is_owner DESC,status,id;");
        std::string t = "<table><tr><th>Doctor</th><th>Doctor ID</th><th>Status</th><th></th></tr>";
        std::string confirm;
        for (auto& d : docs) {
            if (d[5] != "active" && d[5] != "disabled") continue;
            std::string act;
            if (d[4] == "1") act = tagSpan("Owner", "t3");
            else if (d[5] == "active") act = "<a class='btn small red' href='/clinic/doctors?block=" + d[0] + "'>Block</a>";
            else act = "";
            t += "<tr><td>" + safe(doctorName(d[1])) + "<br><small>" + safe(d[2]) + "</small></td><td>" + safe(d[3]) + "</td><td>" +
                 (d[5] == "active" ? tagSpan("Active", "t2") : tagSpan("Blocked", "t4")) + "</td><td>" + act + "</td></tr>";
            if (const char* b = req.url_params.get("block"))
                if (d[0] == b && d[4] != "1" && d[5] == "active")
                    confirm = "<div class='box2 dangerbox'><h3>Block " + safe(doctorName(d[1])) + "?</h3><p>His/her login stops <b>immediately</b>. "
                              "All his/her future appointments are <b>cancelled</b> and the patients are told (paid ones are refunded). "
                              "Everything already saved stays. This frees a doctor seat.</p>"
                              "<form class='stack' method='post' action='/clinic/doctors/block'><input type='hidden' name='id' value='" + d[0] + "'>"
                              "<label>Reason (only you can see it)<input name='reason' maxlength='150' required></label>"
                              "<button class='red'>Yes, block him/her</button> <a class='btn light' href='/clinic/doctors'>Cancel</a></form></div>";
        }
        t += "</table>";
        std::string form;
        if (activeDoctorCount() >= MAX_DOCTORS)
            form = box("Add a doctor", "<p><b>Your clinic has " + std::to_string(MAX_DOCTORS) + " doctors, the maximum.</b> Block one to add another.</p>");
        else
            form = box("Add a doctor",
                "<form class='stack' method='post' action='/clinic/doctors/create'><label>Full name<input name='name' maxlength='60' required></label>"
                "<label>Email (he/she logs in with it)<input type='email' name='email' maxlength='80' required></label>"
                "<label>Phone<input name='phone' maxlength='20' placeholder='03XX-XXXXXXX' required></label>"
                "<label>Specialization<input name='specialization' maxlength='60' required></label>"
                "<label>PMDC number<input name='pmdc_no' maxlength='30' required></label>"
                "<label>Temporary password (at least 8 characters)<input type='text' name='password' minlength='8' maxlength='60' required></label>"
                "<button>Create doctor</button></form>"
                "<p><small>A welcome email goes to him/her. No approval step is needed because you are the one adding him/her. "
                "He/she can use \"Forgot password?\" on the login page later.</small></p>");
        return doctorPage(user, "/clinic/doctors", "<h1>Doctors</h1>" + seatsLine() + flashNote(req) + confirm + form + box("Doctors of your clinic", t));
    });
    CROW_ROUTE(app, "/clinic/doctors/create").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        OWNER_GATE
        std::string name = field(req, "name"), email = field(req, "email"), spec = field(req, "specialization"), pmdc = field(req, "pmdc_no"),
                    pw = field(req, "password"), raw = field(req, "phone"), phone;
        for (char c : raw) if (std::isdigit((unsigned char)c) || (c == '+' && phone.empty())) phone += c;
        bool mailOk = email.size() >= 5 && email.size() <= 80 && email.find('@') != std::string::npos && email.find_first_of(" \"'<>&,;") == std::string::npos;
        if (activeDoctorCount() >= MAX_DOCTORS)
            return redirect("/clinic/doctors?err=Your clinic already has " + std::to_string(MAX_DOCTORS) + " doctors. Block one first.");
        if (name.size() < 2 || name.size() > 60 || !mailOk || phone.size() < 10 || phone.size() > 15 || spec.size() < 2 || spec.size() > 60 ||
            pmdc.size() < 3 || pmdc.size() > 30 || pw.size() < 8)
            return redirect("/clinic/doctors?err=Fill every box correctly. The password needs at least 8 characters.");
        std::string hash = hashPassword(pw);
        if (hash.empty()) return redirect("/clinic/doctors?err=Please try again.");
        int rc = saveUser({"doctor", name, email, phone, hash, spec, pmdc, "active"});
        if (rc == SQLITE_CONSTRAINT) return redirect("/clinic/doctors?err=This email or phone number is already used by another account.");
        if (rc != SQLITE_DONE) return redirect("/clinic/doctors?err=Could not save. Please try again.");
        query("UPDATE users SET doctor_code=printf('DOC-%04d',(SELECT COUNT(*)+1 FROM users WHERE doctor_code IS NOT NULL)) WHERE email=?;", {email});
        sendMail(email, "Your Mera Clinic doctor account",
            "Assalam o Alaikum " + oneLine(name) + ",\r\n\r\n" + oneLine(doctorName(user[2])) + " added you as a doctor at " + oneLine(clinicName()) + " on Mera Clinic.\r\n\r\n"
            "Website: " + setting("site_url", "http://localhost:18080") + "/login\r\nYour login email: " + email + "\r\n\r\n"
            "The clinic owner will give you your password. If you forget it later, use \"Forgot password?\" on the login page.\r\n\r\nMera Clinic");
        logActivity(user[2], "Added doctor " + name);
        return redirect("/clinic/doctors?saved=Doctor added. He/she can log in now.");
    });
    CROW_ROUTE(app, "/clinic/doctors/block").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        OWNER_GATE
        Rows r = query("UPDATE users SET status='disabled', blocked_at=datetime('now','localtime'), blocked_reason=?1 WHERE id=?2 AND role='doctor' AND is_owner=0 AND status='active' RETURNING id,name;",
                       {field(req, "reason"), field(req, "id")});
        if (r.empty()) return redirect("/clinic/doctors?err=That doctor could not be blocked.");
        endSessionsOf(r[0][0]);
        // His/her future appointments are cancelled; patients are told and paid ones refunded
        Rows gone = query("UPDATE appointments SET status='cancelled', cancelled_by='doctor' WHERE status IN ('requested','confirmed') AND slot_id IN"
                          " (SELECT id FROM slots WHERE doctor_id=?1 AND slot_date||' '||start_time > strftime('%Y-%m-%d %H:%M','now','localtime')) RETURNING id;", {r[0][0]});
        for (auto& g : gone) {
            refundIfPaid(g[0]);
            auto info = apptInfo(g[0]);
            if (!info.empty()) notify(info[0], doctorName(info[3]) + " is no longer available, so your appointment on " + info[4] + " at " + info[5] + " was cancelled.", "/my-appointments");
        }
        logActivity(user[2], "Blocked doctor " + r[0][1] + " (" + std::to_string(gone.size()) + " appointments cancelled)");
        return redirect("/clinic/doctors?saved=Blocked. " + std::to_string(gone.size()) + " future appointment(s) were cancelled.");
    });

    // ----- The receptionist picks the doctor she is working on -----
    CROW_ROUTE(app, "/desk/choose")([](const crow::request& req) {
        DESK_GATE
        const char* d = req.url_params.get("doc");
        if (d) query("UPDATE users SET desk_doctor=?1 WHERE id=?2 AND EXISTS (SELECT 1 FROM users WHERE id=?1 AND role='doctor' AND status='active');", {d, user[0]});
        std::string to = req.url_params.get("to") ? req.url_params.get("to") : "/desk";
        static const std::set<std::string> ok = {"/desk", "/desk/requests", "/desk/walkin", "/desk/payments", "/desk/slots"};
        return redirect(ok.count(to) ? to : "/desk");
    });
}
