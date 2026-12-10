// The patient's four home boxes: prescriptions, lab and test reports, health profile, ratings.
// Also the doctor's "My Patients" pages, where the doctor sees what a patient shared.
// (included by main.cpp after doctor.h and extras.h)
#pragma once
#include <map>

void createPatientTables() {
    query("CREATE TABLE IF NOT EXISTS health_profiles ("
          " patient_id INTEGER PRIMARY KEY,"
          " age TEXT NOT NULL DEFAULT '', gender TEXT NOT NULL DEFAULT '', blood_group TEXT NOT NULL DEFAULT '',"
          " allergies TEXT NOT NULL DEFAULT '', conditions TEXT NOT NULL DEFAULT '', medicines TEXT NOT NULL DEFAULT '');");
    query("CREATE TABLE IF NOT EXISTS lab_reports ("
          " id INTEGER PRIMARY KEY AUTOINCREMENT,"
          " patient_id INTEGER NOT NULL, doctor_id INTEGER NOT NULL,"
          " title TEXT NOT NULL, note TEXT NOT NULL DEFAULT '', ext TEXT NOT NULL,"
          " uploaded_at TEXT NOT NULL DEFAULT (datetime('now','localtime')));");
}

// First line of a text, shortened. Never cuts a letter in half.
std::string firstLine(const std::string& text, size_t limit) {
    std::string line = text.substr(0, text.find_first_of("\r\n"));
    bool shortened = line.size() < text.size();
    if (line.size() > limit) {
        size_t cut = limit;
        while (cut > 0 && (static_cast<unsigned char>(line[cut]) & 0xC0) == 0x80) cut--;
        line = line.substr(0, cut);
        shortened = true;
    }
    return line + (shortened ? " ..." : "");
}

// What kind of file is this? Only PDF, JPG and PNG are accepted, judged by the file's own bytes.
std::string fileKind(const std::string& b) {
    auto at = [&](size_t i) { return static_cast<unsigned char>(b[i]); };
    if (b.size() >= 5 && b.compare(0, 4, "%PDF") == 0) return "pdf";
    if (b.size() >= 4 && at(0) == 0xFF && at(1) == 0xD8 && at(2) == 0xFF) return "jpg";
    if (b.size() >= 8 && at(0) == 0x89 && b.compare(1, 3, "PNG") == 0) return "png";
    return "";
}

struct Upload {
    std::map<std::string, std::string> fields;
    std::string file;
};

bool readUpload(const crow::request& req, Upload& up) {
    try {
        crow::multipart::message msg(req);
        for (auto& part : msg.parts) {
            auto disposition = part.get_header_object("Content-Disposition");
            auto name = disposition.params.find("name");
            if (name == disposition.params.end()) continue;
            if (disposition.params.count("filename")) { if (name->second == "file") up.file = part.body; }
            else up.fields[name->second] = part.body;
        }
        return true;
    } catch (...) {
        return false;
    }
}

std::string pageBack(const std::string& address, const std::string& label) {
    return backPill(address, label);
}

std::string optionList(const std::vector<std::string>& values, const std::string& chosen) {
    std::string html = "<option value=''>Select</option>";
    for (auto& v : values)
        html += "<option value='" + safe(v) + "'" + (v == chosen ? " selected" : "") + ">" + safe(v) + "</option>";
    return html;
}

const std::vector<std::string> bloodGroups = {"A+", "A-", "B+", "B-", "AB+", "AB-", "O+", "O-"};
const std::vector<std::string> genders = {"Male", "Female", "Other"};

// The health profile as a small table (seen by the patient and by a doctor of the patient)
std::string healthProfileTable(const std::string& patientId) {
    Rows p = query("SELECT age,gender,blood_group,allergies,conditions,medicines FROM health_profiles WHERE patient_id=?;", {patientId});
    if (p.empty()) return "<p class='empty'>No health profile filled in yet.</p>";
    const char* labels[] = {"Age", "Gender", "Blood group", "Allergies", "Long-term illness", "Current medicines"};
    std::string html = "<table class='plain'>";
    for (int i = 0; i < 6; i++)
        html += std::string("<tr><th>") + labels[i] + "</th><td class='pre'>" + (p[0][i].empty() ? "-" : safe(p[0][i])) + "</td></tr>";
    return html + "</table>";
}

