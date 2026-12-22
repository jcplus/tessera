// Metal backend. Built only on Apple platforms, compiled with ARC.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cstring>

#include "tessera/kernel.hpp"

namespace tessera::gpu {

static id<MTLDevice> device() {
  static id<MTLDevice> d = MTLCreateSystemDefaultDevice();
  return d;
}
static id<MTLCommandQueue> queue() {
  static id<MTLCommandQueue> q = [device() newCommandQueue];
  return q;
}

Info probe() {
  Info info;
  id<MTLDevice> d = device();
  if (!d) {
    info.backend = "none";
    info.note = "no Metal device";
    return info;
  }
  info.available = true;
  info.backend = "metal";
  info.name = [[d name] UTF8String];
  info.unified_memory = [d hasUnifiedMemory];
  return info;
}

std::string selftest() {
  try {
    if (!device()) return "no Metal device";
    std::string err;
    auto p = compile(
        "#include <metal_stdlib>\nusing namespace metal;\n"
        "kernel void twice(device float* v [[buffer(0)]], uint i [[thread_position_in_grid]]) { v[i] = v[i] * 2 + 1; }\n",
        &err);
    if (!p) return "Metal compile failed: " + err;
    auto b = buffer(64 * 4);
    float* v = static_cast<float*>(b->data);
    for (int i = 0; i < 64; ++i) v[i] = float(i);
    Batch batch;
    batch.dispatch(*p, "twice", {b.get()}, 64);
    batch.run();
    for (int i = 0; i < 64; ++i)
      if (v[i] != i * 2 + 1) return "Metal kernel returned wrong results";
    return "";
  } catch (const std::exception& e) {
    return std::string("Metal self-test failed: ") + e.what();
  }
}

Buffer::~Buffer() {
  if (handle) CFRelease(handle);
}
std::shared_ptr<Buffer> buffer(size_t bytes) {
  auto b = std::make_shared<Buffer>();
  id<MTLBuffer> m = [device() newBufferWithLength:std::max<size_t>(bytes, 16) options:MTLResourceStorageModeShared];
  if (!m) throw Error("gpu buffer allocation failed");
  b->bytes = bytes;
  b->data = [m contents];
  std::memset(b->data, 0, bytes);
  b->handle = (void*)CFBridgingRetain(m);
  return b;
}

Program::~Program() {
  if (handle) CFRelease(handle);
}
std::shared_ptr<Program> compile(const std::string& source, std::string* error, const char*) {
  NSError* err = nil;
  MTLCompileOptions* opt = [MTLCompileOptions new];
  opt.mathMode = MTLMathModeSafe;
  id<MTLLibrary> lib = [device() newLibraryWithSource:[NSString stringWithUTF8String:source.c_str()] options:opt error:&err];
  if (!lib) {
    if (error) *error = err ? [[err localizedDescription] UTF8String] : "compile failed";
    return nullptr;
  }
  auto p = std::make_shared<Program>();
  p->handle = (void*)CFBridgingRetain(lib);
  return p;
}

static id<MTLComputePipelineState> pipeline(Program& p, const char* fn) {
  static NSMutableDictionary* cache = [NSMutableDictionary new];
  NSString* key = [NSString stringWithFormat:@"%p/%s", p.handle, fn];
  id<MTLComputePipelineState> s = cache[key];
  if (s) return s;
  id<MTLLibrary> lib = (__bridge id<MTLLibrary>)p.handle;
  id<MTLFunction> f = [lib newFunctionWithName:[NSString stringWithUTF8String:fn]];
  if (!f) throw Error(std::string("gpu function not found: ") + fn);
  NSError* err = nil;
  s = [device() newComputePipelineStateWithFunction:f error:&err];
  if (!s) throw Error("gpu pipeline failed");
  cache[key] = s;
  return s;
}

// Command buffers are created lazily and inside an autorelease pool: the host
// thread has no pool of its own, and a queue blocks once 64 undrained command
// buffers exist.
struct BatchImpl {
  id<MTLCommandBuffer> cmd;
  id<MTLComputeCommandEncoder> enc;
  void open() {
    if (cmd) return;
    @autoreleasepool {
      cmd = [queue() commandBuffer];
      enc = [cmd computeCommandEncoderWithDispatchType:MTLDispatchTypeSerial];
    }
  }
  void close() {
    if (enc) [enc endEncoding];
    enc = nil, cmd = nil;
  }
};

Batch::Batch() { impl_ = new BatchImpl; }
Batch::~Batch() {
  auto* b = static_cast<BatchImpl*>(impl_);
  b->close();
  delete b;
}

void Batch::dispatch(Program& p, const char* fn, const std::vector<Buffer*>& buffers, size_t threads) {
  auto* b = static_cast<BatchImpl*>(impl_);
  @autoreleasepool {
    b->open();
    id<MTLComputePipelineState> s = pipeline(p, fn);
    [b->enc setComputePipelineState:s];
    for (size_t i = 0; i < buffers.size(); ++i)
      [b->enc setBuffer:(__bridge id<MTLBuffer>)buffers[i]->handle offset:0 atIndex:i];
    NSUInteger w = std::min<NSUInteger>(s.maxTotalThreadsPerThreadgroup, 256);
    [b->enc dispatchThreads:MTLSizeMake(std::max<size_t>(threads, 1), 1, 1) threadsPerThreadgroup:MTLSizeMake(w, 1, 1)];
  }
}

void Batch::run() {
  auto* b = static_cast<BatchImpl*>(impl_);
  if (!b->cmd) return;
  std::string failure;
  @autoreleasepool {
    id<MTLCommandBuffer> cmd = b->cmd;
    [b->enc endEncoding];
    b->enc = nil, b->cmd = nil;
    [cmd commit];
    [cmd waitUntilCompleted];
    if (cmd.error) failure = [[cmd.error localizedDescription] UTF8String];
  }
  if (!failure.empty()) throw Error("gpu: " + failure);
}

bool raster(Program& p, const char* vfn, const char* ffn, Buffer& vertices, Buffer& instances,
            const std::vector<Draw>& draws, Buffer& uniforms, int width, int height, const float clear[4],
            std::vector<uint8_t>& rgba, std::string* error, const std::vector<Buffer*>& extra) {
  @autoreleasepool {
    id<MTLDevice> d = device();
    id<MTLLibrary> lib = (__bridge id<MTLLibrary>)p.handle;
    MTLRenderPipelineDescriptor* desc = [MTLRenderPipelineDescriptor new];
    desc.vertexFunction = [lib newFunctionWithName:[NSString stringWithUTF8String:vfn]];
    desc.fragmentFunction = [lib newFunctionWithName:[NSString stringWithUTF8String:ffn]];
    desc.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
    desc.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    desc.rasterSampleCount = 4;
    NSError* err = nil;
    id<MTLRenderPipelineState> state = [d newRenderPipelineStateWithDescriptor:desc error:&err];
    if (!state) {
      if (error) *error = err ? [[err localizedDescription] UTF8String] : "pipeline failed";
      return false;
    }
    auto texture = [&](MTLPixelFormat f, int samples, MTLStorageMode mode) {
      MTLTextureDescriptor* t = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:width height:height mipmapped:NO];
      t.usage = MTLTextureUsageRenderTarget;
      t.storageMode = mode;
      if (samples > 1) t.textureType = MTLTextureType2DMultisample, t.sampleCount = samples;
      return [d newTextureWithDescriptor:t];
    };
    id<MTLTexture> msaa = texture(MTLPixelFormatRGBA8Unorm, 4, MTLStorageModePrivate);
    id<MTLTexture> target = texture(MTLPixelFormatRGBA8Unorm, 1, MTLStorageModeShared);
    id<MTLTexture> depth = texture(MTLPixelFormatDepth32Float, 4, MTLStorageModePrivate);
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = msaa;
    pass.colorAttachments[0].resolveTexture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(clear[0], clear[1], clear[2], clear[3]);
    pass.depthAttachment.texture = depth;
    pass.depthAttachment.clearDepth = 1;
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    MTLDepthStencilDescriptor* ds = [MTLDepthStencilDescriptor new];
    ds.depthCompareFunction = MTLCompareFunctionLess;
    ds.depthWriteEnabled = YES;
    id<MTLCommandBuffer> cmd = [queue() commandBuffer];
    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:pass];
    [enc setRenderPipelineState:state];
    [enc setDepthStencilState:[d newDepthStencilStateWithDescriptor:ds]];
    [enc setCullMode:MTLCullModeNone];
    [enc setVertexBuffer:(__bridge id<MTLBuffer>)vertices.handle offset:0 atIndex:0];
    [enc setVertexBuffer:(__bridge id<MTLBuffer>)uniforms.handle offset:0 atIndex:1];
    [enc setVertexBuffer:(__bridge id<MTLBuffer>)instances.handle offset:0 atIndex:2];
    [enc setFragmentBuffer:(__bridge id<MTLBuffer>)uniforms.handle offset:0 atIndex:1];
    for (size_t i = 0; i < extra.size(); ++i)
      [enc setFragmentBuffer:(__bridge id<MTLBuffer>)extra[i]->handle offset:0 atIndex:2 + i];
    for (const Draw& dr : draws)
      if (dr.vertex_count && dr.instance_count)
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:dr.first_vertex vertexCount:dr.vertex_count
              instanceCount:dr.instance_count baseInstance:dr.first_instance];
    [enc endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    if (cmd.error) {
      if (error) *error = [[cmd.error localizedDescription] UTF8String];
      return false;
    }
    rgba.resize(size_t(width) * height * 4);
    [target getBytes:rgba.data() bytesPerRow:width * 4 fromRegion:MTLRegionMake2D(0, 0, width, height) mipmapLevel:0];
    return true;
  }
}

