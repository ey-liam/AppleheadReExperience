#include "runtime_prereqs.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <rex/logging/log_category.h>

#include "webcam_tracker.h"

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
#include <dlfcn.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace applehead::prereqs {

namespace {

constexpr const char* kUrlVcRedistX64 = "https://aka.ms/vs/17/release/vc_redist.x64.exe";
constexpr const char* kPageVcRedist =
    "https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist";

constexpr const char* kPageVulkan = "https://vulkan.lunarg.com/sdk/home";

constexpr const char* kUrlKinectSdk18 =
    "https://download.microsoft.com/download/e/1/d/e1dec243-0389-4a23-87bf-f47de869fc1a/"
    "KinectSDK-v1.8-Setup.exe";
constexpr const char* kPageKinectSdk18 =
    "https://www.microsoft.com/en-us/download/details.aspx?id=40278";

constexpr const char* kUrlKinectSdk20 =
    "https://download.microsoft.com/download/f/2/d/f2d1012e-3bc6-49c5-b8b3-5acff58af7b8/"
    "KinectSDK-v2.0_1409-Setup.exe";
constexpr const char* kPageKinectSdk20 =
    "https://www.microsoft.com/en-us/download/details.aspx?id=44561";

constexpr const char* kPageWebcamAi = "https://github.com/microsoft/onnxruntime/releases/tag/v1.20.1";
constexpr const char* kUrlMoveNetModel =
    "https://github.com/VexorstudioitsVexorOpenSource/LegacySensorOpenSource/raw/main/"
    "LEGACY%20SENSOR%20FILES/PC/MoveNet_MultiPose_Lightning_256.onnx";

#ifdef _WIN32
constexpr const char* kUrlOrtArchive =
    "https://github.com/microsoft/onnxruntime/releases/download/v1.20.1/"
    "onnxruntime-win-x64-1.20.1.zip";
constexpr const char* kOrtLibEntry = "onnxruntime-win-x64-1.20.1/lib/onnxruntime.dll";
constexpr const char* kOrtLibOut = "onnxruntime.dll";
#elif defined(__APPLE__)
constexpr const char* kUrlOrtArchive =
    "https://github.com/microsoft/onnxruntime/releases/download/v1.20.1/"
    "onnxruntime-osx-arm64-1.20.1.tgz";
constexpr const char* kOrtLibEntry = "onnxruntime-osx-arm64-1.20.1/lib/libonnxruntime.1.20.1.dylib";
constexpr const char* kOrtLibOut = "libonnxruntime.dylib";
#else
constexpr const char* kUrlOrtArchive =
    "https://github.com/microsoft/onnxruntime/releases/download/v1.20.1/"
    "onnxruntime-linux-x64-1.20.1.tgz";
constexpr const char* kOrtLibEntry = "onnxruntime-linux-x64-1.20.1/lib/libonnxruntime.so.1.20.1";
constexpr const char* kOrtLibOut = "libonnxruntime.so";
#endif

constexpr const char* kPageLegacySensor = "https://itsvexor.github.io/LegacySensor/";

struct RuntimeItemState {
  PrereqState detected_state = PrereqState::kMissing;
  PrereqState busy_state = PrereqState::kMissing;
  bool busy = false;
  int progress_pct = 0;
  std::string detail;
};

struct PrereqManagerState {
  std::mutex mtx;
  std::filesystem::path data_root;
  std::filesystem::path exe_dir;
  std::array<RuntimeItemState, 6> items{};
  std::atomic<bool> shutting_down{false};
  std::mutex worker_mtx;
  std::vector<std::thread> workers;
};

PrereqManagerState& State() {
  static PrereqManagerState s;
  return s;
}

std::string ToLowerAscii(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

bool ContainsInsensitive(const std::string& hay, const std::string& needle) {
  return ToLowerAscii(hay).find(ToLowerAscii(needle)) != std::string::npos;
}

#ifdef _WIN32

std::wstring Utf8ToWide(const std::string& u8) {
  if (u8.empty()) return {};
  const int need = MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()),
                                       nullptr, 0);
  if (need <= 0) return {};
  std::wstring out(static_cast<size_t>(need), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()), out.data(), need);
  return out;
}

