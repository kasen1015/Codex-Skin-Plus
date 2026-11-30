/// <summary>验证地址限制与配置边界，命令模式只用于发布前检查。</summary>
static int SelfTest(bool protocol) {
    int checked = 0;
    PageSocketPath("ws://127.0.0.1:9336/devtools/page/TEST-1", 9336); ++checked;
    for (const std::string& url : {"ws://example.com:9336/devtools/page/1", "ws://127.0.0.1:9337/devtools/page/1", "ws://127.0.0.1:9336/devtools/page/x?y", "ws://127.0.0.1:9336/devtools/browser/1"}) {
        bool rejected = false; try { PageSocketPath(url, 9336); } catch (...) { rejected = true; }
        if (!rejected) return 2; ++checked;
    }
    Json config = ReadConfig(); MakeCss(config, false); MakeCss(config, true); checked += 2;
    config["titleStartColor"] = "red;}body{display:none";
    bool rejected = false; try { MakeCss(config, false); } catch (...) { rejected = true; }
    if (!rejected) return 3; ++checked;
    config = ReadConfig(); config["width"] = 80;
    rejected = false; try { MakeCss(config, false); } catch (...) { rejected = true; }
    if (!rejected) return 4; ++checked;
    config = ReadConfig();
    config["resizeWidth"] = false;
    std::ofstream css(toolDirectory / L"style-check.css"); css << MakeCss(config, false);
    config["resizeWidth"] = true;
    std::ofstream resizedCss(toolDirectory / L"style-width-check.css"); resizedCss << MakeCss(config, false);
    std::ofstream script(toolDirectory / L"injection-check.js"); script << InjectionFunction;
    if (protocol) {
        DebugHttp http(9337);
        Json targets = http.Get(L"/json/list");
        if (!targets.is_array() || targets.empty()) return 6;
        PageSession page(9337, targets[0].at("webSocketDebuggerUrl").get<std::string>());
        Json result = page.Evaluate(std::string(InjectionFunction) + "('', 'probe', false)");
        if (!result.value("surface", false) || !result.value("applied", false)) return 7;
        page.pet = true;
        page.earlyScript = page.Send("Page.addScriptToEvaluateOnNewDocument", {{"source", "void 0"}}).value("identifier", "");
        page.Restore();
        checked += 4;
    }
    std::ofstream report(toolDirectory / L"self-test.json"); report << Json{{"passed", checked}, {"codexFound", !CodexExecutable().empty()}}.dump(2);
    return 0;
}

