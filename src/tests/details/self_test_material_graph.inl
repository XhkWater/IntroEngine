// Material graph model, GPU preview/bake, pin validation, and persistence.
    // ------------------------------------------------------------------
    // Material node blueprint: graph model, GPU preview/bake, persistence,
    // and pointer/keyboard editing through the real workspace UI.
    // ------------------------------------------------------------------
    if (fontOk) {
        {
            material::Graph model;
            const int noiseId = material::AddNode(model, material::NodeType::Noise, 0.0f, 0.0f);
            const int mathId = material::AddNode(model, material::NodeType::Math, 240.0f, 0.0f);
            const int outputId = material::AddNode(model, material::NodeType::Output, 480.0f, 0.0f);
            const int extraId = material::AddNode(model, material::NodeType::Checker, 0.0f, 260.0f);
            const bool chain = material::Connect(model, noiseId, 0, mathId, 0) &&
                               material::Connect(model, mathId, 0, outputId, 1);
            std::string rejectReason;
            const bool cycleRejected = !material::CanConnect(model, mathId, 0, noiseId, 1, &rejectReason) &&
                                       rejectReason == "不能创建循环连接";
            const bool typeRejected = !material::CanConnect(model, extraId, 0, noiseId, 0, &rejectReason) &&
                                      rejectReason == "端口类型不匹配";
            const bool outputProtected = !material::DeleteNode(model, outputId) &&
                                         material::FindNode(model, outputId) != nullptr;
            material::PruneUnusedNodes(model);
            const bool pruned = material::FindNode(model, extraId) == nullptr &&
                                material::FindNode(model, noiseId) != nullptr;
            check(chain && cycleRejected && typeRejected && outputProtected && pruned,
                  "material graph validates port types, blocks cycles and protects Material Output");

            material::Graph roundTripSource = material::MakeDefaultGraph();
            const std::string serialized = material::SerializeGraph(roundTripSource);
            material::Graph roundTrip;
            const bool roundTripOk = material::DeserializeGraph(serialized, roundTrip) &&
                                     roundTrip.nodes.size() == roundTripSource.nodes.size() &&
                                     roundTrip.links.size() == roundTripSource.links.size();
            material::Graph invalidGraph;
            const bool invalidRejected = !material::DeserializeGraph("{\"nodes\":[],\"links\":[]}", invalidGraph) &&
                                         !material::DeserializeGraph("not json", invalidGraph);
            check(roundTripOk && invalidRejected,
                  "material graph JSON round-trips and rejects invalid documents");

            {
                material::Graph imageSource;
                const int imageNodeId =
                    material::AddNode(imageSource, material::NodeType::Image, 12.0f, 34.0f);
                const int outputNodeId =
                    material::AddNode(imageSource, material::NodeType::Output, 300.0f, 0.0f);
                material::GraphNode* imageNode = material::FindNode(imageSource, imageNodeId);
                bool imageModelOk = imageNode != nullptr && outputNodeId >= 0;
                if (imageNode) {
                    imageNode->imagePath = "Textures/面板 01.png";
                    imageNode->params[material::kSlotMode] = 3.0f;
                    imageNode->params[material::kSlotImageInterpolation] = 2.0f;
                    const auto& interpolationOptions =
                        material::EnumOptions(material::EnumKind::ImageInterpolation);
                    imageModelOk = imageModelOk &&
                                   std::string(material::NodeInfo(material::NodeType::Image).title) ==
                                       "图片纹理" &&
                                   material::NodeInfo(material::NodeType::Image).outputCount == 6 &&
                                   material::NodeInfo(material::NodeType::Image).inputs[0].kind ==
                                       material::PinKind::Vector &&
                                   material::NodeInfo(material::NodeType::Image).outputs[0].kind ==
                                       material::PinKind::Color &&
                                   material::NodeInfo(material::NodeType::Image).outputs[1].kind ==
                                       material::PinKind::Float &&
                                   material::NodeInfo(material::NodeType::Image).outputs[2].kind ==
                                       material::PinKind::Float &&
                                   material::NodeInfo(material::NodeType::Image).outputs[3].kind ==
                                       material::PinKind::Float &&
                                   material::NodeInfo(material::NodeType::Image).outputs[4].kind ==
                                       material::PinKind::Float &&
                                   material::NodeInfo(material::NodeType::Image).outputs[5].kind ==
                                       material::PinKind::Float &&
                                   std::string(material::NodeInfo(material::NodeType::Image)
                                                   .outputs[2].name) == "R" &&
                                   std::string(material::NodeInfo(material::NodeType::Image)
                                                   .outputs[3].name) == "G" &&
                                   std::string(material::NodeInfo(material::NodeType::Image)
                                                   .outputs[4].name) == "B" &&
                                   std::string(material::NodeInfo(material::NodeType::Image)
                                                   .outputs[5].name) == "Alpha" &&
                                   material::EnumOptionCount(material::EnumKind::ImageExtension) == 4 &&
                                   interpolationOptions.size() == 3 &&
                                   std::string(interpolationOptions[0]) == "线性" &&
                                   std::string(interpolationOptions[1]) == "三次型" &&
                                   std::string(interpolationOptions[2]) == "最近" &&
                                   material::DefaultNodeParams(material::NodeType::Image)
                                           [material::kSlotImageInterpolation] == 0.0f;
                }
                const std::string imageText = material::SerializeGraph(imageSource);
                material::Graph imageReloaded;
                bool imageRoundTrip =
                    material::DeserializeGraph(imageText, imageReloaded) &&
                    imageReloaded.nodes.size() == 2;
                if (imageRoundTrip) {
                    const material::GraphNode* reloadedImage =
                        material::FindNode(imageReloaded, imageNodeId);
                    imageRoundTrip = reloadedImage &&
                                     reloadedImage->imagePath == "Textures/面板 01.png" &&
                                     std::fabs(reloadedImage->params[material::kSlotMode] - 3.0f) <
                                         0.0001f &&
                                     std::fabs(reloadedImage->params
                                                   [material::kSlotImageInterpolation] - 2.0f) <
                                         0.0001f;
                }
                material::Graph oldFormat;
                const bool oldFormatAccepted =
                    material::DeserializeGraph(
                        "{\"version\":1,\"nodes\":[{\"id\":1,\"type\":11,\"x\":0,\"y\":0}],"
                        "\"links\":[]}",
                        oldFormat);
                check(imageModelOk && imageRoundTrip && oldFormatAccepted,
                      "Image Texture node serializes its path, tiling and 线性/三次型/最近 interpolation; older graphs still load");

                // R / G / B / Alpha are scalar (Float) outputs and must connect
                // to one-dimensional inputs such as Math A/B or Roughness.
                material::Graph channelGraph;
                const int channelImage =
                    material::AddNode(channelGraph, material::NodeType::Image, 0.0f, 0.0f);
                const int channelMath =
                    material::AddNode(channelGraph, material::NodeType::Math, 220.0f, 0.0f);
                const int channelSurface = material::AddNode(
                    channelGraph, material::NodeType::Principled, 440.0f, 0.0f);
                const int channelOutput =
                    material::AddNode(channelGraph, material::NodeType::Output, 660.0f, 0.0f);
                bool channelsConnect = channelImage > 0 && channelMath > 0 &&
                                       channelSurface > 0 && channelOutput > 0;
                channelsConnect =
                    channelsConnect &&
                    material::Connect(channelGraph, channelImage, 2, channelMath, 0) &&
                    material::Connect(channelGraph, channelImage, 3, channelMath, 1) &&
                    material::Connect(channelGraph, channelMath, 0, channelSurface, 1) &&
                    material::Connect(channelGraph, channelImage, 5, channelSurface, 2) &&
                    material::Connect(channelGraph, channelSurface, 0, channelOutput, 0);
                // A color pin still may not feed a scalar input directly.
                channelsConnect =
                    channelsConnect && !material::CanConnect(channelGraph, channelImage, 0,
                                                             channelMath, 0);
                check(channelsConnect && channelGraph.links.size() == 5,
                      "Image Texture R/G/B/Alpha scalar pins connect to one-dimensional inputs");
            }

            material::Graph rampGraph;
            const int rampNodeId = material::AddNode(rampGraph, material::NodeType::ColorRamp, 0.0f, 0.0f);
            material::GraphNode* rampNode = material::FindNode(rampGraph, rampNodeId);
            bool rampOk = rampNode && material::RampRemoveStop(rampGraph, rampNodeId, 1) &&
                          rampNode->params[material::kSlotRampStops] == 3.0f &&
                          material::RampAddStop(rampGraph, rampNodeId) &&
                          rampNode->params[material::kSlotRampStops] == 4.0f;
            if (rampOk) {
                material::RampMoveStop(*rampNode, 1, 0.99f);
                rampOk = rampNode->params[material::kSlotRampPosition0 + 1] <
                         rampNode->params[material::kSlotRampPosition0 + 2];
                const float firstPos = rampNode->params[material::kSlotRampPosition0];
                const float lastPos = rampNode->params[material::kSlotRampPosition0 + 3];
                const Vec3 low = material::RampSample(*rampNode, firstPos);
                const Vec3 high = material::RampSample(*rampNode, lastPos);
                rampOk = rampOk && std::fabs(low.x - 0.035f) < 0.01f &&
                         std::fabs(high.x - 0.98f) < 0.01f;
            }
            check(rampOk, "color ramp adds/removes stops, clamps positions and evaluates endpoints");
        }

        const std::filesystem::path materialRoot = workRoot / L"material-blueprint";
        std::filesystem::create_directories(materialRoot, ec);

        // ---- External image inputs: test assets, picker, GPU preview/bake. -----
        const std::filesystem::path imageRoot = workRoot / L"material-image";
        std::filesystem::create_directories(imageRoot / L"Textures", ec);
        auto writeTestPng = [&](const std::filesystem::path& path, uint32_t width, uint32_t height,
                                std::vector<uint8_t> rgba) -> bool {
            SceneTexturePtr texture =
                MakeSceneTextureFromRGBA("image-test", width, height, std::move(rgba));
            std::vector<uint8_t> png;
            std::string pngError;
            if (!texture || !EncodeSceneTexturePng(*texture, png, pngError) || png.empty()) {
                return false;
            }
            std::error_code fileEc;
            std::filesystem::create_directories(path.parent_path(), fileEc);
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            if (!out) {
                return false;
            }
            out.write(reinterpret_cast<const char*>(png.data()),
                      static_cast<std::streamsize>(png.size()));
            out.flush();
            return static_cast<bool>(out);
        };
        // Rows top-to-bottom: red/green on top, blue/white below.
        const bool quadrantPngOk = writeTestPng(
            imageRoot / L"Textures" / L"quadrants.png", 2, 2,
            {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255});
        const std::filesystem::path externalImagePath = workRoot / L"external_orange.png";
        const bool externalPngOk =
            writeTestPng(externalImagePath, 1, 1, {255, 128, 0, 255});
        const std::filesystem::path interpolationRampPath =
            imageRoot / L"Textures" / L"interpolation_ramp.png";
        const bool rampPngOk = writeTestPng(
            interpolationRampPath, 4, 1,
            {0, 0, 0, 255, 85, 85, 85, 255, 170, 170, 170, 255, 255, 255, 255, 255});
        check(quadrantPngOk && externalPngOk && rampPngOk,
              "image input test assets: 2x2 quadrant PNG, 4x1 interpolation ramp and orange PNG outside the project");
        {
            EditorWorkspace imageWs(fonts, imageRoot);
            imageWs.SetViewport(1280.0f, 800.0f, 1.0f);
            imageWs.SetTheme(MakeTheme(true));
            const int imagePanel = imageWs.OpenPanel(PanelType::MaterialGraph);
            MaterialEditor* imageEditor =
                imagePanel >= 0 ? imageWs.MaterialPanel(imagePanel) : nullptr;
            check(imageEditor != nullptr, "material image test opens the blueprint panel");
            if (imageEditor) {
                imageEditor->ResetToDefaultForPreview();
                double imageTime = 80.0;
                auto imageRedraw = [&]() {
                    imageTime += 0.02;
                    UiInput idle;
                    idle.time = imageTime;
                    idle.mouseX = 0.0f;
                    idle.mouseY = 0.0f;
                    (void)imageWs.Update(idle);
                    DrawList draw;
                    imageWs.Draw(draw);
                };
                auto imageClick = [&](float x, float y) {
                    imageTime += 0.02;
                    UiInput down;
                    down.time = imageTime;
                    down.mouseX = x;
                    down.mouseY = y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    (void)imageWs.Update(down);
                    imageTime += 0.02;
                    UiInput up = down;
                    up.time = imageTime;
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                    (void)imageWs.Update(up);
                    imageRedraw();
                };
                imageRedraw();
                const Rect imageAddButton = imageEditor->ToolbarAddRect();
                imageClick(imageAddButton.center().x, imageAddButton.center().y);
                // Display order: TexCoord, Mapping, Noise, Voronoi, Wave, Checker,
                // Image Texture (index 6), ColorRamp, MixColor, Math, ...
                const float imageItemX = imageAddButton.x + 114.0f;
                const float imageItemY =
                    imageAddButton.bottom() + 6.0f + 6.0f + 29.0f * 6.0f + 14.5f;
                imageClick(imageItemX, imageItemY);
                const int imageNodeId = imageEditor->SelectedNodeId();
                const material::GraphNode* imageNode =
                    material::FindNode(imageEditor->GraphData(), imageNodeId);
                check(imageEditor->NodeCount() == 7 && imageNode &&
                          imageNode->type == material::NodeType::Image &&
                          imageNode->imagePath.empty() && imageEditor->ImageError().empty() &&
                          imageEditor->PreviewAvailable(),
                      "toolbar Add Node popup inserts and selects an unconnected 图片纹理 node");
                imageRedraw();
                const Rect chooseButton = imageEditor->InspectorImageChooseRect();
                check(chooseButton.w > 10.0f && chooseButton.h > 10.0f,
                      "Image Texture inspector exposes the 选择图片… button and empty thumbnail");
                if (chooseButton.w > 10.0f) {
                    int pickPanel = -1;
                    int pickNode = -1;
                    int pickRequests = 0;
                    std::string pickCurrent = "<unset>";
                    imageWs.onBrowseImageFile =
                        [&](int panelId, int nodeId, const std::string& current) {
                            pickPanel = panelId;
                            pickNode = nodeId;
                            pickCurrent = current;
                            ++pickRequests;
                        };
                    imageClick(chooseButton.center().x, chooseButton.center().y);
                    check(pickRequests == 1 && pickPanel == imagePanel &&
                              pickNode == imageNodeId && pickCurrent.empty() &&
                              !imageEditor->HasActiveInteraction(),
                          "clicking 选择图片… asks the host to open the independent project image window");
                    std::string pickError;
                    const bool missingRejected = !imageWs.SetMaterialImagePath(
                        imagePanel, imageNodeId, imageRoot / L"Textures" / L"missing.png",
                        &pickError) && !pickError.empty() &&
                        pickError.find("找不到图片文件") != std::string::npos;
                    imageRedraw();
                    imageNode = material::FindNode(imageEditor->GraphData(), imageNodeId);
                    check(missingRejected && imageNode && imageNode->imagePath.empty(),
                          "image selection rejects a missing file and reports the reason without changing the node");
                    pickError.clear();
                    const bool projectAccepted = imageWs.SetMaterialImagePath(
                        imagePanel, imageNodeId, imageRoot / L"Textures" / L"quadrants.png",
                        &pickError);
                    imageRedraw();
                    imageNode = material::FindNode(imageEditor->GraphData(), imageNodeId);
                    check(projectAccepted && imageNode && pickError.empty() &&
                              imageNode->imagePath == "Textures/quadrants.png" &&
                              imageEditor->GraphSaved() && imageEditor->ImageError().empty() &&
                              imageEditor->PreviewAvailable(),
                          "choosing a project image stores a project-relative path, autosaves and loads it");
                    pickError.clear();
                    const bool externalAccepted = imageWs.SetMaterialImagePath(
                        imagePanel, imageNodeId, externalImagePath, &pickError);
                    imageRedraw();
                    imageNode = material::FindNode(imageEditor->GraphData(), imageNodeId);
                    check(externalAccepted && imageNode && pickError.empty() &&
                              std::filesystem::path(imageNode->imagePath).is_absolute() &&
                              imageNode->imagePath == externalImagePath.generic_u8string() &&
                              imageEditor->GraphSaved(),
                          "a dropped external image outside the project is stored as an absolute path");
                    // Switch back to the in-project test card and wire it into the graph.
                    pickError.clear();
                    (void)imageWs.SetMaterialImagePath(
                        imagePanel, imageNodeId, imageRoot / L"Textures" / L"quadrants.png",
                        &pickError);
                    imageRedraw();
                    const Rect imageDropRect = imageEditor->InspectorImageDropRect();
                    check(imageDropRect.w > 10.0f && imageDropRect.h > chooseButton.h &&
                              imageDropRect.contains(chooseButton.center().x,
                                                     chooseButton.center().y),
                          "the Image Texture inspector exposes one drop target covering its thumbnail card and choose button");
                    const bool droppedExternalImage = imageWs.DropExternalFilesAt(
                        imageDropRect.center().x, imageDropRect.center().y, {externalImagePath});
                    imageRedraw();
                    imageNode = material::FindNode(imageEditor->GraphData(), imageNodeId);
                    check(droppedExternalImage && imageNode &&
                              imageNode->imagePath == externalImagePath.generic_u8string() &&
                              imageEditor->GraphSaved() && imageEditor->ImageError().empty() &&
                              imageEditor->PreviewAvailable(),
                          "dropping an external image from Windows Explorer on the Image Texture inspector applies it and stores an absolute path");
                    const std::filesystem::path notImageFile = workRoot / L"not_image.txt";
                    {
                        std::ofstream out(notImageFile, std::ios::binary | std::ios::trunc);
                        out << "not an image";
                    }
                    check(!imageWs.DropExternalFilesAt(imageDropRect.center().x,
                                                       imageDropRect.center().y,
                                                       {notImageFile}) &&
                              imageNode->imagePath == externalImagePath.generic_u8string() &&
                              imageEditor->ImageError().empty(),
                          "dropping a non-image file on the Image Texture inspector is ignored without changing the node");
                    const Rect refreshedChoose = imageEditor->InspectorImageChooseRect();
                    const bool droppedProjectImage = imageWs.DropExternalFilesAt(
                        refreshedChoose.center().x, refreshedChoose.center().y,
                        {imageRoot / L"Textures" / L"quadrants.png"});
                    imageRedraw();
                    imageNode = material::FindNode(imageEditor->GraphData(), imageNodeId);
                    check(droppedProjectImage && imageNode &&
                              imageNode->imagePath == "Textures/quadrants.png" &&
                              imageEditor->GraphSaved() && imageEditor->ImageError().empty() &&
                              imageEditor->PreviewAvailable(),
                          "dropping a project image on the 更换图片… button applies it and stores a project-relative path");
                    int imagePrincipledId = -1;
                    int imageOutputId = -1;
                    for (const material::GraphNode& node : imageEditor->GraphData().nodes) {
                        if (node.type == material::NodeType::Principled) imagePrincipledId = node.id;
                        if (node.type == material::NodeType::Output) imageOutputId = node.id;
                    }
                    bool imageWired = false;
                    if (imagePrincipledId >= 0 && imageOutputId >= 0) {
                        const Rect colorPin = imageEditor->PinRect(imageNodeId, true, 0);
                        const Rect baseColorPin =
                            imageEditor->PinRect(imagePrincipledId, false, 0);
                        imageTime += 0.02;
                        UiInput pinDown;
                        pinDown.time = imageTime;
                        pinDown.mouseX = colorPin.center().x;
                        pinDown.mouseY = colorPin.center().y;
                        pinDown.mouseDown = true;
                        pinDown.mousePressed = true;
                        (void)imageWs.Update(pinDown);
                        imageTime += 0.02;
                        UiInput pinMove = pinDown;
                        pinMove.time = imageTime;
                        pinMove.mousePressed = false;
                        pinMove.mouseX = baseColorPin.center().x;
                        pinMove.mouseY = baseColorPin.center().y;
                        (void)imageWs.Update(pinMove);
                        imageTime += 0.02;
                        UiInput pinUp = pinMove;
                        pinUp.time = imageTime;
                        pinUp.mouseDown = false;
                        pinUp.mouseReleased = true;
                        (void)imageWs.Update(pinUp);
                        imageWired = material::LinkAtInput(imageEditor->GraphData(),
                                                           imagePrincipledId, 0) >= 0;
                    }
                    imageRedraw();
                    check(imageWired && imageEditor->GraphSaved() &&
                              imageEditor->ImageError().empty() &&
                              imageEditor->PreviewAvailable() &&
                              imageEditor->PreviewPixelWidth() == 320,
                          "wiring Image Texture.Color into Principled.Base Color re-evaluates the GPU preview");

                    std::string savedImageText;
                    {
                        std::ifstream savedImageFile(imageEditor->MaterialFilePath(),
                                                     std::ios::binary);
                        std::ostringstream savedImageBuffer;
                        savedImageBuffer << savedImageFile.rdbuf();
                        savedImageText = savedImageBuffer.str();
                    }
                    material::Graph savedImageGraph;
                    const bool imagePersisted =
                        material::DeserializeGraph(savedImageText, savedImageGraph) &&
                        [&]() {
                            const material::GraphNode* saved =
                                material::FindNode(savedImageGraph, imageNodeId);
                            return saved && saved->type == material::NodeType::Image &&
                                   saved->imagePath == "Textures/quadrants.png";
                        }();
                    check(imagePersisted,
                          "the wired image path is written into the saved .imaterial");

                    // The realtime scene runtime resolves the project-relative image.
                    ClearSceneMaterialCache();
                    const SceneMaterialRuntimePtr imageRuntime = AcquireSceneMaterialRuntime(
                        imageRoot, "forge_copper.imaterial", SceneMaterialMode::Realtime);
                    bool quadrantRuntimeOk = imageRuntime && imageRuntime->valid &&
                                             imageRuntime->width() == 512 &&
                                             imageRuntime->baseColor;
                    if (quadrantRuntimeOk) {
                        const SceneTexture& base = *imageRuntime->baseColor;
                        const auto at = [&](uint32_t x, uint32_t y) {
                            if (x >= base.width || y >= base.height || base.rgba.size() < 4u) {
                                return Color{};
                            }
                            const size_t i = (static_cast<size_t>(y) * base.width + x) * 4u;
                            if (i + 3u >= base.rgba.size()) {
                                return Color{};
                            }
                            return Color{base.rgba[i], base.rgba[i + 1u], base.rgba[i + 2u],
                                         base.rgba[i + 3u]};
                        };
                        // Sample at the centres of the four tiled 2x2 texels.
                        const Color topLeft = at(128, 128);
                        const Color topRight = at(384, 128);
                        const Color bottomLeft = at(128, 384);
                        const Color bottomRight = at(384, 384);
                        quadrantRuntimeOk =
                            topLeft.r > 240 && topLeft.g < 15 && topLeft.b < 15 &&
                            topRight.g > 240 && topRight.r < 15 && topRight.b < 15 &&
                            bottomLeft.b > 240 && bottomLeft.r < 15 && bottomLeft.g < 15 &&
                            bottomRight.r > 240 && bottomRight.g > 240 && bottomRight.b > 240;
                    }
                    check(quadrantRuntimeOk,
                          "realtime scene material samples the external PNG (red/green/blue quadrants)");
                    // Baking through the editor uses the same decoded image.
                    imageEditor->SetBakeResolutionForPreview(256);
                    for (int map = 0; map < 6; ++map) {
                        imageEditor->SetBakeMapEnabledForPreview(map, map == 0);
                    }
                    std::string imageBakeError;
                    const bool imageBaked = imageEditor->RunBakeForPreview(&imageBakeError);
                    bool bakedImageColorsOk = false;
                    if (imageBaked) {
                        std::string loadError;
                        const SceneTexturePtr bakedImage = LoadSceneTextureFile(
                            SceneMaterialBakedMapPath(imageRoot, "forge_copper.imaterial", 0),
                            loadError);
                        if (bakedImage && bakedImage->Valid() && bakedImage->width == 256) {
                            const auto at = [&](int x, int y) {
                                const size_t i = (static_cast<size_t>(y) * bakedImage->width + x) * 4u;
                                return Color{bakedImage->rgba[i], bakedImage->rgba[i + 1u],
                                             bakedImage->rgba[i + 2u], bakedImage->rgba[i + 3u]};
                            };
                            const Color tl = at(64, 64);
                            const Color tr = at(192, 64);
                            const Color bl = at(64, 192);
                            const Color br = at(192, 192);
                            bakedImageColorsOk =
                                tl.r > 240 && tl.g < 15 && tl.b < 15 &&
                                tr.g > 240 && tr.r < 15 && tr.b < 15 &&
                                bl.b > 240 && bl.r < 15 && bl.g < 15 &&
                                br.r > 240 && br.g > 240 && br.b > 240;
                        }
                    }
                    check(imageBaked && bakedImageColorsOk,
                          "editor bake exports the image-driven Base Color map through the GPU (quadrants preserved)");

                    // Editing the referenced PNG on disk refreshes the editor and
                    // invalidates the cached realtime material runtime.
                    const std::filesystem::path quadrantPath =
                        imageRoot / L"Textures" / L"quadrants.png";
                    std::error_code timeEc;
                    const auto originalWriteTime =
                        std::filesystem::last_write_time(quadrantPath, timeEc);
                    const int revisionBeforeFileEdit = imageEditor->MaterialRevision();
                    // Top-left turns yellow; the remaining texels change too.
                    writeTestPng(quadrantPath, 2, 2,
                                 {255, 255, 0, 255, 0, 0, 0, 255, 255, 0, 255, 255, 0, 255, 255,
                                  255});
                    std::error_code touchEc;
                    if (!timeEc) {
                        std::filesystem::last_write_time(quadrantPath, originalWriteTime + std::chrono::seconds(5),
                                                         touchEc);
                    }
                    imageRedraw();
                    const SceneMaterialRuntimePtr editedImageRuntime = AcquireSceneMaterialRuntime(
                        imageRoot, "forge_copper.imaterial", SceneMaterialMode::Realtime);
                    bool editedImageColorOk = editedImageRuntime && editedImageRuntime->valid &&
                                              editedImageRuntime->baseColor &&
                                              editedImageRuntime->baseColor->rgba.size() >= 4u;
                    if (editedImageColorOk) {
                        const auto& edited = editedImageRuntime->baseColor->rgba;
                        const size_t i =
                            (static_cast<size_t>(128) * editedImageRuntime->baseColor->width + 128) * 4u;
                        editedImageColorOk = edited.size() > i + 3u && edited[i] > 240 &&
                                             edited[i + 1u] > 240 && edited[i + 2u] < 15;
                    }
                    check(imageEditor->MaterialRevision() > revisionBeforeFileEdit &&
                              imageEditor->ImageError().empty() &&
                              imageEditor->PreviewAvailable() &&
                              editedImageRuntime != imageRuntime && editedImageColorOk,
                          "editing the referenced external PNG refreshes the blueprint preview and invalidates the realtime material cache");
                    // Restore the original test card for the remaining GPU tests.
                    writeTestPng(quadrantPath, 2, 2,
                                 {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255});
                    if (!timeEc) {
                        std::error_code restoreEc;
                        std::filesystem::last_write_time(quadrantPath, originalWriteTime, restoreEc);
                    }
                    ClearSceneMaterialCache();
                }
            }
        }
