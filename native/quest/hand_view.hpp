#pragma once
// The Quest's hands and the line they point with, over the picture: a projection layer of our own GL, submitted only
// while a hand is raised. The hand is the headset's own model (XR_FB_hand_tracking_mesh) on the tracked joints.
#include <jni.h>
#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_OPENGL_ES
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <vector>

#include "quest/strip_hands.hpp"

namespace quest {

// One hand, everything in the layer's space. `level` 0-1 fades it in and out.
struct HandDraw {
    float level = 0;
    XrHandJointLocationEXT joints[XR_HAND_JOINT_COUNT_EXT];
    Pointing pointing;
};

class HandView {
  public:
    // With the GL context current, as every call. False (logged): the hands are not drawn. Without `mesh` (the extension) there is only the line.
    bool init(XrInstance instance, XrSystemId system, XrSession session, bool mesh);
    void destroy();
    // Draws both hands; false: nothing to submit. `layer` points into this object until the next call.
    bool draw(XrTime t, XrSpace space, const XrHandTrackerEXT trackers[2], const HandDraw hands[2], XrCompositionLayerProjection& layer);

  private:
    struct Mesh { bool asked = false; GLuint vao = 0, buffers[2] = {}; GLsizei n = 0; std::vector<XrPosef> bind; };
    void load(XrHandTrackerEXT tracker, Mesh& m);
    void flat(const float* vp, const V3 corners[4], int kind, float level);

    XrSession session_ = XR_NULL_HANDLE;
    XrSwapchain chain_ = XR_NULL_HANDLE;
    std::vector<XrSwapchainImageOpenGLESKHR> images_;
    int32_t w_ = 0, h_ = 0;   // one eye's; the image holds both side by side
    GLuint fbo_ = 0, depth_ = 0, hand_prog_ = 0, flat_prog_ = 0, empty_vao_ = 0;
    PFN_xrGetHandMeshFB get_mesh_ = nullptr;
    void (*tex_ms_)(GLenum, GLenum, GLenum, GLuint, GLint, GLsizei) = nullptr;
    Mesh mesh_[2];
    bool gl_error_ = false;   // logged once
    XrCompositionLayerProjectionView views_[2];
};

}  // namespace quest
