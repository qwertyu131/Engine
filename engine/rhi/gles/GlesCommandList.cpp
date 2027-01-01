// OpenGL ES command recording (plan F10 Task 7): straight into the context, through StateCache.
#include "GlesCommon.h"

#include "core/Assert.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace eng::rhi::gles {

// --- StateCache -------------------------------------------------------------------------------------

namespace {
// True when `cache` was not `value`; it is now.
template <class T>
bool changes(std::optional<T>& cache, const T& value) {
    if (cache == value) {
        return false;
    }
    cache = value;
    return true;
}
void forget(std::optional<GLuint>& cache, GLuint name) {
    if (cache == name) {
        cache.reset();
    }
}
} // namespace

void StateCache::reset(bool restartIndex) {
    program_.reset();
    vertexArray_.reset();
    framebuffer_.reset();
    activeUnit_.reset();
    units_.fill(std::nullopt);
    ranges_.fill(std::nullopt);
    storageRanges_.fill(std::nullopt);
    enabled_.clear();
    premultiplied_.reset();
    colorMask_.reset();
    depthMask_.reset();
    depthFunc_.reset();
    cullFace_.reset();
    frontFace_.reset();
    viewport_.reset();
    scissor_.reset();
    // Never changed by the backend. Dithering is on at first and would change the lowest bit of an 8-bit target.
    for (const GLenum off : {GL_DITHER, GL_STENCIL_TEST, GL_POLYGON_OFFSET_FILL, GL_RASTERIZER_DISCARD,
                             GL_SAMPLE_ALPHA_TO_COVERAGE, GL_SAMPLE_COVERAGE}) {
        gl_.Disable(off);
    }
    if (restartIndex) { // as D3D and WebGL2
        gl_.Enable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    }
    gl_.BlendEquation(GL_FUNC_ADD);
}

void StateCache::program(GLuint name) {
    if (changes(program_, name)) {
        gl_.UseProgram(name);
    }
}

void StateCache::vertexArray(GLuint name) {
    if (changes(vertexArray_, name)) {
        gl_.BindVertexArray(name);
    }
}

void StateCache::framebuffer(GLuint name) {
    if (changes(framebuffer_, name)) {
        gl_.BindFramebuffer(GL_FRAMEBUFFER, name);
    }
}

void StateCache::activeUnit(uint32_t unit) {
    if (changes(activeUnit_, unit)) {
        gl_.ActiveTexture(GL_TEXTURE0 + unit);
    }
}

void StateCache::textureToEdit(GLenum target, GLuint name) {
    texture(0, target, name);
    activeUnit(0); // texture() does nothing when unit 0 has the texture already
}

void StateCache::texture(uint32_t unit, GLenum target, GLuint name) {
    std::optional<Unit>& u = units_[unit];
    const bool cube = target == GL_TEXTURE_CUBE_MAP;
    if (u && (cube ? u->cube : u->tex2D) == name) {
        return;
    }
    activeUnit(unit);
    if (!u) {
        gl_.BindTexture(cube ? GL_TEXTURE_2D : GL_TEXTURE_CUBE_MAP, 0);
        gl_.BindSampler(unit, 0);
        u = Unit{};
    }
    gl_.BindTexture(target, name);
    (cube ? u->cube : u->tex2D) = name;
}

void StateCache::sampler(uint32_t unit, GLuint name) { // after texture() of the unit
    if (units_[unit]->sampler != name) {
        gl_.BindSampler(unit, name);
        units_[unit]->sampler = name;
    }
}

void StateCache::bufferRange(GLenum target, std::span<std::optional<Range>> ranges, uint32_t binding, const Range& range) {
    if (changes(ranges[binding], range)) {
        gl_.BindBufferRange(target, binding, range.name, static_cast<GLintptr>(range.offset),
                            static_cast<GLsizeiptr>(range.size));
    }
}

void StateCache::uniformBuffer(uint32_t binding, GLuint name, uint64_t offset, uint64_t size) {
    bufferRange(GL_UNIFORM_BUFFER, ranges_, binding, {name, offset, size});
}

void StateCache::storageBuffer(uint32_t binding, GLuint name, uint64_t offset, uint64_t size) {
    bufferRange(GL_SHADER_STORAGE_BUFFER, storageRanges_, binding, {name, offset, size});
}

