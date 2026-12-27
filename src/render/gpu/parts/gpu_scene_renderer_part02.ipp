    VkCommandBuffer command = context_.BeginSingleTimeCommands();
    VkImageMemoryBarrier toTransfer{};
    toTransfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toTransfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.image = entry->image;
    toTransfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &toTransfer);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {texture->width, texture->height, 1};
    vkCmdCopyBufferToImage(command, stagingBuffer, entry->image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    VkImageMemoryBarrier toSample = toTransfer;
    toSample.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toSample.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toSample.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toSample.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &toSample);
    context_.EndSingleTimeCommands(command);
    releaseStaging();

    TextureEntry* result = entry.get();
    textures_.emplace(key, std::move(entry));
    return result;
}

void GpuSceneRenderer::PruneUnusedTextures() {
    if (textures_.size() < kTextureSoftLimit) {
        return;
    }
    // Textures not referenced by the current frame may still be sampled by the
    // previous frame's recorded command buffer. Only reclaim them once the
    // device is idle; this path runs after material reloads, not per frame.
    vkDeviceWaitIdle(context_.device);
    for (auto it = textures_.begin(); it != textures_.end();) {
        if (usedTextures_.find(it->first) == usedTextures_.end()) {
            DestroyTextureEntry(*it->second);
            it = textures_.erase(it);
        } else {
            ++it;
        }
    }
}

