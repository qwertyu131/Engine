#pragma once
// OpenGL ES backend internals (plan F10 Tasks 7 and 8). Not part of the public RHI.
//   - Commands run at once in the context (as the D3D11 backend does). Only what a compute shader writes needs a barrier.
//   - Orientation: row 0 of every texture is the top row, in uploads, targets and readbacks. The shaders negate clip space y
//     (shaderc --flip-vert-y), so window coordinates are rows too and only the front face changes its sign. Only the copy of a
//     back buffer into its window turns the rows around (GlesSwapchain.cpp).
//   - What the GL context has bound is in StateCache; the state of the RHI is in the command list and is applied before a draw.
//   - GL ends the binding of a deleted name and gives the name out again, so deleting an object clears it from every cache.
//   - Validation (GlesDebug.cpp): GL_KHR_debug, synchronous, and glGetError at the end of a pass and of a frame. WebGL2 has only
//     the second one.
//   - GlesFeatures says what the context can do. No code here asks for the platform.
#include "GlesContext.h"
#include "GlesProcs.h"
#include "rhi/HandlePool.h"
#include "rhi/Multisample.h"
#include "rhi/Rhi.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace eng::rhi {
struct GlesDriverClaims; // GlesTesting.h
}

namespace eng::rhi::gles {

// Storage blocks have fixed numbers in the shader texts (plan F10 section 5): 0..2 in the fragment stage, 3..7 in the vertex stage.
inline constexpr uint32_t kFragmentBlocks = 3, kVertexBlocks = 5;
inline constexpr uint32_t kFramesInFlight = 2;
inline constexpr uint32_t kMaxSpaces = 4;       // the binding convention: frame, view, material, draw
inline constexpr uint32_t kMaxUnits = 32;       // texture units of a program: the least that OpenGL ES 3.0 has
inline constexpr uint32_t kMaxUniformBlocks = 24; // of a program: the same
inline constexpr uint32_t kMaxStorageBlocks = 16; // binding numbers in the shader texts
inline constexpr uint32_t kMaxVertexBuffers = 8;
inline constexpr uint32_t kMaxColorTargets = 8;
inline constexpr uint64_t kOffsetAlignment = 256; // of uniform and storage ranges; no driver may ask for more

constexpr uint64_t alignUp(uint64_t v, uint64_t a) {
    return (v + a - 1) / a * a;
}

// Read once; every branch asks this, never the platform.
struct GlesFeatures {
    int version = 300;
    // The shaders for them (glsl-es320) need the whole of OpenGL ES 3.2 and fragmentStorageUsable(). Always both or none.
    bool compute = false, storage = false;
    StorageLimits storageBlocks; // of the driver, from OpenGL ES 3.2 on
    uint32_t storageBindings = 0;
    bool colorFloat = false, floatLinear = false, anisotropy = false, timerQuery = false, debugOutput = false, clipControl = false;
    bool bc = false, bc6h7 = false, etc2 = false, astc = false;
    bool floatBlend = false; // blending into 32-bit float targets
    uint32_t implicitResolve = 0; // GL_EXT_multisampled_render_to_texture: the most samples; 0 without it
};

// Formats (GlesResources.cpp).
struct TexFormat {
    GLenum internal = 0; // sized; 0 = not a texture format of OpenGL ES
    GLenum format = 0, type = 0; // of uploads; 0 for a compressed format
    bool bgra = false;           // stored as RGBA: the first and third byte change places in uploads and readbacks
};
TexFormat texFormat(Format f);
struct AttribFormat {
    GLint components = 0; // 0 = not a vertex format
    GLenum type = 0;
    bool integer = false, normalized = false;
    const char* shaderType = ""; // reflection name without the count: float32 | uint32 | sint32
};
AttribFormat attribFormat(Format f);
bool isDepthFormat(Format f);

// --- resources ------------------------------------------------------------------------------------
// The GL names live as long as the last user: the pool, a command list that has them bound. GlesDevice makes the shared
// pointers with a deleter that also cleans the caches.

struct Buffer {
    std::array<GLuint, kFramesInFlight> names{}; // dynamic buffers and the transient ring have one per frame in flight
    uint32_t copies = 1, current = 0;
    uint64_t size = 0;       // BufferDesc::size
    uint64_t allocBytes = 0; // of each GL buffer
    BufferUsage usage = BufferUsage::None;
    bool dynamic = false, hostVisible = false;
    uint64_t updatedFrame = 0; // of the last updateBuffer (at most one per frame)
    GLuint name() const { return names[current]; }
};

// A texture with several samples is a renderbuffer, because a render pass is all that reads it. The two kinds of storage do not
// go together in a framebuffer, and most textures need only one: made by the first pass (GlesDevice::framebuffer).
struct Renderbuffers {
    GLuint blit = 0;     // glRenderbufferStorageMultisample; the resolve is a glBlitFramebuffer
    GLuint implicit = 0; // the depth of a pass that resolves by itself (GL_EXT_multisampled_render_to_texture)
};

struct Texture {
    GLuint name = 0; // 0 with several samples
    mutable Renderbuffers buffers;
    GLenum target = GL_TEXTURE_2D; // or GL_TEXTURE_CUBE_MAP
    TextureDesc desc;
    TexFormat format;
    bool filterable = false;
};

struct Sampler {
    GLuint name = 0;
    GLuint oneLevel = 0; // the same with a nearest mip filter, when only the mip filter is linear; else 0
    bool linear = false, linearMips = false;
};

struct ShaderObject { // equal texts are one object
    GLuint name = 0;
    uint64_t id = 0;
};

struct Shader {
    std::shared_ptr<const ShaderObject> object; // null: a shader of a higher tier, no pipeline of this device takes it
    ShaderStage stage = ShaderStage::Vertex;
    int requiredTier = 0;
    std::string entry;
    ShaderReflection reflection;
};

// A linked program with its uniform blocks and texture units numbered. Storage blocks have their numbers in the text.
struct Program {
    GLuint name = 0;
    std::map<std::string, uint32_t> blocks; // uniform block name -> binding point
    std::map<std::string, uint32_t> units;  // sampler uniform name -> texture unit
};

struct Pipeline {
    std::shared_ptr<const Program> program;
    // [space]; null: no resources there. Equal layouts are one object, so most groups match by pointer.
    std::array<std::shared_ptr<const BindGroupLayout>, kMaxSpaces> layouts;
    struct Entry {
        uint32_t space = 0, index = 0; // into layouts[space]->entries
    };
    struct Block {
        uint32_t binding = 0;
        Entry buffer;
    };
    struct Unit {
        uint32_t unit = 0;
        Entry texture;
        std::optional<Entry> sampler; // none: the shader only loads texels
    };
    std::vector<Block> blocks, storage;
    std::vector<Unit> units;
    bool compute = false; // else graphics: the members from here on

