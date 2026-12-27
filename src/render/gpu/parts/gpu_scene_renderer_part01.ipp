namespace {

constexpr size_t kMinVertexBytes = 256u * 1024u;
constexpr uint32_t kMaxTextureEntries = 128u;
constexpr size_t kTextureSoftLimit = 64u;

struct ScenePushConstants {
    float viewProjection[16]; // column-major for GLSL
    float camera[4];          // perspective: eye.xyz + 1; ortho: toward-viewer xyz + 0
    float lightInfo[4];       // x = scene light count
    float material[4];        // metallic, smoothness, emission.r, emission.g
    float material2[4];       // emission.b, reserved...
};
static_assert(sizeof(ScenePushConstants) == 128, "push constants must stay within 128 bytes");

Vec3 Add3(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Sub3(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Scale3(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }
float Dot3(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross3(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 Normalize3(const Vec3& v) {
    const float length = std::sqrt(Dot3(v, v));
    return length > 1.0e-12f ? Scale3(v, 1.0f / length) : Vec3{};
}

Vec3 WorldPoint(const Mat4& m, const Vec3& p) {
    return {m.m[0][0] * p.x + m.m[0][1] * p.y + m.m[0][2] * p.z + m.m[0][3],
            m.m[1][0] * p.x + m.m[1][1] * p.y + m.m[1][2] * p.z + m.m[1][3],
            m.m[2][0] * p.x + m.m[2][1] * p.y + m.m[2][2] * p.z + m.m[2][3]};
}

float Determinant3(const Mat4& m) {
    return m.m[0][0] * (m.m[1][1] * m.m[2][2] - m.m[1][2] * m.m[2][1]) -
           m.m[0][1] * (m.m[1][0] * m.m[2][2] - m.m[1][2] * m.m[2][0]) +
           m.m[0][2] * (m.m[1][0] * m.m[2][1] - m.m[1][1] * m.m[2][0]);
}

void MulRowMajor(const float a[16], const float b[16], float out[16]) {
    float result[16]{};
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a[row * 4 + k] * b[k * 4 + col];
            }
            result[row * 4 + col] = sum;
        }
    }
    std::memcpy(out, result, sizeof(result));
}

void BuildViewProjection(const GpuSceneCamera& camera, float aspect,
                         float columnMajor[16]) {
    const float r[3] = {camera.right.x, camera.right.y, camera.right.z};
    const float u[3] = {camera.up.x, camera.up.y, camera.up.z};
    const float f[3] = {camera.forward.x, camera.forward.y, camera.forward.z};
    const float view[16] = {
        r[0], r[1], r[2], -Dot3(camera.right, camera.eye),
        u[0], u[1], u[2], -Dot3(camera.up, camera.eye),
        f[0], f[1], f[2], -Dot3(camera.forward, camera.eye),
        0.0f, 0.0f, 0.0f, 1.0f,
    };
    float projection[16]{};
    const float nearPlane = std::max(camera.nearPlane, 1.0e-4f);
    const float farPlane = std::max(camera.farPlane, nearPlane + 1.0e-4f);
    if (camera.perspective) {
        const float tanHalf = std::max(camera.tanHalfFov, 1.0e-4f);
        projection[0] = 1.0f / (tanHalf * aspect);
        projection[5] = -1.0f / tanHalf;
        projection[10] = farPlane / (farPlane - nearPlane);
        projection[11] = -(farPlane * nearPlane) / (farPlane - nearPlane);
        projection[14] = 1.0f;
    } else {
        const float ortho = std::max(camera.orthoSize, 1.0e-4f);
        projection[0] = 1.0f / (ortho * aspect);
        projection[5] = -1.0f / ortho;
        projection[10] = 1.0f / (farPlane - nearPlane);
        projection[11] = -nearPlane / (farPlane - nearPlane);
        projection[15] = 1.0f;
    }
    float rowMajor[16]{};
    MulRowMajor(projection, view, rowMajor);
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            columnMajor[col * 4 + row] = rowMajor[row * 4 + col];
        }
    }
}

void StoreColumnMajor(const float rowMajor[16], float columnMajor[16]) {
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            columnMajor[col * 4 + row] = rowMajor[row * 4 + col];
        }
    }
}

// Builds an orthonormal camera basis around a light's emission axis. Scene
// geometry is Z-up, so +Z is the natural up reference except for near-vertical
// lights.
void BuildLightBasis(const Vec3& forward, Vec3& right, Vec3& up) {
    Vec3 reference = std::fabs(forward.z) < 0.999f ? Vec3{0.0f, 0.0f, 1.0f}
                                                    : Vec3{0.0f, 1.0f, 0.0f};
    right = Normalize3(Cross3(forward, reference));
    if (Dot3(right, right) < 0.5f) {
        right = Normalize3(Cross3(forward, Vec3{1.0f, 0.0f, 0.0f}));
    }
    up = Normalize3(Cross3(right, forward));
    if (Dot3(up, up) < 0.5f) {
        up = {0.0f, 0.0f, 1.0f};
    }
}

// `projectionRowMajor` is built with the same flipped-Y convention as
// BuildViewProjection: y_ndc = -y_view / size. The light view is then combined
// and transposed to the column-major layout consumed by GLSL.
void BuildShadowViewProjection(const Vec3& eye, const Vec3& right, const Vec3& up,
                               const Vec3& forward, const float projectionRowMajor[16],
                               float outColumnMajor[16]) {
    const float view[16] = {
        right.x, right.y, right.z, -Dot3(right, eye),
        up.x, up.y, up.z, -Dot3(up, eye),
        forward.x, forward.y, forward.z, -Dot3(forward, eye),
        0.0f, 0.0f, 0.0f, 1.0f,
    };
    float rowMajor[16]{};
    MulRowMajor(projectionRowMajor, view, rowMajor);
    StoreColumnMajor(rowMajor, outColumnMajor);
}

