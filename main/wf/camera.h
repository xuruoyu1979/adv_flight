// Ported from sprite-stack-kit examples/starter/src/camera.js
#pragma once
#include "kit.h"

static constexpr float CAM_NEAR = 0.12f;

struct Camera {
    float x = 0, y = 0, alt = 0;
    float heading = 0;
    float persp = 0;
    float tilt = 1;
    float zoom = 1;
    float cx = 0, cy = 0;
    float sinv = 0, cosv = 1;
    float sx = 0, sy = 0, scale = 0, depth = 0;
};

struct Tune;

static inline bool project(Camera& cam, float x, float y, float z) {
    float dx = x - cam.x;
    float dy = y - cam.y;
    float depth = dx * cam.sinv - dy * cam.cosv;
    float den = 1.0f + cam.persp * depth;
    if (den < CAM_NEAR) return false;
    float scale = cam.zoom / den;
    cam.depth = depth;
    cam.scale = scale;
    cam.sx = cam.cx + scale * (dx * cam.cosv + dy * cam.sinv);
    cam.sy = cam.cy - scale * (z - cam.alt + cam.tilt * depth);
    return true;
}

static inline float horizonRow(const Camera& cam) {
    return cam.persp > 1e-7f ? cam.cy - (cam.zoom * cam.tilt) / cam.persp : -1e9f;
}

static inline float eyeDistance(const Camera& cam) {
    return cam.persp > 1e-7f ? cam.depth + 1.0f / cam.persp : 1e9f;
}

struct Tune {
    float speed = 84;
    float levelSpeed[3] = {0.55f, 0.75f, 1.0f};
    float boost = 1.7f;
    float turnRate = 1.4f;
    float planeTurn = 1.3f;
    float bank = 0.8f;
    float altitude = 58;
    float ceiling = 230;
    float clearance = 9;
    float viewSeconds = 1.2f;
    float cameraFollow = 0.5f;
    float chaseDistance = 130;
    float chaseAngle = 15;
    float chaseWidth = 0.15f;
    float cockpitLook = 50;
    float cockpitEye = 2.5f;
    float cockpitLens = 0.62f;
    float cockpitPitch = 0.6f;
    float cockpitRoll = 1;
    float holdSeconds = 0.22f;
    float rollSeconds = 0.75f;
    float rollRest = 0.3f;
    float trailSeconds = 2;
    float shiftSeconds = 1.7f;
    float shiftZoom = 2.8f;
    float morphSeconds = 1.1f;
    float slowRate = 0.16f;
    float wreckSeconds = 1.4f;
    float craftWidth = 21;
};

struct Look { float x = 0, y = 0, alt = 0; };

static inline void aimCamera(Camera& cam, float chase, float cockpit, const Look& look, float heading, float tilt, int width, int height, const Tune& tune) {
    cam.x = look.x;
    cam.y = look.y;
    cam.alt = look.alt;
    cam.heading = heading;
    cam.sinv = sinf(heading);
    cam.cosv = cosf(heading);
    cam.persp = chase / tune.chaseDistance + cockpit / tune.cockpitLook;
    cam.tilt = tilt;
    // Work out the framing in the kit's 400x240 reference space, then scale it to the
    // actual framebuffer size so a smaller 3DS buffer shows the exact same view.
    const float refW = 400.0f, refH = 240.0f;
    float zoomScale = (float)height / refH;
    float chaseZoom = fmaxf(1.0f, (tune.chaseWidth * refW) / tune.craftWidth);
    float cockpitZoom = fmaxf(1.0f, (tune.cockpitLens * (refW > refH ? refW : refH)) / tune.cockpitLook);
    cam.zoom = expf(chase * logf(chaseZoom) + cockpit * logf(cockpitZoom)) * zoomScale;
    cam.cx = (float)width * 0.5f;
    cam.cy = (float)jsround((float)height * (0.5f + 0.13f * chase - 0.12f * cockpit));
}
