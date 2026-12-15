// Single-owner Vulkan display probe. Callback must copy before returning.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
typedef int (*show_fn)(const uint8_t *,unsigned,unsigned,unsigned,void *);
enum { W=384,H=256,N=W*H*4 };
static int copy_rows(void *dst,size_t cap,size_t pitch,const void*src){
 if(!dst||!src||pitch<W*4||pitch>cap/H)return 0;
 for(unsigned y=0;y<H;y++)memcpy((uint8_t*)dst+y*pitch,(const uint8_t*)src+y*W*4,W*4);
 return 1;
}
#define INIT(x) {.sType=VK_STRUCTURE_TYPE_##x}
#define LOAD(x) PFN_vk##x x=(PFN_vk##x)get(instance,"vk"#x); if(!x){rc=__LINE__;goto done;}
#define TRY(x) do{VkResult result=(x);if(result!=VK_SUCCESS){fprintf(stderr,"vk %d at %d\n",result,__LINE__);rc=__LINE__;goto done;}}while(0)
static int probe(PFN_vkGetInstanceProcAddr get,show_fn show,void *user){
 if(!get||!show)return -1;
 VkInstance instance=0;VkDevice dev=0;VkQueue q=0;VkPhysicalDevice phys=0;
 int rc=0,pending=0;
 PFN_vkDestroyInstance di=NULL;PFN_vkDestroyDevice dd=NULL;
 VkImage image=0;VkBuffer buf=0;VkDeviceMemory memory[2]={0};VkImageView view=0;
 VkRenderPass pass=0;VkFramebuffer fb=0;VkCommandPool pool=0;VkFence fence=0;
 VkCommandBuffer cmd=0;void *mapped=NULL;
 LOAD(CreateInstance)
 VkApplicationInfo app=INIT(APPLICATION_INFO);app.apiVersion=VK_API_VERSION_1_0;app.pApplicationName="Ziyi Vulkan display";
 VkInstanceCreateInfo ci=INIT(INSTANCE_CREATE_INFO);ci.pApplicationInfo=&app;
 TRY(CreateInstance(&ci,NULL,&instance));
 LOAD(DestroyInstance) di=DestroyInstance;
 LOAD(EnumeratePhysicalDevices) LOAD(GetPhysicalDeviceQueueFamilyProperties)
 LOAD(GetPhysicalDeviceMemoryProperties) LOAD(GetPhysicalDeviceProperties) LOAD(CreateDevice)
 uint32_t count=1;VkResult en=EnumeratePhysicalDevices(instance,&count,&phys);
 if((en!=VK_SUCCESS&&en!=VK_INCOMPLETE)||!count){rc=__LINE__;goto done;}
 VkPhysicalDeviceProperties props;GetPhysicalDeviceProperties(phys,&props);
 fprintf(stderr,"GPU %s\n",props.deviceName);
 if(props.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU){rc=__LINE__;goto done;}
 VkQueueFamilyProperties fam[32];count=32;GetPhysicalDeviceQueueFamilyProperties(phys,&count,fam);
 uint32_t family=0;while(family<count&&!(fam[family].queueFlags&VK_QUEUE_GRAPHICS_BIT))family++;
 if(family==count){rc=__LINE__;goto done;}
 float priority=1;VkDeviceQueueCreateInfo qi=INIT(DEVICE_QUEUE_CREATE_INFO);
 qi.queueFamilyIndex=family;qi.queueCount=1;qi.pQueuePriorities=&priority;
 VkDeviceCreateInfo dc=INIT(DEVICE_CREATE_INFO);dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&qi;
 LOAD(GetDeviceProcAddr)
 TRY(CreateDevice(phys,&dc,NULL,&dev));
#undef LOAD
#define LOAD(x) PFN_vk##x x=(PFN_vk##x)GetDeviceProcAddr(dev,"vk"#x); if(!x){rc=__LINE__;goto done;}
 LOAD(DestroyDevice) dd=DestroyDevice;
 LOAD(GetDeviceQueue) LOAD(CreateBuffer) LOAD(CreateImage) LOAD(GetBufferMemoryRequirements)
 LOAD(GetImageMemoryRequirements) LOAD(AllocateMemory) LOAD(BindImageMemory) LOAD(BindBufferMemory)
 LOAD(CreateImageView) LOAD(CreateRenderPass) LOAD(CreateFramebuffer) LOAD(CreateCommandPool)
 LOAD(AllocateCommandBuffers) LOAD(BeginCommandBuffer) LOAD(CmdBeginRenderPass) LOAD(CmdClearAttachments)
 LOAD(CmdEndRenderPass) LOAD(CmdCopyImageToBuffer) LOAD(CmdPipelineBarrier) LOAD(EndCommandBuffer)
 LOAD(CreateFence) LOAD(QueueSubmit) LOAD(WaitForFences) LOAD(MapMemory)
 LOAD(ResetFences) LOAD(ResetCommandBuffer)
 LOAD(DestroyFence) LOAD(DestroyCommandPool) LOAD(DestroyFramebuffer)
 LOAD(DestroyRenderPass) LOAD(DestroyImageView) LOAD(DestroyBuffer)
 LOAD(DestroyImage) LOAD(FreeMemory) LOAD(UnmapMemory)
 GetDeviceQueue(dev,family,0,&q);
 VkImageCreateInfo im=INIT(IMAGE_CREATE_INFO);
 im.imageType=VK_IMAGE_TYPE_2D;im.extent=(VkExtent3D){W,H,1};im.mipLevels=im.arrayLayers=1;
 im.format=VK_FORMAT_B8G8R8A8_UNORM;im.samples=VK_SAMPLE_COUNT_1_BIT;
 im.usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
 TRY(CreateImage(dev,&im,NULL,&image));
 VkBufferCreateInfo bc=INIT(BUFFER_CREATE_INFO);bc.size=N;bc.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
 TRY(CreateBuffer(dev,&bc,NULL,&buf));
 VkPhysicalDeviceMemoryProperties mp;GetPhysicalDeviceMemoryProperties(phys,&mp);
 for(unsigned i=0;i<2;i++){
  VkMemoryRequirements req;
  if(i)GetBufferMemoryRequirements(dev,buf,&req);else GetImageMemoryRequirements(dev,image,&req);
  unsigned flags=i?(VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT):VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
  VkMemoryAllocateInfo ma=INIT(MEMORY_ALLOCATE_INFO);ma.allocationSize=req.size;
  unsigned t=0;while(t<mp.memoryTypeCount&&(!(req.memoryTypeBits&(1u<<t))||(mp.memoryTypes[t].propertyFlags&flags)!=flags))t++;
  if(t==mp.memoryTypeCount){rc=__LINE__;goto done;}
  ma.memoryTypeIndex=t;TRY(AllocateMemory(dev,&ma,NULL,&memory[i]));
 }
 TRY(BindImageMemory(dev,image,memory[0],0));TRY(BindBufferMemory(dev,buf,memory[1],0));
 TRY(MapMemory(dev,memory[1],0,N,0,&mapped));
 VkImageViewCreateInfo vi=INIT(IMAGE_VIEW_CREATE_INFO);vi.image=image;vi.viewType=VK_IMAGE_VIEW_TYPE_2D;vi.format=im.format;
 vi.subresourceRange=(VkImageSubresourceRange){VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};TRY(CreateImageView(dev,&vi,NULL,&view));
 VkAttachmentDescription att={.format=im.format,.samples=im.samples,.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR,.storeOp=VK_ATTACHMENT_STORE_OP_STORE,.stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE,.finalLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL};
 VkAttachmentReference ref={0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
 VkSubpassDescription sub={.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS,.colorAttachmentCount=1,.pColorAttachments=&ref};
 VkSubpassDependency dep={0,VK_SUBPASS_EXTERNAL,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT,0};
 VkRenderPassCreateInfo rp=INIT(RENDER_PASS_CREATE_INFO);rp.attachmentCount=1;rp.pAttachments=&att;rp.subpassCount=1;rp.pSubpasses=&sub;rp.dependencyCount=1;rp.pDependencies=&dep;
 TRY(CreateRenderPass(dev,&rp,NULL,&pass));
 VkFramebufferCreateInfo fc=INIT(FRAMEBUFFER_CREATE_INFO);fc.renderPass=pass;fc.attachmentCount=1;fc.pAttachments=&view;fc.width=W;fc.height=H;fc.layers=1;
 TRY(CreateFramebuffer(dev,&fc,NULL,&fb));
 VkCommandPoolCreateInfo pc=INIT(COMMAND_POOL_CREATE_INFO);pc.queueFamilyIndex=family;pc.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
 TRY(CreateCommandPool(dev,&pc,NULL,&pool));
 VkCommandBufferAllocateInfo ca=INIT(COMMAND_BUFFER_ALLOCATE_INFO);ca.commandPool=pool;ca.commandBufferCount=1;
 TRY(AllocateCommandBuffers(dev,&ca,&cmd));
 VkFenceCreateInfo fi=INIT(FENCE_CREATE_INFO);TRY(CreateFence(dev,&fi,NULL,&fence));
 for(unsigned frame=0;frame<3;frame++){
  if(frame){TRY(ResetFences(dev,1,&fence));TRY(ResetCommandBuffer(cmd,0));}
  VkCommandBufferBeginInfo bi=INIT(COMMAND_BUFFER_BEGIN_INFO);TRY(BeginCommandBuffer(cmd,&bi));
  VkClearValue clear={.color.float32={0,0,0,1}};
  VkRenderPassBeginInfo begin=INIT(RENDER_PASS_BEGIN_INFO);begin.renderPass=pass;begin.framebuffer=fb;begin.renderArea.extent=(VkExtent2D){W,H};begin.clearValueCount=1;begin.pClearValues=&clear;
  CmdBeginRenderPass(cmd,&begin,VK_SUBPASS_CONTENTS_INLINE);
  VkClearAttachment color={.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT,.clearValue.color.float32={1,0,1,1}};
  VkClearRect rect={.rect={{(int32_t)frame*128,64},{128,128}},.layerCount=1};
  CmdClearAttachments(cmd,1,&color,1,&rect);CmdEndRenderPass(cmd);
  VkBufferImageCopy region={.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},.imageExtent={W,H,1}};
  CmdCopyImageToBuffer(cmd,image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,buf,1,&region);
  VkMemoryBarrier barrier=INIT(MEMORY_BARRIER);barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
  CmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,NULL,0,NULL);
  TRY(EndCommandBuffer(cmd));
  VkSubmitInfo si=INIT(SUBMIT_INFO);si.commandBufferCount=1;si.pCommandBuffers=&cmd;
  TRY(QueueSubmit(q,1,&si,fence));pending=1;TRY(WaitForFences(dev,1,&fence,VK_TRUE,2000000000ull));pending=0;
  for(unsigned i=0;i<W*H;i++){
   uint32_t expected=(i%W/128==frame&&i/W>=64&&i/W<192)?0xffff00ffu:0xff000000u;
   if(((uint32_t*)mapped)[i]!=expected){rc=__LINE__;goto done;}
  }
  if(!show(mapped,W,H,frame,user)){rc=__LINE__;goto done;}
 }
done:
 if(pending)return -2; // quarantine resources and keep ICD loaded until process exit
 if(dev&&dd){
#define DROP(fn,obj) if(obj)fn(dev,obj,NULL)
  if(mapped)UnmapMemory(dev,memory[1]);
  DROP(DestroyFence,fence);DROP(DestroyCommandPool,pool);DROP(DestroyFramebuffer,fb);
  DROP(DestroyRenderPass,pass);DROP(DestroyImageView,view);DROP(DestroyBuffer,buf);
  DROP(DestroyImage,image);DROP(FreeMemory,memory[1]);DROP(FreeMemory,memory[0]);dd(dev,NULL);
 }
 if(dev&&!dd)return -5;
 if(instance&&di)di(instance,NULL);
 return rc;
}

