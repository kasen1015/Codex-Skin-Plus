#pragma once
#include "core.hpp"
#include "ipc.hpp"
#include "pet_preview.hpp"
#include <mutex>
#include <condition_variable>
#include <deque>
#include <set>

/// <summary>后台只保存配置与小型状态；大图脚本按需读取，不长期保存重复副本。</summary>
class AppearanceEngine {
#ifdef CODEX_APPEARANCE_HOST_LOCK_TESTS
    friend struct HostRuntimeLockChecks;
#endif
    /// <summary>与 Qt 发布器共用文件名，独占创建且关闭即删除，不依赖 Qt 运行库。</summary>
    class ThemePublicationLock {
        NativeHandle handle_;
        /// <summary>只等待已有发布锁，不删除或接管其他进程的锁文件。</summary>
        static HANDLE Acquire(const fs::path& directory, DWORD timeoutMs) {
            fs::path file = directory / L"theme-runtime.lock";
            ULONGLONG deadline = GetTickCount64() + timeoutMs;
            DWORD error = 0;
            do {
                HANDLE handle = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                    FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
                if (handle != INVALID_HANDLE_VALUE) return handle;
                error = GetLastError();
                if (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS && error != ERROR_SHARING_VIOLATION && error != ERROR_ACCESS_DENIED)
                    throw std::runtime_error("无法创建主题运行配置发布锁，系统错误码 " + std::to_string(error));
                if (GetTickCount64() >= deadline) break;
                Sleep(10);
            } while (true);
            throw std::runtime_error("等待主题运行配置发布锁超时，系统错误码 " + std::to_string(error));
        }
    public:
        /// <summary>文件存在期间 Qt 的 QLockFile 不能进入发布区，句柄异常退出也会自动释放。</summary>
        explicit ThemePublicationLock(const fs::path& directory, DWORD timeoutMs = 2000) : handle_(Acquire(directory, timeoutMs)) {}
    };

    /// <summary>在同一把发布锁内读取失败修订并条件回写，后来确认的主题永远优先。</summary>
    static bool PublishRollbackIndex(const fs::path& directory, const Json& previous, const std::string& rejected,
        fs::file_time_type& modified, DWORD timeoutMs = 2000) {
        ThemePublicationLock publisher(directory, timeoutMs);
        fs::path runtime = directory / L"theme-runtime.json";
        if (!fs::is_regular_file(runtime) || fs::file_size(runtime) > 65536) throw std::runtime_error("回滚前读取主题运行配置失败");
        std::ifstream input(runtime, std::ios::binary);
        Json current = Json::parse(input);
        input.close();
        if (!current.is_object() || !current.contains("revision") || !current["revision"].is_string())
            throw std::runtime_error("回滚前主题运行配置的修订无效");
        if (current["revision"].get<std::string>() != rejected) return false;
        WriteJson(runtime, previous);
        // 时间戳也在锁内取得，防止解锁后的新发布被错误地当作已经读取过的配置。
        modified = fs::last_write_time(runtime);
        return true;
    }

    struct Page {
        /// <summary>该页面独立的调试会话。</summary>
        std::unique_ptr<PageSession> session;
        /// <summary>是否为桌宠页面。</summary>
        bool pet = false;
        /// <summary>两种模块的早期脚本标识与当前注册修订。</summary>
        std::string petEarly, themeEarly, petRevision, themeRevision;
        /// <summary>主题首次执行时间，用于等待图片异步解码。</summary>
        std::chrono::steady_clock::time_point themeAttempted{};
        /// <summary>当前验证中的修订和页面上下文时间，刷新后重新给予图片加载时间。</summary>
        std::string themeAttemptRevision;
        double contextOrigin = 0;
    };
    fs::path directory_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::thread thread_;
    bool stop_ = false;
    std::deque<std::string> actions_;
    Json state_ = {{"connected", false}, {"connectionMessage", "尚未连接 Codex"},
        {"petApplied", false}, {"petMessage", "尚未应用气泡"}, {"themeApplied", false},
        {"themeMessage", "尚未应用主题"}, {"port", 9336}, {"preferredPort", 9336}, {"viewportWidth", 0}, {"viewportHeight", 0}};
    bool connectWanted_ = false, petWanted_ = false, themeWanted_ = false;
    int port_ = 9336;
    /// <summary>用户配置的优先调试端口，修改它不会中断当前已经验证的连接。</summary>
    int preferredPort_ = 9336;
    std::string identity_, petSource_, petRevision_;
    Json petConfig_, theme_, lastGoodTheme_;
    bool petEnabled_ = false, themeEnabled_ = false, enabledSaved_ = false;
    std::string rollbackReason_, rejectedRevision_, cacheRequest_, rollbackPendingRevision_;
    HANDLE cacheProcess_ = nullptr;
    std::chrono::steady_clock::time_point cacheStarted_{};
    fs::file_time_type petModified_{}, themeModified_{};
    std::map<std::string, Page> pages_;
    std::chrono::steady_clock::time_point inspected_{};
    // 仅缓存小尺寸首帧；读取失败退避，不让预览影响主题与气泡应用。
    std::string previewSprite_;
    bool previewReady_ = false;
    std::chrono::steady_clock::time_point previewAttempted_{};

    /// <summary>只在状态改变时写日志，避免空闲后台持续写盘。</summary>
    void Set(const char* key, const Json& value) {
        std::lock_guard<std::mutex> guard(mutex_);
        if (state_[key] == value) return;
        state_[key] = value;
        if (std::string(key).find("Message") != std::string::npos) Report(value.get<std::string>());
    }

