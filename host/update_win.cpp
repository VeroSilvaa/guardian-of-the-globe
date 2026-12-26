// Windows, opened with no launcher: before the game starts, asks GitHub whether the fork has a newer version (docs/FORK-WINDOWS.md, "Atualizacao").
// What to ask comes from "atualizar.ini" beside the program, which scripts/windows/compilar.ps1 writes:
//   repositorio = VeroSilvaa/guardian-of-the-globe
//   branch      = windows-3-jogadores
//   versao      = <the commit this program was built from>
//   projeto     = <the folder with Compilar.cmd>
//   pular       = <a commit the player chose to skip>
// The program holds code of the game, so nothing built is downloaded: "Atualizar" runs scripts/windows/atualizar.ps1, which takes the new source and
// compiles it again on this PC, then opens the game. No file, no network or no answer within a few seconds: the game opens as always. PS2_UPDATE=0 skips it.
#ifdef _WIN32
#include "update_win.hpp"

#include "ps2/os.hpp"

#include <windows.h>
#include <commctrl.h>
#include <winhttp.h>

#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

namespace ps2::host {
namespace {

namespace fs = std::filesystem;

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) s.pop_back();
    std::size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
}

std::map<std::string, std::string> read_ini(const fs::path &file) {
    std::map<std::string, std::string> v;
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);) {
        if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF) line = line.substr(3);  // BOM
        const std::size_t eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        v[trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
    }
    return v;
}

void write_skip(const fs::path &file, const std::string &sha) {
    std::ifstream in(file);
    std::stringstream out;
    bool written = false;
    for (std::string line; std::getline(in, line);) {
        if (trim(line).rfind("pular", 0) == 0) {
            if (!written) out << "pular = " << sha << "\n";
            written = true;
            continue;
        }
        out << trim(line) << "\n";
    }
    if (!written) out << "pular = " << sha << "\n";
    in.close();
    std::ofstream(file, std::ios::trunc) << out.str();
}

// GET https://api.github.com<path>; empty when anything fails
std::string github(const std::wstring &path) {
    std::string body;
    HINTERNET session = WinHttpOpen(L"gotg-fork-update", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return body;
    WinHttpSetTimeouts(session, 2000, 2000, 3000, 3000);
    if (HINTERNET connect = WinHttpConnect(session, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0)) {
        if (HINTERNET request = WinHttpOpenRequest(connect, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)) {
            const wchar_t *headers = L"Accept: application/vnd.github+json\r\n";
            DWORD status = 0, size = sizeof status;
            if (WinHttpSendRequest(request, headers, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(request, nullptr) &&
                WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) &&
                status == 200) {
                for (DWORD n = 0; WinHttpQueryDataAvailable(request, &n) && n && body.size() < (1u << 20);) {
                    std::string part(n, '\0');
                    DWORD got = 0;
                    if (!WinHttpReadData(request, part.data(), n, &got) || !got) break;
                    body.append(part.data(), got);
                }
            }
            WinHttpCloseHandle(request);
        }
        WinHttpCloseHandle(connect);
    }
    WinHttpCloseHandle(session);
    return body;
}

// the first "key": "text" of a JSON answer (the commit's own sha comes first, its message is the first "message")
std::string json_text(const std::string &json, const std::string &key) {
    const std::size_t at = json.find("\"" + key + "\"");
    if (at == std::string::npos) return {};
    std::size_t i = json.find('"', json.find(':', at) + 1);
    if (i == std::string::npos) return {};
    std::string out;
    for (++i; i < json.size() && json[i] != '"'; ++i) {
        if (json[i] != '\\' || i + 1 >= json.size()) { out += json[i]; continue; }
        const char e = json[++i];
        if (e == 'n') out += '\n';
        else if (e == 't') out += ' ';
        else if (e == 'u' && i + 4 < json.size()) {  // ç and the like, enough for Portuguese
            const unsigned code = static_cast<unsigned>(std::stoul(json.substr(i + 1, 4), nullptr, 16));
            i += 4;
            if (code < 0x80) out += static_cast<char>(code);
            else if (code < 0x800) out += static_cast<char>(0xC0 | code >> 6), out += static_cast<char>(0x80 | (code & 0x3F));
            else out += static_cast<char>(0xE0 | code >> 12), out += static_cast<char>(0x80 | (code >> 6 & 0x3F)), out += static_cast<char>(0x80 | (code & 0x3F));
        } else out += e;
    }
    return out;
}

enum class Choice { skip, update, later };

Choice ask(const std::string &text) {
    const std::wstring body = os::path(text).wstring();
    using Fn = HRESULT(WINAPI *)(const TASKDIALOGCONFIG *, int *, int *, BOOL *);
    if (HMODULE comctl = LoadLibraryW(L"comctl32.dll"))
        if (auto dialog = reinterpret_cast<Fn>(reinterpret_cast<void *>(GetProcAddress(comctl, "TaskDialogIndirect")))) {
            const TASKDIALOG_BUTTON buttons[] = {{1001, L"Atualizar\nBaixa a versão nova e compila de novo (alguns minutos)"},
                                                 {1002, L"Pular\nAbre o jogo e não pergunta mais por esta versão"}};
            TASKDIALOGCONFIG c{};
            c.cbSize = sizeof c;
            c.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION;
            c.pszWindowTitle = L"Ben 10";
            c.pszMainIcon = TD_INFORMATION_ICON;
            c.pszMainInstruction = L"Há uma versão nova do jogo";
            c.pszContent = body.c_str();
            c.cButtons = 2;
            c.pButtons = buttons;
            c.nDefaultButton = 1001;
            int pressed = 0;
            if (SUCCEEDED(dialog(&c, &pressed, nullptr, nullptr)))
                return pressed == 1001 ? Choice::update : pressed == 1002 ? Choice::skip : Choice::later;
        }
    const std::wstring plain = body + L"\n\nSim: atualizar agora (compila de novo).\nNão: pular esta versão.";
    const int r = MessageBoxW(nullptr, plain.c_str(), L"Ben 10: há uma versão nova", MB_YESNOCANCEL | MB_ICONINFORMATION);
    return r == IDYES ? Choice::update : r == IDNO ? Choice::skip : Choice::later;
}

}  // namespace