Vec3 NormalizeOr(const Vec3& value, const Vec3& fallback) {
    const Vec3 normalized = Normalize3(value);
    return Dot3(normalized, normalized) > 0.5f ? normalized : fallback;
}

std::vector<int> BuildFaceRendererOwners(const SceneObject& object) {
    if (!object.mesh.has_value() || object.meshRenderers.empty()) {
        return {};
    }
    const size_t polygonCount = object.mesh->polygons.size();
    std::vector<int> owners(polygonCount, 0);
    std::vector<bool> claimed(polygonCount, false);
    for (size_t renderer = 0; renderer < object.meshRenderers.size(); ++renderer) {
        for (uint32_t face : object.meshRenderers[renderer].faces) {
            if (face < polygonCount && !claimed[face]) {
                claimed[face] = true;
                owners[face] = static_cast<int>(renderer);
            }
        }
    }
    return owners;
}

Vec3 PolygonWorldNormal(const SceneMesh& mesh, const std::vector<uint32_t>& polygon,
                        const Mat4& world, float determinantSign) {
    Vec3 normal{};
    const size_t count = polygon.size();
    for (size_t i = 0; i < count; ++i) {
        const uint32_t cornerA = polygon[i];
        const uint32_t cornerB = polygon[(i + 1) % count];
        if (cornerA >= mesh.vertices.size() || cornerB >= mesh.vertices.size()) {
            return {};
        }
        const Vec3 a = WorldPoint(world, mesh.vertices[cornerA]);
        const Vec3 b = WorldPoint(world, mesh.vertices[cornerB]);
        normal.x += (a.y - b.y) * (a.z + b.z);
        normal.y += (a.z - b.z) * (a.x + b.x);
        normal.z += (a.x - b.x) * (a.y + b.y);
    }
    return Normalize3(Scale3(normal, determinantSign));
}

} // namespace

GpuSceneRenderer::GpuSceneRenderer(VulkanContext& context) : context_(context) {}

GpuSceneRenderer::~GpuSceneRenderer() { Shutdown(); }

