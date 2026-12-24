#include "quest/hand_view.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <utility>

#include "log.h"

#define LOG(...) KP_LOGI(__VA_ARGS__)

namespace quest {
namespace {

// The joints' matrices carry the model; a rim of light on a dark, see-through hand, fading out at the wrist.
const char* const kHandVs = R"(#version 300 es
precision highp float;
layout(location=0) in vec3 pos; layout(location=1) in vec3 nrm; layout(location=2) in ivec4 idx; layout(location=3) in vec4 wgt;
uniform mat4 u_vp; uniform mat4 u_joint[26]; uniform vec3 u_eye, u_wrist, u_ahead;
out float v_rim, v_along;
invariant gl_Position;
void main() {
  mat4 m = u_joint[idx.x]*wgt.x + u_joint[idx.y]*wgt.y + u_joint[idx.z]*wgt.z + u_joint[idx.w]*wgt.w;
  vec3 p = (m*vec4(pos,1.0)).xyz, n = normalize(mat3(m)*nrm);
  v_rim = 1.0 - abs(dot(n, normalize(u_eye-p)));
  v_along = dot(p-u_wrist, u_ahead);
  gl_Position = u_vp*vec4(p,1.0);
})";
const char* const kHandFs = R"(#version 300 es
precision mediump float;
in float v_rim, v_along; uniform float u_level; out vec4 o;
void main() {
  float r = v_rim*v_rim;
  float a = mix(0.45, 0.95, r)*smoothstep(-0.01, 0.05, v_along)*u_level;
  o = vec4(mix(vec3(0.02,0.025,0.03), vec3(0.75,0.85,0.9), r)*a, a);
})";
// kind 0: the line to the dot, along uv.x; 1: the dot; 2: a line to nothing, fading out
const char* const kFlatVs = R"(#version 300 es
precision highp float;
uniform mat4 u_vp; uniform vec3 u_p[4]; out vec2 uv;
void main() { uv = vec2(gl_VertexID & 1, gl_VertexID >> 1); gl_Position = u_vp*vec4(u_p[gl_VertexID],1.0); })";
const char* const kFlatFs = R"(#version 300 es
precision mediump float;
in vec2 uv; uniform int u_kind; uniform float u_level; out vec4 o;
void main() {
  float a;
  if (u_kind == 0) a = smoothstep(0.0,0.08,uv.x)*(1.0-0.75*uv.x)*(1.0-smoothstep(0.4,1.0,abs(uv.y*2.0-1.0)))*0.8;
  else if (u_kind == 2) a = smoothstep(0.0,0.08,uv.x)*(1.0-uv.x)*(1.0-smoothstep(0.4,1.0,abs(uv.y*2.0-1.0)))*0.8;
  else a = 1.0-smoothstep(0.8,1.0,length(uv*2.0-1.0));
  o = vec4(a*u_level);
})";

GLuint program(const char* vs, const char* fs) {
    const GLuint p = glCreateProgram();
    for (const auto& [type, src] : {std::pair{GL_VERTEX_SHADER, vs}, {GL_FRAGMENT_SHADER, fs}}) {
        const GLuint s = glCreateShader(type);
        glShaderSource(s, 1, &src, nullptr);
        glCompileShader(s);
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) { char log[512] = ""; glGetShaderInfoLog(s, sizeof log, nullptr, log); LOG("hands: shader: %s", log); }
        glAttachShader(p, s);
        glDeleteShader(s);
    }
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { LOG("hands: a program does not link"); glDeleteProgram(p); return 0; }
    return p;
}