    struct Attribute {
        GLuint location = 0;
        AttribFormat format;
        uint32_t buffer = 0, offset = 0;
    };
    std::vector<Attribute> attributes;
    std::vector<VertexBufferLayout> buffers;
    uint32_t vertexLayout = 0; // number of the equal vertex layouts (VAO cache)

    GLenum topology = GL_TRIANGLES;
    RasterState raster;
    DepthState depth;
    GLenum depthFunc = GL_LESS;
    BlendState blend; // of every target
    bool writesColor = false;
    bool vsHasMorphStorage = false;
    uint32_t samples = 1; // GraphicsPipelineDesc::sampleCount
    std::string name;
};

struct Swapchain {
    SwapchainDesc desc; // width and height: of the image, 0 without one
    TextureHandle image;
    bool srgbWindow = false; // the framebuffer of the window encodes what a shader writes
};

struct BindGroup {
    std::shared_ptr<const BindGroupLayout> layout;
    std::vector<std::variant<BufferBinding, TextureHandle, SamplerHandle>> resources; // per layout entry
};

// A group as the command list holds it: the objects themselves, so that a destroy before the draw does no harm.
struct BoundBuffer {
    std::shared_ptr<const Buffer> buffer;
    uint64_t offset = 0, size = 0;
};
struct BoundGroup {
    std::shared_ptr<const BindGroupLayout> layout; // null: no group
    std::vector<std::variant<BoundBuffer, std::shared_ptr<const Texture>, std::shared_ptr<const Sampler>>> resources;
};
using BoundGroups = std::array<BoundGroup, kMaxSpaces>;

// What the GL context has bound now, so that a call which changes nothing is not made. reset() when something else used the
// context (a new frame: a host may draw between two frames).
class StateCache {
public:
    explicit StateCache(const GlesProcs& gl) : gl_(gl) {}
    // `restartIndex`: GL_PRIMITIVE_RESTART_FIXED_INDEX can be enabled (WebGL2 has it always on and refuses the call).
    void reset(bool restartIndex);
    void program(GLuint name);
    void vertexArray(GLuint name);
    void framebuffer(GLuint name); // draw and read
    void texture(uint32_t unit, GLenum target, GLuint name); // for a draw; another unit may be the active one after it
    // For a call that names the target and works on the active unit (glTexStorage2D, glGenerateMipmap): makes `name` its texture
    // and unit 0 the active one.
    void textureToEdit(GLenum target, GLuint name);
    void sampler(uint32_t unit, GLuint name);
    void uniformBuffer(uint32_t binding, GLuint name, uint64_t offset, uint64_t size);
    void storageBuffer(uint32_t binding, GLuint name, uint64_t offset, uint64_t size);
    void enable(GLenum capability, bool on); // blend, cull face, depth test, scissor test
    void blendFunc(bool premultiplied);
    void colorMask(bool on);
    void depthMask(bool on);
    void depthFunc(GLenum func);
    void cullFace(GLenum face);
    void frontFace(GLenum face);
    void viewport(const Viewport& v);
    void scissor(const Rect& r);
    void forgetBuffer(GLuint name);
    void forgetTexture(GLuint name);
    void forgetSampler(GLuint name);
    void forgetProgram(GLuint name);
    void forgetVertexArray(GLuint name);
    void forgetFramebuffer(GLuint name);

private:
    struct Unit {
        GLuint tex2D = 0, cube = 0, sampler = 0;
    };
    struct Range {
        GLuint name = 0;
        uint64_t offset = 0, size = 0;
        bool operator==(const Range&) const = default;
    };
    void activeUnit(uint32_t unit);
    void bufferRange(GLenum target, std::span<std::optional<Range>> ranges, uint32_t binding, const Range& range);
    const GlesProcs& gl_;
    // Empty = not known: the next call is made.
    std::optional<GLuint> program_, vertexArray_, framebuffer_;
    std::optional<uint32_t> activeUnit_;
    std::array<std::optional<Unit>, kMaxUnits> units_;
    std::array<std::optional<Range>, kMaxUniformBlocks> ranges_;
    std::array<std::optional<Range>, kMaxStorageBlocks> storageRanges_;
    std::map<GLenum, bool> enabled_;
    std::optional<bool> premultiplied_, colorMask_, depthMask_;
    std::optional<GLenum> depthFunc_, cullFace_, frontFace_;
    std::optional<std::array<float, 6>> viewport_;
    std::optional<std::array<int64_t, 4>> scissor_;
};

class GlesDevice;

class GlesCommandList final : public ICommandList {
public:
    explicit GlesCommandList(GlesDevice& device) : dev_(device) {}
    void begin();
    // Something outside the list changed what is bound (an upload, a deleted object) or which copy of a buffer is current.
    void invalidate() { groupsStale_ = buffersStale_ = true; }

