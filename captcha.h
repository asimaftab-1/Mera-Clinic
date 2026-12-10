// captcha.h - the "Security check" picture on the Login and Register pages.
// The answer is kept only on the server. The browser gets a picture and a random ticket.
#pragma once

struct CaptchaEntry {
    std::string answer;
    std::chrono::steady_clock::time_point made;
};
std::map<std::string, CaptchaEntry> captchas;
std::mutex captchaLock;

std::string randomAnswer() {
    // No 0/O, 1/I/L: they look too alike
    const std::string letters = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";
    std::string answer;
    for (int i = 0; i < 5; i++) answer += letters[randombytes_uniform((uint32_t)letters.size())];
    return answer;
}

// Makes a new ticket with a new answer. Old unused tickets (10 minutes) are removed.
std::string newCaptcha() {
    unsigned char bytes[16];
    char token[33];
    randombytes_buf(bytes, sizeof bytes);
    sodium_bin2hex(token, sizeof token, bytes, sizeof bytes);
    std::lock_guard<std::mutex> guard(captchaLock);
    auto now = std::chrono::steady_clock::now();
    for (auto it = captchas.begin(); it != captchas.end();)
        it = (now - it->second.made > std::chrono::minutes(10)) ? captchas.erase(it) : std::next(it);
    if (captchas.size() > 5000) captchas.clear();
    captchas[token] = {randomAnswer(), now};
    return token;
}

// Gives the same ticket a fresh answer (refresh button)
bool refreshCaptcha(const std::string& token) {
    std::lock_guard<std::mutex> guard(captchaLock);
    auto found = captchas.find(token);
    if (found == captchas.end()) return false;
    found->second = {randomAnswer(), std::chrono::steady_clock::now()};
    return true;
}

// A ticket works only once, right or wrong
bool checkCaptcha(const std::string& token, std::string typed) {
    std::lock_guard<std::mutex> guard(captchaLock);
    auto found = captchas.find(token);
    if (found == captchas.end()) return false;
    std::string answer = found->second.answer;
    bool fresh = std::chrono::steady_clock::now() - found->second.made < std::chrono::minutes(10);
    captchas.erase(found);
    std::string clean;
    for (char c : typed) if (!std::isspace((unsigned char)c)) clean += (char)std::toupper((unsigned char)c);
    return fresh && clean == answer;
}

int randomBelow(int n) { return (int)randombytes_uniform((uint32_t)n); }

// Draws the picture as SVG: coloured, tilted characters, curved lines and dots
std::string captchaSvg(const std::string& token) {
    std::string answer;
    {
        std::lock_guard<std::mutex> guard(captchaLock);
        auto found = captchas.find(token);
        if (found == captchas.end()) return "";
        answer = found->second.answer;
    }
    const char* colors[] = {"#0f766e", "#16a34a", "#0b2e2b", "#0d9488", "#15803d"};
    std::vector<std::string> letters;
    for (size_t i = 0; i < answer.size(); i++) {
        int x = 12 + (int)i * 34 + randomBelow(6), y = 38 + randomBelow(8) - 4, tilt = randomBelow(31) - 15;
        letters.push_back("<text x='" + std::to_string(x) + "' y='" + std::to_string(y) + "' fill='" +
            colors[randomBelow(5)] + "' transform='rotate(" + std::to_string(tilt) + " " + std::to_string(x + 10) +
            " 28)'>" + std::string(1, answer[i]) + "</text>");
    }
    // Different order in the file than on the picture
    for (size_t i = letters.size() - 1; i > 0; i--) std::swap(letters[i], letters[randomBelow((int)i + 1)]);

    std::string svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 190 56' width='190' height='56'>"
        "<rect width='190' height='56' rx='8' fill='#ecfdf5'/>";
    for (int i = 0; i < 3; i++) {
        svg += "<path d='M0 " + std::to_string(8 + randomBelow(40)) + " Q" + std::to_string(40 + randomBelow(40)) + " " +
            std::to_string(randomBelow(56)) + " " + std::to_string(90 + randomBelow(30)) + " " +
            std::to_string(8 + randomBelow(40)) + " T190 " + std::to_string(8 + randomBelow(40)) +
            "' stroke='" + (i % 2 ? "#a7f3d0" : "#5eead4") + "' stroke-width='2' fill='none'/>";
    }
    svg += "<g font-family='Georgia,serif' font-size='32' font-weight='bold'>";
    for (auto& l : letters) svg += l;
    svg += "</g>";
    for (int i = 0; i < 12; i++)
        svg += "<circle cx='" + std::to_string(randomBelow(190)) + "' cy='" + std::to_string(randomBelow(56)) +
               "' r='1.6' fill='" + colors[randomBelow(5)] + "'/>";
    return svg + "</svg>";
}

// Text safe to put inside a JavaScript string in the page
std::string jsText(const std::string& text) {
    std::string out;
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == ' ' || c == '@' || c == '.' || c == '-' || c == '_' || c == '+' || c >= 128) out += (char)c;
        else { char buffer[8]; snprintf(buffer, sizeof buffer, "\\x%02x", c); out += buffer; }
    }
    return out;
}

// Fills the placeholders of login.html / register.html
// fields: values to put back into the boxes after a mistake (never the password)
crow::response authPage(const std::string& file, const std::string& error,
                        const std::map<std::string, std::string>& fields) {
    std::string page = readPage(file);
    std::string token = newCaptcha();
    replaceText(page, "<!--CAPTCHA-->",
        "<img id='capimg' class='capimg' width='190' height='56' alt='Security check picture' src='/captcha/" + token + "'>"
        "<button type='button' class='refresh' title='New picture' onclick='newCaptcha()'>&#8635;</button>"
        "<input type='hidden' name='captcha_token' id='captoken' value='" + token + "'>");
    replaceText(page, "<!--ERROR-->", error.empty() ? "" : "<div class='err'>" + safe(error) + "</div>");
    auto email = fields.find("email");
    replaceText(page, "<!--EMAIL-->", email == fields.end() ? "" : safe(email->second));
    std::string script;
    for (auto& f : fields)
        script += "var e=document.getElementsByName('" + f.first + "')[0];if(e)e.value='" + jsText(f.second) + "';";
    if (fields.count("role")) script += "setRole(document.getElementById('role').value);";
    replaceText(page, "<!--PREFILL-->", fields.empty() ? "" : "<script>" + script + "</script>");
    hideClinicLinks(page);
    crow::response res(error.empty() ? 200 : 400, addSiteScript(page));
    res.set_header("Content-Type", "text/html; charset=utf-8");
    res.set_header("Cache-Control", "no-store");
    return res;
}

void addCaptchaRoutes(crow::SimpleApp& app) {
    CROW_ROUTE(app, "/captcha/<string>")([](const crow::request& req, const std::string& token) {
        if (req.url_params.get("new")) refreshCaptcha(token);
        std::string svg = captchaSvg(token);
        if (svg.empty()) return crow::response(404);
        crow::response res(svg);
        res.set_header("Content-Type", "image/svg+xml");
        res.set_header("Cache-Control", "no-store");
        return res;
    });
}