V3 sub(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 along(V3 a, V3 d, float k) { return {a.x + d.x * k, a.y + d.y * k, a.z + d.z * k}; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float length(V3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
V3 unit(V3 a) { const float l = std::max(length(a), 1e-6f); return {a.x / l, a.y / l, a.z / l}; }
V3 v3(const XrVector3f& v) { return {v.x, v.y, v.z}; }
Q q4(const XrQuaternionf& q) { return {q.x, q.y, q.z, q.w}; }

struct M4 { float m[16]; };   // columns
M4 mul(const M4& a, const M4& b) {
    M4 r{};
    for (int c = 0; c < 4; ++c)
        for (int i = 0; i < 4; ++i)
            for (int k = 0; k < 4; ++k) r.m[c * 4 + i] += a.m[k * 4 + i] * b.m[c * 4 + k];
    return r;
}
M4 pose_matrix(const XrPosef& p) {
    const Q q = q4(p.orientation);
    const V3 x = pointer::rotate(q, {1, 0, 0}), y = pointer::rotate(q, {0, 1, 0}), z = pointer::rotate(q, {0, 0, 1});
    return {{x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, p.position.x, p.position.y, p.position.z, 1}};
}
XrPosef inverse(const XrPosef& p) {
    const Q q{-p.orientation.x, -p.orientation.y, -p.orientation.z, p.orientation.w};
    const V3 t = pointer::rotate(q, {-p.position.x, -p.position.y, -p.position.z});
    return {{q.x, q.y, q.z, q.w}, {t.x, t.y, t.z}};
}
M4 projection(const XrFovf& f) {
    const float l = std::tan(f.angleLeft), r = std::tan(f.angleRight), u = std::tan(f.angleUp), d = std::tan(f.angleDown);
    const float n = 0.05f, z = 50;
    return {{2 / (r - l), 0, 0, 0, 0, 2 / (u - d), 0, 0, (r + l) / (r - l), (u + d) / (u - d), -(z + n) / (z - n), -1,
             0, 0, -2 * z * n / (z - n), 0}};
}

}  // namespace

bool HandView::init(XrInstance instance, XrSystemId system, XrSession session, bool mesh) {
    session_ = session;
    uint32_t n = 0;
    XrViewConfigurationView v[2] = {{XR_TYPE_VIEW_CONFIGURATION_VIEW}, {XR_TYPE_VIEW_CONFIGURATION_VIEW}};
    if (XR_FAILED(xrEnumerateViewConfigurationViews(instance, system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &n, v)) || n != 2) {
        LOG("hands: no two eyes to draw for");
        return false;
    }
    w_ = int32_t(v[0].recommendedImageRectWidth * 3 / 4);   // soft shapes: three quarters is enough
    h_ = int32_t(v[0].recommendedImageRectHeight * 3 / 4);
    XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    ci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
    ci.format = GL_SRGB8_ALPHA8;
    ci.sampleCount = ci.faceCount = ci.arraySize = ci.mipCount = 1;
    ci.width = uint32_t(w_ * 2);
    ci.height = uint32_t(h_);
    if (const XrResult r = xrCreateSwapchain(session, &ci, &chain_); XR_FAILED(r)) { LOG("hands: swapchain failed: %d", int(r)); return false; }
    xrEnumerateSwapchainImages(chain_, 0, &n, nullptr);
    images_.assign(n, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR});
    if (XR_FAILED(xrEnumerateSwapchainImages(chain_, n, &n, (XrSwapchainImageBaseHeader*)images_.data()))) {
        LOG("hands: no swapchain images");
        return false;
    }

    hand_prog_ = program(kHandVs, kHandFs);
    flat_prog_ = program(kFlatVs, kFlatFs);
    glGenFramebuffers(1, &fbo_);
    glGenVertexArrays(1, &empty_vao_);
    glGenRenderbuffers(1, &depth_);
    glBindRenderbuffer(GL_RENDERBUFFER, depth_);
    const char* ext = (const char*)glGetString(GL_EXTENSIONS);
    auto depth_ms = (void (*)(GLenum, GLsizei, GLenum, GLsizei, GLsizei))eglGetProcAddress("glRenderbufferStorageMultisampleEXT");
    if (ext && strstr(ext, "GL_EXT_multisampled_render_to_texture") && depth_ms)
        tex_ms_ = (decltype(tex_ms_))eglGetProcAddress("glFramebufferTexture2DMultisampleEXT");
    if (tex_ms_) depth_ms(GL_RENDERBUFFER, 4, GL_DEPTH_COMPONENT24, w_ * 2, h_);
    else glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w_ * 2, h_);
    if (mesh) xrGetInstanceProcAddr(instance, "xrGetHandMeshFB", (PFN_xrVoidFunction*)&get_mesh_);
    LOG("hands: %d x %d an eye, %s, hand model %s", w_, h_, tex_ms_ ? "4x" : "no antialiasing", get_mesh_ ? "available" : "NOT available");
    return hand_prog_ && flat_prog_;
}

void HandView::destroy() {   // the GL objects go with the context
    if (chain_) xrDestroySwapchain(chain_);
    chain_ = XR_NULL_HANDLE;
}