    void barrier(std::span<const TextureBarrier>) override {} // the API orders the work: no shader writes a texture
    void barrier(std::span<const BufferBarrier> barriers) override; // GlesCompute.cpp
    void beginRenderPass(const RenderPassDesc& desc) override;
    void endRenderPass() override;
    void setPipeline(PipelineHandle pipeline) override;
    void setBindGroup(uint32_t space, BindGroupHandle group) override; // GlesBindGroups.cpp
    void setVertexBuffer(uint32_t slot, BufferHandle buffer, uint64_t offset) override;
    void setIndexBuffer(BufferHandle buffer, IndexType type, uint64_t offset) override;
    void setViewport(const Viewport& viewport) override;
    void setScissor(const Rect& rect) override;
    void draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) override;
    void drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex,
                     uint32_t firstInstance) override;
    void dispatch(uint32_t x, uint32_t y, uint32_t z) override; // GlesCompute.cpp
    void generateMips(TextureHandle texture) override;

private:
    // Everything a draw needs; false: something is missing, the draw is skipped (reported).
    bool applyDraw(bool indexed, int32_t baseVertex, uint32_t firstInstance);
    bool applyBindGroups(const Pipeline& p); // GlesBindGroups.cpp
    // `call` ("draw", "dispatch") is for the messages. The groups have the layouts of the pipeline.
    bool bindResources(const Pipeline& p, const BoundGroups& groups, const char* call);
    bool applyVertexArray(const Pipeline& p, bool indexed, int32_t baseVertex, uint32_t firstInstance);

    struct VertexBuffer {
        std::shared_ptr<const Buffer> buffer;
        uint64_t offset = 0;
    };
    GlesDevice& dev_;
    std::shared_ptr<const Pipeline> pipeline_;
    BoundGroups groups_;
    BoundGroups computeGroups_; // of the compute pipeline that is set; every setPipeline ends them
    std::array<VertexBuffer, kMaxVertexBuffers> vertexBuffers_;
    std::shared_ptr<const Buffer> indexBuffer_;
    IndexType indexType_ = IndexType::Uint16;
    uint64_t indexOffset_ = 0;
    Viewport viewport_;
    Rect scissor_;
    bool groupsStale_ = true, buffersStale_ = true; // since the last draw
    int32_t baseVertex_ = 0;   // what the bound vertex array was made for
    uint32_t firstInstance_ = 0;
    bool indexed_ = false;
    // The open pass.
    bool inRenderPass_ = false;
    std::vector<std::shared_ptr<const Texture>> attachments_;
    std::vector<GLenum> discard_; // attachments with StoreOp::DontCare
    void resolve();
    // The open pass resolves with a blit: number of the colour attachment, texture.
    std::vector<std::pair<uint32_t, TextureHandle>> resolves_;
    GLuint framebuffer_ = 0;
    PassSamples samples_;
    friend class GlesDevice; // samples_, at the end of a frame
};