    /// <summary>只有明确启用或恢复成功才保存开关；退出撤销页面效果不改变下次启动选择。</summary>
    void SaveEnabled(bool pet, bool enabled) {
        bool previous = pet ? petEnabled_ : themeEnabled_;
        fs::path file = directory_ / L"host-state.json";
        if (enabledSaved_ && previous == enabled && fs::exists(file)) return;
        Json state = {{"schemaVersion", 1}, {"petEnabled", pet ? enabled : petEnabled_}, {"themeEnabled", pet ? themeEnabled_ : enabled}};
        WriteJson(file, state);
        enabledSaved_ = true;
        if (pet) petEnabled_ = enabled; else themeEnabled_ = enabled;
    }

    /// <summary>生产实例恢复已保存开关，测试实例即使目录写着启用也绝不自动连接。</summary>
    void LoadStartup() {
        if (!HostIpcTestId.empty()) return;
        petEnabled_ = true;
        fs::path stateFile = directory_ / L"host-state.json";
        if (fs::exists(stateFile)) {
            if (fs::file_size(stateFile) > 65536) throw std::runtime_error("后台开关配置超过大小限制");
            std::ifstream input(stateFile, std::ios::binary);
            Json state = Json::parse(input);
            if (!state.is_object() || !state.contains("petEnabled") || !state["petEnabled"].is_boolean() ||
                !state.contains("themeEnabled") || !state["themeEnabled"].is_boolean()) throw std::runtime_error("后台开关配置格式无效");
            petEnabled_ = state["petEnabled"].get<bool>(); themeEnabled_ = state["themeEnabled"].get<bool>();
            enabledSaved_ = true;
        }
        // 连接偏好独立于气泡开关，主题单独启用时也应优先发现用户保存的端口。
        try {
            preferredPort_ = static_cast<int>(Number(ReadConfig(), "port", 9336, 1024, 65535));
            Set("preferredPort", preferredPort_);
        } catch (const std::exception& error) { Set("connectionMessage", std::string("读取优先调试端口失败：") + error.what()); }
        petWanted_ = petEnabled_; themeWanted_ = themeEnabled_;
        if (petWanted_) {
            try { LoadPet(); } catch (const std::exception& error) { Set("petMessage", error.what()); }
        }
        if (themeWanted_) {
            try {
                fs::path good = directory_ / L"host-last-good-theme.json";
                if (fs::exists(good)) {
                    if (fs::file_size(good) > 65536) throw std::runtime_error("上次主题配置超过大小限制");
                    std::ifstream input(good, std::ios::binary); lastGoodTheme_ = ValidateTheme(Json::parse(input));
                    theme_ = lastGoodTheme_;
                    if (fs::exists(directory_ / L"theme-runtime.json")) themeModified_ = fs::last_write_time(directory_ / L"theme-runtime.json");
                } else LoadTheme();
            } catch (const std::exception& error) { Set("themeMessage", error.what()); }
        }
        connectWanted_ = petWanted_ || themeWanted_;
    }

    /// <summary>只接受 Codex 自有的主窗口和桌宠路由，网页及其他内部窗口不参与注入。</summary>
    static int Surface(const std::string& url) {
        const std::string prefix = "app://-/";
        if (url.rfind(prefix, 0) != 0) return 0;
        std::string path = url.substr(prefix.size());
        size_t question = path.find_first_of("?#");
        path = path.substr(0, question);
        if (path == "avatar-overlay-composition-surface.html") return 2;
        if (path != "index.html") return 0;
        // initialRoute 由 Chromium URL 编码；解码后再匹配，避免把桌宠误作主窗口。
        std::string route;
        size_t start = url.find('?');
        if (start != std::string::npos) {
            for (++start; start < url.size();) {
                size_t end = url.find('&', start);
                std::string item = url.substr(start, end == std::string::npos ? end : end - start);
                if (item.rfind("initialRoute=", 0) == 0) route = item.substr(13);
                if (end == std::string::npos) break;
                start = end + 1;
            }
        }
        std::string decoded;
        for (size_t i = 0; i < route.size(); ++i) {
            if (route[i] == '%' && i + 2 < route.size() && isxdigit(static_cast<unsigned char>(route[i + 1])) && isxdigit(static_cast<unsigned char>(route[i + 2]))) {
                decoded += static_cast<char>(std::stoi(route.substr(i + 1, 2), nullptr, 16)); i += 2;
            } else decoded += route[i];
        }
        if (decoded == "/avatar-overlay" || decoded.rfind("/avatar-overlay/", 0) == 0) return 2;
        return 1;
    }

    /// <summary>扫描 Codex 已开放的回环端口，不启动、不退出或重启用户正在使用的客户端。</summary>
    int DiscoverPort() {
        fs::path executable = CodexExecutable();
        std::vector<int> candidates{preferredPort_, port_, 9336, 9335};
        ULONG size = 0; GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
        std::vector<unsigned char> buffer(size);
        if (GetExtendedTcpTable(buffer.data(), &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0) != NO_ERROR)
            throw std::runtime_error("读取 Codex 调试端口失败");
        auto table = reinterpret_cast<MIB_TCPTABLE_OWNER_PID*>(buffer.data());
        for (DWORD i = 0; i < table->dwNumEntries; ++i) {
            const auto& row = table->table[i];
            if (row.dwLocalAddr == htonl(INADDR_LOOPBACK) && SamePath(ProcessPath(row.dwOwningPid), executable))
                candidates.push_back(ntohs(static_cast<u_short>(row.dwLocalPort)));
        }
        std::set<int> checked;
        for (int port : candidates) {
            if (!checked.insert(port).second) continue;
            try {
                if (!PortOwnedByCodex(port, executable)) continue;
                Json version = DebugHttp(port).Get(L"/json/version");
                std::string identity = version.value("webSocketDebuggerUrl", "");
                if (identity.rfind("ws://127.0.0.1:" + std::to_string(port) + "/devtools/browser/", 0) != 0 &&
                    identity.rfind("ws://localhost:" + std::to_string(port) + "/devtools/browser/", 0) != 0) continue;
                identity_ = identity; return port;
            } catch (const std::exception&) { }
        }
        throw std::runtime_error("需要先退出并重开 Codex：当前没有调试连接。完全退出后，再点击“连接 Codex”。");
    }