void HandView::load(XrHandTrackerEXT tracker, Mesh& m) {
    m.asked = true;
    if (!get_mesh_ || !tracker) return;
    XrHandTrackingMeshFB q{XR_TYPE_HAND_TRACKING_MESH_FB};
    if (const XrResult r = get_mesh_(tracker, &q); XR_FAILED(r)) { LOG("hands: model's size failed: %d", int(r)); return; }
    struct Vertex { XrVector3f pos, nrm; XrVector4sFB idx; XrVector4f wgt; };
    const uint32_t nv = q.vertexCountOutput, nj = q.jointCountOutput, ni = q.indexCountOutput;
    std::vector<XrVector3f> pos(nv), nrm(nv);
    std::vector<XrVector2f> uv(nv);
    std::vector<XrVector4sFB> idx(nv);
    std::vector<XrVector4f> wgt(nv);
    std::vector<int16_t> tri(ni);
    std::vector<float> radii(nj);
    std::vector<XrHandJointEXT> parents(nj);
    m.bind.resize(nj);
    q.jointCapacityInput = nj; q.jointBindPoses = m.bind.data(); q.jointRadii = radii.data(); q.jointParents = parents.data();
    q.vertexCapacityInput = nv; q.vertexPositions = pos.data(); q.vertexNormals = nrm.data(); q.vertexUVs = uv.data();
    q.vertexBlendIndices = idx.data(); q.vertexBlendWeights = wgt.data();
    q.indexCapacityInput = ni; q.indices = tri.data();
    if (const XrResult r = get_mesh_(tracker, &q); XR_FAILED(r) || nj != XR_HAND_JOINT_COUNT_EXT || !nv) {
        LOG("hands: model failed: %d, %u joints, %u points", int(r), nj, nv);
        return;
    }
    std::vector<Vertex> all(nv);
    for (uint32_t i = 0; i < nv; ++i) all[i] = {pos[i], nrm[i], idx[i], wgt[i]};
    glGenVertexArrays(1, &m.vao);
    glGenBuffers(2, m.buffers);
    glBindVertexArray(m.vao);
    glBindBuffer(GL_ARRAY_BUFFER, m.buffers[0]);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(nv * sizeof(Vertex)), all.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.buffers[1]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(ni * 2), tri.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, pos));
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, nrm));
    glVertexAttribIPointer(2, 4, GL_SHORT, sizeof(Vertex), (void*)offsetof(Vertex, idx));
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, wgt));
    for (GLuint a = 0; a < 4; ++a) glEnableVertexAttribArray(a);
    glBindVertexArray(0);
    m.n = GLsizei(ni);
    LOG("hands: model of %u points, %u triangles", nv, ni / 3);
}

