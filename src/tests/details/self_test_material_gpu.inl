// GPU evaluation across node types, image inputs, runtime cache, and scene integration.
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
            check(!editor->SaveMaterialAsForPreview("../escape", &materialSaveError) &&
                      !materialSaveError.empty() && !editor->SaveDialogOpen() &&
                      editor->MaterialFilePath().filename() == L"forge_copper.imaterial" &&
                      materialWs.PanelTitleAt(0) == "forge_copper.imaterial",
                  "material document saving rejects a path escaping the project and keeps the current file");
            materialSaveError.clear();
            check(editor->SaveMaterialAsForPreview("copper_finish", &materialSaveError) &&
                      materialSaveError.empty() && materialWs.PanelTitleAt(0) == "forge_copper.imaterial",
                  "saving the current blueprint under a new name returns success before the next frame syncs the title");
            redrawMaterial();
            const std::filesystem::path customMaterialPath =
                materialRoot / L"copper_finish.imaterial";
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
                      editor->MaterialFileLabel() == "copper_finish.imaterial" &&
                      editor->GraphSaved() && editor->SaveStatus() == "已保存",
                  "saving a blueprint appends .imaterial, writes it in the project root, switches autosave and updates the title bar");
            check(!std::filesystem::exists(materialRoot / L"escape.imaterial") &&
                      std::filesystem::is_regular_file(materialRoot / L"copper_finish.imaterial") &&
                      !std::filesystem::exists(materialRoot / L"Materials" /
                                               L"copper_finish.imaterial"),
                  "saving a root-level material does not silently place it under Materials, and rejected paths never escape the project");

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