bool depth_map(Program& p, const char* vfn, Buffer& vertices, Buffer& instances,
               const std::vector<Draw>& draws, Buffer& uniforms, int size, Buffer& out, std::string* error) {
  @autoreleasepool {
    id<MTLDevice> d = device();
    id<MTLLibrary> lib = (__bridge id<MTLLibrary>)p.handle;
    MTLRenderPipelineDescriptor* desc = [MTLRenderPipelineDescriptor new];
    desc.vertexFunction = [lib newFunctionWithName:[NSString stringWithUTF8String:vfn]];
    desc.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    NSError* err = nil;
    id<MTLRenderPipelineState> state = [d newRenderPipelineStateWithDescriptor:desc error:&err];
    if (!state) {
      if (error) *error = err ? [[err localizedDescription] UTF8String] : "pipeline failed";
      return false;
    }
    MTLTextureDescriptor* t = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:size height:size mipmapped:NO];
    t.usage = MTLTextureUsageRenderTarget;
    t.storageMode = MTLStorageModePrivate;
    id<MTLTexture> depth = [d newTextureWithDescriptor:t];
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.depthAttachment.texture = depth;
    pass.depthAttachment.clearDepth = 1;
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.storeAction = MTLStoreActionStore;
    MTLDepthStencilDescriptor* ds = [MTLDepthStencilDescriptor new];
    ds.depthCompareFunction = MTLCompareFunctionLess;
    ds.depthWriteEnabled = YES;
    id<MTLCommandBuffer> cmd = [queue() commandBuffer];
    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:pass];
    [enc setRenderPipelineState:state];
    [enc setDepthStencilState:[d newDepthStencilStateWithDescriptor:ds]];
    [enc setCullMode:MTLCullModeNone];
    [enc setVertexBuffer:(__bridge id<MTLBuffer>)vertices.handle offset:0 atIndex:0];
    [enc setVertexBuffer:(__bridge id<MTLBuffer>)uniforms.handle offset:0 atIndex:1];
    [enc setVertexBuffer:(__bridge id<MTLBuffer>)instances.handle offset:0 atIndex:2];
    for (const Draw& dr : draws)
      if (dr.vertex_count && dr.instance_count)
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:dr.first_vertex vertexCount:dr.vertex_count
              instanceCount:dr.instance_count baseInstance:dr.first_instance];
    [enc endEncoding];
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    [blit copyFromTexture:depth sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(size, size, 1)
                 toBuffer:(__bridge id<MTLBuffer>)out.handle destinationOffset:0
   destinationBytesPerRow:size * 4 destinationBytesPerImage:size_t(size) * size * 4];
    [blit endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    if (cmd.error) {
      if (error) *error = [[cmd.error localizedDescription] UTF8String];
      return false;
    }
    return true;
  }
}

}  // namespace tessera::gpu
