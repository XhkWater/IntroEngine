#pragma once

#include <cstdint>

#include <vulkan/vulkan.h>

struct GLFWwindow;

namespace intro {

int ValidationErrorCount();

class VulkanContext {
public:
    bool Initialize(GLFWwindow* window, bool enableValidation, bool requireCompute = false);
    void Shutdown();

    uint32_t FindMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags properties) const;
    VkCommandBuffer BeginSingleTimeCommands() const;
    void EndSingleTimeCommands(VkCommandBuffer commandBuffer) const;

    VkInstance instance = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue graphicsQueue = VK_NULL_HANDLE;
    VkQueue presentQueue = VK_NULL_HANDLE;
    VkCommandPool commandPool = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties properties{};
    uint32_t graphicsFamily = 0;
    uint32_t presentFamily = 0;
    bool hasSurface = false;
    bool validationEnabled = false;

private:
    VkDebugUtilsMessengerEXT debugMessenger_ = VK_NULL_HANDLE;
};

} // namespace intro
