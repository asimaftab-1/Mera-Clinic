// Data for the public home page and the doctor cards: real doctors, numbers, ratings and photos
// (included by main.cpp after query(), safe() and doctorName())
#pragma once
#include <filesystem>
#include <fstream>

std::string urlEncode(const std::string& text) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += static_cast<char>(c);
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

// "Ali Ahsan Khan" becomes "Ali A."
std::string shortName(const std::string& name) {
    size_t space = name.find(' ');
    if (space == std::string::npos) return name;
    std::string first = name.substr(0, space);
    size_t next = name.find_first_not_of(' ', space);
    if (next != std::string::npos && static_cast<unsigned char>(name[next]) < 128 && std::isalpha(static_cast<unsigned char>(name[next])))
        return first + " " + static_cast<char>(std::toupper(static_cast<unsigned char>(name[next]))) + ".";
    return first;
}

std::string starRow(int count) {
    std::string html = "<span class='hm-stars'>";
    for (int i = 1; i <= 5; i++) html += i <= count ? "&#9733;" : "<i>&#9733;</i>";
    return html + "</span>";
}

// ----- Photos: the browser sends a small JPEG as base64 text -----
std::string base64Decode(const std::string& text) {
    static const std::string chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int value = 0, bits = -8;
    for (unsigned char c : text) {
        size_t at = chars.find(static_cast<char>(c));
        if (at == std::string::npos) continue;
        value = (value << 6) + static_cast<int>(at);
        bits += 6;
        if (bits >= 0) { out += static_cast<char>((value >> bits) & 0xFF); bits -= 8; }
    }
    return out;
}

// Saves the picture only if it really is a small JPEG
bool saveDoctorPhoto(const std::string& doctorId, const std::string& base64) {
    std::string bytes = base64Decode(base64);
    if (bytes.size() < 4 || bytes.size() > 300000) return false;
    if (static_cast<unsigned char>(bytes[0]) != 0xFF || static_cast<unsigned char>(bytes[1]) != 0xD8 ||
        static_cast<unsigned char>(bytes[2]) != 0xFF) return false;
    std::filesystem::create_directories("uploads");
    std::ofstream file("uploads/doctor_" + doctorId + ".jpg", std::ios::binary);
    if (!file) return false;
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    file.close();
    query("UPDATE users SET photo=strftime('%s','now') WHERE id=?;", {doctorId});
    return true;
}

// ----- Doctors -----
// d: 0 id, 1 code, 2 name, 3 specialization, 4 qualification, 5 experience, 6 photo,
//    7 average rating, 8 number of ratings, 9 fee, 10 address, 11 timings
Rows activeDoctors(const std::string& speciality, int limit) {
    std::string sql =
        "SELECT u.id,u.doctor_code,u.name,u.specialization,COALESCE(u.qualification,''),COALESCE(u.experience,''),"
        " COALESCE(u.photo,''),"
        " (SELECT CASE WHEN COUNT(*)=0 THEN '' ELSE printf('%.1f',AVG(stars)) END FROM ratings r WHERE r.doctor_id=u.id),"
        " (SELECT COUNT(*) FROM ratings r WHERE r.doctor_id=u.id),"
        " COALESCE(u.fee,''),COALESCE(u.clinic_address,''),COALESCE(u.timings,'')"
        " FROM users u WHERE u.role='doctor' AND u.status='active'";
    if (!speciality.empty()) sql += " AND lower(u.specialization)=lower(?1)";
    sql += " ORDER BY u.name LIMIT " + std::to_string(limit) + ";";
    return speciality.empty() ? query(sql) : query(sql, {speciality});
}

std::string defaultAvatar() {
    return "<svg viewBox='0 0 64 64' aria-hidden='true'><rect width='64' height='64' fill='#ccfbf1'/>"
           "<path d='M8 64c0-14 11-22 24-22s24 8 24 22z' fill='#fff'/><path d='M26 44l6 10 6-10z' fill='#14b8a6'/>"
           "<circle cx='32' cy='28' r='12' fill='#99f6e4' stroke='#0f766e' stroke-width='2'/></svg>";
}