void StateCache::enable(GLenum capability, bool on) {
    const auto [it, unknown] = enabled_.emplace(capability, on);
    if (unknown || it->second != on) {
        (on ? gl_.Enable : gl_.Disable)(capability);
        it->second = on;
    }
}

void StateCache::blendFunc(bool premultiplied) {
    if (changes(premultiplied_, premultiplied)) {
        gl_.BlendFuncSeparate(premultiplied ? GL_ONE : GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    }
}

void StateCache::colorMask(bool on) {
    if (changes(colorMask_, on)) {
        const GLboolean v = on ? GL_TRUE : GL_FALSE;
        gl_.ColorMask(v, v, v, v);
    }
}

void StateCache::depthMask(bool on) {
    if (changes(depthMask_, on)) {
        gl_.DepthMask(on ? GL_TRUE : GL_FALSE);
    }
}

void StateCache::depthFunc(GLenum func) {
    if (changes(depthFunc_, func)) {
        gl_.DepthFunc(func);
    }
}

void StateCache::cullFace(GLenum face) {
    if (changes(cullFace_, face)) {
        gl_.CullFace(face);
    }
}

void StateCache::frontFace(GLenum face) {
    if (changes(frontFace_, face)) {
        gl_.FrontFace(face);
    }
}

void StateCache::viewport(const Viewport& v) {
    if (changes(viewport_, {v.x, v.y, v.width, v.height, v.minDepth, v.maxDepth})) {
        gl_.Viewport(static_cast<GLint>(v.x), static_cast<GLint>(v.y), static_cast<GLsizei>(v.width),
                     static_cast<GLsizei>(v.height)); // whole pixels: OpenGL ES has no other viewport
        gl_.DepthRangef(v.minDepth, v.maxDepth);
    }
}

void StateCache::scissor(const Rect& r) {
    if (changes(scissor_, {r.x, r.y, r.width, r.height})) {
        gl_.Scissor(r.x, r.y, static_cast<GLsizei>(r.width), static_cast<GLsizei>(r.height));
    }
}

void StateCache::forgetBuffer(GLuint name) {
    const auto drop = [&](auto& ranges) {
        for (std::optional<Range>& r : ranges) {
            if (r && r->name == name) {
                r.reset();
            }
        }
    };
    drop(ranges_);
    drop(storageRanges_);
}

void StateCache::forgetTexture(GLuint name) {
    for (std::optional<Unit>& u : units_) {
        if (u && (u->tex2D == name || u->cube == name)) {
            u.reset();
        }
    }
}

void StateCache::forgetSampler(GLuint name) {
    for (std::optional<Unit>& u : units_) {
        if (u && u->sampler == name) {
            u.reset();
        }
    }
}

void StateCache::forgetProgram(GLuint name) {
    forget(program_, name);
}
void StateCache::forgetVertexArray(GLuint name) {
    forget(vertexArray_, name);
}
void StateCache::forgetFramebuffer(GLuint name) {
    forget(framebuffer_, name);
}

// --- command list -----------------------------------------------------------------------------------

namespace {
// Clears colour target `index`. The call for floats is undefined for an integer format. As in D3D a number outside the range of
// the format becomes the nearest one inside; without that OpenGL ES leaves the result open. unit.rhi.cross compares it with D3D11
// and D3D12.
void clearColor(const GlesProcs& gl, GLint index, Format format, const float (&color)[4]) {
    const AttribFormat f = attribFormat(format);
    if (!f.integer) {
        gl.ClearBufferfv(GL_COLOR, index, color);
        return;
    }
    const auto convert = [&]<class T>(T (&out)[4], double least, double most) {
        for (int k = 0; k < 4; ++k) {
            out[k] = static_cast<T>(std::fmin(std::fmax(color[k], least), most));
        }
    };
    if (f.type == GL_INT) {
        GLint v[4];
        convert(v, INT32_MIN, INT32_MAX);
        gl.ClearBufferiv(GL_COLOR, index, v);
    } else {
        GLuint v[4];
        convert(v, 0, f.type == GL_UNSIGNED_BYTE ? UINT8_MAX : f.type == GL_UNSIGNED_SHORT ? UINT16_MAX : UINT32_MAX);
        gl.ClearBufferuiv(GL_COLOR, index, v);
    }
}
} // namespace

void GlesCommandList::begin() {
    pipeline_.reset();
    groups_ = {};
    computeGroups_ = {};
    vertexBuffers_ = {};
    indexBuffer_.reset();
    viewport_ = {};
    scissor_ = {};
    groupsStale_ = buffersStale_ = true;
    inRenderPass_ = false;
    attachments_.clear();
    discard_.clear();
    resolves_.clear();
    samples_.end();
}

void GlesCommandList::beginRenderPass(const RenderPassDesc& desc) {
    ENG_ASSERT_MSG(!inRenderPass_, "beginRenderPass inside a render pass");
    if (!dev_.enter()) {
        return;
    }
    attachments_.clear();
    discard_.clear();
    resolves_.clear();
    const auto lookup = [this](TextureHandle h) {
        const auto* t = dev_.textures().tryGet(h.id);
        return t ? AttachmentSamples{&(*t)->desc, dev_.isSwapchainImage(h)} : AttachmentSamples{};
    };
    if (!samples_.begin(desc, lookup, "gles")) {
        return;
    }
    const auto attach = [&](TextureHandle handle, TextureUsage usage, uint32_t mip, uint32_t layer) {
        const auto* t = dev_.textures().tryGet(handle.id);
        if (!t || !any((*t)->desc.usage, usage) || mip >= (*t)->desc.mipLevels || layer >= (*t)->desc.arrayLayers) {
            dev_.reportValidation("beginRenderPass: an attachment is destroyed, has not the usage or not this mip or layer; pass "
                                  "skipped");
            return false;
        }
        attachments_.push_back(*t);
        return true;
    };
    for (const ColorAttachment& c : desc.colors) {
        if (!attach(c.texture, TextureUsage::RenderTarget, c.mipLevel, c.arrayLayer)) {
            attachments_.clear();
            return;
        }
    }
    if (desc.depth.texture && !attach(desc.depth.texture, TextureUsage::DepthStencil, 0, 0)) {
        attachments_.clear();
        return;
    }
    bool implicit = true;
    framebuffer_ = dev_.framebuffer(desc, implicit);
    if (framebuffer_ == 0) {
        attachments_.clear();
        return;
    }
    inRenderPass_ = true;
    groupsStale_ = true; // a group of an earlier pass may have an attachment of this one (bindResources)
    const GlesProcs& gl = dev_.gl();
    // A clear obeys the scissor and the masks.
    dev_.state().enable(GL_SCISSOR_TEST, false);
    dev_.state().colorMask(true);
    dev_.state().depthMask(true);
    std::vector<GLenum> unknown;
    for (size_t i = 0; i < desc.colors.size(); ++i) {
        const ColorAttachment& c = desc.colors[i];
        const GLenum attachment = GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(i);
        if (c.load == LoadOp::Clear) {
            clearColor(gl, static_cast<GLint>(i), attachments_[i]->desc.format, c.clear);
        } else if (c.load == LoadOp::DontCare) {
            unknown.push_back(attachment);
        }
        if (c.store == StoreOp::DontCare && !implicit) { // else the attachment is the resolved texture
            discard_.push_back(attachment);
        }
        if (c.resolve && !implicit) {
            resolves_.emplace_back(static_cast<uint32_t>(i), c.resolve);
        }
    }
    if (desc.depth.texture) {
        const bool stencil = attachments_.back()->desc.format == Format::D24_UNORM_S8_UINT;
        const GLenum attachment = stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT;
        if (desc.depth.load == LoadOp::Clear) {
            stencil ? gl.ClearBufferfi(GL_DEPTH_STENCIL, 0, desc.depth.clearDepth, 0)
                    : gl.ClearBufferfv(GL_DEPTH, 0, &desc.depth.clearDepth);
        } else if (desc.depth.load == LoadOp::DontCare) {
            unknown.push_back(attachment);
        }
        if (desc.depth.store == StoreOp::DontCare) {
            discard_.push_back(attachment);
        }
    }
    if (!unknown.empty()) {
        gl.InvalidateFramebuffer(GL_FRAMEBUFFER, static_cast<GLsizei>(unknown.size()), unknown.data());
    }
    for (const ColorAttachment& c : desc.colors) {
        if (c.resolve) {
            attachments_.push_back(*dev_.textures().get(c.resolve.id)); // bindResources: not sampled in this pass
        }
    }
}

// A blit from several samples to one averages them. Only the scissor test applies to it.
void GlesCommandList::resolve() {
    const GlesProcs& gl = dev_.gl();
    dev_.state().enable(GL_SCISSOR_TEST, false);
    for (const auto& [index, to] : resolves_) {
        RenderPassDesc target;
        target.colors.push_back({to});
        const auto* t = dev_.textures().get(to.id);
        bool implicit = false;
        if (!t || dev_.framebuffer(target, implicit) == 0) {
            continue; // reported
        }
        gl.BindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer_);
        gl.ReadBuffer(GL_COLOR_ATTACHMENT0 + index);
        const auto w = static_cast<GLint>((*t)->desc.width), h = static_cast<GLint>((*t)->desc.height);
        gl.BlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        dev_.state().framebuffer(framebuffer_); // for reads too again
    }
    resolves_.clear();
}

