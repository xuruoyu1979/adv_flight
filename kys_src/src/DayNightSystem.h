#pragma once

#include "RunNode.h"
#include <string>

struct DayNightLighting
{
    Color ambient_color{ 255, 255, 255, 255 };
    Color sky_zenith{ 54, 107, 169, 255 };
    Color sky_mid{ 104, 157, 204, 255 };
    Color sky_horizon{ 176, 208, 228, 255 };
    Color sun_inner{ 255, 246, 180, 205 };
    Color sun_outer{ 255, 255, 220, 16 };
    float sun_azimuth = 0.25f;
    float sun_elevation = 0.42f;
    float star_alpha = 0.0f;
};

class DayNightSystem : public RunNode
{
public:
    static std::shared_ptr<DayNightSystem> getInstance();

    void backRun() override;

    float getTimeOfDay() const;
    bool isDynamic() const;
    DayNightLighting getLighting() const;
    DayNightLighting getLighting(float time_of_day) const;
    std::string getTimeLabel() const;

private:
    int timeMode() const;
    static Color mixColor(Color from, Color to, float factor);
    static float smoothStep(float edge0, float edge1, float value);
    float time_of_day_ = -1.0f;
    // adv_kys: the per-frame lantern/radial lighting pass needs an extra
    // full-screen texture + vector mesh; we force neutral (full daylight)
    // ambient on the small-RAM target and skip that pass.
    bool force_day_ = true;
    uint64_t previous_ticks_ = 0;
};