bool GpuSceneRenderer::Initialize() {
    if (context_.device == VK_NULL_HANDLE) {
        LogError("GPU scene renderer needs an initialized Vulkan device");
        return false;
    }
    if (initialized_) {
        return true;
    }

    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo setLayoutInfo{};
    setLayoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    setLayoutInfo.bindingCount = 1;
    setLayoutInfo.pBindings = &binding;
    if (vkCreateDescriptorSetLayout(context_.device, &setLayoutInfo, nullptr,
                                    &descriptorSetLayout_) != VK_SUCCESS) {
        LogError("Could not create the player scene material descriptor layout");
        Shutdown();
        return false;
    }

    VkDescriptorSetLayoutBinding lightingBindings[2]{};
    lightingBindings[0].binding = 0;
    lightingBindings[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    lightingBindings[0].descriptorCount = 1;
    lightingBindings[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    lightingBindings[1].binding = 1;
    lightingBindings[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    lightingBindings[1].descriptorCount = 1;
    lightingBindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo lightingLayoutInfo{};
    lightingLayoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    lightingLayoutInfo.bindingCount = 2;
    lightingLayoutInfo.pBindings = lightingBindings;
    if (vkCreateDescriptorSetLayout(context_.device, &lightingLayoutInfo, nullptr,
                                    &lightingSetLayout_) != VK_SUCCESS) {
        LogError("Could not create the player scene lighting descriptor layout");
        Shutdown();
        return false;
    }

    VkDescriptorPoolSize poolSizes[2]{};
    poolSizes[0].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSizes[0].descriptorCount = kMaxTextureEntries + kFramesInFlight;
    poolSizes[1].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    poolSizes[1].descriptorCount = kFramesInFlight;
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    poolInfo.maxSets = kMaxTextureEntries + kFramesInFlight;
    poolInfo.poolSizeCount = 2;
    poolInfo.pPoolSizes = poolSizes;
    if (vkCreateDescriptorPool(context_.device, &poolInfo, nullptr, &descriptorPool_) !=
        VK_SUCCESS) {
        LogError("Could not create the player scene material descriptor pool");
        Shutdown();
        return false;
    }

    VkSamplerCreateInfo samplerInfo{};
    samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    samplerInfo.magFilter = VK_FILTER_LINEAR;
    samplerInfo.minFilter = VK_FILTER_LINEAR;
    samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.anisotropyEnable = VK_FALSE;
    samplerInfo.compareEnable = VK_FALSE;
    samplerInfo.borderColor = VK_BORDER_COLOR_INT_TRANSPARENT_BLACK;
    samplerInfo.unnormalizedCoordinates = VK_FALSE;
    if (vkCreateSampler(context_.device, &samplerInfo, nullptr, &sampler_) != VK_SUCCESS) {
        LogError("Could not create the player scene material sampler");
        Shutdown();
        return false;
    }

    VkSamplerCreateInfo shadowSamplerInfo = samplerInfo;
    shadowSamplerInfo.compareEnable = VK_TRUE;
    shadowSamplerInfo.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    shadowSamplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    shadowSamplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    shadowSamplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(context_.device, &shadowSamplerInfo, nullptr, &shadowSampler_) !=
        VK_SUCCESS) {
        LogError("Could not create the player scene shadow sampler");
        Shutdown();
        return false;
    }

    frames_.resize(kFramesInFlight);
    solidTexture_ = MakeSceneTextureFromRGBA("PlayerSolidWhite", 1, 1,
                                             std::vector<uint8_t>{255, 255, 255, 255});
    previewTexture_ = MakeBuiltinSceneTexture("uv_grid");
    if (!solidTexture_ || !previewTexture_) {
        LogError("Could not create the player scene fallback textures");
        Shutdown();
        return false;
    }

    if (!CreateRenderPass() || !CreatePipeline() || !CreateShadowRenderPass() ||
        !CreateShadowPipeline()) {
        Shutdown();
        return false;
    }
    initialized_ = true;
    return true;
}

bool GpuSceneRenderer::CreateRenderPass() {
    VkAttachmentDescription attachments[2]{};
    attachments[0].format = VK_FORMAT_R8G8B8A8_UNORM;
    attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[0].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    attachments[1].format = VK_FORMAT_D32_SFLOAT;
    attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colorRef{};
    colorRef.attachment = 0;
    colorRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkAttachmentReference depthRef{};
    depthRef.attachment = 1;
    depthRef.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorRef;
    subpass.pDepthStencilAttachment = &depthRef;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                              VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                              VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                               VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    info.attachmentCount = 2;
    info.pAttachments = attachments;
    info.subpassCount = 1;
    info.pSubpasses = &subpass;
    info.dependencyCount = 1;
    info.pDependencies = &dependency;
    if (vkCreateRenderPass(context_.device, &info, nullptr, &renderPass_) != VK_SUCCESS) {
        LogError("Could not create the player GPU scene render pass");
        return false;
    }
    return true;
}

bool GpuSceneRenderer::CreatePipeline() {
    VkShaderModule vertexModule =
        [&]() {
            VkShaderModuleCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
            info.codeSize = sizeof(kPlayerSceneVertSpirv);
            info.pCode = reinterpret_cast<const uint32_t*>(kPlayerSceneVertSpirv);
            VkShaderModule module = VK_NULL_HANDLE;
            if (vkCreateShaderModule(context_.device, &info, nullptr, &module) != VK_SUCCESS) {
                return static_cast<VkShaderModule>(VK_NULL_HANDLE);
            }
            return module;
        }();
    VkShaderModule fragmentModule =
        [&]() {
            VkShaderModuleCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
            info.codeSize = sizeof(kPlayerSceneFragSpirv);
            info.pCode = reinterpret_cast<const uint32_t*>(kPlayerSceneFragSpirv);
            VkShaderModule module = VK_NULL_HANDLE;
            if (vkCreateShaderModule(context_.device, &info, nullptr, &module) != VK_SUCCESS) {
                return static_cast<VkShaderModule>(VK_NULL_HANDLE);
            }
            return module;
        }();
    if (vertexModule == VK_NULL_HANDLE || fragmentModule == VK_NULL_HANDLE) {
        LogError("Could not create the player GPU scene shader modules");
        if (vertexModule) vkDestroyShaderModule(context_.device, vertexModule, nullptr);
        if (fragmentModule) vkDestroyShaderModule(context_.device, fragmentModule, nullptr);
        return false;
    }

    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(ScenePushConstants);
    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    const VkDescriptorSetLayout setLayouts[2] = {descriptorSetLayout_, lightingSetLayout_};
    layoutInfo.setLayoutCount = 2;
    layoutInfo.pSetLayouts = setLayouts;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;
    if (vkCreatePipelineLayout(context_.device, &layoutInfo, nullptr, &pipelineLayout_) !=
        VK_SUCCESS) {
        LogError("Could not create the player GPU scene pipeline layout");
        vkDestroyShaderModule(context_.device, vertexModule, nullptr);
        vkDestroyShaderModule(context_.device, fragmentModule, nullptr);
        return false;
    }

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(SceneVertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    VkVertexInputAttributeDescription attributes[4]{};
    attributes[0].location = 0;
    attributes[0].binding = 0;
    attributes[0].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[0].offset = offsetof(SceneVertex, px);
    attributes[1].location = 1;
    attributes[1].binding = 0;
    attributes[1].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[1].offset = offsetof(SceneVertex, nx);
    attributes[2].location = 2;
    attributes[2].binding = 0;
    attributes[2].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[2].offset = offsetof(SceneVertex, u);
    attributes[3].location = 3;
    attributes[3].binding = 0;
    attributes[3].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[3].offset = offsetof(SceneVertex, r);

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &binding;
    vertexInput.vertexAttributeDescriptionCount = 4;
    vertexInput.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_TRUE;
    depthStencil.depthWriteEnable = VK_TRUE;
    depthStencil.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                     VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo colorBlend{};
    colorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlend.attachmentCount = 1;
    colorBlend.pAttachments = &blendAttachment;
    const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT,
                                             VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexModule;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentModule;
    stages[1].pName = "main";
    VkGraphicsPipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &vertexInput;
    info.pInputAssemblyState = &inputAssembly;
    info.pViewportState = &viewportState;
    info.pRasterizationState = &rasterization;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depthStencil;
    info.pColorBlendState = &colorBlend;
    info.pDynamicState = &dynamicState;
    info.layout = pipelineLayout_;
    info.renderPass = renderPass_;
    info.subpass = 0;
    const VkResult result =
        vkCreateGraphicsPipelines(context_.device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline_);
    vkDestroyShaderModule(context_.device, vertexModule, nullptr);
    vkDestroyShaderModule(context_.device, fragmentModule, nullptr);
    if (result != VK_SUCCESS) {
        LogError("Could not create the player GPU scene pipeline (%d)", static_cast<int>(result));
        return false;
    }
    return true;
}

bool GpuSceneRenderer::CreateShadowRenderPass() {
    VkAttachmentDescription depth{};
    depth.format = VK_FORMAT_D32_SFLOAT;
    depth.samples = VK_SAMPLE_COUNT_1_BIT;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depth.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depth.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    // EnsureTargets transitions every layer to SHADER_READ_ONLY once at
    // creation. A descriptor covers the whole array, so unused layers must
    // already be in the layout named by the sampler even when no shadow light
    // ever touches them.
    depth.initialLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    depth.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    VkAttachmentReference depthRef{};
    depthRef.attachment = 0;
    depthRef.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 0;
    subpass.pDepthStencilAttachment = &depthRef;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    dependency.dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                              VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dependency.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    info.attachmentCount = 1;
    info.pAttachments = &depth;
    info.subpassCount = 1;
    info.pSubpasses = &subpass;
    info.dependencyCount = 1;
    info.pDependencies = &dependency;
    if (vkCreateRenderPass(context_.device, &info, nullptr, &shadowRenderPass_) !=
        VK_SUCCESS) {
        LogError("Could not create the player shadow-map render pass");
        return false;
    }
    return true;
}

bool GpuSceneRenderer::CreateShadowPipeline() {
    auto makeModule = [&](const unsigned char* code, size_t size) {
        VkShaderModuleCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        info.codeSize = size;
        info.pCode = reinterpret_cast<const uint32_t*>(code);
        VkShaderModule module = VK_NULL_HANDLE;
        if (vkCreateShaderModule(context_.device, &info, nullptr, &module) != VK_SUCCESS) {
            return static_cast<VkShaderModule>(VK_NULL_HANDLE);
        }
        return module;
    };
    VkShaderModule vertexModule = makeModule(kPlayerShadowVertSpirv,
                                             sizeof(kPlayerShadowVertSpirv));
    VkShaderModule fragmentModule = makeModule(kPlayerShadowFragSpirv,
                                               sizeof(kPlayerShadowFragSpirv));
    if (vertexModule == VK_NULL_HANDLE || fragmentModule == VK_NULL_HANDLE) {
        LogError("Could not create the player shadow-map shader modules");
        if (vertexModule) vkDestroyShaderModule(context_.device, vertexModule, nullptr);
        if (fragmentModule) vkDestroyShaderModule(context_.device, fragmentModule, nullptr);
        return false;
    }

    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    pushRange.offset = 0;
    pushRange.size = 64;
    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;
    if (vkCreatePipelineLayout(context_.device, &layoutInfo, nullptr,
                               &shadowPipelineLayout_) != VK_SUCCESS) {
        LogError("Could not create the player shadow-map pipeline layout");
        vkDestroyShaderModule(context_.device, vertexModule, nullptr);
        vkDestroyShaderModule(context_.device, fragmentModule, nullptr);
        return false;
    }

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(SceneVertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    VkVertexInputAttributeDescription positionAttribute{};
    positionAttribute.location = 0;
    positionAttribute.binding = 0;
    positionAttribute.format = VK_FORMAT_R32G32B32_SFLOAT;
    positionAttribute.offset = offsetof(SceneVertex, px);
    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &binding;
    vertexInput.vertexAttributeDescriptionCount = 1;
    vertexInput.pVertexAttributeDescriptions = &positionAttribute;
    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.lineWidth = 1.0f;
    // Slope-scaled depth bias is required because the player uses shadow maps,
    // while the editor ray-casts exact geometry. Without it a sloped receiver
    // partially occludes itself across neighbouring shadow texels (acne).
    rasterization.depthBiasEnable = VK_TRUE;
    rasterization.depthBiasConstantFactor = 1.0f;
    rasterization.depthBiasSlopeFactor = 1.5f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_TRUE;
    depthStencil.depthWriteEnable = VK_TRUE;
    depthStencil.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendStateCreateInfo colorBlend{};
    colorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT,
                                             VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexModule;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentModule;
    stages[1].pName = "main";
    VkGraphicsPipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &vertexInput;
    info.pInputAssemblyState = &inputAssembly;
    info.pViewportState = &viewportState;
    info.pRasterizationState = &rasterization;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depthStencil;
    info.pColorBlendState = &colorBlend;
    info.pDynamicState = &dynamicState;
    info.layout = shadowPipelineLayout_;
    info.renderPass = shadowRenderPass_;
    info.subpass = 0;
    const VkResult result = vkCreateGraphicsPipelines(context_.device, VK_NULL_HANDLE, 1,
                                                      &info, nullptr, &shadowPipeline_);
    vkDestroyShaderModule(context_.device, vertexModule, nullptr);
    vkDestroyShaderModule(context_.device, fragmentModule, nullptr);
    if (result != VK_SUCCESS) {
        LogError("Could not create the player shadow-map pipeline (%d)",
                 static_cast<int>(result));
        return false;
    }
    return true;
}

bool GpuSceneRenderer::UpdateLightingSet(FrameResources& frame) {
    if (frame.lightingSet == VK_NULL_HANDLE || frame.lightBuffer == VK_NULL_HANDLE ||
        frame.shadowView == VK_NULL_HANDLE) {
        return false;
    }
    VkDescriptorBufferInfo bufferInfo{};
    bufferInfo.buffer = frame.lightBuffer;
    bufferInfo.offset = 0;
    bufferInfo.range = VK_WHOLE_SIZE;
    VkDescriptorImageInfo imageInfo{};
    imageInfo.sampler = shadowSampler_;
    imageInfo.imageView = frame.shadowView;
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet writes[2]{};
    writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[0].dstSet = frame.lightingSet;
    writes[0].dstBinding = 0;
    writes[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[0].descriptorCount = 1;
    writes[0].pBufferInfo = &bufferInfo;
    writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[1].dstSet = frame.lightingSet;
    writes[1].dstBinding = 1;
    writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[1].descriptorCount = 1;
    writes[1].pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(context_.device, 2, writes, 0, nullptr);
    return true;
}

bool GpuSceneRenderer::CreateLightingSet(FrameResources& frame) {
    if (frame.lightingSet != VK_NULL_HANDLE) {
        return UpdateLightingSet(frame);
    }
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = descriptorPool_;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &lightingSetLayout_;
    if (vkAllocateDescriptorSets(context_.device, &allocate, &frame.lightingSet) !=
        VK_SUCCESS) {
        LogError("Could not allocate the player scene lighting descriptor set");
        frame.lightingSet = VK_NULL_HANDLE;
        return false;
    }
    return UpdateLightingSet(frame);
}

void GpuSceneRenderer::DestroyShadowMap(FrameResources& frame) {
    if (context_.device == VK_NULL_HANDLE) {
        return;
    }
    const VkDevice device = context_.device;
    for (VkFramebuffer framebuffer : frame.shadowFramebuffers) {
        if (framebuffer) vkDestroyFramebuffer(device, framebuffer, nullptr);
    }
    for (VkImageView layerView : frame.shadowLayerViews) {
        if (layerView) vkDestroyImageView(device, layerView, nullptr);
    }
    if (frame.shadowView) vkDestroyImageView(device, frame.shadowView, nullptr);
    if (frame.shadowImage) vkDestroyImage(device, frame.shadowImage, nullptr);
    if (frame.shadowMemory) vkFreeMemory(device, frame.shadowMemory, nullptr);
    frame.shadowFramebuffers.clear();
    frame.shadowLayerViews.clear();
    frame.shadowView = VK_NULL_HANDLE;
    frame.shadowImage = VK_NULL_HANDLE;
    frame.shadowMemory = VK_NULL_HANDLE;
    frame.shadowLayerCapacity = 0;
}

bool GpuSceneRenderer::EnsureShadowMapCapacity(FrameResources& frame, uint32_t layers) {
    if (layers == 0) {
        layers = 1;
    }
    if (frame.shadowImage != VK_NULL_HANDLE && frame.shadowLayerCapacity >= layers &&
        frame.shadowFramebuffers.size() >= layers) {
        return true;
    }
    if (layers > context_.properties.limits.maxImageArrayLayers) {
        LogError("Player shadow maps need %u layers, but this GPU supports at most %u",
                 layers, context_.properties.limits.maxImageArrayLayers);
        return false;
    }
    vkDeviceWaitIdle(context_.device);
    DestroyShadowMap(frame);

    // One layer per shadow-casting view (six for point lights). All layers of
    // a frame live in one sampled depth array so the fragment shader can pick
    // a light's face without rebinding descriptors. The array grows to the
    // scene's actual requirement; there is no fixed engine-side layer limit.
    VkImageCreateInfo shadowInfo{};
    shadowInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    shadowInfo.imageType = VK_IMAGE_TYPE_2D;
    shadowInfo.format = VK_FORMAT_D32_SFLOAT;
    shadowInfo.extent = {kShadowMapSize, kShadowMapSize, 1};
    shadowInfo.mipLevels = 1;
    shadowInfo.arrayLayers = layers;
    shadowInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    shadowInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    shadowInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
                       VK_IMAGE_USAGE_SAMPLED_BIT;
    shadowInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    shadowInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(context_.device, &shadowInfo, nullptr, &frame.shadowImage) !=
        VK_SUCCESS) {
        LogError("Could not create the player shadow-map array (%u layers)", layers);
        DestroyShadowMap(frame);
        return false;
    }
    VkMemoryRequirements shadowRequirements{};
    vkGetImageMemoryRequirements(context_.device, frame.shadowImage, &shadowRequirements);
    VkMemoryAllocateInfo shadowAllocate{};
    shadowAllocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    shadowAllocate.allocationSize = shadowRequirements.size;
    shadowAllocate.memoryTypeIndex = context_.FindMemoryType(
        shadowRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(context_.device, &shadowAllocate, nullptr, &frame.shadowMemory) !=
            VK_SUCCESS ||
        vkBindImageMemory(context_.device, frame.shadowImage, frame.shadowMemory, 0) !=
            VK_SUCCESS) {
        LogError("Could not allocate the player shadow-map array (%u layers)", layers);
        DestroyShadowMap(frame);
        return false;
    }
    VkImageViewCreateInfo shadowViewInfo{};
    shadowViewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    shadowViewInfo.image = frame.shadowImage;
    shadowViewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    shadowViewInfo.format = VK_FORMAT_D32_SFLOAT;
    shadowViewInfo.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, layers};
    if (vkCreateImageView(context_.device, &shadowViewInfo, nullptr, &frame.shadowView) !=
        VK_SUCCESS) {
        LogError("Could not create the player shadow-map array view");
        DestroyShadowMap(frame);
        return false;
    }
    {
        VkCommandBuffer command = context_.BeginSingleTimeCommands();
        VkImageMemoryBarrier initialBarrier{};
        initialBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        initialBarrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        initialBarrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        initialBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        initialBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        initialBarrier.image = frame.shadowImage;
        initialBarrier.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, layers};
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0,
                             nullptr, 1, &initialBarrier);
        context_.EndSingleTimeCommands(command);
    }
    frame.shadowLayerViews.resize(layers, VK_NULL_HANDLE);
    frame.shadowFramebuffers.resize(layers, VK_NULL_HANDLE);
    for (uint32_t layer = 0; layer < layers; ++layer) {
        VkImageViewCreateInfo layerViewInfo = shadowViewInfo;
        layerViewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        layerViewInfo.subresourceRange.baseArrayLayer = layer;
        layerViewInfo.subresourceRange.layerCount = 1;
        if (vkCreateImageView(context_.device, &layerViewInfo, nullptr,
                              &frame.shadowLayerViews[layer]) != VK_SUCCESS) {
            LogError("Could not create a player shadow-map layer view");
            DestroyShadowMap(frame);
            return false;
        }
        VkFramebufferCreateInfo shadowFramebufferInfo{};
        shadowFramebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        shadowFramebufferInfo.renderPass = shadowRenderPass_;
        shadowFramebufferInfo.attachmentCount = 1;
        shadowFramebufferInfo.pAttachments = &frame.shadowLayerViews[layer];
        shadowFramebufferInfo.width = kShadowMapSize;
        shadowFramebufferInfo.height = kShadowMapSize;
        shadowFramebufferInfo.layers = 1;
        if (vkCreateFramebuffer(context_.device, &shadowFramebufferInfo, nullptr,
                                &frame.shadowFramebuffers[layer]) != VK_SUCCESS) {
            LogError("Could not create a player shadow-map framebuffer");
            DestroyShadowMap(frame);
            return false;
        }
    }
    frame.shadowLayerCapacity = layers;
    if (frame.lightingSet != VK_NULL_HANDLE && !UpdateLightingSet(frame)) {
        return false;
    }
    return true;
}

void GpuSceneRenderer::DestroyLightBuffer(FrameResources& frame) {
    if (context_.device == VK_NULL_HANDLE) {
        return;
    }
    const VkDevice device = context_.device;
    if (frame.lightMapped) vkUnmapMemory(device, frame.lightMemory);
    if (frame.lightBuffer) vkDestroyBuffer(device, frame.lightBuffer, nullptr);
    if (frame.lightMemory) vkFreeMemory(device, frame.lightMemory, nullptr);
    frame.lightMapped = nullptr;
    frame.lightBuffer = VK_NULL_HANDLE;
    frame.lightMemory = VK_NULL_HANDLE;
    frame.lightCapacity = 0;
}

bool GpuSceneRenderer::EnsureLightBufferCapacity(FrameResources& frame, size_t lightCount) {
    if (lightCount == 0) {
        lightCount = 1;
    }
    if (frame.lightBuffer != VK_NULL_HANDLE && frame.lightCapacity >= lightCount) {
        return true;
    }
    vkDeviceWaitIdle(context_.device);
    DestroyLightBuffer(frame);

    const VkDeviceSize lightBytes = sizeof(PreparedLight) * lightCount;
    VkBufferCreateInfo lightBufferInfo{};
    lightBufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    lightBufferInfo.size = lightBytes;
    lightBufferInfo.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    lightBufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(context_.device, &lightBufferInfo, nullptr, &frame.lightBuffer) !=
        VK_SUCCESS) {
        LogError("Could not create the player light buffer (%zu lights)", lightCount);
        DestroyLightBuffer(frame);
        return false;
    }
    VkMemoryRequirements lightRequirements{};
    vkGetBufferMemoryRequirements(context_.device, frame.lightBuffer, &lightRequirements);
    VkMemoryAllocateInfo lightAllocate{};
    lightAllocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    lightAllocate.allocationSize = lightRequirements.size;
    lightAllocate.memoryTypeIndex =
        context_.FindMemoryType(lightRequirements.memoryTypeBits,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (vkAllocateMemory(context_.device, &lightAllocate, nullptr, &frame.lightMemory) !=
            VK_SUCCESS ||
        vkBindBufferMemory(context_.device, frame.lightBuffer, frame.lightMemory, 0) !=
            VK_SUCCESS ||
        vkMapMemory(context_.device, frame.lightMemory, 0, lightRequirements.size, 0,
                    &frame.lightMapped) != VK_SUCCESS) {
        frame.lightMapped = nullptr;
        LogError("Could not map the player light buffer (%zu lights)", lightCount);
        DestroyLightBuffer(frame);
        return false;
    }
    frame.lightCapacity = lightCount;
    if (frame.lightingSet != VK_NULL_HANDLE && !UpdateLightingSet(frame)) {
        return false;
    }
    return true;
}

bool GpuSceneRenderer::EnsureTargets(FrameResources& frame, uint32_t width, uint32_t height) {
    if (frame.colorImage != VK_NULL_HANDLE && frame.framebuffer != VK_NULL_HANDLE &&
        frame.extent.width == width && frame.extent.height == height) {
        return true;
    }
    vkDeviceWaitIdle(context_.device);
    DestroyFrameResources(frame);

    auto createImage = [&](VkFormat format, VkImageUsageFlags usage, VkImage& image,
                           VkDeviceMemory& memory, VkImageView& view,
                           VkImageAspectFlags aspect) {
        VkImageCreateInfo imageInfo{};
        imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.format = format;
        imageInfo.extent = {width, height, 1};
        imageInfo.mipLevels = 1;
        imageInfo.arrayLayers = 1;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.usage = usage;
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vkCreateImage(context_.device, &imageInfo, nullptr, &image) != VK_SUCCESS) {
            return false;
        }
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(context_.device, image, &requirements);
        VkMemoryAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocate.allocationSize = requirements.size;
        allocate.memoryTypeIndex =
            context_.FindMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (vkAllocateMemory(context_.device, &allocate, nullptr, &memory) != VK_SUCCESS) {
            vkDestroyImage(context_.device, image, nullptr);
            image = VK_NULL_HANDLE;
            return false;
        }
        if (vkBindImageMemory(context_.device, image, memory, 0) != VK_SUCCESS) {
            vkFreeMemory(context_.device, memory, nullptr);
            vkDestroyImage(context_.device, image, nullptr);
            memory = VK_NULL_HANDLE;
            image = VK_NULL_HANDLE;
            return false;
        }
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = format;
        viewInfo.subresourceRange.aspectMask = aspect;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.layerCount = 1;
        if (vkCreateImageView(context_.device, &viewInfo, nullptr, &view) != VK_SUCCESS) {
            vkFreeMemory(context_.device, memory, nullptr);
            vkDestroyImage(context_.device, image, nullptr);
            memory = VK_NULL_HANDLE;
            image = VK_NULL_HANDLE;
            return false;
        }
        return true;
    };

    if (!createImage(VK_FORMAT_R8G8B8A8_UNORM,
                     VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                         VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                     frame.colorImage, frame.colorMemory, frame.colorView, VK_IMAGE_ASPECT_COLOR_BIT) ||
        !createImage(VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                     frame.depthImage, frame.depthMemory, frame.depthView,
                     VK_IMAGE_ASPECT_DEPTH_BIT)) {
        LogError("Could not create the player GPU scene targets (%ux%u)", width, height);
        DestroyFrameResources(frame);
        return false;
    }
    VkImageView attachments[] = {frame.colorView, frame.depthView};
    VkFramebufferCreateInfo framebufferInfo{};
    framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    framebufferInfo.renderPass = renderPass_;
    framebufferInfo.attachmentCount = 2;
    framebufferInfo.pAttachments = attachments;
    framebufferInfo.width = width;
    framebufferInfo.height = height;
    framebufferInfo.layers = 1;
    if (vkCreateFramebuffer(context_.device, &framebufferInfo, nullptr, &frame.framebuffer) !=
        VK_SUCCESS) {
        LogError("Could not create the player GPU scene framebuffer");
        DestroyFrameResources(frame);
        return false;
    }

    if (!EnsureShadowMapCapacity(frame, 1) || !EnsureLightBufferCapacity(frame, 1) ||
        !CreateLightingSet(frame)) {
        DestroyFrameResources(frame);
        return false;
    }

    frame.extent = {width, height};
    return true;
}