void HandView::flat(const float* vp, const V3 c[4], int kind, float level) {
    glUseProgram(flat_prog_);
    glUniformMatrix4fv(glGetUniformLocation(flat_prog_, "u_vp"), 1, GL_FALSE, vp);
    glUniform3fv(glGetUniformLocation(flat_prog_, "u_p"), 4, &c[0].x);
    glUniform1i(glGetUniformLocation(flat_prog_, "u_kind"), kind);
    glUniform1f(glGetUniformLocation(flat_prog_, "u_level"), level);
    glBindVertexArray(empty_vao_);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

bool HandView::draw(XrTime t, XrSpace space, const XrHandTrackerEXT trackers[2], const HandDraw hands[2],
                    XrCompositionLayerProjection& layer) {
    if (!chain_ || !hand_prog_ || !flat_prog_ || (hands[0].level < 0.02f && hands[1].level < 0.02f)) return false;
    XrViewLocateInfo li{XR_TYPE_VIEW_LOCATE_INFO};
    li.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    li.displayTime = t;
    li.space = space;
    XrViewState vs{XR_TYPE_VIEW_STATE};
    XrView eyes[2] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
    uint32_t n = 0;
    constexpr XrViewStateFlags both = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT;
    if (XR_FAILED(xrLocateViews(session_, &li, &vs, 2, &n, eyes)) || (vs.viewStateFlags & both) != both) return false;
    for (int i = 0; i < 2; ++i)
        if (hands[i].level >= 0.02f && !mesh_[i].asked) load(trackers[i], mesh_[i]);

    uint32_t at = 0;
    if (XR_FAILED(xrAcquireSwapchainImage(chain_, nullptr, &at))) return false;
    XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wi.timeout = XR_INFINITE_DURATION;
    if (XR_FAILED(xrWaitSwapchainImage(chain_, &wi))) { xrReleaseSwapchainImage(chain_, nullptr); return false; }
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    if (tex_ms_) tex_ms_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, images_[at].image, 0, 4);
    else glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, images_[at].image, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);   // premultiplied
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);

    M4 joints[2][XR_HAND_JOINT_COUNT_EXT];
    for (int i = 0; i < 2; ++i)
        if (mesh_[i].n && hands[i].level >= 0.02f)
            for (int j = 0; j < XR_HAND_JOINT_COUNT_EXT; ++j)
                joints[i][j] = mul(pose_matrix(hands[i].joints[j].pose), pose_matrix(inverse(mesh_[i].bind[size_t(j)])));

    for (int e = 0; e < 2; ++e) {
        glViewport(e * w_, 0, w_, h_);
        const M4 vp = mul(projection(eyes[e].fov), pose_matrix(inverse(eyes[e].pose)));
        const V3 eye = v3(eyes[e].pose.position);
        for (int i = 0; i < 2; ++i) {
            const HandDraw& h = hands[i];
            const Pointing& p = h.pointing;
            if (h.level < 0.02f) continue;
            if (mesh_[i].n) {
                const V3 wrist = v3(h.joints[XR_HAND_JOINT_WRIST_EXT].pose.position);
                const V3 ahead = unit(sub(v3(h.joints[XR_HAND_JOINT_MIDDLE_PROXIMAL_EXT].pose.position), wrist));
                glUseProgram(hand_prog_);
                glUniformMatrix4fv(glGetUniformLocation(hand_prog_, "u_vp"), 1, GL_FALSE, vp.m);
                glUniformMatrix4fv(glGetUniformLocation(hand_prog_, "u_joint"), XR_HAND_JOINT_COUNT_EXT, GL_FALSE, joints[i][0].m);
                glUniform3f(glGetUniformLocation(hand_prog_, "u_eye"), eye.x, eye.y, eye.z);
                glUniform3f(glGetUniformLocation(hand_prog_, "u_wrist"), wrist.x, wrist.y, wrist.z);
                glUniform3f(glGetUniformLocation(hand_prog_, "u_ahead"), ahead.x, ahead.y, ahead.z);
                glUniform1f(glGetUniformLocation(hand_prog_, "u_level"), h.level);
                glBindVertexArray(mesh_[i].vao);
                for (const GLboolean colour : {GL_FALSE, GL_TRUE}) {   // the depth first: only the near side is seen through
                    glColorMask(colour, colour, colour, colour);
                    glDrawElements(GL_TRIANGLES, mesh_[i].n, GL_UNSIGNED_SHORT, nullptr);
                }
            }
            if (!p.line) continue;
            glDepthMask(GL_FALSE);
            const V3 way = unit(sub(p.to, p.from));
            V3 c[4];
            for (int k = 0; k < 4; ++k) {   // 0.1 degrees to each side wherever it is, turned to the eye
                const V3 end = k & 1 ? p.to : p.from, look = sub(eye, end);
                c[k] = along(end, unit(cross(way, look)), (k >> 1 ? 1 : -1) * 0.0018f * length(look));
            }
            flat(vp.m, c, p.dot ? 0 : 2, h.level);
            if (p.dot) {
                const V3 x = pointer::rotate(p.screen, {1, 0, 0}), y = pointer::rotate(p.screen, {0, 1, 0});
                const float r = 0.0055f * length(sub(eye, p.to));
                for (int k = 0; k < 4; ++k) c[k] = along(along(p.to, x, k & 1 ? r : -r), y, k >> 1 ? r : -r);
                flat(vp.m, c, 1, h.level);
            }
            glDepthMask(GL_TRUE);
        }
        views_[e] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
        views_[e].pose = eyes[e].pose;
        views_[e].fov = eyes[e].fov;
        views_[e].subImage.swapchain = chain_;
        views_[e].subImage.imageRect = {{e * w_, 0}, {w_, h_}};
    }
    glBindVertexArray(0);
    const GLenum gone = GL_DEPTH_ATTACHMENT;
    glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &gone);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (const GLenum err = glGetError(); err && !std::exchange(gl_error_, true)) LOG("hands: GL error 0x%x", err);
    if (XR_FAILED(xrReleaseSwapchainImage(chain_, nullptr))) return false;
    layer = {XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    layer.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
    layer.space = space;
    layer.viewCount = 2;
    layer.views = views_;
    return true;
}

}  // namespace quest