bool GpuSceneRenderer::PrepareFrame(const SceneDocument& scene, const GpuSceneCamera& camera,
                                    const std::filesystem::path& projectRoot, uint32_t width,
                                    uint32_t height) {
    prepared_ = false;
    if (!initialized_ || width == 0 || height == 0) {
        return false;
    }
    for (FrameResources& frame : frames_) {
        if (!EnsureTargets(frame, width, height)) {
            return false;
        }
    }

    usedTextures_.clear();
    preparedVertices_.clear();
    preparedBatches_.clear();
    preparedLights_.clear();
    preparedLightInfo_[0] = 0.0f;
    preparedLightInfo_[1] = 0.0f;
    preparedLightInfo_[2] = 0.0f;
    preparedLightInfo_[3] = 0.0f;

    struct RendererStyle {
        TextureEntry* texture = nullptr;
        Vec3 tint{1.0f, 1.0f, 1.0f};
        float material[4]{0.0f, 0.5f, 0.0f, 0.0f}; // metallic, smoothness, emission r/g
        float material2[4]{};                     // emission b, reserved
    };
    struct BatchBuild {
        TextureEntry* texture = nullptr;
        Vec3 tint{1.0f, 1.0f, 1.0f};
        float material[4]{};
        float material2[4]{};
        std::vector<SceneVertex> vertices;
    };

    std::vector<BatchBuild> builds;
    builds.reserve(scene.Objects().size() * 2u + 4u);
    std::vector<Vec3> casterWorldPoints;
    constexpr float kDefaultMetallic = 0.0f;
    constexpr float kDefaultSmoothness = 0.5f;
    const Vec3 kDefaultSolidTint{0.84f, 0.86f, 0.90f};

    for (const SceneObject& object : scene.Objects()) {
        if (!object.mesh.has_value() || !SceneObjectHasEnabledMeshRenderer(object)) {
            continue;
        }
        const SceneMesh& mesh = *object.mesh;
        if (mesh.vertices.empty() || mesh.polygons.empty()) {
            continue;
        }
        const Mat4 world = scene.WorldMatrix(object.id);
        const float determinantSign = Determinant3(world) < 0.0f ? -1.0f : 1.0f;
        const std::vector<int> owners = BuildFaceRendererOwners(object);
        for (const Vec3& vertex : mesh.vertices) {
            casterWorldPoints.push_back(WorldPoint(world, vertex));
        }

        std::vector<RendererStyle> styles(object.meshRenderers.size());
        for (size_t rendererIndex = 0; rendererIndex < object.meshRenderers.size();
             ++rendererIndex) {
            const SceneMeshRenderer& renderer = object.meshRenderers[rendererIndex];
            const SceneMaterialRuntimePtr runtime = AcquireSceneMaterialRuntime(
                projectRoot, renderer.materialFile, renderer.materialMode);
            RendererStyle& style = styles[rendererIndex];
            SceneTexturePtr effective;
            if (runtime && runtime->valid && runtime->baseColor && runtime->baseColor->Valid()) {
                // Valid material: sample its BaseColor map exactly like the
                // editor's object viewport. Metallic / smoothness / emission
                // use the same per-material averages as that viewport.
                effective = runtime->baseColor;
                style.tint = {1.0f, 1.0f, 1.0f};
                style.material[0] = std::clamp(runtime->averageMetallic, 0.0f, 1.0f);
                style.material[1] = std::clamp(runtime->smoothness, 0.0f, 1.0f);
                style.material[2] = runtime->emissionAverage[0];
                style.material[3] = runtime->emissionAverage[1];
                style.material2[0] = runtime->emissionAverage[2];
            } else if (!TrimSceneMaterialFile(renderer.materialFile).empty()) {
                // Bound but unavailable material: the editor keeps showing its
                // built-in UV test card instead of collapsing to a flat colour.
                effective = previewTexture_;
                style.tint = {1.0f, 1.0f, 1.0f};
                style.material[0] = kDefaultMetallic;
                style.material[1] = kDefaultSmoothness;
            } else {
                // Intentionally unbound renderer: neutral white solid look.
                effective = solidTexture_;
                style.tint = kDefaultSolidTint;
                style.material[0] = kDefaultMetallic;
                style.material[1] = kDefaultSmoothness;
            }
            style.texture = TextureFor(effective, usedTextures_);
            if (!style.texture) {
                preparedBatches_.clear();
                return false;
            }
        }

        // The editor's Shade Smooth averages area-weighted outward face
        // normals onto every shared vertex. Keep that here so smooth spheres
        // and other curved surfaces no longer show one normal per triangle.
        std::vector<Vec3> smoothVertexNormals;
        if (mesh.smoothShading) {
            smoothVertexNormals.assign(mesh.vertices.size(), Vec3{});
            for (const std::vector<uint32_t>& polygon : mesh.polygons) {
                if (polygon.size() < 3) {
                    continue;
                }
                bool valid = true;
                for (uint32_t corner : polygon) {
                    if (corner >= mesh.vertices.size()) {
                        valid = false;
                        break;
                    }
                }
                if (!valid) {
                    continue;
                }
                Vec3 normal{};
                for (size_t corner = 0; corner < polygon.size(); ++corner) {
                    const Vec3 a = WorldPoint(world, mesh.vertices[polygon[corner]]);
                    const Vec3 b = WorldPoint(
                        world, mesh.vertices[polygon[(corner + 1) % polygon.size()]]);
                    normal.x += (a.y - b.y) * (a.z + b.z);
                    normal.y += (a.z - b.z) * (a.x + b.x);
                    normal.z += (a.x - b.x) * (a.y + b.y);
                }
                normal = Scale3(normal, determinantSign);
                for (uint32_t corner : polygon) {
                    smoothVertexNormals[corner] =
                        Add3(smoothVertexNormals[corner], normal);
                }
            }
            for (Vec3& normal : smoothVertexNormals) {
                normal = Normalize3(normal);
            }
        }

        // One batch per renderer of this object; polygons may switch owner in
        // any order, so vertices are appended to the owner's batch.
        std::vector<size_t> batchIndex(object.meshRenderers.size(), SIZE_MAX);
        const auto batchForRenderer = [&](int rendererIndex) -> BatchBuild& {
            const size_t index = static_cast<size_t>(std::clamp(
                rendererIndex, 0, static_cast<int>(object.meshRenderers.size()) - 1));
            if (batchIndex[index] == SIZE_MAX) {
                batchIndex[index] = builds.size();
                BatchBuild batch;
                const RendererStyle& style = styles[index];
                batch.texture = style.texture;
                batch.tint = style.tint;
                std::memcpy(batch.material, style.material, sizeof(batch.material));
                std::memcpy(batch.material2, style.material2, sizeof(batch.material2));
                builds.push_back(std::move(batch));
            }
            return builds[batchIndex[index]];
        };

        for (size_t polygonIndex = 0; polygonIndex < mesh.polygons.size(); ++polygonIndex) {
            const std::vector<uint32_t>& polygon = mesh.polygons[polygonIndex];
            if (polygon.size() < 3) {
                continue;
            }
            bool valid = true;
            for (uint32_t corner : polygon) {
                if (corner >= mesh.vertices.size()) {
                    valid = false;
                    break;
                }
            }
            if (!valid) {
                continue;
            }

            const Vec3 outward = PolygonWorldNormal(mesh, polygon, world, determinantSign);
            if (Dot3(outward, outward) < 0.5f) {
                continue;
            }
            Vec3 centroid{};
            for (uint32_t corner : polygon) {
                centroid = Add3(centroid, WorldPoint(world, mesh.vertices[corner]));
            }
            centroid = Scale3(centroid, 1.0f / static_cast<float>(polygon.size()));
            const Vec3 view = camera.perspective
                                  ? Normalize3(Sub3(camera.eye, centroid))
                                  : Scale3(camera.forward, -1.0f);
            const bool frontFacing = Dot3(outward, view) > 0.0001f;
            const Vec3 faceShadingNormal = frontFacing ? outward : Scale3(outward, -1.0f);

            const std::vector<uint32_t> triangles =
                SceneMeshTriangulatePolygon(mesh.vertices, polygon);
            if (triangles.empty()) {
                continue;
            }

            std::vector<Vec2> fallbackUVs;
            const std::vector<Vec2>* uvs = nullptr;
            if (polygonIndex < mesh.polygonUVs.size() &&
                mesh.polygonUVs[polygonIndex].size() == polygon.size()) {
                uvs = &mesh.polygonUVs[polygonIndex];
            } else {
                fallbackUVs = SceneMeshDefaultFaceUVs(mesh.vertices, polygon);
                uvs = &fallbackUVs;
            }
            const auto cornerUV = [&](uint32_t vertex) {
                for (size_t corner = 0; corner < polygon.size(); ++corner) {
                    if (polygon[corner] == vertex) {
                        return corner < uvs->size() ? (*uvs)[corner] : Vec2{};
                    }
                }
                return Vec2{};
            };

            const int owner = polygonIndex < owners.size() ? owners[polygonIndex] : 0;
            BatchBuild& batch = batchForRenderer(owner);
            for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
                const uint32_t ia = triangles[t];
                const uint32_t ib = triangles[t + 1];
                const uint32_t ic = triangles[t + 2];
                if (ia == ib || ib == ic || ia == ic || ia >= mesh.vertices.size() ||
                    ib >= mesh.vertices.size() || ic >= mesh.vertices.size()) {
                    continue;
                }
                const Vec3 wa = WorldPoint(world, mesh.vertices[ia]);
                const Vec3 wb = WorldPoint(world, mesh.vertices[ib]);
                const Vec3 wc = WorldPoint(world, mesh.vertices[ic]);
                const Vec3 rawTriangle = Cross3(Sub3(wb, wa), Sub3(wc, wa));
                if (Dot3(rawTriangle, rawTriangle) < 1.0e-16f) {
                    continue;
                }

                Vec3 normalA = faceShadingNormal;
                Vec3 normalB = faceShadingNormal;
                Vec3 normalC = faceShadingNormal;
                if (mesh.smoothShading) {
                    const auto smoothNormal = [&](uint32_t index) {
                        Vec3 normal = smoothVertexNormals[index];
                        if (Dot3(normal, normal) < 0.5f) {
                            normal = outward;
                        }
                        return frontFacing ? normal : Scale3(normal, -1.0f);
                    };
                    normalA = smoothNormal(ia);
                    normalB = smoothNormal(ib);
                    normalC = smoothNormal(ic);
                }

                const Vec2 uva = cornerUV(ia);
                const Vec2 uvb = cornerUV(ib);
                const Vec2 uvc = cornerUV(ic);
                const auto vertex = [&](const Vec3& position, const Vec3& normal, const Vec2& uv) {
                    return SceneVertex{position.x, position.y, position.z, normal.x, normal.y,
                                       normal.z, uv.x, uv.y, batch.tint.x, batch.tint.y,
                                       batch.tint.z};
                };
                batch.vertices.push_back(vertex(wa, normalA, uva));
                batch.vertices.push_back(vertex(wb, normalB, uvb));
                batch.vertices.push_back(vertex(wc, normalC, uvc));
            }
        }
    }

    size_t totalVertices = 0;
    for (const BatchBuild& batch : builds) {
        totalVertices += batch.vertices.size();
    }
    preparedVertices_.reserve(totalVertices);
    preparedBatches_.reserve(builds.size());
    for (BatchBuild& batch : builds) {
        if (batch.vertices.empty()) {
            continue;
        }
        PreparedBatch prepared;
        prepared.firstVertex = static_cast<uint32_t>(preparedVertices_.size());
        prepared.vertexCount = static_cast<uint32_t>(batch.vertices.size());
        prepared.texture = batch.texture;
        std::memcpy(prepared.material, batch.material, sizeof(prepared.material));
        std::memcpy(prepared.material2, batch.material2, sizeof(prepared.material2));
        preparedVertices_.insert(preparedVertices_.end(),
                                 std::make_move_iterator(batch.vertices.begin()),
                                 std::make_move_iterator(batch.vertices.end()));
        preparedBatches_.push_back(prepared);
    }
    if (preparedVertices_.size() > std::numeric_limits<uint32_t>::max()) {
        LogError("Player scene has too many vertices for one GPU draw stream");
        preparedBatches_.clear();
        preparedVertices_.clear();
        return false;
    }

    struct PlayerSceneLight {
        const SceneLight* light = nullptr;
        Vec3 position{};
        Vec3 forward{0.0f, 0.0f, -1.0f};
        Vec3 right{1.0f, 0.0f, 0.0f};
        Vec3 up{0.0f, 1.0f, 0.0f};
    };
    std::vector<PlayerSceneLight> sceneLights;
    for (const SceneObject& object : scene.Objects()) {
        if (!object.light.has_value()) {
            continue;
        }
        PlayerSceneLight item;
        item.light = &*object.light;
        const Mat4 world = scene.WorldMatrix(object.id);
        item.position = {world.m[0][3], world.m[1][3], world.m[2][3]};
        item.right = NormalizeOr({world.m[0][0], world.m[1][0], world.m[2][0]},
                                 {1.0f, 0.0f, 0.0f});
        item.up = NormalizeOr({world.m[0][1], world.m[1][1], world.m[2][1]},
                              {0.0f, 1.0f, 0.0f});
        // Like Unity lights, emission runs along the Transform's local -Z.
        item.forward = NormalizeOr({-world.m[0][2], -world.m[1][2], -world.m[2][2]},
                                   {0.0f, 0.0f, -1.0f});
        sceneLights.push_back(item);
    }
    const size_t lightCount = sceneLights.size();
    preparedLights_.resize(lightCount);
    for (size_t i = 0; i < lightCount; ++i) {
        const PlayerSceneLight& item = sceneLights[i];
        const SceneLight& light = *item.light;
        PreparedLight& data = preparedLights_[i];
        data.colorIntensity[0] = light.color.x;
        data.colorIntensity[1] = light.color.y;
        data.colorIntensity[2] = light.color.z;
        data.colorIntensity[3] = light.intensity;
        data.positionType[0] = item.position.x;
        data.positionType[1] = item.position.y;
        data.positionType[2] = item.position.z;
        data.positionType[3] = static_cast<float>(light.type);
        data.forwardShadow[0] = item.forward.x;
        data.forwardShadow[1] = item.forward.y;
        data.forwardShadow[2] = item.forward.z;
        data.forwardShadow[3] = static_cast<float>(light.shadowType);
        data.lightParams[0] = light.range;
        data.lightParams[1] = light.spotAngle;
        data.lightParams[2] = light.innerSpotAngle;
        data.lightParams[3] = light.indirectMultiplier;
        data.areaParams[0] = light.areaWidth;
        data.areaParams[1] = light.areaHeight;
        data.areaParams[2] = light.areaRadius;
        data.areaParams[3] = static_cast<float>(light.areaShape);
        data.shadowParams[0] = light.shadowStrength;
        data.shadowParams[1] = light.shadowBias;
        data.shadowParams[2] = light.shadowNormalBias;
        data.shadowParams[3] = light.shadowNearPlane;
        data.areaRight[0] = item.right.x;
        data.areaRight[1] = item.right.y;
        data.areaRight[2] = item.right.z;
        data.areaRight[3] = -1.0f;
        data.areaUp[0] = item.up.x;
        data.areaUp[1] = item.up.y;
        data.areaUp[2] = item.up.z;
        data.areaUp[3] = 0.0f;
    }
    preparedLightInfo_[0] = static_cast<float>(preparedLights_.size());

    // Allocate shadow-map layers in scene order. Point lights need six faces;
    // directional and spot lights use one. Area lights never cast shadows,
    // matching the editor viewport.
    uint32_t nextShadowLayer = 0;
    const bool hasCasterGeometry = !casterWorldPoints.empty();
    for (size_t i = 0; i < preparedLights_.size(); ++i) {
        PreparedLight& data = preparedLights_[i];
        const SceneLight& light = *sceneLights[i].light;
        if (!(light.intensity > 0.0f) || light.type == SceneLightType::Area ||
            light.shadowType == SceneShadowType::NoShadows || !(light.shadowStrength > 0.0f) ||
            !hasCasterGeometry) {
            continue;
        }
        const uint32_t layerCount = light.type == SceneLightType::Point ? 6u : 1u;

        const Vec3 forward = NormalizeOr({data.forwardShadow[0], data.forwardShadow[1],
                                          data.forwardShadow[2]},
                                         {0.0f, 0.0f, -1.0f});
        bool built = false;
        if (light.type == SceneLightType::Directional) {
            Vec3 right{};
            Vec3 up{};
            BuildLightBasis(forward, right, up);
            float minX = std::numeric_limits<float>::infinity();
            float maxX = -std::numeric_limits<float>::infinity();
            float minY = minX;
            float maxY = maxX;
            float minZ = minX;
            float maxZ = maxX;
            for (const Vec3& point : casterWorldPoints) {
                const float x = Dot3(right, point);
                const float y = Dot3(up, point);
                const float z = Dot3(forward, point);
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minY = std::min(minY, y);
                maxY = std::max(maxY, y);
                minZ = std::min(minZ, z);
                maxZ = std::max(maxZ, z);
            }
            if (std::isfinite(minX) && maxX > minX && maxY > minY) {
                const float centerX = (minX + maxX) * 0.5f;
                const float centerY = (minY + maxY) * 0.5f;
                const float padding =
                    std::max(0.02f, 0.02f * std::max(maxX - minX, maxY - minY));
                const float halfWidth = (maxX - minX) * 0.5f + padding;
                const float halfHeight = (maxY - minY) * 0.5f + padding;
                const float depthPadding = std::max(0.05f, 0.05f * (maxZ - minZ));
                const float nearPlane = minZ - depthPadding;
                const float farPlane = maxZ + depthPadding;
                if (farPlane > nearPlane + 0.001f) {
                    float projection[16]{};
                    projection[0] = 1.0f / halfWidth;
                    projection[3] = -centerX / halfWidth;
                    projection[5] = -1.0f / halfHeight;
                    projection[7] = centerY / halfHeight;
                    projection[10] = 1.0f / (farPlane - nearPlane);
                    projection[11] = -nearPlane / (farPlane - nearPlane);
                    projection[15] = 1.0f;
                    BuildShadowViewProjection({}, right, up, forward, projection,
                                              data.shadowMatrices[0]);
                    const float tMin =
                        std::max(0.0005f, std::max(0.0f, light.shadowBias) * 0.01f);
                    data.shadowParams[3] = nearPlane;
                    data.shadowDepth[0] = farPlane;
                    data.shadowDepth[1] = tMin / (farPlane - nearPlane);
                    built = true;
                }
            }
        } else {
            const float nearPlane = std::max(0.01f, light.shadowNearPlane);
            const float farPlane = light.range;
            if (farPlane > nearPlane + 0.001f) {
                float projection[16]{};
                if (light.type == SceneLightType::Spot) {
                    const float halfAngle =
                        std::clamp(light.spotAngle, 1.0f, 179.0f) * 0.5f * kPi / 180.0f;
                    const float tanHalf = std::tan(halfAngle);
                    if (tanHalf > 1.0e-5f) {
                        projection[0] = 1.0f / tanHalf;
                        projection[5] = -1.0f / tanHalf;
                        projection[10] = farPlane / (farPlane - nearPlane);
                        projection[11] = -(farPlane * nearPlane) / (farPlane - nearPlane);
                        projection[14] = 1.0f;
                        BuildShadowViewProjection(sceneLights[i].position, sceneLights[i].right,
                                                  sceneLights[i].up, forward, projection,
                                                  data.shadowMatrices[0]);
                        built = true;
                    }
                } else if (light.type == SceneLightType::Point) {
                    projection[0] = 1.0f;
                    projection[5] = -1.0f;
                    projection[10] = farPlane / (farPlane - nearPlane);
                    projection[11] = -(farPlane * nearPlane) / (farPlane - nearPlane);
                    projection[14] = 1.0f;
                    const Vec3 faceDirections[6] = {
                        {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f},
                        {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
                        {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f},
                    };
                    for (int face = 0; face < 6; ++face) {
                        Vec3 faceRight{};
                        Vec3 faceUp{};
                        BuildLightBasis(faceDirections[face], faceRight, faceUp);
                        BuildShadowViewProjection(sceneLights[i].position, faceRight, faceUp,
                                                  faceDirections[face], projection,
                                                  data.shadowMatrices[face]);
                    }
                    built = true;
                }
                if (built) {
                    data.shadowParams[3] = nearPlane;
                    data.shadowDepth[0] = farPlane;
                    data.shadowDepth[1] = 0.0f;
                }
            }
        }
        if (!built) {
            continue;
        }
        data.areaRight[3] = static_cast<float>(nextShadowLayer);
        data.areaUp[3] = static_cast<float>(layerCount);
        nextShadowLayer += layerCount;
    }
    preparedShadowLayerCount_ = nextShadowLayer;

    // Light storage and shadow-map layer count follow the scene. Grow each
    // frame slot when the current scene needs more capacity than last time.
    // Vulkan's maxImageArrayLayers is the only layer-count ceiling.
    for (FrameResources& frame : frames_) {
        if (!EnsureLightBufferCapacity(frame, preparedLights_.size()) ||
            !EnsureShadowMapCapacity(frame, std::max(1u, preparedShadowLayerCount_))) {
            return false;
        }
    }

    BuildViewProjection(camera, static_cast<float>(width) / static_cast<float>(height),
                        preparedViewProjection_);
    if (camera.perspective) {
        preparedCamera_[0] = camera.eye.x;
        preparedCamera_[1] = camera.eye.y;
        preparedCamera_[2] = camera.eye.z;
        preparedCamera_[3] = 1.0f;
    } else {
        // Orthographic projection has no eye position; the editor uses the
        // camera's toward-viewer direction for its fallback rim/specular term.
        preparedCamera_[0] = -camera.forward.x;
        preparedCamera_[1] = -camera.forward.y;
        preparedCamera_[2] = -camera.forward.z;
        preparedCamera_[3] = 0.0f;
    }
    preparedBackground_[0] = std::clamp(camera.background.x, 0.0f, 1.0f);
    preparedBackground_[1] = std::clamp(camera.background.y, 0.0f, 1.0f);
    preparedBackground_[2] = std::clamp(camera.background.z, 0.0f, 1.0f);
    preparedBackground_[3] = 1.0f;

    PruneUnusedTextures();
    prepared_ = true;
    return true;
}