void GlesCommandList::endRenderPass() {
    samples_.end();
    if (!inRenderPass_) {
        return; // the pass was skipped and reported
    }
    if (!resolves_.empty()) {
        resolve();
    }
    if (!discard_.empty()) {
        dev_.gl().InvalidateFramebuffer(GL_FRAMEBUFFER, static_cast<GLsizei>(discard_.size()), discard_.data());
    }
    inRenderPass_ = false;
    attachments_.clear();
    dev_.drainErrors("in a render pass");
}

void GlesCommandList::setPipeline(PipelineHandle pipeline) {
    computeGroups_ = {};
    if (const auto* p = dev_.pipelines().get(pipeline.id); p && *p != pipeline_) {
        pipeline_ = *p;
        groupsStale_ = buffersStale_ = true;
    }
}

void GlesCommandList::setVertexBuffer(uint32_t slot, BufferHandle buffer, uint64_t offset) {
    const auto* b = dev_.buffers().get(buffer.id);
    if (slot >= kMaxVertexBuffers || !b) {
        return;
    }
    vertexBuffers_[slot] = {*b, offset};
    buffersStale_ = true;
}

void GlesCommandList::setIndexBuffer(BufferHandle buffer, IndexType type, uint64_t offset) {
    if (const auto* b = dev_.buffers().get(buffer.id)) {
        if (!any((*b)->usage, BufferUsage::Index)) {
            dev_.reportValidation("setIndexBuffer with a buffer without Index usage; bind skipped");
            return;
        }
        buffersStale_ = buffersStale_ || indexBuffer_ != *b;
        indexBuffer_ = *b;
        indexType_ = type;
        indexOffset_ = offset;
    }
}

