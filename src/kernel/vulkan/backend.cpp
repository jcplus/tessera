#include <vulkan/vulkan.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include "tessera/kernel.hpp"

namespace tessera::gpu {
namespace {

struct Shader {
  const char* bundle;
  const char* name;
  const uint32_t* words;
  size_t bytes;
};
#include "pipelines.inc"

constexpr uint32_t slots = 14, maxDispatches = 1024;
constexpr size_t samples = 4;  // to a pixel, as in raster.comp
void check(VkResult result, const char* op) {
  if (result != VK_SUCCESS) throw Error(std::string(op) + ": VkResult " + std::to_string(result));
}

struct Device {
  VkInstance instance = {};
  VkDevice dev        = {};
  VkQueue queue       = {};
  VkDescriptorSetLayout bindings = {};
  VkPipelineLayout layout        = {};
  VkPhysicalDeviceProperties props{};
  VkPhysicalDeviceMemoryProperties memory{};
  uint32_t family = 0;
  std::mutex submit;

  ~Device() {
    if (layout) vkDestroyPipelineLayout(dev,layout,nullptr);
    if (bindings) vkDestroyDescriptorSetLayout(dev,bindings,nullptr);
    if (dev) vkDestroyDevice(dev,nullptr);
    if (instance) vkDestroyInstance(instance,nullptr);
  }

