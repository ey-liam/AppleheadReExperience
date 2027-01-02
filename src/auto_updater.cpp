#include "auto_updater.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <tuple>
#include <vector>

#include "version.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>
#else
#include <cstdio>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace applehead::updater {

namespace {

bool HasNonEmptyEnv(const char* name) {
#ifdef _WIN32
  char* buf = nullptr;
  size_t len = 0;
  if (_dupenv_s(&buf, &len, name) == 0 && buf != nullptr) {
    const bool ok = (*buf != '\0' && std::string(buf) != "0");
    std::free(buf);
    return ok;
  }
  return false;
#else
  const char* v = std::getenv(name);
  return v != nullptr && *v != '\0' && std::string(v) != "0";
#endif
}

std::tuple<int, int, int, int> ParseSemVerRank(std::string s) {
  while (!s.empty() && (s.front() == 'v' || s.front() == 'V' || std::isspace(static_cast<unsigned char>(s.front())))) {
    s.erase(s.begin());
  }
  int maj = 0;
  int min = 0;
  int pat = 0;
  int pre_rank = 100;
  const size_t dash = s.find('-');
  const std::string core = (dash == std::string::npos) ? s : s.substr(0, dash);
  const size_t d1 = core.find('.');
  const size_t d2 = (d1 == std::string::npos) ? std::string::npos : core.find('.', d1 + 1);
  if (d1 != std::string::npos) {
    std::from_chars(core.data(), core.data() + d1, maj);
    const size_t end1 = (d2 == std::string::npos) ? core.size() : d2;
    std::from_chars(core.data() + d1 + 1, core.data() + end1, min);
    if (d2 != std::string::npos) {
      std::from_chars(core.data() + d2 + 1, core.data() + core.size(), pat);
    }
  } else {
    std::from_chars(core.data(), core.data() + core.size(), maj);
  }
  if (dash != std::string::npos) {
    std::string pre = s.substr(dash + 1);
    std::transform(pre.begin(), pre.end(), pre.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (pre.find("alpha") != std::string::npos) {
      pre_rank = 10;
    } else if (pre.find("beta") != std::string::npos) {
      pre_rank = 50;
    } else {
      pre_rank = 80;
    }
  }
  return {maj, min, pat, pre_rank};
}

std::string ExtractJsonStringField(const std::string& json, const std::string& key,
                                   size_t start_pos = 0) {
  const std::string needle = "\"" + key + "\"";
  size_t pos = json.find(needle, start_pos);
  if (pos == std::string::npos) return {};
  pos = json.find(':', pos + needle.size());
  if (pos == std::string::npos) return {};
  pos = json.find('"', pos + 1);
  if (pos == std::string::npos) return {};
  ++pos;
  std::string out;
  while (pos < json.size()) {
    const char c = json[pos++];
    if (c == '\\' && pos < json.size()) {
      out.push_back(json[pos++]);
    } else if (c == '"') {
      break;
    } else {
      out.push_back(c);
    }
  }
  return out;
}

#ifdef _WIN32
bool WinHttpFetchToBuffer(const std::wstring& url, std::string& out_body, std::string& out_err) {
  URL_COMPONENTS uc{};
  uc.dwStructSize = sizeof(uc);
  wchar_t host[256] = {};
  wchar_t path[1024] = {};
  uc.lpszHostName = host;
  uc.dwHostNameLength = static_cast<DWORD>(std::size(host));
  uc.lpszUrlPath = path;
  uc.dwUrlPathLength = static_cast<DWORD>(std::size(path));
  if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) {
    out_err = "Invalid release URL";
    return false;
  }

  HINTERNET h_session = WinHttpOpen(L"AppleheadReExperience-Updater/1.0",
                                    WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!h_session) {
    out_err = "WinHttpOpen failed";
    return false;
  }
  WinHttpSetTimeouts(h_session, 6000, 6000, 10000, 15000);

  HINTERNET h_connect = WinHttpConnect(h_session, host, uc.nPort, 0);
  if (!h_connect) {
    WinHttpCloseHandle(h_session);
    out_err = "Could not connect to GitHub";
    return false;
  }

  const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
  HINTERNET h_req = WinHttpOpenRequest(h_connect, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
  if (!h_req) {
    WinHttpCloseHandle(h_connect);
    WinHttpCloseHandle(h_session);
    out_err = "WinHttpOpenRequest failed";
    return false;
  }

  const wchar_t* hdrs = L"Accept: application/vnd.github+json\r\n";
  BOOL ok = WinHttpSendRequest(h_req, hdrs, static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
  if (ok) ok = WinHttpReceiveResponse(h_req, nullptr);

  DWORD status_code = 0;
  DWORD status_sz = sizeof(status_code);
  if (ok) {
    WinHttpQueryHeaders(h_req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_sz,
                        WINHTTP_NO_HEADER_INDEX);
  }
  if (!ok || status_code != 200) {
    WinHttpCloseHandle(h_req);
    WinHttpCloseHandle(h_connect);
    WinHttpCloseHandle(h_session);
    out_err = (status_code == 404) ? "No published releases yet" : "HTTP status " + std::to_string(status_code);
    return false;
  }

  out_body.clear();
  DWORD avail = 0;
  while (WinHttpQueryDataAvailable(h_req, &avail) && avail > 0) {
    std::vector<char> chunk(avail);
    DWORD got = 0;
    if (!WinHttpReadData(h_req, chunk.data(), avail, &got) || got == 0) break;
    out_body.append(chunk.data(), got);
    if (out_body.size() > 2 * 1024 * 1024) break;
  }

  WinHttpCloseHandle(h_req);
  WinHttpCloseHandle(h_connect);
  WinHttpCloseHandle(h_session);
  return !out_body.empty();
}

bool WinHttpDownloadToFile(const std::wstring& url, const std::filesystem::path& dst_file,
                           const std::atomic<bool>& cancel,
                           const std::function<void(int)>& on_progress, std::string& out_err) {
  URL_COMPONENTS uc{};
  uc.dwStructSize = sizeof(uc);
  wchar_t host[256] = {};
  wchar_t path[2048] = {};
  uc.lpszHostName = host;
  uc.dwHostNameLength = static_cast<DWORD>(std::size(host));
  uc.lpszUrlPath = path;
  uc.dwUrlPathLength = static_cast<DWORD>(std::size(path));
  if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) {
    out_err = "Invalid asset URL";
    return false;
  }

  HINTERNET h_session = WinHttpOpen(L"AppleheadReExperience-Updater/1.0",
                                    WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!h_session) {
    out_err = "WinHttpOpen failed";
    return false;
  }

  HINTERNET h_connect = WinHttpConnect(h_session, host, uc.nPort, 0);
  if (!h_connect) {
    WinHttpCloseHandle(h_session);
    out_err = "Connection failed";
    return false;
  }

  const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
  HINTERNET h_req = WinHttpOpenRequest(h_connect, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
  if (!h_req) {
    WinHttpCloseHandle(h_connect);
    WinHttpCloseHandle(h_session);
    out_err = "OpenRequest failed";
    return false;
  }

  BOOL ok = WinHttpSendRequest(h_req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0,
                               0, 0);
  if (ok) ok = WinHttpReceiveResponse(h_req, nullptr);

  DWORD status_code = 0;
  DWORD status_sz = sizeof(status_code);
  if (ok) {
    WinHttpQueryHeaders(h_req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_sz,
                        WINHTTP_NO_HEADER_INDEX);
  }
  if (!ok || status_code != 200) {
    WinHttpCloseHandle(h_req);
    WinHttpCloseHandle(h_connect);
    WinHttpCloseHandle(h_session);
    out_err = "Download HTTP " + std::to_string(status_code);
    return false;
  }

  wchar_t cl_buf[64] = {};
  DWORD cl_sz = sizeof(cl_buf);
  uint64_t total_bytes = 0;
  if (WinHttpQueryHeaders(h_req, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                          cl_buf, &cl_sz, WINHTTP_NO_HEADER_INDEX)) {
    total_bytes = std::wcstoull(cl_buf, nullptr, 10);
  }

  std::error_code ec;
  std::filesystem::create_directories(dst_file.parent_path(), ec);
  std::ofstream out(dst_file, std::ios::binary | std::ios::trunc);
  if (!out.is_open()) {
    WinHttpCloseHandle(h_req);
    WinHttpCloseHandle(h_connect);
    WinHttpCloseHandle(h_session);
    out_err = "Cannot write staging zip";
    return false;
  }

  uint64_t downloaded = 0;
  std::vector<char> chunk(64 * 1024);
  DWORD avail = 0;
  while (!cancel.load(std::memory_order_relaxed) &&
         WinHttpQueryDataAvailable(h_req, &avail) && avail > 0) {
    const DWORD to_read = std::min<DWORD>(avail, static_cast<DWORD>(chunk.size()));
    DWORD got = 0;
    if (!WinHttpReadData(h_req, chunk.data(), to_read, &got) || got == 0) break;
    out.write(chunk.data(), got);
    downloaded += got;
    if (total_bytes > 0 && on_progress) {
      on_progress(static_cast<int>(std::min<uint64_t>(95, (downloaded * 95) / total_bytes)));
    }
  }
  out.close();

  WinHttpCloseHandle(h_req);
  WinHttpCloseHandle(h_connect);
  WinHttpCloseHandle(h_session);

  if (cancel.load(std::memory_order_relaxed) || downloaded == 0) {
    out_err = "Download interrupted";
    return false;
  }
  return true;
}

std::wstring Utf8ToWide(const std::string& s) {
  if (s.empty()) return {};
  const int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  if (len <= 0) return {};
  std::wstring out(static_cast<size_t>(len), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
  return out;
}
#else
bool PosixCurlFetchToBuffer(const char* url, std::string& out_body, std::string& out_err) {
  int pipefd[2];
  if (pipe(pipefd) != 0) {
    out_err = "pipe failed";
    return false;
  }
  pid_t pid = fork();
  if (pid < 0) {
    close(pipefd[0]);
    close(pipefd[1]);
    out_err = "fork failed";
    return false;
  }
  if (pid == 0) {
    close(pipefd[0]);
    dup2(pipefd[1], STDOUT_FILENO);
    close(pipefd[1]);
    char* const argv[] = {const_cast<char*>("curl"),   const_cast<char*>("-fsSL"),
                          const_cast<char*>("--max-time"), const_cast<char*>("15"),
                          const_cast<char*>(url),    nullptr};
    execvp("curl", argv);
    _exit(127);
  }
  close(pipefd[1]);
  out_body.clear();
  char buf[4096];
  ssize_t n = 0;
  while ((n = read(pipefd[0], buf, sizeof(buf))) > 0) {
    out_body.append(buf, static_cast<size_t>(n));
    if (out_body.size() > 2 * 1024 * 1024) break;
  }
  close(pipefd[0]);
  int status = 0;
  waitpid(pid, &status, 0);
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || out_body.empty()) {
    out_err = "curl release fetch failed";
    return false;
  }
  return true;
}
#endif

}

bool IsManagedByRecompLauncher() {
  return HasNonEmptyEnv("RECOMPLAUNCHER") || HasNonEmptyEnv("RECOMPLAUNCHER_DATA") ||
         HasNonEmptyEnv("QUIVERLAUNCHER") || HasNonEmptyEnv("QUIVER_DATA");
}

bool ShouldSkipOwnLauncherByEnv() {
  return HasNonEmptyEnv("RECOMPLAUNCHER") || HasNonEmptyEnv("QUIVERLAUNCHER");
}

AutoUpdater::AutoUpdater() {
  if (IsManagedByRecompLauncher()) {
    snap_.phase = UpdatePhase::kManagedByLauncher;
  }
}

AutoUpdater::~AutoUpdater() {
  cancel_.store(true, std::memory_order_relaxed);
  JoinWorker();
}

void AutoUpdater::JoinWorker() {
  if (worker_.joinable()) {
    worker_.join();
  }
}

UpdateSnapshot AutoUpdater::GetSnapshot() const {
  std::lock_guard<std::mutex> lk(mtx_);
  return snap_;
}

void AutoUpdater::StartBackgroundCheck() {
  if (IsManagedByRecompLauncher()) {
    std::lock_guard<std::mutex> lk(mtx_);
    snap_.phase = UpdatePhase::kManagedByLauncher;
    return;
  }
  {
    std::lock_guard<std::mutex> lk(mtx_);
    if (snap_.phase == UpdatePhase::kChecking || snap_.phase == UpdatePhase::kDownloading) {
      return;
    }
    snap_.phase = UpdatePhase::kChecking;
    snap_.error_message.clear();
  }
  JoinWorker();
  cancel_.store(false, std::memory_order_relaxed);
  worker_ = std::thread([this]() {
    std::string body;
    std::string err;
#ifdef _WIN32
    const std::wstring api_url =
        L"https://api.github.com/repos/ey-liam/AppleheadReExperience/releases/latest";
    if (!WinHttpFetchToBuffer(api_url, body, err)) {
#else
    const char* api_url =
        "https://api.github.com/repos/ey-liam/AppleheadReExperience/releases/latest";
    if (!PosixCurlFetchToBuffer(api_url, body, err)) {
#endif
      std::lock_guard<std::mutex> lk(mtx_);
      if (err == "No published releases yet") {
        snap_.phase = UpdatePhase::kUpToDate;
      } else {
        snap_.phase = UpdatePhase::kError;
        snap_.error_message = err;
      }
      return;
    }

    const std::string tag = ExtractJsonStringField(body, "tag_name");
    const std::string html_url = ExtractJsonStringField(body, "html_url");
    std::string zip_url;
    std::string zip_name;
    std::string fallback_zip_url;
    std::string fallback_zip_name;
#ifdef _WIN32
    const char* plat_token = "win64";
#elif defined(__APPLE__)
    const char* plat_token = "macos";
#else
    const char* plat_token = "linux";
#endif
    size_t search_pos = 0;
    while (true) {
      const size_t dl_pos = body.find("\"browser_download_url\"", search_pos);
      if (dl_pos == std::string::npos) break;
      const std::string cand_url = ExtractJsonStringField(body, "browser_download_url", dl_pos);
      search_pos = dl_pos + 22;
      std::string lower = cand_url;
      std::transform(lower.begin(), lower.end(), lower.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      if (lower.ends_with(".zip") || lower.ends_with(".tar.gz") || lower.ends_with(".tgz")) {
        const size_t slash = cand_url.find_last_of('/');
        const std::string cname = (slash != std::string::npos) ? cand_url.substr(slash + 1) : "update.zip";
        if (lower.find(plat_token) != std::string::npos) {
          zip_url = cand_url;
          zip_name = cname;
          break;
        }
        if (fallback_zip_url.empty()) {
          fallback_zip_url = cand_url;
          fallback_zip_name = cname;
        }
      }
    }
    if (zip_url.empty()) {
      zip_url = fallback_zip_url;
      zip_name = fallback_zip_name;
    }

    std::lock_guard<std::mutex> lk(mtx_);
    snap_.latest_tag = tag;
    snap_.release_url = html_url;
    snap_.asset_url = zip_url;
    snap_.asset_name = zip_name;

    if (tag.empty()) {
      snap_.phase = UpdatePhase::kUpToDate;
      return;
    }
    const auto cur_rank = ParseSemVerRank(APPLEHEAD_VERSION_STR);
    const auto rel_rank = ParseSemVerRank(tag);
    const bool newer =
        APPLEHEAD_IS_PUBLIC_RELEASE
            ? (rel_rank > cur_rank)
            : (std::make_tuple(std::get<0>(rel_rank), std::get<1>(rel_rank), std::get<2>(rel_rank)) >
               std::make_tuple(std::get<0>(cur_rank), std::get<1>(cur_rank), std::get<2>(cur_rank)));
    snap_.phase = newer ? UpdatePhase::kUpdateAvailable : UpdatePhase::kUpToDate;
  });
}

void AutoUpdater::StartDownloadAndStage(const std::filesystem::path& exe_dir) {
  if (IsManagedByRecompLauncher()) return;
  std::string asset_url;
  {
    std::lock_guard<std::mutex> lk(mtx_);
    if (snap_.phase != UpdatePhase::kUpdateAvailable || snap_.asset_url.empty()) {
      return;
    }
    asset_url = snap_.asset_url;
    snap_.phase = UpdatePhase::kDownloading;
    snap_.progress_percent = 2;
    snap_.error_message.clear();
  }
  JoinWorker();
  cancel_.store(false, std::memory_order_relaxed);
  worker_ = std::thread([this, exe_dir, asset_url]() {
#ifdef _WIN32
    std::error_code ec;
    const auto stage_dir = exe_dir / "update_staging";
    std::filesystem::remove_all(stage_dir, ec);
    std::filesystem::create_directories(stage_dir / "extracted", ec);
    const auto zip_path = stage_dir / "update.zip";

    std::string err;
    const bool ok = WinHttpDownloadToFile(
        Utf8ToWide(asset_url), zip_path, cancel_,
        [this](int pct) {
          std::lock_guard<std::mutex> lk(mtx_);
          snap_.progress_percent = pct;
        },
        err);
    if (!ok) {
      std::lock_guard<std::mutex> lk(mtx_);
      snap_.phase = UpdatePhase::kError;
      snap_.error_message = err;
      return;
    }

    const std::wstring tar_cmd = L"tar.exe -xf \"" + zip_path.wstring() + L"\" -C \"" +
                                 (stage_dir / "extracted").wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::wstring mut_cmd = tar_cmd;
    if (!CreateProcessW(nullptr, mut_cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &si, &pi)) {
      std::lock_guard<std::mutex> lk(mtx_);
      snap_.phase = UpdatePhase::kError;
      snap_.error_message = "Could not extract update archive";
      return;
    }
    WaitForSingleObject(pi.hProcess, 60000);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (exit_code != 0) {
      std::lock_guard<std::mutex> lk(mtx_);
      snap_.phase = UpdatePhase::kError;
      snap_.error_message = "Archive extraction failed";
      return;
    }

    const auto cmd_path = stage_dir / "apply_update.cmd";
    {
      std::ofstream bat(cmd_path, std::ios::trunc);
      bat << "@echo off\r\n";
      bat << "ping 127.0.0.1 -n 3 >nul\r\n";
      bat << "xcopy /E /Y /I \"%~dp0extracted\\*\" \"%~dp0..\\\" >nul\r\n";
      bat << "start \"\" \"%~dp0..\\Applehead Re-Experience.exe\"\r\n";
      bat << "rmdir /S /Q \"%~dp0\"\r\n";
    }

    std::lock_guard<std::mutex> lk(mtx_);
    snap_.progress_percent = 100;
    snap_.phase = UpdatePhase::kReadyToRestart;
#else
    (void)exe_dir;
    std::string rel_url;
    {
      std::lock_guard<std::mutex> lk(mtx_);
      rel_url = snap_.release_url;
    }
    if (!rel_url.empty()) {
#ifdef __APPLE__
      const char* tool = "open";
#else
      const char* tool = "xdg-open";
#endif
      pid_t pid = fork();
      if (pid == 0) {
        char* const argv[] = {const_cast<char*>(tool), const_cast<char*>(rel_url.c_str()),
                              nullptr};
        execvp(tool, argv);
        _exit(127);
      }
    }
    std::lock_guard<std::mutex> lk(mtx_);
    snap_.phase = UpdatePhase::kUpdateAvailable;
    snap_.progress_percent = 0;
#endif
  });
}

bool AutoUpdater::LaunchStagedUpdateAndQuit(const std::filesystem::path& exe_dir) {
#ifdef _WIN32
  const auto cmd_path = exe_dir / "update_staging" / "apply_update.cmd";
  std::error_code ec;
  if (!std::filesystem::exists(cmd_path, ec)) {
    return false;
  }
  const HINSTANCE res = ShellExecuteW(nullptr, L"open", cmd_path.c_str(), nullptr,
                                      exe_dir.c_str(), SW_HIDE);
  return reinterpret_cast<intptr_t>(res) > 32;
#else
  (void)exe_dir;
  return false;
#endif
}

}
