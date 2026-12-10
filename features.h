// features.h - online consultation chat, demo payments, notifications, rescheduling,
// password reset and the admin tools.   (included by main.cpp after patient.h)
#pragma once

// ---------- Admin page frame with tabs ----------
crow::response adminPage(const std::vector<std::string>& user, const std::string& active, const std::string& content) {
    if (user[1] == "doctor") return doctorPage(user, active, content);   // the clinic owner uses the doctor frame
    Rows docs = query("SELECT COUNT(*) FROM users WHERE role='doctor' AND status='pending';");
    std::string docCount = (!docs.empty() && docs[0][0] != "0") ? " <i class='nbadge'>" + docs[0][0] + "</i>" : "";
    const std::vector<std::pair<std::string, std::string>> tabs = {
        {"/dashboard", "Doctor review" + docCount}, {"/admin/users", "Users"},
        {"/admin/activity", "Activity"}, {"/admin/settings", "Settings"}};
    std::string links;
    for (auto& t : tabs)
        links += "<a class='" + std::string(t.first == active ? "on" : "") + "' href='" + t.first + "'>" + t.second + "</a>";
    return htmlPage(
        "<!DOCTYPE html><html lang='en'><head><meta charset='UTF-8'>"
        "<meta name='viewport' content='width=device-width, initial-scale=1'>"
        "<title>Admin - Mera Clinic</title><link rel='stylesheet' href='/style.css'></head><body>"
        "<nav><a class='logo' href='/'>Mera<span>Clinic</span></a><form class='inline' method='post' action='/logout'>"
        "<button>Logout</button></form></nav>"
        "<section class='adminsec'><h2>Admin: " + safe(user[2]) + "</h2><div class='atabs'>" + links + "</div>" +
        content + "</section></body></html>");
}

crow::response deskPage(const std::vector<std::string>& user, const std::string& active, const std::string& content);   // desk.h

// A page for whoever is logged in, in the right frame
crow::response pageFor(const std::vector<std::string>& user, const std::string& doctorActive, const std::string& content) {
    if (user[1] == "doctor") return doctorPage(user, doctorActive, content);
    if (user[1] == "admin") return adminPage(user, "", content);
    if (user[1] == "receptionist") return deskPage(user, "/notifications", content);
    return sitePage(user, content);
}

bool adminOnly(const std::vector<std::string>& user) { return !user.empty() && user[1] == "admin"; }
// Admin (old databases) or the clinic owner: activity and settings
bool adminOrOwner(const std::vector<std::string>& user) { return adminOnly(user) || isOwner(user); }

std::string randomToken() {
    unsigned char bytes[32];
    char hex[65];
    randombytes_buf(bytes, sizeof bytes);
    sodium_bin2hex(hex, sizeof hex, bytes, sizeof bytes);
    return hex;
}

std::string hashToken(const std::string& token) {
    unsigned char out[32];
    char hex[65];
    crypto_generichash(out, sizeof out, (const unsigned char*)token.data(), token.size(), nullptr, 0);
    sodium_bin2hex(hex, sizeof hex, out, sizeof out);
    return hex;
}

// patient or doctor of this appointment?
bool isParty(const std::vector<std::string>& user, const std::vector<std::string>& info) {
    return !info.empty() && (info[0] == user[0] || info[2] == user[0]);
}

std::string chatList(const std::string& appointmentId, const std::string& myId) {
    Rows msgs = query("SELECT m.sender_id,u.name,m.body,m.created_at FROM messages m JOIN users u ON u.id=m.sender_id"
                      " WHERE m.appointment_id=? ORDER BY m.id DESC LIMIT 200;", {appointmentId});
    if (msgs.empty()) return "<p class='empty'>No messages yet. Say hello!</p>";
    std::string html;
    for (auto it = msgs.rbegin(); it != msgs.rend(); ++it)
        html += std::string("<div class='bub ") + ((*it)[0] == myId ? "me" : "them") + "'><small>" +
                ((*it)[0] == myId ? "You" : safe((*it)[1])) + " &middot; " + safe((*it)[3]) + "</small><div>" +
                safe((*it)[2]) + "</div></div>";
    return html;
}

crow::response resetPage(const std::string& token, const std::string& error) {
    std::string page = readPage("reset.html");
    replaceText(page, "<!--ERROR-->", error.empty() ? "" : "<div class='err'>" + safe(error) + "</div>");
    replaceText(page, "<!--TOKEN-->", safe(token));
    crow::response res(error.empty() ? 200 : 400, addSiteScript(page));
    res.set_header("Content-Type", "text/html; charset=utf-8");
    res.set_header("Cache-Control", "no-store");
    return res;
}