bool GpuSceneRenderer::EnsureVertexCapacity(FrameResources& frame, size_t bytes) {
    if (bytes <= frame.vertexCapacity && frame.vertexBuffer != VK_NULL_HANDLE) {
        return true;
    }
    if (frame.vertexMapped) {
        vkUnmapMemory(context_.device, frame.vertexMemory);
        frame.vertexMapped = nullptr;
    }
    if (frame.vertexBuffer) vkDestroyBuffer(context_.device, frame.vertexBuffer, nullptr);
    if (frame.vertexMemory) vkFreeMemory(context_.device, frame.vertexMemory, nullptr);
    frame.vertexBuffer = VK_NULL_HANDLE;
    frame.vertexMemory = VK_NULL_HANDLE;
    frame.vertexCapacity = 0;

    const VkDeviceSize capacity =
        std::max<VkDeviceSize>(bytes, kMinVertexBytes);
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = capacity;
    bufferInfo.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(context_.device, &bufferInfo, nullptr, &frame.vertexBuffer) !=
        VK_SUCCESS) {
        LogError("Could not create the player GPU vertex buffer");
        return false;
    }
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(context_.device, frame.vertexBuffer, &requirements);
    VkMemoryAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocate.allocationSize = requirements.size;
    allocate.memoryTypeIndex =
        context_.FindMemoryType(requirements.memoryTypeBits,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (vkAllocateMemory(context_.device, &allocate, nullptr, &frame.vertexMemory) !=
        VK_SUCCESS) {
        LogError("Could not allocate the player GPU vertex memory");
        vkDestroyBuffer(context_.device, frame.vertexBuffer, nullptr);
        frame.vertexBuffer = VK_NULL_HANDLE;
        return false;
    }
    vkBindBufferMemory(context_.device, frame.vertexBuffer, frame.vertexMemory, 0);
    if (vkMapMemory(context_.device, frame.vertexMemory, 0, capacity, 0,
                    &frame.vertexMapped) != VK_SUCCESS) {
        LogError("Could not map the player GPU vertex memory");
        vkDestroyBuffer(context_.device, frame.vertexBuffer, nullptr);
        vkFreeMemory(context_.device, frame.vertexMemory, nullptr);
        frame.vertexBuffer = VK_NULL_HANDLE;
        frame.vertexMemory = VK_NULL_HANDLE;
        return false;
    }
    frame.vertexCapacity = static_cast<size_t>(capacity);
    return true;
}

