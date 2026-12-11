/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What Vulkan's start adds for a report and for the exclusive full screen (docs/PORTING_PC.md, "The start's safety:
   Vulkan's layers, the exclusive full screen and the safe start"): the card chosen and its driver written to log.txt,
   and the exclusive full screen's order, its display mode set only once Vulkan is made whole and has shown a first
   picture. */
#include "vk_int.h"

#include "../platform/pc.h"

#include <stdio.h>
#include <string.h>

static const char *vendor_name(uint32_t vendor) {
    switch (vendor) {
    case 0x10DE: return "NVIDIA";
    case 0x1002: return "AMD";
    case 0x8086: return "Intel";
    case 0x13B5: return "ARM";
    case 0x5143: return "Qualcomm";
    default: return "vendor";
    }
}

static const char *device_type_name(VkPhysicalDeviceType type) {
    switch (type) {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return "discrete";
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return "integrated";
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return "virtual";
    case VK_PHYSICAL_DEVICE_TYPE_CPU: return "a processor";
    default: return "other";
    }
}

/* The driver's version as its maker writes it, from Vulkan's driverVersion: NVIDIA's packs 10, 8, 8 and 6 bits
   (566.36 its first two), Intel's on Windows 18 and 14 bits (101.6130), AMD's and the others' are Vulkan's own
   major.minor.patch. */
static void driver_version_text(uint32_t vendor, uint32_t v, char *out, size_t cap) {
    if (vendor == 0x10DE) snprintf(out, cap, "%u.%02u", (v >> 22) & 0x3FFu, (v >> 14) & 0xFFu);
    else if (vendor == 0x8086) snprintf(out, cap, "%u.%u", v >> 14, v & 0x3FFFu);
    else snprintf(out, cap, "%u.%u.%u", VK_API_VERSION_MAJOR(v), VK_API_VERSION_MINOR(v), VK_API_VERSION_PATCH(v));
}

void vk_core_card_log(void) {
    VkPhysicalDeviceDriverProperties driver;
    VkPhysicalDeviceProperties2 p2;
    char version[48];
    const VkPhysicalDeviceProperties *p = &VC.props;
    memset(&driver, 0, sizeof(driver));
    driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
    memset(&p2, 0, sizeof(p2));
    p2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    p2.pNext = &driver;
    vkGetPhysicalDeviceProperties2(VC.gpu, &p2);
    driver_version_text(p->vendorID, p->driverVersion, version, sizeof(version));
    pc_log("vulkan: the card chosen: %s (%s, PCI %04x:%04x), Vulkan %u.%u.%u; its driver: %s %s (\"%s\", \"%s\"; "
           "driverVersion 0x%08x)",
           p->deviceName, device_type_name(p->deviceType), p->vendorID, p->deviceID,
           VK_API_VERSION_MAJOR(p->apiVersion), VK_API_VERSION_MINOR(p->apiVersion),
           VK_API_VERSION_PATCH(p->apiVersion), vendor_name(p->vendorID), version, driver.driverName, driver.driverInfo,
           p->driverVersion);
}

/* A first picture, black, cleared into the swapchain and shown on the window: Vulkan whole, from the loader to the
   presentation, before the display's mode changes. Its own short-lived command pool, waited for to its end. */
static void first_picture(void) {
    VkCommandPoolCreateInfo pi;
    VkCommandBufferAllocateInfo ai;
    VkCommandBufferBeginInfo bi;
    VkSemaphoreCreateInfo si;
    VkSubmitInfo submit;
    VkPresentInfoKHR present;
    VkCommandPool pool = 0;
    VkCommandBuffer cb = 0;
    VkSemaphore acquired = 0;
    VkClearColorValue black;
    VkImageSubresourceRange all;
    VkPipelineStageFlags wait = VK_PIPELINE_STAGE_TRANSFER_BIT;
    uint32_t image = 0;
    VkResult r;
    if (!VC.swapchain) return;
    memset(&pi, 0, sizeof(pi));
    pi.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pi.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pi.queueFamilyIndex = VC.family;
    memset(&si, 0, sizeof(si));
    si.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    if (vkCreateCommandPool(VC.device, &pi, 0, &pool) != VK_SUCCESS) return;
    memset(&ai, 0, sizeof(ai));
    ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.commandPool = pool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    if (vkAllocateCommandBuffers(VC.device, &ai, &cb) != VK_SUCCESS ||
        vkCreateSemaphore(VC.device, &si, 0, &acquired) != VK_SUCCESS) {
        vkDestroyCommandPool(VC.device, pool, 0);
        return;
    }
    r = vkAcquireNextImageKHR(VC.device, VC.swapchain, UINT64_MAX, acquired, VK_NULL_HANDLE, &image);
    if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
        memset(&bi, 0, sizeof(bi));
        bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        memset(&black, 0, sizeof(black));
        memset(&all, 0, sizeof(all));
        all.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        all.levelCount = 1;
        all.layerCount = 1;
        vkBeginCommandBuffer(cb, &bi);
        vk_barrier(cb, VC.images[image], VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, 0,
                   VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        vkCmdClearColorImage(cb, VC.images[image], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &all);
        vk_barrier(cb, VC.images[image], VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                   VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_NONE, 0);
        vkEndCommandBuffer(cb);
        memset(&submit, 0, sizeof(submit));
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.waitSemaphoreCount = 1;
        submit.pWaitSemaphores = &acquired;
        submit.pWaitDstStageMask = &wait;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cb;
        submit.signalSemaphoreCount = 1;
        submit.pSignalSemaphores = &VC.rendered[image];
        memset(&present, 0, sizeof(present));
        present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        present.waitSemaphoreCount = 1;
        present.pWaitSemaphores = &VC.rendered[image];
        present.swapchainCount = 1;
        present.pSwapchains = &VC.swapchain;
        present.pImageIndices = &image;
        r = vkQueueSubmit(VC.queue, 1, &submit, VK_NULL_HANDLE);
        if (r == VK_SUCCESS) r = vkQueuePresentKHR(VC.queue, &present);
        vkQueueWaitIdle(VC.queue);
    }
    pc_log("vulkan: the first picture (black) shown: %s", vk_result_name(r));
    vkDestroySemaphore(VC.device, acquired, 0);
    vkDestroyCommandPool(VC.device, pool, 0);
}

void vk_core_exclusive_start(void) {
    pc_watch_substep("the first picture");
    first_picture();
    pc_watch_substep("the exclusive full screen's display mode");
    pc_window_exclusive_apply();
    /* the swapchain made again at the new mode's size, application-controlled, its exclusive mode taken
       (make_swapchain, vk_core_fse_acquire) */
    pc_watch_substep("the exclusive full screen's swapchain");
    VC.stale = 1;
    vk_core_swapchain_ready();
}
