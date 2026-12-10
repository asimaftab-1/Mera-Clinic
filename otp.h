// otp.h - email verification (OTP) for new accounts.
// The account is NOT created until the 6-digit code from the email is typed correctly.
// Email is sent with curl (built into Windows 10/11) through the clinic's Gmail SMTP settings.
// If email settings are not saved, "demo mode": the code is printed in the app's black window.
#pragma once
#include <thread>
#include <cstdio>
#include <cstdlib>

struct PendingReg {
    std::vector<std::string> values;   // role,name,email,phone,hash,specialization,pmdc,status
    std::string otpHash;
    long expires = 0, lastSent = 0;
    int tries = 0, sends = 0;
};
std::map<std::string, PendingReg> g_pending;
std::mutex g_pendingMutex;

long nowSec() { return (long)std::chrono::duration_cast<std::chrono::seconds>(
    std::chrono::system_clock::now().time_since_epoch()).count(); }

std::string otpHashOf(const std::string& code) {
    unsigned char out[32];
    crypto_generichash(out, sizeof out, (const unsigned char*)code.data(), code.size(), nullptr, 0);
    char hex[65];
    sodium_bin2hex(hex, sizeof hex, out, sizeof out);
    return hex;
}

std::string newOtp() {
    char b[8];
    snprintf(b, sizeof b, "%06u", (unsigned)randombytes_uniform(1000000));
    return b;
}

std::string newPendingToken() {
    unsigned char r[16]; randombytes_buf(r, sizeof r);
    char hex[33]; sodium_bin2hex(hex, sizeof hex, r, sizeof r);
    return hex;
}

bool safeMailText(const std::string& s, bool allowSpace = false) {
    if (s.empty() || s.size() > 100) return false;
    for (unsigned char c : s)
        if (!(std::isalnum(c) || c == '@' || c == '.' || c == '-' || c == '_' || c == '+' || (allowSpace && c == ' '))) return false;
    return true;
}

bool smtpConfigured() {
    return safeMailText(setting("smtp_user", "")) && !setting("smtp_pass", "").empty();
}

std::string oneLine(const std::string& s) {
    std::string o;
    for (unsigned char c : s) o += (c < 32 ? ' ' : (char)c);
    return o;
}

// Sends one plain-text mail in the background (curl + Gmail SMTP). Always also prints a note in the console.
void sendMail(const std::string& to, const std::string& subject, const std::string& body) {
    std::cout << "\n[Mera Clinic] Email to " << to << " | " << subject << "\n" << std::flush;
    if (!smtpConfigured() || !safeMailText(to)) return;
    std::string user = setting("smtp_user", ""), pass, rawPass = setting("smtp_pass", "");
    for (char c : rawPass) if (c != ' ') pass += c;
    if (!safeMailText(pass)) return;
    std::string host = setting("smtp_host", "smtp.gmail.com");
    if (!safeMailText(host)) host = "smtp.gmail.com";
    std::string subj = oneLine(subject), text = body;
    std::thread([=] {
        std::string id = newPendingToken();
        std::string mailFile = "otp_" + id + ".txt", cfgFile = "otp_" + id + ".cfg";
        {
            std::ofstream m(mailFile, std::ios::binary);
            m << "From: Mera Clinic <" << user << ">\r\nTo: " << to << "\r\nSubject: " << subj << "\r\n"
              << "Content-Type: text/plain; charset=utf-8\r\n\r\n" << text << "\r\n";
            std::ofstream c(cfgFile);
            c << "url = \"smtps://" << host << ":465\"\nmail-from = \"" << user << "\"\nmail-rcpt = \"" << to
              << "\"\nuser = \"" << user << ":" << pass << "\"\nupload-file = \"" << mailFile << "\"\nssl-reqd\nsilent\nshow-error\nmax-time = 25\n";
        }
        int rc = std::system(("curl -K " + cfgFile).c_str());
        if (rc != 0) std::cout << "[Mera Clinic] Email could not be sent (check Admin > Settings).\n" << std::flush;
        std::remove(mailFile.c_str()); std::remove(cfgFile.c_str());
    }).detach();
}

