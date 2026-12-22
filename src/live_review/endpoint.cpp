#include "ergo/live_review/transport.h"

#include <cctype>
#include <string>

namespace ergo::live_review {

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool is_loopback_host(const std::string& host) {
    if (host == "localhost" || host == "[::1]") return true;
    if (host.rfind("127.", 0) == 0) {
        for (const char c : host) {
            if (!(std::isdigit(static_cast<unsigned char>(c)) || c == '.')) return false;
        }
        return true;
    }
    return false;
}

bool valid_host(const std::string& host) {
    if (host.empty()) return false;
    if (host.front() == '[') return host.back() == ']' && host.size() > 2;
    for (const char c : host) {
        const auto u = static_cast<unsigned char>(c);
        if (!(std::isalnum(u) || c == '.' || c == '-' || c == '_')) return false;
    }
    return true;
}

} // namespace

EndpointCheck check_endpoint(std::string_view url) {
    if (url.empty()) return EndpointCheck::Empty;
    for (const char c : url) {
        const auto u = static_cast<unsigned char>(c);
        if (u <= 0x20 || u == 0x7F) return EndpointCheck::BadHost;
    }
    const std::string text = lower(url);
    bool https = false;
    std::size_t rest = 0;
    if (text.rfind("https://", 0) == 0) {
        https = true;
        rest  = 8;
    } else if (text.rfind("http://", 0) == 0) {
        rest = 7;
    } else {
        return EndpointCheck::BadScheme;
    }
    if (text.find_first_of("?#") != std::string::npos) return EndpointCheck::QueryOrFragment;
    const std::size_t slash = text.find('/', rest);
    const std::string authority = text.substr(rest, slash == std::string::npos ? std::string::npos : slash - rest);
    if (authority.find('@') != std::string::npos) return EndpointCheck::Credentials;
    std::string host = authority;
    if (!host.empty() && host.front() == '[') {
        const std::size_t close = host.find(']');
        if (close == std::string::npos) return EndpointCheck::BadHost;
        const std::string port = host.substr(close + 1);
        host = host.substr(0, close + 1);
        if (!port.empty() && (port.front() != ':' || port.size() < 2)) return EndpointCheck::BadHost;
        for (std::size_t i = 1; i < port.size(); ++i) {
            if (!std::isdigit(static_cast<unsigned char>(port[i]))) return EndpointCheck::BadHost;
        }
    } else {
        const std::size_t colon = host.find(':');
        if (colon != std::string::npos) {
            const std::string port = host.substr(colon + 1);
            host = host.substr(0, colon);
            if (port.empty()) return EndpointCheck::BadHost;
            for (const char c : port) {
                if (!std::isdigit(static_cast<unsigned char>(c))) return EndpointCheck::BadHost;
            }
        }
    }
    if (!valid_host(host)) return EndpointCheck::BadHost;
    if (!https && !is_loopback_host(host)) return EndpointCheck::HttpNotLoopback;
    return EndpointCheck::Ok;
}

std::string revision_tasks_url(std::string_view base_url, std::string_view project_id) {
    if (check_endpoint(base_url) != EndpointCheck::Ok) return {};
    if (project_id.empty() || project_id.size() > 128) return {};
    for (const char c : project_id) {
        const auto u = static_cast<unsigned char>(c);
        if (!(std::isalnum(u) || c == '-' || c == '_')) return {};
    }
    std::string url(base_url);
    while (!url.empty() && url.back() == '/') url.pop_back();
    url += "/api/projects/";
    url.append(project_id.data(), project_id.size());
    url += "/revision-tasks";
    return url;
}

} // namespace ergo::live_review