std::string WideToUtf8(const wchar_t* w) {
  if (!w || !*w) return {};
  const int need = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
  if (need <= 1) return {};
  std::string out(static_cast<size_t>(need - 1), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), need, nullptr, nullptr);
  return out;
}

std::filesystem::path System32Dir() {
  wchar_t buf[MAX_PATH] = {};
  const UINT len = GetSystemDirectoryW(buf, MAX_PATH);
  if (len == 0 || len >= MAX_PATH) {
    return L"C:\\Windows\\System32";
  }
  return std::filesystem::path(buf);
}

bool HasSystemDll(const wchar_t* dll_name) {
  std::error_code ec;
  return std::filesystem::is_regular_file(System32Dir() / dll_name, ec);
}

bool CheckVc2015X64Reg() {
  HKEY hkey = nullptr;
  if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                    L"SOFTWARE\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\X64", 0, KEY_READ,
                    &hkey) != ERROR_SUCCESS) {
    return false;
  }
  DWORD installed = 0;
  DWORD sz = sizeof(installed);
  DWORD type = 0;
  const LONG q = RegQueryValueExW(hkey, L"Installed", nullptr, &type,
                                  reinterpret_cast<LPBYTE>(&installed), &sz);
  RegCloseKey(hkey);
  return q == ERROR_SUCCESS && type == REG_DWORD && installed == 1u;
}

bool CheckUninstallHiveMatch(const std::vector<std::string>& required_substrings) {
  const std::array<const wchar_t*, 2> roots = {
      L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
      L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
  };
  const std::array<HKEY, 2> hives = {HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER};

  for (HKEY hive : hives) {
    for (const wchar_t* root : roots) {
      HKEY hroot = nullptr;
      if (RegOpenKeyExW(hive, root, 0, KEY_READ, &hroot) != ERROR_SUCCESS) {
        continue;
      }
      DWORD index = 0;
      wchar_t subkey[256];
      DWORD sublen = 256;
      while (RegEnumKeyExW(hroot, index++, subkey, &sublen, nullptr, nullptr, nullptr, nullptr) ==
             ERROR_SUCCESS) {
        sublen = 256;
        HKEY hsub = nullptr;
        if (RegOpenKeyExW(hroot, subkey, 0, KEY_READ, &hsub) == ERROR_SUCCESS) {
          wchar_t dn_buf[512] = {};
          DWORD dn_bytes = sizeof(dn_buf);
          DWORD type = 0;
          if (RegQueryValueExW(hsub, L"DisplayName", nullptr, &type,
                               reinterpret_cast<LPBYTE>(dn_buf), &dn_bytes) == ERROR_SUCCESS &&
              (type == REG_SZ || type == REG_EXPAND_SZ)) {
            const std::string dn = WideToUtf8(dn_buf);
            bool all_match = true;
            for (const auto& pat : required_substrings) {
              if (!ContainsInsensitive(dn, pat)) {
                all_match = false;
                break;
              }
            }
            if (all_match) {
              RegCloseKey(hsub);
              RegCloseKey(hroot);
              return true;
            }
          }
          RegCloseKey(hsub);
        }
      }
      RegCloseKey(hroot);
    }
  }
  return false;
}

