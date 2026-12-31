// q2vrtex - a picture in GPU memory for q2vrtweaks, handed to SteamVR with IVROverlay::SetOverlayTexture.
// (SetOverlayRaw makes SteamVR load a new texture each time, and the overlay flickers meanwhile.)
// Only the rows that changed are copied.  Needs no libraries: q2vrtweaks passes in vkGetInstanceProcAddr.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

// the compiler may call these
__attribute__((visibility("hidden"))) void *memset(void *d, int c, __SIZE_TYPE__ n) { for (unsigned char *p = d; n--;) *p++ = (unsigned char)c; return d; }
__attribute__((visibility("hidden"))) void *memcpy(void *d, const void *s, __SIZE_TYPE__ n) { unsigned char *p = d; for (const unsigned char *q = s; n--;) *p++ = *q++; return d; }

typedef struct { uint64_t image; VkDevice dev; VkPhysicalDevice phys; VkInstance inst; VkQueue queue; uint32_t family, w, h, format, samples; } VRTexture;    // VRVulkanTextureData_t
typedef struct { VkImage image; VkBuffer buf; unsigned char *map; uint32_t w, h, ready; } Picture;

static PFN_vkGetInstanceProcAddr gip;
static VkInstance inst; static VkPhysicalDevice phys; static VkDevice dev; static VkQueue queue; static uint32_t family;
static VkCommandPool pool; static VkCommandBuffer cmd; static VkFence fence;
static Picture pics[8]; static int npics;

#define FN(name) PFN_##name name = (PFN_##name)gip(inst, #name); if (!name) return -100
#define TRY(call) do { VkResult r_ = (call); if (r_ != VK_SUCCESS) return r_; } while (0)

int q2tex_instance(void *get_instance_proc_addr, const char *const *ext, uint32_t n)
{
	gip = (PFN_vkGetInstanceProcAddr)get_instance_proc_addr;
	FN(vkCreateInstance);
	VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "q2vrtweaks", .apiVersion = VK_API_VERSION_1_1 };
	VkInstanceCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app, .enabledExtensionCount = n, .ppEnabledExtensionNames = ext };
	TRY(vkCreateInstance(&ci, 0, &inst));
	FN(vkEnumeratePhysicalDevices);
	uint32_t one = 1; VkResult r = vkEnumeratePhysicalDevices(inst, &one, &phys);
	return r == VK_INCOMPLETE || (r == VK_SUCCESS && one) ? 0 : r ? r : -101;
}

void *q2tex_phys(void) { return phys; }

int q2tex_device(const char *const *ext, uint32_t n)
{
	FN(vkGetPhysicalDeviceQueueFamilyProperties); FN(vkCreateDevice); FN(vkGetDeviceQueue); FN(vkCreateCommandPool); FN(vkAllocateCommandBuffers); FN(vkCreateFence);
	VkQueueFamilyProperties q[8]; uint32_t nq = 8; vkGetPhysicalDeviceQueueFamilyProperties(phys, &nq, q);
	for (family = 0; family < nq && !(q[family].queueFlags & VK_QUEUE_GRAPHICS_BIT); family++) ;
	if (family == nq) return -102;
	float prio = 0;
	VkDeviceQueueCreateInfo qi = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = family, .queueCount = 1, .pQueuePriorities = &prio };
	VkPhysicalDeviceTimelineSemaphoreFeatures ts = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES, .timelineSemaphore = VK_TRUE };    // SteamVR makes one on this device
	VkDeviceCreateInfo di = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &ts, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi, .enabledExtensionCount = n, .ppEnabledExtensionNames = ext };
	TRY(vkCreateDevice(phys, &di, 0, &dev));
	vkGetDeviceQueue(dev, family, 0, &queue);
	VkCommandPoolCreateInfo pi = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = family };
	TRY(vkCreateCommandPool(dev, &pi, 0, &pool));
	VkCommandBufferAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
	TRY(vkAllocateCommandBuffers(dev, &ai, &cmd));
	VkFenceCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
	return vkCreateFence(dev, &fi, 0, &fence);
}