bool GpuSceneRenderer::RecordFrame(VkCommandBuffer commandBuffer, uint32_t frameIndex,
                                   VkImageView* colorView) {
    if (colorView) {
        *colorView = VK_NULL_HANDLE;
    }
    if (!prepared_ || !initialized_ || commandBuffer == VK_NULL_HANDLE ||
        frameIndex >= kFramesInFlight) {
        return false;
    }
    FrameResources& frame = frames_[frameIndex];

    if (!preparedVertices_.empty()) {
        const size_t bytes = preparedVertices_.size() * sizeof(SceneVertex);
        if (!EnsureVertexCapacity(frame, bytes)) {
            return false;
        }
        std::memcpy(frame.vertexMapped, preparedVertices_.data(), bytes);
    }
    if (frame.lightMapped != nullptr && !preparedLights_.empty()) {
        std::memcpy(frame.lightMapped, preparedLights_.data(),
                    preparedLights_.size() * sizeof(PreparedLight));
    }

    ScenePushConstants push{};
    std::memcpy(push.viewProjection, preparedViewProjection_, sizeof(push.viewProjection));
    std::memcpy(push.camera, preparedCamera_, sizeof(push.camera));
    std::memcpy(push.lightInfo, preparedLightInfo_, sizeof(push.lightInfo));

    // Shadow maps are cleared, filled with the scene's world-space triangles
    // and left in SHADER_READ_ONLY for the main scene pass. Only allocated
    // layers are touched; point lights consume six consecutive layers.
    if (preparedShadowLayerCount_ > 0 && !preparedVertices_.empty()) {
        VkClearValue depthClear{};
        depthClear.depthStencil.depth = 1.0f;
        VkViewport shadowViewport{};
        shadowViewport.width = static_cast<float>(kShadowMapSize);
        shadowViewport.height = static_cast<float>(kShadowMapSize);
        shadowViewport.minDepth = 0.0f;
        shadowViewport.maxDepth = 1.0f;
        VkRect2D shadowScissor{{0, 0}, {kShadowMapSize, kShadowMapSize}};
        const VkDeviceSize vertexOffset = 0;
        const uint32_t totalVertexCount = static_cast<uint32_t>(preparedVertices_.size());
        for (const PreparedLight& light : preparedLights_) {
            const int layerBase = static_cast<int>(light.areaRight[3] + 0.5f);
            const int layerCount = static_cast<int>(light.areaUp[3] + 0.5f);
            if (layerBase < 0 || layerCount <= 0) {
                continue;
            }
            for (int face = 0; face < layerCount; ++face) {
                const int layer = layerBase + face;
                if (layer < 0 || layer >= static_cast<int>(frame.shadowFramebuffers.size())) {
                    continue;
                }
                VkRenderPassBeginInfo begin{};
                begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
                begin.renderPass = shadowRenderPass_;
                begin.framebuffer = frame.shadowFramebuffers[static_cast<size_t>(layer)];
                begin.renderArea = shadowScissor;
                begin.clearValueCount = 1;
                begin.pClearValues = &depthClear;
                vkCmdBeginRenderPass(commandBuffer, &begin, VK_SUBPASS_CONTENTS_INLINE);
                vkCmdSetViewport(commandBuffer, 0, 1, &shadowViewport);
                vkCmdSetScissor(commandBuffer, 0, 1, &shadowScissor);
                vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                  shadowPipeline_);
                vkCmdBindVertexBuffers(commandBuffer, 0, 1, &frame.vertexBuffer,
                                       &vertexOffset);
                vkCmdPushConstants(commandBuffer, shadowPipelineLayout_,
                                   VK_SHADER_STAGE_VERTEX_BIT, 0, 64,
                                   light.shadowMatrices[face]);
                vkCmdDraw(commandBuffer, totalVertexCount, 1, 0, 0);
                vkCmdEndRenderPass(commandBuffer);
            }
        }
        VkImageMemoryBarrier shadowBarrier{};
        shadowBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        shadowBarrier.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        shadowBarrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        shadowBarrier.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        shadowBarrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        shadowBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        shadowBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        shadowBarrier.image = frame.shadowImage;
        shadowBarrier.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0,
                                          preparedShadowLayerCount_};
        vkCmdPipelineBarrier(commandBuffer,
                             VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                 VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0,
                             nullptr, 1, &shadowBarrier);
    }

    VkClearValue clears[2]{};
    std::memcpy(clears[0].color.float32, preparedBackground_, sizeof(preparedBackground_));
    clears[1].depthStencil.depth = 1.0f;

    const VkExtent2D extent = frame.extent;
    VkRenderPassBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    begin.framebuffer = frame.framebuffer;
    begin.renderPass = renderPass_;
    begin.renderArea = {{0, 0}, extent};
    begin.clearValueCount = 2;
    begin.pClearValues = clears;
    vkCmdBeginRenderPass(commandBuffer, &begin, VK_SUBPASS_CONTENTS_INLINE);
    if (!preparedBatches_.empty()) {
        VkViewport viewport{};
        viewport.width = static_cast<float>(extent.width);
        viewport.height = static_cast<float>(extent.height);
        viewport.minDepth = 0.0f;
        viewport.maxDepth = 1.0f;
        VkRect2D scissor{{0, 0}, extent};
        vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
        vkCmdSetScissor(commandBuffer, 0, 1, &scissor);
        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(commandBuffer, 0, 1, &frame.vertexBuffer, &offset);
        if (frame.lightingSet != VK_NULL_HANDLE) {
            vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                    pipelineLayout_, 1, 1, &frame.lightingSet, 0, nullptr);
        }
        for (const PreparedBatch& batch : preparedBatches_) {
            if (batch.vertexCount == 0 || batch.texture == nullptr ||
                batch.texture->descriptorSet == VK_NULL_HANDLE) {
                continue;
            }
            std::memcpy(push.material, batch.material, sizeof(push.material));
            std::memcpy(push.material2, batch.material2, sizeof(push.material2));
            vkCmdPushConstants(commandBuffer, pipelineLayout_,
                               VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                               sizeof(push), &push);
            vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                    pipelineLayout_, 0, 1, &batch.texture->descriptorSet, 0,
                                    nullptr);
            vkCmdDraw(commandBuffer, batch.vertexCount, 1, batch.firstVertex, 0);
        }
    }
    vkCmdEndRenderPass(commandBuffer);

    // The UI composite samples this image in a later render pass of the same
    // command buffer. Make the color attachment writes visible to fragment
    // shader reads and keep the image in its render-pass final layout.
    VkImageMemoryBarrier toComposite{};
    toComposite.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toComposite.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    toComposite.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toComposite.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    toComposite.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    toComposite.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toComposite.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toComposite.image = frame.colorImage;
    toComposite.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &toComposite);
    if (colorView) {
        *colorView = frame.colorView;
    }
    prepared_ = false;

    return true;
}