class GlesDevice final : public IDevice {
public:
    static Result<std::unique_ptr<IDevice>> create(const DeviceDesc& desc, const GlesDriverClaims& claims);
    ~GlesDevice() override;

    const DeviceCaps& caps() const override { return caps_; }
    Result<BufferHandle> createBuffer(const BufferDesc& desc, std::span<const std::byte> init) override;
    Result<void> updateBuffer(BufferHandle buffer, std::span<const std::byte> data) override;
    Result<TextureHandle> createTexture(const TextureDesc& desc, std::span<const SubresourceData> init) override;
    Result<SamplerHandle> createSampler(const SamplerDesc& desc) override;
    Result<ShaderHandle> createShader(const ShaderBlob& blob) override;
    Result<PipelineHandle> createGraphicsPipeline(const GraphicsPipelineDesc& desc) override;
    Result<PipelineHandle> createComputePipeline(const ComputePipelineDesc& desc) override;
    Result<BindGroupHandle> createBindGroup(const BindGroupDesc& desc) override;
    BufferBinding allocTransient(uint64_t size, uint64_t align) override;
    Result<SwapchainHandle> createSwapchain(const SwapchainDesc& desc) override;
    Result<TextureHandle> acquireNextImage(SwapchainHandle swapchain) override;
    Result<void> resizeSwapchain(SwapchainHandle swapchain, uint32_t width, uint32_t height) override;
    Result<void> setSwapchainVsync(SwapchainHandle swapchain, bool vsync) override;
    Result<void> present(SwapchainHandle swapchain) override;
    void destroy(Handle handle) override;
    ICommandList& beginFrame() override;
    Result<void> submitAndWait() override;
    Result<Image> readback(TextureHandle texture) override;
    Result<std::vector<std::byte>> readbackSubresource(TextureHandle texture, uint32_t mip, uint32_t layer) override;
    uint32_t validationErrorCount() const override { return validationErrors_; }
    NativeHandles nativeHandles() const override;
    double gpuFrameMs() const override { return gpuFrameMs_; }

