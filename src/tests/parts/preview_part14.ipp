        // Add a Math node from the toolbar popup, then delete it with the keyboard.
        const Rect addButton = editor->ToolbarAddRect();
        materialClick(addButton.center().x, addButton.center().y);
        const float mathItemX = addButton.x + 114.0f;
        const float mathItemY = addButton.bottom() + 6.0f + 6.0f + 29.0f * 9.0f + 14.5f;
        materialClick(mathItemX, mathItemY);
        bool addedMath = false;
        for (const material::GraphNode& node : editor->GraphData().nodes) {
            if (node.type == material::NodeType::Math) addedMath = true;
        }
        check(editor->NodeCount() == 7 && addedMath && editor->SelectedNodeId() >= 0 &&
                  material::FindNode(editor->GraphData(), editor->SelectedNodeId())->type == material::NodeType::Math,
              "toolbar Add Node popup inserts and selects a new Math node");
        redrawMaterial();
        matTime += 0.02;
        UiInput deleteKey;
        deleteKey.time = matTime;
        deleteKey.mouseX = editor->CanvasRect().center().x;
        deleteKey.mouseY = editor->CanvasRect().center().y;
        deleteKey.keys = {GLFW_KEY_DELETE};
        (void)materialWs.Update(deleteKey);
        check(editor->NodeCount() == 6 && editor->SelectedNodeId() < 0,
              "Delete removes the selected material node and autosaves");

        // Bake through the actual Bake tab controls at 256 px, with all six maps.
        redrawMaterial();
        materialClick(editor->TabBakeRect().center().x, editor->TabBakeRect().center().y);
        redrawMaterial();
        const Rect res256 = editor->BakeResolutionRect(256);
        materialClick(res256.center().x, res256.center().y);
        materialClick(editor->BakeMapRect(4).center().x, editor->BakeMapRect(4).center().y);
        materialClick(editor->BakeMapRect(5).center().x, editor->BakeMapRect(5).center().y);
        redrawMaterial();
        const Rect bakeButtonRect = editor->BakeStartRect();
        materialClick(bakeButtonRect.center().x, bakeButtonRect.center().y);
        int bakeFrames = 0;
        while (editor->BakeActive() && bakeFrames < 24) {
            redrawMaterial();
            ++bakeFrames;
        }
        const std::vector<std::string>& bakedFiles = editor->BakeFiles();
        bool bakedFilesOk = editor->BakeHasResult() && !editor->BakeHasError() &&
                            bakedFiles.size() == 6 && !editor->BakeMessage().empty();
        for (const std::string& file : bakedFiles) {
            const std::filesystem::path path = platform::PathFromUtf8(file);
            std::error_code fileEc;
            const auto bytes = std::filesystem::file_size(path, fileEc);
            unsigned char signature[8]{};
            std::ifstream in(path, std::ios::binary);
            in.read(reinterpret_cast<char*>(signature), 8);
            const bool signatureOk = in && signature[0] == 0x89 && signature[1] == 'P' &&
                                     signature[2] == 'N' && signature[3] == 'G' &&
                                     signature[4] == 0x0D && signature[5] == 0x0A &&
                                     signature[6] == 0x1A && signature[7] == 0x0A;
            bakedFilesOk = bakedFilesOk && !fileEc && bytes > 100 && signatureOk;
        }
        check(bakedFilesOk, "Bake tab writes all six 256 px PNG maps on the GPU (" +
                                editor->BakeMessage() + ")");
        const Rect progressRect = editor->TabBakeRect();
        (void)progressRect;
        editor->SetRightTabForPreview(0);

        // Layout persistence and disk reload.
        (void)materialWs.Update(matIdle);
        const std::string materialLayout = materialWs.SerializeLayout();
        EditorWorkspace materialReloaded(fonts, materialRoot);
        materialReloaded.SetViewport(1280.0f, 800.0f, 1.0f);
        materialReloaded.SetTheme(MakeTheme(true));
        const bool layoutOk = materialReloaded.RestoreLayout(materialLayout);
        MaterialEditor* reloadedEditor =
            layoutOk ? materialReloaded.MaterialPanel(materialReloaded.PanelIdAt(0)) : nullptr;
        bool reloadedValues = false;
        if (reloadedEditor) {
            UiInput reloadIdle;
            reloadIdle.time = 50.0;
            (void)materialReloaded.Update(reloadIdle);
            DrawList reloadDraw;
            materialReloaded.Draw(reloadDraw);
            const material::GraphNode* loadNoise =
                material::FindNode(reloadedEditor->GraphData(), noiseId);
            const material::GraphNode* loadBump =
                material::FindNode(reloadedEditor->GraphData(), bumpId);
            reloadedValues = reloadedEditor->LinkCount() == 7 && loadNoise && loadBump &&
                             std::fabs(loadNoise->params[material::kSlotInput0] - 5.5f) < 0.0001f &&
                             std::fabs(loadBump->x - movedBumpX) < 0.05f &&
                             reloadedEditor->PreviewAvailable();
        }
        check(layoutOk && reloadedEditor && reloadedValues,
              "material blueprint, moved node layout and edits reload from disk and workspace layout JSON");

        // Direct GPU compute validation: preview, bake channels, normal map.
        {
            material::Graph gpuGraph = material::MakeDefaultGraph();
            int gNoise = -1;
            int gRamp = -1;
            int gOutput = -1;
            int gSurface = -1;
            for (const material::GraphNode& node : gpuGraph.nodes) {
                if (node.type == material::NodeType::Noise) gNoise = node.id;
                if (node.type == material::NodeType::ColorRamp) gRamp = node.id;
                if (node.type == material::NodeType::Output) gOutput = node.id;
                if (node.type == material::NodeType::Principled) gSurface = node.id;
            }
            (void)gRamp;
            material::Connect(gpuGraph, gNoise, 0, gOutput, 1);
            std::vector<MaterialGpuNode> nodes;
            std::vector<MaterialGpuLink> links;
            int surfaceNode = -1;
            int bumpNode = -1;
            const bool packed = BuildMaterialGpuGraph(gpuGraph, nodes, links, surfaceNode, bumpNode);
            check(packed && surfaceNode >= 0 && bumpNode >= 0 && nodes.size() == 6 &&
                      links.size() == 7,
                  "material graph packs into topologically sorted GPU buffers with Bump normal");
            std::string evalError;
            std::vector<Color> color96;
            const bool baseOk = EvaluateMaterialGpu(nodes, links, 96, 96,
                                                     MaterialComputeMode::BaseColor, surfaceNode,
                                                     bumpNode, color96, &evalError);
            std::set<uint32_t> baseColors;
            std::vector<Color> color96b;
            const bool baseAgain = EvaluateMaterialGpu(nodes, links, 96, 96,
                                                        MaterialComputeMode::BaseColor, surfaceNode,
                                                        bumpNode, color96b, &evalError);
            for (const Color& p : color96) {
                baseColors.insert(static_cast<uint32_t>(p.r >> 3) << 16 |
                                  static_cast<uint32_t>(p.g >> 3) << 8 | (p.b >> 3));
            }
            const bool deterministicPixels =
                color96.size() == color96b.size() &&
                std::equal(color96.begin(), color96.end(), color96b.begin(),
                           [](const Color& a, const Color& b) {
                               return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
                           });
            check(baseOk && baseAgain && color96.size() == 96u * 96u && deterministicPixels &&
                      baseColors.size() > 40,
                  "GPU Base Color bake produces deterministic procedural copper patina pixels");

            auto evaluateConstant = [&](MaterialComputeMode mode, int& redMean) -> bool {
                std::vector<Color> pixels;
                if (!EvaluateMaterialGpu(nodes, links, 16, 16, mode, surfaceNode, bumpNode, pixels,
                                         &evalError) ||
                    pixels.size() != 256) {
                    return false;
                }
                long sum = 0;
                for (const Color& p : pixels) {
                    if (p.r != p.g || p.g != p.b || p.a != 255) return false;
                    sum += p.r;
                }
                redMean = static_cast<int>(std::lround(static_cast<double>(sum) / 256.0));
                return true;
            };
            int roughnessMean = -1;
            int metallicMean = -1;
            const bool roughnessOk =
                evaluateConstant(MaterialComputeMode::Roughness, roughnessMean) &&
                std::abs(roughnessMean - 92) <= 2;
            const bool metallicOk =
                evaluateConstant(MaterialComputeMode::Metallic, metallicMean) &&
                std::abs(metallicMean - 112) <= 2;
            check(roughnessOk && metallicOk,
                  "GPU Roughness/Metallic bakes encode Principled values as grayscale (r=" +
                      std::to_string(roughnessMean) + ", m=" + std::to_string(metallicMean) + ")");

            std::vector<Color> normalPixels;
            const bool normalOkCall = EvaluateMaterialGpu(nodes, links, 64, 64,
                                                          MaterialComputeMode::Normal, surfaceNode,
                                                          bumpNode, normalPixels, &evalError);
            std::set<uint32_t> normalColors;
            int maxNormalDelta = 0;
            bool alphaOk = normalPixels.size() == 64u * 64u;
            for (const Color& p : normalPixels) {
                alphaOk = alphaOk && p.a == 255;
                maxNormalDelta = std::max(maxNormalDelta, std::abs(static_cast<int>(p.r) - 128));
                maxNormalDelta = std::max(maxNormalDelta, std::abs(static_cast<int>(p.g) - 128));
                normalColors.insert(static_cast<uint32_t>(p.r >> 2) << 16 |
                                    static_cast<uint32_t>(p.g >> 2) << 8 | (p.b >> 2));
            }
            check(normalOkCall && alphaOk && normalColors.size() > 40 && maxNormalDelta > 12,
                  "GPU Normal bake derives a tangent-space normal map from Bump heights");

            std::vector<Color> heightPixels;
            const bool heightOk = EvaluateMaterialGpu(nodes, links, 64, 64,
                                                      MaterialComputeMode::Height, surfaceNode,
                                                      bumpNode, heightPixels, &evalError);
            std::set<uint32_t> heightShades;
            bool grayscale = heightPixels.size() == 64u * 64u;
            for (const Color& p : heightPixels) {
                grayscale = grayscale && p.r == p.g && p.g == p.b;
                heightShades.insert(p.r >> 2);
            }
            check(heightOk && grayscale && heightShades.size() > 12,
                  "GPU Height bake follows the Noise.Fac link into Material Output.Height");

            material::Graph emissionGraph = gpuGraph;
            if (material::GraphNode* surf = material::FindNode(emissionGraph, gSurface)) {
                surf->params[material::kSlotColorB] = 1.0f;
                surf->params[material::kSlotColorB + 1] = 0.5f;
                surf->params[material::kSlotColorB + 2] = 0.25f;
                surf->params[material::kSlotInput2] = 1.0f;
            }
            std::vector<MaterialGpuNode> emissionNodes;
            std::vector<MaterialGpuLink> emissionLinks;
            std::vector<Color> emissionPixels;
            int eSurface = -1;
            int eBump = -1;
            const bool emissionPacked = BuildMaterialGpuGraph(emissionGraph, emissionNodes,
                                                               emissionLinks, eSurface, eBump);
            const bool emissionOk =
                emissionPacked &&
                EvaluateMaterialGpu(emissionNodes, emissionLinks, 16, 16,
                                    MaterialComputeMode::Emission, eSurface, eBump, emissionPixels,
                                    &evalError) &&
                !emissionPixels.empty() && emissionPixels.front().r >= 250 &&
                std::abs(static_cast<int>(emissionPixels.front().g) - 128) <= 2 &&
                std::abs(static_cast<int>(emissionPixels.front().b) - 64) <= 2;
            check(emissionOk, "GPU Emission bake multiplies emission colour by strength");

            // A compact graph that touches every node type in the library.
            material::Graph fullLibrary;
            const int t = material::AddNode(fullLibrary, material::NodeType::TexCoord, 0.0f, 0.0f);
            const int mapping = material::AddNode(fullLibrary, material::NodeType::Mapping, 0.0f, 0.0f);
            const int noise = material::AddNode(fullLibrary, material::NodeType::Noise, 0.0f, 0.0f);
            const int voronoi = material::AddNode(fullLibrary, material::NodeType::Voronoi, 0.0f, 0.0f);
            const int wave = material::AddNode(fullLibrary, material::NodeType::Wave, 0.0f, 0.0f);
            const int checker = material::AddNode(fullLibrary, material::NodeType::Checker, 0.0f, 0.0f);
            const int mixNode = material::AddNode(fullLibrary, material::NodeType::MixColor, 0.0f, 0.0f);
            const int mathNode = material::AddNode(fullLibrary, material::NodeType::Math, 0.0f, 0.0f);
            const int rampNode = material::AddNode(fullLibrary, material::NodeType::ColorRamp, 0.0f, 0.0f);
            const int bump = material::AddNode(fullLibrary, material::NodeType::Bump, 0.0f, 0.0f);
            const int surface = material::AddNode(fullLibrary, material::NodeType::Principled, 0.0f, 0.0f);
            const int out = material::AddNode(fullLibrary, material::NodeType::Output, 0.0f, 0.0f);
            const int imageTexture =
                material::AddNode(fullLibrary, material::NodeType::Image, 0.0f, 0.0f);
            material::FindNode(fullLibrary, imageTexture)->imagePath = "Textures/quadrants.png";
            material::FindNode(fullLibrary, mathNode)->params[material::kSlotMode] = 2.0f;
            material::FindNode(fullLibrary, mixNode)->params[material::kSlotMode] = 4.0f;
            material::FindNode(fullLibrary, rampNode)->params[material::kSlotRampMode] = 1.0f;
            material::FindNode(fullLibrary, wave)->params[material::kSlotMode] = 1.0f;
            const bool allConnected =
                material::Connect(fullLibrary, t, 0, mapping, 0) &&
                material::Connect(fullLibrary, mapping, 0, noise, 0) &&
                material::Connect(fullLibrary, mapping, 0, voronoi, 0) &&
                material::Connect(fullLibrary, mapping, 0, wave, 0) &&
                material::Connect(fullLibrary, mapping, 0, checker, 0) &&
                material::Connect(fullLibrary, noise, 0, mixNode, 0) &&
                material::Connect(fullLibrary, checker, 0, mixNode, 1) &&
                material::Connect(fullLibrary, imageTexture, 0, mixNode, 2) &&
                material::Connect(fullLibrary, noise, 0, rampNode, 0) &&
                material::Connect(fullLibrary, rampNode, 0, surface, 0) &&
                material::Connect(fullLibrary, mixNode, 0, surface, 3) &&
                material::Connect(fullLibrary, wave, 0, mathNode, 0) &&
                material::Connect(fullLibrary, voronoi, 0, mathNode, 1) &&
                material::Connect(fullLibrary, mathNode, 0, surface, 2) &&
                material::Connect(fullLibrary, checker, 1, bump, 0) &&
                material::Connect(fullLibrary, bump, 0, surface, 5) &&
                material::Connect(fullLibrary, surface, 0, out, 0);
            std::vector<MaterialGpuNode> libraryNodes;
            std::vector<MaterialGpuLink> libraryLinks;
            int librarySurface = -1;
            int libraryBump = -1;
            std::vector<MaterialGpuImage> libraryImages;
            std::string libraryImageError;
            const bool libraryPacked =
                BuildMaterialGpuGraph(fullLibrary, libraryNodes, libraryLinks, librarySurface,
                                      libraryBump, imageRoot, &libraryImages,
                                      &libraryImageError);
            std::vector<Color> libraryPreview;
            std::vector<Color> libraryColor;
            const bool libraryPreviewOk =
                allConnected && libraryPacked &&
                EvaluateMaterialGpu(libraryNodes, libraryLinks, 96, 64,
                                    MaterialComputeMode::Preview, librarySurface, libraryBump,
                                    libraryPreview, &evalError, &libraryImages);
            const bool libraryColorOk =
                libraryPreviewOk &&
                EvaluateMaterialGpu(libraryNodes, libraryLinks, 64, 64,
                                    MaterialComputeMode::BaseColor, librarySurface, libraryBump,
                                    libraryColor, &evalError, &libraryImages);
            std::set<uint32_t> libraryShades;
            for (const Color& px : libraryColor) {
                libraryShades.insert(static_cast<uint32_t>(px.r >> 3) << 16 |
                                     static_cast<uint32_t>(px.g >> 3) << 8 | (px.b >> 3));
            }
            check(allConnected && libraryPacked && libraryImageError.empty() &&
                      libraryImages.size() == 1 && libraryNodes.size() == 13 &&
                      libraryPreviewOk && libraryPreview.size() == 96u * 64u && libraryColorOk &&
                      libraryShades.size() > 20,
                  "all 13 material node types evaluate on GPU (Mapping, Voronoi, Wave, Checker, Image, Mix, Math, Ramp, Bump, Principled, Output)");

            // ---- Direct GPU validation of external image inputs -------------
            {
                material::Graph imageGraph;
                const int imageNode =
                    material::AddNode(imageGraph, material::NodeType::Image, 0.0f, 0.0f);
                const int imageSurface =
                    material::AddNode(imageGraph, material::NodeType::Principled, 240.0f, 0.0f);
                const int imageOutput =
                    material::AddNode(imageGraph, material::NodeType::Output, 480.0f, 0.0f);
                material::GraphNode* input = material::FindNode(imageGraph, imageNode);
                input->imagePath = "Textures/quadrants.png";
                input->params[material::kSlotMode] = 0.0f;
                const bool imageLinked =
                    material::Connect(imageGraph, imageNode, 0, imageSurface, 0) &&
                    material::Connect(imageGraph, imageNode, 1, imageOutput, 1) &&
                    material::Connect(imageGraph, imageSurface, 0, imageOutput, 0);
                std::vector<MaterialGpuNode> directNodes;
                std::vector<MaterialGpuLink> directLinks;
                std::vector<MaterialGpuImage> directImages;
                int directSurface = -1;
                int directBump = -1;
                std::string directError;
                const bool directPacked = BuildMaterialGpuGraph(
                    imageGraph, directNodes, directLinks, directSurface, directBump, imageRoot,
                    &directImages, &directError);
                std::vector<Color> directBase;
                const bool directEval =
                    directPacked && directError.empty() &&
                    EvaluateMaterialGpu(directNodes, directLinks, 2, 2,
                                        MaterialComputeMode::BaseColor, directSurface, directBump,
                                        directBase, &directError, &directImages);
                const auto exactColor = [](const Color& p, int r, int g, int b) {
                    return p.a == 255 && p.r == r && p.g == g && p.b == b;
                };
                const bool sampledExact =
                    directEval && directImages.size() == 1 && directImages[0].width == 2 &&
                    directImages[0].height == 2 && directBase.size() == 4 &&
                    exactColor(directBase[0], 255, 0, 0) &&
                    exactColor(directBase[1], 0, 255, 0) &&
                    exactColor(directBase[2], 0, 0, 255) &&
                    exactColor(directBase[3], 255, 255, 255);
                check(imageLinked && sampledExact,
                      "Image Texture samples an RGBA8 PNG on the GPU with texture-space V flipped to UV space (red/green/blue/white texels exact)");

                std::vector<Color> directHeight;
                const bool heightEval =
                    directPacked && directError.empty() &&
                    EvaluateMaterialGpu(directNodes, directLinks, 2, 2,
                                        MaterialComputeMode::Height, directSurface, directBump,
                                        directHeight, &directError, &directImages);
                const bool lumaOk =
                    heightEval && directHeight.size() == 4 &&
                    directHeight[0].r == directHeight[0].g && directHeight[0].g == directHeight[0].b &&
                    std::abs(static_cast<int>(directHeight[0].r) - 54) <= 1 &&
                    std::abs(static_cast<int>(directHeight[1].r) - 182) <= 1 &&
                    std::abs(static_cast<int>(directHeight[2].r) - 18) <= 1 &&
                    directHeight[3].r == 255;
                check(lumaOk,
                      "Image Texture.Factor (Rec.709 luminance) feeds Float pins and Material Output.Height");

                // R / G / B / Alpha scalar outputs must each carry their own
                // channel through the dense GPU output-slot table.
                bool scalarChannelsExact = true;
                for (int channel = 0; channel < 4 && scalarChannelsExact; ++channel) {
                    material::Graph channelGraph;
                    const int channelImage =
                        material::AddNode(channelGraph, material::NodeType::Image, 0.0f, 0.0f);
                    const int channelOutput = material::AddNode(
                        channelGraph, material::NodeType::Output, 240.0f, 0.0f);
                    material::GraphNode* channelInput =
                        material::FindNode(channelGraph, channelImage);
                    if (!channelInput) {
                        scalarChannelsExact = false;
                        break;
                    }
                    channelInput->imagePath = "Textures/quadrants.png";
                    channelInput->params[material::kSlotMode] = 0.0f;
                    const bool channelLinked =
                        material::Connect(channelGraph, channelImage, 2 + channel,
                                          channelOutput, 1);
                    std::vector<MaterialGpuNode> channelNodes;
                    std::vector<MaterialGpuLink> channelLinks;
                    std::vector<MaterialGpuImage> channelImages;
                    int channelSurface = -1;
                    int channelBump = -1;
                    std::string channelError;
                    std::vector<Color> channelPixels;
                    const bool channelPacked = channelLinked &&
                        BuildMaterialGpuGraph(channelGraph, channelNodes, channelLinks,
                                              channelSurface, channelBump, imageRoot,
                                              &channelImages, &channelError);
                    const bool channelEvaluated = channelPacked && channelError.empty() &&
                        EvaluateMaterialGpu(channelNodes, channelLinks, 2, 2,
                                            MaterialComputeMode::Height, channelSurface,
                                            channelBump, channelPixels, &channelError,
                                            &channelImages);
                    // The 2x2 fixture is red, green, blue, white; alpha is 255.
                    // expected[pixel][channel]: red, green, blue, white texels.
                    const int expected[4][4] = {{255, 0, 0, 255},
                                                {0, 255, 0, 255},
                                                {0, 0, 255, 255},
                                                {255, 255, 255, 255}};
                    if (!channelEvaluated || channelPixels.size() != 4) {
                        scalarChannelsExact = false;
                        break;
                    }
                    for (int pixel = 0; pixel < 4; ++pixel) {
                        const Color& p = channelPixels[static_cast<size_t>(pixel)];
                        if (p.r != expected[pixel][channel] ||
                            p.g != expected[pixel][channel] ||
                            p.b != expected[pixel][channel]) {
                            scalarChannelsExact = false;
                            break;
                        }
                    }
                }
                check(scalarChannelsExact,
                      "Image Texture R/G/B/Alpha pins sample their own scalar channel on the GPU");

                // Missing files produce a diagnostic and a visible magenta placeholder.
                material::Graph brokenGraph = imageGraph;
                material::FindNode(brokenGraph, imageNode)->imagePath = "Textures/not_there.png";
                std::vector<MaterialGpuNode> brokenNodes;
                std::vector<MaterialGpuLink> brokenLinks;
                std::vector<MaterialGpuImage> brokenImages;
                int brokenSurface = -1;
                int brokenBump = -1;
                std::string brokenError;
                const bool brokenPacked = BuildMaterialGpuGraph(
                    brokenGraph, brokenNodes, brokenLinks, brokenSurface, brokenBump, imageRoot,
                    &brokenImages, &brokenError);
                std::vector<Color> brokenPixels;
                std::string brokenEvalError;
                const bool brokenEval =
                    brokenPacked &&
                    EvaluateMaterialGpu(brokenNodes, brokenLinks, 2, 2,
                                        MaterialComputeMode::BaseColor, brokenSurface, brokenBump,
                                        brokenPixels, &brokenEvalError, &brokenImages);
                bool allMagenta = brokenEval && brokenPixels.size() == 4;
                for (const Color& p : brokenPixels) {
                    allMagenta = allMagenta && exactColor(p, 255, 0, 255);
                }
                check(brokenPacked && brokenImages.empty() &&
                          brokenError.find("无法加载") != std::string::npos &&
                          brokenError.find("Textures/not_there.png") != std::string::npos &&
                          allMagenta,
                      "a missing image reports its path and renders a magenta placeholder instead of silently turning black");

                // Absolute paths reference images stored outside the project folder.
                material::Graph externalGraph = imageGraph;
                material::FindNode(externalGraph, imageNode)->imagePath =
                    externalImagePath.generic_u8string();
                std::vector<MaterialGpuNode> externalNodes;
                std::vector<MaterialGpuLink> externalLinks;
                std::vector<MaterialGpuImage> externalImages;
                int externalSurface = -1;
                int externalBump = -1;
                std::string externalError;
                const bool externalPacked = BuildMaterialGpuGraph(
                    externalGraph, externalNodes, externalLinks, externalSurface, externalBump,
                    imageRoot, &externalImages, &externalError);
                std::vector<Color> externalPixels;
                const bool externalEval =
                    externalPacked && externalError.empty() &&
                    EvaluateMaterialGpu(externalNodes, externalLinks, 1, 1,
                                        MaterialComputeMode::BaseColor, externalSurface,
                                        externalBump, externalPixels, &externalError,
                                        &externalImages);
                check(externalPacked && externalImages.size() == 1 && externalImages[0].width == 1 &&
                          externalEval && externalPixels.size() == 1 &&
                          exactColor(externalPixels[0], 255, 128, 0),
                      "an absolute image path loads an external file outside the project root");

                // Extension modes: mapping shifts U by +0.75 so three of four
                // baked columns fall outside 0..1.
                auto evaluateShifted = [&](int extension, std::vector<Color>& outPixels) -> bool {
                    material::Graph shifted;
                    const int shiftMap =
                        material::AddNode(shifted, material::NodeType::Mapping, 0.0f, 0.0f);
                    const int shiftedImage =
                        material::AddNode(shifted, material::NodeType::Image, 0.0f, 0.0f);
                    const int shiftedSurface =
                        material::AddNode(shifted, material::NodeType::Principled, 0.0f, 0.0f);
                    const int shiftedOutput =
                        material::AddNode(shifted, material::NodeType::Output, 0.0f, 0.0f);
                    material::FindNode(shifted, shiftMap)->params[material::kSlotInput3] = 0.75f;
                    material::GraphNode* shiftedNode =
                        material::FindNode(shifted, shiftedImage);
                    shiftedNode->imagePath = "Textures/quadrants.png";
                    shiftedNode->params[material::kSlotMode] = static_cast<float>(extension);
                    const bool wired =
                        material::Connect(shifted, shiftMap, 0, shiftedImage, 0) &&
                        material::Connect(shifted, shiftedImage, 0, shiftedSurface, 0) &&
                        material::Connect(shifted, shiftedSurface, 0, shiftedOutput, 0);
                    std::vector<MaterialGpuNode> nodes4;
                    std::vector<MaterialGpuLink> links4;
                    std::vector<MaterialGpuImage> images4;
                    int surface4 = -1;
                    int bump4 = -1;
                    std::string error4;
                    if (!wired || !BuildMaterialGpuGraph(shifted, nodes4, links4, surface4, bump4,
                                                         imageRoot, &images4, &error4) ||
                        !error4.empty()) {
                        return false;
                    }
                    return EvaluateMaterialGpu(nodes4, links4, 4, 4,
                                               MaterialComputeMode::BaseColor, surface4, bump4,
                                               outPixels, &error4, &images4);
                };
                auto isBlack = [](const Color& p) { return p.r == 0 && p.g == 0 && p.b == 0; };
                bool extensionOk = true;
                for (int mode = 0; mode < 4; ++mode) {
                    std::vector<Color> pixels4;
                    if (!evaluateShifted(mode, pixels4) || pixels4.size() != 16) {
                        extensionOk = false;
                        break;
                    }
                    for (int y = 0; y < 4 && extensionOk; ++y) {
                        for (int x = 0; x < 4; ++x) {
                            const Color& p = pixels4[static_cast<size_t>(y * 4 + x)];
                            if (mode == 2) {
                                if (x == 0 ? isBlack(p) : !isBlack(p)) {
                                    extensionOk = false;
                                }
                            } else if (isBlack(p)) {
                                extensionOk = false;
                            }
                        }
                    }
                }
                check(extensionOk,
                      "Image Texture extension modes work: 重复/扩展/镜像 fill outside UVs, 裁剪 clips to transparent black");

                // Interpolation parameter: 线性 (0), 三次型 (1), 最近 (2).
                auto evaluateInterpolation =
                    [&](int interpolation, std::vector<Color>& outPixels) -> bool {
                    material::Graph graph;
                    const int node = material::AddNode(
                        graph, material::NodeType::Image, 0.0f, 0.0f);
                    const int surface = material::AddNode(
                        graph, material::NodeType::Principled, 240.0f, 0.0f);
                    const int output = material::AddNode(
                        graph, material::NodeType::Output, 480.0f, 0.0f);
                    material::GraphNode* image = material::FindNode(graph, node);
                    if (!image) {
                        return false;
                    }
                    image->imagePath = "Textures/interpolation_ramp.png";
                    image->params[material::kSlotMode] = 0.0f;
                    image->params[material::kSlotImageInterpolation] =
                        static_cast<float>(interpolation);
                    const bool wired =
                        material::Connect(graph, node, 0, surface, 0) &&
                        material::Connect(graph, surface, 0, output, 0);
                    std::vector<MaterialGpuNode> nodes;
                    std::vector<MaterialGpuLink> links;
                    std::vector<MaterialGpuImage> images;
                    int packedSurface = -1;
                    int packedBump = -1;
                    std::string errorText;
                    if (!wired || !BuildMaterialGpuGraph(graph, nodes, links, packedSurface,
                                                         packedBump, imageRoot, &images,
                                                         &errorText) ||
                        !errorText.empty()) {
                        return false;
                    }
                    return EvaluateMaterialGpu(nodes, links, 8, 1,
                                               MaterialComputeMode::BaseColor, packedSurface,
                                               packedBump, outPixels, &errorText, &images);
                };
                const auto grayNear = [](const Color& p, int expected) {
                    return p.a == 255 && std::abs(static_cast<int>(p.r) - expected) <= 2 &&
                           std::abs(static_cast<int>(p.g) - expected) <= 2 &&
                           std::abs(static_cast<int>(p.b) - expected) <= 2;
                };
                std::vector<Color> nearestPixels;
                std::vector<Color> linearPixels;
                std::vector<Color> cubicPixels;
                const bool nearestEval = evaluateInterpolation(2, nearestPixels);
                const bool linearEval = evaluateInterpolation(0, linearPixels);
                const bool cubicEval = evaluateInterpolation(1, cubicPixels);
                const int nearestExpected[8] = {0, 0, 85, 85, 170, 170, 255, 255};
                const int linearExpected[8] = {64, 21, 64, 106, 149, 191, 234, 191};
                const int cubicExpected[8] = {48, 0, 56, 106, 149, 199, 255, 207};
                bool nearestOk = nearestEval && nearestPixels.size() == 8;
                bool linearOk = linearEval && linearPixels.size() == 8;
                bool cubicOk = cubicEval && cubicPixels.size() == 8;
                int cubicLinearDifferences = 0;
                for (int i = 0; i < 8; ++i) {
                    nearestOk = nearestOk && grayNear(nearestPixels[i], nearestExpected[i]);
                    linearOk = linearOk && grayNear(linearPixels[i], linearExpected[i]);
                    cubicOk = cubicOk && grayNear(cubicPixels[i], cubicExpected[i]);
                    if (cubicPixels[i].r != linearPixels[i].r) {
                        ++cubicLinearDifferences;
                    }
                }
                check(nearestOk && linearOk && cubicOk && cubicLinearDifferences >= 4,
                      "Image Texture interpolation parameter: 最近 repeats texel centres, 线性 blends neighbours, 三次型 uses Catmull-Rom cubic weights");
            }

            const MaterialGpuStats finalStats = QueryMaterialGpuStats();
            check(finalStats.available && finalStats.bakeDispatches >= 4 &&
                      finalStats.dispatches > gpuBefore.dispatches,
                  "Vulkan compute stats confirm GPU preview and bake dispatches");

            // ---- Save the blueprint to a chosen material file and consume it
            // from Mesh Renderer in realtime and baked modes. -----------------
            redrawMaterial();
            std::string materialSaveError;
            check(!editor->SaveMaterialAsForPreview("bad/name", &materialSaveError) &&
                      !materialSaveError.empty() && !editor->SaveDialogOpen() &&
                      editor->MaterialFilePath().filename() == L"forge_copper.imaterial" &&
                      materialWs.PanelTitleAt(0) == "forge_copper.imaterial",
                  "material document saving rejects a name containing path separators and keeps the current file");
            materialSaveError.clear();
            check(editor->SaveMaterialAsForPreview("copper_finish", &materialSaveError) &&
                      materialSaveError.empty() && materialWs.PanelTitleAt(0) == "forge_copper.imaterial",
                  "saving the current blueprint under a new name returns success before the next frame syncs the title");
            redrawMaterial();
            const std::filesystem::path customMaterialPath =
                materialRoot / L"Materials" / L"copper_finish.imaterial";
            material::Graph savedCustomGraph;
            std::string savedCustomText;
            {
                std::ifstream savedFile(customMaterialPath, std::ios::binary);
                std::ostringstream savedBuffer;
                savedBuffer << savedFile.rdbuf();
                savedCustomText = savedBuffer.str();
            }
            const bool savedCustomParses =
                !savedCustomText.empty() && material::DeserializeGraph(savedCustomText, savedCustomGraph);
            check(!editor->SaveDialogOpen() && savedCustomParses &&
                      materialWs.PanelTitleAt(0) == "copper_finish.imaterial" &&
                      editor->MaterialFilePath() == customMaterialPath &&
                      editor->MaterialFileLabel() == "Materials/copper_finish.imaterial" &&
                      editor->GraphSaved() && editor->SaveStatus() == "已保存",
                  "saving a blueprint appends .imaterial, writes it under Materials, switches autosave and updates the title bar");
            check(!std::filesystem::exists(materialRoot / L"Materials" / L"bad" / L"name.imaterial"),
                  "rejected material save names never create files or directories");

            // Realtime runtime: evaluates the graph on the GPU and caches maps.
            ClearSceneMaterialCache();
            const SceneMaterialRuntimePtr realtimeCustom = AcquireSceneMaterialRuntime(
                materialRoot, "copper_finish.imaterial", SceneMaterialMode::Realtime);
            check(realtimeCustom && realtimeCustom->valid &&
                      realtimeCustom->mode == SceneMaterialMode::Realtime &&
                      realtimeCustom->width() == 512 && realtimeCustom->height() == 512 &&
                      realtimeCustom->baseColor && realtimeCustom->hasRoughnessMap &&
                      realtimeCustom->hasMetallicMap, "realtime scene material evaluates BaseColor, Roughness and Metallic on the GPU");
            check(AcquireSceneMaterialRuntime(materialRoot, "copper_finish.imaterial",
                                              SceneMaterialMode::Realtime) == realtimeCustom,
                  "realtime scene material runtime is cached until its file changes");
            const SceneMaterialRuntimePtr missingMaterial = AcquireSceneMaterialRuntime(
                materialRoot, "does_not_exist.imaterial", SceneMaterialMode::Realtime);
            check(missingMaterial && !missingMaterial->valid && !missingMaterial->status.empty(),
                  "a missing realtime material file reports an unavailable status instead of crashing");

            // Bake the saved material, then load those PNGs in baked mode.
            editor->SetBakeResolutionForPreview(256);
            for (int map = 0; map < 6; ++map) editor->SetBakeMapEnabledForPreview(map, true);
            std::string customBakeError;
            const bool customBaked = editor->RunBakeForPreview(&customBakeError);
            const SceneMaterialRuntimePtr bakedCustom = AcquireSceneMaterialRuntime(
                materialRoot, "copper_finish.imaterial", SceneMaterialMode::Baked);
            check(customBaked && std::filesystem::exists(
                                     SceneMaterialBakedMapPath(materialRoot, "copper_finish", 0)) &&
                      bakedCustom && bakedCustom->valid &&
                      bakedCustom->mode == SceneMaterialMode::Baked && bakedCustom->width() == 256 &&
                      bakedCustom->hasRoughnessMap && bakedCustom->hasMetallicMap,
                  "baked scene material loads Textures/Baked/copper_finish_BaseColor.png and its roughness / metallic maps");
            const SceneMaterialRuntimePtr bakedNoFile = AcquireSceneMaterialRuntime(
                materialRoot, "never_baked.imaterial", SceneMaterialMode::Baked);
            check(bakedNoFile && !bakedNoFile->valid && bakedNoFile->status.find("BaseColor") != std::string::npos,
                  "baked mode without baked PNGs reports the missing BaseColor map");

            // Overwrite the material file with a plain red Principled graph:
            // the cached realtime runtime must re-evaluate automatically.
            {
                material::Graph redGraph;
                const int redSurface = material::AddNode(redGraph, material::NodeType::Principled, 0.0f, 0.0f);
                const int redOutput = material::AddNode(redGraph, material::NodeType::Output, 240.0f, 0.0f);
                material::GraphNode* red = material::FindNode(redGraph, redSurface);
                red->params[material::kSlotColorA] = 1.0f;
                red->params[material::kSlotColorA + 1] = 0.0f;
                red->params[material::kSlotColorA + 2] = 0.0f;
                material::FindNode(redGraph, redOutput)->params[material::kSlotInput0] = 0.0f;
                material::Connect(redGraph, redSurface, 0, redOutput, 0);
                const std::string redText = material::SerializeGraph(redGraph);
                std::ofstream out(customMaterialPath, std::ios::binary | std::ios::trunc);
                out.write(redText.data(), static_cast<std::streamsize>(redText.size()));
                out.flush();
            }
            const SceneMaterialRuntimePtr redRealtime = AcquireSceneMaterialRuntime(
                materialRoot, "copper_finish.imaterial", SceneMaterialMode::Realtime);
            bool redPixels = redRealtime && redRealtime->valid && redRealtime->baseColor;
            if (redPixels) {
                for (size_t i = 0; i < redRealtime->baseColor->rgba.size(); i += 4 * 997) {
                    const uint8_t r = redRealtime->baseColor->rgba[i];
                    const uint8_t g = redRealtime->baseColor->rgba[i + 1];
                    const uint8_t b = redRealtime->baseColor->rgba[i + 2];
                    if (!(r > 240 && g < 8 && b < 8)) {
                        redPixels = false;
                        break;
                    }
                }
            }
            check(redPixels && redRealtime != realtimeCustom,
                  "editing the material file invalidates the realtime cache and the scene material becomes red");

            // Replace the baked BaseColor PNG with a solid blue 64x64 image:
            // baked mode must reload from disk, independent of the graph.
            std::vector<uint8_t> blueBytes(64u * 64u * 4u);
            for (size_t i = 0; i < 64u * 64u; ++i) {
                blueBytes[i * 4u + 0] = 0;
                blueBytes[i * 4u + 1] = 0;
                blueBytes[i * 4u + 2] = 255;
                blueBytes[i * 4u + 3] = 255;
            }
            const SceneTexturePtr blueTexture =
                MakeSceneTextureFromRGBA("BakedBlue", 64, 64, std::move(blueBytes));
            std::vector<uint8_t> bluePng;
            std::string bluePngError;
            const bool blueEncoded = blueTexture &&
                                     EncodeSceneTexturePng(*blueTexture, bluePng, bluePngError);
            {
                std::ofstream pngOut(SceneMaterialBakedMapPath(materialRoot, "copper_finish", 0),
                                     std::ios::binary | std::ios::trunc);
                if (blueEncoded) {
                    pngOut.write(reinterpret_cast<const char*>(bluePng.data()),
                                 static_cast<std::streamsize>(bluePng.size()));
                }
            }
            const SceneMaterialRuntimePtr blueBaked = AcquireSceneMaterialRuntime(
                materialRoot, "copper_finish.imaterial", SceneMaterialMode::Baked);
            const bool bluePixels = blueEncoded && blueBaked && blueBaked->valid &&
                                    blueBaked->width() == 64 && blueBaked->baseColor &&
                                    blueBaked->baseColor->rgba[0] == 0 &&
                                    blueBaked->baseColor->rgba[1] == 0 &&
                                    blueBaked->baseColor->rgba[2] == 255;
            check(bluePixels && blueBaked != bakedCustom,
                  "changing a baked PNG invalidates the baked cache and reloads BaseColor from disk");

            // Scene integration: Mesh Renderer's materialFile + materialMode
            // drive the viewport bitmap. Realtime shows the red graph, baked
            // mode shows the replaced blue PNG.
            const auto renderSceneMaterialPixels = [&](const std::wstring& fileName,
                                                       SceneMaterialMode mode) {
                SceneDocument doc;
                const int materialCube = doc.AddCubeObject(doc.RootCollection());
                if (SceneObject* cube = doc.FindObject(materialCube)) {
                    cube->meshRenderers.front().materialFile = "copper_finish.imaterial";
                    cube->meshRenderers.front().materialMode = mode;
                }
                const std::filesystem::path scenePath = materialRoot / fileName;
                const bool saved = doc.SaveToFile(scenePath);
                EditorWorkspace renderWs(fonts, materialRoot);
                renderWs.SetViewport(1280.0f, 800.0f, 1.0f);
                renderWs.SetTheme(MakeTheme(true));
                const int renderPanel = renderWs.OpenSceneEditor(scenePath);
                UiInput idle;
                idle.time = 70.0;
                idle.mouseX = 0.0f;
                idle.mouseY = 0.0f;
                if (saved && renderPanel >= 0) {
                    (void)renderWs.Update(idle);
                }
                DrawList draw;
                if (saved && renderPanel >= 0) {
                    renderWs.Draw(draw);
                }
                int redDominant = 0;
                int blueDominant = 0;
                for (const DrawImage& image : draw.Images()) {
                    for (size_t i = 0; i + 3 < image.pixels.size(); i += 4) {
                        const Color& p = image.pixels[i];
                        if (p.r > p.g + 25 && p.r > p.b + 25) ++redDominant;
                        if (p.b > p.r + 25 && p.b > p.g + 25) ++blueDominant;
                    }
                }
                return std::pair<int, int>{redDominant, blueDominant};
            };
            const std::pair<int, int> realtimeShot =
                renderSceneMaterialPixels(L"scene-realtime-red.iscene", SceneMaterialMode::Realtime);
            const std::pair<int, int> bakedShot =
                renderSceneMaterialPixels(L"scene-baked-blue.iscene", SceneMaterialMode::Baked);
            check(realtimeShot.first > 50 && realtimeShot.second == 0,
                  "Mesh Renderer in 实时计算 mode draws the red GPU-evaluated material in the scene viewport");
            check(bakedShot.second > 50 && bakedShot.first == 0,
                  "Mesh Renderer in 烘焙 mode draws the blue baked BaseColor PNG in the scene viewport");

            // Regression: a configured renderer whose material runtime is not
            // usable previews the UV grid in Material Mode. Returning to
            // Object Mode must keep that same textured preview instead of
            // dropping the faces to an untextured flat surface.
            {
                SceneDocument previewDoc;
                const int previewCube = previewDoc.AddCubeObject(previewDoc.RootCollection());
                if (SceneObject* cube = previewDoc.FindObject(previewCube)) {
                    cube->meshRenderers.front().materialFile = "missing_material_preview.imaterial";
                    cube->meshRenderers.front().materialMode = SceneMaterialMode::Realtime;
                }
                const std::filesystem::path previewScenePath =
                    materialRoot / L"scene-material-fallback.iscene";
                const bool previewSaved = previewDoc.SaveToFile(previewScenePath);
                EditorWorkspace previewWs(fonts, materialRoot);
                previewWs.SetViewport(1280.0f, 800.0f, 1.0f);
                previewWs.SetTheme(MakeTheme(true));
                const int previewPanel = previewWs.OpenSceneEditor(previewScenePath);
                double previewTime = 80.0;
                UiInput previewIdle;
                previewIdle.time = previewTime;
                previewIdle.mouseX = 0.0f;
                previewIdle.mouseY = 0.0f;
                (void)previewWs.Update(previewIdle);
                auto previewClick = [&](float x, float y) {
                    previewTime += 0.05;
                    UiInput down = previewIdle;
                    down.time = previewTime;
                    down.mouseX = x;
                    down.mouseY = y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    (void)previewWs.Update(down);
                    previewTime += 0.05;
                    UiInput up = down;
                    up.time = previewTime;
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                    (void)previewWs.Update(up);
                };
                auto previewColorVariety = [](const DrawList& list) {
                    std::set<uint32_t> colors;
                    for (const DrawImage& image : list.Images()) {
                        for (size_t i = 0; i < image.pixels.size(); i += 5) {
                            const Color& p = image.pixels[i];
                            if (p.a != 0) {
                                colors.insert((static_cast<uint32_t>(p.r) << 16) |
                                              (static_cast<uint32_t>(p.g) << 8) |
                                              static_cast<uint32_t>(p.b));
                            }
                        }
                    }
                    return colors.size();
                };
                DrawList previewObjectDraw;
                previewWs.Draw(previewObjectDraw);
                const size_t previewObjectImages = previewObjectDraw.Images().size();
                const size_t previewObjectColors = previewColorVariety(previewObjectDraw);
                for (int row = 0; row < previewWs.OutlinerRowCount(previewPanel); ++row) {
                    if (!previewWs.OutlinerRowIsCollection(previewPanel, row) &&
                        previewWs.OutlinerRowName(previewPanel, row) == "正方体") {
                        const Rect rowRect = previewWs.OutlinerRowRect(previewPanel, row);
                        previewClick(rowRect.center().x, rowRect.center().y);
                        break;
                    }
                }
                const Rect previewMaterialSegment =
                    previewWs.SceneViewportModeRect(previewPanel, SceneViewportMode::Material);
                previewClick(previewMaterialSegment.center().x, previewMaterialSegment.center().y);
                const bool previewEnteredMaterial = previewWs.SceneMaterialModeActive(previewPanel);
                DrawList previewMaterialDraw;
                previewWs.Draw(previewMaterialDraw);
                const bool previewMaterialTextured = !previewMaterialDraw.Images().empty();
                const Rect previewObjectSegment =
                    previewWs.SceneViewportModeRect(previewPanel, SceneViewportMode::Object);
                previewClick(previewObjectSegment.center().x, previewObjectSegment.center().y);
                DrawList previewReturnDraw;
                previewWs.Draw(previewReturnDraw);
                const size_t previewReturnImages = previewReturnDraw.Images().size();
                const size_t previewReturnColors = previewColorVariety(previewReturnDraw);
                check(previewSaved && previewPanel >= 0 && previewEnteredMaterial &&
                          previewMaterialTextured && previewObjectImages > 0 &&
                          previewObjectColors > 24 && previewReturnImages == previewObjectImages &&
                          previewReturnColors > 24 &&
                          !previewWs.SceneMaterialModeActive(previewPanel),
                      "switching from UV 材质 back to 物体模式 keeps the textured material preview on faces whose material cannot be evaluated");
            }

            // A valid custom material (the red realtime graph above) must also
            // survive the Material Mode -> Object Mode transition.
            {
                EditorWorkspace redRoundTrip(fonts, materialRoot);
                redRoundTrip.SetViewport(1280.0f, 800.0f, 1.0f);
                redRoundTrip.SetTheme(MakeTheme(true));
                const int redPanel =
                    redRoundTrip.OpenSceneEditor(materialRoot / L"scene-realtime-red.iscene");
                double redTime = 90.0;
                UiInput redIdle;
                redIdle.time = redTime;
                redIdle.mouseX = 0.0f;
                redIdle.mouseY = 0.0f;
                (void)redRoundTrip.Update(redIdle);
                auto redClick = [&](float x, float y) {
                    redTime += 0.05;
                    UiInput down = redIdle;
                    down.time = redTime;
                    down.mouseX = x;
                    down.mouseY = y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    (void)redRoundTrip.Update(down);
                    redTime += 0.05;
                    UiInput up = down;
                    up.time = redTime;
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                    (void)redRoundTrip.Update(up);
                };
                for (int row = 0; row < redRoundTrip.OutlinerRowCount(redPanel); ++row) {
                    if (!redRoundTrip.OutlinerRowIsCollection(redPanel, row) &&
                        redRoundTrip.OutlinerRowName(redPanel, row) == "正方体") {
                        const Rect rowRect = redRoundTrip.OutlinerRowRect(redPanel, row);
                        redClick(rowRect.center().x, rowRect.center().y);
                        break;
                    }
                }
                const Rect redMaterialSegment =
                    redRoundTrip.SceneViewportModeRect(redPanel, SceneViewportMode::Material);
                redClick(redMaterialSegment.center().x, redMaterialSegment.center().y);
                const bool redInMaterialMode = redRoundTrip.SceneMaterialModeActive(redPanel);
                const Rect redObjectSegment =
                    redRoundTrip.SceneViewportModeRect(redPanel, SceneViewportMode::Object);
                redClick(redObjectSegment.center().x, redObjectSegment.center().y);
                DrawList redReturnDraw;
                redRoundTrip.Draw(redReturnDraw);
                int redReturnPixels = 0;
                for (const DrawImage& image : redReturnDraw.Images()) {
                    for (const Color& p : image.pixels) {
                        if (p.a == 0) {
                            continue;
                        }
                        if (p.r > p.g + 25 && p.r > p.b + 25) {
                            ++redReturnPixels;
                        }
                    }
                }
                check(redPanel >= 0 && redInMaterialMode &&
                          !redRoundTrip.SceneMaterialModeActive(redPanel) &&
                          redReturnPixels > 50,
                      "a valid realtime material still renders after returning from UV 材质 to 物体模式");
            }
        }
    }

    // -------------------------------------------------------------------
    // Unity Camera component: ungrouped new-object entry, defaults, model,
    // inspector, serialization and viewport marker.
    // -------------------------------------------------------------------
    {
        SceneDocument cameraModel;
        const int cameraA = cameraModel.AddCameraObject(cameraModel.RootCollection());
        const int cameraB = cameraModel.AddCameraObject(cameraModel.RootCollection());
        const SceneObject* cameraObjectA = cameraModel.FindObject(cameraA);
        const SceneCamera cameraDefaults = cameraObjectA && cameraObjectA->camera
                                               ? *cameraObjectA->camera
                                               : SceneCamera{};
        const auto nearly = [](float a, float b, float epsilon = 1.0e-4f) {
            return std::fabs(a - b) < epsilon;
        };
        check(cameraObjectA && cameraB != cameraA && cameraObjectA->name == "相机" &&
                  cameraModel.FindObject(cameraB) &&
                  cameraModel.FindObject(cameraB)->name == "相机.001" &&
                  cameraObjectA->components.size() == 2 &&
                  cameraObjectA->components[0] == SceneComponentType::Transform &&
                  cameraObjectA->components[1] == SceneComponentType::Camera &&
                  cameraObjectA->camera.has_value() && !cameraObjectA->mesh.has_value() &&
                  cameraObjectA->meshRenderers.empty() && !cameraObjectA->light.has_value() &&
                  cameraObjectA->shapeKind == std::nullopt,
              "adding 相机 creates a uniquely named object with exactly Transform + Camera and no category or mesh components");
        check(nearly(cameraDefaults.backgroundColor.x, 0.19215687f) &&
                  nearly(cameraDefaults.backgroundColor.y, 0.30196078f) &&
                  nearly(cameraDefaults.backgroundColor.z, 0.47450980f) &&
                  cameraDefaults.projection == SceneCameraProjection::Perspective &&
                  nearly(cameraDefaults.fieldOfView, 60.0f) &&
                  nearly(cameraDefaults.orthographicSize, 5.0f) &&
                  nearly(cameraDefaults.nearClipPlane, 0.3f) &&
                  nearly(cameraDefaults.farClipPlane, 1000.0f) &&
                  nearly(cameraDefaults.rect.x, 0.0f) && nearly(cameraDefaults.rect.y, 0.0f) &&
                  nearly(cameraDefaults.rect.width, 1.0f) &&
                  nearly(cameraDefaults.rect.height, 1.0f),
              "a new camera uses Unity's defaults: blue-gray background, 60° perspective, 0.3..1000 clip planes, full rect");
        check(std::string(SceneComponentTypeName(SceneComponentType::Camera)) == "Camera" &&
                  std::string(SceneComponentDisplayName(SceneComponentType::Camera)) ==
                      "Camera" &&
                  std::string(SceneCameraProjectionDisplayName(
                      SceneCameraProjection::Orthographic)) == "正交",
              "Camera component and its enum values have localized inspector names while the component type stays English");

        if (SceneObject* edited = cameraModel.FindObject(cameraA)) {
            SceneCamera& camera = *edited->camera;
            camera.backgroundColor = {0.2f, 0.4f, 0.6f};
            camera.projection = SceneCameraProjection::Orthographic;
            camera.fieldOfView = 75.5f;
            camera.orthographicSize = 7.25f;
            camera.nearClipPlane = 0.25f;
            camera.farClipPlane = 250.0f;
            camera.rect = {0.1f, 0.2f, 0.75f, 0.5f};
        }
        const std::string cameraJson = cameraModel.ToJson();
        SceneDocument cameraReloaded;
        const bool cameraRoundTrip = cameraReloaded.LoadFromJson(cameraJson);
        const SceneObject* loadedCameraObject = cameraReloaded.FindObject(cameraA);
        const SceneObject* loadedCameraB = cameraReloaded.FindObject(cameraB);
        const SceneCamera loadedCamera = loadedCameraObject && loadedCameraObject->camera
                                             ? *loadedCameraObject->camera
                                             : SceneCamera{};
        check(cameraRoundTrip && loadedCameraObject && loadedCameraB &&
                  loadedCameraObject->components.size() == 2 &&
                  loadedCameraObject->components[1] == SceneComponentType::Camera &&
                  nearly(loadedCamera.backgroundColor.x, 0.2f) &&
                  nearly(loadedCamera.backgroundColor.y, 0.4f) &&
                  nearly(loadedCamera.backgroundColor.z, 0.6f) &&
                  loadedCamera.projection == SceneCameraProjection::Orthographic &&
                  nearly(loadedCamera.fieldOfView, 75.5f) &&
                  nearly(loadedCamera.orthographicSize, 7.25f) &&
                  nearly(loadedCamera.nearClipPlane, 0.25f) &&
                  nearly(loadedCamera.farClipPlane, 250.0f) &&
                  nearly(loadedCamera.rect.x, 0.1f) && nearly(loadedCamera.rect.y, 0.2f) &&
                  nearly(loadedCamera.rect.width, 0.75f) &&
                  nearly(loadedCamera.rect.height, 0.5f) &&
                  loadedCameraB->camera.has_value() &&
                  loadedCameraB->camera->projection == SceneCameraProjection::Perspective,
              "all Camera properties, viewport rect and Transform + Camera components survive a .iscene JSON round trip");
        check(cameraJson.find("\"type\": \"Camera\"") != std::string::npos &&
                  cameraJson.find("\"components\": [\n        \"Transform\",\n        \"Camera\"\n      ]") !=
                      std::string::npos &&
                  cameraJson.find("\"camera\": {") != std::string::npos &&
                  cameraJson.find("\"backgroundColor\": [") != std::string::npos &&
                  cameraJson.find("\"projection\": \"Orthographic\"") != std::string::npos &&
                  cameraJson.find("\"nearClipPlane\": 0.25") != std::string::npos &&
                  cameraJson.find("\"farClipPlane\": 250") != std::string::npos &&
                  cameraJson.find("\"rect\": {") != std::string::npos &&
                  cameraJson.find("\"clearFlags\"") == std::string::npos &&
                  cameraJson.find("\"cullingMask\"") == std::string::npos &&
                  cameraJson.find("\"depth\"") == std::string::npos &&
                  cameraJson.find("\"renderingPath\"") == std::string::npos &&
                  cameraJson.find("\"allowHDR\"") == std::string::npos &&
                  cameraJson.find("\"allowMSAA\"") == std::string::npos &&
                  cameraJson.find("\"occlusionCulling\"") == std::string::npos,
              "serialized Camera data uses Unity's English property names and omits the removed unused fields");

        SceneDocument bareCamera;
        const bool bareCameraOk = bareCamera.LoadFromJson(R"json({
  "version": 1, "rootCollection": 1,
  "collections": [{"id": 1, "name": "场景集合", "parent": null}],
  "objects": [{
    "id": 2, "name": "旧相机", "type": "Camera", "collection": 1, "parent": null,
    "components": ["Camera", "Transform", "Transform"],
    "transform": {"position": [1, 2, 3], "rotation": [0, 0, 0], "scale": [1, 1, 1]}
  }]
})json");
        const SceneObject* bareCameraObject = bareCamera.FindObject(2);
        check(bareCameraOk && bareCameraObject && bareCameraObject->camera.has_value() &&
                  bareCameraObject->components.size() == 2 &&
                  bareCameraObject->components[0] == SceneComponentType::Transform &&
                  bareCameraObject->components[1] == SceneComponentType::Camera &&
                  nearly(bareCameraObject->camera->fieldOfView, 60.0f),
              "a hand-edited or older Camera object without stored camera data repairs its component list and receives Unity's default camera");

        SceneDocument cameraComponents;
        const int editable = cameraComponents.AddEmptyObject(cameraComponents.RootCollection());
        std::string cameraError;
        const bool cameraAdded =
            cameraComponents.AddComponent(editable, SceneComponentType::Camera, cameraError);
        const SceneObject* grownCamera = cameraComponents.FindObject(editable);
        const bool cameraOwned = grownCamera && grownCamera->camera.has_value() &&
                                 grownCamera->components.size() == 2 &&
                                 grownCamera->components[1] == SceneComponentType::Camera;
        std::string duplicateCameraError;
        const bool duplicateCamera =
            cameraComponents.AddComponent(editable, SceneComponentType::Camera,
                                          duplicateCameraError);
        const bool cameraCountAfterAdd = cameraComponents.ComponentCount(editable) == 2;
        std::string lightError;
        const bool lightAdded =
            cameraComponents.AddComponent(editable, SceneComponentType::Light, lightError);
        const SceneObject* bothComponents = cameraComponents.FindObject(editable);
        const bool bothOrdered = bothComponents && bothComponents->components.size() == 3 &&
                                 bothComponents->components[0] == SceneComponentType::Transform &&
                                 bothComponents->components[1] == SceneComponentType::Light &&
                                 bothComponents->components[2] == SceneComponentType::Camera;
        if (SceneObject* withBoth = cameraComponents.FindObject(editable)) {
            if (withBoth->camera) {
                withBoth->camera->fieldOfView = 72.0f;
            }
        }
        SceneDocument bothReloaded;
        const bool bothRoundTrip =
            bothReloaded.LoadFromJson(cameraComponents.ToJson());
        const SceneObject* bothLoaded = bothReloaded.FindObject(editable);
        check(cameraAdded && cameraError.empty() && cameraOwned && !duplicateCamera &&
                  !duplicateCameraError.empty() && cameraCountAfterAdd,
              "Camera can be added once to an Empty through AddComponent; a second Camera is rejected");
        check(lightAdded && lightError.empty() && bothOrdered && bothRoundTrip && bothLoaded &&
                  bothLoaded->camera.has_value() && nearly(bothLoaded->camera->fieldOfView, 72.0f) &&
                  bothLoaded->light.has_value() && bothLoaded->camera.has_value(),
              "an object may own Light and Camera together in canonical Transform, Light, Camera order and keep both across save / load");
        std::string removeCameraError;
        check(cameraComponents.RemoveComponent(editable, SceneComponentType::Camera,
                                                removeCameraError) &&
                  cameraComponents.FindObject(editable) &&
                  !cameraComponents.FindObject(editable)->camera.has_value() &&
                  cameraComponents.FindObject(editable)->components.size() == 2 &&
                  cameraComponents.FindObject(editable)->components[1] ==
                      SceneComponentType::Light,
              "RemoveComponent(Camera) removes only Camera and leaves Transform and Light intact");
        std::string removeAgainError;
        check(!cameraComponents.RemoveComponent(editable, SceneComponentType::Camera,
                                                removeAgainError) &&
                  !removeAgainError.empty(),
              "removing a Camera that is not owned is rejected without touching other components");

        SceneClipboard cameraClip;
        cameraModel.CopySelectionToClipboard({cameraA}, cameraClip);
        const std::vector<int> pastedCameras =
            cameraModel.PasteClipboard(cameraClip, cameraModel.RootCollection(), -1);
        const SceneObject* pastedCamera =
            pastedCameras.size() == 1 ? cameraModel.FindObject(pastedCameras[0]) : nullptr;
        check(pastedCamera && pastedCamera->camera.has_value() &&
                  pastedCamera->camera->projection == SceneCameraProjection::Orthographic &&
                  nearly(pastedCamera->camera->orthographicSize, 7.25f) &&
                  nearly(pastedCamera->camera->rect.width, 0.75f) &&
                  pastedCamera->components.size() == 2 &&
                  pastedCamera->components[1] == SceneComponentType::Camera,
              "copy / paste duplicates a camera together with every Camera setting");
    }
    {
        SceneDocument sphereModel;
        const int sphereA = sphereModel.AddSphereObject(sphereModel.RootCollection());
        const int sphereB = sphereModel.AddSphereObject(sphereModel.RootCollection());
        const SceneObject* sphereObject = sphereModel.FindObject(sphereA);
        const SceneMesh sphereMesh =
            sphereObject && sphereObject->mesh ? *sphereObject->mesh : SceneMesh{};
        const std::vector<uint32_t> sphereTriangles = SceneMeshTriangles(sphereMesh);
        const std::vector<SceneMeshEdge> sphereEdges = SceneMeshEdges(sphereMesh);
        bool trianglesOnly = !sphereMesh.polygons.empty();
        bool validTriangles = true;
        bool outwardWound = true;
        bool uvInUnitSquare = SceneMeshHasValidUVs(sphereMesh);
        bool verticesOnSphere = !sphereMesh.vertices.empty();
        Vec3 minimum{1.0e9f, 1.0e9f, 1.0e9f};
        Vec3 maximum{-1.0e9f, -1.0e9f, -1.0e9f};
        for (const Vec3& vertex : sphereMesh.vertices) {
            const float radius =
                std::sqrt(vertex.x * vertex.x + vertex.y * vertex.y + vertex.z * vertex.z);
            verticesOnSphere = verticesOnSphere && std::fabs(radius - 0.5f) < 0.0005f;
            minimum.x = std::min(minimum.x, vertex.x);
            minimum.y = std::min(minimum.y, vertex.y);
            minimum.z = std::min(minimum.z, vertex.z);
            maximum.x = std::max(maximum.x, vertex.x);
            maximum.y = std::max(maximum.y, vertex.y);
            maximum.z = std::max(maximum.z, vertex.z);
        }
        for (size_t p = 0; p < sphereMesh.polygons.size(); ++p) {
            const std::vector<uint32_t>& polygon = sphereMesh.polygons[p];
            trianglesOnly = trianglesOnly && polygon.size() == 3;
            if (polygon.size() != 3) {
                validTriangles = false;
                outwardWound = false;
                continue;
            }
            for (uint32_t index : polygon) {
                validTriangles = validTriangles && index < sphereMesh.vertices.size();
            }
            if (!validTriangles) {
                outwardWound = false;
                continue;
            }
            const Vec3& a = sphereMesh.vertices[polygon[0]];
            const Vec3& b = sphereMesh.vertices[polygon[1]];
            const Vec3& c = sphereMesh.vertices[polygon[2]];
            const Vec3 ab{b.x - a.x, b.y - a.y, b.z - a.z};
            const Vec3 ac{c.x - a.x, c.y - a.y, c.z - a.z};
            const Vec3 normal{ab.y * ac.z - ab.z * ac.y, ab.z * ac.x - ab.x * ac.z,
                              ab.x * ac.y - ab.y * ac.x};
            const Vec3 centroid{(a.x + b.x + c.x) / 3.0f, (a.y + b.y + c.y) / 3.0f,
                                (a.z + b.z + c.z) / 3.0f};
            const float normalLength = std::sqrt(
                normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
            const float outwardDot =
                normal.x * centroid.x + normal.y * centroid.y + normal.z * centroid.z;
            outwardWound = outwardWound && normalLength > 1.0e-8f && outwardDot > 0.0f;
            if (p < sphereMesh.polygonUVs.size()) {
                for (const Vec2& uv : sphereMesh.polygonUVs[p]) {
                    uvInUnitSquare = uvInUnitSquare && uv.x >= -0.00001f &&
                                     uv.x <= 1.00001f && uv.y >= -0.00001f &&
                                     uv.y <= 1.00001f;
                }
            }
        }
        const size_t expectedVertices =
            2u + static_cast<size_t>(kSceneSphereStacks - 1) * kSceneSphereSegments;
        const size_t expectedTriangles =
            2u * kSceneSphereSegments * static_cast<size_t>(kSceneSphereStacks - 1);
        const size_t expectedEdges = expectedVertices + expectedTriangles - 2u;
        const float boundsTolerance = 1.0e-4f;
        check(sphereObject && sphereB != sphereA && sphereObject->name == "球体" &&
                  sphereModel.FindObject(sphereB) &&
                  sphereModel.FindObject(sphereB)->name == "球体.001" &&
                  sphereObject->components.size() == 3 &&
                  sphereObject->components[0] == SceneComponentType::Transform &&
                  sphereObject->components[1] == SceneComponentType::Mesh &&
                  sphereObject->components[2] == SceneComponentType::MeshRenderer &&
                  sphereObject->shapeKind == SceneShapeKind::Sphere &&
                  sphereObject->camera == std::nullopt && sphereObject->light == std::nullopt,
              "adding 球体 creates a uniquely named shape with Transform + Mesh + Mesh Renderer and marks its sphere shape kind");
        check(kSceneSphereSegments == 32 && kSceneSphereStacks == 16 &&
                  sphereMesh.vertices.size() == expectedVertices && expectedVertices == 482u &&
                  sphereMesh.polygons.size() == expectedTriangles &&
                  expectedTriangles == 960u && trianglesOnly && validTriangles &&
                  SceneMeshValidPolygonCount(sphereMesh) == expectedTriangles &&
                  sphereTriangles.size() == expectedTriangles * 3u &&
                  SceneMeshValidTriangleCount(sphereMesh) == expectedTriangles &&
                  SceneMeshBoundaryEdgeCount(sphereMesh) == 0 &&
                  sphereEdges.size() == expectedEdges && expectedEdges == 1440u,
              "球体 stores 482 shared vertices and 960 real triangle polygons (no quads) forming a closed manifold with 1440 edges and no boundary edges");
        check(verticesOnSphere && outwardWound && uvInUnitSquare &&
                  sphereMesh.polygonUVs.size() == sphereMesh.polygons.size() &&
                  std::fabs(minimum.x + 0.5f) < boundsTolerance &&
                  std::fabs(minimum.y + 0.5f) < boundsTolerance &&
                  std::fabs(minimum.z + 0.5f) < boundsTolerance &&
                  std::fabs(maximum.x - 0.5f) < boundsTolerance &&
                  std::fabs(maximum.y - 0.5f) < boundsTolerance &&
                  std::fabs(maximum.z - 0.5f) < boundsTolerance,
              "every sphere vertex lies on the unit-diameter sphere, all 960 triangles are wound outward, and per-corner latitude/longitude UVs stay inside 0..1");
        check(sphereObject && !sphereObject->meshRenderers.empty() &&
                  sphereObject->meshRenderers.front().id == "默认" &&
                  sphereObject->meshRenderers.front().faces.size() == expectedTriangles &&
                  sphereObject->meshRenderers.front().materialFile.empty() &&
                  sphereObject->meshRenderers.front().materialMode ==
                      SceneMaterialMode::Realtime,
              "the sphere Mesh Renderer owns all 960 triangles and starts without a material file (built-in white solid material, realtime mode)");
        const std::string sphereJson = sphereModel.ToJson();
        SceneDocument sphereReloaded;
        const bool sphereRoundTrip = sphereReloaded.LoadFromJson(sphereJson);
        const SceneObject* loadedSphere = sphereReloaded.FindObject(sphereA);
        bool sphereUvsRoundTrip = loadedSphere && loadedSphere->mesh.has_value() &&
                                  loadedSphere->mesh->polygonUVs.size() ==
                                      sphereMesh.polygonUVs.size();
        for (size_t p = 0; sphereUvsRoundTrip && p < sphereMesh.polygonUVs.size(); ++p) {
            const std::vector<Vec2>& expectedCorner = sphereMesh.polygonUVs[p];
            const std::vector<Vec2>& loadedCorner = loadedSphere->mesh->polygonUVs[p];
            sphereUvsRoundTrip = loadedCorner.size() == expectedCorner.size();
            for (size_t c = 0; sphereUvsRoundTrip && c < expectedCorner.size(); ++c) {
                sphereUvsRoundTrip = std::fabs(loadedCorner[c].x - expectedCorner[c].x) < 1.0e-6f &&
                                     std::fabs(loadedCorner[c].y - expectedCorner[c].y) < 1.0e-6f;
            }
        }
        check(sphereRoundTrip && loadedSphere && loadedSphere->mesh.has_value() &&
                  loadedSphere->shapeKind == SceneShapeKind::Sphere &&
                  loadedSphere->mesh->vertices.size() == expectedVertices &&
                  loadedSphere->mesh->polygons == sphereMesh.polygons &&
                  sphereUvsRoundTrip &&
                  loadedSphere->meshRenderers.size() == 1 &&
                  loadedSphere->meshRenderers.front().faces.size() == expectedTriangles &&
                  SceneMeshBoundaryEdgeCount(*loadedSphere->mesh) == 0 &&
                  sphereJson.find("\"type\": \"Sphere\"") != std::string::npos &&
                  sphereJson.find("\"type\": \"Cube\"") == std::string::npos &&
                  sphereJson.find("\"polygons\": [") != std::string::npos &&
                  sphereJson.find("\"uvs\": [") != std::string::npos,
              "serialized 球体 uses type Sphere and round-trips all 960 triangle polygons, UV corners and renderer face ownership");
        SceneDocument bareSphere;
        const bool bareSphereOk = bareSphere.LoadFromJson(R"json({
  "version": 1, "rootCollection": 1,
  "collections": [{"id": 1, "name": "场景集合", "parent": null}],
  "objects": [{
    "id": 2, "name": "生成球", "type": "Sphere", "collection": 1, "parent": null,
    "components": ["Transform"], "meshRenderer": {}
  }]
})json");
        const SceneObject* generatedSphere = bareSphere.FindObject(2);
        check(bareSphereOk && generatedSphere && generatedSphere->mesh.has_value() &&
                  generatedSphere->shapeKind == SceneShapeKind::Sphere &&
                  generatedSphere->mesh->vertices.size() == expectedVertices &&
                  generatedSphere->mesh->polygons.size() == expectedTriangles &&
                  generatedSphere->components.size() == 3,
              "a Sphere object without stored geometry is rebuilt as the triangle sphere with Mesh + Mesh Renderer");
    }

    // -------------------------------------------------------------------
    // Camera + sphere editor interaction: direct 相机 entry in the new-object
    // menu (no category), localized Camera inspector, toggles/dropdowns,
    // persistence, and 球体 creation from the 形状 flyout.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path cameraUiScene =
            workRoot / L"camera-sphere-ui.iscene";
        {
            std::ofstream out(cameraUiScene, std::ios::binary | std::ios::trunc);
            out << "{}\n";
        }
        EditorWorkspace uiWs(fonts, workRoot);
        uiWs.SetViewport(1280.0f, 800.0f, 1.0f);
        uiWs.SetTheme(MakeTheme(true));
        const int cp = uiWs.OpenSceneEditor(cameraUiScene);
        double ct = 700.0;
        UiInput uiIdle;
        uiIdle.time = ct;
        uiIdle.mouseX = 640.0f;
        uiIdle.mouseY = 400.0f;
        (void)uiWs.Update(uiIdle);
        auto nextTime = [&]() {
            ct += 0.05;
            uiIdle.time = ct;
            return ct;
        };
        auto moveTo = [&](float x, float y) {
            uiIdle.mouseX = x;
            uiIdle.mouseY = y;
            UiInput hover;
            hover.time = nextTime();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)uiWs.Update(hover);
        };
        auto clickAt = [&](float x, float y) {
            uiIdle.mouseX = x;
            uiIdle.mouseY = y;
            UiInput down;
            down.time = nextTime();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)uiWs.Update(down);
            UiInput up = down;
            up.time = nextTime();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)uiWs.Update(up);
        };
        auto rightClickAt = [&](float x, float y) {
            uiIdle.mouseX = x;
            uiIdle.mouseY = y;
            UiInput down;
            down.time = nextTime();
            down.mouseX = x;
            down.mouseY = y;
            down.mousePressedRight = true;
            (void)uiWs.Update(down);
            UiInput up = down;
            up.time = nextTime();
            up.mousePressedRight = false;
            up.mouseReleasedRight = true;
            (void)uiWs.Update(up);
        };
        auto sendKeys = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                            bool alt = false) {
            UiInput in;
            in.time = nextTime();
            in.mouseX = uiIdle.mouseX;
            in.mouseY = uiIdle.mouseY;
            in.ctrl = ctrl;
            in.shift = shift;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)uiWs.Update(in);
        };
        auto sendText = [&](const std::string& text) {
            UiInput in;
            in.time = nextTime();
            in.mouseX = uiIdle.mouseX;
            in.mouseY = uiIdle.mouseY;
            size_t at = 0;
            while (at < text.size()) {
                const uint32_t cpValue = Utf8Decode(text, at);
                if (cpValue >= 0x20 && cpValue != 0x7F) {
                    in.chars.push_back(cpValue);
                }
            }
            (void)uiWs.Update(in);
        };
        auto camNearly = [](float a, float b, float epsilon = 0.0005f) {
            return std::fabs(a - b) < epsilon;
        };
        auto uiCamera = [&]() { return uiWs.SceneObjectCamera(cp, uiWs.ActiveObjectId(cp)); };
        auto clickField = [&](ScenePropertyField field) {
            for (int attempt = 0; attempt < 64; ++attempt) {
                const Rect prop = uiWs.ScenePropertiesRect(cp);
                const Rect rect = uiWs.ScenePropertyFieldRect(cp, field);
                if (rect.w <= 1.0f || rect.h <= 1.0f) {
                    return false;
                }
                if (rect.y >= prop.y + 34.0f && rect.bottom() <= prop.bottom() - 1.0f) {
                    clickAt(rect.center().x, rect.center().y);
                    return true;
                }
                UiInput scroll;
                scroll.time = nextTime();
                scroll.mouseX = prop.center().x;
                scroll.mouseY = prop.center().y;
                scroll.scrollY = rect.y < prop.y + 34.0f ? 1.0f : -1.0f;
                (void)uiWs.Update(scroll);
            }
            return false;
        };
        auto openEditor = [&](ScenePropertyField field) {
            return clickField(field) && uiWs.ScenePropertyEditActive();
        };
        auto editText = [&](ScenePropertyField field, const std::string& text) {
            if (!openEditor(field)) {
                return false;
            }
            sendText(text);
            return true;
        };
        auto setText = [&](ScenePropertyField field, const std::string& text) {
            if (!editText(field, text)) {
                return false;
            }
            sendKeys({GLFW_KEY_ENTER});
            return !uiWs.ScenePropertyEditActive();
        };
        auto chooseOption = [&](ScenePropertyField field, int optionIndex) {
            if (!(uiWs.PropertyDropdownOpen() && uiWs.PropertyDropdownField() == field)) {
                if (!clickField(field)) {
                    return false;
                }
            }
            if (!uiWs.PropertyDropdownOpen() || uiWs.PropertyDropdownField() != field ||
                optionIndex < 0 || optionIndex >= uiWs.PropertyPopupItemCount() ||
                !uiWs.PropertyPopupItemEnabled(optionIndex)) {
                return false;
            }
            const Rect item = uiWs.PropertyPopupItemRect(optionIndex);
            if (item.w <= 1.0f || item.h <= 1.0f) {
                return false;
            }
            clickAt(item.center().x, item.center().y);
            return !uiWs.PropertyPopupOpen();
        };
        auto historyLabel = [&]() {
            return uiWs.SceneHistoryLabelAt(cp, uiWs.SceneHistoryIndex(cp));
        };

        const Rect panelRect = uiWs.PanelRect(cp);
        const float viewX = panelRect.x + panelRect.w * 0.27f;
        const float viewY = panelRect.y + 300.0f;
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_N}, true, false, true);
        check(uiWs.ActionMenuOpen() && uiWs.ActionMenuLabelAt(0) == "空物体" &&
                  uiWs.ActionMenuLabelAt(1) == "光源" &&
                  uiWs.ActionMenuLabelAt(2) == "形状" &&
                  uiWs.ActionMenuLabelAt(3) == "相机" &&
                  uiWs.ActionMenuLabelAt(4).empty() && !uiWs.ActionSubmenuOpen(),
              "the new-object menu offers 相机 directly on the first level like 空物体, not as a category");
        {
            const Rect cameraItem = uiWs.ActionMenuItemRect(3);
            moveTo(cameraItem.center().x, cameraItem.center().y);
            check(cameraItem.w > 0.0f && !uiWs.ActionSubmenuOpen() &&
                      !uiWs.ActionChildMenuOpen(),
                  "hovering 相机 opens no submenu because it is an object entry, not a category");
            clickAt(cameraItem.center().x, cameraItem.center().y);
        }
        const int cameraId = uiWs.ActiveObjectId(cp);
        check(cameraId >= 0 && uiWs.SceneObjectName(cp, cameraId) == "相机" &&
                  uiWs.SceneObjectCount(cp) == 1 &&
                  uiWs.SceneObjectComponentCount(cp, cameraId) == 2 &&
                  uiWs.SceneObjectHasComponent(cp, cameraId, SceneComponentType::Transform) &&
                  uiWs.SceneObjectHasCamera(cp, cameraId) &&
                  !uiWs.SceneObjectHasLight(cp, cameraId) &&
                  !uiWs.SceneObjectHasMesh(cp, cameraId) &&
                  uiWs.SceneDirty(cp) && uiWs.PanelTitleAt(0) == "*camera-sphere-ui.iscene" &&
                  historyLabel() == "添加相机",
              "clicking 相机 creates a selected, active camera named 相机 with Transform + Camera, marks dirty and records 添加相机");
        check(camNearly(uiCamera().fieldOfView, 60.0f) &&
                  camNearly(uiCamera().nearClipPlane, 0.3f) &&
                  uiWs.SceneCameraHeaderRect(cp).w > 1.0f &&
                  uiWs.SceneCameraRemoveRect(cp).w > 1.0f &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraBackgroundColor).w > 1.0f &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraProjection).w > 1.0f,
              "the new camera shows its Camera component card with Unity defaults in the properties panel");
        {
            DrawList cameraProbe;
            uiWs.Draw(cameraProbe);
            check(cameraProbe.Vertices().size() > 100 && !cameraProbe.Commands().empty(),
                  "the Camera icon, selected frustum gizmo and Camera inspector fields draw through the editor renderer");
        }
        {
            const Rect icon = uiWs.SceneObjectViewportRect(cp, cameraId);
            moveTo(icon.center().x, icon.center().y);
            check(icon.w > 1.0f && icon.h > 1.0f && uiWs.HoverSceneObjectId() == cameraId,
                  "a camera draws a hoverable Camera icon at its world position in the 3D viewport");
        }

        // ---- Projection dropdown -------------------------------------------
        check(chooseOption(ScenePropertyField::CameraProjection, 1) &&
                  uiCamera().projection == SceneCameraProjection::Orthographic &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraFieldOfView).empty() &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraOrthographicSize).w >
                      1.0f &&
                  historyLabel() == "切换相机投影",
              "Projection offers 正交, which hides Field of View and reveals Orthographic Size");

        // ---- Color, numeric fields and validation -----------------------------
        check(openEditor(ScenePropertyField::CameraBackgroundColor) &&
                  uiWs.ScenePropertyEditText() == "#314D79",
              "clicking Background edits Unity's default #314D79 hex colour");
        sendText("#3366CC");
        sendKeys({GLFW_KEY_ENTER});
        check(!uiWs.ScenePropertyEditActive() && camNearly(uiCamera().backgroundColor.x, 0x33 / 255.0f) &&
                  camNearly(uiCamera().backgroundColor.y, 0x66 / 255.0f) &&
                  camNearly(uiCamera().backgroundColor.z, 0xCC / 255.0f) &&
                  historyLabel() == "修改背景颜色",
              "typing #3366CC and pressing Enter recolours the camera background and records 修改背景颜色");
        check(openEditor(ScenePropertyField::CameraBackgroundColor),
              "the camera background colour can be edited again");
        sendText("#FF0000");
        check(camNearly(uiCamera().backgroundColor.x, 1.0f) &&
                  camNearly(uiCamera().backgroundColor.y, 0.0f),
              "a valid camera background colour applies live while typing");
        sendKeys({GLFW_KEY_ESCAPE});
        check(!uiWs.ScenePropertyEditActive() && camNearly(uiCamera().backgroundColor.x, 0x33 / 255.0f) &&
                  camNearly(uiCamera().backgroundColor.z, 0xCC / 255.0f),
              "Esc cancels a background colour edit and restores the previous colour");
        check(setText(ScenePropertyField::CameraOrthographicSize, "7.5") &&
                  camNearly(uiCamera().orthographicSize, 7.5f) &&
                  historyLabel() == "修改正交大小" &&
                  setText(ScenePropertyField::CameraOrthographicSize, "0") &&
                  camNearly(uiCamera().orthographicSize, 7.5f),
              "Orthographic Size is editable, records 修改正交大小, and rejects zero");
        check(chooseOption(ScenePropertyField::CameraProjection, 0) &&
                  uiCamera().projection == SceneCameraProjection::Perspective &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraFieldOfView).w > 1.0f &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraOrthographicSize).empty(),
              "switching back to 透视 reveals Field of View and hides Orthographic Size");
        check(setText(ScenePropertyField::CameraFieldOfView, "75") &&
                  camNearly(uiCamera().fieldOfView, 75.0f) && historyLabel() == "修改视野",
              "Field of View is editable and records 修改视野");
        check(setText(ScenePropertyField::CameraFieldOfView, "200") &&
                  camNearly(uiCamera().fieldOfView, 75.0f),
              "a Field of View outside 1..179 is rejected and restores the previous value");
        check(setText(ScenePropertyField::CameraNearClipPlane, "0.25") &&
                  camNearly(uiCamera().nearClipPlane, 0.25f) &&
                  historyLabel() == "修改相机近裁剪面" &&
                  setText(ScenePropertyField::CameraFarClipPlane, "250") &&
                  camNearly(uiCamera().farClipPlane, 250.0f) &&
                  historyLabel() == "修改相机远裁剪面",
              "Near and Far clipping planes are editable and record 修改相机近裁剪面 / 修改相机远裁剪面");
        check(setText(ScenePropertyField::CameraNearClipPlane, "300") &&
                  camNearly(uiCamera().nearClipPlane, 0.25f) &&
                  setText(ScenePropertyField::CameraFarClipPlane, "0.1") &&
                  camNearly(uiCamera().farClipPlane, 250.0f),
              "Near >= Far and Far <= Near are rejected without changing the clipping planes");
        check(setText(ScenePropertyField::CameraViewportX, "0.1") &&
                  setText(ScenePropertyField::CameraViewportY, "0.2") &&
                  setText(ScenePropertyField::CameraViewportWidth, "0.75") &&
                  setText(ScenePropertyField::CameraViewportHeight, "0.5") &&
                  camNearly(uiCamera().rect.x, 0.1f) && camNearly(uiCamera().rect.y, 0.2f) &&
                  camNearly(uiCamera().rect.width, 0.75f) &&
                  camNearly(uiCamera().rect.height, 0.5f) &&
                  historyLabel() == "修改视口矩形",
              "Viewport Rect X / Y / Width / Height are editable normalized floats and record 修改视口矩形");
        check(setText(ScenePropertyField::CameraViewportWidth, "0") &&
                  camNearly(uiCamera().rect.width, 0.75f) &&
                  setText(ScenePropertyField::CameraViewportX, "1.2") &&
                  camNearly(uiCamera().rect.x, 0.1f),
              "viewport values outside 0..1 and a zero viewport width are rejected and restored");
        {
            const int historyBeforeEsc = uiWs.SceneHistoryIndex(cp);
            const bool editingNear = editText(ScenePropertyField::CameraNearClipPlane, "0.5");
            const bool liveNear = camNearly(uiCamera().nearClipPlane, 0.5f);
            sendKeys({GLFW_KEY_ESCAPE});
            check(editingNear && liveNear && !uiWs.ScenePropertyEditActive() &&
                      camNearly(uiCamera().nearClipPlane, 0.25f) &&
                      uiWs.SceneHistoryIndex(cp) == historyBeforeEsc,
                  "camera numeric fields apply live while typing and Esc restores the exact previous value without a history entry");
        }