bool GpuSceneRenderer::CapturePng(uint32_t frameIndex, const std::filesystem::path& path,
                                  std::string* error) {
    if (frameIndex >= frames_.size() || frames_[frameIndex].colorImage == VK_NULL_HANDLE ||
        frames_[frameIndex].extent.width == 0 || frames_[frameIndex].extent.height == 0) {
        if (error) *error = "没有可保存的 GPU 场景帧";
        return false;
    }
    const FrameResources& frame = frames_[frameIndex];
    const VkDeviceSize size =
        static_cast<VkDeviceSize>(frame.extent.width) * frame.extent.height * 4u;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* mapped = nullptr;
    auto release = [&]() {
        if (mapped) vkUnmapMemory(context_.device, memory);
        if (buffer) vkDestroyBuffer(context_.device, buffer, nullptr);
        if (memory) vkFreeMemory(context_.device, memory, nullptr);
    };
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = size;
    bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (vkCreateBuffer(context_.device, &bufferInfo, nullptr, &buffer) != VK_SUCCESS) {
        if (error) *error = "无法创建 GPU 截图回读缓冲";
        return false;
    }
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(context_.device, buffer, &requirements);
    VkMemoryAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocate.allocationSize = requirements.size;
    allocate.memoryTypeIndex =
        context_.FindMemoryType(requirements.memoryTypeBits,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (vkAllocateMemory(context_.device, &allocate, nullptr, &memory) != VK_SUCCESS) {
        release();
        if (error) *error = "无法分配 GPU 截图回读内存";
        return false;
    }
    vkBindBufferMemory(context_.device, buffer, memory, 0);
    if (vkMapMemory(context_.device, memory, 0, size, 0, &mapped) != VK_SUCCESS) {
        mapped = nullptr;
        release();
        if (error) *error = "无法映射 GPU 截图回读内存";
        return false;
    }
    VkCommandBuffer command = context_.BeginSingleTimeCommands();
    VkImageMemoryBarrier toCopy{};
    toCopy.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toCopy.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toCopy.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    toCopy.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    toCopy.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    toCopy.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toCopy.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toCopy.image = frame.colorImage;
    toCopy.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toCopy);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {frame.extent.width, frame.extent.height, 1};
    vkCmdCopyImageToBuffer(command, frame.colorImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           buffer, 1, &copy);
    VkImageMemoryBarrier toSample = toCopy;
    toSample.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    toSample.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toSample.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    toSample.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &toSample);
    context_.EndSingleTimeCommands(command);

    const int written = stbi_write_png(platform::PathToUtf8(path).c_str(),
                                       static_cast<int>(frame.extent.width),
                                       static_cast<int>(frame.extent.height), 4, mapped,
                                       static_cast<int>(frame.extent.width * 4));
    release();
    if (written == 0) {
        if (error) *error = "无法写入 GPU 场景截图：" + platform::PathToUtf8(path);
        return false;
    }
    return true;
}