void GpuSceneRenderer::DestroyTextureEntry(TextureEntry& entry) {
    const VkDevice device = context_.device;
    if (device == VK_NULL_HANDLE) {
        entry = TextureEntry{};
        return;
    }
    if (entry.view) vkDestroyImageView(device, entry.view, nullptr);
    if (entry.image) vkDestroyImage(device, entry.image, nullptr);
    if (entry.memory) vkFreeMemory(device, entry.memory, nullptr);
    if (entry.descriptorSet && descriptorPool_ != VK_NULL_HANDLE) {
        vkFreeDescriptorSets(device, descriptorPool_, 1, &entry.descriptorSet);
    }
    entry = TextureEntry{};
}

GpuSceneRenderer::TextureEntry* GpuSceneRenderer::TextureFor(
    const SceneTexturePtr& texture, std::unordered_set<const SceneTexture*>& used) {
    if (!texture || !texture->Valid()) {
        return nullptr;
    }
    const SceneTexture* key = texture.get();
    used.insert(key);
    const auto found = textures_.find(key);
    if (found != textures_.end()) {
        return found->second.get();
    }
    if (textures_.size() >= kMaxTextureEntries) {
        PruneUnusedTextures();
        if (usedTextures_.size() >= kMaxTextureEntries) {
            LogError("Player scene material cache is full");
            return nullptr;
        }
    }

    const VkDevice device = context_.device;
    auto entry = std::make_unique<TextureEntry>();
    entry->source = texture;

    VkImageCreateInfo imageCreateInfo{};
    imageCreateInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageCreateInfo.imageType = VK_IMAGE_TYPE_2D;
    imageCreateInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
    imageCreateInfo.extent = {texture->width, texture->height, 1};
    imageCreateInfo.mipLevels = 1;
    imageCreateInfo.arrayLayers = 1;
    imageCreateInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageCreateInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageCreateInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    imageCreateInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageCreateInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(device, &imageCreateInfo, nullptr, &entry->image) != VK_SUCCESS) {
        LogError("Could not create a player scene material image");
        return nullptr;
    }
    VkMemoryRequirements imageRequirements{};
    vkGetImageMemoryRequirements(device, entry->image, &imageRequirements);
    VkMemoryAllocateInfo imageAllocate{};
    imageAllocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    imageAllocate.allocationSize = imageRequirements.size;
    imageAllocate.memoryTypeIndex = context_.FindMemoryType(
        imageRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(device, &imageAllocate, nullptr, &entry->memory) != VK_SUCCESS ||
        vkBindImageMemory(device, entry->image, entry->memory, 0) != VK_SUCCESS) {
        LogError("Could not allocate a player scene material image");
        DestroyTextureEntry(*entry);
        return nullptr;
    }
    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = entry->image;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
    viewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(device, &viewInfo, nullptr, &entry->view) != VK_SUCCESS) {
        LogError("Could not create a player scene material image view");
        DestroyTextureEntry(*entry);
        return nullptr;
    }

    VkDescriptorSetAllocateInfo setAllocate{};
    setAllocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    setAllocate.descriptorPool = descriptorPool_;
    setAllocate.descriptorSetCount = 1;
    setAllocate.pSetLayouts = &descriptorSetLayout_;
    if (vkAllocateDescriptorSets(device, &setAllocate, &entry->descriptorSet) != VK_SUCCESS) {
        LogError("Could not allocate a player scene material descriptor set");
        DestroyTextureEntry(*entry);
        return nullptr;
    }
    VkDescriptorImageInfo imageInfo{};
    imageInfo.sampler = sampler_;
    imageInfo.imageView = entry->view;
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = entry->descriptorSet;
    write.dstBinding = 0;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);

    const VkDeviceSize byteCount =
        static_cast<VkDeviceSize>(texture->width) * texture->height * 4u;
    VkBuffer stagingBuffer = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    void* stagingMapped = nullptr;
    const auto releaseStaging = [&]() {
        if (stagingMapped) vkUnmapMemory(device, stagingMemory);
        if (stagingBuffer) vkDestroyBuffer(device, stagingBuffer, nullptr);
        if (stagingMemory) vkFreeMemory(device, stagingMemory, nullptr);
    };
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = byteCount;
    bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    if (vkCreateBuffer(device, &bufferInfo, nullptr, &stagingBuffer) != VK_SUCCESS) {
        LogError("Could not create the player scene material staging buffer");
        DestroyTextureEntry(*entry);
        return nullptr;
    }
    VkMemoryRequirements stagingRequirements{};
    vkGetBufferMemoryRequirements(device, stagingBuffer, &stagingRequirements);
    VkMemoryAllocateInfo stagingAllocate{};
    stagingAllocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    stagingAllocate.allocationSize = stagingRequirements.size;
    stagingAllocate.memoryTypeIndex = context_.FindMemoryType(
        stagingRequirements.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (vkAllocateMemory(device, &stagingAllocate, nullptr, &stagingMemory) != VK_SUCCESS ||
        vkBindBufferMemory(device, stagingBuffer, stagingMemory, 0) != VK_SUCCESS ||
        vkMapMemory(device, stagingMemory, 0, byteCount, 0, &stagingMapped) != VK_SUCCESS) {
        LogError("Could not allocate the player scene material staging memory");
        stagingMapped = nullptr;
        releaseStaging();
        DestroyTextureEntry(*entry);
        return nullptr;
    }
    std::memcpy(stagingMapped, texture->rgba.data(), static_cast<size_t>(byteCount));
