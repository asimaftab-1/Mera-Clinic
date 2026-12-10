// more.h - family members, medical history, medicine reminders, weekly hours, days off, 404 page.
// (included by main.cpp after features.h)
#pragma once

// Doctor's "Time Slots" tools: weekly working hours and days off
std::string scheduleTools(const std::string& doctorId, const crow::request& req) {
    std::string note;
    if (const char* g = req.url_params.get("gen")) {
        const char* s = req.url_params.get("skip");
        note += "<p class='saved'>" + safe(g) + " slot(s) created" + (s && std::string(s) != "0" ? ", " + safe(s) + " skipped (already there, past, overlapping or a day off)" : "") + ".</p>";
    }
    if (req.url_params.get("leave")) {
        const char* b = req.url_params.get("booked");
        note += "<p class='saved'>Day off saved. Free slots on that day were removed." +
                (b && std::string(b) != "0" ? " <b>" + safe(b) + " appointment(s) are already booked that day.</b> Cancel them from Appointments if you cannot attend." : std::string()) + "</p>";
    }
    if (req.url_params.get("err")) note += "<p class='bad'>Please choose days, a start time before the end time, and try again.</p>";

    std::string days;
    const std::pair<const char*, const char*> names[] = {{"1", "Mon"}, {"2", "Tue"}, {"3", "Wed"}, {"4", "Thu"}, {"5", "Fri"}, {"6", "Sat"}, {"0", "Sun"}};
    for (auto& n : names)
        days += std::string("<label class='daychip'><input type='checkbox' name='days[]' value='") + n.first + "'" +
                (std::string(n.first) != "0" && std::string(n.first) != "6" ? " checked" : "") + "><span>" + n.second + "</span></label>";
    std::string weekly =
        "<form class='weekly' method='post' action='/slots/generate'><p>Choose your working days and hours once. The site makes all the slots for you.</p>"
        "<div class='daychips'>" + days + "</div>"
        "<div class='wkrow'><label>From<input type='time' name='from' value='09:00' required></label>"
        "<label>To<input type='time' name='to' value='13:00' required></label>"
        "<label>Each visit<select name='dur'><option value='15'>15 min</option><option value='20'>20 min</option>"
        "<option value='30' selected>30 min</option><option value='45'>45 min</option><option value='60'>1 hour</option></select></label>"
        "<label>For the next<select name='weeks'><option value='1'>1 week</option><option value='2'>2 weeks</option>"
        "<option value='4' selected>4 weeks</option><option value='8'>8 weeks</option></select></label></div>"
        "<button>Create slots</button></form>";

    std::string off = "<form class='add' method='post' action='/leave/add'><input type='date' name='day' required><button>Add day off</button></form>";
    Rows leave = query("SELECT day FROM leave_days WHERE doctor_id=? AND day>=date('now','localtime') ORDER BY day;", {doctorId});
    for (auto& l : leave)
        off += "<form class='inline chip' method='post' action='/leave/delete'><input type='hidden' name='day' value='" + safe(l[0]) + "'>" +
               safe(l[0]) + "<button title='Remove day off'>&times;</button></form>";
    if (leave.empty()) off += "<p class='empty'>No days off set.</p>";
    return note + box("Weekly working hours", weekly) + box("Days off", "<p>Slots are not created on these days, and free slots there are removed.</p>" + off);
}

std::string slotsBack(const std::vector<std::string>& user) { return user[1] == "receptionist" ? "/desk/slots" : "/doctor/slots"; }