// One doctor card. With an address it gets a Book button and the fee and timings.
std::string doctorCard(const std::vector<std::string>& d, const std::string& bookAddress) {
    std::string photo = d[6].empty() ? defaultAvatar()
                                     : "<img src='/photo/" + d[0] + "?v=" + safe(d[6]) + "' alt=''>";
    std::string html = "<div class='hm-dcard'><div class='hm-ph'>" + photo + "</div><b>" + safe(doctorName(d[2])) +
                       "</b><span class='hm-sp'>" + safe(d[3]) + "</span>";
    if (!d[4].empty()) html += "<small>" + safe(d[4]) + "</small>";
    if (!d[5].empty()) html += "<small>" + safe(d[5]) + " years experience</small>";
    if (d[8] != "0") {
        int rounded = static_cast<int>(std::atof(d[7].c_str()) + 0.5);
        html += "<div class='hm-rt'>" + starRow(rounded) + " <em>" + safe(d[7]) + "</em><small>(" + d[8] + ")</small></div>";
    } else html += "<div class='hm-rt hm-new'>New on Mera Clinic</div>";
    if (!bookAddress.empty()) {
        if (!d[9].empty()) html += "<small>Fee: Rs. " + safe(d[9]) + "</small>";
        if (!d[10].empty()) html += "<small>" + safe(d[10]) + "</small>";
        if (!d[11].empty()) html += "<small>" + safe(d[11]) + "</small>";
    }
    html += "<div class='hm-reg'>&#10003; Registered &middot; " + safe(d[1]) + "</div>";
    if (!bookAddress.empty()) html += "<a class='btn' href='" + bookAddress + "'>Book Appointment</a>";
    return html + "</div>";
}

// ----- The home page -----
std::string patientTiles() {
    auto icon = [](const std::string& body) {
        return "<svg viewBox='0 0 64 64' fill='none' stroke='#0f766e' stroke-width='3' stroke-linecap='round' stroke-linejoin='round' aria-hidden='true'>" + body + "</svg>";
    };
    auto tile = [&](const std::string& link, const std::string& svg, const std::string& title) {
        return "<a class='tile' href='" + link + "'><div>" + svg + "</div><b>" + title + "</b></a>";
    };
    return "<div class='tiles'>" +
        tile("/my-prescriptions", icon("<rect x='14' y='8' width='36' height='48' rx='6' fill='#fff'/><path d='M22 22h20M22 31h20M22 40h12'/><path d='M40 44l8 8M48 44l-8 8' stroke='#16a34a'/>"), "My Prescriptions") +
        tile("/lab-reports", icon("<path d='M24 8h16M27 8v18L13 50c-2 4 1 7 5 7h28c4 0 7-3 5-7L37 26V8' fill='#fff'/><path d='M20 40h24l6 11c1 2 0 3-2 3H16c-2 0-3-1-2-3z' fill='#4ade80'/>"), "Lab &amp; Test Reports") +
        tile("/health-profile", icon("<circle cx='32' cy='20' r='11' fill='#fff'/><path d='M10 56c0-13 10-21 22-21s22 8 22 21z' fill='#fff'/><path d='M32 41v10M27 46h10' stroke='#16a34a'/>"), "Health Profile") +
        tile("/my-ratings", icon("<path d='M32 6l7.5 16 17.5 2-13 12 3.5 17.5L32 44.5 16.5 53.5 20 36 7 24l17.5-2z' fill='#fff'/><path d='M32 20l3 7 7 .6-5.3 4.7 1.6 7L32 35.6 25.700 39.300l1.600-7L22 27.600 29 27z' fill='#4ade80' stroke='none'/>"), "Ratings") +
        "</div>\n";
}

void swapMarker(std::string& page, const std::string& marker, const std::string& html) {
    size_t at = page.find(marker);
    if (at != std::string::npos) page.replace(at, marker.size(), html);
}

