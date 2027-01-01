    // ---- Render settings (renderFps / renderEndFrame) and MP4 writer ----
    {
        const std::filesystem::path renderProject = workRoot / L"render-settings";
        std::error_code renderEc;
        std::filesystem::create_directories(renderProject, renderEc);
        {
            std::ofstream metadata(renderProject / L"project.intro",
                                   std::ios::binary | std::ios::trunc);
            metadata << "{\n  \"name\": \"render-defaults\"\n}\n";
        }
        EditorWorkspace renderWorkspace(fonts, renderProject);
        check(renderWorkspace.ProjectRenderFps() == 30 &&
                  renderWorkspace.ProjectRenderEndFrame() == 300,
              "projects without renderFps/renderEndFrame default to 30 fps and 300 frames");

        const bool savedRender = renderWorkspace.SetProjectRenderFps(60) &&
                                 renderWorkspace.SetProjectRenderEndFrame(120);
        check(savedRender && renderWorkspace.ProjectRenderFps() == 60 &&
                  renderWorkspace.ProjectRenderEndFrame() == 120 &&
                  !renderWorkspace.SetProjectRenderFps(0) &&
                  !renderWorkspace.SetProjectRenderFps(241) &&
                  !renderWorkspace.SetProjectRenderEndFrame(0) &&
                  !renderWorkspace.SetProjectRenderEndFrame(100001) &&
                  renderWorkspace.ProjectRenderFps() == 60 &&
                  renderWorkspace.ProjectRenderEndFrame() == 120,
              "render FPS (1-240) and render end frame (1-100000) are validated, saved and re-read");
        {
            std::ifstream metadataFile(renderProject / L"project.intro", std::ios::binary);
            nlohmann::json metadata;
            bool parsed = false;
            try {
                metadataFile >> metadata;
                parsed = metadata.is_object();
            } catch (...) {
            }
            check(parsed && metadata.value("renderFps", 0) == 60 &&
                      metadata.value("renderEndFrame", 0) == 120,
                  "render settings are stored as renderFps and renderEndFrame in project.intro");
        }
        {
            std::ofstream metadata(renderProject / L"project.intro",
                                   std::ios::binary | std::ios::trunc);
            metadata << "{\n  \"name\": \"render-defaults\",\n  \"renderFps\": 0,\n"
                        "  \"renderEndFrame\": 999999\n}\n";
        }
        check(renderWorkspace.ProjectRenderFps() == 1 &&
                  renderWorkspace.ProjectRenderEndFrame() == 100000,
              "out-of-range render settings in project.intro are clamped when read");
    }

    {
        Mp4Writer writer;
        std::string error;
        const std::filesystem::path mp4Path = workRoot / L"render-writer-test.mp4";
        constexpr uint32_t kVideoWidth = 128;
        constexpr uint32_t kVideoHeight = 96;
        std::vector<uint8_t> frame(kVideoWidth * kVideoHeight * 4);
        for (uint32_t y = 0; y < kVideoHeight; ++y) {
            for (uint32_t x = 0; x < kVideoWidth; ++x) {
                const size_t index = (static_cast<size_t>(y) * kVideoWidth + x) * 4;
                frame[index + 0] = static_cast<uint8_t>(x * 2);
                frame[index + 1] = static_cast<uint8_t>(y * 2);
                frame[index + 2] = 200;
                frame[index + 3] = 255;
            }
        }
        const bool opened = writer.Open(mp4Path, kVideoWidth, kVideoHeight, 10, &error);
        const bool wrote = opened && writer.WriteFrame(frame.data(), kVideoWidth, kVideoHeight,
                                                       &error) &&
                           writer.WriteFrame(frame.data(), kVideoWidth, kVideoHeight, &error);
        const bool closed = wrote && writer.Close(&error);
        std::ifstream mp4File(mp4Path, std::ios::binary);
        const std::vector<char> mp4Bytes((std::istreambuf_iterator<char>(mp4File)),
                                         std::istreambuf_iterator<char>());
        const std::string mp4Text(mp4Bytes.begin(), mp4Bytes.end());
        check(closed && writer.FrameCount() == 2 && writer.Width() == kVideoWidth &&
                  writer.Height() == kVideoHeight && writer.Fps() == 10 &&
                  mp4Text.find("ftyp") != std::string::npos &&
                  mp4Text.find("moov") != std::string::npos && mp4Bytes.size() > 1024,
              "Mp4Writer encodes RGBA frames into a finalized H.264 MP4 container");
        std::string errorBeforeOpen;
        Mp4Writer closedWriter;
        check(!closedWriter.WriteFrame(frame.data(), kVideoWidth, kVideoHeight,
                                       &errorBeforeOpen) &&
                  !errorBeforeOpen.empty(),
              "Mp4Writer rejects frames before Open");
        std::string oddError;
        Mp4Writer oddWriter;
        const std::filesystem::path oddPath = workRoot / L"render-writer-odd.mp4";
        const bool oddOpened = oddWriter.Open(oddPath, 127, 95, 24, &oddError);
        const bool oddWrote = oddOpened && oddWriter.WriteFrame(frame.data(), kVideoWidth,
                                                                kVideoHeight, &oddError);
        const bool oddClosed = oddWrote && oddWriter.Close(&oddError);
        check(oddOpened && oddClosed && oddWriter.Width() == 126 && oddWriter.Height() == 94,
              "Mp4Writer rounds odd video dimensions down to even sizes");
    }