bool offer_update(const fs::path &here) {
    if (os::env("PS2_UPDATE") == "0") return false;
    const fs::path file = here / "atualizar.ini";
    std::error_code error;
    if (!fs::exists(file, error)) return false;
    auto v = read_ini(file);
    const std::string repo = v["repositorio"], branch = v["branch"], mine = v["versao"], project = v["projeto"];
    if (repo.empty() || branch.empty() || project.empty()) return false;
    const std::string json = github(os::path("/repos/" + repo + "/commits/" + branch).wstring());
    const std::string sha = json_text(json, "sha");
    if (sha.size() != 40) {
        std::fprintf(stderr, "[update] %s (%s): no answer from GitHub, the game opens as it is\n", repo.c_str(), branch.c_str());
        return false;
    }
    if (sha == mine || sha == v["pular"]) {
        std::fprintf(stderr, "[update] %s (%s): %s\n", repo.c_str(), branch.c_str(), sha == mine ? "this is the newest version" : "the newest version was skipped");
        return false;
    }
    std::string message = json_text(json, "message");
    if (message.size() > 600) message = message.substr(0, 600) + "...";
    const std::string text = repo + " (" + branch + ")\n\nVersão nova: " + sha.substr(0, 7) + (mine.empty() ? "" : "\nEsta: " + mine.substr(0, 7)) +
                             "\n\n" + message;
    const Choice choice = ask(text);
    if (choice == Choice::skip) {
        write_skip(file, sha);
        std::fprintf(stderr, "[update] version %s skipped\n", sha.substr(0, 7).c_str());
        return false;
    }
    if (choice == Choice::later) return false;
    const fs::path script = os::path(project) / "scripts" / "windows" / "atualizar.ps1";
    if (!fs::exists(script, error)) {
        MessageBoxW(nullptr, (L"Não achei o atualizador:\n" + script.wstring()).c_str(), L"Ben 10", MB_OK | MB_ICONWARNING);
        return false;
    }
    std::wstring command = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File \"" + script.wstring() + L"\" -Esperar " + std::to_wstring(GetCurrentProcessId()) +
                           L" -Versao " + os::path(sha).wstring();
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, os::path(project).wstring().c_str(), &si, &pi)) {
        MessageBoxW(nullptr, L"Não foi possível abrir o atualizador.", L"Ben 10", MB_OK | MB_ICONWARNING);
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    std::fprintf(stderr, "[update] updating to %s: the game closes and opens again when it is compiled\n", sha.substr(0, 7).c_str());
    return true;
}

}  // namespace ps2::host
#endif
