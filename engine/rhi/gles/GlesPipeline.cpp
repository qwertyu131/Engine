// OpenGL ES shaders and pipelines (plan F10 Tasks 7 and 8; GlesCompute.cpp has the compute pipeline). A program is a pair of
// shaders or one compute shader: equal texts are one GL shader and equal pairs one program, because linking is what costs time
// and many pipelines differ only in their state.
#include "GlesCommon.h"

#include <algorithm>
#include <format>

namespace eng::rhi::gles {

namespace {

std::string infoLog(const GlesProcs& gl, GLuint name, bool program) {
    GLint length = 0;
    (program ? gl.GetProgramiv : gl.GetShaderiv)(name, GL_INFO_LOG_LENGTH, &length);
    std::string text(static_cast<size_t>(std::max(0, length)) + 1, '\0');
    GLsizei written = 0;
    (program ? gl.GetProgramInfoLog : gl.GetShaderInfoLog)(name, static_cast<GLsizei>(text.size()), &written, text.data());
    text.resize(static_cast<size_t>(std::max(0, written)));
    while (!text.empty() && (text.back() == '\n' || text.back() == '\0')) {
        text.pop_back();
    }
    return text;
}

GLenum toGl(CompareOp c) {
    switch (c) {
    case CompareOp::Never: return GL_NEVER;
    case CompareOp::Less: return GL_LESS;
    case CompareOp::LessEqual: return GL_LEQUAL;
    case CompareOp::Equal: return GL_EQUAL;
    case CompareOp::Greater: return GL_GREATER;
    case CompareOp::GreaterEqual: return GL_GEQUAL;
    case CompareOp::Always: return GL_ALWAYS;
    }
    return GL_ALWAYS;
}

GLenum toGl(PrimitiveTopology t) {
    switch (t) {
    case PrimitiveTopology::TriangleList: return GL_TRIANGLES;
    case PrimitiveTopology::TriangleStrip: return GL_TRIANGLE_STRIP;
    case PrimitiveTopology::LineList: return GL_LINES;
    case PrimitiveTopology::PointList: return GL_POINTS;
    }
    return GL_TRIANGLES;
}

bool isMorphStorage(const ReflectedResource& r) {
    return (r.kind == "storage_ro" || r.kind == "storage_rw") && r.name.starts_with("morph");
}

} // namespace

Result<ShaderHandle> GlesDevice::createShader(const ShaderBlob& blob) {
    if (!enter()) {
        return std::unexpected(lostError());
    }
    if (blob.backend != Backend::GLES) {
        return std::unexpected(Error{
            kExitUsage, std::format("gles: createShader with a {} blob ({})", toString(blob.backend), blob.entry)});
    }
    Shader s;
    s.stage = blob.stage;
    s.entry = blob.entry;
    s.reflection = blob.reflection;
    if (s.reflection.target != "glsl-es300" && s.reflection.target != "glsl-es320") {
        return std::unexpected(Error{kExitUsage, std::format("gles: {}: shader target '{}' is not one of OpenGL ES", blob.entry,
                                                             s.reflection.target)});
    }
    s.requiredTier = s.reflection.target == "glsl-es320" ? 1 : 0;
    if (s.requiredTier > caps_.tier) { // the pipeline that uses it is refused with the tier named, as on D3D11
        return ShaderHandle{shaders_.add(std::move(s))};
    }
    for (const ReflectedResource& r : s.reflection.resources) {
        if (r.kind.starts_with("storage_") && (r.glslBlock < 0 || r.glslBlock >= int32_t(kMaxStorageBlocks))) {
            return std::unexpected(Error{kExitUsage, std::format("gles: {}: the storage buffer {} has the binding {}, not one of 0 "
                                                                 "to {}",
                                                                 blob.entry, r.name, r.glslBlock, kMaxStorageBlocks - 1)});
        }
    }
    std::vector<uint8_t> key{static_cast<uint8_t>(blob.stage)};
    key.insert(key.end(), blob.code.begin(), blob.code.end());
    std::weak_ptr<const ShaderObject>& cached = shaderObjects_[key];
    s.object = cached.lock();
    if (!s.object) {
        auto* object = new ShaderObject;
        object->id = nextId_++;
        object->name = gl_.CreateShader(blob.stage == ShaderStage::Vertex     ? GL_VERTEX_SHADER
                                        : blob.stage == ShaderStage::Fragment ? GL_FRAGMENT_SHADER
                                                                              : GL_COMPUTE_SHADER);
        s.object = std::shared_ptr<const ShaderObject>(object, [this, key](const ShaderObject* o) {
            if (const auto it = shaderObjects_.find(key); it != shaderObjects_.end() && it->second.expired()) {
                shaderObjects_.erase(it);
            }
            gl_.DeleteShader(o->name);
            delete o;
        });
        const auto* text = reinterpret_cast<const GLchar*>(blob.code.data());
        const GLint length = static_cast<GLint>(blob.code.size());
        gl_.ShaderSource(object->name, 1, &text, &length);
        gl_.CompileShader(object->name);
        GLint compiled = 0;
        gl_.GetShaderiv(object->name, GL_COMPILE_STATUS, &compiled);
        if (!compiled) {
            return std::unexpected(Error{kExitValidation, std::format("gles: {} does not compile: {}", blob.entry,
                                                                      infoLog(gl_, object->name, false))});
        }
        label(GL_SHADER_KHR, object->name, blob.entry);
        cached = s.object;
    }
    drainErrors("in createShader");
    return ShaderHandle{shaders_.add(std::move(s))};
}

Result<std::shared_ptr<const Program>> GlesDevice::link(std::span<const Shader* const> shaders) {
    const std::pair key{shaders.front()->object->id, shaders.size() > 1 ? shaders.back()->object->id : 0};
    std::weak_ptr<const Program>& cached = programs_[key];
    if (auto p = cached.lock()) {
        return p;
    }
    auto* made = new Program;
    made->name = gl_.CreateProgram();
    const std::shared_ptr<const Program> p(made, [this, key](const Program* o) {
        if (const auto it = programs_.find(key); it != programs_.end() && it->second.expired()) {
            programs_.erase(it);
        }
        state_.forgetProgram(o->name);
        gl_.DeleteProgram(o->name);
        delete o;
    });
    std::string names;
    for (const Shader* s : shaders) {
        names += (names.empty() ? "" : " + ") + s->entry;
        gl_.AttachShader(made->name, s->object->name);
    }
    gl_.LinkProgram(made->name);
    context_->waitForLink();
    GLint linked = 0;
    gl_.GetProgramiv(made->name, GL_LINK_STATUS, &linked);
    if (!linked) {
        return std::unexpected(
            Error{kExitValidation, std::format("gles: {} does not link: {}", names, infoLog(gl_, made->name, true))});
    }
    label(GL_PROGRAM_KHR, made->name, names);
    // OpenGL ES 3.0 has no binding numbers in the text. A block or a uniform of the same name in both stages is one.
    state_.program(made->name);
    for (const Shader* s : shaders) {
        for (const ReflectedResource& r : s->reflection.resources) {
            if (r.kind == "cbuffer") {
                const auto binding = static_cast<uint32_t>(made->blocks.size());
                const std::string block = "type_" + r.name; // SPIRV-Cross names the block after the HLSL type
                const GLuint index = gl_.GetUniformBlockIndex(made->name, block.c_str());
                if (index == GL_INVALID_INDEX) {
                    return std::unexpected(Error{kExitValidation, std::format("gles: {}: no uniform block {}", names, block)});
                }
                if (made->blocks.emplace(r.name, binding).second) {
                    gl_.UniformBlockBinding(made->name, index, binding);
                }
            }
            for (const GlslUnit& u : r.glslUnits) {
                const auto unit = static_cast<uint32_t>(made->units.size());
                if (made->units.emplace(u.uniform, unit).second) {
                    gl_.Uniform1i(gl_.GetUniformLocation(made->name, u.uniform.c_str()), static_cast<GLint>(unit)); // -1: ignored
                }
            }
        }
    }
    if (made->blocks.size() > kMaxUniformBlocks || made->units.size() > kMaxUnits) {
        return std::unexpected(Error{kExitUsage, std::format("gles: {}: {} uniform blocks and {} texture units, the limits are {} "
                                                             "and {}",
                                                             names, made->blocks.size(), made->units.size(), kMaxUniformBlocks,
                                                             kMaxUnits)});
    }
    cached = p;
    return p;
}

Result<PipelineHandle> GlesDevice::createGraphicsPipeline(const GraphicsPipelineDesc& desc) {
    if (!enter()) {
        return std::unexpected(lostError());
    }
    const auto fail = [](const std::string& what) { return std::unexpected(Error{kExitUsage, "gles: " + what}); };
    const Shader* vs = shaders_.tryGet(desc.vs.id);
    const Shader* ps = shaders_.tryGet(desc.ps.id);
    if (!vs || !ps || vs->stage != ShaderStage::Vertex || ps->stage != ShaderStage::Fragment) {
        return fail("createGraphicsPipeline needs a vertex and a pixel shader");
    }
    if (const int need = std::max(vs->requiredTier, ps->requiredTier); need > caps_.tier) {
        return std::unexpected(
            Error{kExitNoBackend, std::format("pipeline needs TIER {}, device is TIER {}", need, caps_.tier)});
    }
    auto layouts = deriveBindGroupLayouts(vs->reflection, ps->reflection);
    if (!layouts) {
        return fail(layouts.error().message);
    }
    if (desc.colorFormats.size() > caps_.maxColorAttachments) {
        return fail(std::format("{} colour targets, the device has {}", desc.colorFormats.size(), caps_.maxColorAttachments));
    }
    Pipeline p;
    // One blend state for all targets: OpenGL ES 3.0 has no other, and no pipeline of the engine needs more.
    if (auto r = checkPipelineSamples(desc, [this](Format f) { return sampleCounts(f); }, "gles"); !r) {
        return std::unexpected(r.error());
    }
    const auto blendOf = [&](size_t i) { return i < desc.blend.size() ? desc.blend[i] : BlendState{}; };
    p.blend = blendOf(0);
    for (size_t i = 1; i < desc.colorFormats.size(); ++i) {
        const BlendState b = blendOf(i);
        if (b.enable != p.blend.enable || (b.enable && b.premultiplied != p.blend.premultiplied)) {
            return fail("a blend state per colour target is not supported");
        }
    }
    p.writesColor = !desc.colorFormats.empty();
    p.topology = toGl(desc.topology);
    p.raster = desc.raster;
    p.depth = desc.depth;
    p.depthFunc = toGl(desc.depth.compare);
    p.buffers = desc.vertexLayout.buffers;
    p.samples = desc.sampleCount;
    p.name = desc.debugName;
    p.vsHasMorphStorage = std::ranges::any_of(vs->reflection.resources, isMorphStorage);
    if (p.buffers.size() > kMaxVertexBuffers) {
        return fail(std::format("{} vertex buffers, the limit is {}", p.buffers.size(), kMaxVertexBuffers));
    }

    std::vector<uint32_t> vertexKey;
    for (const ReflectedVertexInput& in : vs->reflection.vertexInputs) {
        const auto a = std::ranges::find(desc.vertexLayout.attributes, in.semantic, &VertexAttribute::semantic);
        if (a == desc.vertexLayout.attributes.end()) {
            return fail("vertex layout has no attribute for VS input " + in.semantic);
        }
        if (a->buffer >= p.buffers.size()) {
            return fail(std::format("attribute {} uses vertex buffer {}, layout has {}", a->semantic, a->buffer, p.buffers.size()));
        }
        const AttribFormat f = attribFormat(a->format);
        if (f.components == 0) {
            return fail(std::format("attribute {}: {} is not a vertex format", a->semantic, toString(a->format)));
        }
        if (!in.format.starts_with(f.shaderType)) {
            return fail(std::format("attribute {} is {}, the shader reads {}", a->semantic, toString(a->format), in.format));
        }
        p.attributes.push_back({in.location, f, a->buffer, a->offset});
        vertexKey.insert(vertexKey.end(), {in.location, static_cast<uint32_t>(a->format), a->buffer, a->offset,
                                           p.buffers[a->buffer].stride, p.buffers[a->buffer].perInstance ? 1u : 0u});
    }
    p.vertexLayout = vertexLayouts_.emplace(std::move(vertexKey), static_cast<uint32_t>(vertexLayouts_.size())).first->second;

    const Shader* const shaders[] = {vs, ps};
    if (auto r = bindProgram(p, shaders, std::move(*layouts)); !r) {
        return std::unexpected(r.error());
    }
    return PipelineHandle{pipelines_.add(std::make_shared<const Pipeline>(std::move(p)))};
}

Result<void> GlesDevice::bindProgram(Pipeline& p, std::span<const Shader* const> shaders, std::vector<BindGroupLayout>&& layouts) {
    const auto fail = [](const std::string& what) { return std::unexpected(Error{kExitUsage, "gles: " + what}); };
    for (BindGroupLayout& l : layouts) {
        if (l.space >= kMaxSpaces) {
            return fail(std::format("register space {} not supported", l.space));
        }
        for (const BindGroupLayoutEntry& e : l.entries) {
            if (e.arraySize != 1) {
                return fail(std::format("resource {} (space {}): arrays are not supported", e.name, l.space));
            }
        }
        const uint32_t space = l.space;
        p.layouts[space] = internLayout(std::move(l));
    }
    auto program = link(shaders);
    drainErrors("when a pipeline was made");
    if (!program) {
        return std::unexpected(program.error());
    }
    p.program = std::move(*program);
    const auto entryOf = [&](const std::string& name, BindingKind kind) -> std::optional<Pipeline::Entry> {
        for (uint32_t space = 0; space < kMaxSpaces; ++space) {
            for (uint32_t i = 0; p.layouts[space] && i < p.layouts[space]->entries.size(); ++i) {
                const BindGroupLayoutEntry& e = p.layouts[space]->entries[i];
                if (e.name == name && e.kind == kind) {
                    return Pipeline::Entry{space, i};
                }
            }
        }
        return std::nullopt;
    };
    for (const auto& [name, binding] : p.program->blocks) {
        p.blocks.push_back({binding, *entryOf(name, BindingKind::UniformBuffer)});
    }
    std::vector<bool> seen(p.program->units.size());
    for (const Shader* s : shaders) {
        for (const ReflectedResource& r : s->reflection.resources) {
            if (r.kind.starts_with("storage_")) {
                const auto kind = r.kind == "storage_rw" ? BindingKind::StorageBufferRW : BindingKind::StorageBuffer;
                p.storage.push_back({static_cast<uint32_t>(r.glslBlock), *entryOf(r.name, kind)});
            }
            for (const GlslUnit& u : r.glslUnits) {
                const uint32_t unit = p.program->units.at(u.uniform);
                if (seen[unit]) {
                    continue; // of the vertex shader too
                }
                seen[unit] = true;
                const auto texture = entryOf(r.name, BindingKind::Texture);
                const auto sampler = u.sampler.empty() ? std::nullopt : entryOf(u.sampler, BindingKind::Sampler);
                if (!texture || (!u.sampler.empty() && !sampler)) {
                    return fail(std::format("the reflection of {} has the unit {} without its texture or sampler", s->entry,
                                            u.uniform));
                }
                p.units.push_back({unit, *texture, sampler});
            }
        }
    }
    return {};
}

// --- vertex arrays ----------------------------------------------------------------------------------

GLuint GlesDevice::vertexArray(const Pipeline& p, std::span<const std::pair<GLuint, uint64_t>> buffers, GLuint indexBuffer) {
    std::vector<uint64_t> key{p.vertexLayout, indexBuffer};
    for (const auto& [name, offset] : buffers) {
        key.insert(key.end(), {name, offset});
    }
    if (const auto it = vertexArrays_.find(key); it != vertexArrays_.end()) {
        return it->second;
    }
    if (vertexArrays_.size() >= kMaxVertexArrays) {
        forgetVertexArrays();
    }
    GLuint name = 0;
    gl_.GenVertexArrays(1, &name);
    state_.vertexArray(name);
    for (const Pipeline::Attribute& a : p.attributes) {
        const auto& [buffer, offset] = buffers[a.buffer];
        const VertexBufferLayout& layout = p.buffers[a.buffer];
        const auto* at = reinterpret_cast<const void*>(static_cast<uintptr_t>(offset + a.offset));
        gl_.BindBuffer(GL_ARRAY_BUFFER, buffer);
        gl_.EnableVertexAttribArray(a.location);
        if (a.format.integer) {
            gl_.VertexAttribIPointer(a.location, a.format.components, a.format.type, static_cast<GLsizei>(layout.stride), at);
        } else {
            gl_.VertexAttribPointer(a.location, a.format.components, a.format.type, a.format.normalized ? GL_TRUE : GL_FALSE,
                                    static_cast<GLsizei>(layout.stride), at);
        }
        gl_.VertexAttribDivisor(a.location, layout.perInstance ? 1 : 0);
    }
    gl_.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer); // a part of the vertex array
    vertexArrays_.emplace(std::move(key), name);
    return name;
}

void GlesDevice::forgetVertexArrays() {
    for (const auto& [key, name] : vertexArrays_) {
        state_.forgetVertexArray(name);
        gl_.DeleteVertexArrays(1, &name);
    }
    vertexArrays_.clear();
}

} // namespace eng::rhi::gles