void addFeatureRoutes(crow::SimpleApp& app) {
    // ---------- Notifications ----------
    CROW_ROUTE(app, "/notifications")([](const crow::request& req) {
        auto user = currentUser(req);
        if (user.empty()) return redirect("/login");
        makeReminders();
        Rows list = query("SELECT message,link,is_read,created_at FROM notifications WHERE user_id=?"
                          " ORDER BY id DESC LIMIT 60;", {user[0]});
        std::string body = (user[1] == "patient" ? backPill("/dashboard", "Home") : "") + "<h2>Notifications</h2>";
        if (list.empty()) body += "<p class='empty'>Nothing yet. Confirmations and reminders will appear here.</p>";
        for (auto& n : list) {
            std::string text = safe(n[0]);
            if (!n[1].empty()) text = "<a href='" + safe(n[1]) + "'>" + text + "</a>";
            body += std::string("<div class='note") + (n[2] == "0" ? " new" : "") + "'><div>" + text +
                    "</div><small>" + safe(n[3]) + "</small></div>";
        }
        query("UPDATE notifications SET is_read=1 WHERE user_id=?;", {user[0]});
        return pageFor(user, "/notifications", "<div class='notelist'>" + body + "</div>");
    });

    // ---------- Chat and meeting link ----------
    CROW_ROUTE(app, "/chat/<int>")([](const crow::request& req, int id) {
        auto user = currentUser(req);
        if (user.empty()) return redirect("/login");
        auto info = apptInfo(std::to_string(id));
        if (!isParty(user, info)) return message(404, "Not found", "This chat was not found.");
        bool patient = info[0] == user[0];
        std::string other = patient ? doctorName(info[3]) : info[1];
        std::string sid = std::to_string(id);
        Rows link = query("SELECT COALESCE(meeting_link,'') FROM appointments WHERE id=?;", {sid});
        std::string body = backPill(patient ? "/my-appointments" : "/doctor/appointments", patient ? "My Appointments" : "Appointments") +
            "<h2>Chat with " + safe(other) + "</h2><p>" + safe(info[4]) + " at " + safe(info[5]) +
            (info[6] == "online" ? " &middot; Video consultation" : " &middot; Clinic visit") + "</p>";
        if (!link.empty() && !link[0][0].empty() && info[7] == "confirmed")
            body += "<p><a class='btn' target='_blank' rel='noopener' href='" + safe(link[0][0]) + "'>Join video call</a></p>";
        body += "<div class='chatbox' id='chatbox'>" + chatList(sid, user[0]) + "</div>";
        if (info[7] == "cancelled") body += "<p class='empty'>This appointment was cancelled. The chat is closed.</p>";
        else body += "<form class='chatform' id='chatform' method='post' action='/chat/" + sid + "/send'>"
                     "<input name='body' id='chatinput' maxlength='500' placeholder='Type a message' autocomplete='off' required>"
                     "<button>Send</button></form>"
                     "<script>(function(){var b=document.getElementById('chatbox');"
                     "function load(){fetch('/chat/" + sid + "/list').then(function(r){return r.text()}).then(function(t){"
                     "var s=b.scrollHeight-b.scrollTop-b.clientHeight<60;if(b.innerHTML!==t){b.innerHTML=t;if(s)b.scrollTop=b.scrollHeight}})}"
                     "b.scrollTop=b.scrollHeight;setInterval(load,4000);"
                     "document.getElementById('chatform').addEventListener('submit',function(e){e.preventDefault();"
                     "var i=document.getElementById('chatinput');if(!i.value.trim())return;"
                     "fetch(this.action,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},"
                     "body:'body='+encodeURIComponent(i.value)}).then(function(){i.value='';load();setTimeout(function(){b.scrollTop=b.scrollHeight},300)})})})();</script>";
        return pageFor(user, "/doctor/appointments", body);
    });

    CROW_ROUTE(app, "/chat/<int>/list")([](const crow::request& req, int id) {
        auto user = currentUser(req);
        if (user.empty()) return crow::response(401);
        if (!isParty(user, apptInfo(std::to_string(id)))) return crow::response(404);
        crow::response res(chatList(std::to_string(id), user[0]));
        res.set_header("Content-Type", "text/html; charset=utf-8");
        res.set_header("Cache-Control", "no-store");
        return res;
    });

    CROW_ROUTE(app, "/chat/<int>/send").methods(crow::HTTPMethod::Post)([](const crow::request& req, int id) {
        auto user = currentUser(req);
        if (user.empty()) return redirect("/login");
        std::string sid = std::to_string(id), text = field(req, "body");
        auto info = apptInfo(sid);
        if (!isParty(user, info) || info[7] == "cancelled") return message(404, "Not found", "This chat was not found.");
        if (text.find_first_not_of(" \t\r\n") == std::string::npos || text.size() > 500)
            return message(400, "Not sent", "Write a message of up to 500 characters.");
        query("INSERT INTO messages (appointment_id,sender_id,body) VALUES (?,?,?);", {sid, user[0], text});
        bool patient = info[0] == user[0];
        std::string toId = patient ? info[2] : info[0], link = "/chat/" + sid;
        if (query("SELECT 1 FROM notifications WHERE user_id=? AND link=? AND is_read=0;", {toId, link}).empty())
            notify(toId, "New message from " + (patient ? info[1] : doctorName(info[3])) + ".", link);
        return redirect("/chat/" + sid);
    });

    CROW_ROUTE(app, "/appointments/link").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto user = currentUser(req);
        if (user.empty() || user[1] != "doctor") return message(403, "Not allowed", "Doctors only.");
        std::string link = field(req, "link");
        bool ok = link.empty() || (link.rfind("https://", 0) == 0 && link.size() <= 300 &&
                  link.find_first_of(" \t\r\n\"'<>") == std::string::npos);
        if (!ok) return message(400, "Link not saved", "The link must start with https:// and have no spaces.");
        Rows done = query("UPDATE appointments SET meeting_link=?1 WHERE id=?2 AND mode='online' AND status='confirmed'"
                          " AND slot_id IN (SELECT id FROM slots WHERE doctor_id=?3) RETURNING id;",
                          {link, field(req, "id"), user[0]});
        auto info = done.empty() || link.empty() ? std::vector<std::string>{} : apptInfo(field(req, "id"));
        if (!info.empty())
            notify(info[0], doctorName(info[3]) + " added the video link for " + info[4] + " at " + info[5] + ".", "/my-appointments");
        return redirect(backPage(req));
    });

    // ---------- Demo payment ----------
    CROW_ROUTE(app, "/pay/<int>")([](const crow::request& req, int id) {
        auto user = currentUser(req);
        if (user.empty()) return redirect("/login");
        std::string sid = std::to_string(id);
        auto info = apptInfo(sid);
        if (user[1] != "patient" || info.empty() || info[0] != user[0]) return message(404, "Not found", "Appointment not found.");
        if (!query("SELECT 1 FROM payments WHERE appointment_id=?;", {sid}).empty()) return redirect("/receipt/" + sid);
        Rows fee = query("SELECT COALESCE(fee,'') FROM users WHERE id=?;", {info[2]});
        int amount = feeAmount(fee.empty() ? "" : fee[0][0]);
        if (amount == 0) return message(200, "No fee", "This doctor has not set a fee, so there is nothing to pay.");
        if (info[7] != "requested" && info[7] != "confirmed") return message(400, "Not possible", "This appointment cannot be paid now.");
        std::string body = backPill("/my-appointments", "My Appointments") + "<h2>Pay for appointment</h2>"
            "<div class='demobanner'><b>DEMO PAYMENT.</b> No real money is taken and no card or account details are asked. "
            "This only shows how payment works in the project.</div>"
            "<form class='paybox' method='post' action='/pay/" + sid + "'>"
            "<div class='payrow'><span>Doctor</span><b>" + safe(doctorName(info[3])) + "</b></div>"
            "<div class='payrow'><span>Date and time</span><b>" + safe(info[4]) + ", " + safe(info[5]) + "</b></div>"
            "<div class='payrow'><span>Type</span><b>" + std::string(info[6] == "online" ? "Video consultation" : "Clinic visit") + "</b></div>"
            "<div class='payrow total'><span>Consultation fee</span><b>Rs. " + std::to_string(amount) + "</b></div>"
            "<p><b>Choose a payment method</b></p>"
            "<label class='opt'><input type='radio' name='method' value='JazzCash' checked> JazzCash</label>"
            "<label class='opt'><input type='radio' name='method' value='EasyPaisa'> EasyPaisa</label>"
            "<label class='opt'><input type='radio' name='method' value='Debit/Credit card'> Debit / Credit card</label>"
            "<label class='opt'><input type='radio' name='method' value='Bank transfer'> Bank transfer</label>"
            "<button>Confirm demo payment of Rs. " + std::to_string(amount) + "</button></form>";
        return sitePage(user, body);
    });

    CROW_ROUTE(app, "/pay/<int>").methods(crow::HTTPMethod::Post)([](const crow::request& req, int id) {
        auto user = currentUser(req);
        if (user.empty()) return redirect("/login");
        std::string sid = std::to_string(id), method = field(req, "method");
        auto info = apptInfo(sid);
        if (user[1] != "patient" || info.empty() || info[0] != user[0]) return message(404, "Not found", "Appointment not found.");
        if (method != "JazzCash" && method != "EasyPaisa" && method != "Debit/Credit card" && method != "Bank transfer")
            return message(400, "Error", "Choose a payment method.");
        Rows fee = query("SELECT COALESCE(fee,'') FROM users WHERE id=?;", {info[2]});
        int amount = feeAmount(fee.empty() ? "" : fee[0][0]);
        if (amount == 0 || (info[7] != "requested" && info[7] != "confirmed"))
            return message(400, "Not possible", "This appointment cannot be paid now.");
        Rows saved = query("INSERT INTO payments (appointment_id,amount,method,status) VALUES (?,?,?, 'paid') RETURNING id;",
                           {sid, std::to_string(amount), method});
        if (saved.empty()) return message(409, "Already paid", "This appointment is already paid.");
        notify(user[0], "Payment of Rs. " + std::to_string(amount) + " received (demo). Your receipt is ready.", "/receipt/" + sid);
        notify(info[2], info[1] + " paid Rs. " + std::to_string(amount) + " for " + info[4] + " at " + info[5] + " (demo).", "/doctor/appointments");
        logActivity(user[2], "Paid Rs. " + std::to_string(amount) + " (demo) for appointment #" + sid);
        return redirect("/receipt/" + sid + "?paid=1");
    });

    CROW_ROUTE(app, "/receipt/<int>")([](const crow::request& req, int id) {
        auto user = currentUser(req);
        if (user.empty()) return redirect("/login");
        std::string sid = std::to_string(id);
        auto info = apptInfo(sid);
        if (!isParty(user, info)) return message(404, "Not found", "Receipt not found.");
        Rows p = query("SELECT id,amount,method,status,paid_at,COALESCE(refunded_at,'') FROM payments WHERE appointment_id=?;", {sid});
        if (p.empty()) return message(404, "Not found", "No payment was made for this appointment.");
        bool patient = info[0] == user[0];
        std::string body = (req.url_params.get("paid") ? "<div class='noprint'>" + successTick("Payment received (demo). Thank you!") + "</div>" : std::string()) +
            "<div class='noprint'>" + backPill(patient ? "/my-payments" : "/doctor/appointments", patient ? "Payment history" : "Appointments") + "</div>"
            "<div class='receipt'><div class='demobanner'>DEMO RECEIPT. No real money was charged.</div>"
            "<h2>Mera Clinic</h2><p>Payment receipt</p>"
            "<div class='payrow'><span>Receipt no.</span><b>R-" + std::string(5 - std::min<size_t>(5, p[0][0].size()), '0') + p[0][0] + "</b></div>"
            "<div class='payrow'><span>Paid on</span><b>" + safe(p[0][4]) + "</b></div>"
            "<div class='payrow'><span>Patient</span><b>" + safe(info[1]) + "</b></div>"
            "<div class='payrow'><span>Doctor</span><b>" + safe(doctorName(info[3])) + "</b></div>"
            "<div class='payrow'><span>Appointment</span><b>" + safe(info[4]) + ", " + safe(info[5]) + "</b></div>"
            "<div class='payrow'><span>Method</span><b>" + safe(p[0][2]) + "</b></div>"
            "<div class='payrow total'><span>Amount</span><b>Rs. " + safe(p[0][1]) + "</b></div>"
            "<div class='payrow'><span>Status</span><b>" + (p[0][3] == "refunded" ? "Refunded on " + safe(p[0][5]) : "Paid") + "</b></div>"
            "<p class='noprint'><button onclick='window.print()'>Print</button></p></div>";
        return pageFor(user, "/doctor/appointments", body);
    });

    CROW_ROUTE(app, "/my-payments")([](const crow::request& req) {
        auto user = currentUser(req);
        if (user.empty()) return redirect("/login");
        if (user[1] != "patient") return redirect("/dashboard");
        Rows list = query("SELECT a.id,u.name,s.slot_date,s.start_time,p.amount,p.method,p.status,p.paid_at FROM payments p"
                          " JOIN appointments a ON a.id=p.appointment_id JOIN slots s ON s.id=a.slot_id"
                          " JOIN users u ON u.id=s.doctor_id WHERE a.patient_id=? ORDER BY p.id DESC;", {user[0]});
        std::string body = backPill("/my-appointments", "My Appointments") + "<h2>Payment history</h2>";
        long paid = 0, refunded = 0;
        if (list.empty()) body += "<p>No payments yet.</p>";
        else {
            body += "<table><tr><th>Paid on</th><th>Doctor</th><th>Appointment</th><th>Method</th><th>Amount</th><th>Status</th><th></th></tr>";
            for (auto& r : list) {
                (r[6] == "paid" ? paid : refunded) += std::atol(r[4].c_str());
                body += "<tr><td>" + safe(r[7]) + "</td><td>" + safe(doctorName(r[1])) + "</td><td>" + safe(r[2]) + ", " + safe(r[3]) +
                        "</td><td>" + safe(r[5]) + "</td><td>Rs. " + safe(r[4]) + "</td><td><span class='badge " +
                        std::string(r[6] == "paid" ? "good" : "old") + "'>" + (r[6] == "paid" ? "Paid" : "Refunded") +
                        "</span></td><td><a class='btn small light' href='/receipt/" + r[0] + "'>Receipt</a></td></tr>";
            }
            body += "</table><p>Total paid: <b>Rs. " + std::to_string(paid) + "</b> &middot; Refunded: <b>Rs. " + std::to_string(refunded) +
                    "</b></p><p><small>All payments here are demo payments.</small></p>";
        }
        return sitePage(user, body);
    });

    // ---------- Reschedule ----------
    CROW_ROUTE(app, "/reschedule/<int>")([](const crow::request& req, int id) {
        auto user = currentUser(req);
        if (user.empty()) return redirect("/login");
        std::string sid = std::to_string(id);
        auto info = apptInfo(sid);
        if (user[1] != "patient" || info.empty() || info[0] != user[0]) return message(404, "Not found", "Appointment not found.");
        Rows ok = query("SELECT 1 FROM appointments a JOIN slots s ON s.id=a.slot_id WHERE a.id=? AND a.status IN ('requested','confirmed')"
                        " AND s.slot_date||' '||s.start_time > strftime('%Y-%m-%d %H:%M','now','localtime','+2 hours');", {sid});
        if (ok.empty()) return message(400, "Not possible", "An appointment can be moved only up to 2 hours before it starts.");
        Rows slots = query("SELECT id,slot_date,start_time FROM slots s WHERE doctor_id=? AND removed=0"
                           " AND slot_date||' '||start_time > strftime('%Y-%m-%d %H:%M','now','localtime')"
                           " AND NOT EXISTS (SELECT 1 FROM appointments a WHERE a.slot_id=s.id"
                           " AND a.status IN ('requested','confirmed','completed')) ORDER BY slot_date,start_time;", {info[2]});
        std::string body = backPill("/my-appointments", "My Appointments") + "<h2>Reschedule appointment</h2>"
            "<p>Now: <b>" + safe(info[4]) + " at " + safe(info[5]) + "</b> with " + safe(doctorName(info[3])) + "</p>" +
            std::string(info[6] == "online" ? "<p><small>A video consultation needs the doctor's approval again after it is moved.</small></p>" : "");
        if (slots.empty()) return sitePage(user, body + "<p>This doctor has no other free slot right now.</p>");
        body += "<table><tr><th>Date</th><th>Time</th><th></th></tr>";
        for (auto& s : slots)
            body += "<tr><td>" + safe(s[1]) + "</td><td>" + safe(s[2]) + "</td><td><form class='inline' method='post' action='/appointments/reschedule'>"
                    "<input type='hidden' name='id' value='" + sid + "'><input type='hidden' name='slot' value='" + s[0] + "'>"
                    "<button>Move here</button></form></td></tr>";
        return sitePage(user, body + "</table>");
    });

    CROW_ROUTE(app, "/appointments/reschedule").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto user = currentUser(req);
        if (user.empty() || user[1] != "patient") return message(403, "Not allowed", "Patients only.");
        std::string sid = field(req, "id");
        Rows moved = query(
            "UPDATE appointments SET slot_id=?2, reminded=0, meeting_link=NULL,"
            " status=CASE WHEN mode='online' THEN 'requested' ELSE status END"
            " WHERE id=?1 AND patient_id=?3 AND status IN ('requested','confirmed')"
            " AND slot_id IN (SELECT id FROM slots WHERE slot_date||' '||start_time"
            "   > strftime('%Y-%m-%d %H:%M','now','localtime','+2 hours'))"
            " AND ?2 IN (SELECT id FROM slots WHERE removed=0 AND slot_date||' '||start_time"
            "   > strftime('%Y-%m-%d %H:%M','now','localtime') AND doctor_id="
            "   (SELECT s2.doctor_id FROM slots s2 WHERE s2.id=appointments.slot_id)) RETURNING id;",
            {sid, field(req, "slot"), user[0]});
        if (moved.empty()) return message(409, "Not moved", "That slot is not available. Please choose another one.");
        auto info = apptInfo(sid);
        if (!info.empty()) {
            notify(user[0], "Your appointment was moved to " + info[4] + " at " + info[5] + ".", "/my-appointments");
            notify(info[2], info[1] + " moved an appointment to " + info[4] + " at " + info[5] + ".",
                   info[6] == "online" ? "/doctor/requests" : "/doctor/appointments");
        }
        logActivity(user[2], "Rescheduled appointment #" + sid);
        return redirect("/my-appointments");
    });

    // ---------- Forgot / reset password ----------
    CROW_ROUTE(app, "/forgot")([] { return authPage("forgot.html", "", {}); });

    CROW_ROUTE(app, "/forgot").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        std::string email = field(req, "email");
        if (!checkCaptcha(field(req, "captcha_token"), field(req, "captcha")))
            return authPage("forgot.html", "The security characters were wrong. Please try again.", {{"email", email}});
        Rows u = query("SELECT id,name FROM users WHERE email=? AND role<>'admin' AND status IN ('active','pending');", {email});
        if (!u.empty()) {
            // At most one mail every 2 minutes per person, so nobody can flood an inbox
            Rows recent = query("SELECT 1 FROM resets WHERE user_id=? AND created_at > datetime('now','localtime','-2 minutes');", {u[0][0]});
            if (recent.empty()) {
                std::string token = randomToken();
                query("UPDATE resets SET status='replaced', token_hash=NULL WHERE user_id=? AND status='link';", {u[0][0]});
                query("INSERT INTO resets (user_id,status,token_hash,expires) VALUES (?1,'link',?2,datetime('now','localtime','+30 minutes'));",
                      {u[0][0], hashToken(token)});
                std::string base = setting("site_url", "http://localhost:18080");
                std::string link = base + "/reset/" + token;
                std::cout << "\n[Mera Clinic] Password reset link for " << email << " : " << link << "\n" << std::flush;
                sendMail(email, "Reset your Mera Clinic password",
                    "Assalam o Alaikum " + oneLine(u[0][1]) + ",\r\n\r\n"
                    "We got a request to reset your Mera Clinic password. Open this link to choose a new one:\r\n\r\n" + link + "\r\n\r\n"
                    "The link works once and for 30 minutes. If you did not ask for this, ignore this email and your password stays the same.\r\n\r\nMera Clinic");
                logActivity(u[0][1], "Asked for a password reset (link emailed)");
            }
        }
        // Same answer whether or not the email exists, so nobody can test which emails are registered
        return message(200, "Check your email",
            "If this email is registered, we have sent a password reset link to it. Open the link within 30 minutes. "
            "Also look in your spam folder." +
            std::string(smtpConfigured() ? "" : "<br><br><b>Demo mode:</b> no email account is saved yet, so the link is shown in the app's black window (console).") );
    });

    CROW_ROUTE(app, "/reset/<string>")([](const crow::request&, const std::string& token) {
        if (query("SELECT 1 FROM resets WHERE token_hash=? AND status='link' AND expires > datetime('now','localtime');",
                  {hashToken(token)}).empty())
            return message(410, "Link not valid", "This reset link was used or has expired. Please ask for a new link from the Forgot password page.");
        return resetPage(token, "");
    });

    CROW_ROUTE(app, "/reset/<string>").methods(crow::HTTPMethod::Post)([](const crow::request& req, const std::string& token) {
        Rows r = query("SELECT r.id,r.user_id,u.email FROM resets r JOIN users u ON u.id=r.user_id WHERE r.token_hash=?"
                       " AND r.status='link' AND r.expires > datetime('now','localtime');", {hashToken(token)});
        if (r.empty()) return message(410, "Link not valid", "This reset link was used or has expired. Please ask for a new link from the Forgot password page.");
        std::string pw = field(req, "password"), again = field(req, "again");
        if (pw.size() < 8) return resetPage(token, "Password must have at least 8 characters.");
        if (pw != again) return resetPage(token, "The two passwords are not the same.");
        std::string hash = hashPassword(pw);
        if (hash.empty()) return resetPage(token, "Please try again.");
        query("UPDATE users SET password_hash=? WHERE id=?;", {hash, r[0][1]});
        query("UPDATE resets SET status='used', token_hash=NULL WHERE id=?;", {r[0][0]});
        endSessionsOf(r[0][1]);
        clearLoginTries(r[0][2]);
        logActivity(r[0][2], "Password was reset");
        return message(200, "Password changed", "Your password was changed. You can log in now.");
    });

    // ---------- Admin: users ----------
    CROW_ROUTE(app, "/admin/users")([](const crow::request& req) {
        auto user = currentUser(req);
        if (!adminOnly(user)) return redirect("/login");
        const char* qp = req.url_params.get("q");
        std::string q = qp ? qp : "";
        Rows list = query("SELECT id,name,role,email,phone,status FROM users WHERE role<>'admin' AND"
                          " (name LIKE '%'||?1||'%' OR email LIKE '%'||?1||'%' OR phone LIKE '%'||?1||'%') ORDER BY id DESC LIMIT 300;", {q});
        std::string body = "<form class='pick' method='get' action='/admin/users'><label>Search "
            "<input name='q' value='" + safe(q) + "' placeholder='Name, email or phone'></label><button>Search</button></form>";
        if (list.empty()) return adminPage(user, "/admin/users", body + "<p>No users found.</p>");
        body += "<table><tr><th>Name</th><th>Role</th><th>Email</th><th>Phone</th><th>Status</th><th>Action</th></tr>";
        for (auto& u : list) {
            std::string badge = u[5] == "active" ? "good" : u[5] == "disabled" || u[5] == "rejected" ? "bad" : "wait", act = "-";
            if (u[5] == "active" || u[5] == "disabled")
                act = "<form class='inline' method='post' action='/admin/user-status'><input type='hidden' name='id' value='" + u[0] +
                      "'><input type='hidden' name='to' value='" + (u[5] == "active" ? "disabled" : "active") + "'><button class='" +
                      (u[5] == "active" ? "red" : "") + "'>" + (u[5] == "active" ? "Disable" : "Enable") + "</button></form>";
            body += "<tr><td>" + safe(u[1]) + "</td><td>" + safe(u[2]) + "</td><td>" + safe(u[3]) + "</td><td>" + safe(u[4]) +
                    "</td><td><span class='badge " + badge + "'>" + safe(u[5]) + "</span></td><td>" + act + "</td></tr>";
        }
        return adminPage(user, "/admin/users", body + "</table>");
    });

    CROW_ROUTE(app, "/admin/user-status").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto user = currentUser(req);
        if (!adminOnly(user)) return message(403, "Not allowed", "Only the admin can do this.");
        std::string to = field(req, "to"), id = field(req, "id");
        if (to != "active" && to != "disabled") return message(400, "Error", "Wrong request.");
        Rows done = query("UPDATE users SET status=?1 WHERE id=?2 AND role<>'admin' AND status IN ('active','disabled') RETURNING name;", {to, id});
        if (!done.empty()) {
            if (to == "disabled") endSessionsOf(id);
            logActivity(user[2], std::string(to == "disabled" ? "Disabled" : "Enabled") + " account of " + done[0][0]);
        }
        return redirect("/admin/users");
    });

    // ---------- Admin: activity and summary ----------
    CROW_ROUTE(app, "/admin/activity")([](const crow::request& req) {
        auto user = currentUser(req);
        if (!adminOrOwner(user)) return redirect("/login");
        auto one = [](const std::string& sql) { Rows r = query(sql); return r.empty() ? std::string("0") : r[0][0]; };
        std::string body = "<div class='stats'>"
            "<div><b>" + one("SELECT COUNT(*) FROM users WHERE role='patient'") + "</b><small>Patients</small></div>"
            "<div><b>" + one("SELECT COUNT(*) FROM users WHERE role='doctor' AND status='active'") + "</b><small>Active doctors</small></div>"
            "<div><b>" + one("SELECT COUNT(*) FROM appointments") + "</b><small>Appointments</small></div>"
            "<div><b>" + one("SELECT COUNT(*) FROM appointments WHERE status='completed'") + "</b><small>Completed</small></div>"
            "<div><b>Rs. " + one("SELECT COALESCE(SUM(amount),0) FROM payments WHERE status='paid'") + "</b><small>Paid (demo)</small></div></div>"
            "<h3>Recent activity</h3>";
        Rows list = query("SELECT created_at,who,action FROM activity ORDER BY id DESC LIMIT 100;");
        if (list.empty()) return adminPage(user, "/admin/activity", body + "<p>No activity yet.</p>");
        body += "<table><tr><th>Time</th><th>Who</th><th>What</th></tr>";
        for (auto& a : list) body += "<tr><td>" + safe(a[0]) + "</td><td>" + safe(a[1]) + "</td><td>" + safe(a[2]) + "</td></tr>";
        return adminPage(user, "/admin/activity", body + "</table>");
    });

    // ---------- Admin: settings ----------
    CROW_ROUTE(app, "/admin/settings")([](const crow::request& req) {
        auto user = currentUser(req);
        if (!adminOrOwner(user)) return redirect("/login");
        const char* saved = req.url_params.get("saved");
        return adminPage(user, "/admin/settings",
            std::string(saved ? "<p class='okmsg'>Saved.</p>" : "") +
            "<form class='setform' method='post' action='/admin/settings'><h3>Clinic contact details</h3>"
            "<p>These show on the top bar and the footer of the website.</p>"
            "<label>Phone <input name='phone' maxlength='20' value='" + safe(setting("phone", "+92 000 0000000")) + "' required></label>"
            "<label>Email <input type='email' name='email' maxlength='80' value='" + safe(setting("email", "care@meraclinic.com")) + "' required></label>"
            "<button>Save settings</button></form>"
            "<form class='setform' method='post' action='/admin/smtp'><h3>Email for verification codes</h3>"
            "<p>Status: <b>" + std::string(smtpConfigured() ? "Real email is ON" : "Demo mode (codes are shown in the app window)") + "</b>. "
            "Use a Gmail address with an <b>App password</b> (Google Account &rarr; Security &rarr; 2-Step Verification &rarr; App passwords). "
            "Do not use your normal Gmail password.</p>"
            "<label>Gmail address <input type='email' name='smtp_user' maxlength='80' value='" + safe(setting("smtp_user", "")) + "'></label>"
            "<label>App password <input type='password' name='smtp_pass' maxlength='40' placeholder='" + std::string(setting("smtp_pass", "").empty() ? "16 letters" : "saved - leave empty to keep") + "'></label>"
            "<label>Website address used in email links <input name='site_url' maxlength='80' value='" + safe(setting("site_url", "http://localhost:18080")) + "'></label>"
            "<p><small>Keep http://localhost:18080 while testing on your own computer. Links in emails open only on a computer where the website is running.</small></p>"
            "<button>Save email settings</button></form>");
    });

    CROW_ROUTE(app, "/admin/smtp").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto user = currentUser(req);
        if (!adminOrOwner(user)) return message(403, "Not allowed", "Only the admin can do this.");
        std::string mail = field(req, "smtp_user"), pass = field(req, "smtp_pass"), clean;
        for (char c : pass) if (c != ' ') clean += c;
        std::string site = field(req, "site_url");
        while (!site.empty() && site.back() == '/') site.pop_back();
        bool siteOk = site.compare(0, 7, "http://") == 0 || site.compare(0, 8, "https://") == 0;
        for (unsigned char c : site) if (!(std::isalnum(c) || c == ':' || c == '/' || c == '.' || c == '-' || c == '_')) siteOk = false;
        if (siteOk && site.size() < 80) query("INSERT INTO settings (key,value) VALUES ('site_url',?1) ON CONFLICT(key) DO UPDATE SET value=?1;", {site});
        if (mail.empty()) {
            query("DELETE FROM settings WHERE key IN ('smtp_user','smtp_pass');");
            logActivity(user[2], "Turned off email verification sending");
            return redirect("/admin/settings?saved=1");
        }
        if (!safeMailText(mail) || mail.find('@') == std::string::npos || (!clean.empty() && !safeMailText(clean)))
            return message(400, "Not saved", "Enter a valid Gmail address and the app password (letters and numbers only).");
        query("INSERT INTO settings (key,value) VALUES ('smtp_user',?1) ON CONFLICT(key) DO UPDATE SET value=?1;", {mail});
        if (!clean.empty())
            query("INSERT INTO settings (key,value) VALUES ('smtp_pass',?1) ON CONFLICT(key) DO UPDATE SET value=?1;", {clean});
        if (setting("smtp_pass", "").empty()) return message(400, "Not saved", "Please enter the app password too.");
        logActivity(user[2], "Saved email settings for verification codes");
        return redirect("/admin/settings?saved=1");
    });

    CROW_ROUTE(app, "/admin/settings").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto user = currentUser(req);
        if (!adminOrOwner(user)) return message(403, "Not allowed", "Only the admin can do this.");
        std::string phone = field(req, "phone"), email = field(req, "email");
        int digits = 0;
        bool phoneOk = !phone.empty() && phone.size() <= 20;
        for (char c : phone) { if (std::isdigit((unsigned char)c)) digits++; else if (c != '+' && c != ' ' && c != '-') phoneOk = false; }
        bool emailOk = email.size() >= 5 && email.size() <= 80 && email.find('@') != std::string::npos &&
                       email.find_first_of(" \"'<>&") == std::string::npos;
        if (!phoneOk || digits < 7 || !emailOk) return message(400, "Not saved", "Enter a valid phone number and email.");
        query("INSERT INTO settings (key,value) VALUES ('phone',?1) ON CONFLICT(key) DO UPDATE SET value=?1;", {phone});
        query("INSERT INTO settings (key,value) VALUES ('email',?1) ON CONFLICT(key) DO UPDATE SET value=?1;", {email});
        logActivity(user[2], "Changed clinic contact settings");
        return redirect("/admin/settings?saved=1");
    });
}