void addMoreRoutes(crow::SimpleApp& app) {
#define PGATE                                            \
    auto user = currentUser(req);                        \
    if (user.empty()) return redirect("/login");         \
    if (user[1] != "patient") return redirect("/dashboard");
#define DGATE                                            \
    auto user = currentUser(req);                        \
    if (user.empty()) return redirect("/login");         \
    if (user[1] != "doctor") return redirect("/dashboard");
// Doctor or her receptionist (time slots and days off)
#define SGATE                                            \
    auto user = currentUser(req);                        \
    if (user.empty()) return redirect("/login");         \
    std::string docId = staffDoctor(user);               \
    if (docId.empty()) return redirect("/dashboard");

    // ---------- Family members ----------
    const std::vector<std::string> relations = {"Mother", "Father", "Son", "Daughter", "Husband", "Wife", "Brother", "Sister", "Other"};

    CROW_ROUTE(app, "/family")([relations](const crow::request& req) {
        PGATE
        Rows list = query("SELECT id,name,relation,age FROM family_members WHERE owner_id=? AND removed=0 ORDER BY id;", {user[0]});
        std::string body = backPill("/dashboard", "Home") + "<h2>Family members</h2>"
            "<p>Add your parents, children or spouse. You can book a doctor for them and keep a separate health profile for each.</p>";
        if (req.url_params.get("saved")) body += successTick("Saved.");
        if (list.empty()) body += "<p class='empty'>No family members added yet.</p>";
        for (auto& m : list)
            body += "<div class='famcard'><div class='av'>" + safe(m[1].substr(0, 1)) + "</div><div class='who'><b>" + safe(m[1]) + "</b><small>" +
                    safe(m[2]) + (m[3].empty() ? "" : " &middot; " + safe(m[3]) + " years") + "</small></div><div class='acts2'>"
                    "<a class='btn small' href='/family/" + m[0] + "'>Health profile</a>"
                    "<a class='btn small light' href='/my-history?member=" + m[0] + "'>History</a>" +
                    actionButton("/family/remove", m[0], "Remove") + "</div></div>";
        std::string opts;
        for (auto& r : relations) opts += "<option>" + r + "</option>";
        if (list.size() < 8)
            body += "<h3 class='gap'>Add a family member</h3><form class='pform' method='post' action='/family/add'>"
                    "<label>Name<input name='name' maxlength='60' required></label>"
                    "<label>Relation<select name='relation'>" + opts + "</select></label>"
                    "<label>Age<input type='number' name='age' min='0' max='120'></label><button>Add</button></form>";
        else body += "<p>You can add up to 8 family members.</p>";
        return sitePage(user, body);
    });

    CROW_ROUTE(app, "/family/add").methods(crow::HTTPMethod::Post)([relations](const crow::request& req) {
        PGATE
        std::string name = field(req, "name"), relation = field(req, "relation"), age = field(req, "age");
        if (name.find_first_not_of(" \t") == std::string::npos || name.size() > 60 ||
            std::find(relations.begin(), relations.end(), relation) == relations.end() ||
            age.find_first_not_of("0123456789") != std::string::npos || age.size() > 3 || (!age.empty() && std::atoi(age.c_str()) > 120))
            return message(400, "Not saved", "Please check the name, relation and age.");
        query("INSERT INTO family_members (owner_id,name,relation,age) SELECT ?1,?2,?3,?4 WHERE"
              " (SELECT COUNT(*) FROM family_members WHERE owner_id=?1 AND removed=0) < 8;", {user[0], name, relation, age});
        logActivity(user[2], "Added a family member");
        return redirect("/family?saved=1");
    });

    CROW_ROUTE(app, "/family/remove").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        PGATE
        query("UPDATE family_members SET removed=1 WHERE id=? AND owner_id=?;", {field(req, "id"), user[0]});
        return redirect("/family");
    });

    CROW_ROUTE(app, "/family/<int>")([relations](const crow::request& req, int id) {
        PGATE
        Rows r = query("SELECT name,relation,age,gender,blood_group,allergies,conditions,medicines FROM family_members"
                       " WHERE id=? AND owner_id=? AND removed=0;", {std::to_string(id), user[0]});
        if (r.empty()) return message(404, "Not found", "This family member was not found.");
        auto& v = r[0];
        std::string opts;
        for (auto& x : relations) opts += "<option" + std::string(x == v[1] ? " selected" : "") + ">" + x + "</option>";
        std::string body = backPill("/family", "Family members") + "<h2>" + safe(v[0]) + "</h2>" +
            (req.url_params.get("saved") ? successTick("Health profile saved.") : "") +
            "<form class='pform' method='post' action='/family/" + std::to_string(id) + "'>"
            "<label>Name<input name='name' maxlength='60' value='" + safe(v[0]) + "' required></label>"
            "<label>Relation<select name='relation'>" + opts + "</select></label>"
            "<label>Age<input type='number' name='age' min='0' max='120' value='" + safe(v[2]) + "'></label>"
            "<label>Gender<select name='gender'>" + optionList(genders, v[3]) + "</select></label>"
            "<label>Blood group<select name='blood_group'>" + optionList(bloodGroups, v[4]) + "</select></label>"
            "<label>Allergies<textarea name='allergies' rows='3' maxlength='300'>" + safe(v[5]) + "</textarea></label>"
            "<label>Long-term illness<textarea name='conditions' rows='3' maxlength='300'>" + safe(v[6]) + "</textarea></label>"
            "<label>Medicines taken now<textarea name='medicines' rows='3' maxlength='300'>" + safe(v[7]) + "</textarea></label>"
            "<button>Save Health Profile</button></form>";
        return sitePage(user, body);
    });

    CROW_ROUTE(app, "/family/<int>").methods(crow::HTTPMethod::Post)([relations](const crow::request& req, int id) {
        PGATE
        std::string name = field(req, "name"), relation = field(req, "relation"), age = field(req, "age"), gender = field(req, "gender"),
                    blood = field(req, "blood_group"), allergies = field(req, "allergies"), conditions = field(req, "conditions"),
                    medicines = field(req, "medicines");
        auto listed = [](const std::vector<std::string>& values, const std::string& x) {
            return x.empty() || std::find(values.begin(), values.end(), x) != values.end();
        };
        if (name.find_first_not_of(" \t") == std::string::npos || name.size() > 60 ||
            std::find(relations.begin(), relations.end(), relation) == relations.end() ||
            age.find_first_not_of("0123456789") != std::string::npos || age.size() > 3 || (!age.empty() && std::atoi(age.c_str()) > 120) ||
            !listed(genders, gender) || !listed(bloodGroups, blood) || allergies.size() > 300 || conditions.size() > 300 || medicines.size() > 300)
            return message(400, "Not saved", "Please check the details.");
        Rows done = query("UPDATE family_members SET name=?3,relation=?4,age=?5,gender=?6,blood_group=?7,allergies=?8,conditions=?9,medicines=?10"
                          " WHERE id=?1 AND owner_id=?2 AND removed=0 RETURNING id;",
                          {std::to_string(id), user[0], name, relation, age, gender, blood, allergies, conditions, medicines});
        if (done.empty()) return message(404, "Not found", "This family member was not found.");
        return redirect("/family/" + std::to_string(id) + "?saved=1");
    });

    // ---------- Printable medical history ----------
    CROW_ROUTE(app, "/my-history")([](const crow::request& req) {
        PGATE
        const char* mp = req.url_params.get("member");
        std::string member = mp ? mp : "0", personName = user[2], profile;
        if (member.empty() || member.find_first_not_of("0123456789") != std::string::npos) member = "0";
        if (member != "0") {
            Rows f = query("SELECT name,age,gender,blood_group,allergies,conditions,medicines FROM family_members WHERE id=? AND owner_id=? AND removed=0;", {member, user[0]});
            if (f.empty()) return message(404, "Not found", "This family member was not found.");
            personName = f[0][0];
            profile = memberProfileTable({f[0][1], f[0][2], f[0][3], f[0][4], f[0][5], f[0][6]});
        } else profile = healthProfileTable(user[0]);

        std::string pills = "<div class='noprint histpick'>";
        Rows people = query("SELECT id,name FROM family_members WHERE owner_id=? AND removed=0 ORDER BY id;", {user[0]});
        pills += std::string("<a class='chipl") + (member == "0" ? " on" : "") + "' href='/my-history'>Myself</a>";
        for (auto& p : people) pills += "<a class='chipl" + std::string(p[0] == member ? " on" : "") + "' href='/my-history?member=" + p[0] + "'>" + safe(p[1]) + "</a>";
        pills += "</div>";

        Rows rx = query("SELECT a.id,s.slot_date,d.name,d.specialization,p.diagnosis,p.medicines,p.advice,p.follow_up FROM prescriptions p"
                        " JOIN appointments a ON a.id=p.appointment_id JOIN slots s ON s.id=a.slot_id JOIN users d ON d.id=s.doctor_id"
                        " WHERE a.patient_id=? AND a.member_id=? ORDER BY s.slot_date DESC, s.start_time DESC;", {user[0], member});
        std::string rxHtml;
        for (auto& r : rx)
            rxHtml += "<div class='histrx'><div class='histhead'><b>" + safe(r[1]) + "</b><span>" + safe(doctorName(r[2])) + " &middot; " + safe(r[3]) + "</span></div>" +
                      (r[4].empty() ? "" : "<p><b>Diagnosis:</b> " + safe(r[4]) + "</p>") + "<p class='pre'><b>Medicines:</b>\n" + safe(r[5]) + "</p>" +
                      (r[6].empty() ? "" : "<p class='pre'><b>Advice:</b> " + safe(r[6]) + "</p>") +
                      (r[7].empty() ? "" : "<p><b>Follow-up:</b> " + safe(r[7]) + "</p>") + "</div>";
        if (rxHtml.empty()) rxHtml = "<p class='empty'>No prescriptions yet.</p>";

        std::string labs;
        if (member == "0") {
            Rows l = query("SELECT l.title,l.uploaded_at,d.name FROM lab_reports l JOIN users d ON d.id=l.doctor_id WHERE l.patient_id=? ORDER BY l.id DESC;", {user[0]});
            for (auto& r : l) labs += "<tr><td>" + safe(r[1].substr(0, 10)) + "</td><td>" + safe(r[0]) + "</td><td>" + safe(doctorName(r[2])) + "</td></tr>";
            labs = labs.empty() ? "<p class='empty'>No lab reports uploaded.</p>"
                                : "<table><tr><th>Date</th><th>Report</th><th>Shared with</th></tr>" + labs + "</table>";
        }
        std::string body = "<div class='noprint'>" + backPill("/dashboard", "Home") + "</div><h2 class='noprint'>Medical history</h2>" + pills +
            "<div class='histsheet'><div class='rxhead'><div><h2>Medical history</h2><p>" + safe(personName) + "</p></div><div class='rxlogo'>Mera <span>Clinic</span></div></div>"
            "<h4>Health profile</h4>" + profile + "<h4>Prescriptions</h4>" + rxHtml + (member == "0" ? "<h4>Lab and test reports</h4>" + labs : "") +
            "<p class='rxfoot'>Printed from Mera Clinic. Student project.</p></div>"
            "<p class='noprint'><button onclick='window.print()'>Print this page</button></p>";
        return sitePage(user, body);
    });

    // ---------- Medicine reminders ----------
    CROW_ROUTE(app, "/reminders/toggle").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        PGATE
        std::string id = field(req, "id");
        if (query("DELETE FROM med_reminders WHERE appointment_id=? AND patient_id=? RETURNING appointment_id;", {id, user[0]}).empty())
            query("INSERT INTO med_reminders (appointment_id,patient_id) SELECT a.id,a.patient_id FROM appointments a"
                  " WHERE a.id=?1 AND a.patient_id=?2 AND EXISTS (SELECT 1 FROM prescriptions p WHERE p.appointment_id=a.id);", {id, user[0]});
        return redirect("/prescription/" + id);
    });

    CROW_ROUTE(app, "/reminders/taken").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        PGATE
        std::string id = field(req, "id"), line = field(req, "line");
        if (query("SELECT 1 FROM med_reminders WHERE appointment_id=? AND patient_id=?;", {id, user[0]}).empty() ||
            line.find_first_not_of("0123456789") != std::string::npos || line.empty() || line.size() > 3)
            return redirect("/dashboard");
        if (field(req, "state") == "1")
            query("INSERT OR IGNORE INTO med_taken (appointment_id,line_no,day) VALUES (?,?,date('now','localtime'));", {id, line});
        else
            query("DELETE FROM med_taken WHERE appointment_id=? AND line_no=? AND day=date('now','localtime');", {id, line});
        return redirect("/dashboard");
    });

    // ---------- Prescription templates ----------
    CROW_ROUTE(app, "/doctor/templates/delete").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        DGATE
        query("DELETE FROM rx_templates WHERE id=? AND doctor_id=?;", {field(req, "id"), user[0]});
        return redirect(backPage(req) == "/dashboard" ? "/doctor/history" : backPage(req));
    });

    // ---------- Weekly working hours ----------
    CROW_ROUTE(app, "/slots/generate").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        SGATE
        auto form = req.get_body_params();
        std::set<std::string> wanted;
        for (char* d : form.get_list("days")) if (d && d[0] >= '0' && d[0] <= '6' && d[1] == '\0') wanted.insert(d);
        int fh = 0, fm = 0, th = 0, tm = 0;
        std::string from = field(req, "from"), to = field(req, "to");
        int dur = std::atoi(field(req, "dur").c_str()), weeks = std::atoi(field(req, "weeks").c_str());
        if (wanted.empty() || sscanf(from.c_str(), "%d:%d", &fh, &fm) != 2 || sscanf(to.c_str(), "%d:%d", &th, &tm) != 2 ||
            fh < 0 || fh > 23 || th < 0 || th > 23 || fm < 0 || fm > 59 || tm < 0 || tm > 59 ||
            (dur != 15 && dur != 20 && dur != 30 && dur != 45 && dur != 60) || weeks < 1 || weeks > 8 || fh * 60 + fm >= th * 60 + tm)
            return redirect(slotsBack(user) + "?err=1");
        Rows dates = query("WITH RECURSIVE n(i) AS (SELECT 0 UNION ALL SELECT i+1 FROM n WHERE i<CAST(?1 AS INTEGER))"
                           " SELECT date('now','localtime','+'||i||' day'), strftime('%w', date('now','localtime','+'||i||' day')) FROM n;",
                           {std::to_string(weeks * 7 - 1)});
        int created = 0, skipped = 0, tries = 0;
        for (auto& day : dates) {
            if (!wanted.count(day[1])) continue;
            for (int t = fh * 60 + fm; t + dur <= th * 60 + tm && tries < 600; t += dur, tries++) {
                char hhmm[16];
                snprintf(hhmm, sizeof hhmm, "%02d:%02d", t / 60, t % 60);
                // a removed slot with the same time comes back, otherwise a new slot is made
                bool ok = !query("UPDATE slots SET removed=0 WHERE doctor_id=?1 AND slot_date=?2 AND start_time=?3 AND removed=1"
                                 " AND ?2||' '||?3 > strftime('%Y-%m-%d %H:%M','now','localtime')"
                                 " AND NOT EXISTS (SELECT 1 FROM leave_days WHERE doctor_id=?1 AND day=?2) RETURNING id;", {docId, day[0], hhmm}).empty();
                if (!ok)
                    ok = !query("INSERT INTO slots (doctor_id,slot_date,start_time) SELECT ?1,?2,?3"
                                " WHERE ?2||' '||?3 > strftime('%Y-%m-%d %H:%M','now','localtime')"
                                " AND NOT EXISTS (SELECT 1 FROM slots WHERE doctor_id=?1 AND removed=0 AND"
                                " abs(strftime('%s', slot_date||' '||start_time) - strftime('%s', ?2||' '||?3)) < 900)"
                                " AND NOT EXISTS (SELECT 1 FROM leave_days WHERE doctor_id=?1 AND day=?2) RETURNING id;", {docId, day[0], hhmm}).empty();
                ok ? created++ : skipped++;
            }
        }
        logActivity(user[2], "Created " + std::to_string(created) + " slots from weekly hours");
        return redirect(slotsBack(user) + "?gen=" + std::to_string(created) + "&skip=" + std::to_string(skipped));
    });

    // ---------- Days off ----------
    CROW_ROUTE(app, "/leave/add").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        SGATE
        std::string day = field(req, "day");
        Rows added = query("INSERT OR IGNORE INTO leave_days (doctor_id,day) SELECT ?1,?2 WHERE date(?2)=?2"
                           " AND ?2 >= date('now','localtime') RETURNING day;", {docId, day});
        if (added.empty()) return message(400, "Not saved", "Choose a valid date from today onward (it may already be a day off).");
        query("UPDATE slots SET removed=1 WHERE doctor_id=?1 AND slot_date=?2 AND id IN (SELECT slot_id FROM appointments)"
              " AND id NOT IN (SELECT slot_id FROM appointments WHERE status IN ('requested','confirmed','completed'));", {docId, day});
        query("DELETE FROM slots WHERE doctor_id=?1 AND slot_date=?2 AND id NOT IN (SELECT slot_id FROM appointments);", {docId, day});
        Rows booked = query("SELECT COUNT(*) FROM appointments a JOIN slots s ON s.id=a.slot_id WHERE s.doctor_id=? AND s.slot_date=?"
                            " AND a.status IN ('requested','confirmed');", {docId, day});
        return redirect(slotsBack(user) + "?leave=1&booked=" + (booked.empty() ? std::string("0") : booked[0][0]));
    });

    CROW_ROUTE(app, "/leave/delete").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        SGATE
        query("DELETE FROM leave_days WHERE doctor_id=? AND day=?;", {docId, field(req, "day")});
        return redirect(slotsBack(user) + "");
    });

    // ---------- Friendly "page not found" ----------
    CROW_CATCHALL_ROUTE(app)([](const crow::request& req) {
        auto user = currentUser(req);
        std::string body =
            "<div class='notfound'><svg viewBox='0 0 120 90' aria-hidden='true'><circle cx='60' cy='45' r='38' fill='#ecfdf5' stroke='#0f766e' stroke-width='3'/>"
            "<path d='M40 62q20-18 40 0' fill='none' stroke='#0f766e' stroke-width='4' stroke-linecap='round'/>"
            "<circle cx='47' cy='38' r='4' fill='#0f766e'/><circle cx='73' cy='38' r='4' fill='#0f766e'/></svg>"
            "<h2>Page not found</h2><p>We could not find the page you were looking for. It may have moved, or the address has a typing mistake.</p>"
            "<p><a class='btn' href='" + std::string(user.empty() ? "/" : "/dashboard") + "'>Go to Home</a></p></div>";
        crow::response res = user.empty() ? sitePage(user, body) : pageFor(user, "/dashboard", body);
        res.code = 404;
        return res;
    });
#undef PGATE
#undef DGATE
#undef SGATE
}
