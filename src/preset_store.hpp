/// <summary>可在界面中选择和保存的外观方案，内置模板保留首次升级时的外观。</summary>
struct StylePreset {
    /// <summary>稳定标识，方案改名或重排时仍可定位。</summary>
    std::string id;
    /// <summary>界面中显示的中文方案名称。</summary>
    std::wstring name;
    /// <summary>内置模板使用另存方式修改，避免丢失原始模板。</summary>
    bool builtIn;
    /// <summary>该方案的全部外观参数。</summary>
    Json config;
};

// Qt 的元对象代码也会包含本文件，编辑状态必须在各编译单元间共享。
inline std::vector<StylePreset> presets;
inline int selectedPreset = 0;
inline Json editingConfig;

/// <summary>先写同目录临时文件再替换，连接线程不会读到只写了一半的配置。</summary>
static void WriteJson(const fs::path& path, const Json& document) {
    fs::path temporary = path.wstring() + L".tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("无法写入配置文件，请确认工具目录可写");
        output << document.dump(2, ' ', false) << "\n";
        output.flush();
        if (!output) throw std::runtime_error("配置写入未完成");
    }
    if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw SystemError("保存配置失败");
}

/// <summary>验证现有配置和方案共用的外观参数范围。</summary>
static void ValidateStyle(const Json& config) {
    MakeCss(config, false);
    Number(config, "port", 9336, 1024, 65535);
    config.value("resizeWidth", true);
}

/// <summary>序列化整个方案列表，当前工作外观独立保存在原有配置文件中。</summary>
static void SavePresets() {
    Json document = {{"version", 1}, {"selectedId", presets.at(selectedPreset).id},
        {"editorConfig", editingConfig}, {"presets", Json::array()}};
    for (const auto& preset : presets) document["presets"].push_back({
        {"id", preset.id}, {"name", Utf8(preset.name)}, {"builtIn", preset.builtIn}, {"config", preset.config}
    });
    WriteJson(toolDirectory / L"外观方案.json", document);
}

/// <summary>首次升级自动把当前外观收录为模板，后续启动读取已保存的方案。</summary>
static void LoadPresets() {
    editingConfig = ReadConfig();
    ValidateStyle(editingConfig);
    presets.clear(); selectedPreset = 0;
    fs::path file = toolDirectory / L"外观方案.json";
    if (!fs::exists(file)) {
        presets.push_back({"builtin-mint-glass", L"薄荷玻璃", true, editingConfig});
        SavePresets();
        return;
    }
    std::ifstream input(file, std::ios::binary);
    Json document = Json::parse(input);
    if (document.value("version", 0) != 1 || !document.contains("presets") || !document["presets"].is_array())
        throw std::runtime_error("方案列表格式无法识别，原文件已保留");
    std::string selected = document.value("selectedId", "builtin-mint-glass");
    for (const auto& value : document["presets"]) {
        StylePreset preset{value.at("id").get<std::string>(), Wide(value.at("name").get<std::string>()),
            value.value("builtIn", false), value.at("config")};
        if (preset.id.empty() || preset.name.empty()) throw std::runtime_error("方案标识或名称为空");
        ValidateStyle(preset.config);
        for (const auto& existing : presets) if (existing.id == preset.id || existing.name == preset.name)
            throw std::runtime_error("方案列表有重复标识或名称，原文件已保留");
        if (preset.id == selected) selectedPreset = static_cast<int>(presets.size());
        presets.push_back(std::move(preset));
    }
    if (presets.empty()) throw std::runtime_error("方案列表为空，原文件已保留");
    if (document.contains("editorConfig")) {
        ValidateStyle(document["editorConfig"]);
        editingConfig = document["editorConfig"];
    }
}

/// <summary>保存当前方案，内置模板和另存操作必须提供新的非空名称。</summary>
static void SaveStylePreset(const Json& config, const std::wstring& name, bool create) {
    ValidateStyle(config);
    auto before = presets;
    Json previousEditor = editingConfig;
    int previous = selectedPreset;
    if (create) {
        if (name.empty()) throw std::runtime_error("请输入方案名称");
        for (const auto& preset : presets) if (_wcsicmp(preset.name.c_str(), name.c_str()) == 0)
            throw std::runtime_error("已有同名方案，请换一个名称");
        FILETIME time; GetSystemTimeAsFileTime(&time);
        ULARGE_INTEGER value; value.LowPart = time.dwLowDateTime; value.HighPart = time.dwHighDateTime;
        presets.push_back({"custom-" + std::to_string(value.QuadPart), name, false, config});
        selectedPreset = static_cast<int>(presets.size()) - 1;
    } else {
        if (presets.at(selectedPreset).builtIn) throw std::runtime_error("默认模板请另存为新的方案");
        presets.at(selectedPreset).config = config;
    }
    editingConfig = config;
    try { SavePresets(); }
    catch (...) { presets = std::move(before); selectedPreset = previous; editingConfig = previousEditor; throw; }
}

/// <summary>删除用户选中的自定义方案，内置模板始终保留。</summary>
static void DeleteStylePreset() {
    if (presets.at(selectedPreset).builtIn) throw std::runtime_error("默认模板不能删除");
    auto before = presets;
    Json previousEditor = editingConfig;
    int previous = selectedPreset;
    presets.erase(presets.begin() + selectedPreset); selectedPreset = 0;
    editingConfig = presets.front().config;
    try { SavePresets(); }
    catch (...) { presets = std::move(before); selectedPreset = previous; editingConfig = previousEditor; throw; }
}