void sendOtpMail(const std::string& to, const std::string& code) {
    std::cout << "\n[Mera Clinic] Verification code for " << to << " : " << code << "\n" << std::flush;
    sendMail(to, "Your Mera Clinic verification code",
        "Your Mera Clinic verification code is " + code + "\r\n\r\nIt works for 10 minutes. If you did not try to register, ignore this email.");
}

// Sent when the admin approves a doctor (admin may take days, so the doctor gets told)
void sendApprovalMail(const std::string& to, const std::string& name, const std::string& code) {
    sendMail(to, "Your Mera Clinic doctor account is approved",
        "Assalam o Alaikum Dr. " + oneLine(name) + ",\r\n\r\n"
        "Thank you for joining Mera Clinic. Your email is verified, your PMDC details were checked by our admin, "
        "and your doctor account has been approved.\r\n\r\n"
        "Your Doctor ID: " + code + "\r\n\r\n"
        "You can now log in, complete your profile, add your time slots and start seeing patients.\r\n\r\n"
        "Mera Clinic");
}

// The "Thank you for joining!" page shown after the email code is accepted
crow::response joinedPage(const std::string& role) {
    bool doc = role == "doctor";
    std::string steps =
        "<div class='okstep'><b>&#10003;</b>Registered</div><div class='okstep'><b>&#10003;</b>Email verified</div>";
    steps += doc ? "<div class='okstep now'><b>&#8987;</b>Admin review</div><div class='okstep next'><b>4</b>Start seeing patients</div>"
                 : "<div class='okstep'><b>&#10003;</b>Account ready</div><div class='okstep now'><b>&#9825;</b>Book your doctor</div>";
    std::string confetti;
    const char* cols[] = {"#14b8a6", "#f59e0b", "#22c55e", "#f472b6", "#60a5fa", "#a78bfa"};
    for (int i = 0; i < 26; i++)
        confetti += "<i style='left:" + std::to_string(3 + i * 3.7) + "%;background:" + cols[i % 6] + ";animation-delay:" +
                    std::to_string((i * 37 % 100) / 40.0) + "s;animation-duration:" + std::to_string(2.6 + (i * 13 % 10) / 6.0) + "s'></i>";
    std::string html =
        "<!DOCTYPE html><html lang='en'><head><meta charset='UTF-8'><meta name='viewport' content='width=device-width, initial-scale=1'>"
        "<title>Thank you for joining - Mera Clinic</title><link rel='stylesheet' href='/style.css'></head>"
        "<body class='okbody'><div class='okconf'>" + confetti + "</div><main class='okcard'>"
        "<a class='oklogo' href='/'>Mera<span>Clinic</span></a>"
        "<div class='oktick'><svg viewBox='0 0 52 52'><path d='M14 27l8 8 16-17'/></svg></div>"
        "<h1>Thank you for joining!</h1><p class='oksub'>Your email is verified and your account is created.</p>"
        "<div class='oksteps'>" + steps + "</div>" +
        (doc ? "<div class='okpill'>Almost there &mdash; waiting for admin approval</div>"
               "<p class='oknote'>We will send an email to you as soon as the admin approves your account.</p>"
               "<div class='okwait'><b>While you wait, get ready:</b><br>&#9744; A clear profile photo<br>"
               "&#9744; Your clinic address and timings<br>&#9744; Your consultation fee</div>"
             : "<div class='okpill good'>You can log in right now</div>") +
        "<div class='okbtns'>" + std::string(doc ? "" : "<a class='okbtn' href='/login'>Log in now</a>") +
        "<a class='okbtn" + (doc ? "" : " o") + "' href='/'>Back to Home</a></div></main></body></html>";
    crow::response res(200, addSiteScript(html));
    res.set_header("Content-Type", "text/html; charset=utf-8");
    res.set_header("Cache-Control", "no-store");
    return res;
}