// Family members of a patient who have visited this doctor: their own health profiles
std::string familyBoxes(const std::string& ownerId, const std::string& doctorId) {
    Rows mem = query("SELECT DISTINCT f.id,f.name,f.relation,f.age,f.gender,f.blood_group,f.allergies,f.conditions,f.medicines"
                     " FROM family_members f JOIN appointments a ON a.member_id=f.id JOIN slots s ON s.id=a.slot_id"
                     " WHERE f.owner_id=?1 AND s.doctor_id=?2 AND a.status IN ('requested','confirmed','completed');", {ownerId, doctorId});
    std::string html;
    for (auto& m : mem)
        html += box("Family member: " + safe(m[1]) + (m[2].empty() ? "" : " (" + safe(m[2]) + ")"),
                    memberProfileTable({m[3], m[4], m[5], m[6], m[7], m[8]}));
    return html;
}

void addPatientRoutes(crow::SimpleApp& app) {
#define PATIENT_ONLY                                     \
    auto user = currentUser(req);                        \
    if (user.empty()) return redirect("/login");         \
    if (user[1] != "patient") return redirect("/dashboard");
#define DOCTOR_PAGE                                      \
    auto user = currentUser(req);                        \
    if (user.empty()) return redirect("/login");         \
    if (user[1] != "doctor") return redirect("/dashboard");

    // ---------- 1. My Prescriptions ----------
    CROW_ROUTE(app, "/my-prescriptions")([](const crow::request& req) {
        PATIENT_ONLY
        Rows list = query(
            "SELECT a.id,s.slot_date,d.name,d.specialization,p.diagnosis,p.medicines,COALESCE((SELECT f.name FROM family_members f WHERE f.id=a.member_id),'') FROM prescriptions p"
            " JOIN appointments a ON a.id=p.appointment_id JOIN slots s ON s.id=a.slot_id"
            " JOIN users d ON d.id=s.doctor_id WHERE a.patient_id=?"
            " ORDER BY s.slot_date DESC, s.start_time DESC;", {user[0]});
        std::string body = pageBack("/dashboard", "Home") + "<h2>My Prescriptions</h2>";
        if (list.empty())
            body += "<p>You have no prescriptions yet. After a check-up, your doctor's prescription will appear here.</p>";
        else {
            body += "<table><tr><th>Date</th><th>Doctor</th><th>Diagnosis</th><th>Medicines</th><th></th></tr>";
            for (auto& r : list)
                body += "<tr><td>" + safe(r[1]) + (r[6].empty() ? "" : "<br><small>For: " + safe(r[6]) + "</small>") + "</td><td>" + safe(doctorName(r[2])) + "<br><small>" + safe(r[3]) +
                        "</small></td><td>" + (r[4].empty() ? "-" : safe(r[4])) + "</td><td>" + safe(firstLine(r[5], 60)) +
                        "</td><td><a class='btn small' href='/prescription/" + r[0] + "'>View</a></td></tr>";
            body += "</table>";
        }
        return sitePage(user, body);
    });

    // ---------- 4. Ratings ----------
    CROW_ROUTE(app, "/my-ratings")([](const crow::request& req) {
        PATIENT_ONLY
        Rows list = query(
            "SELECT a.id,s.slot_date,d.name,d.specialization,r.stars,COALESCE(r.comment,'') FROM appointments a"
            " JOIN slots s ON s.id=a.slot_id JOIN users d ON d.id=s.doctor_id"
            " LEFT JOIN ratings r ON r.appointment_id=a.id"
            " WHERE a.patient_id=? AND a.status='completed' ORDER BY s.slot_date DESC, s.start_time DESC;", {user[0]});
        std::string body = pageBack("/dashboard", "Home") + "<h2>My Ratings</h2>";
        if (list.empty())
            body += "<p>After a completed check-up you can rate your doctor here.</p>";
        else {
            body += "<table><tr><th>Date</th><th>Doctor</th><th>Your rating</th><th></th></tr>";
            for (auto& r : list) {
                bool rated = !r[4].empty();
                body += "<tr><td>" + safe(r[1]) + "</td><td>" + safe(doctorName(r[2])) + "<br><small>" + safe(r[3]) + "</small></td><td>" +
                        (rated ? starRow(std::atoi(r[4].c_str())) + (r[5].empty() ? "" : "<br><small>" + safe(r[5]) + "</small>")
                               : "<span class='badge wait'>Not rated yet</span>") +
                        "</td><td><a class='btn small" + std::string(rated ? " light" : "") + "' href='/rate/" + r[0] + "'>" +
                        (rated ? "Change" : "Rate Doctor") + "</a></td></tr>";
            }
            body += "</table>";
        }
        return sitePage(user, body);
    });

    // ---------- 3. Health Profile ----------
    CROW_ROUTE(app, "/health-profile")([](const crow::request& req) {
        PATIENT_ONLY
        Rows p = query("SELECT age,gender,blood_group,allergies,conditions,medicines FROM health_profiles WHERE patient_id=?;", {user[0]});
        std::vector<std::string> v = p.empty() ? std::vector<std::string>{"", "", "", "", "", ""} : p[0];
        std::string note = req.url_params.get("saved") ? "<p class='saved'>Health profile saved.</p>" : "";
        return sitePage(user, pageBack("/dashboard", "Home") + "<h2>My Health Profile</h2>" + note +
            "<p>Fill this in once. Doctors you book can see it, so you do not have to repeat it at every visit.</p>"
            "<form class='pform' method='post' action='/health-profile'>"
            "<label>Age<input type='number' name='age' min='0' max='120' value='" + safe(v[0]) + "'></label>"
            "<label>Gender<select name='gender'>" + optionList(genders, v[1]) + "</select></label>"
            "<label>Blood group<select name='blood_group'>" + optionList(bloodGroups, v[2]) + "</select></label>"
            "<label>Allergies (medicines, food, dust)<textarea name='allergies' rows='3' maxlength='300'>" + safe(v[3]) + "</textarea></label>"
            "<label>Long-term illness (diabetes, blood pressure, asthma)<textarea name='conditions' rows='3' maxlength='300'>" + safe(v[4]) + "</textarea></label>"
            "<label>Medicines you take now<textarea name='medicines' rows='3' maxlength='300'>" + safe(v[5]) + "</textarea></label>"
            "<button>Save Health Profile</button></form>");
    });

    CROW_ROUTE(app, "/health-profile").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        PATIENT_ONLY
        std::string age = field(req, "age"), gender = field(req, "gender"), blood = field(req, "blood_group"),
                    allergies = field(req, "allergies"), conditions = field(req, "conditions"), medicines = field(req, "medicines");
        auto listed = [](const std::vector<std::string>& values, const std::string& x) {
            return x.empty() || std::find(values.begin(), values.end(), x) != values.end();
        };
        if (age.find_first_not_of("0123456789") != std::string::npos || age.size() > 3 || (!age.empty() && std::atoi(age.c_str()) > 120) ||
            !listed(genders, gender) || !listed(bloodGroups, blood) ||
            allergies.size() > 300 || conditions.size() > 300 || medicines.size() > 300)
            return message(400, "Not saved", "Please check the health profile details.");
        query("INSERT INTO health_profiles (patient_id,age,gender,blood_group,allergies,conditions,medicines)"
              " VALUES (?1,?2,?3,?4,?5,?6,?7) ON CONFLICT(patient_id) DO UPDATE SET age=excluded.age, gender=excluded.gender,"
              " blood_group=excluded.blood_group, allergies=excluded.allergies, conditions=excluded.conditions, medicines=excluded.medicines;",
              {user[0], age, gender, blood, allergies, conditions, medicines});
        return redirect("/health-profile?saved=1");
    });

    // ---------- 2. Lab and Test Reports ----------
    CROW_ROUTE(app, "/lab-reports")([](const crow::request& req) {
        PATIENT_ONLY
        Rows doctors = query("SELECT DISTINCT d.id,d.name,d.specialization FROM appointments a JOIN slots s ON s.id=a.slot_id"
                             " JOIN users d ON d.id=s.doctor_id WHERE a.patient_id=? AND a.status IN ('requested','confirmed','completed')"
                             " ORDER BY d.name;", {user[0]});
        std::string note = req.url_params.get("done") ? "<p class='saved'>Report uploaded. Your doctor can see it now.</p>" : "";
        std::string body = pageBack("/dashboard", "Home") + "<h2>Lab &amp; Test Reports</h2>" + note;
        if (doctors.empty())
            body += "<p>Reports are shared with a doctor you have booked. <a href='/doctors'>Book a doctor</a> first.</p>";
        else {
            std::string options;
            for (auto& d : doctors) options += "<option value='" + d[0] + "'>" + safe(doctorName(d[1])) + " (" + safe(d[2]) + ")</option>";
            body += "<p>Upload an old lab or test report (PDF, JPG or PNG, up to 5 MB) and choose the doctor who should see it.</p>"
                    "<form class='pform' method='post' action='/lab-reports' enctype='multipart/form-data'>"
                    "<label>Share with<select name='doctor' required>" + options + "</select></label>"
                    "<label>Report name<input name='title' maxlength='100' required placeholder='Blood test, X-ray ...'></label>"
                    "<label>Note (optional)<input name='note' maxlength='200'></label>"
                    "<label>File<input type='file' name='file' accept='.pdf,.jpg,.jpeg,.png,application/pdf,image/*' required></label>"
                    "<button>Upload Report</button></form>";
        }
        Rows mine = query("SELECT l.id,l.title,l.note,l.uploaded_at,d.name FROM lab_reports l JOIN users d ON d.id=l.doctor_id"
                          " WHERE l.patient_id=? ORDER BY l.id DESC;", {user[0]});
        body += "<h3 class='gap'>My uploaded reports</h3>";
        if (mine.empty()) body += "<p>No reports uploaded yet.</p>";
        else {
            body += "<table><tr><th>Date</th><th>Report</th><th>Shared with</th><th></th></tr>";
            for (auto& r : mine)
                body += "<tr><td>" + safe(r[3].substr(0, 10)) + "</td><td>" + safe(r[1]) + (r[2].empty() ? "" : "<br><small>" + safe(r[2]) + "</small>") +
                        "</td><td>" + safe(doctorName(r[4])) + "</td><td><a class='btn small' href='/lab-file/" + r[0] +
                        "' target='_blank'>View</a> " + actionButton("/lab-reports/delete", r[0], "Delete") + "</td></tr>";
            body += "</table>";
        }
        return sitePage(user, body);
    });

    CROW_ROUTE(app, "/lab-reports").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        PATIENT_ONLY
        Upload up;
        if (!readUpload(req, up)) return message(400, "Not uploaded", "The file could not be read.");
        std::string doctor = up.fields["doctor"], title = up.fields["title"], note = up.fields["note"];
        std::string kind = fileKind(up.file);
        if (title.empty() || title.size() > 100 || note.size() > 200 || doctor.find_first_not_of("0123456789") != std::string::npos || doctor.empty())
            return message(400, "Not uploaded", "Please give the report a name and choose a doctor.");
        if (kind.empty() || up.file.size() > 5u * 1024 * 1024)
            return message(400, "Not uploaded", "Please choose a PDF, JPG or PNG file up to 5 MB.");
        Rows saved = query(
            "INSERT INTO lab_reports (patient_id,doctor_id,title,note,ext)"
            " SELECT ?1,?2,?3,?4,?5 WHERE EXISTS (SELECT 1 FROM appointments a JOIN slots s ON s.id=a.slot_id"
            " WHERE a.patient_id=?1 AND s.doctor_id=?2 AND a.status IN ('requested','confirmed','completed')) RETURNING id;",
            {user[0], doctor, title, note, kind});
        if (saved.empty()) return message(400, "Not uploaded", "You can share reports only with a doctor you have booked.");
        std::filesystem::create_directories("uploads");
        std::ofstream file("uploads/lab_" + saved[0][0] + "." + kind, std::ios::binary);
        if (!file) { query("DELETE FROM lab_reports WHERE id=?;", {saved[0][0]}); return message(500, "Not uploaded", "The file could not be saved."); }
        file.write(up.file.data(), static_cast<std::streamsize>(up.file.size()));
        return redirect("/lab-reports?done=1");
    });

    CROW_ROUTE(app, "/lab-reports/delete").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        PATIENT_ONLY
        Rows r = query("DELETE FROM lab_reports WHERE id=? AND patient_id=? RETURNING id,ext;", {field(req, "id"), user[0]});
        if (!r.empty()) std::filesystem::remove("uploads/lab_" + r[0][0] + "." + r[0][1]);
        return redirect("/lab-reports");
    });

    // The report file: only the patient and the doctor it was shared with
    CROW_ROUTE(app, "/lab-file/<int>")([](const crow::request& req, int id) {
        auto user = currentUser(req);
        if (user.empty()) return redirect("/login");
        Rows r = query("SELECT ext FROM lab_reports WHERE id=?1 AND ((?3='patient' AND patient_id=?2) OR (?3='doctor' AND doctor_id=?2));",
                       {std::to_string(id), user[0], user[1]});
        if (r.empty()) return message(404, "Not found", "This report was not found.");
        std::ifstream file("uploads/lab_" + std::to_string(id) + "." + r[0][0], std::ios::binary);
        if (!file) return message(404, "Not found", "This report was not found.");
        std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        crow::response res(bytes);
        res.set_header("Content-Type", r[0][0] == "pdf" ? "application/pdf" : r[0][0] == "png" ? "image/png" : "image/jpeg");
        res.set_header("Content-Disposition", "inline");
        res.set_header("X-Content-Type-Options", "nosniff");
        res.set_header("Cache-Control", "private, no-store");
        return res;
    });

    // ---------- Doctor: My Patients ----------
    CROW_ROUTE(app, "/doctor/patients")([](const crow::request& req) {
        DOCTOR_PAGE
        Rows list = query(
            "SELECT u.id,u.name,u.phone,COUNT(a.id),MAX(s.slot_date),"
            " (SELECT COUNT(*) FROM lab_reports l WHERE l.patient_id=u.id AND l.doctor_id=?1)"
            " FROM appointments a JOIN slots s ON s.id=a.slot_id JOIN users u ON u.id=a.patient_id"
            " WHERE s.doctor_id=?1 AND a.status IN ('requested','confirmed','completed')"
            " GROUP BY u.id ORDER BY MAX(s.slot_date) DESC;", {user[0]});
        std::string html;
        for (auto& r : list)
            html += "<tr><td>" + safe(r[1]) + "</td><td>" + safe(r[2]) + "</td><td>" + r[3] + "</td><td>" + safe(r[4]) + "</td><td>" +
                    (r[5] == "0" ? "-" : "<span class='badge done'>" + r[5] + "</span>") +
                    "</td><td><a class='btn small' href='/doctor/patient/" + r[0] + "'>Open</a></td></tr>";
        return doctorPage(user, "/doctor/patients", "<h1>My Patients</h1>" + box("Patients who booked you",
            list.empty() ? "<p class='empty'>No patients yet.</p>"
                         : "<table><tr><th>Patient</th><th>Phone</th><th>Visits</th><th>Last visit</th><th>Lab reports</th><th></th></tr>" + html + "</table>"));
    });

    CROW_ROUTE(app, "/doctor/patient/<int>")([](const crow::request& req, int id) {
        DOCTOR_PAGE
        Rows who = query("SELECT u.name,u.phone FROM users u WHERE u.id=?1 AND u.role='patient' AND EXISTS"
                         " (SELECT 1 FROM appointments a JOIN slots s ON s.id=a.slot_id WHERE a.patient_id=?1 AND s.doctor_id=?2"
                         " AND a.status IN ('requested','confirmed','completed'));", {std::to_string(id), user[0]});
        if (who.empty()) return message(404, "Not found", "This patient has not booked you.");
        Rows reports = query("SELECT id,title,note,uploaded_at FROM lab_reports WHERE patient_id=? AND doctor_id=? ORDER BY id DESC;",
                             {std::to_string(id), user[0]});
        std::string rep;
        for (auto& r : reports)
            rep += "<div class='row'><div class='who'><b>" + safe(r[1]) + "</b><small>" + safe(r[3].substr(0, 10)) +
                   (r[2].empty() ? "" : " &middot; " + safe(r[2])) + "</small></div><div class='acts'><a class='btn small' href='/lab-file/" +
                   r[0] + "' target='_blank'>View</a></div></div>";
        Rows visits = query("SELECT a.id,s.slot_date,s.start_time,a.mode,a.reason,a.status,"
                            " EXISTS(SELECT 1 FROM prescriptions p WHERE p.appointment_id=a.id)"
                            " FROM appointments a JOIN slots s ON s.id=a.slot_id WHERE a.patient_id=? AND s.doctor_id=?"
                            " ORDER BY s.slot_date DESC, s.start_time DESC;", {std::to_string(id), user[0]});
        std::string vis;
        for (auto& v : visits)
            vis += "<div class='row'><div class='who'><b>" + safe(v[1]) + ", " + safe(v[2]) + "</b><small>" +
                   (v[3] == "online" ? "Video" : "Clinic visit") + " &middot; " + safe(v[4]) + " &middot; " + safe(v[5]) +
                   "</small></div><div class='acts'>" + (v[5] == "completed" ? rxButton(v[0], v[6] == "1") : std::string()) + "</div></div>";
        return doctorPage(user, "/doctor/patients",
            backPill("/doctor/patients", "My Patients") + "<h1>" + safe(who[0][0]) + "</h1><p>" + safe(who[0][1]) + "</p>" +
            box("Health profile", healthProfileTable(std::to_string(id))) + familyBoxes(std::to_string(id), user[0]) +
            box("Lab and test reports shared with you", rep.empty() ? "<p class='empty'>No reports shared.</p>" : rep) +
            box("Visits with you", vis));
    });
#undef PATIENT_ONLY
#undef DOCTOR_PAGE
}
