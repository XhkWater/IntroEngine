// Audio playback and window control script APIs (IE::Audio / IE::Window).
// Included from preview.cpp after self_test_physics.inl.
    {
        check(IE::kScriptApiVersion == 13,
              "script API version 13 exposes audio, window control, application quit, scene switching and networking");

        const std::filesystem::path awProject = outputDir / L"audio-window-e2e";
        std::error_code awEc;
        std::filesystem::remove_all(awProject, awEc);
        std::filesystem::create_directories(awProject / L"Assets" / L"Audio", awEc);
        std::filesystem::create_directories(awProject / L"Assets" / L"Scripts", awEc);
        std::filesystem::create_directories(awProject / L"Assets" / L"Scenes", awEc);
        {
            std::ofstream metadata(awProject / L"project.intro",
                                   std::ios::binary | std::ios::trunc);
            metadata << "{\n  \"defaultScene\": \"Assets/Scenes/Main.iscene\"\n}\n";
        }
        {
            // A valid, quiet 0.1 s 8 kHz mono 8-bit PCM WAV clip. Hidden player
            // runs never open an audio device, so this only provides the
            // duration and file header for the deterministic state machine.
            const uint32_t sampleRate = 8000;
            const uint32_t dataSize = 800;
            const uint32_t riffSize = 36 + dataSize;
            const uint32_t fmtSize = 16;
            const uint16_t format = 1;
            const uint16_t channels = 1;
            const uint16_t blockAlign = 1;
            const uint16_t bitsPerSample = 8;
            std::ofstream wav(awProject / L"Assets" / L"Audio" / L"beep.wav",
                              std::ios::binary | std::ios::trunc);
            wav.write("RIFF", 4);
            wav.write(reinterpret_cast<const char*>(&riffSize), 4);
            wav.write("WAVE", 4);
            wav.write("fmt ", 4);
            wav.write(reinterpret_cast<const char*>(&fmtSize), 4);
            wav.write(reinterpret_cast<const char*>(&format), 2);
            wav.write(reinterpret_cast<const char*>(&channels), 2);
            wav.write(reinterpret_cast<const char*>(&sampleRate), 4);
            wav.write(reinterpret_cast<const char*>(&sampleRate), 4);
            wav.write(reinterpret_cast<const char*>(&blockAlign), 2);
            wav.write(reinterpret_cast<const char*>(&bitsPerSample), 2);
            wav.write("data", 4);
            wav.write(reinterpret_cast<const char*>(&dataSize), 4);
            const std::vector<char> silence(dataSize, 0);
            wav.write(silence.data(), static_cast<std::streamsize>(silence.size()));
        }
        const char* awProbeSource = R"AW(
class AudioWindowProbe : public IE::Component {
public:
    int frames = 0;
    static std::string Bit(bool value) { return value ? "1" : "0"; }
    void Start() {
        IE::Debug::Info("AW_VERSION " + std::to_string(IE::kScriptApiVersion));

        int initWidth = 0;
        int initHeight = 0;
        const bool initSize = IE::Window::TryGetSize(initWidth, initHeight);
        const IE::Vector2 initPosition = IE::Window::GetPosition();
        const bool initState = initSize && initWidth > 0 && initHeight > 0 &&
                               !IE::Window::IsFullscreen() && IE::Window::IsWindowed() &&
                               IE::Window::IsDecorated() &&
                               IE::Window::IsTitleBarVisible() &&
                               !IE::Window::GetTitle().empty();
        IE::Debug::Info(std::string("AW_WIN_INIT ") + (initState ? "ok" : "bad") + " " +
                        Bit(initPosition.x == initPosition.x) + Bit(initPosition.y == initPosition.y));

        const bool sizeSet = IE::Window::SetSize(640, 480);
        const bool positionSet = IE::Window::SetPosition(42, 77);
        const bool titleSet = IE::Window::SetTitle("Audio Window Title");
        const bool barHidden = IE::Window::SetTitleBarVisible(false);
        const IE::Vector2 size = IE::Window::GetSize();
        const IE::Vector2 position = IE::Window::GetPosition();
        const bool editState = sizeSet && positionSet && titleSet && barHidden &&
                               IE::Window::GetWidth() == 640 && IE::Window::GetHeight() == 480 &&
                               size.x == 640.0f && size.y == 480.0f && position.x == 42.0f &&
                               position.y == 77.0f && IE::Window::GetTitle() == "Audio Window Title" &&
                               !IE::Window::IsDecorated() && !IE::Window::IsTitleBarVisible();
        IE::Debug::Info(std::string("AW_WIN_EDIT ") + (editState ? "ok" : "bad") + " " +
                        std::to_string(IE::Window::GetWidth()) + " " +
                        std::to_string(IE::Window::GetHeight()) + " " +
                        std::to_string(static_cast<int>(position.x)) + " " +
                        std::to_string(static_cast<int>(position.y)) + " " +
                        IE::Window::GetTitle() + " " +
                        Bit(IE::Window::IsDecorated()));

        const bool fullscreenSet = IE::Window::SetFullscreen(true);
        const IE::Vector2 fullscreenSize = IE::Window::GetSize();
        const bool fullscreenState = fullscreenSet && IE::Window::IsFullscreen() &&
                                     !IE::Window::IsWindowed() && fullscreenSize.x >= 640.0f &&
                                     fullscreenSize.y >= 480.0f;
        IE::Debug::Info(std::string("AW_WIN_FULL ") + (fullscreenState ? "ok" : "bad") + " " +
                        std::to_string(static_cast<int>(fullscreenSize.x)) + " " +
                        std::to_string(static_cast<int>(fullscreenSize.y)));

        const bool windowedSet = IE::Window::SetFullscreen(false);
        const IE::Vector2 restoredSize = IE::Window::GetSize();
        const IE::Vector2 restoredPosition = IE::Window::GetPosition();
        const bool restoredState = windowedSet && !IE::Window::IsFullscreen() &&
                                   restoredSize.x == 640.0f && restoredSize.y == 480.0f &&
                                   restoredPosition.x == 42.0f && restoredPosition.y == 77.0f &&
                                   IE::Window::GetTitle() == "Audio Window Title";
        const bool decoratedAgain = IE::Window::SetDecorated(true);
        const bool toggleState = decoratedAgain && IE::Window::IsTitleBarVisible() &&
                                 IE::Window::ToggleFullscreen() && IE::Window::IsFullscreen() &&
                                 IE::Window::SetFullscreen(false) && IE::Window::IsWindowed();
        IE::Debug::Info(std::string("AW_WIN_RESTORE ") + (restoredState ? "ok" : "bad") + " " +
                        (toggleState ? "ok" : "bad") + " " +
                        std::to_string(static_cast<int>(restoredSize.x)) + " " +
                        std::to_string(static_cast<int>(restoredSize.y)) + " " +
                        std::to_string(static_cast<int>(restoredPosition.x)) + " " +
                        std::to_string(static_cast<int>(restoredPosition.y)) + " " +
                        Bit(IE::Window::IsTitleBarVisible()));

        const bool missingRejected = !IE::Audio::Play("Assets/Audio/missing.wav");
        const bool played = IE::Audio::Play("Assets/Audio/beep.wav", false, 0.35f);
        const bool audioStart = missingRejected && played && IE::Audio::IsPlaying() &&
                                !IE::Audio::IsPaused() &&
                                std::fabs(IE::Audio::GetVolume() - 0.35f) < 0.001f &&
                                IE::Audio::GetDuration() > 0.09f &&
                                IE::Audio::GetDuration() < 0.11f;
        IE::Debug::Info(std::string("AW_AUDIO_START ") + (audioStart ? "ok" : "bad"));

        const bool paused = IE::Audio::Pause();
        const bool pauseState = paused && IE::Audio::IsPaused() && !IE::Audio::IsPlaying() &&
                                !IE::Audio::Pause();
        IE::Debug::Info(std::string("AW_AUDIO_PAUSE ") + (pauseState ? "ok" : "bad"));

        const bool resumed = IE::Audio::Resume();
        const bool resumeState = resumed && IE::Audio::IsPlaying() && !IE::Audio::IsPaused() &&
                                 !IE::Audio::Resume();
        IE::Debug::Info(std::string("AW_AUDIO_RESUME ") + (resumeState ? "ok" : "bad"));

        const bool volumeSet = IE::Audio::SetVolume(0.5f);
        const bool seekSet = IE::Audio::SetPosition(0.05f);
        const bool stateOk = volumeSet && seekSet &&
                             std::fabs(IE::Audio::GetVolume() - 0.5f) < 0.001f &&
                             std::fabs(IE::Audio::GetPosition() - 0.05f) < 0.01f &&
                             !IE::Audio::SetVolume(std::sqrt(-1.0f));
        IE::Debug::Info(std::string("AW_AUDIO_STATE ") + (stateOk ? "ok" : "bad") + " " +
                        std::to_string(IE::Audio::GetVolume()) + " " +
                        std::to_string(IE::Audio::GetPosition()));

        IE::Audio::Stop();
        IE::Debug::Info(std::string("AW_AUDIO_STOP ") +
                        (!IE::Audio::IsPlaying() && !IE::Audio::IsPaused() &&
                         IE::Audio::GetDuration() == 0.0f ? "ok" : "bad"));

        const bool looped = IE::Audio::Play("Assets/Audio/beep.wav", true, 0.25f);
        IE::Debug::Info(std::string("AW_AUDIO_LOOP ") +
                        (looped && IE::Audio::IsPlaying() &&
                         std::fabs(IE::Audio::GetVolume() - 0.25f) < 0.001f ? "ok" : "bad"));

        const bool oneShot = IE::Audio::Play("Assets/Audio/beep.wav", 0.4f);
        IE::Debug::Info(std::string("AW_AUDIO_ONESHOT ") +
                        (oneShot && IE::Audio::IsPlaying() &&
                         std::fabs(IE::Audio::GetVolume() - 0.4f) < 0.001f ? "ok" : "bad"));
    }
    void Update() {
        frames++;
        if (frames == 15) {
            IE::Debug::Info(std::string("AW_AUDIO_END ") +
                            (IE::Audio::IsPlaying() ? "playing" : "stopped") + " " +
                            std::to_string(IE::Audio::GetPosition()));
            IE::Audio::Stop();
            const bool quitRequested = IE::Application::Quit();
            IE::Debug::Info(std::string("AW_QUIT ") + (quitRequested ? "ok" : "bad"));
        }
    }
};
)AW";
        {
            std::ofstream script(awProject / L"Assets" / L"Scripts" / L"AudioWindowProbe.cpp",
                                 std::ios::binary | std::ios::trunc);
            script << awProbeSource;
        }
        SceneDocument awDoc;
        const int awRoot = awDoc.RootCollection();
        const int awProbe = awDoc.AddEmptyObject(awRoot);
        awDoc.FindObject(awProbe)->name = "AudioWindowProbe";
        {
            SceneScriptInstance instance;
            instance.path = "Assets/Scripts/AudioWindowProbe.cpp";
            instance.className = "AudioWindowProbe";
            awDoc.FindObject(awProbe)->scripts.push_back(instance);
        }
        awDoc.AddCameraObject(awRoot);
        const bool awSaved =
            awDoc.SaveToFile(awProject / L"Assets" / L"Scenes" / L"Main.iscene");
        const ScriptBuildResult awBuild = CompileProjectScripts(awProject, awDoc);
        const int awExit = awBuild.success
                               ? RunPlayer(awProject, true, 16, std::filesystem::path(), false)
                               : -1;
        std::ifstream awLog(awProject / L".intro_build" / L"run.log", std::ios::binary);
        const std::string awLogText((std::istreambuf_iterator<char>(awLog)),
                                    std::istreambuf_iterator<char>());
        const auto hasAwLog = [&](const char* text) {
            return awLogText.find(text) != std::string::npos;
        };
        check(awSaved && awBuild.success && awExit == 0,
              "the audio/window end-to-end project compiles its script and exits the hidden player cleanly");
        check(hasAwLog("AW_VERSION 13") && hasAwLog("AW_WIN_INIT ok"),
              "Window reports initial size, position, title, title bar and fullscreen state");
        check(hasAwLog("AW_WIN_EDIT ok 640 480 42 77 Audio Window Title 0"),
              "Window can resize, move, retitle and hide its title bar");
        check(hasAwLog("AW_WIN_FULL ok") && hasAwLog("AW_WIN_RESTORE ok ok 640 480 42 77 1"),
              "Window fullscreen toggles and restores the saved windowed size, position and title");
        check(hasAwLog("AW_AUDIO_START ok") && hasAwLog("AW_AUDIO_PAUSE ok") &&
                  hasAwLog("AW_AUDIO_RESUME ok"),
              "Audio plays relative project files, rejects missing paths, and supports pause/resume");
        check(hasAwLog("AW_AUDIO_STATE ok") && hasAwLog("AW_AUDIO_STOP ok") &&
                  hasAwLog("AW_AUDIO_LOOP ok") && hasAwLog("AW_AUDIO_ONESHOT ok"),
              "Audio volume, seeking, stop, looping and one-shot playback work without making sound in hidden runs");
        check(hasAwLog("AW_AUDIO_END stopped 0.100000"),
              "a non-looping hidden sound follows its WAV duration and stops at the end");
        check(hasAwLog("AW_QUIT ok") && hasAwLog("运行窗口已关闭（15 帧）"),
              "Application::Quit ends the running game cleanly after the requesting frame");
    }