crow::response verifyPage(const std::string& token, const std::string& error, const std::string& info) {
    std::string email, note;
    {
        std::lock_guard<std::mutex> g(g_pendingMutex);
        auto it = g_pending.find(token);
        if (it == g_pending.end()) return message(400, "Link expired", "This verification has expired. Please register again.");
        email = it->second.values[2];
    }
    std::string page = readPage("verify.html");
    replaceText(page, "<!--EMAIL-->", safe(email));
    replaceText(page, "<!--ERROR-->", error.empty() ? "" : "<div class='err'>" + safe(error) + "</div>");
    note = info;
    if (!smtpConfigured() && info.empty())
        note = "Demo mode: the clinic has no email account saved yet, so the code is shown in the app's black window (console).";
    replaceText(page, "<!--INFO-->", note.empty() ? "" : "<div class='infomsg'>" + safe(note) + "</div>");
    replaceAll(page, "<!--TOKEN-->", token);
    crow::response res(error.empty() ? 200 : 400, addSiteScript(page));
    res.set_header("Content-Type", "text/html; charset=utf-8");
    res.set_header("Cache-Control", "no-store");
    return res;
}

// Called by /register after all checks passed. Keeps the details only in memory.
crow::response startVerification(const std::vector<std::string>& values) {
    std::string otp = newOtp(), token = newPendingToken();
    {
        std::lock_guard<std::mutex> g(g_pendingMutex);
        long now = nowSec();
        for (auto it = g_pending.begin(); it != g_pending.end();)
            it = (it->second.expires < now - 600) ? g_pending.erase(it) : std::next(it);
        // one waiting registration per email
        for (auto it = g_pending.begin(); it != g_pending.end();)
            it = (it->second.values[2] == values[2]) ? g_pending.erase(it) : std::next(it);
        if (g_pending.size() > 500) return message(503, "Busy", "Too many registrations right now. Please try later.");
        PendingReg p; p.values = values; p.otpHash = otpHashOf(otp);
        p.expires = now + 600; p.lastSent = now; p.sends = 1;
        g_pending[token] = p;
    }
    sendOtpMail(values[2], otp);
    return verifyPage(token, "", "");
}

crow::response finishOwner(const std::vector<std::string>& v);   // clinic.h

void addOtpRoutes(crow::SimpleApp& app) {
    CROW_ROUTE(app, "/verify-email").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto form = req.get_body_params();
        const char* t = form.get("t"); const char* c = form.get("code");
        std::string token = t ? t : "", code = c ? c : "";
        std::vector<std::string> values;
        {
            std::lock_guard<std::mutex> g(g_pendingMutex);
            auto it = g_pending.find(token);
            if (it == g_pending.end()) return message(400, "Link expired", "This verification has expired. Please register again.");
            PendingReg& p = it->second;
            if (nowSec() > p.expires) { g_pending.erase(it); return message(400, "Code expired", "The code expired. Please register again."); }
            if (p.tries >= 5) { g_pending.erase(it); return message(429, "Too many tries", "Too many wrong codes. Please register again."); }
            if (code.size() != 6 || otpHashOf(code) != p.otpHash) {
                p.tries++;
                // fallthrough to the page below (outside the lock)
                values.clear();
            } else { values = p.values; g_pending.erase(it); }
        }
        if (values.empty()) return verifyPage(token, "That code is not correct. Please check your email and try again.", "");
        if (values[0] == "owner") return finishOwner(values);
        int result = saveUser(values);
        if (result == SQLITE_CONSTRAINT)
            return message(409, "Already registered", "This email or phone number is already used.");
        if (result != SQLITE_DONE) return message(500, "Error", "Could not save. Please try again.");
        std::string role = values[0];
        logActivity(values[1], "Verified email and registered as " + role);
        return joinedPage(role);
    });

    CROW_ROUTE(app, "/verify-email/resend").methods(crow::HTTPMethod::Post)([](const crow::request& req) {
        auto form = req.get_body_params();
        const char* t = form.get("t");
        std::string token = t ? t : "", to, code = newOtp(), err;
        {
            std::lock_guard<std::mutex> g(g_pendingMutex);
            auto it = g_pending.find(token);
            if (it == g_pending.end()) return message(400, "Link expired", "This verification has expired. Please register again.");
            PendingReg& p = it->second; long now = nowSec();
            if (now - p.lastSent < 60) err = "Please wait a minute before asking for a new code.";
            else if (p.sends >= 5) err = "Too many codes sent. Please register again later.";
            else { p.otpHash = otpHashOf(code); p.expires = now + 600; p.lastSent = now; p.sends++; p.tries = 0; to = p.values[2]; }
        }
        if (!err.empty()) return verifyPage(token, err, "");
        sendOtpMail(to, code);
        return verifyPage(token, "", "A new code was sent.");
    });
}