void GlesCommandList::setViewport(const Viewport& viewport) {
    viewport_ = viewport;
}

void GlesCommandList::setScissor(const Rect& rect) {
    scissor_ = rect;
}

bool GlesCommandList::applyVertexArray(const Pipeline& p, bool indexed, int32_t baseVertex, uint32_t firstInstance) {
    if (!buffersStale_ && baseVertex == baseVertex_ && firstInstance == firstInstance_ && indexed == indexed_) {
        return true;
    }
    // OpenGL ES 3.0 has neither a base vertex nor a first instance: they move the offsets of the buffers.
    std::vector<std::pair<GLuint, uint64_t>> buffers(p.buffers.size());
    for (const Pipeline::Attribute& a : p.attributes) {
        const VertexBuffer& v = vertexBuffers_[a.buffer];
        if (!v.buffer || !any(v.buffer->usage, BufferUsage::Vertex)) {
            dev_.reportValidation(std::format("draw: vertex buffer {} is not set or has no Vertex usage; draw skipped", a.buffer));
            return false;
        }
        const VertexBufferLayout& layout = p.buffers[a.buffer];
        const int64_t offset =
            static_cast<int64_t>(v.offset) + int64_t(layout.stride) * (layout.perInstance ? int64_t(firstInstance) : baseVertex);
        if (offset < 0) {
            dev_.reportValidation(std::format("draw: base vertex {} is before the start of vertex buffer {}; draw skipped",
                                              baseVertex, a.buffer));
            return false;
        }
        buffers[a.buffer] = {v.buffer->name(), static_cast<uint64_t>(offset)};
    }
    dev_.state().vertexArray(dev_.vertexArray(p, buffers, indexed ? indexBuffer_->name() : 0));
    buffersStale_ = false;
    baseVertex_ = baseVertex;
    firstInstance_ = firstInstance;
    indexed_ = indexed;
    return true;
}