    /// <summary>读取并验证气泡配置，用脚本自身的修订标识避免重复发送完整样式。</summary>
    void LoadPet() {
        Json config = ReadConfig();
        int desired = static_cast<int>(Number(config, "port", 9336, 1024, 65535));
        std::string css = MakeCss(config, false);
        preferredPort_ = desired; Set("preferredPort", preferredPort_);
        petConfig_ = config;
        petRevision_ = Json(config).dump();
        petSource_ = "(()=>{const u=new URL(location.href),p=u.searchParams.get('initialRoute')||'';if(u.protocol!=='app:'||u.host!=='-'||!(p==='/avatar-overlay'||p.startsWith('/avatar-overlay/')||u.pathname==='/avatar-overlay-composition-surface.html'))return {};const apply=()=>{const r=" + Json(petRevision_).dump() + ";const v=(" + std::string(InjectionFunction) + ")(" +
            Json(css).dump() + ",'glass',false);if(v.surface)window.__CODEX_APPEARANCE_PET_REVISION__=r;delete window.__CODEX_APPEARANCE_PET_BOOTSTRAP__;return v;};const pending=window.__CODEX_APPEARANCE_PET_BOOTSTRAP__;if(pending)document.removeEventListener('DOMContentLoaded',pending);if(!document.documentElement){window.__CODEX_APPEARANCE_PET_BOOTSTRAP__=apply;document.addEventListener('DOMContentLoaded',apply,{once:true});return {surface:true};}return apply();})()";
        petModified_ = fs::last_write_time(directory_ / L"样式配置.json");
    }

    /// <summary>限制主题脚本在设置目录内，拒绝越界路径及超大文件。</summary>
    Json ValidateTheme(Json candidate) {
        if (!candidate.is_object() || !candidate.contains("revision") || !candidate["revision"].is_string() ||
            candidate["revision"].get<std::string>().empty() || !candidate.contains("payloadFile") || !candidate["payloadFile"].is_string())
            throw std::runtime_error("主题运行配置缺少 revision 或 payloadFile");
        fs::path payload = fs::u8path(candidate["payloadFile"].get<std::string>());
        if (payload.is_relative()) payload = directory_ / payload;
        payload = fs::canonical(payload);
        fs::path root = fs::canonical(directory_);
        fs::path relative = payload.lexically_relative(root);
        if (relative.empty() || relative.is_absolute() || *relative.begin() == L".." || !fs::is_regular_file(payload))
            throw std::runtime_error("主题脚本必须位于当前设置目录内");
        auto size = fs::file_size(payload);
        if (!size || size > 24 * 1024 * 1024) throw std::runtime_error("主题脚本为空或超过 24 MiB");
        candidate["payloadFile"] = Utf8(payload.wstring());
        return candidate;
    }

    /// <summary>读取候选主题只替换小型元数据，上一份已验证主题一直保留到候选通过真实回读。</summary>
    void LoadTheme() {
        fs::path metadata = directory_ / L"theme-runtime.json";
        if (!fs::is_regular_file(metadata) || fs::file_size(metadata) > 64 * 1024) throw std::runtime_error("主题运行配置不存在或超过大小限制");
        // 先记读取前的时间，读取期间若又有新发布，下一轮仍会识别，不能记成尚未读过的新文件时间。
        auto modified = fs::last_write_time(metadata);
        std::ifstream input(metadata, std::ios::binary);
        Json candidate = ValidateTheme(Json::parse(input));
        if (candidate.at("revision").get<std::string>() == rejectedRevision_) {
            themeModified_ = modified; return;
        }
        if ((!theme_.empty() && candidate.at("revision") != theme_.at("revision")) || !rollbackPendingRevision_.empty()) {
            rollbackReason_.clear(); rollbackPendingRevision_.clear();
        }
        theme_ = std::move(candidate); themeModified_ = modified;
    }

