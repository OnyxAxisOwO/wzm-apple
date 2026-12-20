/* Exercise the iOS menu compositor on a Mac with Homebrew Vulkan-Headers and MoltenVK.
 * From the repository root, no APK is required.
 *   clang -O2 -fno-strict-aliasing -Iruntime -Iruntime/fsr -I/opt/homebrew/include tools/test_menu_bg.c \
 *     -Wl,-dead_strip -L/opt/homebrew/lib -lMoltenVK -o /tmp/wzm_menu_test
 *   /tmp/wzm_menu_test
 */
#include <assert.h>
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* Isolate the bridge's untyped declarations from the host Vulkan headers. */
#define WZM_IOS 1
#define VkResult BridgeResult
#define vkGetInstanceProcAddr test_get_proc
#define vkGetDeviceProcAddr test_get_devproc
#include "shims_vulkan.c"
#undef vkGetInstanceProcAddr
#undef vkGetDeviceProcAddr
#undef VkResult
void *test_get_proc(void *i, const char *n) { return (void *)vkGetInstanceProcAddr(i, n); }
void *test_get_devproc(void *d, const char *n) { return (void *)vkGetDeviceProcAddr(d, n); }
const char *rt_setting(const char *sec, const char *key, const char *def) {
    if (!strcmp(key, "menu_bg_file"))
        return "runtime/menu_bg/menu_bg.rgba";
    if (!strcmp(key, "menu_bg_live"))
        return "1";
    return def;
}
int rt_settings_gen(void) { return 1; }
static int front;
int rt_in_frontend(void) { return front; }
static VkInstance inst;
static VkDevice dev;
static VkPhysicalDevice gpu;
static VkQueue queue;
static VkEnt stub;
void *rt_current_thunk_user(void) { return &stub; }
typedef struct {
    VkRenderPass rp;
    VkFramebuffer fb;
} Pass;
static void destroy_pass(Pass p) {
    uint64_t stack[8] = {0};
    Ctx ctx = {.sp = (uint64_t)stack};
    stub.alloc_idx = 2;
    ctx.x[0] = (uint64_t)dev;
    ctx.x[1] = (uint64_t)p.fb;
    stub.host = vkDestroyFramebuffer;
    h_destroy_framebuffer(&ctx);
    MbgFb probe;
    assert(!mbg_fb_find((uint64_t)p.fb, &probe));
    ctx.x[0] = (uint64_t)dev;
    ctx.x[1] = (uint64_t)p.rp;
    stub.host = vkDestroyRenderPass;
    h_destroy_render_pass(&ctx);
    assert(!mbg_scene_for((uint64_t)p.rp));
    assert(mbg_ldr_sig((uint64_t)p.rp) == -1);
}
#define OK(x)                                                                                                                \
    do {                                                                                                                     \
        int _r = (x);                                                                                                        \
        if (_r) {                                                                                                            \
            fprintf(stderr, "line %d: %s returned %d\n", __LINE__, #x, _r);                                                  \
            abort();                                                                                                         \
        }                                                                                                                    \
    } while (0)
#define u(x) ((uint64_t)(uintptr_t)(x))

static VkCommandBuffer cmd;
enum { w = 1664, h = 768 };
static struct attachment {
    VkFormat fmt;
    VkImage img;
    VkImageView view;
    VkDeviceMemory memory;
} hdr, depth, ldr;
static void image_init(struct attachment *a, VkFormat fmt, int ds) {
    a->fmt = fmt;
    VkImageCreateInfo ic = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                            .imageType = VK_IMAGE_TYPE_2D,
                            .format = fmt,
                            .extent = {w, h, 1},
                            .mipLevels = 1,
                            .arrayLayers = 1,
                            .samples = 1,
                            .usage =
                                (ds ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) |
                                VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
    OK(vkCreateImage(dev, &ic, NULL, &a->img));
    VkMemoryRequirements rq;
    vkGetImageMemoryRequirements(dev, a->img, &rq);
    VkMemoryAllocateInfo ai = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                               .allocationSize = rq.size,
                               .memoryTypeIndex = mbg_memtype(rq.memoryTypeBits, 1)};
    OK(vkAllocateMemory(dev, &ai, NULL, &a->memory));
    OK(vkBindImageMemory(dev, a->img, a->memory, 0));
    VkImageViewCreateInfo vi = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                .image = a->img,
                                .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                .format = fmt,
                                .subresourceRange = {ds ? 6 : 1, 0, 1, 0, 1}};
    OK(vkCreateImageView(dev, &vi, NULL, &a->view));
    mbg_view_note(u(a->view), u(a->img), a->fmt);
}
static void image_done(struct attachment *a) {
    mbg_forget_view(u(a->view));
    vkDestroyImageView(dev, a->view, NULL);
    mbg_forget_image(u(a->img));
    vkDestroyImage(dev, a->img, NULL);
    vkFreeMemory(dev, a->memory, NULL);
}
static Pass record_pass(int scene) {
    VkAttachmentDescription desc[2] = {{.format = scene ? hdr.fmt : ldr.fmt,
                                        .samples = 1,
                                        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                                        .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
                                       {.format = depth.fmt,
                                        .samples = 1,
                                        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                                        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                                        .finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL}};
    VkAttachmentReference cr = {0, desc[0].finalLayout}, dr = {1, desc[1].finalLayout};
    VkSubpassDescription sp = {
        .colorAttachmentCount = 1, .pColorAttachments = &cr, .pDepthStencilAttachment = scene ? &dr : NULL};
    VkRenderPassCreateInfo rpci = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
                                   .attachmentCount = scene ? 2 : 1,
                                   .pAttachments = desc,
                                   .subpassCount = 1,
                                   .pSubpasses = &sp};
    VkRenderPass rp;
    OK(vkCreateRenderPass(dev, &rpci, NULL, &rp));
    mbg_rp_note(u(rp), u(&rpci), 0);
    mbg_ldr_note(u(rp), u(&rpci), 0);
    assert(!!mbg_scene_for(u(rp)) == scene);
    assert((mbg_ldr_sig(u(rp)) >= 0) == !scene);
    VkImageView views[2] = {scene ? hdr.view : ldr.view, depth.view};
    VkFramebufferCreateInfo fc = {.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                                  .renderPass = rp,
                                  .attachmentCount = scene ? 2 : 1,
                                  .pAttachments = views,
                                  .width = w,
                                  .height = h,
                                  .layers = 1};
    VkFramebuffer fb;
    uint64_t stack[8] = {0};
    Ctx c = {.sp = u(stack), .x = {u(dev), u(&fc), 0, u(&fb)}};
    stub.host = vkCreateFramebuffer;
    stub.alloc_idx = 2;
    h_create_framebuffer(&c);
    assert(c.x[0] == 0);
    uint32_t area[4] = {0, 0, w, h};
    MbgRp *mr = mbg_pre_begin(u(cmd), u(rp), w, 0);
    if (!scene) {
        mbg_ldr_begin(u(cmd), u(rp), area);
        assert(mbg_pend == 2);
    }
    VkClearValue clears[2] = {{{{0.0f, 0.0f, 0.0f, 1.0f}}}, {.depthStencil = {0.0f, 0}}};
    VkRenderPassBeginInfo bi = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                                .renderPass = rp,
                                .framebuffer = fb,
                                .renderArea = {{0, 0}, {w, h}},
                                .clearValueCount = scene ? 2 : 1,
                                .pClearValues = clears};
    vkCmdBeginRenderPass(cmd, &bi, 0);
    if (scene) {
        assert(mr);
        mbg_in_pass(u(cmd), mr, area);
        /* Replace the central quarter as a foreground object. These pixels
         * must remain untouched over the black tonemap target. */
        VkClearAttachment fg = {.aspectMask = 1, .colorAttachment = 0, .clearValue.color.float32 = {1.0, 0.0, 0.0, 1.0}};
        VkClearRect rect = {{{w / 4, h / 4}, {w / 2, h / 2}}, 0, 1};
        vkCmdClearAttachments(cmd, 1, &fg, 1, &rect);
    }
    vkCmdEndRenderPass(cmd);
    tl_mbg_cmd = u(cmd);
    tl_mbg_rp = u(rp);
    tl_mbg_fb = u(fb);
    memcpy(tl_mbg_area, area, sizeof area);
    mbg_after_end(u(cmd));
    assert(mbg_pend == scene);
    uint64_t image = scene ? u(hdr.img) : u(ldr.img);
    uint32_t layout = scene ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    mbg_barrier(u(cmd), image, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, layout, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                scene ? VK_ACCESS_SHADER_READ_BIT : VK_ACCESS_TRANSFER_READ_BIT,
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                scene ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_TRANSFER_BIT);
    mbg_barrier_note(image, layout);
    return (Pass){rp, fb};
}
int main(void) {
    setenv("MVK_CONFIG_LOG_LEVEL", "1", 1);
    VkInstanceCreateInfo ici = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    OK(vkCreateInstance(&ici, NULL, &inst));
    ios_vk_inst = inst;
    uint32_t n = 1;
    int rs = vkEnumeratePhysicalDevices(inst, &n, &gpu);
    assert(rs >= 0 && n);
    float prio = 1.0;
    VkDeviceQueueCreateInfo qci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &prio};
    VkDeviceCreateInfo dci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci};
    OK(vkCreateDevice(gpu, &dci, NULL, &dev));
    vkGetDeviceQueue(dev, 0, 0, &queue);
    last_phys = gpu;
    last_device = dev;
    VkCommandPool pool;
    VkCommandPoolCreateInfo pp = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                  .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
    OK(vkCreateCommandPool(dev, &pp, NULL, &pool));
    VkCommandBufferAllocateInfo ci = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1};
    OK(vkAllocateCommandBuffers(dev, &ci, &cmd));
    VkBufferCreateInfo outci = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT, .size = w * h * 4};
    VkBuffer out;
    OK(vkCreateBuffer(dev, &outci, NULL, &out));
    VkMemoryRequirements rq;
    vkGetBufferMemoryRequirements(dev, out, &rq);
    VkMemoryAllocateInfo ai = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                               .allocationSize = rq.size,
                               .memoryTypeIndex = mbg_memtype(rq.memoryTypeBits, 6)};
    VkDeviceMemory mem;
    OK(vkAllocateMemory(dev, &ai, NULL, &mem));
    OK(vkBindBufferMemory(dev, out, mem, 0));
    unsigned char *data;
    OK(vkMapMemory(dev, mem, 0, VK_WHOLE_SIZE, 0, (void **)&data));
    assert(!mbg_live_now());
    front = 1;
    assert(mbg_live_now());
    /* Cycle past the 16-set capacity to catch stale resources across resizes. */
    for (int i = 0; i < 20; i++) {
        image_init(&hdr, VK_FORMAT_B10G11R11_UFLOAT_PACK32, 0);
        image_init(&depth, VK_FORMAT_D32_SFLOAT_S8_UINT, 1);
        image_init(&ldr, VK_FORMAT_R8G8B8A8_UNORM, 0);
        VkCommandBufferBeginInfo cb = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        OK(vkBeginCommandBuffer(cmd, &cb));
        Pass scene = record_pass(1);
        Pass tone = record_pass(0);
        VkBufferImageCopy cp = {.imageSubresource = {1, 0, 0, 1}, .imageExtent = {w, h, 1}};
        vkCmdCopyImageToBuffer(cmd, ldr.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, out, 1, &cp);
        OK(vkEndCommandBuffer(cmd));
        VkSubmitInfo si = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd};
        OK(vkQueueSubmit(queue, 1, &si, NULL));
        OK(vkQueueWaitIdle(queue));
        int bg = 0, fg = 0;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const unsigned char *p = data + 4 * (x + y * w);
                if ((p[0] | p[1] | p[2]) != 0) {
                    if (x >= w / 4 && x < w * 3 / 4 && y >= h / 4 && y < h * 3 / 4)
                        fg++;
                    else
                        bg++;
                }
            }
        assert(bg > w * h * 3 / 5 && fg == 0);
        destroy_pass(scene);
        destroy_pass(tone);
        image_done(&hdr);
        image_done(&depth);
        image_done(&ldr);
        assert(mbg_nhsets == 1 && !mbg_hsets[0].img && mbg_nlfb == 0 && !mbg_hsrc);
    }
    vkUnmapMemory(dev, mem);
    vkDestroyBuffer(dev, out, NULL);
    vkFreeMemory(dev, mem, NULL);
    vkDestroyCommandPool(dev, pool, NULL);
    /* The production compositor is process-scoped. Release its device objects
     * explicitly here so that host Vulkan diagnostics also see a clean exit. */
    for (int i = 0; i < mbg_nrp; i++) {
        vkDestroyPipeline(dev, (VkPipeline)mbg_rps[i].pipe, NULL);
        vkDestroyPipeline(dev, (VkPipeline)mbg_rps[i].pipe2, NULL);
        vkDestroyRenderPass(dev, (VkRenderPass)mbg_rps[i].ours, NULL);
    }
    for (int i = 0; i < mbg_nldr; i++) {
        vkDestroyPipeline(dev, (VkPipeline)mbg_ldrs[i].pipe, NULL);
        vkDestroyRenderPass(dev, (VkRenderPass)mbg_ldrs[i].ours, NULL);
    }
    vkDestroyShaderModule(dev, (VkShaderModule)mbg_vs, NULL);
    vkDestroyShaderModule(dev, (VkShaderModule)mbg_fs, NULL);
    vkDestroyShaderModule(dev, (VkShaderModule)mbg_fs2, NULL);
    vkDestroyPipelineLayout(dev, (VkPipelineLayout)mbg_pl, NULL);
    vkDestroyPipelineLayout(dev, (VkPipelineLayout)mbg_pl2, NULL);
    vkDestroyDescriptorPool(dev, (VkDescriptorPool)mbg_dpool, NULL);
    vkDestroyDescriptorPool(dev, (VkDescriptorPool)mbg_pool2, NULL);
    vkDestroyDescriptorSetLayout(dev, (VkDescriptorSetLayout)mbg_dsl, NULL);
    vkDestroyDescriptorSetLayout(dev, (VkDescriptorSetLayout)mbg_dsl2, NULL);
    vkDestroySampler(dev, (VkSampler)mbg_samp, NULL);
    vkDestroyImageView(dev, (VkImageView)mbg_view, NULL);
    vkDestroyImage(dev, (VkImage)mbg_img, NULL);
    vkFreeMemory(dev, (VkDeviceMemory)mbg_imem, NULL);
    vkDestroyBuffer(dev, (VkBuffer)mbg_sbuf, NULL);
    vkFreeMemory(dev, (VkDeviceMemory)mbg_smem, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(inst, NULL);
    puts("20 menu composites passed with no foreground overdraw");
    return 0;
}
uint64_t rt_img_base;
uint64_t rt_img_size_get(void) { return 0; }