std::string fillHome(std::string page, const std::vector<std::string>& user) {
    // Numbers: only real ones, and only when there is at least one doctor
    std::string stats;
    Rows n = query(
        "SELECT (SELECT COUNT(*) FROM users WHERE role='doctor' AND status='active'),"
        " (SELECT COUNT(*) FROM users WHERE role='patient'),"
        " (SELECT COUNT(*) FROM appointments WHERE status='completed'),"
        " (SELECT CASE WHEN COUNT(*)=0 THEN '' ELSE printf('%.1f',AVG(stars)) END FROM ratings);");
    if (!n.empty() && n[0][0] != "0") {
        auto box = [](const std::string& number, const std::string& label) {
            return "<div><b>" + number + "</b>" + label + "</div>";
        };
        stats = "<div class='hm-stats'>" + box(n[0][0], n[0][0] == "1" ? "Doctor" : "Doctors") +
                box(n[0][1], n[0][1] == "1" ? "Patient" : "Patients") + box(n[0][2], "Check-ups completed") +
                (n[0][3].empty() ? "" : box(n[0][3] + " &#9733;", "Average rating")) + "</div>";
    }
    swapMarker(page, "<!--STATS-->", stats);

    Rows clinic = clinicRow();
    std::string doctors = "<div class='hm-band'><h2>" + (clinic.empty() ? std::string("Our Doctors") : safe(clinic[0][0])) + "</h2>" +
        (clinic.empty() ? "" : "<p class='hm-lead'>" + safe(clinic[0][3]) + ", " + safe(clinic[0][1]) + " &middot; " + safe(clinic[0][2]) + "</p>");
    Rows list = activeDoctors("", 8);
    if (list.empty())
        doctors += "<p class='hm-lead'>This website is not set up yet. The clinic owner can register the clinic to begin.</p>"
                   "<p><a class='hm-link' href='/register-clinic'>Register your clinic &rarr;</a></p>";
    else {
        doctors += "<p class='hm-lead'>Our doctors</p><div class='hm-dgrid'>";
        for (auto& d : list) doctors += doctorCard(d, "");
        doctors += "</div><p class='hm-more'><a class='hm-link' href='/doctors'>See all doctors and book &rarr;</a></p>";
    }
    swapMarker(page, "<!--DOCTORS-->", doctors + "</div>");

    std::string specs;
    Rows s = query("SELECT specialization FROM users WHERE role='doctor' AND status='active'"
                   " GROUP BY lower(specialization) ORDER BY COUNT(*) DESC, specialization LIMIT 12;");
    for (auto& row : s)
        specs += "<a class='hm-chip' href='/doctors?spec=" + urlEncode(row[0]) + "'>" + safe(row[0]) + "</a>";
    swapMarker(page, "<!--SPECS-->", specs.empty() ? "" :
        "<div class='hm-band'><h2>Find a doctor by speciality</h2><div class='hm-chips'>" + specs + "</div></div>");

    std::string reviews;
    Rows r = query("SELECT r.stars,r.comment,pt.name,d.name FROM ratings r JOIN users pt ON pt.id=r.patient_id"
                   " JOIN users d ON d.id=r.doctor_id WHERE r.comment<>'' ORDER BY r.id DESC LIMIT 3;");
    for (auto& row : r)
        reviews += "<div class='hm-rev'>" + starRow(std::atoi(row[0].c_str())) + "<p>&ldquo;" + safe(row[1]) +
                   "&rdquo;</p><b>" + safe(shortName(row[2])) + "</b><small>about " + safe(doctorName(row[3])) + "</small></div>";
    swapMarker(page, "<!--REVIEWS-->", reviews.empty() ? "" :
        "<div class='hm-band hm-alt'><h2>What patients say</h2><div class='hm-revs'>" + reviews + "</div></div>");

    // Patients get their own four boxes. Visitors keep the general ones.
    size_t t1 = page.find("<!--TILES-->"), t2 = page.find("<!--/TILES-->");
    if (t1 != std::string::npos && t2 != std::string::npos) {
        if (!user.empty() && user[1] == "patient") page.replace(t1, t2 + 13 - t1, patientTiles());
        else { page.erase(t2, 13); page.erase(t1, 12); }
    }

    // The register bar is only for visitors who are not logged in
    size_t start = page.find("<!--CTA-->"), end = page.find("<!--/CTA-->");
    if (start != std::string::npos && end != std::string::npos) {
        if (user.empty()) { page.erase(end, 11); page.erase(start, 10); }
        else page.erase(start, end + 11 - start);
    }
    return page;
}