static int memory(VkMemoryRequirements *req, VkMemoryPropertyFlags want, VkDeviceMemory *mem)
{
	FN(vkGetPhysicalDeviceMemoryProperties); FN(vkAllocateMemory);
	VkPhysicalDeviceMemoryProperties p; vkGetPhysicalDeviceMemoryProperties(phys, &p);
	for (uint32_t i = 0; i < p.memoryTypeCount; i++)
		if ((req->memoryTypeBits >> i & 1) && (p.memoryTypes[i].propertyFlags & want) == want) {
			VkMemoryAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = req->size, .memoryTypeIndex = i };
			return vkAllocateMemory(dev, &ai, 0, mem);
		}
	return -103;
}

// a new picture; returns its number (0-7) or an error (< 0), and fills in what SteamVR wants to know
int q2tex_create(uint32_t w, uint32_t h, VRTexture *out)
{
	FN(vkCreateImage); FN(vkGetImageMemoryRequirements); FN(vkBindImageMemory); FN(vkCreateBuffer); FN(vkGetBufferMemoryRequirements); FN(vkBindBufferMemory); FN(vkMapMemory);
	if (npics == 8) return -104;
	Picture *p = &pics[npics]; VkMemoryRequirements req; VkDeviceMemory mem; int r;
	VkImageCreateInfo ii = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_B8G8R8A8_SRGB, .extent = { w, h, 1 }, .mipLevels = 1,
		.arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT };
	TRY(vkCreateImage(dev, &ii, 0, &p->image)); vkGetImageMemoryRequirements(dev, p->image, &req);
	if ((r = memory(&req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &mem))) return r;
	TRY(vkBindImageMemory(dev, p->image, mem, 0));
	VkBufferCreateInfo bi = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = (VkDeviceSize)w * h * 4, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT };
	TRY(vkCreateBuffer(dev, &bi, 0, &p->buf)); vkGetBufferMemoryRequirements(dev, p->buf, &req);
	if ((r = memory(&req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &mem))) return r;
	TRY(vkBindBufferMemory(dev, p->buf, mem, 0));
	TRY(vkMapMemory(dev, mem, 0, VK_WHOLE_SIZE, 0, (void **)&p->map));
	p->w = w; p->h = h; p->ready = 0;
	*out = (VRTexture){ (uint64_t)p->image, dev, phys, inst, queue, family, w, h, VK_FORMAT_B8G8R8A8_SRGB, 1 };
	return npics++;
}

// where the caller writes picture n (BGRA, w * 4 bytes a row)
void *q2tex_map(int n) { return n >= 0 && n < npics ? pics[n].map : 0; }

// copies rows y0..y1-1 to the GPU and waits for it (the first time: all rows)
int q2tex_send(int n, uint32_t y0, uint32_t y1)
{
	if (n < 0 || n >= npics) return -105;
	Picture *p = &pics[n];
	if (!p->ready) { y0 = 0; y1 = p->h; }
	if (y1 > p->h || y0 >= y1) return -106;
	FN(vkBeginCommandBuffer); FN(vkEndCommandBuffer); FN(vkCmdPipelineBarrier); FN(vkCmdCopyBufferToImage); FN(vkQueueSubmit); FN(vkWaitForFences); FN(vkResetFences);
	VkCommandBufferBeginInfo b = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
	TRY(vkBeginCommandBuffer(cmd, &b));
	VkImageMemoryBarrier m = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
		.oldLayout = p->ready ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = p->image, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
	vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, 0, 0, 0, 1, &m);
	VkBufferImageCopy c = { .bufferOffset = (VkDeviceSize)y0 * p->w * 4, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageOffset = { 0, (int32_t)y0, 0 }, .imageExtent = { p->w, y1 - y0, 1 } };
	vkCmdCopyBufferToImage(cmd, p->buf, p->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
	m.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; m.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT; m.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; m.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
	vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, 0, 0, 0, 1, &m);
	TRY(vkEndCommandBuffer(cmd));
	VkSubmitInfo s = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
	TRY(vkQueueSubmit(queue, 1, &s, fence));
	TRY(vkWaitForFences(dev, 1, &fence, VK_TRUE, 2000000000ull));
	TRY(vkResetFences(dev, 1, &fence));
	p->ready = 1;
	return 0;
}
