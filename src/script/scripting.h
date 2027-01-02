#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "script/runtime/IE.h"

namespace intro {

class SceneDocument;

// Field type codes shared with IE.h's ScriptApi ABI.
enum class ScriptFieldType : int {
    Float = 0,
    Int = 1,
    Bool = 2,
    Vector3 = 3,
    String = 4,
    Vector2 = 5,
    Vector4 = 6,
    GameObject = 7,
};

struct ScriptFieldInfo {
    std::string name;
    ScriptFieldType type = ScriptFieldType::Float;
    float defaultValues[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    std::string defaultString;
};

struct ScriptNetworkVariableInfo {
    std::string name;
    ScriptFieldType type = ScriptFieldType::Float;
};

// RPC kind codes shared with the generated glue and the host runtime.
enum class ScriptRpcKind : int {
    Server = 0, // IE_SERVER_RPC: client -> server
    Client = 1, // IE_CLIENT_RPC: server -> all clients
    Target = 2, // IE_TARGET_RPC: server -> one client
};

struct ScriptRpcInfo {
    std::string name;
    ScriptRpcKind kind = ScriptRpcKind::Server;
    // Normalized value parameter types (const / references removed), suitable
    // for IE::Detail::RpcReader::Read<T>() in the generated dispatcher.
    std::vector<std::string> paramTypes;
};

struct ScriptClassInfo {
    std::string name;
    std::string sourcePath; // project-relative, '/' separators
    std::vector<ScriptFieldInfo> fields;
    bool isNetworkBehaviour = false;
    std::vector<ScriptNetworkVariableInfo> networkVariables;
    std::vector<ScriptRpcInfo> rpcs;
};

struct ScriptParseResult {
    std::vector<ScriptClassInfo> classes;
    std::vector<std::string> errors;
};

// Parses user C++ source for classes deriving from IE::Component and their
// public data fields (float / double / int / bool / IE::Vector2 / Vector3 /
// Vector4 / IE::GameObject / std::string). Fields in private/protected sections, static/const
// members and non-value members (pointers, references, arrays) are not
// exposed as editable parameters.
ScriptParseResult ParseScriptSource(const std::string& source,
                                    const std::string& relativePath);

const char* ScriptFieldTypeName(ScriptFieldType type);

// ---------------------------------------------------------------------------
// Script compilation (.cpp components -> .intro_build/IntroScripts.dll)
// ---------------------------------------------------------------------------

struct ScriptMessage {
    enum class Kind { Info, Warning, Error };
    Kind kind = Kind::Info;
    std::string text;
};

struct ScriptBuildResult {
    bool success = false;
    bool didCompile = false;
    std::string summary;
    std::vector<ScriptMessage> messages;
    std::vector<ScriptClassInfo> classes;
};

// Generates the glue source for the scripts attached in `scene`, compiles it
// with MSVC (hidden, no console window) into
// <projectRoot>/.intro_build/IntroScripts.dll and returns parsed diagnostics.
ScriptBuildResult CompileProjectScripts(const std::filesystem::path& projectRoot,
                                        const SceneDocument& scene);
// Same as above, but compiles the union of the scripts attached in every
// document. `nullptr` entries are ignored. Used by the editor's auto-compile
// after a script is saved so every open scene stays in sync.
ScriptBuildResult CompileProjectScripts(const std::filesystem::path& projectRoot,
                                        const std::vector<const SceneDocument*>& scenes);
// Same as above, but for an explicit snapshot of project-relative script
// paths. The compile never touches SceneDocument, so the editor can call it on
// a worker thread while the UI keeps running.
ScriptBuildResult CompileProjectScriptPaths(
    const std::filesystem::path& projectRoot,
    const std::vector<std::string>& scriptPaths);

// Path of the compiled script library for a project.
std::filesystem::path ScriptLibraryPath(const std::filesystem::path& projectRoot);
std::filesystem::path ScriptBuildDir(const std::filesystem::path& projectRoot);

// Generates the C++ glue source for the web runtime without invoking MSVC.
// The web build compiles this source together with src/web/script_host.cpp
// into a WASI reactor module instead of a Windows DLL.
struct ScriptGlueResult {
    bool success = false;
    std::string summary;
    std::vector<std::string> messages;
    std::vector<ScriptClassInfo> classes;
    std::string glue;
};

ScriptGlueResult GenerateWebScriptGlue(
    const std::filesystem::path& projectRoot,
    const std::vector<std::string>& scriptPaths);

// ---------------------------------------------------------------------------
// Runtime library loaded by the player
// ---------------------------------------------------------------------------

struct ScriptApi;
typedef void* ScriptModuleHandle;

class ScriptLibrary {
public:
    ScriptLibrary() = default;
    ~ScriptLibrary();
    ScriptLibrary(const ScriptLibrary&) = delete;
    ScriptLibrary& operator=(const ScriptLibrary&) = delete;

    bool Load(const std::filesystem::path& dllPath, std::string* error);
    void Unload();
    bool Loaded() const { return api_ != nullptr; }
    const IE::ScriptApi* Api() const { return api_; }
    int FindClass(const std::string& className) const;

private:
    ScriptModuleHandle module_ = nullptr;
    const IE::ScriptApi* api_ = nullptr;
    std::vector<std::string> classNames_;
};

} // namespace intro
