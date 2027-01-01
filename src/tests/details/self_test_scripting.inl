// Code completion, script parsing, attach/delete/focus sync, and compile/remount behavior.
        {
            // Runtime Mesh Renderer face ownership through the public GameObject
            // script API. The host callbacks mirror the player implementation so
            // this also checks the complete validation path a script observes.
            static SceneDocument* faceApiDoc = nullptr;
            IE::Detail::GameObjectApi faceApi{};
            faceApi.GetMeshRendererCount = [](int objectId) {
                const SceneObject* object =
                    faceApiDoc != nullptr ? faceApiDoc->FindObject(objectId) : nullptr;
                return object != nullptr ? static_cast<int>(object->meshRenderers.size()) : 0;
            };
            faceApi.GetFaceRenderer = [](int objectId, int polygonIndex) {
                const SceneObject* object =
                    faceApiDoc != nullptr ? faceApiDoc->FindObject(objectId) : nullptr;
                if (object == nullptr || polygonIndex < 0 || !object->mesh.has_value() ||
                    static_cast<size_t>(polygonIndex) >= object->mesh->polygons.size() ||
                    object->meshRenderers.empty()) {
                    return -1;
                }
                return SceneMeshRendererIndexForFace(*object,
                                                     static_cast<size_t>(polygonIndex));
            };
            faceApi.SetFaceRenderer = [](int objectId, int polygonIndex, int rendererIndex) {
                if (faceApiDoc == nullptr || polygonIndex < 0 || rendererIndex < 0) {
                    return false;
                }
                const SceneObject* object = faceApiDoc->FindObject(objectId);
                if (object == nullptr || !object->mesh.has_value() ||
                    static_cast<size_t>(polygonIndex) >= object->mesh->polygons.size() ||
                    static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
                    return false;
                }
                return faceApiDoc->AssignFacesToMeshRenderer(objectId, rendererIndex,
                                                             {polygonIndex});
            };
            faceApi.SetFaceRenderers = [](int objectId, const int* polygonIndices, int count,
                                          int rendererIndex) {
                if (faceApiDoc == nullptr || count < 0 || rendererIndex < 0 ||
                    (count > 0 && polygonIndices == nullptr)) {
                    return false;
                }
                const SceneObject* object = faceApiDoc->FindObject(objectId);
                if (object == nullptr || !object->mesh.has_value() ||
                    static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
                    return false;
                }
                const size_t polygonCount = object->mesh->polygons.size();
                std::vector<int> faces;
                for (int i = 0; i < count; ++i) {
                    const int face = polygonIndices[i];
                    if (face < 0 || static_cast<size_t>(face) >= polygonCount) {
                        return false;
                    }
                    faces.push_back(face);
                }
                return faceApiDoc->AssignFacesToMeshRenderer(objectId, rendererIndex, faces);
            };
            const IE::Detail::GameObjectApi* previousApi = IE::Detail::g_gameObjectApi;
            IE::Detail::g_gameObjectApi = &faceApi;
            SceneDocument faceDoc;
            const int faceCube = faceDoc.AddCubeObject(faceDoc.RootCollection());
            std::string faceError;
            const bool secondAdded = faceDoc.AddComponent(
                faceCube, SceneComponentType::MeshRenderer, faceError);
            faceApiDoc = &faceDoc;
            const IE::GameObject faceHandle(faceCube);
            const bool faceDefaults =
                secondAdded && faceHandle.GetMeshRendererCount() == 2 &&
                faceHandle.GetFaceRenderer(0) == 0 && faceHandle.GetFaceRenderer(5) == 0 &&
                faceHandle.GetFaceRenderer(6) == -1 &&
                faceHandle.GetFaceRenderer(-1) == -1;
            const bool singleMoved =
                faceHandle.SetFaceRenderer(0, 1) && faceHandle.GetFaceRenderer(0) == 1;
            const bool bulkMoved =
                faceHandle.SetFaceRenderers({1, 2, 3, 4, 5}, 1) &&
                faceHandle.GetFaceRenderer(1) == 1 &&
                faceHandle.GetFaceRenderer(4) == 1 && faceHandle.GetFaceRenderer(5) == 1;
            const bool invalidRejected =
                !faceHandle.SetFaceRenderer(1, -1) &&
                !faceHandle.SetFaceRenderer(1, 2) &&
                !faceHandle.SetFaceRenderers({1, 6}, 0) &&
                faceHandle.GetFaceRenderer(1) == 1;
            const bool restored =
                faceHandle.SetFaceRenderer(0, 0) &&
                faceHandle.SetFaceRenderers({1, 2, 3}, 0) &&
                faceHandle.GetFaceRenderer(0) == 0 &&
                faceHandle.GetFaceRenderer(1) == 0 &&
                faceHandle.GetFaceRenderer(2) == 0 &&
                faceHandle.GetFaceRenderer(3) == 0 &&
                faceHandle.GetFaceRenderer(4) == 1 &&
                faceHandle.GetFaceRenderer(5) == 1 &&
                faceDoc.FindObject(faceCube)->meshRenderers[1].faces ==
                    std::vector<uint32_t>{4, 5};
            check(faceDefaults && singleMoved && bulkMoved && invalidRejected && restored,
                  "script GameObject API reads and edits Mesh Renderer face ownership at runtime");
            IE::Detail::g_gameObjectApi = previousApi;
            faceApiDoc = nullptr;
        }

        // Code completion: engine API members, IE:: / std:: scopes, standard
        // library names, auto-trigger on typing, keyboard accept and Esc.
        {
            CodeEditor completionEditor(fonts);
            completionEditor.SetScale(1.0f);
            const Rect completionBody{0.0f, 0.0f, 960.0f, 620.0f};
            auto hasCompletionItem = [&](const char* label) {
                for (int i = 0; i < completionEditor.CompletionItemCount(); ++i) {
                    if (completionEditor.CompletionLabelAt(i) == label) {
                        return true;
                    }
                }
                return false;
            };

            const std::string transformSource =
                "IE::Transform* t = nullptr;\nvoid Demo() {\n    t->\n}\n";
            const std::size_t transformCaret = transformSource.find("t->") + 3;
            completionEditor.OpenBufferForPreview("complete.cpp", transformSource,
                                                   CodeLanguage::Cpp);
            completionEditor.SetCaretForPreview(transformCaret);
            completionEditor.Layout(completionBody);
            completionEditor.OpenCompletionForPreview();
            const bool transformMembers =
                completionEditor.CompletionOpen() &&
                hasCompletionItem("position") && hasCompletionItem("rotation") &&
                hasCompletionItem("forward") && hasCompletionItem("GetComponent") == false;
            DrawList completionDraw;
            completionEditor.Draw(completionDraw, completionBody);
            const bool completionDraws =
                !completionEditor.CompletionPopupRect().empty() &&
                !completionDraw.Vertices().empty();
            check(transformMembers && completionDraws,
                  "completion after t-> lists IE::Transform fields/methods and draws a popup");

            completionEditor.OpenBufferForPreview(
                "string-member.cpp", "std::string name;\nname.", CodeLanguage::Cpp);
            completionEditor.SetCaretForPreview(25);
            completionEditor.OpenCompletionForPreview();
            const bool stringMembers = hasCompletionItem("substr") &&
                                       hasCompletionItem("push_back") &&
                                       hasCompletionItem("c_str") &&
                                       hasCompletionItem("Position") == false;
            const std::string autoSource =
                "void F() {\n    auto* t = GetComponent<IE::Transform>();\n    t->\n}\n";
            completionEditor.OpenBufferForPreview("auto-member.cpp", autoSource,
                                                   CodeLanguage::Cpp);
            completionEditor.SetCaretForPreview(autoSource.rfind("t->") + 3);
            completionEditor.OpenCompletionForPreview();
            const bool autoMembers = hasCompletionItem("position") &&
                                     hasCompletionItem("substr") == false;
            check(stringMembers && autoMembers,
                  "member completion infers std::string variables and auto GetComponent<T>() types");

            // All IE::NetworkBehaviour / networking API symbols are offered.
            auto hasCppCandidate = [](const std::string& source, const char* label) {
                const CompletionResult result = CppCompletions(source, source.size());
                for (const CompletionItem& item : result.items) {
                    if (item.label == label) {
                        return true;
                    }
                }
                return false;
            };
            const std::string netIeScope = "IE::";
            const std::string netNbScope = "IE::NetworkBehaviour::";
            const std::string netNmScope = "IE::NetworkManager::";
            const std::string globalScope = "";
            const bool ieNetworkTypes =
                hasCppCandidate(netIeScope, "NetworkBehaviour") &&
                hasCppCandidate(netIeScope, "NetworkManager") &&
                hasCppCandidate(netIeScope, "NetworkVariable") &&
                hasCppCandidate(netIeScope, "NetworkRole");
            const bool rpcMacros =
                hasCppCandidate(globalScope, "IE_SERVER_RPC") &&
                hasCppCandidate(globalScope, "IE_CLIENT_RPC") &&
                hasCppCandidate(globalScope, "IE_TARGET_RPC");
            const bool nbMembers =
                hasCppCandidate(netNbScope, "OnNetworkSpawn") &&
                hasCppCandidate(netNbScope, "OnOwnershipChanged") &&
                hasCppCandidate(netNbScope, "ServerRpc") &&
                hasCppCandidate(netNbScope, "ClientRpc") &&
                hasCppCandidate(netNbScope, "TargetRpc") &&
                hasCppCandidate(netNbScope, "OwnerRpc") &&
                hasCppCandidate(netNbScope, "IsServer") &&
                hasCppCandidate(netNbScope, "IsOwner") &&
                hasCppCandidate(netNbScope, "syncPosition") &&
                hasCppCandidate(netNbScope, "GetComponent");
            const bool nmMembers =
                hasCppCandidate(netNmScope, "StartServer") &&
                hasCppCandidate(netNmScope, "StartHost") &&
                hasCppCandidate(netNmScope, "StartClient") &&
                hasCppCandidate(netNmScope, "Spawn") &&
                hasCppCandidate(netNmScope, "GetRole");
            const std::string derivedNb =
                "class DemoNet : public IE::NetworkBehaviour {\npublic:\n    void Start() {\n        OnNet\n    }\n};\n";
            const std::size_t netDerivedCaret = derivedNb.find("OnNet") + 5;
            auto hasDerivedCandidate = [&](const char* label) {
                const CompletionResult result = CppCompletions(derivedNb, netDerivedCaret);
                for (const CompletionItem& item : result.items) {
                    if (item.label == label) {
                        return true;
                    }
                }
                return false;
            };
            const bool derivedHooks = hasDerivedCandidate("OnNetworkSpawn") &&
                                      hasDerivedCandidate("OnNetworkDespawn") &&
                                      hasDerivedCandidate("OnNetworkTick");
            check(ieNetworkTypes, "code completion lists IE networking types and NetworkRole");
            check(rpcMacros, "code completion lists IE_SERVER_RPC / IE_CLIENT_RPC / IE_TARGET_RPC macros");
            check(nbMembers, "code completion lists all IE::NetworkBehaviour members and inherited Component API");
            check(nmMembers, "code completion lists IE::NetworkManager server/client/spawn API");
            check(derivedHooks, "code completion offers network lifecycle hooks in classes derived from IE::NetworkBehaviour");

            completionEditor.OpenBufferForPreview("scope.cpp", "IE::", CodeLanguage::Cpp);
            completionEditor.SetCaretForPreview(4);
            completionEditor.OpenCompletionForPreview();
            const bool ieScope = hasCompletionItem("Vector3") &&
                                 hasCompletionItem("Transform") &&
                                 hasCompletionItem("KeyCode") &&
                                 hasCompletionItem("KEY_SPACE");

            completionEditor.OpenBufferForPreview("std.cpp", "std::", CodeLanguage::Cpp);
            completionEditor.SetCaretForPreview(5);
            completionEditor.OpenCompletionForPreview();
            const bool stdScope = hasCompletionItem("vector") &&
                                  hasCompletionItem("string") &&
                                  hasCompletionItem("sort") &&
                                  hasCompletionItem("nearbyint");

            completionEditor.OpenBufferForPreview("globals.cpp", "ne", CodeLanguage::Cpp);
            completionEditor.SetCaretForPreview(2);
            completionEditor.OpenCompletionForPreview();
            const bool stdGlobals = hasCompletionItem("nearbyint") &&
                                    hasCompletionItem("negate") &&
                                    hasCompletionItem("next") &&
                                    hasCompletionItem("NewScript") == false;
            check(ieScope && stdScope && stdGlobals,
                  "completion covers IE:: engine symbols, std:: names and global C++ library names");

            completionEditor.OpenBufferForPreview("accept.cpp", "std::vec", CodeLanguage::Cpp);
            completionEditor.SetCaretForPreview(8);
            completionEditor.OpenCompletionForPreview();
            const bool acceptCandidate = completionEditor.CompletionOpen() &&
                                         completionEditor.CompletionSelectedIndex() == 0 &&
                                         completionEditor.CompletionLabelAt(0) == "vector";
            UiInput acceptCompletion;
            acceptCompletion.time = 200.0;
            acceptCompletion.keys = {GLFW_KEY_ENTER};
            (void)completionEditor.Update(acceptCompletion, completionBody, true);
            check(acceptCandidate && !completionEditor.CompletionOpen() &&
                      completionEditor.ActiveText() == "std::vector",
                  "Enter accepts the selected completion and replaces the typed prefix");

            completionEditor.OpenBufferForPreview("escape.cpp", "std::", CodeLanguage::Cpp);
            completionEditor.SetCaretForPreview(5);
            completionEditor.OpenCompletionForPreview();
            UiInput closeCompletion;
            closeCompletion.time = 201.0;
            closeCompletion.keys = {GLFW_KEY_ESCAPE};
            (void)completionEditor.Update(closeCompletion, completionBody, true);
            check(!completionEditor.CompletionOpen(), "Escape closes the completion popup");

            CodeEditor typingEditor(fonts);
            typingEditor.OpenBufferForPreview("typing.cpp", "", CodeLanguage::Cpp);
            UiInput typing;
            typing.time = 1.0;
            typing.chars = {'n', 'e'};
            (void)typingEditor.Update(typing, completionBody, true);
            bool typingHasNearbyint = false;
            for (int i = 0; i < typingEditor.CompletionItemCount(); ++i) {
                typingHasNearbyint =
                    typingHasNearbyint || typingEditor.CompletionLabelAt(i) == "nearbyint";
            }
            check(typingEditor.CompletionOpen() && typingHasNearbyint,
                  "typing two letters automatically opens code completion");

            // User-defined member completion: fields, methods, inherited
            // members, pointer receivers, chains, scope lookup and this->.
            const std::string memberSource =
                "struct Unit {\n"
                "    int health = 100;\n"
                "    std::string name;\n"
                "    int value = 1;\n"
                "protected:\n"
                "    int shield = 2;\n"
                "public:\n"
                "    int Health() const;\n"
                "    void Heal(int amount);\n"
                "};\n"
                "struct Holder {\n"
                "    Unit unit;\n"
                "    static int count;\n"
                "    static Holder Create();\n"
                "};\n"
                "struct Derived : public Unit {\n"
                "public:\n"
                "    int own = 1;\n"
                "    int Health() const;\n"
                "};\n"
                "Unit unit;\n"
                "Unit* p = &unit;\n"
                "Holder h;\n"
                "Derived d;\n"
                "void Test() {\n"
                "    h.unit.\n"
                "    p->\n"
                "    d.\n"
                "    Derived::\n"
                "    Unit copy = unit;\n"
                "    copy.\n"
                "}\n";
            auto findCompletion = [](const CompletionResult& completion,
                                     const char* label) -> const CompletionItem* {
                for (const CompletionItem& item : completion.items) {
                    if (item.label == label) {
                        return &item;
                    }
                }
                return nullptr;
            };
            auto completionsAt = [&](const std::string& source,
                                     std::size_t caret) {
                return CppCompletions(source, caret);
            };
            const std::size_t unitCaret = memberSource.rfind("h.unit.") + 7;
            CompletionResult unitMembers = completionsAt(memberSource, unitCaret);
            const CompletionItem* healthItem = findCompletion(unitMembers, "health");
            const CompletionItem* nameItem = findCompletion(unitMembers, "name");
            const CompletionItem* healItem = findCompletion(unitMembers, "Heal");
            check(healthItem && healthItem->kind == CompletionKind::Field &&
                      healthItem->detail == "int" && nameItem &&
                      nameItem->kind == CompletionKind::Field && healItem &&
                      healItem->kind == CompletionKind::Method &&
                      healItem->insertText == "Heal" &&
                      !findCompletion(unitMembers, "shield") &&
                      !findCompletion(unitMembers, "substr"),
                  "completion lists a user object's fields and methods without unrelated built-ins");

            const std::size_t pointerCaret = memberSource.rfind("p->") + 3;
            CompletionResult pointerMembers = completionsAt(memberSource, pointerCaret);
            const std::size_t chainCaret = memberSource.rfind("h.unit.") + 7;
            CompletionResult chain = completionsAt(memberSource, chainCaret);
            check(findCompletion(pointerMembers, "Health") &&
                      findCompletion(chain, "health") &&
                      findCompletion(chain, "Heal"),
                  "completion resolves pointer receivers and holder.unit member chains");

            const std::size_t derivedCaret = memberSource.rfind("    d.") + 6;
            CompletionResult derivedMembers = completionsAt(memberSource, derivedCaret);
            int healthCount = 0;
            const CompletionItem* derivedHealth = nullptr;
            for (const CompletionItem& item : derivedMembers.items) {
                if (item.label == "Health") {
                    ++healthCount;
                    if (!derivedHealth) {
                        derivedHealth = &item;
                    }
                }
            }
            check(findCompletion(derivedMembers, "own") &&
                      findCompletion(derivedMembers, "health") &&
                      findCompletion(derivedMembers, "Heal") &&
                      healthCount == 1 && derivedHealth &&
                      derivedHealth->detail.find("Health") != std::string::npos &&
                      !findCompletion(derivedMembers, "shield"),
                  "completion includes public inherited members and prefers the derived override");

            const std::string scopeSource =
                "struct Holder { static int count; static Holder Create(); Unit unit; };\nHolder::";
            CompletionResult staticMembers =
                completionsAt(scopeSource, scopeSource.size());
            check(findCompletion(staticMembers, "count") &&
                      findCompletion(staticMembers, "Create") &&
                      !findCompletion(staticMembers, "unit"),
                  "Type:: completion lists only static members");

            const std::string acceptSource =
                "struct Unit { int health; };\nUnit unit;\nvoid F() { unit.he }";
            const std::size_t acceptCaret = acceptSource.rfind("he }") + 2;
            CompletionResult acceptMembers = completionsAt(acceptSource, acceptCaret);
            const CompletionItem* acceptHealth = findCompletion(acceptMembers, "health");
            check(acceptHealth && acceptMembers.replaceStart == acceptCaret - 2 &&
                      acceptMembers.replaceEnd == acceptCaret &&
                      acceptMembers.prefix == "he" &&
                      acceptHealth->insertText == "health",
                  "accepting a member completion replaces only the typed member prefix");

            const std::string insideSource =
                "struct Unit { int health; protected: int shield; public: int Health() const; };\n"
                "struct Inside : public Unit {\n"
                "public:\n"
                "    int own = 1;\n"
                "    int Ping() { return he; }\n"
                "    int Safe() { return this->sh; }\n"
                "};\n";
            const std::size_t bareCaret = insideSource.rfind("he;") + 2;
            CompletionResult bareMembers = completionsAt(insideSource, bareCaret);
            const std::size_t thisCaret = insideSource.rfind("sh;") + 2;
            CompletionResult thisMembers = completionsAt(insideSource, thisCaret);
            check(findCompletion(bareMembers, "health") &&
                      findCompletion(bareMembers, "Health") &&
                      findCompletion(thisMembers, "shield"),
                  "unqualified and this-> completion include own and inherited members with member access");

            const std::string componentSource =
                "class Spin : public IE::Component {\n"
                "public:\n"
                "    void Update() {\n"
                "        Get\n"
                "        this->Get\n"
                "    }\n"
                "};\n"
                "Spin* spinPtr = nullptr;\n"
                "void Outside() { spinPtr->Get }\n";
            const std::size_t bareGetCaret = componentSource.find("        Get") + 11;
            CompletionResult bareComponentMembers =
                completionsAt(componentSource, bareGetCaret);
            const std::size_t thisGetCaret = componentSource.find("this->Get") + 9;
            CompletionResult thisComponentMembers =
                completionsAt(componentSource, thisGetCaret);
            const std::size_t pointerGetCaret = componentSource.find("spinPtr->Get") + 12;
            CompletionResult pointerComponentMembers =
                completionsAt(componentSource, pointerGetCaret);
            check(findCompletion(bareComponentMembers, "GetComponent") &&
                      findCompletion(bareComponentMembers, "GetComponents") &&
                      findCompletion(thisComponentMembers, "GetComponent") &&
                      findCompletion(thisComponentMembers, "GetComponents") &&
                      findCompletion(pointerComponentMembers, "GetComponent") &&
                      findCompletion(pointerComponentMembers, "GetComponents"),
                  "components inheriting IE::Component offer GetComponent/GetComponents completion");

            // Engine handles, enum scopes and inherited UI members must be
            // completed from the generated built-in symbol table.
            const std::string engineHandleSource =
                "void Probe(IE::Rigidbody* body, IE::Rigidbody value, IE::Collider& c) {\n"
                "    body->Add\n"
                "    value.SetI\n"
                "    c.Set\n"
                "    IE::ForceMode::\n"
                "    IE::ColliderShape::\n"
                "    IE::CapsuleDirection::\n"
                "    IE::Application::\n"
                "    IE::Window::Cl\n"
                "}\n";
            const std::size_t rbPointerCaret = engineHandleSource.rfind("body->Add") + 9;
            const std::size_t rbValueCaret = engineHandleSource.rfind("value.SetI") + 10;
            const std::size_t colliderCaret = engineHandleSource.rfind("c.Set") + 5;
            const std::size_t forceCaret =
                engineHandleSource.rfind("IE::ForceMode::") + 15;
            const std::size_t shapeCaret =
                engineHandleSource.rfind("IE::ColliderShape::") + 19;
            const std::size_t capsuleCaret =
                engineHandleSource.rfind("IE::CapsuleDirection::") + 22;
            const std::size_t applicationCaret =
                engineHandleSource.rfind("IE::Application::") + 17;
            const std::size_t windowCaret = engineHandleSource.rfind("IE::Window::Cl") + 14;
            CompletionResult rbPointer = completionsAt(engineHandleSource, rbPointerCaret);
            CompletionResult rbValue = completionsAt(engineHandleSource, rbValueCaret);
            CompletionResult colliderMembers = completionsAt(engineHandleSource, colliderCaret);
            CompletionResult forceModes = completionsAt(engineHandleSource, forceCaret);
            CompletionResult colliderShapes = completionsAt(engineHandleSource, shapeCaret);
            CompletionResult capsuleDirections =
                completionsAt(engineHandleSource, capsuleCaret);
            CompletionResult applicationMembers =
                completionsAt(engineHandleSource, applicationCaret);
            CompletionResult windowMembers = completionsAt(engineHandleSource, windowCaret);
            check(findCompletion(rbPointer, "AddForce") &&
                      findCompletion(rbPointer, "AddExplosionForce") &&
                      findCompletion(rbValue, "SetInterpolate") &&
                      findCompletion(colliderMembers, "SetBoxPosition") &&
                      findCompletion(colliderMembers, "SetTrigger") &&
                      !findCompletion(rbPointer, "substr"),
                  "Rigidbody / Collider -> and . completion lists the physics handle methods");
            check(findCompletion(forceModes, "Force") &&
                      findCompletion(forceModes, "Impulse") &&
                      findCompletion(forceModes, "Acceleration") &&
                      findCompletion(forceModes, "VelocityChange") &&
                      findCompletion(colliderShapes, "Box") &&
                      findCompletion(colliderShapes, "Capsule") &&
                      findCompletion(capsuleDirections, "X") &&
                      findCompletion(capsuleDirections, "Y") &&
                      findCompletion(capsuleDirections, "Z"),
                  "IE::ForceMode:: and the other public API enum scopes list their enumerators");
            check(findCompletion(applicationMembers, "Quit") &&
                      findCompletion(windowMembers, "Close"),
                  "Application::Quit and Window::Close are offered by code completion");
        }

        const std::filesystem::path workspaceProject = workRoot / L"workspace-project";
        std::filesystem::create_directories(workspaceProject / L"src" / L"core", ec);
        std::filesystem::create_directories(workspaceProject / L"assets", ec);
        {
            auto writeProjectFile = [](const std::filesystem::path& path, const char* text) {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << text;
            };
            writeProjectFile(workspaceProject / L"project.intro", "{}\n");
            writeProjectFile(workspaceProject / L"README.md", "# Workspace\n");
            writeProjectFile(workspaceProject / L"src" / L"main.cpp", "int main() {}\n");
            writeProjectFile(workspaceProject / L"src" / L"core" / L"engine.cpp", "// engine\n");
            writeProjectFile(workspaceProject / L"assets" / L"logo.txt", "logo\n");
        }

        EditorPage workspaceEditor(fonts);
        workspaceEditor.SetViewport(1280.0f, 800.0f, 1.0f);
        workspaceEditor.SetTheme(MakeTheme(true));
        workspaceEditor.SetProjectRoot(workspaceProject);
        workspaceEditor.CloseTransientForPreview();
        auto& workspace = workspaceEditor.Workspace();
        auto nearlyEqual = [](float a, float b) { return std::fabs(a - b) < 0.75f; };
        auto sameRect = [&](const Rect& a, const Rect& b) {
            return nearlyEqual(a.x, b.x) && nearlyEqual(a.y, b.y) &&
                   nearlyEqual(a.w, b.w) && nearlyEqual(a.h, b.h);
        };
        auto openViewItem = [&](int item, double time) {
            const Rect title = workspaceEditor.MenuTitleRect(4);
            clickEditor(workspaceEditor, title.center().x, title.center().y, time);
            const Rect entry = workspaceEditor.MenuItemRect(4, item);
            clickEditor(workspaceEditor, entry.center().x, entry.center().y, time + 0.1);
        };
        auto findExplorerRow = [&](int panelId, const std::string& name) {
            for (int i = 0; i < workspace.ExplorerRowCount(panelId); ++i) {
                if (workspace.ExplorerRowName(panelId, i) == name) {
                    return i;
                }
            }
            return -1;
        };

        UiInput workspaceIdle;
        workspaceIdle.time = 5.0;
        workspaceIdle.mouseX = 400.0f;
        workspaceIdle.mouseY = 400.0f;
        (void)workspaceEditor.Update(workspaceIdle);
        const Rect workArea = workspace.WorkArea();
        check(workspace.PanelCount() == 0, "editor workspace starts empty");
        check(nearlyEqual(workArea.y, 34.0f) && nearlyEqual(workArea.w, 1280.0f) &&
                  nearlyEqual(workArea.h, 766.0f),
              "workspace covers everything below the menu bar");

        openViewItem(0, 10.0);
        check(workspace.PanelCount() == 1 && workspace.ExplorerCount() == 1,
              "view->file explorer opens a file explorer panel");
        const int firstExplorerId = workspace.PanelIdAt(0);
        check(sameRect(workspace.PanelRect(firstExplorerId), workArea),
              "a lone file explorer fills the whole editor window");
        check(workspace.PanelHeaderRect(firstExplorerId).empty(),
              "file explorer panels no longer reserve a separate header row");
        {
            const Rect title = workspace.PanelTitleRect(firstExplorerId);
            const Rect rootRow = workspace.ExplorerRowRect(firstExplorerId, 0);
            const Rect close = workspace.PanelCloseRect(firstExplorerId);
            check(sameRect(title, rootRow) &&
                      nearlyEqual(rootRow.y, workspace.PanelRect(firstExplorerId).y),
                  "the project root row becomes the explorer title row");
            check(!close.empty() &&
                      close.x >= title.x && close.right() <= title.right() &&
                      close.y >= title.y && close.bottom() <= title.bottom(),
                  "the explorer close button sits on the project root row");
        }

        openViewItem(0, 10.3);
        check(workspace.PanelCount() == 2 && workspace.ExplorerCount() == 2,
              "the same editor opens multiple file explorers");
        check(workspace.PanelTitleAt(0) != workspace.PanelTitleAt(1),
              "multiple file explorers have distinct titles");
        const int secondExplorerId = workspace.PanelIdAt(1);
        {
            const Rect left = workspace.PanelRect(firstExplorerId);
            const Rect right = workspace.PanelRect(secondExplorerId);
            check(nearlyEqual(left.right(), right.x) && left.w > 0.0f && right.w > 0.0f,
                  "a second file explorer splits the first one side by side");
            check(workspace.SplitterCount() == 1, "two panels expose one draggable edge");
        }

        {
            const Rect edge = workspace.SplitterRects().front();
            UiInput hoverEdge;
            hoverEdge.time = 10.5;
            hoverEdge.mouseX = edge.center().x;
            hoverEdge.mouseY = edge.center().y;
            check(workspaceEditor.Update(hoverEdge) == CursorType::ResizeHorizontal,
                  "hovering the edge between two panels shows a horizontal resize cursor");

            const float dividerX = edge.center().x;
            const float firstWidthBefore = workspace.PanelRect(firstExplorerId).w;
            UiInput edgeDown;
            edgeDown.time = 10.6;
            edgeDown.mouseX = dividerX;
            edgeDown.mouseY = 300.0f;
            edgeDown.mouseDown = true;
            edgeDown.mousePressed = true;
            (void)workspaceEditor.Update(edgeDown);
            UiInput edgeMove = edgeDown;
            edgeMove.time = 10.65;
            edgeMove.mousePressed = false;
            edgeMove.mouseX = dividerX + 96.0f;
            (void)workspaceEditor.Update(edgeMove);
            UiInput edgeUp = edgeMove;
            edgeUp.time = 10.7;
            edgeUp.mouseDown = false;
            edgeUp.mouseReleased = true;
            (void)workspaceEditor.Update(edgeUp);
            check(nearlyEqual(workspace.PanelRect(firstExplorerId).w, firstWidthBefore + 96.0f),
                  "dragging the edge between two panels resizes both");
            check(nearlyEqual(workspace.PanelRect(firstExplorerId).right(),
                              workspace.PanelRect(secondExplorerId).x),
                  "resized panels remain flush against each other");
            check(nearlyEqual(workspace.PanelRect(firstExplorerId).w +
                                  workspace.PanelRect(secondExplorerId).w,
                              workArea.w),
                  "resizing keeps the panels covering the workspace");
        }

        check(workspace.ExplorerRowCount(firstExplorerId) >= 4,
              "file explorer lists the project folder and its entries");
        {
            const int srcRow = findExplorerRow(firstExplorerId, "src");
            check(srcRow >= 0 && workspace.ExplorerRowIsDirectory(firstExplorerId, srcRow),
                  "file explorer lists the src folder");
            const int rowsBefore = workspace.ExplorerRowCount(firstExplorerId);
            const Rect chevron = workspace.ExplorerChevronRect(firstExplorerId, srcRow);
            clickEditor(workspaceEditor, chevron.center().x, chevron.center().y, 11.0);
            const int srcRowAfter = findExplorerRow(firstExplorerId, "src");
            check(srcRowAfter >= 0 && workspace.ExplorerRowExpanded(firstExplorerId, srcRowAfter),
                  "clicking the folder chevron expands it");
            check(workspace.ExplorerRowCount(firstExplorerId) > rowsBefore &&
                      findExplorerRow(firstExplorerId, "main.cpp") >= 0,
                  "expanded folder rows show their children");
            const int coreRow = findExplorerRow(firstExplorerId, "core");
            check(coreRow >= 0 && !workspace.ExplorerRowExpanded(firstExplorerId, coreRow),
                  "nested folder rows start collapsed");
            if (coreRow >= 0) {
                const Rect coreRect = workspace.ExplorerRowRect(firstExplorerId, coreRow);
                clickEditor(workspaceEditor, coreRect.x + 120.0f, coreRect.center().y, 11.2);
                check(!workspace.ExplorerRowExpanded(firstExplorerId,
                                                     findExplorerRow(firstExplorerId, "core")),
                      "single click selects a folder without toggling it");
                clickEditor(workspaceEditor, coreRect.x + 120.0f, coreRect.center().y, 11.3);
                const int coreRowAfter = findExplorerRow(firstExplorerId, "core");
                check(coreRowAfter >= 0 &&
                          workspace.ExplorerRowExpanded(firstExplorerId, coreRowAfter) &&
                          findExplorerRow(firstExplorerId, "engine.cpp") >= 0,
                      "double-clicking a folder row expands it");
            }
        }

        {
            const Rect header = workspace.PanelTitleRect(secondExplorerId);
            const Rect firstBefore = workspace.PanelRect(firstExplorerId);
            UiInput dragDown;
            dragDown.time = 11.5;
            dragDown.mouseX = header.x + std::min(header.w * 0.4f, 80.0f);
            dragDown.mouseY = header.center().y;
            dragDown.mouseDown = true;
            dragDown.mousePressed = true;
            (void)workspaceEditor.Update(dragDown);
            UiInput dragMove = dragDown;
            dragMove.time = 11.55;
            dragMove.mousePressed = false;
            dragMove.mouseX = firstBefore.x + firstBefore.w * 0.15f;
            dragMove.mouseY = firstBefore.y + firstBefore.h * 0.5f;
            (void)workspaceEditor.Update(dragMove);
            check(workspace.IsDraggingPanel() &&
                      workspace.DraggingPanelId() == secondExplorerId,
                  "dragging the explorer title row starts a panel drag");
            check(workspace.CurrentDropZone() == DropZone::Left,
                  "the left edge drop zone is detected while dragging");
            UiInput dragUp = dragMove;
            dragUp.time = 11.6;
            dragUp.mouseDown = false;
            dragUp.mouseReleased = true;
            (void)workspaceEditor.Update(dragUp);
            check(!workspace.IsDraggingPanel(), "dropping ends the panel drag");
            check(workspace.PanelRect(secondExplorerId).x <
                      workspace.PanelRect(firstExplorerId).x,
                  "dropping a panel on another panel's left edge rearranges the layout");
            check(workspace.SplitterCount() == 1, "rearranged panels still share one edge");
        }

        openViewItem(0, 12.0);
        check(workspace.PanelCount() == 3 && workspace.ExplorerCount() == 3,
              "a third file explorer can be opened in the same editor");
        check(workspace.SplitterCount() == 2, "three panels expose two draggable edges");
        {
            float area = 0.0f;
            for (int i = 0; i < workspace.PanelCount(); ++i) {
                const Rect panelRect = workspace.PanelRect(workspace.PanelIdAt(i));
                area += panelRect.w * panelRect.h;
            }
            check(nearlyEqual(area, workArea.w * workArea.h),
                  "three panels tile the workspace without gaps");
            bool hasHorizontal = false;
            bool hasVertical = false;
            int verticalIndex = -1;
            for (int i = 0; i < workspace.SplitterCount(); ++i) {
                if (workspace.SplitterHorizontalAt(i)) {
                    hasHorizontal = true;
                } else {
                    hasVertical = true;
                    verticalIndex = i;
                }
            }
            check(hasHorizontal && hasVertical,
                  "multi-panel layout has both horizontal and vertical edges");
            if (verticalIndex >= 0) {
                const Rect edge = workspace.SplitterRects()[verticalIndex];
                UiInput hoverEdge;
                hoverEdge.time = 12.2;
                hoverEdge.mouseX = edge.center().x;
                hoverEdge.mouseY = edge.center().y;
                check(workspaceEditor.Update(hoverEdge) == CursorType::ResizeVertical,
                      "hovering a horizontal edge shows a vertical resize cursor");
                const float topHeightBefore = workspace.PanelRect(secondExplorerId).h;
                UiInput edgeDown;
                edgeDown.time = 12.3;
                edgeDown.mouseX = edge.center().x;
                edgeDown.mouseY = edge.center().y;
                edgeDown.mouseDown = true;
                edgeDown.mousePressed = true;
                (void)workspaceEditor.Update(edgeDown);
                UiInput edgeMove = edgeDown;
                edgeMove.time = 12.35;
                edgeMove.mousePressed = false;
                edgeMove.mouseY -= 80.0f;
                (void)workspaceEditor.Update(edgeMove);
                UiInput edgeUp = edgeMove;
                edgeUp.time = 12.4;
                edgeUp.mouseDown = false;
                edgeUp.mouseReleased = true;
                (void)workspaceEditor.Update(edgeUp);
                check(nearlyEqual(workspace.PanelRect(secondExplorerId).h,
                                  topHeightBefore - 80.0f),
                      "dragging a horizontal edge resizes the stacked panels");
            }
        }

        {
            int closeClicks = 0;
            while (workspace.PanelCount() > 0 && closeClicks < 8) {
                const Rect close = workspace.PanelCloseRect(workspace.PanelIdAt(0));
                clickEditor(workspaceEditor, close.center().x, close.center().y,
                            13.0 + 0.1 * static_cast<double>(closeClicks));
                ++closeClicks;
            }
            check(workspace.PanelCount() == 0 && workspace.SplitterCount() == 0,
                  "closing panels removes them and their edges");
        }

        openViewItem(0, 14.0);
        check(workspace.PanelCount() == 1 &&
                  sameRect(workspace.PanelRect(workspace.PanelIdAt(0)), workspace.WorkArea()),
              "opening a panel again with no other panels fills the window");
        workspaceEditor.SetViewport(1000.0f, 700.0f, 1.0f);
        check(nearlyEqual(workspace.WorkArea().w, 1000.0f) &&
                  nearlyEqual(workspace.WorkArea().h, 666.0f) &&
                  sameRect(workspace.PanelRect(workspace.PanelIdAt(0)), workspace.WorkArea()),
              "a lone panel follows a window resize and keeps filling the workspace");

        openViewItem(1, 15.0);
        check(workspace.PanelCount() == 2 &&
                  workspace.PanelTypeAt(1) == PanelType::CodeEditor,
              "view->code editor opens a code editor placeholder");
        openViewItem(2, 15.3);
        check(workspace.PanelCount() == 3 &&
                  workspace.PanelTypeAt(2) == PanelType::SceneEditor &&
                  workspace.SceneViewRatio(workspace.PanelIdAt(2)) > 0.0f &&
                  workspace.SceneViewRatio(workspace.PanelIdAt(2)) < 1.0f,
              "view->scene editor opens a scene editor with an internal empty properties panel");
        DrawList workspaceDraw;
        workspaceEditor.Draw(workspaceDraw);
        check(!workspaceDraw.Vertices().empty() && !workspaceDraw.Commands().empty(),
              "workspace panels draw custom geometry");

        {
            EditorWorkspace swapWorkspace(fonts, workspaceProject);
            swapWorkspace.SetViewport(1280.0f, 800.0f, 1.0f);
            swapWorkspace.SetTheme(MakeTheme(true));
            const int leftId = swapWorkspace.OpenPanel(PanelType::FileExplorer);
            const int rightId = swapWorkspace.OpenPanel(PanelType::FileExplorer);
            const Rect header = swapWorkspace.PanelTitleRect(rightId);
            const Rect leftRect = swapWorkspace.PanelRect(leftId);
            UiInput dragDown;
            dragDown.time = 20.0;
            dragDown.mouseX = header.x + 40.0f;
            dragDown.mouseY = header.center().y;
            dragDown.mouseDown = true;
            dragDown.mousePressed = true;
            (void)swapWorkspace.Update(dragDown);
            UiInput dragMove = dragDown;
            dragMove.time = 20.05;
            dragMove.mousePressed = false;
            dragMove.mouseX = leftRect.center().x;
            dragMove.mouseY = leftRect.center().y;
            (void)swapWorkspace.Update(dragMove);
            const bool centerZone = swapWorkspace.CurrentDropZone() == DropZone::Center;
            UiInput dragUp = dragMove;
            dragUp.time = 20.1;
            dragUp.mouseDown = false;
            dragUp.mouseReleased = true;
            (void)swapWorkspace.Update(dragUp);
            check(centerZone && swapWorkspace.PanelRect(rightId).x <
                                    swapWorkspace.PanelRect(leftId).x,
                  "dropping a panel on another panel's center swaps their positions");
        }

        {
            EditorPage animPage(fonts);
            animPage.SetViewport(1280.0f, 800.0f, 1.0f);
            animPage.SetTheme(MakeTheme(true));
            animPage.SetProjectRoot(workspaceProject);
            animPage.CloseTransientForPreview();
            animPage.Workspace().OpenPanel(PanelType::FileExplorer);
            const int animPanel = animPage.Workspace().PanelIdAt(0);
            UiInput settle;
            settle.time = 30.0;
            settle.mouseX = 640.0f;
            settle.mouseY = 400.0f;
            (void)animPage.Update(settle);
            const Rect rootRect = animPage.Workspace().ExplorerRowRect(animPanel, 0);
            UiInput rightDown;
            rightDown.time = 30.05;
            rightDown.mouseX = rootRect.x + 120.0f;
            rightDown.mouseY = rootRect.center().y;
            rightDown.mousePressedRight = true;
            (void)animPage.Update(rightDown);
            check(animPage.Workspace().ActionMenuOpen() &&
                      animPage.Workspace().ActionMenuAnimation() < 1.0f,
                  "the file operations menu starts a pop-in animation");
            UiInput frame;
            frame.time = 30.09;
            frame.mouseX = 640.0f;
            frame.mouseY = 400.0f;
            (void)animPage.Update(frame);
            const float popIn = animPage.Workspace().ActionMenuAnimation();
            check(popIn > 0.0f && popIn < 1.0f,
                  "file operations menu animation advances after opening");
            frame.time = 30.5;
            (void)animPage.Update(frame);
            check(animPage.Workspace().ActionMenuAnimation() >= 0.999f,
                  "file operations menu animation finishes opening");
            UiInput escape;
            escape.time = 30.55;
            escape.mouseX = 640.0f;
            escape.mouseY = 400.0f;
            escape.keys = {GLFW_KEY_ESCAPE};
            (void)animPage.Update(escape);
            check(!animPage.Workspace().ActionMenuOpen() &&
                      animPage.Workspace().ActionMenuVisible(),
                  "closing the file operations menu keeps it visible for the fade-out");
            frame.time = 30.9;
            (void)animPage.Update(frame);
            check(!animPage.Workspace().ActionMenuVisible() &&
                      animPage.Workspace().ActionMenuAnimation() <= 0.001f,
                  "file operations menu fade-out animation completes");
        }

        {
            const std::filesystem::path opsProject = workRoot / L"ops-project";
            std::filesystem::create_directories(opsProject, ec);
            {
                std::ofstream readme(opsProject / L"README.md",
                                     std::ios::binary | std::ios::trunc);
                readme << "# Ops\n";
            }

            EditorPage opsEditor(fonts);
            opsEditor.SetViewport(1280.0f, 800.0f, 1.0f);
            opsEditor.SetTheme(MakeTheme(true));
            opsEditor.SetProjectRoot(opsProject);
            opsEditor.CloseTransientForPreview();
            auto& opsWorkspace = opsEditor.Workspace();
            const int opsPanel = opsWorkspace.OpenPanel(PanelType::FileExplorer);
            const std::filesystem::path fakeRecycle = workRoot / L"ops-recycle";
            std::filesystem::create_directories(fakeRecycle, ec);
            const std::filesystem::path opsPrefs = workRoot / L"ops-explorer.json";
            std::filesystem::remove(opsPrefs, ec);
            opsWorkspace.SetPreferencesPath(opsPrefs);
            opsWorkspace.SetRecycleBinHandlerForPreview(
                [&](const std::filesystem::path& target) {
                    std::error_code recEc;
                    std::filesystem::create_directories(fakeRecycle, recEc);
                    const std::filesystem::path dest = fakeRecycle / target.filename();
                    std::filesystem::remove_all(dest, recEc);
                    std::filesystem::rename(target, dest, recEc);
                    return !recEc;
                });
            UiInput opsIdle;
            opsIdle.time = 19.0;
            opsIdle.mouseX = 8.0f;
            opsIdle.mouseY = 5.0f;
            (void)opsEditor.Update(opsIdle);

            auto findOpsRow = [&](const std::string& name) {
                for (int i = 0; i < opsWorkspace.ExplorerRowCount(opsPanel); ++i) {
                    if (opsWorkspace.ExplorerRowName(opsPanel, i) == name) {
                        return i;
                    }
                }
                return -1;
            };
            auto rightClickOpsRow = [&](const std::string& name, double time) {
                const int row = findOpsRow(name);
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = opsWorkspace.ExplorerRowRect(opsPanel, row);
                const float x = rowRect.x + 120.0f;
                const float y = rowRect.center().y;
                UiInput down;
                down.time = time;
                down.mouseX = x;
                down.mouseY = y;
                down.mousePressedRight = true;
                (void)opsEditor.Update(down);
                UiInput up;
                up.time = time + 0.05;
                up.mouseX = x;
                up.mouseY = y;
                up.mouseReleasedRight = true;
                (void)opsEditor.Update(up);
                return true;
            };
            auto chooseOpsAction = [&](ExplorerAction action, double time) {
                const Rect item =
                    opsWorkspace.ActionMenuItemRect(static_cast<int>(action));
                clickEditor(opsEditor, item.center().x, item.center().y, time);
            };
            auto typeOpsText = [&](const std::string& text, double time) {
                UiInput input;
                input.time = time;
                size_t index = 0;
                while (index < text.size()) {
                    const uint32_t cp = Utf8Decode(text, index);
                    if (cp >= 0x20 && cp != 0x7F) {
                        input.chars.push_back(cp);
                    }
                }
                (void)opsEditor.Update(input);
            };
            auto pressOpsCtrlA = [&](double time) {
                UiInput input;
                input.time = time;
                input.ctrl = true;
                input.keys = {GLFW_KEY_LEFT_CONTROL, GLFW_KEY_A};
                (void)opsEditor.Update(input);
            };
            auto pressOpsKey = [&](int key, double time) {
                UiInput input;
                input.time = time;
                input.keys = {key};
                (void)opsEditor.Update(input);
            };
            auto selectOpsRow = [&](const std::string& name, double time) {
                const int row = findOpsRow(name);
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = opsWorkspace.ExplorerRowRect(opsPanel, row);
                clickEditor(opsEditor, rowRect.x + 120.0f, rowRect.center().y, time);
                return true;
            };

            check(rightClickOpsRow("ops-project", 20.0) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking a folder row opens its file operations menu");
            check(opsWorkspace.ActionMenuItemEnabled(
                      static_cast<int>(ExplorerAction::NewFile)) &&
                      opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::NewFolder)) &&
                      opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Refresh)),
                  "new file, new folder and refresh are available for the project root");
            check(!opsWorkspace.ActionMenuItemEnabled(
                      static_cast<int>(ExplorerAction::Rename)) &&
                      !opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Delete)) &&
                      !opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Copy)) &&
                      !opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Cut)) &&
                      !opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Paste)),
                  "rename, delete, copy, cut and paste are disabled for the project root");
            UiInput closeMenu;
            closeMenu.time = 20.2;
            closeMenu.keys = {GLFW_KEY_ESCAPE};
            (void)opsEditor.Update(closeMenu);
            check(!opsWorkspace.ActionMenuOpen(), "Esc closes the file operations menu");

            check(rightClickOpsRow("ops-project", 20.4),
                  "project root context menu opens for creating files");
            chooseOpsAction(ExplorerAction::NewFile, 20.5);
            check(opsWorkspace.InlineEditActive() && opsWorkspace.InlineEditText().empty(),
                  "new file starts an inline empty-name editor in the explorer");
            pressOpsKey(GLFW_KEY_ENTER, 20.7);
            check(opsWorkspace.InlineEditActive(),
                  "an empty file name is rejected and keeps the inline editor open");
            typeOpsText("bad/name", 20.8);
            pressOpsKey(GLFW_KEY_ENTER, 20.9);
            check(opsWorkspace.InlineEditActive() &&
                      !std::filesystem::exists(opsProject / L"bad/name", ec),
                  "an invalid file name is rejected");
            pressOpsCtrlA(21.0);
            typeOpsText("notes.txt", 21.05);
            pressOpsKey(GLFW_KEY_ENTER, 21.2);
            check(!opsWorkspace.InlineEditActive(), "a valid new file ends inline editing");
            check(std::filesystem::exists(opsProject / L"notes.txt", ec),
                  "the new file is created on disk");
            check(findOpsRow("notes.txt") >= 0, "the new file appears in the explorer tree");

            check(rightClickOpsRow("ops-project", 21.4),
                  "project root context menu opens for creating folders");
            chooseOpsAction(ExplorerAction::NewFolder, 21.5);
            check(opsWorkspace.InlineEditActive() && opsWorkspace.InlineEditText().empty(),
                  "new folder starts an inline empty-name editor in the explorer");
            typeOpsText("新文件夹", 21.6);
            pressOpsKey(GLFW_KEY_ENTER, 21.8);
            check(!opsWorkspace.InlineEditActive() &&
                      std::filesystem::is_directory(opsProject / L"新文件夹", ec) &&
                      findOpsRow("新文件夹") >= 0,
                  "the new folder is created on disk and in the tree");

            check(rightClickOpsRow("notes.txt", 22.0) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking a file row selects it and opens its context menu");
            check(opsWorkspace.ActionMenuItemEnabled(static_cast<int>(ExplorerAction::Rename)) &&
                      opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Delete)),
                  "rename and delete are enabled for the selected item");
            chooseOpsAction(ExplorerAction::Rename, 22.3);
            check(opsWorkspace.InlineEditActive() &&
                      opsWorkspace.InlineEditText() == "notes.txt",
                  "rename edits the file name inline with the selected name");
            pressOpsCtrlA(22.4);
            typeOpsText("renamed.txt", 22.5);
            pressOpsKey(GLFW_KEY_ENTER, 22.7);
            check(!opsWorkspace.InlineEditActive() &&
                      std::filesystem::exists(opsProject / L"renamed.txt", ec) &&
                      !std::filesystem::exists(opsProject / L"notes.txt", ec),
                  "rename updates the file on disk");
            check(findOpsRow("renamed.txt") >= 0 && findOpsRow("notes.txt") < 0,
                  "the renamed item is updated in the explorer tree");

            check(rightClickOpsRow("renamed.txt", 23.2) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking the renamed file opens its context menu");
            chooseOpsAction(ExplorerAction::Rename, 23.3);
            pressOpsCtrlA(23.4);
            typeOpsText("README.md", 23.5);
            pressOpsKey(GLFW_KEY_ENTER, 23.7);
            check(opsWorkspace.InlineEditActive(),
                  "renaming to an existing name is rejected and keeps the inline editor open");
            UiInput cancelModal;
            cancelModal.time = 23.8;
            cancelModal.keys = {GLFW_KEY_ESCAPE};
            (void)opsEditor.Update(cancelModal);
            check(!opsWorkspace.InlineEditActive() &&
                      std::filesystem::exists(opsProject / L"renamed.txt", ec) &&
                      std::filesystem::exists(opsProject / L"README.md", ec),
                  "Esc cancels rename without changing files");

            check(rightClickOpsRow("renamed.txt", 24.2) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking a file opens its delete action");
            chooseOpsAction(ExplorerAction::Delete, 24.3);
            check(!std::filesystem::exists(opsProject / L"renamed.txt", ec) &&
                      !opsWorkspace.ModalOpen() &&
                      std::filesystem::exists(fakeRecycle / L"renamed.txt", ec) &&
                      findOpsRow("renamed.txt") < 0,
                  "context menu delete moves the file to the Recycle Bin without confirmation");

            {
                std::ofstream inner(opsProject / L"新文件夹" / L"inner.txt",
                                    std::ios::binary | std::ios::trunc);
                inner << "inner\n";
            }
            check(rightClickOpsRow("新文件夹", 25.2) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking a folder row opens its context menu");
            chooseOpsAction(ExplorerAction::Delete, 25.3);
            check(!std::filesystem::exists(opsProject / L"新文件夹", ec) &&
                      !opsWorkspace.ModalOpen() &&
                      std::filesystem::exists(fakeRecycle / L"新文件夹" / L"inner.txt", ec) &&
                      findOpsRow("新文件夹") < 0,
                  "deleting a folder moves it and its contents to the Recycle Bin");

            check(rightClickOpsRow("ops-project", 26.0) && opsWorkspace.ActionMenuOpen(),
                  "project root row can be right-clicked");
            check(!opsWorkspace.ActionMenuItemEnabled(
                      static_cast<int>(ExplorerAction::Rename)) &&
                      !opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Delete)) &&
                      !opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Copy)) &&
                      !opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Cut)),
                  "the project root cannot be renamed or deleted");
            UiInput closeRootMenu;
            closeRootMenu.time = 26.1;
            closeRootMenu.keys = {GLFW_KEY_ESCAPE};
            (void)opsEditor.Update(closeRootMenu);

            {
                std::ofstream external(opsProject / L"external.txt",
                                       std::ios::binary | std::ios::trunc);
                external << "external\n";
            }
            check(findOpsRow("external.txt") < 0, "external files are hidden until refreshed");
            check(rightClickOpsRow("ops-project", 26.2),
                  "project root context menu opens for refresh");
            chooseOpsAction(ExplorerAction::Refresh, 26.3);
            check(!opsWorkspace.ActionMenuOpen() && findOpsRow("external.txt") >= 0,
                  "refresh reloads the project folder from disk");

            check(selectOpsRow("external.txt", 26.5), "freshly refreshed row is selectable");
            UiInput f2Key;
            f2Key.time = 26.7;
            f2Key.keys = {GLFW_KEY_F2};
            (void)opsEditor.Update(f2Key);
            check(opsWorkspace.InlineEditActive() &&
                      opsWorkspace.InlineEditText() == "external.txt",
                  "F2 starts inline rename for the selected explorer item");
            UiInput closeF2;
            closeF2.time = 26.8;
            closeF2.keys = {GLFW_KEY_ESCAPE};
            (void)opsEditor.Update(closeF2);
            check(!opsWorkspace.InlineEditActive(),
                  "Esc closes inline rename for the selected explorer item");
            check(rightClickOpsRow("README.md", 27.6) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking the README row opens copy and cut actions");
            check(opsWorkspace.ActionMenuItemEnabled(static_cast<int>(ExplorerAction::Copy)) &&
                      opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Cut)) &&
                      !opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Paste)),
                  "copy and cut are enabled while paste needs a clipboard item");
            chooseOpsAction(ExplorerAction::Copy, 27.7);
            check(!opsWorkspace.ActionMenuOpen(), "copy closes the actions menu");
            check(rightClickOpsRow("ops-project", 27.9),
                  "right-clicking the project folder opens paste");
            check(opsWorkspace.ActionMenuItemEnabled(static_cast<int>(ExplorerAction::Paste)),
                  "paste becomes available after copying");
            chooseOpsAction(ExplorerAction::Paste, 28.0);
            check(std::filesystem::exists(opsProject / L"README (2).md", ec) &&
                      findOpsRow("README (2).md") >= 0,
                  "pasting a copied file creates a uniquely named sibling");

            check(rightClickOpsRow("ops-project", 28.2),
                  "right-clicking the project folder opens new folder");
            chooseOpsAction(ExplorerAction::NewFolder, 28.3);
            check(opsWorkspace.InlineEditActive() && opsWorkspace.InlineEditText().empty(),
                  "new folder inside the project starts an empty inline editor");
            typeOpsText("dest", 28.4);
            pressOpsKey(GLFW_KEY_ENTER, 28.6);
            check(!opsWorkspace.InlineEditActive() &&
                      std::filesystem::is_directory(opsProject / L"dest", ec) &&
                      findOpsRow("dest") >= 0,
                  "a destination folder can be created for moving files");

            check(rightClickOpsRow("external.txt", 28.8) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking the source row opens cut");
            chooseOpsAction(ExplorerAction::Cut, 29.1);
            check(rightClickOpsRow("dest", 29.3) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking the destination folder opens its context menu");
            check(opsWorkspace.ActionMenuItemEnabled(static_cast<int>(ExplorerAction::Paste)),
                  "paste is available for the cut item in the destination folder");
            chooseOpsAction(ExplorerAction::Paste, 29.6);
            check(!std::filesystem::exists(opsProject / L"external.txt", ec) &&
                      std::filesystem::exists(opsProject / L"dest" / L"external.txt", ec),
                  "pasting a cut file moves it into the selected folder");
            {
                int externalRows = 0;
                for (int i = 0; i < opsWorkspace.ExplorerRowCount(opsPanel); ++i) {
                    if (opsWorkspace.ExplorerRowName(opsPanel, i) == "external.txt") {
                        ++externalRows;
                    }
                }
                check(externalRows == 1,
                      "the moved file appears only under its destination, not its old position");
            }

            check(rightClickOpsRow("dest", 29.8) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking the folder row opens copy");
            chooseOpsAction(ExplorerAction::Copy, 30.1);
            check(rightClickOpsRow("dest", 30.3) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking the copied folder opens paste");
            check(!opsWorkspace.ActionMenuItemEnabled(static_cast<int>(ExplorerAction::Paste)),
                  "pasting a copied folder into itself is prevented");
            UiInput closeSelfCopy;
            closeSelfCopy.time = 30.4;
            closeSelfCopy.keys = {GLFW_KEY_ESCAPE};
            (void)opsEditor.Update(closeSelfCopy);

            auto pressOpsCtrlAlt = [&](int key, double time) {
                UiInput input;
                input.time = time;
                input.ctrl = true;
                input.alt = true;
                input.keys = {GLFW_KEY_LEFT_ALT, key};
                (void)opsEditor.Update(input);
            };
            check(selectOpsRow("ops-project", 30.6),
                  "project root is selectable for explorer shortcuts");
            pressOpsCtrlAlt(GLFW_KEY_N, 30.7);
            check(opsWorkspace.InlineEditActive() && opsWorkspace.InlineEditText().empty(),
                  "Ctrl+Alt+N starts an inline new file editor");
            typeOpsText("shortcut.txt", 30.8);
            pressOpsKey(GLFW_KEY_ENTER, 30.9);
            check(!opsWorkspace.InlineEditActive() &&
                      std::filesystem::exists(opsProject / L"shortcut.txt", ec) &&
                      findOpsRow("shortcut.txt") >= 0,
                  "Ctrl+Alt+N creates a new file in the selected folder");
            check(selectOpsRow("ops-project", 31.0),
                  "project root stays selectable after shortcut creation");
            pressOpsCtrlAlt(GLFW_KEY_M, 31.1);
            check(opsWorkspace.InlineEditActive() && opsWorkspace.InlineEditText().empty(),
                  "Ctrl+Alt+M starts an inline new folder editor");
            typeOpsText("shortcut-dir", 31.2);
            pressOpsKey(GLFW_KEY_ENTER, 31.3);
            check(!opsWorkspace.InlineEditActive() &&
                      std::filesystem::is_directory(opsProject / L"shortcut-dir", ec) &&
                      findOpsRow("shortcut-dir") >= 0,
                  "Ctrl+Alt+M creates a new folder in the selected folder");
            check(selectOpsRow("shortcut.txt", 31.4),
                  "the file created by shortcut is selectable");
            pressOpsKey(GLFW_KEY_DELETE, 31.5);
            check(!opsWorkspace.ModalOpen() &&
                      !std::filesystem::exists(opsProject / L"shortcut.txt", ec) &&
                      std::filesystem::exists(fakeRecycle / L"shortcut.txt", ec) &&
                      findOpsRow("shortcut.txt") < 0,
                  "Delete moves the selected file to the Recycle Bin without confirmation");

            check(selectOpsRow("ops-project", 31.6),
                  "project root is selectable before creating a permanent delete target");
            pressOpsCtrlAlt(GLFW_KEY_N, 31.7);
            typeOpsText("permanent.txt", 31.8);
            pressOpsKey(GLFW_KEY_ENTER, 31.9);
            check(std::filesystem::exists(opsProject / L"permanent.txt", ec) &&
                      findOpsRow("permanent.txt") >= 0,
                  "a file for testing permanent delete is created");

            auto pressOpsShiftDelete = [&](double time) {
                UiInput input;
                input.time = time;
                input.shift = true;
                input.keys = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_DELETE};
                (void)opsEditor.Update(input);
            };
            check(selectOpsRow("permanent.txt", 32.0),
                  "permanent delete target is selectable");
            pressOpsShiftDelete(32.1);
            check(opsWorkspace.ModalOpen() &&
                      opsWorkspace.ModalDescription().find("永久删除") != std::string::npos &&
                      std::filesystem::exists(opsProject / L"permanent.txt", ec),
                  "Shift+Delete opens a permanent delete warning before deleting");
            const Rect warningCancel = opsWorkspace.ModalCancelRect();
            clickEditor(opsEditor, warningCancel.center().x, warningCancel.center().y, 32.2);
            check(!opsWorkspace.ModalOpen() &&
                      std::filesystem::exists(opsProject / L"permanent.txt", ec),
                  "cancelling the permanent delete warning keeps the file");

            pressOpsShiftDelete(32.3);
            check(opsWorkspace.ModalOpen(), "Shift+Delete warns again while not suppressed");
            const Rect warningCheckbox = opsWorkspace.ModalCheckboxRect();
            clickEditor(opsEditor, warningCheckbox.center().x, warningCheckbox.center().y, 32.4);
            check(opsWorkspace.ModalOpen() && opsWorkspace.ModalSkipWarningChecked(),
                  "clicking the next-time checkbox toggles it without closing the dialog");
            const Rect warningConfirm = opsWorkspace.ModalConfirmRect();
            clickEditor(opsEditor, warningConfirm.center().x, warningConfirm.center().y, 32.5);
            check(!opsWorkspace.ModalOpen() &&
                      !std::filesystem::exists(opsProject / L"permanent.txt", ec) &&
                      !std::filesystem::exists(fakeRecycle / L"permanent.txt", ec) &&
                      findOpsRow("permanent.txt") < 0,
                  "confirming permanent delete removes the file without using the Recycle Bin");

            EditorWorkspace prefsReload(fonts, opsProject);
            prefsReload.SetPreferencesPath(opsPrefs);
            check(prefsReload.SkipPermanentDeleteWarning(),
                  "the next-time checkbox preference is persisted");

            check(selectOpsRow("shortcut-dir", 32.6),
                  "folder for the suppressed-warning permanent delete test is selectable");
            pressOpsShiftDelete(32.7);
            check(!opsWorkspace.ModalOpen() &&
                      !std::filesystem::is_directory(opsProject / L"shortcut-dir", ec) &&
                      !std::filesystem::exists(fakeRecycle / L"shortcut-dir", ec),
                  "after suppression, Shift+Delete permanently deletes without a warning");

            check(selectOpsRow("dest", 32.8) && findOpsRow("dest") >= 0,
                  "a folder row is selectable for Enter toggle");
            const int destRow = findOpsRow("dest");
            const bool destWasExpanded = opsWorkspace.ExplorerRowExpanded(opsPanel, destRow);
            pressOpsKey(GLFW_KEY_ENTER, 32.9);
            check(opsWorkspace.ExplorerRowExpanded(opsPanel, destRow) != destWasExpanded,
                  "Enter expands or collapses the selected folder");
            pressOpsKey(GLFW_KEY_ENTER, 33.0);
            check(opsWorkspace.ExplorerRowExpanded(opsPanel, destRow) == destWasExpanded,
                  "pressing Enter again toggles the selected folder back");

            DrawList opsDraw;
            opsEditor.Draw(opsDraw);
            check(!opsDraw.Vertices().empty() && !opsDraw.Commands().empty(),
                  "file operation UI draws custom geometry");
        }

        {
            // Deleting a script removes every attached instance from all
            // loaded scene panels, keeps unrelated components, and is one
            // undoable scene edit per panel.
            ProjectStore scriptDeleteStore(workRoot / L"script-delete-store");
            Project scriptDeleteProject;
            std::string scriptDeleteError;
            const bool scriptDeleteCreated =
                scriptDeleteStore.CreateProject("ScriptDelete", workRoot, scriptDeleteProject,
                                                scriptDeleteError, ProjectTemplate::Empty);
            check(scriptDeleteCreated, "script deletion test project created");
            if (scriptDeleteCreated) {
                const std::filesystem::path scriptDir =
                    scriptDeleteProject.path / L"Assets" / L"Scripts";
                std::filesystem::create_directories(scriptDir, ec);
                {
                    std::ofstream doomed(scriptDir / L"Doomed.cpp", std::ios::binary | std::ios::trunc);
                    doomed << "class Doomed : public IE::Component {\n"
                              "public:\n"
                              "    float speed = 2.0f;\n"
                              "};\n";
                    std::ofstream keep(scriptDir / L"Keep.cpp", std::ios::binary | std::ios::trunc);
                    keep << "class Keep : public IE::Component {\n"
                            "public:\n"
                            "    int count = 1;\n"
                            "};\n";
                }
                const std::filesystem::path scenePath =
                    scriptDeleteProject.path / L"Assets" / L"Scenes" / L"Main.iscene";
                SceneDocument scriptDeleteDoc;
                const bool scriptDeleteLoaded = scriptDeleteDoc.LoadFromFile(scenePath);
                std::vector<int> scriptDeleteObjects;
                if (scriptDeleteLoaded) {
                    for (const SceneObject& object : scriptDeleteDoc.Objects()) {
                        scriptDeleteObjects.push_back(object.id);
                    }
                }
                auto attachScript = [&](int objectId, const char* path, const char* className) {
                    SceneObject* object = scriptDeleteDoc.FindObject(objectId);
                    if (object) {
                        SceneScriptInstance instance;
                        instance.path = path;
                        instance.className = className;
                        object->scripts.push_back(std::move(instance));
                    }
                };
                bool scriptDeleteAttached = scriptDeleteLoaded &&
                                            scriptDeleteObjects.size() >= 2;
                if (scriptDeleteAttached) {
                    attachScript(scriptDeleteObjects[0], "Assets/Scripts/Doomed.cpp", "Doomed");
                    attachScript(scriptDeleteObjects[0], "Assets/Scripts/Keep.cpp", "Keep");
                    attachScript(scriptDeleteObjects[1], "Assets/Scripts/Doomed.cpp", "Doomed");
                    scriptDeleteAttached = scriptDeleteDoc.SaveToFile(scenePath);
                }
                check(scriptDeleteAttached,
                      "script deletion fixture has Doomed attached to two objects and Keep on one");
                if (scriptDeleteAttached) {
                    EditorWorkspace scriptDeleteWs(fonts, scriptDeleteProject.path);
                    scriptDeleteWs.SetViewport(1280.0f, 800.0f, 1.0f);
                    scriptDeleteWs.SetTheme(MakeTheme(false));
                    const int scenePanel = scriptDeleteWs.OpenSceneEditor(scenePath);
                    const int explorerPanel = scriptDeleteWs.OpenPanel(PanelType::FileExplorer);
                    (void)scriptDeleteWs.ExpandExplorerPathForPreview(
                        explorerPanel, scriptDeleteProject.path / L"Assets");
                    (void)scriptDeleteWs.ExpandExplorerPathForPreview(explorerPanel, scriptDir);
                    std::filesystem::path scriptTrash = workRoot / L"script-delete-trash";
                    std::filesystem::remove_all(scriptTrash, ec);
                    std::filesystem::create_directories(scriptTrash, ec);
                    scriptDeleteWs.SetRecycleBinHandlerForPreview(
                        [&](const std::filesystem::path& target) {
                            std::error_code moveEc;
                            const std::filesystem::path dest = scriptTrash / target.filename();
                            std::filesystem::remove_all(dest, moveEc);
                            std::filesystem::rename(target, dest, moveEc);
                            return !moveEc;
                        });
                    UiInput scriptDeleteIdle;
                    scriptDeleteIdle.time = 70.0;
                    scriptDeleteIdle.mouseX = 4.0f;
                    scriptDeleteIdle.mouseY = 4.0f;
                    (void)scriptDeleteWs.Update(scriptDeleteIdle);
                    const int doomedRow =
                        FindExplorerRowForPreview(scriptDeleteWs, explorerPanel, "Doomed.cpp");
                    bool scriptDeleteClicked = false;
                    if (doomedRow >= 0) {
                        const Rect row = scriptDeleteWs.ExplorerRowRect(explorerPanel, doomedRow);
                        UiInput down;
                        down.time = 70.1;
                        down.mouseX = row.center().x;
                        down.mouseY = row.center().y;
                        down.mouseDown = true;
                        down.mousePressed = true;
                        (void)scriptDeleteWs.Update(down);
                        UiInput up;
                        up.time = 70.15;
                        up.mouseX = row.center().x;
                        up.mouseY = row.center().y;
                        up.mouseReleased = true;
                        (void)scriptDeleteWs.Update(up);
                        UiInput del;
                        del.time = 70.2;
                        del.mouseX = row.center().x;
                        del.mouseY = row.center().y;
                        del.keys = {GLFW_KEY_DELETE};
                        (void)scriptDeleteWs.Update(del);
                        scriptDeleteClicked = true;
                    }
                    const bool deletedState =
                        scriptDeleteClicked && scenePanel >= 0 &&
                        scriptDeleteWs.SceneObjectScriptCount(scenePanel,
                                                              scriptDeleteObjects[0]) == 1 &&
                        scriptDeleteWs.SceneObjectScriptCount(scenePanel,
                                                              scriptDeleteObjects[1]) == 0;
                    check(deletedState,
                          "deleting a script removes its component from every object and keeps other scripts");
                    const int historyIndex = scriptDeleteWs.SceneHistoryIndex(scenePanel);
                    check(deletedState && historyIndex >= 0 &&
                              scriptDeleteWs.SceneHistoryLabelAt(scenePanel, historyIndex) ==
                                  "移除脚本组件",
                          "automatically removing deleted scripts is recorded as a scene history edit");
                    std::filesystem::remove(scriptDir / L"Keep.cpp", ec);
                    UiInput externalDelete;
                    externalDelete.time = 71.0;
                    externalDelete.mouseX = 4.0f;
                    externalDelete.mouseY = 4.0f;
                    (void)scriptDeleteWs.Update(externalDelete);
                    const bool externalRemoved =
                        scriptDeleteWs.SceneObjectScriptCount(scenePanel,
                                                              scriptDeleteObjects[0]) == 0;
                    check(externalRemoved,
                          "a script deleted outside the editor also removes its components on the next poll");
                    check(scriptDeleteWs.UndoSceneHistory(scenePanel) &&
                              scriptDeleteWs.SceneObjectScriptCount(
                                  scenePanel, scriptDeleteObjects[0]) == 1,
                          "undo restores the script component removed by external deletion");
                }
            }
        }

        {
            ProjectStore attachStore(workRoot / L"attach-in-project-store");
            Project attachProject;
            std::string attachError;
            const bool attachCreated =
                attachStore.CreateProject("AttachInProject", workRoot, attachProject,
                                          attachError, ProjectTemplate::Empty);
            check(attachCreated, "in-project script attach test project created");
            if (attachCreated) {
                const std::filesystem::path attachScriptDir =
                    attachProject.path / L"Assets" / L"Scripts";
                std::filesystem::create_directories(attachScriptDir, ec);
                const std::filesystem::path attachScript = attachScriptDir / L"Direct.cpp";
                {
                    std::ofstream out(attachScript, std::ios::binary | std::ios::trunc);
                    out << "class Direct : public IE::Component {\n"
                           "public:\n"
                           "    IE_FIELD float speed = 1.0f;\n"
                           "};\n";
                }
                const std::filesystem::path attachScene =
                    attachProject.path / L"Assets" / L"Scenes" / L"Main.iscene";
                SceneDocument attachDoc;
                const bool attachSceneLoaded = attachDoc.LoadFromFile(attachScene);
                const int attachObjectId =
                    attachSceneLoaded && !attachDoc.Objects().empty()
                        ? attachDoc.Objects().front().id
                        : -1;
                EditorWorkspace attachWs(fonts, attachProject.path);
                attachWs.SetViewport(1280.0f, 800.0f, 1.0f);
                attachWs.SetTheme(MakeTheme(false));
                const int attachPanel = attachWs.OpenSceneEditor(attachScene);
                const bool attachOk =
                    attachObjectId >= 0 &&
                    attachWs.AttachScriptFileForPreview(attachPanel, attachObjectId, attachScript);
                if (attachOk) {
                    // Attaching compiles on a background worker, then adds the
                    // component on the UI thread after a successful build.
                    attachWs.WaitForScriptCompileForPreview();
                }
                SceneScriptField attachSpeed;
                const bool attachHasField =
                    attachOk && attachWs.SceneObjectScriptFieldForPreview(
                                    attachPanel, attachObjectId, 0, "speed", &attachSpeed);
                check(attachOk && attachHasField &&
                          !std::filesystem::exists(attachScriptDir / L"Direct (2).cpp", ec),
                      "attaching a script already inside the project uses the original file without copying");
            }
        }

        {
            // ---- Background compile, compile-before-attach, outliner drop ----
            ProjectStore asyncStore(workRoot / L"script-async-store");
            Project asyncProject;
            std::string asyncError;
            const bool asyncCreated =
                asyncStore.CreateProject("ScriptAsync", workRoot, asyncProject, asyncError,
                                         ProjectTemplate::Empty);
            check(asyncCreated, "script async test project created");
            if (asyncCreated) {
                const std::filesystem::path asyncScriptDir =
                    asyncProject.path / L"Assets" / L"Scripts";
                std::filesystem::create_directories(asyncScriptDir, ec);
                const std::filesystem::path asyncScene =
                    asyncProject.path / L"Assets" / L"Scenes" / L"Main.iscene";
                auto writeAsyncScript = [](const std::filesystem::path& path,
                                           const std::string& text) {
                    std::ofstream out(path, std::ios::binary | std::ios::trunc);
                    out << text;
                };
                const std::filesystem::path queuedScript = asyncScriptDir / L"Queued.cpp";
                writeAsyncScript(queuedScript,
                                 "class Queued : public IE::Component {\n"
                                 "public:\n"
                                 "    IE_FIELD float speed = 2.0f;\n"
                                 "};\n");
                const std::filesystem::path brokenScript = asyncScriptDir / L"Broken.cpp";
                writeAsyncScript(brokenScript,
                                 "class Broken : public IE::Component {\n"
                                 "public:\n"
                                 "    void Update() { this is not valid c++; }\n"
                                 "};\n");
                SceneDocument asyncDoc;
                const bool asyncSceneLoaded = asyncDoc.LoadFromFile(asyncScene);
                const int asyncObjectId =
                    asyncSceneLoaded && !asyncDoc.Objects().empty()
                        ? asyncDoc.Objects().front().id
                        : -1;
                EditorWorkspace asyncWs(fonts, asyncProject.path);
                asyncWs.SetViewport(1280.0f, 800.0f, 1.0f);
                asyncWs.SetTheme(MakeTheme(false));
                const int asyncPanel = asyncWs.OpenSceneEditor(asyncScene);
                UiInput asyncIdle;
                asyncIdle.time = 200.0;
                asyncIdle.mouseX = 640.0f;
                asyncIdle.mouseY = 400.0f;
                (void)asyncWs.Update(asyncIdle);
                const bool queuedAttach =
                    asyncObjectId >= 0 &&
                    asyncWs.AttachScriptFileForPreview(asyncPanel, asyncObjectId, queuedScript);
                const bool compileStillRunning = asyncWs.ScriptCompileRunning();
                const int scriptsWhileCompiling =
                    asyncWs.SceneObjectScriptCount(asyncPanel, asyncObjectId);
                asyncWs.WaitForScriptCompileForPreview();
                const bool queuedBuilt = asyncWs.LastScriptBuildResult().success;
                const int scriptsAfterBuild =
                    asyncWs.SceneObjectScriptCount(asyncPanel, asyncObjectId);
                check(queuedAttach && compileStillRunning && scriptsWhileCompiling == 0 &&
                          queuedBuilt && scriptsAfterBuild == 1,
                      "attaching a script compiles on a background worker, returns while it runs, and adds the component only after the build succeeds");

                const bool brokenAttach =
                    asyncWs.AttachScriptFileForPreview(asyncPanel, asyncObjectId, brokenScript);
                asyncWs.WaitForScriptCompileForPreview();
                SceneScriptField brokenField;
                const bool brokenAbsent =
                    asyncWs.SceneObjectScriptCount(asyncPanel, asyncObjectId) == 1 &&
                    !asyncWs.SceneObjectScriptFieldForPreview(asyncPanel, asyncObjectId, 1,
                                                               "Update", &brokenField);
                check(brokenAttach && !asyncWs.LastScriptBuildResult().success && brokenAbsent,
                      "a script that fails to compile is not added as a component on mount");

                // Drop a new script on the object's row in the scene outliner.
                const std::filesystem::path droppedScript = asyncScriptDir / L"Dropped.cpp";
                writeAsyncScript(droppedScript,
                                 "class Dropped : public IE::Component {\n"
                                 "public:\n"
                                 "    IE_FIELD int count = 3;\n"
                                 "};\n");
                (void)asyncWs.Update(asyncIdle);
                int objectRow = -1;
                for (int row = 0; row < asyncWs.OutlinerRowCount(asyncPanel); ++row) {
                    if (!asyncWs.OutlinerRowIsCollection(asyncPanel, row) &&
                        asyncWs.OutlinerRowId(asyncPanel, row) == asyncObjectId) {
                        objectRow = row;
                        break;
                    }
                }
                const Rect objectRowRect =
                    objectRow >= 0 ? asyncWs.OutlinerRowRect(asyncPanel, objectRow) : Rect{};
                const bool droppedOnOutliner =
                    objectRow >= 0 && objectRowRect.w > 1.0f &&
                    asyncWs.DropExternalFilesAt(objectRowRect.center().x,
                                                objectRowRect.center().y, {droppedScript});
                const int scriptsWhileDropCompiles =
                    asyncWs.SceneObjectScriptCount(asyncPanel, asyncObjectId);
                asyncWs.WaitForScriptCompileForPreview();
                check(droppedOnOutliner && scriptsWhileDropCompiles == 1 &&
                          asyncWs.LastScriptBuildResult().success &&
                          asyncWs.SceneObjectScriptCount(asyncPanel, asyncObjectId) == 2,
                      "dropping a .cpp script on an object row in the scene outliner compiles first and then attaches it");
            }
        }

        {
            // ---- Ctrl+Shift+B (compile) and Ctrl+F5 (run) shortcuts ---------
            ProjectStore shortcutStore(workRoot / L"script-shortcut-store");
            Project shortcutProject;
            std::string shortcutError;
            const bool shortcutCreated =
                shortcutStore.CreateProject("ShortcutKeys", workRoot, shortcutProject,
                                            shortcutError, ProjectTemplate::Empty);
            check(shortcutCreated, "script shortcut test project created");
            if (shortcutCreated) {
                const std::filesystem::path shortcutScene =
                    shortcutProject.path / L"Assets" / L"Scenes" / L"Main.iscene";
                const std::filesystem::path shortcutScriptDir =
                    shortcutProject.path / L"Assets" / L"Scripts";
                std::filesystem::create_directories(shortcutScriptDir, ec);
                {
                    std::ofstream out(shortcutScriptDir / L"ShortcutProbe.cpp",
                                      std::ios::binary | std::ios::trunc);
                    out << "class ShortcutProbe : public IE::Component {\n"
                           "public:\n"
                           "    IE_FIELD float value = 1.0f;\n"
                           "};\n";
                }
                SceneDocument shortcutDoc;
                if (shortcutDoc.LoadFromFile(shortcutScene) &&
                    !shortcutDoc.Objects().empty()) {
                    SceneScriptInstance instance;
                    instance.path = "Assets/Scripts/ShortcutProbe.cpp";
                    instance.className = "ShortcutProbe";
                    SceneScriptField valueField;
                    valueField.name = "value";
                    valueField.type = static_cast<int>(ScriptFieldType::Float);
                    valueField.value[0] = 1.0f;
                    instance.fields.push_back(valueField);
                    shortcutDoc.FindObject(shortcutDoc.Objects().front().id)
                        ->scripts.push_back(std::move(instance));
                    (void)shortcutDoc.SaveToFile(shortcutScene);
                }
                EditorPage shortcutPage(fonts,
                                        workRoot / L"script-shortcut-settings.json");
                shortcutPage.SetViewport(1280.0f, 800.0f, 1.0f);
                shortcutPage.SetTheme(MakeTheme(false));
                shortcutPage.SetProjectRoot(shortcutProject.path);
                (void)shortcutPage.Workspace().OpenSceneEditor(shortcutScene);
                UiInput shortcutIdle;
                shortcutIdle.time = 300.0;
                shortcutIdle.mouseX = 640.0f;
                shortcutIdle.mouseY = 400.0f;
                (void)shortcutPage.Update(shortcutIdle);

                UiInput compileShortcut;
                compileShortcut.time = 300.1;
                compileShortcut.mouseX = 640.0f;
                compileShortcut.mouseY = 400.0f;
                compileShortcut.ctrl = true;
                compileShortcut.shift = true;
                compileShortcut.keys = {GLFW_KEY_B};
                (void)shortcutPage.Update(compileShortcut);
                const bool compileShortcutQueued =
                    shortcutPage.Workspace().ScriptCompileRunning();
                shortcutPage.Workspace().WaitForScriptCompileForPreview();
                const bool compileShortcutBuilt =
                    shortcutPage.Workspace().LastScriptBuildResult().success &&
                    shortcutPage.Workspace().LastScriptBuildResult().didCompile;
                check(compileShortcutQueued && compileShortcutBuilt,
                      "Ctrl+Shift+B invokes the default-scene script compile");

                // The existing automation hook makes the player window hidden
                // and exits after one frame, so this never pops up a window.
                wchar_t previousHeadless[256]{};
                const DWORD previousHeadlessLength = GetEnvironmentVariableW(
                    L"INTRO_ENGINE_RUN_HEADLESS_FRAMES", previousHeadless, 256);
                SetEnvironmentVariableW(L"INTRO_ENGINE_RUN_HEADLESS_FRAMES", L"1");
                UiInput runShortcut;
                runShortcut.time = 300.3;
                runShortcut.mouseX = 640.0f;
                runShortcut.mouseY = 400.0f;
                runShortcut.ctrl = true;
                runShortcut.keys = {GLFW_KEY_F5};
                (void)shortcutPage.Update(runShortcut);
                shortcutPage.Workspace().WaitForScriptCompileForPreview();
                auto shortcutLogHas = [&](const char* needle) {
                    for (const std::string& line :
                         shortcutPage.Workspace().ScriptDebugLogLines()) {
                        if (line.find(needle) != std::string::npos) {
                            return true;
                        }
                    }
                    return false;
                };
                const bool runLaunched = shortcutLogHas("已启动运行窗口");
                bool runExited = false;
                for (int i = 0; i < 400 && !runExited; ++i) {
                    shortcutIdle.time += 0.05;
                    (void)shortcutPage.Update(shortcutIdle);
                    runExited = shortcutLogHas("运行进程已退出");
                    if (!runExited) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(25));
                    }
                }
                if (previousHeadlessLength > 0 && previousHeadlessLength < 256) {
                    SetEnvironmentVariableW(L"INTRO_ENGINE_RUN_HEADLESS_FRAMES",
                                            previousHeadless);
                } else {
                    SetEnvironmentVariableW(L"INTRO_ENGINE_RUN_HEADLESS_FRAMES", nullptr);
                }
                check(runLaunched && runExited &&
                          shortcutPage.Workspace().LastScriptBuildResult().success,
                      "Ctrl+F5 compiles and then launches the player (headless verification run)");

                // 运行 -> 运行 can launch several player instances: two more
                // requests each compile and start an independent player.
                auto shortcutLogCount = [&](const char* needle) {
                    int count = 0;
                    for (const std::string& line :
                         shortcutPage.Workspace().ScriptDebugLogLines()) {
                        if (line.find(needle) != std::string::npos) {
                            ++count;
                        }
                    }
                    return count;
                };
                SetEnvironmentVariableW(L"INTRO_ENGINE_RUN_HEADLESS_FRAMES", L"1");
                for (int launch = 0; launch < 2; ++launch) {
                    UiInput anotherRun = runShortcut;
                    anotherRun.time = 301.0 + 0.1 * launch;
                    (void)shortcutPage.Update(anotherRun);
                    shortcutPage.Workspace().WaitForScriptCompileForPreview();
                }
                const bool multipleLaunched = shortcutLogCount("已启动运行窗口") >= 3;
                bool allExited = false;
                for (int i = 0; i < 400 && !allExited; ++i) {
                    shortcutIdle.time += 0.05;
                    (void)shortcutPage.Update(shortcutIdle);
                    allExited = shortcutLogCount("运行进程已退出") >= 3;
                    if (!allExited) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(25));
                    }
                }
                if (previousHeadlessLength > 0 && previousHeadlessLength < 256) {
                    SetEnvironmentVariableW(L"INTRO_ENGINE_RUN_HEADLESS_FRAMES",
                                            previousHeadless);
                } else {
                    SetEnvironmentVariableW(L"INTRO_ENGINE_RUN_HEADLESS_FRAMES", nullptr);
                }
                check(multipleLaunched && allExited,
                      "运行 launches multiple player instances instead of blocking new runs");
            }
        }

        {
            const std::filesystem::path liveRoot = workRoot / L"explorer-live-project";
            std::filesystem::create_directories(liveRoot / L"sub", ec);
            auto writeLiveFile = [](const std::filesystem::path& path) {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << "x\n";
            };
            writeLiveFile(liveRoot / L"initial.txt");
            writeLiveFile(liveRoot / L"sub" / L"child.txt");
            EditorWorkspace liveWs(fonts, liveRoot);
            liveWs.SetViewport(1280.0f, 800.0f, 1.0f);
            liveWs.SetTheme(MakeTheme(false));
            const int livePanel = liveWs.OpenPanel(PanelType::FileExplorer);
            liveWs.ExpandExplorerPathForPreview(livePanel, liveRoot / L"sub");
            auto liveRow = [&](const char* name) {
                for (int i = 0; i < liveWs.ExplorerRowCount(livePanel); ++i) {
                    if (liveWs.ExplorerRowName(livePanel, i) == name) {
                        return i;
                    }
                }
                return -1;
            };
            UiInput liveFrame;
            liveFrame.time = 100.0;
            liveFrame.mouseX = 4.0f;
            liveFrame.mouseY = 4.0f;
            (void)liveWs.Update(liveFrame);
            liveFrame.time = 100.05;
            (void)liveWs.Update(liveFrame);
            writeLiveFile(liveRoot / L"external.txt");
            std::filesystem::create_directories(liveRoot / L"newdir", ec);
            std::filesystem::remove(liveRoot / L"initial.txt", ec);
            writeLiveFile(liveRoot / L"sub" / L"nested.txt");
            liveFrame.time = 100.3;
            (void)liveWs.Update(liveFrame);
            check(liveRow("external.txt") >= 0 && liveRow("newdir") >= 0 &&
                      liveRow("nested.txt") >= 0 && liveRow("initial.txt") < 0,
                  "the file explorer refreshes created, deleted and nested external files without a manual refresh");
            std::filesystem::rename(liveRoot / L"external.txt", liveRoot / L"renamed.txt", ec);
            std::filesystem::remove_all(liveRoot / L"newdir", ec);
            liveFrame.time = 100.6;
            (void)liveWs.Update(liveFrame);
            check(liveRow("renamed.txt") >= 0 && liveRow("external.txt") < 0 &&
                      liveRow("newdir") < 0,
                  "the file explorer refreshes external renames and folder removals automatically");
        }

        {
            CodeEditor lineEditor(fonts);
            lineEditor.SetScale(1.0f);
            const Rect lineBody{0.0f, 0.0f, 820.0f, 520.0f};
            double lineTime = 300.0;
            auto pressLineKey = [&](int key, bool alt, bool shift) {
                UiInput input;
                input.time = lineTime;
                lineTime += 0.1;
                input.alt = alt;
                input.shift = shift;
                input.keys.push_back(GLFW_KEY_LEFT_ALT);
                input.keys.push_back(GLFW_KEY_LEFT_SHIFT);
                input.keys.push_back(key);
                (void)lineEditor.Update(input, lineBody, true);
            };
            lineEditor.OpenBufferForPreview("move-lines.cpp", "one\ntwo\nthree\nfour",
                                            CodeLanguage::Cpp);
            lineEditor.SetCaretForPreview(8 + 2);
            pressLineKey(GLFW_KEY_UP, true, false);
            check(lineEditor.ActiveText() == "one\nthree\ntwo\nfour" &&
                      lineEditor.ActiveLine() == 2 && lineEditor.ActiveColumn() == 3,
                  "Alt+Up moves the current line up and keeps the caret column on it");
            pressLineKey(GLFW_KEY_DOWN, true, false);
            check(lineEditor.ActiveText() == "one\ntwo\nthree\nfour" &&
                      lineEditor.ActiveLine() == 3 && lineEditor.ActiveColumn() == 3,
                  "Alt+Down moves the current line back down with the caret");
            pressLineKey(GLFW_KEY_DOWN, true, false);
            check(lineEditor.ActiveText() == "one\ntwo\nfour\nthree" &&
                      lineEditor.ActiveLine() == 4 && lineEditor.ActiveColumn() == 3,
                  "Alt+Down swaps the line with the following line");
            pressLineKey(GLFW_KEY_DOWN, true, false);
            check(lineEditor.ActiveText() == "one\ntwo\nfour\nthree" &&
                      lineEditor.ActiveLine() == 4,
                  "Alt+Down on the last line leaves the buffer unchanged");
            lineEditor.SetCaretForPreview(0);
            pressLineKey(GLFW_KEY_UP, true, false);
            check(lineEditor.ActiveText() == "one\ntwo\nfour\nthree" &&
                      lineEditor.ActiveLine() == 1,
                  "Alt+Up on the first line leaves the buffer unchanged");
            lineEditor.UndoForPreview();
            check(lineEditor.ActiveText() == "one\ntwo\nthree\nfour",
                  "moving lines is a single undoable edit");

            lineEditor.OpenBufferForPreview("copy-lines.cpp", "alpha\nbeta\ngamma",
                                            CodeLanguage::Cpp);
            lineEditor.SetCaretForPreview(6 + 2);
            pressLineKey(GLFW_KEY_UP, true, true);
            check(lineEditor.ActiveText() == "alpha\nbeta\nbeta\ngamma" &&
                      lineEditor.ActiveLine() == 2 && lineEditor.ActiveColumn() == 3,
                  "Shift+Alt+Up copies the current line above and keeps the caret on the upper copy");
            pressLineKey(GLFW_KEY_DOWN, true, true);
            check(lineEditor.ActiveText() == "alpha\nbeta\nbeta\nbeta\ngamma" &&
                      lineEditor.ActiveLine() == 3 && lineEditor.ActiveColumn() == 3,
                  "Shift+Alt+Down copies the current line below and moves the caret to the lower copy");

            lineEditor.OpenBufferForPreview("copy-selection.cpp", "a\nb\nc\nd\n",
                                            CodeLanguage::Cpp);
            lineEditor.SetCaretForPreview(2);
            pressLineKey(GLFW_KEY_DOWN, false, true);
            pressLineKey(GLFW_KEY_DOWN, false, true);
            pressLineKey(GLFW_KEY_DOWN, true, true);
            check(lineEditor.ActiveText() == "a\nb\nc\nb\nc\nd\n" &&
                      lineEditor.ActiveSelectedText() == "b\nc\n" &&
                      lineEditor.ActiveLine() == 6,
                  "Shift+Alt+Down copies all selected lines and keeps the lower block selected");

            lineEditor.OpenBufferForPreview("move-selection.cpp", "a\nb\nc\nd\ne",
                                            CodeLanguage::Cpp);
            lineEditor.SetCaretForPreview(4);
            pressLineKey(GLFW_KEY_DOWN, false, true);
            pressLineKey(GLFW_KEY_DOWN, false, true);
            pressLineKey(GLFW_KEY_UP, true, false);
            check(lineEditor.ActiveText() == "a\nc\nd\nb\ne" &&
                      lineEditor.ActiveSelectedText() == "c\nd\n" &&
                      lineEditor.ActiveLine() == 4,
                  "Alt+Up moves the entire selected line block with the selection preserved");
        }

        {
            // A changed attached script is queued without compiling. Focusing
            // the scene editor (or regaining window focus there) rebuilds the
            // library and remounts fields from the successful build metadata.
            ProjectStore focusStore(workRoot / L"focus-sync-store");
            Project focusProject;
            std::string focusError;
            const bool focusCreated =
                focusStore.CreateProject("FocusSync", workRoot, focusProject, focusError,
                                         ProjectTemplate::Empty);
            check(focusCreated, "focus-sync test project created");
            if (focusCreated) {
                const std::filesystem::path focusScriptDir =
                    focusProject.path / L"Assets" / L"Scripts";
                std::filesystem::create_directories(focusScriptDir, ec);
                const std::filesystem::path focusScript = focusScriptDir / L"FocusSync.cpp";
                auto writeFocusScript = [&](const char* text) {
                    std::ofstream out(focusScript, std::ios::binary | std::ios::trunc);
                    out << text;
                };
                writeFocusScript(
                    "class FocusSync : public IE::Component {\n"
                    "public:\n"
                    "    float speed = 1.0f;\n"
                    "    float retyped = 7.5f;\n"
                    "    float doomed = 4.0f;\n"
                    "};\n");
                const std::filesystem::path focusScene =
                    focusProject.path / L"Assets" / L"Scenes" / L"Main.iscene";
                SceneDocument focusDoc;
                const bool focusSceneLoaded = focusDoc.LoadFromFile(focusScene);
                int focusObjectId = -1;
                if (focusSceneLoaded && !focusDoc.Objects().empty()) {
                    focusObjectId = focusDoc.Objects().front().id;
                    SceneObject* object = focusDoc.FindObject(focusObjectId);
                    SceneScriptInstance instance;
                    instance.path = "Assets/Scripts/FocusSync.cpp";
                    instance.className = "FocusSync";
                    SceneScriptField speed;
                    speed.name = "speed";
                    speed.type = static_cast<int>(ScriptFieldType::Float);
                    speed.value[0] = 12.0f;
                    instance.fields.push_back(speed);
                    SceneScriptField retyped;
                    retyped.name = "retyped";
                    retyped.type = static_cast<int>(ScriptFieldType::Float);
                    retyped.value[0] = 9.5f;
                    instance.fields.push_back(retyped);
                    SceneScriptField doomed;
                    doomed.name = "doomed";
                    doomed.type = static_cast<int>(ScriptFieldType::Float);
                    doomed.value[0] = 3.0f;
                    instance.fields.push_back(doomed);
                    object->scripts.push_back(std::move(instance));
                }
                const bool focusFixture =
                    focusSceneLoaded && focusObjectId >= 0 && focusDoc.SaveToFile(focusScene);
                check(focusFixture, "focus-sync fixture has editable script fields");
                if (focusFixture) {
                    EditorWorkspace focusWs(fonts, focusProject.path);
                    focusWs.SetViewport(1280.0f, 800.0f, 1.0f);
                    focusWs.SetTheme(MakeTheme(false));
                    const int focusScenePanel = focusWs.OpenSceneEditor(focusScene);
                    const int focusCodePanel = focusWs.OpenPanel(PanelType::CodeEditor);
                    focusWs.FocusPanelForPreview(focusScenePanel);
                    UiInput focusIdle;
                    focusIdle.time = 80.0;
                    focusIdle.mouseX = 4.0f;
                    focusIdle.mouseY = 4.0f;
                    (void)focusWs.Update(focusIdle);
                    check(!focusWs.LastScriptBuildResult().didCompile,
                          "focus-sync baseline does not trigger a rebuild on first poll");
                    focusWs.FocusPanelForPreview(focusCodePanel);
                    writeFocusScript(
                        "class FocusSync : public IE::Component {\n"
                        "public:\n"
                        "    float speed = 5.0f;\n"
                        "    int retyped = 4;\n"
                        "    float added = 2.0f;\n"
                        "};\n");
                    UiInput focusChanged;
                    focusChanged.time = 81.0;
                    focusChanged.mouseX = 4.0f;
                    focusChanged.mouseY = 4.0f;
                    (void)focusWs.Update(focusChanged);
                    const bool deferredUntilFocus =
                        !focusWs.LastScriptBuildResult().didCompile;
                    check(deferredUntilFocus,
                          "a changed attached script does not compile while a code editor is focused");
                    focusWs.FocusPanelForPreview(focusScenePanel);
                    const bool focusCompiled =
                        focusWs.LastScriptBuildResult().success &&
                        focusWs.LastScriptBuildResult().didCompile;
                    check(deferredUntilFocus && focusCompiled,
                          "focusing the scene editor rebuilds the changed attached script");
                    SceneScriptField memorySpeed;
                    SceneScriptField memoryRetyped;
                    SceneScriptField memoryAdded;
                    const bool memoryFields =
                        focusWs.SceneObjectScriptFieldForPreview(
                            focusScenePanel, focusObjectId, 0, "speed", &memorySpeed) &&
                        focusWs.SceneObjectScriptFieldForPreview(
                            focusScenePanel, focusObjectId, 0, "retyped", &memoryRetyped) &&
                        focusWs.SceneObjectScriptFieldForPreview(
                            focusScenePanel, focusObjectId, 0, "added", &memoryAdded);
                    SceneScriptField unusedField;
                    const bool removedField =
                        !focusWs.SceneObjectScriptFieldForPreview(
                            focusScenePanel, focusObjectId, 0, "doomed", &unusedField);
                    (void)focusWs.SaveScene(focusScenePanel);
                    SceneDocument focusLoaded;
                    auto fieldNamed = [](const SceneDocument& doc, int objectId,
                                         const char* name) -> const SceneScriptField* {
                        const SceneObject* object = doc.FindObject(objectId);
                        if (!object || object->scripts.empty()) {
                            return nullptr;
                        }
                        for (const SceneScriptField& field : object->scripts.front().fields) {
                            if (field.name == name) {
                                return &field;
                            }
                        }
                        return nullptr;
                    };
                    const bool focusLoadedOk = focusLoaded.LoadFromFile(focusScene);
                    const SceneScriptField* speedAfter =
                        focusLoadedOk ? fieldNamed(focusLoaded, focusObjectId, "speed") : nullptr;
                    const SceneScriptField* retypedAfter =
                        focusLoadedOk ? fieldNamed(focusLoaded, focusObjectId, "retyped") : nullptr;
                    const SceneScriptField* addedAfter =
                        focusLoadedOk ? fieldNamed(focusLoaded, focusObjectId, "added") : nullptr;
                    check(focusLoadedOk && memoryFields && removedField &&
                              memorySpeed.type == static_cast<int>(ScriptFieldType::Float) &&
                              std::fabs(memorySpeed.value[0] - 12.0f) < 0.0001f &&
                              memoryRetyped.type == static_cast<int>(ScriptFieldType::Int) &&
                              std::fabs(memoryRetyped.value[0] - 4.0f) < 0.0001f &&
                              memoryAdded.type == static_cast<int>(ScriptFieldType::Float) &&
                              std::fabs(memoryAdded.value[0] - 2.0f) < 0.0001f &&
                              speedAfter &&
                              speedAfter->type == static_cast<int>(ScriptFieldType::Float) &&
                              std::fabs(speedAfter->value[0] - 12.0f) < 0.0001f &&
                              retypedAfter &&
                              std::fabs(retypedAfter->value[0] - 4.0f) < 0.0001f &&
                              addedAfter &&
                              std::fabs(addedAfter->value[0] - 2.0f) < 0.0001f &&
                              fieldNamed(focusLoaded, focusObjectId, "doomed") == nullptr,
                          "remount keeps same-type values, resets type changes and adds/removes fields");

                    focusWs.NotifyEditorWindowFocus(false);
                    writeFocusScript(
                        "class FocusSync : public IE::Component {\n"
                        "public:\n"
                        "    float speed = 5.0f;\n"
                        "    int retyped = 4;\n"
                        "    float added = 2.0f;\n"
                        "    float regained = 6.0f;\n"
                        "};\n");
                    UiInput focusLost;
                    focusLost.time = 82.0;
                    focusLost.mouseX = 4.0f;
                    focusLost.mouseY = 4.0f;
                    (void)focusWs.Update(focusLost);
                    (void)focusWs.SaveScene(focusScenePanel);
                    SceneDocument beforeWindowFocus;
                    const bool pendingWhileUnfocused =
                        beforeWindowFocus.LoadFromFile(focusScene) &&
                        fieldNamed(beforeWindowFocus, focusObjectId, "regained") == nullptr;
                    focusWs.NotifyEditorWindowFocus(true);
                    (void)focusWs.SaveScene(focusScenePanel);
                    SceneDocument afterWindowFocus;
                    const bool windowFocusFlushed =
                        afterWindowFocus.LoadFromFile(focusScene) &&
                        fieldNamed(afterWindowFocus, focusObjectId, "regained") != nullptr;
                    check(pendingWhileUnfocused && windowFocusFlushed &&
                              focusWs.LastScriptBuildResult().success,
                          "an unfocused editor defers script remount until the scene window regains focus");

                    // A script changed before this workspace had a disk
                    // baseline (for example while the scene was closed) must
                    // still remount its fields on the first scene focus.
                    writeFocusScript(
                        "class FocusSync : public IE::Component {\n"
                        "public:\n"
                        "    float speed = 5.0f;\n"
                        "    int retyped = 4;\n"
                        "    float added = 2.0f;\n"
                        "    float regained = 6.0f;\n"
                        "    float late = 3.0f;\n"
                        "};\n");
                    EditorWorkspace staleWs(fonts, focusProject.path);
                    staleWs.SetViewport(1280.0f, 800.0f, 1.0f);
                    staleWs.SetTheme(MakeTheme(false));
                    const int staleScenePanel = staleWs.OpenSceneEditor(focusScene);
                    UiInput staleUpdate;
                    staleUpdate.time = 90.0;
                    staleUpdate.mouseX = 4.0f;
                    staleUpdate.mouseY = 4.0f;
                    (void)staleWs.Update(staleUpdate);
                    SceneScriptField staleLate;
                    check(staleWs.LastScriptBuildResult().success &&
                              staleWs.SceneObjectScriptFieldForPreview(
                                  staleScenePanel, focusObjectId, 0, "late", &staleLate),
                          "a script changed before the first disk poll remounts on scene focus");
                }
            }
        }

        {
            // The script build cache is content based: an unchanged project
            // reuses the previously compiled DLL, while a changed script or
            // any other project file invalidates it.
            const std::filesystem::path cacheRoot = workRoot / L"script-cache-project";
            const std::filesystem::path cacheScripts = cacheRoot / L"Assets" / L"Scripts";
            std::filesystem::create_directories(cacheScripts, ec);
            const std::filesystem::path cacheScript = cacheScripts / L"CacheProbe.cpp";
            const std::filesystem::path cacheNotes = cacheRoot / L"Assets" / L"notes.txt";
            const auto writeCacheText = [](const std::filesystem::path& path,
                                           const std::string& text) {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << text;
            };
            writeCacheText(cacheScript,
                           "class CacheProbe : public IE::Component {\n"
                           "public:\n"
                           "    float speed = 1.0f;\n"
                           "};\n");
            writeCacheText(cacheNotes, "first\n");
            SceneDocument cacheDoc;
            const int cacheObject = cacheDoc.AddCubeObject(cacheDoc.RootCollection());
            SceneScriptInstance cacheInstance;
            cacheInstance.path = "Assets/Scripts/CacheProbe.cpp";
            cacheInstance.className = "CacheProbe";
            cacheDoc.FindObject(cacheObject)->scripts.push_back(cacheInstance);
            const ScriptBuildResult cacheFirst =
                CompileProjectScripts(cacheRoot, cacheDoc);
            const ScriptBuildResult cacheSecond =
                CompileProjectScripts(cacheRoot, cacheDoc);
            writeCacheText(cacheNotes, "second\n");
            const ScriptBuildResult cacheOtherChanged =
                CompileProjectScripts(cacheRoot, cacheDoc);
            const ScriptBuildResult cacheOtherRepeated =
                CompileProjectScripts(cacheRoot, cacheDoc);
            writeCacheText(cacheScript,
                           "class CacheProbe : public IE::Component {\n"
                           "public:\n"
                           "    float speed = 2.0f;\n"
                           "};\n");
            const ScriptBuildResult cacheScriptChanged =
                CompileProjectScripts(cacheRoot, cacheDoc);
            const ScriptBuildResult cacheScriptRepeated =
                CompileProjectScripts(cacheRoot, cacheDoc);
            check(cacheFirst.success && cacheFirst.didCompile &&
                      cacheSecond.success && !cacheSecond.didCompile,
                  "running with unchanged scripts and project skips a previous successful compile");
            check(cacheOtherChanged.success && cacheOtherChanged.didCompile &&
                      cacheOtherRepeated.success && !cacheOtherRepeated.didCompile,
                  "changing another project file invalidates the script build cache");
            check(cacheScriptChanged.success && cacheScriptChanged.didCompile &&
                      cacheScriptRepeated.success && !cacheScriptRepeated.didCompile,
                  "changing a script invalidates the cache and a repeat run skips compilation");
        }

        {
            const std::filesystem::path addProject = workRoot / L"add-project";
            std::filesystem::create_directories(addProject / L"Scenes", ec);
            std::filesystem::create_directories(addProject / L"Scripts" / L"Nested", ec);
            std::filesystem::create_directories(addProject / L"Empty", ec);
            {
                std::ofstream file(addProject / L"ignore.txt",
                                   std::ios::binary | std::ios::trunc);
                file << "ignored\n";
            }

            AddPage addPage(fonts, addProject);
            addPage.SetTheme(MakeTheme(true));
            addPage.SetViewport(860.0f, 560.0f, 1.0f);
            addPage.PreloadFonts();
            int addConfirms = 0;
            int addCancels = 0;
            addPage.onConfirm = [&]() { ++addConfirms; };
            addPage.onCancel = [&]() { ++addCancels; };

            UiInput addIdle;
            addIdle.time = 10.0;
            (void)addPage.Update(addIdle);
            check(addPage.SelectedType() == 0 && addPage.FileName() == "新场景" &&
                      addPage.NameFieldFocused(),
                  "add dialog starts with the scene type and a prefilled name");
            auto findAddRow = [&](const std::string& name) {
                for (int i = 0; i < addPage.FolderRowCount(); ++i) {
                    if (addPage.FolderRowName(i) == name) {
                        return i;
                    }
                }
                return -1;
            };
            auto clickAdd = [&](float x, float y, double time) {
                UiInput down;
                down.time = time;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)addPage.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mouseReleased = true;
                (void)addPage.Update(up);
            };
            check(addPage.FolderRowCount() == 4 && findAddRow("add-project") >= 0 &&
                      findAddRow("Empty") >= 0 && findAddRow("Scenes") >= 0 &&
                      findAddRow("Scripts") >= 0 && findAddRow("ignore.txt") < 0,
                  "add dialog explorer lists folders only and hides files");

            const Rect scriptCard = addPage.TypeCardRect(1);
            clickAdd(scriptCard.center().x, scriptCard.center().y, 10.2);
            check(addPage.SelectedType() == 1 && addPage.FileName() == "新脚本",
                  "selecting the script type updates the default name");

            const int scriptsRow = findAddRow("Scripts");
            const Rect scriptsChevron = addPage.FolderRowChevronRect(scriptsRow);
            clickAdd(scriptsChevron.center().x, scriptsChevron.center().y, 10.4);
            const int nestedRow = findAddRow("Nested");
            check(scriptsRow >= 0 && nestedRow >= 0 &&
                      addPage.FolderRowExpanded(scriptsRow),
                  "clicking a folder chevron expands its subfolders");
            clickAdd(scriptsChevron.center().x, scriptsChevron.center().y, 10.6);
            check(findAddRow("Nested") < 0 && !addPage.FolderRowExpanded(scriptsRow),
                  "clicking the chevron again collapses the folder");

            const int scenesRow = findAddRow("Scenes");
            const Rect scenesRowRect = addPage.FolderRowRect(scenesRow);
            clickAdd(scenesRowRect.x + 80.0f, scenesRowRect.center().y, 10.8);
            check(addPage.SelectedPath() == addProject / L"Scenes" &&
                      addPage.FolderRowSelected(findAddRow("Scenes")),
                  "clicking a folder row selects the target path");

            const Rect nameField = addPage.NameFieldRect();
            clickAdd(nameField.right() - 12.0f, nameField.center().y, 11.0);
            UiInput selectAll;
            selectAll.time = 11.1;
            selectAll.ctrl = true;
            selectAll.keys = {GLFW_KEY_LEFT_CONTROL, GLFW_KEY_A};
            (void)addPage.Update(selectAll);
            UiInput typeName;
            typeName.time = 11.2;
            const std::string typed = "hero";
            size_t typeIndex = 0;
            while (typeIndex < typed.size()) {
                typeName.chars.push_back(Utf8Decode(typed, typeIndex));
            }
            (void)addPage.Update(typeName);
            check(addPage.FileName() == "hero" &&
                      addPage.SelectedPath() == addProject / L"Scenes",
                  "the name field accepts typed text while keeping the chosen path");

            const Rect confirmButton = addPage.ConfirmButtonRect();
            clickAdd(confirmButton.center().x, confirmButton.center().y, 11.4);
            if (addConfirms != 1 || addCancels != 0) {
                report << "add confirm debug: confirms=" << addConfirms
                       << " cancels=" << addCancels << " error=" << addPage.NameError()
                       << " name=" << addPage.FileName() << " type="
                       << addPage.SelectedType() << " file="
                       << std::filesystem::exists(addProject / L"Scenes" / L"hero.cpp", ec)
                       << "\n";
            }
            check(addConfirms == 1 && addCancels == 0,
                  "add dialog confirm button requests closing");
            const Rect cancelButton = addPage.CancelButtonRect();
            clickAdd(cancelButton.center().x, cancelButton.center().y, 11.6);
            check(addCancels == 1, "add dialog cancel button requests closing");
            UiInput addEscape;
            addEscape.time = 11.8;
            addEscape.keys = {GLFW_KEY_ESCAPE};
            (void)addPage.Update(addEscape);
            check(addCancels == 2, "Esc cancels the add dialog");

            const std::filesystem::path addRecycle = workRoot / L"add-recycle";
            std::filesystem::create_directories(addRecycle, ec);
            addPage.SetRecycleBinHandlerForPreview(
                [&](const std::filesystem::path& target) {
                    std::error_code recEc;
                    const std::filesystem::path dest =
                        addRecycle / target.filename();
                    std::filesystem::remove_all(dest, recEc);
                    std::filesystem::rename(target, dest, recEc);
                    return !recEc;
                });
            auto pressAddKey = [&](int key, bool ctrl, double time) {
                UiInput input;
                input.time = time;
                input.ctrl = ctrl;
                input.keys = {key};
                (void)addPage.Update(input);
            };
            auto typeAddText = [&](const std::string& text, double time) {
                UiInput input;
                input.time = time;
                size_t index = 0;
                while (index < text.size()) {
                    input.chars.push_back(Utf8Decode(text, index));
                }
                (void)addPage.Update(input);
            };
            auto rightClickAdd = [&](float x, float y, double time) {
                UiInput input;
                input.time = time;
                input.mouseX = x;
                input.mouseY = y;
                input.mousePressedRight = true;
                (void)addPage.Update(input);
            };