void GpuSceneRenderer::DestroyFrameResources(FrameResources& frame) {
    if (context_.device == VK_NULL_HANDLE) {
        frame = FrameResources{};
        return;
    }
    const VkDevice device = context_.device;
    if (frame.framebuffer) vkDestroyFramebuffer(device, frame.framebuffer, nullptr);
    for (VkFramebuffer shadowFramebuffer : frame.shadowFramebuffers) {
        if (shadowFramebuffer) vkDestroyFramebuffer(device, shadowFramebuffer, nullptr);
    }
    for (VkImageView layerView : frame.shadowLayerViews) {
        if (layerView) vkDestroyImageView(device, layerView, nullptr);
    }
    if (frame.shadowView) vkDestroyImageView(device, frame.shadowView, nullptr);
    if (frame.shadowImage) vkDestroyImage(device, frame.shadowImage, nullptr);
    if (frame.shadowMemory) vkFreeMemory(device, frame.shadowMemory, nullptr);
    if (frame.colorView) vkDestroyImageView(device, frame.colorView, nullptr);
    if (frame.depthView) vkDestroyImageView(device, frame.depthView, nullptr);
    if (frame.colorImage) vkDestroyImage(device, frame.colorImage, nullptr);
    if (frame.depthImage) vkDestroyImage(device, frame.depthImage, nullptr);
    if (frame.colorMemory) vkFreeMemory(device, frame.colorMemory, nullptr);
    if (frame.depthMemory) vkFreeMemory(device, frame.depthMemory, nullptr);
    if (frame.vertexMapped) vkUnmapMemory(device, frame.vertexMemory);
    if (frame.vertexBuffer) vkDestroyBuffer(device, frame.vertexBuffer, nullptr);
    if (frame.vertexMemory) vkFreeMemory(device, frame.vertexMemory, nullptr);
    if (frame.lightingSet && descriptorPool_ != VK_NULL_HANDLE) {
        vkFreeDescriptorSets(device, descriptorPool_, 1, &frame.lightingSet);
    }
    if (frame.lightMapped) vkUnmapMemory(device, frame.lightMemory);
    if (frame.lightBuffer) vkDestroyBuffer(device, frame.lightBuffer, nullptr);
    if (frame.lightMemory) vkFreeMemory(device, frame.lightMemory, nullptr);
    frame = FrameResources{};
}