    /// <summary>仅读取样式、尺寸和图片状态，不能用修订标记代替真实效果校验。</summary>
    Json Observe(Page& page) {
        return page.session->Evaluate(R"CHECK((()=>{
          const root=document.documentElement,s=window.__CODEX_DREAM_SKIN_STATE__;
          const cards=[...document.querySelectorAll('[data-avatar-overlay-material-variant="activity"]')].filter(n=>n.querySelector('[data-avatar-overlay-activity-content]'));
          const mascot=document.querySelector('[data-avatar-overlay-size="mascot"]');
          const sprite=document.querySelector('[data-avatar-mascot="true"] .codex-avatar-root')||document.querySelector('.codex-avatar-root[data-codex-pet-id]');
          const spriteStyle=sprite?getComputedStyle(sprite):null;
          const image=spriteStyle?.backgroundImage.match(/^url\(["']?(.*?)["']?\)$/)?.[1]||'';
          const grid=spriteStyle?.backgroundSize.match(/^([\d.]+)%\s+([\d.]+)%$/);
          return {petSprite:image&&grid?{url:image,columns:Number(grid[1])/100,rows:Number(grid[2])/100}:null,
            petRevision:window.__CODEX_APPEARANCE_PET_REVISION__||'',themeRevision:window.__CODEX_APPEARANCE_THEME_REVISION__||'',
            width:Math.round(innerWidth*devicePixelRatio),height:Math.round(innerHeight*devicePixelRatio),timeOrigin:performance.timeOrigin,domReady:!!root&&!!document.body,
            petStyle:root?.getAttribute('data-codex-native-pet-style')==='glass'&&!!document.getElementById('codex-native-pet-style')?.textContent,
            cards:cards.map(n=>{const b=n.getBoundingClientRect(),tray=n.closest('[data-avatar-overlay-size="notification-tray"]');
              const safe=!!tray&&!tray.querySelector('[data-avatar-overlay-waiting-request],[data-avatar-overlay-compact-waiting-request],textarea,input');
              return {width:b.width,gradient:getComputedStyle(n).backgroundImage.includes('gradient'),safe,
                rightEdgeError:mascot?b.right-mascot.getBoundingClientRect().right:null};}),
            themeState:!!s,themeRuntimeRevision:s?.revision||'',themeActive:root?.getAttribute('data-dream-skin')==='active',
            themeStyle:!!s&&((!!s.styleSheet&&[...document.adoptedStyleSheets].includes(s.styleSheet))||!!s.styleNode?.isConnected),
            themeArt:!!s?.artUrl&&!!root&&getComputedStyle(root).getPropertyValue('--dream-skin-art').includes(s.artUrl),
            themeArtReady:root?.getAttribute('data-dream-art-ready')==='true',themeImageReady:s?.imageReady===true};
        })())CHECK");
    }

    /// <summary>复用桌宠调试会话读取当前素材，切换宠物才重新裁帧；失败不触发外观回滚。</summary>
    void ReadPetPreview(Page& page, const Json& observed) {
        if (!observed.contains("petSprite") || !observed["petSprite"].is_object()) return;
        const Json& sprite = observed["petSprite"];
        std::string key = sprite.dump();
        const auto now = std::chrono::steady_clock::now();
        if (key == previewSprite_ && (previewReady_ || now - previewAttempted_ < std::chrono::seconds(30))) return;
        if (key != previewSprite_) { previewReady_ = false; Set("petPreviewUrl", ""); }
        previewSprite_ = key; previewAttempted_ = now;
        try {
            Json result = page.session->Send("Runtime.evaluate", {{"expression", std::string(PetPreviewFunction) + "(" + key + ")"},
                {"returnByValue", true}, {"awaitPromise", true}});
            if (result.contains("exceptionDetails")) return;
            const Json value = result.value("result", Json::object()).value("value", Json());
            if (!value.is_string()) return;
            std::string data = value.get<std::string>();
            if (data.rfind("data:image/png;base64,", 0) != 0 || data.size() > 48000) return;
            Set("petPreviewUrl", data); previewReady_ = true;
        } catch (const std::exception&) { }
    }

    /// <summary>主题需要实际状态、样式挂载、背景地址和图片加载全部通过，才可宣告成功。</summary>
    static bool ThemeValid(const Json& observed, const std::string& revision) {
        return observed.value("themeState", false) && observed.value("themeActive", false) && observed.value("themeStyle", false) &&
            observed.value("themeArt", false) && observed.value("themeArtReady", false) && observed.value("themeImageReady", false) &&
            observed.value("themeRuntimeRevision", "") == revision;
    }

    /// <summary>实际任务卡片必须有渐变、有效宽度，缩宽场景还需核对宽度及宠物右边缘对齐。</summary>
    bool PetValid(const Json& observed) {
        if (!petConfig_.is_object() || observed.value("petRevision", "") != petRevision_ || !observed.value("petStyle", false) || !observed.contains("cards") || observed["cards"].empty()) return false;
        for (const Json& card : observed["cards"]) {
            if (!card.value("gradient", false) || card.value("width", 0.) < 1) return false;
            if (petConfig_.value("resizeWidth", false) && card.value("safe", false)) {
                if (std::abs(card.value("width", 0.) - petConfig_.value("width", 220.)) > 1.0 ||
                    !card.contains("rightEdgeError") || !card["rightEdgeError"].is_number() || std::abs(card["rightEdgeError"].get<double>()) > 1.0) return false;
            }
        }
        return true;
    }

    /// <summary>在替换或关闭时先移除早期脚本，再清理页面资源，刷新后不会重新出现旧效果。</summary>
    void RestorePage(Page& page, bool pet) {
        std::string& early = pet ? page.petEarly : page.themeEarly;
        const std::string& revision = pet ? page.petRevision : page.themeRevision;
        // 只连接、读取视口的窗口没有本后台资源，退出时不清理其他工具的样式。
        if (early.empty() && revision.empty()) return;
        if (!early.empty()) {
            page.session->Send("Page.removeScriptToEvaluateOnNewDocument", {{"identifier", early}}); early.clear();
        }
        if (pet) {
            page.session->Evaluate("if(window.__CODEX_APPEARANCE_PET_BOOTSTRAP__)document.removeEventListener('DOMContentLoaded',window.__CODEX_APPEARANCE_PET_BOOTSTRAP__);delete window.__CODEX_APPEARANCE_PET_BOOTSTRAP__;" + std::string(InjectionFunction) + "('', '', true);delete window.__CODEX_APPEARANCE_PET_REVISION__;({restored:true})");
            Json restored = Observe(page);
            if (restored.value("petStyle", false)) throw std::runtime_error("气泡恢复后仍检测到外观样式");
            page.petRevision.clear();
        } else {
            page.session->Evaluate("(()=>{const pending=window.__CODEX_APPEARANCE_THEME_BOOTSTRAP__;if(pending)document.removeEventListener('DOMContentLoaded',pending);delete window.__CODEX_APPEARANCE_THEME_BOOTSTRAP__;window.__CODEX_DREAM_SKIN_STATE__?.cleanup();delete window.__CODEX_APPEARANCE_THEME_REVISION__;return {restored:true};})()");
            Json restored = Observe(page);
            if (restored.value("themeState", false) || restored.value("themeActive", false)) throw std::runtime_error("主题恢复后仍检测到外观资源");
            page.themeRevision.clear();
        }
    }

    /// <summary>单个页面无响应不影响另一个模块的恢复，错误清楚保留在对应模块状态中。</summary>
    bool Restore(bool pet) {
        bool success = true;
        for (auto& item : pages_) {
            Page& page = item.second;
            if (page.pet != pet) continue;
            try { RestorePage(page, pet); } catch (const std::exception&) { success = false; }
        }
        Set(pet ? "petApplied" : "themeApplied", false);
        Set(pet ? "petMessage" : "themeMessage", success ? (pet ? "气泡已恢复原样" : "主题已恢复原样") : "部分页面未响应恢复，请刷新对应窗口恢复原样");
        return success;
    }

    /// <summary>仅在缺失修订、配置变化或新页面时传输完整载荷，日常只读取小型页面状态。</summary>
    Json ApplyPage(Page& page, const Json& observed) {
        const bool pet = page.pet;
        const std::string revision = pet ? petRevision_ : theme_.at("revision").get<std::string>();
        std::string& registered = pet ? page.petRevision : page.themeRevision;
        std::string& early = pet ? page.petEarly : page.themeEarly;
        std::string current = observed.value(pet ? "petRevision" : "themeRevision", "");
        if (!pet && (page.themeAttemptRevision != revision || page.contextOrigin != observed.value("timeOrigin", 0.))) {
            page.themeAttempted = std::chrono::steady_clock::now();
            page.themeAttemptRevision = revision; page.contextOrigin = observed.value("timeOrigin", 0.);
        }
        if (registered == revision && current == revision) {
            if (pet && observed.value("petStyle", false)) return observed;
            if (!pet && ThemeValid(observed, revision)) return observed;
            if (!pet && std::chrono::steady_clock::now() - page.themeAttempted >= std::chrono::seconds(15))
                throw std::runtime_error("主题样式或背景图片未通过实际页面校验");
            if (!pet && observed.value("themeState", false) && observed.value("themeActive", false) && observed.value("themeStyle", false)) {
                if (std::chrono::steady_clock::now() - page.themeAttempted < std::chrono::seconds(15)) return observed;
                throw std::runtime_error("主题背景图片未能在限定时间内加载完成");
            }
        }
        if (!observed.value("domReady", false)) return observed;
        if (registered != revision) {
            if (!early.empty()) {
                page.session->Send("Page.removeScriptToEvaluateOnNewDocument", {{"identifier", early}}); early.clear();
            }
            registered.clear();
        }
        std::string source;
        if (pet) source = petSource_;
        else {
            fs::path payload = fs::u8path(theme_.at("payloadFile").get<std::string>());
            if (fs::file_size(payload) > 24 * 1024 * 1024) throw std::runtime_error("主题脚本超过 24 MiB");
            std::ifstream input(payload, std::ios::binary);
            if (!input) throw std::runtime_error("读取主题脚本失败");
            std::string script((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
            // 双重路由检查也保护早期加载脚本，避免同一调试目标导航到网页后执行主题。
            source = "(()=>{const u=new URL(location.href),r=u.searchParams.get('initialRoute')||'';if(u.protocol!=='app:'||u.host!=='-'||u.pathname!=='/index.html'||r.startsWith('/avatar-overlay'))return;const apply=()=>{window.__CODEX_DREAM_SKIN_STATE__?.cleanup();\n";
            source += script;
            source += "\n;window.__CODEX_APPEARANCE_THEME_REVISION__=" + Json(revision).dump() + ";delete window.__CODEX_APPEARANCE_THEME_BOOTSTRAP__;};const pending=window.__CODEX_APPEARANCE_THEME_BOOTSTRAP__;if(pending)document.removeEventListener('DOMContentLoaded',pending);if(!document.documentElement||!document.body){window.__CODEX_APPEARANCE_THEME_BOOTSTRAP__=apply;document.addEventListener('DOMContentLoaded',apply,{once:true});return;}apply();})()";
        }
        if (early.empty()) {
            early = page.session->Send("Page.addScriptToEvaluateOnNewDocument", {{"source", source}}).value("identifier", "");
            if (early.empty()) throw std::runtime_error("客户端未返回早期脚本标识");
            registered = revision;
        }
        page.session->Evaluate(source);
        return Observe(page);
    }

    /// <summary>候选主题失败后回到最后验证过的载荷；气泡会话不参与本流程。</summary>
    void RollbackTheme(const std::string& reason) {
        if (!theme_.is_object() || !theme_.contains("revision")) return;
        rejectedRevision_ = theme_.at("revision").get<std::string>();
        rollbackReason_ = reason;
        if (lastGoodTheme_.empty() || lastGoodTheme_.at("revision").get<std::string>() == rejectedRevision_) {
            Set("themeApplied", false);
            Set("themeMessage", "主题应用失败：" + reason);
            // 首次应用失败不保留有问题的早期脚本，已经成功过的主题仍允许下一轮自动重试。
            for (auto& item : pages_) if (!item.second.pet) try { RestorePage(item.second, false); } catch (...) { }
            if (lastGoodTheme_.empty()) themeWanted_ = false;
            return;
        }
        Json previous = ValidateTheme(lastGoodTheme_);
        // 与界面发布串行化；若用户已经提交其他修订，不覆盖索引，也不再显示过期回滚结果。
        try {
            if (!PublishRollbackIndex(directory_, previous, rejectedRevision_, themeModified_)) {
                rollbackPendingRevision_.clear(); rollbackReason_.clear(); themeModified_ = {};
                Set("themeApplied", false); Set("themeMessage", "已收到更新的主题选择，正在等待应用");
                return;
            }
            rollbackPendingRevision_.clear();
        } catch (const std::exception& error) {
            // 发布区忙时先恢复已验证的页面效果，下一轮重试索引；期间不启动缓存准备进程。
            rollbackPendingRevision_ = rejectedRevision_;
            Report(std::string("恢复上次主题时未能切换运行配置：") + error.what());
        }
        theme_ = std::move(previous);
        bool restored = true;
        for (auto& item : pages_) {
            Page& page = item.second;
            if (page.pet) continue;
            try {
                RestorePage(page, false);
                Json observed = Observe(page);
                observed = ApplyPage(page, observed);
                restored = ThemeValid(observed, theme_.at("revision").get<std::string>()) && restored;
            } catch (const std::exception&) { restored = false; }
        }
        Set("themeApplied", restored);
        Set("themeMessage", restored ? "新主题应用失败，已恢复上次主题：" + reason : "新主题应用失败，正在验证上次主题的恢复结果：" + reason);
    }

    /// <summary>锁超时后只重试失败修订的索引恢复，新用户选择出现后立即放弃旧回滚。</summary>
    void FinishPendingRollback() {
        if (rollbackPendingRevision_.empty()) return;
        try {
            if (!PublishRollbackIndex(directory_, lastGoodTheme_, rollbackPendingRevision_, themeModified_)) {
                rollbackReason_.clear(); themeModified_ = {};
            }
            rollbackPendingRevision_.clear();
        } catch (const std::exception& error) {
            Report(std::string("重试恢复主题运行配置失败：") + error.what());
        }
    }

    /// <summary>为短时准备进程正确引用 Windows 参数，不经过命令解释器。</summary>
    static std::wstring Quote(const std::wstring& value) {
        std::wstring result = L"\""; size_t slashes = 0;
        for (wchar_t character : value) {
            if (character == L'\\') { ++slashes; continue; }
            result.append(character == L'\"' ? slashes * 2 + 1 : slashes, L'\\');
            result += character; slashes = 0;
        }
        result.append(slashes * 2, L'\\'); return result + L'\"';
    }

    /// <summary>只在实际视口超过已有缓存时短时启动准备程序，每个尺寸及修订只尝试一次。</summary>
    void PrepareCache(int width, int height) {
        if (cacheProcess_) {
            DWORD wait = WaitForSingleObject(cacheProcess_, 0);
            if (wait == WAIT_TIMEOUT && std::chrono::steady_clock::now() - cacheStarted_ < std::chrono::seconds(60)) return;
            DWORD exitCode = 1;
            if (wait == WAIT_TIMEOUT) TerminateProcess(cacheProcess_, 3);
            else GetExitCodeProcess(cacheProcess_, &exitCode);
            CloseHandle(cacheProcess_); cacheProcess_ = nullptr;
            if (!exitCode) LoadTheme();
            else Report("主题显示缓存准备失败，保留当前已应用主题");
        }
        if (!themeWanted_ || theme_.empty() || width < 320 || height < 240) return;
        int cachedWidth = theme_.value("imageWidth", 0), cachedHeight = theme_.value("imageHeight", 0);
        if (width <= cachedWidth && height <= cachedHeight) return;
        width = std::max(width, cachedWidth); height = std::max(height, cachedHeight);
        if (width > 16384 || height > 16384 || static_cast<long long>(width) * height > 50000000) return;
        std::string request = theme_.at("revision").get<std::string>() + ":" + std::to_string(width) + "x" + std::to_string(height);
        if (cacheRequest_ == request) return;
        cacheRequest_ = request;
        wchar_t executablePath[32768]; DWORD length = GetModuleFileNameW(nullptr, executablePath, 32768);
        if (!length || length >= 32768) throw std::runtime_error("无法确定主题缓存准备程序的位置");
        fs::path executable = fs::path(std::wstring(executablePath, length)).parent_path() / L"CodexPetStyle.exe";
        std::wstring command = Quote(executable.wstring()) + L" --prepare-theme-cache " + std::to_wstring(width) + L" " + std::to_wstring(height) + L" --data-dir " + Quote(directory_.wstring());
        if (!HostIpcTestId.empty()) command += L" --test-id " + Quote(HostIpcTestId);
        STARTUPINFOW startup{}; startup.cb = sizeof(startup); startup.dwFlags = STARTF_USESHOWWINDOW; startup.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, executable.parent_path().c_str(), &startup, &process))
            throw std::runtime_error("启动主题显示缓存准备程序失败，系统错误码 " + std::to_string(GetLastError()));
        CloseHandle(process.hThread); cacheProcess_ = process.hProcess; cacheStarted_ = std::chrono::steady_clock::now();
    }

    /// <summary>刷新和页面新建由早期脚本覆盖；巡检只读取标识与尺寸，不读取会话内容。</summary>
    void Tick() {
        FinishPendingRollback();
        try { if (rollbackPendingRevision_.empty()) PrepareCache(0, 0); } catch (const std::exception& error) { Report(std::string("主题显示缓存准备失败：") + error.what()); }
        if (!connectWanted_) return;
        if (identity_.empty()) {
            port_ = DiscoverPort(); Set("port", port_); Set("connected", true);
            Set("connectionMessage", "已连接 Codex");
        }
        DebugHttp http(port_);
        if (!PortOwnedByCodex(port_, CodexExecutable()) || http.Get(L"/json/version").value("webSocketDebuggerUrl", "") != identity_)
            throw std::runtime_error("Codex 调试连接已变化，正在重新发现当前实例");
        std::string petError, themeError;
        try { if (petWanted_ && (petSource_.empty() || fs::last_write_time(directory_ / L"样式配置.json") != petModified_)) LoadPet(); }
        catch (const std::exception& error) { petError = error.what(); }
        try { if (themeWanted_ && (theme_.empty() || fs::last_write_time(directory_ / L"theme-runtime.json") != themeModified_)) LoadTheme(); }
        catch (const std::exception& error) { themeError = error.what(); }
        Json targets = http.Get(L"/json/list");
        if (!targets.is_array()) throw std::runtime_error("Codex 返回的页面列表无效");
        std::set<std::string> alive;
        bool petSurface = false, petApplied = false, petInvalid = false;
        int themePages = 0, themesVerified = 0, viewportWidth = 0, viewportHeight = 0;
        Json widths = Json::array(), edgeErrors = Json::array();
        std::string rollback;
        bool inspect = std::chrono::steady_clock::now() - inspected_ >= std::chrono::seconds(30);
        for (const Json& target : targets) {
            if (target.value("type", "") != "page") continue;
            int surface = Surface(target.value("url", ""));
            if (!surface) continue;
            std::string id = target.value("id", "");
            if (id.empty()) continue;
            alive.insert(id);
            if (surface == 1 && themeWanted_) ++themePages;
            try {
                auto& page = pages_[id];
                if (page.session && page.pet != (surface == 2)) {
                    RestorePage(page, page.pet); page = Page{};
                }
                bool fresh = !page.session;
                if (fresh) {
                    page.session = std::make_unique<PageSession>(port_, target.at("webSocketDebuggerUrl").get<std::string>());
                    page.pet = surface == 2;
                    page.session->Send("Page.enable", Json::object());
                }
                Json observed = Observe(page);
                if ((page.pet && petWanted_ && !petSource_.empty()) || (!page.pet && themeWanted_ && !theme_.empty())) observed = ApplyPage(page, observed);
                if (page.pet) {
                    ReadPetPreview(page, observed);
                    petSurface = true; petApplied = PetValid(observed) || petApplied;
                    if (observed.contains("cards")) for (const Json& card : observed["cards"]) {
                        widths.push_back(card.value("width", 0.)); edgeErrors.push_back(card.value("rightEdgeError", Json()));
                    }
                    if (observed.contains("cards") && !observed["cards"].empty() && !PetValid(observed))
                        { petInvalid = true; petError = "任务卡片的渐变、宽度或右侧对齐未通过实际页面校验"; }
                } else {
                    if (themeWanted_ && !theme_.empty() && ThemeValid(observed, theme_.at("revision").get<std::string>())) ++themesVerified;
                    viewportWidth = std::max(viewportWidth, observed.value("width", 0));
                    viewportHeight = std::max(viewportHeight, observed.value("height", 0));
                }
                if (inspect && (page.pet || !page.themeRevision.empty())) {
                    // 事件监听负责日常更新；低频巡检只调用已有修复入口，不重发完整载荷。
                    page.session->Evaluate(page.pet ?
                        "(()=>{window.__CODEX_NATIVE_PET_STYLE_ALIGNMENT__?.schedule();return {checked:true};})()" :
                        "(()=>{window.__CODEX_DREAM_SKIN_STATE__?.ensure({root:true,parts:true});return {checked:true};})()");
                }
            } catch (const std::exception& error) {
                if (surface == 2) petError = error.what(); else themeError = error.what();
                std::string detail = error.what();
                bool themeFailure = surface == 1 && themeWanted_ &&
                    (detail.find("主题") != std::string::npos || detail.find("执行样式脚本失败") != std::string::npos);
                if (themeFailure) { rollback = detail; continue; }
                // 页面上下文销毁或通道断开时重连同一路由，由早期脚本和真实回读重新确认。
                auto failed = pages_.find(id);
                if (failed != pages_.end() && failed->second.session) {
                    try { RestorePage(failed->second, surface == 2); } catch (...) { }
                    pages_.erase(failed);
                }
            }
        }
        for (auto it = pages_.begin(); it != pages_.end();) {
            if (!alive.count(it->first)) it = pages_.erase(it); else ++it;
        }
        Set("viewportWidth", viewportWidth); Set("viewportHeight", viewportHeight);
        if (inspect) inspected_ = std::chrono::steady_clock::now();
        if (petWanted_) {
            petApplied = petApplied && !petInvalid;
            Set("petApplied", petApplied);
            Set("petWidths", widths); Set("petRightEdgeErrors", edgeErrors);
            Set("petMessage", !petError.empty() ? "气泡应用失败：" + petError : petApplied ? "气泡外观已应用" : petSurface ? "气泡样式已准备，等待任务卡片出现" : "已连接，请在 Codex 中打开桌宠");
            if (petApplied) try { SaveEnabled(true, true); } catch (const std::exception& error) { Set("petMessage", std::string("气泡已应用，但未能保存启动开关：") + error.what()); }
        }
        if (!rollback.empty()) { RollbackTheme(rollback); return; }
        if (themeWanted_) {
            bool themeApplied = themePages > 0 && themesVerified == themePages;
            Set("themeApplied", themeApplied);
            Set("themeImageReady", themeApplied);
            Set("themeMessage", !themeError.empty() ? "主题应用失败：" + themeError : themeApplied ?
                (rollbackReason_.empty() ? "主题已应用" : "新主题应用失败，已恢复上次主题：" + rollbackReason_) :
                themePages ? "正在等待主题样式和背景图片完成实际页面校验" : "等待 Codex 主窗口出现");
            if (themeApplied) {
                try {
                    if (lastGoodTheme_.empty() || lastGoodTheme_.at("revision") != theme_.at("revision")) {
                        WriteJson(directory_ / L"host-last-good-theme.json", theme_); lastGoodTheme_ = theme_;
                    }
                    SaveEnabled(false, true);
                } catch (const std::exception& error) { Set("themeMessage", std::string("主题已应用，但未能保存已验证配置：") + error.what()); }
            }
            try { if (themeApplied && rollbackPendingRevision_.empty()) PrepareCache(viewportWidth, viewportHeight); }
            catch (const std::exception& error) { Set("themeMessage", std::string("当前主题已保留，显示缓存准备失败：") + error.what()); }
        }
    }

    /// <summary>连接与注入统一放在工作线程，设置界面读取状态时不等待调试协议。</summary>
    void RunWorker() {
        try { LoadStartup(); } catch (const std::exception& error) { Set("connectionMessage", std::string("读取后台启动配置失败：") + error.what()); }
        while (true) {
            std::deque<std::string> actions;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                changed_.wait_for(lock, std::chrono::seconds(5), [&] { return stop_ || !actions_.empty(); });
                if (stop_) break;
                actions.swap(actions_);
            }
            for (const auto& command : actions) {
                try {
                    if (command == "connect") {
                        connectWanted_ = true;
                        // 优先端口属于连接偏好，显式连接时读取；即使气泡已恢复也能使用已保存值。
                        preferredPort_ = static_cast<int>(Number(ReadConfig(), "port", 9336, 1024, 65535));
                        Set("preferredPort", preferredPort_);
                        // 只有用户主动连接且客户端完全未运行时才使用既有安全启动路径。
                        fs::path executable = CodexExecutable();
                        if (!CodexRunning(executable)) LaunchCodex(executable, preferredPort_);
                        // 先验证可用端口再切换。优先端口不可用时 DiscoverPort 会继续使用当前有效端口。
                        std::string previousIdentity = identity_;
                        int discovered = DiscoverPort();
                        if (discovered != port_ || previousIdentity != identity_) {
                            for (auto& item : pages_) try { RestorePage(item.second, item.second.pet); } catch (...) { }
                            pages_.clear(); port_ = discovered;
                        }
                        Set("port", port_); Set("connected", true); Set("connectionMessage", "已连接 Codex");
                    }
                    else if (command == "applyPet") { LoadPet(); petWanted_ = true; connectWanted_ = true; }
                    else if (command == "applyTheme") {
                        rejectedRevision_.clear(); rollbackReason_.clear(); rollbackPendingRevision_.clear(); LoadTheme(); themeWanted_ = true; connectWanted_ = true;
                    }
                    else if (command == "restorePet") {
                        petWanted_ = false; if (Restore(true)) SaveEnabled(true, false);
                    }
                    else if (command == "restoreTheme") {
                        themeWanted_ = false; rollbackReason_.clear(); rollbackPendingRevision_.clear(); if (Restore(false)) SaveEnabled(false, false);
                    }
                } catch (const std::exception& error) {
                    Set(command.find("Theme") != std::string::npos ? "themeMessage" : command.find("Pet") != std::string::npos ? "petMessage" : "connectionMessage", error.what());
                }
            }
            try { Tick(); }
            catch (const std::exception& error) {
                Set("connected", false); Set("connectionMessage", error.what());
                Set("petApplied", false); Set("themeApplied", false);
                identity_.clear();
                // 重连前尽力撤销注册，避免旧浏览器进程保留失联后台的早期脚本。
                for (auto& item : pages_) try { RestorePage(item.second, item.second.pet); } catch (...) { }
                pages_.clear();
            }
        }
        Restore(true); Restore(false); pages_.clear();
        if (cacheProcess_) {
            if (WaitForSingleObject(cacheProcess_, 1000) == WAIT_TIMEOUT) TerminateProcess(cacheProcess_, 3);
            CloseHandle(cacheProcess_); cacheProcess_ = nullptr;
        }
    }
public:
    /// <summary>创建后台工作线程，生产恢复启用选择，测试实例默认隔离且不连接。</summary>
    explicit AppearanceEngine(const fs::path& directory) : directory_(directory) {
        state_["dataDirectory"] = Utf8(fs::absolute(directory_).wstring());
        thread_ = std::thread([this] { RunWorker(); });
    }
    ~AppearanceEngine() { Stop(); }
    AppearanceEngine(const AppearanceEngine&) = delete;
    AppearanceEngine& operator=(const AppearanceEngine&) = delete;