bool DownloadUrlWinHttp(const std::string& url_u8, const std::filesystem::path& dst_file,
                        const std::function<void(int)>& on_progress,
                        const std::atomic<bool>& cancel, std::string& out_err) {
  const std::wstring wurl = Utf8ToWide(url_u8);
  URL_COMPONENTS uc{};
  uc.dwStructSize = sizeof(uc);
  wchar_t host[256] = {};
  wchar_t path[2048] = {};
  uc.lpszHostName = host;
  uc.dwHostNameLength = 256;
  uc.lpszUrlPath = path;
  uc.dwUrlPathLength = 2048;
  if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
    out_err = "Invalid URL";
    return false;
  }

  HINTERNET h_session =
      WinHttpOpen(L"AppleheadReExperience-Prereqs/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!h_session) {
    out_err = "WinHttpOpen failed";
    return false;
  }
  WinHttpSetTimeouts(h_session, 8000, 8000, 15000, 30000);
  DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
  WinHttpSetOption(h_session, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));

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
  if (!ok) {
    WinHttpCloseHandle(h_req);
    WinHttpCloseHandle(h_connect);
    WinHttpCloseHandle(h_session);
    out_err = "HTTP download request failed";
    return false;
  }

  DWORD status_code = 0;
  DWORD status_sz = sizeof(status_code);
  WinHttpQueryHeaders(h_req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                      WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_sz,
                      WINHTTP_NO_HEADER_INDEX);
  if (status_code >= 400) {
    WinHttpCloseHandle(h_req);
    WinHttpCloseHandle(h_connect);
    WinHttpCloseHandle(h_session);
    out_err = "HTTP error " + std::to_string(status_code);
    return false;
  }

  std::uint64_t total_bytes = 0;
  wchar_t cl_buf[64] = {};
  DWORD cl_sz = sizeof(cl_buf);
  if (WinHttpQueryHeaders(h_req, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, cl_buf,
                          &cl_sz, WINHTTP_NO_HEADER_INDEX)) {
    total_bytes = _wcstoui64(cl_buf, nullptr, 10);
  }

  std::error_code ec;
  std::filesystem::create_directories(dst_file.parent_path(), ec);
  std::ofstream ofs(dst_file, std::ios::binary | std::ios::trunc);
  if (!ofs.is_open()) {
    WinHttpCloseHandle(h_req);
    WinHttpCloseHandle(h_connect);
    WinHttpCloseHandle(h_session);
    out_err = "Could not create destination file";
    return false;
  }

  std::vector<char> chunk(65536);
  std::uint64_t written = 0;
  DWORD avail = 0;
  while (!cancel.load(std::memory_order_relaxed) && WinHttpQueryDataAvailable(h_req, &avail) &&
         avail > 0) {
    const DWORD to_read = std::min<DWORD>(avail, static_cast<DWORD>(chunk.size()));
    DWORD got = 0;
    if (!WinHttpReadData(h_req, chunk.data(), to_read, &got) || got == 0) {
      break;
    }
    ofs.write(chunk.data(), static_cast<std::streamsize>(got));
    written += got;
    if (on_progress && total_bytes > 0) {
      const int pct = static_cast<int>(std::clamp<std::uint64_t>(
          (written * 100u) / total_bytes, 1u, 100u));
      on_progress(pct);
    }
  }
  ofs.close();
  WinHttpCloseHandle(h_req);
  WinHttpCloseHandle(h_connect);
  WinHttpCloseHandle(h_session);

  if (cancel.load(std::memory_order_relaxed) || written == 0) {
    out_err = "Download interrupted or empty";
    return false;
  }
  return true;
}