    // --- internal (backend files) ---
    Result<Image> windowImage(SwapchainHandle swapchain); // GlesTesting.h
    bool implicitResolve() const { return features_.implicitResolve > 0; } // the same
    bool hasExtension(std::string_view name) const; // without "GL_"
    bool enter(); // the context is current on return; false after a loss
    const GlesProcs& gl() const { return gl_; }
    StateCache& state() { return state_; }
    HandlePool<std::shared_ptr<Buffer>>& buffers() { return buffers_; }
    bool isSwapchainImage(TextureHandle h);
    HandlePool<std::shared_ptr<const Texture>>& textures() { return textures_; }
    HandlePool<std::shared_ptr<const Sampler>>& samplers() { return samplers_; }
    HandlePool<std::shared_ptr<const Pipeline>>& pipelines() { return pipelines_; }
    HandlePool<BindGroup>& bindGroups() { return bindGroups_; }
    void flushTransient();
    // From the caches, made when missing. The framebuffer is bound on return; 0 = incomplete (reported). `implicit`: with
    // GL_EXT_multisampled_render_to_texture the samples stay in the tile memory and the GPU writes only the resolved texture,
    // which is the colour attachment of this framebuffer; false on return when the driver did not take it (then it is a
    // framebuffer for a blit).
    GLuint framebuffer(const RenderPassDesc& desc, bool& implicit);
    // Nothing of the pass needs the samples before or after it, and its only colour attachment is resolved.
    bool canResolveImplicitly(const RenderPassDesc& desc);
    GLuint vertexArray(const Pipeline& p, std::span<const std::pair<GLuint, uint64_t>> buffers, GLuint indexBuffer);
    // --- errors (GlesDebug.cpp)
    void reportValidation(const std::string& message); // an RHI-level validation error (counted: exit 4)
    // glGetError. Without validation it does nothing, because in a browser the call waits for the GPU process; `sync`: the
    // caller waits anyway, so look for a lost context.
    void drainErrors(const char* where, bool sync = false);
    void onDebugMessage(GLenum source, GLenum type, GLuint id, GLenum severity, std::string_view text);

private:
    static constexpr uint64_t kTransientRingBytes = 4ull << 20;
    static constexpr size_t kMaxVertexArrays = 4096; // base vertices and offsets make new ones: start again above this

    GlesDevice() : state_(gl_) {}
    Result<void> init(const DeviceDesc& desc, const GlesDriverClaims& claims);
    void readFeatures(const GlesDriverClaims& claims);
    void fillCaps();
    FormatCaps formatCaps(Format f) const;
    uint32_t sampleCounts(Format f) const; // bit n = 2^n samples
    GLuint renderbuffer(const Texture& t, bool implicit);
    Result<TextureHandle> createMultisampled(const TextureDesc& desc);
    void eraseFramebuffers(GLuint name, bool renderbuffer);
    Result<void> frameStatus(); // status(), then wrong sample counts
    void label(GLenum type, GLuint name, const std::string& text);
    std::shared_ptr<Buffer> makeBuffer(Buffer desc, std::span<const std::byte> init, const std::string& name);
    // Vertex and fragment shader, or a compute shader alone.
    Result<std::shared_ptr<const Program>> link(std::span<const Shader* const> shaders);
    // Links the shaders and fills the members of `p` for its resources.
    Result<void> bindProgram(Pipeline& p, std::span<const Shader* const> shaders, std::vector<BindGroupLayout>&& layouts);
    std::shared_ptr<const BindGroupLayout> internLayout(BindGroupLayout&& layout);
    void forgetVertexArrays();
    Result<std::vector<std::byte>> readPixels(const Texture& t, uint32_t mip, uint32_t layer, GLenum format, GLenum type,
                                              uint32_t texelBytes);
    // --- errors (GlesDebug.cpp)
    void startDebugOutput();
    void checkReset(); // GL_KHR_robustness: sets lost_
    void count(const std::string& text);
    Error lostError() const { return Error{kExitDeviceLost, "gles: context lost"}; }
    Result<void> status() const; // Error{4} with the first message when errors were counted
    // --- GPU time (GlesQueries.cpp)
    void beginTimer();
    void endTimer();
    void readTimers(); // takes the results that are ready; never waits
    // --- swapchains (GlesSwapchain.cpp)
    Result<void> resizeImage(Swapchain& sc, uint32_t width, uint32_t height);
    // Makes the window current and draws the back buffer into it; the size of the window, 0 x 0 = nothing to draw into.
    Result<std::pair<uint32_t, uint32_t>> copyToWindow(const Swapchain& sc);