void GpuSceneRenderer::Shutdown() {
    if (context_.device == VK_NULL_HANDLE) {
        frames_.clear();
        textures_.clear();
        preparedLights_.clear();
        prepared_ = false;
        return;
    }
    vkDeviceWaitIdle(context_.device);
    for (FrameResources& frame : frames_) {
        DestroyFrameResources(frame);
    }
    frames_.clear();
    for (auto& entry : textures_) {
        DestroyTextureEntry(*entry.second);
    }
    textures_.clear();
    usedTextures_.clear();
    preparedVertices_.clear();
    preparedBatches_.clear();
    preparedLights_.clear();
    prepared_ = false;
    solidTexture_.reset();
    previewTexture_.reset();

    if (descriptorPool_) {
        vkDestroyDescriptorPool(context_.device, descriptorPool_, nullptr);
        descriptorPool_ = VK_NULL_HANDLE;
    }
    if (sampler_) {
        vkDestroySampler(context_.device, sampler_, nullptr);
        sampler_ = VK_NULL_HANDLE;
    }
    if (shadowSampler_) {
        vkDestroySampler(context_.device, shadowSampler_, nullptr);
        shadowSampler_ = VK_NULL_HANDLE;
    }
    if (pipeline_) vkDestroyPipeline(context_.device, pipeline_, nullptr);
    if (pipelineLayout_) vkDestroyPipelineLayout(context_.device, pipelineLayout_, nullptr);
    if (shadowPipeline_) vkDestroyPipeline(context_.device, shadowPipeline_, nullptr);
    if (shadowPipelineLayout_)
        vkDestroyPipelineLayout(context_.device, shadowPipelineLayout_, nullptr);
    if (shadowRenderPass_)
        vkDestroyRenderPass(context_.device, shadowRenderPass_, nullptr);
    if (descriptorSetLayout_)
        vkDestroyDescriptorSetLayout(context_.device, descriptorSetLayout_, nullptr);
    if (lightingSetLayout_)
        vkDestroyDescriptorSetLayout(context_.device, lightingSetLayout_, nullptr);
    if (renderPass_) vkDestroyRenderPass(context_.device, renderPass_, nullptr);
    pipeline_ = VK_NULL_HANDLE;
    pipelineLayout_ = VK_NULL_HANDLE;
    shadowPipeline_ = VK_NULL_HANDLE;
    shadowPipelineLayout_ = VK_NULL_HANDLE;
    shadowRenderPass_ = VK_NULL_HANDLE;
    descriptorSetLayout_ = VK_NULL_HANDLE;
    lightingSetLayout_ = VK_NULL_HANDLE;
    renderPass_ = VK_NULL_HANDLE;
    initialized_ = false;
}
