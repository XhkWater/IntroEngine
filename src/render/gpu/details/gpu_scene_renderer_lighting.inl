// Lighting descriptors, shadow maps, and per-frame light-buffer management.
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