    std::unique_ptr<GlesContext> context_;
    void* window_ = nullptr; // the window that is current between two calls: of the last swapchain that was used
    GlesProcs gl_;
    StateCache state_;
    GlesFeatures features_;
    std::string extensions_; // " GL_a GL_b "
    bool restartIndex_ = false; // StateCache::reset
    DeviceCaps caps_;
    bool validation_ = false, lost_ = false, recording_ = false;
    uint64_t frame_ = 0;
    uint64_t nextId_ = 1;

    uint32_t validationErrors_ = 0;
    std::string firstMessage_;
    uint32_t debugErrors_ = 0; // GL errors that GL_KHR_debug reported and glGetError has not given yet

    HandlePool<std::shared_ptr<Buffer>> buffers_;
    HandlePool<std::shared_ptr<const Texture>> textures_;
    HandlePool<std::shared_ptr<const Sampler>> samplers_;
    HandlePool<Shader> shaders_;
    HandlePool<std::shared_ptr<const Pipeline>> pipelines_;
    HandlePool<BindGroup> bindGroups_;
    HandlePool<Swapchain> swapchains_;
    std::shared_ptr<const Program> copyProgram_; // copyToWindow
    GLint copyConversion_ = -1; // its uniform
    GLuint copySampler_ = 0;    // for a window of another size: linear
    std::vector<std::shared_ptr<const BindGroupLayout>> layouts_;
    std::map<std::vector<uint8_t>, std::weak_ptr<const ShaderObject>> shaderObjects_; // key: stage, text
    std::map<std::pair<uint64_t, uint64_t>, std::weak_ptr<const Program>> programs_;  // key: ShaderObject::id
    std::map<std::vector<uint32_t>, uint32_t> vertexLayouts_;
    std::map<std::vector<uint64_t>, GLuint> vertexArrays_;
    // Key: name, level, layer of every attachment. A renderbuffer has the level kRenderbufferLevel: its names are another
    // number range than those of textures. An implicit resolve has kImplicitLevel + the samples.
    std::map<std::vector<uint32_t>, GLuint> framebuffers_;
    static constexpr uint32_t kRenderbufferLevel = UINT32_MAX, kImplicitLevel = 0x10000;
    GLuint readFramebuffer_ = 0;

    BufferHandle ring_; // transient uniforms
    std::vector<std::byte> ringShadow_;
    uint64_t ringUsed_ = 0, ringFlushed_ = 0;

    struct FrameTimer {
        GLuint query = 0;
        bool pending = false; // ended, the result not read yet
    };
    std::array<FrameTimer, kFramesInFlight + 2> timers_; // a frame without a free one is not measured
    uint32_t timerIndex_ = 0;
    bool timing_ = false;
    double gpuFrameMs_ = 0.0;
    std::unique_ptr<GlesCommandList> cmdList_; // last: it holds resources
};

} // namespace eng::rhi::gles
