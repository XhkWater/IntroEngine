// Render targets, vertex buffers, and texture-entry management.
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