bool GlesCommandList::applyDraw(bool indexed, int32_t baseVertex, uint32_t firstInstance) {
    if (!dev_.enter()) {
        return false;
    }
    if (pipeline_ ? !samples_.draw(pipeline_->samples, pipeline_->name, "gles") : samples_.refused()) {
        return false;
    }
    const bool graphics = pipeline_ && !pipeline_->compute;
    if (!inRenderPass_ || !graphics) {
        dev_.reportValidation(std::format("draw without {}; draw skipped", graphics ? "a render pass" : "a graphics pipeline"));
        return false;
    }
    if (indexed && !indexBuffer_) {
        dev_.reportValidation("drawIndexed without an index buffer; draw skipped");
        return false;
    }
    const Pipeline& p = *pipeline_;
    StateCache& state = dev_.state();
    dev_.flushTransient(); // uniforms written since the last draw
    if (groupsStale_ && !applyBindGroups(p)) {
        return false;
    }
    groupsStale_ = false;
    if (!applyVertexArray(p, indexed, baseVertex, firstInstance)) {
        return false;
    }
    state.program(p.program->name);
    state.enable(GL_CULL_FACE, p.raster.cull != CullMode::None);
    if (p.raster.cull != CullMode::None) {
        state.cullFace(p.raster.cull == CullMode::Front ? GL_FRONT : GL_BACK);
    }
    // GL looks at the triangle with row 0 at the bottom, the RHI with row 0 at the top.
    state.frontFace(p.raster.frontFace == FrontFace::Clockwise ? GL_CCW : GL_CW);
    state.enable(GL_DEPTH_TEST, p.depth.test);
    if (p.depth.test) {
        state.depthFunc(p.depthFunc);
    }
    state.depthMask(p.depth.test && p.depth.write);
    state.enable(GL_BLEND, p.blend.enable);
    if (p.blend.enable) {
        state.blendFunc(p.blend.premultiplied);
    }
    state.colorMask(p.writesColor);
    state.viewport(viewport_);
    state.enable(GL_SCISSOR_TEST, true);
    state.scissor(scissor_);
    return true;
}

void GlesCommandList::draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) {
    if (applyDraw(false, 0, firstInstance)) {
        dev_.gl().DrawArraysInstanced(pipeline_->topology, static_cast<GLint>(firstVertex), static_cast<GLsizei>(vertexCount),
                                      static_cast<GLsizei>(instanceCount));
    }
}

void GlesCommandList::drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex,
                                  uint32_t firstInstance) {
    ENG_ASSERT_MSG(!pipeline_ || !pipeline_->vsHasMorphStorage || baseVertex == 0,
                   "morph meshes draw with base vertex 0 (SV_VertexID includes it on Vulkan)");
    if (applyDraw(true, baseVertex, firstInstance)) {
        const bool wide = indexType_ == IndexType::Uint32;
        const auto offset = static_cast<uintptr_t>(indexOffset_ + uint64_t(firstIndex) * (wide ? 4 : 2));
        dev_.gl().DrawElementsInstanced(pipeline_->topology, static_cast<GLsizei>(indexCount),
                                        wide ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT, reinterpret_cast<const void*>(offset),
                                        static_cast<GLsizei>(instanceCount));
    }
}

void GlesCommandList::generateMips(TextureHandle texture) {
    ENG_ASSERT_MSG(!inRenderPass_, "generateMips inside a render pass");
    const auto* t = dev_.textures().get(texture.id);
    if (!t || !dev_.enter()) {
        return;
    }
    ENG_ASSERT_MSG(any((*t)->desc.usage, TextureUsage::GenerateMips), "generateMips needs TextureUsage::GenerateMips");
    dev_.state().textureToEdit((*t)->target, (*t)->name);
    dev_.gl().GenerateMipmap((*t)->target);
    groupsStale_ = true; // unit 0 has another texture
}

} // namespace eng::rhi::gles