  void init() {
    // Drivers on top of another interface, as on macOS, are only listed when
    // asked for, and want it said that their limits are known.
    const char *const listed = "VK_KHR_portability_enumeration", *const subset = "VK_KHR_portability_subset";
    auto has = [](const std::vector<VkExtensionProperties>& all, const char* name) {
      return std::any_of(all.begin(),all.end(),[&](const auto& e) { return !std::strcmp(e.extensionName,name); });
    };
    uint32_t known = 0;
    vkEnumerateInstanceExtensionProperties(nullptr,&known,nullptr);
    std::vector<VkExtensionProperties> extensions(known);
    vkEnumerateInstanceExtensionProperties(nullptr,&known,extensions.data());
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    if (has(extensions,listed)) {
      ci.flags                   = 0x1;  // VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR
      ci.enabledExtensionCount   = 1;
      ci.ppEnabledExtensionNames = &listed;
    }
    check(vkCreateInstance(&ci,nullptr,&instance),"create instance");
    uint32_t count = 0;
    check(vkEnumeratePhysicalDevices(instance,&count,nullptr),"enumerate devices");
    std::vector<VkPhysicalDevice> devices(count);
    check(vkEnumeratePhysicalDevices(instance,&count,devices.data()),"enumerate devices");
    for (auto physical : devices) {
      vkGetPhysicalDeviceProperties(physical,&props);
      if (props.limits.maxPerStageDescriptorStorageBuffers < slots ||
          props.limits.maxDescriptorSetStorageBuffers < slots) continue;
      uint32_t n = 0;
      vkGetPhysicalDeviceQueueFamilyProperties(physical,&n,nullptr);
      std::vector<VkQueueFamilyProperties> families(n);
      vkGetPhysicalDeviceQueueFamilyProperties(physical,&n,families.data());
      for (family = 0; family < n; ++family)
        if (families[family].queueFlags & VK_QUEUE_COMPUTE_BIT) break;
      if (family == n) continue;
      float priority = 1;
      VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
      q.queueFamilyIndex = family;
      q.queueCount       = 1;
      q.pQueuePriorities = &priority;
      VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
      dc.queueCreateInfoCount = 1;
      dc.pQueueCreateInfos    = &q;
      uint32_t own = 0;
      vkEnumerateDeviceExtensionProperties(physical,nullptr,&own,nullptr);
      extensions.resize(own);
      vkEnumerateDeviceExtensionProperties(physical,nullptr,&own,extensions.data());
      if (has(extensions,subset)) dc.enabledExtensionCount = 1, dc.ppEnabledExtensionNames = &subset;
      if (vkCreateDevice(physical,&dc,nullptr,&dev) != VK_SUCCESS) continue;
      vkGetPhysicalDeviceMemoryProperties(physical,&memory);
      vkGetDeviceQueue(dev,family,0,&queue);
      break;
    }
    if (!queue) throw Error("no Vulkan compute device with enough storage bindings");
    VkDescriptorSetLayoutBinding entries[slots]{};
    for (uint32_t i = 0; i < slots; ++i)
      entries[i] = {i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
    VkDescriptorSetLayoutCreateInfo ds{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    ds.bindingCount = slots;
    ds.pBindings    = entries;
    check(vkCreateDescriptorSetLayout(dev,&ds,nullptr,&bindings),"create binding layout");
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1;
    pl.pSetLayouts    = &bindings;
    check(vkCreatePipelineLayout(dev,&pl,nullptr,&layout),"create pipeline layout");
  }
};

std::shared_ptr<Device> device() {
  static auto shared = [] {
    auto d = std::make_shared<Device>();
    d->init();
    return d;
  }();
  return shared;
}

struct Allocation {
  std::shared_ptr<Device> d = device();
  VkBuffer buf              = {};
  VkDeviceMemory mem        = {};
  ~Allocation() {
    if (buf) vkDestroyBuffer(d->dev,buf,nullptr);
    if (mem) vkFreeMemory(d->dev,mem,nullptr);
  }
};

struct Pipelines {
  std::shared_ptr<Device> d = device();
  std::map<std::string,VkPipeline> functions;
  ~Pipelines() {
    for (auto& [name,p] : functions)
      if (p) vkDestroyPipeline(d->dev,p,nullptr);
  }
  void add(const Shader& shader) {
    auto& pipeline = functions[shader.name];
    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    sm.codeSize = shader.bytes;
    sm.pCode    = shader.words;
    VkShaderModule module{};
    check(vkCreateShaderModule(d->dev,&sm,nullptr,&module),"create shader");
    VkComputePipelineCreateInfo pc{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    pc.layout       = d->layout;
    pc.stage.sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    pc.stage.stage  = VK_SHADER_STAGE_COMPUTE_BIT;
    pc.stage.module = module;
    pc.stage.pName  = "main";
    VkResult result = vkCreateComputePipelines(d->dev,VK_NULL_HANDLE,1,&pc,nullptr,&pipeline);
    vkDestroyShaderModule(d->dev,module,nullptr);
    check(result,shader.name);
  }
};

struct Commands {
  std::shared_ptr<Device> d = device();
  VkCommandPool pool        = {};
  VkDescriptorPool sets     = {};
  VkCommandBuffer cmd       = {};
  uint32_t recorded         = 0;
  ~Commands() {
    if (pool) vkDestroyCommandPool(d->dev,pool,nullptr);
    if (sets) vkDestroyDescriptorPool(d->dev,sets,nullptr);
  }

  void init() {
    VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cp.queueFamilyIndex = d->family;
    check(vkCreateCommandPool(d->dev,&cp,nullptr,&pool),"create command pool");
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ca.commandPool        = pool;
    ca.commandBufferCount = 1;
    ca.level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    check(vkAllocateCommandBuffers(d->dev,&ca,&cmd),"allocate command buffer");
    VkDescriptorPoolSize capacity{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,slots*maxDispatches};
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dp.maxSets       = maxDispatches;
    dp.poolSizeCount = 1;
    dp.pPoolSizes    = &capacity;
    check(vkCreateDescriptorPool(d->dev,&dp,nullptr,&sets),"create descriptor pool");
  }

  void barrier(VkPipelineStageFlags stage, VkAccessFlags access) {
    VkMemoryBarrier m{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    m.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    m.dstAccessMask = access;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,stage,0,1,&m,0,nullptr,0,nullptr);
  }

  void record(VkPipeline pipeline, const std::vector<Buffer*>& buffers, size_t threads) {
    if (buffers.empty() || buffers.size() > slots || threads > 0x7fffffffu || recorded >= maxDispatches)
      throw Error("Vulkan dispatch exceeds batch limits");
    if (!recorded) {
      VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
      begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
      check(vkBeginCommandBuffer(cmd,&begin),"begin batch");
    } else barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
    VkDescriptorSetAllocateInfo a{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    a.descriptorPool     = sets;
    a.descriptorSetCount = 1;
    a.pSetLayouts        = &d->bindings;
    VkDescriptorSet set{};
    check(vkAllocateDescriptorSets(d->dev,&a,&set),"allocate descriptors");
    VkDescriptorBufferInfo info[slots]{};
    VkWriteDescriptorSet writes[slots]{};
    for (uint32_t i = 0; i < buffers.size(); ++i) {
      auto* b = buffers[i];
      info[i] = {static_cast<Allocation*>(b->handle)->buf,0,b->bytes};
      auto& w = writes[i];
      w.sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      w.dstSet          = set;
      w.dstBinding      = i;
      w.descriptorCount = 1;
      w.descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
      w.pBufferInfo     = &info[i];
    }
    vkUpdateDescriptorSets(d->dev,uint32_t(buffers.size()),writes,0,nullptr);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,d->layout,0,1,&set,0,nullptr);
    uint32_t groups = uint32_t((threads+63)/64);
    uint32_t x      = std::min(groups,d->props.limits.maxComputeWorkGroupCount[0]);
    vkCmdDispatch(cmd,x,(groups+x-1)/x,1);
    ++recorded;
  }

  void run() {
    if (!recorded) return;
    barrier(VK_PIPELINE_STAGE_HOST_BIT,VK_ACCESS_HOST_READ_BIT);
    check(vkEndCommandBuffer(cmd),"finish batch");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers    = &cmd;
    {
      std::lock_guard lock(d->submit);
      check(vkQueueSubmit(d->queue,1,&submit,VK_NULL_HANDLE),"submit batch");
      check(vkQueueWaitIdle(d->queue),"wait for batch");
    }
    check(vkResetCommandPool(d->dev,pool,0),"reset commands");
    check(vkResetDescriptorPool(d->dev,sets,0),"reset descriptors");
    recorded = 0;
  }
};
}  // namespace

Info probe() {
  Info result;
  result.backend = "vulkan";
  try {
    auto d = device();
    result.name           = d->props.deviceName;
    result.available      = true;
    result.unified_memory = d->props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
  } catch (const std::exception& e) { result.note = e.what(); }
  return result;
}

Buffer::~Buffer() { delete static_cast<Allocation*>(handle); }
std::shared_ptr<Buffer> buffer(size_t bytes) {
  auto b = std::make_shared<Buffer>();
  auto a = std::make_unique<Allocation>();
  auto& d = *a->d;
  if (!bytes || bytes > d.props.limits.maxStorageBufferRange) throw Error("Vulkan storage buffer too large");
  VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bc.size        = bytes;
  bc.usage       = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
  bc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  check(vkCreateBuffer(d.dev,&bc,nullptr,&a->buf),"create buffer");
  VkMemoryRequirements req{};
  vkGetBufferMemoryRequirements(d.dev,a->buf,&req);
  constexpr auto flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
  uint32_t i = 0;
  for (; i < d.memory.memoryTypeCount; ++i)
    if ((req.memoryTypeBits & (1u << i)) && (d.memory.memoryTypes[i].propertyFlags & flags) == flags) break;
  if (i == d.memory.memoryTypeCount) throw Error("no coherent host-visible Vulkan memory");
  VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  ma.allocationSize  = req.size;
  ma.memoryTypeIndex = i;
  check(vkAllocateMemory(d.dev,&ma,nullptr,&a->mem),"allocate buffer");
  check(vkBindBufferMemory(d.dev,a->buf,a->mem,0),"bind memory");
  check(vkMapMemory(d.dev,a->mem,0,bytes,0,&b->data),"map memory");
  b->bytes  = bytes;
  b->handle = a.release();
  return b;
}

Program::~Program() { delete static_cast<Pipelines*>(handle); }
std::shared_ptr<Program> compile(const std::string&, std::string* error, const char* bundle) {
  try {
    auto p = std::make_shared<Program>();
    auto impl = std::make_unique<Pipelines>();
    for (const auto& s : shaders)
      if (bundle && !std::strcmp(s.bundle,bundle)) impl->add(s);
    if (impl->functions.empty()) throw Error("unknown Vulkan shader bundle");
    p->handle = impl.release();
    return p;
  } catch (const std::exception& e) {
    if (error) *error = e.what();
    return nullptr;
  }
}

Batch::Batch() {
  auto commands = std::make_unique<Commands>();
  commands->init();
  impl_ = commands.release();
}
Batch::~Batch() { delete static_cast<Commands*>(impl_); }
void Batch::dispatch(Program& p, const char* fn, const std::vector<Buffer*>& buffers, size_t threads) {
  if (!threads) return;
  auto& functions = static_cast<Pipelines*>(p.handle)->functions;
  static_cast<Commands*>(impl_)->record(functions.at(fn),buffers,threads);
}
void Batch::run() { static_cast<Commands*>(impl_)->run(); }

std::string selftest() {
  try {
    std::string error;
    auto p = compile("",&error,"probe");
    if (!p) return error;
    auto b = buffer(64*sizeof(float));
    auto v = static_cast<float*>(b->data);
    for (int i = 0; i < 64; ++i) v[i] = float(i);
    Batch batch;
    batch.dispatch(*p,"twice",{b.get()},64);
    batch.run();
    for (int i = 0; i < 64; ++i)
      if (v[i] != float(2*i+1)) return "Vulkan compute self-test mismatch";
    return {};
  } catch (const std::exception& e) { return e.what(); }
}

static std::pair<std::shared_ptr<Buffer>, uint32_t> pack_draws(const std::vector<Draw>& draws, uint32_t& draw_count) {
  std::vector<uint32_t> packed;
  uint32_t total = 0;
  for (const Draw& dr : draws) {
    uint32_t tc = dr.vertex_count / 3;
    if (!tc || !dr.instance_count) continue;
    packed.push_back(dr.first_vertex);
    packed.push_back(tc);
    packed.push_back(dr.first_instance);
    packed.push_back(total);
    total += tc * dr.instance_count;
  }
  draw_count = uint32_t(packed.size() / 4);
  auto db = buffer(std::max<size_t>(packed.size() * 4, 64));
  if (!packed.empty()) std::memcpy(db->data, packed.data(), packed.size() * 4);
  return {db, total};
}

bool raster(Program& p, const char*, const char*, Buffer& vertices, Buffer& instances,
            const std::vector<Draw>& draws, Buffer& uniforms, int width, int height, const float clear[4],
            std::vector<uint8_t>& rgba, std::string* error, const std::vector<Buffer*>& extra) {
  try {
    size_t pixels = size_t(width)*height;
    auto hits     = buffer(pixels*samples*8);
    auto output   = buffer(pixels*4);
    auto frame    = buffer(32);
    uint32_t draw_count = 0;
    auto [drawb, total_tris] = pack_draws(draws, draw_count);
    std::memset(hits->data,0xff,hits->bytes);
    uint32_t color = 0;
    for (int i = 0; i < 4; ++i)
      color |= uint32_t(std::lround(clamp(clear[i],0,1)*255)) << (8*i);
    uint32_t params[] = {uint32_t(width),uint32_t(height),total_tris,color,draw_count,0,0,0};
    std::memcpy(frame->data,params,sizeof params);
    std::vector<Buffer*> bindings{&vertices,&instances,drawb.get(),&uniforms,hits.get(),output.get(),frame.get()};
    bindings.insert(bindings.end(),extra.begin(),extra.end());
    Batch batch;
    batch.dispatch(p,"depth",bindings,total_tris);
    batch.dispatch(p,"winner",bindings,total_tris);
    batch.dispatch(p,"shade",bindings,pixels);
    batch.run();
    auto* data = static_cast<uint8_t*>(output->data);
    rgba.assign(data,data+output->bytes);
    return true;
  } catch (const std::exception& e) {
    if (error) *error = e.what();
    return false;
  }
}

bool depth_map(Program& p, const char*, Buffer& vertices, Buffer& instances,
               const std::vector<Draw>& draws, Buffer& uniforms, int size, Buffer& out, std::string* error) {
  try {
    auto frame = buffer(32);
    uint32_t draw_count = 0;
    auto [drawb, total_tris] = pack_draws(draws, draw_count);
    uint32_t params[] = {uint32_t(size),uint32_t(size),total_tris,0,draw_count,0,0,0};
    std::memcpy(frame->data,params,sizeof params);
    auto* depth = static_cast<float*>(out.data);
    std::fill(depth,depth+size_t(size)*size,1.f);
    Batch batch;
    batch.dispatch(p,"map",{&vertices,&instances,drawb.get(),&uniforms,&out,frame.get()},total_tris);
    batch.run();
    return true;
  } catch (const std::exception& e) {
    if (error) *error = e.what();
    return false;
  }
}
}  // namespace tessera::gpu