bool RunProcessHidden(const std::wstring& cmd_line, DWORD timeout_ms, DWORD& out_exit_code) {
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  PROCESS_INFORMATION pi{};
  std::wstring mut = cmd_line;
  if (!CreateProcessW(nullptr, mut.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                      nullptr, &si, &pi)) {
    return false;
  }
  WaitForSingleObject(pi.hProcess, timeout_ms);
  out_exit_code = 1;
  GetExitCodeProcess(pi.hProcess, &out_exit_code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return out_exit_code == 0;
}

bool RunInteractiveInstaller(const std::filesystem::path& exe_path) {
  SHELLEXECUTEINFOW sei{};
  sei.cbSize = sizeof(sei);
  sei.fMask = SEE_MASK_NOCLOSEPROCESS;
  sei.lpVerb = L"open";
  const std::wstring wp = exe_path.wstring();
  sei.lpFile = wp.c_str();
  sei.nShow = SW_SHOWNORMAL;
  if (!ShellExecuteExW(&sei)) {
    return false;
  }
  if (sei.hProcess) {
    WaitForSingleObject(sei.hProcess, INFINITE);
    CloseHandle(sei.hProcess);
  }
  return true;
}

void OpenUrlOs(const std::string& url) {
  const std::wstring wurl = Utf8ToWide(url);
  ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

#else

bool RunExecArgs(const std::vector<std::string>& args) {
  if (args.empty()) return false;
  pid_t pid = fork();
  if (pid < 0) return false;
  if (pid == 0) {
    std::vector<char*> cargs;
    cargs.reserve(args.size() + 1);
    for (const auto& s : args) {
      cargs.push_back(const_cast<char*>(s.c_str()));
    }
    cargs.push_back(nullptr);
    execvp(cargs[0], cargs.data());
    _exit(127);
  }
  int status = 0;
  if (waitpid(pid, &status, 0) < 0) {
    return false;
  }
  return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

void OpenUrlOs(const std::string& url) {
#ifdef __APPLE__
  const char* tool = "open";
#else
  const char* tool = "xdg-open";
#endif
  pid_t pid = fork();
  if (pid == 0) {
    char* const argv[] = {const_cast<char*>(tool), const_cast<char*>(url.c_str()), nullptr};
    execvp(tool, argv);
    _exit(127);
  }
}

#endif

bool CheckVulkanPresent() {
#ifdef _WIN32
  HMODULE h = LoadLibraryW(L"vulkan-1.dll");
  if (h) {
    FreeLibrary(h);
    return true;
  }
  return false;
#elif defined(__APPLE__)
  for (const char* name : {"libMoltenVK.dylib", "libvulkan.1.dylib", "libvulkan.dylib"}) {
    void* h = dlopen(name, RTLD_LAZY);
    if (h) {
      dlclose(h);
      return true;
    }
  }
  return false;
#else
  for (const char* name : {"libvulkan.so.1", "libvulkan.so"}) {
    void* h = dlopen(name, RTLD_LAZY);
    if (h) {
      dlclose(h);
      return true;
    }
  }
  return false;
#endif
}

std::filesystem::path PickWritableBaseDir(const PrereqManagerState& st) {
  std::error_code ec;
  if (!st.data_root.empty()) {
    std::filesystem::create_directories(st.data_root, ec);
    return st.data_root;
  }
  if (!st.exe_dir.empty()) {
    return st.exe_dir;
  }
  return std::filesystem::current_path(ec);
}

void DetectAllLocked(PrereqManagerState& st) {
#ifdef _WIN32
  {
    const bool ok = CheckVc2015X64Reg() && HasSystemDll(L"vcruntime140.dll") &&
                    HasSystemDll(L"vcruntime140_1.dll") && HasSystemDll(L"msvcp140.dll");
    st.items[static_cast<size_t>(PrereqId::kVcRedistX64)].detected_state =
        ok ? PrereqState::kInstalled : PrereqState::kMissing;
  }
  {
    const bool ok = CheckVulkanPresent();
    st.items[static_cast<size_t>(PrereqId::kVulkanRuntime)].detected_state =
        ok ? PrereqState::kInstalled : PrereqState::kMissing;
  }
  {
    const bool dll_ok = HasSystemDll(L"Kinect10.dll");
    const bool reg_ok = CheckUninstallHiveMatch({"Kinect for Windows", "1.8"}) ||
                        CheckUninstallHiveMatch({"Kinect", "Runtime", "1.8"}) || dll_ok;
    st.items[static_cast<size_t>(PrereqId::kKinectSdk18)].detected_state =
        (dll_ok && reg_ok) ? PrereqState::kInstalled : PrereqState::kMissing;
  }
  {
    const bool dll_ok = HasSystemDll(L"Kinect20.dll");
    const bool reg_ok = CheckUninstallHiveMatch({"Kinect for Windows", "2.0"}) ||
                        CheckUninstallHiveMatch({"Kinect", "Runtime", "2.0"}) || dll_ok;
    st.items[static_cast<size_t>(PrereqId::kKinectSdk20)].detected_state =
        (dll_ok && reg_ok) ? PrereqState::kInstalled : PrereqState::kMissing;
  }
  {
    const bool active = applehead::nui::webcam::IsLegacySensorBridgeActive();
    st.items[static_cast<size_t>(PrereqId::kLegacySensorBridge)].detected_state =
        active ? PrereqState::kInstalled : PrereqState::kMissing;
  }
#else
  st.items[static_cast<size_t>(PrereqId::kVcRedistX64)].detected_state =
      PrereqState::kNotApplicable;
  st.items[static_cast<size_t>(PrereqId::kVulkanRuntime)].detected_state =
      CheckVulkanPresent() ? PrereqState::kInstalled : PrereqState::kMissing;
  st.items[static_cast<size_t>(PrereqId::kKinectSdk18)].detected_state =
      PrereqState::kNotApplicable;
  st.items[static_cast<size_t>(PrereqId::kKinectSdk20)].detected_state =
      PrereqState::kNotApplicable;
  st.items[static_cast<size_t>(PrereqId::kLegacySensorBridge)].detected_state =
      PrereqState::kNotApplicable;
#endif

  const bool ai_ok = applehead::nui::webcam::IsAiModelReady();
  st.items[static_cast<size_t>(PrereqId::kWebcamAiPack)].detected_state =
      ai_ok ? PrereqState::kInstalled : PrereqState::kMissing;
}

PrereqStatus BuildStatusStruct(PrereqId id, const RuntimeItemState& rt, bool spanish) {
  PrereqStatus out{};
  out.id = id;
  out.state = rt.busy ? rt.busy_state : rt.detected_state;
  out.progress_pct = rt.progress_pct;
  out.detail_msg = rt.detail;

  switch (id) {
    case PrereqId::kVcRedistX64:
      out.name = "Microsoft Visual C++ 2015-2022 Redistributable (x64)";
      out.category = spanish ? "Base de sistema" : "Core Runtime";
      out.required_note = spanish ? "Necesario en Windows para el juego y NativeXRenderer."
                                  : "Required on Windows for game host & NativeXRenderer.";
      out.official_url = kPageVcRedist;
      out.download_url = kUrlVcRedistX64;
      out.can_auto_install = true;
      out.is_required_core = true;
      break;
    case PrereqId::kVulkanRuntime:
      out.name = "Vulkan Runtime / Drivers GPU";
      out.category = spanish ? "Graficos nativos" : "Native Graphics";
      out.required_note = spanish ? "Necesario para NativeXRenderer (60 FPS, FSR 3.1 y XeGTAO)."
                                  : "Required for NativeXRenderer (60 FPS, FSR 3.1, XeGTAO).";
      out.official_url = kPageVulkan;
      out.can_auto_install = false;
      out.is_required_core = true;
      break;
    case PrereqId::kKinectSdk18:
      out.name = "Microsoft Kinect for Windows SDK v1.8";
      out.category = "Kinect v1 (Xbox 360)";
      out.required_note =
          spanish ? "Necesario si usas un sensor Kinect v1 fisico de Xbox 360 (Kinect10.dll)."
                  : "Required when playing with a physical Xbox 360 Kinect v1 sensor.";
      out.official_url = kPageKinectSdk18;
      out.download_url = kUrlKinectSdk18;
      out.can_auto_install = true;
      out.optional_only = true;
      break;
    case PrereqId::kKinectSdk20:
      out.name = "Microsoft Kinect for Windows SDK v2.0 (1409)";
      out.category = "Kinect v2 (Xbox One)";
      out.required_note =
          spanish ? "Necesario si usas un sensor Kinect v2 fisico de Xbox One (Kinect20.dll)."
                  : "Required when playing with a physical Xbox One Kinect v2 sensor.";
      out.official_url = kPageKinectSdk20;
      out.download_url = kUrlKinectSdk20;
      out.can_auto_install = true;
      out.optional_only = true;
      break;
    case PrereqId::kWebcamAiPack:
      out.name = spanish ? "Motor IA Webcam (ONNX Runtime v1.20.1 + MoveNet)"
                         : "Webcam AI Engine (ONNX Runtime v1.20.1 + MoveNet)";
      out.category = spanish ? "Rastreo corporal Webcam" : "Webcam Pose Tracking";
      out.required_note =
          spanish ? "Habilita esqueleto de 20 articulaciones y silueta en vivo para webcam."
                  : "Enables 20-joint full-body tracking & live player silhouette via webcam.";
      out.official_url = kPageWebcamAi;
      out.download_url = kUrlOrtArchive;
      out.can_auto_install = true;
      out.optional_only = true;
      break;
    case PrereqId::kLegacySensorBridge:
      out.name = "Legacy Sensor Open Source (VexorStudio / ItsVexor)";
      out.category = spanish ? "Puente externo Webcam" : "External Webcam Bridge";
      out.required_note =
          spanish ? "Opcional: si ya usas Legacy Sensor, Applehead se conecta directo."
                  : "Optional: if you run Legacy Sensor, Applehead connects automatically.";
      out.official_url = kPageLegacySensor;
      out.can_auto_install = false;
      out.optional_only = true;
      break;
  }
  return out;
}

void RunWorkerTask(PrereqId id) {
  auto& st = State();
  const size_t idx = static_cast<size_t>(id);

  auto set_busy = [&](PrereqState s, int pct, const std::string& msg) {
    std::lock_guard<std::mutex> lk(st.mtx);
    st.items[idx].busy = true;
    st.items[idx].busy_state = s;
    st.items[idx].progress_pct = pct;
    st.items[idx].detail = msg;
  };
  auto finish_busy = [&](PrereqState s, const std::string& msg) {
    std::lock_guard<std::mutex> lk(st.mtx);
    DetectAllLocked(st);
    st.items[idx].busy = false;
    st.items[idx].busy_state = s;
    st.items[idx].progress_pct = (s == PrereqState::kError) ? 0 : 100;
    st.items[idx].detail = msg;
  };

  std::filesystem::path base_dir;
  {
    std::lock_guard<std::mutex> lk(st.mtx);
    base_dir = PickWritableBaseDir(st);
  }
  std::error_code ec;
  const auto dl_dir = base_dir / "downloads";
  std::filesystem::create_directories(dl_dir, ec);

  if (id == PrereqId::kWebcamAiPack) {
    const auto ai_dir = base_dir / "webcam_ai";
    std::filesystem::create_directories(ai_dir, ec);
    const auto ort_arc = dl_dir / "ort_runtime_pkg.arc";
    const auto model_dst = ai_dir / "movenet_multipose_lightning.onnx";
    const auto lib_dst = ai_dir / kOrtLibOut;

    set_busy(PrereqState::kDownloading, 5, "ONNX Runtime v1.20.1...");
    std::string err;
#ifdef _WIN32
    if (!DownloadUrlWinHttp(
            kUrlOrtArchive, ort_arc,
            [&](int pct) {
              set_busy(PrereqState::kDownloading, std::clamp(pct / 2, 5, 50),
                       "ONNX Runtime v1.20.1...");
            },
            st.shutting_down, err)) {
      finish_busy(PrereqState::kError, err);
      return;
    }

    set_busy(PrereqState::kInstalling, 55, "Extrayendo ONNX Runtime...");
    const auto ext_dir = dl_dir / "ort_extract";
    std::filesystem::remove_all(ext_dir, ec);
    std::filesystem::create_directories(ext_dir, ec);
    DWORD exit_code = 1;
    const std::wstring tar_cmd = L"tar.exe -xf \"" + ort_arc.wstring() + L"\" -C \"" +
                                 ext_dir.wstring() + L"\" \"" + Utf8ToWide(kOrtLibEntry) + L"\"";
    if (!RunProcessHidden(tar_cmd, 60000, exit_code)) {
      finish_busy(PrereqState::kError, "Error extrayendo ONNX Runtime");
      return;
    }
    const auto extracted_lib = ext_dir / kOrtLibEntry;
    if (!std::filesystem::is_regular_file(extracted_lib, ec)) {
      finish_busy(PrereqState::kError, "No se encontro onnxruntime.dll en el archivo");
      return;
    }
    std::filesystem::copy_file(extracted_lib, lib_dst,
                               std::filesystem::copy_options::overwrite_existing, ec);
    std::filesystem::remove_all(ext_dir, ec);

    set_busy(PrereqState::kDownloading, 62, "MoveNet_MultiPose_Lightning_256.onnx...");
    const auto model_tmp = ai_dir / "movenet_multipose_lightning.onnx.part";
    if (!DownloadUrlWinHttp(
            kUrlMoveNetModel, model_tmp,
            [&](int pct) {
              set_busy(PrereqState::kDownloading, 62 + (pct * 36) / 100,
                       "MoveNet_MultiPose_Lightning_256.onnx...");
            },
            st.shutting_down, err)) {
      std::filesystem::remove(model_tmp, ec);
      finish_busy(PrereqState::kError, err);
      return;
    }
    std::filesystem::rename(model_tmp, model_dst, ec);
#else
    if (!RunExecArgs({"curl", "-fsSL", kUrlOrtArchive, "-o", ort_arc.string()})) {
      finish_busy(PrereqState::kError, "Error descargando ONNX Runtime");
      return;
    }
    set_busy(PrereqState::kInstalling, 55, "Extrayendo ONNX Runtime...");
    const auto ext_dir = dl_dir / "ort_extract";
    std::filesystem::remove_all(ext_dir, ec);
    std::filesystem::create_directories(ext_dir, ec);
    if (!RunExecArgs({"tar", "-xzf", ort_arc.string(), "-C", ext_dir.string(), kOrtLibEntry})) {
      finish_busy(PrereqState::kError, "Error extrayendo ONNX Runtime");
      return;
    }
    std::filesystem::copy_file(ext_dir / kOrtLibEntry, lib_dst,
                               std::filesystem::copy_options::overwrite_existing, ec);
    std::filesystem::remove_all(ext_dir, ec);
    set_busy(PrereqState::kDownloading, 75, "MoveNet_MultiPose_Lightning_256.onnx...");
    const auto model_tmp = ai_dir / "movenet_multipose_lightning.onnx.part";
    if (!RunExecArgs({"curl", "-fsSL", kUrlMoveNetModel, "-o", model_tmp.string()})) {
      std::filesystem::remove(model_tmp, ec);
      finish_busy(PrereqState::kError, "Error descargando MoveNet ONNX");
      return;
    }
    std::filesystem::rename(model_tmp, model_dst, ec);
#endif
    std::filesystem::remove(ort_arc, ec);
    applehead::nui::webcam::ReloadAiModel();
    const bool ready = applehead::nui::webcam::IsAiModelReady();
    finish_busy(ready ? PrereqState::kInstalled : PrereqState::kError,
                ready ? "Listo" : "Error inicializando modelo ONNX");
    return;
  }

#ifdef _WIN32
  std::string url;
  std::filesystem::path setup_exe;
  if (id == PrereqId::kVcRedistX64) {
    url = kUrlVcRedistX64;
    setup_exe = dl_dir / "vc_redist.x64.exe";
  } else if (id == PrereqId::kKinectSdk18) {
    url = kUrlKinectSdk18;
    setup_exe = dl_dir / "KinectSDK-v1.8-Setup.exe";
  } else if (id == PrereqId::kKinectSdk20) {
    url = kUrlKinectSdk20;
    setup_exe = dl_dir / "KinectSDK-v2.0_1409-Setup.exe";
  } else {
    finish_busy(PrereqState::kError, "Accion no disponible");
    return;
  }

  set_busy(PrereqState::kDownloading, 4, setup_exe.filename().string());
  std::string err;
  const auto part_exe = setup_exe.wstring() + L".part";
  if (!DownloadUrlWinHttp(
          url, std::filesystem::path(part_exe),
          [&](int pct) {
            set_busy(PrereqState::kDownloading, pct, setup_exe.filename().string());
          },
          st.shutting_down, err)) {
    std::filesystem::remove(part_exe, ec);
    finish_busy(PrereqState::kError, err);
    return;
  }
  std::filesystem::rename(part_exe, setup_exe, ec);
  if (st.shutting_down.load(std::memory_order_relaxed)) {
    finish_busy(PrereqState::kMissing, "Cancelado");
    return;
  }

  set_busy(PrereqState::kInstalling, 100, setup_exe.filename().string());
  const bool launched = RunInteractiveInstaller(setup_exe);
  finish_busy(launched ? PrereqState::kInstalled : PrereqState::kError,
              launched ? "" : "No se pudo abrir el instalador");
#else
  finish_busy(PrereqState::kNotApplicable, "");
#endif
}

}

void ConfigurePaths(const std::filesystem::path& data_root,
                    const std::filesystem::path& exe_dir) {
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  st.data_root = data_root;
  st.exe_dir = exe_dir;
  DetectAllLocked(st);
}

void RefreshAll(bool spanish) {
  (void)spanish;
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  DetectAllLocked(st);
}

std::vector<PrereqStatus> GetStatuses(bool spanish) {
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  std::vector<PrereqStatus> out;
  out.reserve(st.items.size());
  for (size_t i = 0; i < st.items.size(); ++i) {
    out.push_back(BuildStatusStruct(static_cast<PrereqId>(i), st.items[i], spanish));
  }
  return out;
}

PrereqStatus GetStatus(PrereqId id, bool spanish) {
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  return BuildStatusStruct(id, st.items[static_cast<size_t>(id)], spanish);
}

bool HasMissingRequiredForMode(const std::string& sensor_mode, bool spanish,
                               std::string& out_summary) {
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  std::vector<std::string> missing;

  auto check_id = [&](PrereqId id, const char* short_name) {
    if (st.items[static_cast<size_t>(id)].detected_state == PrereqState::kMissing) {
      missing.emplace_back(short_name);
    }
  };

  check_id(PrereqId::kVcRedistX64, "VC++ Redistributable x64");
  check_id(PrereqId::kVulkanRuntime, "Vulkan Runtime");
  if (sensor_mode == "kinect_v1") {
    check_id(PrereqId::kKinectSdk18, "Kinect SDK v1.8");
  } else if (sensor_mode == "kinect_v2") {
    check_id(PrereqId::kKinectSdk20, "Kinect SDK v2.0");
  } else if (sensor_mode == "webcam") {
    if (!applehead::nui::webcam::IsLegacySensorBridgeActive()) {
      check_id(PrereqId::kWebcamAiPack,
               spanish ? "Motor IA Webcam (MoveNet)" : "Webcam AI Pack (MoveNet)");
    }
  }

  if (missing.empty()) {
    out_summary.clear();
    return false;
  }

  out_summary = spanish ? "Faltan componentes: " : "Missing components: ";
  for (size_t i = 0; i < missing.size(); ++i) {
    if (i > 0) out_summary += ", ";
    out_summary += missing[i];
  }
  return true;
}

bool StartInstallOrDownload(PrereqId id) {
  auto& st = State();
  const size_t idx = static_cast<size_t>(id);
  {
    std::lock_guard<std::mutex> lk(st.mtx);
    if (st.items[idx].busy) {
      return false;
    }
    const auto st_cur = BuildStatusStruct(id, st.items[idx], true);
    if (!st_cur.can_auto_install || st.items[idx].detected_state == PrereqState::kNotApplicable) {
      return false;
    }
    st.items[idx].busy = true;
    st.items[idx].busy_state = PrereqState::kDownloading;
    st.items[idx].progress_pct = 1;
    st.items[idx].detail.clear();
  }

  std::lock_guard<std::mutex> wk(st.worker_mtx);
  st.workers.emplace_back([id]() { RunWorkerTask(id); });
  return true;
}

bool OpenOfficialPage(PrereqId id) {
  const auto st_info = GetStatus(id, true);
  if (st_info.official_url.empty()) {
    return false;
  }
  OpenUrlOs(st_info.official_url);
  return true;
}

void Shutdown() {
  auto& st = State();
  st.shutting_down.store(true, std::memory_order_release);
  std::vector<std::thread> to_join;
  {
    std::lock_guard<std::mutex> wk(st.worker_mtx);
    to_join = std::move(st.workers);
  }
  for (auto& t : to_join) {
    if (t.joinable()) {
      t.join();
    }
  }
}

}
