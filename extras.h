// Doctor photos and patient ratings
// (included by main.cpp after sitePage(), doctorName() and appointments.h)
#pragma once

void addExtraRoutes(crow::SimpleApp& app) {
    // A doctor's profile picture
    CROW_ROUTE(app, "/photo/<int>")([](int id) {
        Rows p = query("SELECT photo FROM users WHERE id=? AND role='doctor' AND photo IS NOT NULL;", {std::to_string(id)});
        if (p.empty()) return message(404, "Not found", "No photo.");
        std::ifstream file("uploads/doctor_" + std::to_string(id) + ".jpg", std::ios::binary);
        if (!file) return message(404, "Not found", "No photo.");
        std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        crow::response res(bytes);
        res.set_header("Content-Type", "image/jpeg");
        res.set_header("Cache-Control", "public, max-age=86400");
        return res;
    });

    // The patient rates a doctor after a completed check-up
    CROW_ROUTE(app, "/rate/<int>")([](const crow::request& req, int id) {
        auto user = currentUser(req);
        if (user.empty()) return redirect("/login");
        if (user[1] != "patient") return redirect("/dashboard");
        Rows a = query("SELECT d.name,s.slot_date,r.stars,COALESCE(r.comment,'') FROM appointments a"
                       " JOIN slots s ON s.id=a.slot_id JOIN users d ON d.id=s.doctor_id"
                       " LEFT JOIN ratings r ON r.appointment_id=a.id"
                       " WHERE a.id=? AND a.patient_id=? AND a.status='completed';", {std::to_string(id), user[0]});
        if (a.empty()) return message(404, "Not found", "You can rate a doctor after a completed check-up.");
        int old = std::atoi(a[0][2].c_str());
        std::string stars;
        for (int i = 5; i >= 1; i--)
            stars += "<input type='radio' name='stars' id='s" + std::to_string(i) + "' value='" + std::to_string(i) + "'" +
                     (i == old ? " checked" : "") + " required><label for='s" + std::to_string(i) + "' title='" +
                     std::to_string(i) + " stars'>&#9733;</label>";
        return sitePage(user, backPill("/my-appointments", "My Appointments") + "<h2>Rate " +
            safe(doctorName(a[0][0])) + "</h2><p>Check-up on " + safe(a[0][1]) + "</p>"
            "<form class='ratebox' method='post' action='/rate/" + std::to_string(id) + "'>"
            "<div class='starpick'>" + stars + "</div>"
            "<label>Your comment (optional)<textarea name='comment' rows='4' maxlength='300' "
            "placeholder='How was your visit?'>" + safe(a[0][3]) + "</textarea></label><button>Save Rating</button></form>");
    });

    CROW_ROUTE(app, "/rate/<int>").methods(crow::HTTPMethod::Post)([](const crow::request& req, int id) {
        auto user = currentUser(req);
        if (user.empty()) return redirect("/login");
        if (user[1] != "patient") return redirect("/dashboard");
        std::string stars = field(req, "stars"), comment = field(req, "comment");
        if (stars.size() != 1 || stars[0] < '1' || stars[0] > '5' || comment.size() > 300)
            return message(400, "Not saved", "Please choose 1 to 5 stars and keep the comment short.");
        Rows saved = query(
            "INSERT INTO ratings (appointment_id,doctor_id,patient_id,stars,comment)"
            " SELECT a.id,s.doctor_id,a.patient_id,?3,?4 FROM appointments a JOIN slots s ON s.id=a.slot_id"
            " WHERE a.id=?1 AND a.patient_id=?2 AND a.status='completed'"
            " ON CONFLICT(appointment_id) DO UPDATE SET stars=excluded.stars, comment=excluded.comment RETURNING id;",
            {std::to_string(id), user[0], stars, comment});
        if (saved.empty()) return message(404, "Not found", "You can rate a doctor after a completed check-up.");
        return redirect("/my-appointments");
    });
}
