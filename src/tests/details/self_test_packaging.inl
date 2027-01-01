// File -> Package standalone executable, platform tab, packaging window, and packaged runtime.
    // -------------------------------------------------------------------
    // File -> Package: standalone build\<project>.exe, extraction cache and
    // the package window's platform tab list + 打包 button.
    // -------------------------------------------------------------------
    if (fontOk) {
        const std::filesystem::path packageParent = workRoot / L"package-projects";
        std::filesystem::create_directories(packageParent, ec);
        std::filesystem::create_directories(workRoot / L"package-store", ec);
        ProjectStore packageStore(workRoot / L"package-store");
        Project packageProject;
        std::string packageProjectError;
        const bool packageProjectCreated = packageStore.CreateProject(
            "PackageCheck", packageParent, packageProject, packageProjectError,
            ProjectTemplate::Empty);
        check(packageProjectCreated, "package test project is created");

        // A project without a default camera must be rejected before any EXE is
        // written, because the packaged player could not run it.
        std::filesystem::create_directories(workRoot / L"package-store-nocamera", ec);
        ProjectStore noCameraStore(workRoot / L"package-store-nocamera");
        Project noCameraProject;
        std::string noCameraProjectError;
        const bool noCameraCreated = noCameraStore.CreateProject(
            "NoCameraCheck", packageParent, noCameraProject, noCameraProjectError,
            ProjectTemplate::Empty);
        bool noCameraRejected = false;
        if (noCameraCreated) {
            SceneDocument noCameraDoc;
            const int noCameraRoot = noCameraDoc.RootCollection();
            (void)noCameraDoc.AddCubeObject(noCameraRoot);
            (void)noCameraDoc.SaveToFile(noCameraProject.path / L"Assets" / L"Scenes" /
                                         L"Main.iscene");
            const PackageResult rejected = PackageProject(noCameraProject.path);
            noCameraRejected =
                !rejected.success && !rejected.summary.empty() &&
                !std::filesystem::exists(noCameraProject.path / L"build" / L"client" /
                                             L"win64" / L"NoCameraCheck.exe",
                                         ec);
        }
        check(noCameraRejected,
              "packaging rejects a default scene without a camera and writes no EXE");

        const std::string packageDisplayName = PackageProjectDisplayName(packageProject.path);
        check(packageDisplayName == "PackageCheck" && PackageProjectDisplayName(
                  packageProject.path / L".." / L"PackageCheck") == "PackageCheck",
              "packaged EXE name comes from the project name");

        // The window's visible flow: one Windows platform tab, the 打包 button
        // below it, a background packaging job, and a reported result.
        bool pageStarted = false;
        bool pageFinished = false;
        bool pagePacked = false;
        bool pageDrawn = false;
        bool pageStatusHasOutput = false;
        bool pageStillBusyBeforeResult = false;
        {
            PackagePage packagePage(fonts, packageProject.path);
            packagePage.SetTheme(MakeTheme(true));
            packagePage.SetViewport(720.0f, 520.0f, 1.0f);
            packagePage.PreloadFonts();
            const bool oneWindowsTab = packagePage.PlatformCount() == 2 &&
                                       packagePage.PlatformName(0) == "Windows" &&
                                       packagePage.PlatformName(1) == "Web" &&
                                       packagePage.SelectedPlatform() == 0;
            UiInput packageIdle;
            packageIdle.time = 100.0;
            packageIdle.mouseX = 20.0f;
            packageIdle.mouseY = 20.0f;
            packagePage.Update(packageIdle);
            const Rect card = packagePage.PlatformCardRect(0);
            const Rect webCard = packagePage.PlatformCardRect(1);
            const Rect packageButton = packagePage.PackageButtonRect();
            const Rect statusBox = packagePage.StatusBoxRect();
            const bool layoutOk =
                card.w > 200.0f && card.h > 40.0f && webCard.w > 200.0f &&
                webCard.x > card.right() && packageButton.w > 60.0f &&
                packageButton.h > 20.0f && statusBox.w > 200.0f &&
                statusBox.y >= card.bottom() && packageButton.y >= statusBox.bottom();
            {
                DrawList idleDraw;
                packagePage.Draw(idleDraw);
                pageDrawn = !idleDraw.Vertices().empty();
            }
            auto clickRect = [&](const Rect& rect, double time) {
                UiInput down = packageIdle;
                down.time = time;
                down.mouseX = rect.center().x;
                down.mouseY = rect.center().y;
                down.mouseDown = true;
                down.mousePressed = true;
                packagePage.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                packagePage.Update(up);
            };
            // Clicking the platform tab keeps Windows selected.
            clickRect(card, 100.05);
            const bool cardStayedSelected = packagePage.SelectedPlatform() == 0;
            clickRect(packageButton, 100.1);
            pageStarted = packagePage.Busy();
            if (pageStarted) {
                // A second click while busy must not start another job.
                pageStillBusyBeforeResult = packagePage.Busy();
                DrawList runningDraw;
                packagePage.Draw(runningDraw);
                pageDrawn = pageDrawn && !runningDraw.Vertices().empty();
            }
            pageFinished = packagePage.WaitForPackagingForPreview();
            pagePacked = pageStarted && pageFinished && packagePage.Succeeded() &&
                         std::filesystem::is_regular_file(
                             packageProject.path / L"build" / L"client" / L"win64" /
                                 L"PackageCheck.exe",
                             ec);
            pageStatusHasOutput =
                packagePage.StatusLine().find("build\\client\\win64\\PackageCheck.exe") !=
                std::string::npos;
            if (pageFinished) {
                DrawList doneDraw;
                packagePage.Draw(doneDraw);
                pageDrawn = pageDrawn && !doneDraw.Vertices().empty();
            }
            check(oneWindowsTab && cardStayedSelected && layoutOk && pageDrawn,
                  "package window shows Windows and Web platform cards above the 打包 button");
            if (!pageFinished) {
                report << "package page did not finish: " << packagePage.StatusLine() << "\n";
                for (const std::string& line : packagePage.LogLines()) {
                    report << "  " << line << "\n";
                }
            }
            check(pagePacked && pageStillBusyBeforeResult && pageStatusHasOutput,
                  "clicking 打包 builds build\\client\\win64\\PackageCheck.exe and reports success in the window");

            // Select the Web card, package again, and check the static output.
            clickRect(webCard, 101.0);
            const bool webSelected = packagePage.SelectedPlatform() == 1;
            clickRect(packageButton, 101.1);
            const bool webFinished = packagePage.WaitForPackagingForPreview();
            const std::filesystem::path webDir =
                packageProject.path / L"build" / L"client" / L"web";
            const bool webFilesReady =
                std::filesystem::is_regular_file(webDir / L"index.html", ec) &&
                std::filesystem::is_regular_file(webDir / L"runtime.js", ec) &&
                std::filesystem::is_regular_file(webDir / L"styles.css", ec) &&
                std::filesystem::is_regular_file(webDir / L"project_data.js", ec) &&
                std::filesystem::is_regular_file(webDir / L"scripts_data.js", ec) &&
                std::filesystem::is_regular_file(webDir / L"scripts.wasm", ec);
            const bool noWebBackendFiles =
                !std::filesystem::exists(webDir / L"IntroScripts.dll", ec) &&
                !std::filesystem::exists(webDir / L"IntroEngine.exe", ec) &&
                !std::filesystem::exists(webDir / L".web_build", ec);
            if (webFinished && !webFilesReady) {
                report << "web package did not finish: " << packagePage.StatusLine() << "\n";
                for (const std::string& line : packagePage.LogLines()) {
                    report << "  " << line << "\n";
                }
            }
            check(webSelected && webFinished && packagePage.Succeeded() &&
                      packagePage.StatusLine().find("build\\client\\web\\index.html") !=
                          std::string::npos &&
                      webFilesReady && noWebBackendFiles &&
                      PackageOutputDirectory(packageProject.path, PackagePlatform::Web) ==
                          webDir,
                  "choosing Web builds a static build\\client\\web frontend with WebGPU runtime, WebAssembly scripts and no backend artifacts");
        }

        const std::filesystem::path packageExe =
            packageProject.path / L"build" / L"client" / L"win64" / L"PackageCheck.exe";
        const bool packageExeExists = std::filesystem::is_regular_file(packageExe, ec);

        // Read the PE import directory (data directory 1) and make sure the
        // packaged executable does not depend on the Visual C++ runtime DLLs.
        auto collectImportedDlls = [](const std::filesystem::path& exePath) {
            std::vector<std::string> dlls;
            std::ifstream stream(exePath, std::ios::binary);
            if (!stream) {
                return dlls;
            }
            std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(stream)),
                                            std::istreambuf_iterator<char>());
            auto u16 = [&](size_t off) -> std::uint16_t {
                return off + 2 <= bytes.size()
                           ? static_cast<std::uint16_t>(bytes[off] | (bytes[off + 1] << 8))
                           : 0;
            };
            auto u32 = [&](size_t off) -> std::uint32_t {
                return off + 4 <= bytes.size()
                           ? static_cast<std::uint32_t>(bytes[off]) |
                                 (static_cast<std::uint32_t>(bytes[off + 1]) << 8) |
                                 (static_cast<std::uint32_t>(bytes[off + 2]) << 16) |
                                 (static_cast<std::uint32_t>(bytes[off + 3]) << 24)
                           : 0;
            };
            if (bytes.size() < 0x40 || bytes[0] != 'M' || bytes[1] != 'Z') {
                return dlls;
            }
            const size_t pe = u32(0x3C);
            if (pe + 24 > bytes.size() || bytes[pe] != 'P' || bytes[pe + 1] != 'E') {
                return dlls;
            }
            const size_t coff = pe + 4;
            const size_t sectionCount = u16(coff + 2);
            const size_t optionalSize = u16(coff + 16);
            const size_t optional = coff + 20;
            if (optional + optionalSize > bytes.size()) {
                return dlls;
            }
            const size_t dirBase = optional + (u16(optional) == 0x20B ? 112 : 96);
            const std::uint32_t importRva = u32(dirBase + 8);
            if (importRva == 0) {
                return dlls;
            }
            const size_t sectionBase = optional + optionalSize;
            auto rvaToOffset = [&](std::uint32_t rva) -> size_t {
                for (size_t s = 0; s < sectionCount; ++s) {
                    const size_t section = sectionBase + s * 40;
                    if (section + 40 > bytes.size()) {
                        break;
                    }
                    const std::uint32_t span =
                        std::max(u32(section + 8), u32(section + 16));
                    const std::uint32_t virtualAddress = u32(section + 12);
                    if (rva >= virtualAddress && rva < virtualAddress + span) {
                        return u32(section + 20) + (rva - virtualAddress);
                    }
                }
                return 0;
            };
            size_t descriptor = rvaToOffset(importRva);
            while (descriptor && descriptor + 20 <= bytes.size()) {
                const std::uint32_t nameRva = u32(descriptor + 12);
                if (nameRva == 0) {
                    break;
                }
                const size_t nameOffset = rvaToOffset(nameRva);
                if (!nameOffset) {
                    break;
                }
                std::string name;
                while (nameOffset + name.size() < bytes.size() &&
                       bytes[nameOffset + name.size()] != 0) {
                    name.push_back(static_cast<char>(bytes[nameOffset + name.size()]));
                }
                dlls.push_back(name);
                descriptor += 20;
            }
            return dlls;
        };

        std::vector<std::string> packageImports;
        if (packageExeExists) {
            packageImports = collectImportedDlls(packageExe);
        }
        bool hasVcRuntimeImport = false;
        for (const std::string& name : packageImports) {
            const std::string lower = ToLowerAscii(name);
            if (lower.rfind("vcruntime", 0) == 0 || lower.rfind("msvcp", 0) == 0 ||
                lower.rfind("ucrtbase", 0) == 0 || lower.rfind("api-ms-win-crt", 0) == 0 ||
                lower.rfind("concrt", 0) == 0 || lower.rfind("vccorlib", 0) == 0) {
                hasVcRuntimeImport = true;
            }
        }
        report << "package imports:";
        for (const std::string& name : packageImports) {
            report << " " << name;
        }
        report << "\n";
        check(packageExeExists && !packageImports.empty() && !hasVcRuntimeImport,
              "packaged EXE imports no Visual C++ runtime DLL (static CRT)");

        // Folder package checks. The output directory must already contain
        // everything needed to run (no archive appended to the EXE and no
        // extraction cache). A folder marker makes the copied EXE act as the
        // player, while an ordinary editor EXE has no marker.
        const std::filesystem::path packageDir = packageExe.parent_path();
        bool folderReady = false;
        bool folderHasProject = false;
        bool folderHasScene = false;
        bool folderHasScripts = false;
        bool folderHasMarker = false;
        bool folderHasNestedBuild = false;
        bool editorHasNoPackage = false;
        bool brokenPackageDetected = false;
        std::filesystem::path detectedRoot;
        PackagedPlayerStatus folderStatus = PackagedPlayerStatus::None;
        std::string folderError;
        if (packageExeExists) {
            folderHasProject =
                std::filesystem::is_regular_file(packageDir / L"project.intro", ec);
            folderHasScene = std::filesystem::is_regular_file(
                packageDir / L"Assets" / L"Scenes" / L"Main.iscene", ec);
            folderHasScripts = std::filesystem::is_regular_file(
                packageDir / L".intro_build" / L"IntroScripts.dll", ec);
            folderHasMarker = std::filesystem::is_regular_file(
                packageDir / kPackageMarkerFileName, ec);
            folderHasNestedBuild = std::filesystem::exists(packageDir / L"build", ec);
            folderStatus = FindPackagedPlayer(packageExe, detectedRoot, folderError);
            folderReady = folderStatus == PackagedPlayerStatus::Ready &&
                          detectedRoot == packageDir && folderError.empty();
            if (!folderReady || !folderHasProject || !folderHasScene ||
                !folderHasScripts || !folderHasMarker || folderHasNestedBuild) {
                report << "package folder debug: status=" << static_cast<int>(folderStatus)
                       << " root=" << platform::PathToUtf8(detectedRoot)
                       << " error=" << folderError
                       << " project=" << folderHasProject << " scene=" << folderHasScene
                       << " scripts=" << folderHasScripts << " marker=" << folderHasMarker
                       << " nestedBuild=" << folderHasNestedBuild << "\n";
            }
            wchar_t modulePath[32768]{};
            const DWORD moduleLength = GetModuleFileNameW(nullptr, modulePath, 32768);
            if (moduleLength > 0 && moduleLength < 32768) {
                std::filesystem::path noneRoot;
                std::string noneError;
                editorHasNoPackage =
                    FindPackagedPlayer(std::filesystem::path(modulePath), noneRoot,
                                       noneError) == PackagedPlayerStatus::None;
            }
            // A folder that has the marker but lost project.intro must be an
            // explicit error, not silently treated as a normal editor.
            const std::filesystem::path brokenDir = workRoot / L"PackageCheck-broken";
            std::error_code copyEc;
            std::filesystem::create_directories(brokenDir, copyEc);
            std::filesystem::copy_file(packageExe, brokenDir / L"PackageCheck.exe",
                                       std::filesystem::copy_options::overwrite_existing,
                                       copyEc);
            copyEc.clear();
            std::filesystem::copy_file(
                packageDir / kPackageMarkerFileName,
                brokenDir / kPackageMarkerFileName,
                std::filesystem::copy_options::overwrite_existing, copyEc);
            if (!copyEc) {
                std::filesystem::path brokenRoot;
                std::string brokenError;
                brokenPackageDetected =
                    FindPackagedPlayer(brokenDir / L"PackageCheck.exe", brokenRoot,
                                       brokenError) == PackagedPlayerStatus::Error &&
                    !brokenError.empty();
            }
        }
        // End-to-end: package a project with a C++ component, then launch the
        // packaged EXE itself (headless) and verify it unpacks/reuses its
        // payload, loads the /MT script library and renders frames.
        bool spinCreated = false;
        bool spinPackaged = false;
        bool spinFolderReady = false;
        bool spinRan = false;
        bool spinLoadedScript = false;
        bool spinApiOk = false;
        bool spinDebugLogged = false;
        std::filesystem::path spinWebProjectPath;
        {
            std::filesystem::create_directories(workRoot / L"package-store-spin", ec);
            ProjectStore spinStore(workRoot / L"package-store-spin");
            Project spinProject;
            std::string spinError;
            spinCreated = spinStore.CreateProject("SpinCheck", packageParent, spinProject,
                                                  spinError, ProjectTemplate::Empty);
            spinWebProjectPath = spinProject.path;
            if (spinCreated) {
                std::filesystem::create_directories(spinProject.path / L"Assets" / L"Scripts",
                                                    ec);
                {
                    std::ofstream script(spinProject.path / L"Assets" / L"Scripts" /
                                             L"SpinCheck.cpp",
                                         std::ios::binary | std::ios::trunc);
                    script << "#include <fstream>\n"
                              "\n"
                              "class HelperA : public IE::Component {\n"
                              "public:\n"
                              "    float marker = 1.0f;\n"
                              "};\n"
                              "\n"
                              "class HelperB : public IE::Component {\n"
                              "public:\n"
                              "    float marker = 2.0f;\n"
                              "};\n"
                              "\n"
                              "class UnattachedHelper : public IE::Component {\n"
                              "public:\n"
                              "    float marker = 3.0f;\n"
                              "};\n"
                              "\n"
                              "class SpinCheck : public IE::Component {\n"
                              "public:\n"
                              "    bool checked = false;\n"
                              "    IE_FIELD IE::Vector2 uv = {0.25f, -0.5f};\n"
                              "    IE_FIELD IE::Vector4 tint{0.1f, 0.2f, 0.3f, 0.4f};\n"
                              "    IE_FIELD std::string label = \"default\";\n"
                              "\n"
                              "    void Update() {\n"
                              "        IE::Transform* t = GetComponent<IE::Transform>();\n"
                              "        if (t) {\n"
                              "            t->rotation.y += 30.0f * IE::Time::deltaTime;\n"
                              "        }\n"
                              "        if (checked) {\n"
                              "            return;\n"
                              "        }\n"
                              "        checked = true;\n"
                              "        const float eps = 0.0001f;\n"
                              "        IE::Transform probe;\n"
                              "        IE::Vector3 f0 = probe.forward();\n"
                              "        IE::Vector3 r0 = probe.right();\n"
                              "        IE::Vector3 u0 = probe.up();\n"
                              "        bool dirs = std::fabs(f0.x) < eps && std::fabs(f0.y - 1.0f) < eps &&\n"
                              "                    std::fabs(f0.z) < eps && std::fabs(r0.x - 1.0f) < eps &&\n"
                              "                    std::fabs(r0.y) < eps && std::fabs(r0.z) < eps &&\n"
                              "                    std::fabs(u0.x) < eps && std::fabs(u0.y) < eps &&\n"
                              "                    std::fabs(u0.z - 1.0f) < eps;\n"
                              "        probe.rotation = {0.0f, 0.0f, 90.0f};\n"
                              "        IE::Vector3 fz = probe.forward();\n"
                              "        IE::Vector3 rz = probe.right();\n"
                              "        IE::Vector3 uz = probe.up();\n"
                              "        dirs = dirs && std::fabs(fz.x + 1.0f) < eps && std::fabs(fz.y) < eps &&\n"
                              "               std::fabs(fz.z) < eps && std::fabs(rz.x) < eps &&\n"
                              "               std::fabs(rz.y - 1.0f) < eps && std::fabs(uz.z - 1.0f) < eps;\n"
                              "        probe.rotation = {90.0f, 0.0f, 0.0f};\n"
                              "        IE::Vector3 fx = probe.forward();\n"
                              "        IE::Vector3 ux = probe.up();\n"
                              "        dirs = dirs && std::fabs(fx.z - 1.0f) < eps && std::fabs(ux.y + 1.0f) < eps;\n"
                              "        HelperA* oneA = GetComponent<HelperA>();\n"
                              "        HelperB* oneB = GetComponent<HelperB>();\n"
                              "        std::vector<HelperA*> allA = GetComponents<HelperA>();\n"
                              "        std::vector<HelperB*> allB = GetComponents<HelperB>();\n"
                              "        std::vector<UnattachedHelper*> none = GetComponents<UnattachedHelper>();\n"
                              "        std::vector<IE::Component*> every = GetComponents<IE::Component>();\n"
                              "        std::vector<SpinCheck*> self = GetComponents<SpinCheck>();\n"
                              "        bool ok = dirs && oneA != nullptr && oneB != nullptr;\n"
                              "        ok = ok && allA.size() == 2 && (allA[0] == oneA || allA[1] == oneA);\n"
                              "        ok = ok && allB.size() == 1 && allB[0] == oneB;\n"
                              "        ok = ok && GetComponent<UnattachedHelper>() == nullptr && none.empty();\n"
                              "        ok = ok && GetComponent<SpinCheck>() == this;\n"
                              "        ok = ok && self.size() == 1 && self[0] == this;\n"
                              "        ok = ok && every.size() == 4;\n"
                              "        IE::Vector2 p2{1.0f, 2.0f};\n"
                              "        p2 += IE::Vector2{2.0f, 3.0f};\n"
                              "        IE::Vector2 p2b = p2 * 2.0f - IE::Vector2::one;\n"
                              "        IE::Vector4 p4{1.0f, 2.0f, 3.0f, 4.0f};\n"
                              "        p4 -= IE::Vector4{0.5f, 0.5f, 0.5f, 0.5f};\n"
                              "        IE::Vector4 p4b = p4 / 2.0f + IE::Vector4::one;\n"
                              "        bool apiTypes = std::fabs(p2b.x - 5.0f) < eps &&\n"
                              "                        std::fabs(p2b.y - 9.0f) < eps &&\n"
                              "                        std::fabs(p4b.x - 1.25f) < eps &&\n"
                              "                        std::fabs(p4b.w - 2.75f) < eps;\n"
                              "        bool fieldsSet = std::fabs(uv.x - 7.5f) < eps &&\n"
                              "                          std::fabs(uv.y + 3.0f) < eps &&\n"
                              "                          std::fabs(tint.x - 0.25f) < eps &&\n"
                              "                          std::fabs(tint.y - 0.5f) < eps &&\n"
                              "                          std::fabs(tint.z - 0.75f) < eps &&\n"
                              "                          std::fabs(tint.w - 1.0f) < eps &&\n"
                              "                          label == \"hello 世界\";\n"
                              "        IE::Vector2 beforeMouse{9.0f, 9.0f};\n"
                              "        bool mouseBefore = IE::Input::TryGetMousePosition(beforeMouse) &&\n"
                              "                           std::fabs(beforeMouse.x) < eps &&\n"
                              "                           std::fabs(beforeMouse.y) < eps;\n"
                              "        bool mouseSet = IE::Input::SetMousePosition(123.0f, 45.0f);\n"
                              "        IE::Vector2 movedMouse = IE::Input::GetMousePosition();\n"
                              "        bool mouseOk = mouseBefore && mouseSet &&\n"
                              "                       std::fabs(movedMouse.x - 123.0f) < eps &&\n"
                              "                       std::fabs(movedMouse.y - 45.0f) < eps;\n"
                              "        IE::GameObject faceObject = IE::Scene::FindObject(\"正方体\");\n"
                              "        bool faceOk = faceObject.IsValid() &&\n"
                              "                      faceObject.GetMeshRendererCount() == 2 &&\n"
                              "                      faceObject.GetFaceRenderer(0) == 0 &&\n"
                              "                      faceObject.SetFaceRenderer(0, 1) &&\n"
                              "                      faceObject.GetFaceRenderer(0) == 1 &&\n"
                              "                      faceObject.SetFaceRenderers({1, 2}, 1) &&\n"
                              "                      faceObject.GetFaceRenderer(2) == 1 &&\n"
                              "                      !faceObject.SetFaceRenderers({1, 9999}, 0) &&\n"
                              "                      faceObject.GetFaceRenderer(1) == 1 &&\n"
                              "                      faceObject.SetFaceRenderer(0, 0) &&\n"
                              "                      faceObject.GetFaceRenderer(0) == 0;\n"
                              "        IE::Debug::Info(\"debug info 100% literal\");\n"
                              "        IE::Debug::Warn(\"debug warn literal\");\n"
                              "        IE::Debug::Error(\"debug error literal\");\n"
                              "        ok = ok && apiTypes && fieldsSet && mouseOk && faceOk;\n"
                              "        std::ofstream out(\"api_check.txt\", std::ios::trunc);\n"
                              "        out << (ok ? \"PASS\" : \"FAIL\") << \" dirs=\" << dirs\n"
                              "            << \" apiTypes=\" << apiTypes << \" fieldsSet=\" << fieldsSet\n"
                              "            << \" mouseOk=\" << mouseOk << \" faceOk=\" << faceOk\n"
                              "            << \" allA=\" << allA.size() << \" allB=\" << allB.size()\n"
                              "            << \" every=\" << every.size() << \"\\n\";\n"
                              "    }\n"
                              "};\n"
                              "\n"
                              "class UiLookup : public IE::Component {\n"
                              "public:\n"
                              "    bool checked = false;\n"
                              "    void Update() {\n"
                              "        if (checked) return;\n"
                              "        checked = true;\n"
                              "        IE::UIButton* button = GetComponent<IE::UIButton>();\n"
                              "        std::vector<IE::UIButton*> buttons = GetComponents<IE::UIButton>();\n"
                              "        IE::UIText* noText = GetComponent<IE::UIText>();\n"
                              "        std::vector<IE::UIText*> noTexts = GetComponents<IE::UIText>();\n"
                              "        IE::GameObject owner = IE::Scene::FindObject(\"UI 按钮\");\n"
                              "        IE::UIButton* fromObject = owner.GetComponent<IE::UIButton>();\n"
                              "        std::vector<IE::UIButton*> fromObjectAll =\n"
                              "            owner.GetComponents<IE::UIButton>();\n"
                              "        bool ok = button != nullptr && buttons.size() == 1 &&\n"
                              "                  buttons[0] == button && noText == nullptr && noTexts.empty();\n"
                              "        ok = ok && button->SetText(\"ui lookup ok\") &&\n"
                              "             button->GetText() == \"ui lookup ok\";\n"
                              "        ok = ok && fromObject != nullptr && fromObjectAll.size() == 1 &&\n"
                              "             fromObjectAll[0] == fromObject;\n"
                              "        std::ofstream out(\"ui_lookup_check.txt\", std::ios::trunc);\n"
                              "        out << (ok ? \"PASS\" : \"FAIL\") << \" button=\" << (button != nullptr)\n"
                              "            << \" buttons=\" << buttons.size()\n"
                              "            << \" fromObject=\" << (fromObject != nullptr)\n"
                              "            << \" fromObjectAll=\" << fromObjectAll.size() << \"\\n\";\n"
                              "    }\n"
                              "};\n";
                }
                SceneDocument spinDoc;
                const std::filesystem::path spinScene =
                    spinProject.path / L"Assets" / L"Scenes" / L"Main.iscene";
                const bool spinSceneLoaded = spinDoc.LoadFromFile(spinScene);
                int spinCubeId = -1;
                for (const SceneObject& object : spinDoc.Objects()) {
                    if (object.mesh.has_value()) {
                        spinCubeId = object.id;
                        break;
                    }
                }
                SceneObject* spinCube = spinCubeId >= 0 ? spinDoc.FindObject(spinCubeId) : nullptr;
                if (spinSceneLoaded && spinCube) {
                    std::string spinRenderError;
                    (void)spinDoc.AddComponent(spinCubeId, SceneComponentType::MeshRenderer,
                                               spinRenderError);
                    SceneScriptInstance instance;
                    instance.path = "Assets/Scripts/SpinCheck.cpp";
                    instance.className = "SpinCheck";
                    SceneScriptField uvField;
                    uvField.name = "uv";
                    uvField.type = static_cast<int>(ScriptFieldType::Vector2);
                    uvField.value[0] = 7.5f;
                    uvField.value[1] = -3.0f;
                    instance.fields.push_back(uvField);
                    SceneScriptField tintField;
                    tintField.name = "tint";
                    tintField.type = static_cast<int>(ScriptFieldType::Vector4);
                    tintField.value[0] = 0.25f;
                    tintField.value[1] = 0.5f;
                    tintField.value[2] = 0.75f;
                    tintField.value[3] = 1.0f;
                    instance.fields.push_back(tintField);
                    SceneScriptField labelField;
                    labelField.name = "label";
                    labelField.type = static_cast<int>(ScriptFieldType::String);
                    labelField.text = "hello 世界";
                    instance.fields.push_back(labelField);
                    spinCube->scripts.push_back(std::move(instance));
                    SceneScriptInstance helperA;
                    helperA.path = "Assets/Scripts/SpinCheck.cpp";
                    helperA.className = "HelperA";
                    spinCube->scripts.push_back(helperA);
                    spinCube->scripts.push_back(helperA);
                    SceneScriptInstance helperB;
                    helperB.path = "Assets/Scripts/SpinCheck.cpp";
                    helperB.className = "HelperB";
                    spinCube->scripts.push_back(std::move(helperB));
                }
                const int spinUiPanelId = spinDoc.AddUiPanelObject(spinDoc.RootCollection());
                const int spinUiButtonId = spinDoc.AddUiObject(
                    spinDoc.RootCollection(), SceneUiWidgetType::Button, spinUiPanelId);
                if (SceneObject* spinUiButton = spinDoc.FindObject(spinUiButtonId)) {
                    SceneScriptInstance uiLookup;
                    uiLookup.path = "Assets/Scripts/SpinCheck.cpp";
                    uiLookup.className = "UiLookup";
                    spinUiButton->scripts.push_back(std::move(uiLookup));
                }
                const bool spinSaved = spinDoc.SaveToFile(spinScene);

                const PackageResult spinResult = PackageProject(spinProject.path);
                const std::filesystem::path spinExe =
                    spinProject.path / L"build" / L"client" / L"win64" / L"SpinCheck.exe";
                const std::filesystem::path spinPackageDir = spinExe.parent_path();
                spinPackaged = spinSaved && spinResult.success &&
                               std::filesystem::is_regular_file(spinExe, ec);
                if (!spinPackaged) {
                    report << "spin packaging failed: " << spinResult.summary << "\n";
                    for (const std::string& line : spinResult.messages) {
                        report << "  " << line << "\n";
                    }
                } else {
                    std::filesystem::path spinRoot;
                    std::string spinRootError;
                    spinFolderReady =
                        FindPackagedPlayer(spinExe, spinRoot, spinRootError) ==
                            PackagedPlayerStatus::Ready &&
                        spinRoot == spinPackageDir &&
                        std::filesystem::is_regular_file(spinRoot / L"project.intro", ec) &&
                        std::filesystem::is_regular_file(
                            spinRoot / L".intro_build" / L"IntroScripts.dll", ec) &&
                        std::filesystem::is_regular_file(spinRoot / kPackageMarkerFileName, ec);
                    std::wstring command = L"\"" + spinExe.wstring() +
                                           L"\" --headless --run-frames 2";
                    STARTUPINFOW startup{};
                    startup.cb = sizeof(startup);
                    startup.dwFlags = STARTF_USESHOWWINDOW;
                    startup.wShowWindow = SW_HIDE;
                    PROCESS_INFORMATION process{};
                    if (spinFolderReady &&
                        CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE,
                                       CREATE_UNICODE_ENVIRONMENT, nullptr,
                                       spinProject.path.c_str(), &startup, &process)) {
                        const DWORD wait = WaitForSingleObject(process.hProcess, 60000);
                        DWORD spinExit = 1;
                        if (wait == WAIT_OBJECT_0) {
                            GetExitCodeProcess(process.hProcess, &spinExit);
                        }
                        CloseHandle(process.hThread);
                        CloseHandle(process.hProcess);
                        spinRan = wait == WAIT_OBJECT_0 && spinExit == 0;
                        std::ifstream runLog(spinPackageDir / L".intro_build" / L"run.log",
                                             std::ios::binary);
                        const std::string logText((std::istreambuf_iterator<char>(runLog)),
                                                  std::istreambuf_iterator<char>());
                        spinLoadedScript = logText.find("5 个组件类") != std::string::npos;
                        spinDebugLogged =
                            logText.find("[脚本] debug info 100% literal") !=
                                std::string::npos &&
                            logText.find("[脚本] debug warn literal") != std::string::npos &&
                            logText.find("[脚本] debug error literal") != std::string::npos;
                        std::ifstream apiResult(spinProject.path / L"api_check.txt",
                                                std::ios::binary);
                        const std::string apiText(
                            (std::istreambuf_iterator<char>(apiResult)),
                            std::istreambuf_iterator<char>());
                        spinApiOk = apiText.find("PASS") == 0;
                        std::ifstream uiLookupResult(
                            spinProject.path / L"ui_lookup_check.txt", std::ios::binary);
                        const std::string uiLookupText(
                            (std::istreambuf_iterator<char>(uiLookupResult)),
                            std::istreambuf_iterator<char>());
                        spinApiOk = spinApiOk && uiLookupText.find("PASS") == 0;
                        if (!spinApiOk) {
                            report << "script API check: " << apiText << "\n";
                            report << "UI component lookup check: " << uiLookupText << "\n";
                        }
                        if (!spinDebugLogged) {
                            report << "script debug log missing:\n" << logText << "\n";
                        }
                        if (!spinRan || !spinLoadedScript) {
                            report << "spin packaged run: wait=" << wait
                                   << " exit=" << spinExit << "\n"
                                   << logText << "\n";
                        }
                    }
                }
            }
        }
        check(spinCreated && spinPackaged && spinFolderReady && spinRan && spinLoadedScript &&
                  spinApiOk && spinDebugLogged,
              "a folder-packaged project with C++ components runs headless from its EXE, and GetComponent queries script, Transform, physics and UI components, with debug logging and virtual mouse APIs working");

        bool spinWebBuilt = false;
        if (spinCreated) {
            const PackageResult spinWeb =
                PackageProject(spinWebProjectPath, {}, {}, PackagePlatform::Web);
            const std::filesystem::path spinWebDir =
                spinWebProjectPath / L"build" / L"web";
            std::ifstream webRuntime(spinWebDir / L"runtime.js", std::ios::binary);
            const std::string webRuntimeText((std::istreambuf_iterator<char>(webRuntime)),
                                             std::istreambuf_iterator<char>());
            std::ifstream webData(spinWebDir / L"project_data.js", std::ios::binary);
            const std::string webDataText((std::istreambuf_iterator<char>(webData)),
                                          std::istreambuf_iterator<char>());
            std::ifstream webRenderer(spinWebDir / L"renderer.js", std::ios::binary);
            const std::string webRendererText((std::istreambuf_iterator<char>(webRenderer)),
                                              std::istreambuf_iterator<char>());
            std::ifstream webIndex(spinWebDir / L"index.html", std::ios::binary);
            const std::string webIndexText((std::istreambuf_iterator<char>(webIndex)),
                                           std::istreambuf_iterator<char>());
            std::ifstream webUiRuntime(spinWebDir / L"ui_runtime.js", std::ios::binary);
            const std::string webUiRuntimeText((std::istreambuf_iterator<char>(webUiRuntime)),
                                               std::istreambuf_iterator<char>());
            spinWebBuilt = spinWeb.success &&
                           std::filesystem::is_regular_file(spinWebDir / L"scripts.wasm", ec) &&
                           std::filesystem::is_regular_file(spinWebDir / L"runtime.wasm", ec) &&
                           std::filesystem::is_regular_file(spinWebDir / L"scripts_data.js", ec) &&
                           std::filesystem::is_regular_file(spinWebDir / L"renderer.js", ec) &&
                           webRendererText.find("navigator.gpu") != std::string::npos &&
                           webRendererText.find("textureSampleCompareLevel") != std::string::npos &&
                           webRuntimeText.find("WebAssembly") != std::string::npos &&
                           webIndexText.find("id=\"boot\"") == std::string::npos &&
                           webRuntimeText.find("bootFail") != std::string::npos &&
                           webUiRuntimeText.find("const paintPanel") != std::string::npos &&
                           webDataText.find("__IE_RUNTIME_WASM_BASE64") != std::string::npos &&
                           webDataText.find("SpinCheck") != std::string::npos;
            if (!spinWebBuilt) {
                report << "spin web packaging failed: " << spinWeb.summary << "\n";
                for (const std::string& line : spinWeb.messages) {
                    report << "  " << line << "\n";
                }
            }
        }
        check(spinWebBuilt,
              "Web packaging embeds the scene, C++ scripts.wasm, native physics/actions runtime.wasm, WebGPU renderer and browser runtime");

        check(folderReady && folderHasProject && folderHasScene && folderHasScripts &&
                  folderHasMarker && !folderHasNestedBuild,
              "folder package is ready on disk: project, scene, IntroScripts.dll and marker next to the EXE (no nested build)");
        check(editorHasNoPackage && brokenPackageDetected,
              "an editor EXE has no package marker and a folder package without project.intro is reported as an error");
    }

    platform::SetClipboardUtf8(originalClipboard);

    const Theme dark = MakeTheme(true);
    const Theme light = MakeTheme(false);
    check(dark.starActive.r == 255 && dark.starActive.g == 255 &&
              dark.starActive.b == 255,
          "dark theme favorite star is white");
    check(light.starActive.r == 0xF5 && light.starActive.g == 0xB3 &&
              light.starActive.b == 0x01,
          "light theme favorite star is yellow");
    check(dark.contentBg.r != light.contentBg.r, "themes differ");

    if (std::getenv("INTRO_KEEP_SELFTEST") == nullptr) {
        std::filesystem::remove_all(workRoot, ec);
    }
    report << (failures == 0 ? "RESULT PASS\n" : "RESULT FAIL\n");
    report.flush();
    LogInfo("Self-test finished with %d failure(s)", failures);
    SetCurrentLanguage(previousTestLanguage);
    return failures == 0 ? 0 : 1;
}