    /// <summary>返回独立的连接、气泡和主题状态快照。</summary>
    Json State() { std::lock_guard<std::mutex> guard(mutex_); return state_; }

    /// <summary>仅接收已列出的操作，未知命令不改变任何后台状态。</summary>
    Json Request(const Json& request) {
        std::string command = request.value("command", request.value("action", ""));
        static const std::set<std::string> accepted{"getState", "connect", "applyPet", "restorePet", "applyTheme", "restoreTheme", "show", "exit"};
        if (!accepted.count(command)) return {{"ok", false}, {"message", "无法识别的后台命令"}, {"state", State()}};
        if (command != "getState" && command != "show" && command != "exit") {
            std::lock_guard<std::mutex> guard(mutex_);
            if (actions_.size() >= 32) return {{"ok", false}, {"message", "后台正在处理外观操作，请稍后重试"}, {"state", state_}};
            if (actions_.empty() || actions_.back() != command) actions_.push_back(command);
            changed_.notify_one();
        }
        return {{"ok", true}, {"message", command == "getState" ? "状态已读取" : "操作已接收"}, {"state", State()}};
    }

    /// <summary>退出前等待两个模块完成恢复，不留下持有页面的大图和调试句柄。</summary>
    void Stop() {
        { std::lock_guard<std::mutex> guard(mutex_); stop_ = true; }
        changed_.notify_one(); if (thread_.joinable()) thread_.join();
    }
};
